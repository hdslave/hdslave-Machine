// The second engine (ENGINE V2) of the machines on the note, TERRAIN to ORGAN, and of RAW TONE. The first is in
// engine.h and stays as it was.
//
// What V2 changes on all of them: a period starts where it starts, not on the next sample; the waves that bend, fold
// or break off run at twice the host's rate and give way before they would fold back past hearing; and what moves,
// moves in a line across 32 frames, never in steps. What it adds to each is said at that machine.
//
// As in drums.h, a voice is worked out 32 frames at a time from its own first frame, four samples at once, and handed
// out as the host's blocks ask for it: it is the same wherever it lands and however the blocks are cut.
#pragma once

#include "drums.h"

namespace machine::tones
{
using namespace fm::simd;
namespace simd = fm::simd;
using drums::less, drums::size, drums::steps, drums::walk, drums::shoulder;
constexpr uint32_t frames = 32, fast = 2 * frames, quarter = 0x40000000u;
constexpr float gone = 1.0e-4f; // -80 dB

// --- Four at once: what fm.h and drums.h do not have ----------------------------------------------------------------
#if defined(__ARM_NEON)
inline F turnOf (U p) { return vcvtq_n_f32_u32 (p, 32); } // a phase as 0..1 of a turn
inline F lowest (F a, F b) { return vminq_f32 (a, b); }
inline F highest (F a, F b) { return vmaxq_f32 (a, b); }
// The square root of what is above 0.
inline F root (F x)
{
    F r = vrsqrteq_f32 (x);
    r = vmulq_f32 (r, vrsqrtsq_f32 (vmulq_f32 (x, r), r));
    r = vmulq_f32 (r, vrsqrtsq_f32 (vmulq_f32 (x, r), r));
    return vmulq_f32 (x, r);
}
// a + b * c[k]
template <int k> F mulAddLane (F a, F b, F c)
{
    if constexpr (k < 2) return vmlaq_lane_f32 (a, b, vget_low_f32 (c), k);
    else return vmlaq_lane_f32 (a, b, vget_high_f32 (c), k - 2);
}
inline F lastOf (F a) { return vdupq_lane_f32 (vget_high_f32 (a), 1); }
inline float lastOne (F a) { return vgetq_lane_f32 (a, 3); }
inline float sumOf (F a)
{
    const float32x2_t b = vadd_f32 (vget_low_f32 (a), vget_high_f32 (a));
    return vget_lane_f32 (vpadd_f32 (b, b), 0);
}
// 2^n of a float, n the whole number nearest x.
inline F raise (F p, F x)
{
    const int32x4_t n = vsubq_s32 (vcvtq_s32_f32 (vaddq_f32 (x, vdupq_n_f32 (128.5f))), vdupq_n_s32 (128));
    return vreinterpretq_f32_s32 (vaddq_s32 (vreinterpretq_s32_f32 (p), vshlq_n_s32 (n, 23)));
}
inline F nearest (F x) { return vsubq_f32 (vcvtq_f32_s32 (vcvtq_s32_f32 (vaddq_f32 (x, vdupq_n_f32 (128.5f)))), vdupq_n_f32 (128.0f)); }
#else
inline F turnOf (U p) { return each<F> ([&] (int k) { return (float) p.v[k] * (1.0f / dsp::cycle); }); }
inline F lowest (F a, F b) { return each<F> ([&] (int k) { return std::min (a.v[k], b.v[k]); }); }
inline F highest (F a, F b) { return each<F> ([&] (int k) { return std::max (a.v[k], b.v[k]); }); }
inline F root (F x) { return each<F> ([&] (int k) { return std::sqrt (x.v[k]); }); }
template <int j> F mulAddLane (F a, F b, F c) { return each<F> ([&] (int k) { return a.v[k] + b.v[k] * c.v[j]; }); }
inline F lastOf (F a) { return all (a.v[3]); }
inline float lastOne (F a) { return a.v[3]; }
inline float sumOf (F a) { return (a.v[0] + a.v[2]) + (a.v[1] + a.v[3]); }
inline F nearest (F x) { return each<F> ([&] (int k) { return (float) (int32_t) (x.v[k] + 128.5f) - 128.0f; }); }
inline F raise (F p, F x)
{
    return each<F> ([&] (int k) {
        int32_t bits;
        std::memcpy (&bits, &p.v[k], 4);
        bits += ((int32_t) (x.v[k] + 128.5f) - 128) << 23;
        float out;
        std::memcpy (&out, &bits, 4);
        return out;
    });
}
#endif
// 2^x for x above -125, within 3e-6 of itself, and 1 exactly at 0.
inline F power (F x)
{
    const F f = less (x, nearest (x));
    F p = mulAdd (all (9.61812911e-3f), all (1.33335581e-3f), f);
    p = mulAdd (all (5.55041087e-2f), p, f);
    p = mulAdd (all (0.240226507f), p, f);
    p = mulAdd (all (0.693147181f), p, f);
    p = mulAdd (all (1.0f), p, f);
    return raise (p, x);
}
inline float power (float x) { return std::exp2 (x); }
// What is left after a sample of a fall as long as this: e^-x by series, x never over 0.01.
inline float slowFall (float seconds, float rate)
{
    const float x = 1.0f / (seconds * rate);
    return 1.0f - x * (1.0f - x * (0.5f - x * (1.0f / 6.0f)));
}
inline F sineAt (U p) { return fm::sine (halfTurns (p)); }                                    // from a phase
inline F wave (F turns) { return sineAt (simd::phase (mul (turns, all (fm::phaseUnit)))); }        // sin (2 pi turns), up to 100 of them
inline F noise (U& s) { return drums::noise (s); }
inline F between (F x, float lo, float hi) { return clamp (x, all (lo), all (hi)); }

// A first-order loop, y = x + b * (the y before), four samples at a time.
struct Loop
{
    F b1, b2, on;
    explicit Loop (float b) : b1 (all (b)), b2 (all (b * b))
    {
        alignas (16) const float p[4] { b, b * b, b * b * b, b * b * b * b };
        on = load (p);
    }
    F operator() (F x, F& last) const
    {
        const F none = all (0.0f);
        x = mulAdd (x, b1, onward<3> (none, x));
        x = mulAdd (x, b2, onward<2> (none, x));
        return last = mulAdd (x, on, lastOf (last));
    }
};

// --- A voice --------------------------------------------------------------------------------------------------------
// What moves across a frame: from where it had got to, in a line, a step every four samples.
struct Line
{
    F v, by;
    Line (float& at, float to, uint32_t groups)
    {
        const float d = (to - at) / (float) groups;
        v = all (at + d), by = all (d);
        at = to;
    }
    F next()
    {
        const F now = v;
        v = add (v, by);
        return now;
    }
};
// An exponential fall, `coef` a sample.
struct Fall
{
    F v, by;
    Fall (float& at, float coef, uint32_t groups)
    {
        const float c2 = coef * coef;
        alignas (16) const float four[4] { at, at * coef, at * c2, at * c2 * coef };
        v = load (four), by = all (c2 * c2);
        float step = c2 * c2;
        for (; groups != 0; groups >>= 1, step *= step)
            if (groups & 1) at *= step;
    }
    F next()
    {
        const F now = v;
        v = mul (v, by);
        return now;
    }
};

// A slow wander, about -1..1: noise smoothed twice.
struct Wander
{
    float near = 0.0f, at = 0.0f;
    float next (float noise, float rate)
    {
        const float slow = std::min (0.25f, 240.0f / rate); // 0.005 a frame at 48 kHz
        near += slow * (std::sqrt (6.0f / slow) * noise - near);
        at += 4.0f * slow * (near - at);
        return 0.55f * at;
    }
};
// Where the second machine's knobs had got to, and what else each keeps between frames.
struct Orbit { float x = 0, y = 0, xc = 0, xs = 0, yc = 0, ys = 0, warp = 0, first = 0, second = 0; }; // the middle, and how far cos and sin go in x and in y
struct Bend { float d = 0, v = 0, d2 = 0, v2 = 0, twin = 0, sub = 0, fold = 0, deep = 0, held = 0, value = 0; };
struct Voice { float ratio[4] {}, loud[4] {}; };
struct Pulsaret { float start = 0, end = 0; };
struct Path { float level[16] {}, time[16] {}; float from = 0, to = 0, start = 0, length = 0, total = 0; int segment = 0, points = 0; uint32_t cycles = 0; bool walks = false; };
struct Bars { float level[8] {}, closes[8] {}, hz = 0, bend = 0; uint32_t inc[9] {}; int key = 60, perc = 0; bool strikes = false; };

struct State
{
    alignas (16) float out[frames] {};
    alignas (16) uint32_t seeds[4] {};
    uint32_t chance = 1;
    uint32_t at = frames, t = 0;  // how much of `out` is handed out, and the frames worked out so far
    uint32_t ph[9] {};
    float env[2] { 1.0f, 1.0f };
    float even[8] {}, odd[12] {}; // the halfband filter's past
    float offset = 0.0f;          // what sits off zero, taken out
    float velocity = 1.0f, mellowed = 0.0f;
    Wander wander[2];
    bool done = false, over = false;

    Orbit orbit;
    Bend bend;
    Voice voice;
    Pulsaret pulsarets[4];
    float speed = 0.0f;           // how fast PULSAR's went, in turns a sample
    float next = 0.0f;            // PULSAR: when the next one starts, and how many there have been
    uint32_t count = 0;
    Path path;
    Bars bars;
    dsp::Svf colour;              // RAW TONE's noise, RESO KICK's knock
    float pulse = 1.0f;           // RESO KICK's blow
    struct { dsp::Svf svf; float hz = 0; } tone; // and its TONE

    // What a knob means, worked out again only when it moves: the SP-16 has no quick exp or log.
    struct Kept { float a = NAN, b = NAN, is = 0; } kept[4];
    template <class Work>
    float keep (int k, float a, float b, Work work)
    {
        Kept& it = kept[k];
        if (it.a != a || it.b != b) it = { a, b, work() };
        return it.is;
    }
    float semitones (int k, float by) { return keep (k, by, 0.0f, [&] { return std::exp2 (by * (1.0f / 12.0f)); }); }
    // How much of a decay of `seconds` is left after a sample, and after a frame.
    float coef (int k, float seconds, float rate)
    {
        return keep (k, seconds, rate, [&] { return dsp::decayCoef (seconds, rate); });
    }
    static float frame (float c)
    {
        for (int k = 0; k < 5; ++k) c *= c;
        return c;
    }

