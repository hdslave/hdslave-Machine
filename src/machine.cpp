// hdslave Machine: a multi-machine synth (an FM voice, drum machines, a kit of them, and a barrage of stranger voices)
// as a CLAP plug-in for the MPC Sample and SP-16. This file is the CLAP side: the factory, ports, parameters, state, presets and the process
// call, which cuts the block at each event so every change lands on its frame. The sound is in engine.h.
#include "engine.h"
#include "params.h"
#include "presets.h"
#if MACHINE_SCREEN || MACHINE_SP16
#include "machine_ui.h"
#include "kinds.h"
#endif
#if MACHINE_SCREEN
#include "melodee_screen.h"
#include "mpc_host.h"
#endif

#include <clap/clap.h>
#if MACHINE_SP16
#include "sp16.h"
#include "sp16_fonts.h"
#include "raster.h"
#include "sp16_art.h"
#include <thread>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <new>

namespace machine
{
namespace
{
#if MACHINE_SCREEN || MACHINE_SP16
// The page numbers the machines again (ui/kinds.h) in the order the MACHINE parameter lists them: the two lists
// are one list, and the model's numbers only mean anything while they stay that way.
static_assert ((uint8_t) ui::Kind::FmTone == fmTone && (uint8_t) ui::Kind::Bd == bd && (uint8_t) ui::Kind::Sd == sd
               && (uint8_t) ui::Kind::Cp == cp && (uint8_t) ui::Kind::Hh == hh && (uint8_t) ui::Kind::CyCb == cycb
               && (uint8_t) ui::Kind::Efm == efm && (uint8_t) ui::Kind::Gnd == gnd && (uint8_t) ui::Kind::Kit == kit
               && (uint8_t) ui::Kind::Terrain == terrain && (uint8_t) ui::Kind::Phase == phase && (uint8_t) ui::Kind::Vox == vox
               && (uint8_t) ui::Kind::Modal == modal && (uint8_t) ui::Kind::Pluck == pluck && (uint8_t) ui::Kind::Gendy == gendy
               && (uint8_t) ui::Kind::Pulsar == pulsar && (uint8_t) ui::Kind::Organ == organ && (uint8_t) ui::Kind::Kick == kick
               && ui::machineCount == kindCount);
constexpr bool sameSlotKinds()
{
    if (ui::slotKindCount != slotKindCount) return false;
    for (int i = 0; i < slotKindCount; ++i)
        if ((uint8_t) ui::slotKinds[i] != slotKinds[i]) return false;
    return true;
}
static_assert (sameSlotKinds());
#endif
const char* const features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_SYNTHESIZER, CLAP_PLUGIN_FEATURE_DRUM,
                                 CLAP_PLUGIN_FEATURE_DRUM_MACHINE, CLAP_PLUGIN_FEATURE_STEREO, nullptr };

const clap_plugin_descriptor descriptor {
    CLAP_VERSION, "com.hdslave.machine", "hdslave Machine", "hdslave", "", "", "", MACHINE_VERSION,
    "Eighteen machines: a four-operator FM voice, drum machines and a kit of eight, wave terrain, phaseshaping, VOSIM, "
    "modal, plucked string, dynamic stochastic, pulsar, organ and a resonator kick, each through a filter, drive and "
    "an amp envelope",
    features,
};

#if ! MACHINE_SP16
// The pads as Melodee reads them from a plug-in's library: with this, a plug-in track on Machine plays its pads as
// notes 36-51 (pads A01-A16) whatever the key or octave, and names them; its - / + move the bank (B 52-67, C 68-83,
// D 84-99), which Engine::playKey reads as an octave. Each name says what the pad plays: KIT's slot (pads 9-16 the
// eight again) and, on the other machines, the note. Kept in the binary by padsJson() below.
[[gnu::used]] const char padMapJson[] =
    "{\"pad_layout\":\"drums\",\"name\":\"hdslave Machine\",\"levels\":{"
    "\"p1\":{\"name\":\"Kit 1 C2\",\"note\":36},\"p2\":{\"name\":\"Kit 2 C#2\",\"note\":37},"
    "\"p3\":{\"name\":\"Kit 3 D2\",\"note\":38},\"p4\":{\"name\":\"Kit 4 D#2\",\"note\":39},"
    "\"p5\":{\"name\":\"Kit 5 E2\",\"note\":40},\"p6\":{\"name\":\"Kit 6 F2\",\"note\":41},"
    "\"p7\":{\"name\":\"Kit 7 F#2\",\"note\":42},\"p8\":{\"name\":\"Kit 8 G2\",\"note\":43},"
    "\"p9\":{\"name\":\"Kit 1 G#2\",\"note\":44},\"p10\":{\"name\":\"Kit 2 A2\",\"note\":45},"
    "\"p11\":{\"name\":\"Kit 3 A#2\",\"note\":46},\"p12\":{\"name\":\"Kit 4 B2\",\"note\":47},"
    "\"p13\":{\"name\":\"Kit 5 C3\",\"note\":48},\"p14\":{\"name\":\"Kit 6 C#3\",\"note\":49},"
    "\"p15\":{\"name\":\"Kit 7 D3\",\"note\":50},\"p16\":{\"name\":\"Kit 8 D#3\",\"note\":51}}}";
const char* padsJson()
{
    const char* volatile json = padMapJson;
    return json;
}
#endif

constexpr uint32_t rowWords = (paramCount + 63) / 64;

struct Plugin
{
    clap_plugin clap {};
    const clap_host* host = nullptr;
    const clap_host_params* hostParams = nullptr;
    // Every parameter's value, by table row. The audio thread writes it from events; the main thread reads it, and
    // writes it when a state or preset is loaded. The engine notices those at the next block.
    std::atomic<float> values[paramCount];
    std::atomic<bool> mainChanged { false };
    // The main thread's writes come as a set (a state, a preset, an edit and the Data its machine resets): odd while
    // one is being written, so the audio thread never takes half of one (a seqlock).
    std::atomic<uint32_t> mainSeq { 0 };
    // The states and presets loaded so far, and [audio thread] how many of them the engine has taken.
    std::atomic<uint32_t> loads { 0 };
    uint32_t loadsTaken = 0;
    float applied[paramCount] {};
#if MACHINE_SP16
    // Put the scope and pending rows ahead of the engine on SP-16. This separates
    // the voice and wave data from hot constants in the A9 data cache at key-up.
    std::atomic<float> scope[128] {};
    uint64_t unreportedRows[rowWords] {};
#endif
    Engine engine;
    bool active = false;
    // The audio thread's, for the block in hand: a machine changed (its Data reset and told), and the block's last
    // frame (events stamped past it answered there).
    bool resetThisBlock = false;
    uint32_t lastFrame = 0;
    // Values the plug-in set itself that the host has not heard yet (its queue was full, or a flush came without one),
    // by table row. Each is told again, as it is by then, at the end of the next process or flush; those two never
    // overlap, so these are plain. `unreported` says whether any row may be waiting.
#if !MACHINE_SP16
    uint64_t unreportedRows[rowWords] {};
#endif
    bool unreported = false;
    // The machine before KIT: going back to it from KIT keeps its Data as they were. A state keeps it; a preset, or a
    // state from before it was kept, leaves it unknown (kindCount), so leaving KIT then resets Data.
    std::atomic<uint8_t> beforeKit { fmTone };
#if MACHINE_SCREEN
    // Melodee's screen (melodee_screen.h, ui/): the page, its model, and what it asks of the audio side.
    const melodee_screen_host_t* screenHost = nullptr;
    ui::Screen screen;
    uint32_t hitsSeen = 0;
    std::atomic<bool> animating { true };
    uint32_t sincePaintAsk = 0;
    PadLights lights;
    uint32_t hitsLit = 0; // the kit hits the lights have followed [audio thread]
#elif MACHINE_SP16
    sp16::Panel panel;
    // Single writer, process or active flush. An odd value covers a host
    // parameter change and the Data resets caused by a machine change.
    std::atomic<uint32_t> automationSeq {0};
    const clap_host_note_name* hostNames = nullptr;
    uint64_t namesTold = 0; // The pad names the host last read or was told of. Main thread.
#endif
#if MACHINE_SCREEN || MACHINE_SP16
    ui::Model model {};
    int slotPicked = 0;            // KIT: selected by touch on SP-16, or by pad / SLOT on MPC
#endif
#if MACHINE_SCREEN
    std::atomic<float> scope[128] {};
#endif
};

Plugin& of (const clap_plugin* p) { return *static_cast<Plugin*> (p->plugin_data); }

float valueOf (const Plugin& p, uint32_t id)
{
    const int index = paramIndex (id);
    return index >= 0 ? p.values[index].load (std::memory_order_relaxed) : 0.0f;
}
uint8_t machineOf (const Plugin& p) { return (uint8_t) std::min<int> ((int) valueOf (p, ParamId::machine), kindCount - 1); }
uint8_t slotMachineOf (const Plugin& p, uint32_t slot)
{
    return slotKinds[std::min<int> ((int) valueOf (p, kitId (slot, ParamId::kitMachine)), slotKindCount - 1)];
}
#if MACHINE_SCREEN
// [main thread] KIT: the slot in hand is the one the last pad played, unless SLOT picked another since.
void followPads (Plugin& p)
{
    const uint32_t hits = p.engine.kitHits();
    if (hits != p.hitsSeen) p.hitsSeen = hits, p.slotPicked = p.engine.slotShown();
}
#endif

// Internal resets default to DONT_RECORD. The SP-16 panel marks user edits live.
// False when there is no queue or the host refused it.
bool pushValue (const clap_output_events* out, uint32_t time, uint32_t id, float value, uint32_t flags = CLAP_EVENT_DONT_RECORD)
{
    if (out == nullptr) return false;
    clap_event_param_value e {};
    e.header = { sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, flags };
    e.param_id = id;
    e.note_id = e.port_index = e.channel = e.key = -1;
    e.value = value;
    return out->try_push (out, &e.header);
}

// Row `index`'s value as it is now, told to the host; kept to tell later if the host has no room or no queue, so a
// report is never lost and a later one of the same row replaces it.
void tell (Plugin& p, const clap_output_events* out, uint32_t time, int index)
{
    const uint64_t bit = 1ull << (index & 63);
    if (pushValue (out, time, paramAt ((uint32_t) index).id, p.values[index].load (std::memory_order_relaxed)))
        p.unreportedRows[index >> 6] &= ~bit;
    else
        p.unreportedRows[index >> 6] |= bit, p.unreported = true;
}

// The values the host has not heard yet, told again, each as it is now: after the call's own events (at `time`, the
// block's last frame or the flush's), so a value the host set since is the last it hears, never a stale default.
void tellUnreported (Plugin& p, const clap_output_events* out, uint32_t time)
{
    if (! p.unreported) return;
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const uint64_t bit = 1ull << (i & 63);
        if ((p.unreportedRows[i >> 6] & bit) == 0) continue;
        if (! pushValue (out, time, paramAt (i).id, p.values[i].load (std::memory_order_relaxed))) return; // still no room
        p.unreportedRows[i >> 6] &= ~bit;
    }
    p.unreported = false;
}

