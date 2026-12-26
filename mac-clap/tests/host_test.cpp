#include <clap/clap.h>
#include "state_rescan.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dlfcn.h>
#endif

extern "C"
{
typedef struct hdslave_desktop_debug_api
{
    uint32_t version;
    bool (*ui_open) (const clap_plugin_t* plugin);
    void (*ui_close) (const clap_plugin_t* plugin);
    const uint32_t* (*ui_render) (const clap_plugin_t* plugin, int w, int h, int scale, int* physW, int* physH);
    void (*ui_mouse) (const clap_plugin_t* plugin, int kind, float x, float y, int button, uint32_t mods, float delta, int clicks);
    int (*preset_count) (const clap_plugin_t* plugin);
    bool (*preset_load) (const clap_plugin_t* plugin, int index);
    double (*ms_per_full_render) (const clap_plugin_t* plugin, int w, int h, int scale);
} hdslave_desktop_debug_api_t;
}

namespace
{
constexpr uint64_t kHostCanary = 0x4844534C5544494Full;

struct StrictHostCtx
{
    uint64_t canary = kHostCanary;
    const clap_host_t* expectedHost = nullptr;
    int badHostCalls = 0;
    int paramRescans = 0;
    int flushRequests = 0;
    int presetLoadedCalls = 0;
    int stateDirtyCalls = 0;
    int callbackRequests = 0;
    int processRequests = 0;
    clap_id openGesture = CLAP_INVALID_ID;
    uint32_t lastOutTime = 0;
    int bareParamValues = 0;
    int outParamValues = 0;
};

void checkHostPtr (const clap_host_t* h, const char* fn)
{
    if (!h || !h->host_data)
    {
        std::fprintf (stderr, "FAIL: %s called with null host/host_data!\n", fn);
        std::abort();
    }
    auto* ctx = static_cast<StrictHostCtx*> (h->host_data);
    if (ctx->canary != kHostCanary || h != ctx->expectedHost)
    {
        std::fprintf (stderr, "FAIL: %s called with WRONG clap_host pointer (proxy leak — causes FL Studio crash)!\n", fn);
        std::abort();
    }
}

void CLAP_ABI hParamsRescan (const clap_host_t* h, clap_param_rescan_flags)
{
    checkHostPtr (h, "host_params.rescan");
    ++static_cast<StrictHostCtx*> (h->host_data)->paramRescans;
}
void CLAP_ABI hParamsClear (const clap_host_t* h, clap_id, clap_param_clear_flags)
{
    checkHostPtr (h, "host_params.clear");
}
void CLAP_ABI hParamsFlush (const clap_host_t* h)
{
    checkHostPtr (h, "host_params.request_flush");
    ++static_cast<StrictHostCtx*> (h->host_data)->flushRequests;
}
const clap_host_params_t kHostParams { hParamsRescan, hParamsClear, hParamsFlush };

void CLAP_ABI hPresetError (const clap_host_t* h, uint32_t, const char* loc, const char* key, int32_t, const char*)
{
    checkHostPtr (h, "host_preset_load.on_error");
    if (!loc || !key)
    {
        std::fprintf (stderr, "FAIL: host_preset_load.on_error received NULL string!\n");
        std::abort();
    }
}
void CLAP_ABI hPresetLoaded (const clap_host_t* h, uint32_t, const char* loc, const char* key)
{
    checkHostPtr (h, "host_preset_load.loaded");
    if (!loc || !key)
    {
        std::fprintf (stderr, "FAIL: host_preset_load.loaded received NULL location/key (crashes FL Studio)!\n");
        std::abort();
    }
    ++static_cast<StrictHostCtx*> (h->host_data)->presetLoadedCalls;
}
const clap_host_preset_load_t kHostPresetLoad { hPresetError, hPresetLoaded };

void CLAP_ABI hStateDirty (const clap_host_t* h)
{
    checkHostPtr (h, "host_state.mark_dirty");
    ++static_cast<StrictHostCtx*> (h->host_data)->stateDirtyCalls;
}
const clap_host_state_t kHostState { hStateDirty };

const void* CLAP_ABI hostGetExtension (const clap_host_t* h, const char* id)
{
    checkHostPtr (h, "host.get_extension");
    if (!id) return nullptr;
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &kHostParams;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0 || std::strcmp (id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0) return &kHostPresetLoad;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &kHostState;
    return nullptr;
}
void CLAP_ABI hostRequestRestart (const clap_host_t* h) { checkHostPtr (h, "host.request_restart"); }
void CLAP_ABI hostRequestProcess (const clap_host_t* h)
{
    checkHostPtr (h, "host.request_process");
    ++static_cast<StrictHostCtx*> (h->host_data)->processRequests;
}
void CLAP_ABI hostRequestCallback (const clap_host_t* h)
{
    checkHostPtr (h, "host.request_callback");
    ++static_cast<StrictHostCtx*> (h->host_data)->callbackRequests;
}

uint32_t CLAP_ABI emptyInSize (const clap_input_events_t*) { return 0; }
const clap_event_header_t* CLAP_ABI emptyInGet (const clap_input_events_t*, uint32_t) { return nullptr; }
bool CLAP_ABI strictOutPush (const clap_output_events_t* list, const clap_event_header_t* h)
{
    auto* ctx = static_cast<StrictHostCtx*> (list->ctx);
    if (!ctx || !h) return false;
    if (h->time < ctx->lastOutTime)
    {
        std::fprintf (stderr, "FAIL: out_events non-monotonic time (%u < %u)!\n", h->time, ctx->lastOutTime);
        std::abort();
    }
    ctx->lastOutTime = h->time;
    if (h->space_id == CLAP_CORE_EVENT_SPACE_ID)
    {
        if (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN)
            ctx->openGesture = reinterpret_cast<const clap_event_param_gesture_t*> (h)->param_id;
        else if (h->type == CLAP_EVENT_PARAM_GESTURE_END)
            ctx->openGesture = CLAP_INVALID_ID;
        else if (h->type == CLAP_EVENT_PARAM_VALUE)
        {
            ++ctx->outParamValues;
            const auto* pv = reinterpret_cast<const clap_event_param_value_t*> (h);
            if (ctx->openGesture != pv->param_id)
            {
                ++ctx->bareParamValues;
                std::fprintf (stderr, "FAIL: bare CLAP_EVENT_PARAM_VALUE without gesture (id=%u)!\n", pv->param_id);
                std::abort();
            }
        }
    }
    return true;
}

// A host's output queue that can be full (`refuse`): the parameter values it took, with their frames, and how many
// events it refused.
struct Queue
{
    bool refuse = false;
    int refused = 0;
    std::vector<std::pair<clap_id, double>> values;
    std::vector<uint32_t> times;
};
bool CLAP_ABI queuePush (const clap_output_events_t* list, const clap_event_header_t* h)
{
    auto* q = static_cast<Queue*> (list->ctx);
    if (q->refuse)
    {
        ++q->refused;
        return false;
    }
    if (h->space_id == CLAP_CORE_EVENT_SPACE_ID && h->type == CLAP_EVENT_PARAM_VALUE)
    {
        const auto* v = reinterpret_cast<const clap_event_param_value_t*> (h);
        q->values.push_back ({ v->param_id, v->value });
        q->times.push_back (h->time);
    }
    return true;
}

// Parameter values from the host, all at frame 0.
struct ParamEvents
{
    std::vector<clap_event_param_value_t> events;
    void add (clap_id id, double value)
    {
        clap_event_param_value_t e {};
        e.header = { sizeof (e), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = id;
        e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = value;
        events.push_back (e);
    }
    static uint32_t CLAP_ABI size (const clap_input_events_t* l) { return uint32_t (static_cast<const ParamEvents*> (l->ctx)->events.size()); }
    static const clap_event_header_t* CLAP_ABI get (const clap_input_events_t* l, uint32_t i)
    {
        return &static_cast<const ParamEvents*> (l->ctx)->events[i].header;
    }
    clap_input_events_t list() { return { this, size, get }; }
};

struct MemStream
{
    std::vector<uint8_t> data;
    size_t readPos = 0;