    float random() // -1..1
    {
        chance ^= chance << 13, chance ^= chance >> 17, chance ^= chance << 5;
        return (float) (int32_t) chance * (1.0f / 2147483648.0f);
    }
    void begin (uint32_t seed, float hit, int struck, bool alone)
    {
        *this = State {};
        for (uint32_t& s : seeds) s = (seed = seed * 1664525u + 1013904223u) | 1u;
        chance = (seed * 1664525u + 1013904223u) | 1u;
        velocity = hit;
        bars.key = struck, bars.strikes = alone;
    }
};

// What a frame plays with.
struct Note
{
    const float* v;    // the Data in their units
    const float* knob; // and 0..1
    float hz, rate;    // the note as it stands: slides, bend and LFO in it
};

constexpr uint32_t groups = fast / 4; // at the doubled rate
constexpr uint32_t cycle3 = 0xffffffffu / 3; // a third of a turn
inline uint32_t stepOf (float hz, float rate) { return (uint32_t) (std::max (0.0f, std::min (hz / rate, 0.45f)) * dsp::cycle); }

// How much softer than the hardest a note was struck, 0 to 1. A machine is mellower for it, each in its own way; at full
// velocity it is as its knobs say.
inline float softer (const State& s) { return 1.0f - s.velocity; }
// The way for a wave with nothing else to give: a gentle low-pass over the note, far above it until the note is soft.
inline void mellow (State& s, float* x, float hz, float rate)
{
    const float soft = softer (s), corner = 3.0f * hz;
    if (corner >= 0.3f * rate * soft * soft)
    {
        s.mellowed = x[frames - 1]; // it goes on from here, if the note comes down to it
        return;
    }
    const float w = 2.0f * dsp::pi * corner / (rate * soft * soft), b = 1.0f / (1.0f + w);
    const Loop smooth (b);
    F last = all (s.mellowed);
    const F in = all (1.0f - b);
    for (uint32_t i = 0; i < frames; i += 4) store (x + i, smooth (mul (load (x + i), in), last));
    s.mellowed = lastOne (last);
}

// `x` less where it sits (followed under `below` Hz), at `gain`.
inline void centre (State& s, const float* x, float gain, float rate, float below = 10.0f)
{
    const float slow = 2.0f * dsp::pi * below / rate;
    const Loop follow (1.0f - slow);
    F at = all (s.offset);
    const F part = all (slow), g = all (gain);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F v = load (x + i);
        store (s.out + i, mul (less (v, follow (mul (v, part), at)), g));
    }
    s.offset = lastOne (at);
}
// Where a wave sits, from sixteen points of a turn: a note starts there, not with a thump.
template <class Wave>
float middle (Wave wave)
{
    F sum = all (0.0f);
    for (uint32_t i = 0; i < 4; ++i) sum = add (sum, wave (steps (i * quarter, quarter / 4)));
    return sumOf (sum) * (1.0f / 16.0f);
}

// --- TERRAIN --------------------------------------------------------------------------------------------------------
// The same six surfaces and orbit. WARP gives way where a note is too high for it. DRIFT wanders smoothly, and brings
// in a second point a few cents off the first, on the same path.
template <int surface>
inline F height (F x, F y, F k)
{
    const F half = mul (k, all (0.5f));
    if constexpr (surface == 0) return wave (mul (k, root (mulAdd (mulAdd (all (1.0e-4f), x, x), y, y))));
    if constexpr (surface == 1) return wave (mul (half, mulSub (mul (x, x), y, y)));
    if constexpr (surface == 2) return mul (wave (mul (half, x)), wave (mulAdd (all (0.25f), half, y)));
    if constexpr (surface == 3) return wave (mulAdd (mul (half, x), all (0.3f), wave (mul (half, y))));
    if constexpr (surface == 4) return wave (mulAdd (mul (all (0.25f), x), mul (half, x), y));
    const F r2 = mulAdd (mul (x, x), y, y);
    return mul (wave (mul (half, r2)), reciprocal (add (all (1.0f), r2)));
}
// A point on a circle, four samples at a time: worked out where the frame starts, and turned from there.
struct Circle
{
    F cos, sin, by, over;
    Circle (uint32_t at, uint32_t inc)
    {
        const U p = steps (at, inc);
        cos = sineAt (add (p, all (quarter))), sin = sineAt (p);
        // How far one step turns: by series on a quarter of it, doubled twice, since sixteen steps would add up what
        // sineAt leaves (7e-6). A high note at a low rate goes round more than once a step.
        const float a = (float) (int32_t) (4 * inc) * (0.5f * dsp::pi / dsp::cycle), a2 = a * a;
        float c = 1.0f - a2 * (0.5f - a2 * (1.0f / 24.0f - a2 * (1.0f / 720.0f - a2 * (1.0f / 40320.0f))));
        float n = a * (1.0f - a2 * (1.0f / 6.0f - a2 * (1.0f / 120.0f - a2 * (1.0f / 5040.0f))));
        for (int k = 0; k < 2; ++k)
        {
            const float twice = 2.0f * n * c;
            c = 1.0f - 2.0f * n * n, n = twice;
        }
        by = all (c), over = all (n);
    }
    void next()
    {
        const F c = mulSub (mul (cos, by), sin, over);
        sin = mulAdd (mul (sin, by), cos, over);
        cos = c;
    }
};
template <int surface, bool two>
inline void orbits (State& s, const Orbit& to, const uint32_t* inc, float* x)
{
    Orbit& at = s.orbit;
    constexpr uint32_t moves = groups / 2; // all this moves slowly, so every eighth sample (four heard) is enough
    Line cx (at.x, to.x, moves), cy (at.y, to.y, moves), xc (at.xc, to.xc, moves), xs (at.xs, to.xs, moves);
    Line yc (at.yc, to.yc, moves), ys (at.ys, to.ys, moves), k (at.warp, to.warp, moves);
    Line g (at.first, to.first, moves), g2 (at.second, to.second, moves);
    Circle p (s.ph[0], inc[0]), p2 (s.ph[1], inc[1]);
    for (uint32_t i = 0; i < fast; i += 8)
    {
        const F mx = cx.next(), my = cy.next(), a = xc.next(), b = xs.next(), c = yc.next(), d = ys.next(), warp = k.next();
        const F one = g.next(), other = g2.next();
        for (uint32_t j = i; j < i + 8; j += 4)
        {
            F y = mul (height<surface> (mulAdd (mulAdd (mx, p.cos, a), p.sin, b), mulAdd (mulAdd (my, p.cos, c), p.sin, d), warp), one);
            p.next();
            if constexpr (two)
            {
                y = mulAdd (y, height<surface> (mulAdd (mulAdd (mx, p2.cos, a), p2.sin, b), mulAdd (mulAdd (my, p2.cos, c), p2.sin, d), warp), other);
                p2.next();
            }
            store (x + j, y);
        }
    }
    s.ph[0] += fast * inc[0], s.ph[1] += fast * inc[1];
}
[[gnu::noinline]] inline void terrain (State& s, const Note& n)
{
    static constexpr void (*go[2][6]) (State&, const Orbit&, const uint32_t*, float*) {
        { orbits<0, false>, orbits<1, false>, orbits<2, false>, orbits<3, false>, orbits<4, false>, orbits<5, false> },
        { orbits<0, true>, orbits<1, true>, orbits<2, true>, orbits<3, true>, orbits<4, true>, orbits<5, true> } };
    static constexpr float loud[6] { 0.45f, 0.45f, 0.5f, 0.45f, 0.45f, 0.52f };
    const int surface = std::min (5, std::max (0, (int) n.v[0]));
    const float drift = n.knob[7], reach = 0.23f * drift;
    s.ph[2] += stepOf (n.v[6] * (float) frames, n.rate);
    Orbit to;
    const float wide = 1.2f * n.v[3], high = 1.2f * n.v[4], cos = dsp::sine (s.ph[2] + quarter), sin = dsp::sine (s.ph[2]);
    to.xc = wide * cos, to.xs = -high * sin, to.yc = wide * sin, to.ys = high * cos;
    to.x = n.v[1] + reach * s.wander[0].next (s.random(), n.rate), to.y = n.v[2] + reach * s.wander[1].next (s.random(), n.rate);
    // How steep the surface is under the orbit at a WARP of 1: with the orbit's speed, how fast the wave runs.
    const float big = std::max (0.05f, std::max (wide, high)), far = big + std::sqrt (to.x * to.x + to.y * to.y);
    const float steep = surface == 0 ? 1.0f : surface == 1 ? far : surface == 2 ? 0.71f : surface == 3 ? 1.07f : surface == 4 ? 0.5f * far : std::min (far, 1.0f);
    to.warp = std::min (n.v[5] * (1.0f - 0.35f * softer (s)), 0.3f * n.rate / (2.0f * dsp::pi * big * steep * std::max (1.0f, n.hz)));
    const float second = std::min (1.0f, 2.0f * drift);
    to.first = 1.0f / std::sqrt (1.0f + 0.7f * second * second), to.second = second * to.first;
    if (s.t == 0)
    {
        s.orbit = to;
        // (the middle, by the slower road: only here)
        float sum = 0.0f, one[4];
        for (uint32_t i = 0; i < 16; ++i)
        {
            const float c = dsp::sine (i * (quarter / 4) + quarter), e = dsp::sine (i * (quarter / 4));
            const F x = all (to.x + c * to.xc + e * to.xs), y = all (to.y + c * to.yc + e * to.ys), k = all (to.warp);
            store (one, surface == 0 ? height<0> (x, y, k) : surface == 1 ? height<1> (x, y, k) : surface == 2 ? height<2> (x, y, k)
                      : surface == 3 ? height<3> (x, y, k) : surface == 4 ? height<4> (x, y, k) : height<5> (x, y, k));
            sum += one[0];
        }
        s.offset = sum * (1.0f / 16.0f) * (to.first + to.second);
    }
    const uint32_t inc[2] { stepOf (0.5f * n.hz, n.rate), stepOf (0.5f * n.hz * (1.0012f + 0.0035f * drift), n.rate) };
    alignas (16) float x[fast], y[frames];
    go[s.orbit.second > 0.0f || to.second > 0.0f][surface] (s, to, inc, x);
    fm::halve (s, x, y, frames);
    centre (s, y, loud[surface], n.rate);
}

