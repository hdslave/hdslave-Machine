// Copyright (C) 2026 hdslave
// Included inside machine.cpp's private namespace. Only the main thread handles touches.
// process and flush share a single consumer, even for a sleeping or inactive instance.
using sp16::Panel;

void initPanel (Plugin& p)
{
    auto& a = p.panel;
    a.host = static_cast<const sixteen_host_screen_t*> (p.host->get_extension (p.host, SIXTEEN_EXT_SCREEN_HOST));
    if (a.host && (a.host->struct_size < sizeof (*a.host) || a.host->version != SIXTEEN_SCREEN_VERSION)) a.host = nullptr;
    a.state = static_cast<const clap_host_state_t*> (p.host->get_extension (p.host, CLAP_EXT_STATE));
    a.remote = static_cast<const clap_host_remote_controls*> (p.host->get_extension (p.host, CLAP_EXT_REMOTE_CONTROLS));
    if (!a.remote)
        a.remote = static_cast<const clap_host_remote_controls*> (p.host->get_extension (p.host, CLAP_EXT_REMOTE_CONTROLS_COMPAT));
    p.hostNames = static_cast<const clap_host_note_name*> (p.host->get_extension (p.host, CLAP_EXT_NOTE_NAME));
}

// KIT names its sixteen pads, each by the slot it plays: pads 9-16 are slots 1-8 again (playKey). The other machines
// follow the note and name none. padNames() is what the names are made of: 0 off KIT, else a mark and the slots' kinds.
uint64_t padNames (const Plugin& p)
{
    uint64_t names = 0;
    if (machineOf (p) == kit)
        for (unsigned slot = 0; slot < kitSlots; ++slot)
            names = names << 7 | 64 | slotMachineOf (p, slot);
    return names;
}

// A host writes these on its pads, which have room for about eight letters beside the slot's number: the machines' names,
// shortened. In slotKinds' order.
constexpr const char* padLabels[] = {"KICK", "SNARE", "CLAP", "HI-HAT", "CYM/CB", "FM", "TONE", "MALLET", "PLUCK", "VOWEL", "PULSAR", "R-KICK"};
static_assert (sizeof (padLabels) / sizeof (padLabels[0]) == slotKindCount);

uint32_t noteNameCount (const clap_plugin* plugin) { return machineOf (of (plugin)) == kit ? padCount : 0; }
bool noteNameGet (const clap_plugin* plugin, uint32_t pad, clap_note_name* name)
{
    if (! name || pad >= noteNameCount (plugin)) return false;
    const unsigned slot = pad % kitSlots;
    *name = {};
    std::snprintf (name->name, sizeof (name->name), "%u %s", slot + 1, padLabels[slotIndexOf (slotMachineOf (of (plugin), slot))]);
    name->port = name->channel = -1;
    name->key = int16_t (padFirstKey + pad);
    return true;
}
const clap_plugin_note_name noteNames {noteNameCount, noteNameGet};

// Keep one copy each of askNames and clearScope. Inlining them into the event
// paths increased instruction cache misses during repeated automation.
// Either thread: a machine may have changed. The host reads the names again on the main thread, when they did.
[[gnu::noinline]] void askNames (Plugin& p)
{
    if (p.hostNames && p.hostNames->changed && p.host->request_callback) p.host->request_callback (p.host);
}
void tellNames (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    const auto names = padNames (p);
    if (names == p.namesTold) return;
    p.namesTold = names;
    if (p.hostNames && p.hostNames->changed) p.hostNames->changed (p.host);
}

void redraw (Plugin& p)
{
    auto& a = p.panel;
    if (a.host && a.host->request_redraw && a.open.load (std::memory_order_acquire))
        a.host->request_redraw (p.host);
}

[[gnu::noinline]] void clearScope (Plugin& p)
{
    for (auto& sample : p.scope) sample.store (0.f, std::memory_order_relaxed);
    p.panel.next.store (0, std::memory_order_release);
    p.panel.playing = false;
    p.panel.elapsed = 0;
}

void meterPanel (Plugin& p, const float* left, const float* right, unsigned frames, bool heard)
{
    auto& a = p.panel;
    if (!a.open.load (std::memory_order_acquire))
    {
        if (a.playing) clearScope (p);
        return;
    }
    const bool sounding = p.engine.sounding();
    const bool edge = sounding != a.playing;
    a.playing = sounding;
    if (sounding || edge || heard)
    {
        unsigned next = a.next.load (std::memory_order_relaxed);
        if (edge && !sounding)
            for (auto& sample : p.scope) sample.store (0.f, std::memory_order_relaxed);
        // Copy up to the ring boundary before wrapping the write index.
        for (unsigned i = frames > 128 ? frames - 128 : 0; sounding && i < frames;)
        {
            const unsigned end = i + std::min (128 - next, frames - i);
            for (; i < end; ++i)
                p.scope[next++].store (right ? (left[i] + right[i]) * .5f : left[i], std::memory_order_relaxed);
            next &= 127;
        }
        a.next.store (next, std::memory_order_release);
        a.elapsed += frames;
        if (heard || edge || a.elapsed * 25.f >= p.engine.sampleRate())
        {
            a.elapsed = 0;
            redraw (p);
        }
    }
}

void wakePanel (Plugin& p)
{
    p.panel.pending.store (true, std::memory_order_release);
    if (p.hostParams && p.hostParams->request_flush) p.hostParams->request_flush (p.host);
    if (p.active && p.host->request_process) p.host->request_process (p.host);
}

