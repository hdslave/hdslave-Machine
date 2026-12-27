// The drum machines' two later engines, for PUNCH KICK, SNARE, CLAP, HI-HAT, CYM/BELL and FM DRUM. MD is
// digital: a fixed click, hard clipping, square-wave metal in one steep band, every hit exact. AR is circuits:
// oscillators that are never quite the same twice, decays that come to an end, soft overdrive. Both are fitted to
// measurements of the two machines; the README lists the sources and how near they get. (V1, the first engine, is in
// engine.h.)
//
// A hit is worked out 32 frames at a time from its own first frame, four samples at once, and handed out as the host's
// blocks ask for it. So it is the same wherever it lands and however the blocks are cut. What knobs mean (filters,
// decays, steps) is kept per KIT slot and worked out again only when one of them moves: a repeated hit costs no more
// than a held one.
#pragma once

#include "fm.h"
#include "params.h"

namespace machine::drums
{
using namespace fm::simd;
constexpr uint32_t frames = 32, fast = 2 * frames;
constexpr float gone = 1.0e-4f; // -80 dB: nothing more to hear

// --- Four at once: what fm.h does not have --------------------------------------------------------------------------
#if defined(__ARM_NEON)
inline F less (F a, F b) { return vsubq_f32 (a, b); }
inline F size (F a) { return vabsq_f32 (a); }
inline F lowest (F a, F b) { return vminq_f32 (a, b); }
inline void first (float* p, F a) { vst1q_lane_f32 (p, a, 0); }
inline U steps (uint32_t from, uint32_t by)
{
    const uint32_t v[4] = { from, from + by, from + 2 * by, from + 3 * by };
    return vld1q_u32 (v);
}
// White noise, -1..1, from four generators side by side.
inline F noise (U& s)
{
    s = veorq_u32 (s, vshlq_n_u32 (s, 13));
    s = veorq_u32 (s, vshrq_n_u32 (s, 17));
    s = veorq_u32 (s, vshlq_n_u32 (s, 5));
    return halfTurns (s);
}
// Four phases from `at` (the same in all four), each `by` on from the one before; `at` ends past the last.
inline U walk (U& at, F by)
{
    const uint32x4_t inc = vreinterpretq_u32_s32 (vcvtq_s32_f32 (by)), none = vdupq_n_u32 (0);
    uint32x4_t v = vextq_u32 (none, inc, 3);
    v = vaddq_u32 (v, vextq_u32 (none, v, 3));
    v = vaddq_u32 (v, vextq_u32 (none, v, 2));
    v = vaddq_u32 (v, at);
    const uint32x4_t end = vaddq_u32 (v, inc);
    at = vdupq_lane_u32 (vget_high_u32 (end), 1);
    return v;
}
// A square wave from its phase, its edges rounded over the two samples round them (a polynomial band-limited step), so
// its partials do not fold back. `perStep`: 1 / the phase step; `wide`: how much of the turn it is high for, as `duty` has it.
inline F square (U p, F perStep, int32_t wide)
{
    const int32x4_t away = vsubq_s32 (vdupq_n_s32 (wide), vqabsq_s32 (vreinterpretq_s32_u32 (p)));
    const F x = clamp (vmulq_f32 (vcvtq_f32_s32 (away), perStep), all (-1.0f), all (1.0f));
    return vmulq_f32 (x, vsubq_f32 (all (2.0f), vabsq_f32 (x)));
}
// The filters' inputs: a sample and the last three outputs (one into the next), two and the first two, or one to all.
inline F chain (const float* x, F last) { return vld1q_lane_f32 (x, vextq_f32 (last, last, 3), 0); }
inline F pair (const float* x, F last) { return vcombine_f32 (vld1_f32 (x), vget_low_f32 (last)); }
inline void weave (float* p, F a, F b)
{
    const float32x4x2_t v = { { a, b } };
    vst2q_f32 (p, v);
}
// Four samples of four filters, by filter.
inline void unweave (const float* p, F* lane)
{
    const float32x4x4_t v = vld4q_f32 (p);
    lane[0] = v.val[0], lane[1] = v.val[1], lane[2] = v.val[2], lane[3] = v.val[3];
}
#else
inline F less (F a, F b) { return each<F> ([&] (int k) { return a.v[k] - b.v[k]; }); }
inline F size (F a) { return each<F> ([&] (int k) { return std::fabs (a.v[k]); }); }
inline F lowest (F a, F b) { return each<F> ([&] (int k) { return std::min (a.v[k], b.v[k]); }); }
inline void first (float* p, F a) { *p = a.v[0]; }
inline U steps (uint32_t from, uint32_t by) { return each<U> ([&] (int k) { return from + (uint32_t) k * by; }); }
inline F noise (U& s)
{
    for (uint32_t& x : s.v) x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    return halfTurns (s);
}
inline U walk (U& at, F by)
{
    U out;
    uint32_t p = at.v[0];
    for (int k = 0; k < 4; ++k) out.v[k] = p, p += (uint32_t) (int32_t) by.v[k];
    at = all (p);
    return out;
}
inline F square (U p, F perStep, int32_t wide)
{
    return each<F> ([&] (int k) {
        const int32_t s = (int32_t) p.v[k];
        const int32_t away = wide - (s < 0 ? (s == INT32_MIN ? INT32_MAX : -s) : s);
        const float x = std::min (std::max ((float) away * perStep.v[k], -1.0f), 1.0f);
        return x * (2.0f - std::fabs (x));
    });
}
inline F chain (const float* x, F last) { return { { *x, last.v[0], last.v[1], last.v[2] } }; }
inline F pair (const float* x, F last) { return { { x[0], x[1], last.v[0], last.v[1] } }; }
inline void weave (float* p, F a, F b) { for (int k = 0; k < 4; ++k) p[2 * k] = a.v[k], p[2 * k + 1] = b.v[k]; }
inline void unweave (const float* p, F* lane) { for (int j = 0; j < 4; ++j) lane[j] = each<F> ([&] (int k) { return p[4 * k + j]; }); }
#endif
constexpr int32_t duty (float share) { return (int32_t) (share * 2147483648.0f); }
inline F sineOf (U p) { return fm::sine (halfTurns (p)); }
inline F clip (F x) // dsp::softClip
{
    x = clamp (x, all (-3.0f), all (3.0f));
    const F x2 = mul (x, x);
    return mul (mul (x, add (all (27.0f), x2)), reciprocal (mulAdd (all (27.0f), all (9.0f), x2)));
}
// A decay with a shoulder: it stays up at first, then falls like the plain one. A plain one is at its loudest for no
// time at all, which is what makes a drum sound thin.
inline F shoulder (F e, float hold) { return mul (mul (e, all (1.0f + hold)), reciprocal (mulAdd (all (1.0f), all (hold), e))); }

// --- What the knobs come to -----------------------------------------------------------------------------------------
enum Pass : uint8_t { low, band, high };
struct Tuning
{
    float key[13] {};
    alignas (16) float fall[6][4] {}; // each decay's first four samples
    float fall4[6] {};                // and its step from four to the next
    float fallOne[2] {};              // the first two, a sample at a time
    alignas (16) float b0[4] {}, b1[4] {}, b2[4] {}, a1[4] {}, a2[4] {}; // four filters
    float inc[6] {}, perInc[6] {};    // phase steps and 1 / them
    int32_t wide[6] {};               // the squares' width
    float g[6] {};
    float rate = 0.0f;

    // From 1 to e^-1 in `seconds`.
    void decay (int k, float seconds, float at)
    {
        const float c = std::exp (-1.0f / (std::max (0.0001f, seconds) * at)), c2 = c * c;
        fall[k][0] = 1.0f, fall[k][1] = c, fall[k][2] = c2, fall[k][3] = c2 * c;
        fall4[k] = c2 * c2;
        if (k < 2) fallOne[k] = c;
    }
    // Two poles at `hz` with resonance `q`, `gain` at the top; `dry`: that much of what comes in, too.
    void filter (int k, Pass pass, float hz, float q, float gain, float dry = 0.0f)
    {
        const float w = std::tan (dsp::pi * std::min (std::max (hz, 10.0f), 0.42f * rate) / rate), w2 = w * w, r = w / q, a = 1.0f / (1.0f + r + w2);
        const float lows = pass == low ? gain * w2 : 0.0f, mids = pass == band ? gain * r : 0.0f, highs = pass == high ? gain : 0.0f;
        const float p1 = 2.0f * (w2 - 1.0f) * a, p2 = (1.0f - r + w2) * a;
        b0[k] = dry + (lows + mids + highs) * a, b1[k] = dry * p1 + 2.0f * (lows - highs) * a, b2[k] = dry * p2 + (lows - mids + highs) * a;
        a1[k] = -p1, a2[k] = -p2;
    }
    void step (int k, float hz)
    {
        inc[k] = std::max (1.0f, std::min (hz / rate, 0.45f) * dsp::cycle);
        perInc[k] = 1.0f / inc[k];
    }
};

// Where a hit has got to.
struct State
{
    alignas (16) float out[frames] {};
    alignas (16) uint32_t seeds[4] {};
    alignas (16) float z1[4] {}, z2[4] {}, last[4] {}; // the filters'
    float env[6] {};
    uint32_t ph[6] {};
    float back[8] {};           // FM DRUM's modulator, as far back as FDBK reads
    float even[8] {}, odd[12] {}; // the halfband filter's past
    uint32_t at = frames;       // how much of `out` has been handed out
    uint32_t t = 0, next = 0;
    int burst = 0;
    float offset = 0.0f;        // how far off the middle the overdrive sits
    float loose = 0.0f;         // AR: how far off this hit is, -1..1
    bool done = false, over = false; // its decays have ended; and so had they when `out` was begun