// Values still untold at the end of a process or flush: ask to be called again, since a host may not run a sleeping
// instrument. A flush that came with no queue at all asks for no other flush from inside it (a host that answered
// with another such flush would loop); the next flush with a queue, or the next block, tells them.
void askToReport (Plugin& p, bool flushWithoutQueue)
{
    if (! p.unreported) return;
    uint64_t rows = 0;
    for (uint64_t word : p.unreportedRows) rows |= word;
    if (rows == 0)
    {
        p.unreported = false;
        return;
    }
    if (p.active)
    {
        if (p.host->request_process != nullptr) p.host->request_process (p.host);
    }
    else if (! flushWithoutQueue && p.hostParams != nullptr && p.hostParams->request_flush != nullptr)
        p.hostParams->request_flush (p.host);
}

// Stores a value; on the audio thread (`live`) the engine takes it at once. The main thread's go between
// beginMain() and endMain(), and the audio thread takes them at its next block.
void store (Plugin& p, uint32_t id, float value, bool live)
{
    const int index = paramIndex (id);
    if (index < 0) return;
#if MACHINE_SCREEN
    // Another machine, or another in a slot: the pads' lights follow, once it is stored (below).
    const bool relight = paramAt ((uint32_t) index).text == Text::machine || paramAt ((uint32_t) index).text == Text::kitMachine;
#endif
#if MACHINE_SP16
    if (live && p.panel.report[index].load (std::memory_order_relaxed))
        p.panel.report[index].fetch_and (sp16::Panel::Held, std::memory_order_relaxed);
#endif
    p.values[index].store (value, std::memory_order_relaxed);
    if (live)
    {
        p.applied[index] = value;
        p.engine.set (id, value);
    }
#if MACHINE_SCREEN
    if (relight) p.lights.ask (p.host);
#endif
}
void beginMain (Plugin& p)
{
    p.mainSeq.fetch_add (1, std::memory_order_acq_rel);
    std::atomic_thread_fence (std::memory_order_release); // the set's values are stored after the odd count, never before
}
void endMain (Plugin& p)
{
    p.mainSeq.fetch_add (1, std::memory_order_release);
    p.mainChanged.store (true, std::memory_order_release);
}

// Publish the selector and all its Data before calling the host. An output
// callback can overlap a preset load or a second selection on the panel.
bool newMachine (Plugin& p, uint32_t id, float before, float after, bool live)
{
    if ((int) before == (int) after) return false;
    uint32_t slot = 0, field = 0;
    const bool inSlot = kitField (id, slot, field);
    uint8_t kind;
    if (id == ParamId::machine)
    {
        kind = (uint8_t) std::min<int> ((int) after, kindCount - 1);
        const uint8_t was = (uint8_t) std::min<int> ((int) before, kindCount - 1);
        if (kind == kit)
        {
            p.beforeKit.store (was, std::memory_order_relaxed);
            return false;
        }
        if (was == kit && kind == p.beforeKit.load (std::memory_order_relaxed)) return false;
    }
    else if (inSlot && field == ParamId::kitMachine)
        kind = slotKinds[std::min<int> ((int) after, slotKindCount - 1)];
    else return false;

    if (live) p.resetThisBlock = true;
    for (uint32_t k = 0; k < dataCount; ++k)
    {
        const float def = dataSpec (kind, k).used() ? dataSpec (kind, k).def : 0.0f;
        store (p, inSlot ? kitDataId (slot, k) : dataId (k), def, live);
    }
    return true;
}

void tellDefaults (Plugin& p, uint32_t id, uint32_t time, const clap_output_events* out)
{
    uint32_t slot = 0, field = 0;
    const bool inSlot = kitField (id, slot, field);
    for (uint32_t k = 0; k < dataCount; ++k)
        tell (p, out, time, paramIndex (inSlot ? kitDataId (slot, k) : dataId (k)));
}

#if MACHINE_SP16
// Main thread only. If automation interrupted a multi-value write, repeat
// the complete set before endMain publishes it. Neither writer calls the
// host in this interval. The audio thread never waits for the main thread.
template <class Write> void writePanelValues (Plugin& p, Write write)
{
    for (;;)
    {
        const auto seq = p.automationSeq.load (std::memory_order_acquire);
        if (seq & 1) { std::this_thread::yield(); continue; }
        write();
        std::atomic_thread_fence (std::memory_order_seq_cst);
        if (p.automationSeq.load (std::memory_order_acquire) == seq) return;
    }
}
#endif

#if MACHINE_SP16
#include "sp16_events.h"
#endif

// Parameters --------------------------------------------------------------------------------------------------

uint32_t paramsCount (const clap_plugin*) { return paramCount; }

// A parameter's default. A Data's is its machine's, so a reset puts back what the machine starts with.
float defaultNow (const Plugin& p, const Param& param)
{
    auto now = [&] (uint32_t id) { return (int) p.values[paramIndex (id)].load (std::memory_order_relaxed); };
    auto of = [] (uint8_t kind, uint32_t k) { return dataSpec (kind, k).used() ? dataSpec (kind, k).def : 0.0f; };
    uint32_t slot = 0, field = 0;
    const bool inSlot = kitField (param.id, slot, field);
    const uint8_t main = (uint8_t) std::min<int> (now (ParamId::machine), kindCount - 1);
    for (uint32_t k = 0; k < dataCount; ++k)
        if (inSlot && param.id == kitDataId (slot, k))
        {
            const uint8_t kind = slotKinds[std::min<int> (now (kitId (slot, ParamId::kitMachine)), slotKindCount - 1)];
            return kind == kitDefaultMachines[slot] ? param.def : of (kind, k); // (the first kit's own)
        }
        else if (! inSlot && param.id == dataId (k))
            return of (main == kit ? p.beforeKit.load (std::memory_order_relaxed) : main, k);
    return param.def;
}

