"""Draw two engine emblems as masters in assets/explore: fm-wave.png and phase-bend.png.

The other emblems' masters are generated pictures (assets/explore/prompts.md). These two are drawn here in the same
material: a lavender chrome face, a white rim, a cold blue light along the top edges and a violet underside.

Needs numpy and Pillow, on a development machine only. Run from the repository root, then run the two reducers that read
the masters: tools/sp16-art.cpp (SP-16) and tools/ui_preview/art.py (MPC and desktop).

One unit is about one pixel of the SP-16 picker's emblem; the MPC's is half that. Keep gaps at two units or more. Every
shape is original. Draw no logo, lettering or panel of a real product here.
"""
from math import pi, sin
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

S = 16                  # master pixels to a unit
W, H = 72, 50           # one master, in units, its origin in the middle


# --- Shapes: boolean masks -----------------------------------------------------------------------------------------
def draw(paint):
    image = Image.new('1', (W * S, H * S))
    paint(ImageDraw.Draw(image))
    return np.array(image)


def at(p):
    return (p[0] + W / 2) * S, (p[1] + H / 2) * S


def ribbon(centre, width, n=1100):
    """A blade swept along centre(u) for u in 0..1, width(u) units wide."""
    t = np.linspace(0, 1, n)
    c = np.array([centre(u) for u in t], float)
    half = np.array([width(u) for u in t]) / 2
    d = np.gradient(c, axis=0)
    d /= np.maximum(np.hypot(d[:, 0], d[:, 1]), 1e-9)[:, None]
    side = np.stack([-d[:, 1], d[:, 0]], 1) * half[:, None]
    left, right = c + side, c - side

    def paint(pen):
        for i in range(n - 1):
            pen.polygon([at(left[i]), at(left[i+1]), at(right[i+1]), at(right[i])], fill=1)
            r = min(half[i], half[i+1]) * S
            x, y = at(c[i])
            if r > 1:
                pen.ellipse([x - r, y - r, x + r, y + r], fill=1)
    return draw(paint)


# --- The material --------------------------------------------------------------------------------------------------
def rgb(ink):
    return np.array([int(ink[i:i+2], 16) for i in (0, 2, 4)], float)


def blur(a, radius):
    image = Image.fromarray(np.uint8(np.clip(a, 0, 1) * 255))
    return np.array(image.filter(ImageFilter.GaussianBlur(radius)), float) / 255


def smooth(x, a, b):
    x = np.clip((x - a) / (b - a), 0, 1)
    return x * x * (3 - 2 * x)


def depth_in(mask, limit):
    """Each pixel's distance to the nearest one outside the mask, up to limit."""
    g = np.where(mask, 1e6, 0.)
    for y in range(1, len(g)):
        g[y] = np.minimum(g[y], g[y-1] + 1)
    for y in range(len(g) - 2, -1, -1):
        g[y] = np.minimum(g[y], g[y+1] + 1)
    g = np.minimum(g, limit + 1) ** 2
    best = g.copy()
    for k in range(1, limit + 1):
        best[:, k:] = np.minimum(best[:, k:], g[:, :-k] + k * k)
        best[:, :-k] = np.minimum(best[:, :-k], g[:, k:] + k * k)
    return np.minimum(np.sqrt(best), limit)


def run_above(mask):
    """How many pixels of the mask stand on top of each pixel, itself included."""
    out, run = np.zeros(mask.shape), np.zeros(mask.shape[1])
    for y, row in enumerate(mask):
        run = np.where(row, run + 1, 0)
        out[y] = run
    return out


def cast(cell, mask, depth, gap=1.3):
    """Light the silhouette and extrude it downward by up to depth units, less where it is thin. A dark seam of gap
    units keeps it apart from what it crosses."""
    dist = depth_in(mask, 110)
    under = np.zeros_like(mask)
    for d in range(2, int(depth * S) + 1, 2):
        r = d / 1.5
        core = dist > r                         # what a ball of this radius can reach
        if not core.any():
            break
        reach = depth_in(~core, int(r) + 2) <= r
        under[d:] |= reach[:-d]
    under &= ~mask
    cell[depth_in(~(mask | under), int(gap * S) + 1) <= gap * S] = 0

    slope_y, slope_x = np.gradient(blur(mask, 9))
    up = slope_y / (np.hypot(slope_x, slope_y) + 1e-6)              # +1 along a top edge, -1 along a bottom one
    top, foot = run_above(mask), run_above(mask[::-1])[::-1]
    weight = blur(mask, 12) + 1e-3
    sky = np.clip(blur(np.where(mask, top / np.maximum(top + foot, 1), 0), 12) / weight, 0, 1)      # 0 top, 1 bottom
    broad = smooth(blur(np.where(mask, np.minimum(top + foot, 200) / 200, 0), 12) / weight, .1, .55)
    in_ = np.clip(dist - 7, 0, None)
    lit = smooth(up, .2, .8)
    needle = 1 - smooth(blur(depth_in(~(dist > 12), 60) <= 26, 14), 0, .9)
    rim = 5 + 3.6 * smooth(up, -.2, .7)

    face = np.empty(mask.shape + (3,))
    face[:] = rgb('c5b0f0')
    for ink, amount in (
            ('a9a2ec', .75 * broad * (1 - smooth(sky, 0, .55))),    # the sky in the metal, and the floor's light
            ('eadcff', .8 * smooth(sky, .5, 1) * (.35 + .65 * broad)),
            ('8f9ae6', lit * np.exp(-(in_ / 30) ** 1.3)),           # the cold light under a top edge
            ('1f86ea', lit * np.exp(-(in_ / 9) ** 2)),
            ('ffffff', .7 * smooth(-up, -.3, .6) * np.exp(-np.clip(dist - 5, 0, None) / 11)),
            ('f7f1ff', .85 * needle),
            ('ffffff', 1 - smooth(dist, rim - 1.5, rim + 1.5))):
        face += (rgb(ink) - face) * amount[..., None]
    shade = 1 - smooth(depth_in(mask | under, 70), 0, 22)
    low = rgb('7826a6') + (rgb('5c1788') - rgb('7826a6')) * shade[..., None]
    cell[under], cell[mask] = low[under], face[mask]


# --- The emblems ---------------------------------------------------------------------------------------------------
def fm_wave(cell):
    """One cycle in one stroke, heaviest where it moves fastest."""
    cast(cell, ribbon(lambda u: (54 * u - 27, -13.5 * sin(2 * pi * u)), lambda u: 7.2 * max(sin(pi * u), 0) ** .8),
         depth=2.6)


def phase_bend(cell):
    """A straight phase line, and the wave folding over itself where the line is bent."""
    cast(cell, ribbon(lambda u: (54 * u - 27, 18.5 - 37 * u), lambda u: 3.4 * max(sin(pi * u), 0) ** .5), depth=1.5)
    cast(cell, ribbon(lambda u: (50 * u - 25 + 14 * sin(2 * pi * u), -13.5 * sin(2 * pi * u)),
                      lambda u: 10.5 * max(sin(pi * u), 0) ** 1.1), depth=3.2, gap=2)


def main():
    for name, emblem in (('fm-wave', fm_wave), ('phase-bend', phase_bend)):
        cell = np.zeros((H * S, W * S, 3))
        emblem(cell)
        Image.fromarray(np.uint8(np.round(cell))).save(Path('assets/explore') / (name + '.png'), optimize=True)


if __name__ == '__main__':
    main()