    void start (uint32_t seed)
    {
        *this = State {};
        for (float& e : env) e = 1.0f;
        for (uint32_t& s : seeds) s = (seed = seed * 1664525u + 1013904223u) | 1u;
        for (uint32_t& p : ph) p = seed = seed * 1664525u + 1013904223u;
        loose = (float) (int32_t) (seed * 1664525u + 1013904223u) * (1.0f / 2147483648.0f);
    }
};

// A decay, four samples at a time.
struct Fall
{
    F v, by;
    Fall (const State& s, const Tuning& t, int k) : v (mul (load (t.fall[k]), all (s.env[k]))), by (all (t.fall4[k])) {}
    F next()
    {
        const F now = v;
        v = mul (v, by);
        return now;
    }
};

// A decay that is not heard now, on by a sub-block: a part turned up later is then where it would have been.
inline void unheard (State& s, const Tuning& t, int k)
{
    static_assert (frames == 32);
    const float eight = t.fall4[k] * t.fall4[k], sixteen = eight * eight;
    s.env[k] *= sixteen * sixteen;
}

// The four filters over a sub-block: `Next` puts together each sample's four inputs.
template <int width, F (*Next) (const float*, F)>
inline void filters (State& s, const Tuning& t, const float* x, float* out)
{
    F z1 = load (s.z1), z2 = load (s.z2), y = load (s.last);
    const F b0 = load (t.b0), b1 = load (t.b1), b2 = load (t.b2), a1 = load (t.a1), a2 = load (t.a2);
    for (uint32_t i = 0; i < frames; ++i)
    {
        const F v = Next (x + width * i, y);
        y = mulAdd (z1, b0, v);
        z1 = mulAdd (mulAdd (z2, b1, v), a1, y);
        z2 = mulAdd (mul (b2, v), a2, y);
        store (out + 4 * i, y);
    }
    store (s.z1, z1), store (s.z2, z2), store (s.last, y);
}

// Square waves side by side, from their own phases.
template <int count>
inline void squares (State& s, const Tuning& t, float (*out)[frames])
{
    for (int k = 0; k < count; ++k)
    {
        const uint32_t inc = (uint32_t) t.inc[k];
        U p = steps (s.ph[k], inc);
        const U by = all (4 * inc);
        const F perStep = all (t.perInc[k]);
        for (uint32_t i = 0; i < frames; i += 4) store (out[k] + i, square (p, perStep, t.wide[k])), p = add (p, by);
        s.ph[k] += frames * inc;
    }
}

// The squares are under way when they are let through: without this, their first step into the filters is a click.
inline void openUp (State& s)
{
    if (s.t == 0)
        for (uint32_t i = 0; i < 16; ++i) s.out[i] *= (float) i * (1.0f / 16.0f);
}

// A level that holds at the top, then falls: `hold` is how far above the top it starts.
inline F gate (F e, float hold) { return lowest (all (1.0f), mul (e, all (1.0f + hold))); }
// A digital clip: straight to 0.75, a short knee, then flat at 1.
inline F hard (F x)
{
    const F c = clamp (x, all (-1.25f), all (1.25f)), over = less (c, clamp (c, all (-0.75f), all (0.75f)));
    return less (c, mul (over, size (over)));
}

// The first of four frames from `i` on, and the three after it.
inline F clock (const State& s, uint32_t i)
{
    alignas (16) static constexpr float on[4] { 0.0f, 1.0f, 2.0f, 3.0f };
    return add (all ((float) (s.t + i)), load (on));
}
inline void store4 (float* out, const float* x) { std::memcpy (out, x, frames * sizeof (float)); }
// Off the middle, a wave sits to one side of zero: what stays there is taken out, as a coupling capacitor does. `x` and
// its sum to `out`; Tuning's g[4] is how far it gets in a sub-block.
inline float coupling (float hz, float rate) { return std::min (1.0f, 2.0f * dsp::pi * hz * (float) frames / rate); }
inline void couple (State& s, const Tuning& t, const float* x, F sum)
{
    alignas (16) float part[4];
    store (part, sum);
    const float was = s.offset, mean = (part[0] + part[1] + part[2] + part[3]) * (1.0f / (float) frames);
    s.offset += t.g[4] * (mean - was);
    const float slope = (s.offset - was) * (1.0f / (float) frames);
    alignas (16) const float from[4] { was + slope, was + 2.0f * slope, was + 3.0f * slope, was + 4.0f * slope };
    F away = load (from);
    const F further = all (4.0f * slope);
    for (uint32_t i = 0; i < frames; i += 4) store (s.out + i, less (load (x + i), away)), away = add (away, further);
}

// The knobs as a hit reads them.
struct Knobs
{
    const float* v;    // in their units
    const float* knob; // 0..1
    float pitch;       // the bend and the pitch LFO, as a ratio
};

// The times below are to -40 dB (4.6 time constants), about where a hit is over to the ear.
constexpr float forty = 1.0f / 4.6051702f;

// ====================================================================================================================
// MD
namespace md
{
// Sine operators at fixed steps: the phases of four samples from `i` on.
struct Op
{
    U p, by;
    Op (const State& s, const Tuning& t, int k) : p (steps (s.ph[k], (uint32_t) t.inc[k])), by (all (4 * (uint32_t) t.inc[k])) {}
    U next()
    {
        const U now = p;
        p = add (p, by);
        return now;
    }
};
template <int count>
inline void advance (State& s, const Tuning& t) { for (int k = 0; k < count; ++k) s.ph[k] += frames * (uint32_t) t.inc[k]; }
// How far into the clipper DRIVE goes: the first fifth leaves the sound alone.
inline float clipping (float drive)
{
    const float d = std::max (0.0f, 1.25f * (drive - 0.2f));
    return 1.0f + 3.2f * d * d * d;
}

// --- PUNCH KICK -----------------------------------------------------------------------------------------------------
// First a click, always the same: most of a turn of a low sine that starts near its bottom, over in 5 ms. Only then, from
// nothing, the drum: a plain sine, SWEEP falling to TUNE over SWP TIME in Hz, and a level that falls from the start.
// CLICK squares the click off. DRIVE clips the sine before its level, so it stays as square while it dies away.
constexpr float clickEnds = 0.006f, kickOpens = 0.0214f; // (by the second it is all there)
inline void tuneKick (Tuning& t, const Knobs& k)
{
    t.step (0, k.v[0] * k.pitch);
    t.step (1, 137.0f);
    t.decay (0, std::max (0.005f, k.v[1]) * forty * 1.05f, t.rate);
    t.decay (1, std::max (0.0005f, k.v[3]), t.rate);
    t.decay (2, 0.0011f, t.rate);
    t.decay (3, 0.0045f + 0.03f * std::min (1.0f, k.v[1]), t.rate);
    t.decay (4, std::max (0.004f, 0.35f * k.v[1]) * forty, t.rate);
    const float drive = clipping (k.v[5]), harder = std::max (0.0f, k.v[4] - 0.35f) * (1.0f / 0.65f);
    t.g[0] = drive, t.g[1] = 0.78f / (0.8f + 0.2f * std::min (drive, 2.0f));
    t.g[2] = std::exp2 (k.v[2]) - 1.0f;
    t.g[3] = 1.0f + 9.0f * harder;
    t.g[4] = coupling (30.0f, t.rate);
    t.g[5] = std::min (1.0f, k.v[4] * (1.0f / 0.35f));
}
[[gnu::noinline]] inline void kick (State& s, const Tuning& t, const Knobs& k)
{
    const float click = k.v[4], bend = k.v[6], dirt = k.v[7], starts = clickEnds * t.g[5] * t.rate;
    if (s.t == 0) s.ph[0] = 0, s.ph[1] = 0xc1000000u;
    Fall amp (s, t, 0), ramp (s, t, 1), harm (s, t, 4);
    U at = all (s.ph[0]), seeds = load (s.seeds);
    const F inc = all (t.inc[0]), limit = all (0.45f * dsp::cycle), deep = all (t.g[2]), thump = all (30.0f * dsp::cycle / t.rate);
    const F in = all (t.g[0]), makeup = all (t.g[1]), one = all (1.0f), minus = all (-1.0f), none = all (0.0f), slower = all (-40.0f / t.rate);
    const bool opening = (float) s.t < kickOpens * t.rate;
    const F grows = all (1.0f / (0.0036f * t.rate)), before = all (-starts);
    alignas (16) float x[frames];
    F sum = none;
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F now = clock (s, i);
        // The thump: 30 Hz more, gone in a straight line by 25 ms.
        F by = mulAdd (mulAdd (inc, inc, mul (deep, ramp.next())), thump, clamp (mulAdd (one, now, slower), none, one));
        if (opening) by = mul (by, clamp (add (now, before), none, one));
        U p = walk (at, lowest (by, limit));
        const F h = harm.next();
        if (bend > 0.0f) p = add (p, fm::simd::phase (mul (sineOf (p), mulAdd (all (0.10f * bend * fm::phaseUnit), h, all (0.28f * bend * fm::phaseUnit)))));
        F y = mul (clamp (mul (sineOf (p), in), minus, one), makeup);
        if (opening) y = mul (y, clamp (mul (add (now, before), grows), none, one));
        store (x + i, y), sum = add (sum, y);
    }
    // A clipped wave droops to the middle, as through a capacitor. (DRIVE turned down: what the capacitor held runs out.)
    if (t.g[0] > 1.0f || std::fabs (s.offset) > gone) couple (s, t, x, sum);
    else store4 (s.out, x);
    for (uint32_t i = 0; i < frames; i += 4)
        store (s.out + i, mul (load (s.out + i), amp.next()));
    if (dirt > 0.0f && s.env[3] > gone)
    {
        Fall burst (s, t, 3);
        const F level = all (0.35f * dirt * (1.0f + dirt));
        for (uint32_t i = 0; i < frames; i += 4) store (s.out + i, mulAdd (load (s.out + i), mul (noise (seeds), burst.next()), level));
        first (&s.env[3], burst.v);
    }
    else unheard (s, t, 3);
    if (click > 0.0f && s.env[2] * 120.0f > gone)
    {
        Fall over (s, t, 2);
        Op turn (s, t, 1);
        const F harder = all (t.g[3]), level = all (0.95f * t.g[5]), edge = all (1.0f / (0.00029f * t.rate)), floor = all (-0.85f);
        for (uint32_t i = 0; i < frames; i += 4)
        {
            const F wave = clamp (mul (sineOf (turn.next()), harder), floor, one), up = lowest (mul (clock (s, i), edge), one);
            store (s.out + i, mulAdd (load (s.out + i), mul (wave, mul (up, gate (over.next(), 120.0f))), level));
        }
        s.ph[1] += frames * (uint32_t) t.inc[1];
        first (&s.env[2], over.v);
    }
    else unheard (s, t, 2);
    store (s.seeds, seeds);
    alignas (16) uint32_t p[4];
    store (p, at), s.ph[0] = p[0];
    first (&s.env[0], amp.v), first (&s.env[1], ramp.v), first (&s.env[4], harm.v);
    s.done = s.env[0] < gone && (dirt <= 0.0f || s.env[3] < gone) && (click <= 0.0f || s.env[2] * 120.0f < gone) && ! opening;
}

// --- SNARE ----------------------------------------------------------------------------------------------------------
// The head is one sine an octave over TUNE, bent a little as it is struck. The wires are not noise: a high sine beaten
// against noise, so there is a whistle in the hiss, swelling in after the hit. On top the snap, noise that holds for a
// moment and shuts. SNAPPY is all of the noise; FILTER moves the snap's band and the whistle, three times its Hz.
inline void tuneSnare (Tuning& t, const Knobs& k)
{
    const float tone = std::max (0.005f, k.v[1]), wires = std::max (0.005f, k.v[2]);
    t.step (0, 2.0f * k.v[0] * k.pitch), t.step (1, std::min (3.0f * k.v[5], 0.4f * t.rate));
    t.decay (0, 0.49f * tone, t.rate), t.decay (1, 0.23f * wires, t.rate);
    t.decay (2, 0.007f, t.rate), t.decay (3, 0.095f * wires, t.rate), t.decay (4, 0.004f, t.rate);
    t.filter (0, high, 0.55f * k.v[5], 0.55f, 1.0f);
    t.filter (1, low, 3.0f * k.v[5], 0.55f, 1.0f);
    t.filter (2, low, 1000.0f, 0.7f, 0.0f), t.filter (3, low, 1000.0f, 0.7f, 0.0f);
    const float drive = clipping (k.v[6]);
    t.g[0] = drive, t.g[1] = 0.95f / (0.8f + 0.2f * drive);
}
[[gnu::noinline]] inline void snare (State& s, const Tuning& t, const Knobs& k)
{
    if (s.t == 0) s.ph[0] = 0;
    const float snappy = k.v[3], body = k.v[4];
    alignas (16) float x[frames], bands[4 * frames];
    U seeds = load (s.seeds), at = all (s.ph[0]);
    for (uint32_t i = 0; i < frames; i += 4) store (x + i, noise (seeds));
    filters<1, chain> (s, t, x, bands);
    Fall ring (s, t, 0), wires (s, t, 1), bump (s, t, 2), snap (s, t, 3), swell (s, t, 4);
    Op whistle (s, t, 1);
    const F limit = all (0.45f * dsp::cycle), in = all (t.g[0]), makeup = all (t.g[1]), inc = all (t.inc[0]), one = all (1.0f);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F head = mul (sineOf (walk (at, lowest (mulAdd (inc, mul (inc, all (0.14f)), bump.next()), limit))), ring.next());
        F lane[4];
        unweave (bands + 4 * i, lane);
        const F hiss = mul (mul (sineOf (whistle.next()), mulAdd (all (0.17f), all (0.3f), lane[0])), mul (wires.next(), less (one, swell.next())));
        const F air = mulAdd (hiss, mul (lane[1], gate (snap.next(), 1.2f)), all (0.6f));
        store (s.out + i, mul (hard (mul (mulAdd (mul (head, all (1.35f * body)), air, all (2.4f * snappy * snappy)), in)), makeup));
    }
    advance<2> (s, t);
    store (s.seeds, seeds);
    alignas (16) uint32_t p[4];
    store (p, at), s.ph[0] = p[0];
    first (&s.env[0], ring.v), first (&s.env[1], wires.v), first (&s.env[2], bump.v), first (&s.env[3], snap.v), first (&s.env[4], swell.v);
    s.done = (s.env[0] < gone || body <= 0.0f) && (s.env[1] < gone || snappy <= 0.0f);
}

