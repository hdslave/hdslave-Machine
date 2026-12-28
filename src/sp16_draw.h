// Copyright (C) 2026 hdslave
// Native SP-16 drawing. Text and control geometry stay local to this editor.
// The shared model, parameter text exposed to hosts and DSP stay independent.
using namespace ui::draw;
constexpr Ink night = 0xff0e0a17, tileInk = 0xff211a30, active = 0xff332642, track = 0xff584968;
constexpr Ink ice = 0xff75eee1, lilac = 0xffd6a8ff, soft = 0xffc7bbdb, white = 0xfffffaff;
constexpr Ink teal = 0xff223e45, accent = 0xffbcf378;
constexpr const char* titles[] = {"FM Tone", "Punch Kick", "Snare", "Clap", "Hi-Hat", "Cym/Bell", "FM Drum",
                                  "Raw Tone", "Kit", "Terrain", "Phasebend", "Vowel", "Mallet", "Pluck", "Wander",
                                  "Pulsar", "Organ", "Reso Kick"};
static_assert (std::size (titles) == kindCount);

const char* dataName (int voice, unsigned index)
{
    // Same order as dataSpec(). Slot rows use their own voice's labels.
    static constexpr const char* data[][dataCount] = {
        {"Algorithm", "Ratio C", "Ratio A", "Ratio B1", "Harmonics", "Detune", "Feedback", "Mix", "Ratio B2", "Engine"},
        {"Tune", "Decay", "Sweep", "Sweep time", "Click", "Drive", "FM", "Noise", nullptr, "Engine"},
        {"Tune", "Tone decay", "Noise decay", "Snappy", "Body", "Filter", "Drive", nullptr, nullptr, "Engine"},
        {"Bursts", "Spread", "Decay", "Tone", "Filter", "Room", nullptr, nullptr, nullptr, "Engine"},
        {"Mode", "Tone", "Decay", "Filter", "Metal", "Noise", nullptr, nullptr, nullptr, "Engine"},
        {"Mode", "Tone", "Decay", "Ring", "Filter", nullptr, nullptr, nullptr, nullptr, "Engine"},
        {"Pitch", "Ratio", "Index", "Pitch decay", "Index decay", "Amp decay", "Sweep", "Noise", "Feedback", "Engine"},
        {"Source", "Pitch", "Decay", "Sweep", nullptr, nullptr, nullptr, nullptr, nullptr, "Engine"},
        {},
        {"Surface", "X position", "Y position", "Width", "Height", "Warp", "Spin", "Drift", nullptr, "Engine"},
        {"Bend D", "Bend V", "V envelope", "Env decay", "Twin", "Sub", "Fold", "Grit", nullptr, "Engine"},
        {"Tune", "Vowel", "Shift", "Pulses", "Pulse decay", "Formant env", "Env decay", "Length", nullptr, "Engine"},
        {"Tune", "Material", "Brightness", "Damping", "Position", "Mallet", "Noise", "Scatter", nullptr, "Engine"},
        {"Tune", "Decay", "Brightness", "Pick", "Position", "Stiffness", "Body", "Tension", nullptr, "Engine"},
        {"Points", "Amp walk", "Time walk", "Wild", "Pitch lock", "Smooth", "Bounds", "Rate", nullptr, "Engine"},
        {"Tune", "Formant", "Density", "Shape", "Envelope", "Mask", "Jitter", "Length", nullptr, "Engine"},
        {"16'", "5 1/3'", "8'", "4'", "2 2/3'", "2'", "1 3/5'", "1 1/3'", "Percussion", "Engine"},
        {"Pitch", "Bend", "Bend time", "Decay", "Attack", "Colour", "Pulse", "Drive", "Tone", "Accent", "Engine"}
    };
    static_assert (std::size (data) == kindCount);
    return index < dataCount ? data[voice][index] : nullptr;
}
const char* controlName (int voice, const Row& row)
{
    static constexpr const char* common[] = {
        "A attack", "A decay", "A end", "A level", "B attack", "B decay", "B end", "B level",
        "Cutoff", "Resonance", "Type", "Envelope", "Attack", "Decay",
        "Attack", "Hold", "Decay", "Release", "Drive", "Volume", "Speed", "Depth", "Wave", "Target"
    };
    static_assert (std::size (common) == ParamId::lfoDest - ParamId::fmAAttack + 1);
    if (!std::strcmp (row.name, "RATIO B")) return "Ratio B"; // the first engine's one ratio for both
    if (row.role == Role::FmPhase) return "B1 phase";
    if (row.role == Role::FmWidth) return "Width";
    if (row.role == Role::FmSweep) return "Mix sweep";
    if (row.role == Role::FmReleaseMix) return "Rel mix";
    if (row.role == Role::FmAir) return "Air";
    if (row.role == Role::FmFocus) return "Focus";
    if (row.role == Role::FmTime) return "Sweep time";
    if (row.role == Role::FmAOffset) return "A offset";
    if (row.role == Role::FmChorus) return "Chorus";
    if (row.role == Role::FmChorusRate) return "Ch rate";
    if (row.role == Role::FmChorusDepth) return "Ch depth";
    if (row.role == Role::FmDrop) return "Pitch drop";
    if (row.role == Role::FmDropTime) return "Drop time";
    if (row.role == Role::FmMode) return row.data ? "B mode" : "A mode";
    if (row.role == Role::Data)
        if (auto name = dataName (voice, row.data)) return name;
    if (row.id >= ParamId::fmAAttack && row.id <= ParamId::lfoDest) return common[row.id - ParamId::fmAAttack];
    return row.name;
}

