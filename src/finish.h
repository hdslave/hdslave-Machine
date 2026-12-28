// What every voice of a second engine (V2, MD and AR) goes through after its machine: the filter, DRIVE, the amp and the
// pan. The first engines keep the loop in engine.h, a sample at a time.
//
// Here it is four samples at once. The filter is the same one (dsp::Svf) worked out four steps ahead: what comes out is
// a sum of its two integrators and of the samples in, and so are the integrators four samples on. The fours lie on the
// 32-frame grid. Where the host's block, a strike or a note-off cuts one, what went into it is kept and the four is
// worked out again with the rest: a sample never sees the ones after it, so it is the same however the blocks are cut.
#pragma once

#include "tones.h"

namespace machine::finish
{
using namespace fm::simd;
using drums::less, drums::size, tones::gone;

#if defined(__ARM_NEON)
using Pair = float32x2_t;
inline Pair loadPair (const float* p) { return vld1_f32 (p); }
inline void storePair (float* p, Pair a) { vst1_f32 (p, a); }
// one * s[0] + two * s[1]
inline F ofBoth (F one, F two, Pair s) { return vmlaq_lane_f32 (vmulq_lane_f32 (one, s, 0), two, s, 1); }
// `into`: what each of the four samples adds to the two; `stay`: what they leave of themselves.
inline Pair onFour (const float (*into)[2], const float (*stay)[2], F x, Pair s)
{
    const Pair lo = vget_low_f32 (x), hi = vget_high_f32 (x);
    Pair a = vmul_lane_f32 (vld1_f32 (into[0]), lo, 0);
    a = vmla_lane_f32 (a, vld1_f32 (into[1]), lo, 1);
    a = vmla_lane_f32 (a, vld1_f32 (into[2]), hi, 0);
    a = vmla_lane_f32 (a, vld1_f32 (into[3]), hi, 1);
    a = vmla_lane_f32 (a, vld1_f32 (stay[0]), s, 0);
    return vmla_lane_f32 (a, vld1_f32 (stay[1]), s, 1);
}
inline float biggest (F a)
{
    const Pair b = vmax_f32 (vget_low_f32 (a), vget_high_f32 (a));
    return vget_lane_f32 (vpmax_f32 (b, b), 0);
}
#else
struct Pair { float v[2]; };
inline Pair loadPair (const float* p) { return { { p[0], p[1] } }; }
inline void storePair (float* p, Pair a) { p[0] = a.v[0], p[1] = a.v[1]; }
inline F ofBoth (F one, F two, Pair s) { return each<F> ([&] (int k) { return one.v[k] * s.v[0] + two.v[k] * s.v[1]; }); }
inline Pair onFour (const float (*into)[2], const float (*stay)[2], F x, Pair s)
{
    Pair a;
    for (int k = 0; k < 2; ++k)
        a.v[k] = into[0][k] * x.v[0] + into[1][k] * x.v[1] + into[2][k] * x.v[2] + into[3][k] * x.v[3] + stay[0][k] * s.v[0] + stay[1][k] * s.v[1];
    return a;
}
inline float biggest (F a) { return std::max (std::max (a.v[0], a.v[1]), std::max (a.v[2], a.v[3])); }
#endif

// dsp::Svf four steps ahead, at one cutoff, RESO and TYPE.
struct Filter
{
    alignas (16) float one[4] {}, two[4] {}; // of the next four out: from each integrator
    alignas (16) float taps[4] {};           // from the sample itself and the three before it
    float into[4][2] {}, stay[2][2] {};
    float octaves = NAN, reso = 0.0f, rate = 0.0f, hz = 0.0f;
    uint8_t kind = 0;