// --- CLAP -----------------------------------------------------------------------------------------------------------
// BURSTS of noise all as loud, SPREAD apart, but every third one an eighth late; each rings on into the next. ROOM is a
// narrow band at TONE that starts with the last hand.
inline void tuneClap (Tuning& t, const Knobs& k)
{
    const float apart = std::max (0.001f, k.v[1]), tail = std::max (0.01f, k.v[2]), tone = k.v[3] * k.pitch;
    t.decay (0, 0.55f * apart, t.rate);
    t.decay (1, 0.03f * tail + 0.35f * apart, t.rate);
    t.decay (2, 0.24f * tail, t.rate);
    t.g[0] = std::max (1.0f, apart * t.rate);
    t.filter (0, high, 0.45f * tone, 0.45f + 1.2f * k.v[4] * k.v[4], 1.0f);
    t.filter (1, band, 0.95f * tone, 4.0f, 1.0f);
    t.filter (2, low, 4.8f * tone, 0.45f + 0.4f * k.v[4], 1.0f);
    t.filter (3, low, 1.1f * tone, 0.55f, 1.0f);
}
[[gnu::noinline]] inline void clap (State& s, const Tuning& t, const Knobs& k)
{
    const int bursts = (int) k.v[0];
    const float room = k.v[5];
    alignas (16) float x[2 * frames], bands[4 * frames], hands[frames], far[frames];
    U seeds = load (s.seeds);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F n = noise (seeds);
        weave (x + 2 * i, n, n);
    }
    filters<2, pair> (s, t, x, bands);
    if (s.t == 0) s.burst = 0, s.env[0] = s.env[1] = s.env[2] = 0.0f;
    if (s.burst < bursts)
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (s.t + i >= s.next && s.burst < bursts)
            {
                const bool final = ++s.burst == bursts;
                s.env[0] = final ? 0.0f : 1.0f;
                if (final) s.env[1] = 1.0f, s.env[2] = 1.0f;
                s.next = (uint32_t) (t.g[0] * ((float) s.burst + (s.burst % 3 == 2 ? 0.125f : 0.0f)));
            }
            hands[i] = s.env[0] + s.env[1], far[i] = s.env[2];
            s.env[0] *= t.fallOne[0], s.env[1] *= t.fallOne[1], s.env[2] *= t.fall[2][1];
        }
    else
    {
        if (s.env[0] > 0.0f) s.env[1] = s.env[2] = s.env[0], s.env[0] = 0.0f; // BURSTS turned down: that was the last hand
        Fall tail (s, t, 1), end (s, t, 2);
        for (uint32_t i = 0; i < frames; i += 4) store (hands + i, tail.next()), store (far + i, end.next());
        first (&s.env[1], tail.v), first (&s.env[2], end.v);
    }
    const F wet = all (2.6f * room);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        F lane[4];
        unweave (bands + 4 * i, lane);
        store (s.out + i, hard (mulAdd (mul (mul (lane[2], load (hands + i)), all (1.5f)), mul (lane[3], load (far + i)), wet)));
    }
    store (s.seeds, seeds);
    s.done = s.burst >= bursts && s.env[1] < gone && (s.env[2] < gone || room <= 0.0f);
}

