// Loads Machine.clap as a host does and checks it: description and ports, parameters and their text, state, presets,
// FM TONE (pitch, ratios, envelopes, every algorithm, polyphony, release, bend), every drum machine (it sounds, it ends,
// it ignores note-off, a new hit chokes the last), a new machine resetting its Data, KIT (its keys, pan, a closed hat
// choking an open one), the same output whatever the block size, and finite output at random and extreme settings.
// Writes demo renders as WAV files into the output folder.
//   host Machine.clap OUT_FOLDER
#include "wav.h"

#include <clap/clap.h>
#include "../src/melodee_screen.h"
#include "../src/sample_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <iterator>
#include <limits>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace
{
int failures = 0, checks = 0;
#define CHECK(c) do { ++checks; if (! (c)) { ++failures; std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

const clap_plugin_entry* entry = nullptr;
const clap_plugin_factory* factory = nullptr;

unsigned screenRuns = 0;
bool melodeeAsked = false; // the plug-in looked for Melodee's screen
int rescans = 0, presetsLoaded = 0, presetErrors = 0, processRequests = 0, flushRequests = 0;
int padCalls = 0;
bool mpcHost = false, padsLit = false; // a host with pad lights; the plug-in's are on
uint32_t padColours[16] {};
const void* hostExtension (const clap_host*, const char* id)
{
    static const sample_screen_host_2_t mpc { [] (const void*, uint32_t) {}, [] (const void*, uint32_t) {},
        [] (const void*, const uint32_t c[16]) { ++padCalls; padsLit = c != nullptr; if (c) std::copy_n (c, 16, padColours); } };
    if (mpcHost && std::strcmp (id, SAMPLE_SCREEN_CLAP_HOST_2) == 0) return &mpc;
    static const clap_host_log log { [] (const clap_host*, clap_log_severity s, const char* m) { std::printf ("  [plug-in log %d] %s\n", (int) s, m); } };
    static const clap_host_params params { [] (const clap_host*, clap_param_rescan_flags f) { rescans += (f & CLAP_PARAM_RESCAN_VALUES) != 0; },
                                           [] (const clap_host*, clap_id, clap_param_clear_flags) {}, [] (const clap_host*) { ++flushRequests; } };
    static const clap_host_preset_load presetLoad {
        [] (const clap_host*, uint32_t, const char*, const char*, int32_t, const char*) { ++presetErrors; },
        [] (const clap_host*, uint32_t, const char*, const char*) { ++presetsLoaded; },
    };
    static const melodee_screen_host_t screenHost { [] (const void*, uint32_t flags) { screenRuns += (flags & MELODEE_SCREEN_RUN) != 0; } };
    if (std::strcmp (id, MELODEE_SCREEN_CLAP_HOST) == 0) return melodeeAsked = true, &screenHost;
    if (std::strcmp (id, CLAP_EXT_LOG) == 0) return &log;
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &params;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0) return &presetLoad;
    return nullptr;
}

clap_host host { CLAP_VERSION, nullptr, "Machine test host", "tests", "", "1", hostExtension, [] (const clap_host*) {}, [] (const clap_host*) { ++processRequests; },
                 [] (const clap_host*) {} };

struct Events
{
    struct Any { union { clap_event_header header; clap_event_param_value param; clap_event_note note; clap_event_midi midi; }; };
    std::vector<Any> list;
    clap_input_events in { this, [] (const clap_input_events* e) { return (uint32_t) static_cast<const Events*> (e->ctx)->list.size(); },
                           [] (const clap_input_events* e, uint32_t i) { return &static_cast<const Events*> (e->ctx)->list[i].header; } };
    void param (uint32_t time, clap_id id, double value)
    {
        Any a {};
        a.param = { { sizeof (clap_event_param_value), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 }, id, nullptr, -1, -1, -1, -1, value };
        list.push_back (a);
    }
    void note (uint32_t time, uint16_t type, int16_t key, double velocity, int32_t noteId = -1)
    {
        Any a {};
        a.note = { { sizeof (clap_event_note), time, CLAP_CORE_EVENT_SPACE_ID, type, 0 }, noteId, 0, 0, key, velocity };
        list.push_back (a);
    }
    void midi (uint32_t time, uint8_t s, uint8_t d1, uint8_t d2)
    {
        Any a {};
        a.midi = { { sizeof (clap_event_midi), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 }, 0, { s, d1, d2 } };
        list.push_back (a);
    }
    void sort() { std::stable_sort (list.begin(), list.end(), [] (const Any& a, const Any& b) { return a.header.time < b.header.time; }); }
};

// The host's queue of output events: what it took, with each value's flags and frame. `refuse` makes it a full one.
struct OutEvents
{
    std::vector<std::pair<clap_id, double>> values;
    std::vector<uint32_t> flags, times;
    std::function<void()> onFirstValue;
    bool refuse = false;
    int refused = 0;
    clap_output_events out { this, [] (const clap_output_events* o, const clap_event_header* h) {
        auto* self = static_cast<OutEvents*> (o->ctx);
        if (self->refuse)
        {
            ++self->refused;
            return false;
        }
        if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE)
        {
            const auto* v = reinterpret_cast<const clap_event_param_value*> (h);
            self->values.push_back ({ v->param_id, v->value });
            self->flags.push_back (h->flags);
            self->times.push_back (h->time);
            if (self->values.size() == 1 && self->onFirstValue) self->onFirstValue();
        }
        return true;
    } };
};

// A note or a parameter at a frame of the whole render (a note's id -1: none, as Melodee sends).
struct At
{
    uint64_t frame;
    enum { on, off, param, midi, choke } kind;
    int key = 60;
    double value = 1.0;
    std::string name = {};
    uint8_t m[3] {};
    int32_t id = -1;
    int16_t channel = 0;
};

struct Instance
{
    const clap_plugin* plugin = nullptr;
    const clap_plugin_params* params = nullptr;
    const clap_plugin_state* state = nullptr;
    const clap_plugin_preset_load* presets = nullptr;
    std::map<std::string, clap_id> ids;
    double rate = 48000.0;
    clap_process_status last = CLAP_PROCESS_CONTINUE;

    explicit Instance (double sampleRate = 48000.0) : rate (sampleRate)
    {
        const auto* d = factory->get_plugin_descriptor (factory, 0);
        plugin = factory->create_plugin (factory, &host, d->id);
        CHECK (plugin != nullptr && plugin->init (plugin));
        params = static_cast<const clap_plugin_params*> (plugin->get_extension (plugin, CLAP_EXT_PARAMS));
        state = static_cast<const clap_plugin_state*> (plugin->get_extension (plugin, CLAP_EXT_STATE));
        presets = static_cast<const clap_plugin_preset_load*> (plugin->get_extension (plugin, CLAP_EXT_PRESET_LOAD));
        for (uint32_t i = 0; params && i < params->count (plugin); ++i)
        {
            clap_param_info info {};
            params->get_info (plugin, i, &info);
            ids[info.name] = info.id;
        }
        CHECK (plugin->activate (plugin, rate, 1, 4096));
        CHECK (plugin->start_processing (plugin));
    }
    ~Instance()
    {
        plugin->stop_processing (plugin);
        plugin->deactivate (plugin);
        plugin->destroy (plugin);
    }
    clap_id id (const std::string& name)
    {
        const auto it = ids.find (name);
        if (it == ids.end())
        {
            std::printf ("FAIL no parameter named \"%s\"\n", name.c_str());
            ++failures;
            return CLAP_INVALID_ID;
        }
        return it->second;
    }
    double value (const std::string& name)
    {
        double v = 0.0;
        params->get_value (plugin, id (name), &v);
        return v;
    }
    std::string text (const std::string& name, double v)
    {
        char t[64] = {};
        CHECK (params->value_to_text (plugin, id (name), v, t, sizeof (t)));
        return t;
    }
    std::string text (const std::string& name) { return text (name, value (name)); }
    bool loadPreset (const char* key) { return presets != nullptr && presets->from_location (plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key); }

    // Renders `seconds` in blocks of `block` with the timed events, into `left` and `right`.
    void render (double seconds, const std::vector<At>& events, std::vector<float>& left, std::vector<float>& right, uint32_t block = 128,
                 OutEvents* out = nullptr)
    {
        const uint64_t frames = (uint64_t) (seconds * rate);
        left.assign (frames, 0.0f);
        right.assign (frames, 0.0f);
        OutEvents ignored;
        for (uint64_t at = 0; at < frames; at += block)
        {
            const uint32_t n = (uint32_t) std::min<uint64_t> (block, frames - at);
            Events e;
            for (const auto& a : events)
            {
                if (a.frame < at || a.frame >= at + n) continue;
                const uint32_t t = (uint32_t) (a.frame - at);
                if (a.kind == At::on) e.note (t, CLAP_EVENT_NOTE_ON, (int16_t) a.key, a.value, a.id);
                else if (a.kind == At::off) e.note (t, CLAP_EVENT_NOTE_OFF, (int16_t) a.key, 0.0, a.id);
                else if (a.kind == At::choke) e.note (t, CLAP_EVENT_NOTE_CHOKE, (int16_t) a.key, 0.0, a.id);
                else if (a.kind == At::param) e.param (t, id (a.name), a.value);
                else e.midi (t, a.m[0], a.m[1], a.m[2]);
                if (a.kind == At::on || a.kind == At::off || a.kind == At::choke)
                {
                    e.list.back().note.channel = a.channel;
                    if (a.channel == -1) e.list.back().note.port_index = -1;
                }
            }
            e.sort();
            float* outs[2] = { left.data() + at, right.data() + at };
            clap_audio_buffer buffer {};
            buffer.data32 = outs;
            buffer.channel_count = 2;
            clap_process p {};
            p.steady_time = (int64_t) at;
            p.frames_count = n;
            p.audio_outputs = &buffer;
            p.audio_outputs_count = 1;
            p.in_events = &e.in;
            p.out_events = out ? &out->out : &ignored.out;
            last = plugin->process (plugin, &p);
            CHECK (last != CLAP_PROCESS_ERROR);
        }
    }
    // Settings before anything plays: one block of their events.
    void setup (const std::vector<std::pair<std::string, double>>& values, OutEvents* out = nullptr)
    {
        std::vector<At> list;
        for (const auto& [name, v] : values) list.push_back ({ 0, At::param, 0, v, name });
        std::vector<float> l, r;
        render (32.0 / rate, list, l, r, 32, out);
    }
};

double peak (const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX)
{
    double p = 0.0;
    for (size_t i = from; i < std::min (to, x.size()); ++i) p = std::max (p, (double) std::fabs (x[i]));
    return p;
}
double rms (const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX)
{
    double s = 0.0;
    size_t n = 0;
    for (size_t i = from; i < std::min (to, x.size()); ++i) s += (double) x[i] * x[i], ++n;
    return n ? std::sqrt (s / (double) n) : 0.0;
}
bool finite (const std::vector<float>& x)
{
    for (float v : x)
        if (! std::isfinite (v)) return false;
    return true;
}
// Frequency by counting upward zero crossings between `from` and `to` (a clean tone's).
double frequency (const std::vector<float>& x, size_t from, size_t to, double rate)
{
    int crossings = 0;
    size_t first = 0, last = 0;
    for (size_t i = from + 1; i < std::min (to, x.size()); ++i)
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            if (crossings == 0) first = i;
            last = i;
            ++crossings;
        }
    return crossings > 1 ? (double) (crossings - 1) * rate / (double) (last - first) : 0.0;
}
// Upward crossings a second: brightness for a noisy or rich sound.
double crossingRate (const std::vector<float>& x, size_t from, size_t to, double rate)
{
    int crossings = 0;
    for (size_t i = from + 1; i < std::min (to, x.size()); ++i) crossings += x[i - 1] < 0.0f && x[i] >= 0.0f;
    return (double) crossings * rate / (double) (std::min (to, x.size()) - from);
}
uint64_t hash (const std::vector<float>& l, const std::vector<float>& r)
{
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < l.size(); ++i)
        for (float v : { l[i], r[i] })
        {
            uint32_t bits;
            std::memcpy (&bits, &v, 4);
            for (int b = 0; b < 4; ++b) h = (h ^ ((bits >> (8 * b)) & 0xff)) * 0x100000001b3ull;
        }
    return h;
}

const char* const machines[] = { "FM TONE", "PUNCH KICK", "SNARE", "CLAP", "HI-HAT", "CYM/BELL", "FM DRUM", "RAW TONE", "KIT",
                                 "TERRAIN", "PHASEBEND", "VOWEL", "MALLET", "PLUCK", "WANDER", "PULSAR", "ORGAN", "RESO KICK" };
constexpr int machineCount = 18;
int dataOf (clap_id id)
{
    if (id >= 1 && id <= 8) return (int) id - 1;
    if (id >= 33 && id <= 35) return 8 + (int) id - 33;
    if (id >= 100 && id < 228)
    {
        const int f = (int) (id - 100) % 16;
        if (f >= 1 && f <= 8) return f - 1;
        if (f >= 11 && f <= 13) return 8 + f - 11;
    }
    return -1;
}
const char* const dataNames[] = { "Data A", "Data B", "Data C", "Data D", "Data E", "Data F", "Data G", "Data H" };

// A pure sine from FM TONE: no modulation, the carrier alone.
const std::vector<std::pair<std::string, double>> pureSine { { "Data A", 0.0 }, { "FM A Level", 0.0 }, { "FM B Level", 0.0 },
                                                             { "Data E", 0.5 }, { "Data F", 0.0 }, { "Data G", 0.0 }, { "Data H", 0.0 } };

void sp16Lifecycle()
{
    Instance synth (44100);
    if (!synth.plugin->get_extension (synth.plugin, "org.sixteen.screen/2")) return;
    std::vector<float> l, r;
    synth.setup (pureSine);
    synth.setup ({ { "Amp Release", 0.1 } });
    // Model a main-thread preset load while the audio thread is returning
    // the first automatic Data value. Later defaults must not leak into it.
    for (const char* selector : {"Machine", "Kit 1 Machine"})
    {
        Instance changing (44100), reference (44100);
        CHECK (reference.loadPreset ("fm-pad"));
        OutEvents out;
        out.onFirstValue = [&] { CHECK (changing.loadPreset ("fm-pad")); };
        changing.setup ({{selector, 2}}, &out);
        CHECK (!out.values.empty());
        changing.render (.01, {}, l, r, 64);
        for (const auto& item : reference.ids)
            CHECK (changing.value (item.first) == reference.value (item.first));
    }
    // Two held notes at the slide source have different IDs. Only the
    // newest goes to the destination. Choking it must leave the first one.
    {
        Instance slide (44100);
        slide.setup (pureSine);
        slide.render (.3, {{0, At::on, 60, .8, "", {}, 1}, {1000, At::on, 60, .9, "", {}, 2},
                           {2000, At::midi, 0, 0, "", {0xb0, 84, 60}}, {2000, At::on, 64, 1., "", {}, 3},
                           {4000, At::choke, 64, 0, "", {}, 3}, {9000, At::choke, 60, 0, "", {}, 1}}, l, r, 64);
        CHECK (rms (l, 6000, 8800) > .08);
        CHECK (peak (l, 10500) < 1e-5);
    }
    // A note on another channel between CC84 and its destination must
    // neither consume the slide nor take the other channel's source.
    {
        Instance slide (44100);
        slide.setup (pureSine);
        slide.render (.25, {{0, At::on, 60, 1., "", {}, 1, 3}, {0, At::on, 60, .8, "", {}, 2, 2},
                            {1000, At::midi, 0, 0, "", {0xb3, 84, 60}}, {1100, At::on, 66, 1., "", {}, 3, 2},
                            {1200, At::on, 64, 1., "", {}, 4, 3}, {3000, At::choke, 66, 0, "", {}, 3, 2},
                            {3000, At::choke, 64, 0, "", {}, 4, 3}, {6000, At::choke, 60, 0, "", {}, 2, 2}}, l, r, 64);
        CHECK (rms (l, 4000, 5800) > .08);
        CHECK (peak (l, 7500) < 1e-5);
    }
    // A key released under sustain gives way to a new ID on that key.
    {
        Instance pedal (44100);
        pedal.setup (pureSine);
        pedal.setup ({{"Amp Release", .1}});
        pedal.render (.4, {{0, At::on, 60, 1, "", {}, 1}, {1000, At::midi, 0, 0, "", {0xb0, 64, 127}},
                           {2000, At::off, 60, 0, "", {}, 1}, {4000, At::on, 60, .2, "", {}, 2},
                           {5000, At::choke, 60, 0, "", {}, 2}}, l, r, 64);
        CHECK (rms (l, 2200, 3800) > .08);
        CHECK (peak (l, 14500) < 1e-5);
    }
    // GENDY seeds its points at the note, before the first control tick.
    // Reset must discard a Data modulation left behind by the previous run.
    {
        Instance used (44100), fresh (44100);
        used.setup ({{"LFO Dest", 3}, {"LFO Depth", 1}, {"LFO Wave", 2}});
        used.plugin->reset (used.plugin);
        fresh.plugin->reset (fresh.plugin);
        std::vector<At> strike {{0, At::param, 0, 14, "Machine"}, {0, At::param, 0, 0, "LFO Depth"},
                                {0, At::param, 0, 0, "Data B"}, {0, At::param, 0, 0, "Data C"}, {0, At::on, 60}};
        std::vector<float> a, b;
        used.render (.05, strike, l, r, 64);
        fresh.render (.05, strike, a, b, 64);
        CHECK (peak (l) > .01 && l == a && r == b);
    }
    // Stop releases both a pedal-held note and one whose key is still down.
    synth.render (0.6, {{0, At::midi, 0, 0, "", {0xb0, 64, 127}}, {0, At::on, 60}, {1000, At::off, 60},
                        {3000, At::on, 64}, {5000, At::off, -1, 0, "", {}, -1, -1}}, l, r, 64);
    CHECK (rms (l, 2000, 3000) > 0.08 && peak (l, 18000) < 1e-5);
    // Releasing the later note first must leave the earlier one sounding.
    for (bool sameFrame : {false, true})
    {
        Instance layered (44100);
        layered.setup (pureSine);
        layered.render (0.9, {{0, At::on, 60, .8, "", {}, 1}, {sameFrame ? 0u : 2000u, At::on, 60, 1, "", {}, 2},
                              {5000, At::off, 60, 0, "", {}, 2}}, l, r, 64);
        CHECK (rms (l, 30000, 39000) > .08);
        layered.render (0.1, {{0, At::choke, 60, 0, "", {}, 1}}, l, r, 64);
        CHECK (peak (l, 3000) < 1e-5);
    }
    for (auto kind : {At::off, At::choke})
    {
        Instance channels (44100);
        channels.setup (pureSine);
        channels.render (0.9, {{0, At::on, 60, 1, "", {}, -1, 3}, {2000, kind, 60, 0, "", {}, -1, 2},
                               {4000, kind, 60, 0, "", {}, 77, 3}}, l, r, 64);
        CHECK (rms (l, 30000, 39000) > .08);
    }
    // KICK with accent at zero ignores velocity. Only MIDI uses 0 as an off.
    Instance drum (44100);
    drum.setup ({{"Machine", 17}, {"Data J", 0}});
    drum.render (.2, {{0, At::on, 60, 0}}, l, r, 64);
    CHECK (peak (l) > .01);
    drum.plugin->reset (drum.plugin);
    drum.render (.2, {{0, At::midi, 60, 0, "", {0x90, 60, 0}}}, l, r, 64);
    CHECK (peak (l) == 0);

    // Simulate an audio block landing while the host streams a save to disk.
    auto save = [&] (bool automate) {
        struct Sink { Instance& m; bool automate; std::vector<uint8_t> bytes; } sink {synth, automate, {}};
        clap_ostream stream { &sink, [] (const clap_ostream* os, const void* data, uint64_t n) -> int64_t {
            auto& s = *static_cast<Sink*> (os->ctx);
            s.bytes.insert (s.bytes.end(), (const uint8_t*) data, (const uint8_t*) data + n);
            if (s.automate && s.bytes.size() >= 20)
            {
                s.automate = false;
                s.m.setup ({{"Machine", 1}});
            }
            return n;
        }};
        CHECK (synth.state->save (synth.plugin, &stream));
        return sink.bytes;
    };
    const auto before = save (false);
    CHECK (save (true) == before);
    CHECK (save (false) != before);
}

void description()
{
    const auto* d = factory->get_plugin_descriptor (factory, 0);
    CHECK (factory->get_plugin_count (factory) == 1);
    CHECK (std::string (d->id) == "com.hdslave.machine" && std::string (d->name) == "hdslave Machine");
    Instance m;
    const auto* audio = static_cast<const clap_plugin_audio_ports*> (m.plugin->get_extension (m.plugin, CLAP_EXT_AUDIO_PORTS));
    const auto* notes = static_cast<const clap_plugin_note_ports*> (m.plugin->get_extension (m.plugin, CLAP_EXT_NOTE_PORTS));
    CHECK (audio && audio->count (m.plugin, true) == 0 && audio->count (m.plugin, false) == 1);
    clap_audio_port_info port {};
    CHECK (audio->get (m.plugin, 0, false, &port) && port.channel_count == 2);
    CHECK (notes && notes->count (m.plugin, true) == 1 && notes->count (m.plugin, false) == 0);
}