const char* displayText (const char* raw)
{
    if ((*raw >= '0' && *raw <= '9') || *raw == '+') return raw;
    static constexpr const char* names[][2] = {
        {"LP", "Low-pass"}, {"HP", "High-pass"}, {"BP", "Band-pass"},
        {"TRI", "Triangle"}, {"SAW", "Sawtooth"}, {"SQR", "Square"}, {"S+H", "Sample & hold"}, {"SINE", "Sine"},
        {"DATA A", "Data A"}, {"DATA B", "Data B"}, {"DATA C", "Data C"}, {"DATA D", "Data D"},
        {"DATA E", "Data E"}, {"DATA F", "Data F"}, {"DATA G", "Data G"}, {"DATA H", "Data H"},
        {"PITCH", "Pitch"}, {"FREQ", "Cutoff"}, {"AMP", "Amplitude"},
        {"CLOSED", "Closed"}, {"OPEN", "Open"}, {"CY", "Cymbal"}, {"CB", "Cowbell"},
        {"NOISE", "Noise"}, {"IMPULSE", "Impulse"}, {"RIPPLE", "Ripple"}, {"SADDLE", "Saddle"}, {"DUNE", "Dune"},
        {"LATTICE", "Lattice"}, {"KNOT", "Knot"}, {"CRATER", "Crater"}, {"ALL", "All"}, {"EUCLID", "Euclid"},
        {"OFF", "Off"}, {"2 FAST", "2nd fast"}, {"2 SLOW", "2nd slow"}, {"3 FAST", "3rd fast"}, {"3 SLOW", "3rd slow"},
        {"RND 50", "Random 50%"}, {"RND 25", "Random 25%"}, {"INF", "Infinite"}, {"-INF", "Mute"},
        {"STRING", "String"}, {"BAR", "Bar"}, {"BELL", "Bell"}, {"DRUM", "Drum"},
        {"~STRING", "~String"}, {"~BAR", "~Bar"}, {"~BELL", "~Bell"}, {"~DRUM", "~Drum"}
    };
    for (const auto& name : names) if (!std::strcmp (raw, name[0])) return name[1];
    return raw;
}

const Glyph& glyphFor (const Face& face, char c) { return face.glyphs[(c >= ' ' && c <= '~' ? c : '?') - 32]; }
int measure (const Face& face, const char* text)
{
    int length = 0;
    for (; *text; ++text) length += glyphFor (face, *text).advance;
    return length;
}
// cy is the centre of the capitals. Clip to the visible width, never the host stride.
void label (Raster& r, int x, int cy, const char* text, Ink ink, const Face& face = face20)
{
    const int baseline = cy + face.cap / 2;
    for (; *text; ++text)
    {
        const auto& g = glyphFor (face, *text);
        const auto* src = face.coverage + g.offset;
        for (int j = 0; j < g.height; ++j)
        {
            const int y = baseline + g.top + j;
            if (y < 0 || y >= r.h) continue;
            for (int k = 0; k < g.width; ++k)
            {
                const int i = j * g.width + k;
                const unsigned a = (src[i / 2] >> (i % 2 ? 0 : 4)) & 15;
                const int px = x + g.left + k;
                if (!a || px < r.left || px >= r.right) continue;
                Ink& bg = r.buf[y * r.w + px];
                bg = a == 15 ? ink : mix (bg, ink, a * 17);
            }
        }
        x += g.advance;
    }
}
void center (Raster& r, int x, int cy, const char* text, Ink ink, const Face& face = face20)
{
    label (r, x - measure (face, text) / 2, cy, text, ink, face);
}
void tintPixel (Raster& r, int x, int y, Ink ink, int weight)
{
    if (x < r.left || x >= r.right || y < 0 || y >= r.h) return;
    Ink& dst = r.buf[y * r.w + x];
    dst = mix (dst, ink, weight);
}
// Small edge masks are in canvas pixels. Cards use an explicit backdrop so a
// partial repaint cannot keep accumulating colour at their corners.
void rounded (Raster& r, int x, int y, int w, int h, Ink ink, Ink behind = night)
{
    r.box (x + 3, y, w - 6, h, ink);
    r.box (x, y + 3, 3, h - 6, ink);
    r.box (x + w - 3, y + 3, 3, h - 6, ink);
    constexpr int coverage[3][3] = {{8, 145, 239}, {145, 256, 256}, {239, 256, 256}};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i)
        {
            const int weight = coverage[j][i];
            auto corner = [&] (int px, int py) {
                if (behind) r.dot (px, py, weight == 256 ? ink : mix (behind, ink, weight));
                else tintPixel (r, px, py, ink, weight); // Over a freshly drawn print.
            };
            corner (x + i, y + j);
            corner (x + w - 1 - i, y + j);
            corner (x + i, y + h - 1 - j);
            corner (x + w - 1 - i, y + h - 1 - j);
        }
}
void downArrow (Raster& r, int x, int y, Ink color)
{
    for (int i = 0; i < 6; ++i)
    {
        r.box (x - 5 + i, y - 2 + i, 10 - 2 * i, 1, color);
        tintPixel (r, x - 6 + i, y - 2 + i, color, 159);
        tintPixel (r, x + 5 - i, y - 2 + i, color, 159);
    }
}
void chevron (Raster& r, int x, int y, int dir, Ink color)
{
    for (int i = -5; i <= 5; ++i)
    {
        const int px = x + dir * (2 - std::abs (i));
        r.box (px - 1, y + i, 2, 1, color);
        tintPixel (r, px - 2, y + i, color, 82);
        tintPixel (r, px + 1, y + i, color, 82);
    }
}
void checkmark (Raster& r, int x, int y)
{
    for (int i = 0; i < 14; ++i)
    {
        const int py = y + 4 - std::abs (i - 4);
        tintPixel (r, x + i, py + 2, night, 160);
        tintPixel (r, x + i, py - 1, ice, 196);
        r.dot (x + i, py, ice);
        tintPixel (r, x + i, py + 1, ice, 196);
    }
}
static_assert (std::size (artwork::designs) == kindCount);

