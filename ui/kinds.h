// Copyright (C) 2026 hdslave
#pragma once
#include <cstdint>
#include <iterator>

namespace machine::ui {
enum class Kind : uint8_t {
    FmTone,
    Bd,
    Sd,
    Cp,
    Hh,
    CyCb,
    Efm,
    Gnd,
    Kit,
    Terrain,
    Phase,
    Vox,
    Modal,
    Pluck,
    Gendy,
    Pulsar,
    Organ,
    Kick
};
inline constexpr const char *machineNames[] = {"FM TONE", "PUNCH KICK", "SNARE", "CLAP",    "HI-HAT",     "CYM/BELL",
                                               "FM DRUM", "RAW TONE", "KIT",   "TERRAIN", "PHASEBEND", "VOWEL",
                                               "MALLET",  "PLUCK",      "WANDER", "PULSAR", "ORGAN",      "RESO KICK"};
inline constexpr Kind slotKinds[] = {Kind::Bd,    Kind::Sd,  Kind::Cp,     Kind::Hh,
                                     Kind::CyCb,  Kind::Efm, Kind::Gnd,    Kind::Modal,
                                     Kind::Pluck, Kind::Vox, Kind::Pulsar, Kind::Kick};
inline constexpr int machineCount = int(std::size(machineNames)), slotKindCount = int(std::size(slotKinds));
inline int slotKind(uint8_t id) {
    for (Kind kind : slotKinds)
        if (uint8_t(kind) == id)
            return id;
    return int(Kind::Bd);
}
}