void parameters()
{
    Instance m;
    const uint32_t count = m.params->count (m.plugin);
    CHECK (count == 163);
    std::set<clap_id> seen;
    for (uint32_t i = 0; i < count; ++i)
    {
        clap_param_info info {};
        CHECK (m.params->get_info (m.plugin, i, &info));
        CHECK (seen.insert (info.id).second);
        if (i >= 148) CHECK (info.id == 228 + (i - 148));
        if (i >= 148 && i < 159) CHECK ((i == 158 || info.default_value == (i == 153 ? 0.75 : 0.0)) && info.max_value == 1);
        if (i == 159) CHECK (info.min_value == -.5 && info.max_value == .5 && info.default_value == 0.);
        if (i == 160) CHECK (info.min_value == 0 && info.max_value == 1 && info.default_value == 0.);
        if (i == 161) CHECK (std::fabs (info.min_value - .1) < 1e-6 && info.max_value == 3 && info.default_value == 1.);
        if (i == 162) CHECK (info.min_value == 0 && info.max_value == 2 && std::fabs (info.default_value - 1.1) < 1e-6);
        CHECK (info.default_value >= info.min_value && info.default_value <= info.max_value);
        CHECK ((info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0);
        double v = 0.0;
        CHECK (m.params->get_value (m.plugin, info.id, &v) && v == info.default_value);
    }
    CHECK (m.id ("FM A Offset") == 239 && m.id ("FM Chorus") == 240);
    CHECK (m.id ("FM Chorus Rate") == 241 && m.id ("FM Chorus Depth") == 242);
    CHECK (m.value ("FM A Offset") == 0 && m.value ("FM Chorus") == 0);
    CHECK (m.text ("FM A Offset", .25) == "+0.250x" && m.text ("FM Chorus Rate", 1.) == "1.00Hz");
    CHECK (m.text ("FM Chorus Depth", 1.25) == "1.25ms");
    CHECK (m.id ("FM Pitch Drop") == 237 && m.id ("FM Drop Time") == 238);
    CHECK (m.value ("FM Pitch Drop") == 0. && m.text ("FM Pitch Drop", 1.) == "+7.0oc");
    CHECK (std::fabs (m.value ("FM Drop Time") - std::log (161.) / std::log (20000.)) < 1e-6);
    CHECK (m.id ("FM Air") == 236 && m.value ("FM Air") == 0.);
    CHECK (m.id ("FM Release Mix") == 234 && m.id ("FM Focus") == 235);
    CHECK (m.id ("FM A Mode") == 228 && m.id ("FM B Mode") == 229);
    CHECK (m.text ("FM A Mode", 0) == "TRIG" && m.text ("FM B Mode", 1) == "GATE");
    // Fixed ids: a project keeps its values by them.
    CHECK (m.id ("Machine") == 0 && m.id ("Data A") == 1 && m.id ("Data H") == 8 && m.id ("FM A Attack") == 9 && m.id ("Filter Freq") == 17);
    CHECK (m.id ("Amp Attack") == 23 && m.id ("LFO Speed") == 29 && m.id ("LFO Dest") == 32);
    CHECK (m.id ("Kit 1 Machine") == 100 && m.id ("Kit 1 Data A") == 101 && m.id ("Kit 1 Level") == 109 && m.id ("Kit 1 Pan") == 110);
    CHECK (m.id ("Kit 8 Pan") == 100 + 7 * 16 + 10);
    CHECK (m.id ("Data I") == 33 && m.id ("Data J") == 34 && m.id ("Data K") == 35 && m.id ("Kit 8 Data K") == 100 + 7 * 16 + 13 && m.id ("Kit 1 Data I") == 111 && m.id ("Kit 8 Data J") == 100 + 7 * 16 + 12);
    CHECK (m.text ("Machine", 9) == "TERRAIN" && m.text ("Machine", 16) == "ORGAN" && m.text ("Machine", 17) == "RESO KICK");
    CHECK (m.text ("Kit 1 Machine", 11) == "RESO KICK" && m.text ("Kit 1 Machine", 7) == "MALLET");
    // Text: the machine's names, Data under the machine in use, a choice read back by its name.
    CHECK (m.text ("Machine", 0) == "FM TONE" && m.text ("Machine", 6) == "FM DRUM" && m.text ("Machine", 8) == "KIT");
    CHECK (m.text ("Data A") == "3"); // FM TONE's ALGO 3
    CHECK (m.text ("Data B") == "1.00" && m.text ("Data C") == "1.00" && m.text ("Data I") == "2.00" && m.text ("Data J") == "V2");
    CHECK (m.text ("Amp Decay") == "INF" && m.text ("Volume") == "+0.0dB" && m.text ("Filter Type", 2) == "BP");
    CHECK (m.text ("Kit 4 Data A") == "CLOSED" && m.text ("Kit 5 Data A") == "OPEN" && m.text ("Kit 1 Machine") == "PUNCH KICK");
    double v = 0.0;
    CHECK (m.params->text_to_value (m.plugin, m.id ("LFO Wave"), "S+H", &v) && v == 3.0);
    CHECK (m.params->text_to_value (m.plugin, m.id ("Machine"), "kit", &v) && v == 8.0);
    CHECK (m.params->text_to_value (m.plugin, m.id ("Amp Release"), "250ms", &v) && std::fabs (v - m.value ("Amp Release")) < 1e-3);
    // Not a number, not a knob: the Data's, KIT's and the shared section's texts refuse them.
    for (const char* name : { "Data A", "Data E", "Kit 1 Data A", "Kit 3 Level", "Filter Freq", "Amp Decay", "Volume" })
        for (const char* t : { "nan", "NaN", "inf", "-inf" })
        {
            const bool word = (std::string (name) == "Amp Decay" && std::string (t) == "inf") || (std::string (name) == "Volume" && std::string (t) == "-inf");
            if (! word) CHECK (! m.params->text_to_value (m.plugin, m.id (name), t, &v)); // (INF and -INF are those two's own words)
        }
    // VOLUME's quietest steps still fit seven characters.
    CHECK (m.text ("Volume", 0.003) == "-96dB" || m.text ("Volume", 0.003).size() <= 7);
    CHECK (m.text ("Volume", 0.0001).size() <= 7 && m.text ("Volume", 0.0001) != "-INF");
    // Every other parameter's text read back gives the same text (Volume's dB, the LFO's Hz, ENV's octaves...).
    m.setup ({ { "Machine", 0 } });
    for (uint32_t i = 0; i < count; ++i)
    {
        clap_param_info info {};
        m.params->get_info (m.plugin, i, &info);
        if (dataOf (info.id) >= 0) continue;
        for (double x : { 0.0, 0.07, 0.25, 0.5, 0.75, 0.93, 1.0 })
        {
            const double value = info.min_value + x * (info.max_value - info.min_value);
            const std::string first = m.text (info.name, value);
            double back = -1.0;
            const bool read = m.params->text_to_value (m.plugin, info.id, first.c_str(), &back);
            const std::string again = read ? m.text (info.name, back) : "unread";
            if (again != first) std::printf ("FAIL %s: \"%s\" read back as \"%s\"\n", info.name, first.c_str(), again.c_str()), ++failures;
            ++checks;
        }
    }
    // Data text read back: under every machine, each Data knob's text gives a value whose text is the same.
    for (int machine = 0; machine < machineCount; ++machine)
    {
        if (machine == 8) continue; // KIT's own Data are plain numbers
        m.setup ({ { "Machine", (double) machine } });
        for (uint32_t k = 0; k < 11; ++k)
        {
            const std::string name = std::string ("Data ") + (char) ('A' + k);
            for (double x : { 0.0, 0.07, 0.25, 0.5, 0.73, 0.9, 1.0 })
            {
                const std::string first = m.text (name, x);
                if (first == "-") continue; // a Data the machine leaves unused
                double back = -1.0;
                const bool read = m.params->text_to_value (m.plugin, m.id (name), first.c_str(), &back);
                const std::string again = read ? m.text (name, back) : "";
                const bool near = first[0] == '~' && again == first.substr (1); // "~BAR" (near a bar) reads as the bar
                if (! read || (again != first && ! near))
                    std::printf ("FAIL %s %s: \"%s\" read back as %.4f (\"%s\")\n", machines[machine], name.c_str(), first.c_str(), back,
                                 read ? m.text (name, back).c_str() : "unread"), ++failures;
                ++checks;
            }
        }
    }
    // Every value text at most 7 characters (the machines' names 10: "PUNCH KICK"), for the screen's rows and knob cards.
    for (int machine = 0; machine < machineCount; ++machine)
    {
        m.setup ({ { "Machine", (double) machine } });
        for (uint32_t i = 0; i < count; ++i)
        {
            clap_param_info info {};
            m.params->get_info (m.plugin, i, &info);
            for (double x : { 0.0, 0.003, 0.1, 0.25, 0.5, 0.75, 0.9, 0.999, 1.0 })
            {
                const double value = info.min_value + x * (info.max_value - info.min_value);
                char t[64] = {};
                m.params->value_to_text (m.plugin, info.id, value, t, sizeof (t));
                const size_t most = std::string (info.name).find ("Machine") != std::string::npos ? 10 : 7;
                if (std::strlen (t) > most)
                {
                    ++failures;
                    std::printf ("FAIL text too long: %s = \"%s\" under %s\n", info.name, t, machines[machine]);
                }
            }
        }
    }
}

void fmTone (const char* out)
{
    Instance m;
    std::vector<float> l, r;
    // A pure sine at the key's pitch, RATIO C its multiple.
    m.setup (pureSine);
    m.render (1.0, { { 0, At::on, 69, 1.0 } }, l, r);
    CHECK (finite (l) && peak (l) > 0.3 && peak (l) < 0.5);
    CHECK (std::fabs (frequency (l, 2400, 48000, 48000) - 440.0) < 1.0);
    CHECK (l == r); // the main machine sits in the middle
    const auto letGo = [&] (int key) { m.render (1.0, { { 0, At::off, key } }, l, r); CHECK (peak (l, 24000) == 0.0); };
    letGo (69);
    m.setup ({ { "Data B", 0.0 } }); // RATIO C 0.25: two octaves down
    m.render (1.0, { { 0, At::on, 69, 1.0 } }, l, r);
    CHECK (std::fabs (frequency (l, 2400, 48000, 48000) - 110.0) < 0.5);
    letGo (69);
    m.setup ({ { "Data B", 6.0 / 22.0 } }); // 2.00
    m.render (1.0, { { 0, At::on, 69, 1.0 } }, l, r);
    CHECK (std::fabs (frequency (l, 2400, 48000, 48000) - 880.0) < 2.0);
    letGo (69);
    m.setup ({ { "Data B", 3.0 / 22.0 } });
    // Bend: +2 semitones at the top of the wheel.
    m.render (1.0, { { 0, At::on, 69, 1.0 }, { 0, At::midi, 0, 0, "", { 0xe0, 0x7f, 0x7f } } }, l, r);
    CHECK (std::fabs (frequency (l, 4800, 48000, 48000) - 440.0 * std::pow (2.0, 2.0 * 8191.0 / 8192.0 / 12.0)) < 1.5);
    m.render (0.1, { { 0, At::midi, 0, 0, "", { 0xe0, 0x00, 0x40 } } }, l, r); // centred again
    letGo (69);

    // Held, it sustains (AMP DECAY INF); let go, it fades over RELEASE and stops.
    m.render (2.0, { { 0, At::on, 60, 1.0 }, { 48000, At::off, 60 } }, l, r);
    CHECK (rms (l, 40000, 47000) > 0.2 && rms (l, 30000, 37000) > 0.2);
    CHECK (std::fabs (rms (l, 40000, 47000) / rms (l, 10000, 17000) - 1.0) < 0.02);
    CHECK (peak (l, 48000 + 48000 * 6 / 10) < 0.002); // 250 ms release: -60 dB by 250 ms, quiet well before 600
    CHECK (m.last == CLAP_PROCESS_CONTINUE_IF_NOT_QUIET);
    // Velocity scales it.
    m.render (0.5, { { 0, At::on, 60, 0.5 } }, l, r);
    const double half = rms (l, 4800, 20000);
    letGo (60);
    m.render (0.5, { { 0, At::on, 60, 1.0 } }, l, r);
    CHECK (std::fabs (rms (l, 4800, 20000) / half - 2.0) < 0.05);
    letGo (60);

    // FM ENV A: the modulator brightens the tone, then falls back to END.
    m.setup ({ { "FM A Level", 0.8 }, { "Data A", 0.0 }, { "FM A Decay", 0.45 }, { "FM A End", 0.0 } });
    m.render (2.0, { { 0, At::on, 57, 1.0 } }, l, r);
    const double early = crossingRate (l, 0, 960, 48000), late = crossingRate (l, 72000, 96000, 48000);
    CHECK (early > late * 1.5);
    CHECK (std::fabs (late - 220.0) < 3.0); // A's level down to END 0: a plain sine again
    letGo (57);

    // Every algorithm sounds, stays bounded, and differs from the others.
    std::set<uint64_t> sounds;
    m.setup ({ { "FM A Level", 0.6 }, { "FM B Level", 0.6 }, { "FM A End", 0.5 }, { "FM B End", 0.5 }, { "Data H", 0.5 }, { "Data G", 0.4 } });
    for (int a = 0; a < 8; ++a)
    {
        m.setup ({ { "Data A", a / 7.0 } });
        m.render (0.5, { { 0, At::on, 48, 1.0 }, { 0, At::on, 55, 0.8 } }, l, r);
        CHECK (finite (l) && peak (l) > 0.1 && peak (l) < 2.5);
        sounds.insert (hash (l, r));
        m.render (1.0, { { 0, At::off, 48 }, { 0, At::off, 55 } }, l, r);
    }
    CHECK (sounds.size() == 8);

    // Polyphony: ten keys at once sound as eight; nothing breaks.
    std::vector<At> chord;
    for (int k = 0; k < 10; ++k) chord.push_back ({ (uint64_t) k * 100, At::on, 48 + k * 3, 0.7 });
    m.render (1.0, chord, l, r);
    CHECK (finite (l) && peak (l) < 4.0);
    m.render (1.0, { { 0, At::off, 48 } }, l, r);
    std::vector<At> offs;
    for (int k = 0; k < 10; ++k) offs.push_back ({ 0, At::off, 48 + k * 3 });
    m.render (1.0, offs, l, r);
    CHECK (peak (l, 30000) < 0.001);

    // Demo: a chord progression on FM Keys.
    Instance demo;
    CHECK (demo.loadPreset ("fm-keys"));
    std::vector<At> song;
    const int chords[4][3] = { { 57, 60, 64 }, { 53, 57, 60 }, { 55, 59, 62 }, { 52, 55, 59 } };
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 3; ++k)
        {
            song.push_back ({ (uint64_t) c * 48000, At::on, chords[c][k], 0.8 });
            song.push_back ({ (uint64_t) c * 48000 + 40000, At::off, chords[c][k] });
        }
    demo.render (5.0, song, l, r);
    CHECK (finite (l) && peak (l) > 0.1);
    writeWav ((std::string (out) + "/demo-fm-keys.wav").c_str(), l, r, 48000);
}

// A project's state, saved and loaded.
struct Bytes { std::vector<uint8_t> data; size_t at = 0; };

std::vector<uint8_t> savedState (Instance& m)
{
    Bytes b;
    clap_ostream os { &b, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
        auto* v = &static_cast<Bytes*> (s->ctx)->data;
        v->insert (v->end(), (const uint8_t*) d, (const uint8_t*) d + n);
        return (int64_t) n;
    } };
    CHECK (m.state->save (m.plugin, &os));
    return b.data;
}

void loadState (Instance& m, const std::vector<uint8_t>& data)
{
    Bytes b { data };
    clap_istream is { &b, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
        auto* r = static_cast<Bytes*> (s->ctx);
        const uint64_t take = std::min<uint64_t> (r->data.size() - r->at, n);
        std::memcpy (d, r->data.data() + r->at, take);
        r->at += take;
        return (int64_t) take;
    } };
    CHECK (m.state->load (m.plugin, &is));
}

// A state without some parameters' pairs, as a version that did not have them (or did not use them: 0) saved it.
std::vector<uint8_t> stateWithout (const std::vector<uint8_t>& from, const std::vector<uint32_t>& ids)
{
    std::vector<uint8_t> to (from.begin(), from.begin() + 12);
    uint32_t count = 0;
    for (size_t at = 12; at + 8 <= from.size(); at += 8)
    {
        uint32_t id;
        std::memcpy (&id, from.data() + at, 4);
        if (std::find (ids.begin(), ids.end(), id) != ids.end()) continue;
        to.insert (to.end(), from.begin() + (long) at, from.begin() + (long) at + 8);
        ++count;
    }
    std::memcpy (to.data() + 8, &count, 4);
    return to;
}

// FM TONE's second engine (src/fm.h), and the first, which older projects keep.
void fmEngines()
{
    std::vector<float> l, r, l2, r2;
    const std::vector<At> notes { { 0, At::on, 45, 1.0 }, { 3000, At::on, 57, 0.7 }, { 3000, At::on, 64, 0.7 }, { 30000, At::off, 45 }, { 30000, At::off, 57 } };
    const std::vector<std::pair<std::string, double>> patch { { "Data A", 3.0 / 7.0 }, { "Data C", 7.0 / 22.0 }, { "Data D", 9.0 / 22.0 }, { "Data E", 0.7 },
                                                              { "Data G", 0.4 }, { "Data H", 0.5 }, { "FM A Level", 0.5 }, { "FM B Level", 0.5 } };

    // An older project: 0 in both, or neither there. It plays the first engine, whose Bs share RATIO B, and RATIO B2
    // starts from RATIO B, ready for the second.
    Instance first;
    first.setup (patch);
    first.setup ({ { "Data I", 0.0 }, { "Data J", 0.0 } });
    const std::vector<uint8_t> old = stateWithout (savedState (first), { 35 });
    first.render (1.0, notes, l, r);
    CHECK (finite (l) && peak (l) > 0.1);
    for (const auto& state : { old, stateWithout (old, { 33, 34, 35 }) })
    {
        Instance m;
        CHECK (m.text ("Data J") == "V2"); // a new one's
        loadState (m, state);
        CHECK (m.text ("Data J") == "V1" && m.value ("Data I") == m.value ("Data D"));
        m.render (1.0, notes, l2, r2);
        CHECK (l == l2 && r == r2);
        const std::vector<uint8_t> again = savedState (m); // and stays there through another save
        Instance back;
        loadState (back, again);
        CHECK (back.text ("Data J") == "V1" && back.value ("Data I") == m.value ("Data I"));
        m.setup ({ { "Data J", 1.0 } });
        m.render (1.0, { { 47000, At::choke, 64 } }, l2, r2);
        m.render (1.0, notes, l2, r2);
        CHECK (finite (l2) && peak (l2) > 0.1 && l != l2);
    }
    // The second engine's own 0.25 in RATIO B2 is a setting: a load leaves it.
    {
        Instance m, back;
        m.setup ({ { "Data I", 0.0 } });
        loadState (back, savedState (m));
        CHECK (back.text ("Data J") == "V2" && back.text ("Data I") == "0.25");
        // KIT entered from it, on the first engine: as it was, or from an older project with RATIO B's place.
        m.setup ({ { "Data I", 0.0 }, { "Data J", 0.0 }, { "Machine", 8 } });
        for (const bool older : { false, true })
        {
            Instance kit;
            loadState (kit, older ? stateWithout (savedState (m), { 35 }) : savedState (m));
            kit.setup ({ { "Machine", 0 } });
            CHECK (kit.text ("Data J") == "V1" && kit.value ("Data I") == (older ? kit.value ("Data D") : 0.0));
        }
    }
    // A machine chosen anew, and every FM preset, is on the second.
    {
        Instance m;
        m.setup ({ { "Data J", 0.0 } });
        m.setup ({ { "Machine", 1 } });
        m.setup ({ { "Machine", 0 } });
        CHECK (m.text ("Data J") == "V2");
        for (const char* key : { "default", "fm-keys", "fm-bell", "fm-bass", "fm-pad", "acid-fm", "moving-bass", "moving-bass-lite" })
            CHECK (m.loadPreset (key) && m.text ("Data J") == "V2");
    }

    // Missing modes on an earlier V2 project always mean TRIG, even
    // when the sound being replaced had both gates active.
    {
        Instance m, back;
        m.setup ({{"FM A Mode", 1}, {"FM B Mode", 1}});
        const auto saved = savedState (m);
        loadState (back, saved);
        CHECK (back.value ("FM A Mode") == 1 && back.value ("FM B Mode") == 1);
        loadState (back, stateWithout (saved, {228, 229}));
        CHECK (back.text ("Data J") == "V2" && back.value ("FM A Mode") == 0 && back.value ("FM B Mode") == 0);
        CHECK (m.loadPreset ("fm-bell") && m.value ("FM A Mode") == 0 && m.value ("FM B Mode") == 0);
    }

    // The amplitude at each multiple of 40 Hz, from 1200 samples: a 440 Hz key's harmonics are the elevenths of
    // them, so what lies between is not the tone's.
    auto bins = [] (const std::vector<float>& x, size_t from) {
        std::vector<double> a (600);
        for (size_t k = 0; k < a.size(); ++k)
        {
            double re = 0.0, im = 0.0;
            for (size_t i = 0; i < 1200; ++i)
            {
                const double w = 2.0 * 3.14159265358979323846 * (double) (k * i % 1200) / 1200.0;
                re += x[from + i] * std::cos (w), im += x[from + i] * std::sin (w);
            }
            a[k] = std::sqrt (re * re + im * im) / 600.0;
        }
        return a;
    };
    // A at four times C, with either half level or half envelope. Both give a phase
    // index of 1.0014 radians at full velocity. The upper sideband at 5 x C should
    // have amplitude J1(index) / J0(index) relative to C, on both envelope paths.
    for (const bool fast : { false, true })
    {
        Instance m;
        m.setup (pureSine);
        m.setup ({ { "Data B", 3.0 / 22.0 }, { "Data C", 10.0 / 22.0 }, { "FM A Attack", 0.0 },
                   { "FM A Level", fast ? 1.0 : 0.5 }, { "FM A End", fast ? 0.5 : 1.0 }, { "FM A Decay", fast ? 0.0 : 0.8 } });
        m.render (0.5, { { 0, At::on, 69, 1.0 } }, l, r);
        const auto a = bins (l, 12000);
        CHECK (a[11] > 0.01 && std::fabs (a[55] / a[11] - 0.576) < 0.01);
    }
    // HARM: C bent into its first eight harmonics, each 1/k, and no more; at +, A and B1 are and C is not.
    {
        Instance m;
        m.setup (pureSine);
        for (const double harm : { 0.5 - 3.5 / 26.0, 0.5 + 3.5 / 26.0 })
        {
            m.setup ({ { "Data E", harm } });
            m.render (0.5, { { 0, At::on, 69, 1.0 } }, l, r);
            const auto a = bins (l, 12000);
            for (size_t k = 1; k <= 40; ++k)
                CHECK (std::fabs (a[11 * k] / a[11] - (harm < 0.5 ? (k <= 8 ? 1.0 / (double) k : 0.0) : k == 1 ? 1.0 : 0.0)) < 0.01);
            m.render (1.0, { { 0, At::off, 69 } }, l, r);
        }
    }
    // With C at 14,080 Hz the seventh partial would fold to 2,560 Hz at the doubled rate.
    {
        Instance m (48000);
        m.setup (pureSine);
        m.setup ({ { "Data B", 10.0 / 22.0 }, { "Data E", 0.5 - 7.0 / 52.0 }, { "Data J", 1.0 } });
        m.render (0.4, { { 0, At::on, 105, 1.0 } }, l, r);
        const auto a = bins (l, 12000);
        CHECK (a[352] > 0.01 && a[64] < a[352] * 0.001);
    }
    // With both modulation levels at zero, Y still carries B1 in 4 and A in 5.
    for (int route : { 4, 5 })
    {
        Instance m;
        m.setup (pureSine);
        m.setup ({ { "Data A", (route - 1) / 7.0 }, { "Data H", 1.0 }, { "Data C", 6.0 / 22.0 }, { "Data D", 3.0 / 22.0 } });
        m.render (0.4, { { 0, At::on, 69, 1.0 } }, l, r);
        const auto a = bins (l, 12000);
        if (route == 4) CHECK (a[11] > 0.01 && a[22] < 1e-5);
        else CHECK (a[22] > 0.01 && a[11] < 1e-5);
    }
    // In 7, LEV at zero removes FM but keeps A beside C and the pair of Bs on Y.
    // Compare the shoulder, midpoint and tail of a 500 ms decay with held notes.
    for (bool y : { false, true })
    {
        double level[2][3] {};
        for (int held = 0; held < 2; ++held)
        {
            Instance m;
            m.setup (pureSine);
            const double decay = std::log (1001.0) / std::log (20000.0);
            m.setup ({ { "Data A", 6.0 / 7.0 }, { "Data H", y ? 1.0 : 0.0 },
                       { "Data B", 3.0 / 22.0 }, { "Data C", 6.0 / 22.0 }, { "Data D", 3.0 / 22.0 }, { "Data I", 6.0 / 22.0 },
                       { "FM A Attack", 0.0 }, { "FM A Decay", decay }, { "FM A End", (double) held },
                       { "FM B Attack", 0.0 }, { "FM B Decay", decay }, { "FM B End", (double) held } });
            m.render (0.45, { { 0, At::on, 69, 1.0 } }, l, r);
            for (int k = 0; k < 3; ++k)
            {
                const auto a = bins (l, 5400 + 6000 * k);
                if (held) CHECK (a[11] > 0.01 && std::fabs (a[22] / a[11] - (y ? 1.0 : 0.75)) < 0.02);
                level[held][k] = a[22];
            }
        }
        for (int k = 0; k < 3; ++k)
        {
            const double v = std::exp (std::log (1000.0) * (k + 1) * 0.25 * (y ? 1.0 : 0.75));
            const double expected = 1.0 / (1.0 + (v - 1.0) * (y ? 0.125 : 0.0625));
            CHECK (std::fabs (level[0][k] / level[1][k] - expected) < 0.012);
        }
    }
    // Isolate the direct A and B2 taps in 7. The other group has the
    // opposite mode. A held gate sustains until note-off, then decays
    // while the amp is still audible. Automating mode affects new notes.
    for (bool b : {false, true})
        for (bool gated : {false, true})
        {
            const std::vector<At> gateNotes {
                {7, At::on, 69}, {2000, At::param, 0, gated ? 0. : 1., b ? "FM B Mode" : "FM A Mode"}, {9611, At::off, 69}
            };
            auto run = [&] (Instance& m, const std::vector<At>& events, unsigned block) {
                m.setup (pureSine);
                m.setup ({{"Data A", 6.0 / 7.0}, {"Data H", b ? 1. : 0.},
                          {"Data B", 3.0 / 22.0}, {"Data C", 6.0 / 22.0}, {"Data D", 3.0 / 22.0}, {"Data I", 6.0 / 22.0},
                          {"FM A Mode", b != gated ? 1. : 0.}, {"FM B Mode", b == gated ? 1. : 0.},
                          {"FM A Attack", .25}, {"FM B Attack", .25}, {"FM A Decay", .45}, {"FM B Decay", .45},
                          {"FM A End", 0.}, {"FM B End", 0.}, {"Amp Release", .95}});
                m.render (.4, events, l, r, block);
            };
            Instance m, split;
            run (m, gateNotes, 64);
            const auto held = bins (l, 7200), tail = bins (l, 15600);
            CHECK (gated ? held[22] > 0.01 : held[22] < 0.0001);
            // A fading C leaks into the adjacent harmonics of a rectangular
            // window. Bound A relative to C (-60 dB) and B against silence.
            CHECK (b ? tail[22] < 0.0001 : tail[11] > 0.01 && tail[22] < tail[11] * 0.001);
            l2 = l, r2 = r;
            run (split, gateNotes, 37);
            CHECK (l == l2 && r == r2);
            if (gated)
            {
                Instance pedal;
                run (pedal, {{7, At::on, 69}, {200, At::midi, 0, 0, "", {0xb0, 64, 127}},
                             {1111, At::off, 69}, {9611, At::midi, 0, 0, "", {0xb0, 64, 0}}}, 17);
                CHECK (l == l2 && r == r2);
            }
        }
    // The release lands during a slow attack, not at the end of its
    // sub-block. With both B taps alone, it should never reach full level.
    for (unsigned block : {1u, 37u, 64u, 257u})
    {
        Instance m;
        m.setup (pureSine);
        m.setup ({{"Data A", 6.0 / 7.0}, {"Data H", 1.}, {"FM B Mode", 1}, {"FM B Attack", .69},
                  {"FM B End", 0.}, {"FM B Decay", .45}, {"Amp Release", .95}});
        m.render (.25, {{3, At::on, 69}, {3041, At::off, 69}}, l, r, block);
        CHECK (rms (l, 1800, 3000) > .001 && peak (l, 8000) < .0001);
        if (block == 1) l2 = l, r2 = r;
        else CHECK (l == l2 && r == r2);
    }
    {
        Instance a, b;
        a.setup (patch);
        b.setup (patch);
        a.setup ({{"Data J", 0.}});
        b.setup ({{"Data J", 0.}, {"FM A Mode", 1.}, {"FM B Mode", 1.}, {"FM Mix Sweep", 1.}, {"FM Width", 1.}, {"FM B1 Phase", .5}, {"FM Chorus", .8}, {"FM A Offset", .25}});
        a.render (.8, notes, l, r);
        b.render (.8, notes, l2, r2);
        CHECK (l == l2 && r == r2);
    }
    // The two 1x operators in 7 can cancel when B1 starts half a turn
    // away and both sides meet at equal gain. Width acts on the sides only.
    for (int phase = 0; phase < 2; ++phase)
    {
        Instance m;
        m.setup (pureSine);
        m.setup ({{"Data A", 6. / 7}, {"Data B", 6. / 22}, {"Data C", 3. / 22}, {"Data D", 3. / 22}, {"Data I", 6. / 22},
                  {"Data H", std::atan (1.5) * 2 / 3.141592653589793}, {"FM B1 Phase", phase * 0.5},
                  {"FM A Attack", 0}, {"FM B Attack", 0}, {"FM A End", 1}, {"FM B End", 1}});
        m.render (.25, {{0, At::on, 69}}, l, r);
        const auto tone = bins (l, 6000);
        CHECK (tone[22] > 0.01 && (phase ? tone[11] < .0001 : tone[11] > .01));
    }
    {
        const std::vector<std::pair<std::string, double>> motion {
            {"Data A", 6. / 7}, {"Data H", .38}, {"FM A Mode", 1}, {"FM B1 Phase", .36},
            {"FM Mix Sweep", -.69}, {"FM Sweep Time", .61}, {"Amp Release", .88}
        };
        const std::vector<At> notes {{7, At::on, 60}, {3809, At::on, 63}, {7171, At::off, 60}, {8807, At::off, 63}};
        Instance narrow, plain;
        narrow.setup (motion);
        narrow.render (.45, notes, l, r, 64);
        CHECK (l == r);
        plain.setup (motion);
        plain.setup ({{"FM Mix Sweep", 0.}});
        plain.render (.45, notes, l2, r2);
        CHECK (l != l2);
        std::vector<float> wideL, wideR;
        for (unsigned block : {1u, 37u, 64u, 257u})
        {
            Instance m;
            m.setup (motion);
            m.setup ({{"FM Width", .33}});
            m.render (.45, notes, l2, r2, block);
            CHECK (l2 != r2 && finite (l2) && finite (r2));
            double err = 0.;
            for (size_t j = 0; j < l.size(); ++j)
                err = std::max (err, std::fabs (l[j] - .5 * (l2[j] + r2[j])));
            CHECK (err < 1e-6);
            if (block == 1) wideL = l2, wideR = r2;
            else CHECK (wideL == l2 && wideR == r2);
        }
        // REL MIX is per voice, including an off-grid release while the
        // second key is down. FOCUS acts only on the difference.
        Instance tail;
        tail.setup (motion);
        tail.setup ({{"FM Release Mix", .46}});
        tail.render (.45, notes, l2, r2, 64);
        CHECK (std::equal (l.begin(), l.begin() + 7171, l2.begin()) && l != l2 && l2 == r2);
        std::vector<float> focusedL, focusedR;
        for (unsigned block : {1u, 37u, 64u, 257u})
        {
            Instance m;
            m.setup (motion);
            m.setup ({{"FM Release Mix", .46}, {"FM Focus", 1.}, {"FM Width", .33}});
            m.render (.45, notes, l, r, block);
            CHECK (l != r && finite (l) && finite (r));
            CHECK (!std::equal (l.begin(), l.begin() + 7171, wideL.begin()));
            double err = 0.;
            for (size_t j = 0; j < l.size(); ++j)
                err = std::max (err, std::fabs (l2[j] - .5 * (l[j] + r[j])));
            CHECK (err < 1e-6);
            if (block == 1) focusedL = l, focusedR = r;
            else CHECK (focusedL == l && focusedR == r);
        }
        // The brightness change follows the amp after release. Test
        // off-grid note-offs, pedal deferral and a controller moving
        // during a held note (the next note reads the new setting).
        std::vector<float> airy;
        const std::vector<At> fade {{11, At::on, 48}, {3703, At::off, 48}};
        for (unsigned block : {1u, 37u, 64u, 257u})
        {
            Instance m, ref;
            for (Instance* x : {&m, &ref})
            {
                x->setup (motion);
                x->setup ({{"Amp Release", .65}, {"FM Release Mix", .38}});
            }
            m.setup ({{"FM Air", .9}});
            ref.render (.43, fade, l, r, block);
            m.render (.43, fade, l2, r2, block);
            CHECK (l != l2 && l2 == r2 && finite (l2));
            CHECK (std::equal (l.begin(), l.begin() + 4500, l2.begin()));
            CHECK (rms (l2, 17000, 19000) < 0.25 * rms (l, 17000, 19000));
            if (block == 1) airy = l2;
            else CHECK (airy == l2);
        }
        Instance sustained, lateEdit;
        for (Instance* x : {&sustained, &lateEdit})
        {
            x->setup (motion);
            x->setup ({{"Amp Release", .65}, {"FM Release Mix", .38}, {"FM Air", .9}});
        }
        sustained.render (.43, {{11, At::on, 48}, {700, At::midi, 0, 0, "", {0xb0, 64, 127}},
                                {2047, At::off, 48}, {3703, At::midi, 0, 0, "", {0xb0, 64, 0}}}, l, r, 37);
        lateEdit.render (.43, {{11, At::on, 48}, {801, At::param, 0, 0., "FM Air"}, {3703, At::off, 48}}, l2, r2, 64);
        CHECK (l == airy && l2 == airy);
        Instance saved, back;
        saved.setup (motion);
        saved.setup ({{"FM Width", .33}, {"FM Focus", .98}, {"FM Release Mix", -.42}, {"FM Air", .64}, {"FM Pitch Drop", .72}, {"FM Drop Time", .61}});
        const auto state = savedState (saved);
        loadState (back, state);
        CHECK (back.value ("FM Width") > .32 && back.value ("FM B1 Phase") > .35 && back.value ("FM Mix Sweep") < -.68);
        CHECK (back.value ("FM Release Mix") < -.41 && back.value ("FM Focus") > .97);
        CHECK (back.value ("FM Air") > .63);
        CHECK (back.value ("FM Pitch Drop") > .71 && back.value ("FM Drop Time") > .60);
        loadState (back, stateWithout (state, {237, 238}));
        CHECK (back.value ("FM Pitch Drop") == 0. && back.value ("FM Air") > .63);
        loadState (back, stateWithout (state, {236}));
        CHECK (back.value ("FM Air") == 0. && back.value ("FM Focus") > .97);
        loadState (back, stateWithout (state, {234, 235, 236}));
        CHECK (back.value ("FM Width") > .32 && back.value ("FM Release Mix") == 0 && back.value ("FM Focus") == 0);
        loadState (back, stateWithout (state, {230, 231, 232, 233, 234, 235, 236}));
        CHECK (back.value ("FM Width") == 0 && back.value ("FM Mix Sweep") == 0 && back.value ("FM B1 Phase") == 0);
    }
    // Switch in and out of independent table reads and the single-carrier
    // drive path. A host split must not affect the ramps or phase history.
    for (const char* key : { "moving-bass", "moving-bass-lite" })
    {
        Instance a, b;
        CHECK (a.loadPreset (key) && b.loadPreset (key));
        const std::vector<At> events {
            { 11, At::on, 48, 1.0 }, { 317, At::param, 0, .71, "Data H" },
            { 855, At::param, 0, 0., "Data H" }, { 1067, At::param, 0, 0., "Amp Drive" },
            { 1241, At::param, 0, .83, "Amp Drive" }, { 2123, At::param, 0, .26, "Data G" },
            { 2386, At::param, 0, 0., "Data G" }, { 3141, At::param, 0, .7, "FM B Level" },
            { 4049, At::param, 0, .25, "FM B Level" }, { 22501, At::off, 48 }
        };
        a.render (.6, events, l, r, 37);
        b.render (.6, events, l2, r2, 64);
        CHECK (finite (l) && peak (l) > .01 && l == l2 && r == r2);
    }
    // Each note latches its own times. Turning a knob should affect the
    // next strike without changing the pitch or sweep of a held note.
    for (const char* time : { "FM Drop Time", "FM Sweep Time" })
    {
        Instance a, b;
        for (auto* m : { &a, &b })
        {
            CHECK (m->loadPreset ("moving-bass"));
            m->setup ({{"FM Mix Sweep", .6}, {"FM Drop Time", .55}, {"FM Sweep Time", .55}});
        }
        a.render (.15, {{11, At::on, 48}, {529, At::param, 0, .36, time}, {1573, At::on, 55}}, l, r, 37);
        b.render (.15, {{11, At::on, 48}, {1573, At::on, 55}}, l2, r2, 64);
        CHECK (finite (l) && finite (l2) && std::equal (l.begin(), l.begin() + 1573, l2.begin()) && l != l2);
    }
    // A one-frame host cannot render ahead. Compare it with volume changes
    // inside a control step, including notes and edits on the same frame.
    for (uint32_t block : { 37u, 64u })
    {
        Instance a, b;
        for (auto* m : { &a, &b })
        {
            CHECK (m->loadPreset ("moving-bass"));
            m->setup ({{"FM A Mode", 1}, {"FM B Mode", 1}, {"FM Width", .45}});
        }
        std::vector<At> events;
        for (uint64_t i = 0; i < 512; ++i)
        {
            events.push_back ({ i, At::param, 0, .25 + .01 * (i % 53), "Volume" });
            if (i == 9 || i == 287) events.push_back ({ i, At::on, 48 });
            if (i == 47) events.push_back ({ i, At::on, 55 });
            if (i == 61) events.push_back ({ i, At::param, 0, .83, "Amp Drive" });
            if (i == 94) events.push_back ({ i, At::param, 0, .38, "Data H" });
            if (i == 143 || i == 327) events.push_back ({ i, At::off, 48 });
            if (i == 251) events.push_back ({ i, At::off, 55 });
        }
        a.render (.01, events, l, r, 1);
        b.render (.01, events, l2, r2, block);
        CHECK (finite (l) && finite (r) && peak (l) > .01 && l == l2 && r == r2);
    }
    // Compare whole control steps with a host that cannot run ahead.
    // The mode is latched on strike, even when it changes before key-up.
    for (const char* preset : { "moving-bass", "moving-bass-lite" })
        for (bool gated : { false, true })
        {
            Instance a, b;
            for (auto* m : { &a, &b })
            {
                CHECK (m->loadPreset (preset));
                m->setup ({{"FM B Mode", gated ? 1. : 0.}});
            }
            std::vector<At> events;
            for (int k = 0; k < 8; ++k) events.push_back ({ 0, At::on, 48 + 2 * k });
            events.push_back ({ 175, At::param, 0, gated ? 0. : 1., "FM B Mode" });
            for (uint64_t i = 256; i < 320; ++i)
                events.push_back ({ i, At::param, 0, .45 + .01 * (i % 8), "Volume" });
            events.push_back ({ 1671, At::off, 48 });
            events.push_back ({ 1671, At::midi, 0, 0., "", { 0x80, 50, 64 } });
            events.push_back ({ 1679, At::midi, 0, 0., "", { 0x90, 52, 0 } });
            events.push_back ({ 1683, At::param, 0, .61, "Volume" });
            events.push_back ({ 1683, At::off, 54 });
            events.push_back ({ 1689, At::on, 48, .75 });
            events.push_back ({ 1701, At::off, 48 });
            events.push_back ({ 1727, At::param, 0, .9, "FM B Level" });
            events.push_back ({ 1856, At::param, 0, .2, "FM B Level" });
            for (int k = 4; k < 8; ++k) events.push_back ({ 1927, At::off, 48 + 2 * k });
            a.render (.1, events, l, r, 1);
            b.render (.1, events, l2, r2, 64);
            CHECK (finite (l) && finite (r) && peak (l) > .01 && l == l2 && r == r2);
        }
    // Alternate matching and unequal velocities as the filter leaves and
    // re-enters bypass. Splitting a gain ramp must preserve both channels.
    {
        Instance a, b;
        const std::vector<At> events {
            { 0, At::on, 48, .8 }, { 0, At::on, 52, .8 }, { 0, At::on, 55, .3 }, { 0, At::on, 60, .8 },
            { 64, At::param, 0, .21, "Volume" }, { 96, At::param, 0, .94, "Volume" },
            { 128, At::param, 0, .43, "Filter Freq" }, { 352, At::param, 0, .54, "Volume" },
            { 384, At::param, 0, .18, "Volume" }, { 391, At::off, 52 },
            { 517, At::param, 0, 1., "Filter Freq" }, { 704, At::param, 0, .85, "Volume" },
            { 839, At::off, 48 }, { 864, At::param, 0, .45, "Volume" }, { 960, At::on, 52, .3 },
            { 1024, At::param, 0, .64, "Filter Freq" }, { 1120, At::param, 0, .77, "Volume" }
        };
        a.render (.05, events, l, r, 1);
        b.render (.05, events, l2, r2, 64);
        CHECK (finite (l) && finite (r) && peak (l) > .01 && l == l2 && r == r2);
    }
    // Offset is additive in ratio units. Two settings for the same ratio
    // must null. Verify the new controls also survive old and new states.
    {
        Instance a, b, loaded;
        a.setup (patch);
        b.setup (patch);
        a.setup ({{"Data C", 6. / 22.}, {"FM A Offset", .5}});
        b.setup ({{"Data C", 7. / 22.}});
        a.render (.25, {{0, At::on, 48}}, l, r, 37);
        b.render (.25, {{0, At::on, 48}}, l2, r2, 64);
        CHECK (l == l2 && r == r2);
        a.setup ({{"FM Chorus", .71}, {"FM Chorus Rate", 1.25}, {"FM Chorus Depth", 1.5}});
        const auto state = savedState (a);
        loadState (loaded, state);
        CHECK (loaded.value ("FM A Offset") == .5 && loaded.value ("FM Chorus") > .7);
        CHECK (loaded.value ("FM Chorus Depth") == 1.5 && loaded.value ("FM Chorus Rate") == 1.25);
        loadState (loaded, stateWithout (state, {239, 240, 241, 242}));
        CHECK (loaded.value ("FM A Offset") == 0. && loaded.value ("FM Chorus") == 0.);
    }
    for (int rate : {8000, 44100, 48000, 192000})
    {
        std::vector<float> reference;
        for (unsigned block : {1u, 37u, 64u, 128u, 4096u})
        {
            Instance bus (rate);
            bus.setup (patch);
            bus.setup ({{"FM A Offset", .26}, {"FM Chorus", .87}, {"FM Chorus Depth", 2.}, {"FM Chorus Rate", 3.}});
            bus.render (.25, {{11, At::on, 48}, {297, At::param, 0, -0.5, "FM A Offset"},
                              {331, At::param, 0, 0., "FM Chorus Depth"}, {651, At::param, 0, .1, "FM Chorus Rate"},
                              {747, At::param, 0, 1.3, "FM Chorus Depth"}, {813, At::on, 51},
                              {1053, At::off, 48}, {1527, At::param, 0, 0., "FM Chorus"}}, l, r, block);
            CHECK (l == r && finite (l) && peak (l, 11) > .001);
            if (block == 1) reference = l;
            else CHECK (l == reference);
        }
    }
    // Chorus uses the silent part of the delay to replace old history.
    // Fill past the wrap, reset, and compare to an empty ring while both
    // taps cross integer delays and host blocks split the startup interval.
    for (int rate : {8000, 44100, 48000, 192000, 768000})
    {
        Instance used (rate), fresh (rate);
        for (Instance* m : {&used, &fresh})
        {
            m->setup (patch);
            m->setup ({{"FM Chorus", 1.}, {"FM Chorus Depth", 2.}, {"FM Chorus Rate", 3.}});
        }
        used.render (4096.5 / rate, {{0, At::on, 71}}, l, r, 64);
        used.plugin->reset (used.plugin);
        fresh.plugin->reset (fresh.plugin);
        const std::vector<At> strike {{7, At::on, 43}, {277, At::param, 0, 0., "FM Chorus Depth"},
                                      {885, At::param, 0, 2., "FM Chorus Depth"}, {2019, At::on, 58}};
        used.render (4631.5 / rate, strike, l, r, 37);
        fresh.render (4631.5 / rate, strike, l2, r2, 64);
        CHECK (finite (l) && peak (l) > 0 && l == r && l == l2 && r == r2);
    }
    // A reflected return must be audible in mono. Depth and rate
    // independently change that return, but do nothing on a dry patch.
    {
        const std::vector<At> tone {{9, At::on, 49}, {550, At::on, 56}};
        Instance dry, bypass, moving, fixed, faster;
        for (auto* m : {&dry, &bypass, &moving, &fixed, &faster}) m->setup (patch);
        bypass.setup ({{"FM Chorus Rate", 2.}, {"FM Chorus Depth", .4}});
        for (auto* m : {&moving, &fixed, &faster}) m->setup ({{"FM Chorus", .85}});
        fixed.setup ({{"FM Chorus Depth", 0.}});
        faster.setup ({{"FM Chorus Rate", 2.}});
        dry.render (.17, tone, l, r, 64);
        bypass.render (.17, tone, l2, r2, 37);
        CHECK (l == l2 && r == r2);
        moving.render (.17, tone, l2, r2, 37);
        CHECK (l != l2 && l2 == r2);
        for (auto* m : {&fixed, &faster})
        {
            m->render (.17, tone, l, r, 128);
            CHECK (l != l2 && l == r);
        }
    }
    // A fresh V2 pitch envelope starts on each note, including one
    // starting between control ticks. Return to the key after the fall.
    for (int rate : {44100, 48000})
    {
        std::vector<float> expected;
        for (unsigned block : {1u, 37u, 64u, 257u})
        {
            Instance drop (rate);
            drop.setup (pureSine);
            drop.setup ({{"FM Pitch Drop", .5}, {"FM Drop Time", .52}});
            drop.render (.23, {{11, At::on, 69}, {513, At::param, 0, 0., "FM Pitch Drop"}}, l, r, block);
            CHECK (l == r && finite (l));
            CHECK (frequency (l, 100, 480, rate) > 1400.);
            CHECK (std::fabs (frequency (l, 5000, 9500, rate) - 440.) < 2.);
            if (block == 1) expected = l;
            else CHECK (expected == l);
        }
        for (bool first : {false, true})
        {
            Instance flat (rate), bypass (rate);
            for (auto* x : {&flat, &bypass})
            {
                x->setup (pureSine);
                x->setup ({{"Data J", first ? 0. : 1.}});
            }
            bypass.setup ({{"FM Pitch Drop", 1.}, {"FM Drop Time", first ? .52 : 0.}});
            flat.render (.18, {{7, At::on, 69}}, l, r);
            bypass.render (.18, {{7, At::on, 69}}, l2, r2);
            CHECK (l == l2 && r == r2);
        }
    }
    // Full-velocity FM Bell, including the closely spaced high notes with the largest peaks.
    for (int rate : { 44100, 48000 })
        for (bool cluster : { false, true })
        {
            Instance m (rate);
            CHECK (m.loadPreset ("fm-bell"));
            std::vector<At> notes;
            int key = rate == 44100 ? 80 : 84;
            for (int k : { 48, 52, 55, 59, 62, 65, 69, 72 })
                notes.push_back ({ 0, At::on, cluster ? key++ : k, 1.0 });
            m.render (1.2, notes, l, r, 64);
            CHECK (peak (l) > 0.1 && peak (l) < 0.9 && peak (r) > 0.1 && peak (r) < 0.9);
        }
    // B1 should halve in amplitude
    // at half envelope on either envelope path, with no steady tone underneath.
    for (int route : { 7, 8 })
        for (bool fast : { false, true })
        {
            double amplitude[3];
            for (int k = 0; k < 3; ++k)
            {
                Instance m;
                m.setup (pureSine);
                m.setup ({ { "Data A", (route - 1) / 7.0 }, { "Data H", 1.0 }, { "Data D", 3.0 / 22.0 },
                           { "FM B Level", 43.0 / 127.0 }, { "FM B Attack", 0.0 }, { "FM B End", 0.5 * k },
                           { "FM B Decay", fast ? 0.0 : 0.3 } });
                m.render (0.4, { { 0, At::on, 69, 1.0 } }, l, r);
                amplitude[k] = rms (l, 12000, 14400);
            }
            CHECK (amplitude[2] > 0.01 && amplitude[0] < 1e-5);
            CHECK (std::fabs (amplitude[1] / amplitude[2] - 0.5) < 0.005);
        }
    // B2 alone on X beside C in 8. With C at 440 Hz and B2 at 880 Hz,
    // full DETUNE raises B2 by an eighth of the key frequency (55 Hz).
    {
        Instance m;
        m.setup (pureSine);
        m.setup ({ { "Data A", 1.0 }, { "Data B", 3.0 / 22.0 }, { "Data I", 6.0 / 22.0 }, { "Data F", 1.0 },
                   { "FM B Level", 1.0 }, { "FM B Attack", 0.0 }, { "FM B End", 1.0 } });
        m.render (0.5, { { 0, At::on, 69, 1.0 } }, l, r);
        const auto a = bins (l, 12000);
        CHECK (a[11] > 0.01 && a[23] > 0.01 && a[23] > 4 * a[21]);
    }
    // FDBK: B1 alone (algorithm 8's Y), a sine, then a saw's harmonics around 3/10.
    {
        Instance m;
        m.setup (pureSine);
        m.setup ({ { "Data A", 1.0 }, { "Data H", 1.0 }, { "FM B Level", 0.33 }, { "FM B Attack", 0.0 }, { "FM B End", 1.0 } });
        for (const bool saw : { false, true })
        {
            m.setup ({ { "Data G", saw ? 0.3 : 0.0 } });
            m.render (0.5, { { 0, At::on, 69, 1.0 } }, l, r);
            const auto a = bins (l, 12000);
            for (size_t k = 2; k <= 6; ++k)
            {
                const double part = a[11 * k] / a[11] * (double) k; // 1 for a saw's
                CHECK (saw ? part > 0.5 && part < 1.3 : part < 0.01);
            }
            m.render (1.0, { { 0, At::off, 69 } }, l, r);
        }
    }
    // Bright and high, what folds back below 18 kHz (the half-band's edge) stays far under the tone, where the first
    // engine's does not.
    {
        double folded[2];
        for (int engine = 0; engine < 2; ++engine)
        {
            Instance m;
            m.setup ({ { "Data A", 0.0 }, { "Data B", 6.0 / 22.0 }, { "Data C", 8.0 / 22.0 }, { "Data F", 0.0 }, { "FM A Level", 0.8 }, { "FM A End", 1.0 },
                       { "FM B Level", 0.0 }, { "Data J", (double) engine } });
            m.render (0.5, { { 0, At::on, 81, 1.0 } }, l, r);
            const auto a = bins (l, 12000);
            double in = 0.0, off = 0.0;
            for (size_t k = 1; k < 450; ++k) (k % 22 ? off : in) += a[k] * a[k];
            folded[engine] = 10.0 * std::log10 (off / in);
        }
        std::printf ("  FM TONE's folding on a bright 1760 Hz note: V1 %.1f dB, V2 %.1f dB\n", folded[0], folded[1]);
        CHECK (folded[1] < -50.0 && folded[0] > folded[1] + 20.0);
    }
    // Detuned from 1:1 the two drift through each other; the offset that would swing with them is taken out.
    {
        Instance m;
        m.setup ({ { "Data A", 0.0 }, { "Data F", 0.5 }, { "FM A Level", 0.5 }, { "FM A End", 1.0 }, { "FM B Level", 0.0 } });
        m.render (4.0, { { 0, At::on, 69, 1.0 } }, l, r);
        for (size_t at = 24000; at + 4800 <= l.size(); at += 4800)
        {
            double mean = 0.0;
            for (size_t i = at; i < at + 4800; ++i) mean += l[i] / 4800.0;
            CHECK (std::fabs (mean) < 0.06);
        }
    }
    // Strike a second key on an ALGO change between grid points. Y switches
    // from B1 to A for both voices even if the host splits the next frame.
    {
        const std::vector<At> change { { 0, At::on, 48, 1.0 }, { 1003, At::param, 0, 4.0 / 7.0, "Data A" }, { 1003, At::on, 55, 0.8 } };
        auto play = [&] (uint32_t block, std::vector<float>& left, std::vector<float>& right) {
            Instance m;
            m.setup ({ { "Data A", 0.0 }, { "Data H", 1.0 }, { "FM A Level", 0.0 }, { "FM B Level", 0.7 } });
            m.render (0.06, change, left, right, block);
        };
        play (4096, l, r);
        play (1, l2, r2);
        CHECK (finite (l) && peak (l, 1003) > 0.01 && l == l2 && r == r2);
    }
    // Every algorithm at any block size, its Data, ENGINE and HARM moving under held notes.
    for (int a = 0; a < 8; ++a)
    {
        std::vector<std::vector<float>> takes;
        for (const uint32_t block : { 128u, 1u, 37u, 4096u })
        {
            Instance m;
            m.setup ({ { "Data A", a / 7.0 }, { "Data F", 0.4 }, { "Data G", 0.5 }, { "Data H", 0.4 }, { "FM A Level", 0.6 }, { "FM B Level", 0.7 },
                       { "Amp Drive", a % 2 ? 0.4 : 0.0 } });
            std::vector<At> events = notes;
            for (uint64_t k = 0; k < 24; ++k)
                events.push_back ({ 1000 + k * 701, At::param, 0, (double) (k * 5 % 12) / 11.0, k % 4 == 3 ? "Data E" : k % 4 == 2 ? "Data I" : k % 4 == 1 ? "Data G" : "FM B Level" });
            events.push_back ({ 20011, At::param, 0, 0.0, "Data J" });
            events.push_back ({ 22013, At::param, 0, 1.0, "Data J" });
            m.render (0.8, events, l, r, block);
            CHECK (finite (l) && peak (l) > 0.1 && peak (l) < 2.5);
            takes.push_back (l);
        }
        for (size_t k = 1; k < takes.size(); ++k)
            if (takes[k] != takes[0]) std::printf ("FAIL algorithm %d plays differently at another block size\n", a + 1), ++failures;
    }
}

