// hdslave Machine's sound: sixteen voices, each one of the eighteen machines followed by the shared voice section
// (the filter with its envelope, drive, the amp envelope), a free-running LFO, and KIT's eight slots. It runs on the
// audio thread, a block at a time, in sub-blocks of 32 frames for its slower changes; nothing there allocates or
// locks (prepare(), which sizes PLUCK's lines, runs when the plug-in is activated).
#pragma once

#include "drums.h"
#include "tones.h"
#include "finish.h"
#include "dsp.h"
#include "fm.h"
#include "params.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace machine
{
// FM TONE's first engine (V1): its algorithms. Operators: C 0, A 1, B1 2, B2 3. mods[t]: the operators (bits) that modulate t; heard: the
// operators that are heard. A modulator always has a higher number than what it modulates, so they are worked out
// B2, B1, A, C.
struct Algorithm
{
    uint8_t mods[4];
    uint8_t heard;
};
inline constexpr Algorithm algorithms[8] = {
    { { 1 << 1, 1 << 2, 1 << 3, 0 }, 1 << 0 },                       // 1: B2 > B1 > A > C
    { { 1 << 1, (1 << 2) | (1 << 3), 0, 0 }, 1 << 0 },               // 2: (B1 + B2) > A > C
    { { (1 << 1) | (1 << 2), 0, 1 << 3, 0 }, 1 << 0 },               // 3: B2 > B1 > C, A > C
    { { 1 << 1, 0, 1 << 3, 0 }, (1 << 0) | (1 << 2) },               // 4: A > C, B2 > B1; C and B1 heard
    { { 1 << 3, 1 << 3, 1 << 3, 0 }, (1 << 0) | (1 << 1) | (1 << 2) }, // 5: B2 into the other three, all three heard
    { { 0, 0, 1 << 3, 0 }, (1 << 0) | (1 << 1) | (1 << 2) },          // 6: B2 > B1; C, A and B1 heard
    { { (1 << 1) | (1 << 2) | (1 << 3), 0, 0, 0 }, 1 << 0 },          // 7: (A + B1 + B2) > C
    { { 0, 0, 0, 0 }, 0x0f },                                        // 8: none, all four heard
};

constexpr uint32_t voiceCount = 16;  // voices sounding and fading together (eight held, eight more fading out)
constexpr uint32_t polyphony = 8;    // a machine on the note (FM TONE, the second barrage): notes at once
constexpr uint32_t sub = 32;         // frames between the slower changes
constexpr float silent = 1e-4f;      // -80 dB: an envelope this low has ended
constexpr float fmIndexTurns = 1.5f; // FM TONE: A LEV / B LEV at full, a turn and a half of phase
constexpr float chokeSeconds = 0.003f;

// One sound's Data as the machines use it, worked out each sub-block (KIT: one per slot).
struct Patch
{
    uint8_t kind = fmTone;
    uint8_t valuesFor = 255;  // the machine v[] was worked out for (255: none yet)
    float knob[dataCount] {}; // 0..1, after the LFO
    float v[dataCount] {};    // in its units (dataValue), worked out again only when its knob moves
    float level = 1.0f, panL = 1.0f, panR = 1.0f;
};

struct Breakpoints
{
    // GENDY: its breakpoints (level, time weight), the segment being drawn.
    float pointAmp[16] {}, pointDur[16] {};
    int segment = 0;
    uint32_t cycles = 0;
    float segPos = 0.0f, segLen = 1.0f;
};

struct ModalShape
{
    float ratio[12] {}, decay[12] {}, gain[12] {};
};

struct Resonators
{
    // MODAL: each mode's two last outputs and its coefficients.
    float my1[12] {}, my2[12] {}, mb1[12] {}, mb2[12] {}, mg[12] {};
    float modalFor[8] {}; // pitch and knob values used for the cached coefficients
    ModalShape shape;
    float modalHz = 0.0f;
};

struct VoiceState
{
    bool on = false;
    uint8_t kind = fmTone;
    int8_t slot = -1;      // KIT's slot, -1 the main machine
    int key = -1;
    float velocity = 1.0f;
    float noteHz = 261.63f;
    float glideHz = 0.0f;  // a slide's target pitch (0: none): noteHz moves to it over about 60 ms
#if MACHINE_SP16
    int32_t noteId = -1; // Keep host addressing in the voice lines used at key-up.
#endif
    uint64_t order = 0;    // when it started (stealing takes the oldest)
    uint64_t block = 0;    // the host block it was struck in (Engine::blockNow): same-frame hits share it
    bool released = false; // its key was let go
    bool sustained = false; // let go while the sustain pedal is down: it sounds on until the pedal lifts
    bool choking = false;
    float choke = 1.0f, chokeStep = 0.0f;
    float meter = 0.0f;
    bool fresh = true;        // started since the last sub-block began: its filter is set at once
    uint8_t engine = 0;       // the ENGINE a drum was struck with
    bool prime = false;       // its filter back from bypass: started from the signal, not stale values
    bool owns = false; // Choked voices keep their old patch until the fade ends.
    bool apart = false; // and, where a preset changed, the old filter, drive, envelopes and pitch too (Engine::crossOver)
#if MACHINE_SP16
    uint8_t cacheKind = 255; // invalidate the cold coefficients with the live voice state
#else
    Patch own;
#endif
    float gainFrom = 0.0f, gainTo = 0.0f, panLFrom = 1.0f, panLTo = 1.0f, panRFrom = 1.0f, panRTo = 1.0f; // per sub-block, ramped
    bool filterBypass = true; // the filter this sub-block: set at the sub-block's start, the same whatever the blocks
    bool bypassFade = false;  // the sub-block the filter goes into or out of bypass: across it, not a jump
    float tail = 0.0f;        // the filter's loudest output this sub-block: its ringing outlasts the machine
    uint32_t fadeIn = 0, fadeInLen = 0; // TERRAIN and PHASE: the samples of their first millisecond's fade still to go

    // The shared section's state.
    enum : uint8_t { attack, hold, decay, sustain, release, ended };
    uint8_t ampStage = attack;
#if MACHINE_SP16
    int16_t channel = -1;
#endif
    float amp = 0.0f;
    uint32_t holdLeft = 0;
    uint8_t filterStage = attack;
    float filterEnv = 0.0f;
    dsp::Svf filter;

    // The machine's state (each uses what it needs).
    uint32_t ph[6] {};
    float e[4] {};       // envelopes
    bool fmSharedFilter = false;
    uint8_t fmStage[2] {};
    uint32_t fmInc[4] {};         // FM TONE's operators' steps this sub-block
    float st[8] {};      // the newer machines' odd states (filters, counters, held values)
    float dcX = 0.0f, dcY = 0.0f; // a DC blocker's (VOX, PHASE, TERRAIN, GENDY, PULSAR)
#if !MACHINE_SP16
    Breakpoints points;
    Resonators modes;
#endif
    // PLUCK: where it writes in its line; PULSAR: the pulse count.
    uint32_t write = 0;
    uint32_t pulses = 0;
    float fmGx = 1.0f, fmGy = 0.0f; // and MIX's two gains
    float y1 = 0.0f, y2 = 0.0f;
    float lp = 0.0f;
    uint32_t t = 0, nextBurst = 0;
    int burst = 0;
    dsp::Noise noise;
    dsp::Svf aux;
};

struct Voice : VoiceState
{
#if MACHINE_SP16
    Patch own;
#endif
    // The machine's slow coefficients (its renderer's exp/pow/tan results), worked out for cacheKey's exact inputs
    // and kept while they hold (Engine::coefStale), so a block cut at every event does not work them out again for
    // each fragment. 255: nothing worked out yet.
    float cacheKey[14] {};
    float cacheF[10] {};
    uint32_t cacheI[8] {};
#if !MACHINE_SP16
    uint8_t cacheKind = 255;
#endif
};

#if MACHINE_SP16
// One note port. The host may pass a MIDI channel through and may give
// overlapping strikes of the same pitch independent CLAP note IDs.
struct NoteAddress
{
    int32_t id;
    int16_t channel;
    constexpr NoteAddress (int32_t n = -1, int16_t ch = -1) : id (n), channel (ch) {}
};
#else
using NoteAddress = int32_t;
#endif

class Engine
{
public:
    Engine()
    {
        for (uint32_t i = 0; i < params.count; ++i)
            v[params.rows[i].id] = params.rows[i].def;
        prepare (48000.0, 0); // ready before activation; activate() prepares it again at the host's rate
    }

    void prepare (double sampleRate, uint32_t)
    {
        rate = (float) sampleRate;
        fmRange[1] = 0.0f;
#if MACHINE_SP16 && defined(__arm__) && defined(__VFP_FP__)
        uint32_t mode;
        asm volatile ("vmrs %0, fpscr" : "=r"(mode));
        keyRounding = mode & (3u << 22);
        for (int i = 0; i < 128; ++i)
            keyHz[i] = 440.0f * std::exp2 (((float) i - 69.0f) / 12.0f);
#endif
        fmWidthBus.prepare (rate);
        fmChorusBus.prepare (rate);
        invRate = 1.0f / rate;
        openOct = std::log2 (std::min (0.42f * rate, 19500.0f));
        dcCoef = 1.0f - 2.0f * dsp::pi * 10.0f / rate;
        modalNoiseCoef = std::exp (-1.0f / (0.015f * rate));
        modalNoiseRate = std::sqrt (48000.0f / rate); // white noise into the modes: as loud at any rate as at 48 kHz
        pluckTensionCoef = std::exp (-1.0f / (0.03f * rate));
        slideCoef = 1.0f - std::exp (-(float) sub / (0.06f * rate)); // a slide's glide, a sub-block at a time
        modalStrikeRef = 0.0f;
        const float pos = 0.05f + 0.9f * dataSpec (modal, 4).def, tilt = dataSpec (modal, 2).def * 2.0f - 1.5f;
        for (int i = 0; i < 12; ++i) modalStrikeRef += modalStrike (i, pos, tilt);
        lineLength = 1024;
        while ((float) lineLength < rate / 11.5f) lineLength *= 2;
        lineStore.assign ((size_t) lineStride () * voiceCount, 0.0f);
        sharedDirty = true;
#if MACHINE_SP16
        lfoFor = -1.0f;
        organClick = 0.0f;
        shapeValid = false;
#endif
        reset();
    }

    void reset()
    {
        for (auto& voice : voices)
            voice = Voice {};
        for (auto& due : releaseDue)
            due = false;
        blockNow = 0;
        lfoPhase = 0;
        subLeft = 0;
        fmSpan = fmRead = 0;
#if defined(__ARM_NEON) && ! defined(__aarch64__)
        fmMixOnly = false;
#endif
        shaft = 0;
        fmWidthBus.reset();
        fmChorusBus.reset();
        lfoHeld = 0.0f;
#if MACHINE_SP16
        mainDirty = true;
        // A frame-zero strike reads these before control() runs.
        dataDestNow = 99;
        dataOffsetNow = 0.0f;
#endif
        bendSemis = 0.0f;
        wheel = 0.0f;
        pedalDown = legatoPedal = false;
        for (auto& key : portamentoFrom) key = -1;
        for (auto& m : meters)
            m.store (0.0f, std::memory_order_relaxed);
    }

    // A parameter's value (by id, already clamped). A new machine stops what sounds (its Data mean something else).
    void set (uint32_t id, float value)
    {
        if (id >= ParamId::end) return;
        const float before = v[id];
        v[id] = value;
        if (id == ParamId::machine && (int) before != (int) value)
            allNotesOff();
#if MACHINE_SP16
        // The selector and Data A-H are adjacent. Data I to K were added later.
        if (id <= ParamId::dataH || (id >= ParamId::dataI && id <= ParamId::dataK)) mainDirty = true;
        // Volume and cutoff move frequently. Leave unrelated envelopes alone.
        if (id == ParamId::filterFreq) cutoffDirty = true;
        else if (id == ParamId::volume) volumeDirty = true;
        else if (id >= ParamId::fmAAttack && id < ParamId::volume) sharedDirty = true;
#else
        if (id >= ParamId::fmAAttack && id <= ParamId::volume) sharedDirty = true;
#endif
        uint32_t slot = 0, field = 0;
        if (kitField (id, slot, field) && field == ParamId::kitMachine && (int) before != (int) value)
            for (auto& voice : voices)
                if (voice.on && voice.slot == (int8_t) slot) chokeVoice (voice);
    }

    // A preset or a project taken while notes sound, right after its values are set. The patches and the shared section
    // are still the old ones, until the next sub-block. A voice that a new machine stops keeps them for its fade. One that
    // plays on crosses over the next sub-block from a copy that keeps them, so a new filter type, DRIVE or ALGO is no jump.
    [[gnu::noinline, gnu::cold]] void crossOver()
    {
        for (auto& voice : voices)
        {
            if (! voice.on || voice.fresh || voice.apart) continue;
            if (voice.choking)
            {
                keepSection (voice);
                continue;
            }
            Voice* copy = nullptr;
            for (auto& free : voices)
                if (! free.on) { copy = &free; break; }
            if (copy == nullptr) continue; // eight sound at most, so only with eight more fading: it plays on as it is
            copyVoice (*copy, voice);
            chokeVoice (*copy);
            copy->chokeStep = 0.0f; // its gain fades it instead, over the same sub-block as the other's comes up
            keepSection (*copy);
            sections[copy - voices].volumeNow = 0.0f;
            voice.gainFrom = voice.gainTo = 0.0f;
        }
    }
    float sampleRate() const { return rate; }
    uint8_t machineKind() const { return (uint8_t) std::min<int> ((int) v[ParamId::machine], kindCount - 1); }
    uint8_t slotKind (uint32_t slot) const { return slotKinds[std::min<int> ((int) v[kitId (slot & 7, ParamId::kitMachine)], slotKindCount - 1)]; }

    void noteOn (int key, float vel, NoteAddress noteId = -1)
    {
        if (key < 0 || key > 127) return;
        vel = vel > 1.0f ? 1.0f : vel >= 0.0f ? vel : 0.0f; // (0 for what is not a number too)
        const uint8_t kind = machineKind();
        // The key it plays (playKey: KIT's pad in any bank, else the key itself): from here on a key is that one,
        // so its note-off, a choke, a re-press from another bank and CC 84 naming it all meet the same voices.
        key = playKey (kind, key);
        int& pending = portamentoFrom[slideChannel (noteId)];
        const int slideFrom = pending < 0 ? -1 : playKey (kind, pending);
        pending = -1;
        if (kind == kit)
        {
            const int slot = key - kitFirstKey;
            if (slot < 0 || slot >= (int) kitSlots) return;
            const uint8_t slotMachine = slotKind ((uint32_t) slot);
            const bool closedHat = slotMachine == hh && v[kitId ((uint32_t) slot, ParamId::kitData)] < 0.5f;
            const bool openHat = slotMachine == hh && ! closedHat;
            // The louder of this block's hits on the slot alone plays (a tie to the later one), and a closed
            // hat of this block beats an open one whichever order they came in. A hit that loses that way
            // never sounds and chokes nothing, so the losing is settled before anything is choked. A hit
            // struck in an earlier block that rendered nothing after it is no same-frame hit: it is choked
            // below like any ringing hit, never dropped silently (struckThisBlock, not fresh alone). On a gated
            // slot (VOX, PULSAR) an off between two hits lets the second through, as on the pitched machines: the
            // first, let go before it sounded, gives way below. A one-shot slot's off means nothing.
            bool loses = false;
            for (auto& voice : voices)
            {
                if (! voice.on || voice.choking || voice.slot < 0 || ! struckThisBlock (voice)) continue;
                const bool voiceOpen = voice.kind == hh && v[kitId ((uint32_t) voice.slot, ParamId::kitData)] >= 0.5f;
                if (voice.slot == slot && ! (voice.released && gatedVoice (voice)) && rawVelocity (voice) > vel) loses = true;
                else if (openHat && voice.kind == hh && ! voiceOpen) loses = true;
            }
            if (loses) return;
            for (auto& voice : voices)
            {
                if (! voice.on || voice.choking || voice.slot < 0) continue;
                const bool voiceOpen = voice.kind == hh && v[kitId ((uint32_t) voice.slot, ParamId::kitData)] >= 0.5f;
                if (voice.slot == slot)
                {
                    if (struckThisBlock (voice)) voice.on = false; // this block's quieter hit: it never sounds
                    else chokeVoice (voice);
                }
                else if (closedHat && voiceOpen) // a closed hat chokes the open ones
                {
                    if (struckThisBlock (voice)) voice.on = false;
                    else chokeVoice (voice);
                }
            }
            lastSlot.store ((uint8_t) slot, std::memory_order_relaxed);
            slotHits.fetch_add (1, std::memory_order_relaxed);
            start (pick(), slotMachine, (int8_t) slot, key, vel, noteId);
            return;
        }
        if (drum (kind)) // a drum machine on its own: one hit at a time
        {
            bool loses = false; // this block's earlier hit was louder, as in KIT above: settled before choking
            for (auto& voice : voices)
                if (voice.on && ! voice.choking && struckThisBlock (voice) && rawVelocity (voice) > vel) loses = true;
            if (loses) return;
            for (auto& voice : voices)
            {
                if (! voice.on || voice.choking) continue;
                if (struckThisBlock (voice)) voice.on = false;
                else chokeVoice (voice);
            }
            start (pick(), kind, -1, key, vel, noteId);
            return;
        }
        // A slide or tie moves the source without a fresh attack. CC 84 has
        // no note ID, so on the SP-16 it selects only the newest matching key.
        if (slideFrom >= 0)
        {
            const float target = 440.0f * std::exp2 (((float) key - 69.0f) / 12.0f);
            auto move = [&] (Voice& voice) {
                voice.key = key;
                setAddress (voice, noteId);
                voice.sustained = false;
                if (legatoPedal) voice.noteHz = target, voice.glideHz = 0.0f;
                else voice.glideHz = target;
            };
            Voice* source = nullptr;
            for (auto& voice : voices)
                if (voice.on && ! voice.released && ! voice.choking && voice.slot < 0 && voice.key == slideFrom
                    && sameChannel (voice, noteId))
                {
#if MACHINE_SP16
                    if (!source || voice.order > source->order) source = &voice;
#else
                    move (voice);
                    source = &voice;
#endif
                }
#if MACHINE_SP16
            if (source) move (*source);
#endif
            if (source) return;
        }
        // The key twice on one frame (Melodee gives every MIDI event of a block frame 0): the louder hit alone
        // plays, a tie to the later, as on the drums. A quieter later hit never sounds; a louder one takes the
        // earlier's place before it has played a sample. Settled before anything is let go or stolen. An off
        // between them (on, off, on: a note shorter than the block, then a pad on its key) lets the second through
        // whatever its velocity, and the first, let go before it sounded, gives way to it: the second plays as it
        // would alone, not over the first's step and release.
        uint32_t live = 0;
        bool match = false;
        for (auto& voice : voices)
        {
            if (!voice.on) continue;
            if (!voice.choking) ++live;
            if (voice.key != key) continue;
            match = true;
            if (!voice.choking && !voice.released && voice.slot < 0 && struckThisBlock (voice)
                && sameNote (voice, noteId, true) && rawVelocity (voice) > vel) return;
        }
        if (!match && live < polyphony)
        {
            start (pick(), kind, -1, key, vel, noteId);
            return;
        }
        // A winning retrigger replaces same-frame hits and releases older
        // matches even under sustain. Prefer released notes when stealing,
        // including any just released by this strike.
        uint32_t active = 0;
        Voice* oldest = nullptr;
        for (auto& voice : voices)
        {
            if (!voice.on) continue;
            if (voice.key == key && sameNote (voice, noteId, true))
            {
                if (!voice.choking && voice.slot < 0 && struckThisBlock (voice))
                {
                    voice.on = false;
                    continue;
                }
                releaseVoice (voice, true);
            }
            if (voice.choking) continue;
            ++active;
            if (oldest == nullptr || (voice.released && !oldest->released)
                || (voice.released == oldest->released && voice.order < oldest->order))
                oldest = &voice;
        }
        if (active >= polyphony) chokeVoice (*oldest);
        start (pick(), kind, -1, key, vel, noteId);
    }

#if MACHINE_SP16
    struct NoteOff { int32_t id; int16_t channel, key; };

    // Match a simultaneous chord in one voice scan. A voice can only
    // release once, even with duplicate offs or several IDs on one key.
    void fmNoteOffs (const NoteOff* notes, uint32_t count)
    {
        for (auto& voice : voices)
        {
            if (!voice.on || voice.released) continue;
            for (uint32_t i = 0; i < count; ++i)
                if (notes[i].key == voice.key && sameNote (voice, { notes[i].id, notes[i].channel }))
                {
                    releaseVoice (voice, false);
                    break;
                }
        }
    }
#endif

    // The key's notes let go; with a note id (>= 0) only that note, where its voice has an id of its own. While
    // the sustain pedal is down they sound on instead, until it lifts.
    void noteOff (int key, NoteAddress noteId = -1) { releaseKey (key < 0 ? -1 : playKey (machineKind(), key), noteId); }

    // Every note let go at once, the pedal's held ones too (CC 123); the pedal itself stays as it is.
    void releaseAllNotes()
    {
        for (auto& voice : voices)
            if (voice.on)
            {
                voice.released = true;
                voice.sustained = false;
                if (gatedVoice (voice)) letGo (voice);
            }
    }

    void sustainPedal (bool down)
    {
        pedalDown = down;
        if (! down) releaseSustained();
    }
    void legato (bool on) { legatoPedal = on; }
    void portamento (int fromKey, NoteAddress note) { portamentoFrom[slideChannel (note)] = fromKey; }
    // CC 121: the bend and wheel back to rest, the pedals up (their notes let go), no slide pending.
    void resetControllers()
    {
        bendSemis = 0.0f;
        wheel = 0.0f;
        legatoPedal = false;
        for (auto& key : portamentoFrom) key = -1;
        pedalDown = false;
        releaseSustained();
    }

    // A choke: the voices of `key` (all of them for -1) gone at once; with a note id, as noteOff.
    void chokeKey (int key, NoteAddress noteId = -1)
    {
        if (key >= 0) key = playKey (machineKind(), key);
        for (auto& voice : voices)
            if (voice.on && (key < 0 || voice.key == key) && sameNote (voice, noteId)) chokeVoice (voice);
    }

    // Every voice choked (all sound off, a new machine).
    void allNotesOff()
    {
        fmWidthBus.reset();
        fmChorusBus.reset();
        for (auto& voice : voices)
            if (voice.on) chokeVoice (voice);
    }

    void bend (float semitones) { bendSemis = semitones; }
    void modWheel (float amount) { wheel = amount < 0.0f ? 0.0f : amount > 1.0f ? 1.0f : amount; }

#if MACHINE_SP16 && defined(__arm__) && defined(__VFP_FP__)
    // The host may change rounding between callbacks. Invalidate just the
    // calculations that the original ARM renderer repeated on each tick.
    void setRounding (uint32_t mode)
    {
        if (rounding == mode) return;
        rounding = mode;
        dropTime.knob = sweepTime.knob = -1.0f;
        fmRange[1] = 0.0f;
        tuning.detune = tuning.mix = lfoFor = mixFor = feedFor = harmFor = fmWave.at = -1.0f;
        for (auto& s : fmStates) s.tuning[1] = 0.0f; // no carrier ratio is zero
        for (auto& s : finishStates) s.filter.octaves = NAN;
#if defined(__ARM_NEON)
        for (auto& f : fmFilters) f.octaves = NAN;
#endif
        pitchFor = 100.0f; // outside pitch bend + LFO range
        filterTuning.rate = 0.0f;
        std::fill_n (organLevels, 9, 0.0f);
        organClick = 0.0f;
        shapeValid = false;
    }
#endif
    // Same-frame hits belong to this process call alone, including zero-frame calls.
    void beginBlock() { ++blockNow; }

    // Look ahead only within a control step. Keep events, metering and
    // effects on the original boundaries even with per-frame volume or cutoff edits.
    uint32_t fmWindow() const
    {
#if defined(__ARM_NEON)
        if (fmSpan || machineKind() != fmTone) return 0;
        return subLeft ? subLeft : sub;
#else
        // Scalar contraction can round differently when a fragment grows.
        return 0;
#endif
    }

#if defined(__ARM_NEON) && ! defined(__aarch64__)
    // Re-enter lookahead at the next tick even when edits straddle the boundary.
    uint32_t mixLimit (uint32_t span) const
    {
        return fmMixOnly ? std::min (subLeft, span) : span;
    }

    // Keep scalar gain and envelope boundaries under directed rounding.
    void cacheMix()
    {
#if MACHINE_SP16
        if (rounding) return;
#endif
        // Volume and cutoff leave the voice list intact. Reuse it for
        // the cached slices when there are no outgoing voices or stereo FX.
        bool direct = main.kind == fmTone && !fmWidthBus.valid && !fmChorusBus.valid
                      && v[ParamId::fmWidth] == 0.0f && v[ParamId::fmChorus] == 0.0f;
        uint32_t mask = 0;
        for (uint32_t i = 0; i < voiceCount; ++i)
        {
            const auto& voice = voices[i];
            if (!voice.on) continue;
            if (voice.glideHz) return;
            if (voice.kind != fmTone || voice.engine == drums::v1 || voice.owns || voice.apart || voice.slot >= 0 || voice.choking)
                direct = false;
            mask |= 1u << i;
        }
        fmCachedVoices = direct ? mask : 0;
        fmMixOnly = true;
    }
#endif
    // A gated operator must see the actual release frame even if the
    // mode control has moved since that voice was struck.
    bool fmTriggersOnly() const
    {
#if MACHINE_SP16
        if (rounding) return false;
#endif
        for (uint32_t i = 0; i < voiceCount; ++i)
            if (voices[i].on && voices[i].kind == fmTone && voices[i].engine != drums::v1 && fmStates[i].gates)
                return false;
        return true;
    }

    // The ARMv7 control, voice and mix loops share four-way instruction
    // cache sets. Recheck their placement with --sweep and modes 25 and 26
    // after changing any of these functions or the compiler.
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    [[gnu::aligned(64)]]
#endif
    void render (float* left, float* right, uint32_t frames, uint32_t fmFrames = 0)
    {
#if defined(__ARM_NEON) && ! defined(__aarch64__)
        // Dry voices can sum short cached slices in order. Keep the last
        // frame on the regular path for releases and voice tails.
        if (fmRead && fmMixOnly && fmCachedVoices && right && right != left && frames && frames <= 2 && frames < subLeft)
        {
            // One loop keeps the compiler from cloning the mixer for pairs.
            // A single frame has identical endpoints and only writes the first sum.
            float sample = 0.0f, next = 0.0f;
            for (uint32_t mask = fmCachedVoices; mask; mask &= mask - 1)
            {
                const uint32_t k = __builtin_ctz (mask);
                const float* x = fmBuffer[k] + fmRead;
                const float last = x[frames - 1];
                sample += x[0];
                next += last;
                const float peak = std::max (std::fabs (x[0]), std::fabs (last));
                auto& level = voices[k].meter;
                level = std::max (peak, level * 0.85f);
            }
            // With every meter occupied in slot order, no voice search or
            // compaction is needed. Gaps and fading voices use the usual scan.
            constexpr uint32_t meterCount = sizeof (meters) / sizeof (meters[0]);
            if (fmCachedVoices == (1u << meterCount) - 1)
            {
                for (uint32_t i = 0; i < meterCount; ++i)
                    meters[i].store (std::min (1.0f, voices[i].meter), std::memory_order_relaxed);
            }
            else publishMeters();
            *left = *right = sample;
            if (frames == 2) left[1] = right[1] = next;
            fmRead += frames;
            subLeft -= frames;
            shaft += (uint64_t) frames * (uint32_t) (pitchRatio * 16777216.0f);
            return;
        }
#endif
        if (fmFrames > frames) fmSpan = fmFrames;
        std::fill (left, left + frames, 0.0f);
        if (right != nullptr) std::fill (right, right + frames, 0.0f);
        // Sub-blocks run on a grid of their own, counted across calls, so the sound is the same however the host cuts
        // its blocks (and wherever its events fall).
        for (uint32_t done = 0; done < frames;)
        {
            const bool boundary = subLeft == 0;
            if (boundary)
            {
                control (sub);
#if defined(__ARM_NEON) && ! defined(__aarch64__)
                fmPair.previous = nullptr;
                fmFiltered = 0;
                fmWrite ^= 1;
                fmAssigned = false;
#endif
                subLeft = sub;
            }
#if defined(__ARM_NEON) && ! defined(__aarch64__)
            fmVelocity = -1.f;
#endif
            const uint32_t n = std::min (subLeft, frames - done);
            const bool subEnd = n == subLeft; // this call finishes the sub-block: voices that have ended stop here
            const uint32_t at = sub - subLeft; // where in the sub-block this call starts
            // Only the V2 FM bus has a side signal. The normal mono path
            // has no delay reads. Keep the two paths on the same grid.
            const float amount = v[ParamId::fmWidth];
            const bool wide = (amount > 0.0f || fmWidthBus.valid) && right;
            const float chorus = v[ParamId::fmChorus];
            const bool moving = chorus > 0.0f || fmChorusBus.valid;
            const bool liveFm = (wide || moving) && machineKind() == fmTone &&
                std::any_of (std::begin (voices), std::end (voices), [] (const Voice& x) {
                    return x.on && x.kind == fmTone && x.engine != drums::v1;
                });
            const bool stereo = liveFm && wide;
            bool foreign = false;
            // Keep the bass centered, then bring the sides in as the
            // last key fades. One control update for the whole FM bus.
            const float focus = v[ParamId::fmFocus];
            if (stereo && focus > 0.0f && (boundary || !fmWidthBus.valid))
            {
                float level = 0.0f, air = 0.0f;
                for (const auto& voice : voices)
                    if (voice.on && voice.kind == fmTone && voice.engine != drums::v1)
                    {
                        if (voice.ampStage != Voice::release && voice.ampStage != Voice::ended)
                        {
                            level = 1.0f;
                            break;
                        }
                        if (voice.amp > level)
                        {
                            level = voice.amp;
                            air = fmStates[&voice - voices].air;
                        }
                    }
                const float height = std::sqrt (std::sqrt (level));
                fmWidthBus.narrow = 0.85f * (1.0f - height);
                // With Air, tuck the moving taps behind the tonal decay,
                // then let the very last reflections spread a little.
                // The width bus slews the result between control points.
                if (air > 0.0f && height < 0.50f)
                {
                    const float tuck = std::min (1.0f, (0.50f - height) * 8.0f);
                    const float spread = std::clamp ((0.32f - height) * 7.0f, 0.0f, 1.0f);
                    fmWidthBus.narrow += air * (0.12f * tuck - 0.34f * spread);
                }
            }
            for (auto& voice : voices)
                if (voice.on)
                {
                    // Count outgoing non-FM voices before settle can switch
                    // them off, without scanning the bank a second time.
                    const bool fm2 = voice.kind == fmTone && voice.engine != drums::v1;
                    if (!fm2) foreign = true;
#if defined(__ARM_NEON) && ! defined(__aarch64__)
                    if (fm2 && !voice.owns && !voice.apart && main.kind == fmTone && voice.slot < 0 && !voice.glideHz)
                    {
                        float* l = left + done;
                        float* r = right ? right + done : scratch;
                        if (fmMixOnly && !voice.choking)
                        {
                            fmMix (voice, l, r, n, subEnd);
                            continue;
                        }
                        if (!voice.fadeIn && n == sub)
                        {
                            float* mono = fmBuffer[&voice - voices];
                            renderFm2 (voice, main, mono, sub, true, 0);
                            const float level = finishVoice (voice, main, mono, l, r, sub, true, true, 0, true);
                            settle (voice, level, false, true);
                            continue;
                        }
                        if (!voice.fadeIn && fmSpan == sub)
                        {
                            // On a split step, reuse the trigger-mode oscillators
                            // and finish each envelope fragment at its event time.
                            float* mono = fmBuffer[&voice - voices] + fmRead;
                            if (!fmRead) renderFm2 (voice, main, mono, sub, true, 0);
                            const float level = finishVoice (voice, main, mono, l, r, n, boundary, subEnd, at, true);
                            settle (voice, level, false, subEnd);
                            continue;
                        }
                    }
#endif
                    const bool apart = voice.apart;
                    if (apart) swapSection (voice);
                    renderVoice (voice, left + done, right ? right + done : scratch, n, boundary, subEnd, at);
                    if (apart) swapSection (voice), voice.on = voice.on && ! (subEnd && voice.gainTo == 0.0f); // faded out
                }
            if (moving)
            {
                // Never process a V1 note or an outgoing kit voice through
                // the mono return while a machine change is fading it out.
                if (liveFm && !foreign)
                    fmChorusBus.apply (left + done, right ? right + done : nullptr, n, at, chorus,
                                       v[ParamId::fmChorusRate], v[ParamId::fmChorusDepth]);
                else fmChorusBus.reset();
            }
            if (stereo)
            {
                fmWidthBus.apply (left + done, right + done, n, amount, focus);
                if (subEnd && amount == 0.0f && fmWidthBus.gain < 1e-6f) fmWidthBus.reset();
            }
            else if (fmWidthBus.valid) fmWidthBus.reset();
            if (right == nullptr) std::fill (scratch, scratch + n, 0.0f);
            if (fmSpan)
            {
                fmRead += n;
                if (fmRead == fmSpan)
                {
                    fmRead = fmSpan = 0;
#if defined(__ARM_NEON) && ! defined(__aarch64__)
                    fmMixOnly = false;
#endif
                }
            }
            subLeft -= n;
            done += n;
            shaft += (uint64_t) n * (uint32_t) (pitchRatio * 16777216.0f);
        }
        publishMeters();
    }

    // The screen's meters: each FM voice, the drum, or each KIT slot (0..1), and the slot the last pad played.
    float meter (uint32_t i) const { return i < 8 ? meters[i].load (std::memory_order_relaxed) : 0.0f; }
    uint8_t slotShown() const { return lastSlot.load (std::memory_order_relaxed); }
    uint32_t kitHits() const { return slotHits.load (std::memory_order_relaxed); } // KIT pads played so far
    bool sounding() const
    {
        for (const auto& voice : voices)
            if (voice.on) return true;
        return false;
    }

private:
    float rate = 48000.0f, invRate = 1.0f / 48000.0f, dcCoef = 0.9987f;
    // MODAL's noise burst's fall and its level against the rate, PLUCK's TENSION glide; the default patch's strike.
    float modalNoiseCoef = 0.0f, modalNoiseRate = 1.0f, pluckTensionCoef = 0.0f, modalStrikeRef = 1.0f;
    fm::Width fmWidthBus;
    float v[ParamId::end] {};
    Voice voices[voiceCount];
#if MACHINE_SP16
    // Keep the two large model-specific banks out of the hot voice array.
    // Starting any other sound leaves both banks untouched, even during steals.
    Breakpoints points[voiceCount];
    Resonators modes[voiceCount];
    Breakpoints& breakpoints (Voice& voice) { return points[&voice - voices]; }
    Resonators& resonators (Voice& voice) { return modes[&voice - voices]; }
#else
    static Breakpoints& breakpoints (Voice& voice) { return voice.points; }
    static Resonators& resonators (Voice& voice) { return voice.modes; }
#endif
    uint64_t started = 0;
    uint64_t blockNow = 0; // the host block being played (beginBlock counts them)
    uint32_t lfoPhase = 0, subLeft = 0;
    float lfoHeld = 0.0f, lfoNow = 0.0f;
    uint32_t dataDestNow = 99;
    float dataOffsetNow = 0.0f;
    dsp::Noise lfoNoise;
    float bendSemis = 0.0f, wheel = 0.0f;
    bool pedalDown = false, legatoPedal = false; // CC 64 and CC 68
    // CC 84 names the source key for the next strike on its channel.
#if MACHINE_SP16
    int portamentoFrom[16];
    static unsigned slideChannel (NoteAddress note) { return unsigned (note.channel) & 15u; }
#else
    int portamentoFrom[1];
    static unsigned slideChannel (NoteAddress) { return 0; }
#endif
    float slideCoef = 1.0f;                       // a slide's glide a sub-block (prepare() sets it from the rate)
    float scratch[sub] {};
    // PLUCK's strings, one a voice, long enough for about 12 Hz at the rate in use (a power of two, made when the
    // plug-in is activated, never on the audio thread).
    std::vector<float> lineStore;
    uint32_t lineLength = 4096;
    // From one voice's to the next's: V2 has two strings in it. Not a power of two: equal places in every line would
    // contend for the same four ways of the cache.
    uint32_t lineStride () const { return 2 * tones::ringRoom (lineLength); }
    std::atomic<float> meters[8] {};
    std::atomic<uint8_t> lastSlot { 0 };
    std::atomic<uint32_t> slotHits { 0 };

    // This sub-block's shared values.
    Patch main, slots[kitSlots];
    float pitchRatio = 1.0f, lfoAmp = 1.0f, volumeNow = 1.0f;
    float cutoffOct = 0.0f, reso = 0.0f, envOct = 0.0f;
    uint8_t filterKind = 0;
    float filterAttackStep = 1.0f, filterDecayCoef = 0.0f;
    float ampAttackStep = 1.0f, ampDecayCoef = 0.0f, ampReleaseCoef = 0.0f;
    uint32_t ampHoldFrames = 0;
    bool ampInf = true;
    float driveGain = 1.0f, driveMakeup = 1.0f;
    bool driving = false;
#if MACHINE_SP16
    // Shared across voices, including stolen ones. Key by the actual patch values:
    // a fading voice can still have its own patch after a machine change.
    struct FmTuning
    {
        float detune = -1.0f, mix = -1.0f;
        float a = 1.0f, b1 = 1.0f, b2 = 1.0f, gx = 1.0f, gy = 0.0f;
    } tuning;
    // Adjacent notes in a chord often have the same filter envelope. Only
    // the coefficients are shared. Integrators and bypass fades stay per voice.
    struct FilterTuning
    {
        float octaves = 0.0f, resonance = -1.0f, rate = 0.0f, hz = 0.0f;
        dsp::Svf coefficients;
        bool ready = false;
    } filterTuning;
    bool volumeDirty = false, cutoffDirty = false, mainDirty = true;
    float pitchFor = 0.0f; // pitchRatio starts at exp2(0)
    uint32_t rounding = 0, sharedRounding = 0;
    // Consecutive MODAL strikes can use the same twelve pitch-independent
    // ratios, losses and gains. A later edit must not alter a fading bank.
    ModalShape lastShape;
    float shapeKey[7] {};
    bool shapeValid = false;
    float organLevels[9] {};
    float organClick = 0.0f;
    float lfoFor = -1.0f;
    uint32_t lfoInc = 0;
#elif defined(__ARM_NEON) && ! defined(__aarch64__)
    static constexpr uint32_t rounding = 0;
#endif
    float fmAtk[2] {}, fmDec[2] {}, fmEnd[2] {}, fmLev[2] {};
    float fmLevels[3] {}; // the second engine's: A, B1 and B2
    // The second engine's too: what each voice's sub-block moves between and its filter's past, HARM's wave and MIX's two gains.
    fm::Chorus fmChorusBus;
    fm::State fmStates[voiceCount] {};
    drums::State drumStates[voiceCount] {};
    tones::State toneStates[voiceCount] {};
    tones::Extra toneExtras[voiceCount] {};
    finish::State finishStates[voiceCount] {};
    finish::Filter* lastFilter = &finishStates[0].filter; // the last one worked out
    float openOct = 0.0f;                                 // a cutoff this high is as good as none
    uint64_t shaft = 0; // how far ORGAN's wheels have turned, a key down or not: samples, the bend in them, 24 bits after the point
    drums::Tuning tunings[kitSlots + 1] {}; // the slots', then the machine's on its own
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    fm::PairBlock fmPair;
    finish::FullStep fmStep;
    uint32_t fmFiltered = 0;
    // Keep the last tick available for a filter bypass crossfade.
    finish::Filter fmFilters[2];
    unsigned fmWrite = 0;
    bool fmAssigned = false;
    // Share settings within one slice. Velocity and the release adjusted
    // by Air are the two per-note inputs.
    float fmVelocity = -1.f;
    finish::Section fmSection {};
#endif
    float fmRange[12] {};
    bool fmClear = false;
    // Pitch drop and mix sweep latch their durations on note-on. A chord
    // shares the knob conversions, while each voice keeps its own clock.
    struct StrikeTime
    {
        float knob = -1.0f, seconds = 0.0f;
        float get (float x)
        {
            if (knob != x) knob = x, seconds = timeSeconds (x);
            return seconds;
        }
    } dropTime, sweepTime;
    float mixFor = -1.0f, mixX = 1.0f, mixY = 0.0f, harmFor = 0.0f, harmBusy = 1.0f, feedFor = 0.0f, feedTurns = 0.0f;
    // The shared section's coefficients worked out again only when one of its parameters (or the rate) changed.
    bool sharedDirty = true;
    float cutoffBase = 0.0f, volumeBase = 1.0f;
    // The shared section as a voice that is `apart` keeps it.
    struct Section
    {
        float pitchRatio, volumeNow, cutoffOct, reso, envOct, filterAttackStep, filterDecayCoef;
        float ampAttackStep, ampDecayCoef, ampReleaseCoef, driveGain, driveMakeup;
        float fmAtk[2], fmDec[2], fmEnd[2], fmLev[2], fmLevels[3];
        uint32_t ampHoldFrames;
        uint8_t filterKind;
        bool ampInf, driving;
    };
    Section sections[voiceCount] {};
#if !MACHINE_SP16
    // Host note IDs on the desktop and MPC. SP-16 keeps them in VoiceState.
    NoteAddress noteIds[voiceCount] {};
#endif
    void setAddress (Voice& voice, NoteAddress note)
    {
#if MACHINE_SP16
        voice.noteId = note.id;
        voice.channel = note.channel;
#else
        noteIds[&voice - voices] = note;
#endif
    }
    // Each voice let go before it had played a sample (letGo): it releases where the 32-frame step it started in ends.
    bool releaseDue[voiceCount] {};

    Voice& pick()
    {
        for (auto& voice : voices)
            if (! voice.on) return voice;
        Voice* pick = &voices[0]; // all busy: the quietest fading one, else the oldest
        for (auto& voice : voices)
        {
            if (voice.choking && ! pick->choking) pick = &voice;
            else if (voice.choking && pick->choking ? voice.choke * voice.amp < pick->choke * pick->amp
                                                    : voice.choking == pick->choking && voice.order < pick->order)
                pick = &voice;
        }
        return *pick;
    }

    bool sameChannel (const Voice& voice, NoteAddress note) const
    {
#if MACHINE_SP16
        return note.channel < 0 || voice.channel == note.channel;
#else
        (void) voice;
        (void) note;
        return true;
#endif
    }

    bool sameNote (const Voice& voice, NoteAddress note, bool retrigger = false) const
    {
#if MACHINE_SP16
        // A restrike also releases the previous pedal-held voice, while
        // independently held IDs keep sounding. Anonymous offs match all IDs.
        return sameChannel (voice, note) && (voice.noteId == note.id || (retrigger ? voice.sustained : note.id < 0));
#else
        const auto own = noteIds[&voice - voices];
        return retrigger || note < 0 || own < 0 || own == note;
#endif
    }

    // A voice whose amp hears note-off: the tonal machines, and the struck ones on their own (in KIT they ring
    // out as one-shots).
    static bool gatedVoice (const Voice& voice) { return tonal (voice.kind) || (struck (voice.kind) && voice.slot < 0); }
    // How hard a voice was struck, before KICK's ACCENT reshaped its velocity.
    static float rawVelocity (const Voice& voice) { return voice.kind == kick ? voice.st[6] : voice.velocity; }
    // Struck in this host block with nothing of it rendered yet: the same-frame hits louder-wins settles.
    // Fresh alone would also claim a hit an earlier block left unrendered (a 0-frame call, a note stamped
    // past the block's end); the block it was struck in tells them apart.
    bool struckThisBlock (const Voice& voice) const { return voice.fresh && voice.block == blockNow; }

    void releaseVoice (Voice& voice, bool force)
    {
        if (!voice.released)
        {
            voice.released = true;
            if (!gatedVoice (voice)) return;
            if (pedalDown && !force) voice.sustained = true;
            else letGo (voice);
        }
        else if (force && voice.sustained)
        {
            voice.sustained = false;
            if (gatedVoice (voice)) letGo (voice);
        }
    }
    void releaseKey (int key, NoteAddress noteId)
    {
        for (auto& voice : voices)
            if (voice.on && (key < 0 || voice.key == key) && sameNote (voice, noteId))
                releaseVoice (voice, false);
    }
    void releaseSustained()
    {
        for (auto& voice : voices)
            if (voice.on && voice.sustained)
            {
                voice.sustained = false;
                if (gatedVoice (voice)) letGo (voice);
            }
    }
    // A gated voice's amp to RELEASE. One that has played nothing yet (its note on and off on one frame, as Melodee
    // sends a note shorter than its 128-frame block) first plays to the end of the 32-frame step it started in, so a
    // short note sounds rather than being let go at the silence its attack starts from; the step's end is on the
    // engine's own grid, the same whatever the host's blocks.
    void letGo (Voice& voice)
    {
        if (voice.ampStage == Voice::ended) return;
        if (voice.fresh) releaseDue[&voice - voices] = true;
        else voice.ampStage = Voice::release;
    }

    // Whether a voice's slow coefficients (Voice::cacheF/cacheI, and its aux filter's setting) no longer answer
    // to their inputs and must be worked out again. The inputs are the pitch as it stands (the note and this
    // sub-block's pitchRatio, which bend and an LFO to PITCH move), every Data knob after the LFO (a Data value
    // in its units is a pure function of its knob and the machine), and KICK's struck pitch and raw velocity.
    // Compared to the bit: what it then recomputes with the same expressions is the same sound, only sooner.
    bool coefStale (Voice& voice, const Patch& p)
    {
        const float key[14] = { pitchRatio, voice.noteHz, p.knob[0], p.knob[1], p.knob[2], p.knob[3], p.knob[4],
                                p.knob[5], p.knob[6], p.knob[7], p.knob[8], p.knob[9], voice.st[6], voice.st[7] };
        if (voice.cacheKind == voice.kind && std::memcmp (key, voice.cacheKey, sizeof (key)) == 0) return false;
        std::memcpy (voice.cacheKey, key, sizeof (key));
        voice.cacheKind = voice.kind;
        return true;
    }

    void chokeVoice (Voice& voice)
    {
        if (voice.choking) return;
        if (struckThisBlock (voice)) // choked on the frame it was struck (CC 120 with the note, a steal): it never sounds
        {
            voice.on = false;
            return;
        }
        voice.sustained = false;
        const Patch& patch = voice.slot >= 0 ? slots[voice.slot] : main;
        if (! voice.owns && patch.kind == voice.kind) voice.own = patch, voice.owns = true;
        voice.choking = true;
        voice.chokeStep = voice.choke / std::max (1.0f, chokeSeconds * rate);
    }

    // A voice's own section for the engine's, and back.
    [[gnu::noinline, gnu::cold]] void swapSection (const Voice& voice)
    {
        Section& s = sections[&voice - voices];
        std::swap (s.pitchRatio, pitchRatio), std::swap (s.volumeNow, volumeNow);
        std::swap (s.cutoffOct, cutoffOct), std::swap (s.reso, reso), std::swap (s.envOct, envOct), std::swap (s.filterKind, filterKind);
        std::swap (s.filterAttackStep, filterAttackStep), std::swap (s.filterDecayCoef, filterDecayCoef);
        std::swap (s.ampAttackStep, ampAttackStep), std::swap (s.ampDecayCoef, ampDecayCoef), std::swap (s.ampReleaseCoef, ampReleaseCoef);
        std::swap (s.ampHoldFrames, ampHoldFrames), std::swap (s.ampInf, ampInf);
        std::swap (s.driveGain, driveGain), std::swap (s.driveMakeup, driveMakeup), std::swap (s.driving, driving);
        std::swap (s.fmAtk, fmAtk), std::swap (s.fmDec, fmDec), std::swap (s.fmEnd, fmEnd), std::swap (s.fmLev, fmLev);
        std::swap (s.fmLevels, fmLevels);
    }
    void keepSection (Voice& voice)
    {
        sections[&voice - voices] = { pitchRatio, volumeNow, cutoffOct, reso, envOct, filterAttackStep, filterDecayCoef,
                                      ampAttackStep, ampDecayCoef, ampReleaseCoef, driveGain, driveMakeup,
                                      { fmAtk[0], fmAtk[1] }, { fmDec[0], fmDec[1] }, { fmEnd[0], fmEnd[1] }, { fmLev[0], fmLev[1] },
                                      { fmLevels[0], fmLevels[1], fmLevels[2] },
                                      ampHoldFrames, filterKind, ampInf, driving };
        voice.apart = true;
    }
    void copyVoice (Voice& to, const Voice& from)
    {
        const auto a = &to - voices, b = &from - voices;
        to = from;
#if !MACHINE_SP16
        noteIds[a] = noteIds[b];
#endif
        if (from.engine != drums::v1) finishStates[a] = finishStates[b];
        releaseDue[a] = false;
        if (from.engine != drums::v1 && from.kind == fmTone) fmStates[a] = fmStates[b];
        if (from.engine != drums::v1 && from.kind <= efm && from.kind != fmTone) drumStates[a] = drumStates[b];
        if (from.engine != drums::v1 && from.kind > efm)
        {
            toneStates[a] = toneStates[b];
            if (from.kind == modal) toneExtras[a].bank = toneExtras[b].bank;
            if (from.kind == pluck)
            {
                toneExtras[a].strings = toneExtras[b].strings;
                const uint32_t ring = tones::ringRoom (lineLength), used = std::min (ring, toneExtras[b].strings.size + tones::beyond);
                for (uint32_t k = 0; k < 2; ++k)
                    std::copy_n (&lineStore[(size_t) b * lineStride () + k * ring], used, &lineStore[(size_t) a * lineStride () + k * ring]);
            }
            return;
        }
#if MACHINE_SP16
        if (from.kind == gendy) points[a] = points[b];
        if (from.kind == modal) modes[a] = modes[b];
#endif
        if (from.kind != pluck) return;
        // The string, as far back as the copy reads in its two sub-blocks at most: a period, a tenth for TENSION and a slide.
        const uint32_t mask = lineLength - 1, reach = (uint32_t) std::min ((float) lineLength, 1.1f * from.st[4] + 2.0f * (float) sub);
        const float* source = &lineStore[(size_t) b * lineStride ()];
        float* line = &lineStore[(size_t) a * lineStride ()];
        for (uint32_t j = 1; j <= reach; ++j) line[(from.write - j) & mask] = source[(from.write - j) & mask];
    }

    void start (Voice& voice, uint8_t kind, int8_t slot, int key, float vel, NoteAddress noteId)
    {
        const uint32_t seed = voice.noise.s ^ (uint32_t) (started * 2654435761u) ^ (uint32_t) key;
#if MACHINE_SP16
        // A new voice reads no saved patch before chokeVoice copies one.
        // Each renderer fills its coefficient cache on a miss (PLUCK on fresh).
        static_cast<VoiceState&> (voice) = VoiceState {};
#else
        voice = Voice {};
#endif
        voice.on = true;
        voice.kind = kind;
        voice.slot = slot;
        voice.key = key;
        setAddress (voice, noteId);
        releaseDue[&voice - voices] = false;
        voice.velocity = vel;

#if MACHINE_SP16 && defined(__arm__) && defined(__VFP_FP__)
        // Keep the KIT base pitch on its original path under directed rounding.
        if (kind == fmTone && slot < 0 && !rounding && !keyRounding) voice.noteHz = keyHz[key];
        else
#endif
            voice.noteHz = 440.0f * std::exp2 (((float) (slot >= 0 ? slotBaseKey : key) - 69.0f) / 12.0f);
        voice.order = ++started;
        voice.block = blockNow;
        voice.noise.seed (seed * 1664525u + 1013904223u);
        voice.e[0] = voice.e[1] = voice.e[2] = voice.e[3] = 1.0f;
        voice.ampStage = Voice::attack;
        voice.amp = 0.0f;
        voice.filterStage = Voice::attack;
        if (kind == fmTone)
        {
            voice.e[0] = voice.e[1] = 0.0f;
            voice.fmStage[0] = voice.fmStage[1] = 0;
            auto& state = fmStates[&voice - voices];
            state = {};
            // Latch the two modes at the strike, including parameter locks on this frame.
            state.gates = (v[ParamId::fmAMode] >= 0.5f ? 1 : 0) | (v[ParamId::fmBMode] >= 0.5f ? 2 : 0);
        }
        if (kind == pulsar) voice.st[0] = 0.0f; // the first pulse at once
        if (kind == pluck) voice.write = 0, voice.st[0] = -1.0f; // its line is filled on its first sub-block
        if (kind == cp) voice.burst = 1, voice.nextBurst = 0, voice.e[1] = 0.0f;
        if (kind == gnd) voice.lp = 0.0f;
        // Its Data as they are now, not as the sub-block began: a value set at the note's own frame (a step's
        // automation) is what it strikes with (KICK's ACCENT, GENDY's POINTS, PLUCK's pick, MODAL's mallet), and a new
        // machine's Data are its own. Knobs that have not moved keep their values (fillPatch works out only the rest).
        Patch& patch = slot >= 0 ? slots[slot] : main;
        fillPatch (patch, kind, slot, dataDestNow, dataOffsetNow);
        if (slot >= 0) fillSlotMix ((uint32_t) slot);
        // A note plays out on the ENGINE it was struck with.
        voice.engine = (uint8_t) patch.v[engineOf (kind)];
        if (kind == fmTone && voice.engine != drums::v1)
        {
            voice.ph[fm::B1] = dsp::turns (v[ParamId::fmB1Phase]);
            auto& fmVoice = fmStates[&voice - voices];
            fmVoice.releaseMix = v[ParamId::fmReleaseMix];
            fmVoice.air = v[ParamId::fmAir];
            fmVoice.drop = v[ParamId::fmDrop] * envelopeOctaves;
            if (fmVoice.drop > 0.0f)
            {
                const float seconds = dropTime.get (v[ParamId::fmDropTime]);
                if (seconds > 0.0f) fmVoice.dropStep = invRate / seconds;
                else fmVoice.drop = 0.0f;
            }
            fmVoice.depthMix = v[ParamId::fmMixSweep];
            if (fmVoice.depthMix != 0.0f)
                fmVoice.step = invRate / std::max (0.005f, sweepTime.get (v[ParamId::fmSweepTime]));
        }
        if (voice.engine != drums::v1 && kind <= efm && kind != fmTone) drumStates[&voice - voices].start (voice.noise.s);
        if (voice.engine != drums::v1 && kind > efm) toneStates[&voice - voices].begin (voice.noise.s, vel, key, firstKey (voice));
#if MACHINE_SP16
        if (kind == modal) resonators (voice) = Resonators {};
        if (kind == gendy) breakpoints (voice) = Breakpoints {};
#endif
        if (kind == gendy) // a sine over its POINTS to start from, so the first cycles are a tone with no offset
        {
            auto& path = breakpoints (voice);
            const int points = std::min (16, std::max (3, (int) patch.v[0]));
            for (int i = 0; i < 16; ++i)
            {
                path.pointAmp[i] = i < points ? 0.7f * dsp::sine ((uint32_t) ((float) i * (dsp::cycle / (float) points))) : 0.0f;
                path.pointDur[i] = 1.0f;
            }
        }
        if (kind == terrain || kind == phase) // they start mid-wave: a millisecond's fade in, not a click
            voice.fadeIn = voice.fadeInLen = std::max<uint32_t> (1, (uint32_t) (0.001f * rate));
        if (kind == kick)
        {
            // ACCENT: how far the velocity reaches (none: every hit the same), and its push into DRIVE.
            voice.st[6] = vel;
            voice.velocity = 1.0f - patch.knob[9] * (1.0f - vel);
            voice.st[7] = slot >= 0 ? 1.0f : std::min (8.0f, std::max (0.125f, std::exp2 ((float) (key - kickBaseKey) / 12.0f)));
            voice.e[1] = 0.0f; // the amp from its attack
        }
    }

    void fillSlotMix (uint32_t s)
    {
        slots[s].level = v[kitId (s, ParamId::kitLevel)] * 1.25f;
        const float pan = v[kitId (s, ParamId::kitPan)];
        slots[s].panL = std::min (1.0f, 1.0f - pan);
        slots[s].panR = std::min (1.0f, 1.0f + pan);
    }

    // --- The slower changes ------------------------------------------------------------------------------------
    float lfoValue()
    {
        const uint32_t wave = (uint32_t) v[ParamId::lfoWave];
        const float p = (float) lfoPhase * (1.0f / dsp::cycle);
        switch (wave)
        {
            case 0: return p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p; // triangle
            case 1: return 1.0f - 2.0f * p;                              // saw (down)
            case 2: return p < 0.5f ? 1.0f : -1.0f;                      // square
            case 3: return lfoHeld;                                      // sample and hold
            default: return dsp::sine (lfoPhase);
        }
    }

    void fillPatch (Patch& patch, uint8_t kind, int slot, uint32_t dataDest, float offset)
    {
#if MACHINE_SP16
        // The main patch is shared across a chord. A Data LFO can change a
        // knob at each tick, so only reuse the whole patch without one.
        if (slot < 0)
        {
            if (!mainDirty && dataDest == 99 && patch.valuesFor == kind) return;
            mainDirty = dataDest != 99;
        }
#endif
        const bool known = patch.valuesFor == kind;
        patch.kind = kind;
        patch.valuesFor = kind;
        for (uint32_t k = 0; k < dataCount; ++k)
        {
            float x = v[slot >= 0 ? kitDataId ((uint32_t) slot, k) : dataId (k)];
            if (k == dataDest) x = std::min (1.0f, std::max (0.0f, x + offset));
            if (known && x == patch.knob[k]) continue; // unchanged: its value (pow, exp, log) as it was
            patch.knob[k] = x;
            patch.v[k] = dataValue (dataSpec (kind, k), x);
        }
    }

#if defined(__ARM_NEON) && ! defined(__aarch64__)
    [[gnu::hot]]
#endif
    void control (uint32_t frames)
    {
        using namespace ParamId;
        // The LFO, free-running.
        const uint32_t before = lfoPhase;
#if MACHINE_SP16
        if (lfoFor != v[lfoSpeed])
        {
            lfoFor = v[lfoSpeed];
            lfoInc = dsp::step (lfoHz (lfoFor), invRate);
        }
        lfoPhase += lfoInc * frames;
#else
        lfoPhase += dsp::step (lfoHz (v[lfoSpeed]), invRate) * frames;
#endif
        if (lfoPhase < before) lfoHeld = lfoNoise.next(); // a new step each turn
        lfoNow = lfoValue();
        float depth = v[lfoDepth];
        depth += (depth < 0.0f ? -wheel : wheel); // the mod wheel deepens it
        depth = std::min (1.0f, std::max (-1.0f, depth));
        const float l = depth * lfoNow;
        const uint32_t dest = (uint32_t) v[lfoDest];
        const float pitch = (bendSemis + (dest == 0 ? 12.0f * l : 0.0f)) / 12.0f;
#if MACHINE_SP16
        if (pitchFor != pitch)
        {
            pitchFor = pitch;
            pitchRatio = std::exp2 (pitch);
        }
#else
        pitchRatio = std::exp2 (pitch);
#endif
        lfoAmp = dest == 2 ? 1.0f - std::fabs (depth) * 0.5f * (1.0f - (depth < 0.0f ? -lfoNow : lfoNow)) : 1.0f;
        const uint32_t dataDest = dest >= 3 ? dest - 3 : 99;
        const float dataOffset = 0.5f * l;
        dataDestNow = dataDest;
        dataOffsetNow = dataOffset;

        // The patches: the main machine's Data, or each slot's.
        const uint8_t kind = machineKind();
        if (kind == kit)
        {
            unsigned used = 0;
            for (const auto& voice : voices)
                if (voice.on && voice.slot >= 0) used |= 1u << voice.slot;
            for (uint32_t s = 0; s < kitSlots; ++s)
            {
                if (!(used & (1u << s))) continue;
                fillPatch (slots[s], slotKind (s), (int) s, dataDest, dataOffset);
                fillSlotMix (s);
            }
        }
        else
            fillPatch (main, kind, -1, dataDest, dataOffset);

#if MACHINE_SP16
        // Prepare strike-only values while the patch is idle. The note
        // still checks its own values for locks at the strike frame.
        if (kind == fmTone && main.v[engineOf (fmTone)] != drums::v1)
        {
            const float harm = std::fabs (main.v[4]) * (float) (fm::waveCount - 1);
            const bool wave = harm != 0.0f && fmWave.at != harm && dataDest != 4;
            const bool drop = v[fmDrop] > 0.0f && dropTime.knob != v[fmDropTime];
            const bool sweep = v[fmMixSweep] != 0.0f && sweepTime.knob != v[fmSweepTime];
            if ((wave || drop || sweep) && std::none_of (std::begin (voices), std::end (voices), [] (const Voice& x) { return x.on; }))
            {
                if (wave) fmWave.get (harm);
                if (drop) dropTime.get (v[fmDropTime]);
                if (sweep) sweepTime.get (v[fmSweepTime]);
            }
        }
#endif
        // The shared section: its coefficients when its parameters moved, the LFO's part each sub-block.
#if MACHINE_SP16
        // The original full rebuild on a mix edit also picked up the host's
        // rounding mode. Only skip that work if it would still round identically.
        if (volumeDirty || cutoffDirty)
        {
            if (rounding != sharedRounding) sharedDirty = true;
            if (! sharedDirty)
            {
                if (cutoffDirty) cutoffBase = std::log2 (filterHz (v[filterFreq]));
                if (volumeDirty) volumeBase = volumeGain (v[volume]);
            }
            cutoffDirty = volumeDirty = false;
        }
#endif
        if (sharedDirty)
        {
            sharedDirty = false;
#if MACHINE_SP16
            sharedRounding = rounding;
#endif
            cutoffBase = std::log2 (filterHz (v[filterFreq]));
            reso = v[filterReso];
            envOct = v[filterEnv] * envelopeOctaves;
            filterKind = (uint8_t) v[filterType];
            const float fa = timeSeconds (v[filterAttack]);
            filterAttackStep = fa > 0.0f ? 1.0f / (fa * rate) : 1.0f;
            filterDecayCoef = dsp::decayCoef (std::max (0.001f, timeSeconds (v[filterDecay])), rate);
            const float aa = timeSeconds (v[ampAttack]);
            ampAttackStep = aa > 0.0f ? 1.0f / (aa * rate) : 1.0f;
            ampHoldFrames = (uint32_t) (timeSeconds (v[ampHold]) * rate);
            ampInf = v[ampDecay] >= infAbove;
            ampDecayCoef = dsp::decayCoef (std::max (0.001f, timeSeconds (v[ampDecay])), rate);
            ampReleaseCoef = dsp::decayCoef (std::max (0.001f, timeSeconds (v[ampRelease])), rate);
            const float drive = v[ampDrive];
            driving = drive > 0.0f;
            driveGain = 1.0f + 12.0f * drive * drive;
            driveMakeup = 1.0f / (1.0f + 1.5f * drive);
            volumeBase = volumeGain (v[volume]);
            for (uint32_t k = 0; k < 2; ++k)
            {
                const uint32_t base = k == 0 ? fmAAttack : fmBAttack;
                const float atk = timeSeconds (v[base]);
                fmAtk[k] = atk > 0.0f ? 1.0f / (atk * rate) : 1.0f;
                fmDec[k] = dsp::decayCoef (std::max (0.001f, timeSeconds (v[base + 1])), rate);
                fmEnd[k] = v[base + 2];
                fmLev[k] = v[base + 3] * v[base + 3] * fmIndexTurns;
            }
            fmLevels[0] = v[fmALevel];
            fm::levelsB (v[fmBLevel], fmLevels[1], fmLevels[2]);
        }
        cutoffOct = cutoffBase + (dest == 1 ? 4.0f * l : 0.0f);
        volumeNow = volumeBase * lfoAmp;
    }

#if defined(__ARM_NEON) && ! defined(__aarch64__)
    // Volume and cutoff latch at the next control tick. When a whole
    // tick is available, keep each voice's mono samples across the edits.
    // Sum and meter each fragment in order on the original event clock.
    void fmMix (Voice& voice, float* left, float* right, uint32_t n, bool subEnd)
    {
        float* audio = fmBuffer[&voice - voices];
        if (!fmRead)
        {
            alignas (16) float mono[sub], unused[sub] {};
            std::fill_n (audio, sub, 0.0f);
            renderFm2 (voice, main, mono, sub, true, 0);
            finishVoice (voice, main, mono, audio, unused, sub, true, true, 0, true);
        }
        float peak = 0.0f;
        for (uint32_t i = 0; i < n; ++i)
        {
            const float y = audio[fmRead + i];
            peak = std::max (peak, std::fabs (y));
            left[i] += y;
            right[i] += y;
        }
        settle (voice, peak, false, subEnd);
    }
#endif

    // --- A voice ----------------------------------------------------------------------------------------------
#if MACHINE_SP16 && defined(__ARM_NEON) && ! defined(__aarch64__)
    // Align the ARMv7 voice loop to reduce instruction cache conflicts.
    [[gnu::aligned(16)]]
#endif
    void renderVoice (Voice& voice, float* left, float* right, uint32_t n, bool boundary, bool subEnd, uint32_t at)
    {
        const Patch& patch = voice.owns ? voice.own : voice.slot >= 0 ? slots[voice.slot] : main;
        const bool slow = boundary || voice.fresh; // where the slower changes happen: the grid, or the voice's start
        float local[sub];
        float* buf = local;
        bool machineDone = false;
        const bool second = voice.engine != drums::v1, fm2 = second && voice.kind == fmTone; // (its DRIVE is in its sound already)
        if (patch.kind != voice.kind) // its sound is another machine's now (never expected): silent, and gone
        {
            if (subEnd) voice.on = false;
            return;
        }
        if (slow && voice.glideHz > 0.0f) // a slide on its way to its pitch, settled exactly at the end of it
        {
            voice.noteHz += (voice.glideHz - voice.noteHz) * slideCoef;
            if (std::fabs (voice.glideHz - voice.noteHz) <= voice.glideHz * 1e-4f) voice.noteHz = voice.glideHz, voice.glideHz = 0.0f;
        }
        if (fm2)
        {
            if (fmSpan) buf = fmBuffer[&voice - voices] + fmRead;
            if (! fmRead) renderFm2 (voice, patch, buf, fmSpan ? fmSpan : n, slow, at);
        }
        else if (second) machineDone = voice.kind <= efm ? renderDrum (voice, patch, buf, n) : renderTone (voice, patch, buf, n);
        else switch (voice.kind)
        {
            case fmTone: renderFm (voice, patch, buf, n, slow); break;
            case bd: machineDone = renderBd (voice, patch, buf, n); break;
            case sd: machineDone = renderSd (voice, patch, buf, n); break;
            case cp: machineDone = renderCp (voice, patch, buf, n); break;
            case hh: machineDone = renderHh (voice, patch, buf, n); break;
            case cycb: machineDone = renderCyCb (voice, patch, buf, n); break;
            case efm: machineDone = renderEfm (voice, patch, buf, n); break;
            case gnd: machineDone = renderGnd (voice, patch, buf, n); break;
            case terrain: renderTerrain (voice, patch, buf, n, slow); break;
            case phase: renderPhase (voice, patch, buf, n); break;
            case vox: machineDone = renderVox (voice, patch, buf, n); break;
            case modal: machineDone = renderModal (voice, patch, buf, n, slow); break;
            case pluck: machineDone = renderPluck (voice, patch, buf, n, slow); break;
            case gendy: renderGendy (voice, patch, buf, n); break;
            case pulsar: machineDone = renderPulsar (voice, patch, buf, n); break;
            case kick: machineDone = renderKick (voice, patch, buf, n); break;
            default: renderOrgan (voice, patch, buf, n); break;
        }
        for (uint32_t i = 0; i < n && voice.fadeIn > 0; ++i, --voice.fadeIn)
            buf[i] *= (float) (voice.fadeInLen - voice.fadeIn + 1) / (float) voice.fadeInLen;

        if (second)
        {
            settle (voice, finishVoice (voice, patch, buf, left, right, n, boundary, subEnd, at, fm2), machineDone, subEnd);
            return;
        }

        // The filter, its cutoff set from the envelope where this sub-block starts (or where the voice did).
        if (boundary || voice.fresh)
        {
            // A voice's first sub-block takes the envelope where its first sample does (ATTACK 0: open at once), so a
            // hit sounds the same wherever it lands on the grid.
            const float env = voice.fresh ? std::min (1.0f, voice.filterEnv + filterAttackStep) : voice.filterEnv;
#if MACHINE_SP16
            const float octaves = cutoffOct + envOct * env;
            auto& cached = filterTuning;
            if (cached.octaves != octaves || cached.resonance != reso || cached.rate != rate)
            {
                cached.octaves = octaves;
                cached.resonance = reso;
                cached.rate = rate;
                cached.hz = std::exp2 (octaves);
                cached.ready = false;
            }
            const float cutoff = cached.hz;
#else
            const float cutoff = std::exp2 (cutoffOct + envOct * env);
#endif
            const bool wasBypassed = voice.filterBypass && ! voice.fresh, wasFiltered = ! voice.filterBypass && ! voice.fresh;
            // Fully open (at the top of hearing, whatever the rate) and flat: no filter at all.
            voice.filterBypass = filterKind == 0 && cutoff >= std::min (0.42f * rate, 19500.0f) && reso < 0.01f;
#if MACHINE_SP16
            if (! voice.filterBypass)
            {
                if (! cached.ready)
                {
                    cached.coefficients.set (cutoff, reso, rate);
                    cached.ready = true;
                }
                voice.filter.k = cached.coefficients.k;
                voice.filter.a1 = cached.coefficients.a1;
                voice.filter.a2 = cached.coefficients.a2;
                voice.filter.a3 = cached.coefficients.a3;
            }
#else
            if (! voice.filterBypass) voice.filter.set (cutoff, reso, rate);
#endif
            if (wasBypassed && ! voice.filterBypass) voice.prime = true;
            voice.bypassFade = (wasFiltered && voice.filterBypass) || (wasBypassed && ! voice.filterBypass);
            voice.tail = 0.0f;
            // The gain and pan this sub-block ends on, ramped to from where the last one ended (a voice starting
            // mid-sub-block starts on them).
            const float gain = voice.velocity * volumeNow * (voice.slot >= 0 ? patch.level : 1.0f);
            const float panL = voice.slot >= 0 ? patch.panL : 1.0f, panR = voice.slot >= 0 ? patch.panR : 1.0f;
            if (voice.fresh) voice.gainFrom = gain, voice.panLFrom = panL, voice.panRFrom = panR;
            else voice.gainFrom = voice.gainTo, voice.panLFrom = voice.panLTo, voice.panRFrom = voice.panRTo;
            voice.gainTo = gain, voice.panLTo = panL, voice.panRTo = panR;
            voice.fresh = false;
        }
        const bool bypass = voice.filterBypass, fading = voice.bypassFade, driving = this->driving;
        const bool ramping = voice.gainFrom != voice.gainTo || voice.panLFrom != voice.panLTo || voice.panRFrom != voice.panRTo;
        // Process the filter and drive in place. Only a transition out of
        // bypass primes the integrators from the first input sample.
        if (!bypass || fading)
        {
            dsp::Svf filter = voice.filter;
            float tail = voice.tail;
            if (voice.prime)
            {
                filter.ic1 = 0.0f;
                filter.ic2 = buf[0];
                voice.prime = false;
            }
            for (uint32_t i = 0; i < n; ++i)
            {
                float x = buf[i], lo, bp, hi;
                filter.run (x, lo, bp, hi);
                const float filtered = filterKind == 0 ? lo : filterKind == 1 ? hi : bp;
                if (fading)
                {
                    const float t = (float) (at + i + 1) * (1.0f / (float) sub);
                    x = bypass ? filtered + (x - filtered) * t : x + (filtered - x) * t;
                }
                else x = filtered;
                if (!bypass) tail = std::max (tail, std::fabs (x));
                buf[i] = driving ? dsp::softClip (x * driveGain) * driveMakeup : x;
            }
            voice.filter = filter;
            voice.tail = tail;
        }
        else if (driving)
            for (uint32_t i = 0; i < n; ++i)
                buf[i] = dsp::softClip (buf[i] * driveGain) * driveMakeup;

        float peak = 0.0f;
        // A held amp needs no per-sample stage changes. Keep decaying the
        // filter envelope in the same order, including during bypass.
        if (!ramping && !voice.choking && voice.filterStage == Voice::decay && voice.ampStage == Voice::sustain && ampInf)
        {
            const float gain = voice.amp * voice.gainTo, decay = filterDecayCoef;
            const float panL = voice.panLTo, panR = voice.panRTo;
            float env = voice.filterEnv;
            for (uint32_t i = 0; i < n; ++i)
            {
                env *= decay;
                const float y = buf[i] * gain;
                peak = std::max (peak, std::fabs (y));
                left[i] += y * panL;
                right[i] += y * panR;
            }
            voice.filterEnv = env;
        }
        else
        {
            const float gainStep = (voice.gainTo - voice.gainFrom) * (1.0f / (float) sub);
            const float panLStep = (voice.panLTo - voice.panLFrom) * (1.0f / (float) sub), panRStep = (voice.panRTo - voice.panRFrom) * (1.0f / (float) sub);
            float gain = voice.gainTo, panL = voice.panLTo, panR = voice.panRTo;
            // The loop's state and coefficients in locals: the stores to left/right could otherwise alias them, and
            // every one would be loaded and stored again each sample.
            float filterEnvL = voice.filterEnv, ampL = voice.amp, chokeL = voice.choke;
            uint8_t filterStageL = voice.filterStage, ampStageL = voice.ampStage;
            uint32_t holdLeftL = voice.holdLeft;
            const bool choking = voice.choking;
            const float chokeStep = voice.chokeStep, gainFrom = voice.gainFrom, panLFrom = voice.panLFrom, panRFrom = voice.panRFrom;
            const float fAtk = filterAttackStep, fDec = filterDecayCoef, aAtk = ampAttackStep, aDec = ampDecayCoef, aRel = ampReleaseCoef;
            const uint32_t holdFrames = ampHoldFrames;
            const bool inf = ampInf;
            for (uint32_t i = 0; i < n; ++i)
            {
                // The filter envelope: attack, then decay.
                if (filterStageL == Voice::attack)
                {
                    filterEnvL += fAtk;
                    if (filterEnvL >= 1.0f) filterEnvL = 1.0f, filterStageL = Voice::decay;
                }
                else
                    filterEnvL *= fDec;

                float x = buf[i];
                if (ramping)
                {
                    const float t = (float) (at + i + 1);
                    gain = gainFrom + gainStep * t;
                    panL = panLFrom + panLStep * t;
                    panR = panRFrom + panRStep * t;
                }
                // The amp envelope.
                switch (ampStageL)
                {
                    case Voice::attack:
                        ampL += aAtk;
                        if (ampL >= 1.0f)
                        {
                            ampL = 1.0f;
                            ampStageL = Voice::hold;
                            holdLeftL = holdFrames;
                        }
                        break;
                    case Voice::hold:
                        if (holdLeftL > 0) --holdLeftL;
                        else ampStageL = inf ? Voice::sustain : Voice::decay;
                        break;
                    case Voice::decay:
                        if (inf) { ampStageL = Voice::sustain; break; }
                        ampL *= aDec;
                        if (ampL < silent) ampStageL = Voice::ended;
                        break;
                    case Voice::sustain:
                        if (! inf) ampStageL = Voice::decay;
                        break;
                    case Voice::release:
                        ampL *= aRel;
                        if (ampL < silent) ampStageL = Voice::ended;
                        break;
                    default: ampL = 0.0f; break;
                }
                float g = ampL * gain;
                if (choking)
                {
                    chokeL -= chokeStep;
                    if (chokeL <= 0.0f) chokeL = 0.0f;
                    g *= chokeL;
                }
                const float y = x * g;
                peak = std::max (peak, std::fabs (y));
                left[i] += y * panL;
                right[i] += y * panR;
            }
            voice.filterEnv = filterEnvL, voice.amp = ampL, voice.choke = chokeL;
            voice.filterStage = filterStageL, voice.ampStage = ampStageL, voice.holdLeft = holdLeftL;
        }
        settle (voice, peak, machineDone, subEnd);
    }
    // A voice of a second engine, after its machine (finish.h).
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    [[gnu::aligned(16)]]
#endif
    [[gnu::hot, gnu::noinline]] float finishVoice (Voice& voice, const Patch& patch, float* x, float* left, float* right, uint32_t n, bool boundary,
                                         bool subEnd, uint32_t at, bool fm2)
    {
        const bool slot = voice.slot >= 0;
        float release = ampReleaseCoef;
        if (fm2)
        {
            const float tail = fmStates[&voice - voices].airTail;
            if (tail > 0.0f)
            {
                // Interpolate toward six times the release rate, with
                // the same single multiplication per envelope sample.
                const float square = release * release;
                release += tail * (square * square * square - release);
            }
        }
        auto settings = [&] () {
            return finish::Section { cutoffOct, envOct, reso, openOct, rate, filterAttackStep, filterDecayCoef, ampAttackStep, ampDecayCoef,
                                        release, driveGain, driveMakeup, voice.velocity * volumeNow * (slot ? patch.level : 1.0f),
                                        slot ? patch.panL : 1.0f, slot ? patch.panR : 1.0f, ampHoldFrames, filterKind, ampInf, driving && ! fm2 };
        };
#if defined(__ARM_NEON) && ! defined(__aarch64__)
        finish::Section other;
        if (fm2 && !slot && !voice.apart)
        {
            if (fmVelocity != voice.velocity || release != fmSection.ampReleases)
            {
                // Voices using this section share the end gain and release.
                // A new section always needs a new amp curve.
                fmVelocity = voice.velocity;
                fmSection = settings();
                fmStep.from = 255;
            }
        }
        else other = settings();
        const auto& section = fm2 && !slot && !voice.apart ? fmSection : other;
        const uint32_t bit = 1u << (&voice - voices);
        if (fmRead && (fmFiltered & bit))
        {
            if (&section != &fmSection)
            {
                fmStep.from = 255;
                fmVelocity = -1.f;
            }
            return fmStep.fragment (voice, section, x, left, right, n);
        }
        if (!rounding && fm2 && boundary && (n == sub || fmSpan == sub) && !voice.apart && !voice.owns && !slot && !voice.choking &&
            (voice.fresh || n == sub || (!voice.filterBypass && voice.gainTo == section.gain)))
        {
            const float octaves = cutoffOct + envOct * (voice.fresh ? std::min (1.0f, voice.filterEnv + filterAttackStep) : voice.filterEnv);
            const bool open = filterKind == 0 && octaves >= openOct && reso < 0.01f;
            // A fully open filter has no history to update. Transitions in
            // either direction still use the normal bypass crossfade.
            if (open && voice.filterBypass && !voice.fresh && n == sub)
            {
                voice.bypassFade = false;
                voice.tail = 0.0f;
                finish::envelope (voice, section, sub);
                return fmStep.fragment (voice, section, x, left, right, sub);
            }
            if (!open && (voice.fresh || !voice.filterBypass))
            {
                auto& own = finishStates[&voice - voices];
                auto& shared = fmFilters[fmWrite];
                if (!fmAssigned)
                {
                    if (!shared.is (octaves, reso, rate, filterKind)) shared.set (octaves, reso, rate, filterKind);
                    fmAssigned = true;
                    voice.fmSharedFilter = true;
                }
                else voice.fmSharedFilter = shared.is (octaves, reso, rate, filterKind);
                auto& filter = voice.fmSharedFilter ? shared : own.filter;
                if (!voice.fmSharedFilter && !filter.is (octaves, reso, rate, filterKind)) filter.set (octaves, reso, rate, filterKind);
                if (voice.fresh)
                {
                    voice.filterBypass = false;
                    voice.gainFrom = voice.gainTo = section.gain;
                    own.drove = false;
                    voice.fresh = false;
                }
                voice.bypassFade = false;
                if (n == sub) return fmStep.mix<false> (voice, section, filter, x, left, right);
                // Key-up cuts the amp envelope, but not the filter or a
                // trigger-mode oscillator. Keep their output for the suffix.
                fmStep.mix<true> (voice, section, filter, x, left, right);
                fmFiltered |= bit;
                return fmStep.fragment (voice, section, x, left, right, n);
            }
        }
        if (voice.fmSharedFilter)
        {
            finishStates[&voice - voices].filter = fmFilters[fmWrite ^ 1];
            voice.fmSharedFilter = false;
        }
#else
        const auto section = settings();
#endif
        return finish::voice (voice, finishStates[&voice - voices], lastFilter, section, x, left, right, n, boundary, subEnd, at);
    }
    void settle (Voice& voice, float peak, bool machineDone, bool subEnd)
    {
        voice.meter = std::max (peak, voice.meter * 0.85f);
        // Let go before it had played a sample: it has played its first step now, and releases from where it got.
        if (subEnd && releaseDue[&voice - voices])
        {
            releaseDue[&voice - voices] = false;
            if (voice.ampStage != Voice::ended) voice.ampStage = Voice::release;
        }
        // Ended (its machine quiet, its amp closed, or choked away): it stops where the sub-block does, whatever the
        // host's blocks, so the last samples are the same however they are cut.
        // A machine that is done still waits for a resonant filter's ringing to die away.
        const bool quiet = machineDone && (voice.filterBypass || voice.tail < silent);
        if (subEnd && (quiet || voice.ampStage == Voice::ended || (voice.choking && voice.choke <= 0.0f))) voice.on = false;
        if (! std::isfinite (voice.filter.ic1) || ! std::isfinite (voice.filter.ic2)) voice.filter.reset(); // never stuck on NaN
    }

#if defined(__ARM_NEON) && ! defined(__aarch64__)
    // Keep just one copy for regular blocks and sparse cached slices.
    [[gnu::noinline]]
#endif
    void publishMeters()
    {
        const uint8_t kind = machineKind();
#if defined(__ARM_NEON) && ! defined(__aarch64__)
        if (kind == fmTone)
        {
            constexpr uint32_t count = sizeof (meters) / sizeof (meters[0]);
            // Publish the occupied prefix directly. The first gap is silent,
            // so resume one slot past it and pack any remaining live voices.
            static_assert (count <= voiceCount);
            uint32_t i = 0;
            for (; i < count && voices[i].on; ++i)
                meters[i].store (std::min (1.0f, voices[i].meter), std::memory_order_relaxed);
            for (uint32_t j = i + 1; j < voiceCount && i < count; ++j)
                if (voices[j].on) meters[i++].store (std::min (1.0f, voices[j].meter), std::memory_order_relaxed);
            for (; i < count; ++i) meters[i].store (0.0f, std::memory_order_relaxed);
            return;
        }
#endif
        float m[8] {};
        uint32_t fmIndex = 0;
        for (const auto& voice : voices)
        {
            if (! voice.on) continue;
            const float level = std::min (1.0f, voice.meter);
            if (kind == kit && voice.slot >= 0) m[voice.slot] = std::max (m[voice.slot], level);
            else if (! drum (kind))
            {
                if (fmIndex < 8) m[fmIndex++] = level;
                if (fmIndex == 8 && kind != kit) break;
            }
            else m[0] = std::max (m[0], level);
        }
        for (uint32_t i = 0; i < 8; ++i) meters[i].store (m[i], std::memory_order_relaxed);
    }

    float op (uint32_t phase, float shape) const
    {
        const float s = dsp::sine (phase);
        return shape > 0.0f ? dsp::sine (phase + dsp::smallTurns (shape * 0.2f * s)) : s;
    }

    // FM TONE (fm.h).
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    [[gnu::hot]]
#endif
    void renderFm2 (Voice& voice, const Patch& p, float* out, uint32_t n, bool slow, uint32_t at)
    {
        fm::State& state = fmStates[&voice - voices];
        const int algorithm = std::min (7, std::max (0, (int) p.v[0] - 1));
        // Use the actual amp release, including any deferred note-off.
        if (state.gates && voice.ampStage == Voice::release)
            fm::release (state, voice.e, voice.fmStage, slow ? 0 : at);
        const fm::Envelopes shape { fmAtk, fmDec, fmEnd, algorithm == 6 };
        const float index = fm::indexTurns * (0.6f + 0.4f * voice.velocity);
        if (feedFor != p.knob[6]) feedFor = p.knob[6], feedTurns = fm::feedbackTurns (feedFor);
        if (slow)
        {
            // Move the center of the sweep. A sweep pinned to an endpoint
            // can leave the silent path asleep until it actually crosses back.
            float base = p.knob[7];
            if (voice.ampStage == Voice::release && (state.releaseMix != 0.0f || state.air > 0.0f))
                base = state.released (base, voice.amp);
            const float mix = state.mixAt (base, sub - at);
            if (mixFor != mix)
            {
                mixFor = mix;
                mixX = mixFor < 1.0f ? std::cos (mixFor * 0.5f * dsp::pi) * fm::outLevel : 0.0f; // none at the end, not nearly
                mixY = std::sin (mixFor * 0.5f * dsp::pi) * fm::outLevel;
            }
            float hz = voice.noteHz * pitchRatio;
            if (state.drop > 0.0f) hz = state.fallingPitch (hz, sub - at);
            const float ratioA = std::max (0.25f, p.v[2] + v[ParamId::fmAOffset]);
            float key[] { hz, p.v[1], ratioA, p.v[3], p.v[8], p.knob[5], p.v[4], feedTurns, p.v[0],
                                fmLevels[0], fmLevels[1], fmLevels[2] };
            const float a = voice.fmStage[0] == 0 ? 1.0f : voice.e[0], b = voice.fmStage[1] == 0 ? 1.0f : voice.e[1];
            const bool retune = ! fm::tuned (state, key, a, b);
            if (! voice.fresh && (retune || state.changed))
                for (int k = 0; k < 3; ++k) state.previous[k] = state.level[k];
            state.changed = retune && ! voice.fresh;
            if (retune)
            {
                std::memcpy (state.tuning, key, sizeof (key));
                state.bound[0] = a, state.bound[1] = b;
                const float detune = fm::detuneRatio (p.knob[5]);
                const float hzs[] { hz * p.v[1], hz * (ratioA + detune), hz * p.v[3], hz * (p.v[8] + fm::detuneB2 (p.knob[5])) };
                for (int k = 0; k < 4; ++k) voice.fmInc[k] = dsp::step (hzs[k], 0.5f * invRate);
                for (int k = 0; k < 3; ++k) state.level[k] = fm::response (fmLevels[k]);
                auto check = [&] (const float* freq, float x, float y, float* keep) {
                    const float harm = std::fabs (p.v[4]) * (float) (fm::waveCount - 1);
                    if (harmFor != harm) harmFor = harm, harmBusy = fm::busyness (harm);
                    const float busyC = p.v[4] < 0.0f ? harmBusy : 1.0f, busyA = p.v[4] > 0.0f ? harmBusy : 1.0f;
                    const float busy[] { busyC, busyA, busyA, 1.0f };
                    float depth[3];
                    for (int k = 0; k < 3; ++k)
                        depth[k] = state.level[k].at (k ? y : x) * index * 2.0f * dsp::pi;
                    return fm::contain (fm::algorithms[algorithm], freq, busy, feedTurns * 2.0f * dsp::pi,
                                        depth, fm::fastest * rate, keep);
                };
                // If a full envelope fits at the top of the low register,
                // the same tuning fits at every lower pitch of a chord or drop.
                const float top = rate * (1.0f / 96.0f);
                const bool low = hz <= top && a <= 1.0f && b <= 1.0f;
                float keep[3];
                key[0] = index;
                if (low && ! fm::sameTuning (fmRange, key))
                {
                    std::memcpy (fmRange, key, sizeof (key));
                    const float upper[] { top * p.v[1], top * (ratioA + detune), top * p.v[3], top * (p.v[8] + fm::detuneB2 (p.knob[5])) };
                    fmClear = check (upper, 1.0f, 1.0f, keep);
                }
                if (low && fmClear)
                {
                    state.unrestricted = true;
                    for (auto& level : state.level) level.scale (index * fm::phaseUnit);
                }
                else
                {
                    state.unrestricted = check (hzs, a, b, keep);
                    for (int k = 0; k < 3; ++k) state.level[k].scale (index * fm::phaseUnit * keep[k]);
                }
            }
            fm::drive (state, driving, driveGain, driveMakeup, voice.fresh);
            fm::begin (state, shape, mixX, mixY, voice.e, voice.fmStage, voice.fresh);
        }
        fm::Settings set { algorithm, { voice.fmInc[0], voice.fmInc[1], voice.fmInc[2], voice.fmInc[3] },
                           nullptr, 1.0f, nullptr, feedTurns, index };
        const float harm = p.v[4];
        if (harm != 0.0f) (harm < 0.0f ? set.carrier : set.modulator) = fmWave.get (std::fabs (harm) * (float) (fm::waveCount - 1));
        if (harm < 0.0f) set.partials = fm::partialsLeft ((float) set.inc[0] * (2.0f / 4294967296.0f));
        const float offset = dcCoef - state.airCut * (2.0f * dsp::pi * 140.0f * invRate);
#if defined(__ARM_NEON) && ! defined(__aarch64__)
        if (!rounding && n == sub && !voice.apart && !voice.owns && fmPair.render (state, set, shape, voice.ph, voice.e, voice.fmStage,
                                                                  out, offset, voice.fresh)) return;
#endif
        fm::render (state, set, shape, voice.ph, voice.e, voice.fmStage, out, n, at, offset);
    }

    // FM TONE's first engine: four sine operators in the algorithm ALGO, the modulators' levels from FM ENV A and B.
    void renderFm (Voice& voice, const Patch& p, float* __restrict out, uint32_t n, bool slow)
    {
        const Algorithm& alg = algorithms[std::min (7, std::max (0, (int) p.v[0] - 1))];
        if (slow) // the operators' steps and MIX's gains: they change with the sub-block, not the sample
        {
#if MACHINE_SP16
            if (tuning.detune != p.v[5])
            {
                tuning.detune = p.v[5];
                const float detune = p.v[5] * 25.0f / 1200.0f;
                tuning.a = std::exp2 (detune);
                tuning.b1 = std::exp2 (-detune);
                tuning.b2 = std::exp2 (-0.5f * detune);
            }
            if (std::memcmp (&tuning.mix, &p.knob[7], sizeof (float)) != 0)
            {
                tuning.mix = p.knob[7];
                const float mixAngle = p.knob[7] * 0.5f * dsp::pi;
                tuning.gx = std::cos (mixAngle);
                tuning.gy = std::sin (mixAngle);
            }
            const float hz = voice.noteHz * pitchRatio;
            voice.fmInc[0] = dsp::step (hz * p.v[1], invRate);
            voice.fmInc[1] = dsp::step (hz * p.v[2] * tuning.a, invRate);
            voice.fmInc[2] = dsp::step (hz * p.v[3] * tuning.b1, invRate);
            voice.fmInc[3] = dsp::step (hz * p.v[3] * tuning.b2, invRate);
            voice.fmGx = tuning.gx;
            voice.fmGy = tuning.gy;
#else
            const float detune = p.v[5] * 25.0f / 1200.0f; // DETUNE: up to 25 cents, A up and B down
            const float hz = voice.noteHz * pitchRatio;
            voice.fmInc[0] = dsp::step (hz * p.v[1], invRate);
            voice.fmInc[1] = dsp::step (hz * p.v[2] * std::exp2 (detune), invRate);
            voice.fmInc[2] = dsp::step (hz * p.v[3] * std::exp2 (-detune), invRate);
            voice.fmInc[3] = dsp::step (hz * p.v[3] * std::exp2 (-0.5f * detune), invRate);
            const float mixAngle = p.knob[7] * 0.5f * dsp::pi;
            voice.fmGx = std::cos (mixAngle);
            voice.fmGy = std::sin (mixAngle);
#endif
        }
        const uint32_t* inc = voice.fmInc;
        const float harm = p.v[4];
        const float carrierShape = harm > 0.0f ? harm : 0.0f, modShape = harm < 0.0f ? -harm : 0.0f;
        const float feedback = p.knob[6] * p.knob[6] * 0.25f;
        const float gx = voice.fmGx, gy = voice.fmGy;
        const float velIndex = 0.6f + 0.4f * voice.velocity;
        // Bits as factors: which modulators reach each operator, and which are heard.
        auto bit = [] (uint8_t mask, int b) { return (mask >> b) & 1 ? 1.0f : 0.0f; };
        const float m2b2 = bit (alg.mods[2], 3);
        const float m1b1 = bit (alg.mods[1], 2), m1b2 = bit (alg.mods[1], 3);
        const float m0a = bit (alg.mods[0], 1), m0b1 = bit (alg.mods[0], 2), m0b2 = bit (alg.mods[0], 3);
        const float hA = bit (alg.heard, 1), hB1 = bit (alg.heard, 2), hB2 = bit (alg.heard, 3);
        const bool onlyC = (alg.heard & 0x0e) == 0;
        const float heardScale = 1.0f / std::max (1.0f, hA + hB1 + hB2);
        // State and coefficients in locals (the stores to out[] could otherwise alias them).
        float env[2] = { voice.e[0], voice.e[1] };
        uint8_t stage[2] = { voice.fmStage[0], voice.fmStage[1] };
        float y1 = voice.y1, y2 = voice.y2;
        uint32_t ph[4] = { voice.ph[0], voice.ph[1], voice.ph[2], voice.ph[3] };
        const uint32_t incL[4] = { inc[0], inc[1], inc[2], inc[3] };
        const float atk[2] = { fmAtk[0], fmAtk[1] }, end[2] = { fmEnd[0], fmEnd[1] }, dec[2] = { fmDec[0], fmDec[1] }, lev[2] = { fmLev[0], fmLev[1] };
        for (uint32_t i = 0; i < n; ++i)
        {
            for (int k = 0; k < 2; ++k) // FM ENV A and B: rise, then fall to END and stay
            {
                if (stage[k] == 0)
                {
                    env[k] += atk[k];
                    if (env[k] >= 1.0f) env[k] = 1.0f, stage[k] = 1;
                }
                else
                    env[k] = end[k] + (env[k] - end[k]) * dec[k];
            }
            const float iA = env[0] * lev[0] * velIndex, iB = env[1] * lev[1] * velIndex;
            const float o3 = op (ph[3] + dsp::smallTurns (feedback * 0.5f * (y1 + y2)), modShape);
            const float o2 = op (ph[2] + dsp::turns (m2b2 * o3 * iB), modShape);
            const float o1 = op (ph[1] + dsp::turns ((m1b1 * o2 + m1b2 * o3) * iB), modShape);
            const float o0 = op (ph[0] + dsp::turns (m0a * o1 * iA + (m0b1 * o2 + m0b2 * o3) * iB), carrierShape);
            y2 = y1;
            y1 = o3;
            const float x = o0;
            const float y = onlyC ? o1 * env[0] : (hA * o1 * env[0] * lev[0] + (hB1 * o2 + hB2 * o3) * env[1] * lev[1]) * heardScale
                                                       * (1.0f / fmIndexTurns);
            out[i] = 0.45f * (x * gx + y * gy); // a voice at about -7 dB: a three-note chord peaks near +2.5 dBFS
            for (int k = 0; k < 4; ++k) ph[k] += incL[k];
        }
        voice.e[0] = env[0], voice.e[1] = env[1], voice.fmStage[0] = stage[0], voice.fmStage[1] = stage[1];
        voice.y1 = y1, voice.y2 = y2;
        for (int k = 0; k < 4; ++k) voice.ph[k] = ph[k];
    }

    float driveOf (float x, float drive) const { return drive > 0.0f ? dsp::softClip (x * (1.0f + 8.0f * drive)) / (1.0f + 1.5f * drive) : x; }

    // The drums on MD and AR (drums.h).
    bool renderDrum (Voice& voice, const Patch& p, float* out, uint32_t n)
    {
        return drums::render (drumStates[&voice - voices], tunings[voice.slot >= 0 ? voice.slot : (int) kitSlots], voice.engine, voice.kind,
                              { p.v, p.knob, pitchRatio }, rate, out, n);
    }

    // TERRAIN to ORGAN and RAW TONE on V2 (tones.h).
    bool renderTone (Voice& voice, const Patch& p, float* out, uint32_t n)
    {
        const auto at = &voice - voices;
        const float hz = voice.kind == gnd ? p.v[1] : voice.kind == kick ? p.v[0] * voice.st[7] : voice.noteHz;
        return tones::render (toneStates[at], toneExtras[at], voice.kind, { p.v, p.knob, hz * pitchRatio, rate },
                              &lineStore[(size_t) at * lineStride ()], lineLength, shaft, out, n);
    }
    // Whether no other key is down as this one goes down (keys that go down with it do not count).
    bool firstKey (const Voice& voice) const
    {
        for (const auto& other : voices)
            if (&other != &voice && other.on && other.kind == voice.kind && ! other.fresh && ! other.released && ! other.sustained && ! other.choking) return false;
        return true;
    }

    // And on V1.
    // BD: a sine swept down from SWEEP octaves above TUNE, a click, FM (the sine bending itself), noise, drive.
    bool renderBd (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const float f0 = p.v[0] * pitchRatio, sweep = p.v[2];
        if (coefStale (voice, p))
        {
            voice.cacheF[0] = std::exp (-1.0f / (std::max (0.0005f, p.v[3]) * rate));
            voice.cacheF[1] = dsp::decayCoef (std::max (0.005f, p.v[1]), rate);
            voice.cacheF[2] = std::exp (-1.0f / (0.0012f * rate));
            voice.cacheF[3] = dsp::onePole (std::min (8000.0f, f0 * 8.0f), rate);
        }
        const float pc = voice.cacheF[0], ac = voice.cacheF[1], cc = voice.cacheF[2], nlp = voice.cacheF[3];
        const float click = p.v[4], fm = p.v[6] * 0.35f, noise = p.v[7], drive = p.v[5];
        float& pe = voice.e[0];
        float& ae = voice.e[1];
        float& ce = voice.e[2];
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint32_t inc = dsp::step (f0 * dsp::exp2Fast (sweep * pe), invRate);
            const float body = dsp::sine (voice.ph[0] + dsp::turns (fm * ae * dsp::sine (voice.ph[0])));
            const float nz = voice.noise.next();
            voice.lp += nlp * (nz - voice.lp);
            const float y = body * ae + ce * click * nz + voice.lp * noise * 2.0f * ae;
            out[i] = driveOf (y, drive);
            voice.ph[0] += inc;
            pe *= pc;
            ae *= ac;
            ce *= cc;
        }
        return ae < silent && ce < silent;
    }

    // SD: two partials with a short pitch drop (BODY, over TONE DEC), and high-passed noise (SNAPPY, over NOIS DEC).
    bool renderSd (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const float f0 = p.v[0] * pitchRatio;
        if (coefStale (voice, p))
        {
            voice.cacheF[0] = dsp::decayCoef (std::max (0.005f, p.v[1]), rate);
            voice.cacheF[1] = dsp::decayCoef (std::max (0.005f, p.v[2]), rate);
            voice.cacheF[2] = std::exp (-1.0f / (0.008f * rate));
            voice.cacheF[3] = dsp::onePole (p.v[5], rate);
        }
        const float tc = voice.cacheF[0], nc = voice.cacheF[1], pc = voice.cacheF[2], hp = voice.cacheF[3];
        const float snappy = p.v[3], body = p.v[4], drive = p.v[6];
        float& te = voice.e[0];
        float& ne = voice.e[1];
        float& pe = voice.e[2];
        for (uint32_t i = 0; i < n; ++i)
        {
            const float hz = f0 * (1.0f + 0.6f * pe);
            const float b = (dsp::sine (voice.ph[0]) + 0.6f * dsp::sine (voice.ph[1])) * (1.0f / 1.6f);
            voice.ph[0] += dsp::step (hz, invRate);
            voice.ph[1] += dsp::step (hz * 1.47f, invRate);
            const float nz = voice.noise.next();
            voice.lp += hp * (nz - voice.lp);
            const float y = b * body * te + (nz - voice.lp) * snappy * ne;
            out[i] = driveOf (y, drive);
            te *= tc;
            ne *= nc;
            pe *= pc;
        }
        return te < silent && ne < silent;
    }

    // CP: BURSTS of band-passed noise SPREAD apart, the last decaying over DECAY, and ROOM's longer, darker tail.
    bool renderCp (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const int bursts = (int) p.v[0];
        const float tail = std::max (0.01f, p.v[2]);
        if (coefStale (voice, p))
        {
            voice.cacheI[0] = (uint32_t) std::max (1.0f, std::max (0.001f, p.v[1]) * rate);
            voice.cacheF[0] = std::exp (-1.0f / (std::max (0.0005f, 0.3f * p.v[1]) * rate));
            voice.cacheF[1] = dsp::decayCoef (tail, rate);
            voice.cacheF[2] = dsp::decayCoef (3.0f * tail + 0.2f, rate);
            voice.cacheF[3] = dsp::onePole (p.v[3] * 0.6f, rate);
            voice.aux.set (p.v[3], 0.3f + 0.65f * p.v[4], rate);
        }
        const uint32_t spread = voice.cacheI[0];
        const float burstCoef = voice.cacheF[0], lastCoef = voice.cacheF[1], roomCoef = voice.cacheF[2], roomLp = voice.cacheF[3];
        const float room = p.v[5] * 0.6f;
        float& env = voice.e[0];
        float& roomEnv = voice.e[1];
        for (uint32_t i = 0; i < n; ++i)
        {
            if (voice.t >= voice.nextBurst && voice.burst <= bursts)
            {
                env = 1.0f;
                if (voice.burst == bursts) roomEnv = 1.0f;
                ++voice.burst;
                voice.nextBurst += spread;
            }
            const bool last = voice.burst > bursts;
            const float nz = voice.noise.next();
            voice.lp += roomLp * (nz - voice.lp);
            out[i] = 1.8f * voice.aux.band (nz) * env + 1.4f * voice.lp * room * roomEnv;
            env *= last ? lastCoef : burstCoef;
            roomEnv *= roomCoef;
            ++voice.t;
        }
        return voice.burst > bursts && env < silent && roomEnv < silent;
    }

    // HH: six square waves between harmonic and metallic ratios (METAL), TONE up or down an octave, and noise, high
    // passed at FILTER; closed short, open long.
    bool renderHh (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        static constexpr float metal[6] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
        static constexpr float plain[6] = { 205.3f, 410.6f, 615.9f, 821.2f, 1026.5f, 1231.8f };
        const bool open = p.v[0] >= 0.5f;
        if (coefStale (voice, p))
        {
            const float scale = std::exp2 (p.v[1]) * pitchRatio;
            for (int k = 0; k < 6; ++k)
                voice.cacheI[k] = dsp::step (scale * plain[k] * std::pow (metal[k] / plain[k], p.v[4]), invRate);
            const float decay = open ? 0.08f * std::pow (40.0f, p.knob[2]) : 0.008f * std::pow (40.0f, p.knob[2]);
            voice.cacheF[0] = dsp::decayCoef (decay, rate);
            voice.aux.set (p.v[3], 0.2f, rate);
        }
        const uint32_t* inc = voice.cacheI;
        const float coef = voice.cacheF[0];
        const float noise = p.v[5];
        float& env = voice.e[0];
        for (uint32_t i = 0; i < n; ++i)
        {
            float sq = 0.0f;
            for (int k = 0; k < 6; ++k)
            {
                sq += (float) ((int32_t) (voice.ph[k] >> 31) * 2 - 1);
                voice.ph[k] += inc[k];
            }
            const float x = sq * (1.0f / 6.0f) * (1.0f - noise) + voice.noise.next() * noise;
            out[i] = 1.6f * voice.aux.high (x) * env;
            env *= coef;
        }
        return env < silent;
    }

    // CY/CB: a cymbal (six squares, RING their ring-modulated pairs, long, high passed) or a cowbell (two squares
    // through a band pass, RING its sharpness).
    bool renderCyCb (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const bool bell = p.v[0] >= 0.5f;
        const float ring = p.v[3];
        const bool stale = coefStale (voice, p);
        float& env = voice.e[0];
        float& ping = voice.e[1];
        if (bell)
        {
            if (stale)
            {
                const float scale = std::exp2 (p.v[1]) * pitchRatio;
                voice.cacheI[0] = dsp::step (540.0f * scale, invRate);
                voice.cacheI[1] = dsp::step (800.0f * scale, invRate);
                voice.cacheF[0] = dsp::decayCoef (0.02f * std::pow (50.0f, p.knob[2]), rate);
                voice.cacheF[1] = std::exp (-1.0f / (0.006f * rate));
                voice.aux.set (std::min (p.v[4] * 0.25f, 4000.0f) * scale, 0.5f + 0.45f * ring, rate);
            }
            const uint32_t i0 = voice.cacheI[0], i1 = voice.cacheI[1];
            const float coef = voice.cacheF[0], pc = voice.cacheF[1];
            for (uint32_t i = 0; i < n; ++i)
            {
                const float x = ((voice.ph[0] & 0x80000000u) ? 0.5f : -0.5f) + ((voice.ph[1] & 0x80000000u) ? 0.5f : -0.5f);
                voice.ph[0] += i0;
                voice.ph[1] += i1;
                out[i] = 0.9f * voice.aux.band (x) * env * (0.7f + 0.6f * ping);
                env *= coef;
                ping *= pc;
            }
            return env < silent;
        }
        static constexpr float ratios[6] = { 1.0f, 1.342f, 1.627f, 2.105f, 2.565f, 3.287f };
        if (stale)
        {
            const float scale = std::exp2 (p.v[1]) * pitchRatio;
            for (int k = 0; k < 6; ++k) voice.cacheI[k] = dsp::step (380.0f * ratios[k] * scale, invRate);
            voice.cacheF[0] = dsp::decayCoef (0.2f * std::pow (30.0f, p.knob[2]), rate);
            voice.aux.set (p.v[4], 0.15f, rate);
        }
        const uint32_t* inc = voice.cacheI;
        const float coef = voice.cacheF[0];
        for (uint32_t i = 0; i < n; ++i)
        {
            float s[6];
            for (int k = 0; k < 6; ++k)
            {
                s[k] = (float) ((int32_t) (voice.ph[k] >> 31) * 2 - 1);
                voice.ph[k] += inc[k];
            }
            const float sum = (s[0] + s[1] + s[2] + s[3] + s[4] + s[5]) * (1.0f / 6.0f);
            const float rm = (s[0] * s[1] + s[2] * s[3] + s[4] * s[5]) * (1.0f / 3.0f);
            const float x = sum * (1.0f - ring) + rm * ring + 0.1f * voice.noise.next();
            out[i] = 1.4f * voice.aux.high (x) * env;
            env *= coef;
        }
        return env < silent;
    }

    // EFM DRUM: a carrier at PITCH (swept down by SWEEP over P DECAY) modulated by an operator at RATIO, its INDEX
    // falling over I DECAY, the level over A DECAY; NOISE on top.
    bool renderEfm (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const float f0 = p.v[0] * pitchRatio, ratio = p.v[1], index = p.knob[2] * p.knob[2] * fmIndexTurns, sweep = p.v[6];
        if (coefStale (voice, p))
        {
            voice.cacheF[0] = std::exp (-1.0f / (std::max (0.0005f, p.v[3]) * rate));
            voice.cacheF[1] = dsp::decayCoef (std::max (0.002f, p.v[4]), rate);
            voice.cacheF[2] = dsp::decayCoef (std::max (0.005f, p.v[5]), rate);
        }
        const float pc = voice.cacheF[0], ic = voice.cacheF[1], ac = voice.cacheF[2];
        const float noise = p.v[7];
        float& pe = voice.e[0];
        float& ie = voice.e[1];
        float& ae = voice.e[2];
        for (uint32_t i = 0; i < n; ++i)
        {
            const float hz = f0 * dsp::exp2Fast (sweep * pe);
            const float m = dsp::sine (voice.ph[1]) * index * ie;
            out[i] = (dsp::sine (voice.ph[0] + dsp::turns (m)) + noise * voice.noise.next()) * ae;
            voice.ph[0] += dsp::step (hz, invRate);
            voice.ph[1] += dsp::step (hz * ratio, invRate);
            pe *= pc;
            ie *= ic;
            ae *= ac;
        }
        return ae < silent;
    }

    // --- The second barrage -------------------------------------------------------------------------------------
    // A DC blocker (about 10 Hz), for the machines whose waves sit off the middle.
    float dcBlock (Voice& voice, float x) const
    {
        const float y = x - voice.dcX + dcCoef * voice.dcY;
        voice.dcX = x;
        voice.dcY = y;
        return y;
    }
    static float wave (float t) { return dsp::sine (dsp::turns (t)); } // sin (2 pi t)
    // MODAL: a mode's share of the strike, from where it is struck (a node gives nothing) and BRIGHT's tilt.
    static float modalStrike (int i, float pos, float tilt) { return std::fabs (wave (0.5f * (float) (i + 1) * pos)) * std::pow ((float) (i + 1), tilt); }
    static constexpr uint32_t quarter = 0x40000000u;

    // TERRAIN's surfaces: heights over the plane, -1..1, WARP (k) packing their hills closer.
    static float surfaceAt (int surface, float x, float y, float k)
    {
        switch (surface)
        {
            case 0: return wave (k * std::sqrt (x * x + y * y));                // RIPPLE: rings round the middle
            case 1: return wave (0.5f * k * (x * x - y * y));                   // SADDLE: up one way, down the other
            case 2: return wave (0.5f * k * x) * wave (0.5f * k * y + 0.25f);   // LATTICE: an egg box
            case 3: return wave (0.5f * k * x + 0.3f * wave (0.5f * k * y));    // DUNE: ridges bent by waves
            case 4: return wave (0.5f * k * x * y + 0.25f * x);                 // KNOT: hyperbolas, twisted
            default:
            {
                const float r2 = x * x + y * y;                                  // CRATER: rings that fall away
                return wave (0.5f * k * r2) / (1.0f + r2);
            }
        }
    }

    // TERRAIN: a point orbits the surface once a period, on an ellipse (WIDTH, HEIGHT) round (X, Y); SPIN turns the
    // ellipse, DRIFT lets its centre wander.
    void renderTerrain (Voice& voice, const Patch& p, float* __restrict out, uint32_t n, bool slow)
    {
        if (slow)
        {
            voice.ph[1] += dsp::step (p.v[6], invRate) * sub;
            voice.st[2] = dsp::sine (voice.ph[1] + quarter);
            voice.st[3] = dsp::sine (voice.ph[1]);
            const float drift = p.knob[7] * 0.04f;
            voice.st[0] = voice.st[0] * 0.995f + drift * voice.noise.next();
            voice.st[1] = voice.st[1] * 0.995f + drift * voice.noise.next();
        }
        const int surface = (int) p.v[0];
        const float k = p.v[5], w = p.v[3] * 1.2f, h = p.v[4] * 1.2f;
        const float cr = voice.st[2], sr = voice.st[3];
        const float cx = p.v[1] + voice.st[0], cy = p.v[2] + voice.st[1];
        const uint32_t inc = dsp::step (voice.noteHz * pitchRatio, invRate);
        for (uint32_t i = 0; i < n; ++i)
        {
            const float ex = w * dsp::sine (voice.ph[0] + quarter), ey = h * dsp::sine (voice.ph[0]);
            const float x = cx + ex * cr - ey * sr, y = cy + ex * sr + ey * cr;
            out[i] = 0.45f * dcBlock (voice, surfaceAt (surface, x, y, k));
            voice.ph[0] += inc;
        }
    }

    // PHASE: vector phaseshaping. The phase runs to V by D, then on to 1 (V above 1: extra turns, a formant), read
    // as -cos. TWIN adds one bent the other way, detuned; SUB an octave below; FOLD folds it; GRIT holds samples.
    static float vps (uint32_t phase, float d, float invD, float invRest, float v)
    {
        const float x = (float) phase * (1.0f / dsp::cycle);
        const float bent = x < d ? v * x * invD : v + (1.0f - v) * (x - d) * invRest;
        return -dsp::sine (dsp::turns (bent) + quarter);
    }
    void renderPhase (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const float d = 0.02f + 0.96f * p.knob[0], invD = 1.0f / d, invRest = 1.0f / (1.0f - d);
        const float d2 = 1.0f - d, invD2 = 1.0f / d2, invRest2 = 1.0f / (1.0f - d2);
        const float twin = p.knob[4], sub = p.knob[5], fold = p.knob[6];
        if (coefStale (voice, p))
        {
            const float hz = voice.noteHz * pitchRatio;
            voice.cacheF[0] = dsp::decayCoef (std::max (0.002f, p.v[3]), rate);
            voice.cacheI[0] = dsp::step (hz, invRate);
            voice.cacheI[1] = dsp::step (hz * std::exp2 (twin * 30.0f / 1200.0f), invRate);
            voice.cacheI[2] = dsp::step (hz * 0.5f, invRate);
        }
        const float envCoef = voice.cacheF[0], venv = p.v[2] * 4.0f;
        const uint32_t inc = voice.cacheI[0], incTwin = voice.cacheI[1], incSub = voice.cacheI[2];
        const uint32_t hold = 1 + (uint32_t) (p.knob[7] * p.knob[7] * 31.0f);
        const float foldGain = 0.25f * (1.0f + 5.0f * fold);
        float& env = voice.e[0];
        uint32_t held = voice.t % hold; // GRIT's count, kept as t % hold
        for (uint32_t i = 0; i < n; ++i)
        {
            const float v = std::max (0.0f, std::min (10.0f, p.v[1] + venv * env));
            float y = vps (voice.ph[0], d, invD, invRest, v);
            if (twin > 0.0f) y = (1.0f - 0.5f * twin) * y + 0.5f * twin * vps (voice.ph[1], d2, invD2, invRest2, v);
            y += sub * dsp::sine (voice.ph[2]);
            if (fold > 0.0f) y = wave (foldGain * y);
            if (held == 0) voice.st[0] = y;
            ++voice.t;
            if (++held == hold) held = 0;
            out[i] = 0.4f * dcBlock (voice, voice.st[0]);
            voice.ph[0] += inc;
            voice.ph[1] += incTwin;
            voice.ph[2] += incSub;
            env *= envCoef;
        }
    }

    // ORGAN: eight drawbars, 3 dB a step, all from one phase at the 16' (so they stay locked, as tonewheels on one
    // shaft), and a key click.
    void renderOrgan (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        static constexpr uint32_t multiple[8] = { 1, 3, 2, 4, 6, 8, 10, 12 }; // of the 16', half the note
        if (coefStale (voice, p))
        {
            const float base = voice.noteHz * pitchRatio * 0.5f;
            voice.cacheI[0] = dsp::step (base, invRate);
            for (int k = 0; k < 8; ++k)
            {
                const float bar = std::min (8.0f, std::max (0.0f, p.v[k]));
#if MACHINE_SP16
                // All eight drawbars have the same nine discrete positions.
                float& gain = organLevels[(unsigned) bar];
                if (bar > 0.0f && gain == 0.0f) gain = 0.15f * std::pow (10.0f, (bar - 8.0f) * 0.15f);
                voice.cacheF[k] = base * (float) multiple[k] > 0.45f * rate ? 0.0f : gain;
#else
                voice.cacheF[k] = bar <= 0.0f || base * (float) multiple[k] > 0.45f * rate ? 0.0f : 0.15f * std::pow (10.0f, (bar - 8.0f) * 0.15f);
#endif
            }
#if MACHINE_SP16
            if (organClick == 0.0f) organClick = std::exp (-1.0f / (0.0015f * rate));
            voice.cacheF[8] = organClick;
#else
            voice.cacheF[8] = std::exp (-1.0f / (0.0015f * rate));
#endif
        }
        const uint32_t inc = voice.cacheI[0];
        const float* level = voice.cacheF;
        const float clickCoef = voice.cacheF[8];
        float& click = voice.e[1];
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint32_t ph = voice.ph[0];
            float y = 0.0f;
            for (int k = 0; k < 8; ++k)
                if (level[k] > 0.0f) y += level[k] * dsp::sine (ph * multiple[k]);
            y += 0.06f * click * voice.noise.next();
            click *= clickCoef;
            out[i] = y;
            voice.ph[0] += inc;
        }
    }

    // GENDY: dynamic stochastic synthesis. POINTS breakpoints make one period; each RATE's worth of periods every
    // point's level (AMP WALK) and time (TIMEWALK) take a random step, WILD making the steps' tails heavier, BOUNDS
    // the walls they bounce off. LOCK keeps the period at the note (else it wanders with the times); SMOOTH curves
    // the lines between points.
    float walk (dsp::Noise& noise, float wild) const
    {
        const float u = noise.next();
        const float tail = std::max (-4.0f, std::min (4.0f, 0.2f * u / (1.05f - std::fabs (u))));
        return u + (tail - u) * wild;
    }
    static float bounce (float x, float lo, float hi)
    {
        if (x > hi) x = 2.0f * hi - x;
        if (x < lo) x = 2.0f * lo - x;
        return std::max (lo, std::min (hi, x));
    }
    void renderGendy (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        auto& path = breakpoints (voice);
        const int points = std::min (16, std::max (3, (int) p.v[0]));
        const float ampWalk = p.knob[1] * 0.3f, timeWalk = p.knob[2] * 0.5f, wild = p.knob[3], lock = p.knob[4];
        const float smooth = p.knob[5], bound = 0.2f + 0.8f * p.knob[6];
        const float rest = 1.0f - p.knob[7];
        const int every = 1 + (int) std::lround (rest * rest * 63.0f);
        const float period = rate / std::max (1.0f, voice.noteHz * pitchRatio);
        // The points' total time, summed again only when they walk or their number changes (st[0], st[1]).
        if ((int) voice.st[1] != points)
        {
            float total = 0.0f;
            for (int j = 0; j < points; ++j) total += path.pointDur[j];
            voice.st[0] = total, voice.st[1] = (float) points;
        }
        auto segmentLength = [&] (int at) {
            const float total = voice.st[0];
            const float locked = period * path.pointDur[at] / total;
            const float loose = period / (float) points * path.pointDur[at] * 1.6f;
            return std::max (1.0f, loose + (locked - loose) * lock);
        };
        if (path.segment >= points) path.segment = 0;
        if (path.segLen <= 1.0f && path.segPos == 0.0f) path.segLen = segmentLength (path.segment);
        float segStep = 1.0f / path.segLen;
        for (uint32_t i = 0; i < n; ++i)
        {
            if (path.segPos >= 1.0f)
            {
            while (path.segPos >= 1.0f)
            {
                path.segPos -= 1.0f;
                path.segment = (path.segment + 1) % points;
                if (path.segment == 0 && ++path.cycles % (uint32_t) every == 0)
                    for (int j = 0; j < points; ++j)
                    {
                        path.pointAmp[j] = bounce (path.pointAmp[j] + ampWalk * walk (voice.noise, wild), -bound, bound);
                        path.pointDur[j] = bounce (path.pointDur[j] + timeWalk * walk (voice.noise, wild), 0.1f, 1.0f);
                    }
                if (path.segment == 0 && path.cycles % (uint32_t) every == 0) voice.st[1] = 0.0f; // walked: the total again
                if ((int) voice.st[1] != points)
                {
                    float total = 0.0f;
                    for (int j = 0; j < points; ++j) total += path.pointDur[j];
                    voice.st[0] = total, voice.st[1] = (float) points;
                }
                path.segLen = segmentLength (path.segment);
            }
            segStep = 1.0f / path.segLen;
            }
            const float a = path.pointAmp[path.segment], b = path.pointAmp[(path.segment + 1) % points];
            const float t = path.segPos;
            const float curved = 0.5f - 0.5f * dsp::sine (dsp::turns (0.5f * t) + quarter);
            const float y = a + (b - a) * (t + (curved - t) * smooth);
            out[i] = 0.75f * dcBlock (voice, y);
            path.segPos += segStep;
        }
    }

    // LENGTH, VOX's and PULSAR's own decay (its top INF: held until note-off): its envelope and its fall a sample.
    // True for INF.
    bool lengthEnvelope (Voice& voice, const Patch& p, float*& env, float& coef)
    {
        const bool inf = p.knob[7] >= infAbove;
        env = &voice.e[1];
        coef = inf ? 1.0f : dsp::decayCoef (std::max (0.005f, p.v[7]), rate);
        return inf;
    }

    // VOX: VOSIM. Each period starts PULSES sin^2 pulses at a formant, each P DECAY softer, then silence; two such
    // (VOWEL's formants, moved by SHIFT and swept by F ENV) make a vowel.
    bool renderVox (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        static constexpr float f1[5] = { 730.0f, 530.0f, 270.0f, 570.0f, 300.0f }, f2[5] = { 1090.0f, 1840.0f, 2290.0f, 840.0f, 870.0f };
        const float at = p.knob[1] * 4.0f;
        const int lo = std::min (3, (int) at);
        const float frac = at - (float) lo;
        const float form1 = f1[lo] + (f1[lo + 1] - f1[lo]) * frac, form2 = f2[lo] + (f2[lo + 1] - f2[lo]) * frac;
        const int pulses = std::min (8, std::max (0, (int) p.v[3]));
        float level[8];
        level[0] = 1.0f;
        for (int k = 1; k < 8; ++k) level[k] = level[k - 1] * (1.0f - 0.95f * p.knob[4]);
        const float fenv = p.v[5] * 3.0f;
        const float step1 = form1 * p.v[2] * invRate, step2 = form2 * p.v[2] * invRate;
        const bool inf = p.knob[7] >= infAbove; // LENGTH's top, as lengthEnvelope has it
        if (coefStale (voice, p))
        {
            voice.cacheI[0] = dsp::step (voice.noteHz * pitchRatio * std::exp2 (p.v[0] / 12.0f), invRate);
            voice.cacheF[0] = dsp::decayCoef (std::max (0.002f, p.v[6]), rate);
            voice.cacheF[1] = inf ? 1.0f : dsp::decayCoef (std::max (0.005f, p.v[7]), rate);
        }
        const uint32_t inc = voice.cacheI[0];
        const float fc = voice.cacheF[0], coef = voice.cacheF[1];
        float* env = &voice.e[1];
        float& fe = voice.e[0];
        auto pulse = [&] (float q) {
            const int k = (int) q;
            if (k >= pulses) return 0.0f;
            return level[k] * (0.5f - 0.5f * dsp::sine (dsp::turns (q - (float) k) + quarter));
        };
        for (uint32_t i = 0; i < n; ++i)
        {
            const uint32_t before = voice.ph[0];
            voice.ph[0] += inc;
            if (voice.ph[0] < before) voice.st[0] = voice.st[1] = 0.0f; // a new period: the bursts start again
            const float y = pulse (voice.st[0]) + 0.55f * pulse (voice.st[1]);
            const float sweep = dsp::exp2Fast (fenv * fe);
            voice.st[0] += step1 * sweep;
            voice.st[1] += step2 * sweep;
            out[i] = 0.5f * dcBlock (voice, y) * *env;
            fe *= fc;
            *env *= coef;
        }
        return ! inf && *env < silent;
    }

    // PULSAR: a pulsaret (one cycle at FORMANT times the note, its SHAPE from sine to saw to square to noise, its
    // ENVELOPE from flat to falling to a bell) fired at the note, or DENSITY octaves below it (down to a rhythm);
    // MASK leaves some out, JITTER moves them.
    static bool maskPlays (int mask, uint32_t k, dsp::Noise& noise)
    {
        switch (mask)
        {
            case 1: return k % 2 == 0;
            case 2: return k % 3 != 2;
            case 3: return k % 4 != 3;
            case 4: return (0xb5 >> (k % 8)) & 1; // five of eight
            case 5: return noise.next() > 0.0f;
            case 6: return noise.next() > 0.5f;
            case 7: return (0x25 >> (k % 8)) & 1; // three of eight, spread
            default: return true;
        }
    }
    bool renderPulsar (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const float hz = voice.noteHz * pitchRatio * std::exp2 (p.v[0] / 12.0f);
        const float every = rate / std::max (0.05f, hz * std::exp2 (-8.0f * p.knob[2]));
        const float qStep = hz * p.v[1] * invRate;
        const float shape = p.knob[3] * 3.0f, envShape = p.knob[4], jitter = p.knob[6];
        const int mask = (int) p.v[5];
        float coef, *env;
        const bool inf = lengthEnvelope (voice, p, env, coef);
        for (uint32_t i = 0; i < n; ++i)
        {
            if (voice.st[0] <= 0.0f)
            {
                voice.st[2] = maskPlays (mask, voice.pulses++, voice.noise) ? 1.0f : 0.0f;
                voice.st[1] = 0.0f;
                voice.st[0] += every * (1.0f + jitter * 0.5f * voice.noise.next());
            }
            float y = 0.0f;
            if (voice.st[1] < 1.0f)
            {
                const float q = voice.st[1];
                const float sine = wave (q), saw = 1.0f - 2.0f * q, square = q < 0.5f ? 1.0f : -1.0f;
                float w;
                if (shape < 1.0f) w = sine + (saw - sine) * shape;
                else if (shape < 2.0f) w = saw + (square - saw) * (shape - 1.0f);
                else w = square + (voice.noise.next() - square) * (shape - 2.0f);
                const float expo = envShape > 0.0f ? dsp::exp2Fast (-7.2f * q) : 1.0f;
                const float e = envShape < 0.5f ? 1.0f + (expo - 1.0f) * 2.0f * envShape
                                                : expo + (dsp::exp2Fast (-36.0f * (q - 0.5f) * (q - 0.5f)) - expo) * (2.0f * envShape - 1.0f);
                y = w * e * voice.st[2];
                voice.st[1] += qStep;
            }
            voice.st[0] -= 1.0f;
            out[i] = 1.3f * dcBlock (voice, y) * *env;
            *env *= coef;
        }
        return ! inf && *env < silent;
    }

    // MODAL: twelve resonating modes, their ratios from MATERIAL (a string's harmonics, a bar's, a drum skin's, a
    // bell's), struck by a mallet (MALLET soft to hard) and NOISE; BRIGHT tilts them, DAMP shortens them, the higher
    // ones sooner, POSITION is where it is struck, SCATTER pulls the modes off their ratios.
    bool renderModal (Voice& voice, const Patch& p, float* __restrict out, uint32_t n, bool slow)
    {
        auto& bank = resonators (voice);
        static constexpr float ratios[4][12] = {
            { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 },
            { 1, 2.756f, 5.404f, 8.933f, 13.34f, 18.64f, 24.81f, 31.87f, 39.81f, 48.63f, 58.33f, 68.92f },
            { 1, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f, 3.156f, 3.501f, 3.6f, 3.652f, 4.06f, 4.154f },
            { 1, 2.0f, 2.39f, 3.0f, 4.0f, 5.34f, 6.04f, 6.8f, 8.15f, 9.4f, 10.8f, 12.5f },
        };
        static constexpr float scatter[12] = { 0.31f, -0.72f, 0.55f, -0.18f, 0.93f, -0.47f, 0.08f, -0.86f, 0.64f, -0.29f, 0.77f, -0.61f };
        if (slow)
            voice.st[6] = 0.0f; // the loudest this sub-block: quiet through a whole one, it has ended
        const float key[] = { voice.noteHz * pitchRatio, p.knob[0], p.knob[1], p.knob[2], p.knob[3], p.knob[4], p.knob[5], p.knob[7] };
        const bool restMoved = voice.fresh || std::memcmp (key + 1, bank.modalFor + 1, sizeof (key) - sizeof (float)) != 0;
        if (slow && (restMoved || key[0] != bank.modalFor[0] || bank.modalHz != p.v[0]))
        {
            std::memcpy (bank.modalFor, key, sizeof (key));
            bank.modalHz = p.v[0];
            const float hz = voice.noteHz * pitchRatio * std::exp2 (p.v[0] / 12.0f);
            if (restMoved) // what does not follow the pitch: the ratios, the losses, the strike's gains
            {
#if MACHINE_SP16
                if (shapeValid && std::memcmp (shapeKey, key + 1, sizeof (shapeKey)) == 0)
                    bank.shape = lastShape;
                else
#endif
                {
                    const float m = p.knob[1] * 3.0f;
                    const int lo = std::min (2, (int) m);
                    const float frac = m - (float) lo;
                    const float t60 = std::max (0.03f, 8.0f * std::pow (0.01f, p.knob[3]));
                    const float pos = 0.05f + 0.9f * p.knob[4], tilt = p.knob[2] * 2.0f - 1.5f;
                    for (int i = 0; i < 12; ++i)
                    {
                        bank.shape.ratio[i] = std::exp (std::log (ratios[lo][i]) * (1.0f - frac) + std::log (ratios[lo + 1][i]) * frac)
                                              * (1.0f + p.knob[7] * 0.06f * scatter[i]);
                        bank.shape.decay[i] = std::exp (-6.9077553f * (1.0f + 0.25f * (float) i) / (t60 * rate));
                        bank.shape.gain[i] = modalStrike (i, pos, tilt);
                    }
#if MACHINE_SP16
                    std::memcpy (shapeKey, key + 1, sizeof (shapeKey));
                    lastShape = bank.shape;
                    shapeValid = true;
#endif
                }
                voice.st[1] = 1.0f + rate * (0.0001f + 0.006f * (1.0f - p.knob[5]) * (1.0f - p.knob[5])); // the mallet's width
            }
            // The strike's gains: scaled down when they add up to more than the default patch's (BRIGHT and POSITION
            // can sum them to five times as much), never up.
            float sum = 0.0f;
            for (int i = 0; i < 12; ++i)
                if (hz * bank.shape.ratio[i] <= 0.45f * rate) sum += bank.shape.gain[i];
            const float norm = sum > modalStrikeRef * 1.001f ? modalStrikeRef / sum : 1.0f; // (a hair over: the default itself)
            for (int i = 0; i < 12; ++i)
            {
                const float f = hz * bank.shape.ratio[i];
                if (f > 0.45f * rate) { bank.mg[i] = bank.mb1[i] = bank.mb2[i] = 0.0f; continue; }
                // The coupled (rotating) form: its tuning rests on sin w, exact to the bottom of the range at any
                // rate, where 2 r cos w (the direct form's) runs out of float's precision close to 2.
                const float r = bank.shape.decay[i];
                const float w = 2.0f * dsp::pi * f * invRate;
                bank.mb1[i] = r * std::cos (w);
                bank.mb2[i] = r * std::sin (w);
                bank.mg[i] = bank.shape.gain[i] * norm;
            }
        }
        // NOISE: 0.1 (the default) as it was, easing off toward the top so a full NOISE is about as loud as the strike.
        const float width = voice.st[1], noise = p.knob[6] * 0.3f * 1.22f / (1.0f + 2.2f * p.knob[6]) * modalNoiseRate;
        const float nc = modalNoiseCoef;
        // The strike first (the mallet's pulse and the noise), then each mode across the whole call, its state in
        // registers: the sum is added in the same order, mode by mode.
        float x[sub], y[sub];
        bool struckNow = false; // the strike still under way (after it, the modes only ring)
        for (uint32_t i = 0; i < n; ++i)
        {
            const float t = (float) voice.t++;
            x[i] = t < width ? (1.0f - dsp::sine (dsp::turns (t / width) + quarter)) / width : 0.0f;
            x[i] += noise * voice.e[2] * voice.noise.next();
            voice.e[2] *= nc;
            struckNow |= x[i] != 0.0f;
            y[i] = 0.0f;
        }
        // Four modes at a time: four independent recurrences keep the A55's pipeline busy, and each sample's sum is
        // still added mode by mode in order.
        for (int m = 0; m < 12; m += 4)
        {
            float b1[4], b2[4], g[4], y1[4], y2[4];
            bool any = false;
            for (int j = 0; j < 4; ++j)
            {
                b1[j] = bank.mb1[m + j], b2[j] = bank.mb2[m + j], g[j] = bank.mg[m + j];
                y1[j] = bank.my1[m + j], y2[j] = bank.my2[m + j];
                any |= b1[j] != 0.0f || b2[j] != 0.0f || g[j] != 0.0f;
            }
            if (! any) continue; // above what the rate can hold
            // Each mode a point turning by w and shrinking by r each sample (u, v); the strike pushes u, v is heard.
            for (uint32_t i = 0; i < n; ++i)
            {
                const float xi = struckNow ? x[i] : 0.0f;
                float v[4];
                for (int j = 0; j < 4; ++j)
                {
                    const float u = b1[j] * y1[j] - b2[j] * y2[j] + g[j] * xi;
                    v[j] = b2[j] * y1[j] + b1[j] * y2[j];
                    y1[j] = u;
                    y2[j] = v[j];
                }
                y[i] += v[0];
                y[i] += v[1];
                y[i] += v[2];
                y[i] += v[3];
            }
            for (int j = 0; j < 4; ++j) bank.my1[m + j] = y1[j], bank.my2[m + j] = y2[j];
        }
        for (uint32_t i = 0; i < n; ++i)
        {
            out[i] = 0.5f * y[i];
            voice.st[6] = std::max (voice.st[6], std::fabs (y[i]));
        }
        return (float) voice.t > width + rate * 0.05f && voice.st[6] < silent;
    }

    // PLUCK: Karplus-Strong. A burst of noise (PICK its brightness, POSITION a comb from where it is plucked) in a
    // line one period long, round a damping filter (BRIGHT) and a loss (DECAY); STIFF bends its overtones sharp,
    // BODY rings a wooden box, TENSION starts it sharp (or flat) and lets it settle.
    bool renderPluck (Voice& voice, const Patch& p, float* __restrict out, uint32_t n, bool slow)
    {
        float* line = &lineStore[(size_t) (&voice - voices) * lineStride ()];
        const uint32_t mask = lineLength - 1;
        const float a = 0.08f + 0.92f * p.knob[2];
        const float c = -0.6f * p.knob[5];
        const float t60 = std::max (0.02f, p.v[1]);
        if (slow) voice.st[6] = 0.0f; // peak for this sub-block, even when the delay stays put
#if MACHINE_SP16
        // Reuse the loop delay, phase compensation and loss until an input
        // moves. A fresh note always fills its line and calculates all three.
        // PLUCK uses cacheI[0] for rounding and cacheI[1] for the initialized line length.
        const float key[] = { voice.noteHz, pitchRatio, p.v[0], a, c, t60 };
        const bool tune = slow && (voice.fresh || voice.cacheI[0] != rounding
                                    || std::memcmp (voice.cacheKey, key, sizeof (key)) != 0);
        if (tune)
        {
            std::memcpy (voice.cacheKey, key, sizeof (key));
            voice.cacheI[0] = rounding;
        }
        const float hz = tune ? voice.noteHz * pitchRatio * std::exp2 (p.v[0] / 12.0f) : 0.0f;
#else
        const bool tune = slow;
        const float hz = voice.noteHz * pitchRatio * std::exp2 (p.v[0] / 12.0f);
#endif
        if (voice.st[0] < 0.0f) // plucked: the line filled with its burst
        {
            const uint32_t period = (uint32_t) std::max (2.0f, std::min ((float) lineLength - 4.0f, rate / hz));
            const float pick = 0.05f + 0.95f * p.knob[3] * p.knob[3];
            float lp = 0.0f;
            for (uint32_t j = 0; j < period; ++j)
            {
                lp += pick * (voice.noise.next() - lp);
                line[j] = lp;
            }
            const uint32_t comb = 1 + (uint32_t) (p.knob[4] * 0.5f * (float) period);
            for (uint32_t j = period - 1; j >= comb && j < period; --j) line[j] -= line[j - comb];
#if MACHINE_SP16
            // Writes start just after the burst and advance by one. Until
            // the first wrap, the unwritten suffix reads as silence. Avoid
            // clearing a whole string (16 KiB at 44.1 kHz) on every strike.
            voice.cacheI[1] = period;
#else
            for (uint32_t j = period; j < lineLength; ++j) line[j] = 0.0f;
#endif
            voice.write = period;
            voice.st[0] = 0.0f;
            voice.aux.set (220.0f, 0.6f, rate); // BODY's box
        }
        if (tune)
        {
            // The loop's length and loss for this sub-block, worked out here rather than each sample. TENSION's
            // glide still moves the length sample by sample (to second order: it is a few per cent at most).
            voice.st[4] = rate / hz;
            // What the damping filter (BRIGHT) and STIFF's allpass add to the loop, at the note's own frequency: their
            // delay at DC would leave the line too short (the note sharp) when BRIGHT is low or STIFF high.
            const float w0 = std::max (1e-5f, std::min (2.0f * dsp::pi * hz * invRate, 0.95f * dsp::pi)), sw = std::sin (w0), cw = std::cos (w0);
            const float b = 1.0f - a;
            const float lpDelay = std::atan2 (b * sw, 1.0f - b * cw) / w0;
            const float apDelay = (std::atan2 (-c * sw, 1.0f + c * cw) - std::atan2 (-sw, c + cw)) / w0;
            voice.st[7] = lpDelay + apDelay;
            voice.st[5] = std::exp (-6.9077553f * std::max (2.0f, voice.st[4] - voice.st[7]) / (t60 * rate));
        }
        const float period = voice.st[4], loss = voice.st[5], comp = voice.st[7], top = (float) lineLength - 4.0f;
        const float tension = p.v[7] * 0.06f, tc = pluckTensionCoef;
        const float body = p.knob[6] * 2.0f;
#if MACHINE_SP16
        uint32_t filled = voice.cacheI[1];
#endif
        for (uint32_t i = 0; i < n; ++i)
        {
            const float u = tension * voice.e[2];
            const float delay = std::max (2.0f, std::min (top, period * (1.0f - u + u * u) - comp));
            float readAt = (float) voice.write - delay; // the write position stays inside the line
            if (readAt < 0.0f) readAt += (float) lineLength;
            const uint32_t i0 = (uint32_t) readAt;
            const float f = readAt - (float) i0;
#if MACHINE_SP16
            const uint32_t first = i0 & mask, second = (i0 + 1) & mask;
            const float y0 = first < filled ? line[first] : 0.0f;
            const float y1 = second < filled ? line[second] : 0.0f;
            const float y = y0 + (y1 - y0) * f;
            if (filled < lineLength) ++filled;
#else
            const float y0 = line[i0 & mask];
            const float y = y0 + (line[(i0 + 1) & mask] - y0) * f;
#endif
            voice.st[1] += a * (y - voice.st[1]);
            const float v = voice.st[1] * loss;
            const float ap = c * v + voice.st[2] - c * voice.st[3];
            voice.st[2] = v;
            voice.st[3] = ap;
            line[voice.write] = ap;
            voice.write = (voice.write + 1) & mask;
            ++voice.t;
            voice.e[2] *= tc;
            out[i] = 0.6f * (y + body * voice.aux.band (y));
            voice.st[6] = std::max (voice.st[6], std::fabs (y));
        }
#if MACHINE_SP16
        voice.cacheI[1] = filled;
#endif
        return voice.t > (uint32_t) (rate * 0.05f) && voice.st[6] < silent;
    }

    // KICK: a resonator struck by a pulse (COLOUR from a clean click to a noisy burst, PULSE its level), its PITCH
    // bent down from BEND octaves over TIME, an amp (ATTACK, DECAY) driven into DRIVE and darkened by TONE.
    bool renderKick (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const float pitch = p.v[0] * voice.st[7] * pitchRatio, bend = p.v[1];
        const float attack = p.v[4], atkStep = attack > 0.0f ? 1.0f / (attack * rate) : 1.0f;
        const float colour = p.knob[5], pulse = p.knob[6], drive = p.knob[7];
        if (coefStale (voice, p))
        {
            voice.cacheF[0] = std::exp (-1.0f / (std::max (0.0005f, p.v[2]) * rate));
            voice.cacheF[1] = dsp::decayCoef (std::max (0.01f, p.v[3]), rate);
            voice.cacheF[2] = std::exp (-1.0f / ((0.00015f + 0.003f * colour) * rate));
            voice.cacheF[3] = dsp::onePole (p.v[8], rate);
            voice.aux.set (std::min (pitch * 4.0f, 8000.0f), 0.85f, rate);
        }
        const float bc = voice.cacheF[0], dc = voice.cacheF[1], pc = voice.cacheF[2], tone = voice.cacheF[3];
        const float driveGain = 1.0f + 25.0f * drive * drive * (1.0f + 0.5f * p.knob[9] * voice.st[6]);
        const float makeup = 1.0f / (1.0f + 1.2f * drive);
        float& be = voice.e[0];
        float& amp = voice.e[1];
        float& pe = voice.e[2];
        for (uint32_t i = 0; i < n; ++i)
        {
            if (voice.st[5] == 0.0f)
            {
                amp += atkStep;
                if (amp >= 1.0f) amp = 1.0f, voice.st[5] = 1.0f;
            }
            else
                amp *= dc;
            const float osc = dsp::sine (voice.ph[0]);
            voice.ph[0] += dsp::step (pitch * dsp::exp2Fast (bend * be), invRate);
            const float click = pe * ((1.0f - colour) + colour * voice.noise.next());
            const float struck = click + 1.5f * voice.aux.band (click);
            float y = (osc + pulse * struck) * amp;
            y = dsp::softClip (y * driveGain) * makeup;
            voice.lp += tone * (y - voice.lp);
            out[i] = 0.9f * voice.lp;
            be *= bc;
            pe *= pc;
        }
        return voice.st[5] != 0.0f && amp < silent && pe < silent;
    }

    // GND: a sine (swept down by SWEEP), noise coloured by PITCH, or one click shaped by PITCH, each over DECAY.
    bool renderGnd (Voice& voice, const Patch& p, float* __restrict out, uint32_t n)
    {
        const int source = (int) p.v[0];
        const float hz = p.v[1] * pitchRatio, sweep = p.v[3];
        if (coefStale (voice, p))
        {
            const float decay = std::max (0.002f, p.v[2]);
            voice.cacheF[0] = dsp::decayCoef (decay, rate);
            voice.cacheF[1] = std::exp (-1.0f / (std::max (0.0005f, 0.3f * decay) * rate));
            voice.cacheF[2] = dsp::onePole (source == 2 ? hz * 4.0f : hz * 2.0f, rate);
            voice.cacheF[3] = std::max (voice.cacheF[2], 1e-4f);
            voice.cacheF[4] = std::min (4.0f, 1.5f / std::sqrt (voice.cacheF[3])); // the noise's make-up, once not a sample
        }
        const float ac = voice.cacheF[0], pc = voice.cacheF[1], a = voice.cacheF[2], denom = voice.cacheF[3], noiseGain = voice.cacheF[4];
        float& ae = voice.e[0];
        float& pe = voice.e[1];
        for (uint32_t i = 0; i < n; ++i)
        {
            float y;
            if (source == 0)
            {
                y = dsp::sine (voice.ph[0]);
                voice.ph[0] += dsp::step (hz * dsp::exp2Fast (sweep * pe), invRate);
            }
            else if (source == 1)
            {
                voice.lp += a * (voice.noise.next() - voice.lp);
                y = voice.lp * noiseGain;
            }
            else
            {
                const float impulse = voice.t == 0 ? 1.0f : 0.0f;
                voice.lp += a * (impulse - voice.lp);
                y = voice.lp / denom;
                ++voice.t;
            }
            out[i] = y * ae;
            ae *= ac;
            pe *= pc;
        }
        return ae < silent;
    }
    // A cached span stays inside one control step and one host block.
    uint32_t fmSpan = 0, fmRead = 0;
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    bool fmMixOnly = false;
    uint16_t fmCachedVoices = 0;
#endif
    fm::Wave fmWave;
    alignas (16) float fmBuffer[voiceCount][sub];
#if MACHINE_SP16 && defined(__arm__) && defined(__VFP_FP__)
    uint32_t keyRounding = 0;
    float keyHz[128];
#endif

};
} // namespace machine
