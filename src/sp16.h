// Copyright (C) 2026 hdslave
#pragma once
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>
#include <atomic>
#include <memory>

namespace machine::sp16
{
enum class Tab { Voice, Env, Mix, Filter, Amp, Lfo };
enum class Menu { None, Machines, Slots, Choices };
constexpr int width = 780, height = 285;
constexpr int side = 236, top = 55;
struct Panel
{
    const sixteen_host_screen_t* host = nullptr;
    const clap_host_state_t* state = nullptr;
    bool dragChanged = false;
    const clap_host_remote_controls_t* remote = nullptr;
    std::atomic<bool> open {false};
    // Only the main thread handles the pointer, focus, page bindings and paint cache.
    int w = width, h = height;
    Tab tab = Tab::Voice;
    Menu menu = Menu::None;
    int cursor = 0, kind = -1, voice = -1;
    uint32_t focus = 0, page = CLAP_INVALID_ID;
    uint32_t drag[2] {CLAP_INVALID_ID, CLAP_INVALID_ID};
    float start[2] {};
    int x = 0, y = 0;
    bool moved = false, horizontal = false, invalid = true;
    ui::Model shown {};
    float mix[16] {};
    std::unique_ptr<uint32_t[]> scaled; // only needed if the host offers a smaller canvas
    // Audio writes the scope ring and publishes the next write position.
    std::atomic<unsigned> next {0};
    unsigned elapsed = 0;
    bool playing = false;
    // Main posts the latest value for each row. Audio/flush owns the gesture actually
    // accepted by the host and retries any unsent part, even after the page closes.
    enum : unsigned { Changed = 1, Held = 2, Default = 4, Revision = 8 };
    unsigned revision = 0; // Main only. Two consecutive moves can have the same flags.
    std::atomic<unsigned> report[paramCount] {};
    std::atomic<bool> pending {false};
    bool begun[paramCount] {};
};
}