    bool is (float o, float q, float r, uint8_t type) const { return octaves == o && reso == q && rate == r && kind == type; }
    void set (float o, float q, float r, uint8_t type)
    {
        octaves = o, reso = q, rate = r, kind = type;
        hz = tones::lastOne (tones::power (all (o)));
        const float t = std::max (10.0f, std::min (0.45f * r, hz)) / r; // half turns
        alignas (16) const float turns[4] { t, 0.5f - t, 0.0f, 0.0f };
        alignas (16) float parts[4];
        store (parts, fm::sine (load (turns)));
        const float g = parts[0] / parts[1], k = 2.0f - 1.97f * std::max (0.0f, std::min (1.0f, q));
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        // One step: the integrators s to A s + b x, and out c s + d x.
        const float a[2][2] { { 2.0f * a1 - 1.0f, -2.0f * a2 }, { 2.0f * a2, 1.0f - 2.0f * a3 } }, b[2] { 2.0f * a2, 2.0f * a3 };
        float c[2], d;
        if (type == 0) c[0] = a2, c[1] = 1.0f - a3, d = a3;
        else if (type == 1) c[0] = -k * a1 - a2, c[1] = k * a2 + a3 - 1.0f, d = 1.0f - k * a2 - a3;
        else c[0] = a1, c[1] = -a2, d = a2;
        taps[0] = d;
        for (int i = 0; i < 4; ++i)
        {
            one[i] = c[0], two[i] = c[1];
            if (i < 3) taps[i + 1] = c[0] * b[0] + c[1] * b[1];
            const float next = c[0] * a[0][0] + c[1] * a[1][0];
            c[1] = c[0] * a[0][1] + c[1] * a[1][1], c[0] = next;
        }
        into[3][0] = b[0], into[3][1] = b[1];
        for (int i = 3; i > 0; --i)
            for (int j = 0; j < 2; ++j) into[i - 1][j] = a[j][0] * into[i][0] + a[j][1] * into[i][1];
        float s[2][2]; // two steps, and those twice
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j) s[i][j] = a[i][0] * a[0][j] + a[i][1] * a[1][j];
        for (int i = 0; i < 2; ++i)
            for (int j = 0; j < 2; ++j) stay[j][i] = s[i][0] * s[0][j] + s[i][1] * s[1][j];
    }
};

// The shared section as this sub-block has it.
struct Section
{
    float cutoffOct, envOct, reso, openOct, rate;
    float filterRises, filterFalls;             // its envelope: a step up, and what is left after a sample
    float ampRises, ampFalls, ampReleases;
    float push, makeup;                         // DRIVE's, into it and out
    float gain, panL, panR;                     // where they are at its end
    uint32_t holds;
    uint8_t kind;
    bool endless, driving;                      // the amp's DECAY at INF; DRIVE on
};

// The amp, a sample at a time: where it is after each of the next `n`.
template <class V>
void levels (V& voice, const Section& s, float* level, uint32_t n)
{
    float a = voice.amp;
    uint8_t stage = voice.ampStage;
    uint32_t i = 0;
    if (stage == V::sustain && s.endless) // most of a held note
    {
        const F still = all (a);
        for (; i < n; i += 4) store (level + i, still);
    }
    while (i < n)
        switch (stage)
        {
            case V::attack:
                for (; i + 4 <= n; i += 4)
                {
                    const float b = a + s.ampRises, c = b + s.ampRises, d = c + s.ampRises, e = d + s.ampRises;
                    if (e >= 1.0f) break;
                    level[i] = b;
                    level[i + 1] = c;
                    level[i + 2] = d;
                    level[i + 3] = e;
                    a = e;
                }
                for (; i < n && stage == V::attack; level[i++] = a)
                    if ((a += s.ampRises) >= 1.0f) a = 1.0f, stage = V::hold, voice.holdLeft = s.holds;
                break;
            case V::hold:
            {
                const uint32_t until = i + std::min (n - i, voice.holdLeft);
                voice.holdLeft -= until - i;
                while (i < until) level[i++] = a;
                if (i < n) level[i++] = a, stage = s.endless ? V::sustain : V::decay;
                break;
            }
            case V::sustain:
                level[i++] = a;
                if (! s.endless) stage = V::decay;
                break;
            case V::decay:
                if (s.endless)
                {
                    level[i++] = a, stage = V::sustain;
                    break;
                }
                [[fallthrough]];
            case V::release:
            {
                const float falls = stage == V::decay ? s.ampFalls : s.ampReleases;
                // The decay coefficient is in [0, 1]. A group can only
                // cross the silence threshold if its last sample does.
                // Keep all four multiplications in their original order.
                for (; i + 4 <= n; i += 4)
                {
                    const float b = a * falls, c = b * falls, d = c * falls, e = d * falls;
                    if (e < gone) break;
                    level[i] = b;
                    level[i + 1] = c;
                    level[i + 2] = d;
                    level[i + 3] = e;
                    a = e;
                }
                for (; i < n && stage != V::ended; level[i++] = a)
                    if ((a *= falls) < gone) stage = V::ended;
                break;
            }
            default:
                a = 0.0f;
                for (; i < n;) level[i++] = 0.0f;
                break;
        }
    voice.amp = a, voice.ampStage = stage;
    if (! voice.choking) return;
    float c = voice.choke;
    for (i = 0; i < n; ++i) level[i] *= c = std::max (0.0f, c - voice.chokeStep);
    voice.choke = c;
}
// The filter's envelope, `n` samples on. It is heard only where a sub-block starts, so it goes on once in each.
template <class V>
void envelope (V& voice, const Section& s, uint32_t n)
{
    float& e = voice.filterEnv;
    if (voice.filterStage == V::attack)
    {
        const float left = std::max (1.0f, (1.0f - e) / s.filterRises);
        if (left > (float) n)
        {
            e += (float) n * s.filterRises;
            return;
        }
        const uint32_t whole = (uint32_t) left;
        n -= std::min (n, (float) whole < left ? whole + 1 : whole); // it gets there on a sample
        e = 1.0f, voice.filterStage = V::decay;
    }
    for (float by = s.filterFalls; n != 0; n >>= 1, by *= by)
        if (n & 1) e *= by;
}

