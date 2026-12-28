// hdslave Machine's fingerprint scenarios (tests/fingerprint.cpp): each preset played, each machine and algorithm,
// KIT's grooves, the LFO on every destination, other block sizes and rates, and random patches. Add new scenarios at
// the end; never change an old one (its hash is what the sound was).
#pragma once

namespace
{
std::vector<Event> chordEvents (uint64_t at, std::initializer_list<int> keys, uint64_t hold)
{
    std::vector<Event> list;
    for (int k : keys) list.push_back ({ at, Event::noteOn, "", (double) k }), list.push_back ({ at + hold, Event::noteOff, "", (double) k });
    return list;
}
std::vector<Event> beats (int key, uint64_t every, int count)
{
    std::vector<Event> list;
    for (int b = 0; b < count; ++b) list.push_back ({ (uint64_t) b * every, Event::noteOn, "", (double) key });
    return list;
}

std::vector<Scenario> scenarios()
{
    std::vector<Scenario> list;
    const char* const keys[] = { "default", "fm-keys", "fm-bell", "fm-bass", "fm-pad", "acid-fm", "kick", "long-kick", "snare", "clap",
                                 "closed-hat", "open-hat", "cymbal", "cowbell", "fm-tom", "ground-sine", "kit" };
    for (const char* key : keys)
    {
        Scenario s;
        s.name = std::string ("preset-") + key;
        s.preset = key;
        s.seconds = 3.0;
        if (std::string (key) == "kit")
            for (int k = 0; k < 16; ++k) s.events.push_back ({ (uint64_t) k * 6000, Event::noteOn, "", (double) (36 + (k * 5) % 8) });
        else
        {
            s.events = chordEvents (0, { 48, 55, 60 }, 40000);
            for (auto e : chordEvents (60000, { 62 }, 30000)) s.events.push_back (e);
        }
        list.push_back (s);
    }
    for (int a = 0; a < 8; ++a)
    {
        Scenario s;
        s.name = "algorithm-" + std::to_string (a + 1);
        s.values = { { "Data A", a / 7.0 }, { "FM A Level", 0.6 }, { "FM B Level", 0.55 }, { "FM A End", 0.4 }, { "FM B End", 0.3 },
                     { "Data E", 0.7 }, { "Data G", 0.35 }, { "Data H", 0.4 } };
        s.events = chordEvents (0, { 45, 57, 64 }, 50000);
        s.seconds = 2.0;
        list.push_back (s);
    }
    for (int m = 1; m <= 7; ++m)
    {
        Scenario s;
        s.name = "machine-" + std::to_string (m);
        s.values = { { "Machine", (double) m } };
        s.events = beats (60, 9000, 8);
        s.seconds = 2.5;
        list.push_back (s);
    }
    for (int d = 0; d < 11; ++d)
    {
        Scenario s;
        s.name = "lfo-dest-" + std::to_string (d);
        s.values = { { "LFO Dest", (double) d }, { "LFO Depth", 0.6 }, { "LFO Speed", 0.6 }, { "LFO Wave", (double) (d % 5) },
                     { "Filter Freq", 0.7 }, { "Filter Reso", 0.4 } };
        s.events = chordEvents (0, { 52, 59 }, 60000);
        s.seconds = 1.5;
        list.push_back (s);
    }
    {
        Scenario s;
        s.name = "kit-groove";
        s.values = { { "Machine", 8 }, { "Kit 1 Pan", -0.4 }, { "Kit 4 Pan", 0.5 }, { "Filter Type", 1 }, { "Filter Freq", 0.2 } };
        const int pattern[16] = { 36, 39, 40, 39, 37, 39, 40, 39, 36, 36, 41, 39, 37, 42, 43, 38 };
        for (int b = 0; b < 32; ++b) s.events.push_back ({ (uint64_t) b * 6000, Event::noteOn, "", (double) pattern[b % 16] });
        s.seconds = 4.5;
        list.push_back (s);
    }
    for (uint32_t block : { 1u, 37u, 4096u })
    {
        Scenario s;
        s.name = "block-" + std::to_string (block);
        s.preset = "acid-fm";
        s.block = block;
        s.events = chordEvents (0, { 40 }, 10000);
        for (auto e : chordEvents (12001, { 47 }, 7000)) s.events.push_back (e);
        s.events.push_back ({ 15000, Event::param, "Filter Freq", 0.6 });
        s.seconds = 1.0;
        list.push_back (s);
    }
    for (double rate : { 44100.0, 96000.0 })
    {
        Scenario s;
        s.name = "rate-" + std::to_string ((int) rate);
        s.preset = "kit";
        s.rate = rate;
        for (int k = 0; k < 8; ++k) s.events.push_back ({ (uint64_t) (k * rate / 8), Event::noteOn, "", (double) (36 + k) });
        s.seconds = 2.0;
        list.push_back (s);
    }
    for (uint32_t r = 0; r < 24; ++r)
    {
        Scenario s;
        s.name = "random-" + std::to_string (r);
        s.values = randomValues (5000 + r, r % 9);
        s.events = chordEvents (0, { 36 + (int) r % 8, 48, 60 }, 20000);
        for (auto e : chordEvents (24000, { 38, 43, 67 }, 9000)) s.events.push_back (e);
        s.events.push_back ({ 30000, Event::param, "Machine", (double) ((r + 4) % 9) });
        s.events.push_back ({ 30001, Event::noteOn, "", 40.0 });
        s.seconds = 1.5;
        list.push_back (s);
    }
    // The second barrage (0.1.0 too): each new preset played, each new machine's phrase, the new kit.
    for (const char* key : { "terrain-drone", "terrain-bass", "phase-lead", "phase-acid", "vox-choir", "vox-knock", "marimba", "gong",
                             "pluck-harp", "pluck-bass", "gendy-insects", "gendy-buzz", "pulsar-rhythm", "pulsar-formant", "drawbar-organ",
                             "full-organ", "resonator-kick", "boom-kick" })
    {
        Scenario s;
        s.name = std::string ("preset-") + key;
        s.preset = key;
        s.seconds = 2.5;
        s.events = chordEvents (0, { 45, 52, 57 }, 40000);
        for (auto e : chordEvents (60000, { 64 }, 30000)) s.events.push_back (e);
        list.push_back (s);
    }
    for (int m = 9; m <= 17; ++m)
    {
        Scenario s;
        s.name = "machine-" + std::to_string (m);
        s.values = { { "Machine", (double) m }, { "LFO Dest", 4 }, { "LFO Depth", 0.3 }, { "LFO Speed", 0.65 } };
        const int notes[6] = { 45, 57, 52, 64, 48, 60 };
        for (int b = 0; b < 6; ++b)
            for (auto e : chordEvents ((uint64_t) b * 14000, { m == 17 ? 36 + b : notes[b] }, 11000)) s.events.push_back (e);
        s.events.push_back ({ 30000, Event::param, "Data B", 0.8 });
        s.seconds = 2.0;
        list.push_back (s);
    }
    {
        Scenario s;
        s.name = "kit-explorer";
        s.preset = "kit-explorer";
        const int pattern[16] = { 36, 42, 40, 39, 37, 43, 41, 39, 36, 36, 42, 39, 37, 40, 43, 38 };
        for (int b = 0; b < 32; ++b)
            for (auto e : chordEvents ((uint64_t) b * 6000, { pattern[b % 16] }, 3000)) s.events.push_back (e);
        s.seconds = 4.5;
        list.push_back (s);
    }
    {
        Scenario s;
        s.name = s.preset = "kit-low-wire";
        for (int pad = 0; pad < 8; ++pad)
            s.events.push_back ({ (uint64_t) pad * 12000, Event::noteOn, "", (double) (36 + pad) });
        s.events.push_back ({ 96000, Event::noteOn, "", 40.0 });
        s.events.push_back ({ 99000, Event::noteOn, "", 39.0 });
        s.seconds = 2.5;
        list.push_back (s);
    }
    // FM TONE's first engine, which projects from before 0.2.5 keep: the algorithm-N scenarios on it, whose hashes
    // are the ones those had then.
    for (int a = 0; a < 8; ++a)
        for (Scenario s : std::vector<Scenario> (list))
            if (s.name == "algorithm-" + std::to_string (a + 1))
            {
                s.name = "v1-" + s.name;
                for (const auto& v : { std::pair<std::string, double> { "Data C", 6.0 / 22.0 }, { "Data I", 0.0 }, { "Data J", 0.0 } })
                    if (std::none_of (s.values.begin(), s.values.end(), [&] (const auto& has) { return has.first == v.first; })) s.values.push_back (v);
                list.push_back (s);
            }
    // The drums on MD and AR: machine-1 to 6, kit-groove and the open hat and cowbell on each, every one of a drum's Data
    // moving under its hits, and the kits made for them. Without a prefix they are V1's, as in every project before 0.2.6.
    const std::vector<Scenario> so = list;
    for (const auto& [prefix, engine] : { std::pair<const char*, double> { "md-", 0.5 }, { "ar-", 1.0 } })
    {
        for (const Scenario& was : so)
        {
            Scenario s = was;
            s.name = prefix + s.name;
            const bool drum = was.name.rfind ("machine-", 0) == 0 && was.name.size() == 9 && was.name[8] >= '1' && was.name[8] <= '6';
            if (was.name == "kit-groove")
                for (int slot = 1; slot <= 8; ++slot) s.values.push_back ({ "Kit " + std::to_string (slot) + " Data J", slot == 8 ? 0.0 : engine }); // (RAW TONE's on V1)
            else if (drum) s.values.push_back ({ "Data J", engine });
            else continue;
            list.push_back (s);
            if (drum && (was.name[8] == '4' || was.name[8] == '5'))
            {
                s.name += "-open";
                s.values.push_back ({ "Data A", 1.0 });
                list.push_back (s);
            }
        }
        for (int m = 1; m <= 6; ++m)
        {
            Scenario s;
            s.name = std::string (prefix) + "moving-" + std::to_string (m);
            s.values = { { "Machine", (double) m }, { "Data J", engine } };
            s.events = beats (60, 5003, 14);
            const char* const data[] = { "Data A", "Data B", "Data C", "Data D", "Data E", "Data F", "Data G", "Data H", "Data I" };
            for (uint64_t k = 0; k < 45; ++k) s.events.push_back ({ 1000 + k * 1511, Event::param, data[k % 9], (double) (k * 7 % 12) / 11.0 });
            std::stable_sort (s.events.begin(), s.events.end(), [] (const Event& a, const Event& b) { return a.frame < b.frame; });
            s.seconds = 2.0;
            list.push_back (s);
        }
    }
    for (const char* key : { "kit-chrome", "kit-ember" })
    {
        Scenario s;
        s.name = s.preset = key;
        for (int b = 0; b < 24; ++b) s.events.push_back ({ (uint64_t) b * 4001, Event::noteOn, "", (double) (36 + b * 5 % 8) });
        s.seconds = 3.0;
        list.push_back (s);
    }
    // The second engine of TERRAIN to RESO KICK and of RAW TONE. What plays one of them without a prefix is on the engine
    // a new one starts on, V2, so its hash moved with 0.2.7; the v1- ones have the hashes from before.
    const std::vector<Scenario> then = list;
    auto kindOf = [] (const Scenario& s) {
        for (const auto& v : s.values)
            if (v.first == "Machine") return (int) v.second;
        return -1;
    };
    for (const Scenario& was : then)
    {
        const int m = kindOf (was);
        if (was.name.rfind ("machine-", 0) != 0 || (m != 7 && m < 9)) continue;
        Scenario s = was;
        s.name = "v1-" + s.name;
        s.values.push_back ({ m == 17 ? "Data K" : "Data J", 0.0 });
        list.push_back (s);
    }
    for (const char* key : { "terrain-drone", "terrain-bass", "phase-lead", "phase-acid", "vox-choir", "vox-knock", "marimba", "gong", "pluck-harp",
                             "pluck-bass", "gendy-insects", "gendy-buzz", "pulsar-rhythm", "pulsar-formant", "drawbar-organ", "full-organ",
                             "resonator-kick", "boom-kick", "ground-sine" })
        for (const Scenario& was : then)
            if (was.name == std::string ("preset-") + key)
            {
                Scenario s = was;
                s.name = "v1-" + s.name;
                s.values.push_back ({ std::string (key).find ("-kick") != std::string::npos ? "Data K" : "Data J", 0.0 });
                list.push_back (s);
            }
    for (const Scenario& was : then) // the kits with RAW TONE on their last pad, which is every new one
        if (was.name == "preset-kit" || was.name == "kit-groove" || was.name == "rate-44100" || was.name == "rate-96000")
        {
            Scenario s = was;
            s.name = "v1-" + s.name;
            s.values.push_back ({ "Kit 8 Data J", 0.0 });
            list.push_back (s);
        }
    for (const Scenario& was : then)
        if (was.name == "kit-explorer")
        {
            Scenario s = was;
            s.name = "v1-" + s.name;
            for (int slot = 1; slot <= 8; ++slot) s.values.push_back ({ "Kit " + std::to_string (slot) + (slot == 1 ? " Data K" : " Data J"), 0.0 }); // (its first is RESO KICK)
            list.push_back (s);
        }
    for (const int m : { 7, 9, 10, 11, 12, 13, 14, 15, 16, 17 })
    {
        Scenario s;
        s.name = "v2-moving-" + std::to_string (m);
        s.values = { { "Machine", (double) m }, { m == 17 ? "Data K" : "Data J", 1.0 } };
        for (uint64_t b = 0; b < 12; ++b)
            for (auto e : chordEvents (b * 7001, { (m == 17 ? 34 : 40) + (int) (b * 7 % 24) }, 9000)) s.events.push_back (e);
        const char* const data[] = { "Data A", "Data B", "Data C", "Data D", "Data E", "Data F", "Data G", "Data H", "Data I" };
        for (uint64_t k = 0; k < 54; ++k) s.events.push_back ({ 1000 + k * 1511, Event::param, data[k % 9], (double) (k * 7 % 12) / 11.0 });
        std::stable_sort (s.events.begin(), s.events.end(), [] (const Event& a, const Event& b) { return a.frame < b.frame; });
        s.seconds = 2.2;
        list.push_back (s);
    }
    // Strike and release between block boundaries. Include the whole swell and the tail.
    for (const char* key : { "moving-bass", "moving-bass-lite" })
    {
        Scenario s;
        s.name = std::string ("preset-") + key;
        s.preset = key;
        s.seconds = 2.5;
        s.block = 37;
        s.events = chordEvents (11, { 48 }, 60960);
        list.push_back (s);
    }
    return list;
}
} // namespace
