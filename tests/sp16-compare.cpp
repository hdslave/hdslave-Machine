// Compare two complete ARM plug-ins over the same repeatable stream of edits and notes.
#include "sp16_client.h"
#include "presets.h"
#include <random>
#include <vector>

namespace
{
struct Panel
{
    std::vector<uint32_t> pixels = std::vector<uint32_t> (780 * 285);
    sixteen_screen_rect_t dirty[16] {};
    unsigned draw (Client& c)
    {
        sixteen_screen_surface_t surface {sizeof (surface), SIXTEEN_SCREEN_VERSION, pixels.data (), 780, 285, 780, 0, 0};
        return c.screen->render (c.p, &surface, false, dirty, 16);
    }
};

struct Reports
{
    clap_event_param_value events[256] {};
    unsigned count = 0;
    clap_output_events out {this, [] (const clap_output_events* list, const clap_event_header* event) {
        auto& self = *static_cast<Reports*> (list->ctx);
        assert (self.count < 256 && event->space_id == CLAP_CORE_EVENT_SPACE_ID &&
                event->type == CLAP_EVENT_PARAM_VALUE && event->size == sizeof (clap_event_param_value));
        self.events[self.count++] = *reinterpret_cast<const clap_event_param_value*> (event);
        return true;
    }};
    void compare (const Reports& other) const
    {
        assert (count == other.count);
        for (unsigned i = 0; i < count; ++i)
        {
            const auto& a = events[i];
            const auto& b = other.events[i];
            assert (a.header.time == b.header.time && a.header.flags == b.header.flags &&
                    a.param_id == b.param_id && a.value == b.value && a.note_id == b.note_id &&
                    a.port_index == b.port_index && a.channel == b.channel && a.key == b.key);
        }
    }
};
} // namespace

