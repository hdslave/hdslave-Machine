# hdslave Machine

**Machine 0.2.18** · MPC Sample and SP-16 · **Desktop 0.1.6**

Try **Moving Bass** to hear FM Tone V2 swell twice on a held note. **Moving Bass Lite** turns off operator A feedback to save CPU. **Kit Chrome** and **Kit Ember** bring two more drum kits to the 41 factory presets.

**An 18-engine multi-machine synthesizer and drum groove voice in the style of Elektron's machines, as a CLAP plug-in for the Akai MPC Sample, SP-16 and desktop.**

<table>
  <tr>
    <th width="22%">MPC Sample</th>
    <th width="43%">SP-16 · CLAP</th>
    <th width="35%">macOS and Windows · CLAP</th>
  </tr>
  <tr>
    <td align="center"><a href="docs/machine-screen.webp"><img src="docs/machine-screen.webp" alt="Machine custom raised-banner interface running in hdslaveOS"></a></td>
    <td align="center"><a href="docs/control-guides/sp16/README.md"><img src="docs/control-guides/sp16/fm.png" alt="Machine FM operator diagram and eight touch controls on the SP-16"></a></td>
    <td align="center"><a href="mac-clap/assets/desktop-preview.webp"><img src="mac-clap/assets/desktop-preview.webp" alt="Machine voice controls and oscilloscope during playback"></a></td>
  </tr>
</table>