bool paramsInfo (const clap_plugin* plugin, uint32_t index, clap_param_info* info)
{
    if (index >= paramCount) return false;
    const auto& p = paramAt (index);
    *info = {};
    info->id = p.id;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE | (p.kind == ParamKind::choice ? (uint32_t) (CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_ENUM) : 0u);
    std::snprintf (info->name, sizeof (info->name), "%s", p.name);
    std::snprintf (info->module, sizeof (info->module), "%s", p.module);
    info->min_value = p.min;
    info->max_value = p.max;
    info->default_value = defaultNow (of (plugin), p);
    return true;
}

bool paramsValue (const clap_plugin* plugin, clap_id id, double* value)
{
    const int index = paramIndex (id);
    if (index < 0) return false;
    *value = of (plugin).values[index].load (std::memory_order_relaxed);
    return true;
}

bool paramsToText (const clap_plugin* plugin, clap_id id, double value, char* text, uint32_t size)
{
    const int index = paramIndex (id);
    if (index < 0 || size == 0) return false;
    const auto& p = of (plugin);
    uint32_t slot = 0, field = 0;
    const uint8_t slotKind = kitField (id, slot, field) ? slotMachineOf (p, slot) : (uint8_t) bd;
    formatParam (paramAt ((uint32_t) index), (float) value, machineOf (p), slotKind, text, size);
    return true;
}

bool paramsFromText (const clap_plugin* plugin, clap_id id, const char* text, double* value)
{
    const int index = paramIndex (id);
    if (index < 0) return false;
    const auto& p = of (plugin);
    const Param& par = paramAt ((uint32_t) index);
    float v = 0.0f;
    // Data A-K read in their machine's units (a KIT's own Data are plain numbers, as they show).
    uint32_t slot = 0, field = 0;
    const int k = dataOf (id);
    const uint8_t kind = par.text == Text::kitData && kitField (id, slot, field) ? slotMachineOf (p, slot) : machineOf (p);
    if (k >= 0 && kind != kit)
    {
        if (! parseData (dataSpec (kind, (uint32_t) k), text, v)) return false;
    }
    else if (! parseParam (par, text, v))
        return false;
    *value = v;
    return true;
}

// MIDI from a port that speaks it: notes, bend (+-2 semitones), the mod wheel (into the LFO), the sustain pedal,
// Melodee's ties and slides (legato CC 68, portamento CC 84 naming the held key) and the channel modes.
void midi (Plugin& p, const uint8_t data[3])
{
    const uint8_t status = data[0] & 0xf0;
#if MACHINE_SP16
    const NoteAddress note {-1, int16_t (data[0] & 15)};
#else
    constexpr NoteAddress note = -1;
#endif
    if (status == 0x90 && data[2] > 0) p.engine.noteOn (data[1] & 0x7f, (float) (data[2] & 0x7f) / 127.0f, note);
    else if (status == 0x80 || (status == 0x90 && data[2] == 0)) p.engine.noteOff (data[1] & 0x7f, note);
    else if (status == 0xe0) p.engine.bend ((float) (((data[2] & 0x7f) << 7 | (data[1] & 0x7f)) - 8192) / 8192.0f * 2.0f);
    else if (status == 0xb0 && data[1] == 1) p.engine.modWheel ((float) (data[2] & 0x7f) / 127.0f);
    else if (status == 0xb0 && data[1] == 64) p.engine.sustainPedal ((data[2] & 0x7f) >= 64);
    else if (status == 0xb0 && data[1] == 68) p.engine.legato ((data[2] & 0x7f) >= 64);
    else if (status == 0xb0 && data[1] == 84) p.engine.portamento (data[2] & 0x7f, note);
    else if (status == 0xb0 && data[1] == 121 && data[2] == 0) p.engine.resetControllers(); // the controllers and pedals to rest
    else if (status == 0xb0 && data[1] == 123 && data[2] == 0) p.engine.releaseAllNotes();  // all notes off: released
    else if (status == 0xb0 && data[1] == 120 && data[2] == 0) p.engine.allNotesOff();      // all sound off: choked
}

void handle (Plugin& p, const clap_event_header* e, const clap_output_events* out)
{
    if (e->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
    const uint32_t time = std::min (e->time, p.lastFrame); // answers inside the block, even for an event stamped past it
    switch (e->type)
    {
        case CLAP_EVENT_PARAM_VALUE:
        {
            const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
            const int index = paramIndex (v->param_id);
            if (index < 0) break;
            const auto& info = paramAt ((uint32_t) index);
            const float value = clampParam (info, (float) v->value);
            const float before = p.applied[index];
#if MACHINE_SP16
            const auto seq = p.automationSeq.load (std::memory_order_relaxed);
            p.automationSeq.store (seq + 1, std::memory_order_relaxed);
            std::atomic_thread_fence (std::memory_order_release);
#endif
            store (p, info.id, value, true);
            const bool selector = info.text == Text::machine || info.text == Text::kitMachine;
            const bool reset = selector && newMachine (p, info.id, before, value, true);
#if MACHINE_SP16
            p.automationSeq.store (seq + 2, std::memory_order_release);
            if (selector) askNames (p);
#endif
            if (reset) tellDefaults (p, info.id, time, out);
            // A later host edit supersedes a default we already sent.
            else if (p.resetThisBlock && dataOf (info.id) >= 0) tell (p, out, time, index);
            break;
        }
        case CLAP_EVENT_NOTE_ON:
#if MACHINE_SP16
        case CLAP_EVENT_NOTE_OFF:
        case CLAP_EVENT_NOTE_CHOKE:
        {
            const auto& n = *reinterpret_cast<const clap_event_note*> (e);
            if (n.port_index > 0 || n.key >= 128) break;
            const NoteAddress note {n.note_id, n.channel};
            if (e->type == CLAP_EVENT_NOTE_ON)
            {
                // Velocity zero is a valid CLAP strike. MIDI handles it separately.
                if (n.key >= 0) p.engine.noteOn (n.key, (float) n.velocity, note);
            }
            else if (e->type == CLAP_EVENT_NOTE_CHOKE) p.engine.chokeKey (n.key, note);
            else if (n.key == -1 && n.note_id == -1 && n.channel == -1 && n.port_index == -1)
                p.engine.releaseAllNotes(); // Stop or scene change releases pedal-held notes too.
            else p.engine.noteOff (n.key, note);
            break;
        }
#else
        {
            const auto* n = reinterpret_cast<const clap_event_note*> (e);
            if (n->key >= 0 && n->key < 128)
            {
                if (n->velocity > 0.0) p.engine.noteOn (n->key, (float) n->velocity, n->note_id);
                else p.engine.noteOff (n->key, n->note_id); // a velocity-0 on is its own note's off, id and all
            }
            break;
        }
        // An off or a choke with a note id (a host that gives them) is that note's alone; -1 (Melodee's) any of the key's.
        case CLAP_EVENT_NOTE_OFF:
        {
            const auto* n = reinterpret_cast<const clap_event_note*> (e);
            if (n->key >= 0 && n->key < 128) p.engine.noteOff (n->key, n->note_id);
            else if (n->key < 0) for (int k = 0; k < 128; ++k) p.engine.noteOff (k, n->note_id);
            break;
        }
        case CLAP_EVENT_NOTE_CHOKE:
        {
            const auto* n = reinterpret_cast<const clap_event_note*> (e);
            p.engine.chokeKey (n->key, n->note_id);
            break;
        }
#endif
        case CLAP_EVENT_MIDI: midi (p, reinterpret_cast<const clap_event_midi*> (e)->data); break;
        default: break;
    }
}

// Keep the full parameter snapshot off the audio stack when there
// are no pending edits. A concurrent main-thread write retries next block.
[[gnu::noinline]] void applyMain (Plugin& p)
{
    const uint32_t seq = p.mainSeq.load (std::memory_order_acquire);
    float set[paramCount];
    for (uint32_t i = 0; i < paramCount; ++i) set[i] = p.values[i].load (std::memory_order_relaxed);
    const uint32_t loads = p.loads.load (std::memory_order_relaxed);
    std::atomic_thread_fence (std::memory_order_acquire);
    if ((seq & 1) != 0 || p.mainSeq.load (std::memory_order_relaxed) != seq)
        p.mainChanged.store (true, std::memory_order_relaxed);
    else
    {
        const int machineRow = paramIndex (ParamId::machine);
        bool moved = false;
        for (int pass = 0; pass < 2; ++pass)
            for (uint32_t i = 0; i < paramCount; ++i)
            {
                if ((pass == 0) != ((int) i == machineRow)) continue;
                if (set[i] != p.applied[i]) p.applied[i] = set[i], p.engine.set (paramAt (i).id, set[i]), moved = true;
            }
        if (moved && loads != p.loadsTaken) p.engine.crossOver();
        p.loadsTaken = loads;
    }
}

[[gnu::noinline]] void takeMain (Plugin& p)
{
    // Values the main thread changed (a state or preset loaded, a flush, the page's edit): taken as one set, the
    // machine first. A set still being written waits for the next block.
    if (p.mainChanged.exchange (false, std::memory_order_acq_rel)) applyMain (p);
}

void paramsFlush (const clap_plugin* plugin, const clap_input_events* in, const clap_output_events* out)
{
    auto& p = of (plugin);
    const uint32_t count = in != nullptr ? in->size (in) : 0;
#if MACHINE_SP16
    // Flush runs on the audio thread while active. It must not act as a second
    // writer of mainSeq, or race the page or a load through an even count.
    takeMain (p);
    p.resetThisBlock = false;
    p.lastFrame = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* e = in->get (in, i);
        if (e->type == CLAP_EVENT_PARAM_VALUE) handle (p, e, out);
    }
    sendPanel (p, out, 0);
    if (count) redraw (p);
#else
    bool reset = false;
    beginMain (p);
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* e = in->get (in, i);
        if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE) continue;
        const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
        const int index = paramIndex (v->param_id);
        if (index < 0) continue;
        const auto& info = paramAt ((uint32_t) index);
        const float value = clampParam (info, (float) v->value);
        const float before = p.values[index].load (std::memory_order_relaxed);
        store (p, info.id, value, false);
        if (info.text == Text::machine || info.text == Text::kitMachine)
        {
            if (newMachine (p, info.id, before, value, false)) tellDefaults (p, info.id, 0, out);
            reset |= (int) before != (int) value;
        }
        else if (reset && dataOf (info.id) >= 0) tell (p, out, 0, index); // as handle() does
    }
    endMain (p);
