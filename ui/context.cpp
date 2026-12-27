// Copyright (C) 2026 hdslave
#include "raster.h"
#include "art.h"
#include "voice_plots.h"

namespace machine::ui::draw {
void emblem(Raster &r, int x, int y, int machine) {
    for (int j = 0; j < art::size; ++j)
        for (int i = 0; i < art::size; ++i) {
            auto ink = art::icons[machine][j * art::size + i];
            if (ink)
                r.dot(x + i, y + j, art::inks[ink]);
        }
}
namespace {
struct Patch {
    bool infiniteDecay = false;
    float data[10]{};
    float env[2][5]{};
    float controls[int(Role::LfoDest) + 1]{};
    explicit Patch(const Model &model) {
        for (int i = 0; i < count(model); ++i) {
            auto &p = model.rows[i];
            if (p.role == Role::AmpDecay)
                infiniteDecay = std::strncmp(p.text, "INF", sizeof p.text) == 0;
            if (p.role == Role::Data && p.data < 10)
                data[p.data] = unit(p.value);
            else if (p.role >= Role::FmAttack && p.role <= Role::FmMode && p.data < 2)
                env[p.data][int(p.role) - int(Role::FmAttack)] = unit(p.value);
            else if (int(p.role) <= int(Role::LfoDest))
                controls[int(p.role)] = unit(p.value);
        }
    }
    float get(Role role) const {
        return controls[int(role)];
    }
};
struct Point {
    int x, y;
};
struct Route {
    Point nodes[4];
    unsigned inputs[4];
    unsigned carriers;
    int feedback = 3;
};
// Nodes in each diagram are C, A, B1, B2. Each destination has a source bit mask.
constexpr Route routes[] = {{{{32, 77}, {32, 45}, {78, 53}, {78, 25}}, {6, 0, 8, 0}, 5, 1},
                            {{{28, 70}, {28, 31}, {81, 70}, {81, 31}}, {2, 0, 8, 0}, 5, 3},
                            {{{20, 68}, {55, 27}, {90, 68}, {55, 68}}, {2, 0, 2, 2}, 13, 1},
                            {{{30, 78}, {30, 56}, {70, 43}, {70, 22}}, {2, 4, 8, 0}, 5, 3},
                            {{{26, 78}, {54, 60}, {80, 43}, {38, 25}}, {2, 12, 8, 0}, 3, 2},
                            {{{28, 70}, {28, 31}, {81, 70}, {81, 31}}, {10, 0, 10, 0}, 5, 1},
                            {{{40, 70}, {16, 34}, {93, 70}, {69, 34}}, {2, 0, 8, 0}, 15, 1},
                            {{{22, 70}, {22, 31}, {90, 50}, {56, 50}}, {2, 0, 0, 0}, 13, 2}};
// The first engine's. Its projects still play on it.
constexpr Route firstRoutes[] = {{{{55, 78}, {55, 59}, {55, 42}, {55, 24}}, {2, 4, 8, 0}, 1},
                            {{{55, 75}, {55, 50}, {30, 23}, {81, 23}}, {2, 12, 0, 0}, 1},
                            {{{55, 75}, {28, 48}, {82, 48}, {82, 22}}, {6, 0, 8, 0}, 1},
                            {{{28, 70}, {28, 31}, {81, 70}, {81, 31}}, {2, 0, 8, 0}, 5},
                            {{{20, 68}, {55, 68}, {90, 68}, {55, 27}}, {8, 8, 8, 0}, 7},
                            {{{20, 69}, {55, 69}, {90, 69}, {90, 29}}, {0, 0, 8, 0}, 7},
                            {{{55, 72}, {20, 26}, {55, 26}, {90, 26}}, {14, 0, 0, 0}, 1},
                            {{{18, 54}, {45, 54}, {72, 54}, {98, 54}}, {0, 0, 0, 0}, 15}};
void algorithm(Raster &r, int choice, bool first) {
    auto &route = (first ? firstRoutes : routes)[choice];
    r.text(6, 3, "ALGORITHM", muted);
    char num[] = "01";
    num[1] += choice;
    r.text(96, 3, num, orchid);
    constexpr const char *labels[] = {"C", "A", "B1", "B2"};
    for (int to = 0; to < 4; ++to) {
        auto b = route.nodes[to];
        for (int from = 0; from < 4; ++from)
            if (route.inputs[to] & (1u << from)) {
                auto a = route.nodes[from];
                r.line(a.x, a.y + 6, b.x, b.y - 9, orchid);
                r.line(b.x - 2, b.y - 10, b.x, b.y - 8, orchid);
                r.line(b.x + 2, b.y - 10, b.x, b.y - 8, orchid);
            }
        if (route.carriers & (1u << to)) {
            r.line(b.x, b.y + 6, b.x, 89, cyan);
            r.line(b.x, 89, 55, 89, cyan);
        }
    }
    r.line(55, 89, 55, 94, cyan);
    r.dot(54, 93, cyan);
    r.dot(56, 93, cyan);
    auto fb = route.nodes[route.feedback];
    r.line(fb.x + 10, fb.y + 3, fb.x + 15, fb.y + 3, orchid);
    r.line(fb.x + 15, fb.y + 3, fb.x + 15, fb.y - 7, orchid);
    r.line(fb.x + 15, fb.y - 7, fb.x + 6, fb.y - 7, orchid);
    r.dot(fb.x + 6, fb.y - 6, orchid);
    for (int i = 0; i < 4; ++i) {
        auto p = route.nodes[i];
        bool carrier = route.carriers & (1u << i);
        r.box(p.x - 10, p.y - 6, 21, 13, carrier ? 0xff294048 : card);
        r.frame(p.x - 10, p.y - 6, 21, 13, carrier ? cyan : rule);
        r.text(p.x - textWidth(labels[i], 2) / 2, p.y - 4, labels[i], carrier ? paper : valueInk);
    }
}
void axes(Raster &r) {
    for (int y = 28; y < 90; y += 16)
        for (int x = 9; x <= 108; x += 8)
            r.dot(x, y, rule);
    r.box(7, 87, 104, 1, rule);
    for (int x = 7; x < 111; x += 16)
        r.box(x, 86, 1, 3, muted);
}
template <class F> void curve(Raster &r, F sample, Ink color, int span = 61) {
#if MACHINE_SP16
    if (r.pitch2x) {
        // Evaluate the response at every display column before rounding its
        // height. Steep sections and discontinuous waves keep a connected line.
        int last = 0;
        for (int i = 0; i < 204; ++i) {
            int y = 174 * 256 - position(sample(i / 203.f), 512 * span);
            int lo = std::min(i ? last : y, y), hi = std::max(last, y) + 512;
            for (int j = lo / 256; j * 256 < hi; ++j) {
                const int x = 14 + i;
                if (j < 2 * r.firstRow || j >= r.h * 2 || x < 2 * r.left || x >= 2 * r.right)
                    continue;
                const int coverage = std::min(hi, (j + 1) * 256) - std::max(lo, j * 256);
                Ink &pixel = r.buf[j * r.pitch2x + x];
                pixel = coverage == 256 ? color : mix(pixel, color, coverage);
            }
            last = y;
        }
        return;
    }
#endif
    int prev = 0;
    for (int i = 0; i < 102; ++i) {
        int y = 87 - position(sample(i / 101.f), span);
        if (i)
            r.line(6 + i, prev, 7 + i, y, color);
        prev = y;
    }
}
float wave(int mode, float t) {
    float x = t - std::floor(t);
    switch (mode) {
    case 0:
        return 1.f - 4.f * std::abs(x - 0.5f);
    case 1:
        return 2 * x - 1;
    case 2:
        return x < 0.5f ? 1.f : -1.f;
    case 3: {
        constexpr float hold[] = {.72f, -.4f, .2f, .93f, -.86f, .42f, -.2f, .63f};
        return hold[int(t * 3) % 8];
    }
    default:
        return std::sin(t * 6.2831853f);
    }
}
void drumLegend(Raster &r, const char *label) {
    r.text(5, 2, label, valueInk);
    int end = 9 + textWidth(label, 16);
    r.box(end, 7, 111 - end, 1, rule);
}

template <class Sample> void traceLane(Raster &r, int baseline, const char *label, Ink ink, Sample sample) {
    r.text(5, baseline - 20, label, muted);
    r.box(5, baseline, 104, 1, rule);
    int previous = baseline;
    for (int x = 0; x < 103; ++x) {
        int y = baseline - int(std::lround(sample(x) * 12));
        if (x)
            r.line(4 + x, previous, 5 + x, y, ink);
        previous = y;
    }
}

float diagramDecay(int x, float decay) { return std::exp(-x / (6.f + 52.f * decay)); }

void snare(Raster &r, const float *data) {
    drumLegend(r, "DECAY SHAPES");
    for (int layer = 0; layer < 2; ++layer) {
        bool noise = layer == 1;
        int mid = noise ? 79 : 40;
        r.text(5, mid - 23, noise ? "NOISE" : "BODY", muted);
        r.box(5, mid, 104, 1, rule);
        int previous = mid;
        for (int x = 0; x < 103; ++x) {
            float sample;
            if (noise) {
                // A fixed trace makes changes in noise decay readable between hits.
                uint32_t bits = (uint32_t(x) + 47) * 2654435761u;
                bits ^= bits >> 16;
                bits *= 2246822519u;
                sample = int(bits >> 24) / 127.5f - 1.f;
            } else {
                sample = std::sin(x * (.65f + .5f * data[0]));
            }
            int envelope = int(std::lround(12 * diagramDecay(x, data[1 + layer])));
            int y = mid - int(std::lround(sample * envelope));
            if (envelope && x % 2 == 0)
                r.box(5 + x, mid - envelope, 1, 2 * envelope + 1, noise ? 0xff462744 : 0xff234048);
            if (x)
                r.line(4 + x, previous, 5 + x, y, noise ? orchid : cyan);
            previous = y;
        }
    }
}

void drumDiagram(Raster &r, Kind kind, const float *data) {
    r.box(0, 0, r.w, r.h, panel);
    switch (kind) {
    case Kind::Sd:
        snare(r, data);
        break;
    case Kind::Bd:
    case Kind::Efm: {
        bool bass = kind == Kind::Bd;
        drumLegend(r, bass ? "PITCH SWEEP" : "FM ENVELOPES");
        traceLane(r, 42, "PITCH", orchid,
                  [&](int x) { return (.45 + .7 * data[bass ? 2 : 6]) * diagramDecay(x, data[3]); });
        traceLane(r, 81, bass ? "AMP" : "INDEX", cyan, [&](int x) {
            return diagramDecay(x, data[bass ? 1 : 4]) * (bass ? 1. : .3 + .7 * data[2]);
        });
        break;
    }
    case Kind::Cp: {
        drumLegend(r, "NOISE BURSTS");
        int bursts = 1 + position(data[0], 7);
        for (int i = 0; i < bursts; ++i)
            r.box(6 + i * (5 + position(data[1], 7)), 27, 2, 8, orchid);
        traceLane(r, 77, "ENVELOPE", cyan, [&](int x) {
            float phase = x / (6.f + 8.f * data[1]);
            return phase < bursts ? std::exp(-std::fmod(phase, 1.f) * (2 + 6 * (1 - data[2]))) : 0.;
        });
        break;
    }
    case Kind::Hh:
    case Kind::CyCb: {
        drumLegend(r, kind == Kind::Hh ? "METAL BANK" : "METAL VOICE");
        bool bell = kind == Kind::CyCb && data[0] >= .5f;
        int oscillators = bell ? 2 : 6;
        r.text(5, 21, bell ? "TWO SQUARES" : "OSCILLATORS", muted);
        r.box(5, 64, 104, 1, rule);
        for (int i = 0; i < oscillators; ++i) {
            int x = 11 + i * 90 / oscillators + position(data[1], 8);
            int height = 11 + (i * 17) % 31;
            r.box(x, 64 - height, 3, height, orchid);
            r.box(x, 64 - height, 5, 2, cyan);
        }
        r.text(5, 77, "DECAY", muted);
        r.box(49, 81, 59, 2, rule);
        r.box(49, 81, 1 + position(data[2], 58), 2, cyan);
        break;
    }
    case Kind::Gnd: {
        drumLegend(r, "SOURCE SHAPE");
        int mode = position(data[0], 2);
        constexpr const char *sources[] = {"SINE", "NOISE", "IMPULSE"};
        traceLane(r, 58, sources[mode], cyan, [=](int x) {
            if (mode == 0)
                return std::sin(x * .18);
            if (mode == 1)
                return std::sin(x * 4.9) * .6 + std::sin(x * 2.1) * .4;
            return x == 7 ? 1. : 0.;
        });
        break;
    }
    default:
        break;
    }
}
}
void context(Raster &r, const Model &m, Group group) {
    r.box(0, 0, r.w, r.h, panel);
    r.box(4, 13, 106, 1, violet);
    for (int y = 18; y < r.h - 2; y += 3)
        for (int x = 0; x < r.w; x += 4) {
            int edge = r.w - 13 - (y - 18) / 4;
            if (x >= edge)
                r.dot(x + ((y / 3) & 1), y, halftoneInk);
        }
    Patch p(m);
    if (group == Group::Filter) {
        int mode = position(p.get(Role::FilterType), 2);
        constexpr const char *types[] = {"LP", "HP", "BP"};
        r.text(6, 3, "FILTER", muted);
        r.text(95, 3, types[mode], orchid);
        axes(r);
        float cutoff = .05f + .90f * p.get(Role::FilterFreq), res = p.get(Role::FilterReso);
        curve(
            r,
            [&](float x) {
                float d = (x - cutoff) * 8, low = .5f - d / (2 * (1 + std::abs(d)));
                float peak = 1.f / (1.f + d * d * 6);
                return .08f + (mode == 2 ? (.52f + .32f * res) * peak
                                         : .70f * (mode == 0 ? low : 1 - low) + res * .34f * peak);
            },
            cyan);
    } else if (group == Group::FmEnv) {
        r.text(6, 3, "MOD ENV", muted);
        for (int op = 0; op < 2; ++op) {
            auto *v = p.env[op];
            int y = 48 + op * 39;
            Ink ink = op ? orchid : cyan;
            r.text(6, y - 20, op ? "B" : "A", ink);
            r.box(19, y, 91, 1, rule);
            const bool gate = v[4] >= .5f && p.data[9] >= .5f;
            const int span = gate ? 29 : 38;
            const int attack = 21 + position(v[0], span), hold = attack + (gate ? 18 : 0);
            const int decay = hold + 2 + position(v[1], span);
            int peak = y - position(v[3], 27), sustain = y - position(v[3] * v[2], 27);
            r.line(19, y, attack, peak, ink);
            if (gate)
                r.line(attack, peak, hold, peak, ink);
            r.line(hold, peak, decay, sustain, ink);
            r.line(decay, sustain, 110, sustain, ink);
            r.box(attack - 1, peak - 1, 3, 3, paper);
        }
    } else if (group == Group::Amp) {
        r.text(6, 3, "ENVELOPE", muted);
        axes(r);
        float a = 2 + 28 * p.get(Role::AmpAttack), h = 2 + 28 * p.get(Role::AmpHold),
              d = 2 + 28 * p.get(Role::AmpDecay), rel = 2 + 28 * p.get(Role::AmpRelease);
        float scale = std::min(1.f, 98 / (a + h + d + rel));
        int x = 8;
        Point nodes[] = {{x, 83},
                         {x += int(a * scale), 28},
                         {x += int(h * scale), 28},
                         {x += int(d * scale), p.infiniteDecay ? 28 : 64},
                         {x += int(rel * scale), 83}};
        for (int i = 1; i < 5; ++i)
            r.line(nodes[i - 1].x, nodes[i - 1].y, nodes[i].x, nodes[i].y, cyan);
        for (auto pt : nodes)
            r.box(pt.x - 1, pt.y - 1, 3, 3, orchid);
    } else if (group == Group::Lfo) {
        const int mode = position(p.get(Role::LfoWave), 4);
        constexpr const char *waves[] = {"TRI", "SAW", "SQR", "S+H", "SINE"};
        r.text(6, 3, "LFO", muted);
        r.text(111 - textWidth(waves[mode], 4), 3, waves[mode], orchid);
        axes(r);
        float speed = .5f + 4.5f * p.get(Role::LfoSpeed), depth = p.get(Role::LfoDepth) * 2 - 1;
        curve(r, [&](float x) { return .5f + .46f * depth * wave(mode, x * speed); }, cyan);
    } else {
        int id = machineId(m);
        if (id == 8)
            id = slotKind(m.kitMachines[slotId(m)]);
        if (id == 0) {
            algorithm(r, position(p.data[0], 7), p.data[9] < .5f);
            return;
        }
        if (id >= int(Kind::Terrain)) {
            voices::panel(r, id, p.data, m);
            return;
        }
        drumDiagram(r, Kind(id), p.data);
    }
}
}