// TERRAIN to RESO KICK and RAW TONE on their second engine (src/tones.h). A new one of them is on it, and an older
// project on the first.
void toneEngines()
{
    std::vector<float> l, r, l2, r2;
    auto same = [] (const std::vector<float>& a, const std::vector<float>& b) { return a == b; };
    for (const int machine : { 7, 9, 10, 11, 12, 13, 14, 15, 16, 17 })
    {
        const std::string name = machines[machine], engine = machine == 17 ? "Data K" : "Data J";
        const std::vector<std::pair<std::string, double>> kind { { "Machine", (double) machine } };
        auto on = [&] (Instance& m, double which) { m.setup (kind), m.setup ({ { engine, which } }); };
        std::vector<At> tune;
        for (uint64_t b = 0; b < 5; ++b)
        {
            const int key = (machine == 17 ? 34 : 45) + (int) (b * 7 % 12);
            tune.push_back ({ b * 9001, At::on, key, b % 2 ? 0.6 : 1.0 }), tune.push_back ({ b * 9001 + 8000, At::off, key });
        }
        // The two are two sounds, kept through a save. An older project, which has no ENGINE in it, plays the first.
        std::vector<std::vector<float>> both;
        for (const double which : { 0.0, 1.0 })
        {
            Instance m, back;
            m.setup (kind);
            CHECK (m.text (engine) == "V2");
            m.setup ({ { engine, which } });
            m.plugin->reset (m.plugin); // (ORGAN's wheels turn from there)
            m.render (1.2, tune, l, r);
            CHECK (finite (l) && peak (l) > 0.05 && peak (l) < 2.0);
            both.push_back (l);
            loadState (back, savedState (m));
            CHECK (back.text (engine) == (which > 0.0 ? "V2" : "V1"));
            back.plugin->reset (back.plugin);
            back.render (1.2, tune, l2, r2);
            if (! same (l, l2) || ! same (r, r2)) std::printf ("FAIL %s on engine %.0f is not the same after a save\n", name.c_str(), which), ++failures;
            if (which > 0.0) continue;
            Instance old;
            loadState (old, stateWithout (savedState (m), machine == 17 ? std::vector<uint32_t> { 35 } : std::vector<uint32_t> { 33, 34, 35 }));
            CHECK (old.text (engine) == "V1");
            old.render (1.2, tune, l2, r2);
            CHECK (same (l, l2) && same (r, r2));
        }
        if (same (both[0], both[1])) std::printf ("FAIL %s: its two engines are the same\n", name.c_str()), ++failures;
        // Let go (or struck, and left), a note that starts anywhere in a sub-block comes to an end, wherever its Data are.
        for (const uint64_t at : { 0u, 7u, 33u })
            for (const double data : { -1.0, 0.0, 1.0 })
            {
                Instance m;
                on (m, 1.0);
                if (data >= 0.0)
                    for (int k = 1; k < 8; ++k) // (a decay of ten seconds is not one that is stuck)
                        if (! (data > 0.0 && ((machine == 7 && k == 2) || (machine == 17 && (k == 3 || k == 4))))) m.setup ({ { dataNames[k], data } });
                m.render (4.0, { { at, At::on, 48, 1.0 }, { 20000, At::off, 48 } }, l, r);
                CHECK (finite (l) && peak (l) < 2.5);
                if (peak (l, 3 * 48000) != 0.0) std::printf ("FAIL %s still sounds at %.1f\n", name.c_str(), data), ++failures;
            }
        // It plays out on the engine it was struck with; the next takes the new one.
        {
            Instance m, turned;
            on (m, 1.0), on (turned, 1.0);
            m.render (0.5, { { 0, At::on, 45, 1.0 }, { 12000, At::off, 45 } }, l, r);
            turned.render (0.5, { { 0, At::on, 45, 1.0 }, { 700, At::param, 0, 0.0, engine }, { 12000, At::off, 45 } }, l2, r2);
            CHECK (same (l, l2));
        }
        // The top of the keyboard, at every rate a host may ask for.
        for (const double rate : { 8000.0, 22050.0, 48000.0, 768000.0 })
            for (const double data : { -1.0, 1.0 })
            {
                Instance m (rate);
                on (m, 1.0);
                if (data >= 0.0)
                    for (int k = 0; k < 8; ++k) m.setup ({ { dataNames[k], data } });
                m.render (rate > 100000.0 ? 0.05 : 0.3, { { 0, At::on, 127, 1.0 }, { 900, At::on, 111, 1.0 }, { 1700, At::on, 12, 1.0 } }, l, r);
                if (! finite (l) || peak (l) > 4.0) std::printf ("FAIL %s runs away at %.0f Hz\n", name.c_str(), rate), ++failures;
            }
        // The same at any block size, its Data, its ENGINE, the bend and the notes moving, at three rates.
        for (const double rate : { 48000.0, 44100.0, 96000.0 })
        {
            std::vector<At> events;
            for (uint64_t b = 0; b < 9; ++b)
            {
                const int key = (machine == 17 ? 34 : 45) + (int) (b * 5 % 24);
                events.push_back ({ b * 4307 + b % 5, At::on, key, b % 2 ? 0.5 : 1.0 }), events.push_back ({ b * 4307 + 6011, At::off, key });
            }
            for (uint64_t k = 0; k < 48; ++k) events.push_back ({ 500 + k * 811, At::param, 0, (double) (k * 7 % 12) / 11.0, k % 9 < 8 ? dataNames[k % 9] : "Data I" });
            events.push_back ({ 15013, At::param, 0, 0.0, engine }), events.push_back ({ 24011, At::param, 0, 1.0, engine });
            std::vector<std::vector<float>> takes;
            for (const uint32_t block : { 128u, 1u, 37u, 4096u })
            {
                Instance m (rate);
                on (m, 1.0);
                m.render (1.0, events, l, r, block);
                CHECK (finite (l) && peak (l) > 0.03 && peak (l) < 2.5);
                takes.push_back (l);
            }
            for (size_t k = 1; k < takes.size(); ++k)
                if (! same (takes[k], takes[0])) std::printf ("FAIL %s plays differently at another block size\n", name.c_str()), ++failures;
        }
    }
    // KIT: a slot's ENGINE is its own, RESO KICK's on K.
    for (const auto& [slotMachine, engine] : { std::pair<double, const char*> { 7, " Data J" }, { 8, " Data J" }, { 9, " Data J" }, { 10, " Data J" }, { 11, " Data K" } })
    {
        Instance a, b;
        for (Instance* m : { &a, &b }) m->setup ({ { "Machine", 8 } }), m->setup ({ { "Kit 1 Machine", slotMachine }, { "Kit 2 Machine", slotMachine } });
        CHECK (a.text (std::string ("Kit 1") + engine) == "V2");
        b.setup ({ { std::string ("Kit 1") + engine, 0.0 } });
        for (const int key : { 37, 36 })
        {
            a.render (0.5, { { 0, At::on, key, 1.0 }, { 9000, At::off, key } }, l, r);
            b.render (0.5, { { 0, At::on, key, 1.0 }, { 9000, At::off, key } }, l2, r2);
            CHECK (same (l, l2) == (key == 37) && peak (l) > 0.05);
        }
    }

    // PLUCK hears its own string only, whatever an earlier note left in the memory: struck, slid down twice, and TUNE and
    // POSITION moved to where it has to look further back than it has played.
    for (const int key : { 33, 55, 71, 78, 83, 90 })
        for (const double rate : { 44100.0, 48000.0, 96000.0 })
        {
            Instance used (rate), fresh (rate);
            for (Instance* m : { &used, &fresh })
            {
                m->setup ({ { "Machine", 13 } }), m->setup ({ { "Data E", 1.0 }, { "Data H", 1.0 } });
                std::vector<At> before; // the same earlier notes (the pick's noise follows their count), all but silent on one
                for (uint64_t k = 0; k < 16; ++k)
                    before.push_back ({ k * 300, At::on, (int) (12 + k * 5), m == &used ? 1.0 : 0.01 }), before.push_back ({ 12000 + k, At::off, (int) (12 + k * 5) });
                m->render (0.4, before, l, r);
            }
            for (Instance* m : { &used, &fresh }) m->plugin->reset (m->plugin), m->setup ({ { "Data A", 1.0 } });
            const std::vector<At> tune { { 0, At::on, key, 1.0 }, { 700, At::param, 0, 0.6, "Data A" }, { 800, At::param, 0, 0.0, "Data A" }, { 9000, At::param, 0, 1.0, "Data A" },
                                         { 12000, At::on, key + 5, 0.4 }, { 15000, At::param, 0, 0.0, "Data A" } };
            used.render (0.5, tune, l, r), fresh.render (0.5, tune, l2, r2);
            if (! same (l, l2)) std::printf ("FAIL PLUCK at %d plays what an earlier note left (%.0f Hz)\n", key, rate), ++failures;
        }
    // What moves while a note sounds leaves no step in it: PULSAR's FORMANT and pitch, RESO KICK's TONE across its top.
    auto step = [&] (int machine, std::vector<std::pair<std::string, double>> data, const char* moved, double lo, double hi, bool moves) {
        Instance m;
        m.setup ({ { "Machine", (double) machine } }), m.setup (data);
        std::vector<At> events { { 0, At::on, machine == 17 ? 36 : 33, 1.0 } };
        for (uint64_t k = 1; k < 40; ++k)
            if (moves) events.push_back ({ k * 480, At::param, 0, k % 2 ? lo : hi, moved });
        m.render (0.4, events, l, r);
        double most = 0.0;
        for (size_t i = 481; i < l.size(); ++i) most = std::max (most, (double) std::fabs (l[i] - l[i - 1]));
        return most;
    };
    const std::vector<std::pair<std::string, double>> bare { { "Data E", 0.0 }, { "Data B", 0.4 } }, open { { "Data H", 0.0 }, { "Data I", 1.0 } };
    {
        const double still = step (15, bare, "Data B", 0.38, 0.42, false), formant = step (15, bare, "Data B", 0.38, 0.42, true), pitch = step (15, bare, "Data A", 0.48, 0.52, true);
        if (formant > 1.6 * still || pitch > 1.6 * still) std::printf ("FAIL PULSAR steps: still %.3f, FORMANT %.3f, TUNE %.3f\n", still, formant, pitch), ++failures;
    }
    {
        const double still = step (17, open, "Data I", 0.9, 0.95, false), tone = step (17, open, "Data I", 0.85, 0.95, true);
        if (tone > 2.0 * still) std::printf ("FAIL RESO KICK steps: still %.4f, TONE %.4f\n", still, tone), ++failures;
    }
    // ORGAN: two keys on one wheel are in step, a bend under the first or not, and PERC turned on under
    // a held key waits for the next.
    for (const bool bent : { false, true })
    {
        Instance m;
        m.setup ({ { "Machine", 16 } }), m.setup ({ { "Data A", 1.0 }, { "Data B", 0.0 }, { "Data C", 1.0 }, { "Volume", 0.3 } });
        std::vector<At> events { { 0, At::on, 60, 1.0 }, { 48000, At::on, 72, 1.0 } };
        if (bent)
            for (uint64_t k = 0; k < 30; ++k) events.push_back ({ 5001 + k * 477, At::midi, 0, 0, "", { 0xe0, 0, (uint8_t) (k == 29 ? 64 : 127) } });
        m.render (2.0, events, l, r);
        auto level = [&] (size_t from) { // of the wheel they share: C, 85 teeth to 104, 16 of them to a turn, 20 turns a second
            const double w = 2.0 * 3.14159265358979323846 * (20.0 * 85.0 / 104.0 * 16.0) / 48000.0;
            double re = 0.0, im = 0.0;
            for (size_t i = 0; i < 24000; ++i) re += l[from + i] * std::cos (w * (double) i) * (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * (double) i / 24000.0)), im += l[from + i] * std::sin (w * (double) i) * (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * (double) i / 24000.0));
            return std::sqrt (re * re + im * im);
        };
        const double times = level (60000) / level (22000);
        if (std::fabs (times - 2.0) > 0.03) std::printf ("FAIL ORGAN's shared wheel is %.3f times as loud with two keys%s\n", times, bent ? ", after a bend" : ""), ++failures;
    }
    {
        Instance plain, turned;
        for (Instance* m : { &plain, &turned }) m->setup ({ { "Machine", 16 } }), m->plugin->reset (m->plugin);
        plain.render (1.0, { { 0, At::on, 60, 1.0 } }, l, r);
        turned.render (1.0, { { 0, At::on, 60, 1.0 }, { 20000, At::param, 0, 0.25, "Data I" } }, l2, r2);
        CHECK (same (l, l2));
    }
    // A project from before any ENGINE, its unused Data I and J left anywhere by a host: the first engines, and RESO KICK's
    // TONE and ACCENT as they were.
    for (const int machine : { 0, 1, 7, 9, 13, 16, 17 })
    {
        Instance now, was, back;
        std::vector<uint32_t> late { 35 };
        for (uint32_t slot = 0; slot < 8; ++slot) late.push_back (100 + 16 * slot + 13);
        for (Instance* m : { &now, &was }) m->setup ({ { "Machine", 8 }, { "Kit 1 Machine", 8 }, { "Kit 2 Machine", 11 } }), m->setup ({ { "Machine", (double) machine } });
        for (Instance* m : { &now, &was }) m->setup ({ { "Data I", m == &was ? 0.7 : machine == 17 ? 0.7 : 0.0 }, { "Data J", m == &was ? 1.0 : machine == 17 ? 1.0 : 0.0 }, { "Data K", 0.0 } });
        for (Instance* m : { &now, &was }) m->setup ({ { "Kit 1 Data J", m == &was ? 1.0 : 0.0 }, { "Kit 2 Data I", 0.4 }, { "Kit 2 Data J", 0.9 }, { "Kit 2 Data K", 0.0 } });
        loadState (back, stateWithout (savedState (was), late));
        for (const char* name : { "Data J", "Kit 1 Data J", "Kit 2 Data I", "Kit 2 Data J", "Kit 2 Data K" })
            if (back.value (name) != now.value (name)) std::printf ("FAIL %s of an old project on machine %d: %.2f, not %.2f\n", name, machine, back.value (name), now.value (name)), ++failures;
        CHECK (machine == 17 ? back.value ("Data I") == now.value ("Data I") : true);
    }

    // How far what is not the note's own harmonics lies under it, on a held 880 Hz key: V1's folding, and V2's.
    auto folded = [&] (int machine, std::vector<std::pair<std::string, double>> data, double which) {
        Instance m;
        m.setup ({ { "Machine", (double) machine } }), m.setup (data), m.setup ({ { "Data J", which } });
        m.render (0.6, { { 0, At::on, 81, 1.0 } }, l, r); // 880 Hz: the 22nd of 40 Hz
        double in = 0.0, off = 0.0;
        for (size_t k = 1; k < 450; ++k)
        {
            double re = 0.0, im = 0.0;
            for (size_t i = 0; i < 1200; ++i)
            {
                const double w = 2.0 * 3.14159265358979323846 * (double) (k * i % 1200) / 1200.0;
                re += l[14400 + i] * std::cos (w), im += l[14400 + i] * std::sin (w);
            }
            (k % 22 ? off : in) += re * re + im * im;
        }
        return 10.0 * std::log10 (off / in);
    };
    const struct { const char* what; int machine; std::vector<std::pair<std::string, double>> data; double under; } bright[] = {
        { "TERRAIN's DUNE at full WARP", 9, { { "Data A", 0.6 }, { "Data F", 1.0 }, { "Data G", 0.0 }, { "Data H", 0.0 } }, -45.0 },
        { "PHASEBEND's saw", 10, { { "Data A", 0.02 }, { "Data B", 0.5 }, { "Data C", 0.0 }, { "Data E", 0.0 }, { "Data F", 0.0 }, { "Data G", 0.0 }, { "Data H", 0.0 } }, -45.0 },
        { "PULSAR's plain train", 15, { { "Data C", 0.0 }, { "Data F", 0.0 }, { "Data G", 0.0 } }, -30.0 },
    };
    for (const auto& b : bright)
    {
        const double v1 = folded (b.machine, b.data, 0.0), v2 = folded (b.machine, b.data, 1.0);
        std::printf ("  %s, false tones on an 880 Hz key: V1 %.1f dB, V2 %.1f dB\n", b.what, v1, v2);
        CHECK (v2 < b.under && v2 < v1 - 10.0);
    }
    // DRIVE runs at twice the rate on every second engine, so that it does not fold a bright note back either.
    {
        const std::vector<std::pair<std::string, double>> saw { { "Data A", 0.02 }, { "Data B", 0.5 }, { "Data C", 0.0 }, { "Data E", 0.0 }, { "Data F", 0.0 },
                                                                { "Data G", 0.0 }, { "Data H", 0.0 }, { "Amp Drive", 1.0 } };
        const double v1 = folded (10, saw, 0.0), v2 = folded (10, saw, 1.0);
        std::printf ("  PHASEBEND's saw at full DRIVE, false tones on an 880 Hz key: V1 %.1f dB, V2 %.1f dB\n", v1, v2);
        CHECK (v2 < -27.0 && v2 < v1 - 10.0); // (at the plain rate -18)
    }
    // How much of a note lies above the `above`th harmonic, in dB of the whole.
    auto high = [&] (int machine, double velocity, int key, double above) {
        Instance m;
        m.setup ({ { "Machine", (double) machine } }), m.setup ({ { "LFO Depth", 0.0 } });
        m.render (0.5, { { 0, At::on, key, velocity } }, l, r);
        const double turn = 2.0 * 3.14159265358979323846 * 440.0 * std::exp2 ((key - 69) / 12.0) * above / 48000.0;
        const double a = std::tan (0.5 * turn), g = 1.0 / (1.0 + a * (a + 1.4142135623731)), a1 = g, a2 = a * g; // a second-order high-pass there
        double s1 = 0.0, s2 = 0.0, all = 0.0, over = 0.0;
        for (const float x : l)
        {
            const double v = a1 * s1 + a2 * (x - s2), y = s2 + a * v;
            s1 = 2.0 * v - s1, s2 = 2.0 * y - s2;
            const double top = x - 1.4142135623731 * v - y;
            all += x * x, over += top * top;
        }
        return 10.0 * std::log10 (over / all);
    };
    // A soft note is mellower, and not only quieter; ORGAN, whose keys are switches, and RAW TONE are the same.
    for (const int machine : { 9, 10, 11, 12, 13, 14, 15 })
    {
        const double hard = high (machine, 1.0, 48, 20.0), soft = high (machine, 0.3, 48, 20.0);
        if (soft > hard - 0.7) std::printf ("FAIL %s: struck softly %.1f dB of it is high, struck hard %.1f\n", machines[machine], soft, hard), ++failures;
        ++checks;
    }
    CHECK (std::fabs (high (7, 1.0, 48, 4.0) - high (7, 0.3, 48, 4.0)) < 0.01);
    // ORGAN's lowest wheels have an edge, the third harmonic, and the others are as plain as they were.
    {
        auto edge = [&] (int key) { // 16' alone, soft enough for the valve to leave it be
            Instance m;
            m.setup ({ { "Machine", 16 } });
            for (int k = 0; k < 8; ++k) m.setup ({ { dataNames[k], k == 0 ? 1.0 : 0.0 } });
            m.render (1.2, { { 0, At::on, key, 1.0 } }, l, r);
            double level[2] {};
            const double hz = 440.0 * std::exp2 ((key - 12 - 69) / 12.0);
            for (int k = 0; k < 2; ++k)
            {
                double re = 0.0, im = 0.0;
                for (size_t i = 0; i < 48000; ++i)
                {
                    const double w = 2.0 * 3.14159265358979323846 * hz * (k ? 3.0 : 1.0) * (double) i / 48000.0, window = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * (double) i / 48000.0);
                    re += l[9600 + i] * std::cos (w) * window, im += l[9600 + i] * std::sin (w) * window;
                }
                level[k] = std::sqrt (re * re + im * im);
            }
            return 20.0 * std::log10 (level[1] / level[0]);
        };
        const double low = edge (36), mid = edge (60);
        if (low < -21.0 || low > -15.0 || mid > -40.0) std::printf ("FAIL ORGAN's third harmonic: %.1f dB on a low key, %.1f on a middle one\n", low, mid), ++failures;
        ++checks;
    }
    // ORGAN: PERC is the first key's alone, and the wheels turn whether or not a key is down.
    {
        Instance plain, perc;
        for (Instance* m : { &plain, &perc }) m->setup ({ { "Machine", 16 } });
        perc.setup ({ { "Data I", 0.25 } });
        for (Instance* m : { &plain, &perc }) m->plugin->reset (m->plugin);
        plain.render (1.5, { { 0, At::on, 60, 1.0 } }, l, r);
        perc.render (1.5, { { 0, At::on, 60, 1.0 } }, l2, r2);
        CHECK (! same (l, l2));
        plain.render (0.5, { { 0, At::on, 64, 1.0 } }, l, r); // held 60: no percussion on 64
        perc.render (0.5, { { 0, At::on, 64, 1.0 } }, l2, r2);
        double worst = 0.0;
        for (size_t i = 0; i < l.size(); ++i) worst = std::max (worst, (double) std::fabs (l[i] - l2[i]));
        CHECK (worst < 1e-3); // (what is left of the first key's)
    }
}