// Native-size centre crops leave the print's lines intact. Keep the type and
// small choice markers on the quiet parts of the background.
void banner (Raster& r, Rect b, int kind, Ink base, bool header)
{
    const auto& art = artwork::designs[kind];
    const auto& tex = art.layers[artwork::Banner];
    if (b.w > tex.w || b.h > tex.h) return;
    const int left = (tex.w - b.w) / 2, topRow = (tex.h - b.h) / 2;
    for (int y = 0; y < b.h; ++y)
    {
        const auto* row = art.pixels + tex.offset + (y + topRow) * tex.w + left;
        for (int x = 0; x < b.w; ++x)
        {
            const int edge = std::min (x, b.w - 1 - x);
            if (edge < 2 && (y < 2 || y + 2 >= b.h)) continue;
            int opacity;
            if (header)
                opacity = std::clamp (x - 32, 0, 50) + std::clamp ((x - 104) * 3, 0, 92);
            else
            {
                const int dx = std::abs (x - b.w / 2);
                opacity = std::clamp (dx * 3, 33, 134);
                opacity = opacity * std::min (10, b.h - 1 - y) / 10;
                // Reserve a quiet corner for each number and the live check.
                const int corner = std::clamp (dx - 24, 0, 12) * std::clamp (26 - y, 0, 12);
                opacity = opacity * (176 - corner) / 176;
                if (b.h == tex.h) opacity = opacity * std::min (9, y + 1) / 9;
            }
            r.dot (b.x + x, b.y + y, mix (base, art.inks[row[x]], opacity));
        }
    }
}