// DRIVE at twice the rate, so that a bright or a high note does not fold back: up through the halfband filter fm.h comes
// down through, bent, and down. It hands out what went in eleven samples ago.
struct Drive
{
    alignas (16) float in[12] {}, even[8] {}, odd[12] {};
    F operator() (F x0, F push, F back)
    {
        const F x3 = load (in), x2 = load (in + 4), x1 = load (in + 8);
        const F straight = onward<2> (x2, x1); // six ago; and halfway from there to the next
        const F between = mul (fm::halved (none(), none(), x3, x2, x1, x0), all (2.0f));
        const F e0 = drums::clip (mul (straight, push)), o0 = drums::clip (mul (between, push));
        const F e2 = load (even), e1 = load (even + 4), o3 = load (odd), o2 = load (odd + 4), o1 = load (odd + 8);
        store (in, x2), store (in + 4, x1), store (in + 8, x0);
        store (even, e1), store (even + 4, e0);
        store (odd, o2), store (odd + 4, o1), store (odd + 8, o0);
        return mul (fm::halved (e2, e1, o3, o2, o1, o0), back);
    }
    static F none() { return all (0.0f); }
};

// What a voice keeps for all this.
struct State
{
    Filter filter;
    alignas (16) float waiting[4] {}; // what went into the four samples not finished yet
    uint32_t began = 0;               // where in this sub-block it started
    bool drove = false, turns = false; // DRIVE was on, and goes on or off in this one
    float push[2] {}, makeup[2] {};    // DRIVE's gains, into it and out: where this sub-block starts and ends
    Drive drive;
};

struct Pass
{
    const Filter* filter;
    bool bypass, fading;            // out of the filter, and on the way out of it or in
    bool driving, turning, ramping; // DRIVE on, and on its way there or back
    float push, pushStep, makeup, makeupStep;
    float gain, gainStep;                  // where the sub-block starts, and a sample's step; level[] is on top
    float panL, panLStep, panR, panRStep;
};
struct Loudest { float out, filtered; };
constexpr float late = 16.0f; // samples until DRIVE, turned on or off under a note, has its past together: only then across