int main (int argc, char** argv)
{
    assert (argc == 3);
    Client ref (argv[1]), test (argv[2]);
    assert (ref.params->count (ref.p) == machine::paramCount && test.params->count (test.p) == machine::paramCount);
    ref.open ();
    test.open ();
    std::mt19937 rng (17823);
    auto fraction = [&] { return double (rng () % 257) / 256; };
    unsigned blocks = 0, frames = 0, images = 0, reports = 0;
    Events e;
    Audio a (e), b (e);
    Panel left, right;
    Reports original, candidate;
    a.block.out_events = &original.out;
    b.block.out_events = &candidate.out;
    for (unsigned rate : {44100u, 48000u, 96000u})
    {
        for (auto p : {ref.p, test.p}) assert (p->activate (p, rate, 1, 128) && p->start_processing (p));
        // All factory presets, then four passes switching machines with voices still ringing.
        for (unsigned program = 0; program < machine::presetCount + 4 * machine::kindCount; ++program)
        {
            unsigned m;
            if (program < machine::presetCount)
            {
                ref.preset (machine::presetTable[program].key);
                test.preset (machine::presetTable[program].key);
                // Multiple presets can select the same engine.
                const double kind = ref.value (id::machine);
                assert (kind == test.value (id::machine) && kind >= 0 && kind < machine::kindCount);
                m = static_cast<unsigned> (kind);
            }
            else
                m = (program - machine::presetCount) % machine::kindCount;
            // Long PLUCK runs exercise delay wrap, pitch changes and stolen strings.
            for (unsigned i = 0; i < (m == machine::pluck ? 240u : 45u); ++i)
            {
                e.clear ();
                constexpr unsigned sizes[] = {1, 7, 15, 31, 32, 37, 64, 100, 128};
                unsigned n = sizes[rng () % 9];
                if (i < 2 || m == machine::pluck) n = 128;
                a.block.frames_count = b.block.frames_count = n;
                if (i == 0 && program >= machine::presetCount)
                {
                    e.param (id::machine, m);
                    for (unsigned j = id::dataA; j <= id::dataH; ++j) e.param (j, fraction ());
                    for (unsigned j = id::fmAAttack; j <= id::lfoDest; ++j)
                    {
                        clap_param_info info {};
                        assert (ref.params->get_info (ref.p, machine::paramIndex (j), &info));
                        double v = info.min_value + fraction () * (info.max_value - info.min_value);
                        e.param (j, (info.flags & CLAP_PARAM_IS_STEPPED) ? std::round (v) : v);
                    }
                }
                if (i == 0)
                    for (int j = 0; j < 10; ++j) e.note (m == machine::kit ? 36 + j : 24 + rng () % 65, j * 3, blocks * 16 + j);
                else if (i == 1)
                    for (int j = 0; j < 10; ++j) e.note (23 + rng () % 60, 1 + j * 4, blocks * 16 + j);
                else
                {
                    if (i % 19 == 2) e.midi (0, 0xb0, 64, (i & 1) ? 127 : 0);
                    if (i % 9 == 0)
                    {
                        const unsigned msb = rng () % 128;
                        e.midi (0, 0xe0, rng () % 128, msb);
                    }
                    if (i % 5 == 1) e.param (id::volume, fraction ());
                    if (i % 11 == 0) e.param (id::filterFreq, fraction ());
                    if (i % 13 == 0) e.param (id::filterType, rng () % 3);
                    if (i % 4 <= 1)
                    {
                        const double value = fraction ();
                        e.param (id::dataA + rng () % 8, value, i % 4 ? n / 3 : n / 2);
                    }
                    if (i % 8 == 3) e.note (rng () % 100, n - 1, blocks * 16);
                    if (i % 71 == 0) e.note (-1, n - 1, -1, CLAP_EVENT_NOTE_OFF, -1);
                }

                const unsigned fpscr = blocks % 13 == 0 ? (rng () % 4) << 22 : 0;
                auto process = [fpscr] (Client& c, Audio& audio) {
                    uint32_t saved;
                    asm volatile ("vmrs %0, fpscr" : "=r"(saved) : : "memory");
                    asm volatile ("vmsr fpscr, %0" : : "r"(fpscr) : "memory");
                    auto rc = c.p->process (c.p, &audio.block);
                    asm volatile ("vmsr fpscr, %0" : : "r"(saved) : "memory");
                    return rc;
                };
                original.count = candidate.count = 0;
                redraws = 0;
                const auto rc = process (ref, a);
                const unsigned requested = redraws;
                redraws = 0;
                const auto actual = process (test, b);
                assert (rc == actual && rc != CLAP_PROCESS_ERROR && requested == redraws);
                original.compare (candidate);
                reports += original.count;
                if (std::memcmp (a.left, b.left, n * sizeof (float)) || std::memcmp (a.right, b.right, n * sizeof (float)))
                {
                    std::fprintf (stderr, "Audio mismatch at %u Hz, program %u, block %u\n", rate, program, blocks);
                    return 1;
                }
                a.check ();
                b.check ();
                ++blocks;
                frames += n;
                if (blocks % 47 == 0)
                {
                    const unsigned count = left.draw (ref);
                    assert (count <= 16 && count == right.draw (test) && left.pixels == right.pixels &&
                            !std::memcmp (left.dirty, right.dirty, count * sizeof (left.dirty[0])));
                    ++images;
                    for (unsigned j = 0; j < machine::paramCount; ++j)
                    {
                        clap_param_info info {};
                        assert (ref.params->get_info (ref.p, j, &info));
                        assert (ref.value (info.id) == test.value (info.id));
                    }
                }
            }
        }
        for (auto p : {ref.p, test.p})
        {
            p->stop_processing (p);
            p->deactivate (p);
        }
    }
    assert (a.peak > .01 && reports > 0);
    std::printf ("PASS %u callbacks, %u stereo frames, %u panel draws with dirty rectangles, "
                 "%u parameter values and %u host reports\n", blocks, frames, images, images * machine::paramCount, reports);
}