#endif
    tellUnreported (p, out, 0); // after the host's own values, which the current ones already hold
    askToReport (p, out == nullptr);
}

const clap_plugin_params paramsExtension { paramsCount, paramsInfo, paramsValue, paramsToText, paramsFromText, paramsFlush };

#if MACHINE_SCREEN || MACHINE_SP16
// Both panels build the same rows and voice diagrams on the main thread. The SP-16 arranges
// rows in touch groups and reports edits through CLAP. The MPC uses a cursor and three knobs.
constexpr uint32_t slotRowId = 0xffffff00u; // KIT's SLOT row: which slot the page shows, not a parameter

void addRow (Plugin& p, uint32_t id, ui::Group group, ui::Role role, uint8_t data, const char* name, uint16_t steps, bool bipolar,
             float initial, uint8_t machineKind, uint8_t slotKind)
{
    auto& m = p.model;
    const int index = paramIndex (id);
    if (index < 0 || m.rowCount >= ui::maxRows) return;
    const Param& par = paramAt ((uint32_t) index);
    const float v = p.values[index].load (std::memory_order_relaxed), span = par.max - par.min;
    auto& row = m.rows[m.rowCount++];
    row = {};
    row.id = id;
    row.group = group;
    row.role = role;
    row.data = data;
    std::snprintf (row.name, sizeof (row.name), "%s", name);
    formatParam (par, v, machineKind, slotKind, row.text, sizeof (row.text));
    row.value = span > 0.0f ? (v - par.min) / span : 0.0f;
    row.initial = span > 0.0f ? (initial - par.min) / span : 0.0f;
    row.bipolar = bipolar;
    row.steps = steps;
}

void addShared (Plugin& p, ui::Group group, ui::Role role, uint32_t id, uint8_t machineKind)
{
    const Param& par = paramAt ((uint32_t) paramIndex (id));
    addRow (p, id, group, role, 255, par.screen, par.kind == ParamKind::choice ? (uint16_t) (par.max - par.min + 1.0f) : 0, par.min < 0.0f,
            par.def, machineKind, bd);
}

// Data A-K a machine uses, as rows (`slot` -1 the main machine's).
void addData (Plugin& p, uint8_t kind, int slot, ui::Group group, uint8_t machineKind)
{
    // Data I is not V1's: FM DRUM's FDBK, ORGAN's PERC, and FM TONE's RATIO B2 (V1 has one ratio for both Bs).
    const float engine = p.values[paramIndex (slot >= 0 ? kitDataId ((uint32_t) slot, 9) : dataId (9))].load (std::memory_order_relaxed);
    const bool first = (kind == fmTone || kind == efm || kind == organ) && dataValue (dataSpec (kind, 9), engine) < 1.0f;
    const bool oneB = first && kind == fmTone;
    for (uint32_t k = 0; k < dataCount; ++k)
    {
        const DataSpec& d = dataSpec (kind, k);
        if (! d.used()) continue;
        const uint32_t id = slot >= 0 ? kitDataId ((uint32_t) slot, k) : dataId (k);
        addRow (p, id, group, ui::Role::Data, (uint8_t) k, oneB && k == 3 ? "RATIO B" : d.name, d.steps, d.bipolar() || d.unit == Unit::semis, d.def, machineKind, kind);
        if (first && k == 8) std::snprintf (p.model.rows[p.model.rowCount - 1].text, sizeof (ui::Row::text), "-");
    }
}