// Samples `at` to `at` + `n` of the sub-block, `x` into `left` and `right`. `s`: the filter's integrators. `plain`: none of
// what moves within a sub-block, nor DRIVE. `cut`: they do not start and end on fours.
template <bool filters, bool plain, bool cut>
Loudest pass (const Pass& p, State& own, const float* x, const float* level, float* left, float* right, uint32_t at, uint32_t n, float* s)
{
    using namespace tones;
    const F none = all (0.0f);
    Pair past = loadPair (s);
    F loudest = none, ringing = none, gain = all (p.gain), panL = all (p.panL), panR = all (p.panR);
    F one, two, taps;
    if (filters) one = load (p.filter->one), two = load (p.filter->two), taps = load (p.filter->taps);
    const uint32_t from = at & ~3u, end = at + n;
    alignas (16) const float count[4] { (float) from + 1.0f, (float) from + 2.0f, (float) from + 3.0f, (float) from + 4.0f };
    F t = load (count);
    for (uint32_t g = from; g < end; g += 4)
    {
        const bool whole = ! cut || (g >= at && g + 4 <= end);
        alignas (16) float in[4], amp[4], l[4], r[4];
        const float *pin = in, *pamp = amp;
        float *pl = l, *pr = r;
        if (whole) pin = x + (g - at), pamp = level + (g - at), pl = left + (g - at), pr = right + (g - at);
        else
        {
            for (uint32_t k = 0; k < 4; ++k)
            {
                const bool mine = g + k >= at && g + k < end;
                in[k] = mine ? x[g + k - at] : g + k < at ? own.waiting[k] : 0.0f;
                if (mine) amp[k] = level[g + k - at], l[k] = left[g + k - at], r[k] = right[g + k - at];
                else amp[k] = l[k] = r[k] = 0.0f;
            }
            if (g + 4 > end) std::memcpy (own.waiting, in, sizeof (in));
        }
        F y = load (pin);
        if (filters)
        {
            F o = ofBoth (one, two, past);
            o = mulAddLane<0> (o, y, taps);
            o = mulAddLane<1> (o, onward<3> (none, y), taps);
            o = mulAddLane<2> (o, onward<2> (none, y), taps);
            o = mulAddLane<3> (o, onward<1> (none, y), taps);
            if (! cut || g + 4 <= end) past = onFour (p.filter->into, p.filter->stay, y, past);
            if (! plain && p.fading)
            {
                const F part = mul (t, all (1.0f / 32.0f));
                y = p.bypass ? mulAdd (o, less (y, o), part) : mulAdd (y, less (o, y), part);
            }
            else y = o;
            F heard = size (y);
            if (! whole)
            {
                alignas (16) float v[4];
                store (v, heard);
                for (uint32_t k = 0; k < 4; ++k)
                    if (g + k < at || g + k >= end) v[k] = 0.0f;
                heard = load (v);
            }
            ringing = highest (ringing, heard);
        }
        if (! plain)
        {
            if (p.driving || p.turning)
            {
                const F push = mulAdd (all (p.push), all (p.pushStep), t), makeup = mulAdd (all (p.makeup), all (p.makeupStep), t);
                F z;
                if (! cut || g + 4 <= end) z = own.drive (y, push, makeup);
                else z = Drive (own.drive) (y, push, makeup);
                if (p.turning)
                {
                    const F part = clamp (mul (less (t, all (late)), all (1.0f / (32.0f - late))), none, all (1.0f));
                    y = p.driving ? mulAdd (y, less (z, y), part) : mulAdd (z, less (y, z), part);
                }
                else y = z;
            }
            if (p.ramping) gain = mulAdd (all (p.gain), all (p.gainStep), t), panL = mulAdd (all (p.panL), all (p.panLStep), t), panR = mulAdd (all (p.panR), all (p.panRStep), t);
            t = add (t, all (4.0f));
        }
        y = mul (y, mul (load (pamp), gain));
        loudest = highest (loudest, size (y)); // (nothing from outside the cut: `amp` is 0 there)
        store (pl, fused (load (pl), y, panL));
        store (pr, fused (load (pr), y, panR));
        if (! whole)
            for (uint32_t k = 0; k < 4; ++k)
                if (g + k >= at && g + k < end) left[g + k - at] = l[k], right[g + k - at] = r[k];
    }
    storePair (s, past);
    return { biggest (loudest), biggest (ringing) };
}