// What every second engine goes through on its way out (src/finish.h): the filter, DRIVE, the amp and the pan, all of it
// moving, the same at any block size, and DRIVE turned on and off under a note leaves no step.
void finishing()
{
    std::vector<float> l, r;
    for (int machine = 0; machine < machineCount; ++machine)
        for (const double which : { 0.5, 1.0 })
        {
            if (machine == 8 || (which == 0.5 && ! (machine >= 1 && machine <= 6))) continue; // (V2 is 1, MD and AR 0.5 and 1)
            std::vector<At> events;
            for (uint64_t b = 0; b < 8; ++b)
                events.push_back ({ b * 5003 + b % 5, At::on, 40 + (int) (b * 5 % 24), b % 2 ? 0.5 : 1.0 }), events.push_back ({ b * 5003 + 4001, At::off, 40 + (int) (b * 5 % 24) });
            static const char* const moved[] { "Amp Drive", "Filter Freq", "Filter Reso", "Amp Drive", "Filter Env", "Volume", "Amp Drive", "Filter Decay", "Amp Decay", "Filter Freq", "Filter Attack" };
            for (uint64_t k = 0; k < 66; ++k)
            {
                const char* what = moved[k % 11];
                const double to = (double) (k * 7 % 12) / 11.0;
                events.push_back ({ 301 + k * 617, At::param, 0, std::strcmp (what, "Amp Drive") == 0 && k % 2 ? 0.0 : std::strcmp (what, "Filter Freq") == 0 && k % 4 == 1 ? 1.0 : to, what });
            }
            std::vector<float> first, firstRight;
            for (const uint32_t block : { 128u, 1u, 37u, 4096u })
            {
                Instance m;
                m.setup ({ { "Machine", (double) machine } }), m.setup ({ { machine == 17 ? "Data K" : "Data J", which }, { "Filter Freq", 0.6 }, { "Filter Env", 0.4 } });
                m.render (0.95, events, l, r, block);
                CHECK (finite (l) && peak (l) > 0.02 && peak (l) < 4.0);
                if (block == 128u) first = l, firstRight = r;
                else if (l != first || r != firstRight) std::printf ("FAIL %s, engine %.1f: the filter and DRIVE differ at block %u\n", machines[machine], which, block), ++failures;
                ++checks;
            }
        }
    // On a plain tone the third difference is next to nothing but where something steps.
    auto steps = [&] (double drive, bool toggled) {
        Instance m;
        m.setup ({ { "Machine", 16 } }), m.setup ({ { "LFO Depth", 0.0 } });
        std::vector<At> events { { 0, At::on, 60, 1.0 } };
        if (toggled) events.push_back ({ 24003, At::param, 0, drive, "Amp Drive" }), events.push_back ({ 36011, At::param, 0, 0.0, "Amp Drive" });
        else m.setup ({ { "Amp Drive", drive } });
        m.render (1.0, events, l, r);
        double most = 0.0;
        for (size_t i = 20003; i < l.size(); ++i) most = std::max (most, (double) std::fabs (l[i] - 3.0f * l[i - 1] + 3.0f * l[i - 2] - l[i - 3]));
        return most;
    };
    for (const double drive : { 0.02, 1.0 })
    {
        const double still = steps (drive, false), turned = steps (drive, true);
        if (turned > still + 0.06) std::printf ("FAIL DRIVE to %.2f and back steps: %.4f, against %.4f held\n", drive, turned, still), ++failures;
        ++checks;
    }
}

// The drums on their three engines: V1, which older projects, the kits from before and a new drum play, and MD and AR
// (src/drums.h).
void drumEngines()
{
    std::vector<float> l, r, l2, r2;
    std::vector<uint32_t> engines { 33, 34, 35 }; // Data I to K: the machine's, then each slot's
    for (uint32_t s = 0; s < 8; ++s)
        for (uint32_t field = 11; field < 14; ++field) engines.push_back (100 + s * 16 + field);
    auto same = [] (const std::vector<float>& a, const std::vector<float>& b) { return a == b; };
    const std::pair<const char*, double> choices[] = { { "V1", 0.0 }, { "MD", 0.5 }, { "AR", 1.0 } };
    std::vector<At> pattern;
    for (int b = 0; b < 16; ++b) pattern.push_back ({ (uint64_t) b * 5003, At::on, 36 + b * 5 % 8, b % 3 ? 0.6 : 1.0 });

    // A new KIT's drums are on V1 and its last pad, RAW TONE, on V2. An older one, which has nothing in its slots'
    // ENGINE, is on V1 throughout. Each slot has its own, and keeps it through a save.
    for (const bool older : { false, true })
    {
        Instance first, m;
        first.setup ({ { "Machine", 8 } });
        CHECK (first.text ("Kit 8 Data J") == "V2");
        if (older) first.setup ({ { "Kit 8 Data J", 0.0 } });
        first.render (2.0, pattern, l, r);
        m.setup ({ { "Kit 1 Data J", 1.0 } });
        loadState (m, older ? stateWithout (savedState (first), engines) : savedState (first));
        m.render (2.0, pattern, l2, r2);
        CHECK (same (l, l2) && same (r, r2));
        for (int s = 1; s <= 8; ++s) CHECK (m.text ("Kit " + std::to_string (s) + " Data J") == (s == 8 && ! older ? "V2" : "V1"));
    }
    {
        Instance mixed, back;
        mixed.setup ({ { "Machine", 8 } });
        mixed.setup ({ { "Kit 1 Data J", 1.0 }, { "Kit 2 Data J", 0.5 } });
        loadState (back, savedState (mixed));
        CHECK (back.text ("Kit 1 Data J") == "AR" && back.text ("Kit 2 Data J") == "MD" && back.text ("Kit 3 Data J") == "V1");
        // A slot's ENGINE is that slot's alone.
        for (int key = 36; key < 44; ++key)
        {
            Instance a, b;
            a.setup ({ { "Machine", 8 } }), b.setup ({ { "Machine", 8 } });
            b.setup ({ { "Kit 1 Data J", 1.0 }, { "Kit 2 Data J", 0.5 } });
            a.render (0.5, { { 0, At::on, key, 1.0 } }, l, r);
            b.render (0.5, { { 0, At::on, key, 1.0 } }, l2, r2);
            CHECK (same (l, l2) == (key >= 38));
        }
    }
    // The presets from before are on V1; the two new kits all on one of the others.
    {
        Instance m;
        for (const char* key : { "kick", "long-kick", "snare", "clap", "closed-hat", "open-hat", "cymbal", "cowbell", "fm-tom" })
            CHECK (m.loadPreset (key) && m.text ("Data J") == "V1");
        for (const auto& [key, engine] : { std::pair<const char*, const char*> { "kit", "V1" }, { "kit-explorer", "V1" }, { "kit-low-wire", "V1" },
                                           { "kit-chrome", "MD" }, { "kit-ember", "AR" } })
        {
            CHECK (m.loadPreset (key));
            for (int s = 2; s <= 4; ++s) CHECK (m.text ("Kit " + std::to_string (s) + " Data J") == engine);
            m.render (2.0, pattern, l, r);
            CHECK (finite (l) && peak (l) > 0.2 && peak (l) < 1.5);
        }
    }
    for (int machine = 1; machine <= 6; ++machine)
    {
        const std::vector<std::pair<std::string, double>> kind { { "Machine", (double) machine } };
        const std::string name = machines[machine];
        auto on = [&] (Instance& m, double engine) { m.setup (kind), m.setup ({ { "Data J", engine } }); };
        // A new one is on V1; the three are three sounds; an older project (no Data I or J) opens on V1.
        std::vector<std::vector<float>> three;
        for (const auto& [text, engine] : choices)
        {
            Instance m, back;
            m.setup (kind);
            CHECK (m.text ("Data J") == "V1");
            m.setup ({ { "Data J", engine } });
            CHECK (m.text ("Data J") == text);
            m.render (1.0, pattern, l, r);
            three.push_back (l);
            loadState (back, savedState (m));
            CHECK (back.text ("Data J") == text);
            if (engine != 0.0) continue;
            Instance old;
            loadState (old, stateWithout (savedState (m), { 33, 34 }));
            back.render (1.0, pattern, l, r);
            old.render (1.0, pattern, l2, r2);
            CHECK (same (l, l2) && old.text ("Data J") == "V1");
        }
        CHECK (! same (three[0], three[1]) && ! same (three[1], three[2]) && ! same (three[0], three[2]));

        for (const double engine : { 0.5, 1.0 })
        {
            // A hit that starts anywhere in a sub-block comes to an end: exact silence, its voice free.
            for (const double mode : { 0.0, 1.0 })
                for (const uint64_t at : { 0u, 7u, 31u, 33u })
                {
                    Instance m;
                    on (m, engine);
                    if (machine == 4 || machine == 5) m.setup ({ { "Data A", mode } });
                    else if (mode > 0.0) continue;
                    m.render (6.0, { { at, At::on, 60, 1.0 } }, l, r);
                    CHECK (finite (l) && peak (l) > 0.1 && peak (l) < 1.2 && peak (l, 5 * 48000) == 0.0);
                }
            // It plays out on the engine it was struck with; the next hit takes the new one.
            for (const double other : { 0.0, 1.5 - engine })
            {
                Instance m, turned;
                on (m, engine), on (turned, engine);
                m.render (0.5, { { 0, At::on, 60, 1.0 } }, l, r);
                turned.render (0.5, { { 0, At::on, 60, 1.0 }, { 700, At::param, 0, other, "Data J" } }, l2, r2);
                CHECK (same (l, l2));
                turned.render (0.5, { { 0, At::on, 60, 1.0 } }, l2, r2);
                CHECK (! same (l, l2));
            }
            // The same at any block size, its Data and ENGINE moving under the hits, at three rates.
            for (const double rate : { 48000.0, 44100.0, 96000.0 })
            {
                std::vector<At> events;
                for (uint64_t b = 0; b < 12; ++b) events.push_back ({ b * 3307 + b % 5, At::on, 55 + (int) b % 4, b % 2 ? 0.5 : 1.0 });
                for (uint64_t k = 0; k < 40; ++k) events.push_back ({ 500 + k * 911, At::param, 0, (double) (k * 7 % 12) / 11.0, dataNames[k % 8] });
                events.push_back ({ 15013, At::param, 0, 1.5 - engine, "Data J" }), events.push_back ({ 20011, At::param, 0, 0.0, "Data J" });
                events.push_back ({ 25013, At::param, 0, engine, "Data J" });
                std::vector<std::vector<float>> takes;
                for (const uint32_t block : { 128u, 1u, 37u, 4096u })
                {
                    Instance m (rate);
                    on (m, engine);
                    m.render (1.0, events, l, r, block);
                    CHECK (finite (l) && peak (l) > 0.05 && peak (l) < 2.5);
                    takes.push_back (l);
                }
                for (size_t k = 1; k < takes.size(); ++k)
                    if (! same (takes[k], takes[0])) std::printf ("FAIL %s plays differently at another block size\n", name.c_str()), ++failures;
            }
        }
        // FM DRUM's FDBK (Data I) is heard on MD and AR alone.
        if (machine == 6)
            for (const auto& [text, engine] : choices)
            {
                Instance plain, fed;
                on (plain, engine), on (fed, engine);
                fed.setup ({ { "Data I", 1.0 } });
                plain.render (0.5, pattern, l, r);
                fed.render (0.5, pattern, l2, r2);
                CHECK (same (l, l2) == (engine == 0.0));
            }
    }
    // What the two are for. MD's kick is the same every time, to the last bit; AR's never quite.
    for (const double engine : { 0.5, 1.0 })
    {
        Instance m;
        m.setup ({ { "Machine", 1 } });
        m.setup ({ { "Data J", engine }, { "Data E", 0.0 } }); // CLICK has noise in it
        m.render (2.0, { { 0, At::on, 60, 1.0 }, { 48000, At::on, 60, 1.0 } }, l, r);
        CHECK (std::equal (l.begin(), l.begin() + 24000, l.begin() + 48000) == (engine == 0.5));
    }
    // The hats' weight: V1's at the top of hearing, the other two's where their machines' are, MD's band ending near 10 kHz.
    {
        Instance m;
        double centre[3];
        for (int engine = 0; engine < 3; ++engine)
        {
            m.setup ({ { "Machine", 0 } });
            m.setup ({ { "Machine", 4 } });
            m.setup ({ { "Data J", choices[engine].second } });
            m.render (1.0, { { 0, At::on, 60, 1.0 } }, l, r);
            double weight = 0.0, sum = 0.0;
            for (size_t k = 1; k < 480; ++k) // 50 Hz apart, over the first 20 ms
            {
                double re = 0.0, im = 0.0;
                for (size_t i = 0; i < 960; ++i)
                {
                    const double w = 2.0 * 3.14159265358979323846 * (double) (k * i % 960) / 960.0;
                    re += l[i] * std::cos (w), im += l[i] * std::sin (w);
                }
                weight += (re * re + im * im) * (double) k * 50.0, sum += re * re + im * im;
            }
            centre[engine] = weight / sum;
        }
        std::printf ("  HI-HAT's centre of weight: V1 %.1f kHz, MD %.1f kHz, AR %.1f kHz\n", centre[0] / 1000.0, centre[1] / 1000.0, centre[2] / 1000.0);
        CHECK (centre[1] > 6500.0 && centre[1] < 9000.0 && centre[2] > 7500.0 && centre[2] < 10500.0 && centre[2] < 0.8 * centre[0]);
    }
    // MD's kick is a click, then a drum: the click does not know TUNE, and is over before the drum starts.
    {
        std::vector<float> low, high;
        for (const double tune : { 0.2, 0.8 })
        {
            Instance m;
            m.setup ({ { "Machine", 1 } });
            m.setup ({ { "Data J", 0.5 }, { "Data A", tune } });
            m.render (0.2, { { 0, At::on, 60, 1.0 } }, tune < 0.5 ? low : high, r);
        }
        float click = 0.0f;
        for (size_t i = 0; i < 280; ++i) click = std::max (click, std::fabs (low[i]));
        CHECK (click > 0.5f && std::equal (low.begin(), low.begin() + 280, high.begin()) && ! std::equal (low.begin() + 400, low.begin() + 4000, high.begin() + 400));
    }
    // MD's closed hat holds its level, then shuts; AR's is a stick and a quieter ring behind it.
    for (const double engine : { 0.5, 1.0 })
    {
        Instance m;
        m.setup ({ { "Machine", 4 } });
        m.setup ({ { "Data J", engine } });
        m.render (0.5, { { 0, At::on, 60, 1.0 } }, l, r);
        double hit = 0.0, body = 0.0;
        for (size_t i = 0; i < 192; ++i) hit += l[i] * l[i], body += l[i + 960] * l[i + 960];
        CHECK (engine == 0.5 ? body > 0.4 * hit && body < 2.5 * hit : body > 0.002 * hit && body < 0.08 * hit);
    }
    // PUNCH KICK leaves no offset behind its drive, and lands on TUNE (AR: within its looseness, 5 cents).
    for (const double engine : { 0.5, 1.0 })
    {
        Instance m;
        m.setup ({ { "Machine", 1 } });
        m.setup ({ { "Data J", engine }, { "Data A", 0.5 }, { "Data B", 0.85 }, { "Data F", 1.0 } });
        m.render (1.5, { { 0, At::on, 60, 1.0 } }, l, r);
        double mean = 0.0;
        for (size_t i = 12000; i < 36000; ++i) mean += l[i] / 24000.0;
        CHECK (std::fabs (mean) < 0.01 && std::fabs (frequency (l, 24000, 48000, 48000) - std::sqrt (28.0 * 140.0)) < 1.5);
    }
}