// --- PHASEBEND ------------------------------------------------------------------------------------------------------
// The same bent cosine, TWIN, SUB, FOLD and GRIT. The bend may only run so fast: on a high note D moves off its end, and
// then V gives way. FOLD comes in from nothing, and GRIT holds for any length, not whole samples.
struct Corner
{
    F d, first, then;
    explicit Corner (F at) : d (at), first (reciprocal (at)), then (reciprocal (less (all (1.0f), at))) {}
};
inline F bent (U p, const Corner& c, F v)
{
    const F x = turnOf (p), one = all (1.0f);
    const F first = lowest (mul (x, c.first), one), then = highest (mul (less (x, c.d), c.then), all (0.0f));
    return wave (mulAdd (mulAdd (all (-0.25f), v, first), less (one, v), then));
}
// The corner (d, v) as a note can take it: the phase no faster than `most` turns a period either side of it. And how fast it is.
inline float contain (float most, float& d, float& v)
{
    d = std::min (std::max (d, std::min (0.5f, v / most)), 1.0f - std::min (0.5f, std::fabs (1.0f - v) / most));
    v = std::max (std::min (v, std::min (most * d, 1.0f + most * (1.0f - d))), 1.0f - most * (1.0f - d));
    return std::max (v / d, std::fabs (1.0f - v) / (1.0f - d));
}
[[gnu::noinline]] inline void phasebend (State& s, const Note& n)
{
    Bend& b = s.bend;
    const float hz = std::max (1.0f, n.hz), most = 0.3f * n.rate / hz, turn = 0.02f + 0.96f * n.knob[0];
    const float twin = n.knob[4], sub = n.knob[5], fold = n.knob[6], bends = 1.0f - 0.6f * softer (s);
    auto aim = [&] (Bend& to) {
        to.d = turn, to.d2 = 1.0f - turn;
        const float v = std::max (0.0f, std::min (10.0f, n.v[1] + 4.0f * n.v[2] * s.env[0]));
        to.v = turn + (v - turn) * bends, to.v2 = 1.0f - turn + (v - 1.0f + turn) * bends; // (V at D is a plain cosine)
        const float runs = contain (most, to.d, to.v);
        contain (most, to.d2, to.v2);
        to.twin = twin, to.sub = sub, to.fold = std::min (1.0f, 8.0f * fold);
        to.deep = std::min (0.25f * (1.0f + 5.0f * fold * bends), 0.5f * n.rate / (2.0f * dsp::pi * hz * runs * (1.0f + sub)));
    };
    if (s.t == 0)
    {
        aim (b);
        s.offset = middle ([&] (U p) { return bent (p, Corner (all (b.d)), all (b.v)); });
    }
    s.env[0] *= State::frame (s.coef (0, std::max (0.002f, n.v[3]), n.rate));
    Bend to = b;
    aim (to);
    const bool turns = b.d != to.d || b.d2 != to.d2; // the corner moves: only then is it worked out anew each time
    Line d (b.d, to.d, groups), v (b.v, to.v, groups), d2 (b.d2, to.d2, groups), v2 (b.v2, to.v2, groups);
    const bool two = b.twin > 0.0f || to.twin > 0.0f, below = b.sub > 0.0f || to.sub > 0.0f, folds = b.fold > 0.0f || to.fold > 0.0f;
    Line t (b.twin, to.twin, groups), u (b.sub, to.sub, groups), f (b.fold, to.fold, groups), deep (b.deep, to.deep, groups);
    const uint32_t inc[3] { stepOf (0.5f * n.hz, n.rate), stepOf (0.5f * n.hz * (1.0f + 0.0174790f * twin), n.rate), stepOf (0.25f * n.hz, n.rate) };
    U p = steps (s.ph[0], inc[0]), p2 = steps (s.ph[1], inc[1]), p3 = steps (s.ph[2], inc[2]);
    const F one = all (1.0f), half = all (0.5f);
    alignas (16) float x[fast], y[frames];
    Corner c (d.v), c2 (d2.v);
    for (uint32_t i = 0; i < fast; i += 4)
    {
        if (turns) c = Corner (d.next()), c2 = Corner (d2.next());
        F a = bent (p, c, v.next());
        if (two)
        {
            const F share = mul (t.next(), half);
            a = mulAdd (mul (a, less (one, share)), share, bent (p2, c2, v2.next()));
        }
        if (below) a = mulAdd (a, u.next(), sineAt (p3));
        if (folds) a = mulAdd (a, f.next(), less (wave (mul (a, deep.next())), a));
        store (x + i, a);
        p = add (p, all (4 * inc[0])), p2 = add (p2, all (4 * inc[1])), p3 = add (p3, all (4 * inc[2]));
    }
    for (int k = 0; k < 3; ++k) s.ph[k] += fast * inc[k];
    fm::halve (s, x, y, frames);
    centre (s, y, 0.4f, n.rate);
    const float hold = 1.0f + 31.0f * n.knob[7] * n.knob[7];
    if (hold <= 1.0f)
    {
        b.held = 0.0f; // turned up later, it starts with a new sample
        return;
    }
    for (float& o : s.out)
    {
        if ((b.held -= 1.0f) <= 0.0f) b.value = o, b.held += hold;
        o = b.value;
    }
}

// LENGTH: the fall of the whole note. INF holds it where it has got to. True when it is over.
inline bool lasts (State& s, const Note& n)
{
    const bool inf = n.knob[7] >= infAbove;
    if (inf && s.env[1] == 1.0f) return false;
    Fall e (s.env[1], inf ? 1.0f : s.coef (2, std::max (0.005f, n.v[7]), n.rate), frames / 4);
    for (uint32_t i = 0; i < frames; i += 4) store (s.out + i, mul (load (s.out + i), e.next()));
    return ! inf && s.env[1] < gone;
}

// --- VOWEL ----------------------------------------------------------------------------------------------------------
// The same bursts of sin^2 pulses, now four a period: the third and fourth formants are what makes a vowel sound near.
// Each has its own loudness in each vowel, and the upper ones come with the effort: a soft note is darker, and there is more
// breath in it. The breath is noise in the third burst, so it comes with each period, as in a throat. A burst that
// outlasts its period dies away under the next one instead of being cut off, a formant never falls below the note, and the
// pitch is never quite still.
[[gnu::noinline]] inline void vowel (State& s, const Note& n)
{
    //                                   A        E        I        O        U
    static constexpr float formant[4][5] { { 730.0f, 530.0f, 270.0f, 570.0f, 300.0f }, { 1090.0f, 1840.0f, 2290.0f, 840.0f, 870.0f },
                                           { 2440.0f, 2480.0f, 3010.0f, 2410.0f, 2240.0f }, { 3500.0f, 3500.0f, 3700.0f, 3300.0f, 3250.0f } };
    static constexpr float loud[4][5] { { 1.0f, 1.0f, 1.0f, 1.0f, 1.0f }, { 0.63f, 0.45f, 0.39f, 0.52f, 0.37f }, { 0.39f, 0.37f, 0.35f, 0.25f, 0.18f },
                                        { 0.26f, 0.26f, 0.26f, 0.15f, 0.10f } };
    static constexpr float effort[4] { 0.0f, 0.35f, 0.6f, 0.8f };
    Voice& w = s.voice;
    const float place = n.knob[1] * 4.0f;
    const int lo = std::min (3, (int) place);
    const float part = place - (float) lo;
    const float hz = std::max (1.0f, n.hz * dsp::exp2Fast (n.v[0] * (1.0f / 12.0f) + 0.0035f * s.wander[0].next (s.random(), n.rate)));
    const float pulses = std::min (8.0f, std::max (1.0f, n.v[3])), keep = s.keep (0, n.knob[4], 0.0f, [&] { return std::log2 (1.0f - 0.95f * n.knob[4]); });
    const float soft = softer (s);
    auto aim = [&] (Voice& to) {
        const float shift = n.v[2] * dsp::exp2Fast (3.0f * n.v[5] * s.env[0]);
        for (int k = 0; k < 4; ++k)
        {
            const float f = (formant[k][lo] + (formant[k][lo + 1] - formant[k][lo]) * part) * shift, most = 0.4f * n.rate;
            to.ratio[k] = std::max (1.0f, std::min (f, most) / hz);
            // One past hearing goes, and so does one well below the note: at the note itself they would all be one.
            to.loud[k] = (loud[k][lo] + (loud[k][lo + 1] - loud[k][lo]) * part) * std::min (1.0f, 2.0f * std::max (0.0f, 1.5f - f / most)) * std::min (1.0f, f / hz) * (1.0f - effort[k] * soft);
        }
    };
    if (s.t == 0) aim (w);
    s.env[0] *= State::frame (s.coef (1, std::max (0.002f, n.v[6]), n.rate));
    Voice to;
    aim (to);
    const uint32_t inc = stepOf (hz, n.rate);
    const F last = all (pulses), first = all (-0.5f), half = all (0.5f), one = all (1.0f);
    const F airy = all (0.2f + 0.2f * soft);
    U seeds = load (s.seeds);
    alignas (16) float x[frames] {};
    for (int k = 0; k < 4; ++k)
    {
        // How much of a period the burst takes, at the most. Longer than one, and the one before is still there. Past its
        // end there is nothing to work out.
        const float takes = std::max (pulses / w.ratio[k], pulses / to.ratio[k]) + 1.0e-5f, over = takes - 1.0f;
        const bool longer = over > 0.0f;
        const uint32_t ends = (longer ? over : takes) < 1.0f && inc < cycle3 ? (uint32_t) ((longer ? over : takes) * dsp::cycle) : ~0u;
        Line r (w.ratio[k], to.ratio[k], frames / 4), g (w.loud[k], to.loud[k], frames / 4);
        const F c = all (keep);
        // The burst `q` pulses in, up to its last one.
        auto burst = [&] (F q) {
            const F at = lowest (q, last), up = wave (mul (at, half));
            return mul (mul (up, up), power (mul (c, add (at, first))));
        };
        U p = steps (s.ph[0], inc);
        const U by = all (4 * inc);
        uint32_t from = s.ph[0];
        for (uint32_t i = 0; i < frames; i += 4, from += 4 * inc)
        {
            const F u = turnOf (p), ratio = r.next();
            const bool past = from >= ends && from + 3 * inc >= from;
            if (past && ! longer)
            {
                g.next();
                p = add (p, by);
                continue;
            }
            F y = burst (mul (u, ratio));
            if (longer && ! past) // the one before, fading out across this period
                y = mulAdd (y, mulSub (one, mul (u, u), less (all (3.0f), add (u, u))), burst (mul (add (u, one), ratio)));
            if (k == 2) y = mulAdd (y, mul (y, airy), noise (seeds));
            store (x + i, mulAdd (load (x + i), y, g.next()));
            p = add (p, by);
        }
    }
    store (s.seeds, seeds);
    s.ph[0] += frames * inc;
    w = to;
    centre (s, x, 0.5f, n.rate);
    s.done = lasts (s, n);
}