// All of it, for samples `at` to `at` + `n` of a sub-block. Returns the loudest of them.
template <class V>
float voice (V& voice, State& own, Filter*& last, const Section& s, const float* x, float* left, float* right, uint32_t n,
             bool boundary, bool subEnd, uint32_t at)
{
    Filter& filter = own.filter;
    if (boundary || voice.fresh)
    {
        // A voice's first sub-block takes the envelope where its first sample does.
        const float octaves = s.cutoffOct + s.envOct * (voice.fresh ? std::min (1.0f, voice.filterEnv + s.filterRises) : voice.filterEnv);
        const bool wasOpen = voice.filterBypass && ! voice.fresh, wasFiltered = ! voice.filterBypass && ! voice.fresh;
        voice.filterBypass = s.kind == 0 && octaves >= s.openOct && s.reso < 0.01f;
        if (! voice.filterBypass && ! filter.is (octaves, s.reso, s.rate, s.kind))
        {
            if (last->is (octaves, s.reso, s.rate, s.kind)) filter = *last; // the notes of a chord mostly share one
            else filter.set (octaves, s.reso, s.rate, s.kind);
            last = &filter;
        }
        if (wasOpen && ! voice.filterBypass) voice.prime = true;
        voice.bypassFade = (wasFiltered && voice.filterBypass) || (wasOpen && ! voice.filterBypass);
        voice.tail = 0.0f;
        if (voice.fresh) voice.gainFrom = s.gain, voice.panLFrom = s.panL, voice.panRFrom = s.panR;
        else voice.gainFrom = voice.gainTo, voice.panLFrom = voice.panLTo, voice.panRFrom = voice.panRTo;
        voice.gainTo = s.gain, voice.panLTo = s.panL, voice.panRTo = s.panR;
        own.turns = ! voice.fresh && own.drove != s.driving;
        if (s.driving && (voice.fresh || own.turns)) own.drive = Drive {};
        const bool goes = voice.fresh || own.turns;
        own.push[0] = own.push[1], own.makeup[0] = own.makeup[1];
        if (s.driving) own.push[1] = s.push, own.makeup[1] = s.makeup; // (turned off, it goes as it was)
        if (goes) own.push[0] = own.push[1], own.makeup[0] = own.makeup[1];
        own.drove = s.driving;
        if (voice.fresh) store (own.waiting, all (0.0f));
        own.began = voice.fresh ? at : 0;
        voice.fresh = false;
    }
    if (voice.prime) voice.filter.ic1 = 0.0f, voice.filter.ic2 = x[0], voice.prime = false; // from open: on from where the sound is
    alignas (16) float level[tones::frames];
    levels (voice, s, level, n);
    const bool ramping = voice.gainFrom != voice.gainTo || voice.panLFrom != voice.panLTo || voice.panRFrom != voice.panRTo;
    const bool filters = ! voice.filterBypass || voice.bypassFade, plain = ! voice.bypassFade && ! s.driving && ! own.turns && ! ramping;
    Pass p;
    p.filter = &filter, p.gain = voice.gainFrom, p.panL = voice.panLFrom, p.panR = voice.panRFrom;
    if (! plain)
    {
        constexpr float step = 1.0f / (float) tones::frames;
        p.bypass = voice.filterBypass, p.fading = voice.bypassFade, p.driving = s.driving, p.turning = own.turns, p.ramping = ramping;
        p.push = own.push[0], p.pushStep = (own.push[1] - own.push[0]) * step;
        p.makeup = own.makeup[0], p.makeupStep = (own.makeup[1] - own.makeup[0]) * step;
        p.gainStep = (voice.gainTo - voice.gainFrom) * step;
        p.panLStep = (voice.panLTo - voice.panLFrom) * step, p.panRStep = (voice.panRTo - voice.panRFrom) * step;
    }
    float past[2] { voice.filter.ic1, voice.filter.ic2 };
    static constexpr decltype (&pass<true, true, true>) passes[] {
        pass<false, false, false>, pass<false, false, true>, pass<false, true, false>, pass<false, true, true>,
        pass<true, false, false>,  pass<true, false, true>,  pass<true, true, false>,  pass<true, true, true>
    };
    const Loudest loudest = passes[filters * 4 + plain * 2 + (((at | n) & 3) != 0)] (p, own, x, level, left, right, at, n, past);
    voice.filter.ic1 = past[0], voice.filter.ic2 = past[1];
    if (! voice.filterBypass) voice.tail = std::max (voice.tail, loudest.filtered);
    if (subEnd) envelope (voice, s, tones::frames - own.began);
    return loudest.out;
}
#if defined(__ARM_NEON) && ! defined(__aarch64__)
// FM voices with fixed pan can share the amp curve and a volume ramp
// for one grid step. Each voice keeps its filter and envelope state.
struct FullStep
{
    alignas (16) float amp[tones::frames];
    float before = 0.0f, after = 0.0f, start = 0.0f;
    uint32_t held = 0, left = 0;
    uint8_t from = 255, to = 0;