void drums (const char* out)
{
    for (int machine = 1; machine <= 7; ++machine)
    {
        Instance m;
        OutEvents events;
        std::vector<float> l, r;
        m.setup ({ { "Machine", (double) machine } }, &events);
        // A new machine: Data A-H take its defaults, and the host is told.
        int told = 0;
        for (const auto& [id, value] : events.values)
            if (id >= 1 && id <= 8)
            {
                ++told;
                CHECK (std::fabs (value - m.value (dataNames[id - 1])) < 1e-6);
            }
        CHECK (told == 8);
        // It sounds (a note-off at once changes nothing: drums ring out), ends, and goes quiet.
        m.render (6.0, { { 0, At::on, 60, 1.0 }, { 10, At::off, 60 } }, l, r);
        CHECK (finite (l) && peak (l) > 0.1 && peak (l) < 2.0);
        CHECK (rms (l, 0, 4800) > 0.01);
        CHECK (peak (l, 5 * 48000) < 0.001);
        CHECK (m.last == CLAP_PROCESS_CONTINUE_IF_NOT_QUIET);
        // A new hit chokes the last, without a click: the jump between samples stays small.
        m.render (1.0, { { 0, At::on, 60, 1.0 }, { 4800, At::on, 60, 0.3 } }, l, r);
        double jump = 0.0;
        for (size_t i = 4790; i < 4800 + 200; ++i) jump = std::max (jump, (double) std::fabs (l[i] - l[i - 1]));
        CHECK (finite (l));
        if (machine == 1) CHECK (jump < 0.3); // the kick: no step as the last one goes (its click is noise up to 0.1)
        // Each machine's own render, for the ears.
        std::vector<At> groove;
        for (int b = 0; b < 8; ++b) groove.push_back ({ (uint64_t) b * 12000, At::on, 60, b % 2 ? 0.6 : 1.0 });
        m.render (3.0, groove, l, r);
        std::string name = machines[machine];
        std::replace (name.begin(), name.end(), '/', '-');
        std::replace (name.begin(), name.end(), ' ', '-');
        writeWav ((std::string (out) + "/demo-" + std::to_string (machine) + "-" + name + ".wav").c_str(), l, r, 48000);
    }

    // BD lands on TUNE once its sweep is done.
    Instance bd;
    std::vector<float> l, r;
    bd.setup ({ { "Machine", 1 } });
    bd.setup ({ { "Data A", 0.5 }, { "Data B", 0.85 }, { "Data E", 0.0 }, { "Data F", 0.0 } }); // TUNE 0.5: sqrt (28 * 140) Hz, long, no click
    bd.render (1.0, { { 0, At::on, 60, 1.0 } }, l, r);
    CHECK (std::fabs (frequency (l, 9600, 24000, 48000) - std::sqrt (28.0 * 140.0)) < 1.5);
    CHECK (crossingRate (l, 0, 480, 48000) > crossingRate (l, 9600, 24000, 48000) * 2.0); // the sweep starts high

    // HH: open rings longer than closed.
    Instance hh;
    hh.setup ({ { "Machine", 4 } });
    hh.render (1.0, { { 0, At::on, 60, 1.0 } }, l, r);
    const double closed = rms (l, 9600, 14400);
    hh.setup ({ { "Data A", 1.0 } });
    hh.render (1.0, { { 0, At::on, 60, 1.0 } }, l, r);
    CHECK (rms (l, 9600, 14400) > closed * 4.0);
}

void kit (const char* out)
{
    Instance m;
    OutEvents events;
    std::vector<float> l, r;
    m.setup ({ { "Machine", 8 } }, &events);
    CHECK (events.values.empty()); // KIT keeps Data A-H as they were (its sounds are the slots')
    // Each of its keys plays its slot (the other pads and the banks: padsAndBanks).
    for (int k = 36; k < 44; ++k)
    {
        m.render (0.4, { { 0, At::on, k, 1.0 } }, l, r);
        CHECK (peak (l) > 0.02 && finite (l));
        m.render (2.0, {}, l, r);
    }
    // Pan: hard left leaves the right side silent.
    m.setup ({ { "Kit 1 Pan", -1.0 } });
    m.render (0.4, { { 0, At::on, 36, 1.0 } }, l, r);
    CHECK (peak (l) > 0.1 && peak (r) == 0.0);
    m.setup ({ { "Kit 1 Pan", 0.0 } });
    m.render (2.0, {}, l, r);
    // A slot's new machine: its Data reset, the host told.
    OutEvents slotEvents;
    m.setup ({ { "Kit 3 Machine", 5 } }, &slotEvents); // EFM DRUM (BD 0 .. GND 6)
    int told = 0;
    for (const auto& [id, value] : slotEvents.values)
        if (id >= 100 + 2 * 16 + 1 && id <= 100 + 2 * 16 + 8) ++told;
    CHECK (told == 8 && m.text ("Kit 3 Data A").find ("Hz") != std::string::npos); // PITCH, EFM DRUM's
    m.setup ({ { "Kit 3 Machine", 2 } });
    // The closed hat (slot 4) chokes the open one (slot 5).
    m.render (1.0, { { 0, At::on, 40, 1.0 } }, l, r);
    const double ringing = rms (l, 9600, 14400);
    m.render (2.0, {}, l, r);
    m.render (1.0, { { 0, At::on, 40, 1.0 }, { 2400, At::on, 39, 0.01 } }, l, r);
    CHECK (rms (l, 9600, 14400) < ringing * 0.1);
    m.render (2.0, {}, l, r);
    // A groove for the ears.
    std::vector<At> groove;
    const int pattern[16] = { 36, 39, 40, 39, 37, 39, 40, 39, 36, 36, 41, 39, 37, 42, 43, 38 };
    for (int b = 0; b < 32; ++b) groove.push_back ({ (uint64_t) b * 6000, At::on, pattern[b % 16], b % 4 == 0 ? 1.0 : 0.7 });
    m.render (4.5, groove, l, r);
    CHECK (finite (l) && peak (l) > 0.2 && peak (l) < 3.0);
    writeWav ((std::string (out) + "/demo-kit.wav").c_str(), l, r, 48000);
}

// The repeating period by autocorrelation: the lag (in samples) between `lo` and `hi` that best matches the window.
double period (const std::vector<float>& x, size_t from, size_t len, int lo, int hi)
{
    // Normalized correlation at each lag; the shortest lag within 2 % of the best (a period, not two of them).
    std::vector<double> score ((size_t) (hi + 1), -1.0);
    double best = -1.0;
    double e0 = 0.0;
    for (size_t i = from; i < from + len; ++i) e0 += (double) x[i] * x[i];
    for (int lag = lo; lag <= hi; ++lag)
    {
        double c = 0.0, e = 0.0;
        for (size_t i = from; i < from + len; ++i) c += (double) x[i] * x[i + (size_t) lag], e += (double) x[i + (size_t) lag] * x[i + (size_t) lag];
        score[(size_t) lag] = e > 0.0 && e0 > 0.0 ? c / std::sqrt (e * e0) : -1.0;
        best = std::max (best, score[(size_t) lag]);
    }
    for (int lag = lo; lag <= hi; ++lag)
        if (score[(size_t) lag] >= best - 0.02 && (lag == hi || score[(size_t) lag] >= score[(size_t) lag + 1]))
            return (double) lag;
    return (double) lo;
}

// The second barrage: TERRAIN, PHASE, VOX, MODAL, PLUCK, GENDY, PULSAR, ORGAN, and KICK.
void barrage (const char* out)
{
    std::vector<float> l, r;
    for (int machine = 9; machine < machineCount; ++machine)
    {
        Instance m;
        OutEvents events;
        m.setup ({ { "Machine", (double) machine } }, &events);
        int told = 0;
        for (const auto& [id, value] : events.values) told += (id >= 1 && id <= 8) || (id >= 33 && id <= 35);
        CHECK (told == 11); // a new machine: Data A-K take its defaults, the host told
        const int key = machine == 17 ? 36 : 57;
        m.render (1.5, { { 0, At::on, key, 1.0 }, { 36000, At::off, key } }, l, r);
        if (! finite (l) || peak (l) < 0.05 || peak (l) > 2.0)
            std::printf ("FAIL %s: peak %.3f\n", machines[machine], peak (l)), ++failures;
        m.render (4.0, {}, l, r); // let go: released, damped or decayed, it ends
        if (peak (l, 3 * 48000) > 0.001 || m.last != CLAP_PROCESS_CONTINUE_IF_NOT_QUIET)
            std::printf ("FAIL %s does not end: peak %.5f\n", machines[machine], peak (l, 3 * 48000)), ++failures;
        std::vector<At> phrase;
        const int notes[8] = { 45, 52, 57, 60, 64, 57, 52, 48 };
        for (int b = 0; b < 8; ++b)
        {
            const int k = machine == 17 ? 36 + (b % 4) * 2 : notes[b];
            phrase.push_back ({ (uint64_t) b * 18000, At::on, k, b % 2 ? 0.7 : 1.0 });
            phrase.push_back ({ (uint64_t) b * 18000 + 15000, At::off, k });
        }
        m.render (5.0, phrase, l, r);
        CHECK (finite (l) && peak (l) < 2.5);
        writeWav ((std::string (out) + "/demo-" + std::to_string (machine) + "-" + machines[machine] + ".wav").c_str(), l, r, 48000);
    }

    // On the note: ORGAN's 8' alone, PHASE bent nowhere (a cosine), GENDY's points still (a sine of sixteen), MODAL's
    // string, PLUCK's string, and by their periods TERRAIN, VOX and PULSAR.
    auto pitched = [&] (int machine, const std::vector<std::pair<std::string, double>>& values, int key, double want, double tolerance,
                        bool byPeriod, double from = 0.3) {
        Instance m;
        m.setup ({ { "Machine", (double) machine } });
        m.setup (values);
        m.render (1.2, { { 0, At::on, key, 1.0 } }, l, r);
        const size_t at = (size_t) (from * 48000);
        const double hz = byPeriod ? 48000.0 / period (l, at, 4096, 40, 960) : frequency (l, at, at + 24000, 48000);
        if (std::fabs (hz - want) > want * tolerance) std::printf ("FAIL %s pitch %.2f Hz, wanted %.2f\n", machines[machine], hz, want), ++failures;
        ++checks;
    };
    pitched (16, { { "Data A", 0 }, { "Data B", 0 }, { "Data C", 1 } }, 57, 220.0, 0.005, false);
    pitched (10, { { "Data A", 0.5 }, { "Data B", 0.5 / 6.0 }, { "Data C", 0.5 }, { "Data E", 0 }, { "Data F", 0 } }, 57, 220.0, 0.005, false);
    pitched (14, { { "Data A", 1.0 }, { "Data B", 0 }, { "Data C", 0 }, { "Data E", 1 } }, 57, 220.0, 0.01, false);
    pitched (12, { { "Data B", 0 }, { "Data C", 0 }, { "Data D", 0.2 }, { "Data E", 0.5 }, { "Data F", 0.3 }, { "Data G", 0 } }, 57, 220.0, 0.02, false);
    pitched (13, { { "Data C", 0.3 } }, 45, 110.0, 0.01, true);
    pitched (9, {}, 57, 220.0, 0.01, true);
    pitched (11, {}, 45, 110.0, 0.01, true);
    pitched (15, {}, 57, 220.0, 0.01, true);
    pitched (11, { { "Data A", 36.0 / 48.0 } }, 45, 220.0, 0.01, true); // VOX's TUNE: +12 semitones
    // KICK follows the note from C2 an octave at a time once its bend is done.
    {
        Instance m;
        m.setup ({ { "Machine", 17 } });
        m.setup ({ { "Data D", 0.8 }, { "Data H", 0 } }); // long, clean
        m.render (1.0, { { 0, At::on, 36, 1.0 } }, l, r);
        const double low = frequency (l, 14400, 30000, 48000);
        m.render (1.0, { { 0, At::on, 48, 1.0 } }, l, r);
        const double high = frequency (l, 14400, 30000, 48000);
        CHECK (std::fabs (high / low - 2.0) < 0.06);
        CHECK (std::fabs (low - 30.0 * std::pow (250.0 / 30.0, 0.35)) < 2.0); // PITCH's default at C2
        // ACCENT: at 0 every hit the same, at full the velocity reaches all the way.
        m.setup ({ { "Data J", 0.0 } });
        m.render (0.5, { { 0, At::on, 36, 0.3 } }, l, r);
        const double soft = rms (l, 0, 9600);
        m.render (0.5, { { 0, At::on, 36, 1.0 } }, l, r);
        CHECK (std::fabs (rms (l, 0, 9600) / soft - 1.0) < 0.01);
        m.setup ({ { "Data J", 1.0 } });
        m.render (0.5, { { 0, At::on, 36, 0.3 } }, l, r);
        const double accented = rms (l, 0, 9600);
        m.render (0.5, { { 0, At::on, 36, 1.0 } }, l, r);
        CHECK (accented / rms (l, 0, 9600) < 0.5);
        CHECK (m.text ("Data I").back() == 'k' && m.text ("Data J") == "100" && m.text ("Data A").find ("Hz") != std::string::npos);
    }
    // PULSAR at full DENSITY: pulses eight octaves below the note, a rhythm with silence between.
    {
        Instance m;
        m.setup ({ { "Machine", 15 } });
        m.setup ({ { "Data C", 1.0 } });
        m.render (3.0, { { 0, At::on, 69, 1.0 } }, l, r);
        int loud = 0, windows = 0;
        for (size_t at = 0; at + 480 <= l.size(); at += 480, ++windows) loud += rms (l, at, at + 480) > 0.01;
        CHECK (loud > 0 && loud < windows / 5);
    }
    // KIT's new slot machines: KICK, MODAL, PLUCK, VOX and PULSAR, each sounding; VOX and PULSAR stopped by note-off,
    // MODAL ringing on (a slot never damps).
    {
        Instance m;
        OutEvents told;
        m.setup ({ { "Machine", 8 } });
        m.setup ({ { "Kit 1 Machine", 11 }, { "Kit 5 Machine", 7 }, { "Kit 6 Machine", 8 }, { "Kit 7 Machine", 9 }, { "Kit 8 Machine", 10 } }, &told);
        int data = 0;
        for (const auto& [id, value] : told.values) data += dataOf (id) >= 0;
        CHECK (data == 55);
        CHECK (m.text ("Kit 1 Machine") == "RESO KICK" && m.text ("Kit 1 Data I").back() == 'k');
        for (int k : { 36, 40, 41, 42, 43 })
        {
            m.render (0.6, { { 0, At::on, k, 1.0 }, { 2400, At::off, k } }, l, r);
            if (peak (l) < 0.02 || ! finite (l)) std::printf ("FAIL KIT slot key %d: peak %.3f\n", k, peak (l)), ++failures;
            if (k == 40) CHECK (rms (l, 14400, 19200) > 0.001); // MODAL rings on
            if (k >= 42) CHECK (peak (l, 24000) < 0.001);       // VOX and PULSAR released
            m.render (3.0, {}, l, r);
        }
    }
}

// Compare the same strike through each amp stage. A fresh instance repeats the mallet or pick exactly.
void struckAmpEnvelopes()
{
    constexpr uint64_t lift = 2407; // a pad lifted about 50 ms in, between control updates
    for (int machine : { 12, 13 }) // MODAL, PLUCK
    {
        auto render = [=] (std::vector<std::pair<std::string, const char*>> settings, bool liftPad, bool kitSlot = false) {
            Instance m;
            if (kitSlot)
                m.setup ({ { "Machine", 8 }, { "Kit 1 Machine", machine == 12 ? 7.0 : 8.0 } });
            else
                m.setup ({ { "Machine", machine } });
            std::vector<std::pair<std::string, double>> values;
            for (const auto& [name, text] : settings)
            {
                double v = 0.0;
                CHECK (m.params->text_to_value (m.plugin, m.id (name), text, &v));
                values.push_back ({ name, v });
            }
            m.setup (values);
            const int key = kitSlot ? 36 : 48;
            std::vector<At> notes { { 0, At::on, key } };
            if (liftPad) notes.push_back ({ lift, At::off, key });
            std::vector<float> l, r;
            m.render (0.4, notes, l, r);
            return l;
        };
        const auto held = render ({}, false);
        const auto attack = render ({ { "Amp Attack", "100ms" } }, false);
        const auto decay = render ({ { "Amp Decay", "40ms" } }, false);
        const auto hold = render ({ { "Amp Hold", "120ms" }, { "Amp Decay", "40ms" } }, false);
        CHECK (rms (attack, 240, 480) < 0.11 * rms (held, 240, 480));
        CHECK (rms (decay, 3840, 4800) == 0.0);
        CHECK (std::equal (hold.begin(), hold.begin() + 4800, held.begin()));
        CHECK (rms (hold, 3840, 4800) > 0.001 && peak (hold, 9600) == 0.0);

        const auto fast = render ({ { "Amp Release", "20ms" } }, true);
        const auto slow = render ({ { "Amp Release", "2s" } }, true);
        CHECK (std::equal (fast.begin(), fast.begin() + lift, held.begin()));
        CHECK (std::equal (slow.begin(), slow.begin() + lift, held.begin()));
        CHECK (peak (fast, lift + 1920) == 0.0);
        // The 2 s release falls by about 6 dB in 200 ms, on top of the string's own decay.
        const double natural = rms (held, lift + 9600, lift + 10080);
        const double tail = rms (slow, lift + 9600, lift + 10080);
        CHECK (natural > 0.001 && tail > 0.47 * natural && tail < 0.52 * natural);

        const auto hit = render ({ { "Amp Release", "20ms" } }, false, true);
        CHECK (render ({ { "Amp Release", "20ms" } }, true, true) == hit);
    }
}

// Melodee's screen (when built with ui/): it paints, K1-K3 follow the cursor, an edit changes a parameter and tells
// the host, the machine changes from its own row, and KIT's SLOT row turns no knob.
void screen()
{
    Instance m;
    const auto* ext = static_cast<const melodee_screen_t*> (m.plugin->get_extension (m.plugin, MELODEE_SCREEN_CLAP));
#if MACHINE_SCREEN
    CHECK (ext != nullptr);
#endif
    if (ext == nullptr)
    {
        std::printf ("  (built without the screen: its checks skipped)\n");
        return;
    }
    std::vector<uint32_t> pixels ((size_t) MELODEE_SCREEN_WIDTH * MELODEE_SCREEN_PAGE_HEIGHT, 0);
    melodee_screen_frame_t canvas {};
    canvas.pixels = pixels.data();
    canvas.width = canvas.stride = MELODEE_SCREEN_WIDTH;
    canvas.height = MELODEE_SCREEN_PAGE_HEIGHT;
    canvas.area = MELODEE_SCREEN_PAGE;
    canvas.colour = 0x46d9b0u;
    canvas.redraw_all = true;
    for (auto& pot : canvas.pots) pot = -1;
    canvas.area = MELODEE_SCREEN_STRIP;
    CHECK (!ext->draw (m.plugin, &canvas));
    canvas.area = MELODEE_SCREEN_PAGE;
    --canvas.stride;
    CHECK (!ext->draw (m.plugin, &canvas));
    ++canvas.stride;
    CHECK (ext->draw (m.plugin, &canvas));
    std::set<uint32_t> colours (pixels.begin(), pixels.end());
    CHECK (colours.size() > 8);
    canvas.redraw_all = false;
    clap_id ids[3] {};
    ext->controls (m.plugin, ids);
    CHECK (ids[0] == 0 && ids[1] == 1 && ids[2] == 2); // MACHINE, ALGO, RATIO C
    auto in = [&] (uint32_t kind, int value) {
        const melodee_screen_input_t input { kind, value, false };
        return ext->input (m.plugin, &input);
    };
    const unsigned beforeRun = screenRuns;
    CHECK (in (MELODEE_SCREEN_WHEEL, 1) && screenRuns == beforeRun);
    ext->controls (m.plugin, ids);
    CHECK (ids[0] == 1 && ids[1] == 2 && ids[2] == 3);
    const int before = rescans, wakes = processRequests, flushes = flushRequests;
    CHECK (in (MELODEE_SCREEN_PUSH, 1) && in (MELODEE_SCREEN_WHEEL, 2)); // ALGO 3 to 5
    CHECK (std::fabs (m.value ("Data A") - 4.0 / 7.0) < 1e-6 && m.text ("Data A") == "5" && rescans > before);
    // An edit also wakes a sleeping plug-in (Melodee does not call process while it sleeps) and asks for a flush.
    CHECK (processRequests > wakes && flushRequests > flushes && screenRuns > beforeRun);
    CHECK (in (MELODEE_SCREEN_PUSH, 1) && in (MELODEE_SCREEN_WHEEL, -1) && in (MELODEE_SCREEN_PUSH, 1) && in (MELODEE_SCREEN_WHEEL, 17));
    CHECK (m.value ("Machine") == 17 && m.text ("Data A").find ("Hz") != std::string::npos); // KICK, its Data reset
    std::vector<float> l, r;
    m.render (0.5, { { 0, At::on, 36, 1.0 } }, l, r);
    CHECK (peak (l) > 0.1);
    CHECK (ext->draw (m.plugin, &canvas));
    CHECK (in (MELODEE_SCREEN_WHEEL, -9)); // still editing MACHINE (its own edit keeps it): KICK to KIT
    CHECK (m.value ("Machine") == 8);
    CHECK (in (MELODEE_SCREEN_PUSH, 1));   // done
    ext->controls (m.plugin, ids);
    CHECK (ids[0] == 0 && ids[1] == CLAP_INVALID_ID && ids[2] == 100); // MACHINE, SLOT (no knob), slot 1's MACH
    canvas.redraw_all = true;
    CHECK (ext->draw (m.plugin, &canvas));
}

// KIT's pads light in their slots' colours, the slot in hand bright; other machines leave the pads to the host.
void padLights()
{
#if MACHINE_SCREEN
    { Instance without; without.setup ({ { "Machine", 8 } }); without.plugin->on_main_thread (without.plugin); CHECK (padCalls == 0); }
    mpcHost = true;
    {
        Instance m;
        const auto* ext = static_cast<const melodee_screen_t*> (m.plugin->get_extension (m.plugin, SAMPLE_SCREEN_CLAP));
        CHECK (ext != nullptr && ext == m.plugin->get_extension (m.plugin, MELODEE_SCREEN_CLAP));
        const auto turn = [&] { m.plugin->on_main_thread (m.plugin); };
        const auto bright = [] (int k) { return std::max ({ padColours[k] >> 16, padColours[k] >> 8 & 255, padColours[k] & 255 }) > 200; };
        turn();
        CHECK (! padsLit);
        m.setup ({ { "Machine", 8 } });
        turn();
        CHECK (padsLit && bright (0) && bright (8) && ! bright (1) && ! bright (9));
        std::vector<float> l, r;
        m.render (0.05, { { 0, At::on, 36 + 10, 1.0 } }, l, r); // pad 11: slot 3
        turn();
        CHECK (bright (2) && bright (10) && ! bright (0));
        const int before = padCalls;
        m.render (0.05, { { 0, At::on, 36 + 2, 1.0 } }, l, r); // the same slot: nothing to tell
        turn();
        CHECK (padCalls == before);
        const uint32_t was = padColours[2];
        m.setup ({ { "Kit 3 Machine", std::fmod (m.value ("Kit 3 Machine") + 1.0, 12.0) } });
        turn();
        CHECK (padColours[2] != was && padColours[10] == padColours[2]);
        m.setup ({ { "Machine", 1 } });
        turn();
        CHECK (! padsLit);
    }
    mpcHost = false;
#endif
}

// The host's copy of a value: a machine and a Data set in the same block leave the host the Data's value, not the
// reset's default; a machine's Data survive a visit to KIT; a choke takes its own key alone.
void hostCopies()
{
    Instance m;
    OutEvents out;
    std::vector<float> l, r;
    m.render (0.01, { { 0, At::param, 0, 1, "Machine" }, { 0, At::param, 0, 0.9, "Data B" } }, l, r, 128, &out);
    double lastB = -1.0;
    for (const auto& [id, value] : out.values)
        if (id == 2) lastB = value;
    CHECK (std::fabs (lastB - 0.9) < 1e-6 && std::fabs (m.value ("Data B") - 0.9) < 1e-6);
    m.setup ({ { "Data A", 0.9 } });          // BD tuned
    m.setup ({ { "Machine", 8 } });          // a look at KIT
    m.setup ({ { "Machine", 1 } });          // back: as it was
    CHECK (std::fabs (m.value ("Data A") - 0.9) < 1e-6);
    m.setup ({ { "Machine", 8 } });
    m.setup ({ { "Machine", 2 } });          // to another machine: its own defaults
    CHECK (std::fabs (m.value ("Data A") - 0.4) < 1e-6);
    Instance fm;
    fm.render (0.3, { { 0, At::on, 60, 1.0 }, { 0, At::on, 67, 1.0 } }, l, r);
    Events e;
    e.list.push_back ({});
    e.list.back().note = { { sizeof (clap_event_note), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_CHOKE, 0 }, -1, 0, 0, 60, 0.0 };
    std::vector<float> l2 (3840, 0.0f), r2 (3840, 0.0f);
    float* outs[2] = { l2.data(), r2.data() };
    clap_audio_buffer buffer {};
    buffer.data32 = outs;
    buffer.channel_count = 2;
    clap_process p {};
    p.frames_count = 3840;
    p.audio_outputs = &buffer;
    p.audio_outputs_count = 1;
    p.in_events = &e.in;
    OutEvents ignored;
    p.out_events = &ignored.out;
    CHECK (fm.plugin->process (fm.plugin, &p) != CLAP_PROCESS_ERROR);
    // Compare the surviving G4 with one played alone. Modulation can add
    // zero crossings even while the fundamental stays at 392 Hz.
    Instance solo;
    solo.render (0.3, { { 0, At::on, 67, 1.0 } }, l, r);
    solo.render (0.08, {}, l, r, 3840);
    CHECK (peak (l) > 0.01);
    CHECK (std::equal (l2.begin() + 1200, l2.end(), l.begin() + 1200));
    CHECK (std::equal (r2.begin() + 1200, r2.end(), r.begin() + 1200));
}

// 0.2.1: the values Machine sets itself (a new machine's Data reset, a Data value told back after one) survive a host
// that refuses them, its queue full: each is told later, once, with the value it has then and still DONT_RECORD, and
// the plug-in asks to be run again (a block when active, a flush when not). A flush with no queue at all keeps its
// reports too, and asks for no flush from inside it: a host that answered with another such flush would loop.
void refusedReports()
{
    std::vector<float> l, r;
    // The eleven Data rows `prefix` (a KIT slot's, or none) names: each told exactly once, as it is now, unrecorded, at
    // `frame` (a block's last, after its own events; a flush's 0).
    const auto toldOnce = [] (Instance& m, const OutEvents& out, const std::string& prefix, uint32_t frame) {
        CHECK (out.values.size() == 11);
        for (char k = 'A'; k <= 'K'; ++k)
        {
            const std::string name = prefix + "Data " + k;
            int seen = 0;
            for (size_t i = 0; i < out.values.size(); ++i)
                if (out.values[i].first == m.id (name))
                {
                    ++seen;
                    CHECK (out.values[i].second == m.value (name) && (out.flags[i] & CLAP_EVENT_DONT_RECORD) != 0 && out.times[i] == frame);
                }
            if (seen != 1) std::printf ("FAIL %s told %d times\n", name.c_str(), seen), ++failures;
            ++checks;
        }
    };
    // Automation to another machine (TERRAIN; KIT slot 3 from CP to EFM DRUM), Data B set after its reset on the same
    // frame, all refused; then the next block tells them.
    for (int slot : { -1, 2 })
    {
        Instance m;
        const std::string prefix = slot < 0 ? "" : "Kit " + std::to_string (slot + 1) + " ";
        m.setup ({ { "Machine", slot < 0 ? 1.0 : 8.0 } });
        OutEvents out;
        out.refuse = true;
        const int wakes = processRequests, flushes = flushRequests;
        m.render (0.01, { { 0, At::param, 0, slot < 0 ? 9.0 : 5.0, prefix + "Machine" }, { 0, At::param, 0, 0.9, prefix + "Data B" } }, l, r, 128, &out);
        CHECK (out.values.empty() && out.refused >= 11 && processRequests > wakes && flushRequests == flushes);
        CHECK (std::fabs (m.value (prefix + "Data B") - 0.9) < 1e-6);
        out.refuse = false;
        m.render (0.01, {}, l, r, 128, &out); // four blocks: the first tells them, the rest nothing more
        toldOnce (m, out, prefix, 127);
    }
    // Inactive: a flush with no queue changes the machine. Nothing is asked from inside it; a refused flush asks for
    // another; the next one with room tells all eleven, once.
    {
        Instance m;
        m.setup ({ { "Machine", 1 } });
        m.plugin->stop_processing (m.plugin);
        m.plugin->deactivate (m.plugin);
        const int wakes = processRequests, flushes = flushRequests;
        Events change, none;
        change.param (0, m.id ("Machine"), 9);
        m.params->flush (m.plugin, &change.in, nullptr);
        m.params->flush (m.plugin, &none.in, nullptr);
        CHECK (m.value ("Machine") == 9 && flushRequests == flushes && processRequests == wakes);
        OutEvents out;
        out.refuse = true;
        m.params->flush (m.plugin, &none.in, &out.out);
        CHECK (out.refused > 0 && flushRequests > flushes && processRequests == wakes);
        out.refuse = false;
        m.params->flush (m.plugin, &none.in, &out.out);
        toldOnce (m, out, "", 0);
        const int asked = flushRequests;
        m.params->flush (m.plugin, &none.in, &out.out);
        CHECK (out.values.size() == 11 && flushRequests == asked);
        CHECK (m.plugin->activate (m.plugin, m.rate, 1, 4096));
        CHECK (m.plugin->start_processing (m.plugin));
    }
    // A report kept by a flush with no queue reaches the host in the first block after activation.
    {
        Instance m;
        m.setup ({ { "Machine", 8 } });
        m.plugin->stop_processing (m.plugin);
        m.plugin->deactivate (m.plugin);
        Events change;
        change.param (0, m.id ("Kit 3 Machine"), 5);
        m.params->flush (m.plugin, &change.in, nullptr);
        CHECK (m.plugin->activate (m.plugin, m.rate, 1, 4096));
        CHECK (m.plugin->start_processing (m.plugin));
        OutEvents out;
        m.render (0.01, {}, l, r, 128, &out);
        toldOnce (m, out, "Kit 3 ", 127);
    }
    // The host's own value outlasts a retried report: after a refused change to TERRAIN, the host sets Data B at frame
    // 0 of the next block (or in the next flush), with room for everything. The last Data B it hears is its own 0.9,
    // as Machine holds it; the other Data arrive at TERRAIN's defaults.
    {
        Instance terrain;
        terrain.setup ({ { "Machine", 1 } });
        terrain.setup ({ { "Machine", 9 } });
        const auto lastHeard = [] (const OutEvents& out, clap_id id) {
            double v = -1.0;
            for (const auto& [i, value] : out.values)
                if (i == id) v = value;
            return v;
        };
        for (bool active : { true, false })
        {
            Instance m;
            m.setup ({ { "Machine", 1 } });
            if (! active)
            {
                m.plugin->stop_processing (m.plugin);
                m.plugin->deactivate (m.plugin);
            }
            OutEvents out;
            out.refuse = true;
            Events change, own;
            change.param (0, m.id ("Machine"), 9);
            own.param (0, m.id ("Data B"), 0.9);
            if (active) m.render (0.01, { { 0, At::param, 0, 9.0, "Machine" } }, l, r, 128, &out);
            else m.params->flush (m.plugin, &change.in, &out.out);
            CHECK (out.values.empty() && out.refused > 0 && m.value ("Machine") == 9);
            out.refuse = false;
            if (active) m.render (0.01, { { 0, At::param, 0, 0.9, "Data B" } }, l, r, 128, &out);
            else m.params->flush (m.plugin, &own.in, &out.out);
            CHECK (std::fabs (m.value ("Data B") - 0.9) < 1e-6);
            for (char k = 'A'; k <= 'J'; ++k)
            {
                const std::string name = std::string ("Data ") + k;
                const double heard = lastHeard (out, m.id (name));
                if (heard != m.value (name) || (k != 'B' && heard != terrain.value (name)))
                    std::printf ("FAIL %s, %s: the host last heard %.4f, Machine holds %.4f\n", active ? "a block" : "a flush", name.c_str(), heard,
                                 m.value (name)), ++failures;
                ++checks;
            }
            if (! active)
            {
                CHECK (m.plugin->activate (m.plugin, m.rate, 1, 4096));
                CHECK (m.plugin->start_processing (m.plugin));
            }
        }
    }
}