**Downloads** · [MPC Sample 0.2.18](https://github.com/hdslave/hdslave-Machine/releases/download/v0.2.18/hdslave-Machine-MPC-Sample-v0.2.18.zip) · [SP-16 0.2.18-sp16.1](https://github.com/hdslave/hdslave-Machine/releases/download/sp16-v0.2.18-sp16.1/Machine-0.2.18-sp16.1-SP-16.zip)

**Desktop 0.1.6** · Mac [CLAP](https://github.com/hdslave/hdslave-Machine/releases/download/desktop-v0.1.6/Machine-0.1.6-macOS-universal-CLAP.zip) · Windows [CLAP](https://github.com/hdslave/hdslave-Machine/releases/download/desktop-v0.1.6/Machine-0.1.6-Windows-x64-CLAP.zip)

## Annotated control guides

[MPC Sample](docs/control-guides/mpc/README.md) · [SP-16](docs/control-guides/sp16/README.md)

[![Machine on MPC Sample with callouts for its controls](docs/control-guides/mpc/overview.webp)](docs/control-guides/mpc/README.md)

> **Desktop CLAP version (macOS & Windows):** A separate desktop CLAP build with all MPC screens on one interactive panel lives in [**`mac-clap/`**](mac-clap/) (`cd mac-clap && ./install-macos.sh`). For the SP-16 version see [the build and touchscreen guide](#sp-16).

Built for the Akai MPC Sample running [Melodee](https://github.com/keremimo/melodee-sample) / [hdslaveOS](https://github.com/hdslave/hdslaveOS) (64-bit ARM Linux, Cortex-A55). Hosts list it as **hdslave Machine** (id `com.hdslave.machine`, version 0.2.17). Switch between 18 distinct synthesis and percussion engines on the fly:

- **FM TONE:** an 8-voice, four-operator FM synthesizer with 8 algorithms and dedicated modulator envelopes.
- **Seven drum machines:** PUNCH KICK, SNARE, CLAP, HI-HAT, CYM/BELL, FM DRUM, and RAW TONE.
- **KIT:** eight independent drum slots playable together from a single track.
- **Eight experimental voices:** **TERRAIN** (wave terrain), **PHASEBEND** (vector phaseshaping), **VOWEL** (VOSIM), **MALLET** (struck resonator), **PLUCK** (plucked string), **WANDER** (dynamic stochastic), **PULSAR**, and **ORGAN**.
- **RESO KICK:** a resonator kick in the style of Korg's volca kick, with all ten of its controls.

Every machine runs through a shared voice section — filter with its own envelope, drive, amp envelope, and a routable LFO targeting pitch, filter, level, or any Data knob. Machine renders its raised-banner screen and live visualizers through `melodee.screen/1` on Melodee 0.7 and hdslaveOS builds based on it. Hosts without the extension can use the standard CLAP parameters.

## SP-16

**0.2.18-sp16.1** uses the full 780 × 285 plug-in area. Tap the machine name to browse all 18 engines. Drag an XY diagram to move two controls together. On FM Tone, tap the Algorithm value to compare all eight routes. Filter and LFO menus show the available shapes. Kit has eight slots and a separate mixer. The [illustrated guide](docs/control-guides/sp16/README.md) covers touch gestures, encoder banks, note mapping and installation.

[![All eighteen engines in Machine's touchscreen picker](docs/control-guides/sp16/machines.png)](docs/control-guides/sp16/README.md)

The SP-16 build shares the MPC synthesis engine, 163 parameters, state and 41 factory presets. It implements [sp16plugins 0.2](https://github.com/PimpMySP16/sp16plugins) with both screen interfaces, 36 six-encoder pages and CLAP gestures. The active screen requests waveform and meter updates at about 25 Hz while sound plays, plus updates on notes and edits. The plug-in has been checked under Cortex-A9 QEMU. Real-time performance and touch response on a physical SP-16 are unverified.

On the SP-16, pitched notes with distinct CLAP IDs or channels can overlap at the same pitch. A matching off or choke targets just that note. A full wildcard release on Stop or a scene change lets pedal-held notes decay. CLAP accepts a zero-velocity strike. MIDI velocity zero still means note-off. Drum and KIT retriggers keep their original rules.

Nothing of the MPC's page is in this build: no `melodee.screen` and no pad map in its library. KIT names its sixteen pads through `clap.note-name` instead (notes 36–51, each by the slot it plays) and tells the host when a slot's machine changes. A drag on an XY diagram reports a gesture for each axis from the touch itself.

Build with the SP-16 GCC 11 softfp toolchain and its glibc 2.13 sysroot. From the repository root, with a checkout of sp16plugins beside this repository and its checker built for ARM in `build-unit/`, run

```sh
docker run --rm -v "$PWD:/work" -v "$PWD/../sp16plugins:/sdk:ro" -w /work \
    --ulimit stack=268435456 sp16-toolchain:gcc11-egl sh -ec '
    make -j2 sp16-test
    qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot /sdk/build-unit/conformance/sp16plugins-check \
        --unit -j 2 --timeout 1800 build/Machine-sp16.clap'
tools/package-sp16.sh ../sp16plugins
../sp16plugins/build/conformance/sp16plugins-check --zip build/Machine-0.2.18-sp16.1-SP-16.zip
```

`make sp16` builds just the plug-in. The contents of the ZIP, `Machine.clap` and the `Machine` folder with the guide and licences, are dragged into the stick's `Plugins` folder. The SP-16 glyphs are checked in. Regenerate them with `python3 tools/sp16-fonts.py` and Pillow only when the type changes.

The SP-16 header and pickers use the original masters from `assets/explore`. `tools/emblems.py` draws the masters of the FM TONE and PHASEBEND emblems. Each engine has a 156 × 52 print and three proportional emblems sized for the header, machine picker and slot picker. Graph lines are drawn directly at display resolution. The checked-in artwork needs no runtime image decoder.

To change one of those two emblems, edit `tools/emblems.py` and run it with Python, NumPy and Pillow. After a change to any master, run `tools/ui_preview/art.py` and copy `ui/art.h` to `mac-clap/ui/art.h` for the MPC and desktop pages. To regenerate `src/sp16_art.h` after a change to a master, build the asset compiler on a development machine with C++17, pkg-config and libpng.

```sh
mkdir -p build
c++ -std=c++17 -O2 tools/sp16-art.cpp $(pkg-config --cflags --libs libpng) -o build/sp16-art
build/sp16-art > build/sp16_art.h && mv build/sp16_art.h src/sp16_art.h
```

In the earlier [65-workload Cortex-A9 QEMU comparison](docs/sp16-performance.md), 0.2.1-sp16.6 used 11.36% fewer ARM instructions than 0.2.1-sp16.5. Modeled L1 data and instruction misses fell 27.96% and 2.90% respectively. Eight busy FM voices at 44.1 kHz averaged 138,248 instructions per 64-frame callback with the panel closed and 139,010 with it open. Repeated chord replacements with the panel open peaked at 334,905. The report includes separate measurements for drum attacks and the cases where cache misses rose.

See the [0.2.17 pitch drop measurements](docs/sp16-performance.md#fm-tone-v2-pitch-drop-0217), [0.2.16 release measurements](docs/sp16-performance.md#fm-tone-v2-air-and-release-peaks-0216), [0.2.15 width and sweep measurements](docs/sp16-performance.md#fm-tone-v2-release-and-width-0215), [0.2.14 release and sweep measurements](docs/sp16-performance.md#fm-tone-v2-motion-0214), [0.2.13 gate measurements](docs/sp16-performance.md#fm-tone-v2-gates-0213), [0.2.12 FM measurements](docs/sp16-performance.md#fm-tone-v2-decay-0212), [0.2.11 FM measurements](docs/sp16-performance.md#fm-tone-v2-decay-0211), [0.2.10 FM measurements](docs/sp16-performance.md#fm-tone-v2-routing-0210), [0.2.9 FM measurements](docs/sp16-performance.md#fm-tone-v2-response-029) and [0.2.8 voice measurements](docs/sp16-performance.md#voice-fixes-and-fm-routing-028) for callback costs.

The shared engine accepts host sample rates from 8 through 768 kHz. Activation rejects rates outside that range before allocating the PLUCK strings. The SP-16 runs at 44.1 kHz.

The ARM audio reference in `tests/fingerprint-sp16.txt` holds the same 188 scenarios as the MPC's, from the ARM build with its flush-to-zero guard and no screen. It began as 101 scenarios with the engine at `1e5cfb1` (reference binary SHA-256 `e7944b57bed0ac497d604f88f1d80ec87984932dbeb5421b62c9b77c68d8b2e8`); what each version moved since, and why, is in its commit. The A55 reference stays separate. The SP-16 panel tests cover all engines, touch and encoder input, live menu updates, partial redraws, rejected events, preset changes during gestures and smaller canvases.

## Donate

If you'd like to support the work on these plug-ins, you can donate at [ko-fi.com/hdslave](https://ko-fi.com/hdslave).

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](LICENSE.txt).

## Machines

MACHINE picks one. Data A–K then mean what that machine says. A new machine sets its
Data to its own defaults (a good sound of it), and the host is told. A saved project or a preset keeps the Data it had.

Going to KIT and back to the machine you left keeps its Data. A saved project remembers that machine; after a preset,
leaving KIT starts any machine from its defaults. A host's reset to default sets a Data knob to FM TONE's default,
whatever the machine: CLAP lets a plug-in change its defaults only while it is off.

| Machine | A | B | C | D | E | F | G | H |
|---|---|---|---|---|---|---|---|---|
| FM TONE | ALGO (1–8) | RATIO C | RATIO A | RATIO B1 | HARM ± | DETUNE | FDBK | MIX |
| PUNCH KICK | TUNE | DECAY | SWEEP | SWP TIME | CLICK | DRIVE | FM | NOISE |
| SNARE | TUNE | TONE DEC | NOIS DEC | SNAPPY | BODY | FILTER | DRIVE | – |
| CLAP | BURSTS (1–8) | SPREAD | DECAY | TONE | FILTER | ROOM | – | – |
| HI-HAT | MODE (CLOSED / OPEN) | TONE ± | DECAY | FILTER | METAL | NOISE | – | – |
| CYM/BELL | MODE (CY / CB) | TONE ± | DECAY | RING | FILTER | – | – | – |
| FM DRUM | PITCH | RATIO | INDEX | P DECAY | I DECAY | A DECAY | SWEEP | NOISE |
| RAW TONE | SOURCE (SINE / NOISE / IMPULSE) | PITCH | DECAY | SWEEP | – | – | – | – |
| TERRAIN | SURFACE (6) | X ± | Y ± | WIDTH | HEIGHT | WARP | SPIN | DRIFT |
| PHASEBEND | D | V | V ENV ± | ENV DEC | TWIN | SUB | FOLD | GRIT |
| VOWEL | TUNE ± | VOWEL | SHIFT | PULSES (1–8) | P DECAY | F ENV ± | F DEC | LENGTH |
| MALLET | TUNE ± | MATERIAL | BRIGHT | DAMP | POSITION | MALLET | NOISE | SCATTER |
| PLUCK | TUNE ± | DECAY | BRIGHT | PICK | POSITION | STIFF | BODY | TENSION ± |
| WANDER | POINTS (3–16) | AMP WALK | TIMEWALK | WILD | LOCK | SMOOTH | BOUNDS | RATE |
| PULSAR | TUNE ± | FORMANT | DENSITY | SHAPE | ENVELOPE | MASK (8) | JITTER | LENGTH |
| ORGAN | 16' | 5 1/3' | 8' | 4' | 2 2/3' | 2' | 1 3/5' | 1 1/3' |
| RESO KICK | PITCH | BEND | TIME | DECAY | ATTACK | COLOUR | PULSE | DRIVE |

FM TONE's Data I is RATIO B2, FM DRUM's is FDBK and ORGAN's is PERC (OFF / 2 FAST / 2 SLOW / 3 FAST / 3 SLOW).
RESO KICK's I and J are TONE and ACCENT. **ENGINE** is Data J, or Data K on RESO KICK: V1 / MD / AR on PUNCH KICK, SNARE,
CLAP, HI-HAT, CYM/BELL and FM DRUM, and V1 / V2 on the others. A new drum starts on V1, everything else on V2.
ENGINE takes effect on the next note. Older projects without an engine marker load on V1, including saves from the
unreleased 0.2.5 and 0.2.6 builds. A project saved since 0.2.7 remembers each engine and any inactive controls,
including a second B ratio of 0.25 on FM TONE's V1.

**FM Tone V2 in 0.2.18.** Use **A Offset** to tune the A operator between
coarse ratios. An offset of +0.25 with Ratio A at 3 gives 3.25 times the key
before Detune. **Chorus** brings out a second kind of movement. A pair of short
delays moves in opposite directions so the partials swell and recede even in
mono. Try 80% at 1 Hz with 1.15 ms of depth. Width still controls the sides.
Both A Offset and Chorus default to zero. On SP-16, tap **LFO** to reach bank 3.

Patches saved with Chorus on in the previous development build will sound
slightly different. The two delays now move around 6.53 ms instead of 6.43 ms.
The midpoint can fall between samples. This reduced the depth of the dips
around 864 Hz on a sustained bass. The timing is an estimate from recordings.

The chorus reuses adjacent samples between delay reads and still runs once
for all voices. With two bass patches at 44.1 kHz, the median extra cost of
turning it on fell from 3,772 to 1,894 ARM instructions per 64 frames with one
voice and from 3,860 to 1,982 with eight. These are Cortex-A9 QEMU counts
with the controls held fixed across builds. Actual unit timing is untested.

FM TONE V2 shares Drop Time and Sweep Time conversions across notes with
the same settings. Each note keeps its own timing. The engine also skips
temporary buffers for unmodulated wavetable reads and fixed carrier gains.

With eight simultaneous notes at 44.1 kHz, the peak attack cost per 64 frames
fell from 160,578 to 128,358 ARM instructions for Moving Bass and from
152,430 to 118,962 for Moving Bass Lite. The median during the second swell
fell by 3.2% and 5.0% respectively. These Cortex-A9 QEMU comparisons use the
same patches as `a67af57`. All 188 audio fingerprints on each ARM target
match. Across 13 other FM workloads, total instructions fell 1.14% and
modeled L1 data misses fell 18.46%. Modeled L1 instruction misses rose
19.94%.

The following pass traced most of that increase to FM Keys. Five hot
instruction lines competed for four slots in one cache set. ARMv7 now
compares the same 48 tuning bytes with NEON, avoiding a trip through the C
library for each voice. Against `4f010a3`, modeled instruction misses across
those 13 FM workloads fell from 99,552 to 78,434 (21.21% fewer). Total ARM
instructions fell 1.96% and modeled data misses fell 8.62%. The totals depend
on load addresses. Replaying the FM Keys instruction trace at both page
positions gave 359 misses at either position, down from 365 and 5,430.

On NEON builds, a series of Volume events can share up to 32 frames of
FM TONE V2 oscillator output. The amp, filter, meters and effects still
follow every event. With eight held notes and a Volume change every frame,
the peak fell from 1,046,452 to 468,137 instructions in a 64-frame block.
The busiest four blocks averaged 185,984 instructions each, down from
331,408. Both ARM targets matched all 188 fingerprints and 1,152 additional
automation renders each.

Across five separate eight-note Moving Bass windows, instructions fell
1.17% for the full patch and 1.31% for Lite. Modeled instruction misses
fell about 4% for each, while data misses rose about 10% and 15%. With one
note, the first block cost six extra instructions for either patch and the
busiest four-block average fell. Physical SP-16 timing remains unverified.

**Changes in 0.2.17.** For a sharp FM TONE V2 kick, set **Pitch Drop** in LFO
to about +6.8 octaves and **Drop Time** to 83 ms. On SP-16 tap LFO twice.
Each new note falls quickly at first and then settles on the played pitch.
This one-shot envelope leaves the LFO free. The curve is an estimate from
a recorded hit. Drop starts at zero in existing sounds. A zero time also
bypasses the fall. V1 and the separate drum engines keep their own tuning.

**Changes in 0.2.16.** Turn up **Air** on AMP before playing a long FM TONE V2 note.
After key release the bass recedes, leaving the higher harmonics exposed. The last part
of the fade dies away faster. With Width and Focus up, the sides draw in and open again.
Air starts at zero and follows the release of each key, including a sustain pedal hold.
On SP-16, tap AMP again for the six controls that shape the tail.

**Changes in 0.2.15.** Two FM TONE V2 controls shape the end of a note. Set **Release Mix**
before playing. As the amp releases, positive values move the balance toward Y and negative
values toward X. The balance settles when the level falls to a fifth of its starting value.
Any unfinished Mix Sweep continues around this moving balance. **Focus** keeps more bass in
the center and narrows the stereo image as the last notes fade. Turn up Width to hear it.
Both controls start at zero. On the SP-16, knob 6 on the two FM ENV banks replaces the Mix
shortcuts. Mix stays on VOICE. The ARMv7 build also processes the width taps four frames at
a time and shares gains across both oversamples of algorithm 7.

**Changes in 0.2.14.** FM TONE V2 adds four controls for movement within a note.
**B1 Phase** shifts the start of B1 by up to one turn. In algorithm 7 try setting A and B1
to the same frequency, then turn **Mix** slowly. At some phase settings a partial fades out
as the two outputs cancel. **Mix Sweep** makes one triangle pass around the current mix.
Positive values move toward Y first, negative toward X. **Sweep Time** sets the whole cycle.
Phase, sweep and time apply at note-on. **Width** adds a slowly moving stereo difference above
the bass and can change while playing. The summed center stays intact. Phase, sweep and width
default to zero. The previous patches, parameter IDs and V1 engine keep their existing sound.

**Changes in 0.2.13.** FM TONE V2 can hold A and the B pair independently until key release.
Choose GATE for a layer that should ring while the key is down. Give AMP RELEASE enough time to hear
the operator decay. TRIG is the default on both envelopes and keeps earlier projects sounding the same.

**Changes in 0.2.12.** FM TONE V2 algorithm 7 keeps the upper tone near its initial level longer,
then drops it faster. A and both B outputs sit lower in the mix. Check the decay and balance of saved
sounds that use 7. FM Bell has more room for chords at the same preset volume. V1, the other seven V2
algorithms, saved ratio choices and parameter IDs are unchanged.

**Changes in 0.2.11.** FM TONE V2 algorithm 7 lets A and both Bs ring longer. A LEV and B LEV
control modulation depth. The audible layers follow their envelopes even at zero modulation.
Check levels and decay on saved V2 sounds that use 7. Loading FM Bell now sets VOLUME to −18.5 dB
to leave room for eight notes. Saved projects keep their own volume. The other seven routes and
V1 retain their sound.

**Changes in 0.2.10.** On FM TONE V2, algorithm 4 now takes Y from B1. In algorithm 7, reducing B END to
zero lets both B operators fade out. Algorithms 7 and 8 use linear gain for operators heard through
their envelopes. DETUNE now raises B2. These changes apply to existing V2 projects and presets.
Check the pitch and balance of saved sounds, especially with MIX turned toward Y. V1 is unchanged.

**Changes in 0.2.9.** FM TONE V2 brings the upper harmonics in later on a swell and lets them fall away
sooner on a decay. DETUNE moves more slowly at low settings. FDBK adds more edge near the middle.
Saved V2 patches and the original six FM presets use this response with their existing controls. V1 keeps its sound.

**Changes in 0.2.8.** Resetting a Data control uses the current machine or KIT slot. ORGAN hides PERC on V1.
Turning LENGTH to INF on VOWEL or PULSAR holds the current decay level. PLUCK lets its body ring out, and
RESO KICK clears its remaining offset. On the new drum engines, turning up a layer late in a hit respects its
elapsed decay. Lowering BURSTS lets the clap finish. The MD hi-hat limits resonance at the top of its tuning range.

**Names.** 0.2.4 names each machine by its part, and by how it makes the sound where two share one. Numbers, presets and
saved projects are unchanged.

| Up to 0.2.3 | From 0.2.4 |
|---|---|
| BD / Bass drum | PUNCH KICK |
| SD, CP, HH | SNARE, CLAP, HI-HAT |
| CY/CB | CYM/BELL |
| EFM DRUM | FM DRUM |
| GND / Ground | RAW TONE |
| PHASE | PHASEBEND |
| VOX | VOWEL |
| MODAL | MALLET |
| GENDY | WANDER |
| KICK | RESO KICK |

**FM TONE**
- **Operators:** C, A, B1 and B2.
  - RATIO C, A, B1 and B2 (Data I) set their frequencies against the note.
  - DETUNE raises A and B2 at different rates. The first half gives a slow drift. The upper half moves faster.
  - HARM adds partials to C (−) or to A and B1 (+), in 26 steps with everything between: a saw built up to its eighth
    partial and thinned out again, a square, then bell-like sets. The middle is plain sines.
  - FDBK sends one operator, the one with the loop, back into itself: a saw around 40 of 127, noise from about 80.
- **Algorithms** (who modulates whom). MIX goes from X to Y:

  | ALGO | Modulation | X | Y | Loop |
  |---|---|---|---|---|
  | 1 | A → C, B2 → B1 → C | C | B1 | A |
  | 2 | A → C, B2 → B1 | C | B1 | B2 |
  | 3 | A → C, B1 and B2 | C + B2 | B1 | A |
  | 4 | B2 → B1 → A → C | C | B1 | B2 |
  | 5 | B2 → B1, B1 + B2 → A → C | C | A | B1 |
  | 6 | A + B2 → C and B1 | C | B1 | A |
  | 7 | A → C, B2 → B1 | C + A | B1 + B2 | A |
  | 8 | A → C | C + B2 | B1 | B1 |

  In 7, X adds A to C through the A envelope. Y carries B1 and B2 through their shared B envelope.
  Both taps come before LEV. In 8 the audible B operators also follow their levels.
  In 4, B1 feeds Y at a steady level even while the B envelope changes how much it modulates A.
- **FM ENV** has twelve controls for FM TONE.
  - Release Mix and Focus shape the balance and width during release. Turn up Width to hear Focus.
  - A has one envelope. B1 and B2 share the other.
  - A MODE and B MODE apply to new V2 notes. In **TRIG**, DEC starts after ATK.
    In **GATE**, the envelope holds its peak until key release, including a sustain pedal hold.
    Releasing during ATK starts the move toward END at the current level. In 7, A rings longer than B at equal DEC.
    The two modes follow [Elektron’s operator guide](https://support.elektron.se/support/solutions/articles/43000566573).
    Early release and the curve shapes are approximations. V1 ignores both switches.
  - A LEV is how deep A goes. B LEV raises B1 over its first third, hands over to B2 in the second and brings B1 back
    beside it in the last.
- **Sound:** the operators and AMP DRIVE run at twice the host's rate, with DRIVE before the filter. A tone that would
  fold back past hearing gives way instead. From 0.2.8, increasing the carrier pitch fades out high HARM partials
  before they fold back. DRIVE ramps across changes and fades in and out when switched under a held note.
- **ENGINE** (Data J): V2 is all of the above and what a new FM TONE and the presets play. V1 is FM TONE as it was up to
  0.2.4. A project saved with it opens on V1 and sounds the same to the last bit; turn ENGINE to V2 to hear it on the
  new one. In V1 one RATIO B sets both Bs, HARM bends C at + and the others at −, and only B2 has the loop.

- **Where V2 comes from:** the operators, the eight routes, what each control does, 48 kHz phase modulation and the order
  (FM, overdrive, filter, amp) follow Elektron's
  [Digitone manual, Appendix A](https://www.elektron.se/media/2026/10/Digitone-User-Manual_ENG_OS1.44_260930.pdf#page=91), its
  [article on HARM](https://support.elektron.se/support/solutions/articles/43000566560) and
  [Sound On Sound's review](https://www.soundonsound.com/reviews/elektron-digitone). HARM's partials are read off the
  drawing of the 26 waves in the manual.
- **Model choices.** At full velocity, the maximum modulation depth is 1.5 turns. For a level times envelope of
  `x`, V2 uses `0.1 x + 0.9 x⁴` of full depth before high-note limiting. In 8 the audible taps use `x`
  directly. In 7, A feeds X at 0.75 times its envelope and each B feeds Y at half its
  envelope. At envelope level `e`, the step toward END scales by `0.75 (1 − 15e/16)` for A and
  `1 − 7e/8` for B. These curves approximate the fall after the initial peak.
  On V2, a DETUNE setting of `d` from 0 to 1 raises B2’s ratio by `d⁵ / 8`. The gain and depth curves, feedback
  between the manual's two reference points, detune, high-frequency limits and algorithm 3's carrier balance
  are estimates.
- **Recording comparison.** Four bass notes from [LØSTLVLS's Digitone pack](https://lostlvls.bandcamp.com/album/free-elektron-digitone-preset-sample-pack-l-stlvls)
  informed the V2 response. We compared 0.2.8 and 0.2.9 in mono at 48 kHz with the same knob settings
  and note lengths. The largest improvement was on a slow swell, especially when both engines followed the
  same B LEV movement. A bass with chorus still differs most. This comparison covers two algorithms.
  Timing and filter settings are estimates. Additional sounds and separate fits for each version gave mixed results.
  In 0.2.10 we checked the eight routes and all 26 harmonic sets against the manual.
  Two further recordings with Y prominent confirmed the lower B1 pitch on algorithm 4.
  Three recordings informed B2 detune. The upper part of the control is an extrapolation.
  We used the same settings on 0.2.9 and 0.2.10 for 14 recordings. Mean spectral distance fell
  from 0.669 to 0.595, mostly from correcting the pitch on algorithm 4. The four original bass sounds
  changed little. The four algorithm 7 examples averaged 2.1% farther from the recordings.
  We revisited those four sounds in 0.2.11. With the same controls as before, three moved closer and
  one moved farther away. Mean distance for the four fell from 0.702 to 0.683. On the kick, the
  relative level of the low and high layers now follows the recording more closely. Matching the
  overall duration also takes AMP and note length adjustments. Those comparisons triggered both operator
  envelopes. One reference patch gates A. Effects and pitch sweeps also differ,
  so these comparisons cannot isolate the hardware's envelope law.
  In 0.2.12 those four algorithm 7 examples average 0.680. LO 31 moved farther away. On LO 29, the previous
  conversion used C’s ratio steps for A. That became audible when 0.2.11 let A through at zero LEV.
  A’s tenth step is 2.5×, giving 654 Hz on MIDI 60. The original 7× produced 1831 Hz.
  Moving the HARM midpoint by one step also removed a strong octave at 131 Hz.
  With those two corrections and the same estimated gate, release and filter attack on both builds,
  LO 29 went from 0.281 to 0.267. With the original controls it went from 0.675 to 0.673.
  The recording includes delay and reverb. These comparisons use the dry plug-in.
  In 0.2.13, gating A on LO 31 with the previous amp timing reduced distance from 0.517
  to 0.460. The fitted comparison used 40 and 180 ms operator attacks, A DEC at 240 ms, a 2.51 s
  note and 1.90 s amp release, plus revised HARM, filter and drive settings on both builds.
  Gating A reduced the fitted distance from 0.466 to 0.390. During release the error in the 196 Hz
  layer relative to the 65 Hz bass fell from 2.82 to 1.55 dB. The broadband release level error
  rose from 0.52 to 0.54 dB. The fitted patch still missed two dips before release.
  These are estimates for this recording. Earlier settings still play with both modes on TRIG.
  In 0.2.14 the 196 Hz phase reversals at 800 and 970 ms can be reproduced by starting B1
  out of phase and sweeping MIX once. Each channel of the reference has both dips.
  Adding just the two controls to the previous fit reduced spectral distance from 0.390 to
  0.375. Retuning the levels, feedback, detune, HARM, envelopes, filter and drive brought
  it to 0.272. The filter opens as its negative envelope decays. The average release
  error of the 196 Hz layer relative to the bass fell from 1.55 to 1.31 dB. This fit covers one
  recorded note. The same controls work across the keyboard.
  In 0.2.15, raising A End and retuning the operator levels and filter kept more upper
  harmonics in the release. From 3.1 to 3.6 seconds, energy above 1.5 kHz in the center
  sits 8.6 dB below total in the recording, 18.1 dB below in the previous fit and 8.5 dB
  below in this one. The two dips stay at 800 and 970 ms. The full distance fell from
  0.272 to 0.219, mostly from patch changes. On the new patch, Release Mix reduced
  the early release error of the 196 Hz layer from 3.89 to 1.25 dB. Focus brought the
  stereo difference from −24.7 to −33.1 dB relative to the center at 3.6–4.25 seconds.
  The reference measures −32.3 dB there and still has 1.8 dB more upper harmonics.
  In 0.2.16 both operator envelopes use GATE on the new fit. Air raises the cutoff of
  the existing DC blocker after the amp drops 20 dB from key-up. It bends the amp toward
  a faster fall below about −36 dB. With Focus on, the loudest releasing key also shapes
  the width of the stereo taps. These curves approximate the recording. They apply to
  any pitch and release duration. Air adds no reverb or extra voices.
  The full-note distance fell from 0.219 to 0.215. At 4.10–4.29 seconds, the center level
  after full-note matching changed from −66.9 to −76.2 dBFS against −76.7 dBFS recorded.
  Energy above 1.5 kHz moved from −8.5 to −6.1 dB relative to total, against −6.2 dB.
  The side signal is still 6.4 dB too quiet relative to the center. The 196 Hz dip at
  965 ms comes 5 ms early and is 3.5 dB deeper than the recorded dip. During early
  release the 196 Hz error rose from 1.25 to 1.54 dB.
  The recording includes effects. The original oscillator phases are unknown.
  The recordings and reference presets stay outside the repository.
- **FM kick attack in 0.2.17.** On a separate recorded hit, the strongest tone falls
  from about 2.9 kHz to 560 Hz within 10 ms. A decaying filter over a fixed pitch
  missed this motion. Pitch Drop scales the key frequency before applying the four
  operator ratios. The offset in octaves follows the fourth power of the time left
  as a fraction of Drop Time. The envelope runs once per note on the 32-frame grid.
  The fit also changes B1 phase, feedback, levels, envelopes and filter settings.
  On this hit the whole-note spectral distance fell from 0.689 to 0.249. In the 225–320 ms
  window the 98 Hz layer sits 10.94 dB below 131 Hz, against 10.62 dB recorded
  and 13.85 dB before. The attack is still high in pitch around 12 ms. This is a
  fit to one recording, and the original settings are unknown.
- **Offline comparison helper.** [Elektron’s ratio guide](https://support.elektron.se/support/solutions/articles/43000566576)
  and [the A steps](https://www.elektronauts.com/t/digitone-question-list-of-ratio-multipliers/50691)
  describe distinct multiplier lists. Run `python3 tools/fm_tone_map.py 9 63.0078125` to convert a
  zero-based A step and decoded HARM word divided by 256 to normalized Machine IDs 3 and 5.
  The 37–89 HARM range and its midpoint of 63 are inferred from the reference bank.
  Add `--a-trig 0 --b-trig 1` for a gated A and triggered B. The helper translates the two optional
  trigger flags to mode IDs 228 and 229. For intermediate ratios such as 4.75×, Machine
  uses ID 239 in ratio units alongside ID 3. Start from zero offset when the helper omits that ID.
  Check all 36 A steps with `python3 tests/test_fm_tone_map.py`.

  <details>
  <summary>V1's algorithms</summary>

  | ALGO | Modulation | Heard |
  |---|---|---|
  | 1 | B2 → B1 → A → C | C |
  | 2 | (B1 + B2) → A → C | C |
  | 3 | B2 → B1 → C, A → C | C |
  | 4 | A → C, B2 → B1 | C, B1 |
  | 5 | B2 → A, B1, C | A, B1, C |
  | 6 | B2 → B1 | C, A, B1 |
  | 7 | (A + B1 + B2) → C | C |
  | 8 | none | all four |

  MIX blends C's output with the other heard operators (or, where only C is heard, A's).
  </details>

**The drums**
- One hit at a time: a new one chokes the last over 3 ms.
- Two hits in one host block land on the same frame: the louder one plays once (a tie goes to the later).
- They ignore note-off and ring out.
- They don't follow the note's pitch; TUNE or PITCH sets it.
- **ENGINE** (Data J, of its own in every KIT slot) on PUNCH KICK, SNARE, CLAP, HI-HAT, CYM/BELL and FM DRUM, since 0.2.6:
  - **V1** is the drum as it was, to the last bit. A new drum, every older project and every older preset is on it.
  - **MD** is digital, after the Machinedrum: a click before every kick, a whistle in the snare, square-wave metal that shuts
    off instead of fading, hard clipping, and every hit the same.
  - **AR** is circuits, after the Analog Rytm: decays that hold, then end, soft overdrive, metal through a sharp ring, and no
    two hits quite alike.

  The knobs keep their names on all three. RAW TONE and RESO KICK have a V1 and a V2 instead: see [V2](#v2).

  | | MD | AR |
  |---|---|---|
  | PUNCH KICK | A fixed click for 5 ms, then a plain sine that grows out of nothing. SWEEP falls in Hz. CLICK squares the click off, or takes it and its wait away at 0. DRIVE is a hard clipper ahead of the level, so a clipped kick stays clipped as it dies | A triangle, begun nearly half a turn in; the first fifth of DRIVE rounds its corners off. The pitch stays up a moment, then falls in Hz; the level does the same and ends. CLICK is the edge of a switch, a millisecond long, and snaps the pitch up with it. DRIVE leans off the middle and is a little on at 0 |
  | SNARE | One sine an octave over TUNE. The wires are a sine at three times FILTER beaten against noise, under a short burst of plain noise | Two oscillators a fifth apart, thrown far up for the first few milliseconds. BODY brings up the higher one and the throw. A softer band of noise round twice FILTER |
  | CLAP | BURSTS all as loud, every third a little late; ROOM is a narrow band at TONE | Each hand louder than the last and uneven in time; then a short slap, and a room dying away behind it |
  | HI-HAT | Five square waves, a pulse and noise in one band, 3 to 10 kHz, that holds and then shuts. No stick | Six square waves a cymbal's distances apart through a ring at 1.6 times FILTER; the closed hat is nearly all stick |
  | CYM/BELL | The hats' oscillators in a wider band from 1 kHz, its top dying first; a bell of two sines a semitone apart, clipped | The six squares through two bands, the crash first and the low ring swelling in behind it; a cowbell of two uneven squares with a knock at the front, through a ring that DECAY outlasts |
  | FM DRUM | FM in Hz, up to eight times PITCH either way and so through zero | FM in Hz by a rounded square, far up but down only to a slow crawl backwards, so the drum all but stands still between swings. Both oscillators jump to about five times their pitch for 4 ms. SWEEP also picks the drum: at 0 a hard-driven snare whose FM dies away, from a third up a kick that holds and keeps a little FM |

- **How near they are.** MD and AR were fitted to references. This is the mean difference in dB between a reference's spectrum
  over time and ours, once ours has the knob settings that come nearest (35 references for MD, 42 for AR, the same search for each):

  | | PUNCH KICK | SNARE | CLAP | HI-HAT | CYM/BELL | FM DRUM |
  |---|---:|---:|---:|---:|---:|---:|
  | MD | 1.3 | 2.7 | 4.1 | 2.6 | 4.3 | 0.9 |
  | AR | 3.7 | 3.6 | 3.1 | 2.6 | 4.6 | 5.5 |

  For scale, two recordings of the same Rytm kick at slightly different settings are 3.7 to 4.5 apart, and noise alone keeps two
  hits of one drum 1.3 to 4 apart, so AR's clap and hats are about as near as this can show. AR's FM DRUM is the least close: 3.6
  and 5.1 on the Rytm's two FM kicks, 3.3 to 8.3 on its eight FM snares. The far ones went through the Rytm's own filter, or seem
  to need a PITCH or RATIO that our knobs don't reach.

  | Time to 50% / 90% of a hit's energy | V1 | MD | its reference | AR | its reference |
  |---|---:|---:|---:|---:|---:|
  | Kick preset | 25 / 68 ms | 25 / 83 ms | 24 / 94 ms | 41 / 114 ms | 52 / 122 ms |
  | Snare | 9 / 31 ms | 15 / 48 ms | 15 / 51 ms | 12 / 36 ms | 11 / 34 ms |
  | Clap | 33 / 52 ms | 21 / 33 ms | 24 / 37 ms | 37 / 67 ms | 28 / 55 ms |
  | Closed Hat | 1 / 5 ms | 29 / 52 ms | 25 / 46 ms | 2 / 23 ms | 3 / 23 ms |
  | Open Hat | 21 / 69 ms | 187 / 334 ms | 191 / 350 ms | 73 / 219 ms | 81 / 229 ms |
  | Cymbal | 65 / 216 ms | 64 / 223 ms | 77 / 270 ms | 47 / 257 ms | 40 / 181 ms |
  | Cowbell | 4 / 13 ms | 16 / 56 ms | 14 / 43 ms | 18 / 100 ms | 27 / 121 ms |

  The length is a knob, so that table shows the shape and size of a hit, not a match.
- **Where MD comes from:** measurements of [OP-XY-MNMD](https://github.com/mmockett/OP-XY-MNMD) (MIT), a model of the Machinedrum's
  drums that its authors fitted to the machine's own firmware. We measured what it plays and took its published figures, not its
  code. The [Machinedrum manual](https://www.manualsdir.com/manuals/657170/elektron-machinedrum.html?page=97) describes the machines.
- **Where AR comes from:** 49 [recordings of an Analog Rytm](https://www.kvraudio.com/forum/viewtopic.php?t=420016) with its effects
  and compressor off, by Lars-Erik Johansson. We measured them; none of their sound is in the plug-in. The
  [Analog Rytm manual](https://www.manualsdir.com/manuals/657159/elektron-analog-rytm.html?page=95) and
  [Sound On Sound's review](https://www.soundonsound.com/reviews/elektron-analog-rytm) describe the machines.
- **What is inferred:** MD has not been compared with a recording of a Machinedrum, only with that model. The Rytm recordings do not
  say where its knobs were, so how our knobs' travel compares with either machine's is a guess. No circuit is modelled part by
  part. On MD and AR a DECAY is the time to about −40 dB, where V1's is to −60 dB, so the same knob gives a longer hit.

**The second barrage**
- **TERRAIN:** a point orbits a surface once a period (RIPPLE, SADDLE, LATTICE, DUNE, KNOT or CRATER), on an
  ellipse WIDTH by HEIGHT round (X, Y). The height under it is the sound. WARP packs the hills closer, SPIN turns the
  ellipse, and DRIFT lets its centre wander.
- **PHASEBEND:** a cosine read through a phase bent at the point (D, V). V above D gives a formant. V ENV sweeps V; TWIN
  adds a mirrored, detuned copy; SUB an octave below; FOLD wavefolds; GRIT holds samples.
- **VOWEL:** each period starts PULSES sin² pulses at a formant, each softer by P DECAY, then silence. Two of them,
  VOWEL's formants (A, E, I, O, U and between), make a vowel. SHIFT moves the formants and F ENV sweeps them.
- **MALLET:** twelve resonating modes. Their ratios come from MATERIAL: a string's harmonics, a bar's, a drum skin's,
  a bell's. They're struck by a mallet (MALLET soft to hard) and NOISE. BRIGHT tilts them, DAMP shortens them,
  POSITION is the strike point, and SCATTER pulls the modes off their ratios. Where BRIGHT and POSITION add up to a
  louder strike than the default's, it's scaled back to it; NOISE eases off toward its top.
- **PLUCK:** Karplus-Strong. A burst of noise (PICK its brightness, POSITION a comb) goes round a damping filter
  (BRIGHT) and a loss (DECAY). STIFF stretches the overtones, BODY rings a wooden box, and TENSION starts the note
  sharp or flat and lets it settle. The line allows for what BRIGHT's filter and STIFF delay at the note's own pitch,
  so it stays in tune at any setting.
- **WANDER:** the waveform is POINTS breakpoints. Every few periods (RATE), each point's level and time take a random
  step (AMP WALK, TIMEWALK; WILD gives the steps heavy tails; BOUNDS are the walls they bounce off). LOCK holds the
  pitch at the note, and SMOOTH curves the lines.
- **PULSAR:** a pulsaret is one cycle at FORMANT times the note. SHAPE takes it from sine to saw to square to noise,
  and ENVELOPE from flat to falling to a bell. It's fired at the note, or up to eight octaves below it (DENSITY: from
  tone to a rhythm). MASK leaves some out; JITTER moves them.
- **ORGAN:** eight drawbars, 0–8 each, 3 dB a step, plus a key click. PERC (V2 only) strikes the 2nd or 3rd harmonic and
  lets it die away; keys added while others are held don't strike it again. The LFO on PITCH is its vibrato.
- **RESO KICK:** a resonator struck by a pulse (COLOUR from a clean click to a noisy burst, PULSE its level). Its PITCH is
  bent down from BEND octaves over TIME. Then come the amp (ATTACK, DECAY), DRIVE and TONE. ACCENT sets how far the
  velocity reaches and how hard it pushes the drive.
- **On their own,** the new machines follow the note, eight at once:
  - TERRAIN, PHASEBEND, VOWEL, MALLET, PLUCK, WANDER, PULSAR and ORGAN use AMP RELEASE when you lift a pad, like FM TONE.
  - RESO KICK plays one hit at a time, PITCH at C2 and the note moving it from there.
- **VOWEL and PULSAR** have a LENGTH of their own. Its top is INF, held until note-off.

<a id="v2"></a>
**V2 of RAW TONE, the second barrage and RESO KICK** (since 0.2.7)

The descriptions above hold for both engines, and the knobs keep their names and ranges. V2 starts each period where it falls
between two samples, runs what bends, folds or breaks off at twice the host's rate, and moves every knob in a line instead of
steps. Then, machine by machine:

| | V2 |
|---|---|
| RAW TONE | SWEEP moves the noise and the impulse too. The noise goes through two poles with a little ring at PITCH, and the impulse is one smooth beat of a wave at PITCH. A hit holds for the first tenth of its DECAY |
| TERRAIN | WARP gives way on notes too high for it. DRIFT wanders smoothly and brings in a second point, a few cents off the first |
| PHASEBEND | On a high note the bend moves off its corner before it would fold back. GRIT holds for any length, not whole samples |
| VOWEL | A third and a fourth formant, each with its own loudness in each vowel, and breath that comes with each period. A burst that outlasts its period dies away under the next one instead of being cut off. The pitch is never quite still |
| MALLET | Twenty-four modes: each of MATERIAL's twelve is a pair a little apart, so a note moves as it dies. The bar is cut like a marimba's. The higher a mode, the sooner it goes, on wood and skin more than on a bell. A soft mallet touches for longer |
| PLUCK | Two strings a cent apart, one of which dies sooner, so a note falls fast and then sings on. High notes keep their top. BODY is four of a guitar's resonances |
| WANDER | A point takes its step as the line sets off for it, so the wave never jumps |
| PULSAR | Pulsarets have edges rounded over two samples, and one that JITTER brings early no longer cuts the last one off |
| ORGAN | Ninety-one tonewheels geared to the scale. Two keys that want the same wheel get the same wheel, and past the last one a drawbar folds back an octave. A key closes its contacts one after another, which is the click. The twelve lowest wheels are cut square, so the bottom notes have an edge, and a key with many drawbars out leans on a soft limiter. PERC |
| RESO KICK | The resonator leans on its own limiter while it is loud, so the note rounds off as it dies. DRIVE takes one side before the other. TONE falls twice as steeply. ACCENT also strikes harder, not only louder |

- **Velocity** changes the tone on V2, not only the level: TERRAIN warps less, PHASEBEND bends and folds less, VOWEL loses its
  upper formants and gains breath, MALLET is struck softer, and never twice in quite the same place, PLUCK is picked softer,
  and WANDER and PULSAR are mellower. At full velocity all of them are as the knobs say. On ORGAN, whose keys are switches,
  and on RAW TONE it is the level alone.
- **DRIVE** (AMP) runs at twice the host's rate on V2, and on the drums' MD and AR. With it all the way up, PHASEBEND's saw
  has its false tones at −30 dB on an A5, where V1 has them at −16. Turned on or off under a note, it fades across.
- **False tones** are what a tone leaves between its harmonics. On a held A5 (880 Hz) at 48 kHz, against the tone itself:

  | | V1 | V2 |
  |---|---:|---:|
  | TERRAIN, DUNE at full WARP | −33 dB | −87 dB |
  | PHASEBEND's saw | −15 dB | −63 dB |
  | PULSAR's plain train | −18 dB | −47 dB |

- **Level.** At their defaults V2 is within 1.5 dB of V1 on TERRAIN, PHASEBEND, WANDER, PULSAR, ORGAN and RESO KICK,
  but for the lowest two octaves, where TERRAIN and ORGAN are up to 3 dB louder. RAW TONE and high VOWEL notes are about 3 dB
  louder. MALLET goes from 3 dB softer to 5 dB louder with the note, because V1 is uneven from key to key. V1's PLUCK fades
  away toward the top keys and V2's does not: it is 4 dB louder at C4 and 14 dB at C7.
- **Presets.** Those of RAW TONE and TERRAIN to RESO KICK, Kit Explorer, and RAW TONE on Kit's last pad play V2 now. Set ENGINE to V1 to hear one as it was.
- **Older projects** open on V1 and sound as they did. If one changes MACHINE as it plays, by automation, the machine it
  changes to starts on its default engine, as a new one does: V2 for these ten.
- **Where V2 comes from:** the tonewheels' gears are [Electric Druid's table](https://electricdruid.net/?p=316) of a Hammond's,
  and PERC follows [Sound On Sound](https://www.soundonsound.com/techniques/synthesizing-hammond-organ-effects). The body is
  measured from [a guitar](https://www.acs.psu.edu/drussell/guitars/hummingbird.html), and the string is an
  [extended Karplus-Strong](https://ccrma.stanford.edu/~jos/pasp/Extended_Karplus_Strong_Algorithm.html) one.
- **What is inferred:** VOWEL's upper formants, their loudness and how both follow velocity, the spread of MALLET's pairs and how fast each mode dies,
  PLUCK's second string, and RESO KICK's limiter and lean. They were set by measurement and choice. None was compared with a
  recording of an instrument.

**KIT**
- Pads 1–8 (notes 36–43) play slots 1–8, and pads 9–16 (44–51) play them again. Every bank plays the same eight
  (see [Pads and banks](#pads-and-banks)).
- A slot may also be MALLET, PLUCK, VOWEL, PULSAR or RESO KICK, played at C3 moved by its TUNE.
- MALLET and PLUCK slots ring out as one-shots when you lift the pad.
- Each slot has its own machine, Data A–K (ENGINE included), LEVEL and PAN.
- A slot's new hit chokes only itself. A closed HI-HAT also chokes the open ones. On one frame the louder hit on a
  slot plays, and a closed hat beats an open one struck with it, whichever came first. On a VOWEL or PULSAR slot an
  off between two hits on one frame lets the second play held, as on the pitched machines.
- The default kit: kick, snare, clap, closed and open hats, cymbal, an FM tom, a ground tone.

## Pads and banks

Machine has no sequencer: the track's pads play it. Since 0.2.0 it carries a drum map, so hdslaveOS plays its
track's 16 pads as Drums: pads A01–A16 send notes 36–51 whatever the track's octave, key or scale, and the Keys page
names them ("Kit 1 C2" … "Kit 8 D#3": the KIT slot and the note each pad plays). − / + then move the **bank**
(B 52–67, C 68–83, D 84–99) instead of the octave.

Machine has no step pads, so a note plays what it played before 0.2.0; only notes that were silent changed:

| Machine | Bank A (36–51) | Banks B–D and any other note |
|---|---|---|
| FM TONE, TERRAIN, PHASEBEND, VOWEL, MALLET, PLUCK, WANDER, PULSAR, ORGAN | C2–D#3 | Every note at its own pitch, as before: bank B's pad 1 (52) is E3, 16 semitones above pad 1 |
| RESO KICK on its own | PITCH at C2, a semitone a note | The same, as before |
| PUNCH KICK, SNARE, CLAP, HI-HAT, CYM/BELL, FM DRUM, RAW TONE on their own | The drum | The drum, as before |
| KIT | Pads 1–8 slots 1–8; pads 9–16 slots 1–8 again (new) | Pad (note − 36) mod 16 plays slot pad mod 8, the same hit (new) |

**Pad lights.** Since 0.2.3, on a host with the screen SDK's `pads()` (hdslaveOS and Melodee 1.1), KIT gives each pad
its slot's machine's colour: the slot in hand full, the others at 30 %, a pad full as it strikes. Every other machine
leaves the pads to the host. The colours are the **Drums** pad layout's: another layout, picked on the Keys page, plays
other notes under them. Not yet run on the MPC.

What it replaced, in 0.2.0:
- KIT played 36–43 and nothing else. Pads 9–16, every other bank and every other note were silent. They now play
  one of the eight slots, the very same hit as bank A's pad for it.
- On KIT, a note-off and a choke read their note the same way, so a held VOWEL or PULSAR slot lets go on any bank's
  key for it.
- Every other machine plays every note exactly as 0.1.7 did, to the bit.
- Saved projects keep their parameters, presets and state.
- The desktop build in `mac-clap/` keeps its own copy of the engine: KIT plays 36–43 only there. It has no drum map.

## The voice section

- **FILTER:**
  - FREQ, RESO, TYPE (low, high or band pass; zero-delay feedback);
  - ENV, ±7 octaves from its own envelope (ATTACK, then DECAY).
- **AMP:**
  - ATTACK opens the amp, HOLD keeps it fully open, and DECAY fades it to silence. At DECAY = INF the amp stays open
    while you hold the pad. Set a finite DECAY to hear HOLD delay the fade.
  - RELEASE fades a gated note from its current level when you lift the pad. For longer tails on MALLET, turn down
    its DAMP. On PLUCK, turn up the string's own DECAY (Data B).
  - DRIVE (soft clip) and VOLUME (0 dB at three quarters).
- **LFO:**
  - SPEED (0.05–30 Hz) and DEPTH (±).
  - WAVE: TRI, SAW, SQR, S+H or SINE.
  - DEST: PITCH (±1 octave), FREQ (±4 octaves), AMP, or DATA A–H.
- **MIDI:**
  - The mod wheel deepens the LFO; pitch bend is ±2 semitones.
  - CC 64 is the sustain pedal: notes let go under it sound on until it lifts (striking a held key again lets
    its earlier note go). CC 121 (reset all controllers) centres the bend and wheel and lifts the pedals.
  - Ties and slides (CC 68 / CC 84 naming the held key) move a pitched machine's sounding note to the next
    key with no new attack: a tie at once, a slide gliding over about 60 ms.
  - CC 123 (all notes off) releases every note; CC 120 (all sound off) stops them at once.
  - A key played again before its note-off lets go of the note it was playing. Melodee sends a key's repeats with
    one note-off at the end, so before 0.1.1 a held tone stacked copies of itself (hollow, combed, different each time).
  - Melodee gives every MIDI event of its 128-frame block the block's first frame, so (since 0.1.7):
    - the same key twice on one frame plays the louder hit once (a tie to the later), on every machine. On a pitched
      machine an off between them (a note shorter than the block, then a pad on its key) lets the second play held,
      as it would alone;
    - a note on and off on one frame (a note shorter than the block, such as a fast arpeggio's) plays to the end of
      the 32-frame step it started in, then releases from where its attack got. Before, a gated machine let it go
      before its first sample, and it was silent;
    - a note choked on the frame it was struck (CC 120 with it, a host's choke, a note stolen by a ninth) never
      sounds. Before, it played its 3 ms choke fade at full level.
  - A note-off or choke with a host's note id lets go of that note alone; Melodee's (no id) of all the key's.
- **Data at a note's own frame** (a step's automation, ahead of its note) play in that note: RESO KICK's ACCENT, WANDER's
  POINTS, PLUCK's pick and MALLET's mallet take the step's value, not the step before's (0.1.1).
- **Gain and pan** glide across each 32-frame step, so LFO→AMP and level or pan automation don't step.
- **The filter:**
  - A voice ends when its machine is done and the filter has rung out, so a resonant filter is never cut off.
  - A voice's first step takes the filter envelope from its first sample, so a hit sounds the same wherever it lands.
  - Going into or out of bypass (fully open and flat) crossfades across a 32-frame step.
- **TERRAIN and PHASEBEND** start mid-wave, so they fade in over 1 ms rather than click. VOWEL and PULSAR (unipolar
  pulses) settle their offset over the first 10 ms or so, as an AC-coupled output does.
- **A voice choked by a new machine** plays out its 3 ms fade with its own sound, never the new machine's. One struck
  on that frame never sounds.
- **A preset or a project loaded while notes sound** makes no click (since 0.2.3). Notes a new machine stops keep their
  own filter, DRIVE and envelopes for that fade too. Notes of the same machine play on with the new values: a copy with
  the old ones fades out across a 32-frame step as they come in.

## Presets

Default, FM Keys, FM Bell, FM Bass, FM Pad, Acid FM, Kick, Long Kick, Snare, Clap, Closed Hat, Open Hat, Cymbal,
Cowbell, FM Tom, Ground Sine, Kit, Terrain Drone, Terrain Bass, Phase Lead, Phase Acid, Vox Choir, Vox Knock, Marimba,
Gong, Pluck Harp, Pluck Bass, Gendy Insects, Gendy Buzz, Pulsar Rhythm, Pulsar Formant, Drawbar Organ, Full Organ,
Resonator Kick, Boom Kick, Kit Explorer (RESO KICK, the new machines and the drums in one kit), Kit Low Wire Alt,
Kit Chrome, Kit Ember, Moving Bass, Moving Bass Lite.

**Moving Bass** and **Moving Bass Lite** use FM TONE V2 on algorithm 1. Hold MIDI note 48 for a beat
or two to hear the dip and second swell over the bass. Moving Bass uses a little feedback on A.
Lite shapes the upper harmonics with HARM and leaves the feedback loop off to save CPU.
Both use a short pitch fall and chorus. They share the same controls as other FM TONE patches.

**Kit Chrome** has every slot on MD: a short hard kick, a cracking snare, a clap on the grid, closed and open hats, a cymbal, a
bell and an FM tom. **Kit Ember** has every slot on AR: a long round kick, a driven snare, a looser clap in a room, and the same
parts in rounder metal.

**Kit** keeps the original drum sounds. Select **Kit Low Wire Alt** to switch to the alternate kit. It puts a longer kick, a pitched snare, a tight clap, closed and open hats, a cymbal and two FM toms on
pads 1–8. It is on V1. The tuning, decay and tone were fitted against measurements of drum-machine
one-shots. The plug-in needs no sample files. To compare it with the original Kit, play the same pattern on both.
At 48 kHz the kick reaches 90% of its energy in 124 ms and the open hat in 229 ms, up from 68 and 71 ms in Kit.
The closed hat still cuts off the open one. The two toms peak near 162 and 228 Hz.

**Output levels.** The instrument has no limiter. In an offline SP-16 render at full velocity, the default FM triad reached +2.28 dBFS and FM Keys reached +0.40 dBFS. Eight notes on FM Bell reached −4.45 dBFS at the preset volume, compared with −2.85 dBFS in 0.2.11. The earlier Pulsar Rhythm measurement was +7.4 dBFS on the same triad. Eight pads struck together reached +11.2 dBFS on Kit and +6.9 dBFS on Kit Chrome. Leave headroom before the mixer and effects. See the [SP-16 volume settings](docs/control-guides/sp16/README.md#leave-room-for-peaks) for tested starting points.

## The screen

Machine draws its own page through Melodee’s official screen extension (`src/melodee_screen.h`). The
page itself is `ui/`, built in when `ui/` is there (`make`; `make UI_DIR=...` for another copy). It shows:
- the machine across the top;
- the parameters as rows beneath it, grouped (MACHINE, FM ENV, SLOT, FILTER, AMP, LFO);
- a side panel that draws the group under the cursor;
- K1–K3's cards at the foot.

The controls:
- **Wheel:** moves the cursor.
- **Push:** edits the row under the cursor.
- **Minus / Plus:** jump a group.
- **K1–K3:** turn the cursor's row and the two after it.

`src/machine.cpp` builds the page's rows from the parameters. The page's edits become values the host is told to read
again, and wake the plug-in if it is asleep, so an edit made while stopped takes effect at once. The page asks for
paints while something moves, and the sound asks while it plays.

## Build and test

```sh
./build.sh          # builds build/Machine.clap and runs the tests, in Melodee's Linux arm64 build image
./build.sh sanitize # the host tests against an ASan + UBSan build
tools/bench.sh      # instructions a 128-frame block takes, per patch (callgrind)
```

**`tests/host.cpp`** loads the plug-in as a host does and checks:
- parameters, their ids and text;
- state and the 41 presets;
- FM TONE's pitch, ratios, bend, sustain and release, velocity, FM ENV trigger and gate modes, the eight algorithms and polyphony;
- FM TONE's V2: HARM's and FDBK's partials, what folds back on a bright high note, no offset from detuned operators,
  and the same output at any block size in every algorithm; projects from before it opening on V1, unchanged;
- every drum machine sounding, ending and choking;
- the drums' three engines: new drums, older projects and older kits on V1, unchanged; on MD and AR, hits that end wherever they
  start, ENGINE turned under a hit, MD's kick the same every time and AR's not, its click ahead of the drum, the hats'
  weight and shape, no offset behind the kick's DRIVE, and the same output at any block size at three rates;
- the other ten machines' V2: older projects and kits on V1, unchanged, whatever a host had left in the Data they did not
  use; notes that end wherever they start; the same output at any block size at three rates; the top of the keyboard from
  8 to 768 kHz; the false tones in the table above; no step when PULSAR's pitch or FORMANT or RESO KICK's TONE moves;
  PLUCK never hearing an earlier note's string; ORGAN's shared wheels in step, after a bend too, the edge on its low notes,
  and PERC on the first key only; a soft note mellower than a hard one;
- the filter, DRIVE and amp of every second engine (V2, MD and AR) with all of it moving: the same output at any block
  size, no step when DRIVE comes on or goes off, and what DRIVE folds back on a bright note;
- the second barrage on the note (by zero crossings or by period), ending once let go, and RESO KICK's octaves and
  ACCENT;
- PULSAR's rhythm;
- a new machine's Data reset (all eleven), and what a host's reset puts back;
- KIT's keys, pan, hat choke and its new slot machines;
- the same output at any block size for every machine;
- 180 random and extreme patches staying finite, every machine at 22.05, 44.1, 48, 96 and 192 kHz;
- every pair of machines switched while notes sound (and KIT's slots), staying finite;
- MALLET in tune in the bass at 48 and 96 kHz; the same brightness at 96 kHz as at 48;
- MALLET and PLUCK amp attack, hold, decay and release, including their one-shot behavior in KIT;
- no click from the filter coming back from bypass, nor from a stolen voice;
- no click from a preset loaded over a held note (170 pairs), the same output at any block size with the load inside a
  32-frame step, and nothing changed by loading the same preset again;
- PLUCK's low notes at 96 kHz;
- every parameter's text read back as itself (each Data under each machine);
- the host's copy of a Data value right after a machine change in the same block;
- a machine change's Data resets, and a Data value told back after one, kept when a host refuses them (its event
  queue full) or flushes with no queue, then told once with their current values and still unrecorded, after the
  next call's own events (a value the host set meanwhile is the last it hears), with a request to be run again
  (never a flush asked from inside a flush that had no queue);
- a key played again before its note-off (striking alone, not stacked), and note-offs and chokes by note id;
- two hits on one frame (the louder plays; KIT's closed hat beats an open one either way round), the sustain
  pedal, ties and slides (CC 68/84), CC 121, a velocity-0 note-on's own note id, refused future-version states
  and zero sample rates, and a process call with nowhere to write;
- on the gated machines, the same key twice on one frame (the louder plays, the later quieter hit to the bit not at
  all; on, off, on plays the second held, as alone), a note on and off on one frame (it sounds about as one held for a block, at any block size, let go by its
  off, the pedal or CC 123), and on the drums, KIT and the gated machines a hit choked on its own frame (CC 120, a
  choke, Melodee's CC 120/123 storm) staying silent, and a ninth note on one frame stealing the first before it sounds;
- a Data value set at a note's own frame playing in that note (RESO KICK, PLUCK, MALLET, WANDER, FM TONE);
- with the screen built in, the page: it paints, K1–K3 follow the cursor, edits change parameters, and the machine
  changes from its own row.

It also writes demo renders to `build/demo/`.

**`tests/fingerprint.cpp`** hashes every output sample of 188 fixed scenarios against `tests/fingerprint.txt`. Work
meant to keep the sound must leave them as they are; `make fingerprint-update` records a meant change.

**MPC build cost** in instructions per 128 frames at 48 kHz. These are four-second Callgrind runs using the `tools/bench.sh` workloads. For the ten switchable tones, `build/bench NAME 4 0` runs V1 and `1` runs V2. The core share is an estimate for a 1.8 GHz Cortex-A55 at one instruction per cycle. Hardware timing remains unverified.

| Patch | V1 | V2 | Change | Estimated core share, V1 → V2 |
|---|---:|---:|---:|---:|
| Eight held FM voices with filter, LFO and drive | 193,988 | 176,376 | −9% | 4.04% → 3.67% |
| FM Keys triad struck once per second | 82,087 | 66,223 | −19% | 1.71% → 1.38% |
| RAW TONE, eight notes struck once per second | 4,823 | 4,066 | −16% | 0.10% → 0.08% |
| RESO KICK every sixteenth note | 24,383 | 19,707 | −19% | 0.51% → 0.41% |
| WANDER with eight voices | 101,945 | 72,953 | −28% | 2.12% → 1.52% |
| PULSAR with eight voices | 112,700 | 77,382 | −31% | 2.35% → 1.61% |
| TERRAIN with eight voices | 125,572 | 132,067 | +5% | 2.62% → 2.75% |
| ORGAN with eight voices | 124,306 | 70,593 | −43% | 2.59% → 1.47% |
| VOWEL with eight voices | 135,679 | 111,335 | −18% | 2.83% → 2.32% |
| PLUCK with eight voices | 140,744 | 103,083 | −27% | 2.93% → 2.15% |
| PHASEBEND with eight voices | 144,700 | 112,907 | −22% | 3.01% → 2.35% |
| MALLET with eight voices | 156,564 | 95,070 | −39% | 3.26% → 1.98% |

KIT playing a busy groove takes 40,361 instructions a block with every slot on V1, 34,386 on MD and 28,567 on AR
(0.84%, 0.72% and 0.60% of a core). RAW TONE uses V2 in the MD and AR runs. Silence takes 3,392.

The V2 and KIT measurements use 0.2.18. The V1 columns are historical comparisons.
The V1 figures for both FM rows predate 0.2.5.
TERRAIN V2 uses 5.2% more than the V1 reference on MPC. It follows two points at twice the sample rate when DRIFT is nonzero.

The page costs the audio thread nothing but a 128-sample copy a block. On the screen thread, a full repaint is about
390,000 instructions (TERRAIN's surface about 480,000), so 0.2–0.3 ms on the MPC. The plug-in asks for at most 30
paints a second, and only while something moves; most of them redraw just the meters and the scope.

The engine reuses Data values, shared coefficients, FM tuning and MALLET resonator shapes when their inputs hold. In an earlier ORGAN test using one-frame host blocks (`build/bench flood`), the per-voice coefficient cache reduced work from 730,542 to 559,826 instructions per 128 samples. The table above uses normal 128-frame blocks.

## Install

Copy `build/Machine.clap` to `Melodee/Plugins/hdslave/hdslave Machine.clap` on the card. Then pick it on an
empty track: Stage, Plugin, hdslave, hdslave Machine. It needs only libc and libm.

Copy `assets/picker.png` beside it as `hdslave Machine.png`: hdslaveOS 1.1 shows it in the Plug-ins picker. Other hosts
ignore it.

Not tried on the MPC Sample yet. The 0.2.0 drum map and banks are checked by the host tests, and the map by
Melodee's own reader; nobody has played them on the MPC.
