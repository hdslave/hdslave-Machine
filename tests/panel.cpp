// Exercise the shipped CLAP through both SP-16 screen interfaces, including rejected output events.
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>
#include "params.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cmath>
#include <dlfcn.h>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace
{
using namespace machine;
unsigned redraws, flushes, marks, callbacks, renames;
uint32_t page = CLAP_INVALID_ID;
std::set<uint32_t> gestures, reports;
int available = 1000;
std::function<void()> onRefusal;
const void* extensions (const clap_host*, const char* id)
{
    static const sixteen_host_screen_t s {sizeof (s), SIXTEEN_SCREEN_VERSION, [] (const void*) { ++redraws; }};
    static const clap_host_state state {[] (const clap_host*) { ++marks; }};
    if (!std::strcmp (id, CLAP_EXT_STATE)) return &state;
    static const clap_host_params params {[] (const clap_host*, uint32_t) {}, nullptr, [] (const clap_host*) { ++flushes; }};
    static const clap_host_remote_controls remote {nullptr, [] (const clap_host*, clap_id id) { page = id; }};
    static const clap_host_note_name noteName {[] (const clap_host*) { ++renames; }};
    if (!std::strcmp (id, CLAP_EXT_NOTE_NAME)) return &noteName;
    if (!std::strcmp (id, SIXTEEN_EXT_SCREEN_HOST)) return &s;
    if (!std::strcmp (id, CLAP_EXT_PARAMS)) return &params;
    if (!std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS)) return &remote;
    return nullptr;
}
bool accept (const clap_output_events*, const clap_event_header* e)
{
    if (available <= 0)
    {
        if (onRefusal) onRefusal();
        return false;
    }
    --available;
    if (e->type == CLAP_EVENT_PARAM_VALUE)
    {
        auto& v = *reinterpret_cast<const clap_event_param_value*> (e);
        if (!(e->flags & CLAP_EVENT_DONT_RECORD)) assert (gestures.count (v.param_id));
        reports.insert (v.param_id);
    }
    else
    {
        auto id = reinterpret_cast<const clap_event_param_gesture*> (e)->param_id;
        if (e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN) assert (gestures.insert (id).second);
        else assert (e->type == CLAP_EVENT_PARAM_GESTURE_END && gestures.erase (id));
    }
    return true;
}
}