void fillModel (Plugin& p)
{
    using namespace ParamId;
    auto& m = p.model;
    m.rowCount = 0;
    const uint8_t kind = machineOf (p);
    m.machine = kind;
#if MACHINE_SCREEN
    followPads (p);
#endif
    m.kitSlot = (uint8_t) p.slotPicked;
    for (uint32_t s = 0; s < kitSlots; ++s) m.kitMachines[s] = slotMachineOf (p, s);
    for (uint32_t i = 0; i < 8; ++i) m.voices[i] = p.engine.meter (i);
#if MACHINE_SP16
    const auto start = p.panel.next.load (std::memory_order_acquire);
#else
    constexpr unsigned start = 0;
#endif
    for (uint32_t i = 0; i < 128; ++i) m.scope[i] = p.scope[(i + start) & 127].load (std::memory_order_relaxed);

    addRow (p, ParamId::machine, ui::Group::Machine, ui::Role::Machine, 255, "MACHINE", kindCount, false, 0.0f, kind, bd);
    if (kind == kit)
    {
        const uint32_t s = (uint32_t) p.slotPicked;
        // Automation can switch the slot while rows are being built. Keep
        // the choice grid, row type and slot heading on the same snapshot.
        const uint8_t slotKind = m.kitMachines[s];
        if (m.rowCount < ui::maxRows)
        {
            auto& row = m.rows[m.rowCount++];
            row = {};
            row.id = slotRowId;
            row.group = ui::Group::Slot;
            row.role = ui::Role::KitSlot;
            row.data = 255;
            std::snprintf (row.name, sizeof (row.name), "SLOT");
            std::snprintf (row.text, sizeof (row.text), "%u", s + 1);
            row.value = (float) s / (float) (kitSlots - 1);
            row.steps = kitSlots;
        }
        addRow (p, kitId (s, kitMachine), ui::Group::Slot, ui::Role::KitMachine, 255, "MACH", slotKindCount, false,
                (float) slotIndexOf (kitDefaultMachines[s]), kind, slotKind);
        addData (p, slotKind, (int) s, ui::Group::Slot, kind);
        addRow (p, kitId (s, kitLevel), ui::Group::Slot, ui::Role::Level, 255, "LEVEL", 0, false, 0.8f, kind, slotKind);
        addRow (p, kitId (s, kitPan), ui::Group::Slot, ui::Role::Pan, 255, "PAN", 0, true, 0.0f, kind, slotKind);
    }
    else
        addData (p, kind, -1, ui::Group::Machine, kind);
    if (kind == fmTone)
    {
        addShared (p, ui::Group::Machine, ui::Role::FmPhase, fmB1Phase, kind);
        addShared (p, ui::Group::Machine, ui::Role::FmWidth, fmWidth, kind);
        const ui::Role roles[4] = { ui::Role::FmAttack, ui::Role::FmDecay, ui::Role::FmEnd, ui::Role::FmLevel };
        for (uint32_t k = 0; k < 8; ++k)
        {
            const Param& par = paramAt ((uint32_t) paramIndex (fmAAttack + k));
            addRow (p, fmAAttack + k, ui::Group::FmEnv, roles[k % 4], (uint8_t) (k / 4), par.screen, 0, false, par.def, kind, bd);
        }
        for (uint32_t k = 0; k < 2; ++k)
        {
            const Param& mode = paramAt ((uint32_t) paramIndex (fmAMode + k));
            addRow (p, mode.id, ui::Group::FmEnv, ui::Role::FmMode, (uint8_t) k, mode.screen, 2, false, mode.def, kind, bd);
        }
        addShared (p, ui::Group::FmEnv, ui::Role::FmReleaseMix, fmReleaseMix, kind);
        addShared (p, ui::Group::FmEnv, ui::Role::FmFocus, fmFocus, kind);
    }
    addShared (p, ui::Group::Filter, ui::Role::FilterFreq, filterFreq, kind);
    addShared (p, ui::Group::Filter, ui::Role::FilterReso, filterReso, kind);
    addShared (p, ui::Group::Filter, ui::Role::FilterType, filterType, kind);
    addShared (p, ui::Group::Filter, ui::Role::FilterEnv, filterEnv, kind);
    addShared (p, ui::Group::Filter, ui::Role::FilterAttack, filterAttack, kind);
    addShared (p, ui::Group::Filter, ui::Role::FilterDecay, filterDecay, kind);
    addShared (p, ui::Group::Amp, ui::Role::AmpAttack, ampAttack, kind);
    addShared (p, ui::Group::Amp, ui::Role::AmpHold, ampHold, kind);
    addShared (p, ui::Group::Amp, ui::Role::AmpDecay, ampDecay, kind);
    addShared (p, ui::Group::Amp, ui::Role::AmpRelease, ampRelease, kind);
    addShared (p, ui::Group::Amp, ui::Role::AmpDrive, ampDrive, kind);
    addShared (p, ui::Group::Amp, ui::Role::Volume, volume, kind);
    if (kind == fmTone) addShared (p, ui::Group::Amp, ui::Role::FmAir, fmAir, kind);
    addShared (p, ui::Group::Lfo, ui::Role::LfoSpeed, lfoSpeed, kind);
    addShared (p, ui::Group::Lfo, ui::Role::LfoDepth, lfoDepth, kind);
    addShared (p, ui::Group::Lfo, ui::Role::LfoWave, lfoWave, kind);
    addShared (p, ui::Group::Lfo, ui::Role::LfoDest, lfoDest, kind);
    if (kind == fmTone)
    {
        addShared (p, ui::Group::Lfo, ui::Role::FmSweep, fmMixSweep, kind);
        addShared (p, ui::Group::Lfo, ui::Role::FmTime, fmSweepTime, kind);
        addShared (p, ui::Group::Lfo, ui::Role::FmDrop, fmDrop, kind);
        addShared (p, ui::Group::Lfo, ui::Role::FmDropTime, fmDropTime, kind);
        addShared (p, ui::Group::Lfo, ui::Role::FmAOffset, fmAOffset, kind);
        addShared (p, ui::Group::Lfo, ui::Role::FmChorus, fmChorus, kind);
        addShared (p, ui::Group::Lfo, ui::Role::FmChorusRate, fmChorusRate, kind);
        addShared (p, ui::Group::Lfo, ui::Role::FmChorusDepth, fmChorusDepth, kind);
    }
}

#endif
#if MACHINE_SP16
#include "sp16_panel.h"
#elif MACHINE_SCREEN
// An edit from the page: a value (0..1 of its range), or SLOT.
void applyEdit (Plugin& p, const ui::Edit& e)
{
    if (e.id == slotRowId)
    {
        p.slotPicked = std::min<int> ((int) kitSlots - 1, std::max (0, (int) std::lround (e.value * (float) (kitSlots - 1))));
        p.lights.ask (p.host);
        return;
    }
    const int index = paramIndex (e.id);
    if (index < 0) return;
    const Param& par = paramAt ((uint32_t) index);
    const float value = clampParam (par, par.min + std::min (1.0f, std::max (0.0f, e.value)) * (par.max - par.min));
    const float before = p.values[index].load (std::memory_order_relaxed);
    store (p, e.id, value, false);
    if (par.text == Text::machine || par.text == Text::kitMachine) newMachine (p, e.id, before, value, false);
}

bool screenDraw (const void* plugin, const melodee_screen_frame_t* c)
{
    if (!plugin || !c || !c->pixels || c->area != MELODEE_SCREEN_PAGE
        || c->width != ui::width || c->height != ui::height || c->stride < c->width || c->stride > INT32_MAX)
        return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    fillModel (p);
    ui::Host h {};
    h.nowMs = c->time_ms;
    h.accent = 0xff000000u | c->colour;
    for (int k = 0; k < 3; ++k) h.pot[k] = c->pots[k], h.engaged[k] = c->pots_live[k];
    h.shift = c->shift;
    h.playing = c->playing;
    const bool drew = p.screen.paint (p.model, h, c->pixels, (int) c->stride, c->redraw_all);
    const bool moving = p.screen.animating (p.model, h);
    p.animating.store (moving, std::memory_order_relaxed);
    // Still moving (the machine's sweep, the cursor's glide): the next paint asked for from here. The audio side
    // asks too while it sounds, but a silent instrument is not processed at all in Melodee (its idle gate).
    if (moving && p.screenHost != nullptr) p.screenHost->redraw (p.host, 0);
    return drew;
}

bool screenInput (const void* plugin, const melodee_screen_input_t* in)
{
    if (!plugin || !in || in->kind > MELODEE_SCREEN_STEP) return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    fillModel (p);
    ui::Edit edits[4];
    int count = 0;
    const bool used = p.screen.input (p.model, (ui::Key) in->kind, in->value, in->shift, edits, count);
    beginMain (p);
    for (int i = 0; i < std::min (count, 4); ++i) applyEdit (p, edits[i]);
    endMain (p);
    if (count > 0)
    {
        // The host reads the new values again, and a sleeping plug-in is woken to take them: in Melodee an
        // instrument that is not sounding is not processed at all, so without this a stopped player's edit
        // would wait for some unrelated wake-up (and the host could not record it).
        if (const auto* hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS)))
        {
            if (hostParams->rescan != nullptr) hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_TEXT);
            if (hostParams->request_flush != nullptr) hostParams->request_flush (p.host);
        }
        if (p.host->request_process != nullptr) p.host->request_process (p.host);
    }
    p.animating.store (true, std::memory_order_relaxed);
    if (used && p.screenHost) p.screenHost->redraw (p.host, count > 0 ? MELODEE_SCREEN_RUN : 0);
    return used;
}

void screenControls (const void* plugin, uint32_t ids[3])
{
    if (!plugin || !ids) return;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    fillModel (p);
    p.screen.knobs (p.model, ids);
    for (int k = 0; k < 3; ++k)
        if (ids[k] == slotRowId) ids[k] = MELODEE_SCREEN_NO_CONTROL;
}

const melodee_screen_t screenExtension { screenDraw, screenInput, screenControls };
#endif


// State: "MACH", a version, the number of values, then (id, value) pairs; unknown ids are skipped and missing ones
// keep their defaults, so a state saved by another version still loads.
constexpr char stateTag[4] = { 'M', 'A', 'C', 'H' };
constexpr uint32_t stateVersion = 1;
// Not a parameter: the machine KIT was entered from, saved after the parameters (a loader that doesn't know the id
// skips it).
constexpr uint32_t beforeKitId = 0x10000;