// --- HI-HAT ---------------------------------------------------------------------------------------------------------
// Five square waves and a narrow pulse, running on between hits, and noise, in one wide band from 3 kHz to a steep edge
// near 10. The level holds, then drops: longer than it seems and shut off, not faded. No stick.
inline constexpr float metals[6] = { 432.35f, 512.79f, 551.25f, 760.34f, 848.08f, 386.84f };
inline void metal (Tuning& t, float scale, float far)
{
    static constexpr float plain[6] = { 386.84f, 773.68f, 773.68f, 1160.52f, 1547.36f, 386.84f };
    for (int i = 0; i < 6; ++i) t.step (i, scale * (plain[i] + (metals[i] - plain[i]) * far)), t.wide[i] = duty (0.48f);
    t.wide[5] = duty (0.375f);
}
// Holds for 0.6 of its length, then falls 40 dB in the rest.
constexpr float held = 991.27472f; // e^6.9 - 1
inline void tuneHat (Tuning& t, const Knobs& k)
{
    metal (t, std::exp2 (k.v[1]) * k.pitch, std::min (1.0f, k.v[4] * (1.0f / 0.7f)));
    const bool open = k.v[0] >= 0.5f;
    t.decay (0, 0.4f * forty * (open ? 0.13f * std::pow (28.0f, k.knob[2]) : 0.024f * std::pow (26.0f, k.knob[2])), t.rate);
    const float shift = k.v[3] * (1.0f / 4355.6f);
    t.filter (0, high, 3435.0f * shift, 1.24f, 1.0f);
    t.filter (1, high, 880.0f * shift, 0.29f, 1.0f);
    t.filter (2, low, 9830.0f * std::sqrt (shift), std::max (0.5f, 3.15f - 1.6f * std::max (0.0f, shift - 1.0f)), 1.0f);
    t.filter (3, low, 17000.0f, 0.8f, 1.0f);
    t.g[0] = 0.165f * (1.0f - k.v[5]), t.g[1] = 0.5f * k.v[5];
}
[[gnu::noinline]] inline void hat (State& s, const Tuning& t, const Knobs&)
{
    alignas (16) float w[6][frames], x[frames], bands[4 * frames];
    squares<6> (s, t, w);
    U seeds = load (s.seeds);
    const F lines = all (t.g[0]), hiss = all (t.g[1]);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F sum = add (add (add (load (w[0] + i), load (w[1] + i)), add (load (w[2] + i), load (w[3] + i))), add (load (w[4] + i), load (w[5] + i)));
        store (x + i, mulAdd (mul (sum, lines), noise (seeds), hiss));
    }
    filters<1, chain> (s, t, x, bands);
    Fall ring (s, t, 0);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        F lane[4];
        unweave (bands + 4 * i, lane);
        store (s.out + i, hard (mul (lane[3], gate (ring.next(), held))));
    }
    openUp (s);
    store (s.seeds, seeds);
    first (&s.env[0], ring.v);
    s.done = s.env[0] * held < gone;
}

// --- CYM/BELL -------------------------------------------------------------------------------------------------------
// The cymbal: the hats' oscillators with nothing else on them, from 1 kHz up to twice FILTER, where RING is how sharp
// the band's edges are; over DECAY its top dies sooner than its body.
// The bell: a sine and a faint one over it clipped as one, so hollow and a little off, and a thinner one a semitone
// under them, which beats against the first and dies sooner.
inline void tuneCymbal (Tuning& t, const Knobs& k)
{
    const float scale = std::exp2 (k.v[1]) * k.pitch, ring = k.v[3];
    if (k.v[0] >= 0.5f)
    {
        const float hz = 1117.0f * scale, bright = std::min (2.0f, k.v[4] * (1.0f / 3464.1f));
        t.step (0, hz), t.step (1, 0.9409f * hz), t.step (2, 1.5685f * hz);
        const float length = 0.05f * std::pow (45.0f, k.knob[2]) * forty;
        t.decay (0, length, t.rate), t.decay (1, 0.75f * length, t.rate), t.decay (2, 0.0028f, t.rate);
        t.g[0] = 0.6f * ring, t.g[1] = 0.98f + 0.7f * ring * bright, t.g[2] = 0.05f + 0.16f * ring;
        return;
    }
    metal (t, scale, 1.0f);
    const float length = 0.2f * std::pow (23.0f, k.knob[2]) * forty;
    t.decay (0, length, t.rate), t.decay (1, 0.7f * length, t.rate), t.decay (2, 0.0035f, t.rate);
    const float shift = std::sqrt (k.v[4] * (1.0f / 3464.1f));
    t.filter (0, high, 1169.0f * shift, 0.8f + 1.6f * ring, 1.0f);
    t.filter (1, high, 850.0f * shift, 0.7f + 1.5f * ring, 1.0f);
    t.filter (2, low, 1.85f * k.v[4], 1.0f + 15.0f * ring * ring, 1.0f);
    t.filter (3, low, 1.3f * k.v[4], 0.5f, 1.0f);
}
[[gnu::noinline]] inline void cymbal (State& s, const Tuning& t, const Knobs& k)
{
    if (k.v[0] >= 0.5f)
    {
        if (s.t == 0) for (uint32_t& p : s.ph) p = 0;
        Op a (s, t, 0), b (s, t, 1), c (s, t, 2);
        Fall ring (s, t, 0), under (s, t, 1), knock (s, t, 2);
        for (uint32_t i = 0; i < frames; i += 4)
        {
            const F e = ring.next(), hit = knock.next();
            const F two = mulAdd (sineOf (a.next()), mul (sineOf (c.next()), all (t.g[2])), mulAdd (all (1.0f), all (3.0f), hit));
            const F y = mul (hard (mul (two, all (t.g[1]))), mulAdd (e, e, mul (hit, all (0.2f))));
            store (s.out + i, hard (mul (mulAdd (y, mul (sineOf (b.next()), under.next()), all (t.g[0])), all (0.5f))));
        }
        advance<3> (s, t);
        first (&s.env[0], ring.v), first (&s.env[1], under.v), first (&s.env[2], knock.v);
        s.done = s.env[0] < gone;
        return;
    }
    alignas (16) float w[6][frames], x[frames], bands[4 * frames];
    squares<6> (s, t, w);
    for (uint32_t i = 0; i < frames; i += 4)
        store (x + i, add (add (add (load (w[0] + i), load (w[1] + i)), add (load (w[2] + i), load (w[3] + i))), add (load (w[4] + i), load (w[5] + i))));
    filters<1, chain> (s, t, x, bands);
    Fall body (s, t, 0), shine (s, t, 1), hit (s, t, 2);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        F lane[4];
        unweave (bands + 4 * i, lane);
        const F struck = mulAdd (all (0.07f), all (0.06f), hit.next());
        store (s.out + i, hard (mul (mulAdd (mul (mul (lane[3], body.next()), all (0.75f)), lane[2], shine.next()), struck)));
    }
    openUp (s);
    first (&s.env[0], body.v), first (&s.env[1], shine.v), first (&s.env[2], hit.v);
    s.done = s.env[0] < gone;
}

