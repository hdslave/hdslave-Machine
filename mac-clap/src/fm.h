// FM TONE's oscillators: four operators in eight algorithms, two of them heard as X and Y. They run at twice the
// host's rate, a block at a time and four samples at once, and a halfband filter brings the voice back to it. DRIVE
// bends the wave at the doubled rate too, before the filter. The README lists the sources and what is inferred.
//
// A block may be cut anywhere: every sample is worked out by the same operations wherever the cut falls, so the
// output does not depend on the host's block size.
#pragma once

#include "dsp.h"

#include <algorithm>
#include <cstring>
#include <type_traits>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace machine::fm
{
// Four floats or 32-bit phases at once.
namespace simd
{
#if defined(__ARM_NEON)
using F = float32x4_t;
using U = uint32x4_t;
inline F load (const float* p) { return vld1q_f32 (p); }
inline U load (const uint32_t* p) { return vld1q_u32 (p); }
inline void store (float* p, F a) { vst1q_f32 (p, a); }
inline void store (uint32_t* p, U a) { vst1q_u32 (p, a); }
inline F all (float a) { return vdupq_n_f32 (a); }
inline U all (uint32_t a) { return vdupq_n_u32 (a); }
inline F add (F a, F b) { return vaddq_f32 (a, b); }
inline U add (U a, U b) { return vaddq_u32 (a, b); }
inline F mul (F a, F b) { return vmulq_f32 (a, b); }
inline F mulAdd (F a, F b, F c) { return vmlaq_f32 (a, b, c); } // a + b * c
inline F mulSub (F a, F b, F c) { return vmlsq_f32 (a, b, c); } // a - b * c
// a + b * c where a is a product too: which of the two is fused is said here, not left to the compiler.
#if defined(__aarch64__)
inline F fused (F a, F b, F c) { return vfmaq_f32 (a, b, c); }
#else
inline F fused (F a, F b, F c) { return vmlaq_f32 (a, b, c); }
#endif
inline F clamp (F a, F lo, F hi) { return vminq_f32 (vmaxq_f32 (a, lo), hi); }
inline F reciprocal (F a)
{
    F r = vrecpeq_f32 (a);
    r = vmulq_f32 (r, vrecpsq_f32 (a, r));
    return vmulq_f32 (r, vrecpsq_f32 (a, r));
}
inline F halfTurns (U a) { return vcvtq_n_f32_s32 (vreinterpretq_s32_u32 (a), 31); }     // -1..1
inline U phase (F a) { return vreinterpretq_u32_s32 (vshlq_n_s32 (vcvtq_s32_f32 (a), 8)); } // from turns * 2^24
template <int bits> U shift (U a) { return vshrq_n_u32 (a, bits); }
template <int bits> F fraction (U a) { return vcvtq_n_f32_u32 (vandq_u32 (a, vdupq_n_u32 ((1u << bits) - 1)), bits); }
inline void duplicate (F a, F& lo, F& hi)
{
    const float32x4x2_t b = vzipq_f32 (a, a);
    lo = b.val[0], hi = b.val[1];
}
inline void split (const float* p, F& even, F& odd)
{
    const float32x4x2_t a = vld2q_f32 (p);
    even = a.val[0], odd = a.val[1];
}
// Four in a row, from the k-th of a's on into b's.
template <int k> F onward (F a, F b) { return vextq_f32 (a, b, k); }
// table[index[k]] and the point after it.
inline void pairs (const float* table, const uint32_t* index, F& at, F& next)
{
    const float32x4_t a = vcombine_f32 (vld1_f32 (table + index[0]), vld1_f32 (table + index[1]));
    const float32x4_t b = vcombine_f32 (vld1_f32 (table + index[2]), vld1_f32 (table + index[3]));
    const float32x4x2_t c = vuzpq_f32 (a, b);
    at = c.val[0], next = c.val[1];
}
#else
struct F { float v[4]; };
struct U { uint32_t v[4]; };
template <class R, class Op> R each (Op op) { R r; for (int k = 0; k < 4; ++k) r.v[k] = op (k); return r; }
inline F load (const float* p) { return each<F> ([&] (int k) { return p[k]; }); }
inline U load (const uint32_t* p) { return each<U> ([&] (int k) { return p[k]; }); }
inline void store (float* p, F a) { for (int k = 0; k < 4; ++k) p[k] = a.v[k]; }
inline void store (uint32_t* p, U a) { for (int k = 0; k < 4; ++k) p[k] = a.v[k]; }
inline F all (float a) { return { { a, a, a, a } }; }
inline U all (uint32_t a) { return { { a, a, a, a } }; }
inline F add (F a, F b) { return each<F> ([&] (int k) { return a.v[k] + b.v[k]; }); }
inline U add (U a, U b) { return each<U> ([&] (int k) { return a.v[k] + b.v[k]; }); }
inline F mul (F a, F b) { return each<F> ([&] (int k) { return a.v[k] * b.v[k]; }); }
inline F mulAdd (F a, F b, F c) { return each<F> ([&] (int k) { return a.v[k] + b.v[k] * c.v[k]; }); }
inline F mulSub (F a, F b, F c) { return each<F> ([&] (int k) { return a.v[k] - b.v[k] * c.v[k]; }); }
inline F fused (F a, F b, F c) { return mulAdd (a, b, c); }
inline F clamp (F a, F lo, F hi) { return each<F> ([&] (int k) { return std::min (std::max (a.v[k], lo.v[k]), hi.v[k]); }); }
inline F reciprocal (F a) { return each<F> ([&] (int k) { return 1.0f / a.v[k]; }); }
inline F halfTurns (U a) { return each<F> ([&] (int k) { return (float) (int32_t) a.v[k] * (1.0f / 2147483648.0f); }); }
inline U phase (F a) { return each<U> ([&] (int k) { return (uint32_t) (int32_t) a.v[k] << 8; }); }
template <int bits> U shift (U a) { return each<U> ([&] (int k) { return a.v[k] >> bits; }); }
template <int bits> F fraction (U a)
{
    return each<F> ([&] (int k) { return (float) (a.v[k] & ((1u << bits) - 1)) * (1.0f / (float) (1u << bits)); });
}
inline void duplicate (F a, F& lo, F& hi)
{
    lo = each<F> ([&] (int k) { return a.v[k / 2]; });
    hi = each<F> ([&] (int k) { return a.v[2 + k / 2]; });
}
inline void split (const float* p, F& even, F& odd) { for (int k = 0; k < 4; ++k) even.v[k] = p[2 * k], odd.v[k] = p[2 * k + 1]; }
template <int j> F onward (F a, F b) { return each<F> ([&] (int k) { return k + j < 4 ? a.v[k + j] : b.v[k + j - 4]; }); }
inline void pairs (const float* table, const uint32_t* index, F& at, F& next)
{
    for (int k = 0; k < 4; ++k) at.v[k] = table[index[k]], next.v[k] = table[index[k] + 1];
}
#endif
inline void twice (float* p, F a)
{
    F lo, hi;
    duplicate (a, lo, hi);
    store (p, lo);
    store (p + 4, hi);
}
} // namespace simd

// --- The algorithms ------------------------------------------------------------------------------------------------
enum Op : uint8_t { C, A, B1, B2 };
constexpr uint8_t bit (Op op) { return (uint8_t) (1u << op); }
struct Algorithm
{
    uint8_t mods[4];   // the operators (bits) that modulate C, A, B1 and B2
    uint8_t direct[2]; // heard in X and in Y at a steady level
    uint8_t shaped[2]; // heard in X and in Y through their envelope
    Op feedback;       // the operator that also modulates itself
    bool first;        // A is worked out before the Bs, which it modulates

    // The routes never change. Find each output's upstream operators once at
    // compile time, even when a host splits the audio at every sample.
    constexpr uint8_t sources (int side) const
    {
        uint8_t mask = direct[side] | shaped[side];
        for (int pass = 0; pass < 3; ++pass)
            for (int k = 0; k < 4; ++k)
                if (mask >> k & 1) mask |= mods[k];
        return mask;
    }
    struct Path { uint8_t live, direct, shaped; };
    Path paths[4] {
        {}, { sources (0), direct[0], shaped[0] }, { sources (1), direct[1], shaped[1] },
        { (uint8_t) (sources (0) | sources (1)), (uint8_t) (direct[0] | direct[1]), (uint8_t) (shaped[0] | shaped[1]) }
    };
};
inline constexpr Algorithm algorithms[8] = {
    { { bit (A) | bit (B1), 0, bit (B2), 0 }, { bit (C), bit (B1) }, { 0, 0 }, A, false },           // 1: A > C, B2 > B1 > C
    { { bit (A), 0, bit (B2), 0 }, { bit (C), bit (B1) }, { 0, 0 }, B2, false },                     // 2: A > C, B2 > B1
    { { bit (A), 0, bit (A), bit (A) }, { bit (C) | bit (B2), bit (B1) }, { 0, 0 }, A, true },       // 3: A > C, B1 and B2
    { { bit (A), bit (B1), bit (B2), 0 }, { bit (C), bit (B1) }, { 0, 0 }, B2, false },              // 4: B2 > B1 > A > C, tap B1 for Y
    { { bit (A), bit (B1) | bit (B2), bit (B2), 0 }, { bit (C), bit (A) }, { 0, 0 }, B1, false },    // 5: B2 > B1, both > A > C
    { { bit (A) | bit (B2), 0, bit (A) | bit (B2), 0 }, { bit (C), bit (B1) }, { 0, 0 }, A, true },  // 6: A and B2 > C and B1
    { { bit (A), 0, bit (B2), 0 }, { bit (C), 0 }, { bit (A), bit (B1) | bit (B2) }, A, false },      // 7: A > C, B2 > B1, both Bs shaped
    { { bit (A), 0, 0, 0 }, { bit (C), 0 }, { bit (B2), bit (B1) }, B1, false },                     // 8: A > C, B1 and B2 alone
};

constexpr uint32_t most = 32;             // frames in a call at most

// A pair of reflected taps on the FM sum. The two reads share one
// fractional position. Unlike Width, the return survives a mono fold.
struct Chorus
{
    uint32_t mask = 2047;
    float ring[2048] {};
    uint32_t write = 0, valid = 0, delaySum = 0, prime = 0;
    float scale = 0, tick = 0, slew = 0;
    float low = 0, pole = 0;
    // 12.20 samples. Even a 192 kHz tap fits and the moving address
    // stays in integer registers between control updates.
    static constexpr unsigned bits = 20, unit = 1u << bits;
    float phase = 0, depth = 0, wet = 0, step = 0;
    int32_t offset = 0, slope = 0;

    void reset()
    {
        write = valid = 0;
        low = 0.0f;
        phase = 0.17f;
        depth = wet = step = 0;
        offset = slope = 0;
    }
    void prepare (float rate)
    {
        // Round the sum so the midpoint can fall between two samples.
        // A 6.53 ms midpoint keeps the upper partials from cancelling
        // too deeply. Even at 192 kHz both reads fit the ring.
        scale = 0.001f * std::min (rate, 192000.0f);
        delaySum = (uint32_t) (2.0f * 6.53f * scale + 0.5f);
        // Half the longest read, rounded up including interpolation,
        // is shorter than the first possible return (4.53 ms at 8 kHz or above).
        // Use only the ring needed by the longest tap at this rate.
        mask = rate <= 56000.0f ? 511 : rate <= 112000.0f ? 1023 : 2047;
        prime = ((delaySum + 1) / 2 + (uint32_t) (2.0f * scale) + 3) / 2;
        pole = 1.0f - std::exp (-2.0f * dsp::pi * 80.0f / rate);
        tick = 1.0f / rate;
        slew = 1.0f - std::exp (-180.0f * most / rate);
        reset();
    }
    // Work out a linear segment only at boundaries of the engine grid.
    // Host splits pick up the same slope and position, even at a turn.
    void control (float mix, float speed, float amount, uint32_t frames)
    {
        auto triangle = [] (float p) { return 1.0f - 4.0f * std::fabs (p - 0.5f); };
        if (! valid)
        {
            depth = amount;
            offset = (int32_t) (scale * (depth * triangle (phase)) * unit);
        }
        float next = phase + speed * tick * (float) frames;
        if (next >= 1.0f) next -= 1.0f;
        phase = next;
        depth += slew * (amount - depth);
        const float inv = 1.0f / (float) frames;
        slope = (int32_t) ((scale * (depth * triangle (phase)) * unit - (float) offset) * inv);
        step = (0.5f * mix - wet) * (slew * inv);
    }
    // The delay moves by much less than a sample in most grid intervals.
    // Walk both pairs directly while both integer delays stay fixed.
    // The fixed-point fractions and their increments fit exactly in float.
    bool straight (float* l, float* r, uint32_t n)
    {
        const uint32_t lag = (delaySum << (bits - 1)) + (uint32_t) offset;
        const uint32_t a = lag >> bits;
        if (((lag + (n - 1) * (uint32_t) slope) >> bits) != a) return false;
        const uint32_t j = (write - a - 1) & mask, k = (write - delaySum + a) & mask;
        if (write + n > mask + 1) return false;
        if (std::max (j, k) + n > mask)
        {
            // At lower rates the unused part of the ring can mirror a
            // whole step. The short ring then wraps without per-sample
            // address arithmetic. Both reads precede the current writes.
            if (mask == 2047) return false;
            std::memcpy (ring + mask + 1, ring, most * sizeof (float));
        }
        float lo = low, gain = wet;
        const float hp = pole, ramp = step;
        float f = (float) (lag & (unit - 1)) * (1.0f / unit);
        const float df = (float) slope * (1.0f / unit);
        float prev = ring[j], other = ring[k];
        for (uint32_t i = 0; i < n; ++i)
        {
            const float one = ring[j + i + 1], two = ring[k + i + 1];
            const float pair = one + other, next = prev + two;
            prev = one;
            other = two;
            const float x = l[i];
            lo += hp * (x - lo);
            const float send = x - lo;
            ring[write + i] = send;
            const float y = x + gain * (0.5f * (pair + f * (next - pair)) - send);
            l[i] = y;
            r[i] = y;
            gain += ramp;
            f += df;
        }
        write = (write + n) & mask;
        low = lo;
        wet = gain;
        offset += (int32_t) n * slope;
        return true;
    }
    // While the taps are silent, fill the ring forward and erase one
    // pre-strike sample backward per frame. When the two spans cover
    // the longest read, all subsequent taps address valid history.
    void start (float* l, float* r, uint32_t n)
    {
        float lo = low, gain = wet;
        const float hp = pole, ramp = step;
        std::fill_n (ring + mask + 1 - write - n, n, 0.0f);
        for (uint32_t i = 0; i < n; ++i)
        {
            const float x = l[i];
            lo += hp * (x - lo);
            const float send = x - lo;
            ring[write + i] = send;
            l[i] = x - gain * send;
            r[i] = l[i];
            gain += ramp;
        }
        low = lo;
        wet = gain;
        offset += (int32_t) n * slope;
        write += n;
        valid += n;
    }
    void crossing (float* l, float* r, uint32_t n)
    {
        // The first read advances by one minus the slope, the reflected
        // read by one plus it. Complement the fractional part of the first
        // cursor to round up even when the delay is an integer.
        float lo = low, gain = wet;
        const float hp = pole, ramp = step;
        const uint32_t lag = (delaySum << (bits - 1)) + (uint32_t) offset;
        const uint32_t down = unit - (uint32_t) slope, up = unit + (uint32_t) slope;
        uint32_t left = (write << bits) + (unit - 1) - lag;
        uint32_t right = ((write - delaySum) << bits) + lag;
        for (uint32_t i = 0; i < n; ++i)
        {
            const float x = l[i];
            const uint32_t j = left >> bits, k = right >> bits;
            const float f = (float) (right & (unit - 1)) * (1.0f / unit);
            left += down;
            right += up;
            const float pair = ring[j & mask] + ring[k & mask];
            const float next = ring[(j - 1) & mask] + ring[(k + 1) & mask];
            // Send the upper band to the taps so the sub stays centered.
            lo += hp * (x - lo);
            const float send = x - lo;
            ring[write] = send;
            write = (write + 1) & mask;
            const float y = x + gain * (0.5f * (pair + f * (next - pair)) - send);
            l[i] = y;
            r[i] = y;
            gain += ramp;
        }
        low = lo;
        wet = gain;
        offset += (int32_t) n * slope;
    }
    [[gnu::noinline]] void apply (float* l, float* r, uint32_t n, uint32_t at, float mix, float speed, float amount)
    {
        if (!r) r = l; // a mono return is identical on both channels
        if (!at || !valid) control (mix, speed, amount, most - at);
        if (valid < prime)
        {
            const uint32_t count = std::min (n, prime - valid);
            start (l, r, count);
            l += count;
            r += count;
            at += count;
            n -= count;
        }
        if (n && !straight (l, r, n)) crossing (l, r, n);
        if (at + n == most && mix == 0.0f && wet < 1e-6f) reset();
    }
};

// FM bus width. Two independent, slowly moving taps of the upper band
// add a difference signal only. No second set of operators or filters.
// Reset invalidates the history in constant time, even during playback.
struct Width
{
    static constexpr uint32_t size = 4096, mask = size - 1;
    float ring[size + 1] {}; // mirror sample zero for a two-sample read at the wrap
#if !(MACHINE_SP16 && defined(__ARM_NEON) && ! defined(__aarch64__))
    uint32_t write = 0, valid = 0, phase[2] {}, inc[2] {};
#endif
    float low = 0.0f, gain = 0.0f, highPass = 0.0f, slew = 0.0f, scale = 0.0f;
    float bass = 0.0f, body = 0.0f, focus = 0.0f, narrow = 0.0f;
#if MACHINE_SP16 && defined(__ARM_NEON) && ! defined(__aarch64__)
    // Every machine checks valid even when width is idle. Keep the counters
    // next to the engine parameters so a drum hit can reuse their cache line.
    uint32_t write = 0, valid = 0, phase[2] {}, inc[2] {};
#endif
    void reset()
    {
        bass = body = focus = narrow = 0.0f;
        write = valid = phase[0] = 0;
        phase[1] = 0x40000000u;
        low = gain = 0.0f;
    }
    void prepare (float rate)
    {
        scale = std::min (rate, 192000.0f) * 0.001f;
        highPass = 1.0f - std::exp (-2.0f * dsp::pi * 180.0f / rate);
        slew = 1.0f - std::exp (-250.0f / rate);
        inc[0] = dsp::step (0.37f, 1.0f / rate);
        inc[1] = dsp::step (0.53f, 1.0f / rate);
    }
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    // The shortest tap is over 59 frames even at 8 kHz. All 32 reads
    // precede this block's writes, including on the first trip around.
    simd::F tap4 (int k, float ms, uint32_t i)
    {
        using namespace simd;
        const U lanes = { 0, 1, 2, 3 };
        const U p = vmlaq_u32 (all (phase[k]), lanes, all (inc[k]));
        phase[k] += inc[k] * 4;
        alignas (16) uint32_t index[4];
        store (index, shift<21> (p));
        F a, b;
        pairs (dsp::sineTable.v, index, a, b);
        const F wave = fused (a, vsubq_f32 (b, a), fraction<21> (p));
        const F lag = mul (all (scale), fused (all (ms), all (0.82f), wave));
        const U delay = vcvtq_u32_f32 (lag);
        const U pos = vsubq_u32 (add (all (write + i - 1), lanes), delay);
        store (index, vandq_u32 (pos, all (mask)));
        pairs (ring, index, b, a);
        const F y = fused (a, vsubq_f32 (b, a), vsubq_f32 (lag, vcvtq_f32_u32 (delay)));
        return vbslq_f32 (vcltq_u32 (delay, add (all (valid + i), lanes)), y, all (0.0f));
    }
#endif
    float tap (int k, float ms, uint32_t offset)
    {
        const float lag = std::max (1.0f, scale * (ms + 0.82f * dsp::sine (phase[k])));
        phase[k] += inc[k];
        const auto delay = (uint32_t) lag;
        if (delay >= valid + offset) return 0.0f;
        const float a = ring[(write + offset - delay) & mask], b = ring[(write + offset - delay - 1) & mask];
        return a + (b - a) * (lag - (float) delay);
    }
    void apply (float* l, float* r, uint32_t n, float amount, float cut)
    {
        const float target = 0.16f * amount * (1.0f - cut * narrow);
#if defined(__ARM_NEON) && ! defined(__aarch64__)
        alignas (16) float side[most];
        ring[size] = ring[0];
        const uint32_t batch = (n + 3) & ~3u;
        for (uint32_t i = 0; i < batch; i += 4)
        {
            const auto a = tap4 (0, 8.3f, i), b = tap4 (1, 14.7f, i);
            simd::store (side + i, vsubq_f32 (a, b));
        }
        // A note-off can split the last group. Discard the padded
        // positions and continue from the first unplayed frame.
        phase[0] -= inc[0] * (batch - n);
        phase[1] -= inc[1] * (batch - n);
#endif
        for (uint32_t i = 0; i < n; ++i)
        {
            const float x = 0.5f * (l[i] + r[i]);
            low += highPass * (x - low);
            gain += slew * (target - gain);
#if defined(__ARM_NEON) && ! defined(__aarch64__)
            const float difference = side[i];
            const float diff = difference * gain;
#else
            const float difference = tap (0, 8.3f, i) - tap (1, 14.7f, i);
#endif
            // Extra poles only in the delay send. Crossfade there so a
            // moving cut never retunes a tap or changes the mono signal.
            float send = x - low;
            if (cut > 0.0f || focus > 0.0f)
            {
                focus += slew * (cut - focus);
                bass += highPass * (send - bass);
                body += highPass * (send - bass - body);
                send -= focus * (bass + body);
                if (cut == 0.0f && focus < 1e-6f) focus = bass = body = 0.0f;
            }
            ring[(write + i) & mask] = send;
#if defined(__aarch64__) && defined(__clang__)
            // Keep the original single rounding on Apple silicon, including
            // when the extra filtering changes the compiler's contraction.
            l[i] = std::fma (difference, gain, l[i]);
            r[i] = std::fma (-difference, gain, r[i]);
#else
#if ! defined(__ARM_NEON) || defined(__aarch64__)
            const float diff = difference * gain;
#endif
            l[i] += diff;
            r[i] -= diff;
#endif
        }
        write = (write + n) & mask;
        valid = std::min (size, valid + n);
    }
};

// --- The waves -----------------------------------------------------------------------------------------------------
// HARM steps through 26 waves and passes smoothly from each to the next. A wave is a sine plus some of its partials,
// partial k at 1/k: a saw built up to its eighth partial and thinned out again, then a square to its eleventh, then
// three bell-like ones. Bit k - 1 is partial k; wave 0 is the sine.
constexpr int waveCount = 27, waveBits = 10, waveSize = 1 << waveBits;
constexpr uint16_t partials (std::initializer_list<int> list)
{
    uint16_t bits = 0;
    for (int k : list) bits = (uint16_t) (bits | 1u << (k - 1));
    return bits;
}
inline constexpr uint16_t waves[waveCount] = {
    partials ({ 1 }),
    partials ({ 1, 2 }), partials ({ 1, 2, 3 }), partials ({ 1, 2, 3, 4 }), partials ({ 1, 2, 3, 4, 5 }),
    partials ({ 1, 2, 3, 4, 5, 6 }), partials ({ 1, 2, 3, 4, 5, 6, 7 }), partials ({ 1, 2, 3, 4, 5, 6, 7, 8 }),
    partials ({ 1, 3, 4, 5, 6, 7, 8 }), partials ({ 1, 4, 5, 6, 7, 8 }), partials ({ 1, 5, 6, 7, 8 }), partials ({ 1, 6, 7, 8 }),
    partials ({ 1, 7, 8 }), partials ({ 1, 8 }),
    partials ({ 1, 3, 8 }),
    partials ({ 1, 3 }), partials ({ 1, 3, 5 }), partials ({ 1, 3, 5, 7 }), partials ({ 1, 3, 5, 7, 9 }), partials ({ 1, 3, 5, 7, 9, 11 }),
    partials ({ 1, 5, 7, 9, 11 }), partials ({ 1, 5 }), partials ({ 1, 5, 9 }), partials ({ 1, 5, 9, 11 }),
    partials ({ 1, 4 }), partials ({ 1, 4, 7 }), partials ({ 1, 4, 7, 10 }),
};
struct Waves
{
    float v[waveCount][waveSize + 1];
    Waves()
    {
        for (int w = 0; w < waveCount; ++w)
            for (uint32_t i = 0; i <= (uint32_t) waveSize; ++i)
            {
                float sum = 0.0f;
                for (uint32_t k = 1; k <= 11; ++k)
                    if (waves[w] >> (k - 1) & 1) sum += dsp::sine (i * k << (32 - waveBits)) / (float) k;
                v[w][i] = sum;
            }
    }
};
#if MACHINE_SP16 && defined(__ARM_NEON) && ! defined(__aarch64__)
// Keep feedback sine reads away from the active operator buffers in the
// ARMv7 data cache. The waveform contents and row order stay fixed.
alignas (2048)
#endif
inline const Waves waveTables {};
// The wave at one position of HARM (0..26), worked out again only when that moves.
struct Wave
{
    float at = -1.0f;
    alignas (16) float v[waveSize + 4];
    const float* get (float position)
    {
        if (at == position) return v;
        at = position;
        const int w = std::min (waveCount - 2, (int) position);
        const float* a = waveTables.v[w];
        const float* b = waveTables.v[w + 1];
        const simd::F t = simd::all (position - (float) w), s = simd::all (1.0f - (position - (float) w));
        for (int i = 0; i < waveSize; i += 4) simd::store (v + i, simd::mulAdd (simd::mul (simd::load (a + i), s), simd::load (b + i), t));
        v[waveSize] = v[0];
        return v;
    }
};

// --- What the knobs mean -------------------------------------------------------------------------------------------
constexpr float indexTurns = 1.5f;     // a level at full: a turn and a half of phase
constexpr float fastest = 0.35f;       // of the host's rate: how fast an operator may move (contain)
constexpr float outLevel = 0.4f;       // peaks as the first engine's

// FDBK in turns: by three tenths a sine has become a saw, past the middle it breaks up, and the end is noise. The loop
// holds up to 0.2, where the saw is as good as full.
inline float feedbackTurns (float x)
{
    const float rise = std::min (x * (1.0f / 0.33f), 1.0f), cube = x * x * x;
    // More edge midway from saw to noise. Leave both ends of that transition alone.
    const float d = 4.0f * (x - 0.5f), middle = std::max (0.0f, 1.0f - d * d);
    return 0.2f * rise * rise * (3.0f - 2.0f * rise) + 0.07f * middle * middle + 1.55f * cube * cube * x;
}

// DETUNE raises A and B2 at different rates. The offset is in ratio units, independent of the chosen ratio.
inline float detuneRatio (float x)
{
    const float cube = x * x * x;
    return x * (0.001f + 0.097f * cube * cube);
}
inline float detuneB2 (float x)
{
    const float square = x * x;
    return 0.125f * x * square * square;
}
// B LEV sets both Bs: B1 rises alone, hands over to B2, and comes back beside it.
inline void levelsB (float x, float& b1, float& b2)
{
    constexpr float one = 43.0f / 127.0f, two = 85.0f / 127.0f, dip = 0.09f;
    if (x < one) b1 = x / one, b2 = 0.0f;
    else if (x < two) b2 = (x - one) / (two - one), b1 = 1.0f + (dip - 1.0f) * b2;
    else b1 = dip + (1.0f - dip) * (x - two) / (1.0f - two), b2 = 1.0f;
}

// Partials raise how fast a wave moves: this is the square of by how much, at one position of HARM.
inline float busyness (float position)
{
    const int w = std::min (waveCount - 2, (int) position);
    auto count = [] (uint16_t bits) { int n = 0; for (; bits != 0; bits = (uint16_t) (bits & (bits - 1))) ++n; return (float) n; };
    const float a = count (waves[w]);
    return a + (count (waves[w + 1]) - a) * (position - (float) w);
}

// How much of its level each modulator (A, B1, B2) keeps. A wave bent by a fast one spreads far past hearing, and past
// the doubled rate it would fold back as tones that follow no key. So each operator may move only `most` hertz fast
// (as a root mean square), and where its modulators ask for more they give way together. It is reached by deep stacks
// and by high notes at high levels, never by an ordinary patch. `depth`: the three now, in radians.
inline bool contain (const Algorithm& route, const float* hz, const float* busy, float feedback, const float* depth, float most, float* keep)
{
    static constexpr Op orders[2][4] = { { B2, B1, A, C }, { A, B2, B1, C } };
    const float limit = most * most;
    bool unrestricted = true;
    float moves[4] {}; // squared
    keep[0] = keep[1] = keep[2] = 1.0f;
    for (const Op op : orders[route.first])
    {
        float sum = 0.0f;
        for (int k = A; k <= B2; ++k)
            if (route.mods[op] >> k & 1) sum += 0.5f * depth[k - 1] * depth[k - 1] * moves[k];
        float own = hz[op] * hz[op] * busy[op];
        if (op == route.feedback) own *= 1.0f + 4.0f * feedback * feedback;
        sum *= busy[op];
        if (own + sum > limit && sum > 0.0f)
        {
            const float room = std::max (0.0f, limit - own), part = std::sqrt (room / sum);
            for (int k = A; k <= B2; ++k)
                if (route.mods[op] >> k & 1) keep[k - 1] = std::min (keep[k - 1], part);
            unrestricted = false;
            sum = room;
        }
        moves[op] = own + sum;
    }
    return unrestricted;
}

// What a sub-block plays with.
struct Settings
{
    int algorithm = 0;
    uint32_t inc[4] {};             // the operators' phase steps at the doubled rate
    const float* carrier = nullptr; // C's wave, and A and B1's (null: the plain sine)
    float partials = 1.0f;          // how much of C's wave is more than its sine
    const float* modulator = nullptr;
    float feedback = 0.0f;          // in turns
    float index = 0.0f;             // turns of phase for a level of 1
};

// What moves across a sub-block, at its two ends.
struct Ramp
{
    float from = 0.0f, to = 0.0f;
    void next (float value) { from = to, to = value; }
    bool still() const { return from == 0.0f && to == 0.0f; }
    bool steady() const { return from == to; }
};
// Bend the product of level and envelope. The linear part keeps quiet notes moving,
// the fourth power brings the upper partials in late. Factor out the knob once per
// tuning change so fast envelopes need only multiplies and adds.
struct Response
{
    float linear = 0.0f, fourth = 0.0f;
    float audible = 0.0f; // gain of an operator heard directly through its envelope, independent of FM index
    float at (float e) const { return e * (linear + fourth * (e * e * e)); }
    void scale (float gain) { linear *= gain, fourth *= gain; }
};
inline Response response (float level)
{
    const float square = level * level;
    return { 0.1f * level, 0.9f * square * square, level };
}

struct State
{
    Response level[3], previous[3]; // A, B1 and B2
    uint8_t outputs = 0, active = 0, gates = 0; // gate bits 0 and 1 hold A and B respectively
    Ramp env[2], depth[3];          // the envelopes, and the levels through them, while `ramps`
    Ramp mix[2];                    // X and Y
    Ramp push, makeup;              // DRIVE's gains, into it and out
    bool driving = false, turns = false; // DRIVE on, and on its way there or back in this sub-block
    bool ramps = false;             // the envelopes are slow enough to go straight across this sub-block
    float even[8] {}, odd[12] {};   // the halfband filter's past
    float x1 = 0.0f, y1 = 0.0f;     // the offset filter's
    float loop[4] {};               // the last outputs of the operator FDBK feeds
    // Per voice. Velocity and sample rate stay fixed until the next strike.
    float tuning[12] {}, bound[2] {};
    bool unrestricted = false, changed = false;
    // A per-strike pitch fall. Sample its fourth-power curve in octaves
    // at the center of each control interval, including a partial first
    // interval. Host splits never advance it. At rest use the exact key.
    float drop = 0.0f, dropStep = 0.0f;
    uint32_t dropAge = 0;
    float fallingPitch (float hz, uint32_t frames)
    {
        const float left = 1.0f - ((float) dropAge + 0.5f * (float) frames) * dropStep;
        if (left <= 0.0f)
        {
            drop = 0.0f;
            return hz;
        }
        dropAge += frames;
        const float square = left * left;
        return hz * dsp::exp2Fast (drop * square * square);
    }
    // A single triangle per strike. It starts and ends at the patch MIX,
    // leaving the regular LFO free to move another control.
    float sweep = 0.0f, step = 0.0f, depthMix = 0.0f;
    // Normalize at the first control point of the actual amp release.
    // Settle at one fifth of that level. This leaves the rest of the
    // fade at a fixed balance, with no more per-tick gain changes.
    float releaseMix = 0.0f, releaseScale = 0.0f;
    float air = 0.0f, airCut = 0.0f, airTail = 0.0f;
    float released (float base, float amp)
    {
        if (releaseScale == 0.0f) releaseScale = 1.0f / std::max (amp, 1e-8f);
        const float level = amp * releaseScale;
        // Let the low end recede after the first 20 dB of release.
        // Change only the existing DC blocker, on the same control grid
        // as the mix. The coefficient is held across host splits.
        if (air > 0.0f && level < 0.1f)
        {
            const float fade = 1.0f - std::sqrt (10.0f * level);
            airCut = air * std::min (0.55f, fade * fade);
            // Bend toward silence only in the last part of the fade.
            // Stay relative to the key-up level even on a short note.
            const float tail = std::max (0.0f, 1.0f - 62.0f * level);
            airTail = air * tail * tail;
        }
        if (releaseMix == 0.0f) return base;
        // ARM64 used one rounding for the release mix before Air
        // needed a separate copy of the normalized amp level.
#if defined(__aarch64__) && defined(__ARM_FEATURE_FMA)
        const float t = std::clamp (1.25f * std::fma (-amp, releaseScale, 1.0f), 0.0f, 1.0f);
#else
        const float t = std::clamp (1.25f * (1.0f - level), 0.0f, 1.0f);
#endif
        return std::clamp (base + releaseMix * (t * t), 0.0f, 1.0f);
    }
    float mixAt (float base, uint32_t frames)
    {
        if (depthMix == 0.0f) return base;
        const float tri = sweep < 0.25f ? 4.0f * sweep : 2.0f * std::fabs (2.0f * sweep - 1.5f) - 1.0f;
        const float value = std::clamp (base + depthMix * tri, 0.0f, 1.0f);
        sweep += step * (float) frames;
        if (sweep >= 1.0f) depthMix = 0.0f;
        return value;
    }
};

// The envelopes A and B: rise, then fall to END.
struct Envelopes
{
    const float* attack;
    const float* decay;
    const float* end;
    bool paired; // algorithm 7 taps both operator envelopes before the modulation levels

    float fall (int k, float level) const
    {
        if (! paired) return decay[k];
        // In 7 the taps start near full level, then fall more quickly as
        // they approach END. Keep the A shoulder longer than the B pair.
        const float rate = k == 0 ? 0.75f * (1.0f - 0.9375f * level) : 1.0f - 0.875f * level;
        return 1.0f - rate * (1.0f - decay[k]);
    }
};

constexpr uint32_t fast = 2 * most;       // and samples at the doubled rate
constexpr float phaseUnit = 16777216.0f;  // a turn, as simd::phase takes it

// sin (pi t) for t in -1..1, within 7e-6.
inline simd::F sine (simd::F t)
{
    using namespace simd;
    const F u = mul (t, t);
    const F w = mulSub (t, t, u);
    F p = mulAdd (all (0.517491217f), all (-0.0636897795f), u);
    p = mulAdd (all (-2.02477308f), p, u);
    p = mulAdd (all (3.14152114f), p, u);
    return mul (w, p);
}

// One operator's way into another: its wave, and how deep, as a ramp or (an envelope too fast for one) per sample.
struct Source
{
    const float* wave;
    const float* depths;
    simd::F from, step;
};
// An operator's phases, bent by its sources, eight samples at a time to `put`.
enum Depths { ramped, exactly, steady };
template <int sources, Depths depths, class Put>
void run (uint32_t phase, uint32_t inc, const Source* by, uint32_t at, uint32_t n, Put put)
{
    using namespace simd;
    const uint32_t first[4] = { phase, phase + inc, phase + 2 * inc, phase + 3 * inc };
    const float times[4] = { (float) (2 * at + 1), (float) (2 * at + 2), (float) (2 * at + 3), (float) (2 * at + 4) };
    U a = load (first);
    F t = load (times);
    const U step = all (4 * inc);
    const F four = all (4.0f);
    auto next = [&] (uint32_t i) {
        U bent = a;
        if constexpr (sources > 0)
        {
            auto deep = [&] (const Source& s) {
                if constexpr (depths == exactly) return load (s.depths + i);
                else if constexpr (depths == steady) return s.from;
                else return mulAdd (s.from, s.step, t);
            };
            F sum = mul (load (by[0].wave + i), deep (by[0]));
            if constexpr (sources > 1) sum = mulAdd (sum, load (by[1].wave + i), deep (by[1]));
            bent = add (a, simd::phase (sum));
            if constexpr (depths == ramped) t = add (t, four);
        }
        a = add (a, step);
        return bent;
    };
    for (uint32_t i = 0; i < n; i += 8)
    {
        const U x = next (i), y = next (i + 4);
        put (i, x, y);
    }
}
template <class Put>
void run (uint32_t phase, uint32_t inc, const Source* by, int sources, Depths depths, uint32_t at, uint32_t n, Put put)
{
    if (sources == 0) run<0, steady> (phase, inc, by, at, n, put);
    else if (sources == 1)
        depths == exactly ? run<1, exactly> (phase, inc, by, at, n, put)
        : depths == steady ? run<1, steady> (phase, inc, by, at, n, put) : run<1, ramped> (phase, inc, by, at, n, put);
    else
        depths == exactly ? run<2, exactly> (phase, inc, by, at, n, put)
        : depths == steady ? run<2, steady> (phase, inc, by, at, n, put) : run<2, ramped> (phase, inc, by, at, n, put);
}
inline simd::F interpolateWave (const float* wave, const uint32_t* index, simd::U phase)
{
    using namespace simd;
    F at, next;
    pairs (wave, index, at, next);
    const F t = fraction<32 - waveBits> (phase);
    return mulAdd (mulSub (at, at, t), next, t);
}
// With no modulation, step the table addresses directly while advancing
// the four interpolation fractions in parallel. No phase buffer is needed.
inline void readFreeWave (float* out, const float* table, uint32_t phase, uint32_t inc, uint32_t n)
{
    using namespace simd;
    constexpr int below = 32 - waveBits;
    const uint32_t first[4] = { phase, phase + inc, phase + 2 * inc, phase + 3 * inc };
    U a = load (first);
    const U step = all (4 * inc);
    for (uint32_t i = 0; i < n; i += 4)
    {
        const uint32_t index[4] = { phase >> below, (phase + inc) >> below, (phase + 2 * inc) >> below, (phase + 3 * inc) >> below };
        store (out + i, interpolateWave (table, index, a));
        a = add (a, step);
        phase += 4 * inc;
    }
}
inline void readWave (float* out, const uint32_t* p, const float* wave, uint32_t n)
{
    using namespace simd;
    for (uint32_t i = 0; i < n; i += 4)
    {
        const U a = load (p + i);
        alignas (16) uint32_t index[4];
        store (index, shift<32 - waveBits> (a));
        store (out + i, interpolateWave (wave, index, a));
    }
}
// The operator that modulates itself, from the mean of its outputs two and three back. The one just before would leave
// nothing to work out side by side; this way two samples go at once, for the same saw. `past`: its last four.
// Only algorithm 5 can modulate the loop with another operator. For an
// independent loop, advance the two phases here and broadcast fixed feedback.
enum class Feedback { constant, moving, modulated };
template <Feedback mode>
inline void looped (float* out, const float* wave, float* past, uint32_t n, uint32_t start, uint32_t inc, float gain,
                    const uint32_t* p = nullptr, const float* depth = nullptr)
{
    constexpr bool independent = mode != Feedback::modulated, fixed = mode == Feedback::constant;
    constexpr int below = 32 - waveBits;
#if defined(__ARM_NEON)
    uint32x2_t pos = vset_lane_u32 (start + inc, vdup_n_u32 (start), 1);
    float32x2_t before = vld1_f32 (past), last = vld1_f32 (past + 2);
    const uint32x2_t mask = vdup_n_u32 ((1u << below) - 1);
#if defined(__GNUC__) && !defined(__clang__) && defined(__arm__)
#pragma GCC unroll 4
#endif
    for (uint32_t i = 0; i < n; i += 2)
    {
        const uint32x2_t base = independent ? pos : vld1_u32 (p + i);
        const float32x2_t amount = fixed ? vdup_n_f32 (gain) : vld1_f32 (depth + i);
        if constexpr (independent) pos = vadd_u32 (pos, vdup_n_u32 (2 * inc));
        const float32x2_t sum = vadd_f32 (last, vext_f32 (before, last, 1));
        const int32x2_t bend = vshl_n_s32 (vcvt_s32_f32 (vmul_f32 (amount, sum)), 8);
        const uint32x2_t a = vadd_u32 (base, vreinterpret_u32_s32 (bend)), index = vshr_n_u32 (a, below);
        const float32x2_t t = vcvt_n_f32_u32 (vand_u32 (a, mask), below);
        const float32x2x2_t two = vuzp_f32 (vld1_f32 (wave + vget_lane_u32 (index, 0)), vld1_f32 (wave + vget_lane_u32 (index, 1)));
        before = last;
        last = vmla_f32 (vmls_f32 (two.val[0], two.val[0], t), two.val[1], t);
        vst1_f32 (out + i, last);
    }
    vst1_f32 (past, before), vst1_f32 (past + 2, last);
#else
    float y[4] = { past[0], past[1], past[2], past[3] };
    for (uint32_t i = 0; i < n; ++i)
    {
        const uint32_t base = independent ? start + inc * i : p[i];
        const float amount = fixed ? gain : depth[i];
        const uint32_t phase = base + ((uint32_t) (int32_t) (amount * (y[2] + y[1])) << 8);
        const float* at = wave + (phase >> below);
        const float t = (float) (int32_t) (phase & ((1u << below) - 1)) * (1.0f / (float) (1u << below));
        y[0] = y[1], y[1] = y[2], y[2] = y[3];
        y[3] = out[i] = at[0] - at[0] * t + at[1] * t;
    }
    for (int k = 0; k < 4; ++k) past[k] = y[k];
#endif
}

// The 23-tap halfband filter that takes the doubled rate down: flat to 18 kHz of 48, 54 dB down from 30. Four samples of
// it: `e` and `o` are the even and the odd ones, 0 the newest four.
inline simd::F halved (simd::F e2, simd::F e1, simd::F o3, simd::F o2, simd::F o1, simd::F o0)
{
    using namespace simd;
    constexpr float taps[6] = { 0.31396919f, -0.093640393f, 0.044624977f, -0.022048646f, 0.009917095f, -0.0037966834f };
    F sum = fused (mul (add (onward<2> (o2, o1), onward<3> (o2, o1)), all (taps[0])), onward<3> (e2, e1), all (0.5f));
    sum = mulAdd (sum, add (onward<1> (o2, o1), o1), all (taps[1]));
    sum = mulAdd (sum, add (o2, onward<1> (o1, o0)), all (taps[2]));
    sum = mulAdd (sum, add (onward<3> (o3, o2), onward<2> (o1, o0)), all (taps[3]));
    sum = mulAdd (sum, add (onward<2> (o3, o2), onward<3> (o1, o0)), all (taps[4]));
    return mulAdd (sum, add (onward<1> (o3, o2), o0), all (taps[5]));
}
template <class Past>
inline void halve (Past& s, const float* in, float* out, uint32_t n)
{
    using namespace simd;
    F e2 = load (s.even), e1 = load (s.even + 4), o3 = load (s.odd), o2 = load (s.odd + 4), o1 = load (s.odd + 8);
    uint32_t i = 0;
    for (; i + 4 <= n; i += 4)
    {
        F e0, o0;
        split (in + 2 * i, e0, o0);
        store (out + i, halved (e2, e1, o3, o2, o1, o0));
        e2 = e1, e1 = e0, o3 = o2, o2 = o1, o1 = o0;
    }
    if (i < n)
    {
        // The mixer pads the last four. Shift only the real samples
        // into history when an event cuts across a group.
        F e0, o0;
        split (in + 2 * i, e0, o0);
        store (out + i, halved (e2, e1, o3, o2, o1, o0));
        auto save = [&] (auto offset) {
            constexpr int k = decltype (offset)::value;
            store (s.even, onward<k> (e2, e1));
            store (s.even + 4, onward<k> (e1, e0));
            store (s.odd, onward<k> (o3, o2));
            store (s.odd + 4, onward<k> (o2, o1));
            store (s.odd + 8, onward<k> (o1, o0));
        };
        if (n - i == 1) save (std::integral_constant<int, 1> {});
        else if (n - i == 2) save (std::integral_constant<int, 2> {});
        else save (std::integral_constant<int, 3> {});
        return;
    }
    store (s.even, e2), store (s.even + 4, e1);
    store (s.odd, o3), store (s.odd + 4, o2), store (s.odd + 8, o1);
}

inline bool sameTuning (const float* saved, const float (&key)[12])
{
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    // Compare the twelve tuning words exactly, including the sign of zero.
    // Keep this per-voice check inside the render loop on ARMv7.
    auto changed = [&] (int i) {
        return veorq_u32 (vreinterpretq_u32_f32 (vld1q_f32 (saved + i)), vreinterpretq_u32_f32 (vld1q_f32 (key + i)));
    };
    const uint32x4_t diff = vorrq_u32 (changed (0), vorrq_u32 (changed (4), changed (8)));
    const uint32x2_t pair = vorr_u32 (vget_low_u32 (diff), vget_high_u32 (diff));
    return vget_lane_u64 (vreinterpret_u64_u32 (pair), 0) == 0;
#else
    return std::memcmp (saved, key, sizeof (key)) == 0;
#endif
}
// Without limiting, smaller envelopes cannot raise the sum of squared
// speeds in contain(). With limiting, require the exact envelope pair.
inline bool tuned (const State& s, const float (&key)[12], float a, float b)
{
    const bool fits = s.unrestricted ? a <= s.bound[0] && b <= s.bound[1] : a == s.bound[0] && b == s.bound[1];
    return fits && sameTuning (s.tuning, key);
}

// How much of C's partials is left as it climbs: past an eighth of the rate the high ones would fold back, and of the rest
// all but the second are past hearing.
inline float partialsLeft (float turns) { return std::max (0.0f, std::min (1.0f, (0.16f - turns) * 25.0f)); }

// DRIVE at the start of a sub-block. Turned on or off under a note it goes across, with its gains as they are when it is on.
inline void drive (State& s, bool on, float push, float makeup, bool fresh)
{
    s.turns = ! fresh && on != s.driving;
    s.push.next (on ? push : s.push.to), s.makeup.next (on ? makeup : s.makeup.to);
    if (fresh || s.turns) s.push.from = s.push.to, s.makeup.from = s.makeup.to;
    s.driving = on;
}

// Note-off can cut a 32-frame ramp. Recover the levels at that frame
// before switching to the per-frame path for the remainder of the step.
inline void release (State& s, float* env, uint8_t* stage, uint32_t at)
{
    if (at && s.ramps)
    {
        const float t = (float) at / most;
        for (int k = 0; k < 2; ++k)
            env[k] = s.env[k].from + (s.env[k].to - s.env[k].from) * t;
        s.ramps = false;
        for (int k = 0; k < 3; ++k)
            if (s.previous[k].linear || s.level[k].linear) s.active |= (uint8_t) (1u << (k + 1));
    }
    // An early release leaves attack at its current level. The other
    // operator may still be attacking or decaying independently.
    for (int k = 0; k < 2; ++k)
        if ((s.gates >> k) & 1) stage[k] = 1;
    s.gates = 0;
}

// The levels and envelopes at the start and end of a sub-block. Keep the mix and
// audible modulators across host splits, including a strike partway through the block.
inline void begin (State& s, const Envelopes& shape, float x, float y, float* env, uint8_t* stage, bool fresh)
{
    constexpr float whole = (float) most, slowest = 0.8f, nothing = 1e-5f * phaseUnit;
    if (fresh)
    {
        for (int k = 0; k < 3; ++k) s.previous[k] = s.level[k];
        s.mix[0].to = x, s.mix[1].to = y;
    }
    s.mix[0].next (x), s.mix[1].next (y);
    s.outputs = (s.mix[0].still() ? 0 : 1) | (s.mix[1].still() ? 0 : 2);
    s.active = 0;
    // An envelope that keeps most of its height across the sub-block goes there in a straight line. A faster one, or one
    // that turns in it or starts in it, is worked out a frame at a time.
    const bool continued = s.ramps;
    s.ramps = true;
    for (int k = 0; k < 2; ++k)
    {
        const bool held = (s.gates >> k) & 1;
        if (stage[k] == 0 && shape.attack[k] >= 1.0f && (held || shape.end[k] == 1.0f)) env[k] = 1.0f, stage[k] = 1;
        if (stage[k] != 0 && (held || env[k] == shape.end[k]))
        {
            s.env[k] = { env[k], env[k] };
            continue;
        }
        if (fresh) s.ramps = false;
        float keeps = shape.fall (k, env[k]);
        for (int twice = 0; twice < 5; ++twice) keeps *= keeps; // across 32
        const float to = stage[k] == 0 ? env[k] + whole * shape.attack[k] : shape.end[k] + (env[k] - shape.end[k]) * keeps;
        s.ramps = s.ramps && (stage[k] == 0 ? to < 1.0f : keeps > slowest && (! shape.paired || shape.decay[k] > 0.99f));
        s.env[k] = { env[k], to };
    }
    if (s.ramps)
        for (int k = 0; k < 2; ++k) env[k] = s.env[k].to;
    for (int k = 0; k < 3; ++k)
    {
        if (s.ramps)
        {
            const Ramp& e = s.env[k > 0];
            Ramp& d = s.depth[k];
            d.from = continued ? d.to : s.previous[k].at (e.from);
            d.to = s.level[k].at (e.to);
            if (d.from < nothing) d.from = 0.0f;
            if (d.to < nothing) d.to = 0.0f;
            if (d.still()) continue;
        }
        else if (s.previous[k].linear == 0.0f && s.level[k].linear == 0.0f) continue;
        s.active |= (uint8_t) (1u << (k + 1));
    }
}

inline void removeOffset (State& s, float* out, uint32_t n, float offsetCoef)
{
    // Two operators a hair apart in pitch beat below hearing, and the voice would lean slowly to one side with them.
    float x1 = s.x1, lean = s.y1;
#if defined(__GNUC__) && !defined(__clang__) && defined(__arm__)
#pragma GCC unroll 8
#endif
    for (uint32_t i = 0; i < n; ++i)
    {
        const float x = out[i];
        lean = x - x1 + offsetCoef * lean;
        x1 = x;
        out[i] = lean;
    }
    s.x1 = x1, s.y1 = lean;
}

#if defined(__ARM_NEON) && ! defined(__aarch64__)
// Algorithm 1 with a sine carrier on X, two independent wave modulators
// and steady drive. Share the depth curves, never the oscillators, when
// voices have identical modulation across the same control interval.
struct PairBlock
{
    alignas (16) float a[fast], b[fast], back[fast];
    const State* previous = nullptr;
    float feedback = 0.0f;
    float end[2] {};
    [[gnu::hot, gnu::noinline]] bool render (State& s, const Settings& set, const Envelopes& shape, uint32_t* ph, float* env, const uint8_t* stage,
                 float* out, float offset, bool fresh)
    {
        using namespace simd;
        if (set.algorithm || s.outputs != 1 || s.active != (bit (A) | bit (B1)) || !set.modulator ||
            !s.driving || s.turns || !s.push.steady() || !s.makeup.steady() || !s.mix[0].steady()) return false;
        // Only a fresh, uninterrupted attack can use the shared
        // sample-by-sample path. Leave a margin below 1/32 per frame.
        if (!s.ramps && (!fresh || stage[0] || stage[1] || shape.attack[0] > 0.03f || shape.attack[1] > 0.03f)) return false;
        const float full = set.feedback * 0.5f * phaseUnit;
        auto same = [] (const void* u, const void* v, const void* x, const void* y) {
            const auto diff = veorq_u8 (vld1q_u8 ((const uint8_t*) u), vld1q_u8 ((const uint8_t*) v));
            const auto tail = veor_u8 (vld1_u8 ((const uint8_t*) x), vld1_u8 ((const uint8_t*) y));
            const auto bits = vorr_u8 (vorr_u8 (vget_low_u8 (diff), vget_high_u8 (diff)), tail);
            return vget_lane_u64 (vreinterpret_u64_u8 (bits), 0) == 0;
        };
        static_assert (sizeof (Ramp) == 8 && sizeof (Response) == 12);
        const bool reuse = previous && previous->ramps == s.ramps && feedback == full &&
            (s.ramps ? same (s.depth, previous->depth, s.env, previous->env)
                     : same (s.level, previous->level, &s.level[1].fourth, &previous->level[1].fourth));
        if (!reuse)
        {
            previous = &s;
            feedback = full;
            if (s.ramps)
            {
                auto fill = [] (float* dest, float from, float to, float step) {
                    const float times[] { step, step * 2, step * 3, step * 4 };
                    F t = load (times), delta = all ((to - from) * (1.0f / most));
                    for (uint32_t i = 0; i < fast; i += 4)
                    {
                        store (dest + i, mulAdd (all (from), delta, t));
                        t = add (t, all (4.0f * step));
                    }
                };
                fill (a, s.depth[0].from, s.depth[0].to, 0.5f);
                fill (b, s.depth[1].from, s.depth[1].to, 0.5f);
                if (full > 0.0f)
                {
                    const Ramp e { full * s.env[0].from, full * s.env[0].to };
                    const F start = all (e.from);
                    const F delta = all ((e.to - e.from) * (1.0f / most));
                    F t = { 1, 2, 3, 4 };
                    for (uint32_t i = 0; i < fast; i += 8)
                    {
                        twice (back + i, mulAdd (start, delta, t));
                        t = add (t, all (4.0f));
                    }
                }
            }
            else
                for (int k = 0; k < 2; ++k)
                {
                    float x = 0.0f;
                    const F l = all (s.level[k].linear), q = all (s.level[k].fourth);
                    for (uint32_t i = 0; i < fast; i += 8)
                    {
                        float group[4];
                        for (float& v : group) v = x += shape.attack[k];
                        F e = load (group);
                        twice ((k ? b : a) + i, mul (e, mulAdd (l, q, mul (mul (e, e), e))));
                        if (!k && full > 0.0f) twice (back + i, mul (all (full), e));
                    }
                    end[k] = x;
                }
        }
        if (!s.ramps) env[0] = end[0], env[1] = end[1];
        // Once both modulators have been read for a lane, its carrier
        // may overwrite the A samples in that lane.
        alignas (16) float w[fast], v[fast];
        float* sum = w;
        if (full > 0.0f && s.ramps && s.env[0].steady())
            looped<Feedback::constant> (w, set.modulator, s.loop, fast, ph[A], set.inc[A], full * s.env[0].from);
        else if (full > 0.0f)
            looped<Feedback::moving> (w, set.modulator, s.loop, fast, ph[A], set.inc[A], 0, nullptr, back);
        else readFreeWave (w, set.modulator, ph[A], set.inc[A], fast);
        readFreeWave (v, set.modulator, ph[B1], set.inc[B1], fast);
        const uint32_t start = ph[C], inc = set.inc[C];
        const uint32_t first[4] { start, start + inc, start + 2 * inc, start + 3 * inc };
        U base = load (first);
        const F gain = all (s.mix[0].to), push = all (s.push.to), makeup = all (s.makeup.to);
        for (uint32_t i = 0; i < fast; i += 4)
        {
            const F bend = mulAdd (mul (load (w + i), load (a + i)), load (v + i), load (b + i));
            const F carrier = sine (halfTurns (add (base, simd::phase (bend))));
            const F x = clamp (mul (mul (carrier, gain), push), all (-3.f), all (3.f));
            const F x2 = mul (x, x), c = all (27.f);
            store (sum + i, mul (mul (mul (x, add (c, x2)), reciprocal (mulAdd (c, all (9.f), x2))), makeup));
            base = add (base, all (4 * inc));
        }
        for (int k = 0; k < 4; ++k) ph[k] += fast * set.inc[k];
        halve (s, sum, out, most);
        removeOffset (s, out, most, offset);
        return true;
    }
};
#endif

// `n` frames of a voice, from frame `at` of the sub-block (32 frames) they are in, after its begin(). `out` has room
// for the next multiple of four.
#if defined(__ARM_NEON) && ! defined(__aarch64__)
[[gnu::aligned(256)]]
#endif
inline void render (State& s, const Settings& set, const Envelopes& shape, uint32_t* phases, float* env, uint8_t* stage,
                    float* out, uint32_t n, uint32_t at, float offsetCoef)
{
    using namespace simd;
    // A new note may refresh ALGO between two frames of this voice's sub-block.
    const Algorithm& route = algorithms[set.algorithm];
    const Algorithm::Path& path = route.paths[s.outputs];
    const uint32_t frames = (n + 3) & ~3u, count = 2 * frames; // rounded up; what lies past the end is dropped
    const bool exact = ! s.ramps;
    const F four = all (4.0f);
#if MACHINE_SP16 && defined(__ARM_NEON) && ! defined(__aarch64__)
    const F first { (float) at + 1.0f, (float) at + 2.0f, (float) at + 3.0f, (float) at + 4.0f };
#else
    const float times[4] = { (float) at + 1.0f, (float) at + 2.0f, (float) at + 3.0f, (float) at + 4.0f };
    const F first = load (times);
#endif
    // A ramp's frames at the doubled rate, each twice, `by` something else.
    auto travel = [&] (float* to, const Ramp& ramp, const float* by) {
        const F from = all (ramp.from), step = all ((ramp.to - ramp.from) * (1.0f / (float) most));
        F t = first;
        for (uint32_t i = 0; i < frames; i += 4)
        {
            const F v = mulAdd (from, step, t);
            twice (to + 2 * i, by != nullptr ? mul (v, load (by + i)) : v);
            t = add (t, four);
        }
    };

#if MACHINE_SP16 && defined(__ARM_NEON) && ! defined(__aarch64__)
    // Keep the operator inputs and sample buffers in a fixed order. When
    // the carrier and the host event list share an L1 set, per-frame
    // automation repeatedly evicts voice state and waveform data.
    struct alignas (16)
    {
        Source sources[3];
        alignas (16) float depth[3][fast];
        float wave[4][fast];
    } scratch;
    auto& depth = scratch.depth;
    auto& wave = scratch.wave;
    alignas (16) float level[2][most];
#else
    alignas (16) float level[2][most], depth[3][fast];
#endif
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    // When both groups are in decay or release, up to the next
    // grid boundary, run the two dependent recurrences side by side. ARMv7
    // VMLA/VMLS round the product before adding, as in Envelopes::fall.
    if (exact && shape.paired && ! s.gates && stage[0] && stage[1])
    {
        float32x2_t e = vld1_f32 (env);
        const float32x2_t one = vdup_n_f32 (1.0f), end = vld1_f32 (shape.end);
        const float32x2_t loss = vsub_f32 (one, vld1_f32 (shape.decay));
        const float32x2_t speed = { 0.75f, 1.0f }, bend = { 0.9375f, 0.875f };
        auto fall = [&] () {
            const float32x2_t rate = vmul_f32 (speed, vmls_f32 (one, bend, e));
            const float32x2_t keep = vmls_f32 (one, rate, loss);
            e = vmla_f32 (end, vsub_f32 (e, end), keep);
            return e;
        };
        uint32_t i = 0;
        for (; i + 2 <= n; i += 2)
        {
            const auto firstPair = fall();
            const auto pair = vuzp_f32 (firstPair, fall());
            vst1_f32 (level[0] + i, pair.val[0]);
            vst1_f32 (level[1] + i, pair.val[1]);
        }
        if (i < n)
        {
            fall();
            vst1_lane_f32 (level[0] + i, e, 0);
            vst1_lane_f32 (level[1] + i, e, 1);
        }
        vst1_f32 (env, e);
        for (uint32_t i = n; i < frames; ++i)
        {
            level[0][i] = env[0];
            level[1][i] = env[1];
        }
    }
    else
#endif
    if (exact)
        for (int k = 0; k < 2; ++k)
        {
            const float attack = shape.attack[k], end = shape.end[k];
            float e = env[k];
            uint32_t i = 0;
            if (stage[k] == 0)
                for (; i + 4 <= n; i += 4)
                {
                    const float a = e + attack, b = a + attack, c = b + attack, d = c + attack;
                    if (d >= 1.0f) break;
                    level[k][i] = a;
                    level[k][i + 1] = b;
                    level[k][i + 2] = c;
                    level[k][i + 3] = d;
                    e = d;
                }
            for (; i < n && stage[k] == 0; ++i)
            {
                e += attack;
                if (e >= 1.0f) e = 1.0f, stage[k] = 1;
                level[k][i] = e;
            }
            // A settled envelope stays at the same float, even if its partner
            // is moving fast enough to require the per-frame path.
            if ((s.gates >> k) & 1)
            {
                env[k] = e;
                for (; i < frames; ++i) level[k][i] = e;
                continue;
            }
            if (i == 0 && end + (e - end) * shape.fall (k, e) == e)
            {
                for (; i < frames; i += 4) store (level[k] + i, all (e));
                continue;
            }
            for (; i < n; ++i) e = end + (e - end) * shape.fall (k, e), level[k][i] = e;
            env[k] = e;
            for (; i < frames; ++i) level[k][i] = e;
        }
    for (int k = 0; exact && k < 3; ++k)
    {
        const uint8_t op = (uint8_t) (1u << (k + 1));
        // In algorithm 7 the B1 output goes straight to the mixer.
        // Only A and B2 need doubled-rate modulation depths.
        if (! (path.live & s.active & op) || (shape.paired && op == bit (B1))) continue;
        // Smooth changes in knob level and high-note limiting while the envelope moves.
        const Response& a = s.previous[k];
        const Response& b = s.level[k];
        if (a.linear == b.linear && a.fourth == b.fourth)
        {
            const F l = all (a.linear), q = all (a.fourth);
            for (uint32_t i = 0; i < frames; i += 4)
            {
                const F e = load (level[k > 0] + i);
                twice (depth[k] + 2 * i, mul (e, mulAdd (l, q, mul (mul (e, e), e))));
            }
            continue;
        }
        const F dl = all ((b.linear - a.linear) * (1.0f / most)), dq = all ((b.fourth - a.fourth) * (1.0f / most));
        F t = first;
        for (uint32_t i = 0; i < frames; i += 4)
        {
            const F e = load (level[k > 0] + i);
            const F l = mulAdd (all (a.linear), dl, t), q = mulAdd (all (a.fourth), dq, t);
            twice (depth[k] + 2 * i, mul (e, mulAdd (l, q, mul (mul (e, e), e))));
            t = add (t, four);
        }
    }

    // Limiting phase depth can silence a modulation path while the operator
    // itself is still audible (e.g. A beside a high C in algorithm 7).
    uint8_t heard = path.direct;
    if (path.shaped)
        for (int k = A; k <= B2; ++k)
            if ((path.shaped >> k & 1) && (shape.paired || s.previous[k - 1].audible || s.level[k - 1].audible)
                && (exact || ! s.env[k != A].still()))
                heard |= (uint8_t) (1u << k);
#if !(MACHINE_SP16 && defined(__ARM_NEON) && ! defined(__aarch64__))
    alignas (16) float wave[4][fast];
#endif
    static constexpr Op orders[2][4] = { { B2, B1, A, C }, { A, B2, B1, C } };
    for (const Op op : orders[route.first])
    {
        const uint32_t phase = phases[op], inc = set.inc[op];
        phases[op] += inc * 2 * n;
        const uint8_t to = (uint8_t) (1u << op);
        // One that rests is heard from no more, unless it is heard itself.
        if (! ((heard | (path.live & s.active)) & to)) continue;
#if MACHINE_SP16 && defined(__ARM_NEON) && ! defined(__aarch64__)
        auto& by = scratch.sources;
#else
        Source by[3];
#endif
        int sources = 0;
        Depths depths = exact ? exactly : steady;
        // Follow only connected sources. Keep operator order for the
        // two-input routes, including on a short block after key-up.
        const unsigned mask = route.mods[op] & s.active;
        if (mask)
        {
            for (int k = A; k <= B2; ++k)
                if (mask >> k & 1)
                {
                    const Ramp& d = s.depth[k - 1];
                    by[sources++] = { wave[k], depth[k - 1], all (d.from), all ((d.to - d.from) * (0.5f / (float) most)) };
                    if (! exact && ! d.steady()) depths = ramped;
                }
        }
        float* const o = wave[op];
        const float* table = op == C ? set.carrier : op == B2 ? nullptr : set.modulator;
        const bool loops = op == route.feedback && set.feedback > 0.0f;
        if (table == nullptr && ! loops)
        {
            run (phase, inc, by, sources, depths, at, count, [o] (uint32_t i, U a, U b) {
                const F x = halfTurns (a), y = halfTurns (b);
                const F u = sine (x), v = sine (y);
                store (o + i, u);
                store (o + i + 4, v);
            });
            continue;
        }
        // C may still need its high partials reduced below.
        if (op != C && ! loops && ! sources)
        {
            readFreeWave (o, table, phase, inc, count);
            continue;
        }
        alignas (16) uint32_t p[fast];
        if (! loops || sources)
            run (phase, inc, by, sources, depths, at, count, [&p] (uint32_t i, U a, U b) { store (p + i, a), store (p + i + 4, b); });
        if (loops)
        {
            // Feed back after the envelope so the edge fades with the note.
            const Ramp& e = s.env[op != A];
            const float full = set.feedback * 0.5f * phaseUnit;
            const float* loopWave = table != nullptr ? table : waveTables.v[0];
            if (! sources && ! exact && e.steady())
                looped<Feedback::constant> (o, loopWave, s.loop, 2 * n, phase, inc, full * e.from);
            else
            {
                alignas (16) float back[fast];
                travel (back, exact ? Ramp { full, full } : Ramp { full * e.from, full * e.to }, exact ? level[op != A] : nullptr);
                if (sources) looped<Feedback::modulated> (o, loopWave, s.loop, 2 * n, 0, 0, 0.0f, p, back);
                else looped<Feedback::moving> (o, loopWave, s.loop, 2 * n, phase, inc, 0.0f, nullptr, back);
            }
            for (uint32_t i = 2 * n; i < count; ++i) o[i] = 0.0f;
        }
        else readWave (o, p, table, count);
        if (op == C && set.partials < 1.0f)
            for (uint32_t i = 0; i < count; i += 4)
            {
                const F x = sine (halfTurns (load (p + i)));
                store (o + i, mulAdd (mulAdd (x, load (o + i), all (set.partials)), x, all (-set.partials)));
            }
    }

    // X and Y: fixed carriers first, followed by moving and enveloped outputs.
    alignas (16) float sum[fast];
    // In 7 with both sides open, combine C, A and both Bs in one pass.
    // Keep the same summation order as a MIX ramp and skip gain buffers
    // entirely for held taps.
    constexpr float aGain = 0.75f, bGain = 0.5f;
    // Keep the original per-frame mixer where contracting either of the
    // two products can change the last bit of a saved sound.
#if defined(__ARM_NEON) && (! defined(__aarch64__) || defined(__clang__))
    constexpr bool directRelease = true;
#else
    constexpr bool directRelease = false;
#endif
    // With just C audible at a fixed level, DRIVE can take that signal
    // directly. Keep both gain multiplications in their original order.
    const bool steadyDrive = s.driving && ! s.turns && s.push.steady() && s.makeup.steady();
    const bool driveC = steadyDrive && s.outputs == 1 && s.mix[0].steady()
                        && path.direct == bit (C) && ! path.shaped;
    const bool allTaps = shape.paired && heard == (bit (C) | bit (A) | bit (B1) | bit (B2));
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    // The gain of each tap is shared by both oversamples, including
    // a fixed MIX with moving operator levels. Avoid doubling the ramps.
    auto mixPairs = [&] (uint32_t i, F c, F a, F b) {
        const auto carrier = vld2q_f32 (wave[C] + i), left = vld2q_f32 (wave[A] + i);
        const auto b1 = vld2q_f32 (wave[B1] + i), b2 = vld2q_f32 (wave[B2] + i);
        float32x4x2_t pair;
        for (int j = 0; j < 2; ++j)
        {
            const F ca = mulAdd (mul (carrier.val[j], c), left.val[j], a);
            pair.val[j] = mulAdd (ca, add (b1.val[j], b2.val[j]), b);
        }
        vst2q_f32 (sum + i, pair);
    };
    if (allTaps && ! s.mix[0].steady() && ! s.mix[1].steady())
    {
        // Moving MIX on ARMv7. Combine the three gains in one pass, retaining
        // the two rounding steps of the ordinary mixer. Interpolate products
        // on a slow decay, but use the actual envelope on a split release.
        const Ramp& x = s.mix[0];
        const Ramp& y = s.mix[1];
        Ramp ga { x.from * aGain, x.to * aGain }, gb { y.from * bGain, y.to * bGain };
        if (! exact)
        {
            ga.from *= s.env[0].from; ga.to *= s.env[0].to;
            gb.from *= s.env[1].from; gb.to *= s.env[1].to;
        }
        // Split even and odd oversamples on load. Both use the same
        // four host-frame gains, with no lane duplication or gain buffers.
        F t = first;
        for (uint32_t i = 0; i < count; i += 8)
        {
            auto ramp = [&] (const Ramp& r) { return mulAdd (all (r.from), all ((r.to - r.from) * (1.0f / most)), t); };
            const F c = ramp (x);
            F a = ramp (ga), b = ramp (gb);
            if (exact)
            {
                a = mul (a, load (level[0] + i / 2));
                b = mul (b, load (level[1] + i / 2));
            }
            mixPairs (i, c, a, b);
            t = add (t, four);
        }
    }
    else
#endif
    if (allTaps && (! exact || directRelease)
        && s.mix[0].steady() && s.mix[1].steady())
    {
        const F x = all (s.mix[0].to);
        const float a = s.mix[0].to * aGain, b = s.mix[1].to * bGain;
        const Ramp ga { a * s.env[0].from, a * s.env[0].to }, gb { b * s.env[1].from, b * s.env[1].to };
        auto combine = [&] (uint32_t i, F left, F right) {
            const F ca = fused (mul (load (wave[C] + i), x), load (wave[A] + i), left);
            const F bs = add (load (wave[B1] + i), load (wave[B2] + i));
            store (sum + i, mulAdd (ca, bs, right));
        };
        if (exact)
        {
            // An off-grid release already has per-frame envelopes. Feed those
            // straight to the doubled-rate taps without spilling gain buffers.
            for (uint32_t i = 0; i < count; i += 8)
            {
                F l0, l1, r0, r1;
                duplicate (mul (all (a), load (level[0] + i / 2)), l0, l1);
                duplicate (mul (all (b), load (level[1] + i / 2)), r0, r1);
                combine (i, l0, r0);
                combine (i + 4, l1, r1);
            }
        }
        else if (ga.steady() && gb.steady())
            for (uint32_t i = 0; i < count; i += 4) combine (i, all (ga.to), all (gb.to));
        else
        {
            // Keep both changing gains in registers through the mix.
            const F da = all ((ga.to - ga.from) * (1.0f / most)), db = all ((gb.to - gb.from) * (1.0f / most));
            F t = first;
            for (uint32_t i = 0; i < count; i += 8)
            {
                const F l = mulAdd (all (ga.from), da, t), r = mulAdd (all (gb.from), db, t);
#if defined(__ARM_NEON) && ! defined(__aarch64__)
                mixPairs (i, x, l, r);
#else
                F l0, l1, r0, r1;
                duplicate (l, l0, l1);
                duplicate (r, r0, r1);
                combine (i, l0, r0);
                combine (i + 4, l1, r1);
#endif
                t = add (t, four);
            }
        }
    }
    else if (! path.shaped && s.mix[0].steady() && s.mix[1].steady()
             && (path.direct == (bit (C) | bit (B1)) || path.direct == (bit (C) | bit (A))
                 || path.direct == (bit (C) | bit (B2))))
    {
        // Two fixed carriers. C always comes first. B2 shares X with C
        // on algorithm 3, while A or B1 uses the independent Y gain.
        const bool shared = path.direct & bit (B2);
        const float* second = wave[shared ? B2 : (path.direct & bit (A)) ? A : B1];
        const F x = all (shared ? s.mix[0].to * 0.6f : s.mix[0].to);
        const F y = shared ? x : all (s.mix[1].to);
        for (uint32_t i = 0; i < count; i += 4)
            store (sum + i, mulAdd (mul (load (wave[C] + i), x), load (second + i), y));
    }
    else if (! driveC)
    {
        const float* steady[4];
        float gains[4];
        int parts = 0;
        for (int side = 0; side < 2; ++side)
        {
            const Ramp& mix = s.mix[side];
            if (mix.still() || ! mix.steady()) continue;
            // Two carriers side by side (algorithm 3's C and B2) share the room: in step, as at 1:1, they'd peak at 1.2.
            const float share = route.direct[side] & (route.direct[side] - 1) ? 0.6f : 1.0f;
            for (int k = 0; k < 4; ++k)
                if (route.direct[side] >> k & 1) steady[parts] = wave[k], gains[parts++] = mix.to * share;
        }
        if (parts == 1)
            for (uint32_t i = 0; i < count; i += 4) store (sum + i, mul (load (steady[0] + i), all (gains[0])));
        else if (parts == 2)
            for (uint32_t i = 0; i < count; i += 4) store (sum + i, mulAdd (mul (load (steady[0] + i), all (gains[0])), load (steady[1] + i), all (gains[1])));
        else if (parts == 3)
            for (uint32_t i = 0; i < count; i += 4)
                store (sum + i, mulAdd (mulAdd (mul (load (steady[0] + i), all (gains[0])), load (steady[1] + i), all (gains[1])), load (steady[2] + i), all (gains[2])));
        else
            for (uint32_t i = 0; i < count; i += 4) store (sum + i, all (0.0f));
        for (int side = 0; side < 2; ++side)
        {
            const Ramp& mix = s.mix[side];
            if (mix.still()) continue;
            const uint8_t moving = mix.steady() ? 0 : route.direct[side];
            if ((moving | route.shaped[side]) == 0) continue;
            alignas (16) float gain[fast];
            if (moving) travel (gain, mix, nullptr);
            const F share = all (route.direct[side] & (route.direct[side] - 1) ? 0.6f : 1.0f);
            for (int k = 0; k < 4; ++k)
            {
                const float* x = wave[k];
                if (moving >> k & 1)
                    for (uint32_t i = 0; i < count; i += 4) store (sum + i, mulAdd (load (sum + i), mul (load (x + i), share), load (gain + i)));
            }
            // In 7, LEV controls how hard A drives C and B2 drives B1. The taps
            // go straight from the envelopes to X and Y. Both Bs share one gain.
            const uint8_t taps = route.shaped[side] & heard;
            if (! taps) continue;
            const bool pair = taps == (bit (B1) | bit (B2));
            const Op k = (taps & bit (A)) ? A : (taps & bit (B1)) ? B1 : B2;
            const int b = k != A;
            const float balance = pair ? bGain : aGain;
            Ramp tap = shape.paired ? Ramp { mix.from * balance, mix.to * balance }
                                    : Ramp { mix.from * s.previous[k - 1].audible, mix.to * s.level[k - 1].audible };
            if (! exact) tap.from *= s.env[b].from, tap.to *= s.env[b].to;
            const bool fixed = ! exact && tap.steady();
            if (! fixed) travel (gain, tap, exact ? level[b] : nullptr);
            for (uint32_t i = 0; i < count; i += 4)
            {
                const F sample = load (wave[k] + i);
                const F signal = pair ? add (sample, load (wave[B2] + i)) : sample;
                store (sum + i, mulAdd (load (sum + i), signal, fixed ? all (tap.to) : load (gain + i)));
            }
        }
    }
    if (s.driving || s.turns)
    {
        // dsp::softClip, four at once.
        const F three = all (3.0f), low = all (-3.0f), c27 = all (27.0f), c9 = all (9.0f);
        auto clip = [&] (F a, F push, F makeup) {
            const F x = clamp (mul (a, push), low, three), x2 = mul (x, x);
            return mul (mul (mul (x, add (c27, x2)), reciprocal (mulAdd (c27, c9, x2))), makeup);
        };
        if (steadyDrive)
        {
            const F push = all (s.push.to), makeup = all (s.makeup.to);
            if (driveC)
            {
                const F gain = all (s.mix[0].to);
                for (uint32_t i = 0; i < count; i += 4) store (sum + i, clip (mul (load (wave[C] + i), gain), push, makeup));
            }
            else
                for (uint32_t i = 0; i < count; i += 4) store (sum + i, clip (load (sum + i), push, makeup));
        }
        else
        {
            alignas (16) float push[fast], makeup[fast], part[fast];
            travel (push, s.push, nullptr), travel (makeup, s.makeup, nullptr);
            travel (part, s.turns ? Ramp { s.driving ? 0.0f : 1.0f, s.driving ? 1.0f : 0.0f } : Ramp { 1.0f, 1.0f }, nullptr);
            for (uint32_t i = 0; i < count; i += 4)
            {
                const F x = load (sum + i), y = clip (x, load (push + i), load (makeup + i));
                store (sum + i, mulAdd (mulSub (x, x, load (part + i)), y, load (part + i)));
            }
        }
    }
    halve (s, sum, out, n);

    removeOffset (s, out, n, offsetCoef);
}
} // namespace machine::fm