bool writeAll (const clap_ostream* s, const void* data, uint64_t size)
{
    const auto* at = static_cast<const uint8_t*> (data);
    while (size > 0)
    {
        const int64_t n = s->write (s, at, size);
        if (n <= 0) return false;
        at += n;
        size -= (uint64_t) n;
    }
    return true;
}

bool readAll (const clap_istream* s, void* data, uint64_t size)
{
    auto* at = static_cast<uint8_t*> (data);
    while (size > 0)
    {
        const int64_t n = s->read (s, at, size);
        if (n <= 0) return false;
        at += n;
        size -= (uint64_t) n;
    }
    return true;
}

#if MACHINE_SCREEN
// [main thread] KIT: each pad lights in its slot's machine's colour, the slot the page shows bright, and pads 9-16
// repeat 1-8 as they play. Any other machine plays by key: the host's own lights.
void lightPads (Plugin& p)
{
    if (! p.lights.table) return;
    if (machineOf (p) != kit) { p.lights.leave (p.host); return; }
    followPads (p);
    // In slotKinds' order: BD, SD, CP, HH, CY/CB, EFM DRUM, GND, MODAL, PLUCK, VOX, PULSAR, KICK.
    static constexpr uint32_t colour[slotKindCount] = { 0xff3010, 0xffa000, 0xff30a0, 0x00c0ff, 0x00ffa0, 0xa040ff,
                                                        0x3060ff, 0x80ff20, 0xff7010, 0xff60ff, 0x20ff50, 0xff1010 };
    uint32_t colours[16];
    for (uint32_t i = 0; i < 16; ++i)
    {
        const uint32_t slot = i % kitSlots;
        colours[i] = PadLights::dim (colour[slotIndexOf (slotMachineOf (p, slot))], (int) slot == p.slotPicked ? 100 : 30);
    }
    p.lights.show (p.host, colours);
}
#endif

// A new picture wanted on Melodee's screen (a state or preset loaded: the page and K1-K3 change with it).
void askPaint (Plugin& p)
{
#if MACHINE_SCREEN
    if (p.screenHost != nullptr) p.screenHost->redraw (p.host, 0);
#elif MACHINE_SP16
    redraw (p);
#else
    (void) p;
#endif
}

// Every value at once, from the main thread (a state or a preset loaded), and the machine KIT was entered from
// (kindCount: unknown). The machine first, so the engine never resets what comes with it.
void setAll (Plugin& p, const float* values, uint8_t before)
{
    beginMain (p);
    p.loads.fetch_add (1, std::memory_order_relaxed);
    auto publish = [&] {
        p.beforeKit.store (before, std::memory_order_relaxed);
        for (uint32_t i = 0; i < paramCount; ++i) p.values[i].store (values[i], std::memory_order_relaxed);
    };
#if MACHINE_SP16
    const bool finish = cancelPanel (p);
    writePanelValues (p, publish);
#else
    publish();
#endif
    endMain (p);
    if (! p.active) // not processing: the engine takes them now; otherwise at the next block
        for (uint32_t i = 0; i < paramCount; ++i) p.applied[i] = values[i], p.engine.set (paramAt (i).id, values[i]);
#if MACHINE_SP16
    askNames (p);
    if (finish) wakePanel (p);
#elif MACHINE_SCREEN
    lightPads (p);
#endif
}

bool stateSave (const clap_plugin* plugin, const clap_ostream* stream)
{
    auto& p = of (plugin);
    const uint32_t header[2] = { stateVersion, paramCount + 1 };
    // Take the complete snapshot before the first stream callback. A slow
    // write can span many blocks and several changes of engine.
    float values[paramCount];
    uint8_t prior;
#if MACHINE_SP16
    for (unsigned attempt = 0; ; ++attempt)
    {
        if (attempt == 64) return false;
        const auto seq = p.automationSeq.load (std::memory_order_acquire);
        if (seq & 1) { std::this_thread::yield(); continue; }
#endif
        for (uint32_t i = 0; i < paramCount; ++i) values[i] = p.values[i].load (std::memory_order_relaxed);
        prior = p.beforeKit.load (std::memory_order_relaxed);
#if MACHINE_SP16
        std::atomic_thread_fence (std::memory_order_acquire);
        if (seq == p.automationSeq.load (std::memory_order_relaxed)) break;
    }
#endif
    if (! writeAll (stream, stateTag, 4) || ! writeAll (stream, header, sizeof (header))) return false;
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const struct { uint32_t id; float value; } pair { paramAt (i).id, values[i] };
        if (! writeAll (stream, &pair, sizeof (pair))) return false;
    }
    const struct { uint32_t id; float value; } before { beforeKitId, (float) prior };
    return writeAll (stream, &before, sizeof (before));
}

bool stateLoad (const clap_plugin* plugin, const clap_istream* stream)
{
    auto& p = of (plugin);
    char tag[4] = {};
    uint32_t header[2] = {};
    if (! readAll (stream, tag, 4) || std::memcmp (tag, stateTag, 4) != 0 || ! readAll (stream, header, sizeof (header)) || header[0] == 0
        || header[0] > stateVersion || header[1] > 4096) // a newer version's state refused whole, not half-read
        return false;
    float loaded[paramCount];
    for (uint32_t i = 0; i < paramCount; ++i) loaded[i] = paramAt (i).def;
    float &ratioB2 = loaded[paramIndex (ParamId::dataI)], &engine = loaded[paramIndex (ParamId::dataJ)];
    ratioB2 = engine = 0.0f;
    uint8_t before = kindCount;
    bool engines = false;
    for (uint32_t i = 0; i < header[1]; ++i)
    {
        struct { uint32_t id; float value; } pair {};
        if (! readAll (stream, &pair, sizeof (pair))) return false;
        if (pair.id == beforeKitId)
        {
            if (pair.value >= 0.0f && pair.value < (float) kindCount && (uint8_t) pair.value != kit) before = (uint8_t) pair.value;
            continue;
        }
        engines = engines || pair.id == ParamId::dataK;
        const int index = paramIndex (pair.id);
        if (index >= 0) loaded[index] = clampParam (paramAt ((uint32_t) index), pair.value);
    }
    const auto kind = (uint8_t) loaded[paramIndex (ParamId::machine)];
    // From before any machine had an ENGINE: Data I and J meant something to RESO KICK alone, and a host may have left
    // anything in the others'. They play their first engine. (So do 0.2.5's and 0.2.6's, never released: they had some
    // ENGINEs, but nothing in them says so.)
    if (! engines)
    {
        if ((kind == kit ? before : kind) != kick) ratioB2 = engine = 0.0f;
        for (uint32_t slot = 0; slot < kitSlots; ++slot)
            if (slotKinds[(int) loaded[paramIndex (kitId (slot, ParamId::kitMachine))]] != kick)
                loaded[paramIndex (kitDataId (slot, 8))] = loaded[paramIndex (kitDataId (slot, 9))] = 0.0f;
    }
    // FM TONE from then: its RATIO B2, not heard on the first engine, takes RATIO B1's place, so a change to the second
    // starts from the same ratios.
    if (! engines && (kind == kit ? before : kind) == fmTone) ratioB2 = loaded[paramIndex (ParamId::dataD)];
    setAll (p, loaded, before);
#if MACHINE_SP16
    if (p.hostParams && p.hostParams->rescan)
        p.hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_TEXT);
#endif
    askPaint (p);
    return true;
}

const clap_plugin_state stateExtension { stateSave, stateLoad };

// Presets (presets.h): inside the plug-in, listed by the preset-discovery factory below and loaded by their key.
bool presetFromLocation (const clap_plugin* plugin, uint32_t kind, const char*, const char* key)
{
    auto& p = of (plugin);
    const Preset* preset = kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN ? findPreset (key) : nullptr;
    const auto* hostPresets = static_cast<const clap_host_preset_load*> (p.host->get_extension (p.host, CLAP_EXT_PRESET_LOAD));
    if (preset == nullptr)
    {
        if (hostPresets != nullptr && hostPresets->on_error != nullptr) hostPresets->on_error (p.host, kind, nullptr, key, 0, "no such preset");
        return false;
    }
    float values[paramCount];
    presetValuesOf (*preset, values);
    setAll (p, values, kindCount);
    askPaint (p);
    if (const auto* hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS)))
        if (hostParams->rescan != nullptr) hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES | CLAP_PARAM_RESCAN_TEXT);
    if (hostPresets != nullptr && hostPresets->loaded != nullptr) hostPresets->loaded (p.host, kind, nullptr, key);
    return true;
}