// --- PULSAR ---------------------------------------------------------------------------------------------------------
// The same pulsarets, MASK and JITTER. Each starts between samples where it should, its edges are rounded over two
// samples, and one that JITTER brings early no longer cuts the last one off.
struct Shape { float form, envelope; };
inline void pulsaret (float* x, const Pulsaret& at, float perFast, const Shape& shape, U& seeds)
{
    const uint32_t from = (uint32_t) std::max (0.0f, at.start) & ~3u, to = (uint32_t) std::max (0.0f, std::min ((float) fast, at.end + 1.0f));
    const float rounded = std::max (2.0f, 1.0f / (3.4f * perFast));
    alignas (16) const float begin[4] { ((float) from - at.start) * perFast, ((float) from + 1.0f - at.start) * perFast,
                                        ((float) from + 2.0f - at.start) * perFast, ((float) from + 3.0f - at.start) * perFast };
    F q = load (begin);
    const F by = all (4.0f * perFast), none = all (0.0f), one = all (1.0f), half = all (0.5f), steep = all (rounded);
    const int kind = std::min (2, (int) shape.form);
    const F mix = all (shape.form - (float) kind);
    const bool flat = shape.envelope <= 0.0f, bell = shape.envelope > 0.5f;
    const F toFall = all (std::min (1.0f, 2.0f * shape.envelope)), toBell = all (std::max (0.0f, 2.0f * shape.envelope - 1.0f));
    for (uint32_t i = from; i < to; i += 4)
    {
        const F u = clamp (q, none, one), near = clamp (mul (lowest (u, less (one, u)), steep), none, one);
        const F edge = mul (mul (near, near), less (all (3.0f), add (near, near)));
        F a, b;
        const F saw = mul (mulSub (one, all (2.0f), u), edge);
        const F square = mul (clamp (mul (less (half, u), steep), all (-1.0f), one), edge);
        if (kind == 0) a = wave (u), b = saw;
        else if (kind == 1) a = saw, b = square;
        else a = square, b = mul (noise (seeds), mul (edge, all (1.2f)));
        F y = mulAdd (a, mix, less (b, a));
        if (! flat)
        {
            const F falls = power (mul (all (-7.2f), u));
            F e = mulAdd (one, toFall, less (falls, one));
            if (bell)
            {
                const F m = less (u, half);
                e = mulAdd (e, toBell, less (power (mul (all (-36.0f), mul (m, m))), e));
            }
            y = mul (y, e);
        }
        store (x + i, add (load (x + i), y));
        q = add (q, by);
    }
}
inline bool plays (int mask, uint32_t k, float chance)
{
    switch (mask)
    {
        case 1: return k % 2 == 0;
        case 2: return k % 3 != 2;
        case 3: return k % 4 != 3;
        case 4: return (0xb5 >> (k % 8)) & 1; // five of eight
        case 5: return chance > 0.0f;
        case 6: return chance > 0.5f;
        case 7: return (0x25 >> (k % 8)) & 1; // three of eight, spread
        default: return true;
    }
}
[[gnu::noinline]] inline void pulsar (State& s, const Note& n)
{
    const float hz = std::max (0.05f, n.hz * s.semitones (0, n.v[0]));
    const float every = 2.0f * n.rate / std::max (0.05f, hz * s.keep (1, n.knob[2], 0.0f, [&] { return std::exp2 (-8.0f * n.knob[2]); }));
    const float perFast = std::min (hz * n.v[1], 0.4f * n.rate) / (2.0f * n.rate), length = 1.0f / perFast;
    const Shape shape { 3.0f * n.knob[3], n.knob[4] };
    alignas (16) float x[fast + 4] {}, y[frames];
    U seeds = load (s.seeds);
    // The pitch or FORMANT has moved: the ones under way go on from where they are in their wave.
    const float slower = s.speed == perFast || s.speed == 0.0f ? 1.0f : s.speed / perFast;
    s.speed = perFast;
    for (Pulsaret& at : s.pulsarets)
        if (at.end > 0.0f)
        {
            at.start *= slower, at.end = at.start + length;
            pulsaret (x, at, perFast, shape, seeds);
        }
    for (int guard = 0; s.next < (float) fast && guard < 64; ++guard)
    {
        const uint32_t k = s.count++;
        if (plays ((int) n.v[5], k, s.random()))
        {
            Pulsaret* free = &s.pulsarets[0];
            for (Pulsaret& at : s.pulsarets)
                if (at.end < free->end) free = &at;
            *free = { s.next, s.next + length };
            pulsaret (x, *free, perFast, shape, seeds);
        }
        s.next += std::max (2.0f, every * (1.0f + 0.5f * n.knob[6] * s.random()));
    }
    s.next -= (float) fast;
    for (Pulsaret& at : s.pulsarets) at.start -= (float) fast, at.end -= (float) fast;
    store (s.seeds, seeds);
    fm::halve (s, x, y, frames);
    mellow (s, y, n.rate * perFast, n.rate);
    centre (s, y, 1.3f, n.rate);
    s.done = lasts (s, n);
}

// --- WANDER ---------------------------------------------------------------------------------------------------------
// The same breakpoints and walks. A point takes its step as the line sets off for it, so the wave never jumps (V1 moves
// them all at once, under the sound), and the corners fall between samples where they should.
inline float bounce (float x, float lo, float hi)
{
    if (x > hi) x = 2.0f * hi - x;
    if (x < lo) x = 2.0f * lo - x;
    return std::max (lo, std::min (hi, x));
}
[[gnu::noinline]] inline void wanders (State& s, const Note& n)
{
    Path& w = s.path;
    const int points = std::min (16, std::max (3, (int) n.v[0]));
    const float levels = 0.3f * n.knob[1], times = 0.5f * n.knob[2], wild = n.knob[3], lock = n.knob[4];
    const float bound = 0.2f + 0.8f * n.knob[6], rest = 1.0f - n.knob[7];
    const uint32_t every = 1 + (uint32_t) (rest * rest * 63.0f + 0.5f);
    const float period = 2.0f * n.rate / std::max (1.0f, n.hz);
    auto walk = [&] {
        const float u = s.random(), tail = std::max (-4.0f, std::min (4.0f, 0.2f * u / (1.05f - std::fabs (u))));
        return u + (tail - u) * wild;
    };
    auto sum = [&] {
        w.total = 0.0f;
        for (int j = 0; j < points; ++j) w.total += w.time[j];
        w.points = points;
    };
    auto lasts = [&] (int j) {
        const float locked = period * w.time[j] / w.total, loose = period / (float) points * w.time[j] * 1.6f;
        return std::max (2.0f, loose + (locked - loose) * lock);
    };
    if (s.t == 0) // a sine over its points to start from
    {
        for (int j = 0; j < 16; ++j) w.level[j] = j < points ? 0.7f * dsp::sine ((uint32_t) ((float) j * (dsp::cycle / (float) points))) : 0.0f, w.time[j] = 1.0f;
        sum();
        w.from = w.level[0], w.to = w.level[1], w.length = lasts (0);
    }
    const F curve = all (n.knob[5]), three = all (3.0f);
    alignas (16) float x[fast + 4], y[frames];
    for (uint32_t i = 0; i < fast;)
    {
        while (w.start + w.length <= (float) i)
        {
            w.start += w.length;
            w.segment = w.segment + 1 < points ? w.segment + 1 : 0;
            w.from = w.to;
            if (w.segment == 0)
            {
                w.walks = ++w.cycles % every == 0;
                if (w.walks)
                    for (int j = 0; j < points; ++j) w.time[j] = bounce (w.time[j] + times * walk(), 0.1f, 1.0f);
                sum();
            }
            else if (w.points != points) sum();
            float& next = w.level[w.segment + 1 < points ? w.segment + 1 : 0];
            if (w.walks) next = bounce (next + levels * walk(), -bound, bound);
            w.to = next;
            w.length = lasts (w.segment);
        }
        const uint32_t end = std::min (fast, (uint32_t) (w.start + w.length) + 1u);
        const float per = 1.0f / w.length, begin = ((float) i - w.start) * per;
        alignas (16) const float four[4] { begin, begin + per, begin + 2.0f * per, begin + 3.0f * per };
        F t = load (four);
        const F from = all (w.from), rise = all (w.to - w.from), by = all (4.0f * per);
        // (what it writes past the corner, the next line writes over)
        for (uint32_t k = i; k < end; k += 4)
        {
            const F eased = mul (mul (t, t), less (three, add (t, t)));
            store (x + k, mulAdd (from, rise, mulAdd (t, curve, less (eased, t))));
            t = add (t, by);
        }
        i = std::max (i + 1, end);
    }
    w.start -= (float) fast;
    fm::halve (s, x, y, frames);
    mellow (s, y, 0.3f * n.hz, n.rate);
    centre (s, y, 0.75f, n.rate);
}