// The engine review's findings, each held to: a machine changed while notes sound (every pair, and KIT's slots)
// stays finite and bounded; MODAL in tune in the bass at 48 and 96 kHz; the same brightness at 96 kHz as at 48; no
// click from the filter coming back from bypass, nor from a stolen voice; PLUCK's low notes at 96 kHz; all notes off
// releases, all sound off chokes.
double maxJump (const std::vector<float>& x, size_t from, size_t to)
{
    double jump = 0.0;
    for (size_t i = std::max<size_t> (from, 1); i < std::min (to, x.size()); ++i) jump = std::max (jump, (double) std::fabs (x[i] - x[i - 1]));
    return jump;
}
void engineFindings()
{
    std::vector<float> l, r;
    for (int from = 0; from < machineCount; ++from)
        for (int to = 0; to < machineCount; ++to)
        {
            if (from == to) continue;
            Instance m;
            m.setup ({ { "Machine", (double) from } });
            const int key = from == 8 ? 36 : 57;
            m.render (0.25, { { 0, At::on, key, 1.0 }, { 600, At::on, from == 8 ? 40 : 64, 1.0 }, { 4000, At::param, 0, (double) to, "Machine" },
                              { 4100, At::on, to == 8 ? 38 : 60, 1.0 } }, l, r);
            if (! finite (l) || peak (l) > 4.0)
                std::printf ("FAIL %s to %s while sounding: peak %.3g\n", machines[from], machines[to], peak (l)), ++failures;
            ++checks;
        }
    {
        Instance m;
        m.setup ({ { "Machine", 8 }, { "Kit 7 Machine", 9 }, { "Kit 4 Machine", 7 } }); // VOX and MODAL slots
        for (int slotMachine = 0; slotMachine < 12; ++slotMachine)
        {
            m.render (0.1, { { 0, At::on, 42, 1.0 }, { 0, At::on, 39, 1.0 }, { 1000, At::param, 0, (double) slotMachine, "Kit 7 Machine" },
                             { 1500, At::param, 0, (double) ((slotMachine + 5) % 12), "Kit 4 Machine" } }, l, r);
            if (! finite (l) || peak (l) > 4.0) std::printf ("FAIL KIT slot to %d while sounding: peak %.3g\n", slotMachine, peak (l)), ++failures;
            ++checks;
        }
    }
    // MODAL's string in tune at C1 (48 kHz) and C1 (96 kHz): within 10 cents.
    for (double rate : { 48000.0, 96000.0 })
    {
        Instance m (rate);
        m.setup ({ { "Machine", 12 } });
        m.setup ({ { "Data B", 0 }, { "Data C", 0 }, { "Data D", 0.1 }, { "Data E", 0.5 }, { "Data F", 0.3 }, { "Data G", 0 } });
        m.render (1.5, { { 0, At::on, 24, 1.0 } }, l, r);
        const double want = 440.0 * std::pow (2.0, (24 - 69) / 12.0);
        const int lag = (int) std::lround (rate / want);
        const double hz = rate / period (l, (size_t) (0.4 * rate), 8192, lag - 200, lag + 200);
        if (std::fabs (1200.0 * std::log2 (hz / want)) > 10.0) std::printf ("FAIL MODAL C1 at %.0f Hz: %.2f Hz, wanted %.2f\n", rate, hz, want), ++failures;
        ++checks;
    }
    // FM TONE's sine at 8 kHz as loud at 96 kHz as at 48 (the open filter out of the way at both).
    {
        double level[2];
        int at = 0;
        for (double rate : { 48000.0, 96000.0 })
        {
            Instance m (rate);
            m.setup (pureSine);
            m.render (0.5, { { 0, At::on, 120, 1.0 } }, l, r);
            level[at++] = rms (l, (size_t) (0.1 * rate), (size_t) (0.4 * rate));
        }
        CHECK (std::fabs (level[1] / level[0] - 1.0) < 0.01);
    }
    // The filter coming back from bypass: no jump beyond what the tone itself makes.
    {
        double jumps[2];
        for (int withLfo = 0; withLfo < 2; ++withLfo)
        {
            Instance m;
            m.setup ({ { "Machine", 16 } });
            m.setup ({ { "Data A", 0 }, { "Data B", 0 }, { "Data C", 1 }, { "LFO Dest", 1 }, { "LFO Wave", 2 }, { "LFO Speed", 0.66 },
                       { "LFO Depth", withLfo ? 0.05 : 0.0 } });
            m.render (1.0, { { 0, At::on, 48, 1.0 } }, l, r);
            jumps[withLfo] = maxJump (l, 2400, l.size());
        }
        CHECK (jumps[1] < jumps[0] * 1.5);
    }
    // Eight held notes, then eight new ones: the voices that make room fade, none cut.
    {
        double jumps[2];
        for (int held = 0; held < 2; ++held)
        {
            Instance m;
            m.setup (pureSine);
            std::vector<At> notes;
            if (held)
                for (int k = 0; k < 8; ++k) notes.push_back ({ 0, At::on, 40 + k * 2, 0.8 });
            for (int k = 0; k < 8; ++k) notes.push_back ({ 24000, At::on, 64 + k * 2, 0.8 });
            m.render (0.6, notes, l, r);
            jumps[held] = maxJump (l, 23990, 24400);
        }
        CHECK (jumps[1] < std::max (jumps[0] * 2.0, 0.05));
    }
    // PLUCK below 23 Hz at 96 kHz (a line longer than 48 kHz's): TUNE -24 from key 41 is 21.83 Hz.
    {
        Instance m (96000.0);
        m.setup ({ { "Machine", 13 } });
        m.setup ({ { "Data A", 0.0 }, { "Data B", 0.95 }, { "Data C", 0.3 } });
        m.render (1.2, { { 0, At::on, 41, 1.0 } }, l, r);
        const double want = 440.0 * std::pow (2.0, (41 - 24 - 69) / 12.0);
        const double hz = 96000.0 / period (l, 28800, 16384, 4000, 5000);
        if (std::fabs (hz - want) > want * 0.01) std::printf ("FAIL PLUCK at 96 kHz: %.2f Hz, wanted %.2f\n", hz, want), ++failures;
        ++checks;
    }
    // CC 123 releases (the note fades over RELEASE), CC 120 chokes (gone at once).
    {
        Instance a, b;
        a.setup (pureSine);
        b.setup (pureSine);
        a.render (0.2, { { 0, At::on, 60, 1.0 }, { 4800, At::midi, 0, 0, "", { 0xb0, 123, 0 } } }, l, r);
        CHECK (rms (l, 5000, 6000) > 0.05);
        b.render (0.2, { { 0, At::on, 60, 1.0 }, { 4800, At::midi, 0, 0, "", { 0xb0, 120, 0 } } }, l, r);
        CHECK (peak (l, 5200, 9600) < 1e-4);
    }
}

// Kit Low Wire Alt: check the decay of each isolated hit, including both hats
// and the two differently damped toms, at the two common host rates.
void kitLowWire()
{
    constexpr int loMs[] = { 115, 30, 47, 18, 211, 163, 148, 77 };
    constexpr int hiMs[] = { 135, 42, 65, 27, 246, 194, 169, 95 };
    for (int rate : { 44100, 48000 })
        for (int pad = 0; pad < 8; ++pad)
        {
            Instance m (rate);
            CHECK (m.loadPreset ("kit-low-wire"));
            std::vector<float> l, r;
            m.render (1.0, { { 0, At::on, 36 + pad, 1.0 } }, l, r);
            CHECK (finite (l) && l == r && peak (l) > 0.08 && peak (l) < 0.7);
            // Ninety percent of the hit's energy should fall by the upper
            // bound, and more than ten percent should follow the lower one.
            auto energy = [&] (int ms) {
                double sum = 0.0;
                for (int i = 0; i < rate * ms / 1000; ++i) sum += (double) l[i] * l[i];
                return sum;
            };
            const double threshold = 0.9 * energy (1000);
            CHECK (energy (loMs[pad]) < threshold && energy (hiMs[pad]) >= threshold);
        }
}

void stateAndPresets()
{
    std::vector<uint8_t> saved;
    clap_ostream os { &saved, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
        auto* v = static_cast<std::vector<uint8_t>*> (s->ctx);
        v->insert (v->end(), (const uint8_t*) d, (const uint8_t*) d + n);
        return (int64_t) n;
    } };
    {
        Instance m;
        m.setup ({ { "Machine", 3 } });
        m.setup ({ { "Data A", 1.0 }, { "Data F", 0.9 }, { "Kit 2 Pan", 0.5 }, { "LFO Dest", 4 } });
        CHECK (m.state->save (m.plugin, &os));
    }
    struct Reader { const std::vector<uint8_t>* data; size_t at = 0; } reader { &saved };
    clap_istream is { &reader, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
        auto* r = static_cast<Reader*> (s->ctx);
        const uint64_t left = r->data->size() - r->at, take = std::min (left, n);
        std::memcpy (d, r->data->data() + r->at, take);
        r->at += take;
        return (int64_t) take;
    } };
    Instance back;
    CHECK (back.state->load (back.plugin, &is));
    CHECK (back.value ("Machine") == 3 && back.value ("Data A") == 1.0 && std::fabs (back.value ("Data F") - 0.9) < 1e-6); // not reset
    CHECK (back.value ("Kit 2 Pan") == 0.5 && back.value ("LFO Dest") == 4);
    std::vector<float> l, r;
    back.render (0.5, { { 0, At::on, 60, 1.0 } }, l, r);
    CHECK (back.value ("Data A") == 1.0); // still, once it plays
    // Presets: listed, each loads, each sounds.
    const auto* discovery = static_cast<const clap_preset_discovery_factory*> (entry->get_factory (CLAP_PRESET_DISCOVERY_FACTORY_ID));
    CHECK (discovery && discovery->count (discovery) == 1);
    const char* const keys[] = { "default", "fm-keys", "fm-bell", "fm-bass", "fm-pad", "acid-fm", "kick", "long-kick", "snare", "clap",
                                 "closed-hat", "open-hat", "cymbal", "cowbell", "fm-tom", "ground-sine", "kit", "terrain-drone",
                                 "terrain-bass", "phase-lead", "phase-acid", "vox-choir", "vox-knock", "marimba", "gong", "pluck-harp",
                                 "pluck-bass", "gendy-insects", "gendy-buzz", "pulsar-rhythm", "pulsar-formant", "drawbar-organ",
                                 "full-organ", "resonator-kick", "boom-kick", "kit-explorer", "kit-low-wire", "kit-chrome", "kit-ember",
                                 "moving-bass", "moving-bass-lite" };
    for (const char* key : keys)
    {
        Instance m;
        const int loaded = presetsLoaded;
        CHECK (m.loadPreset (key) && presetsLoaded == loaded + 1);
        const bool isKit = std::string (key).rfind ("kit", 0) == 0;
        m.render (1.5, { { 0, At::on, isKit ? 36 : 60, 1.0 }, { 12000, At::on, isKit ? 38 : 64, 1.0 }, { 40000, At::off, 60 }, { 40000, At::off, 64 } }, l, r);
        if (! finite (l) || peak (l) < 0.05 || peak (l) > 2.5) std::printf ("FAIL preset %s: peak %.3f\n", key, peak (l)), ++failures;
    }
    Instance m;
    CHECK (! m.loadPreset ("nothing") && presetErrors == 1);
    CHECK (m.loadPreset ("snare") && m.value ("Machine") == 2 && m.text ("Data A") == "171Hz"); // SD's TUNE
}

// KIT keeps Data A-J for the machine it was entered from, and only for it: through a preset (nobody's), a state (kept
// with it), and a state from before it was kept.
void kitAndStates()
{
    struct Bytes { std::vector<uint8_t> data; size_t at = 0; };
    auto save = [] (Instance& m) {
        Bytes b;
        clap_ostream os { &b, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
            auto* v = &static_cast<Bytes*> (s->ctx)->data;
            v->insert (v->end(), (const uint8_t*) d, (const uint8_t*) d + n);
            return (int64_t) n;
        } };
        CHECK (m.state->save (m.plugin, &os));
        return b.data;
    };
    auto load = [] (Instance& m, const std::vector<uint8_t>& data) {
        Bytes b { data };
        clap_istream is { &b, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
            auto* r = static_cast<Bytes*> (s->ctx);
            const uint64_t take = std::min<uint64_t> (r->data.size() - r->at, n);
            std::memcpy (d, r->data.data() + r->at, take);
            r->at += take;
            return (int64_t) take;
        } };
        CHECK (m.state->load (m.plugin, &is));
    };
    const char* const data[] = { "Data A", "Data B", "Data C", "Data D", "Data E", "Data F", "Data G", "Data H", "Data I", "Data J", "Data K" };
    Instance fm, bd;
    bd.setup ({ { "Machine", 1 } });
    auto same = [&] (Instance& m, Instance& as) {
        for (const char* d : data) CHECK (m.value (d) == as.value (d));
    };

    // A KIT preset, then FM TONE or BD: their own defaults, not the preset's zeros.
    for (const char* key : { "kit", "kit-explorer", "kit-low-wire" })
    {
        Instance a, b;
        CHECK (a.loadPreset (key) && b.loadPreset (key));
        a.setup ({ { "Machine", 0 } });
        b.setup ({ { "Machine", 1 } });
        same (a, fm);
        same (b, bd);
    }

    // BD tuned, then KIT, saved: back to BD it is tuned still; to FM TONE, FM TONE's defaults.
    Instance tuned;
    tuned.setup ({ { "Machine", 1 } });
    tuned.setup ({ { "Data A", 0.9 } });
    tuned.setup ({ { "Machine", 8 } });
    const std::vector<uint8_t> saved = save (tuned);
    {
        Instance back;
        load (back, saved);
        back.setup ({ { "Machine", 1 } });
        CHECK (std::fabs (back.value ("Data A") - 0.9) < 1e-6);
    }
    {
        Instance other;
        load (other, saved);
        other.setup ({ { "Machine", 0 } });
        same (other, fm);
    }
    // Saved again after a load: the machine is kept through it.
    {
        Instance back;
        load (back, saved);
        const std::vector<uint8_t> again = save (back);
        CHECK (again == saved);
    }
    // A state from before the machine was kept (its last pair gone, the count one less): leaving KIT resets.
    {
        std::vector<uint8_t> old (saved.begin(), saved.end() - 8);
        uint32_t n = 0;
        std::memcpy (&n, old.data() + 8, 4);
        --n;
        std::memcpy (old.data() + 8, &n, 4);
        Instance back;
        load (back, old);
        CHECK (back.value ("Machine") == 8);
        back.setup ({ { "Machine", 1 } });
        same (back, bd);
    }
    // A preset loaded over a KIT entered from BD: the machine is forgotten.
    {
        Instance m;
        m.setup ({ { "Machine", 1 } });
        m.setup ({ { "Machine", 8 } });
        CHECK (m.loadPreset ("kit"));
        m.setup ({ { "Machine", 1 } });
        same (m, bd);
    }
}

// The engine review's findings, held: a resonant filter rings out before a voice ends; a hit sounds the same wherever
// it lands on the 32-frame grid; GENDY, TERRAIN and PHASE start without a thump or a click; the filter goes into and
// out of bypass without a step; PLUCK is in tune at low BRIGHT and high STIFF; MODAL's loudest corners stay near full
// scale, and its NOISE about as loud at any rate.
void engineReview()
{
    std::vector<float> l, r;
    auto knob = [] (Instance& m, const char* name, const char* text) {
        double v = 0.0;
        CHECK (m.params->text_to_value (m.plugin, m.id (name), text, &v));
        return v;
    };
    auto rms = [] (const std::vector<float>& x) {
        double s = 0.0;
        for (float f : x) s += (double) f * f;
        return std::sqrt (s / (double) x.size());
    };

    // The end of a hit through a filter at RESO 1: its last sample as quiet as an envelope's end, not a cut.
    for (int machine : { 1, 2, 6, 7, 17 }) // BD, SD, EFM DRUM, GND, KICK
        for (int type : { 0, 1 })           // LP, HP
        {
            Instance m;
            m.setup ({ { "Machine", machine } });
            m.setup ({ { "Filter Reso", 1.0 }, { "Filter Type", type }, { "Filter Freq", 0.15 } });
            m.render (4.0, { { 0, At::on, 60, 1.0 } }, l, r);
            size_t end = l.size();
            while (end > 0 && l[end - 1] == 0.0f) --end;
            CHECK (end > 0 && end < l.size()); // it sounded, and it ended
            if (end > 0 && std::fabs (l[end - 1]) > 1e-3f)
                std::printf ("FAIL machine %d filter type %d: its voice stops on %.4f\n", machine, type, l[end - 1]), ++failures;
        }

    // A hit's first millisecond with FILTER ENV up and ATTACK 0, wherever on the grid it lands.
    for (int machine : { 2, 4, 13 }) // SD, HH, PLUCK
    {
        double lo = 1e9, hi = 0.0;
        for (uint64_t offset : { 0, 8, 16, 31 })
        {
            Instance m;
            m.setup ({ { "Machine", machine } });
            m.setup ({ { "Filter Freq", 0.3 }, { "Filter Env", 1.0 }, { "Filter Decay", knob (m, "Filter Decay", "60ms") } });
            const uint64_t at = 3200 + offset;
            m.render (0.2, { { at, At::on, 60, 1.0 } }, l, r);
            double e = 0.0;
            for (size_t i = at; i < at + 48; ++i) e += (double) l[i] * l[i];
            lo = std::min (lo, e), hi = std::max (hi, e);
        }
        if (10.0 * std::log10 (hi / lo) > 1.5) std::printf ("FAIL machine %d: its onset differs %.1f dB across the grid\n", machine, 10.0 * std::log10 (hi / lo)), ++failures;
    }

    // GENDY at its default POINTS starts as a tone with no offset (no thump), its walks off.
    {
        Instance m;
        m.setup ({ { "Machine", 14 } });
        m.setup ({ { "Data B", 0.0 }, { "Data C", 0.0 } });
        m.render (0.1, { { 0, At::on, 48, 1.0 } }, l, r);
        double s = 0.0;
        for (size_t i = 0; i < 384; ++i) s += l[i];
        CHECK (std::fabs (s / 384.0) < 0.06);
    }
    // TERRAIN and PHASE start mid-wave: faded in, their first sample near silence.
    for (int machine : { 9, 10 })
    {
        Instance m;
        m.setup ({ { "Machine", machine } });
        m.render (0.1, { { 100, At::on, 60, 1.0 } }, l, r);
        CHECK (std::fabs (l[100]) < 0.05 * peak (l));
    }

    // A tone with the LFO taking FREQ across the bypass line and back, against the same never bypassed (RESO just
    // above it): their difference moves no more than the tone does between samples, no step.
    auto tone = [&] (double reso, std::vector<float>& out) {
        Instance m;
        m.setup ({ { "Machine", 0 } });
        m.setup ({ { "Data A", 0.0 }, { "FM A Level", 0.0 }, { "FM B Level", 0.0 }, { "Data H", 0.0 }, { "Data E", 0.5 }, { "Data F", 0.0 }, { "Filter Freq", 1.0 },
                   { "Filter Reso", reso }, { "LFO Dest", 1 }, { "LFO Depth", 0.03 }, { "LFO Speed", 0.4 }, { "LFO Wave", 4 } });
        std::vector<float> rr;
        m.render (2.0, { { 0, At::on, 96, 1.0 } }, out, rr);
    };
    {
        std::vector<float> a, b;
        tone (0.0101, a);
        tone (0.0, b);
        double step = 0.0;
        for (size_t i = 4801; i < a.size(); ++i) step = std::max (step, (double) std::fabs ((b[i] - a[i]) - (b[i - 1] - a[i - 1])));
        if (step > 0.02) std::printf ("FAIL the filter's bypass steps %.4f\n", step), ++failures;
    }

    // PLUCK's pitch, by autocorrelation (its period, interpolated), against the note.
    auto cents = [&] (const std::vector<float>& x, size_t from, size_t len, double hz) {
        const double expect = 48000.0 / hz;
        const int lo = (int) (expect * 0.7), hi = (int) (expect * 1.3) + 2;
        std::vector<double> c ((size_t) hi + 2, 0.0);
        for (int lag = lo - 1; lag <= hi + 1; ++lag)
        {
            double s = 0.0, e1 = 0.0, e2 = 0.0;
            for (size_t i = from; i < from + len; ++i)
                s += (double) x[i] * x[i + (size_t) lag], e1 += (double) x[i] * x[i], e2 += (double) x[i + (size_t) lag] * x[i + (size_t) lag];
            c[(size_t) lag] = s / std::sqrt (e1 * e2 + 1e-30);
        }
        int best = lo;
        for (int lag = lo; lag <= hi; ++lag)
            if (c[(size_t) lag] > c[(size_t) best]) best = lag;
        const double a = c[(size_t) best - 1], b = c[(size_t) best], d = c[(size_t) best + 1];
        const double period = best + 0.5 * (a - d) / (a - 2.0 * b + d);
        return 1200.0 * std::log2 ((48000.0 / period) / hz);
    };
    struct Pluck { double bright, stiff; int key; bool late; double within; };
    for (const Pluck& c : { Pluck { 0.0, 0.0, 84, false, 20.0 }, Pluck { 0.2, 0.0, 96, false, 10.0 }, Pluck { 0.6, 1.0, 96, true, 8.0 },
                            Pluck { 0.6, 0.0, 96, true, 5.0 } })
    {
        Instance m;
        m.setup ({ { "Machine", 13 } });
        m.setup ({ { "Data B", 1.0 }, { "Data C", c.bright }, { "Data F", c.stiff }, { "Data G", 0.0 }, { "Data E", 0.0 } });
        m.render (0.4, { { 0, At::on, c.key, 1.0 } }, l, r);
        const double hz = 440.0 * std::pow (2.0, (c.key - 69) / 12.0);
        const double off = c.late ? cents (l, 7200, 4800, hz) : cents (l, 288, (size_t) std::max (4.0 * 48000.0 / hz, 480.0), hz);
        if (std::fabs (off) > c.within)
            std::printf ("FAIL PLUCK BRIGHT %.1f STIFF %.1f key %d: %+.1f cents\n", c.bright, c.stiff, c.key, off), ++failures;
    }

    // MODAL: the default as it was; its loudest corners (BRIGHT up, NOISE up, DAMP off) near full scale, not 30
    // times over; NOISE about as loud at 192 kHz as at 48.
    {
        Instance m;
        m.setup ({ { "Machine", 12 } });
        m.render (0.5, { { 0, At::on, 60, 1.0 } }, l, r);
        CHECK (peak (l) > 0.5 && peak (l) < 0.8);
    }
    for (double material : { 0.0, 0.33, 0.66, 1.0 })
        for (int key : { 36, 60 })
        {
            Instance m;
            m.setup ({ { "Machine", 12 } });
            m.setup ({ { "Data B", material }, { "Data C", 1.0 }, { "Data D", 0.0 }, { "Data E", 0.0 }, { "Data F", 0.0 }, { "Data G", 1.0 } });
            m.render (0.5, { { 0, At::on, key, 1.0 } }, l, r);
            if (peak (l) > 3.0) std::printf ("FAIL MODAL MATERIAL %.2f key %d at its loudest corner: peak %.2f\n", material, key, peak (l)), ++failures;
        }
    double noiseAt[2] {};
    for (int k = 0; k < 2; ++k)
    {
        Instance m (k == 0 ? 48000.0 : 192000.0);
        m.setup ({ { "Machine", 12 } });
        m.setup ({ { "Data G", 1.0 } });
        m.render (0.5, { { 0, At::on, 60, 1.0 } }, l, r);
        noiseAt[k] = rms (l);
    }
    if (noiseAt[1] > 2.5 * noiseAt[0]) std::printf ("FAIL MODAL NOISE: %.3f at 192 kHz against %.3f at 48\n", noiseAt[1], noiseAt[0]), ++failures;
}

// A key played again before its note-off. Melodee moves a pending off past the key's new on, so a held ORGAN or FM
// TONE (AMP DECAY INF) hears on, on, on, then one off. Each new on lets go of the note the key was playing, as its
// note-off would, so the key strikes alone and never stacks copies of itself (a comb, different each time); the one
// off then releases it. With note ids, an off or a choke for one note leaves the key's newer note sounding.
void repeatedKeys()
{
    std::vector<float> l, r, alone;
    for (int machine : { 16, 0 }) // ORGAN, FM TONE
    {
        const int key = 57;
        const size_t last = 48000;
        {
            Instance m;
            m.setup ({ { "Machine", (double) machine } });
            m.render (2.5, { { last, At::on, key, 1.0 } }, alone, r); // when the third is, since ORGAN's wheels turn all the time
            alone.erase (alone.begin(), alone.begin() + (long) last);
        }
        Instance m;
        m.setup ({ { "Machine", (double) machine } });
        // Three ons, the last on the 32-frame grid where the lone note starts (the middle one off it, out of phase).
        m.render (2.5, { { 0, At::on, key, 1.0 }, { 17150, At::on, key, 1.0 }, { last, At::on, key, 1.0 } }, l, r);
        // Once RELEASE (250 ms) has taken the older two away, the last one sounds alone: the lone note, sample for sample.
        double off = 0.0;
        for (size_t i = 19200; i < 72000; ++i) off = std::max (off, (double) std::fabs (l[last + i] - alone[i]));
        const double level = rms (l, last + 19200, last + 72000) / rms (alone, 19200, 72000);
        if (off > 1e-5 || std::fabs (level - 1.0) > 0.01)
            std::printf ("FAIL %s: a key played again stacks (%.4f from the lone note, %.3f times its level)\n", machines[machine], off, level), ++failures;
        ++checks;
        // The one off releases it.
        m.render (1.0, { { 0, At::off, key } }, l, r);
        CHECK (rms (l, 0, 2400) > 0.05 && peak (l, 48000 * 6 / 10) < 0.002);
    }
    // Note ids: the first note's off (or choke) lets go of it alone; the second's, or an off with no id, of the second.
    {
        Instance m;
        m.setup (pureSine);
        m.render (1.0, { { 0, At::on, 60, 1.0, "", {}, 1 }, { 4800, At::on, 60, 1.0, "", {}, 2 }, { 9600, At::off, 60, 0.0, "", {}, 1 } }, l, r);
        CHECK (rms (l, 38400, 48000) > 0.1); // the second still held
        m.render (1.0, { { 0, At::off, 60, 0.0, "", {}, 2 } }, l, r);
        CHECK (peak (l, 28800) < 0.002);
        m.render (0.5, { { 0, At::on, 62, 1.0, "", {}, 3 }, { 4800, At::on, 62, 1.0, "", {}, 4 }, { 9600, At::choke, 62, 0.0, "", {}, 3 } }, l, r);
        CHECK (rms (l, 19200, 24000) > 0.1);
        m.render (0.5, { { 0, At::choke, 62, 0.0, "", {}, 4 } }, l, r);
        CHECK (peak (l, 4800) < 1e-4);
        m.render (0.5, { { 0, At::on, 64, 1.0, "", {}, 5 }, { 4800, At::off, 64 } }, l, r);
        CHECK (peak (l, 4800 + 14400) < 0.002); // no id: the key's notes, whatever theirs
    }
}

