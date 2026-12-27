// ARM regression cases for the oscillator, sub-block coefficient caches and voice reuse.
#include "sp16_client.h"
#include "dsp.h"

namespace
{
uint32_t fpscr ()
{
    uint32_t value;
    asm volatile ("vmrs %0, fpscr" : "=r"(value));
    return value;
}

void setFpscr (uint32_t value)
{
    asm volatile ("vmsr fpscr, %0" : : "r"(value) : "memory");
}

void phaseSteps ()
{
    // Compare to the original int64 conversion across every binary32 exponent
    // in the defined input range, including either side of both shift boundaries.
    uint32_t random = 23;
    for (unsigned e = 0; e < 158; ++e)
        for (unsigned i = 0; i < 1024; ++i)
            for (unsigned sign = 0; sign < 2; ++sign)
            {
                random = 1664525u * random + 1013904223u;
                uint32_t fraction = i == 0 ? 0u : i == 1 ? 0x7fffffu : random & 0x7fffffu;
                uint32_t bits = (sign << 31) | (e << 23) | fraction;
                float x;
                std::memcpy (&x, &bits, 4);
                uint32_t expected = (uint32_t) (int64_t) (x * machine::dsp::cycle);
                assert (machine::dsp::turns (x) == expected);
                if (std::fabs (x) < 0.5f) assert (machine::dsp::smallTurns (x) == expected);
            }
}

uint64_t exercise (Client& c, unsigned rate, bool changeRounding, int fmEngine, int otherEngine)
{
    using namespace machine;
    const uint32_t saved = fpscr ();
    const auto* p = c.p;
    assert (p->activate (p, rate, 1, 128) && p->start_processing (p));
    Events e;
    Audio a (e);
    const Kind order[] = {fmTone, modal, gendy, pluck, organ, kit, fmTone, pluck, modal, gendy, organ};
    int nextId = 0;
    for (Kind kind : order)
    {
        for (unsigned i = 0; i < 32; ++i)
        {
            e.clear ();
            if (i == 0)
            {
                e.param (id::machine, kind);
                if (kind == fmTone)
                {
                    e.param (id::dataJ, fmEngine);
                    if (fmEngine == 0) e.param (id::dataC, ratioDef (2.0f)); // RATIO A's default when these hashes were made
                }
                else if (kind != kit)
                    e.param (id::dataJ, otherEngine);
                e.param (id::ampAttack, .26);
                e.param (id::ampDrive, .31);
                e.param (id::filterFreq, 1);
                e.param (id::filterEnv, 0);
                e.param (id::filterReso, 0);
                e.param (id::filterType, 0);
                if (kind == kit)
                    for (unsigned j = 0; j < kitSlots; ++j)
                    {
                        e.param (kitId (j, id::kitMachine), slotIndexOf (j % 2 ? pluck : modal));
                        e.param (kitId (j, id::kitDataJ), otherEngine);
                    }
            }
            // Isolate volume and cutoff from the other shared parameters across changes of rounding.
            if (i == 1 || i == 3) e.param (id::volume, .63, 1);
            if (i == 2 || i == 4) e.param (id::filterFreq, .88, 31);
            if (i == 6) e.param (id::filterFreq, 1);
            if (i == 7) e.param (id::filterType, 1); // same cutoff, out of bypass
            if (i == 8) e.param (id::filterType, 0);
            if (i == 0 || i == 5 || i == 9)
                for (int j = 0; j < 9; ++j)
                    e.note ((kind == kit ? 36 : 48) + j, j * 4, nextId++, CLAP_EVENT_NOTE_ON, j % 2);
            if (i == 10)
            {
                e.midi (0, 0xb0, 84, 54);
                e.note (72, 1, nextId++);
                e.param (id::dataC, .91, 31);
                e.param (id::dataF, .79, 32);
                e.param (id::dataH, .23, 33);
            }
            if (i == 11) e.midi (1, 0xe0, 70, 87);
            if (i == 12) e.midi (0, 0xe0, 0, 64);
            if (i == 14) e.param (id::lfoSpeed, .89);
            if (i == 16) e.param (id::lfoDepth, .55);
            if (i == 19) e.param (id::lfoDepth, 0);
            if (i == 21) e.note (-1, 31, -1, CLAP_EVENT_NOTE_OFF, -1);
            if (i == 24) e.note (-1, 33, -1, CLAP_EVENT_NOTE_CHOKE, -1);
            if (i == 29) p->reset (p);
            const uint32_t mode = changeRounding ? (i % 4) << 22 : 0;
            setFpscr ((saved & ~(3u << 22)) | mode);
            assert (p->process (p, &a.block) != CLAP_PROCESS_ERROR);
            assert ((fpscr () & (7u << 22)) == (mode | (saved & (1u << 24))));
            setFpscr (saved);
            a.check ();
        }
    }
    p->stop_processing (p);
    p->deactivate (p);
    assert (a.peak > .01);
    return a.hash;
}
} // namespace

int main (int argc, char** argv)
{
    assert (argc == 2);
    phaseSteps ();
    Client c (argv[1]);
    // Reuse the same instance across rates. The first four hashes come from the released SP-16 0.2.1-sp16.4 CLAP: every V1
    // must keep them. The fixed-rounding V2 results are from 0.2.7. With changing rounding, 0.2.8
    // refreshes filter coefficients and ramps the changes in FM TONE's DRIVE gains.
    static const struct { int fm, others; uint64_t hash[4]; } expected[] = {
        { 0, 0, { 0xb0a2f168a4a81f79ULL, 0x9f194b57dcd08c73ULL, 0x03524bbb2478b63dULL, 0x84b29e0263ae13f5ULL } },
        { 1, 0, { 0x3f902ef4ed9c7ed1ULL, 0x721dd2a54af36e97ULL, 0x53610d266f8d63afULL, 0x50b6b62c22aec641ULL } },
        { 1, 1, { 0x93df3c45ea4e1561ULL, 0xd3b587a93d05a471ULL, 0xb46e4e1424fb7853ULL, 0x81981ded5b0c98b5ULL } } };
    int wrong = 0;
    for (const auto& run : expected)
    {
        int index = 0;
        for (unsigned rate : {44100u, 96000u})
            for (bool change : {false, true})
            {
                const auto hash = exercise (c, rate, change, run.fm, run.others);
                if (hash == run.hash[index++]) continue;
                std::fprintf (stderr, "ARM voice regression at %u Hz, rounding changes %d, FM TONE V%d, the others V%d: %016llx\n", rate,
                              change, run.fm + 1, run.others + 1, (unsigned long long) hash);
                ++wrong;
            }
    }
    if (wrong != 0) return 1;
    std::puts ("PASS: ARM phase conversion, voice reuse, automation, rounding and rate changes");
}