void insignia (Raster& r, int cx, int cy, int kind, artwork::Layer layer)
{
    const auto& art = artwork::designs[kind];
    const auto& tex = art.layers[layer];
    const auto* src = art.pixels + tex.offset;
    for (int y = 0; y < tex.h; ++y)
        for (int x = 0; x < tex.w; ++x)
        {
            const Ink fg = art.inks[*src++];
            const int px = cx - tex.w / 2 + x, py = cy - tex.h / 2 + y;
            if (fg == 0xff000000 || px < r.left || px >= r.right || py < 0 || py >= r.h) continue;
            // The enamel masters have black backgrounds. Their strongest channel
            // preserves partial coverage along the tips of the emblems.
            Ink& dst = r.buf[py * r.w + px];
            const int peak = std::max ({(fg >> 16) & 255, (fg >> 8) & 255, fg & 255});
            // A one-pixel contact shadow separates the thin tips from a busy print.
            // The next scanline replaces it wherever the emblem continues.
            if (layer != artwork::Header) tintPixel (r, px, py + 1, night, peak / 2);
            if (peak >= 112) dst = fg;
            else dst = fg + (mix (dst, 0xff000000, peak * 2) & 0xffffff);
        }
}
void header (Raster& r, const Plugin& p, const Fields& f)
{
    const auto& a = p.panel;
    rounded (r, 2, 2, side - 4, top - 5, active);
    banner (r, {78, 2, 156, 50}, a.kind, active, true);
    insignia (r, 33, 27, a.kind, artwork::Header);
    label (r, 66, 18, titles[a.kind], night, face21);
    label (r, 66, 17, titles[a.kind], white, face21);
    char cap[28];
    std::snprintf (cap, sizeof cap, "Machine %02d / %d", a.kind + 1, int (kindCount));
    label (r, 66, 40, cap, night, face15);
    label (r, 66, 39, cap, ice, face15);
    rounded (r, side - 31, 16, 22, 22, tileInk, 0);
    downArrow (r, side - 20, 27, white);
    const int count = tabCount (a);
    for (int i = 0; i < count; ++i)
    {
        const auto t = tabAt (a, i);
        Rect b = tile (side, 0, width - side, top, count, 1, i);
        const bool on = a.tab == t;
        const bool banks = on && f.n && f.bankAt (a.tab, f.n - 1);
        const int mid = b.x + b.w / 2;
        rounded (r, b.x + 2, 2, b.w - 4, b.h - 5, on ? teal : tileInk);
        const char* name = t == Tab::Voice && a.kind == kit ? "SLOT" : tabName[int (t)];
        center (r, mid, banks ? 17 : 27, name, on ? white : soft);
        if (banks)
        {
            const bool first = a.page == firstPage (p);
            const bool three = f.bankAt (t, f.n - 1) == 2;
            const char* bank = three ? (first ? "Bank 1 / 3" : a.page == dropPage ? "Bank 2 / 3" : "Bank 3 / 3")
                                     : (first ? "Bank 1 / 2" : "Bank 2 / 2");
            center (r, mid, 37, bank, ice, face15);
        }
        if (on) r.box (b.x + 5, b.h - 6, b.w - 10, 3, ice);
    }
}

bool firstEngine (const Plugin& p) { return valueOf (p, ParamId::dataJ) < .5f; }

// The layout supplies positions only. The engine supplies the actual connections. `first`: FM TONE's first engine.
void routing (Raster& r, Rect b, int choice, bool first, bool small, Ink base)
{
    struct Node { int x, y; };
    static constexpr Node layouts[][4] = {
        {{30,76}, {30,36}, {72,47}, {72,15}},
        {{29,68}, {29,26}, {71,68}, {71,26}},
        {{20,68}, {50,26}, {80,68}, {50,68}},
        {{26,77}, {26,54}, {64,38}, {64,14}},
        {{24,77}, {52,56}, {72,35}, {34,14}},
        {{29,68}, {29,26}, {71,68}, {71,26}},
        {{34,68}, {15,28}, {85,68}, {66,28}},
        {{22,68}, {22,26}, {80,47}, {51,47}}
    };
    static_assert (std::size (layouts) == std::size (fm::algorithms));
    static constexpr Node firstLayouts[][4] = {
        {{50,77}, {50,56}, {50,35}, {50,14}},
        {{50,76}, {50,46}, {32,16}, {68,16}},
        {{50,76}, {28,46}, {72,46}, {72,16}},
        {{29,68}, {29,26}, {71,68}, {71,26}},
        {{20,68}, {50,68}, {80,68}, {50,26}},
        {{20,68}, {50,68}, {80,68}, {80,26}},
        {{50,70}, {20,32}, {50,32}, {80,32}},
        {{17,48}, {39,48}, {61,48}, {83,48}}
    };
    static_assert (std::size (firstLayouts) == std::size (algorithms));
    const auto& now = fm::algorithms[choice];
    const uint8_t* mods = first ? algorithms[choice].mods : now.mods;
    const int heard = first ? algorithms[choice].heard : now.direct[0] | now.direct[1] | now.shaped[0] | now.shaped[1];
    const int cx = b.x + b.w / 2, bottom = b.y + b.h - 12;
    const int hw = small ? 14 : 19, hh = small ? 8 : 11;
    Node nodes[4];
    for (int i = 0; i < 4; ++i)
    {
        const auto& n = (first ? firstLayouts : layouts)[choice][i];
        nodes[i] = {b.x + n.x * b.w / 100, b.y + n.y * b.h / 100};
    }
    for (int i = 0; i < 4; ++i)
    {
        auto dest = nodes[i];
        for (int j = 0; j < 4; ++j)
            if (mods[i] & (1 << j))
            {
                auto src = nodes[j];
                const int mid = (src.y + dest.y) / 2;
                r.box (src.x - 1, src.y, 2, mid - src.y + 1, lilac);
                r.box (std::min (dest.x, src.x) - 1, mid - 1, std::abs (dest.x - src.x) + 2, 2, lilac);
                r.box (dest.x - 1, mid, 2, dest.y - mid, lilac);
            }
        if (heard & (1 << i))
        {
            r.box (dest.x - 1, dest.y, 2, bottom - dest.y + 1, ice);
            r.box (std::min (dest.x, cx) - 1, bottom - 1, std::abs (dest.x - cx) + 2, 2, ice);
        }
    }
    r.box (cx - 1, bottom, 2, 6, ice);
    for (int i = 0; i < 4; ++i) r.box (cx - 4 + i, bottom + 4 + i, 8 - 2 * i, 1, ice);
    auto fb = nodes[first ? 3 : now.feedback];
    r.frame (fb.x + 4, fb.y - hh - 3, hw + 6, hh + 8, lilac);
    r.frame (fb.x + 5, fb.y - hh - 2, hw + 4, hh + 6, lilac);
    for (int i = 0; i < 4; ++i)
    {
        static constexpr const char* ops[] = {"C", "A", "B1", "B2"};
        const bool carrier = heard & (1 << i);
        const auto n = nodes[i];
        rounded (r, n.x - hw, n.y - hh, hw * 2, hh * 2, carrier ? ice : lilac, base);
        center (r, n.x, n.y, ops[i], night, small ? face15 : face18);
    }
}