// A Data value set at a note's own frame, just before it (a step's automation, which Melodee sends with the step's
// notes), plays in that note. What a machine takes as it strikes is the new value, not the last step's: KICK's
// ACCENT, PLUCK's PICK, MODAL's MALLET, GENDY's POINTS, and FM TONE's RATIO C up to the next 32-frame step.
void dataAtNote()
{
    struct Case { int machine; const char* data; double value; int key; double velocity; };
    for (const Case& c : { Case { 17, "Data J", 1.0, 36, 0.3 }, Case { 13, "Data D", 0.05, 57, 1.0 }, Case { 12, "Data F", 1.0, 57, 1.0 },
                           Case { 14, "Data A", 0.0, 57, 1.0 }, Case { 0, "Data B", 0.0, 57, 1.0 } })
    {
        // The value set long before the note, at the note's frame, or never.
        std::vector<float> early, atNote, never, r;
        auto play = [&] (std::vector<float>& out, int when) {
            Instance m;
            m.setup ({ { "Machine", (double) c.machine } });
            if (when == 0) m.setup ({ { c.data, c.value } });
            else m.setup ({}); // the same frames before the note
            std::vector<At> events;
            if (when == 1) events.push_back ({ 1000, At::param, 0, c.value, c.data });
            events.push_back ({ 1000, At::on, c.key, c.velocity });
            m.render (0.5, events, out, r);
        };
        play (early, 0);
        play (atNote, 1);
        play (never, 2);
        if (atNote != early) std::printf ("FAIL %s: %s at the note's frame plays as the value before it\n", machines[c.machine], c.data), ++failures;
        ++checks;
        CHECK (never != early); // (the value is one the note hears)
    }
    // The same at any block size: a key again at the frame of a Data change, then its off.
    for (int machine : { 16, 12, 13, 17 })
    {
        const std::vector<At> events { { 0, At::on, 57, 1.0 }, { 3001, At::param, 0, 0.2, "Data C" }, { 3001, At::on, 57, 0.8 },
                                       { 7000, At::on, 57, 0.6 }, { 20000, At::off, 57 } };
        uint64_t first = 0;
        for (uint32_t block : { 128u, 1u, 37u, 4096u })
        {
            Instance m;
            m.setup ({ { "Machine", (double) machine } });
            std::vector<float> l, r;
            m.render (0.6, events, l, r, block);
            const uint64_t h = hash (l, r);
            if (block == 128u) first = h;
            else if (h != first) std::printf ("FAIL %s: a key again at a Data change differs at block %u\n", machines[machine], block), ++failures;
            ++checks;
        }
    }
}

// The same output whatever the block size, with notes and changes inside blocks.
void blockSizes()
{
    std::vector<At> events { { 0, At::on, 60, 1.0 }, { 777, At::param, 0, 0.7, "Filter Freq" }, { 5001, At::on, 67, 0.6 },
                             { 9000, At::param, 0, 0.3, "LFO Depth" }, { 12345, At::off, 60 }, { 20000, At::param, 0, 1, "Machine" },
                             { 20000, At::on, 60, 1.0 }, { 30011, At::on, 62, 0.9 } };
    uint64_t first = 0;
    for (uint32_t block : { 128u, 1u, 37u, 4096u, 64u })
    {
        Instance m;
        m.setup ({ { "LFO Dest", 1 }, { "Filter Reso", 0.5 } });
        std::vector<float> l, r;
        m.render (1.0, events, l, r, block);
        const uint64_t h = hash (l, r);
        if (block == 128u) first = h;
        else CHECK (h == first);
    }
}

// The second barrage too: their slower changes (TERRAIN's spin and drift, MODAL's modes, PLUCK's line, GENDY's walks,
// PULSAR's pulses) on the same grid whatever the blocks.
void blockSizesBarrage()
{
    for (int machine = 9; machine < machineCount; ++machine)
    {
        std::vector<At> events { { 0, At::on, 50, 1.0 }, { 333, At::on, 57, 0.8 }, { 4000, At::param, 0, 0.7, "Data B" },
                                 { 7777, At::off, 50 }, { 9001, At::param, 0, 0.3, "Data F" }, { 15000, At::on, 62, 0.9 },
                                 { 20000, At::off, 57 }, { 26000, At::on, 45, 1.0 } };
        uint64_t first = 0;
        for (uint32_t block : { 128u, 1u, 37u, 4096u })
        {
            Instance m;
            m.setup ({ { "Machine", (double) machine } });
            m.setup ({ { "Data H", 0.6 }, { "Data G", 0.7 }, { "LFO Dest", 4 }, { "LFO Depth", 0.4 }, { "LFO Speed", 0.7 } });
            std::vector<float> l, r;
            m.render (0.8, events, l, r, block);
            const uint64_t h = hash (l, r);
            if (block == 128u) first = h;
            else if (h != first) std::printf ("FAIL %s differs at block %u\n", machines[machine], block), ++failures;
            ++checks;
        }
    }
}

// Random settings for every machine, and the extremes: finite and bounded.
void fuzz()
{
    std::mt19937 rng (20261121);
    std::uniform_real_distribution<double> u (0.0, 1.0);
    const double rates[5] = { 48000.0, 44100.0, 96000.0, 22050.0, 192000.0 };
    for (int round = 0; round < 180; ++round)
    {
        Instance m (rates[(round / machineCount) % 5]); // every machine at every rate
        std::vector<std::pair<std::string, double>> values { { "Machine", (double) (round % machineCount) } };
        m.setup (values);
        values.clear();
        for (const auto& [name, id] : m.ids)
        {
            if (name == "Machine") continue;
            clap_param_info info {};
            for (uint32_t i = 0; i < m.params->count (m.plugin); ++i)
                if (m.params->get_info (m.plugin, i, &info) && info.id == id) break;
            double x = u (rng);
            if (round % 5 == 0) x = x < 0.5 ? 0.0 : 1.0; // the corners
            values.push_back ({ name, info.min_value + x * (info.max_value - info.min_value) });
        }
        m.setup (values);
        std::vector<At> notes;
        for (int k = 0; k < 12; ++k) notes.push_back ({ (uint64_t) k * 2000, At::on, 30 + (k * 7) % 60, u (rng) });
        notes.push_back ({ 20000, At::off, 37 });
        std::vector<float> l, r;
        m.render (1.0, notes, l, r);
        if (! finite (l) || ! finite (r) || peak (l) > 8.0)
            std::printf ("FAIL fuzz round %d (%s at %.0f Hz): peak %.2f\n", round, machines[round % machineCount], m.rate, peak (l)), ++failures;
    }
}
// The verified review fixes: same-frame hits (Melodee gives every MIDI event of a block frame 0) play the louder
// once, KIT's closed hat wins over an open one struck on the same frame either way round, the sustain pedal holds
// notes, CC 121 resets the controllers, CC 84 slides a held note to the next with no new attack, a velocity-0
// note-on with a note id lets go of that note alone, a state from a newer version is refused, and a zero sample
// rate is refused at activate.
void reviewFixes()
{
    std::vector<float> l, r;
    const std::function<double (double, const std::vector<At>&)> level = [&] (double machine, const std::vector<At>& events) {
        Instance m;
        m.setup ({ { "Machine", machine } });
        m.render (0.3, events, l, r);
        return rms (l, 0, 4800);
    };
    for (double machine : { 1.0, 8.0 }) // BD on its own, then KIT's first slot (also BD): one voice, two hits, one frame
    {
        const double loud = level (machine, { { 0, At::on, 36, 1.0 } }), quiet = level (machine, { { 0, At::on, 36, 0.2 } });
        CHECK (level (machine, { { 0, At::on, 36, 1.0 }, { 0, At::on, 36, 0.2 } }) > 0.8 * loud);  // loud then quiet: the loud one
        CHECK (level (machine, { { 0, At::on, 36, 0.2 }, { 0, At::on, 36, 1.0 } }) > 0.8 * loud);  // quiet then loud: the loud one
        CHECK (level (machine, { { 0, At::on, 36, 0.6 }, { 0, At::on, 36, 0.6 } }) < 1.4 * level (machine, { { 0, At::on, 36, 0.6 } })); // a tie: once
        CHECK (quiet < 0.5 * loud);
        { // The tie again in the choke's own window (3 ms, 144 frames): one attack alone, not the first hit
          // fading under the second. Over 4,800 frames that overlap dilutes away, which is why the wide check
          // above also passed before the fix (1.52 times here, 1.00 now; the bits themselves are the
          // fingerprint's, since a second start reseeds the noise).
            std::vector<float> oneL, oneR, twoL, twoR;
            { Instance m; m.setup ({ { "Machine", machine } }); m.render (0.3, { { 0, At::on, 36, 0.6 } }, oneL, oneR); }
            { Instance m; m.setup ({ { "Machine", machine } }); m.render (0.3, { { 0, At::on, 36, 0.6 }, { 0, At::on, 36, 0.6 } }, twoL, twoR); }
            CHECK (rms (twoL, 0, 144) < 1.15 * rms (oneL, 0, 144));
            CHECK (rms (twoL, 0, 144) > 0.85 * rms (oneL, 0, 144));
        }
    }
    const std::function<double (const std::vector<At>&)> hatTail = [&] (const std::vector<At>& events) {
        Instance m;
        m.setup ({ { "Machine", 8 } });
        m.render (0.6, events, l, r);
        return rms (l, 6000, 14400);
    };
    // KIT slots 4 (key 39, closed) and 5 (key 40, open) on one frame: the closed one wins either way round.
    const double openAlone = hatTail ({ { 0, At::on, 40, 1.0 } });
    CHECK (openAlone > 0.002);
    CHECK (hatTail ({ { 0, At::on, 40, 1.0 }, { 0, At::on, 39, 1.0 } }) < 0.4 * openAlone);
    CHECK (hatTail ({ { 0, At::on, 39, 1.0 }, { 0, At::on, 40, 1.0 } }) < 0.4 * openAlone);
    // Struck in a block that rendered nothing after it (a 0-frame call here; stamped past a block's end is the
    // same), a hit is not the next block's same-frame hit: the next block's quiet hit chokes the loud one over
    // 3 ms and plays, where same-frame rules would have kept the loud one whole. Melodee never does this (its
    // notes land on frame 0 and the block renders after them); another host's tail must not drop a hit silently.
    for (double machine : { 1.0, 8.0 })
    {
        std::vector<float> quietL, quietR, crossedL, crossedR;
        { Instance m; m.setup ({ { "Machine", machine } }); m.render (0.3, { { 0, At::on, 36, 0.2 } }, quietL, quietR); }
        Instance m;
        m.setup ({ { "Machine", machine } });
        float dummyL[1] {}, dummyR[1] {};
        float* outs[2] = { dummyL, dummyR };
        clap_audio_buffer buffer {};
        buffer.data32 = outs;
        buffer.channel_count = 2;
        Events e;
        e.note (0, CLAP_EVENT_NOTE_ON, 36, 1.0);
        OutEvents ignored;
        clap_process p {};
        p.frames_count = 0;
        p.audio_outputs = &buffer;
        p.audio_outputs_count = 1;
        p.in_events = &e.in;
        p.out_events = &ignored.out;
        CHECK (m.plugin->process (m.plugin, &p) != CLAP_PROCESS_ERROR);
        m.render (0.3, { { 0, At::on, 36, 0.2 } }, crossedL, crossedR);
        CHECK (rms (quietL, 1000, 4800) > 0.01);
        CHECK (rms (crossedL, 1000, 4800) < 1.6 * rms (quietL, 1000, 4800)); // past the choke: the quiet hit alone
        CHECK (peak (crossedL, 0, 288) > 1.3 * peak (quietL, 0, 288));     // the loud hit fades under it, not gone
    }
    // The sustain pedal: the note sounds on after its off, and lets go when the pedal lifts.
    {
        Instance m;
        m.setup (pureSine);
        m.setup ({ { "Amp Release", 0.4 } });
        m.render (0.6, { { 0, At::on, 60, 1.0 }, { 2400, At::midi, 0, 0, "", { 0xb0, 64, 127 } }, { 4800, At::off, 60 },
                         { 14400, At::midi, 0, 0, "", { 0xb0, 64, 0 } } }, l, r);
        CHECK (rms (l, 9600, 14400) > 0.08);
        CHECK (rms (l, 21600, 28800) < 0.02);
    }
    // Struck again while the pedal holds the key's earlier note, that note lets go: the quiet restrike alone is
    // left sounding, not the loud note held under it.
    {
        std::vector<float> refL, refR;
        {
            Instance one;
            one.setup (pureSine);
            one.setup ({ { "Amp Release", 0.4 } });
            one.render (0.6, { { 0, At::on, 60, 0.2 } }, refL, refR);
        }
        const double quietAlone = rms (refL, 19200, 28800);
        Instance m;
        m.setup (pureSine);
        m.setup ({ { "Amp Release", 0.4 } });
        m.render (0.6, { { 0, At::on, 60, 1.0 }, { 2400, At::midi, 0, 0, "", { 0xb0, 64, 127 } }, { 4800, At::off, 60 },
                         { 9600, At::on, 60, 0.2 } }, l, r);
        CHECK (rms (l, 8400, 9600) > 0.08); // the pedal held the loud note until the restrike (silent without one)
        CHECK (quietAlone > 0.01);
        CHECK (rms (l, 19200, 28800) < 1.6 * quietAlone);
    }
    // CC 121: the bend back to the middle, and the pedal's notes let go.
    {
        Instance m;
        m.setup (pureSine);
        m.render (0.5, { { 0, At::on, 60, 1.0 }, { 2400, At::midi, 0, 0, "", { 0xe0, 0, 127 } }, { 9600, At::midi, 0, 0, "", { 0xb0, 121, 0 } } }, l, r);
        CHECK (std::fabs (frequency (l, 14400, 24000, 48000) - 261.63) < 3.0);
        Instance p;
        p.setup (pureSine);
        p.setup ({ { "Amp Release", 0.4 } });
        p.render (0.6, { { 0, At::on, 60, 1.0 }, { 2400, At::midi, 0, 0, "", { 0xb0, 64, 127 } }, { 4800, At::off, 60 },
                         { 9600, At::midi, 0, 0, "", { 0xb0, 121, 0 } } }, l, r);
        CHECK (rms (l, 8400, 9600) > 0.08); // the pedal held the note until the reset (silent without one)
        CHECK (rms (l, 16800, 24000) < 0.02);
    }
    // A slide: CC 84 names the held key, the next note goes to its pitch with no new attack. With a decaying amp
    // envelope the slid note dies on the first note's envelope where a plain restrike (the reference, no CC 84)
    // sounds on, and the first key's later off does not let it go early.
    {
        const std::function<double (bool, size_t, size_t, std::vector<float>&)> slideLevel = [&] (bool slide, size_t from, size_t to, std::vector<float>& out) {
            Instance m;
            m.setup (pureSine);
            m.setup ({ { "Amp Decay", 0.75 } }); // about 0.85 s to silence
            std::vector<At> events { { 0, At::on, 60, 1.0 }, { 12000, At::off, 60 } };
            if (slide) events.push_back ({ 9600, At::midi, 0, 0, "", { 0xb0, 84, 60 } }); // before the note, as the host queues it
            events.push_back ({ 9600, At::on, 64, 1.0 });
            std::vector<float> rr;
            m.render (1.2, events, out, rr);
            return rms (out, from, to);
        };
        std::vector<float> slid, restruck;
        CHECK (slideLevel (true, 10200, 12000, slid) > 0.004); // still sounding just after the slide
        CHECK (std::fabs (frequency (slid, 24000, 38400, 48000) - 329.63) < 4.0); // settled on the new pitch
        const double slidTail = slideLevel (true, 38400, 48000, slid), restruckTail = slideLevel (false, 38400, 48000, restruck);
        CHECK (slidTail < 0.5 * restruckTail); // no second attack: the first envelope's tail, not a new note's
    }
    // A velocity-0 note-on is an off for its own note id alone: the key's newer note sounds on.
    {
        Instance m;
        m.setup (pureSine);
        m.setup ({ { "Amp Release", 0.4 } });
        m.render (0.6, { { 0, At::on, 60, 1.0, "", {}, 7 }, { 4800, At::on, 60, 1.0, "", {}, 8 }, { 9600, At::on, 60, 0.0, "", {}, 7 } }, l, r);
        CHECK (rms (l, 19200, 28800) > 0.08);
    }
    // A state saved by a newer version is refused whole; nothing changes.
    {
        std::vector<uint8_t> saved;
        clap_ostream os { &saved, [] (const clap_ostream* s, const void* d, uint64_t n) -> int64_t {
            auto* v = static_cast<std::vector<uint8_t>*> (s->ctx);
            v->insert (v->end(), (const uint8_t*) d, (const uint8_t*) d + n);
            return (int64_t) n;
        } };
        {
            Instance m;
            m.setup ({ { "Data A", 1.0 } });
            CHECK (m.state->save (m.plugin, &os));
        }
        CHECK (saved.size() > 12);
        saved[4] = 2; // the version, after the tag
        struct Reader { const std::vector<uint8_t>* data; size_t at = 0; } reader { &saved };
        clap_istream is { &reader, [] (const clap_istream* s, void* d, uint64_t n) -> int64_t {
            auto* rd = static_cast<Reader*> (s->ctx);
            const uint64_t left = rd->data->size() - rd->at, take = std::min (left, n);
            std::memcpy (d, rd->data->data() + rd->at, take);
            rd->at += take;
            return (int64_t) take;
        } };
        Instance back;
        const double before = back.value ("Data A");
        CHECK (! back.state->load (back.plugin, &is));
        CHECK (back.value ("Data A") == before);
    }
    // Rejected sample rates leave the instance ready for a valid activation.
    {
        const auto* d = factory->get_plugin_descriptor (factory, 0);
        const clap_plugin* raw = factory->create_plugin (factory, &host, d->id);
        CHECK (raw != nullptr && raw->init (raw));
        // A tiny but positive double can become zero in the float engine.
        // An oversized string can wrap a 32-bit power-of-two length to zero.
        for (double rate : { 0.0, -1.0, 1e-50, 7999.0, 768001.0, 400000000.0, 34359738368.0,
                             std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() })
        {
            const bool activated = raw->activate (raw, rate, 1, 4096);
            CHECK (! activated);
            if (activated)
            {
                raw->deactivate (raw);
                break; // An older build without the guard could hang on the largest inputs.
            }
        }
        for (double rate : { 8000.0, 768000.0, 44100.0 })
        {
            const bool valid = raw->activate (raw, rate, 1, 4096);
            CHECK (valid);
            if (valid) raw->deactivate (raw);
        }
        raw->destroy (raw);
    }
    // A process call with nowhere to write is an error, not a crash.
    {
        Instance m;
        float* outs[2] = { nullptr, nullptr };
        clap_audio_buffer buffer {};
        buffer.data32 = outs;
        buffer.channel_count = 2;
        Events e;
        OutEvents ignored;
        clap_process p {};
        p.frames_count = 128;
        p.audio_outputs = &buffer;
        p.audio_outputs_count = 1;
        p.in_events = &e.in;
        p.out_events = &ignored.out;
        CHECK (m.plugin->process (m.plugin, &p) == CLAP_PROCESS_ERROR);
        float left[128] {};
        outs[0] = left; // a right channel claimed but not given is an error too
        CHECK (m.plugin->process (m.plugin, &p) == CLAP_PROCESS_ERROR);
    }
    // Eight held FM voices: how far past full scale the summed output goes (there is no limiter by design; the
    // README's levels note stands on this staying near the three-note figure).
    {
        Instance m;
        std::vector<At> notes;
        for (int k = 0; k < 8; ++k) notes.push_back ({ 0, At::on, 48 + 3 * k, 1.0 });
        m.render (1.0, notes, l, r);
        const double eight = std::max (peak (l), peak (r));
        std::printf ("  eight held FM voices peak %.3f (%.1f dBFS)\n", eight, 20.0 * std::log10 (eight));
        CHECK (eight > 0.5 && eight < 3.2);
    }
}

// The 0.1.7 review's same-frame findings (every MIDI event of a block arrives at frame 0 in Melodee):
// - the same key twice on one frame plays the louder hit once on the gated machines too (a tie to the later), as
//   on the drums: before, the later, quieter hit played;
// - a note on and off on one frame (Melodee sends a note shorter than its 128-frame block that way) plays to the
//   end of the 32-frame step it started in, then releases: before, the gated machines let it go before it had
//   played a sample, and it was silent;
// - a note choked on the frame it was struck (CC 120, a host's choke, a stolen voice) never sounds: before, it
//   played its 3 ms choke fade at full level (a BD hit with CC 120 peaked at 0.62).
void sameFrameReview()
{
    const int gated[] = { 0, 9, 10, 11, 12, 13, 14, 15, 16 }; // the machines whose amp hears note-off on their own
    std::vector<float> l, r;
    const std::function<void (int, const std::vector<At>&, std::vector<float>&)> play = [&] (int machine, const std::vector<At>& events,
                                                                                            std::vector<float>& out) {
        Instance m;
        m.setup ({ { "Machine", (double) machine } });
        std::vector<float> right;
        m.render (0.5, events, out, right);
    };
    for (int machine : gated)
    {
        // The louder of two hits of one key on one frame, either way round.
        std::vector<float> loud, quiet, loudQuiet, quietLoud, tie, once, released, releasedAlone;
        play (machine, { { 0, At::on, 57, 1.0 } }, loud);
        play (machine, { { 0, At::on, 57, 0.2 } }, quiet);
        play (machine, { { 0, At::on, 57, 1.0 }, { 0, At::on, 57, 0.2 } }, loudQuiet);
        play (machine, { { 0, At::on, 57, 0.2 }, { 0, At::on, 57, 1.0 } }, quietLoud);
        play (machine, { { 0, At::on, 57, 0.6 }, { 0, At::on, 57, 0.6 } }, tie);
        play (machine, { { 0, At::on, 57, 0.6 } }, once);
        const double loudLevel = rms (loud, 0, 4800);
        CHECK (rms (quiet, 0, 4800) < 0.5 * loudLevel); // (the velocities are heard)
        if (loudQuiet != loud) // the quieter later hit never sounds: the loud hit alone, to the bit
            std::printf ("FAIL %s: a quieter hit of the key on the same frame plays (%.3f of the loud hit)\n", machines[machine],
                         rms (loudQuiet, 0, 4800) / loudLevel), ++failures;
        ++checks;
        // The later hit starts with other noise than a lone one: MODAL's and PLUCK's strikes vary by about a fifth
        // with it, so these allow that (the quiet hit is a fifth of the loud one; a tie stacked, about twice one).
        const double quietLoudLevel = rms (quietLoud, 0, 4800) / loudLevel, tieLevel = rms (tie, 0, 4800) / rms (once, 0, 4800);
        if (quietLoudLevel < 0.6 || tieLevel > 1.4 || tieLevel < 0.6) // the loud one, and a tie once
            std::printf ("FAIL %s: quiet then loud on one frame at %.3f of the loud hit, a tie at %.3f of one\n", machines[machine], quietLoudLevel,
                         tieLevel), ++failures;
        ++checks;
        // On, on, off: the one off lets go of the louder hit that plays.
        play (machine, { { 0, At::on, 57, 1.0 }, { 0, At::on, 57, 0.2 }, { 9600, At::off, 57 } }, released);
        play (machine, { { 0, At::on, 57, 1.0 }, { 9600, At::off, 57 } }, releasedAlone);
        CHECK (released == releasedAlone);
        // On, off, on: the off between lets the second strike through (a sequenced note shorter than the block and a
        // pad on its key in that block). It plays held, as it would alone, whatever the first one's velocity; the
        // first, let go before it sounded, gives way to it.
        std::vector<float> restruck, heldAlone;
        play (machine, { { 0, At::on, 57, 1.0 }, { 0, At::off, 57 }, { 0, At::on, 57, 0.5 } }, restruck);
        play (machine, { { 0, At::on, 57, 0.5 } }, heldAlone);
        const double restruckLevel = rms (restruck, 4800, 12000) / rms (heldAlone, 4800, 12000);
        if (restruckLevel < 0.6 || restruckLevel > 1.4 || (machine == 0 && restruck != heldAlone))
            std::printf ("FAIL %s: on, off, on of one key on one frame holds the second at %.3f of it alone\n", machines[machine], restruckLevel), ++failures;
        ++checks;

        // A note on and off on one frame sounds: about as a note held for one 128-frame block does.
        std::vector<float> shortNote, oneBlock, pedal, allOff;
        play (machine, { { 0, At::on, 57, 1.0 }, { 0, At::off, 57 } }, shortNote);
        play (machine, { { 0, At::on, 57, 1.0 }, { 128, At::off, 57 } }, oneBlock);
        const double shortLevel = rms (shortNote, 0, 4800), blockLevel = rms (oneBlock, 0, 4800);
        if (! (blockLevel > 0.01 && shortLevel > 0.5 * blockLevel && shortLevel < 1.05 * blockLevel))
            std::printf ("FAIL %s: a note on and off on one frame at %.4f, one held a block at %.4f\n", machines[machine], shortLevel, blockLevel), ++failures;
        ++checks;
        CHECK (peak (shortNote, 24000) < 0.002); // and it ends
        // Let go by the pedal lifting on that frame, or by CC 123 there: the same.
        play (machine, { { 0, At::midi, 0, 0, "", { 0xb0, 64, 127 } }, { 0, At::on, 57, 1.0 }, { 0, At::off, 57 },
                         { 0, At::midi, 0, 0, "", { 0xb0, 64, 0 } } }, pedal);
        CHECK (pedal == shortNote);
        play (machine, { { 0, At::on, 57, 1.0 }, { 0, At::midi, 0, 0, "", { 0xb0, 123, 0 } } }, allOff);
        CHECK (allOff == shortNote);
        // The same at any block size, off the 32-frame grid too.
        uint64_t first = 0;
        for (uint32_t block : { 128u, 1u, 37u, 4096u })
        {
            Instance m;
            m.setup ({ { "Machine", (double) machine } });
            std::vector<float> bl, br;
            m.render (0.4, { { 1000, At::on, 57, 1.0 }, { 1000, At::off, 57 }, { 3001, At::on, 60, 0.7 }, { 3001, At::off, 60 } }, bl, br, block);
            const uint64_t h = hash (bl, br);
            if (block == 128u)
            {
                first = h;
                CHECK (rms (bl, 1000, 3000) > 0.01);
            }
            else if (h != first) std::printf ("FAIL %s: a note on and off on one frame differs at block %u\n", machines[machine], block), ++failures;
            ++checks;
        }
    }

    // On, off, on in KIT: a VOX or PULSAR slot (gated, as on their own) plays the second hit held, as it would alone.
    // On a one-shot slot (BD) the off means nothing, so the louder first hit still plays, to the bit as alone.
    for (double slotMachine : { 9.0, 10.0, 0.0 })
    {
        const std::function<void (const std::vector<At>&, std::vector<float>&)> kitPlay = [&] (const std::vector<At>& events, std::vector<float>& out) {
            Instance m;
            m.setup ({ { "Machine", 8 } });
            m.setup ({ { "Kit 1 Machine", slotMachine } });
            std::vector<float> right;
            m.render (0.5, events, out, right);
        };
        std::vector<float> restruck, alone;
        kitPlay ({ { 0, At::on, 36, 1.0 }, { 0, At::off, 36 }, { 0, At::on, 36, 0.5 } }, restruck);
        if (slotMachine == 0.0)
        {
            kitPlay ({ { 0, At::on, 36, 1.0 } }, alone);
            CHECK (restruck == alone);
            continue;
        }
        kitPlay ({ { 0, At::on, 36, 0.5 } }, alone);
        const double level = rms (restruck, 4800, 12000) / rms (alone, 4800, 12000);
        if (! (rms (alone, 4800, 12000) > 0.01 && level > 0.6 && level < 1.4))
            std::printf ("FAIL KIT %s slot: on, off, on on one frame holds the second at %.3f of it alone\n", slotMachine == 9.0 ? "VOX" : "PULSAR",
                         level), ++failures;
        ++checks;
    }

    // Choked on the frame it was struck, a hit never sounds: CC 120, a host's choke, and Melodee's silence (CC 120
    // and 123 on all 16 channels), on the drums, KIT, KICK and the gated machines.
    for (int machine : { 1, 8, 17, 0, 16, 12 })
    {
        const int key = machine == 8 || machine == 17 || machine == 1 ? 36 : 57;
        std::vector<float> cc120, choke, silence, later;
        play (machine, { { 0, At::on, key, 1.0 }, { 0, At::midi, 0, 0, "", { 0xb0, 120, 0 } } }, cc120);
        play (machine, { { 1000, At::on, key, 1.0 }, { 1000, At::choke, key } }, choke);
        std::vector<At> storm { { 0, At::on, key, 1.0 } };
        for (uint8_t c = 0; c < 16; ++c)
            storm.push_back ({ 0, At::midi, 0, 0, "", { (uint8_t) (0xb0 | c), 120, 0 } }), storm.push_back ({ 0, At::midi, 0, 0, "", { (uint8_t) (0xb0 | c), 123, 0 } });
        play (machine, storm, silence);
        if (peak (cc120) != 0.0 || peak (choke) != 0.0 || peak (silence) != 0.0)
            std::printf ("FAIL %s: a hit choked on its own frame sounds (CC 120 %.3f, choke %.3f, silence %.3f)\n", machines[machine], peak (cc120),
                         peak (choke), peak (silence)), ++failures;
        ++checks;
        // A frame later it has sounded: it fades over the 3 ms choke and is gone by the 32-frame step after it.
        play (machine, { { 0, At::on, key, 1.0 }, { 1, At::midi, 0, 0, "", { 0xb0, 120, 0 } } }, later);
        CHECK (peak (later, 0, 160) > 0.0 && peak (later, 192) == 0.0);
    }
    // Nine notes on one frame on FM TONE: the oldest is stolen before it sounds, so the other eight play alone.
    {
        std::vector<At> nine, eight;
        for (int k = 0; k < 9; ++k)
        {
            nine.push_back ({ 0, At::on, 48 + 3 * k, 0.5 });
            if (k > 0) eight.push_back ({ 0, At::on, 48 + 3 * k, 0.5 });
        }
        std::vector<float> withNine, withEight;
        play (0, nine, withNine);
        play (0, eight, withEight);
        double off = 0.0;
        for (size_t i = 0; i < withNine.size(); ++i) off = std::max (off, (double) std::fabs (withNine[i] - withEight[i]));
        if (off > 1e-5) std::printf ("FAIL FM TONE: a note stolen on the frame it was struck sounds (%.4f off the eight)\n", off), ++failures;
        ++checks;
    }
}
// The drum map (0.2.0) is in the binary as Melodee reads it, so a track on Machine plays its 16 pads as keys 36-51 and
// its - / + move the bank (B 52-67, C 68-83, D 84-99). The SP-16 build has none of it, nor Melodee's screen: there KIT
// names its pads with clap.note-name (tests/panel.cpp).
void padMap (const char* path)
{
    std::ifstream f (path, std::ios::binary);
    const std::string bytes ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char>());
    if (std::strstr (factory->get_plugin_descriptor (factory, 0)->version, "-sp16.") != nullptr)
    {
        for (const char* text : { "pad_layout", "melodee.screen", "sample.screen" }) CHECK (bytes.find (text) == std::string::npos);
        CHECK (! melodeeAsked);
        return;
    }
    const std::string mark = "{\"pad_layout\":\"drums\"";
    const size_t at = bytes.find (mark);
    CHECK (at != std::string::npos);
    const std::string json = at == std::string::npos ? std::string() : bytes.substr (at, bytes.find ('\0', at) - at);
    // Melodee reads every map in the library: any other copy (a sanitizer build keeps two) is this one.
    for (size_t p = bytes.find (mark, at + 1); at != std::string::npos && p != std::string::npos; p = bytes.find (mark, p + 1))
        CHECK (bytes.compare (p, json.size() + 1, json.c_str(), json.size() + 1) == 0);
    int notes = 0, names = 0;
    for (int k = 0; k < 128; ++k)
    {
        const std::string note = "\"note\":" + std::to_string (k) + "}";
        size_t n = 0;
        for (size_t p = json.find (note); p != std::string::npos; p = json.find (note, p + 1)) ++n;
        CHECK (n == (k >= 36 && k <= 51 ? 1u : 0u));
        notes += (int) n;
    }
    for (size_t p = json.find ("\"name\":\""); p != std::string::npos; p = json.find ("\"name\":\"", p + 1)) ++names;
    CHECK (notes == 16 && names == 17); // the map's own name and the sixteen pads'
    CHECK (json.find ("\"name\":\"hdslave Machine\"") != std::string::npos);
    CHECK (json.find ("Kit 1 C2") != std::string::npos && json.find ("Kit 8 D#3") != std::string::npos);
    CHECK (json.size() > 2 && json.compare (json.size() - 3, 3, "}}}") == 0); // whole, the C string's end its end
    int depth = 0;
    for (char c : json) depth += c == '{' ? 1 : c == '}' ? -1 : 0;
    CHECK (depth == 0);
}