// The SP-16 hosts cache native CLAP state separately from parameter reports.
// Notify them on the main thread, once per completed edit.
void markPanelDirty (Plugin& p)
{
    const auto* state = p.panel.state;
    if (state && state->mark_dirty) state->mark_dirty (p.host);
}

// The plot moves two values. Both are held from the touch itself, before their first values.
void holdBoth (Plugin& p)
{
    for (const auto id : p.panel.drag)
        p.panel.report[paramIndex (id)].fetch_or (Panel::Held, std::memory_order_release);
    wakePanel (p);
}

void endDrag (Plugin& p)
{
    bool ended = false;
    for (auto& id : p.panel.drag)
        if (id != CLAP_INVALID_ID)
        {
            p.panel.report[paramIndex (id)].fetch_and (~Panel::Held, std::memory_order_release);
            id = CLAP_INVALID_ID;
            ended = true;
        }
    if (p.panel.dragChanged)
    {
        p.panel.dragChanged = false;
        markPanelDirty (p);
    }
    if (ended) wakePanel (p);
}

bool cancelPanel (Plugin& p)
{
    // A successful load supersedes every queued screen edit. A gesture already
    // seen by the host must still receive its end, including after a refused end.
    auto& a = p.panel;
    const bool dragging = a.drag[0] != CLAP_INVALID_ID;
    a.drag[0] = a.drag[1] = CLAP_INVALID_ID;
    a.dragChanged = false;
    for (auto& report : a.report) report.store (0, std::memory_order_relaxed);
    a.menu = sp16::Menu::None;
    a.invalid = true;
    a.kind = -1;
    return dragging || a.pending.load (std::memory_order_acquire);
}

void editPanel (Plugin& p, uint32_t id, float value, bool held)
{
    int index = paramIndex (id);
    if (index < 0) return;
    const auto& par = paramAt (index);
    value = clampParam (par, value);
    const float old = valueOf (p, id);
    if (value == old) return;
    beginMain (p);
    const unsigned token = p.panel.revision += Panel::Revision;
    writePanelValues (p, [&] {
        store (p, id, value, false);
        if ((par.text == Text::machine || par.text == Text::kitMachine) && newMachine (p, id, old, value, false))
        {
            uint32_t slot = 0, field = 0;
            const bool inSlot = kitField (id, slot, field);
            for (unsigned k = 0; k < dataCount; ++k)
            {
                const uint32_t data = inSlot ? kitDataId (slot, k) : dataId (k);
                p.panel.report[paramIndex (data)].store (token | Panel::Default, std::memory_order_release);
            }
        }
        p.panel.report[index].store (token | Panel::Changed | (held ? Panel::Held : 0u), std::memory_order_release);
    });
    endMain (p);
    if (par.text == Text::machine || par.text == Text::kitMachine) askNames (p);
    if (held) p.panel.dragChanged = true;
    else markPanelDirty (p);
    wakePanel (p);
}

bool pushGesture (const clap_output_events* out, uint32_t time, uint32_t id, bool begin)
{
    if (!out) return false;
    clap_event_param_gesture g {};
    g.header = {sizeof (g), time, CLAP_CORE_EVENT_SPACE_ID,
                uint16_t (begin ? CLAP_EVENT_PARAM_GESTURE_BEGIN : CLAP_EVENT_PARAM_GESTURE_END), CLAP_EVENT_IS_LIVE};
    g.param_id = id;
    return out->try_push (out, &g.header);
}

void sendPanel (Plugin& p, const clap_output_events* out, uint32_t time)
{
    auto& a = p.panel;
    if (!a.pending.load (std::memory_order_acquire) ||
        !a.pending.exchange (false, std::memory_order_acq_rel)) return;
    bool retry = false;
    for (unsigned i = 0; i < paramCount; ++i)
    {
        auto& mailbox = a.report[i];
        unsigned flags = mailbox.load (std::memory_order_acquire);
        if (!flags && !a.begun[i]) continue;
        const auto id = paramAt (i).id;
        if ((flags & (Panel::Changed | Panel::Held)) && !a.begun[i])
        {
            a.begun[i] = pushGesture (out, time, id, true);
            retry |= !a.begun[i];
        }
        if (flags & (Panel::Changed | Panel::Default))
        {
            const bool automatic = flags & Panel::Default;
            const float value = valueOf (p, id);
            // Keep the value pending until accepted. A concurrent finger-up
            // only clears Held. A load or another move replaces the token.
            if ((!automatic && !a.begun[i]) || mailbox.load (std::memory_order_acquire) != flags ||
                !pushValue (out, time, id, value, automatic ? CLAP_EVENT_DONT_RECORD : CLAP_EVENT_IS_LIVE))
            {
                retry = true;
                continue;
            }
            unsigned expected = flags;
            if (!mailbox.compare_exchange_strong (expected, flags & Panel::Held, std::memory_order_acq_rel))
            {
                if (expected != (flags & ~Panel::Held) ||
                    !mailbox.compare_exchange_strong (expected, 0, std::memory_order_acq_rel))
                {
                    retry = true; // A load during try_push may still need our gesture end.
                    continue;
                }
                flags &= ~Panel::Held;
            }
        }
        if (a.begun[i] && !(flags & Panel::Held))
        {
            if (pushGesture (out, time, id, false)) a.begun[i] = false;
            else retry = true;
        }
    }
    if (retry)
    {
        a.pending.store (true, std::memory_order_release);
        if (p.active && p.host->request_process) p.host->request_process (p.host);
        else if (!p.active && out && p.hostParams && p.hostParams->request_flush) p.hostParams->request_flush (p.host);
    }
}