// Silhouettes in the picker are fixed examples, independent of the patch's
// cutoff, resonance or LFO depth. A flat LFO can still show the five choices.
void shapeIcon (Raster& r, int cx, int cy, bool filter, int index, Ink color)
{
    const int span = filter ? 126 : 98, scale = filter ? 21 : 18;
    int last = 0;
    r.box (cx - span / 2 - 4, cy, span + 9, 1, track);
    for (int i = 0; i <= span; ++i)
    {
        const float t = float (i) / span;
        float v = 0;
        if (filter)
        {
            const float d = (t - .5f) * 9;
            const float rise = d / std::sqrt (1 + d * d);
            v = index == 0 ? -rise : index == 1 ? rise : 2 / (1 + d * d) - 1;
        }
        else
        {
            const float phase = i == span ? 1.f : t * 2 - std::floor (t * 2);
            constexpr float hold[] = {.75f, -.25f, .5f, -1.f, -.5f, 1.f};
            switch (index)
            {
                case 0: v = 1 - 4 * std::abs (phase - .5f); break;
                case 1: v = 2 * phase - 1; break;
                case 2: v = phase < .5f ? 1 : -1; break;
                case 3: v = hold[std::min (5, i * 6 / span)]; break;
                default: v = std::sin (phase * 6.2831853f); break;
            }
        }
        // Carry fractional height to the two outer pixels of the stroke.
        const int x = cx - span / 2 + i, y = cy * 256 - int (std::round (v * scale * 256));
        if (!i) last = y;
        const int lo = std::min (y, last) - 256, hi = std::max (y, last) + 512;
        const int first = lo / 256, end = hi / 256;
        tintPixel (r, x, first, color, 256 - (lo & 255));
        // Give vertical steps the same visual weight as the sloped segments.
        const int width = std::abs (y - last) > 4 * 256 ? 2 : 1;
        r.box (x + 1 - width, first + 1, width, end - first - 1, color);
        if (hi & 255) tintPixel (r, x, end, color, hi & 255);
        last = y;
    }
}

