// One CLAP instance, fixed storage. Shared by the ARM regression tests and the marked callback benchmark.
#pragma once
#include <clap/clap.h>
#include <sixteen/screen.h>
#include "params.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <cstdint>
namespace
{
namespace id = machine::ParamId;
unsigned redraws = 0;
static const void* ext (const clap_host*, const char* name)
{
    static const sixteen_host_screen_t s{sizeof (s), SIXTEEN_SCREEN_VERSION, [] (const void*) { ++redraws; }};
    if (!strcmp (name, SIXTEEN_EXT_SCREEN_HOST)) return &s;
    return nullptr;
}
static const clap_host host{CLAP_VERSION,
                            nullptr,
                            "Machine ARM bench",
                            "Local",
                            "",
                            "1",
                            ext,
                            [] (const clap_host*) {},
                            [] (const clap_host*) {},
                            [] (const clap_host*) {}};
struct Client
{
    void* lib;
    const clap_plugin_entry* entry;
    const clap_plugin* p;
    const sixteen_plugin_screen_t* screen;
    const clap_plugin_params* params;
    const clap_plugin_preset_load* presets;

    bool opened = false;
    explicit Client (const char* name)
    {
        lib = dlopen (name, RTLD_NOW | RTLD_LOCAL);
        if (!lib)
        {
            puts (dlerror ());
            abort ();
        }
        entry = static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry"));
        assert (entry && entry->init (name));
        auto* f = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
        assert (f);
        p = f->create_plugin (f, &host, "com.hdslave.machine");
        assert (p && p->init (p));
        screen = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
        params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
        presets = static_cast<const clap_plugin_preset_load*> (p->get_extension (p, CLAP_EXT_PRESET_LOAD));

        assert (screen && params && presets);
    }
    void open ()
    {
        screen->on_open (p, 780, 285);
        opened = true;
    }

    void preset (const char* name) { assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, name)); }
    double value (uint32_t k)
    {
        double d;
        assert (params->get_value (p, k, &d));
        return d;
    }
    ~Client ()
    {
        if (opened) screen->on_close (p);
        p->destroy (p);
        entry->deinit ();
        dlclose (lib);
    }
};
struct Events
{
    clap_event_param_value pv[96]{};
    clap_event_note nt[80]{};
    clap_event_midi mi[96]{};
    const clap_event_header* items[272]{};
    unsigned n = 0, nv = 0, nn = 0, nm = 0;
    clap_input_events in{this, [] (const clap_input_events* l) { return static_cast<Events*> (l->ctx)->n; },
                         [] (const clap_input_events* l, uint32_t i) { return static_cast<Events*> (l->ctx)->items[i]; }};
    void clear () { n = nv = nn = nm = 0; }
    void add (const clap_event_header* h)
    {
        assert (n < 272 && (!n || h->time >= items[n - 1]->time));
        items[n++] = h;
    }
    void param (uint32_t k, double value, unsigned t = 0)
    {
        assert (nv < 96);
        auto& e = pv[nv++];
        e = {{sizeof (e), t, 0, CLAP_EVENT_PARAM_VALUE, 0}, k, nullptr, -1, -1, -1, -1, value};
        add (&e.header);
    }
    void note (int key, unsigned t = 0, int number = -1, int type = CLAP_EVENT_NOTE_ON, int ch = 0, double vel = .8)
    {
        assert (nn < 80);
        auto& e = nt[nn++];
        e = {{sizeof (e), t, 0, (uint16_t)type, 0}, number, 0, (int16_t)ch, (int16_t)key, vel};
        add (&e.header);
    }
    void midi (unsigned t, uint8_t a, uint8_t b = 0, uint8_t c = 0)
    {
        assert (nm < 96);
        auto& e = mi[nm++];
        e = {{sizeof (e), t, 0, CLAP_EVENT_MIDI, 0}, 0, {a, b, c}};
        add (&e.header);
    }
};
struct Audio
{
    float left[128]{}, right[128]{};
    float* stereo[2]{left, right};
    clap_audio_buffer buf{stereo, nullptr, 2, 0, 0};
    clap_output_events out{nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; }};
    clap_process block{};
    double peak = 0;
    uint64_t hash = 14695981039346656037ULL;
    Audio (Events& e)
    {
        block.audio_outputs = &buf;
        block.audio_outputs_count = 1;
        block.in_events = &e.in;
        block.out_events = &out;
        block.frames_count = 64;
    }
    void check ()
    {
        for (unsigned i = 0; i < block.frames_count; i++)
            for (auto* side : stereo)
            {
                float f = side[i];
                assert (std::isfinite (f));
                peak = std::max (peak, std::fabs ((double)f));
                uint32_t u;
                memcpy (&u, &f, 4);
                hash = (hash ^ u) * 1099511628211ULL;
            }
        block.steady_time += block.frames_count;
    }
};
} // namespace
