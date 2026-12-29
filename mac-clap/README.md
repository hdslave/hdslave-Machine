# hdslave Machine — macOS (and Windows) Desktop CLAP Plug-in

**Desktop 0.1.6** · Mac [CLAP](https://github.com/hdslave/hdslave-Machine/releases/download/desktop-v0.1.6/Machine-0.1.6-macOS-universal-CLAP.zip) · Windows [CLAP](https://github.com/hdslave/hdslave-Machine/releases/download/desktop-v0.1.6/Machine-0.1.6-Windows-x64-CLAP.zip)

Separate desktop CLAP build of **hdslave Machine** for **FL Studio** (2024+) and any other CLAP host on macOS (Apple Silicon / Intel) and Windows (x64).

![Machine voice controls and oscilloscope during playback](assets/desktop-preview.webp)

- **Multi-Screen MPC Dashboard:** displays all of hdslave Machine's native MPC screens simultaneously on one resizable Retina/HiDPI panel (with the hardware `K1`–`K3` footer panels removed) and direct mouse, trackpad, and touch control over every parameter, plot, sequencer, and pad.
- **Standalone from the MPC Sample build:** this directory is completely separate from the MPC Sample build in the repository root (`../src`, `../build.sh`). GitHub releases remain MPC Sample-only for now while the desktop builds are being finalized.

The next version also takes the machine names and emblems of the MPC build's 0.2.4, FM TONE's second engine from its
0.2.5, the drums' MD and AR engines with Kit Chrome and Kit Ember from its 0.2.6, and the other machines' second engine from its
0.2.7. It includes the 0.2.8 voice fixes and FM and MALLET optimizations. The 0.2.9 FM TONE V2
level curve and midrange feedback also apply to saved V2 sounds. The 0.2.10 changes route B1 to Y in
algorithm 4, apply the B envelope to both B operators in 7, separate audible level from modulation depth
in 7 and 8, and raise B2 with DETUNE. The 0.2.11 changes extend the A and B decays in 7 and
let those layers ring even with modulation at zero. FM Bell now loads with VOLUME at −18.5 dB
for eight-note chords. Saved projects keep their own volume. The 0.2.12 changes lower the A and B
outputs in algorithm 7 and give their decays a gentler start and a faster fall.
The 0.2.13 update adds A MODE and B MODE on the second FM TONE voice panel. Both default to
TRIG for the previous response. On V2, choose GATE to sustain the selected group until key release.
The change applies to the next note. B MODE controls both B operators.
The 0.2.14 engine adds **B1 Phase** and **Width** to FM Tone V2, and **Mix Sweep** and
**Sweep Time** to the LFO panel. Each strike reads the B1 offset and the signed, one-cycle
triangle sweep. Width controls the stereo difference while the note plays. Leave phase, width
and sweep at zero to keep the earlier sound.
The 0.2.15 engine adds **Release Mix** and **Focus** to the LFO panel. Release Mix shifts
the balance toward X or Y as the note fades after release. Strike again to hear a change.
With Width up, raise Focus to keep the bass centered and narrow the stereo image as the
last notes fade. Both controls start at zero.

The 0.2.16 engine adds **Air** to AMP. Turn it up before playing a long V2 note.
The bass rolls off in the tail and the last portion fades faster. Turn up Width
and Focus to hear the sides open at the end. Leave Air at zero for older patches.

The development build adds four controls to the FM Tone V2 LFO tile.
A Offset fine-tunes Ratio A by up to half a ratio step in either direction.
Chorus mixes in two short delays above the sub bass. CH Rate sets the speed
and CH Depth sets how far the delays move. Set Chorus to zero to bypass both.

**Moving Bass** and **Moving Bass Lite** use the same settings as their MPC and SP-16 counterparts.
Try a sustained C at MIDI 48 to hear the second swell. Lite bypasses operator feedback to save CPU.

The 0.2.17 engine adds **Pitch Drop** and **Drop Time** below the filter controls for
FM Tone V2. Try +6.8 octaves and 83 ms on a low key. Each strike starts high
and falls to the key. Zero depth or zero time disables the effect.

Double-clicking a Data control now resets it
for the current machine or KIT slot. ENGINE changes take effect at the next note. Projects from before the engine
switch load on V1. The desktop version number stays at 0.1.6 for this development build.

After 0.1.6, for the next version: a preset or a project loaded while notes sound makes no click (the MPC build's 0.2.3
fix); a panel edit or a learned controller, with a value the host sets later in the same block for that parameter, no
longer leaves the host showing the older value while Machine plays the host's; and after a state the host loads, it is
asked to read the values again. `host_test` checks all three.

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](../LICENSE.txt).

## Build & Install (macOS)

Requires Xcode Command Line Tools and CMake 3.20+ (Ninja optional):

```bash
cd mac-clap
./build-macos.sh
./install-macos.sh
```

`install-macos.sh` builds, ad-hoc signs, tests, and installs `Machine.clap` to `/Library/Audio/Plug-Ins/CLAP/` (pass `--user` to install to `~/Library/Audio/Plug-Ins/CLAP/`). Quit and reopen FL Studio after reinstalling so macOS reloads the updated bundle.

## Build (Windows x64)

```powershell
cd mac-clap
.\build-windows.ps1
```

Copy `build\windows\clap\Release\Machine.clap` to `C:\Program Files\Common Files\CLAP\`.