void browser (Raster& r, const Plugin& p)
{
    const auto& a = p.panel;
    const bool slot = a.menu == Menu::Slots;
    const Row* row = a.menu == Menu::Choices ? selectedRow (p) : nullptr;
    const int current = row ? position (row->value, row->steps - 1) : slot ? slotIndexOf (a.voice) : a.kind;
    const bool routes = row && a.kind == fmTone && row->id == ParamId::dataA;
    char title[48];
    if (slot) std::snprintf (title, sizeof title, "Choose voice for slot %d", p.slotPicked + 1);
    else if (row && row->role == Role::FilterType) std::snprintf (title, sizeof title, "Filter type");
    else if (row && row->role == Role::LfoWave) std::snprintf (title, sizeof title, "LFO waveform");
    else if (row && row->role == Role::LfoDest) std::snprintf (title, sizeof title, "LFO destination");
    else std::snprintf (title, sizeof title, "%s", row ? controlName (a.voice, *row) : "Choose machine");
    label (r, 12, 26, title, white, face24);
    if (routes)
    {
        rounded (r, 275, 21, 12, 12, lilac);
        label (r, 295, 26, "Modulator", soft, face18);
        rounded (r, 407, 21, 12, 12, ice);
        label (r, 427, 26, "Output", soft, face18);
    }
    else
    {
        const char* name = row ? titles[a.kind] : slot ? titles[a.voice] : titles[a.kind];
        label (r, 637 - measure (face20, name), 26, name, ice);
    }
    rounded (r, 664, 4, 114, 46, active);
    chevron (r, 691, 27, -1, lilac);
    label (r, 705, 26, "Back", white);
    const Grid grid (p);
    for (int i = 0; i < grid.n; ++i)
    {
        const Rect b = tile (0, top, width, height - top, grid.cols, grid.rows, i);
        const int cx = b.x + b.w / 2, cy = b.y + b.h / 2;
        const bool on = a.cursor == i;
        const Ink base = on ? active : tileInk;
        if (on) rounded (r, b.x + 2, b.y + 2, b.w - 4, b.h - 4, accent);
        const int inset = on ? 4 : 2;
        rounded (r, b.x + inset, b.y + inset, b.w - 2 * inset, b.h - 2 * inset, base, on ? accent : night);
        if (routes) routing (r, {b.x, b.y + 2, b.w, b.h - 5}, i, firstEngine (p), true, base);
        else if (row)
        {
            const auto& q = paramAt (paramIndex (row->id));
            char value[24];
            formatParam (q, q.min + float (i) / (grid.n - 1) * (q.max - q.min), a.kind, a.voice, value, sizeof value);
            const bool filter = row->role == Role::FilterType;
            const bool wave = row->role == Role::LfoWave;
            const char* name = displayText (value);
            int y = cy;
            if (filter || wave)
            {
                shapeIcon (r, cx, cy - 26, filter, i, on ? accent : ice);
                y += 36;
            }
            else if (row->role == Role::LfoDest && i >= 3)
            {
                auto target = a.kind == kit ? "All slots" : dataName (a.kind, i - 3);
                center (r, cx, cy + 14, target ? target : "Unused", soft, face18);
                y -= 12;
            }
            center (r, cx, y, name, on ? accent : white, wave || measure (face24, name) > b.w - 35 ? face20 : face24);
        }
        else
        {
            const int k = slot ? slotKinds[i] : i;
            banner (r, {b.x + 4, b.y + (slot ? 15 : 4), b.w - 8, slot ? 52 : 44}, k, base, false);
            insignia (r, cx, b.y + (slot ? 41 : 26), k, slot ? artwork::Slot : artwork::Machine);
            center (r, cx, cy + (slot ? 30 : 19), titles[k], on ? accent : white, slot ? face24 : face20);
        }
        if (routes || !row)
        {
            char num[12];
            std::snprintf (num, sizeof num, "%02u", unsigned (routes ? i + 1 : (slot ? slotKinds[i] : i) + 1));
            if (!row) label (r, b.x + 10, b.y + 17, num, night, face15);
            label (r, b.x + 10, b.y + 16, num, on ? accent : soft, face15);
        }
        if (i == current) checkmark (r, b.x + b.w - 24, b.y + (routes ? b.h - 17 : 15));
    }
}

// Keep a fixed right edge and give units less visual weight than the reading.
void reading (Raster& r, const Row& row, int right, int cy, int left)
{
    const char* text = displayText (row.text);
    char number[sizeof row.text] {};
    const char* unitText = "";
    const size_t n = std::strspn (text, "+-0123456789.");
    if (n && n < sizeof number && text[n])
    {
        unitText = text + n;
        if (!std::strcmp (unitText, "k")) unitText = "kHz";
        if (!std::strcmp (unitText, "oc")) unitText = "oct";
        if (*unitText == '/') unitText = "";
        else
        {
            std::memcpy (number, text, n);
            text = number;
        }
    }
    if (*unitText)
    {
        right -= measure (face18, unitText);
        label (r, right, cy + (face24.cap - face18.cap) / 2, unitText, soft, face18);
        right -= 4;
    }
    const Face& face = measure (face24, text) <= right - left ? face24 :
                       measure (face20, text) <= right - left ? face20 :
                       measure (face18, text) <= right - left ? face18 : face15;
    label (r, right - measure (face, text), cy, text, white, face);
}

void thumb (Raster& r, int cx, int cy, Ink color)
{
    // Leave a crisp one-pixel hairline at the exact value.
    r.box (cx - 4, cy - 4, 9, 9, color);
    r.box (cx - 3, cy - 5, 7, 1, mix (color, white, 85));
    r.box (cx - 3, cy + 5, 7, 1, mix (color, night, 56));
    r.box (cx, cy - 3, 1, 7, night);
}