int main (int argc, char** argv)
{
    assert (argc == 3);
    auto* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { std::puts (dlerror()); return 1; }
    auto* entry = static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry"));
    assert (entry && entry->init (argv[1]));
    auto* factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    const clap_host host {CLAP_VERSION, nullptr, "Touch", "test", "", "1", extensions,
                          [] (const clap_host*) {}, [] (const clap_host*) {}, [] (const clap_host*) { ++callbacks; }};
    auto* p = factory->create_plugin (factory, &host, "com.hdslave.machine");
    assert (p && p->init (p));
    auto* s = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
    auto* v1 = static_cast<const sixteen_plugin_screen_v1_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN_V1));
    auto* params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
    auto* remote = static_cast<const clap_plugin_remote_controls*> (p->get_extension (p, CLAP_EXT_REMOTE_CONTROLS));
    auto* presets = static_cast<const clap_plugin_preset_load*> (p->get_extension (p, CLAP_EXT_PRESET_LOAD));
    assert (s && v1 && remote && params && presets);
    std::set<uint32_t> ids;
    clap_remote_controls_page bank {};
    for (unsigned i = 0; i < remote->count (p); ++i)
    {
        assert (remote->get (p, i, &bank) && bank.page_id == i);
        for (int k = 0; k < 6; ++k) assert (paramIndex (bank.param_ids[k]) >= 0), ids.insert (bank.param_ids[k]);
        if (i == 1) assert (bank.param_ids[4] == ParamId::fmB1Phase && bank.param_ids[5] == ParamId::fmWidth);
        if (i == 35)
        {
            const uint32_t motion[] = { ParamId::fmAOffset, ParamId::fmChorus, ParamId::fmChorusRate, ParamId::fmChorusDepth, ParamId::fmDrop, ParamId::fmDropTime };
            assert (std::equal (std::begin (motion), std::end (motion), bank.param_ids));
        }
        if (i == 34)
        {
            const uint32_t pitch[] = { ParamId::fmDrop, ParamId::fmDropTime, ParamId::fmMixSweep, ParamId::fmSweepTime, ParamId::lfoSpeed, ParamId::lfoDepth };
            assert (std::equal (std::begin (pitch), std::end (pitch), bank.param_ids));
        }
        if (i == 33)
        {
            const uint32_t tail[] = { ParamId::fmAir, ParamId::fmReleaseMix, ParamId::fmWidth, ParamId::fmFocus, ParamId::ampRelease, ParamId::volume };
            assert (std::equal (std::begin (tail), std::end (tail), bank.param_ids));
        }
        if (i == 6) assert (bank.param_ids[4] == ParamId::fmMixSweep && bank.param_ids[5] == ParamId::fmSweepTime);
        if (i == 2 || i == 3)
        {
            assert (bank.param_ids[4] == ParamId::fmAMode + i - 2);
            assert (bank.param_ids[5] == ParamId::fmReleaseMix + i - 2);
        }
        assert (bank.param_ids[6] == CLAP_INVALID_ID && bank.param_ids[7] == CLAP_INVALID_ID);
    }
    assert (ids.size() == 163 && !remote->get (p, remote->count (p), &bank));
    const clap_output_events out {nullptr, accept};
    const clap_input_events empty {nullptr, [] (const clap_input_events*) { return 0u; },
                                    [] (const clap_input_events*, uint32_t) -> const clap_event_header* { return nullptr; }};
    auto flush = [&] (int limit = 1000) {
        available = limit;
        reports.clear();
        params->flush (p, &empty, &out);
    };
    auto value = [&] (uint32_t id) { double v; assert (params->get_value (p, id, &v)); return v; };
    auto tap = [&] (int x, int y) { assert (s->touch (p, 0, x, y)); s->touch (p, 2, x, y); };
    // KIT names its pads for the host, and tells it once when a name changes. No other machine names any.
    auto* names = static_cast<const clap_plugin_note_name*> (p->get_extension (p, CLAP_EXT_NOTE_NAME));
    assert (names);
    auto padsNamed = [&] (unsigned changes) {
        const unsigned before = renames;
        if (callbacks) callbacks = 0, p->on_main_thread (p);
        assert (renames - before == changes);
        clap_note_name name {};
        const bool isKit = value (ParamId::machine) == kit;
        assert (names->count (p) == (isKit ? 16u : 0u) && !names->get (p, names->count (p), &name));
        for (unsigned pad = 0; pad < names->count (p); ++pad)
        {
            assert (names->get (p, pad, &name) && name.key == int (36 + pad) && name.port == -1 && name.channel == -1);
            // Short enough for a pad: a host's cell holds about eight letters beside the number.
            static const char* const labels[] = {"KICK", "SNARE", "CLAP", "HI-HAT", "CYM/CB", "FM", "TONE", "MALLET", "PLUCK", "VOWEL", "PULSAR", "R-KICK"};
            const auto plays = std::to_string (pad % 8 + 1) + " " + labels[int (value (kitId (pad % 8, ParamId::kitMachine)))];
            assert (name.name == plays);
        }
    };
    padsNamed (0);
    constexpr uint32_t guard = 0x12345678;
    constexpr int stride = 791;
    std::vector<uint32_t> pixels (stride * 286, guard);
    sixteen_screen_surface_t image {sizeof (image), SIXTEEN_SCREEN_VERSION, pixels.data(), 780, 285, stride, 0, 0};
    sixteen_screen_rect_t dirty[16] {};
    auto frame = [&] (const std::string& name = "") {
        auto before = pixels;
        const auto n = s->render (p, &image, false, dirty, 16);
        assert (n <= 16);
        for (int y = 0; y < 286; ++y)
            for (int x = 0; x < stride; ++x)
            {
                int i = y * stride + x;
                if (y >= image.height || x >= image.width) { assert (pixels[i] == guard); continue; }
                assert ((pixels[i] >> 24) == 255);
                if (before[i] == pixels[i]) continue;
                bool marked = false;
                for (unsigned j = 0; j < n; ++j)
                {
                    auto b = dirty[j];
                    marked |= x >= b.x && x < b.x + b.width && y >= b.y && y < b.y + b.height;
                }
                assert (marked);
            }
        auto partial = pixels;
        assert (s->render (p, &image, true, dirty, 1) == 1 && pixels == partial);
        assert (s->render (p, &image, false, dirty, 1) == 0);
        if (name.empty()) return;
        auto file = std::string (argv[2]) + "/" + name + ".ppm";
        auto* f = std::fopen (file.c_str(), "wb");
        assert (f);
        std::fprintf (f, "P6\n%d %d\n255\n", image.width, image.height);
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x)
                for (int shift : {16, 8, 0}) std::fputc ((pixels[y * stride + x] >> shift) & 255, f);
        std::fclose (f);
    };
    s->on_open (p, 780, 285);
    assert (redraws && page == 0);
    frame ("fm");
    {
        // ENGINE set by the host under an open page: FM TONE's RATIO B1 and B2 and FM DRUM's FDBK read differently though
        // they have not moved. frame() holds the partial redraw to the whole one.
        static clap_event_param_value set {};
        auto host = [&] (uint32_t id, double v) {
            set = {{sizeof (set), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0}, id, nullptr, -1, -1, -1, -1, v};
            const clap_input_events one {nullptr, [] (const clap_input_events*) { return 1u; },
                                         [] (const clap_input_events*, uint32_t) -> const clap_event_header* { return &set.header; }};
            available = 1000;
            params->flush (p, &one, &out);
        };
        // How many rows read differently on V1 and on the last engine: its own; FM DRUM's FDBK and ORGAN's PERC, "-" on
        // V1; and FM TONE's RATIO B2 with B1, RATIO B there.
        auto differ = [&] (int machine) {
            host (ParamId::machine, machine);
            int used = 0, changed = 0;
            for (uint32_t k = 0; k < dataCount; ++k) used += dataSpec ((uint8_t) machine, k).used();
            host (dataId (engineOf ((uint8_t) machine)), 0.);
            frame();
            const auto first = pixels;
            host (dataId (engineOf ((uint8_t) machine)), 1.);
            frame();
            const int lines = machine == fmTone ? 6 : (std::min (used, 10) + 1) / 2;
            for (int row = 0; row < std::min (used, 10); ++row)
            {
                const int top = 55 + row / 2 * 230 / lines, bottom = 55 + (row / 2 + 1) * 230 / lines, side = row % 2 ? 510 : 238;
                bool moved = false;
                for (int y = top; y < bottom; ++y) moved |= !std::equal (&pixels[y * stride + side], &pixels[y * stride + side + 268], &first[y * stride + side]);
                changed += moved;
            }
            return changed;
        };
        assert (differ (efm) == 2 && differ (organ) == 2 && differ (terrain) == 1 && differ (fmTone) == 3);
        for (int machine : {(int) efm, (int) fmTone})
        {
            host (ParamId::machine, machine);
            frame();
            for (double engine : {0., .5, 1., 0.}) host (ParamId::dataJ, engine), frame();
        }
        // ALGO's list open: its routes are ENGINE's.
        tap (460, 80);
        for (double engine : {1., 0., 1., 0.}) host (ParamId::dataJ, engine), frame();
        tap (20, 20);
        frame();
        host (ParamId::machine, kit);
        host (kitId (0, ParamId::kitMachine), slotIndexOf (efm));
        frame();
        for (double engine : {0., .5, 1., 0.}) host (kitDataId (0, 9), engine), frame();
        // ENGINE is the last row of every other machine, wherever the ones before it end: its bank is the second.
        for (int machine : {(int) cp, (int) cycb, (int) gnd, (int) terrain, (int) organ, (int) kick})
        {
            host (ParamId::machine, machine);
            frame();
            tap (260, 20);
            assert (page == 1);
            frame();
            for (double engine : {0., 1., 0.}) host (dataId (engineOf ((uint8_t) machine)), engine), frame();
            tap (260, 20);
            assert (page == 0);
        }
        assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "default"));
        frame();
        marks = 0;
        flush();
    }
    const auto idle = pixels;
    // Close while sounding, then let the host reset and sleep with the page shut.
    assert (p->activate (p, 44100, 1, 64) && p->start_processing (p));
    clap_event_note note {{sizeof (note), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_NOTE_ON, 0}, 3, 0, 0, 60, 1.};
    const clap_input_events notes {&note, [] (const clap_input_events*) { return 1u; },
        [] (const clap_input_events* in, uint32_t) { return static_cast<const clap_event_header*> (in->ctx); }};
    float l[64] {}, r[64] {};
    float* channels[] {l, r};
    clap_audio_buffer buf {channels, nullptr, 2, 0, 0};
    clap_process process {};
    process.frames_count = 64;
    process.audio_outputs = &buf;
    process.audio_outputs_count = 1;
    process.out_events = &out;
    process.in_events = &notes;
    for (int i = 0; i < 50; ++i)
    {
        assert (p->process (p, &process) != CLAP_PROCESS_ERROR);
        process.in_events = &empty;
    }
    frame();
    assert (pixels != idle);
    s->on_close (p);
    p->reset (p);
    p->stop_processing (p);
    p->deactivate (p);
    s->on_open (p, 780, 285);
    frame();
    assert (pixels == idle);
    tap (460, 80);
    frame ("algorithms");
    assert (s->selector_turn (p, 1));
    frame ("browse");
    assert (s->selector_turn (p, -1));
    assert (marks == 0); // Opening, playing and navigating leave the saved sound alone.
    tap (705, 205);
    flush();
    assert (value (ParamId::dataA) == 1 && reports.count (ParamId::dataA));
    assert (marks == 1);
    tap (737, 80);
    frame ("ratios");
    assert (s->selector_turn (p, 1) && s->selector_push (p));
    flush();
    assert (reports.count (ParamId::dataB));
    tap (20, 20);
    frame ("machines");
    tap (60, 20);
    tap (525, 20);
    assert (page == 4);
    frame ("filter");
    tap (450, 160);
    frame ("filter-types");
    tap (700, 22);
    assert (marks == 2); // Selector confirmation edits one parameter.
    s->touch (p, 0, 120, 140);
    s->touch (p, 1, 65, 80);
    flush (1);
    assert (gestures.size() == 1 && reports.empty());
    flush();
    assert (gestures.size() == 2 && reports.size() == 2);
    padsNamed (0); // No machine changed.
    frame ("xy");
    // The plot must resolve pixels within the old 2x2 blocks.
    bool detail = false;
    for (int y = 55 + 40; y < 55 + 164; y += 2)
        for (int x = 18; x < 222; x += 2)
        {
            const int at = y * stride + x;
            detail |= pixels[at] != pixels[at + 1] || pixels[at] != pixels[at + stride];
        }
    assert (detail);
    assert (marks == 2);
    s->on_close (p);
    assert (marks == 3); // A two-axis drag interrupted by close counts once.
    assert (page == 0); // A replacement encoder bank starts on the host default.
    flush (0);
    flush();
    assert (gestures.empty());
    s->on_open (p, 780, 285);
    assert (page == 4 && !s->touch (p, 1, 120, 88));
    tap (280, 22);
    tap (280, 22);
    assert (page == 1);
    frame ("fm-bank2");
    tap (384, 20);
    frame ("fm-env");
    tap (620, 20);
    frame ("amp");
    assert (page == 5);
    tap (620, 20);
    assert (page == 33);
    frame ("fm-tail");
    tap (620, 20);
    assert (page == 5);
    tap (380, 207);
    assert (page == 33);
    tap (725, 20);
    frame ("lfo");
    assert (page == 6);
    tap (725, 20);
    assert (page == 34);
    frame ("fm-pitch");
    tap (725, 20);
    assert (page == 35);
    frame ("fm-motion");
    tap (725, 20);
    assert (page == 6);
    tap (460, 111);
    frame ("waves");
    tap (715, 25);
    tap (733, 111);
    frame ("destinations");
    tap (715, 25);
    tap (280, 22);
    tap (280, 22);
    assert (page == 1);
    assert (s->selector_push (p) && s->selector_turn (p, 8) && s->selector_push (p));
    flush();
    assert (value (ParamId::machine) == kit && reports.count (ParamId::machine));
    padsNamed (1);
    frame ("kit");
    assert (marks == 4);
    tap (160, 118);
    tap (80, 260);
    frame ("slots");
    tap (720, 215);
    flush();
    assert (value (kitId (3, ParamId::kitMachine)) == 11 && reports.size() == 12);
    padsNamed (1);
    frame ("slot-kick");
    tap (385, 20);
    s->touch (p, 0, 335, 86);
    s->touch (p, 1, 335, 165);
    s->touch (p, 2, 335, 165);
    flush();
    assert (reports.count (kitId (1, ParamId::kitLevel)) && value (kitId (1, ParamId::kitLevel)) < 0.5);
    frame ("mix");
    assert (marks == 6); // One slot change and one finished drag.
    s->touch (p, 0, 335, 251);
    s->touch (p, 1, 460, 251);
    assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "fm-pad"));
    assert (!s->touch (p, 2, 540, 251));
    flush();
    assert (gestures.empty() && reports.empty() && value (kitId (1, ParamId::kitPan)) == 0);
    padsNamed (1); // The preset left KIT.
    frame ("pad");
    assert (marks == 6); // Loading a preset cancels the unfinished pan edit.
    // Simulate finger-up just as the audio thread's try_push refuses a held value.
    tap (535, 22);
    auto drag = [&] {
        assert (s->touch (p, 0, 270, 75));
        assert (s->touch (p, 1, 350, 75));
    };
    drag();
    onRefusal = [&] { assert (s->touch (p, 2, 350, 75)); };
    flush (1);
    onRefusal = {};
    assert (gestures.count (ParamId::filterFreq));
    flush();
    assert (reports.count (ParamId::filterFreq) && gestures.empty());

    // An inactive host flushes only on request. Loading mid-drag must end a
    // gesture even if the final touch never arrives.
    assert (s->touch (p, 0, 270, 75));
    assert (s->touch (p, 1, 215, 75));
    flush();
    assert (gestures.count (ParamId::filterFreq));
    unsigned requests = flushes;
    assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "fm-keys"));
    assert (flushes > requests);
    flush();
    assert (gestures.empty() && reports.empty());
    assert (!s->touch (p, 2, 215, 75));

    // Replacing the sound during a failed push must discard the old drag.
    tap (535, 22);
    assert (s->touch (p, 0, 270, 75));
    assert (s->touch (p, 1, 120, 75));
    onRefusal = [&] { assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "fm-pad")); };
    flush (1);
    onRefusal = {};
    flush();
    assert (gestures.empty() && reports.empty());
    assert (!s->touch (p, 2, 120, 75));

    // Automation changes the slot kind while its choice grid is open.
    assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "kit-explorer"));
    tap (150, 120);
    tap (470, 74);
    frame();
    clap_event_param_value change {{sizeof (change), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0},
        kitId (3, ParamId::kitMachine), nullptr, -1, -1, -1, -1, 0};
    auto automation = notes;
    automation.ctx = &change;
    padsNamed (1);
    params->flush (p, &automation, &out);
    padsNamed (1); // Automation of a slot's voice.
    params->flush (p, &automation, &out);
    padsNamed (0); // The same voice again.
    frame();
    assert (s->selector_turn (p, 1));
    flush();
    assert (reports.count (kitDataId (3, 0)));
    assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "fm-pad"));
    flush();
    // Automation moves the check without moving the selector. Cancelling
    // leaves the new host value intact, including the longest waveform label.
    tap (720, 22);
    tap (455, 111);
    frame();
    auto oldMenu = pixels;
    change.param_id = ParamId::lfoWave;
    change.value = 3;
    params->flush (p, &automation, &out);
    frame();
    assert (pixels != oldMenu);
    tap (720, 22);
    assert (value (ParamId::lfoWave) == 3);
    frame ("sample-hold");
    tap (455, 111);
    tap (695, 145); // Sine, fifth of five full-height waveform choices.
    flush();
    assert (value (ParamId::lfoWave) == 4);
    std::set<std::vector<uint32_t>> emblems;
    for (int i = 0; i < kindCount; ++i)
    {
        tap (38, 33);
        tap ((i % 6) * 130 + 65, 88 + (i / 6) * 77);
        flush();
        assert (value (ParamId::machine) == i);
        frame ("machine-" + std::to_string (i));
        // The header must have a distinct, non-empty emblem for every engine.
        // Capture only its bounds, excluding text, artwork strips and badges.
        std::vector<uint32_t> icon;
        for (int y = 8; y < 46; ++y)
            icon.insert (icon.end(), pixels.begin() + y * stride + 8, pixels.begin() + y * stride + 58);
        assert (std::set<uint32_t> (icon.begin(), icon.end()).size() > 32);
        assert (emblems.insert (icon).second);
        const int tabs = i == kit || i == fmTone ? 5 : 4;
        for (int tab = 0; tab < tabs; ++tab)
        {
            tap (236 + (2 * tab + 1) * 544 / (2 * tabs), 22);
            frame();
            for (int x : {288, 635})
            {
                s->touch (p, 0, x, 72);
                s->touch (p, 1, x + 54, 100);
                s->touch (p, 2, x + 54, 100);
                flush();
                assert (gestures.empty());
                frame();
            }
        }
    }
    // Both axes of the plot are held from the touch itself. A tap there edits nothing.
    assert (presets->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, "fm-pad"));
    flush();
    tap (525, 20);
    const unsigned marked = marks;
    assert (s->touch (p, 0, 120, 140));
    flush();
    assert (gestures.size() == 2 && gestures.count (ParamId::filterFreq) && reports.empty());
    s->touch (p, 2, 120, 140);
    flush();
    assert (gestures.empty() && reports.empty() && marks == marked);
    // A finger drifts while it taps the filter's type: the list still opens. Farther out it drags the type.
    const double type = value (ParamId::filterType);
    tap (450, 160);
    frame();
    const auto list = pixels;
    tap (700, 22);
    frame();
    assert (pixels != list);
    assert (s->touch (p, 0, 450, 160));
    s->touch (p, 1, 468, 176);
    s->touch (p, 2, 440, 144);
    frame();
    assert (pixels == list && value (ParamId::filterType) == type && marks == marked);
    tap (700, 22);
    const int way = type > 0 ? -1 : 1;
    assert (s->touch (p, 0, 450, 160));
    s->touch (p, 1, 450 + way * 30, 160);
    assert (value (ParamId::filterType) == type); // It starts where the finger got to.
    s->touch (p, 1, 450 + way * 170, 160);
    s->touch (p, 2, 450 + way * 170, 160);
    assert (value (ParamId::filterType) != type);
    frame();
    assert (pixels != list);
    flush();
    assert (gestures.empty() && marks == marked + 1);
    s->on_close (p);
    std::fill (pixels.begin(), pixels.end(), guard);
    s->on_open (p, 390, 143);
    image.width = 390;
    image.height = 143;
    frame();
    tap (20, 10);
    tap (26, 42);
    flush();
    assert (value (ParamId::machine) == fmTone);
    // Both operator modes on the fifth FM ENV row, here at half scale.
    frame();
    tap (192, 10);
    frame();
    for (int k = 0; k < 2; ++k)
    {
        tap (220 + k * 136, 112);
        frame();
        tap (300, 70);
        flush();
        assert (value (ParamId::fmAMode + k) == 1.0);
        frame();
    }
    s->on_close (p);
    s->on_open (p, 780, 285);
    image.width = 780;
    image.height = 285;
    frame ("fm-gates");
    tap (725, 20);
    tap (725, 20);
    tap (725, 20);
    assert (page == 35 && value (ParamId::fmAOffset) == 0);
    assert (s->selector_turn (p, 3));
    flush();
    assert (std::abs (value (ParamId::fmAOffset) - 0.003) < 1e-6);
    assert (s->selector_turn (p, -3));
    flush();
    assert (value (ParamId::fmAOffset) == 0);
    tap (280, 20);
    s->on_close (p);
    v1->on_open (p);
    char name[24] {};
    uint32_t knobs[6] {};
    assert (v1->knobs (p, knobs, name) && knobs[0] == ParamId::dataA && name[0]);
    v1->on_close (p);
    assert (flushes && gestures.empty());
    p->destroy (p);
    entry->deinit();
    dlclose (lib);
    std::puts ("PASS: 18 engines, 163 controls, KIT automation, pad names, both axes held, drifting taps, mixer, encoder reopen, rejected gestures, interrupted loads, scope reset and partial redraws.");
}
