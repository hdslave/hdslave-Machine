// Copyright (C) 2026 hdslave
// SP-16 panel, included in machine.cpp's private namespace after the shared row builder.
namespace touch
{
using namespace sp16;
using ui::Group;
using ui::Role;
using ui::Row;
using ui::draw::Raster;
using ui::draw::Ink;
constexpr auto none = CLAP_INVALID_ID;
constexpr int kitPages = 7, mixPages = kitPages + 2 * kitSlots;
constexpr uint32_t kickPages = mixPages + kitSlots, tailPage = kickPages + 2, dropPage = tailPage + 1, chorusPage = dropPage + 1, pages = chorusPage + 1;
constexpr uint32_t tailControls[] = { ParamId::fmAir, ParamId::fmReleaseMix, ParamId::fmWidth, ParamId::fmFocus, ParamId::ampRelease, ParamId::volume };
constexpr const char* tabName[] = {"VOICE", "FM ENV", "MIX", "FILTER", "AMP", "LFO"};

Plugin& get (const void* plugin) { return of (static_cast<const clap_plugin*> (plugin)); }
uint32_t pageCount (const clap_plugin*) { return pages; }
bool pageInfo (const clap_plugin*, uint32_t n, clap_remote_controls_page* page)
{
    if (!page || n >= pages) return false;
    using namespace ParamId;
    *page = {};
    page->page_id = n;
    auto& ids = page->param_ids;
    std::fill (std::begin (ids), std::end (ids), none);
    std::snprintf (page->section_name, sizeof (page->section_name), "%s", n < kitPages || n >= tailPage ? "Machine" : "Kit");
    if (n < kitPages)
    {
        constexpr const char* names[] = {"Voice A-F", "Voice G-J", "FM Env A", "FM Env B", "Filter", "Amp", "LFO"};
        std::snprintf (page->page_name, sizeof (page->page_name), "%s", names[n]);
        if (n <= 1)
        {
            for (unsigned i = 0; i < (n ? 4u : 6u); ++i) ids[i] = dataId (n * 6 + i);
            if (n) ids[4] = fmB1Phase, ids[5] = fmWidth;
        }
        else if (n <= 3)
        {
            for (unsigned i = 0; i < 4; ++i) ids[i] = fmAAttack + (n - 2) * 4 + i;
            ids[4] = fmAMode + (n - 2);
            ids[5] = n == 2 ? fmReleaseMix : fmFocus;
        }
        else
        {
            for (unsigned i = 0; i < (n == 6 ? 4u : 6u); ++i)
                ids[i] = (n == 4 ? filterFreq : n == 5 ? ampAttack : lfoSpeed) + i;
            if (n == 6) ids[4] = fmMixSweep, ids[5] = fmSweepTime;
        }
    }
    else if (n < mixPages)
    {
        const unsigned slot = (n - kitPages) / 2, bank = (n - kitPages) % 2;
        std::snprintf (page->page_name, sizeof (page->page_name), "Slot %u %s", slot + 1, bank ? "G-J" : "A-F");
        for (unsigned i = 0; i < (bank ? 4u : 6u); ++i) ids[i] = kitDataId (slot, bank * 6 + i);
        if (bank) ids[4] = kitId (slot, kitLevel), ids[5] = kitId (slot, kitPan);
    }
    else if (n == chorusPage)
    {
        std::snprintf (page->page_name, sizeof (page->page_name), "FM Motion");
        ids[0] = fmAOffset, ids[1] = fmChorus, ids[2] = fmChorusRate, ids[3] = fmChorusDepth;
        ids[4] = fmDrop, ids[5] = fmDropTime;
    }
    else if (n == dropPage)
    {
        std::snprintf (page->page_name, sizeof (page->page_name), "FM Pitch");
        ids[0] = fmDrop, ids[1] = fmDropTime, ids[2] = fmMixSweep, ids[3] = fmSweepTime, ids[4] = lfoSpeed, ids[5] = lfoDepth;
    }
    else if (n == tailPage)
    {
        std::snprintf (page->page_name, sizeof (page->page_name), "FM Tail");
        std::copy (std::begin (tailControls), std::end (tailControls), ids);
    }
    else if (n >= kickPages) // RESO KICK's ENGINE, its eleventh Data: the slots', then the machine's own
    {
        const bool last = n > kickPages;
        std::snprintf (page->page_name, sizeof (page->page_name), "Kick engine %s", last ? "7-8" : "1-6");
        for (unsigned i = 0; i < (last ? 2u : 6u); ++i) ids[i] = kitDataId (i + (last ? 6 : 0), 10);
        if (last) ids[2] = dataK, ids[3] = ParamId::machine, ids[4] = filterFreq, ids[5] = volume;
    }
    else
    {
        const unsigned slot = n - mixPages;
        std::snprintf (page->page_name, sizeof (page->page_name), "Mix %u", slot + 1);
        ids[0] = kitId (slot, kitLevel);
        ids[1] = kitId (slot, kitPan);
        ids[2] = kitId (slot, kitMachine);
        ids[3] = filterFreq;
        ids[4] = ampDrive;
        ids[5] = volume;
    }
    return true;
}

uint32_t firstPage (const Plugin& p)
{
    switch (p.panel.tab)
    {
        case Tab::Env: return 2;
        case Tab::Filter: return 4;
        case Tab::Amp: return 5;
        case Tab::Lfo: return 6;
        case Tab::Mix: return mixPages + p.slotPicked;
        default: return p.panel.kind == kit ? kitPages + p.slotPicked * 2 : 0;
    }
}

// Keep the Kit and Kick page IDs fixed. FM Tail follows them.
uint32_t bankPage (const Plugin& p, int bank)
{
    if (bank && p.panel.tab == Tab::Amp) return tailPage;
    if (bank && p.panel.tab == Tab::Lfo) return bank == 2 ? chorusPage : dropPage;
    return firstPage (p) + bank;
}

void suggest (Plugin& p, uint32_t page, bool force = false)
{
    auto& a = p.panel;
    if (!force && a.page == page) return;
    a.page = page;
    a.invalid = true;
    if (a.remote && a.remote->suggest_page && a.open.load (std::memory_order_relaxed))
        a.remote->suggest_page (p.host, page);
}

int tabCount (const Panel& a) { return a.kind == fmTone || a.kind == kit ? 5 : 4; }
Tab tabAt (const Panel& a, int i)
{
    if (!i) return Tab::Voice;
    if (i == 1 && tabCount (a) == 5) return a.kind == kit ? Tab::Mix : Tab::Env;
    return Tab (int (Tab::Lfo) - (tabCount (a) - 1 - i));
}

Group group (Tab t)
{
    switch (t)
    {
        case Tab::Filter: return Group::Filter;
        case Tab::Amp: return Group::Amp;
        case Tab::Lfo: return Group::Lfo;
        case Tab::Env: return Group::FmEnv;
        default: return Group::Machine;
    }
}

// Read one model for layout, hit testing, encoder mapping and painting. The kit
// stays on the tapped slot, independently of which sequence hits are sounding.
struct Fields
{
    const Row* rows[12] {};
    int n = 0;
    explicit Fields (const Plugin& p)
    {
        for (int i = 0; i < p.model.rowCount; ++i)
        {
            const Row& r = p.model.rows[i];
            if (p.panel.tab == Tab::Voice ? (r.role == Role::Data || r.role == Role::FmPhase || r.role == Role::FmWidth)
                                          : p.panel.tab != Tab::Mix && r.group == group (p.panel.tab))
                rows[n++] = &r;
        }
        // Bring the three related controls beside Air on FM's amp page.
        // The last two encoders reuse the visible Release and Volume.
        if (p.panel.tab == Tab::Amp && n == 7 && rows[6]->id == ParamId::fmAir)
            for (int k = 1; k < 4; ++k)
                for (int i = 0; i < p.model.rowCount; ++i)
                    if (p.model.rows[i].id == tailControls[k]) rows[n++] = &p.model.rows[i];
    }
    int lines() const { return (n + 1) / 2; }
    // Where row `i` is on the knob pages: a machine that skips Data has fewer rows than places.
    int place (Tab tab, int i) const
    {
        if (tab == Tab::Voice) return rows[i]->role == Role::Data ? rows[i]->data : i;
        // The mode selectors share a touchscreen row. Each belongs
        // on encoder 5 of its own four-control envelope bank.
        if (tab == Tab::Env)
        {
            if (rows[i]->role == Role::FmReleaseMix) return 5;
            if (rows[i]->role == Role::FmFocus) return 11;
            return rows[i]->data * 6 + (rows[i]->role == Role::FmMode ? 4 : i % 4);
        }
        return i;
    }
    int bankAt (Tab tab, int i) const { return tab == Tab::Lfo && i >= 8 ? 2 : place (tab, i) >= 6; }
    // Its knob on that page, or -2: RESO KICK's ENGINE, an eleventh, is for the touch and the encoder alone.
    int knobAt (Tab tab, int i) const
    {
        if (tab == Tab::Lfo && i >= 8) return i - 8;
        const int at = place (tab, i);
        return tab == Tab::Voice && at >= 10 && rows[i]->role == Role::Data ? -2 : at - bankAt (tab, i) * 6;
    }
};

void chooseTab (Plugin& p, Tab tab, bool toggle)
{
    auto& a = p.panel;
    endDrag (p);
    a.tab = tab;
    a.menu = Menu::None;
    const Fields f (p);
    const unsigned base = firstPage (p);
    const int last = f.n ? f.bankAt (tab, f.n - 1) : 0;
    const int bank = toggle && last && a.page == base ? 1 : toggle && last == 2 && a.page == dropPage ? 2 : 0;
    int first = 0;
    while (first < f.n && f.bankAt (tab, first) < bank) ++first;
    a.focus = !f.n ? kitId (p.slotPicked, ParamId::kitLevel) : f.rows[first]->id;
    suggest (p, bankPage (p, bank), true);
}

void sync (Plugin& p)
{
    fillModel (p);
    auto& a = p.panel;
    const int k = p.model.machine;
    const int voice = k == kit ? p.model.kitMachines[p.slotPicked] : k;
    if (a.kind != k || a.voice != voice)
    {
        const bool changed = a.kind != k;
        a.kind = k;
        a.voice = voice;
        chooseTab (p, changed ? Tab::Voice : a.tab, false);
    }
}

const Row* selectedRow (const Plugin& p)
{
    for (int i = 0; i < p.model.rowCount; ++i)
        if (p.model.rows[i].id == p.panel.focus) return &p.model.rows[i];
    return nullptr;
}

struct Grid
{
    int n, cols, rows;
    explicit Grid (const Plugin& p)
    {
        auto type = p.panel.menu;
        n = type == Menu::Choices ? selectedRow (p)->steps : type == Menu::Slots ? int (slotKindCount) : int (kindCount);
        cols = type != Menu::Choices ? 6 : n <= 5 ? n : n == 6 ? 3 : n <= 16 ? 4 : 6;
        rows = (n + cols - 1) / cols;
    }
};

void menu (Plugin& p, Menu m)
{
    auto& a = p.panel;
    endDrag (p);
    a.menu = m;
    a.cursor = m == Menu::Slots ? slotIndexOf (a.voice) : a.kind;
    if (m == Menu::Choices)
    {
        auto* r = selectedRow (p);
        a.cursor = ui::draw::position (r->value, r->steps - 1);
    }
    a.invalid = true;
}
void pick (Plugin& p, int i)
{
    auto& a = p.panel;
    if (a.menu == Menu::Choices)
    {
        const auto& q = paramAt (paramIndex (a.focus));
        const float v = float (i) / (selectedRow (p)->steps - 1);
        editPanel (p, a.focus, q.min + v * (q.max - q.min), false);
        menu (p, Menu::None);
        return;
    }
    const auto id = a.menu == Menu::Slots ? kitId (p.slotPicked, ParamId::kitMachine) : ParamId::machine;
    editPanel (p, id, float (i), false);
    menu (p, Menu::None);
    sync (p);
    chooseTab (p, Tab::Voice, false);
}

void selectSlot (Plugin& p, int slot)
{
    p.slotPicked = slot;
    sync (p);
    chooseTab (p, p.panel.tab, false);
}

void focus (Plugin& p, uint32_t id)
{
    auto& a = p.panel;
    if (a.focus == id) return;
    a.focus = id;
    a.invalid = true;
    Fields f (p);
    for (int i = 0; i < f.n; ++i)
        if (f.rows[i]->id == id) suggest (p, bankPage (p, f.bankAt (a.tab, i)));
}

int steps (const Plugin& p, uint32_t id)
{
    for (int i = 0; i < p.model.rowCount; ++i)
        if (p.model.rows[i].id == id) return p.model.rows[i].steps;
    return 0;
}
float fraction (const Plugin& p, uint32_t id)
{
    const auto& q = paramAt (paramIndex (id));
    return (valueOf (p, id) - q.min) / (q.max - q.min);
}
void change (Plugin& p, uint32_t id, float v, bool held)
{
    const auto& q = paramAt (paramIndex (id));
    const int last = steps (p, id) - 1;
    v = ui::draw::unit (v);
    if (last > 0) v = std::round (v * last) / last;
    editPanel (p, id, q.min + v * (q.max - q.min), held);
}

bool turn (const void* plugin, int32_t delta)
{
    auto& p = get (plugin);
    auto& a = p.panel;
    sync (p);
    if (a.menu != Menu::None)
    {
        const int n = Grid (p).n;
        a.cursor = (a.cursor + delta % n + n) % n;
        a.invalid = true;
    }
    else if (a.drag[0] == none)
    {
        const int count = steps (p, a.focus);
        // A single tick must be fine enough to set slow beating between operators.
        const int ticks = count > 1 ? count - 1 : a.focus == ParamId::fmAOffset ? 1000 : 200;
        change (p, a.focus, fraction (p, a.focus) + float (delta) / ticks, false);
    }
    return true;
}

bool push (const void* plugin)
{
    auto& p = get (plugin);
    sync (p);
    if (p.panel.menu != Menu::None) pick (p, p.panel.cursor);
    else menu (p, Menu::Machines);
    return true;
}

struct Rect { int x, y, w, h; };
Rect tile (int x, int y, int w, int h, int columns, int rows, int i)
{
    const int col = i % columns, line = i / columns;
    const int l = col * w / columns, t = line * h / rows;
    return {x + l, y + t, (col + 1) * w / columns - l, (line + 1) * h / rows - t};
}
Rect fieldRect (const Fields& f, int i)
{
    Rect b = tile (side, top, width - side, height - top, 2, f.lines(), i);
    if (i + 1 == f.n && (f.n & 1)) b.w *= 2;
    return b;
}
int cell (int pos, int length, int count) { return ((pos + 1) * count - 1) / length; }

// A touch at `x` on the focused row's value opens its list. On its name it only focuses the row.
bool onList (const Plugin& p, int x)
{
    const Row* row = selectedRow (p);
    if (p.panel.drag[1] != none || !row || row->steps <= 1 || row->steps > 24) return false;
    const Fields f (p);
    for (int i = 0; i < f.n; ++i)
        if (f.rows[i] == row)
        {
            const Rect b = fieldRect (f, i);
            return x >= b.x + b.w - 127;
        }
    return false;
}

bool input (const void* plugin, int32_t phase, int32_t x, int32_t y)
{
    auto& p = get (plugin);
    auto& a = p.panel;
    if (!a.open.load() || phase < 0 || phase > 2) return false;
    sync (p);
    if (phase == SIXTEEN_TOUCH_DOWN && (x < 0 || x >= a.w || y < 0 || y >= a.h)) return false;
    x = int (int64_t (std::clamp (x, -a.w, a.w * 2)) * width / a.w);
    y = int (int64_t (std::clamp (y, -a.h, a.h * 2)) * height / a.h);
    if (phase == SIXTEEN_TOUCH_DOWN)
    {
        endDrag (p);
        if (a.menu != Menu::None)
        {
            if (y < top) menu (p, Menu::None);
            else
            {
                const Grid grid (p);
                int i = cell (x, width, grid.cols) + grid.cols * cell (y - top, height - top, grid.rows);
                if (i < grid.n) pick (p, i);
            }
            return true;
        }
        if (y < top)
        {
            if (x < side) menu (p, Menu::Machines);
            else
            {
                auto t = tabAt (a, cell (x - side, width - side, tabCount (a)));
                chooseTab (p, t, t == a.tab);
            }
            return true;
        }
        if (x < side)
        {
            if (a.kind == kit && (a.tab == Tab::Voice || a.tab == Tab::Mix))
            {
                if (y >= height - 46) menu (p, Menu::Slots);
                else selectSlot (p, cell (x, side, 2) + 2 * cell (y - top, height - top - 46, 4));
                return true;
            }
            // The plot doubles as a relative two-axis control. A tap alone is harmless.
            if (y >= top + 194) return false;
            if (a.tab == Tab::Voice)
            {
                const int first = (a.kind == fmTone ? 6 : a.kind == terrain ? 1 : 0);
                a.drag[0] = dataId (first);
                a.drag[1] = dataId (first + 1);
            }
            else
            {
                Fields f (p);
                a.drag[0] = f.rows[0]->id;
                a.drag[1] = f.rows[a.tab == Tab::Amp ? 3 : 1]->id;
            }
        }
        else if (a.tab == Tab::Mix)
        {
            const int slot = cell (x - side, width - side, 8);
            selectSlot (p, slot);
            a.drag[0] = kitId (slot, y >= height - 63 ? ParamId::kitPan : ParamId::kitLevel);
        }
        else
        {
            Fields f (p);
            const int i = cell (y - top, height - top, f.lines()) * 2 + cell (x - side, width - side, 2);
            a.drag[0] = f.rows[std::min (i, f.n - 1)]->id;
        }
        if (a.drag[1] != none) a.invalid = true;
        focus (p, a.drag[0]);
        for (int i = 0; i < 2; ++i)
            if (a.drag[i] != none) a.start[i] = fraction (p, a.drag[i]);
        a.x = x;
        a.y = y;
        a.moved = false;
        if (a.drag[1] != none) holdBoth (p);
        return true;
    }
    if (a.drag[0] == none) return false;
    int dx = x - a.x, dy = a.y - y;
    if (!a.moved)
    {
        // A finger drifts while it taps. A tap that opens a list may move this far, and a drag from
        // there starts where it got to. Everything else follows the finger at once.
        const bool list = onList (p, a.x);
        if (std::max (std::abs (dx), std::abs (dy)) >= (list ? 25 : 4))
        {
            a.moved = true;
            a.horizontal = std::abs (dx) >= std::abs (dy);
            if (list) a.x = x, a.y = y, dx = dy = 0;
        }
    }
    if (a.moved)
    {
        if (a.drag[1] != none)
        {
            change (p, a.drag[0], a.start[0] + dx / 196.f, true);
            change (p, a.drag[1], a.start[1] + dy / 160.f, true);
        }
        else
        {
            const float distance = a.horizontal ? dx / 215.f : dy / 150.f;
            change (p, a.drag[0], a.start[0] + distance, true);
        }
    }
    if (phase == SIXTEEN_TOUCH_UP)
    {
        const bool choices = !a.moved && onList (p, a.x);
        if (a.drag[1] != none) a.invalid = true;
        endDrag (p);
        if (choices) menu (p, Menu::Choices);
    }
    return true;
}

#include "sp16_draw.h"

void open (const void* plugin, uint16_t w, uint16_t h)
{
    auto& p = get (plugin);
    auto& a = p.panel;
    a.w = w;
    a.h = h;
    a.invalid = true;
    a.menu = Menu::None;
    if (w != width || h != height) a.scaled.reset (new (std::nothrow) Ink[width * height]);
    a.open.store (true, std::memory_order_release);
    sync (p);
    suggest (p, a.page, true);
    redraw (p);
}
void close (const void* plugin)
{
    auto& p = get (plugin);
    p.panel.open.store (false, std::memory_order_release);
    endDrag (p);
    // A host can recreate its encoders on the default bank while retaining
    // the last suggestion. Restore that baseline, keeping our tab for open().
    auto* remote = p.panel.remote;
    if (p.panel.page != 0 && remote && remote->suggest_page) remote->suggest_page (p.host, 0);
    p.panel.scaled.reset();
}
bool size (const void*, uint16_t* w, uint16_t* h)
{
    *w = width;
    *h = height;
    return true;
}

uint32_t render (const void* plugin, const sixteen_screen_surface_t* surface, bool force, sixteen_screen_rect_t* dirty, uint32_t max)
{
    auto& p = get (plugin);
    auto& a = p.panel;
    if (!dirty || !max || !surface || surface->struct_size < sizeof (*surface) ||
        surface->version != SIXTEEN_SCREEN_VERSION || !surface->pixels || !a.open.load() ||
        surface->width != a.w || surface->height != a.h || surface->stride < a.w) return 0;
    const bool scale = a.w != width || a.h != height;
    if (scale && !a.scaled) return 0;
    Raster r (scale ? a.scaled.get() : surface->pixels, scale ? width : surface->stride, height);
    r.right = width;
    sync (p);
    const auto& m = p.model;
    // Keep the check on the live value even if automation moves it under the cursor.
    const Row* choice = a.menu == Menu::Choices ? selectedRow (p) : nullptr;
    // ALGO's list draws ENGINE's routes, so on that one's too.
    auto moved = [&] (const Row& row) { return row.value != a.shown.rows[&row - m.rows].value; };
    const bool stale = choice && (moved (*choice) || (a.kind == fmTone && std::any_of (m.rows, m.rows + m.rowCount, [&] (const Row& row) { return row.id == ParamId::dataJ && moved (row); })));
    const bool full = force || a.invalid || stale;
    if (choice && full) a.shown = m;
    a.invalid = false;
    if (a.menu != Menu::None && !full) return 0;
    unsigned count = 0;
    auto mark = [&] (Rect b) {
        if (count < max) dirty[count] = {int16_t (b.x), int16_t (b.y), uint16_t (b.w), uint16_t (b.h)};
        ++count;
    };
    if (full)
    {
        r.box (0, 0, width, height, night);
        if (a.menu != Menu::None) browser (r, p);
        else header (r, p, Fields (p));
    }
    if (a.menu == Menu::None)
    {
        auto& prev = a.shown;
        const bool voices = std::memcmp (prev.voices, m.voices, sizeof m.voices) != 0;
        const bool trace = std::memcmp (prev.scope, m.scope, sizeof m.scope) != 0;
        bool diagram = full;
        if (a.tab == Tab::Mix)
        {
            bool changed = full;
            for (int i = 0; i < 16; ++i)
            {
                float v = valueOf (p, kitId (i % 8, i < 8 ? ParamId::kitLevel : ParamId::kitPan));
                changed |= a.mix[i] != v;
                a.mix[i] = v;
            }
            if (changed)
            {
                mixer (r, p);
                mark ({side, top, width - side, height - top});
            }
        }
        else
        {
            const Fields f (p);
            for (int i = 0; i < f.n; ++i)
            {
                const Row& row = *f.rows[i];
                const Row& old = prev.rows[f.rows[i] - m.rows];
                // ENGINE changes how another row reads without moving it: its name and text count too.
                if (!full && old.id == row.id && old.value == row.value && !std::strcmp (old.name, row.name) && !std::strcmp (old.text, row.text)) continue;
                Rect b = fieldRect (f, i);
                const int bank = f.bankAt (a.tab, i);
                int knob = a.page == bankPage (p, bank) ? f.knobAt (a.tab, i) : -1;
                if (a.page == tailPage && row.id == ParamId::ampRelease) knob = 4;
                if (a.page == tailPage && row.id == ParamId::volume) knob = 5;
                if (a.page == chorusPage && row.id == ParamId::fmDrop) knob = 4;
                if (a.page == chorusPage && row.id == ParamId::fmDropTime) knob = 5;
                if (a.page == dropPage)
                {
                    if (row.id == ParamId::fmMixSweep) knob = 2;
                    if (row.id == ParamId::fmSweepTime) knob = 3;
                    if (row.id == ParamId::lfoSpeed) knob = 4;
                    if (row.id == ParamId::lfoDepth) knob = 5;
                }
                drawField (r, b, row, p, knob);
                mark (b);
                diagram = true;
            }
        }
        if (a.kind == kit && (a.tab == Tab::Voice || a.tab == Tab::Mix))
        {
            if (full || voices || std::memcmp (prev.kitMachines, m.kitMachines, sizeof m.kitMachines))
            {
                slots (r, p);
                mark ({0, top, side, height - top});
            }
        }
        else
        {
            if (diagram || (trace && a.kind == gendy))
            {
                plot (r, p);
                mark ({0, top, side, 194});
            }
            if (full || voices || trace || (diagram && a.drag[1] != none))
            {
                output (r, p);
                mark ({0, top + 196, side, 32});
            }
        }
        prev = m;
    }
    if (!full && !count) return 0;
    if (scale)
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x)
                surface->pixels[y * surface->stride + x] = r.buf[(y * height / a.h) * width + x * width / a.w];
    if (full || scale || count > max)
    {
        dirty[0] = {0, 0, surface->width, surface->height};
        return 1;
    }
    return count;
}

