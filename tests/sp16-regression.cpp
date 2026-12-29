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

// A MIDI clock at the edit frame ends the FM lookahead without changing the
// sound. Compare that path with a full tick of cached automation.
uint64_t automatedChord (const char* path, bool clock)
{
    Client c (path);
    c.preset ("fm-keys");
    const auto* p = c.p;
    assert (p->activate (p, 44100, 1, 128) && p->start_processing (p));
    Events e;
    Audio a (e);
    for (unsigned b = 0; b < 96; ++b)
    {
        e.clear ();
        if (!b)
        {
            e.param (id::fmWidth, 0);
            e.param (id::fmChorus, 0);
            e.param (id::filterReso, .64);
            for (int j = 0; j < 8; ++j) e.note (48 + 2 * j, 0, 100 + j, CLAP_EVENT_NOTE_ON, 0, 1.0 - .05 * j);
        }
        if (b == 12) e.note (70, 0, 109);
        if (b == 30) e.note (-1, 0, -1, CLAP_EVENT_NOTE_OFF, -1);
        // Cross tick boundaries without an edit on frame 32. Retune a held
        // chord, bring the stereo returns in and out, then release mid-step.
        if (b == 48)
        {
            e.param (id::fmAEnd, 1);
            e.param (id::fmBEnd, 1);
            e.param (id::fmAMode, 1);
            e.param (id::fmBMode, 1);
            for (int j = 0; j < 8; ++j) e.note (41 + 2 * j, 0, 120 + j);
        }
        if (b == 56) e.param (id::fmALevel, .75);
        if (b == 60) e.param (id::fmWidth, .6);
        if (b == 65) e.param (id::fmChorus, .5);
        if (b == 69) e.param (id::fmWidth, 0);
        if (b == 74) e.param (id::fmChorus, 0);
        if (b == 76) e.param (id::fmBEnd, .2);
        a.block.frames_count = b == 20 ? 37 : b == 21 ? 91 : 64;
        constexpr unsigned strides[] = { 3, 7, 15, 1 };
        const unsigned stride = b < 48 ? 1 + b % 3 : strides[b % 4];
        for (unsigned t = b % 5 ? 0 : 33; t < a.block.frames_count; t += stride)
        {
            const auto param = b % 4 == 0 || (b % 4 == 1 && (t & 1)) ? id::filterFreq : id::volume;
            e.param (param, ((b * 7 + t) % 31) / 30., t);
            if (b == 79 && t == 17) e.note (-1, t, -1, CLAP_EVENT_NOTE_OFF, -1);
            if (clock) e.midi (t, 0xf8);
        }
        assert (p->process (p, &a.block) != CLAP_PROCESS_ERROR);
        a.check ();
    }
    assert (a.peak > .01);
    p->stop_processing (p);
    p->deactivate (p);
    return a.hash;
}

// A chord released between control ticks must sound identical through
// CLAP and the individual MIDI note-offs. Keep the same named note-ons.
uint64_t releaseChord (Client& c, unsigned frame, bool gated, bool midi)
{
    c.preset ("moving-bass");
    const auto* p = c.p;
    assert (p->activate (p, 44100, 1, 64) && p->start_processing (p));
    Events e;
    Audio a (e);
    for (unsigned block = 0; block < 96; ++block)
    {
        e.clear ();
        if (block == 0)
        {
            e.param (id::fmBMode, gated);
            for (int i = 0; i < 8; ++i) e.note (48 + 2 * i, 0, 10 + i);
        }
        auto off = [&] (int key, int channel = 0) {
            if (midi) e.midi (frame, 0x80 | channel, key);
            else e.note (key, frame, -1, CLAP_EVENT_NOTE_OFF, channel);
        };
        if (block == 24)
            for (int i = 0; i < 8; ++i)
            {
                if (midi) off (48 + 2 * i);
                else e.note (48 + 2 * i, frame, 10 + i, CLAP_EVENT_NOTE_OFF);
            }
        if (block == 48)
        {
            e.midi (0, 0xb0, 64, 127);
            for (int key : {31, 32, 63, 64, 95, 96, 127}) e.note (key, 0, key);
            e.note (63, 0, 200, CLAP_EVENT_NOTE_ON, 1);
        }
        if (block == 56)
        {
            for (int key : {31, 32, 63, 63, 64}) off (key);
            off (95, 1); // leave channel zero sounding
            if (!midi) e.note (96, frame, 201, CLAP_EVENT_NOTE_OFF); // wrong ID must have no effect
            off (127);
            e.midi (frame, 0xb0, 64, 0);
            e.note (64, frame, 202);
            off (64);
            off (63, 1);
        }
        if (block == 80) e.note (-1, frame, -1, CLAP_EVENT_NOTE_OFF, -1);
        assert (p->process (p, &a.block) != CLAP_PROCESS_ERROR);
        a.check ();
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
    assert (automatedChord (argv[1], false) == automatedChord (argv[1], true));
    Client c (argv[1]);
    // Reuse the same instance across rates. The first four hashes come from the released SP-16 0.2.1-sp16.4 CLAP: every V1
    // must keep them. The other eight runs use FM TONE V2's routing and B2 detune from 0.2.10.
    static const struct { int fm, others; uint64_t hash[4]; } expected[] = {
        { 0, 0, { 0xb0a2f168a4a81f79ULL, 0x9f194b57dcd08c73ULL, 0x03524bbb2478b63dULL, 0x84b29e0263ae13f5ULL } },
        { 1, 0, { 0x05ab7afd36b173c1ULL, 0x32f5c88d9de55265ULL, 0xb7e9ed833bedccb9ULL, 0x2e7c1a581a18b547ULL } },
        { 1, 1, { 0xa17cc16f92b4c811ULL, 0x4181f1ce502c40afULL, 0xd37ffaa487f684c5ULL, 0x07ff1b77c891d34bULL } } };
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
    for (unsigned frame : {1u, 7u, 31u, 32u, 53u, 63u})
        for (bool gated : {false, true})
            assert (releaseChord (c, frame, gated, false) == releaseChord (c, frame, gated, true));
    if (wrong != 0) return 1;
    std::puts ("PASS: ARM phase conversion, voice reuse, automation, rounding, rate changes and FM releases");
}