// --- ORGAN ----------------------------------------------------------------------------------------------------------
// Tonewheels: 91 on one shaft, geared to the twelve notes of the scale, and every drawbar of every key takes its tone
// from one of them. So the fifths and the third are the scale's, not the harmonic's, two keys that want the same wheel
// get the same wheel, in step, and past the last wheel a drawbar folds back an octave. A key closes its eight contacts
// one after another, wherever each wheel is in its turn: that is the click. PERC (Data I) is a strike of the 2nd or 3rd
// harmonic that dies away, on the first key down only. The twelve lowest wheels are cut square, so the bottom notes have
// an edge, and what a key adds up to leans on a valve: the more drawbars are out, the rounder and thicker it is.
constexpr int wheelCount = 91;
inline float wheelHz (int wheel) // 1 to 91
{
    static constexpr float gear[12] { 85.0f / 104.0f, 71.0f / 82.0f, 67.0f / 73.0f, 105.0f / 108.0f, 103.0f / 100.0f, 84.0f / 77.0f,
                                      74.0f / 64.0f, 98.0f / 80.0f, 96.0f / 74.0f, 88.0f / 64.0f, 67.0f / 46.0f, 108.0f / 70.0f };
    const int k = wheel - 1;
    // 20 turns a second; 2 teeth in the lowest octave, twice as many in each above, and 192 on the last seven, geared
    // as the notes a fifth below.
    return k < 84 ? 20.0f * gear[k % 12] * (float) (2 << (k / 12)) : 20.0f * gear[k - 84 + 5] * 192.0f / 2.0f;
}
inline int wheelFor (int key, int above)
{
    int wheel = key - 23 + above; // the 8' of the lowest key, C at 65 Hz, is the thirteenth
    while (wheel > wheelCount) wheel -= 12;
    while (wheel < 1) wheel += 12;
    return wheel;
}
enum Percussion : int { noPerc, second, secondSlow, third, thirdSlow };
[[gnu::noinline]] inline void organs (State& s, const Note& n, uint64_t shaft)
{
    static constexpr int above[8] { -12, 7, 0, 12, 19, 24, 28, 31 };
    static constexpr float loud[9] { 0.0f, 0.0133688f, 0.0188838f, 0.0266742f, 0.0376783f, 0.0532220f, 0.0751781f, 0.1061919f, 0.15f }; // 3 dB a step
    Bars& b = s.bars;
    if (s.t == 0) b.hz = 440.0f * std::exp2 ((float) (b.key - 69) * (1.0f / 12.0f));
    const float bend = n.hz / b.hz, ms = 0.001f * n.rate;
    const int perc = (int) n.v[8];
    auto wheel = [&] (int k, float by) { return stepOf (wheelHz (wheelFor (b.key, k < 8 ? above[k] : perc >= third ? 19 : 12)) * by, n.rate); };
    if (s.t == 0)
    {
        for (int k = 0; k < 9; ++k) s.ph[k] = (uint32_t) ((shaft * wheel (k, 1.0f)) >> 24);
        for (int k = 0; k < 8; ++k)
        {
            b.closes[k] = (0.5f + 0.5f * s.random()) * (3.2f - 2.2f * s.velocity) * ms; // a quick key closes them closer together
        }
    }
    if (b.bend != bend || b.perc != perc)
    {
        b.bend = bend, b.perc = perc;
        for (int k = 0; k < 9; ++k) b.inc[k] = wheel (k, bend);
    }
    if (perc == noPerc) b.strikes = false; // turned on under a held key, it is for the next one
    alignas (16) float x[frames] {};
    const bool closing = (float) s.t < 4.0f * ms;
    const F edge = all (1.0f / (0.35f * ms)), none = all (0.0f), one = all (1.0f);
    alignas (16) const float now[4] { (float) s.t, (float) s.t + 1.0f, (float) s.t + 2.0f, (float) s.t + 3.0f };
    for (int k = 0; k < 8; ++k)
    {
        const float to = loud[std::min (8, std::max (0, (int) n.v[k]))];
        if (s.t == 0) b.level[k] = to;
        const uint32_t inc = b.inc[k];
        if (b.level[k] > 0.0f || to > 0.0f)
        {
            Line g (b.level[k], to, frames / 4);
            U p = steps (s.ph[k], inc);
            const U by = all (4 * inc);
            F t = less (load (now), all (b.closes[k]));
            const bool square = wheelFor (b.key, above[k]) <= 12;
            for (uint32_t i = 0; i < frames; i += 4)
            {
                F y = sineAt (p);
                if (square) y = mul (y, mulSub (all (1.36f), mul (y, y), all (0.48f))); // and 0.12 of its third
                y = mul (y, g.next());
                if (closing) y = mul (y, clamp (mul (t, edge), none, one)), t = add (t, all (4.0f));
                store (x + i, add (load (x + i), y));
                p = add (p, by);
            }
        }
        s.ph[k] += frames * inc;
    }
    if (b.strikes && perc != noPerc && s.env[0] > gone)
    {
        const uint32_t inc = b.inc[8];
        Fall e (s.env[0], s.coef (0, perc == second || perc == third ? 0.45f : 1.6f, n.rate), frames / 4);
        U p = steps (s.ph[8], inc);
        const F g = all (0.2f);
        F t = load (now);
        for (uint32_t i = 0; i < frames; i += 4)
        {
            F y = mul (mul (sineAt (p), e.next()), g);
            if (closing) y = mul (y, clamp (mul (t, edge), none, one)), t = add (t, all (4.0f));
            store (x + i, add (load (x + i), y));
            p = add (p, all (4 * inc));
        }
        s.ph[8] += frames * inc;
    }
    const F push = all (1.25f), back = all (1.0f / 1.25f);
    for (uint32_t i = 0; i < frames; i += 4) store (s.out + i, mul (drums::clip (mul (load (x + i), push)), back));
}

// --- A bank of ringing modes ----------------------------------------------------------------------------------------
// Four of them: each a point that turns and shrinks, moved on four samples at a time. What strikes them goes in sample
// by sample, exactly.
struct Modes
{
    alignas (16) float re[4] {}, im[4] {};
    alignas (16) float outRe[4][4] {}, outIm[4][4] {}; // of each mode: its next four samples from re and from im
    alignas (16) float turnRe[4] {}, turnIm[4] {};     // and all four on by four samples
    alignas (16) float inRe[4][4] {}, inIm[4][4] {};   // what each of four samples in adds to them
    float soon[3] {};                                  // and to the three samples out after it

    // `turn`: radians a sample; `log2Keep`: log2 of what is left after one; `gain`: what a strike of 1 starts.
    void tune (F halfTurn, F log2Keep, F gain)
    {
        const F half = fm::sine (halfTurn), one = all (1.0f), two = all (2.0f);
        const F c = mulSub (one, two, mul (half, half)), sn = mul (mul (two, half), root (highest (mulSub (one, half, half), all (1.0e-12f))));
        const F r = power (log2Keep);
        F pr[5], pi[5];
        pr[0] = one, pi[0] = all (0.0f), pr[1] = mul (c, r), pi[1] = mul (sn, r);
        for (int k = 2; k < 5; ++k)
            pr[k] = mulSub (mul (pr[k - 1], pr[1]), pi[k - 1], pi[1]), pi[k] = mulAdd (mul (pr[k - 1], pi[1]), pi[k - 1], pr[1]);
        alignas (16) float a[4], b[4];
        for (int k = 0; k < 4; ++k)
        {
            store (a, pi[k + 1]), store (b, pr[k + 1]);
            for (int m = 0; m < 4; ++m) outRe[m][k] = a[m], outIm[m][k] = b[m];
            store (inRe[k], mul (gain, pr[3 - k])), store (inIm[k], mul (gain, pi[3 - k]));
        }
        store (turnRe, pr[4]), store (turnIm, pi[4]);
        for (int k = 0; k < 3; ++k) soon[k] = sumOf (mul (gain, pi[k + 1]));
    }
    // Adds them to `y`; `x` strikes them.
    template <bool struck>
    void ring (const float* x, float* y)
    {
        F u = load (re), v = load (im);
        const F a0 = load (outRe[0]), a1 = load (outRe[1]), a2 = load (outRe[2]), a3 = load (outRe[3]);
        const F b0 = load (outIm[0]), b1 = load (outIm[1]), b2 = load (outIm[2]), b3 = load (outIm[3]);
        const F tr = load (turnRe), ti = load (turnIm), none = all (0.0f);
        for (uint32_t i = 0; i < frames; i += 4)
        {
            F o = load (y + i);
            o = mulAddLane<0> (o, a0, u), o = mulAddLane<1> (o, a1, u), o = mulAddLane<2> (o, a2, u), o = mulAddLane<3> (o, a3, u);
            o = mulAddLane<0> (o, b0, v), o = mulAddLane<1> (o, b1, v), o = mulAddLane<2> (o, b2, v), o = mulAddLane<3> (o, b3, v);
            F un = mulSub (mul (u, tr), v, ti), vn = mulAdd (mul (u, ti), v, tr);
            if constexpr (struck)
            {
                const F in = load (x + i);
                o = mulAdd (o, all (soon[0]), onward<3> (none, in));
                o = mulAdd (o, all (soon[1]), onward<2> (none, in));
                o = mulAdd (o, all (soon[2]), onward<1> (none, in));
                un = mulAddLane<0> (un, load (inRe[0]), in), un = mulAddLane<1> (un, load (inRe[1]), in);
                un = mulAddLane<2> (un, load (inRe[2]), in), un = mulAddLane<3> (un, load (inRe[3]), in);
                vn = mulAddLane<0> (vn, load (inIm[0]), in), vn = mulAddLane<1> (vn, load (inIm[1]), in);
                vn = mulAddLane<2> (vn, load (inIm[2]), in);
            }
            u = un, v = vn;
            store (y + i, o);
        }
        store (re, u), store (im, v);
    }
};