void open1 (const void* plugin) { open (plugin, width, height); }
bool render1 (const void* plugin, const sixteen_screen_surface_v1_t* s, bool full)
{
    if (!s) return false;
    const sixteen_screen_surface_t surface {sizeof (surface), SIXTEEN_SCREEN_VERSION, s->pixels,
                                              s->width, s->height, s->stride, 0, s->now_ms};
    sixteen_screen_rect_t dirty {};
    return render (plugin, &surface, full, &dirty, 1) != 0;
}
bool knobs (const void* plugin, uint32_t* ids, char* name)
{
    auto& p = get (plugin);
    sync (p);
    clap_remote_controls_page page {};
    if (!pageInfo (&p.clap, p.panel.page, &page)) return false;
    std::copy_n (page.param_ids, 6, ids);
    std::snprintf (name, SIXTEEN_SCREEN_V1_TAB_NAME_SIZE, "%.23s", page.page_name);
    return true;
}
} // namespace touch

const clap_plugin_remote_controls remotes {touch::pageCount, touch::pageInfo};
const sixteen_plugin_screen_t screen2 {sizeof (screen2), SIXTEEN_SCREEN_VERSION, touch::size, touch::open, touch::close,
                                       touch::render, touch::input, touch::turn, touch::push};
const sixteen_plugin_screen_v1_t screen1 {touch::open1, touch::close, touch::render1, touch::input, touch::turn, touch::push, touch::knobs};
