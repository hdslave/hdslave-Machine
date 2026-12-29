// Run one workload per process. The TCG plug-in counts only the calls between the two markers.
#include "sp16_client.h"

extern "C" __attribute__ ((noinline, used)) void bench_begin ()
{
    asm volatile ("nop" ::: "memory");
}
extern "C" __attribute__ ((noinline, used)) void bench_end ()
{
    asm volatile ("nop\nnop" ::: "memory");
}
int main (int argc, char** argv)
{
    assert (argc == 3);
    // 101-108 and 201-208 are 1-8 with the drums on MD and on AR, 207-217 RAW TONE to RESO KICK on V2, 307-317 on V1.
    const int number = atoi (argv[2]), engine = number / 100, mode = number % 100;
    const double chosen = engine == 1 ? .5 : engine == 2 ? 1. : 0.;
    // 0-17 are machine indices, 18 is idle, 19 is FM Keys. 20-33 cover busy
    // chords, automation and clock. 40-55 and 70-85 split ORGAN and FM respectively.
    const bool organ = mode >= 40 && mode < 60;
    const bool splits = (organ || mode >= 70) && mode % 10 < 6;
    const bool busy = (mode >= 20 && mode < 34) || mode >= 70;
    const bool replace = (mode >= 22 && mode <= 24) || (mode >= 46 && mode <= 48) || (mode >= 34 && mode <= 36);

    Client c (argv[1]);
    auto* p = c.p;
    Events e;
    Audio a (e);
    int kind = mode < 18    ? mode
               : organ      ? machine::organ
               : mode == 34 ? machine::pluck
               : mode == 35 ? machine::modal
               : mode == 36 ? machine::gendy
                            : machine::fmTone;
    if (mode == 19) c.preset ("fm-keys");
    if (mode == 21 || (mode >= 25 && mode <= 33)) c.open ();
    assert (p->activate (p, 44100, 1, 128) && p->start_processing (p));
    double level = c.value (id::volume);
    int keys = mode == 18 || mode == 33 ? 0 : mode == 19 ? 3 : 8;
#ifdef BENCH_RETRIGGER
    // Short initial hits such as the closed hi-hat can die before the
    // measurement window. Strike again after warmup in the drum suite.
    assert (machine::drum (kind) || kind == machine::kit);
    if (kind != machine::kit) keys = 1;
#endif
    const int intervals[] = {0, 4, 7, 11, 14, 17, 21, 24};
    auto chord = [&] (int root, int t, int off) {
        for (int j = 0; j < keys; j++)
            e.note (kind == machine::kit ? 36 + j : root + intervals[j], t, off + j);
    };
#ifdef BENCH_SWEEP
    constexpr bool sweep = true;
#else
    constexpr bool sweep = false;
#endif
    const int spacing[] = {1, 2, 3, 4, 7, 15};
    for (int b = 0; b <= 192; b++)
    {
        e.clear ();
        if (!b)
        {
            if (kind) e.param (id::machine, kind);
            if (engine && kind != machine::kit) e.param (machine::dataId (machine::engineOf (uint8_t (kind))), chosen);
            if (engine && kind == machine::kit)
                for (uint32_t slot = 0; slot < machine::kitSlots; slot++) e.param (machine::kitDataId (slot, 9), chosen);
            if (busy)
            {
                e.param (id::dataA, 0);
                e.param (id::fmALevel, .8);
                e.param (id::fmBLevel, .8);
                e.param (id::fmAEnd, 1);
                e.param (id::fmBEnd, 1);
                e.param (id::dataE, .9);
                e.param (id::dataG, .6);
                e.param (id::dataH, .5);
                e.param (id::filterReso, .8);
                e.param (id::filterFreq, .6);
                e.param (id::filterEnv, .5);
                e.param (id::lfoDest, 1);
                e.param (id::lfoDepth, .7);
                e.param (id::lfoSpeed, .7);
                e.param (id::ampDrive, .5);
            }
            if (mode == 37)
            {
                // Stagger the attacks with an envelope above the filter bypass threshold.
                e.param (id::filterFreq, 1);
                e.param (id::filterEnv, .8);
                e.param (id::filterAttack, .6);
                for (int j = 0; j < keys; j++)
                    e.note (48 + intervals[j], j * 7, j);
            }
            else
                chord (48, 0, 0);
        }
        if (sweep ? b >= 48 : b == 128)
        {
#ifdef BENCH_RETRIGGER
            chord (48, 0, 8);
#endif
            if (replace)
            {
                chord (50, mode == 24 || mode == 48 ? 7 : 0, 8);
                if (mode == 23 || mode == 47) chord (53, 12, 16);
            }
            if (splits)
            {
                // Move the base level between blocks as well as within each block.
                const double base = sweep ? level - .01 * (b % 12) : level;
                for (unsigned i = 0; i < 64; i += spacing[mode % 10])
                    e.param (id::volume,
                             base + (((mode >= 50 && mode < 56) || mode >= 80) && (i / spacing[mode % 10]) % 2 ? .01 : 0.), i);
            }
            if (sweep && mode >= 86 && mode <= 89)
                for (unsigned i = mode == 88 ? 33 : 0; i < 64; i += mode == 89 ? 3 : 1)
                {
                    if (mode == 87 && (i & 1)) e.param (id::volume, .71 + .01 * ((i + b) % 5), i);
                    else e.param (id::filterFreq, .35 + .48 * ((i + 7 * b) % 64) / 64., i);
                }
            if (mode == 49)
                for (unsigned i = 0; i < 64; i++)
                    e.midi (i, 0xf8);
        }
        if (mode == 25) e.param (id::volume, level - .20 * (b % 16) / 16.);
        if (mode == 26) e.param (id::filterFreq, .2 + .55 * (b % 32) / 32.);
        if (mode == 27 && b % 8 == 0) e.param (id::volume, level - .20 * ((b / 8) % 13) / 13.);
        if (mode == 28 && b > 0 && b % 16 == 0)
        {
            chord (44 + ((b / 16) % 9), 0, b * 16);
            if (b % 32 == 0) chord (46 + ((b / 16) % 9), 12, b * 16 + 8);
        }
        if (mode == 29 && b == 128) chord (50, 0, 8);
        if (mode == 31) e.param (id::volume, level);
        if (mode == 32 || mode == 33) e.midi (0, 0xf8);
        if (b >= 48) bench_begin ();
        auto rc = p->process (p, &a.block);
        if (b >= 48) bench_end ();
        assert (rc != CLAP_PROCESS_ERROR);
#ifdef BENCH_RETRIGGER
        if (b == 128)
            assert (std::any_of (a.left, a.left + a.block.frames_count, [] (float x) { return x != 0.f; }));
#endif
        a.check ();
    }
    printf ("result mode=%d hash=%016llx peak=%.8f redraws=%u\n", number, (unsigned long long)a.hash, a.peak, redraws);
    p->stop_processing (p);
    p->deactivate (p);
}