const clap_plugin_preset_load presetExtension { presetFromLocation };

// Ports: no audio in, one stereo out (KIT pans its slots), one note input.
uint32_t audioCount (const clap_plugin*, bool input) { return input ? 0 : 1; }
bool audioGet (const clap_plugin*, uint32_t index, bool input, clap_audio_port_info* info)
{
    if (input || index != 0) return false;
    *info = {};
    info->id = 0;
    std::snprintf (info->name, sizeof (info->name), "Out");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
const clap_plugin_audio_ports audioExtension { audioCount, audioGet };

uint32_t noteCount (const clap_plugin*, bool input) { return input ? 1 : 0; }
bool noteGet (const clap_plugin*, uint32_t index, bool input, clap_note_port_info* info)
{
    if (! input || index != 0) return false;
    *info = {};
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf (info->name, sizeof (info->name), "Notes");
    return true;
}
const clap_plugin_note_ports noteExtension { noteCount, noteGet };

// The plug-in -------------------------------------------------------------------------------------------------

bool pluginInit (const clap_plugin* plugin)
{
    auto& p = of (plugin);
#if ! MACHINE_SP16
    (void) padsJson();
#endif
    p.hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS));
#if MACHINE_SCREEN
    p.screenHost = static_cast<const melodee_screen_host_t*> (screenHostOf (p.host));
    p.lights.find (p.host);
#elif MACHINE_SP16
    initPanel (p);
#endif
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        p.values[i].store (paramAt (i).def, std::memory_order_relaxed);
        p.applied[i] = paramAt (i).def;
        p.engine.set (paramAt (i).id, paramAt (i).def);
    }
#if MACHINE_SP16
    p.namesTold = padNames (p);
#endif
    return true;
}

void pluginDestroy (const clap_plugin* plugin)
{
    auto* p = &of (plugin);
    p->~Plugin();
    ::operator delete (p, std::align_val_t (64));
}

bool pluginActivate (const clap_plugin* plugin, double rate, uint32_t, uint32_t maxFrames)
{
    auto& p = of (plugin);
    // Keep the rate positive in float and bound all 16 PLUCK strings to
    // 8 MiB plus padding before computing their power-of-two length.
    if (!(rate >= 8000.0 && rate <= 768000.0)) return false;
    p.engine.prepare (rate, maxFrames);
#if MACHINE_SP16
    clearScope (p);
#endif
    p.active = true;
    return true;
}

void pluginDeactivate (const clap_plugin* plugin) { of (plugin).active = false; }
bool pluginStart (const clap_plugin*) { return true; }
void pluginStop (const clap_plugin*) {}
void pluginReset (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    p.engine.reset();
#if MACHINE_SP16
    clearScope (p);
    redraw (p);
#endif
}

// Denormals: flushed to zero for the block (filters and envelopes decay into them), the FPU as it was after.
struct FlushDenormals
{
#if defined(__aarch64__)
    uint64_t saved;
    FlushDenormals() { asm volatile ("mrs %0, fpcr" : "=r"(saved)); asm volatile ("msr fpcr, %0" ::"r"(saved | (1ull << 24))); }
    ~FlushDenormals() { asm volatile ("msr fpcr, %0" ::"r"(saved)); }
#elif defined(__arm__) && defined(__VFP_FP__)
    uint32_t saved;
    FlushDenormals() { asm volatile ("vmrs %0, fpscr" : "=r"(saved)); asm volatile ("vmsr fpscr, %0" ::"r"(saved | (1u << 24))); }
    ~FlushDenormals() { asm volatile ("vmsr fpscr, %0" ::"r"(saved)); }
#elif defined(__SSE__)
    unsigned saved;
    FlushDenormals() { saved = __builtin_ia32_stmxcsr(); __builtin_ia32_ldmxcsr (saved | 0x8040); }
    ~FlushDenormals() { __builtin_ia32_ldmxcsr (saved); }
#endif
};

#if MACHINE_SP16
// Batch only adjacent FM releases at the same sample. Stop at wildcard
// keys and all other events so retriggers and pedal changes stay ordered.
static uint32_t fmOffRun (Engine& engine, const clap_input_events* in, uint32_t next, uint32_t count,
                          const clap_event_header* first)
{
    if (engine.machineKind() != fmTone) return next;
    Engine::NoteOff notes[voiceCount];
    uint32_t used = 0;
    const auto* e = first;
    for (;;)
    {
        const auto& note = *reinterpret_cast<const clap_event_note*> (e);
        if (note.port_index != 0 || (unsigned) note.key >= 128) break;
        notes[used++] = { note.note_id, note.channel, note.key };
        if (++next == count || used == voiceCount) break;
        e = in->get (in, next);
        if (e->time != first->time || e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_NOTE_OFF) break;
    }
    if (used) engine.fmNoteOffs (notes, used);
    return next;
}
#endif

static bool isMixEdit (const clap_event_header* e)
{
    if (e->type != CLAP_EVENT_PARAM_VALUE) return false;
    const auto id = reinterpret_cast<const clap_event_param_value*> (e)->param_id;
#if defined(__ARM_NEON) && ! defined(__aarch64__)
    return id == ParamId::volume || id == ParamId::filterFreq;
#else
    return id == ParamId::volume;
#endif
}

static bool isNoteOff (const clap_event_header* e)
{
    if (e->type != CLAP_EVENT_MIDI) return e->type == CLAP_EVENT_NOTE_OFF;
    const auto* data = reinterpret_cast<const clap_event_midi*> (e)->data;
    return (data[0] & 0xf0) == 0x80 || ((data[0] & 0xf0) == 0x90 && data[2] == 0);
}

clap_process_status pluginProcess (const clap_plugin* plugin, const clap_process* process)
{
    auto& p = of (plugin);
    FlushDenormals flush;
    const uint32_t frames = process->frames_count;
    if (process->audio_outputs_count < 1 || process->audio_outputs == nullptr || process->audio_outputs[0].channel_count < 1
        || process->audio_outputs[0].data32 == nullptr || process->audio_outputs[0].data32[0] == nullptr
        || (process->audio_outputs[0].channel_count > 1 && process->audio_outputs[0].data32[1] == nullptr))
        return CLAP_PROCESS_ERROR;
    float* left = process->audio_outputs[0].data32[0];
    float* right = process->audio_outputs[0].channel_count > 1 ? process->audio_outputs[0].data32[1] : nullptr;
#if MACHINE_SP16 && defined(__arm__) && defined(__VFP_FP__)
    p.engine.setRounding (flush.saved & (3u << 22));
#endif
    p.engine.beginBlock();

    p.resetThisBlock = false;
    p.lastFrame = frames > 0 ? frames - 1 : 0;
    takeMain (p);

    const auto* in = process->in_events;
    const uint32_t count = in != nullptr ? in->size (in) : 0;
    // Whether anything but the host's transport came in (Melodee sends that every block, playing or not).
    bool heard = false;
    auto take = [&] (const clap_event_header* e) {
        heard |= ! (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_TRANSPORT);
        handle (p, e, process->out_events);
    };
    uint32_t next = 0, done = 0;
    while (done < frames)
    {
        while (next < count)
        {
            const auto* e = in->get (in, next);
            if (e->time > done) break;
#if MACHINE_SP16
            if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_NOTE_OFF && next + 1 < count)
            {
                const uint32_t end = fmOffRun (p.engine, in, next, count, e);
                if (end != next)
                {
                    heard = true;
                    next = end;
                    continue;
                }
            }
#endif
            take (e);
            ++next;
        }
        uint32_t until = frames;
        if (next < count) until = std::min<uint32_t> (frames, std::max<uint32_t> (in->get (in, next)->time, done + 1));
        // Look only as far as the next control tick. Apply every event at its
        // original time, including multiple changes on the same frame.
        uint32_t fmFrames = 0;
        if (until < frames)
        {
#if defined(__ARM_NEON) && ! defined(__aarch64__)
            until = done + p.engine.mixLimit (until - done);
#endif
            const uint32_t step = p.engine.fmWindow();
            const uint32_t limit = done + std::min (step, frames - done);
#if defined(__ARM_NEON) && ! defined(__aarch64__)
            // If a release or mix edit falls in a later complete step, end
            // this render at its start. The next iteration can then cache
            // that step with the usual gate, rounding and event checks.
            if (step && until > limit)
            {
                const uint32_t offset = (until - limit) % sub;
                if (offset && frames - until >= sub - offset)
                {
                    const auto* e = in->get (in, next);
                    if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && (isNoteOff (e) || isMixEdit (e))) until -= offset;
                }
            }
#endif
            if (until < limit)
            {
                uint32_t end = limit, last = until;
                bool triggersOnly = false;
                for (uint32_t k = next; k < count; ++k)
                {
                    const auto* e = in->get (in, k);
                    if (e->time >= limit) break;
                    if (e->time < last) { end = done; break; }
                    last = e->time;
                    if (e->space_id == CLAP_CORE_EVENT_SPACE_ID)
                    {
                        if (isMixEdit (e)) continue;
                        if (isNoteOff (e) && (triggersOnly || p.engine.fmTriggersOnly()))
                        {
                            triggersOnly = true;
                            continue;
                        }
                    }
                    end = e->time;
                    break;
                }
                fmFrames = end - done;
#if defined(__ARM_NEON) && ! defined(__aarch64__)
                if (fmFrames == sub && !triggersOnly) p.engine.cacheMix();
#endif
            }
        }
        p.engine.render (left + done, right ? right + done : nullptr, until - done, fmFrames);
        done = until;
    }
    for (; next < count; ++next) take (in->get (in, next)); // stamped past the block
