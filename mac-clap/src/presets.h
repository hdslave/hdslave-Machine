// The factory presets. A preset sets every parameter: the ones listed, the rest to their defaults, Data A-H to its
// machine's own defaults first. Keys are never changed once released (projects name the preset they loaded).
#pragma once

#include "params.h"

#include <algorithm>
#include <cstring>

namespace machine
{
struct PresetValue
{
    uint32_t id;
    float value;
};

struct Preset
{
    const char* name;
    const char* key;
    const PresetValue* values;
    uint32_t count;
};

namespace presetValues
{
using namespace ParamId;
// Times are written in seconds with a negative sign (-0.4 means 0.4 s) and become knob positions at load, so the
// table reads in time, not in knob turns.
constexpr float sec (float s) { return -s; }

constexpr PresetValue fmKeys[] = {
    // A warm pair of sines and, through MIX, a short tine fourteen times higher.
    { dataA, 1.0f / 7.0f }, { dataB, ratioDef (1.0f) }, { dataC, ratioDef (1.0f) }, { dataD, ratioDef (1.0f) }, { dataI, ratioDef (14.0f) },
    { dataF, 0.12f }, { dataH, 0.4f },
    { fmADecay, sec (1.4f) }, { fmAEnd, 0.2f }, { fmALevel, 0.38f },
    { fmBDecay, sec (0.14f) }, { fmBEnd, 0.0f }, { fmBLevel, 0.44f },
    { filterFreq, 0.88f },
    { ampDecay, sec (3.0f) }, { ampRelease, sec (0.35f) }, { ampDrive, 0.08f }, { volume, 0.6684f }, // VOLUME -2 dB
};
constexpr PresetValue fmBell[] = {
    { dataA, 6.0f / 7.0f }, { dataB, ratioDef (1.0f) }, { dataC, ratioDef (3.5f) }, { dataD, ratioDef (2.0f) }, { dataI, ratioDef (7.0f) },
    { dataF, 0.35f }, { dataH, 0.35f },
    { fmADecay, sec (2.2f) }, { fmAEnd, 0.0f }, { fmALevel, 0.5f },
    { fmBDecay, sec (0.7f) }, { fmBEnd, 0.0f }, { fmBLevel, 0.5f },
    { ampDecay, sec (4.0f) }, { ampRelease, sec (1.6f) }, { volume, 0.2586f }, // VOLUME -18.5 dB for eight bells
};
constexpr PresetValue fmBass[] = {
    // C a short saw, bent by A with some feedback and by a click from B1.
    { dataA, 0.0f }, { dataB, ratioDef (1.0f) }, { dataC, ratioDef (1.0f) }, { dataD, ratioDef (2.0f) }, { dataI, ratioDef (1.0f) },
    { dataE, 0.44f }, { dataF, 0.05f }, { dataG, 0.22f },
    { fmADecay, sec (0.22f) }, { fmAEnd, 0.18f }, { fmALevel, 0.56f },
    { fmBDecay, sec (0.09f) }, { fmBEnd, 0.0f }, { fmBLevel, 0.16f },
    { filterFreq, 0.72f }, { filterReso, 0.12f }, { filterEnv, 0.28f }, { filterDecay, sec (0.18f) },
    { ampRelease, sec (0.07f) }, { ampDrive, 0.3f }, { volume, 0.7080f }, // VOLUME -1 dB
};
// Preserve the exact V2 knob positions, including times. The pitch fall, B1 phase and chorus set the timing of the second swell.
constexpr PresetValue movingBass[] = {
    { dataA, 0.0f }, { dataB, ratioDef (0.25f) }, { dataC, ratioDef (3.0f) }, { dataD, ratioDef (0.25f) }, { dataI, ratioDef (3.0f) },
    { dataE, 0.501597464f }, { dataF, 0.761246681f }, { dataG, 0.122500561f }, { dataH, 0.0f }, { dataJ, 1.0f },
    { fmAAttack, 0.578564763f }, { fmADecay, 0.836463332f }, { fmAEnd, 0.42866084f }, { fmALevel, 0.999749064f },
    { fmBAttack, 0.669575751f }, { fmBDecay, 0.783378422f }, { fmBEnd, 0.606971681f }, { fmBLevel, 0.274670988f },
    { fmB1Phase, 0.820794821f }, { fmDrop, 0.0296616014f }, { fmDropTime, 0.533469021f }, { fmAOffset, 0.269751042f },
    { fmChorus, 0.667110145f }, { fmChorusRate, 1.04177046f }, { fmChorusDepth, 1.0650481f },
    { filterFreq, 0.0258785132f }, { filterReso, 0.613753796f }, { filterEnv, 0.928090036f },
    { filterAttack, 0.432125568f }, { filterDecay, 0.991844356f },
    { ampAttack, 0.279804438f }, { ampHold, 0.0f }, { ampDecay, 1.0f }, { ampRelease, 0.794088125f },
    { ampDrive, 0.996649981f }, { volume, 0.55f },
};
constexpr PresetValue movingBassLite[] = {
    { dataA, 0.0f }, { dataB, ratioDef (0.25f) }, { dataC, ratioDef (3.0f) }, { dataD, ratioDef (0.25f) }, { dataI, ratioDef (3.0f) },
    { dataE, 0.502291381f }, { dataF, 0.761246681f }, { dataG, 0.0f }, { dataH, 0.0f }, { dataJ, 1.0f },
    { fmAAttack, 0.577797115f }, { fmADecay, 0.840193868f }, { fmAEnd, 0.419825315f }, { fmALevel, 0.992401123f },
    { fmBAttack, 0.669663191f }, { fmBDecay, 0.787489891f }, { fmBEnd, 0.59697789f }, { fmBLevel, 0.274911344f },
    { fmB1Phase, 0.823793411f }, { fmDrop, 0.03118301f }, { fmDropTime, 0.533469021f }, { fmAOffset, 0.270832032f },
    { fmChorus, 0.580001235f }, { fmChorusRate, 1.05038464f }, { fmChorusDepth, 1.11433387f },
    { filterFreq, 0.0f }, { filterReso, 0.6094625f }, { filterEnv, 0.951678872f },
    { filterAttack, 0.428113669f }, { filterDecay, 0.99805218f },
    { ampAttack, 0.276064843f }, { ampHold, 0.0f }, { ampDecay, 1.0f }, { ampRelease, 0.79396677f },
    { ampDrive, 1.0f }, { volume, 0.55f },
};
constexpr PresetValue fmPad[] = {
    { dataA, 5.0f / 7.0f }, { dataB, ratioDef (1.0f) }, { dataC, ratioDef (2.0f) }, { dataD, ratioDef (1.0f) }, { dataI, ratioDef (1.0f) },
    { dataF, 0.62f }, { dataH, 0.5f },
    { fmAAttack, sec (0.9f) }, { fmADecay, sec (3.0f) }, { fmAEnd, 0.55f }, { fmALevel, 0.34f },
    { fmBAttack, sec (1.4f) }, { fmBDecay, sec (3.0f) }, { fmBEnd, 0.5f }, { fmBLevel, 0.47f },
    { filterFreq, 0.72f }, { filterReso, 0.15f },
    { ampAttack, sec (0.6f) }, { ampRelease, sec (1.6f) }, { volume, 0.5957f }, // VOLUME -4 dB
    { lfoSpeed, 0.35f }, { lfoDepth, 0.12f }, { lfoDest, 1.0f },
};
constexpr PresetValue acidFm[] = {
    // HARM makes C a saw of eight partials for the resonant filter; A snaps at the front of each note.
    { dataA, 0.0f }, { dataB, ratioDef (1.0f) }, { dataC, ratioDef (1.0f) }, { dataD, ratioDef (2.0f) }, { dataI, ratioDef (2.0f) },
    { dataE, 0.365f }, { dataF, 0.0f }, { dataG, 0.3f },
    { fmADecay, sec (0.15f) }, { fmAEnd, 0.1f }, { fmALevel, 0.5f },
    { fmBDecay, sec (0.08f) }, { fmBEnd, 0.0f }, { fmBLevel, 0.12f },
    { filterFreq, 0.45f }, { filterReso, 0.75f }, { filterEnv, 0.55f }, { filterDecay, sec (0.18f) },
    { ampRelease, sec (0.05f) }, { ampDrive, 0.35f }, { volume, 0.5957f }, // VOLUME -4 dB
};
constexpr PresetValue kick[] = { { machine, bd } };
constexpr PresetValue longKick[] = { { machine, bd }, { dataB, 0.78f }, { dataC, 0.35f }, { dataE, 0.2f }, { dataF, 0.35f } };
constexpr PresetValue snare[] = { { machine, sd } };
constexpr PresetValue clap[] = { { machine, cp } };
constexpr PresetValue closedHat[] = { { machine, hh } };
constexpr PresetValue openHat[] = { { machine, hh }, { dataA, 1.0f }, { dataC, 0.45f } };
constexpr PresetValue cymbal[] = { { machine, cycb } };
constexpr PresetValue cowbell[] = { { machine, cycb }, { dataA, 1.0f }, { dataC, 0.4f } };
constexpr PresetValue fmTom[] = { { machine, efm } };
constexpr PresetValue groundSine[] = { { machine, gnd }, { dataD, 0.2f } };
constexpr PresetValue kitPreset[] = { { machine, kit } };

// The second barrage. Data knobs as positions (0..1), times in seconds as negatives (sec), as above.
constexpr PresetValue terrainDrone[] = {
    { machine, terrain }, { dataA, 0.8f }, { dataB, 0.55f }, { dataC, 0.6f }, { dataD, 0.8f }, { dataE, 0.7f }, { dataF, 0.648f },
    { dataG, 0.224f }, { dataH, 0.6f }, { filterFreq, 0.75f }, { filterReso, 0.2f }, { ampAttack, sec (0.8f) }, { ampRelease, sec (2.5f) },
    { lfoDest, 6.0f }, { lfoDepth, 0.3f }, { lfoSpeed, 0.3f }, { lfoWave, 4.0f },
};
constexpr PresetValue terrainBass[] = {
    { machine, terrain }, { dataA, 0.4f }, { dataB, 0.7f }, { dataC, 0.45f }, { dataD, 0.35f }, { dataE, 0.25f }, { dataG, 0.0f },
    { dataH, 0.1f }, { ampDecay, sec (0.6f) }, { ampRelease, sec (0.1f) }, { filterFreq, 0.6f }, { filterEnv, 0.3f }, { filterDecay, sec (0.25f) },
};
constexpr PresetValue phaseLead[] = {
    { machine, phase }, { dataA, 0.3f }, { dataB, 0.533f }, { dataC, 0.62f }, { dataD, sec (0.4f) }, { dataE, 0.5f }, { dataF, 0.0f },
    { ampRelease, sec (0.3f) }, { lfoDest, 0.0f }, { lfoDepth, 0.02f }, { lfoSpeed, 0.718f }, { lfoWave, 4.0f },
};
constexpr PresetValue phaseAcid[] = {
    { machine, phase }, { dataA, 0.6f }, { dataB, 0.2f }, { dataC, 0.85f }, { dataD, sec (0.15f) }, { dataE, 0.0f }, { dataF, 0.4f },
    { dataG, 0.3f }, { dataH, 0.1f }, { filterFreq, 0.5f }, { filterReso, 0.7f }, { filterEnv, 0.45f }, { filterDecay, sec (0.2f) },
    { ampRelease, sec (0.06f) }, { ampDrive, 0.3f }, { volume, 0.6495f }, // VOLUME -2.5 dB
};
constexpr PresetValue voxChoir[] = {
    { machine, vox }, { dataB, 0.75f }, { dataD, 2.0f / 7.0f }, { dataE, 0.4f }, { filterFreq, 0.8f }, { ampAttack, sec (0.35f) },
    { ampRelease, sec (1.2f) }, { lfoDest, 4.0f }, { lfoDepth, 0.25f }, { lfoSpeed, 0.3f }, { lfoWave, 4.0f },
};
constexpr PresetValue voxKnock[] = {
    { machine, vox }, { dataB, 0.2f }, { dataC, 0.792f }, { dataD, 0.0f }, { dataE, 0.6f }, { dataF, 0.9f }, { dataG, sec (0.03f) },
    { dataH, sec (0.25f) },
};
constexpr PresetValue marimba[] = {
    { machine, modal }, { dataB, 0.333f }, { dataC, 0.35f }, { dataD, 0.55f }, { dataE, 0.25f }, { dataF, 0.55f }, { dataG, 0.02f },
};
constexpr PresetValue gong[] = {
    { machine, modal }, { dataA, 0.25f }, { dataB, 0.9f }, { dataC, 0.6f }, { dataD, 0.12f }, { dataE, 0.4f }, { dataF, 0.2f },
    { dataG, 0.15f }, { dataH, 0.7f }, { volume, 0.7204f }, // VOLUME -0.7 dB
};
constexpr PresetValue pluckHarp[] = {
    { machine, pluck }, { dataB, sec (2.5f) }, { dataC, 0.7f }, { dataD, 0.5f }, { dataE, 0.15f }, { dataF, 0.05f }, { dataG, 0.2f },
    { dataH, 0.55f },
};
constexpr PresetValue pluckBass[] = {
    { machine, pluck }, { dataB, sec (1.2f) }, { dataC, 0.3f }, { dataD, 0.4f }, { dataE, 0.3f }, { dataG, 0.5f }, { dataH, 0.62f },
    { filterFreq, 0.7f },
};
constexpr PresetValue gendyInsects[] = {
    { machine, gendy }, { dataA, 9.0f / 13.0f }, { dataB, 0.6f }, { dataC, 0.45f }, { dataD, 0.5f }, { dataE, 0.3f }, { dataF, 0.2f },
    { dataG, 0.9f }, { dataH, 0.9f }, { filterType, 2.0f }, { filterFreq, 0.7f }, { filterReso, 0.3f }, { ampRelease, sec (0.4f) },
};
constexpr PresetValue gendyBuzz[] = {
    { machine, gendy }, { dataA, 3.0f / 13.0f }, { dataB, 0.25f }, { dataC, 0.1f }, { dataD, 0.15f }, { dataE, 1.0f }, { dataF, 0.3f },
    { dataG, 0.7f }, { dataH, 0.5f }, { filterFreq, 0.65f }, { filterReso, 0.35f }, { filterEnv, 0.3f },
    { volume, 0.7000f }, // VOLUME -1.2 dB
};
constexpr PresetValue pulsarRhythm[] = {
    { machine, pulsar }, { dataB, 0.646f }, { dataC, 0.85f }, { dataD, 0.2f }, { dataE, 0.5f }, { dataF, 1.0f }, { dataG, 0.1f },
};
constexpr PresetValue pulsarFormant[] = {
    { machine, pulsar }, { dataB, 0.452f }, { dataC, 0.0f }, { dataE, 0.9f }, { ampAttack, sec (0.05f) }, { ampRelease, sec (0.5f) },
    { lfoDest, 4.0f }, { lfoDepth, 0.2f }, { lfoSpeed, 0.25f }, { lfoWave, 4.0f }, { volume, 0.6880f }, // VOLUME -1.5 dB
};
constexpr PresetValue drawbarOrgan[] = {
    { machine, organ }, { ampRelease, sec (0.05f) }, { lfoDest, 0.0f }, { lfoDepth, 0.015f }, { lfoSpeed, 0.72f }, { lfoWave, 4.0f },
};
constexpr PresetValue fullOrgan[] = {
    { machine, organ }, { dataA, 1.0f }, { dataB, 0.75f }, { dataC, 1.0f }, { dataD, 1.0f }, { dataE, 0.75f }, { dataF, 1.0f },
    { dataG, 0.5f }, { dataH, 0.75f }, { ampDrive, 0.25f }, { ampRelease, sec (0.05f) }, { volume, 0.6684f }, // VOLUME -2 dB
};
constexpr PresetValue resonatorKick[] = { { machine, Kind::kick } };
constexpr PresetValue boomKick[] = {
    { machine, Kind::kick }, { dataA, 0.159f }, { dataB, 0.6f }, { dataC, sec (0.06f) }, { dataD, sec (1.1f) }, { dataF, 0.15f },
    { dataG, 0.4f }, { dataH, 0.55f }, { dataI, 0.541f }, { dataJ, 0.4f },
};
// A kit of the new machines: the resonator kick, the snare, clap and closed hat, a woodblock (MODAL), a plucked tom
// (PLUCK), a vocal knock (VOX) and a formant blip (PULSAR).
constexpr uint32_t slotMachine (uint32_t s) { return kitBase + s * kitStride + kitMachine; }
constexpr uint32_t slotData (uint32_t s, uint32_t k) { return kitBase + s * kitStride + kitData + k; }
constexpr uint32_t slotDataI (uint32_t s) { return kitDataId (s, 8); }
constexpr PresetValue kitExplorer[] = {
    { machine, kit }, { slotMachine (0), 11.0f }, { slotMachine (4), 7.0f }, { slotMachine (5), 8.0f }, { slotMachine (6), 9.0f },
    { slotMachine (7), 10.0f },
    { slotData (4, 0), 0.75f }, { slotData (4, 1), 0.333f }, { slotData (4, 3), 0.8f }, { slotData (4, 5), 0.9f },
    { slotData (5, 0), 0.646f }, { slotData (5, 1), sec (0.5f) },
    { slotData (6, 3), 0.0f }, { slotData (6, 5), 0.9f }, { slotData (6, 6), sec (0.03f) }, { slotData (6, 7), sec (0.2f) },
    { slotData (7, 1), 0.75f }, { slotData (7, 4), 0.5f }, { slotData (7, 7), sec (0.15f) },
};

// Eight synthesized hits. The kit shares a low-pass at about 11.8 kHz, so the
// hats can keep their metal without the top octave of the noise dominating.
constexpr PresetValue kitLowWire[] = {
    { machine, kit }, { filterFreq, 0.92f }, { volume, 0.72f },
    // Bass drum: a long low body with a short sweep and little click.
    { slotData (0, 0), 0.375f }, { slotData (0, 1), sec (0.615f) }, { slotData (0, 2), 0.433f },
    { slotData (0, 3), sec (0.044f) }, { slotData (0, 4), 0.21f }, { slotData (0, 5), 0.12f },
    { slotData (0, 6), 0.05f }, { slotData (0, 7), 0.073f }, { kitId (0, kitLevel), 0.49f },
    // Snare: let the pitched head carry the transient. The quieter wire outlasts it.
    { slotData (1, 0), 0.331f }, { slotData (1, 1), sec (0.151f) }, { slotData (1, 2), sec (0.342f) },
    { slotData (1, 3), 0.174f }, { slotData (1, 4), 0.86f }, { slotData (1, 5), 0.0f },
    { slotData (1, 6), 0.27f }, { kitId (1, kitLevel), 0.48f },
    // Clap: four close bursts, a narrow band and little room.
    { slotData (2, 1), sec (0.00575f) }, { slotData (2, 2), sec (0.25f) }, { slotData (2, 3), 0.492f },
    { slotData (2, 4), 0.5f }, { slotData (2, 5), 0.06f }, { kitId (2, kitLevel), 0.37f },
    // Closed and open hats share the same metallic tuning but have different filters.
    { slotData (3, 1), 0.472f }, { slotData (3, 2), 0.76f }, { slotData (3, 3), 0.84f },
    { slotData (3, 4), 0.906f }, { slotData (3, 5), 0.21f }, { kitId (3, kitLevel), 0.98f },
    { slotData (4, 1), 0.472f }, { slotData (4, 2), 0.77f }, { slotData (4, 3), 0.68f },
    { slotData (4, 4), 0.906f }, { slotData (4, 5), 0.17f }, { kitId (4, kitLevel), 0.78f },
    // Cymbal: a shorter, darker wash above the hats.
    { slotData (5, 1), 0.828f }, { slotData (5, 2), 0.49f }, { slotData (5, 3), 0.74f },
    { slotData (5, 4), 0.701f }, { kitId (5, kitLevel), 0.41f },
    // Two lightly modulated toms, the higher one ringing for about half as long.
    { slotData (6, 0), 0.401f }, { slotData (6, 1), ratioDef (3.0f) }, { slotData (6, 2), 0.095f },
    { slotData (6, 3), sec (0.008f) }, { slotData (6, 4), sec (0.224f) }, { slotData (6, 5), sec (0.95f) },
    { slotData (6, 6), 0.048f }, { kitId (6, kitLevel), 0.30f },
    { slotMachine (7), slotIndexOf (efm) },
    { slotData (7, 0), 0.477f }, { slotData (7, 1), ratioDef (3.0f) }, { slotData (7, 2), 0.098f },
    { slotData (7, 3), sec (0.058f) }, { slotData (7, 4), sec (0.243f) }, { slotData (7, 5), sec (0.508f) },
    { slotData (7, 6), 0.02f }, { kitId (7, kitLevel), 0.31f },
};

// The drums' two later engines, a kit each. MD: a short hard kick, a cracking snare, a clap on the grid, and FM metal.
constexpr PresetValue onMd (uint32_t slot) { return { kitDataId (slot, 9), 0.5f }; }
constexpr PresetValue onAr (uint32_t slot) { return { kitDataId (slot, 9), 1.0f }; }
constexpr PresetValue kitChrome[] = {
    { machine, kit }, { volume, 0.7f }, onMd (0), onMd (1), onMd (2), onMd (3), onMd (4), onMd (5), onMd (6), onMd (7),
    { slotData (0, 0), 0.38f }, { slotData (0, 1), sec (0.34f) }, { slotData (0, 2), 0.52f }, { slotData (0, 3), sec (0.03f) },
    { slotData (0, 4), 0.55f }, { slotData (0, 5), 0.24f }, { slotData (0, 6), 0.12f }, { kitId (0, kitLevel), 0.74f },
    { slotData (1, 0), 0.47f }, { slotData (1, 1), sec (0.1f) }, { slotData (1, 2), sec (0.19f) }, { slotData (1, 3), 0.62f },
    { slotData (1, 5), 0.54f }, { slotData (1, 6), 0.24f }, { kitId (1, kitLevel), 0.7f },
    { slotData (2, 1), sec (0.0095f) }, { slotData (2, 3), 0.5f }, { slotData (2, 4), 0.45f }, { slotData (2, 5), 0.5f }, { kitId (2, kitLevel), 0.68f },
    { kitId (2, kitPan), 0.08f },
    { slotData (3, 2), 0.32f }, { slotData (3, 4), 0.85f }, { slotData (3, 5), 0.14f }, { kitId (3, kitLevel), 0.56f }, { kitId (3, kitPan), -0.14f },
    { slotData (4, 2), 0.4f }, { slotData (4, 4), 0.85f }, { slotData (4, 5), 0.14f }, { kitId (4, kitLevel), 0.48f }, { kitId (4, kitPan), -0.14f },
    { slotData (5, 2), 0.55f }, { slotData (5, 3), 0.55f }, { kitId (5, kitLevel), 0.46f }, { kitId (5, kitPan), 0.24f },
    { slotMachine (6), slotIndexOf (cycb) }, { slotData (6, 0), 1.0f }, { slotData (6, 2), 0.3f }, { slotData (6, 3), 0.6f }, { kitId (6, kitLevel), 0.54f },
    { kitId (6, kitPan), 0.18f },
    { slotMachine (7), slotIndexOf (efm) }, { slotData (7, 0), 0.36f }, { slotData (7, 2), 0.42f }, { slotData (7, 5), sec (0.26f) },
    { slotData (7, 6), 0.26f }, { slotDataI (7), 0.45f }, { kitId (7, kitLevel), 0.5f }, { kitId (7, kitPan), -0.22f },
};
// AR: a long round kick, a driven snare, loose hands in a room, three lengths of rounder metal, a bell and a tom.
constexpr PresetValue kitEmber[] = {
    { machine, kit }, { volume, 0.7f }, onAr (0), onAr (1), onAr (2), onAr (3), onAr (4), onAr (5), onAr (6), onAr (7),
    { slotData (0, 0), 0.33f }, { slotData (0, 1), sec (0.44f) }, { slotData (0, 2), 0.44f }, { slotData (0, 4), 0.3f }, { slotData (0, 5), 0.3f },
    { kitId (0, kitLevel), 0.82f },
    { slotData (1, 0), 0.42f }, { slotData (1, 1), sec (0.11f) }, { slotData (1, 2), sec (0.21f) }, { slotData (1, 3), 0.62f }, { slotData (1, 4), 0.68f },
    { slotData (1, 6), 0.3f }, { kitId (1, kitLevel), 0.8f },
    { slotData (2, 3), 0.42f }, { slotData (2, 5), 0.45f }, { kitId (2, kitLevel), 0.74f }, { kitId (2, kitPan), 0.08f },
    { slotData (3, 2), 0.34f }, { slotData (3, 4), 0.85f }, { slotData (3, 5), 0.22f }, { kitId (3, kitLevel), 0.68f }, { kitId (3, kitPan), -0.14f },
    { slotData (4, 2), 0.46f }, { slotData (4, 4), 0.85f }, { slotData (4, 5), 0.22f }, { kitId (4, kitLevel), 0.54f }, { kitId (4, kitPan), -0.14f },
    { slotData (5, 2), 0.62f }, { slotData (5, 3), 0.6f }, { kitId (5, kitLevel), 0.7f }, { kitId (5, kitPan), 0.24f },
    { slotMachine (6), slotIndexOf (cycb) }, { slotData (6, 0), 1.0f }, { slotData (6, 2), 0.36f }, { kitId (6, kitLevel), 0.5f }, { kitId (6, kitPan), 0.18f },
    { slotMachine (7), slotIndexOf (efm) }, { slotData (7, 0), 0.31f }, { slotData (7, 2), 0.36f }, { slotData (7, 5), sec (0.36f) },
    { slotData (7, 6), 0.24f }, { slotDataI (7), 0.3f }, { kitId (7, kitLevel), 0.52f }, { kitId (7, kitPan), -0.22f },
};
} // namespace presetValues

#define MACHINE_PRESET(name, key, list) Preset { name, key, list, (uint32_t) (sizeof (list) / sizeof (list[0])) }
inline const Preset presetTable[] = {
    Preset { "Default", "default", nullptr, 0 },
    MACHINE_PRESET ("FM Keys", "fm-keys", presetValues::fmKeys),
    MACHINE_PRESET ("FM Bell", "fm-bell", presetValues::fmBell),
    MACHINE_PRESET ("FM Bass", "fm-bass", presetValues::fmBass),
    MACHINE_PRESET ("FM Pad", "fm-pad", presetValues::fmPad),
    MACHINE_PRESET ("Acid FM", "acid-fm", presetValues::acidFm),
    MACHINE_PRESET ("Kick", "kick", presetValues::kick),
    MACHINE_PRESET ("Long Kick", "long-kick", presetValues::longKick),
    MACHINE_PRESET ("Snare", "snare", presetValues::snare),
    MACHINE_PRESET ("Clap", "clap", presetValues::clap),
    MACHINE_PRESET ("Closed Hat", "closed-hat", presetValues::closedHat),
    MACHINE_PRESET ("Open Hat", "open-hat", presetValues::openHat),
    MACHINE_PRESET ("Cymbal", "cymbal", presetValues::cymbal),
    MACHINE_PRESET ("Cowbell", "cowbell", presetValues::cowbell),
    MACHINE_PRESET ("FM Tom", "fm-tom", presetValues::fmTom),
    MACHINE_PRESET ("Ground Sine", "ground-sine", presetValues::groundSine),
    MACHINE_PRESET ("Kit", "kit", presetValues::kitPreset),
    MACHINE_PRESET ("Terrain Drone", "terrain-drone", presetValues::terrainDrone),
    MACHINE_PRESET ("Terrain Bass", "terrain-bass", presetValues::terrainBass),
    MACHINE_PRESET ("Phase Lead", "phase-lead", presetValues::phaseLead),
    MACHINE_PRESET ("Phase Acid", "phase-acid", presetValues::phaseAcid),
    MACHINE_PRESET ("Vox Choir", "vox-choir", presetValues::voxChoir),
    MACHINE_PRESET ("Vox Knock", "vox-knock", presetValues::voxKnock),
    MACHINE_PRESET ("Marimba", "marimba", presetValues::marimba),
    MACHINE_PRESET ("Gong", "gong", presetValues::gong),
    MACHINE_PRESET ("Pluck Harp", "pluck-harp", presetValues::pluckHarp),
    MACHINE_PRESET ("Pluck Bass", "pluck-bass", presetValues::pluckBass),
    MACHINE_PRESET ("Gendy Insects", "gendy-insects", presetValues::gendyInsects),
    MACHINE_PRESET ("Gendy Buzz", "gendy-buzz", presetValues::gendyBuzz),
    MACHINE_PRESET ("Pulsar Rhythm", "pulsar-rhythm", presetValues::pulsarRhythm),
    MACHINE_PRESET ("Pulsar Formant", "pulsar-formant", presetValues::pulsarFormant),
    MACHINE_PRESET ("Drawbar Organ", "drawbar-organ", presetValues::drawbarOrgan),
    MACHINE_PRESET ("Full Organ", "full-organ", presetValues::fullOrgan),
    MACHINE_PRESET ("Resonator Kick", "resonator-kick", presetValues::resonatorKick),
    MACHINE_PRESET ("Boom Kick", "boom-kick", presetValues::boomKick),
    MACHINE_PRESET ("Kit Explorer", "kit-explorer", presetValues::kitExplorer),
    MACHINE_PRESET ("Kit Low Wire Alt", "kit-low-wire", presetValues::kitLowWire),
    MACHINE_PRESET ("Kit Chrome", "kit-chrome", presetValues::kitChrome),
    MACHINE_PRESET ("Kit Ember", "kit-ember", presetValues::kitEmber),
    MACHINE_PRESET ("Moving Bass", "moving-bass", presetValues::movingBass),
    MACHINE_PRESET ("Moving Bass Lite", "moving-bass-lite", presetValues::movingBassLite),
};
#undef MACHINE_PRESET
constexpr uint32_t presetCount = sizeof (presetTable) / sizeof (presetTable[0]);

inline const Preset* findPreset (const char* key)
{
    if (key == nullptr) return nullptr;
    for (const auto& p : presetTable)
        if (std::strcmp (p.key, key) == 0) return &p;
    return nullptr;
}

// Every parameter's value under `preset`, in the table's order.
inline void presetValuesOf (const Preset& preset, float* out)
{
    for (uint32_t i = 0; i < paramCount; ++i) out[i] = paramAt (i).def;
    for (uint32_t n = 0; n < preset.count; ++n) // its machine first: Data A-H start from that machine's defaults
        if (preset.values[n].id == ParamId::machine)
        {
            const uint8_t kind = (uint8_t) preset.values[n].value;
            out[paramIndex (ParamId::machine)] = (float) kind;
            for (uint32_t k = 0; k < dataCount; ++k)
                out[paramIndex (dataId (k))] = kind != kit && dataSpec (kind, k).used() ? dataSpec (kind, k).def : 0.0f;
        }
    for (uint32_t n = 0; n < preset.count; ++n) // a KIT slot's machine next: its Data start from that machine's defaults
    {
        uint32_t slot = 0, field = 0;
        if (! kitField (preset.values[n].id, slot, field) || field != ParamId::kitMachine) continue;
        const uint8_t kind = slotKinds[std::min<int> ((int) preset.values[n].value, slotKindCount - 1)];
        out[paramIndex (preset.values[n].id)] = preset.values[n].value;
        for (uint32_t k = 0; k < dataCount; ++k)
            out[paramIndex (kitDataId (slot, k))] = dataSpec (kind, k).used() ? dataSpec (kind, k).def : 0.0f;
    }
    const uint8_t mainKind = (uint8_t) out[paramIndex (ParamId::machine)];
    for (uint32_t n = 0; n < preset.count; ++n)
    {
        const uint32_t id = preset.values[n].id;
        const int index = paramIndex (id);
        uint32_t slot = 0, field = 0;
        const bool slotField = kitField (id, slot, field);
        if (index < 0 || id == ParamId::machine || (slotField && field == ParamId::kitMachine)) continue;
        float v = preset.values[n].value;
        const auto& p = paramAt ((uint32_t) index);
        if (v < 0.0f && (p.text == Text::time || p.text == Text::timeInf)) v = timeKnob (-v); // written in seconds
        if (v < 0.0f && dataOf (id) >= 0) // a Data time, in seconds, under its machine
        {
            const uint8_t kind = slotField ? slotKinds[std::min<int> ((int) out[paramIndex (kitId (slot, ParamId::kitMachine))], slotKindCount - 1)] : mainKind;
            const Unit unit = dataSpec (kind, (uint32_t) dataOf (id)).unit;
            if (unit == Unit::seconds || unit == Unit::decayInf) v = timeKnob (-v);
        }
        out[index] = clampParam (p, v);
    }
}
} // namespace machine