// --- FM DRUM --------------------------------------------------------------------------------------------------------
// One sine sets another's speed, up to eight times PITCH either way and so backwards through zero as well: the depth is
// in Hz, so a low RATIO is wild and a high one only bright. Both start part of the way round, the first sample already
// up. SWEEP falls in Hz, FDBK turns the first on itself, and the level falls from the start. At twice the rate.
inline void tuneFm (Tuning& t, const Knobs& k)
{
    const float twiceRate = 2.0f * t.rate, hz = k.v[0] * k.pitch;
    t.step (0, 0.5f * hz), t.step (1, 0.5f * hz * k.v[1]);
    t.decay (0, std::max (0.005f, k.v[5]) * forty * 1.1f, twiceRate);
    t.decay (1, std::max (0.0005f, k.v[3]), twiceRate);
    t.decay (3, std::max (0.002f, k.v[4]) * forty * 1.3f, twiceRate);
    t.decay (5, std::max (0.005f, k.v[5]) * forty * 0.5f, t.rate);
    t.g[0] = std::min (7.94f * k.knob[2] * k.knob[2], 0.22f * twiceRate / std::max (1.0f, hz));
    t.g[1] = k.v[8] * (0.35f + 0.65f * k.v[8]) * 0.5f * fm::phaseUnit;
    t.g[2] = std::exp2 (k.v[6]) - 1.0f;
}
[[gnu::noinline]] inline void fmDrum (State& s, const Tuning& t, const Knobs& k)
{
    if (s.t == 0) s.ph[0] = s.ph[1] = 0x1c28f5c3u;
    alignas (16) float x[fast];
    Fall amp (s, t, 0), ramp (s, t, 1), index (s, t, 3);
    U at = all (s.ph[0]), at2 = all (s.ph[1]);
    const F inc = all (t.inc[0]), limit = all (0.45f * dsp::cycle), back0 = all (-0.45f * dsp::cycle), ratio = all (t.inc[1] * t.perInc[0]);
    const F sweep = all (t.g[2]), deep = all (t.g[0]), own = all (t.g[1] * 0.5f), one = all (1.0f);
    F back = load (s.back + 4), older = load (s.back);
    for (uint32_t i = 0; i < fast; i += 4)
    {
        const F by = lowest (mulAdd (inc, inc, mul (ramp.next(), sweep)), limit);
        U p = walk (at2, lowest (mul (by, ratio), limit));
        if (t.g[1] > 0.0f) p = add (p, fm::simd::phase (mul (add (back, onward<3> (older, back)), own)));
        const F m = sineOf (p);
        older = back, back = m;
        const F swung = clamp (mul (by, mulAdd (one, mul (m, index.next()), deep)), back0, limit);
        store (x + i, mul (sineOf (walk (at, swung)), mul (amp.next(), all (0.85f))));
    }
    store (s.back, older), store (s.back + 4, back);
    fm::halve (s, x, s.out, frames);
    if (k.v[7] > 0.0f)
    {
        U seeds = load (s.seeds);
        Fall air (s, t, 5);
        const F level = all (0.9f * k.v[7]);
        for (uint32_t i = 0; i < frames; i += 4) store (s.out + i, mulAdd (load (s.out + i), mul (noise (seeds), air.next()), level));
        store (s.seeds, seeds);
        first (&s.env[5], air.v);
    }
    else unheard (s, t, 5);
    alignas (16) uint32_t p[4];
    store (p, at), s.ph[0] = p[0];
    store (p, at2), s.ph[1] = p[0];
    first (&s.env[0], amp.v), first (&s.env[1], ramp.v), first (&s.env[3], index.v);
    s.done = s.env[0] < gone;
}
} // namespace md

// ====================================================================================================================
// AR
namespace ar
{
// A decay as a circuit makes it: it heads for a little below nothing, so it ends. `below` small: a tight finish. Large:
// nearly a straight line.
inline F ending (F e, float below) { return clamp (mulAdd (all (-below), e, all (1.0f + below)), all (0.0f), all (1.0f)); }
constexpr float drumEnds = 0.007f, hatEnds = 0.1246f;
inline bool ended (float e, float below) { return e * (1.0f + below) <= below; }

// --- PUNCH KICK -----------------------------------------------------------------------------------------------------
// An oscillator that is a triangle, a little uneven, with DRIVE at 0 and rounds off over the first fifth of DRIVE's way.
// Its pitch stays up at first, then drops to TUNE and settles in Hz, all in SWP TIME, and its level does the same over
// DECAY and ends. CLICK is the edge of the switch: a step that is gone in a millisecond, against the wave's first swing,
// with the pitch snapped up under both. The overdrive leans to one side, and is a little on even at 0.
inline void tuneKick (Tuning& t, const Knobs& k)
{
    t.step (0, k.v[0] * k.pitch);
    t.decay (0, std::max (0.005f, k.v[1]) * 0.22f, t.rate);
    t.decay (1, 1.1f * std::max (0.001f, k.v[3]), t.rate);
    t.decay (3, 0.0012f, t.rate);
    t.decay (4, std::max (0.004f, 0.3f * k.v[1]) * forty, t.rate);
    t.decay (5, 0.0044f, t.rate);
    t.filter (0, low, 1500.0f, 0.7f, 1.0f), t.filter (1, band, 420.0f, 0.6f, 1.0f);
    t.filter (2, low, 1500.0f, 0.7f, 0.0f), t.filter (3, low, 1500.0f, 0.7f, 0.0f);
    const float drive = k.v[5] * k.v[5];
    t.g[0] = 1.05f + 7.0f * drive, t.g[1] = 0.96f / (0.985f + 1.385f * drive * (2.0f - drive));
    t.g[2] = 0.3f * drive; // off the middle: even partials
    t.g[3] = t.g[2] * (27.0f + t.g[2] * t.g[2]) / (27.0f + 9.0f * t.g[2] * t.g[2]);
    t.g[4] = coupling (5.0f, t.rate);
    t.g[5] = std::exp2 (k.v[2]) - 1.0f;
}
[[gnu::noinline]] inline void kick (State& s, const Tuning& t, const Knobs& k)
{
    const float click = k.v[4], bend = k.v[6], dirt = k.v[7];
    Fall amp (s, t, 0), ramp (s, t, 1);
    if (s.t == 0) s.ph[0] = 0x7ae147aeu, s.ph[2] = 0; // the same punch every time
    alignas (16) float x[frames], rumble[4 * frames];
    U seeds = load (s.seeds), at = all (s.ph[0]), at3 = all (s.ph[2]);
    if (dirt > 0.0f)
    {
        for (uint32_t i = 0; i < frames; i += 4) store (x + i, noise (seeds));
        filters<1, chain> (s, t, x, rumble);
    }
    Fall fm (s, t, 4), snap (s, t, 5);
    const F inc = all (t.inc[0] * (1.0f + 0.003f * s.loose)), jump = all (4.0f * click * click), limit = all (0.45f * dsp::cycle), deep = all (t.g[5]);
    const float edges = 1.1f - 3.75f * std::min (k.v[5], 0.2f); // 1: a triangle, 0: a sine
    const F first1 = all (1.0f - 0.1333f * edges), third = all (-0.3556f * edges), fifth = all (0.64f * edges);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F up = mul (deep, mulAdd (shoulder (ramp.next(), 1.4f), snap.next(), jump));
        const F by = lowest (mulAdd (inc, inc, up), limit);
        U p = walk (at, by);
        const F f = fm.next();
        if (bend > 0.0f) p = add (p, fm::simd::phase (mul (mul (f, all (bend * 0.42f * fm::phaseUnit)), sineOf (walk (at3, lowest (mul (by, all (1.5f)), limit))))));
        const F a = ending (shoulder (amp.next(), 1.0f), drumEnds), y = sineOf (p), y2 = mul (y, y);
        F sum = mul (a, mulAdd (mulAdd (all (-0.04f), all (0.08f), y2), y, mulAdd (first1, y2, mulAdd (third, y2, fifth))));
        if (dirt > 0.0f)
        {
            F lane[4];
            unweave (rumble + 4 * i, lane);
            sum = mulAdd (sum, mul (mul (a, a), all (dirt * 1.5f)), add (lane[0], lane[1]));
        }
        store (x + i, sum);
    }
    if (click > 0.0f && s.env[3] > gone)
    {
        Fall tick (s, t, 3);
        for (uint32_t i = 0; i < frames; i += 4)
            store (x + i, mulAdd (load (x + i), tick.next(), all (2.0f * click)));
        first (&s.env[3], tick.v);
    }
    else unheard (s, t, 3);
    const F in = all (t.g[0]), makeup = all (t.g[1]), lean = all (t.g[2]), level = all (t.g[3]);
    F sum = all (0.0f);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F y = mul (less (clip (mulAdd (lean, load (x + i), in)), level), makeup);
        store (x + i, y), sum = add (sum, y);
    }
    couple (s, t, x, sum);
    store (s.seeds, seeds);
    alignas (16) uint32_t p[4];
    store (p, at), s.ph[0] = p[0];
    store (p, at3), s.ph[2] = p[0];
    first (&s.env[0], amp.v), first (&s.env[1], ramp.v), first (&s.env[4], fm.v), first (&s.env[5], snap.v);
    s.done = 2.0f * s.env[0] < drumEnds && (click <= 0.0f || s.env[3] < gone) && std::fabs (s.offset) < gone;
}