    template <class V>
    void gains (V& voice, const Section& s, uint32_t n)
    {
        // Only whole steps can ramp here. Fragmented gain changes use pass().
        const float first = voice.gainTo;
        voice.gainFrom = first;
        voice.gainTo = s.gain;
        if (voice.ampStage != from || voice.amp != before || voice.holdLeft != held || start != first)
        {
            start = first;
            from = voice.ampStage, before = voice.amp, held = voice.holdLeft;
            const float gain = s.gain;
            levels (voice, s, amp, n);
            after = voice.amp, left = voice.holdLeft, to = voice.ampStage;
            if (start == gain)
                for (uint32_t i = 0; i < n; ++i) amp[i] *= gain;
            else
            {
                F t = { 1, 2, 3, 4 };
                const F step = all ((gain - start) * (1.0f / tones::frames));
                for (uint32_t i = 0; i < tones::frames; i += 4)
                {
                    const F g = mulAdd (all (start), step, t);
                    store (amp + i, mul (load (amp + i), g));
                    t = add (t, all (4.f));
                }
            }
        }
        else voice.amp = after, voice.ampStage = to, voice.holdLeft = left;
    }

    template <class V>
    float fragment (V& voice, const Section& s, const float* x, float* l, float* r, uint32_t n)
    {
        gains (voice, s, n);
        F largest = all (0.0f);
        uint32_t i = 0;
        for (; i < (n & ~3u); i += 4)
        {
            const F y = mul (load (x + i), load (amp + i));
            largest = tones::highest (largest, size (y));
            store (l + i, add (load (l + i), y));
            store (r + i, add (load (r + i), y));
        }
        float peak = biggest (largest);
        for (; i < n; ++i)
        {
            const float y = x[i] * amp[i];
            l[i] += y;
            r[i] += y;
            peak = std::max (peak, std::fabs (y));
        }
        return peak;
    }

    template <bool cache, class V>
    [[gnu::hot]] float mix (V& voice, const Section& s, const Filter& f, float* x, float* l, float* r)
    {
        using namespace tones;
        if constexpr (!cache) gains (voice, s, tones::frames);
        const F one = load (f.one), two = load (f.two), taps = load (f.taps);
        const F none = all (0.0f);
        Pair past = { voice.filter.ic1, voice.filter.ic2 };
        F loudest = none, tail = none;
        for (uint32_t i = 0; i < tones::frames; i += 4)
        {
            const F input = load (x + i);
            F o = ofBoth (one, two, past);
            o = mulAddLane<0> (o, input, taps);
            o = mulAddLane<1> (o, onward<3> (none, input), taps);
            o = mulAddLane<2> (o, onward<2> (none, input), taps);
            o = mulAddLane<3> (o, onward<1> (none, input), taps);
            past = onFour (f.into, f.stay, input, past);
            tail = highest (tail, size (o));
            if constexpr (cache)
            {
                store (x + i, o);
                continue;
            }
            const F y = mul (o, load (amp + i));
            loudest = highest (loudest, size (y));
            store (l + i, add (load (l + i), y));
            store (r + i, add (load (r + i), y));
        }
        voice.tail = biggest (tail);
        voice.filter.ic1 = vget_lane_f32 (past, 0);
        voice.filter.ic2 = vget_lane_f32 (past, 1);
        if (voice.filterStage == V::attack) envelope (voice, s, tones::frames);
        else
        {
            float fall = s.filterFalls;
            for (int i = 0; i < 5; ++i) fall *= fall;
            voice.filterEnv *= fall;
        }
        return biggest (loudest);
    }
};
#endif
} // namespace machine::finish