// --- MALLET ---------------------------------------------------------------------------------------------------------
// The same knobs over twenty-four modes: the twelve of MATERIAL, each a pair a little apart, as a skin, a bell or a pair
// of strings has them, so a note moves as it dies. The bar is a marimba's, cut so that its next modes are two octaves and
// three octaves and a bit over the note. The higher a mode, by its pitch and not its number, the sooner it goes, on wood
// and skin more than on a bell. A soft hit is a longer touch, so it is mellower too, and no mallet is so soft that it
// misses the note.
struct Bank
{
    Modes modes[6];
    // A pair of groups with zero gain from the start can skip both tuning and ringing.
    // Once excited, keep it live across retunes so its stored energy always decays.
    unsigned live = 0;
    float key[8] {};
    float width = 1.0f, where = 1.0f; // how long the mallet touches, and how near POSITION it lands
};
[[gnu::noinline]] inline void tuneBank (State& s, Bank& b, const Note& n)
{
    //                                                 log2 of each mode over the note
    alignas (16) static constexpr float ratio[4][12] {
        { 0.0f, 1.0f, 1.584963f, 2.0f, 2.321928f, 2.584963f, 2.807355f, 3.0f, 3.169925f, 3.321928f, 3.459432f, 3.584963f },              // a string's
        { 0.0f, 2.0f, 3.201634f, 3.98f, 4.61f, 5.12f, 5.55f, 5.92f, 6.25f, 6.55f, 6.82f, 7.07f },                                       // a bar's
        { 0.0f, 0.672652f, 1.094912f, 1.199122f, 1.407625f, 1.544980f, 1.658097f, 1.807767f, 1.847997f, 1.868687f, 2.021480f, 2.054502f }, // a skin's
        { 0.0f, 1.0f, 1.257011f, 1.584963f, 2.0f, 2.416840f, 2.594549f, 2.765535f, 3.026800f, 3.232661f, 3.432959f, 3.643856f } };       // a bell's
    alignas (16) static constexpr float order[12] { 0.0f, 1.0f, 1.584963f, 2.0f, 2.321928f, 2.584963f, 2.807355f, 3.0f, 3.169925f, 3.321928f, 3.459432f, 3.584963f };
    alignas (16) static constexpr float number[12] { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
    alignas (16) static constexpr float scatter[12] { 0.31f, -0.72f, 0.55f, -0.18f, 0.93f, -0.47f, 0.08f, -0.86f, 0.64f, -0.29f, 0.77f, -0.61f };
    alignas (16) static constexpr float uneven[12] { 0.7f, 1.3f, 0.9f, 1.6f, 0.6f, 1.2f, 1.5f, 0.8f, 1.1f, 1.7f, 0.5f, 1.4f };
    static constexpr float apart[4] { 0.0007f, 0.0004f, 0.0060f, 0.0025f }, sooner[4] { 0.25f, 0.30f, 0.45f, 0.12f };
    const float place = 3.0f * n.knob[1];
    const int lo = std::min (2, (int) place);
    const float part = place - (float) lo;
    auto mix = [&] (const float* of) { return of[lo] + (of[lo + 1] - of[lo]) * part; };
    const float hz = std::max (1.0f, n.hz * s.semitones (1, n.v[0]));
    const float t60 = std::max (0.03f, 8.0f * s.keep (2, n.knob[3], 0.0f, [&] { return std::pow (0.01f, n.knob[3]); })), pos = (0.05f + 0.9f * n.knob[4]) * b.where, tilt = n.knob[2] * 2.0f - 1.5f - 0.6f * softer (s);
    const F one = all (1.0f), none = all (0.0f), more = all (mix (sooner));
    const F spread = all (mix (apart) + 0.004f * n.knob[7]);
    F f[3], g[3], last[3], sum = none;
    for (int k = 0; k < 3; ++k)
    {
        const F a = load (ratio[lo] + 4 * k), r = power (mulAdd (a, all (part), less (load (ratio[lo + 1] + 4 * k), a)));
        f[k] = mul (mul (r, mulAdd (one, all (0.06f * n.knob[7]), load (scatter + 4 * k))), all (2.0f * hz / n.rate)); // in half turns a sample
        last[k] = mul (all (-9.96578428f / (t60 * n.rate)), mulAdd (one, more, less (r, one)));
        const F at = wave (mul (load (number + 4 * k), all (0.5f * pos)));
        g[k] = mul (size (at), power (mul (load (order + 4 * k), all (tilt))));
        g[k] = mul (g[k], clamp (mul (less (all (0.9f), f[k]), all (20.0f)), none, one)); // past hearing: none
        f[k] = lowest (f[k], all (0.95f));
        sum = add (sum, g[k]);
    }
    // No louder than the default patch's strike, as in V1.
    constexpr float most = 3.66f;
    const F share = all (0.62f * std::min (1.0f, most / std::max (0.01f, sumOf (sum)))), other = mul (share, all (0.38f / 0.62f));
    for (int k = 0; k < 3; ++k)
    {
        const unsigned pair = 9u << k;
        if (sumOf (g[k]) != 0.0f) b.live |= pair;
        if (!(b.live & pair)) continue;
        b.modes[k].tune (mul (f[k], all (0.5f)), last[k], mul (g[k], share));
        b.modes[k + 3].tune (mul (mul (f[k], all (0.5f)), mulAdd (one, spread, load (uneven + 4 * k))), last[k], mul (g[k], other));
    }
}
[[gnu::noinline]] inline void mallet (State& s, Bank& b, const Note& n)
{
    const float key[8] { n.hz, n.knob[0], n.knob[1], n.knob[2], n.knob[3], n.knob[4], n.knob[7], n.rate };
    if (s.t == 0)
    {
        b = Bank {};
        b.where = 1.0f + 0.04f * s.random(); // never twice on the same spot
        const float soft = 1.0f - n.knob[5], hz = n.hz * s.semitones (1, n.v[0]);
        b.width = 1.0f + std::min (n.rate * (0.0001f + 0.006f * soft * soft) * (1.6f - 0.6f * s.velocity), 0.8f * n.rate / std::max (20.0f, hz));
    }
    if (std::memcmp (key, b.key, sizeof (key)) != 0) std::memcpy (b.key, key, sizeof (key)), tuneBank (s, b, n);
    alignas (16) float x[frames], y[frames] {};
    const float grain = n.knob[6] * 0.366f / (1.0f + 2.2f * n.knob[6]) * std::sqrt (48000.0f / n.rate);
    const bool touching = (float) s.t < b.width, struck = touching || grain * s.env[0] > 1.0e-6f;
    Fall e (s.env[0], slowFall (0.015f, n.rate), frames / 4);
    if (struck)
    {
        U seeds = load (s.seeds);
        const F level = all (grain), per = all (1.0f / b.width), one = all (1.0f);
        alignas (16) const float now[4] { (float) s.t, (float) s.t + 1.0f, (float) s.t + 2.0f, (float) s.t + 3.0f };
        F t = load (now);
        for (uint32_t i = 0; i < frames; i += 4)
        {
            F in = mul (mul (noise (seeds), e.next()), level);
            if (touching)
            {
                const F up = wave (mul (lowest (mul (t, per), one), all (0.5f))); // half a turn: up and back
                in = mulAdd (in, mul (up, up), mul (per, all (2.0f)));
                t = add (t, all (4.0f));
            }
            store (x + i, in);
        }
        store (s.seeds, seeds);
    }
    for (int k = 0; k < 6; ++k)
    {
        if (!(b.live & (1u << k))) continue;
        if (struck) b.modes[k].ring<true> (x, y);
        else b.modes[k].ring<false> (x, y);
    }
    F peak = all (0.0f);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F o = mul (load (y + i), all (0.64f));
        peak = highest (peak, size (o));
        store (s.out + i, o);
    }
    s.done = (float) s.t > b.width + 0.05f * n.rate && sumOf (peak) < gone;
}

// --- PLUCK ----------------------------------------------------------------------------------------------------------
// The same knobs over two strings a cent apart, one that dies sooner than the other, so a note falls fast and then sings
// on. Each is read between samples by a cubic, which leaves its top alone (V1's straight line dulls some notes and not
// others), and BRIGHT keeps more of the top on high notes. The pick is half a quick sweep down through every overtone, so
// that none is missing, and half noise; it goes in as the first period plays, not all at once. POSITION is a comb on
// what is heard, STIFF bends twice, and BODY is four of a guitar's resonances.
struct Strings
{
    float key[7] {};
    uint32_t size = 0, write = 0, held = 0; // the two rings: how long, where they are written, how much of them is sound
    uint32_t burst = 1, comb = 1;
    float period = 64.0f, delay[2] {}, adds = 0.0f, loss[2] {}, damp = 1.0f, stiff = 0.0f, pick = 1.0f, loud = 0.0f, sharp = 1.0f;
    alignas (16) float dull[2][4] {}, bent[2][3][4] {}, picked[4] {};
    Modes box;
};
constexpr uint32_t beyond = 2 * frames; // how far a ring's start is written again past its end, so that reads run on
constexpr uint32_t ringRoom (uint32_t longest) { return longest + beyond; }