#if MACHINE_SCREEN
    if (const uint32_t hits = p.engine.kitHits(); hits != p.hitsLit) p.hitsLit = hits, p.lights.ask (p.host);
    if (p.screenHost != nullptr)
    {
        // The page's scope: the last 128 frames. A paint asked for (about 30 a second at most) while something
        // moves, sounds, or came in.
        const uint32_t keep = std::min<uint32_t> (128, frames), shift = 128 - keep;
        for (uint32_t i = 0; i < shift; ++i) p.scope[i].store (p.scope[i + keep].load (std::memory_order_relaxed), std::memory_order_relaxed);
        for (uint32_t i = 0; i < keep; ++i) p.scope[shift + i].store (left[frames - keep + i], std::memory_order_relaxed);
        p.sincePaintAsk += frames;
        const bool moving = heard || p.engine.sounding() || p.animating.load (std::memory_order_relaxed);
        if (moving && p.sincePaintAsk * 30.0 >= p.engine.sampleRate())
        {
            p.sincePaintAsk = 0;
            p.screenHost->redraw (p.host, 0);
        }
    }
#elif MACHINE_SP16
    meterPanel (p, left, right, frames, heard);
    sendPanel (p, process->out_events, p.lastFrame);
#else
    (void) heard;
#endif
    tellUnreported (p, process->out_events, p.lastFrame); // after the block's own events, at its last frame
    askToReport (p, false);
    return p.engine.sounding() ? CLAP_PROCESS_CONTINUE : CLAP_PROCESS_CONTINUE_IF_NOT_QUIET;
}

const void* pluginExtension (const clap_plugin*, const char* id)
{
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &paramsExtension;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &stateExtension;
    if (std::strcmp (id, CLAP_EXT_AUDIO_PORTS) == 0) return &audioExtension;
    if (std::strcmp (id, CLAP_EXT_NOTE_PORTS) == 0) return &noteExtension;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0 || std::strcmp (id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0) return &presetExtension;
#if MACHINE_SCREEN
    // The Sample Plugin SDK's ID for the same table, for a host that knows only that one.
    if (std::strcmp (id, MELODEE_SCREEN_CLAP) == 0 || std::strcmp (id, SAMPLE_SCREEN_CLAP) == 0) return &screenExtension;
#elif MACHINE_SP16
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN) == 0) return &screen2;
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN_V1) == 0) return &screen1;
    if (std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS) == 0 || std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS_COMPAT) == 0)
        return &remotes;
    if (std::strcmp (id, CLAP_EXT_NOTE_NAME) == 0) return &noteNames;
#endif
    return nullptr;
}

void pluginMainThread (const clap_plugin* plugin)
{
#if MACHINE_SCREEN
    if (of (plugin).lights.take()) lightPads (of (plugin));
#else
    (void) plugin;
#endif
}

// Factory -----------------------------------------------------------------------------------------------------

uint32_t factoryCount (const clap_plugin_factory*) { return 1; }
const clap_plugin_descriptor* factoryDescriptor (const clap_plugin_factory*, uint32_t index) { return index == 0 ? &descriptor : nullptr; }

const clap_plugin* factoryCreate (const clap_plugin_factory*, const clap_host* host, const char* id)
{
    if (! clap_version_is_compatible (host->clap_version) || std::strcmp (id, descriptor.id) != 0) return nullptr;
    void* memory = ::operator new (sizeof (Plugin), std::align_val_t (64), std::nothrow);
    if (memory == nullptr) return nullptr;
    auto* p = new (memory) Plugin();
    p->host = host;
    p->clap = { &descriptor, p, pluginInit, pluginDestroy, pluginActivate, pluginDeactivate, pluginStart, pluginStop,
                pluginReset, pluginProcess, pluginExtension, pluginMainThread };
#if MACHINE_SP16
    p->clap.on_main_thread = tellNames;
#endif
    return &p->clap;
}

const clap_plugin_factory factory { factoryCount, factoryDescriptor, factoryCreate };

// Preset discovery: one provider, one location inside the plug-in, the presets of presets.h.
const clap_preset_discovery_provider_descriptor presetProviderDescriptor { CLAP_VERSION, "com.hdslave.machine.presets",
                                                                           "hdslave Machine presets", "hdslave" };

bool providerInit (const clap_preset_discovery_provider* provider)
{
    const auto* indexer = static_cast<const clap_preset_discovery_indexer*> (provider->provider_data);
    const clap_preset_discovery_location location { CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Factory",
                                                    CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr };
    return indexer->declare_location (indexer, &location);
}

void providerDestroy (const clap_preset_discovery_provider* provider) { delete provider; }

bool providerMetadata (const clap_preset_discovery_provider*, uint32_t kind, const char*, const clap_preset_discovery_metadata_receiver* r)
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN) return false;
    const clap_universal_plugin_id plugin { "clap", descriptor.id };
    for (const auto& preset : presetTable)
    {
        if (! r->begin_preset (r, preset.name, preset.key)) break;
        r->add_plugin_id (r, &plugin);
        r->set_flags (r, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
        r->add_creator (r, "hdslave");
    }
    return true;
}

const void* providerExtension (const clap_preset_discovery_provider*, const char*) { return nullptr; }

uint32_t presetFactoryCount (const clap_preset_discovery_factory*) { return 1; }
const clap_preset_discovery_provider_descriptor* presetFactoryDescriptor (const clap_preset_discovery_factory*, uint32_t index)
{
    return index == 0 ? &presetProviderDescriptor : nullptr;
}
const clap_preset_discovery_provider* presetFactoryCreate (const clap_preset_discovery_factory*, const clap_preset_discovery_indexer* indexer,
                                                           const char* id)
{
    if (indexer == nullptr || id == nullptr || std::strcmp (id, presetProviderDescriptor.id) != 0) return nullptr;
    return new (std::nothrow) clap_preset_discovery_provider { &presetProviderDescriptor, const_cast<clap_preset_discovery_indexer*> (indexer),
                                                               providerInit, providerDestroy, providerMetadata, providerExtension };
}

const clap_preset_discovery_factory presetFactory { presetFactoryCount, presetFactoryDescriptor, presetFactoryCreate };

bool entryInit (const char*) { return true; }
void entryDeinit() {}
const void* entryFactory (const char* id)
{
    if (std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0) return &factory;
    if (std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID) == 0 || std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == 0)
        return &presetFactory;
    return nullptr;
}
} // namespace
} // namespace machine

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry { CLAP_VERSION, machine::entryInit, machine::entryDeinit, machine::entryFactory };