void drawField (Raster& r, Rect b, const Row& row, const Plugin& p, int knob)
{
    const auto& a = p.panel;
    const bool focused = row.id == a.focus;
    const bool choices = row.steps > 1 && row.steps <= 24;
    const Ink color = focused ? accent : knob >= 0 ? ice : lilac;
    const int x = b.x + 15, right = b.x + b.w - 15;
    const int cy = b.y + b.h / 2 - (b.h > 70 ? 11 : 7);
    const int line = b.y + b.h / 2 + (b.h > 70 ? 15 : b.h > 50 ? 12 : 10);
    rounded (r, b.x + 2, b.y + 2, b.w - 4, b.h - 4, focused ? active : tileInk);
    if (focused) r.box (b.x + 2, b.y + 5, 4, b.h - 10, accent);
    if (knob >= 0)
    {
        char tag[] = "1";
        tag[0] += knob;
        rounded (r, x - 2, cy - 10, 21, 21, focused ? accent : teal, focused ? active : tileInk);
        center (r, x + 8, cy, tag, focused ? night : ice, face18);
    }
    else if (knob == -1)
    {
        const int dir = a.page == firstPage (p) ? 1 : -1;
        chevron (r, x + 4, cy, dir, lilac);
        chevron (r, x + 11, cy, dir, lilac);
    }
    const char* name = controlName (a.voice, row);
    const Face& face = b.h < 50 || measure (face20, name) > 109 ? face18 : face20;
    label (r, x + 27, cy, name, focused ? accent : knob >= 0 ? 0xffe0d6ef : soft, face);
    if (choices) downArrow (r, right - 5, cy, ice);
    reading (r, row, right - (choices ? 19 : 0), cy, x + 34 + measure (face, name));

    const int span = right - x - 1;
    const int v = position (row.value, span), zero = row.bipolar ? position (.5f, span) : 0;
    const int lo = std::min (zero, v), hi = std::max (zero, v);
    const int marks = choices ? row.steps - 1 : 4;
    r.box (x, line - 1, span + 1, 3, track);
    r.box (x + lo, line - 1, 1 + hi - lo, 3, color);
    for (int i = 1; i < marks; ++i)
    {
        const int tick = position (float (i) / marks, span);
        const bool filled = tick >= lo && tick <= hi;
        r.box (x + tick, line - 2, 1, 5, filled ? mix (color, night, 126) : mix (track, muted, 163));
    }
    if (row.bipolar) r.box (x + zero, line - 4, 1, 9, white);
    r.box (x + position (row.initial, span) - 2, line + 4, 5, 2, soft);
    thumb (r, x + v, line, color);
}

void captions (Raster& r, const Plugin& p)
{
    const auto& a = p.panel;
    if (a.tab == Tab::Env)
    {
        label (r, 15, top + 66, "A", ice);
        label (r, 15, top + 144, "B", lilac);
    }
    if (a.tab != Tab::Voice) return;
    auto legend = [&] (int y, const char* title, Ink color = soft) {
        label (r, 14, top + y, title, color, face15);
    };
    switch (a.kind)
    {
        case bd: case efm:
            legend (45, "Pitch", lilac);
            legend (119, a.kind == bd ? "Amplitude" : "Index", ice);
            break;
        case sd:
            legend (43, "Body", ice);
            legend (120, "Noise", lilac);
            break;
        case cp: legend (110, "Envelope", ice); break;
        case hh: case cycb:
            legend (43, a.kind == cycb && Fields (p).rows[0]->value >= .5f ? "Square waves" : "Oscillators");
            legend (163, "Decay");
            break;
        case gnd: legend (62, displayText (Fields (p).rows[0]->text)); break;
        case kick:
            legend (49, "Pitch", lilac);
            legend (128, "Amp", ice);
            break;
        default: break;
    }
}
void plot (Raster& r, const Plugin& p)
{
    const auto& a = p.panel;
    static constexpr const char* names[] = {
        "Algorithm", "Pitch sweep", "Decay shapes", "Noise bursts", "Metal bank", "Metal voice", "FM envelopes", "Source shape",
        "Kit", "Orbit map", "Phase bend", "Formants", "Mode bank", "Pick position", "Breakpoints", "Pulsaret", "Drawbars", "Resonator"
    };
    static_assert (std::size (names) == kindCount);
    const char* title = a.tab == Tab::Voice ? names[a.kind] : a.tab == Tab::Env ? "FM envelopes" :
                        a.tab == Tab::Filter ? "Filter response" : a.tab == Tab::Amp ? "Amp envelope" : "LFO shape";
    rounded (r, 2, top + 2, side - 4, 192, panel);
    if (a.kind == fmTone && a.tab == Tab::Voice)
    {
        int i = position (Fields (p).rows[0]->value, 7);
        routing (r, {4, top + 32, 228, 157}, i, firstEngine (p), false, panel);
        char number[] = "1";
        number[0] += i;
        label (r, 19 + measure (face18, title), top + 17, number, ice, face18);
    }
    else
    {
        Raster d (r.buf + top * r.w + 4, 114, 97);
        d.pitch2x = r.w;
        d.firstRow = 16;
        ui::draw::context (d, p.model, group (a.tab));
        captions (r, p);
    }
    label (r, 13, top + 17, title, soft, face18);
    r.box (12, top + 31, side - 24, 1, track);
    const Ink tint = a.drag[1] != none ? accent : ice;
    r.box (180, top + 17, 13, 1, tint);
    r.box (186, top + 11, 1, 13, tint);
    r.frame (183, top + 14, 7, 7, tint);
    label (r, 200, top + 17, "XY", tint, face15);
}
void output (Raster& r, const Plugin& p)
{
    const auto& model = p.model;
    constexpr int y = top + 196, mid = y + 16;
    rounded (r, 2, y, side - 4, 32, tileInk);
    if (p.panel.drag[1] != none)
    {
        for (int i = 0; i < model.rowCount; ++i)
            for (int j = 0; j < 2; ++j)
                if (model.rows[i].id == p.panel.drag[j])
                {
                    const char* name = controlName (p.panel.voice, model.rows[i]);
                    const int x = j * 116 + 9;
                    label (r, x, mid, j ? "Y" : "X", j ? ice : accent, face18);
                    label (r, x + 18, mid, name, white, measure (face18, name) > 88 ? face15 : face18);
                }
        return;
    }
    r.box (8, mid, 128, 1, track);
    int last = mid;
    for (int i = 0; i < 128; ++i)
    {
        const int v = mid - int (std::round (std::clamp (model.scope[i], -1.f, 1.f) * 14));
        if (i) r.line (7 + i, last, 8 + i, v, ice);
        last = v;
    }
    for (int i = 0; i < 8; ++i)
    {
        const int n = position (model.voices[i], 7);
        for (int j = 0; j < 7; ++j)
            r.box (146 + i * 10, y + 26 - 4 * j, 7, 3, j < n ? (j > 4 ? accent : lilac) : track);
    }
}