// The pads' keys (0.2.0). Machine has no step pads: every key that sounded before 0.2.0 plays as it did (the
// fingerprints hold that to the bit), and KIT's keys that were silent play its slots: pad (key - 36) mod 16 plays slot
// pad mod 8 in every bank, the very same hit.
void padsAndBanks()
{
    // Two fresh instances given `a` and `b`: bit for bit the same.
    const auto same = [] (const std::vector<std::pair<std::string, double>>& values, int a, int b, bool off) {
        std::vector<float> l1, r1, l2, r2;
        Instance x, y;
        x.setup (values);
        y.setup (values);
        std::vector<At> ea { { 0, At::on, a, 0.9 } }, eb { { 0, At::on, b, 0.9 } };
        if (off) ea.push_back ({ 24000, At::off, a }), eb.push_back ({ 24000, At::off, b });
        x.render (1.0, ea, l1, r1);
        y.render (1.0, eb, l2, r2);
        return peak (l1) > 0.01 && l1 == l2 && r1 == r2;
    };
    // KIT: pad p plays slot p mod 8 in every bank, the very same hit; pads 9-16 (silent before) the eight again.
    for (int pad = 0; pad < 16; ++pad)
        for (int bank : { 0, 1, 2, 3, -1, -2 })
            if (bank != 0 || pad >= 8) CHECK (same ({ { "Machine", 8 } }, 36 + pad + 16 * bank, 36 + pad % 8, false));
    CHECK (same ({ { "Machine", 8 } }, 127, 39, false) && same ({ { "Machine", 8 } }, 0, 40, false));
    // A held KIT slot (VOX, LENGTH INF: until its note-off) let go by another bank's key for it, as by its own.
    CHECK (same ({ { "Machine", 8 }, { "Kit 1 Machine", 9 } }, 52, 36, true));
    CHECK (same ({ { "Machine", 8 }, { "Kit 1 Machine", 9 } }, 44, 36, true));
    {
        Instance m, ref, held;
        std::vector<float> l, r, rl, rr, hl, hr;
        for (Instance* i : { &m, &ref, &held }) i->setup ({ { "Machine", 8 }, { "Kit 1 Machine", 9 } });
        m.render (1.0, { { 0, At::on, 36, 1.0 }, { 4800, At::off, 68 } }, l, r);   // 68: slot 1's pad in bank C
        ref.render (1.0, { { 0, At::on, 36, 1.0 }, { 4800, At::off, 36 } }, rl, rr);
        held.render (1.0, { { 0, At::on, 36, 1.0 } }, hl, hr);
        CHECK (l == rl && l != hl); // its off lets the note go as 36's own does
        m.render (0.5, { { 0, At::on, 84, 1.0 }, { 4800, At::choke, 44 } }, l, r);
        CHECK (peak (l, 1000, 4800) > 0.01 && peak (l, 4800 + 480) == 0.0); // and a choke, from any bank
    }
    // Every other machine plays every key as before 0.2.0: a key at its own pitch, bank B's first pad (52) 16
    // semitones above pad 1, not an octave.
    {
        Instance m;
        std::vector<float> l, r;
        m.setup (pureSine);
        for (int key : { 52, 68, 84, 99, 20, 60 })
        {
            const double hz = 440.0 * std::pow (2.0, (key - 69) / 12.0);
            m.render (1.0, { { 0, At::on, key, 1.0 } }, l, r);
            CHECK (std::fabs (frequency (l, 2400, 48000, 48000) / hz - 1.0) < 0.004);
            m.render (1.0, { { 0, At::off, key } }, l, r);
            CHECK (peak (l, 24000) == 0.0);
        }
    }
}

// A preset loaded while a note sounds (0.2.3): no click, whatever filter type, drive, algorithm or machine it brings. What
// a new machine stops fades with its own filter and drive, a held note of the same machine plays on, and the sound is the
// same at any block size, also with the load inside a 32-frame step. A knob or a machine picked by hand keep their sound.
void presetOverNotes()
{
    const char* const from[] = { "default", "fm-pad", "acid-fm", "terrain-drone", "phase-acid", "vox-choir", "pluck-harp",
                                 "gendy-insects", "pulsar-formant", "full-organ" };
    std::vector<std::string> to (std::begin (from), std::end (from));
    for (const char* key : { "fm-bass", "kick", "clap", "ground-sine", "kit", "gong", "resonator-kick", "kit-low-wire" }) to.push_back (key);
    const auto steepest = [] (const std::vector<float>& x) {
        float s = 0.0f;
        for (size_t i = 1; i < x.size(); ++i) s = std::max (s, std::fabs (x[i] - x[i - 1]));
        return s;
    };
    const auto sameMachine = [] (const std::string& a, const std::string& b) {
        const auto fm = [] (const std::string& k) { return k == "default" || k.compare (0, 3, "fm-") == 0 || k == "acid-fm"; };
        return fm (a) && fm (b);
    };
    std::vector<float> l, r;
    for (const char* a : from)
        for (const auto& b : to)
        {
            if (a == b) continue;
            Instance synth;
            CHECK (synth.loadPreset (a));
            synth.render (0.5, { { 0, At::on, 48, 0.8 } }, l, r);
            const std::vector<float> before (l.end() - 9600, l.end());
            CHECK (synth.loadPreset (b.c_str()));
            synth.render (0.01, {}, l, r);
            std::vector<float> change (1, before.back());
            change.insert (change.end(), l.begin(), l.end());
            synth.render (0.2, {}, l, r);
            const float step = steepest (change), usual = std::max (steepest (before), steepest (l));
            const bool click = step > 0.05f && step > 3.0f * usual;
            CHECK (! click);
            if (click) std::printf ("  %s -> %s: a step of %.3f, %.3f around it\n", a, b.c_str(), step, usual);
            CHECK ((rms (l) > 0.001) == sameMachine (a, b)); // a new machine stops the note, the same one holds it
        }
    // Block sizes: the load at frame 1000, eight frames into a step, over a chord with a voice let go and one being stolen.
    const char* const pairs[][2] = { { "acid-fm", "fm-pad" }, { "pluck-harp", "pluck-bass" }, { "marimba", "gong" }, { "gendy-insects", "gendy-buzz" },
                                     { "terrain-drone", "gendy-insects" }, { "kit", "kit-low-wire" }, { "gendy-insects", "kit" } };
    for (const auto& pair : pairs)
    {
        std::vector<At> notes;
        for (int k = 0; k < 8; ++k) notes.push_back ({ (uint64_t) k, At::on, (pair[0][0] == 'k' ? 36 : 40) + k, 0.8 });
        notes.push_back ({ 800, At::off, 41 });
        notes.push_back ({ 960, At::on, 60, 0.7 });
        uint64_t first = 0;
        for (uint32_t block : { 128u, 1u, 37u, 4096u })
        {
            Instance synth;
            CHECK (synth.loadPreset (pair[0]));
            synth.render (1000.5 / 48000.0, notes, l, r, block);
            uint64_t h = hash (l, r);
            CHECK (synth.loadPreset (pair[1]));
            synth.render (0.1, { { 3, At::on, 43, 0.8 } }, l, r, block);
            CHECK (finite (l) && finite (r) && peak (l) > 0.001);
            h = h * 31 + hash (l, r);
            if (block == 128) first = h;
            CHECK (h == first);
        }
    }
    // The same preset again changes nothing: to the bit as if it had not been loaded.
    std::vector<float> kept, ignored;
    for (std::vector<float>* out : { &kept, &l })
    {
        Instance synth;
        CHECK (synth.loadPreset ("acid-fm"));
        synth.render (0.1, { { 0, At::on, 48, 0.8 } }, ignored, r);
        if (out == &l) CHECK (synth.loadPreset ("acid-fm"));
        synth.render (0.1, {}, *out, r);
    }
    CHECK (kept == l);
}
// What the second engines' review found: each of these failed on the build before.
void secondEngineReview()
{
    std::vector<float> l, r, l2, r2;
    auto play = [&] (Instance& m, double seconds, const std::vector<At>& events) { m.render (seconds, events, l, r); };
    auto machine = [] (Instance& m, int which, double engine, const std::vector<std::pair<std::string, double>>& data = {}) {
        m.setup ({ { "Machine", (double) which } });
        m.setup ({ { which == 17 ? "Data K" : "Data J", engine } });
        m.setup (data);
    };
    const char* const data[] = { "Data A", "Data B", "Data C", "Data D", "Data E", "Data F", "Data G", "Data H", "Data I" };
    auto enginesOf = [] (int which) { return which >= 1 && which <= 6 ? std::vector<double> { 0.5, 1.0 } : std::vector<double> { 1.0 }; };

    // Every Data of every second engine at both its ends, one at a time and at random, and under the LFO: never a NaN,
    // never a howl. (MD's HI-HAT broke at the top of FILTER.)
    for (int which = 0; which < 18; ++which)
    {
        if (which == 8) continue;
        for (const double engine : enginesOf (which))
        {
            uint32_t seed = 77u + (uint32_t) which;
            auto next = [&] { return seed = seed * 1664525u + 1013904223u, seed >> 16; };
            for (int take = 0; take < 24; ++take)
            {
                Instance m (take % 3 == 2 ? 44100.0 : 48000.0);
                machine (m, which, engine);
                if (take < 18) m.setup ({ { data[take / 2], (double) (take % 2) } });
                else for (const char* name : data) m.setup ({ { name, (double) (next() & 1) } });
                if (which >= 1 && which <= 6 && take == 7) m.setup ({ { "Data D", 0.8 }, { "LFO Depth", 1.0 }, { "LFO Dest", 6.0 }, { "LFO Speed", 0.7 } });
                play (m, 0.4, { { 0, At::on, 60, 1.0 }, { 9000, At::on, 43, 0.4 } });
                if (! finite (l) || peak (l) > 4.0) std::printf ("FAIL %s, engine %.1f, take %d: %s, peak %.2f\n", machines[which], engine, take, finite (l) ? "loud" : "not a number", peak (l)), ++failures;
                CHECK (finite (l) && finite (r));
            }
        }
    }
    // MD's HI-HAT up to the top of FILTER: there, and no louder.
    for (const double filter : { 0.9, 0.955, 0.96, 1.0 })
    {
        Instance m;
        machine (m, 4, 0.5, { { "Data D", filter } });
        play (m, 0.3, { { 0, At::on, 60, 1.0 } });
        CHECK (finite (l) && peak (l) > 0.05 && peak (l) < 1.0);
    }
    // LENGTH to INF under a note that has nearly gone: it stays where it is.
    for (const int which : { 11, 15 })
    {
        Instance m;
        machine (m, which, 1.0, { { "Data H", 0.7 } });
        play (m, 1.0, { { 0, At::on, 60, 1.0 }, { 12000, At::param, 0, 1.0, "Data H" } });
        const double before = peak (l, 11000, 12000);
        CHECK (before > 0.001 && before < 0.5 * peak (l) && peak (l, 12400) < 1.5 * before && peak (l, 40000) > 0.5 * before);
    }
    // A part turned up from nothing long after the hit is long gone, as the hit would have had it.
    for (const auto& [which, engine, part, least] : { std::tuple<int, double, const char*, double> { 1, 0.5, "Data E", 0.1 }, { 1, 0.5, "Data H", 0.1 }, { 1, 1.0, "Data E", 0.1 },
                                                      { 6, 0.5, "Data H", 0.1 }, { 6, 1.0, "Data H", 0.1 } })
    {
        Instance quiet, late;
        const uint64_t when = which == 6 ? 48000 : 24000;
        for (Instance* m : { &quiet, &late }) machine (*m, which, engine, { { which == 6 ? "Data F" : "Data B", 0.8 }, { part, 0.0 } });
        play (quiet, 1.5, { { 0, At::on, 60, 1.0 } });
        late.render (1.5, { { 0, At::on, 60, 1.0 }, { when, At::param, 0, 0.6, part } }, l2, r2);
        double added = 0.0;
        for (size_t i = 0; i < l.size(); ++i) added = std::max (added, (double) std::fabs (l[i] - l2[i]));
        if (added > least) std::printf ("FAIL %s, engine %.1f: %s turned up late adds %.3f\n", machines[which], engine, part, added), ++failures;
    }
    // MD's kick with DRIVE let down past where it stops clipping: no step.
    {
        Instance m;
        machine (m, 1, 0.5, { { "Data F", 0.21 }, { "Data B", 0.8 } });
        play (m, 0.3, { { 0, At::on, 60, 1.0 }, { 7200, At::param, 0, 0.19, "Data F" } });
        CHECK (maxJump (l, 7100, 7600) < 0.02);
    }
    // Notes end when all of them has gone, not only their loudest part.
    auto endsAt = [&] {
        size_t last = l.size();
        while (last > 0 && l[last - 1] == 0.0f) --last;
        return last > 0 && last < l.size() ? peak (l, last - std::min<size_t> (last, 48), last) : 1.0;
    };
    for (const double drive : { 0.0, 0.5, 1.0 })
    {
        Instance m;
        machine (m, 17, 1.0, { { "Data D", 0.5 }, { "Data H", drive } });
        play (m, 4.0, { { 0, At::on, 48, 1.0 } });
        CHECK (endsAt() < 0.001);
    }
    for (const double noise : { 0.5, 1.0 })
    {
        Instance m;
        machine (m, 6, 1.0, { { "Data H", noise }, { "Data G", 0.0 } });
        play (m, 6.0, { { 0, At::on, 60, 1.0 } });
        CHECK (endsAt() < 0.001);
    }
    {
        Instance m;
        machine (m, 13, 1.0, { { "Data G", 1.0 }, { "Data B", 0.3 } });
        play (m, 6.0, { { 0, At::on, 36, 1.0 } });
        CHECK (endsAt() < 0.001);
    }
    // RAW TONE's sine swept past hearing does not set the open filter ringing.
    for (const double rate : { 44100.0, 48000.0, 96000.0 })
    {
        Instance m (rate);
        machine (m, 7, 1.0, { { "Data A", 0.0 }, { "Data B", 0.8 }, { "Data D", 1.0 }, { "Filter Reso", 1.0 } });
        play (m, 1.0, { { 0, At::on, 60, 1.0 } });
        CHECK (finite (l) && peak (l) > 0.1 && peak (l) < 2.0);
    }
    // PHASEBEND's GRIT comes in without an old sample; and a soft note bent down into its softening without one either.
    {
        Instance m;
        machine (m, 10, 1.0, { { "Data H", 0.3 } });
        play (m, 1.0, { { 0, At::on, 57, 1.0 }, { 12000, At::param, 0, 0.0, "Data H" }, { 30011, At::param, 0, 0.02, "Data H" } });
        CHECK (maxJump (l, 29900, 30200) < 1.5 * maxJump (l, 20000, 29000) + 0.02);
    }
    // MD's kick is the same drum at any rate, from its start.
    {
        std::vector<double> at;
        for (const double rate : { 48000.0, 192000.0 })
        {
            Instance m (rate);
            machine (m, 1, 0.5, { { "Data E", 0.6 } });
            play (m, 0.1, { { 0, At::on, 60, 1.0 } });
            for (const double t : { 0.007, 0.008, 0.009, 0.011, 0.014, 0.02 }) at.push_back (l[(size_t) (t * rate)]);
        }
        for (size_t i = 0; i < 6; ++i) CHECK (std::fabs (at[i] - at[i + 6]) < 0.06);
    }
    // A CLAP whose BURSTS are turned down in the middle still dies away.
    for (const double engine : { 0.5, 1.0 })
    {
        Instance m;
        machine (m, 3, engine, { { "Data A", 1.0 }, { "Data C", 0.6 } });
        play (m, 1.0, { { 0, At::on, 60, 1.0 }, { 1200, At::param, 0, 0.0, "Data A" } });
        CHECK (peak (l, 2900, 4000) > 0.01 && peak (l, 40000) < 0.01);
    }
    // FM TONE too plays out on the engine it was struck with, and the next note takes the new one.
    for (const double engine : { 0.0, 1.0 })
    {
        Instance m, turned;
        for (Instance* one : { &m, &turned }) machine (*one, 0, engine, { { "FM A Level", 0.5 } });
        play (m, 0.6, { { 0, At::on, 57, 1.0 } });
        turned.render (0.6, { { 0, At::on, 57, 1.0 }, { 9000, At::param, 0, 1.0 - engine, "Data J" } }, l2, r2);
        CHECK (l == l2);
        play (m, 0.6, { { 0, At::on, 64, 1.0 } });
        turned.render (0.6, { { 0, At::on, 64, 1.0 } }, l2, r2);
        CHECK (l != l2);
    }
    // FM DRUM's FDBK moves alone: the drum takes it.
    for (const double engine : { 0.5, 1.0 })
    {
        Instance m, turned;
        for (Instance* one : { &m, &turned }) machine (*one, 6, engine, { { "Data F", 0.8 } });
        play (m, 0.6, { { 0, At::on, 60, 1.0 } });
        turned.render (0.6, { { 0, At::on, 60, 1.0 }, { 9000, At::param, 0, 0.8, "Data I" } }, l2, r2);
        CHECK (l != l2);
    }
    // A parameter's default, as a host's reset has it, is its machine's.
    {
        Instance m;
        auto resets = [&] (const std::string& name) {
            clap_param_info info {};
            for (uint32_t i = 0; i < m.params->count (m.plugin); ++i)
                if (m.params->get_info (m.plugin, i, &info) && info.id == m.id (name)) return info.default_value;
            return -1.0;
        };
        for (int which = 17; which >= 0; --which)
        {
            if (which == 8) continue;
            m.setup ({ { "Machine", (double) which } });
            for (const char letter : std::string ("ABCDEFGHIJK")) CHECK (resets (std::string ("Data ") + letter) == m.value (std::string ("Data ") + letter));
        }
        for (int which = 0; which < 12; ++which)
        {
            m.setup ({ { "Kit 3 Machine", (double) which } });
            for (const char letter : std::string ("ABCDEFGHIJK")) CHECK (resets (std::string ("Kit 3 Data ") + letter) == m.value (std::string ("Kit 3 Data ") + letter));
        }
    }
    // FM TONE on V1 with 0.25 in RATIO B2, saved and loaded: 0.25 still.
    {
        Instance m, back;
        m.setup ({ { "Data D", 0.5 }, { "Data I", 0.0 }, { "Data J", 0.0 } });
        loadState (back, savedState (m));
        CHECK (back.value ("Data I") == 0.0 && back.text ("Data J") == "V1" && savedState (back) == savedState (m));
    }
    // DRIVE on, off and up under a held FM TONE: it goes across, without a step.
    for (const auto& [from, to] : { std::pair { 0.0, 1.0 }, std::pair { 1.0, 0.0 }, std::pair { 0.2, 1.0 } })
    {
        double step = 0.0, usual = 0.0;
        for (uint32_t at = 9600; at < 9600 + 24 * 32; at += 32)
        {
            Instance m;
            machine (m, 0, 1.0, { { "FM A Level", 0.3 }, { "FM A End", 1.0 }, { "Amp Drive", from } });
            play (m, 0.3, { { 0, At::on, 33, 1.0 }, { at, At::param, 0, to, "Amp Drive" } });
            if (at == 9600)
            {
                Instance split;
                machine (split, 0, 1.0, { { "FM A Level", 0.3 }, { "FM A End", 1.0 }, { "Amp Drive", from } });
                split.render (0.3, { { 0, At::on, 33, 1.0 }, { at, At::param, 0, to, "Amp Drive" } }, l2, r2, 7);
                CHECK (l == l2 && r == r2);
            }
            auto most = [&] (size_t a, size_t b) { return maxJump (l, a, b); };
            step = std::max (step, most (at - 1, at + 64)), usual = std::max ({ usual, most (at - 1500, at - 2), most (at + 1500, at + 3000) });
        }
        CHECK (step < 2.0 * usual);
    }
    // A high C with all of HARM's partials: they do not fold back as low tones.
    for (const double key : { 108.0, 114.0, 120.0 })
    {
        Instance m;
        machine (m, 0, 1.0, { { "Data A", 0.0 }, { "Data E", 0.5 - 0.5 * 19.0 / 26.0 }, { "Data G", 0.0 }, { "Data H", 0.0 }, { "FM A Level", 0.0 }, { "FM B Level", 0.0 } });
        play (m, 0.5, { { 0, At::on, (int) key, 1.0 } });
        const double hz = 440.0 * std::exp2 ((key - 69.0) / 12.0);
        auto tone = [&] (double f) {
            double re = 0.0, im = 0.0;
            for (size_t i = 0; i < 12000; ++i)
            {
                const double w = 2.0 * 3.14159265358979323846 * f / 48000.0 * (double) i, fade = 0.5 - 0.5 * std::cos (2.0 * 3.14159265358979323846 * (double) i / 12000.0);
                re += fade * l[8000 + i] * std::cos (w), im += fade * l[8000 + i] * std::sin (w);
            }
            return std::sqrt (re * re + im * im);
        };
        for (int k = 3; k <= 11; k += 2)
        {
            const double back = std::fabs (std::remainder (k * hz, 96000.0));
            if (k * hz > 48000.0 && back < 18000.0) CHECK (tone (back) < 0.003 * tone (hz)); // 50 dB down
        }
    }
    // A velocity that is not a number: no sound, or one at the least of it, but never a NaN.
    for (int which = 0; which < 18; ++which)
        for (const double engine : { 0.0, 1.0 })
        {
            Instance m;
            machine (m, which, engine);
            play (m, 0.05, { { 0, At::on, 60, std::nan ("") } });
            CHECK (finite (l) && finite (r));
            play (m, 0.05, { { 0, At::on, 60, 1.0 } });
            CHECK (finite (l) && finite (r) && peak (l) > 0.001);
        }
}

} // namespace

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("usage: host Machine.clap OUT_FOLDER\n"); return 2; }
    void* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    if (lib == nullptr) { std::printf ("cannot open %s: %s\n", argv[1], dlerror()); return 1; }
    entry = static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry"));
    CHECK (entry && entry->init (argv[1]));
    factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    CHECK (factory != nullptr);
    if (factory == nullptr) return 1;
    description();
    sp16Lifecycle();
    parameters();
    fmTone (argv[2]);
    fmEngines();
    drumEngines();
    toneEngines();
    finishing();
    drums (argv[2]);
    kit (argv[2]);
    padMap (argv[1]);
    padsAndBanks();
    barrage (argv[2]);
    struckAmpEnvelopes();
    screen();
    padLights();
    hostCopies();
    refusedReports();
    engineFindings();
    stateAndPresets();
    kitLowWire();
    kitAndStates();
    engineReview();
    repeatedKeys();
    dataAtNote();
    reviewFixes();
    sameFrameReview();
    presetOverNotes();
    blockSizes();
    blockSizesBarrage();
    secondEngineReview();
    fuzz();
    entry->deinit();
    std::printf ("%s: %d checks, %d failed\n", failures ? "FAILED" : "ok", checks, failures);
    return failures ? 1 : 0;
}