// --- SNARE ----------------------------------------------------------------------------------------------------------
// Two oscillators, at TUNE and a fifth over it, thrown up together and back in the first few milliseconds: that knock is
// most of the hit, with the edge of the switch on it. BODY is their level, and how far up they start and how much of the
// fifth there is with it; the fifth is gone long before TUNE, with its octave, has rung out. The noise is a separate,
// softer band round twice FILTER.
inline void tuneSnare (Tuning& t, const Knobs& k)
{
    const float tone = std::max (0.005f, k.v[1]), wires = std::max (0.005f, k.v[2]);
    t.step (0, k.v[0] * k.pitch), t.step (1, 1.5f * k.v[0] * k.pitch);
    t.decay (0, 0.33f * tone, t.rate), t.decay (1, 0.0012f, t.rate), t.decay (4, 0.0924f * tone, t.rate);
    t.decay (2, 0.21f * wires, t.rate), t.decay (3, 0.0007f, t.rate);
    t.filter (0, high, 0.9f * k.v[5], 0.35f, 1.0f);
    t.filter (1, low, 3.2f * k.v[5], 0.75f, 1.0f);
    t.filter (2, low, 1000.0f, 0.7f, 0.0f), t.filter (3, low, 1000.0f, 0.7f, 0.0f);
    const float drive = k.v[6] * k.v[6];
    t.g[0] = 1.1f + 7.0f * drive, t.g[1] = 0.98f / (1.0f + 1.6f * drive * (2.0f - drive));
    t.g[2] = 2.0f + 11.4f * k.v[4] * k.v[4], t.g[3] = 0.22f + 0.55f * k.v[4];
}
constexpr float snareEnds = 0.002f;
[[gnu::noinline]] inline void snare (State& s, const Tuning& t, const Knobs& k)
{
    if (s.t == 0) s.ph[0] = s.ph[1] = 0;
    const float snappy = k.v[3], body = k.v[4];
    alignas (16) float x[frames], bands[4 * frames];
    U seeds = load (s.seeds), at = all (s.ph[0]), at2 = all (s.ph[1]);
    for (uint32_t i = 0; i < frames; i += 4) store (x + i, noise (seeds));
    filters<1, chain> (s, t, x, bands);
    Fall ring (s, t, 0), throwUp (s, t, 1), wires (s, t, 2), edge (s, t, 3), over (s, t, 4);
    const F inc = all (t.inc[0] * (1.0f + 0.004f * s.loose)), inc2 = all (t.inc[1]), thrown = all (t.g[2]), fifth = all (t.g[3]), limit = all (0.45f * dsp::cycle);
    const F in = all (t.g[0]), makeup = all (t.g[1]);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F up = mulAdd (all (1.0f), thrown, throwUp.next());
        const F y = sineOf (walk (at, lowest (mul (inc, up), limit))), y2 = mul (y, y);
        // A sine, its third partial and, from the square, its second.
        const F shape = mulAdd (mulAdd (all (0.1f), all (-0.2f), y2), y, mulAdd (all (1.235f), all (-0.3f), y2));
        const F other = mul (mul (sineOf (walk (at2, lowest (mul (inc2, up), limit))), over.next()), fifth);
        const F head = mulAdd (mulAdd (other, shape, ending (ring.next(), snareEnds)), edge.next(), all (0.4f));
        F lane[4];
        unweave (bands + 4 * i, lane);
        const F air = mul (lane[1], ending (wires.next(), snareEnds));
        store (s.out + i, mul (clip (mul (mulAdd (mul (head, all (body * 1.3f)), air, all (snappy * snappy * 2.0f)), in)), makeup));
    }
    store (s.seeds, seeds);
    alignas (16) uint32_t p[4];
    store (p, at), s.ph[0] = p[0];
    store (p, at2), s.ph[1] = p[0];
    first (&s.env[0], ring.v), first (&s.env[1], throwUp.v), first (&s.env[2], wires.v), first (&s.env[3], edge.v), first (&s.env[4], over.v);
    s.done = (0.9f * s.env[0] < 0.8f * snareEnds || body <= 0.0f) && (s.env[2] < 0.9f * snareEnds || snappy <= 0.0f);
}

// --- CLAP -----------------------------------------------------------------------------------------------------------
// BURSTS of noise through a wide band at TONE, a little uneven in time and level as hands are, each louder than the one
// before. The last one keeps its level for a moment, then falls over DECAY and ends. ROOM is another noise, darker.
inline void tuneClap (Tuning& t, const Knobs& k)
{
    const float apart = std::max (0.001f, k.v[1]), tail = std::max (0.01f, k.v[2]), tone = k.v[3] * k.pitch;
    t.decay (0, 0.75f * apart, t.rate);
    t.decay (1, 0.217f * tail, t.rate);
    t.decay (2, (1.15f * tail + 0.07f) * forty, t.rate);
    t.decay (3, 0.0095f, t.rate);
    t.g[0] = apart * t.rate;
    t.filter (0, high, 0.72f * tone, 0.89f + 1.6f * k.v[4] * k.v[4], 1.0f);
    t.filter (1, band, 0.4f * tone, 0.69f, 1.0f);
    t.filter (2, low, 2.3f * tone, 0.3f + 0.5f * k.v[4], 1.0f);
    t.filter (3, low, 2.4f * tone, 0.6f, 1.0f);
}
[[gnu::noinline]] inline void clap (State& s, const Tuning& t, const Knobs& k)
{
    const int bursts = (int) k.v[0];
    const float room = k.v[5];
    alignas (16) float x[2 * frames], bands[4 * frames], hands[frames], far[frames];
    U seeds = load (s.seeds);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F a = noise (seeds);
        weave (x + 2 * i, a, noise (seeds));
    }
    filters<2, pair> (s, t, x, bands);
    if (s.t == 0) s.burst = 0, s.env[0] = s.env[1] = s.env[2] = s.env[3] = 0.0f;
    if (s.burst < bursts)
        for (uint32_t i = 0; i < frames; ++i)
        {
            if (s.t + i >= s.next && s.burst < bursts)
            {
                // Each hand up to a tenth early or late.
                const uint32_t chance = s.ph[s.burst % 6] * (uint32_t) (2 * s.burst + 1);
                const bool final = ++s.burst == bursts;
                const int left = bursts - s.burst;
                s.env[0] = final ? 0.0f : (left == 1 ? 0.61f : 0.36f) + 0.2f * (float) (chance >> 24) * (1.0f / 255.0f);
                if (final) s.env[1] = 1.0f, s.env[3] = 1.0f, s.env[2] = 1.0f;
                s.next += (uint32_t) std::max (1.0f, t.g[0] * (0.9f + 0.2f * (float) (chance >> 16 & 255u) * (1.0f / 255.0f)));
            }
            const float e = s.env[1] * 2.4f / (1.0f + 1.4f * s.env[1]);
            hands[i] = s.env[0] + s.env[3] + 0.6f * std::max (0.0f, e * (1.0f + drumEnds) - drumEnds), far[i] = s.env[2];
            s.env[0] *= t.fallOne[0], s.env[1] *= t.fallOne[1], s.env[3] *= t.fall[3][1], s.env[2] *= t.fall[2][1];
        }
    else
    {
        if (s.env[0] > 0.0f) s.env[1] = s.env[2] = s.env[0], s.env[0] = 0.0f; // BURSTS turned down: that was the last hand
        Fall gap (s, t, 0), tail (s, t, 1), end (s, t, 2), slap (s, t, 3);
        for (uint32_t i = 0; i < frames; i += 4)
            store (hands + i, mulAdd (add (gap.next(), slap.next()), ending (shoulder (tail.next(), 1.4f), drumEnds), all (0.6f))), store (far + i, end.next());
        first (&s.env[0], gap.v), first (&s.env[1], tail.v), first (&s.env[2], end.v), first (&s.env[3], slap.v);
    }
    const F wet = all (0.42f * room);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        F lane[4];
        unweave (bands + 4 * i, lane);
        store (s.out + i, clip (mulAdd (mul (mul (lane[2], load (hands + i)), all (2.4f)), mul (lane[3], load (far + i)), wet)));
    }
    store (s.seeds, seeds);
    s.done = s.burst >= bursts && 2.4f * s.env[1] < drumEnds && s.env[3] < gone && (s.env[2] < gone || room <= 0.0f);
}