void slots (Raster& r, const Plugin& p)
{
    const auto& m = p.model;
    for (int i = 0; i < 8; ++i)
    {
        const auto b = tile (0, top, side, height - top - 46, 2, 4, i);
        const bool on = p.slotPicked == i;
        rounded (r, b.x + 2, b.y + 2, b.w - 4, b.h - 4, on ? active : tileInk);
        if (on) r.box (b.x + 2, b.y + 5, 4, b.h - 10, accent);
        char num[] = "1";
        num[0] += i;
        label (r, b.x + 12, b.y + 19, num, on ? accent : ice, face18);
        const auto name = titles[m.kitMachines[i]];
        label (r, b.x + 30, b.y + 19, name, on ? accent : white, measure (face18, name) > 79 ? face15 : face18);
        r.box (b.x + 12, b.y + 34, b.w - 24, 3, track);
        r.box (b.x + 12, b.y + 34, position (m.voices[i], b.w - 24), 3, ice);
    }
    rounded (r, 2, height - 44, side - 4, 42, active);
    char action[] = "Change slot 1 voice";
    action[12] += p.slotPicked;
    label (r, 14, height - 24, action, white);
    downArrow (r, side - 20, height - 23, ice);
}
void mixer (Raster& r, const Plugin& p)
{
    const auto& a = p.panel;
    for (int i = 0; i < 8; ++i)
    {
        const int x = side + 68 * i, cx = x + 34;
        const bool on = i == p.slotPicked;
        const bool panFocus = on && a.focus == kitId (i, ParamId::kitPan);
        const Ink color = on ? accent : ice;
        rounded (r, x + 2, top + 2, 64, 163, on ? active : tileInk);
        rounded (r, x + 2, height - 61, 64, 59, on ? active : tileInk);
        char text[16];
        std::snprintf (text, sizeof text, "%02d", i + 1);
        center (r, cx, top + 19, text, color);
        const int level = position (a.mix[i], 92);
        r.box (cx - 2, top + 37, 4, 93, track);
        r.box (cx - 2, top + 129 - level, 4, level, color);
        for (int j = 0; j <= 10; ++j)
        {
            const int w = j % 5 ? 5 : 9;
            r.box (cx - 10 - w, top + 37 + j * 92 / 10, w, 1, muted);
            r.box (cx + 10, top + 37 + j * 92 / 10, w, 1, muted);
        }
        rounded (r, cx - 17, top + 123 - level, 34, 13, color, on ? active : tileInk);
        r.box (cx - 14, top + 123 - level, 28, 1, mix (color, white, 85));
        r.box (cx - 14, top + 135 - level, 28, 1, mix (color, night, 56));
        r.box (cx - 13, top + 129 - level, 26, 2, night);
        std::snprintf (text, sizeof text, "%d", position (a.mix[i], 100));
        center (r, cx, top + 148, text, white);
        const int pan = position ((a.mix[8 + i] + 1) * .5f, 46);
        r.box (cx - 23, height - 44, 47, 3, track);
        r.box (cx, height - 46, 1, 8, soft);
        thumb (r, cx - 23 + pan, height - 43, panFocus ? accent : lilac);
        const int pct = int (std::round (a.mix[i + 8] * 100));
        if (pct) std::snprintf (text, sizeof text, "%c %d", pct > 0 ? 'R' : 'L', std::abs (pct));
        else std::snprintf (text, sizeof text, "Center");
        center (r, cx, height - 20, text, panFocus ? accent : lilac, face15);
        if (on) r.box (x + 5, panFocus ? height - 5 : top + 162, 58, 3, accent);
    }
}
