// Copyright (C) 2026 hdslave
// Offline asset compiler. Only this tool needs libpng. Run from the repository root.
#include <png.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace
{
using RGB = std::array<uint8_t, 3>;
struct Bitmap
{
    int w, h;
    std::vector<RGB> pixels;
    Bitmap (int w, int h) : w (w), h (h), pixels (w * h) {}
    RGB& at (int x, int y) { return pixels.at (y * w + x); }
};
struct Source
{
    const char* name;
    const char* icon;
    int cell;
    const char* print;
    int strip = 0, count = 1;
};
// Same engine and atlas order as the original small-panel artwork. tools/emblems.py draws fm-wave and phase-bend.
constexpr const char* first = "acoustic-glyphs";
constexpr const char* extra = "extended-acoustic-glyphs";
constexpr Source sources[] = {
    {"fm", "fm-wave", 0, "acid-print-studies", 0, 3},
    {"bd", first, 1, "banner-bd"}, {"sd", first, 2, "banner-sd"}, {"cp", first, 3, "banner-cp"},
    {"hh", first, 4, "banners-metal", 0, 3}, {"cy-cb", first, 5, "banners-metal", 1, 3},
    {"efm", first, 6, "banners-metal", 2, 3}, {"gnd", first, 7, "banner-gnd"}, {"kit", first, 8, "banner-kit"},
    {"terrain", extra, 0, "acid-print-studies", 2, 3}, {"phase", "phase-bend", 0, "acid-print-studies", 1, 3},
    {"vox", extra, 4, "banner-vox"}, {"modal", extra, 3, "banners-resonance", 0, 2},
    {"pluck", "pluck-string", 0, "banner-pluck"}, {"gendy", "gendy-breakpoints", 0, "banner-gendy"},
    {"pulsar", extra, 6, "banner-pulsar"}, {"organ", extra, 7, "banner-organ"},
    {"kick", "kick-pressure", 0, "banners-resonance", 1, 2}
};

Bitmap load (const char* name, int cell, int cols, int rows, bool trim)
{
    const auto path = std::string ("assets/explore/") + name + ".png";
    png_image png {};
    png.version = PNG_IMAGE_VERSION;
    auto fail = [&] { std::fprintf (stderr, "%s: %s\n", path.c_str(), png.message); std::exit (1); };
    if (!png_image_begin_read_from_file (&png, path.c_str())) fail();
    png.format = PNG_FORMAT_RGB;
    Bitmap full (png.width, png.height);
    if (!png_image_finish_read (&png, nullptr, full.pixels.data(), 0, nullptr)) fail();
    png_image_free (&png);
    const int x0 = full.w * (cell % cols) / cols, x1 = full.w * (cell % cols + 1) / cols;
    const int y0 = full.h * (cell / cols) / rows, y1 = full.h * (cell / cols + 1) / rows;
    int l = x0, r = x1, t = y0 + 3, b = y1 - 3;
    if (trim)
    {
        l = x1; r = x0; t = y1; b = y0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
            {
                const auto c = full.at (x, y);
                if (3 * c[0] + 6 * c[1] + c[2] < 295) continue;
                l = std::min (l, x); r = std::max (r, x + 1);
                t = std::min (t, y); b = std::max (b, y + 1);
            }
    }
    if (r <= l || b <= t) fail();
    Bitmap out (r - l, b - t);
    for (int y = 0; y < out.h; ++y)
        std::copy_n (&full.at (l, t + y), out.w, &out.at (0, y));
    return out;
}

// Separable Lanczos reduction. Slightly lift thin highlights before sampling.
// Choosing the final size here avoids resampling in the plug-in.
using Light = std::array<double, 3>;
struct Tap { int pixel; double weight; };
auto kernel (int src, int dst)
{
    const double scale = double (src) / dst;
    std::vector<std::vector<Tap>> result (dst);
    for (int i = 0; i < dst; ++i)
    {
        const double centre = (i + .5) * scale - .5;
        double sum = 0;
        for (int j = std::max (0, int (centre - 3 * scale)); j <= std::min (src - 1, int (centre + 3 * scale)); ++j)
        {
            const double a = (j - centre) * 3.141592653589793 / scale;
            if (std::abs (a) >= 3 * 3.141592653589793) continue;
            const double w = std::abs (a) < 1e-9 ? 1 : 3 * std::sin (a) * std::sin (a / 3) / (a * a);
            result[i].push_back ({j, w});
            sum += w;
        }
        for (auto& tap : result[i]) tap.weight /= sum;
    }
    return result;
}
Bitmap fit (Bitmap& src, int w, int h, bool emblem)
{
    if (emblem)
    {
        const double scale = std::min (double (w) / src.w, double (h) / src.h);
        w = int (std::round (src.w * scale));
        h = int (std::round (src.h * scale));
    }
    const auto kx = kernel (src.w, w), ky = kernel (src.h, h);
    const double gamma = emblem ? 1.55 : 1.24;
    double table[256];
    for (int i = 0; i < 256; ++i) table[i] = std::pow (i / 255., gamma);
    std::vector<Light> tmp (src.h * w);
    for (int y = 0; y < src.h; ++y)
        for (int x = 0; x < w; ++x)
            for (auto tap : kx[x])
            {
                const auto& c = src.at (tap.pixel, y);
                for (int k = 0; k < 3; ++k) tmp[y * w + x][k] += tap.weight * table[c[k]];
            }
    Bitmap dst (w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            Light c {};
            for (auto tap : ky[y])
                for (int k = 0; k < 3; ++k) c[k] += tap.weight * tmp[tap.pixel * w + x][k];
            auto& p = dst.at (x, y);
            for (int k = 0; k < 3; ++k)
                p[k] = uint8_t (std::round (255 * std::pow (std::clamp (c[k], 0., 1.), 1 / gamma)));
            if (emblem && *std::max_element (p.begin(), p.end()) < 16) p = {};
        }
    return dst;
}

// One adaptive 256-colour palette per engine. Reserve pure black for the
// emblem backdrop. The four textures share one array per engine.
using Palette = std::array<RGB, 256>;
int distance (RGB a, RGB b)
{
    int d = 0;
    for (int c = 0; c < 3; ++c) d += (a[c] - b[c]) * (a[c] - b[c]);
    return d;
}
void encode (const Source& s, const std::array<Bitmap, 4>& images)
{
    std::vector<RGB> samples;
    for (const auto& image : images)
        samples.insert (samples.end(), image.pixels.begin(), image.pixels.end());
    Palette palette {};
    std::vector<int> errors (samples.size(), 1 << 20);
    for (int i = 1; i < 256; ++i)
    {
        for (size_t j = 0; j < samples.size(); ++j)
            errors[j] = std::min (errors[j], distance (samples[j], palette[i - 1]));
        palette[i] = samples[std::max_element (errors.begin(), errors.end()) - errors.begin()];
    }
    std::vector<uint8_t> encoded (samples.size());
    for (int pass = 0; pass < 4; ++pass)
    {
        int sums[256][4] {};
        for (size_t j = 0; j < samples.size(); ++j)
        {
            int best = 0, error = 1 << 20;
            for (int i = 0; i < 256; ++i)
            {
                const int d = distance (samples[j], palette[i]);
                if (d < error) best = i, error = d;
            }
            encoded[j] = uint8_t (best);
            for (int k = 0; k < 3; ++k) sums[best][k] += samples[j][k];
            ++sums[best][3];
        }
        if (pass == 3) break;
        for (int i = 1; i < 256; ++i)
            if (const int n = sums[i][3])
                for (int k = 0; k < 3; ++k) palette[i][k] = (sums[i][k] + n / 2) / n;
    }
    std::printf ("    { // %s\n        {", s.name);
    for (size_t j = 0; j < palette.size(); ++j)
    {
        if (j % 8 == 0) std::printf ("\n            ");
        RGB p = palette[j];
        std::printf ("0xff%02x%02x%02x,", p[0], p[1], p[2]);
    }
    std::printf ("\n        },\n        {");
    int offset = 0;
    for (const auto& im : images)
    {
        std::printf ("{%d,%d,%d},", offset, im.w, im.h);
        offset += im.w * im.h;
    }
    std::printf ("},\n        {");
    for (size_t j = 0; j < encoded.size(); ++j)
    {
        if (j % 40 == 0) std::printf ("\n            ");
        std::printf ("%u,", unsigned (encoded[j]));
    }
    std::printf ("\n        }\n    },\n");
}
}
int main()
{
    std::printf ("// Generated from the Machine masters by tools/sp16-art.cpp.\n"
                 "#pragma once\n#include <cstdint>\nnamespace machine::sp16::artwork {\n"
                 "enum Layer { Banner, Header, Machine, Slot };\n"
                 "struct Texture { uint16_t offset; uint8_t w, h; };\n"
                 "struct Design { uint32_t inks[256]; Texture layers[4]; uint8_t pixels[156*52 + 50*38 + 62*36 + 78*54]; };\n"
                 "inline constexpr Design designs[] = {\n");
    for (const auto& s : sources)
    {
        auto icon = load (s.icon, s.cell, s.icon == first ? 3 : s.icon == extra ? 4 : 1,
                         s.icon == first ? 3 : s.icon == extra ? 2 : 1, true);
        auto print = load (s.print, s.strip, 1, s.count, false);
        encode (s, {fit (print, 156, 52, false), fit (icon, 50, 38, true),
                    fit (icon, 62, 36, true), fit (icon, 78, 54, true)});
    }
    std::printf ("};\n}\n");
    return std::ferror (stdout) ? 1 : 0;
}