    static int64_t CLAP_ABI write (const clap_ostream_t* s, const void* buf, uint64_t size)
    {
        auto* self = static_cast<MemStream*> (s->ctx);
        const auto* b = static_cast<const uint8_t*> (buf);
        self->data.insert (self->data.end(), b, b + size);
        return int64_t (size);
    }

    static int64_t CLAP_ABI read (const clap_istream_t* s, void* buf, uint64_t size)
    {
        auto* self = static_cast<MemStream*> (s->ctx);
        size_t avail = (self->readPos < self->data.size()) ? (self->data.size() - self->readPos) : 0;
        size_t n = avail < size ? avail : size_t (size);
        if (n > 0)
        {
            std::memcpy (buf, self->data.data() + self->readPos, n);
            self->readPos += n;
        }
        return int64_t (n);
    }
};

void writePpm (const std::string& path, const uint32_t* argb, int w, int h)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (!f) return;
    std::fprintf (f, "P6\n%d %d\n255\n", w, h);
    std::vector<uint8_t> row (size_t (w) * 3);
    for (int y = 0; y < h; ++y)
    {
        const uint32_t* src = argb + size_t (y) * size_t (w);
        for (int x = 0; x < w; ++x)
        {
            const uint32_t p = src[x];
            row[size_t (x) * 3 + 0] = uint8_t ((p >> 16) & 0xFFu);
            row[size_t (x) * 3 + 1] = uint8_t ((p >> 8) & 0xFFu);
            row[size_t (x) * 3 + 2] = uint8_t (p & 0xFFu);
        }
        std::fwrite (row.data(), 1, row.size(), f);
    }
    std::fclose (f);
}

std::string resolveBinaryPath (const std::string& clapPath, std::string& baseOut)
{
    size_t slash = clapPath.find_last_of ("/\\");
    std::string base = (slash == std::string::npos) ? clapPath : clapPath.substr (slash + 1);
    if (base.size() > 5 && base.substr (base.size() - 5) == ".clap")
        base = base.substr (0, base.size() - 5);
    baseOut = base;
#ifdef __APPLE__
    return clapPath + "/Contents/MacOS/" + base;
#else
    return clapPath;
#endif
}

// 0.1.5: Machine's own reports (a new machine's Data A-K reset after automation, and a Data value told back after
// one) survive a host whose queue is full: kept, told once later with their current values, with a request to be run
// again (a block while active, a flush while not). A flush with no queue at all keeps them too, and asks for no flush
// from inside it (a host that answered with another such flush would loop).
bool testRefusedReports (const clap_plugin_factory_t* factory, const char* id)
{
    bool ok = true;
    auto check = [&] (bool c, const char* what) {
        if (!c)
        {
            std::fprintf (stderr, "FAIL: refused reports: %s\n", what);
            ok = false;
        }
    };
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    ctx.expectedHost = &host;
    const clap_id machine = 0, dataB = 2, data[11] = { 1, 2, 3, 4, 5, 6, 7, 8, 33, 34, 35 }; // Data A-H, I to K
    for (bool active : { true, false })
    {
        const clap_plugin_t* plug = factory->create_plugin (factory, &host, id);
        if (!plug || !plug->init (plug)) return false;
        const auto* params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
        check (params && plug->activate (plug, 48000.0, 32, 512) && plug->start_processing (plug), "activate");
        if (!params) return false;
        Queue q;
        clap_output_events_t out { &q, queuePush };
        ParamEvents change, none;
        change.add (machine, 9); // FM TONE to TERRAIN: Data A-K reset
        change.add (dataB, 0.9); // set after the reset: told back
        clap_input_events_t changeList = change.list(), noneList = none.list();
        float l[256] {}, r[256] {};
        float* outs[2] = { l, r };
        clap_audio_buffer_t buffer { nullptr, nullptr, 2, 0, 0 };
        buffer.data32 = outs;
        auto block = [&] (const clap_input_events_t* in) {
            clap_process_t proc {};
            proc.frames_count = 256;
            proc.audio_outputs = &buffer;
            proc.audio_outputs_count = 1;
            proc.in_events = in;
            proc.out_events = &out;
            plug->process (plug, &proc);
        };
        const int wakes = ctx.processRequests, flushes = ctx.flushRequests;
        if (active)
        {
            q.refuse = true;
            block (&changeList);
            check (q.values.empty() && q.refused > 0, "a full queue takes nothing");
            check (ctx.processRequests > wakes, "a refused block asks to be run again");
            q.refuse = false;
            block (&noneList);
            block (&noneList);
        }
        else
        {
            plug->stop_processing (plug);
            plug->deactivate (plug);
            params->flush (plug, &changeList, nullptr);
            params->flush (plug, &noneList, nullptr);
            check (ctx.flushRequests == flushes, "a flush with no queue asks for no flush");
            q.refuse = true;
            params->flush (plug, &noneList, &out);
            check (q.refused > 0 && ctx.flushRequests > flushes, "a refused inactive flush asks for another");
            q.refuse = false;
            params->flush (plug, &noneList, &out);
            params->flush (plug, &noneList, &out);
            check (plug->activate (plug, 48000.0, 32, 512) && plug->start_processing (plug), "activate again");
        }
        // Each of the eleven told exactly once, as it is now, after the call's own events: a block's last frame, a flush's 0.
        check (q.values.size() == 11, "the eleven Data told once each");
        for (clap_id d : data)
        {
            double now = -1.0;
            params->get_value (plug, d, &now);
            int seen = 0;
            for (size_t i = 0; i < q.values.size(); ++i)
                if (q.values[i].first == d)
                {
                    ++seen;
                    check (q.values[i].second == now && q.times[i] == (active ? 255u : 0u), "told with its current value");
                }
            check (seen == 1, "each Data told exactly once");
        }
        double b = 0.0;
        params->get_value (plug, dataB, &b);
        check (std::fabs (b - 0.9) < 1e-6, "Data B keeps the host's later value");
        plug->stop_processing (plug);
        plug->deactivate (plug);
        plug->destroy (plug);
    }

    // The host's own value outlasts a retried report: after a refused change to TERRAIN, the host sets Data B at frame 0
    // of the next block (or in the next flush), with room for everything. The last Data B it hears is its own 0.9, as
    // Machine holds it; the other Data arrive at TERRAIN's defaults, read from an instance switched to it.
    double terrain[10] {};
    for (int pass = 0; pass < 3; ++pass) // the reference, then a block, then a flush
    {
        const bool reference = pass == 0, active = pass == 1;
        const clap_plugin_t* plug = factory->create_plugin (factory, &host, id);
        if (!plug || !plug->init (plug)) return false;
        const auto* params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
        check (params && plug->activate (plug, 48000.0, 32, 512) && plug->start_processing (plug), "activate");
        if (!params) return false;
        Queue q;
        clap_output_events_t out { &q, queuePush };
        ParamEvents change, own;
        change.add (machine, 9);
        own.add (dataB, 0.9);
        clap_input_events_t changeList = change.list(), ownList = own.list();
        float l[256] {}, r[256] {};
        float* outs[2] = { l, r };
        clap_audio_buffer_t buffer { nullptr, nullptr, 2, 0, 0 };
        buffer.data32 = outs;
        auto block = [&] (const clap_input_events_t* in) {
            clap_process_t proc {};
            proc.frames_count = 256;
            proc.audio_outputs = &buffer;
            proc.audio_outputs_count = 1;
            proc.in_events = in;
            proc.out_events = &out;
            plug->process (plug, &proc);
        };
        if (reference)
        {
            block (&changeList);
            for (int k = 0; k < 10; ++k) params->get_value (plug, data[k], &terrain[k]);
        }
        else
        {
            if (!active)
            {
                plug->stop_processing (plug);
                plug->deactivate (plug);
            }
            q.refuse = true;
            if (active) block (&changeList);
            else params->flush (plug, &changeList, &out);
            check (q.values.empty() && q.refused > 0, "a full queue takes nothing");
            q.refuse = false;
            if (active) block (&ownList);
            else params->flush (plug, &ownList, &out);
            for (int k = 0; k < 10; ++k)
            {
                double now = -1.0, heard = -2.0;
                params->get_value (plug, data[k], &now);
                for (const auto& [i, v] : q.values)
                    if (i == data[k]) heard = v;
                check (heard == now, active ? "a block: the host last hears what Machine holds" : "a flush: the host last hears what Machine holds");
                check (data[k] == dataB ? std::fabs (now - 0.9) < 1e-6 : now == terrain[k], "the host's Data B, and the other Data at their defaults");
            }
            if (!active) check (plug->activate (plug, 48000.0, 32, 512) && plug->start_processing (plug), "activate again");
        }
        plug->stop_processing (plug);
        plug->deactivate (plug);
        plug->destroy (plug);
    }
    return ok;
}

// A preset loaded while a note sounds makes no click, whatever filter type, drive, algorithm or machine it brings; a held
// note of the same machine plays on; and the sound is the same at any block size, with the load inside a 32-frame step.
bool testPresetOverNote (const clap_plugin_factory_t* factory, const char* pluginId)
{
    const std::vector<std::string> keys { "default", "fm-pad", "acid-fm", "terrain-drone", "phase-acid", "vox-choir", "pluck-harp",
                                          "gendy-insects", "pulsar-formant", "full-organ", "fm-bass", "kick", "kit", "gong" };
    int clicks = 0, wrongHold = 0, differ = 0, pairs = 0;
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    ctx.expectedHost = &host;
    // `a` played for `before` frames from a note on its first, then `b` loaded and `after` frames more: the left channel.
    const auto play = [&] (const std::string& a, const std::string& b, uint32_t before, uint32_t after, uint32_t block) {
        std::vector<float> heard;
        const clap_plugin_t* plug = factory->create_plugin (factory, &host, pluginId);
        if (!plug || !plug->init (plug)) return heard;
        const auto* presets = static_cast<const clap_plugin_preset_load_t*> (plug->get_extension (plug, CLAP_EXT_PRESET_LOAD));
        const auto load = [&] (const std::string& key) {
            return presets && presets->from_location (plug, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key.c_str());
        };
        bool ok = load (a) && plug->activate (plug, 48000.0, 1, 4096) && plug->start_processing (plug);
        clap_event_note_t note {};
        note.header = { sizeof (note), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 };
        note.note_id = -1, note.key = 48, note.velocity = 0.8;
        for (uint32_t at = 0; ok && at < before + after;)
        {
            if (at == before) ok = load (b);
            const uint32_t n = std::min (block, (at < before ? before : before + after) - at);
            std::vector<float> l (n), r (n);
            float* outs[2] = { l.data(), r.data() };
            clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
            const clap_input_events_t in { at == 0 ? &note.header : nullptr, [] (const clap_input_events_t* e) { return e->ctx ? 1u : 0u; },
                [] (const clap_input_events_t* e, uint32_t) { return static_cast<const clap_event_header_t*> (e->ctx); } };
            const clap_output_events_t out { &ctx, strictOutPush };
            ctx.lastOutTime = 0;
            clap_process_t proc {};
            proc.steady_time = at;
            proc.frames_count = n;
            proc.audio_outputs = &buffer;
            proc.audio_outputs_count = 1;
            proc.in_events = &in;
            proc.out_events = &out;
            plug->process (plug, &proc);
            heard.insert (heard.end(), l.begin(), l.end());
            at += n;
        }
        if (!ok) heard.clear();
        plug->stop_processing (plug);
        plug->deactivate (plug);
        plug->destroy (plug);
        return heard;
    };
    const auto steepest = [] (const std::vector<float>& x, size_t from, size_t to) {
        float s = 0.0f;
        for (size_t i = from; i < to; ++i) s = std::max (s, std::fabs (x[i] - x[i - 1]));
        return s;
    };
    for (size_t i = 0; i < 10; ++i)
        for (size_t j = 0; j < keys.size(); ++j)
        {
            if (i == j) continue;
            ++pairs;
            const auto x = play (keys[i], keys[j], 24000, 10080, 128);
            if (x.size() != 34080)
            {
                std::fprintf (stderr, "FAIL: preset over a note: %s to %s did not load\n", keys[i].c_str(), keys[j].c_str());
                return false;
            }
            const float step = steepest (x, 24000, 24480), usual = std::max (steepest (x, 14400, 24000), steepest (x, 24481, x.size()));
            const bool click = step > 0.05f && step > 3.0f * usual;
            if (click) std::fprintf (stderr, "FAIL: preset over a note: %s to %s, a step of %.3f, %.3f around it\n", keys[i].c_str(), keys[j].c_str(), step, usual);
            clicks += click;
            float late = 0.0f;
            for (size_t k = 25000; k < x.size(); ++k) late = std::max (late, std::fabs (x[k]));
            const auto fm = [] (const std::string& k) { return k == "default" || k == "acid-fm" || k.compare (0, 3, "fm-") == 0; };
            wrongHold += (late > 0.001f) != (fm (keys[i]) && fm (keys[j])); // a new machine stops the note, the same one holds it
            if (j == i + 1)
                for (uint32_t block : { 1u, 37u, 4096u }) differ += play (keys[i], keys[j], 1000, 4800, block) != play (keys[i], keys[j], 1000, 4800, 128);
        }
    if (clicks || wrongHold || differ)
        std::fprintf (stderr, "FAIL: preset over a note: %d of %d click, %d notes held or stopped wrongly, %d differ by block size\n", clicks, pairs, wrongHold, differ);
    else
        std::printf ("ok    a preset loaded over a held note makes no click (%d pairs)\n", pairs);
    return !clicks && !wrongHold && !differ;
}

// The host's own value stands. A panel edit, or a mapped controller, and a value the host sets later in the same block for
// that parameter: the plug-in ends on the host's, so the host must not be told the older one (its knob and readout would
// stay on it). A value set no later than the edit, or another parameter's, leaves the report as it was.
bool testHostValueStands (const clap_plugin_factory_t* factory, const char* pluginId)
{
    bool ok = true;
    auto check = [&] (bool c, const char* what) {
        if (!c) std::fprintf (stderr, "FAIL: the host's value stands: %s\n", what), ok = false;
    };
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    ctx.expectedHost = &host;
    const clap_plugin_t* plug = factory->create_plugin (factory, &host, pluginId);
    if (!plug || !plug->init (plug)) return false;
    const auto* params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
    const auto* state = static_cast<const clap_plugin_state_t*> (plug->get_extension (plug, CLAP_EXT_STATE));
    const auto* dbg = static_cast<const hdslave_desktop_debug_api_t*> (plug->get_extension (plug, "com.hdslave.desktop.debug/1"));
    if (!params || !state || !dbg || !plug->activate (plug, 48000.0, 1, 512) || !plug->start_processing (plug)) return false;

    // One block: the host's events in, what it is told out.
    union Any { clap_event_header_t header; clap_event_param_value_t param; clap_event_midi_t midi; };
    std::vector<Any> events;
    struct Told
    {
        std::vector<std::pair<clap_id, double>> values;
        int open = 0;
        bool unpaired = false;
        static bool CLAP_ABI push (const clap_output_events_t* l, const clap_event_header_t* h)
        {
            auto* t = static_cast<Told*> (l->ctx);
            if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return true;
            if (h->type == CLAP_EVENT_PARAM_VALUE)
            {
                const auto* v = reinterpret_cast<const clap_event_param_value_t*> (h);
                t->values.push_back ({ v->param_id, v->value });
            }
            t->open += (h->type == CLAP_EVENT_PARAM_GESTURE_BEGIN) - (h->type == CLAP_EVENT_PARAM_GESTURE_END);
            t->unpaired |= t->open < 0 || t->open > 1;
            return true;
        }
    } told;
    auto param = [&] (uint32_t time, clap_id id, double v) {
        Any a;
        std::memset (&a, 0, sizeof (a));
        a.param.header = { sizeof (clap_event_param_value_t), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        a.param.param_id = id;
        a.param.note_id = a.param.port_index = a.param.channel = a.param.key = -1;
        a.param.value = v;
        events.push_back (a);
    };
    constexpr uint8_t cc = 20; // no plug-in here has a use of its own for it
    auto controller = [&] (uint32_t time, uint8_t v) {
        Any a;
        std::memset (&a, 0, sizeof (a));
        a.midi.header = { sizeof (clap_event_midi_t), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0 };
        a.midi.data[0] = 0xb0, a.midi.data[1] = cc, a.midi.data[2] = v;
        events.push_back (a);
    };
    auto block = [&] {
        float l[256] {}, r[256] {};
        float* outs[2] = { l, r };
        clap_audio_buffer_t buffer { outs, nullptr, 2, 0, 0 };
        const clap_input_events_t in { &events,
            [] (const clap_input_events_t* e) { return (uint32_t) static_cast<const std::vector<Any>*> (e->ctx)->size(); },
            [] (const clap_input_events_t* e, uint32_t i) { return &(*static_cast<const std::vector<Any>*> (e->ctx))[i].header; } };
        const clap_output_events_t out { &told, Told::push };
        told.values.clear();
        clap_process_t proc {};
        proc.frames_count = 256;
        proc.audio_outputs = &buffer;
        proc.audio_outputs_count = 1;
        proc.in_events = &in;
        proc.out_events = &out;
        plug->process (plug, &proc);
        events.clear();
        check (told.open == 0 && !told.unpaired, "a gesture left open");
    };
    auto value = [&] (clap_id id) { double v = -1.0; params->get_value (plug, id, &v); return v; };
    auto toldOf = [&] (clap_id id) { int n = 0; for (const auto& v : told.values) n += v.first == id; return n; };

    // Two continuous parameters: `a`, which the panel edits, and `b`.
    std::vector<clap_param_info_t> knobs;
    for (uint32_t i = 0; i < params->count (plug); ++i)
    {
        clap_param_info_t info {};
        if (params->get_info (plug, i, &info) && (info.flags & CLAP_PARAM_IS_AUTOMATABLE) != 0
            && (info.flags & (CLAP_PARAM_IS_STEPPED | CLAP_PARAM_IS_READONLY | CLAP_PARAM_IS_HIDDEN)) == 0)
            knobs.push_back (info);
    }
    if (knobs.size() < 2) return false;
    // The panel edits by a drag: the first knob on it that moves one of them.
    int panelW = 0, panelH = 0;
    if (!dbg->ui_open (plug) || !dbg->ui_render (plug, 1400, 640, 1, &panelW, &panelH)) return false; // laid out by a paint
    clap_param_info_t a {}, b {};
    float x = 0.0f, y = 0.0f;
    bool found = false, up = false;
    auto edit = [&] {
        up = !up;
        dbg->ui_mouse (plug, 0, x, y, 0, 0, 0.0f, 1);
        dbg->ui_mouse (plug, 1, x, up ? y - 30.0f : y + 30.0f, 0, 0, 0.0f, 1);
        dbg->ui_mouse (plug, 2, x, up ? y - 30.0f : y + 30.0f, 0, 0, 0.0f, 1);
    };
    for (y = 120.0f; !found && y < 640.0f; y += found ? 0.0f : 20.0f)
        for (x = 40.0f; !found && x < 1000.0f; x += found ? 0.0f : 40.0f)
        {
            edit();
            block();
            for (const auto& k : knobs)
                if (toldOf (k.id) == (int) told.values.size() && !told.values.empty()) a = k, found = true;
        }
    if (!found)
    {
        check (false, "no knob on the panel the test could drag");
        return false;
    }
    b = knobs[knobs[0].id == a.id ? 1 : 0];
    auto mid = [&] (const clap_param_info_t& p, double at) { return p.min_value + at * (p.max_value - p.min_value); };
    auto is = [&] (const clap_param_info_t& p, double v) { return std::fabs (value (p.id) - v) <= 1.0e-6 * (p.max_value - p.min_value); };
    auto lastIsValue = [&] { return !told.values.empty() && std::fabs (told.values.back().second - value (a.id)) <= 1.0e-6 * (a.max_value - a.min_value); };

    edit();
    param (100, a.id, mid (a, 0.4));
    block();
    check (is (a, mid (a, 0.4)) && toldOf (a.id) == 0, "a panel edit, then the host's value in the block");
    edit();
    param (100, b.id, mid (b, 0.4));
    block();
    check (is (b, mid (b, 0.4)) && toldOf (a.id) > 0 && lastIsValue(), "a panel edit, and the host's value of another parameter");
    edit();
    param (0, a.id, mid (a, 0.4));
    block();
    check (toldOf (a.id) == 0 ? is (a, mid (a, 0.4)) : lastIsValue(), "a panel edit, and the host's value on the first frame");

    // A controller mapped to `a`, as a saved project holds it: the last 128 words of the desktop state.
    MemStream saved;
    clap_ostream_t os { &saved, MemStream::write };
    check (state->save (plug, &os) && saved.data.size() > 512, "state save");
    if (saved.data.size() <= 512) return false;
    const uint32_t target = a.id;
    std::memcpy (saved.data.data() + saved.data.size() - 512 + 4 * cc, &target, 4);
    clap_istream_t is2 { &saved, MemStream::read };
    check (state->load (plug, &is2), "state load");
    block();
    controller (10, 127);
    param (100, a.id, mid (a, 0.4));
    block();
    check (is (a, mid (a, 0.4)) && toldOf (a.id) == 0, "a controller, then the host's value in the block");
    param (100, a.id, mid (a, 0.4));
    controller (200, 127);
    block();
    check (is (a, a.max_value) && toldOf (a.id) == 1 && lastIsValue(), "the host's value, then a controller in the block");
    controller (10, 0);
    param (100, b.id, mid (b, 0.6));
    block();
    check (is (a, a.min_value) && toldOf (a.id) == 1 && lastIsValue(), "a controller, and the host's value of another parameter");

    dbg->ui_close (plug);
    plug->stop_processing (plug);
    plug->deactivate (plug);
    plug->destroy (plug);
    if (ok) std::printf ("ok    the host is not told an older panel or controller value over its own\n");
    return ok;
}

bool testOnePlugin (const std::string& clapPath, const std::string& snapDir)
{
    std::string baseName;
    const std::string binPath = resolveBinaryPath (clapPath, baseName);

#ifdef _WIN32
    HMODULE lib = LoadLibraryA (binPath.c_str());
    if (!lib)
    {
        std::fprintf (stderr, "FAIL: LoadLibrary(%s) failed\n", binPath.c_str());
        return false;
    }
    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (GetProcAddress (lib, "clap_entry"));
#else
    void* lib = dlopen (binPath.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!lib)
    {
        std::fprintf (stderr, "FAIL: dlopen(%s): %s\n", binPath.c_str(), dlerror());
        return false;
    }
    const auto* entry = reinterpret_cast<const clap_plugin_entry_t*> (dlsym (lib, "clap_entry"));
#endif

    if (!entry || !entry->init (clapPath.c_str()))
    {
        std::fprintf (stderr, "FAIL: entry missing or init failed for %s\n", binPath.c_str());
        return false;
    }

    const auto* factory = static_cast<const clap_plugin_factory_t*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    if (!factory || factory->get_plugin_count (factory) == 0)
    {
        std::fprintf (stderr, "FAIL: no plugins in factory for %s\n", clapPath.c_str());
        return false;
    }

    const auto* desc = factory->get_plugin_descriptor (factory, 0);
    if (!staterescan::stateLoadRescanCheck (factory, desc->id))
    {
        std::fprintf (stderr, "FAIL: %s: the state-load checks above failed\n", desc->id);
        return false;
    }
    StrictHostCtx ctx {};
    clap_host_t host { CLAP_VERSION, &ctx, "hdslave-strict-host", "hdslave", "", "1.0.0",
                       hostGetExtension, hostRequestRestart, hostRequestProcess, hostRequestCallback };
    ctx.expectedHost = &host;

    const clap_plugin_t* plug = factory->create_plugin (factory, &host, desc->id);
    if (!plug || !plug->init (plug))
    {
        std::fprintf (stderr, "FAIL: create/init failed for %s\n", desc->id);
        return false;
    }

    // 1. Verify CLAP_EXT_GUI
    const auto* gui = static_cast<const clap_plugin_gui_t*> (plug->get_extension (plug, CLAP_EXT_GUI));
    const char* api = nullptr;
    bool floating = true;
    uint32_t gw = 0, gh = 0;
    if (!gui || !gui->get_preferred_api (plug, &api, &floating) || floating || !api || !gui->get_size (plug, &gw, &gh) || gw < 1000 || gh < 640)
    {
        std::fprintf (stderr, "FAIL: invalid GUI config for %s (%ux%u)\n", desc->id, gw, gh);
        return false;
    }

    // 2. Verify CLAP_EXT_PARAMS
    const auto* params = static_cast<const clap_plugin_params_t*> (plug->get_extension (plug, CLAP_EXT_PARAMS));
    if (!params) return false;
    const uint32_t pCount = params->count (plug);
    std::set<std::string> modules;
    for (uint32_t i = 0; i < pCount; ++i)
    {
        clap_param_info_t info {};
        if (params->get_info (plug, i, &info))
            modules.insert (info.module);
    }

    // 3. Verify CLAP_EXT_STATE round-trip
    const auto* state = static_cast<const clap_plugin_state_t*> (plug->get_extension (plug, CLAP_EXT_STATE));
    MemStream ms;
    clap_ostream_t os { &ms, MemStream::write };
    if (!state || !state->save (plug, &os) || ms.data.size() < 12 || std::memcmp (ms.data.data(), "HDSD", 4) != 0)
    {
        std::fprintf (stderr, "FAIL: state save envelope invalid for %s\n", desc->id);
        return false;
    }
    clap_istream_t is { &ms, MemStream::read };
    if (!state->load (plug, &is))
    {
        std::fprintf (stderr, "FAIL: state load failed for %s\n", desc->id);
        return false;
    }

    // 4. Audio processing
    if (!plug->activate (plug, 48000.0, 32, 512) || !plug->start_processing (plug))
        return false;

    float inL[256] {}, inR[256] {}, outL[256] {}, outR[256] {};
    float* inPtrs[2] = { inL, inR };
    float* outPtrs[2] = { outL, outR };
    clap_audio_buffer_t inBuf { inPtrs, nullptr, 2, 0, 0 };
    clap_audio_buffer_t outBuf { outPtrs, nullptr, 2, 0, 0 };
    clap_input_events_t inEv { nullptr, emptyInSize, emptyInGet };
    clap_output_events_t outEv { &ctx, strictOutPush };

    for (int blk = 0; blk < 4; ++blk)
    {
        ctx.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = blk * 256;
        proc.frames_count = 256;
        proc.audio_inputs = &inBuf;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEv;
        proc.out_events = &outEv;
        plug->process (plug, &proc);
        for (int i = 0; i < 256; ++i)
        {
            if (!std::isfinite (outL[i]) || !std::isfinite (outR[i]))
                return false;
        }
    }

    // 5. Strict Preset Load stress test (exercises proxy host trampolines + deferred on_main_thread!) + UI render
    const auto* dbg = static_cast<const hdslave_desktop_debug_api_t*> (plug->get_extension (plug, "com.hdslave.desktop.debug/1"));
    int pPresets = 0;
    double renderMs = 0.0;
    if (dbg)
    {
        if (!dbg->ui_open (plug)) return false;
        pPresets = dbg->preset_count (plug);
        clap_event_note_t testNote {};
        testNote.header = { sizeof (testNote), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0 };
        testNote.note_id = -1;
        testNote.port_index = 0;
        testNote.channel = 0;
        testNote.key = 48;
        testNote.velocity = 0.85;
        auto oneNoteSize = [] (const clap_input_events_t*) -> uint32_t { return 1; };
        auto oneNoteGet = [] (const clap_input_events_t* l, uint32_t) -> const clap_event_header_t* {
            return static_cast<const clap_event_header_t*> (l->ctx);
        };
        clap_input_events_t noteIn { &testNote.header, oneNoteSize, oneNoteGet };

        for (int pi = 0; pi < pPresets; ++pi)
        {
            if (!dbg->preset_load (plug, pi))
            {
                std::fprintf (stderr, "FAIL: preset_load(%d) failed for %s\n", pi, desc->id);
                return false;
            }
            if (plug->on_main_thread) plug->on_main_thread (plug);

            // Render 6 blocks with a note-on + subtle audio input to catch any NaN/Inf in every single preset!
            for (int blk = 0; blk < 6; ++blk)
            {
                for (int i = 0; i < 256; ++i) inL[i] = inR[i] = 0.1f * std::sin (float (i) * 0.05f);
                ctx.lastOutTime = 0;
                clap_process_t proc {};
                proc.steady_time = (pi * 6 + blk) * 256;
                proc.frames_count = 256;
                proc.audio_inputs = &inBuf;
                proc.audio_inputs_count = 1;
                proc.audio_outputs = &outBuf;
                proc.audio_outputs_count = 1;
                proc.in_events = (blk == 0) ? &noteIn : &inEv;
                proc.out_events = &outEv;
                plug->process (plug, &proc);
                for (int i = 0; i < 256; ++i)
                {
                    if (!std::isfinite (outL[i]) || !std::isfinite (outR[i]))
                    {
                        std::fprintf (stderr, "FAIL: non-finite audio on preset %d in %s\n", pi, desc->id);
                        return false;
                    }
                }
            }
        }
        if (pPresets > 0)
        {
            dbg->preset_load (plug, 0);
            if (plug->on_main_thread) plug->on_main_thread (plug);
        }

        // Exercise live screen click/drag + process block to prove SafeOutputEvents brackets every tellHost push
        dbg->ui_mouse (plug, 0, 200, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 1, 260, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 2, 260, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 0, 200, 200, 0, 0, 0, 1);
        dbg->ui_mouse (plug, 2, 200, 200, 0, 0, 0, 1);
        ctx.lastOutTime = 0;
        clap_process_t proc {};
        proc.steady_time = 1024;
        proc.frames_count = 256;
        proc.audio_inputs = &inBuf;
        proc.audio_inputs_count = 1;
        proc.audio_outputs = &outBuf;
        proc.audio_outputs_count = 1;
        proc.in_events = &inEv;
        proc.out_events = &outEv;
        plug->process (plug, &proc);
        if (plug->on_main_thread) plug->on_main_thread (plug);

        int pw = 0, ph = 0;
        const uint32_t* px = dbg->ui_render (plug, int (gw), int (gh), 1, &pw, &ph);
        if (!px || pw != int (gw) || ph != int (gh))
        {
            std::fprintf (stderr, "FAIL: ui_render failed for %s\n", desc->id);
            return false;
        }
        renderMs = dbg->ms_per_full_render (plug, int (gw), int (gh), 1);

        if (!snapDir.empty())
            writePpm (snapDir + "/" + baseName + ".ppm", px, pw, ph);

        dbg->ui_close (plug);
    }

    std::printf ("PASS  %-22s  gui=%s (%ux%u)  params=%3u  mods=%2zu  presets=%2d  render=%.1fms  rescans=%d\n",
                 desc->name, api, gw, gh, pCount, modules.size(), pPresets, renderMs, ctx.paramRescans);

    plug->stop_processing (plug);
    plug->deactivate (plug);
    plug->destroy (plug);
    const bool hostStands = testHostValueStands (factory, desc->id) & testPresetOverNote (factory, desc->id);
    const bool reportsOk = (std::strcmp (desc->id, "com.hdslave.machine") != 0 || testRefusedReports (factory, desc->id)) && hostStands;
    entry->deinit();

#ifdef _WIN32
    FreeLibrary (lib);
#else
    dlclose (lib);
#endif
    return reportsOk;
}
} // namespace

int main (int argc, char** argv)
{
    std::string snapDir;
    std::vector<std::string> plugins;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp (argv[i], "--snap") == 0 && i + 1 < argc)
            snapDir = argv[++i];
        else
            plugins.push_back (argv[i]);
    }
    if (plugins.empty())
    {
        std::fprintf (stderr, "Usage: %s [--snap <dir>] <plugin1.clap> ...\n", argv[0]);
        return 1;
    }
    int failures = 0;
    for (const auto& p : plugins)
    {
        if (!testOnePlugin (p, snapDir))
            ++failures;
    }
    if (failures > 0)
    {
        std::fprintf (stderr, "%d plugin(s) failed.\n", failures);
        return 1;
    }
    std::printf ("All %zu plugins passed strict host, preset & UI tests!\n", plugins.size());
    return 0;
}