// --- HI-HAT ---------------------------------------------------------------------------------------------------------
// Six square waves a cymbal's distances apart (METAL 0: harmonics), running on between hits, and a little noise, into
// one sharp ring at 1.6 times FILTER with everything under it falling away. The closed one is nearly all stick; the open
// one dies in a straight line rather than a tail.
inline constexpr float metals[6] = { 800.0f, 540.0f, 522.0f, 370.0f, 304.0f, 205.0f };
inline void metal (Tuning& t, float scale, float far)
{
    static constexpr float plain[6] = { 800.0f, 600.0f, 400.0f, 400.0f, 200.0f, 200.0f };
    for (int i = 0; i < 6; ++i) t.step (i, scale * (plain[i] + (metals[i] - plain[i]) * far)), t.wide[i] = duty (0.485f);
}
inline void tuneHat (Tuning& t, const Knobs& k)
{
    metal (t, std::exp2 (k.v[1]) * k.pitch, std::min (1.0f, k.v[4] * (1.0f / 0.7f)));
    const bool open = k.v[0] >= 0.5f;
    t.decay (0, (open ? 0.125f * std::pow (28.0f, k.knob[2]) : 0.031f * std::pow (25.0f, k.knob[2])) * (1.0f / 2.2f), t.rate);
    t.decay (1, open ? 0.0016f : 0.0028f, t.rate);
    const float shift = k.v[3] * (1.0f / 4355.6f);
    t.filter (0, high, 7080.0f * shift, (open ? 8.0f : 6.0f) / std::max (1.0f, shift * shift), 1.0f);
    t.filter (1, high, 317.0f * shift, 0.15f, 1.0f);
    t.filter (2, high, 10500.0f * std::sqrt (shift), 0.6f, open ? 1.7f : 3.6f, 1.0f);
    t.filter (3, low, 15500.0f, 0.8f, 1.0f);
    const float noisy = k.v[5] * k.v[5];
    t.g[0] = 0.16f * (1.0f - noisy), t.g[1] = 0.3f * noisy;
}
[[gnu::noinline]] inline void hat (State& s, const Tuning& t, const Knobs& k)
{
    alignas (16) float w[6][frames], x[frames], bands[4 * frames];
    squares<6> (s, t, w);
    U seeds = load (s.seeds);
    const F lines = all (t.g[0]), hiss = all (t.g[1]);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F sum = add (add (add (load (w[0] + i), load (w[1] + i)), add (load (w[2] + i), load (w[3] + i))), add (load (w[4] + i), load (w[5] + i)));
        store (x + i, mulAdd (mul (sum, lines), noise (seeds), hiss));
    }
    filters<1, chain> (s, t, x, bands);
    Fall ring (s, t, 0), stick (s, t, 1);
    const bool open = k.v[0] >= 0.5f;
    const F body = all (open ? 1.15f : 0.34f), front = all (open ? 0.3f : 1.5f);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        F lane[4];
        unweave (bands + 4 * i, lane);
        store (s.out + i, clip (mul (lane[3], mulAdd (mul (ending (ring.next(), hatEnds), body), stick.next(), front))));
    }
    openUp (s);
    store (s.seeds, seeds);
    first (&s.env[0], ring.v), first (&s.env[1], stick.v);
    s.done = ended (s.env[0], hatEnds) && s.env[1] < gone;
}

// --- CYM/BELL -------------------------------------------------------------------------------------------------------
// The cymbal: the same six squares through two bands, 3.2 and 6.9 kHz at FILTER's middle. The high one is the crash and
// goes first; the low one swells in behind it and rings over DECAY to an end. RING sharpens the low one, and past the
// middle beats the squares against each other.
// The cowbell: two squares, 540 and 800, through a band that lets the higher one through; a knock, then a long level
// tone that ends.
inline void tuneCymbal (Tuning& t, const Knobs& k)
{
    const float scale = std::exp2 (k.v[1]) * k.pitch;
    if (k.v[0] >= 0.5f)
    {
        t.step (0, 540.0f * scale), t.step (1, 800.0f * scale), t.wide[0] = duty (0.453f), t.wide[1] = duty (0.485f);
        t.decay (0, 0.0187f * std::pow (36.0f, k.knob[2]), t.rate);
        t.decay (1, 0.0047f, t.rate), t.decay (2, 0.0004f, t.rate);
        const float centre = std::min (0.25f * k.v[4], 4000.0f) * scale;
        t.filter (0, band, centre, 0.94f * std::pow (6.0f, k.v[3]), 0.9f * std::pow (2.6f, k.v[3]), 0.06f);
        t.filter (1, high, 1.4f * centre, 1.45f, 1.0f, 0.44f);
        t.filter (2, low, 1000.0f, 0.7f, 0.0f), t.filter (3, low, 1000.0f, 0.7f, 0.0f);
        return;
    }
    metal (t, scale, 1.0f);
    const float shift = k.v[4] * (1.0f / 3464.1016f), length = 0.16f * std::pow (25.0f, k.knob[2]);
    t.decay (0, 0.35f * length, t.rate), t.decay (1, 0.1f * length, t.rate), t.decay (2, 0.043f, t.rate);
    t.filter (0, band, 3200.0f * shift, 0.41f * std::pow (14.0f, k.v[3]), 1.0f);
    t.filter (1, high, 6950.0f * shift, 2.6f, 0.6f);
    t.filter (2, high, 1915.0f * shift, 1.0f, 1.0f);
    t.filter (3, high, 6650.0f * shift, 0.6f, 1.0f);
    const float beaten = std::max (0.0f, 2.0f * k.v[3] - 1.0f);
    t.g[0] = 0.3f * (1.0f - 0.7f * beaten), t.g[1] = 0.5f * beaten;
}
constexpr float cymbalEnds = 0.047f;
[[gnu::noinline]] inline void cymbal (State& s, const Tuning& t, const Knobs& k)
{
    alignas (16) float w[6][frames], x[2 * frames], bands[4 * frames];
    if (k.v[0] >= 0.5f)
    {
        squares<2> (s, t, w);
        for (uint32_t i = 0; i < frames; i += 4) store (x + i, mulAdd (load (w[1] + i), load (w[0] + i), all (1.1f)));
        filters<1, chain> (s, t, x, bands);
        Fall ring (s, t, 0), knock (s, t, 1), rise (s, t, 2);
        for (uint32_t i = 0; i < frames; i += 4)
        {
            F lane[4];
            unweave (bands + 4 * i, lane);
            const F e = mul (mulAdd (mul (ending (shoulder (ring.next(), 1.07f), drumEnds), all (0.31f)), knock.next(), all (0.91f)), less (all (1.0f), rise.next()));
            store (s.out + i, clip (mul (lane[1], e)));
        }
        first (&s.env[0], ring.v), first (&s.env[1], knock.v), first (&s.env[2], rise.v);
        s.done = 2.07f * s.env[0] < drumEnds && s.env[1] < gone;
        return;
    }
    squares<6> (s, t, w);
    const F plain = all (t.g[0]), product = all (t.g[1]);
    const bool beaten = t.g[1] > 0.0f;
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F a = load (w[0] + i), b = load (w[1] + i), c = load (w[2] + i), d = load (w[3] + i), e = load (w[4] + i), f = load (w[5] + i);
        F y = mul (add (add (add (a, b), add (c, d)), add (e, f)), plain);
        if (beaten) y = mulAdd (y, mulAdd (mulAdd (mul (a, f), b, e), c, d), product);
        weave (x + 2 * i, y, y);
    }
    filters<2, pair> (s, t, x, bands);
    Fall ring (s, t, 0), shine (s, t, 1), crash (s, t, 2);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        F lane[4];
        unweave (bands + 4 * i, lane);
        const F hit = crash.next();
        const F lows = mul (ending (ring.next(), cymbalEnds), mulAdd (all (0.8f), all (-0.8f), hit));
        const F highs = mulAdd (mul (shine.next(), all (1.7f)), hit, all (2.65f));
        store (s.out + i, mul (clip (mulAdd (mul (lane[2], lows), lane[3], highs)), all (0.65f)));
    }
    openUp (s);
    first (&s.env[0], ring.v), first (&s.env[1], shine.v), first (&s.env[2], crash.v);
    s.done = ended (s.env[0], cymbalEnds) && s.env[1] < gone && s.env[2] < gone;
}

