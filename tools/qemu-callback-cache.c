// QEMU 7.x linux-user, one ARM guest thread. Warm separate 32 KiB, four-way L1 caches
// on marked callbacks beginning at block 48. Both caches use 32-byte lines and LRU.
#include <qemu-plugin.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
enum { first_block = 48, hit_block = 128, line_bits = 5, set_count = 256, ways = 4 };
struct cache_entry { uint32_t line; uint64_t age; };
struct cache { struct cache_entry sets[set_count][ways]; };
static struct cache l1i, l1d;
static uint64_t age;
static uint32_t begin_pc, end_pc;
static unsigned callbacks, instructions, i_misses, d_misses, distinct;
static bool in_callback, hit, invalid;
// One bit per line in the 32-bit ARM virtual address space.
static uint8_t hit_lines[1u << (32 - line_bits - 3)];

static bool missed(struct cache *cache, uint32_t line)
{
    struct cache_entry *set = cache->sets[line % set_count], *oldest = set;
    ++age;
    for (int i = 0; i < ways; ++i) {
        if (set[i].age && set[i].line == line) {
            set[i].age = age;
            return false;
        }
        if (set[i].age < oldest->age) oldest = &set[i];
    }
    *oldest = (struct cache_entry){line, age};
    return true;
}

// Emit block, guest instructions, L1D misses, L1I misses and (only at 128) distinct data lines.
static void mark(unsigned cpu, void *data)
{
    (void)cpu;
    bool begin = data != NULL;
    if (begin == in_callback) invalid = true;
    in_callback = begin;
    unsigned block = first_block + callbacks;
    if (!begin) {
        fprintf(stderr, "%u %u %u %u %u\n", block, instructions, d_misses, i_misses, distinct);
        instructions = d_misses = i_misses = distinct = 0;
    }
    hit = begin && block == hit_block;
    if (!begin) ++callbacks;
}

static void fetch(unsigned cpu, void *data)
{
    (void)cpu;
    if (!in_callback) return;
    // The encoded low bit marks a Thumb-2 instruction spanning two cache lines.
    uintptr_t encoded = (uintptr_t)data;
    uint32_t line = (uint32_t)(encoded >> 1);
    unsigned misses = missed(&l1i, line);
    if (encoded & 1) misses += missed(&l1i, line + 1);
    ++instructions;
    i_misses += misses;
}

static void access_data(unsigned cpu, qemu_plugin_meminfo_t info, uint64_t addr, void *data)
{
    (void)cpu;
    (void)data;
    if (!in_callback) return;
    uint64_t last = addr + (UINT64_C(1) << qemu_plugin_mem_size_shift(info)) - 1;
    for (uint64_t line = addr >> line_bits; line <= (last >> line_bits); ++line) {
        uint32_t arm_line = (uint32_t)line & (UINT32_MAX >> line_bits);
        bool miss = missed(&l1d, arm_line);
        d_misses += miss;
        if (hit) {
            uint8_t *byte = &hit_lines[arm_line >> 3];
            uint8_t bit = 1u << (arm_line & 7);
            if (!(*byte & bit)) {
                *byte |= bit;
                ++distinct;
            }
        }
    }
}

static void translate(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    (void)id;
    size_t count = qemu_plugin_tb_n_insns(tb);
    for (size_t i = 0; i < count; ++i) {
        struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
        uint64_t pc = qemu_plugin_insn_vaddr(insn);
        if (pc == begin_pc || pc == end_pc)
            qemu_plugin_register_vcpu_insn_exec_cb(insn, mark, QEMU_PLUGIN_CB_NO_REGS,
                                                  pc == begin_pc ? &begin_pc : NULL);
        uint64_t line = pc >> line_bits;
        bool crosses = ((pc + qemu_plugin_insn_size(insn) - 1) >> line_bits) != line;
        qemu_plugin_register_vcpu_insn_exec_cb(insn, fetch, QEMU_PLUGIN_CB_NO_REGS,
                                              (void *)(uintptr_t)((line << 1) | crosses));
        qemu_plugin_register_vcpu_mem_cb(insn, access_data, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW, NULL);
    }
}

static void report(qemu_plugin_id_t id, void *data)
{
    (void)id;
    (void)data;
    if (invalid || in_callback || callbacks != 145) fprintf(stderr, "INVALID\n");
}

static uint32_t marker(const char *arg, const char *prefix)
{
    size_t n = strlen(prefix);
    if (strncmp(arg, prefix, n) || !arg[n] || strspn(arg + n, "0123456789abcdefABCDEF") != strlen(arg + n))
        return 0;
    char *end;
    unsigned long long value = strtoull(arg + n, &end, 16);
    return !*end && value <= UINT32_MAX ? (uint32_t)value : 0;
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv)
{
    if (info->system_emulation || strcmp(info->target_name, "arm") || argc != 2) return -1;
    begin_pc = marker(argv[0], "begin=");
    end_pc = marker(argv[1], "end=");
    if (!begin_pc || !end_pc || begin_pc == end_pc) return -1;
    qemu_plugin_register_vcpu_tb_trans_cb(id, translate);
    qemu_plugin_register_atexit_cb(id, report, NULL);
    return 0;
}