struct Tap // a place between two samples of a ring, and its cubic's four weights
{
    int back;
    F c[4];
    explicit Tap (float delay)
    {
        const int whole = (int) delay;
        const float f = 1.0f - (delay - (float) whole), a = f + 1.0f, b = f - 1.0f, d = f - 2.0f;
        back = whole + 2;
        c[0] = all (-f * b * d * (1.0f / 6.0f)), c[1] = all (a * b * d * 0.5f), c[2] = all (-a * f * d * 0.5f), c[3] = all (a * f * b * (1.0f / 6.0f));
    }
    F operator() (const float* at) const
    {
        return mulAdd (mulAdd (mulAdd (mul (load (at), c[0]), load (at + 1), c[1]), load (at + 2), c[2]), load (at + 3), c[3]);
    }
};
[[gnu::noinline]] inline void tuneStrings (State& s, Strings& w, const Note& n)
{
    float hz = std::max (8.0f, n.hz * s.semitones (1, n.v[0]));
    while (n.rate < 7.0f * hz) hz *= 0.5f; // past the shortest string there is
    const float period = n.rate / hz, t60 = std::max (0.02f, n.v[1]);
    const float a = 0.08f + 0.92f * n.knob[2], k = (1.0f - a) / (a * a) * (hz > 261.6f ? 261.6f / hz : std::sqrt (261.6f / hz));
    w.period = period;
    w.damp = k < 1.0e-4f ? 1.0f : 2.0f / (1.0f + std::sqrt (1.0f + 4.0f * k));
    // What the damping and STIFF add to the loop at the note, in time and (the damping) in loss. There must be a string left.
    const float at = std::min (2.0f * dsp::pi / period, 0.95f * dsp::pi), sn = std::sin (at), cs = std::cos (at);
    auto dulls = [&] { const float b = 1.0f - w.damp; return std::atan2 (b * sn, 1.0f - b * cs) / at; };
    float dull = dulls();
    while (period - dull < 6.0f && w.damp < 1.0f) w.damp = std::min (1.0f, w.damp * 1.25f), dull = dulls();
    const float spare = 0.5f * (0.94f * (period - 6.0f) - dull);
    w.stiff = spare <= 1.0f ? 0.0f : std::max (-0.6f * n.knob[5], (1.0f - spare) / (1.0f + spare));
    w.adds = dull + (w.stiff < 0.0f ? 2.0f - 4.0f * std::atan2 (w.stiff * sn, 1.0f + w.stiff * cs) / at : 0.0f);
    const float b = 1.0f - w.damp, keeps = w.damp / std::sqrt (1.0f - 2.0f * b * cs + b * b);
    const float turn = -9.9657843f * period / (t60 * n.rate); // 60 dB, in octaves
    static constexpr float lasts[2] { 1.0f / 0.72f, 1.0f / 1.25f };
    alignas (16) float left[4] { turn * lasts[0], turn * lasts[1], 0.2f * turn * lasts[0], 0.2f * turn * lasts[1] };
    store (left, power (highest (load (left), all (-100.0f))));
    for (int j = 0; j < 2; ++j) w.loss[j] = std::min (left[j] / keeps, left[2 + j]);
}
// `lines`: two rings of ringRoom (longest) each.
[[gnu::noinline]] inline void pluck (State& s, Strings& w, const Note& n, float* lines, uint32_t longest)
{
    static constexpr float apart[2] { 1.0006f, 0.9999f }, share[2] { 0.62f, 0.38f };
    const float key[7] { n.hz, n.knob[0], n.knob[1], n.knob[2], n.knob[5], n.rate, 1.0f };
    float* const line[2] { lines, lines + ringRoom (longest) };
    const bool fresh = s.t == 0;
    if (fresh) w = Strings {};
    if (std::memcmp (key, w.key, sizeof (key)) != 0) std::memcpy (w.key, key, sizeof (key)), tuneStrings (s, w, n);
    // TENSION: sharp (or flat) at first.
    auto delays = [&] (int j) {
        const float u = 0.06f * n.v[7] * s.env[0], most = (float) (std::min (w.held, w.size) - frames - 4);
        return std::max (5.0f, std::min (most, w.period * apart[j] * (1.0f - u + u * u) - w.adds));
    };
    auto combs = [&] { return std::min (1u + (uint32_t) (n.knob[4] * 0.5f * w.period), std::min (w.held, w.size) - frames); };
    const uint32_t need = std::min (longest, ((uint32_t) (1.07f * w.period) + frames + 8 + frames) & ~(frames - 1));
    if (fresh)
    {
        w.size = w.held = std::max (need, 3 * frames);
        w.write = 2 * frames;
        for (float* l : line) std::fill_n (l + frames - 4, frames + 4, 0.0f); // (the rest is not read before it is written)
        w.delay[0] = delays (0), w.delay[1] = delays (1);
        w.comb = combs();
        w.burst = std::max (16u, (uint32_t) w.period);
        w.sharp = 1.0f / (4.0f * (float) w.burst);
        w.pick = 0.05f + 0.95f * n.knob[3] * n.knob[3] * (0.4f + 0.6f * s.velocity);
        const float eighth = std::sqrt (std::sqrt (std::sqrt (w.pick / (2.0f - w.pick))));
        w.loud = 1.0f / (eighth * std::sqrt (eighth)); // (about the fifth root)
        const float octaves = std::log2 (n.rate / (w.period * 261.6f));
        w.loud *= octaves > 0.0f ? std::exp2 (0.3f * std::min (octaves, 4.0f)) : 1.0f; // a short string has less in it: a harder pick
        alignas (16) static constexpr float hz[4] { 103.0f, 202.0f, 385.0f, 749.0f }, narrow[4] { 9.0f, 8.0f, 7.0f, 6.0f }, up[4] { 0.9f, 1.1f, 0.9f, 0.7f };
        const F turn = mul (load (hz), all (2.0f * dsp::pi / n.rate)), per = reciprocal (load (narrow));
        w.box.tune (mul (turn, all (0.5f / dsp::pi)), mul (mul (turn, per), all (-0.5f * 1.442695f)), mul (mul (load (up), turn), per));
    }
    else if (need > w.size) // a slide down: longer rings, what is in them unrolled into the start
    {
        for (float* l : line) std::rotate (l, l + w.write, l + w.size), std::copy_n (l, beyond, l + need);
        w.write = w.size, w.size = need; // (`held` stays: a ring not yet full has nothing in the rest)
    }

    alignas (16) float in[frames] {}, sum[frames], box[frames] {};
    const uint32_t tail = w.burst + (uint32_t) (6.0f / w.pick);
    const bool picking = s.t < tail;
    if (picking)
    {
        U seeds = load (s.seeds);
        const Loop smooth (1.0f - w.pick);
        F last = load (w.picked);
        for (uint32_t i = 0; i < frames; i += 4)
        {
            F x = all (0.0f);
            if (s.t + i < w.burst)
            {
                // Down from the top to nothing: the turns so far are (what is left)^2 / 4 bursts.
                const float left = (float) (w.burst - s.t - i), sofar = left * left * w.sharp;
                alignas (16) static constexpr float step[4] { 0.0f, 1.0f, 2.0f, 3.0f }, square[4] { 0.0f, 1.0f, 4.0f, 9.0f };
                const F turns = mulAdd (mulSub (all (sofar - (float) (int32_t) sofar), load (step), all (2.0f * left * w.sharp)), load (square), all (w.sharp));
                x = mulAdd (mul (wave (turns), all (0.577f)), noise (seeds), all (0.707f));
            }
            store (in + i, mul (last = smooth (mul (x, all (w.pick)), last), all (w.loud)));
        }
        store (w.picked, last);
        store (s.seeds, seeds);
    }
    s.env[0] *= State::frame (slowFall (0.03f, n.rate));
    const float to[2] { delays (0), delays (1) };
    const bool moving = to[0] != w.delay[0] || to[1] != w.delay[1];
    const uint32_t combTo = combs();
    const Tap from[2] { Tap (w.delay[0]), Tap (w.delay[1]) }, onto[2] { Tap (to[0]), Tap (to[1]) };
    const uint32_t nearest = (uint32_t) std::min (std::min (from[0].back, from[1].back), std::min (onto[0].back, onto[1].back));
    const uint32_t run = std::min (frames, (nearest - 3) & ~3u); // no further than what is written by then
    const Loop dull (1.0f - w.damp), bend (-w.stiff);
    const F c = all (w.stiff);
    alignas (16) static constexpr float across[4] { 1.0f / frames, 2.0f / frames, 3.0f / frames, 4.0f / frames };
    auto place = [&] (uint32_t now, uint32_t back) { return now >= back ? now - back : now + w.size - back; };
    for (uint32_t i = 0; i < frames; i += run)
    {
        const uint32_t now = w.write + i, count = std::min (run, frames - i);
        for (int j = 0; j < 2; ++j)
        {
            float* const l = line[j];
            const float* const a = l + place (now, (uint32_t) from[j].back);
            const float* const b = l + place (now, (uint32_t) onto[j].back);
            // Before the pick has been round once there is nothing to read.
            const bool first = s.t + i + count + 3 <= (uint32_t) from[j].back, second = s.t + i + count + 3 <= (uint32_t) onto[j].back;
            const F g = all (w.damp * w.loss[j]), pick = all (share[j]);
            F last = load (w.dull[j]), x1 = load (w.bent[j][0]), y1 = load (w.bent[j][1]), y2 = load (w.bent[j][2]);
            for (uint32_t k = 0; k < count; k += 4)
            {
                F y = first ? all (0.0f) : from[j] (a + k);
                if (moving) y = mulAdd (y, less (second ? all (0.0f) : onto[j] (b + k), y), add (load (across), all ((float) (i + k) * (1.0f / frames))));
                y = dull (mul (y, g), last);
                if (w.stiff < 0.0f)
                {
                    const F u = y, before = y1;
                    y = bend (mulAdd (onward<3> (x1, u), u, c), y1);
                    x1 = u;
                    y = bend (mulAdd (onward<3> (before, y), y, c), y2);
                }
                else x1 = y1 = y2 = y;
                if (picking) y = mulAdd (y, load (in + i + k), pick);
                store (l + now + k, y);
            }
            store (w.dull[j], last), store (w.bent[j][0], x1), store (w.bent[j][1], y1), store (w.bent[j][2], y2);
            if (now < beyond) std::copy_n (l + now, count, l + w.size + now);
        }
        // Heard: both strings, less what they were where the pick sits.
        const float *near0 = line[0] + now, *near1 = line[1] + now;
        const uint32_t far = place (now, w.comb), farTo = place (now, combTo);
        const bool none = s.t + i + count <= w.comb, noneTo = s.t + i + count <= combTo;
        for (uint32_t k = 0; k < count; k += 4)
        {
            F gap = none ? all (0.0f) : add (load (line[0] + far + k), load (line[1] + far + k));
            if (combTo != w.comb)
            {
                const F then = noneTo ? all (0.0f) : add (load (line[0] + farTo + k), load (line[1] + farTo + k));
                gap = mulAdd (gap, less (then, gap), add (load (across), all ((float) (i + k) * (1.0f / frames))));
            }
            store (sum + i + k, less (add (load (near0 + k), load (near1 + k)), gap));
        }
    }
    w.delay[0] = to[0], w.delay[1] = to[1], w.comb = combTo;
    w.held = std::min (w.held + frames, w.size);
    w.write += frames;
    if (w.write >= w.size) w.write = 0;

    w.box.ring<true> (sum, box);
    const F body = all (2.0f * n.knob[6]), g = all (0.6f);
    F peak = all (0.0f);
    for (uint32_t i = 0; i < frames; i += 4)
    {
        const F x = mulAdd (load (sum + i), body, load (box + i));
        peak = highest (peak, size (x));
        store (s.out + i, mul (x, g));
    }
    s.done = (float) s.t > 0.05f * n.rate && ! picking && sumOf (peak) < gone; // the box too
}