// --- FM DRUM --------------------------------------------------------------------------------------------------------
// One oscillator, a square with round shoulders, sets the other's speed, in Hz: a long way up, but down only to a slow
// crawl backwards. So a deep INDEX lifts the pitch too, and between its swings the drum all but stands still. Both start
// some five times too fast and are where they belong in ten milliseconds: the crack of the hit. FDBK bends the first with
// itself, and the sum goes through an overdrive that leans. At twice the rate.
// SWEEP makes the difference between the two drums this can be. At 0 it is a snare: its level falls from the start, into
// more of the overdrive. From a third up it is a kick: it holds, then falls, cleaner, and its index settles to a little,
// not to nothing. SWEEP itself falls in Hz, and takes the first oscillator only a little over half as far.
inline void tuneFm (Tuning& t, const Knobs& k)
{
    const float twiceRate = 2.0f * t.rate, sweepTime = std::max (0.0005f, k.v[3]), hz = k.v[0] * k.pitch, ratio = k.v[1];
    t.step (0, 0.5f * hz), t.step (1, 0.5f * hz * ratio);
    t.decay (0, std::max (0.005f, k.v[5]) * forty * 1.15f, twiceRate);
    t.decay (1, 0.93f * sweepTime, twiceRate);
    t.decay (2, 0.0044f, twiceRate);
    t.decay (3, std::max (0.002f, k.v[4]) * forty * 2.1f, twiceRate);
    t.decay (5, std::max (0.005f, k.v[5]) * forty * 1.24f, t.rate);
    // The same INDEX as deep at any RATIO, up to a swing of 12 times the pitch; and no further than the doubled rate carries.
    const float swing = std::min (k.knob[2] * k.knob[2] * 9.0f * std::max (0.5f, ratio), 12.0f);
    t.g[0] = std::min (swing, 0.25f * twiceRate / std::max (1.0f, hz));
    t.g[1] = k.v[8] * (0.35f + 0.65f * k.v[8]) * 0.4f * fm::phaseUnit;
    t.g[5] = std::min (1.0f, 3.0f * k.knob[6]); // how much of a kick it is
    t.g[2] = 2.35f - 1.25f * t.g[5], t.g[3] = 0.6f + 0.19f * t.g[5];
    // NOISE is a broad hump, highest at 5 kHz.
    t.filter (0, high, 1100.0f, 0.4f, 1.0f), t.filter (1, low, 7000.0f, 1.0f, 1.0f);
    t.filter (2, low, 1000.0f, 0.7f, 0.0f), t.filter (3, low, 1000.0f, 0.7f, 0.0f);
    t.g[4] = coupling (5.0f, t.rate);
}
[[gnu::noinline]] inline void fmHit (State& s, const Tuning& t, const Knobs& k)
{
    if (s.t == 0) s.ph[0] = 0x1999999au, s.ph[1] = (uint32_t) (0.4f * dsp::cycle * t.g[5]);
    alignas (16) float x[fast];
    Fall amp (s, t, 0), ramp (s, t, 1), crack (s, t, 2), index (s, t, 3);
    U at = all (s.ph[0]), at2 = all (s.ph[1]);
    const float kicks = t.g[5];
    const F inc = all (t.inc[0] * (1.0f + 0.003f * s.loose)), limit = all (0.45f * dsp::cycle), crawl = all (-0.8f * t.inc[0]), inc2 = all (t.inc[1] * (1.0f - 0.004f * s.loose));
    const F sweep = all (std::exp2 (k.v[6]) - 1.0f), deep = all ((1.0f - 0.2f * kicks) * t.g[0]), settled = all (0.2f * kicks * t.g[0]), own = all (t.g[1] * 0.5f);
    F back = load (s.back + 4), older = load (s.back);
    for (uint32_t i = 0; i < fast; i += 4)
    {
        const F up = mul (ramp.next(), sweep), jolt = crack.next(), by = lowest (mulAdd (inc, inc, mulAdd (up, jolt, all (4.8f))), limit);
        U p = walk (at2, lowest (mulAdd (inc2, inc2, mulAdd (mul (up, all (0.6f)), jolt, all (4.2f))), limit));
        if (t.g[1] > 0.0f) p = add (p, fm::simd::phase (mul (add (back, onward<3> (older, back)), own)));
        F m = sineOf (p);
        const F m2 = mul (m, m);
        m = mul (m, mulAdd (all (1.992f), m2, mulAdd (all (-1.63f), m2, all (0.666f))));
        older = back, back = m;
        const F y = sineOf (walk (at, clamp (mulAdd (by, mul (m, inc), mulAdd (settled, index.next(), deep)), crawl, limit)));
        store (x + i, mul (mul (y, mulAdd (all (0.85f), all (0.2f), mul (y, y))), ending (shoulder (amp.next(), 1.3f * kicks), drumEnds)));
    }
    store (s.back, older), store (s.back + 4, back);
    fm::halve (s, x, s.out, frames);
    if (k.v[7] > 0.0f)
    {
        U seeds = load (s.seeds);
        Fall air (s, t, 5);
        const F level = all (1.4f * k.v[7]);
        alignas (16) float white[frames], bands[4 * frames];
        for (uint32_t i = 0; i < frames; i += 4) store (white + i, noise (seeds));
        filters<1, chain> (s, t, white, bands);
        for (uint32_t i = 0; i < frames; i += 4)
        {
            F lane[4];
            unweave (bands + 4 * i, lane);
            store (s.out + i, mulAdd (load (s.out + i), mul (lane[1], air.next()), level));
        }
        store (s.seeds, seeds);
        first (&s.env[5], air.v);
    }
    else unheard (s, t, 5);
    const F in = all (t.g[2]), makeup = all (t.g[3]), lean = all (0.22f + 0.13f * kicks), level = all (dsp::softClip (0.22f + 0.13f * kicks));
    F sum = all (0.0f);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F y = mul (less (clip (mulAdd (lean, load (s.out + i), in)), level), makeup);
        store (x + i, y), sum = add (sum, y);
    }
    couple (s, t, x, sum);
    alignas (16) uint32_t p[4];
    store (p, at), s.ph[0] = p[0];
    store (p, at2), s.ph[1] = p[0];
    first (&s.env[0], amp.v), first (&s.env[1], ramp.v), first (&s.env[2], crack.v), first (&s.env[3], index.v);
    s.done = (1.0f + 1.3f * kicks) * s.env[0] < drumEnds && std::fabs (s.offset) < gone;
}

// Keep the extra tail check outside the oscillator loop's function. Folding it
// into fmHit changes multiply-add rounding on the MPC even with NOISE at zero.
inline void fmDrum (State& s, const Tuning& t, const Knobs& k)
{
    fmHit (s, t, k);
    if (s.done && 1.4f * k.v[7] * s.env[5] >= gone) s.done = false;
}
} // namespace ar

// --- One voice ------------------------------------------------------------------------------------------------------
enum Engine : uint8_t { v1, mdEngine, arEngine }; // ENGINE's choices

// The next `n` frames of a hit; true when it is over.
inline bool render (State& s, Tuning& t, uint8_t engine, uint8_t kind, const Knobs& k, float rate, float* out, uint32_t n)
{
    using Tune = void (*) (Tuning&, const Knobs&);
    using Play = void (*) (State&, const Tuning&, const Knobs&);
    static constexpr struct { Tune tune; Play play; } drums[2][6] = {
        { { md::tuneKick, md::kick }, { md::tuneSnare, md::snare }, { md::tuneClap, md::clap },
          { md::tuneHat, md::hat }, { md::tuneCymbal, md::cymbal }, { md::tuneFm, md::fmDrum } },
        { { ar::tuneKick, ar::kick }, { ar::tuneSnare, ar::snare }, { ar::tuneClap, ar::clap },
          { ar::tuneHat, ar::hat }, { ar::tuneCymbal, ar::cymbal }, { ar::tuneFm, ar::fmDrum } },
    };
    const auto& drum = drums[engine == mdEngine ? 0 : 1][kind - bd];
    for (uint32_t i = 0; i < n;)
    {
        if (s.at == frames)
        {
            float key[13];
            key[0] = k.pitch, key[1] = rate;
            std::memcpy (key + 2, k.knob, 9 * sizeof (float)); // Data A-I
            key[11] = (float) kind, key[12] = (float) engine;
            if (std::memcmp (key, t.key, sizeof (key)) != 0)
            {
                std::memcpy (t.key, key, sizeof (key));
                t.rate = rate;
                drum.tune (t, k);
            }
            s.over = s.done;
            drum.play (s, t, k);
            s.t += frames;
            s.at = 0;
        }
        const uint32_t m = std::min (n - i, frames - s.at);
        std::memcpy (out + i, s.out + s.at, m * sizeof (float));
        s.at += m, i += m;
    }
    return s.over;
}
} // namespace machine::drums