// --- RAW TONE -------------------------------------------------------------------------------------------------------
// The same three sources, all swept now: the noise through two poles instead of one, with a little ring at PITCH, and
// the impulse one smooth beat of a wave at PITCH. A hit holds for the first tenth of its DECAY before it falls.
[[gnu::noinline]] inline void raw (State& s, const Note& n)
{
    const int source = (int) n.v[0];
    const float decay = std::max (0.002f, n.v[2]), sweep = n.v[3], per = dsp::cycle / n.rate, top = 0.45f * dsp::cycle;
    Fall bend (s.env[1], s.keep (0, decay, n.rate, [&] { return std::exp (-1.0f / (std::max (0.0005f, 0.3f * decay) * n.rate)); }), frames / 4);
    const bool holds = (float) s.t < 0.1f * decay * n.rate;
    const float before = s.env[0];
    Fall level (s.env[0], s.coef (1, 0.93f * decay, n.rate), frames / 4);
    if (holds) level.v = all (before), level.by = all (1.0f), s.env[0] = before;
    alignas (16) float x[frames];
    if (source == 1)
    {
        const float hz = std::min (n.hz * 2.0f * dsp::exp2Fast (sweep * s.env[1]), 0.45f * n.rate);
        if (hz != s.next) s.next = hz, s.colour.set (hz, 0.35f, n.rate);
        const float g = std::min (4.5f, 0.36f / std::sqrt (hz / n.rate));
        U seeds = load (s.seeds);
        for (uint32_t i = 0; i < frames; i += 4) store (x + i, noise (seeds));
        store (s.seeds, seeds);
        for (float& v : x) v = s.colour.low (v) * g;
    }
    else
    {
        U at = all (s.ph[0]);
        const F base = all (n.hz * per), far = all (sweep), most = all (top), none = all (0.0f), one = all (1.0f);
        const float past = std::min (18500.0f, 0.45f * n.rate) * per; // a pitch above hearing
        const F five = all (5.0f), perPast = all (5.0f / past);
        uint32_t before4 = s.ph[0];
        for (uint32_t i = 0; i < frames; i += 4)
        {
            const F by = lowest (mul (base, power (mul (far, bend.next()))), most);
            const U p = drums::walk (at, by);
            // It fades on the way there: a sweep held at the top would sit where the open filter rings.
            if (source == 0) store (x + i, mul (sineAt (p), clamp (mulSub (five, by, perPast), none, one)));
            else
            {
                const F half = sineAt (shift<1> (p)); // half a turn over the beat: up and back
                store (x + i, s.count != 0 ? all (0.0f) : mul (half, half));
                alignas (16) uint32_t now[4];
                store (now, p);
                for (uint32_t k = 0; k < 4 && s.count == 0; ++k)
                {
                    if (now[k] < before4)
                    {
                        s.count = 1;
                        std::fill (x + i + k, x + i + 4, 0.0f);
                    }
                    before4 = now[k];
                }
            }
        }
        alignas (16) uint32_t end[4];
        store (end, at);
        s.ph[0] = end[0];
    }
    const F g = all (source == 0 ? 0.9f : source == 1 ? 1.0f : 0.7f);
    for (uint32_t i = 0; i < frames; i += 4) store (s.out + i, mul (load (x + i), mul (level.next(), g)));
    s.done = s.env[0] < gone || s.count != 0;
}

// --- All of them ----------------------------------------------------------------------------------------------------
// What a voice keeps for the two that need more.
// --- RESO KICK ------------------------------------------------------------------------------------------------------
// A resonator struck by a pulse, as before. At the doubled rate the pulse has edges instead of a jump and DRIVE does not
// fold. The resonator leans on its own limiter while it is loud, so the note rounds off as it dies; DRIVE takes one side
// before the other, as a single transistor does; TONE falls twice as steeply; and ACCENT strikes harder, not only louder.
[[gnu::noinline]] inline void resonator (State& s, const Note& n)
{
    const float twice = 2.0f * n.rate, colour = n.knob[5], drive = n.knob[7], hit = n.knob[9] * s.velocity;
    if (s.t == 0) s.env[1] = 0.0f; // its level, which ATTACK brings up
    const float still = s.keep (0, n.v[2], twice, [&] { return std::exp (-1.0f / (std::max (0.0005f, n.v[2]) * twice)); });
    const float after = s.keep (1, colour, twice, [&] { return std::exp (-1.0f / ((0.00015f + 0.003f * colour) * twice)); });
    const float fades = s.coef (2, std::max (0.01f, n.v[3]), n.rate);
    alignas (16) float x[fast], y[frames], knock[fast];

    // The blow: a pulse, noisier and longer with COLOUR, and what it sets ringing two octaves up.
    const float ringing = std::fabs (s.colour.ic1) + std::fabs (s.colour.ic2);
    const bool struck = s.pulse > gone || ringing > gone;
    if (struck)
    {
        Fall e (s.pulse, after, groups);
        const F rough = all (1.4f * colour), plain = all (1.0f - colour);
        U seeds = load (s.seeds);
        for (uint32_t i = 0; i < fast; i += 4) store (knock + i, mul (e.next(), mulAdd (plain, noise (seeds), rough)));
        store (s.seeds, seeds);
        if (s.t == 0)
            for (int k = 0; k < 6; ++k) knock[k] *= 0.5f - 0.5f * dsp::sine ((uint32_t) (((float) k + 0.5f) / 12.0f * dsp::cycle) + quarter); // its edge
        const float at = std::min (4.0f * n.hz, 8000.0f);
        if (at != s.next) s.next = at, s.colour.set (at, 0.85f, twice);
        for (float& v : knock) v += 1.5f * s.colour.band (v);
    }

    // The resonator, falling into its pitch, under its envelope.
    const F base = all (n.hz * (dsp::cycle / twice)), most = all (0.2f * dsp::cycle), far = all (n.v[1] * (1.0f + 0.12f * hit)), one = all (1.0f);
    Fall bend (s.env[0], still, groups);
    float from = s.env[1], to;
    if (s.count == 0)
    {
        to = n.v[4] > 0.0f ? std::min (1.0f, from + (float) frames / (n.v[4] * n.rate)) : 1.0f;
        if (s.t == 0 && n.v[4] <= 0.0f) from = 1.0f;
        s.count = to >= 1.0f;
    }
    else to = from * State::frame (fades);
    s.env[1] = to;
    Line level (from, to, groups);
    const F pulse = all (n.knob[6] * (1.0f + 0.35f * hit)), leans = all (0.16f);
    U at = all (s.ph[0]);
    for (uint32_t i = 0; i < fast; i += 4)
    {
        const U p = drums::walk (at, lowest (mul (base, power (mul (far, bend.next()))), most));
        const F a = level.next(), o = sineAt (p);
        F v = mul (o, less (one, mul (mul (mul (a, a), leans), mul (o, o))));
        if (struck) v = mulAdd (v, pulse, load (knock + i));
        store (x + i, mul (v, a));
    }
    alignas (16) uint32_t end[4];
    store (end, at);
    s.ph[0] = end[0];

    // DRIVE, back to the rate, off zero, TONE.
    const float push = 1.0f + 25.0f * drive * drive * (1.0f + 0.5f * hit), aside = 0.45f * drive;
    const F g = all (push), lean = all (aside), rest = all (dsp::softClip (aside)), down = all (1.06f / (1.0f + 1.2f * drive));
    for (uint32_t i = 0; i < fast; i += 4) store (x + i, mul (less (drums::clip (mulAdd (lean, load (x + i), g)), rest), down));
    fm::halve (s, x, y, frames);
    centre (s, y, 0.9f, n.rate, 3.0f);
    const float corner = std::min (1.35f * n.v[8], 0.45f * n.rate);
    if (corner < 17000.0f)
    {
        if (s.tone.hz == 0.0f && s.t != 0) s.tone.svf.ic1 = 0.0f, s.tone.svf.ic2 = s.out[0]; // from open: on from here
        if (corner != s.tone.hz) s.tone.hz = corner, s.tone.svf.set (corner, 0.35f, n.rate);
        for (float& v : s.out) v = s.tone.svf.low (v);
    }
    else s.tone.hz = 0.0f;
    s.done = s.count != 0 && to < gone && s.pulse < gone && std::fabs (s.offset) < gone;
}

struct Extra
{
    Bank bank;
    Strings strings;
};
// `lines`: PLUCK's two rings; `shaft`: how far ORGAN's wheels have turned, in samples at
// their own speed, 24 bits of it after the point.
inline bool render (State& s, Extra& extra, uint8_t kind, const Note& note, float* lines, uint32_t longest, uint64_t shaft,
                    float* out, uint32_t n)
{
    for (uint32_t i = 0; i < n;)
    {
        if (s.at == frames)
        {
            s.over = s.done;
            switch (kind)
            {
                case Kind::gnd: raw (s, note); break;
                case Kind::terrain: terrain (s, note); break;
                case Kind::phase: phasebend (s, note); break;
                case Kind::vox: vowel (s, note); break;
                case Kind::modal: mallet (s, extra.bank, note); break;
                case Kind::pluck: pluck (s, extra.strings, note, lines, longest); break;
                case Kind::gendy: wanders (s, note); break;
                case Kind::pulsar: pulsar (s, note); break;
                case Kind::kick: resonator (s, note); break;
                default: organs (s, note, shaft); break;
            }
            if (s.t < 1u << 31) s.t += frames; // (a note held for days has no second start)
            s.at = 0;
        }
        const uint32_t m = std::min (n - i, frames - s.at);
        std::memcpy (out + i, s.out + s.at, m * sizeof (float));
        s.at += m, i += m;
    }
    return s.over;
}
} // namespace machine::tones
