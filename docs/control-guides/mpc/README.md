# Machine controls on MPC Sample

Select one of 18 engines. Its Data controls change with the engine, then feed the shared voice section.

The pictures show version **0.2.1**. Several [machine names](../../../README.md#machines) changed in 0.2.4.
FM Tone gained Ratio B2 and Engine in 0.2.5. Six drums gained Engine in 0.2.6, followed by the remaining ten machines
and Organ's Perc control in 0.2.7. Engine changes take effect on the next note. Turn the wheel to select a row.
Push to edit. Minus and Plus jump between groups. Each machine supplies its own Data labels.

[![Machine on MPC Sample with labeled controls](overview.webp)](overview.webp)

<details>
<summary>Read the image labels as text</summary>

**Select an engine and shape its voice**

| Control | What it does |
| --- | --- |
| Machine | Select this row and turn K1 to load an engine. Its Data labels change immediately. |
| Engine controls | The wheel selects a row. On FM Tone, Ratio C tunes the carrier relative to the key. |
| Knob assignments | K1 changes the selected row. K2 and K3 change the following rows. |
| Current engine | The header identifies the sound engine and its place in the list of 18. |
| FM routing | The lines show which operators modulate others in the selected algorithm. |
| Output | The output meter follows the current voice level. |

</details>

## Parameter sheets

[FM TONE through FM envelopes and shared voice controls](#controls-01) · [BD through HH](#controls-02) · [CY/CB through KIT · eight slots](#controls-03) · [TERRAIN through VOX](#controls-04) · [MODAL through GENDY](#controls-05) · [PULSAR through KICK](#controls-06)

<a id="controls-01"></a>

## FM TONE through FM envelopes and shared voice controls

[![Machine control assignments for FM TONE, FM envelopes and shared voice controls](controls-01.webp)](controls-01.webp)

<details>
<summary>Read the image labels as text</summary>

**FM TONE**

| Control | What it does |
| --- | --- |
| How to use it | Select FM TONE on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · ALGO | Choose how the four FM operators feed one another. |
| K2 · RATIO C | Tune operator C relative to the played pitch. |
| K3 · RATIO A | Tune operator A relative to the played pitch. |
| K1 · RATIO B (now RATIO B1) | Tune operator B1 relative to the played pitch. |
| K2 · HARM | Add partials to C (−) or to A and B1 (+). |
| K3 · DETUNE | Raise A and B2 at different rates on V2. |
| K2 · FDBK | Feed an operator back into itself for brighter FM tones. |
| K3 · MIX | Move between the algorithm’s two outputs. |
| RATIO B2 (0.2.5) | Tune operator B2 relative to the played pitch. |
| ENGINE (0.2.5) | V2 is the current sound. V1 is the one up to 0.2.4, which older projects keep. |

V2 takes Y from B1 in algorithm 4. Since 0.2.11, algorithm 7 lets A and both B operators ring even with **FM A Level** or **FM B Level** at zero. Those controls set modulation depth. Turn **MIX** to X to hear A with C, or to Y to hear both Bs. Set the corresponding **End** to zero and lower **Decay** for a shorter note. A rings longer than B at the same setting. In 0.2.12 the layers start quieter and fade gently at first, then more quickly. Raise **End** to keep a layer audible.

The bottom half of **DETUNE** gives finer control over slow beating. **FDBK** adds more edge near its midpoint.

Check levels on saved V2 patches that use 7. **FM Bell** now loads with **VOLUME** at −18.5 dB to leave room for chords. Solo notes will be quieter. Saved projects keep their volume.

**FM movement in 0.2.14**

In FM Tone V2 scroll past Engine to **B1 Phase** and **Width**. B1 Phase sets where B1 starts its cycle at each strike. Width spreads the upper frequencies in stereo. The LFO rows **Mix Sweep** and **Sweep Time** move Mix once per note without taking over the regular LFO. Try a negative sweep with a one-second cycle on algorithm 7. Listen for the two paths to cancel and reinforce each other as the balance changes. Re-strike after changing the phase or sweep.

**FM Tone V2 motion in 0.2.18**

Try **Moving Bass** and hold MIDI note 48 to hear a dip followed by a second swell. **Moving Bass Lite** uses the same algorithm with operator A feedback off to save CPU.

In **LFO**, scroll past **Drop Time**. **A Offset** adds up to ±0.5 to Ratio A
before Detune. Try 3 with +0.25 for 3.25×. **Chorus** blends in two moving
delays above the sub bass. Start at 80 with **CH Rate** at 1 Hz and **CH Depth**
at 1.15 ms. Set Chorus to zero to bypass it. Width is independent.

**Pitch drop in 0.2.17**

In FM Tone V2, scroll past **Sweep Time** in **LFO**. Raise **Pitch Drop** from zero to start each note high and let it fall to the key. Set **Drop Time** to 80 ms and play a low note. Try +2 octaves for a softer knock or +7 for a sharp click. Strike again after each change. Both controls are independent of the regular LFO.

**Air in 0.2.16**

On **AMP**, set **Air** before playing an FM TONE V2 note. Try a two-second amp release and compare Air at 0 and 100. The bass falls away first and the last fraction fades faster. With **Width** and **Focus** up, listen for the stereo image to open again just before the sound ends. Sustain postpones the effect until the note actually releases.

**Release and stereo focus in 0.2.15**

In **FM ENV**, set **Rel Mix** before striking a note. Release the key to bring up the Y path with positive values or the X path with negative values. Try +40 with algorithm 7, Mix near X and a long amp release. With Width up, increase **Focus** to center the bass and bring the left and right channels closer together as the last notes fade. Both controls start at zero.

**FM envelopes and shared voice controls**

Since 0.2.13 scroll past **B Level** for **A Mode** and **B Mode**. Select A Mode to put both controls on K1 and K2. The pictures and knob labels below show the earlier layout. The modes apply at the next V2 note. **TRIG** starts decay immediately after attack. **GATE** sustains until key release or pedal up. B1 and B2 share B Mode. Use a long amp release to hear the change. V1 ignores both modes.

| Control | What it does |
| --- | --- |
| How to use it | FM Tone has dedicated A and B modulator envelopes. Filter, amplifier and LFO settings shape the voice after its engine. |
| K1 · FM A Attack | Set how quickly the modulator envelope rises. |
| K2 · FM A Decay | Set the time it takes to fall to its end level. |
| K3 · FM A End | Set the level the modulator envelope decays to. |
| K1 · FM A Level | Set the strength of the modulator. |
| K2 · FM B Attack | Set how quickly the modulator envelope rises. |
| K3 · FM B Decay | Set the time it takes to fall to its end level. |
| K1 · FM B End | Set the level the modulator envelope decays to. |
| K2 · FM B Level | Set the strength of the modulator. |
| K3 · Filter Freq | Move the filter’s cutoff frequency. |
| K1 · Filter Reso | Emphasize frequencies near the filter cutoff. |
| K2 · Filter Type | Choose the filter response. |
| K3 · Filter Env | Set the amount and direction of envelope modulation on cutoff. |
| K1 · Filter Attack | Set the rise time of the cutoff envelope. |
| K2 · Filter Decay | Set the fall time of the cutoff envelope. |
| K3 · Amp Attack | Set how quickly the note reaches full level. |
| K1 · Amp Hold | Set how long the envelope holds its peak before decay. |
| K2 · Amp Decay | Set how quickly level falls after the hold stage. |
| K3 · Amp Release | Set the fade after a released note. |
| K1 · Amp Drive | Saturate the voice before output. |
| K2 · Volume | Set the final output level. |
| K3 · LFO Speed | Set the speed of the modulation cycle. |
| K1 · LFO Depth | Set the amount and direction of modulation. |
| K2 · LFO Wave | Choose the modulation waveform. |
| K3 · LFO Dest | Choose the parameter that receives the modulation. |

</details>

<a id="controls-02"></a>

## BD through HH

[![Machine control assignments for BD, SD, CP, HH](controls-02.webp)](controls-02.webp)

<details>
<summary>Read the image labels as text</summary>

**BD**

| Control | What it does |
| --- | --- |
| How to use it | Select BD on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · TUNE | Shift the tuning of this engine. |
| K2 · DECAY | Set how long the struck sound takes to fade. |
| K3 · SWEEP | Set the depth of the initial pitch sweep. |
| K1 · SWP TIME | Set how long the pitch sweep lasts. |
| K2 · CLICK | Add a short transient to the attack. |
| K3 · DRIVE | Strengthen saturation in the voice. |
| K2 · FM | Set the amount of frequency modulation. |
| K3 · NOISE | Mix noise into the pitched sound. |
| ENGINE (0.2.6) | V1 is the original drum. MD is digital and hard, AR analog and round: at DRIVE 0 it is a buzzing triangle, and the first fifth of DRIVE rounds it off. |

**SD**

| Control | What it does |
| --- | --- |
| How to use it | Select SD on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · TUNE | Shift the tuning of this engine. |
| K2 · TONE DEC | Set the decay time of the tuned snare body. |
| K3 · NOIS DEC | Set how long the snare noise rings. |
| K1 · SNAPPY | Set the level of the snare-wire noise. |
| K2 · BODY | Adjust the contribution of the resonant body. |
| K3 · FILTER | Change the filtering of this engine’s tone. |
| K3 · DRIVE | Strengthen saturation in the voice. |
| ENGINE (0.2.6) | V1 is the original drum. MD is digital and hard, and rings an octave above TUNE. AR is analog and round, and BODY brings up a second tone a fifth higher and a sharper crack. |

**CP**

| Control | What it does |
| --- | --- |
| How to use it | Select CP on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · BURSTS | Choose how many short bursts make up the clap. |
| K2 · SPREAD | Set the interval between clap bursts. |
| K3 · DECAY | Set how long the struck sound takes to fade. |
| K1 · TONE | Change the tone color of this engine. |
| K2 · FILTER | Change the filtering of this engine’s tone. |
| K3 · ROOM | Add the clap’s room-like tail. |
| ENGINE (0.2.6) | V1 is the original drum. MD is digital and hard, AR analog and round. |

**HH**

| Control | What it does |
| --- | --- |
| How to use it | Select HH on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · MODE | Choose a closed or open hi-hat. |
| K2 · TONE | Change the tone color of this engine. |
| K3 · DECAY | Set how long the struck sound takes to fade. |
| K1 · FILTER | Change the filtering of this engine’s tone. |
| K2 · METAL | Set the level of the metallic oscillator bank. |
| K3 · NOISE | Mix noise into the pitched sound. |
| ENGINE (0.2.6) | V1 is the original drum. MD is digital and hard, AR analog and round. |

</details>

<a id="controls-03"></a>

## CY/CB through KIT · eight slots

[![Machine control assignments for CY/CB, EFM DRUM, GND, KIT · eight slots](controls-03.webp)](controls-03.webp)

<details>
<summary>Read the image labels as text</summary>

**CY/CB**

| Control | What it does |
| --- | --- |
| How to use it | Select CY/CB on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · MODE | Choose cymbal or cowbell synthesis. |
| K2 · TONE | Change the tone color of this engine. |
| K3 · DECAY | Set how long the struck sound takes to fade. |
| K2 · RING | Adjust the contribution of the ringing metal component. |
| K3 · FILTER | Change the filtering of this engine’s tone. |
| ENGINE (0.2.6) | V1 is the original drum. MD is digital and hard, AR analog and round. |

**EFM DRUM**

| Control | What it does |
| --- | --- |
| How to use it | Select EFM DRUM on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · PITCH | Set the engine’s base pitch. |
| K2 · RATIO | Set the FM modulator’s tuning ratio. |
| K3 · INDEX | Set the depth of frequency modulation. |
| K1 · P DECAY | Set how quickly the pitch envelope falls. |
| K2 · I DECAY | Set how quickly the FM index envelope falls. |
| K3 · A DECAY | Set how quickly the amplitude envelope falls. |
| K2 · SWEEP | Set the depth of the initial pitch sweep. |
| K3 · NOISE | Mix noise into the pitched sound. |
| FDBK (0.2.6) | Feed the modulator back into itself, from a growl to noise. MD and AR only. |
| ENGINE (0.2.6) | V1 is the original drum. MD is digital and hard, AR analog and round: SWEEP at 0 is a hard snare, and from about a third up a kick that holds. |

**GND**

| Control | What it does |
| --- | --- |
| How to use it | Select GND on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · SOURCE | Choose a sine wave, noise or an impulse. |
| K2 · PITCH | Set the engine’s base pitch. |
| K3 · DECAY | Set how long the struck sound takes to fade. |
| K3 · SWEEP | Set the depth of the initial pitch sweep. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

**KIT · eight slots**

| Control | What it does |
| --- | --- |
| How to use it | Pads 1–8 select slots 1–8. Pads 9–16 repeat them. Each slot has its own engine, Data controls, level and pan. The engine sheets explain its Data assignments. |
| K3 · Slot machine | Choose the engine for the selected kit slot. |
| K2 · Slot level | Set the level of this slot in the kit. |
| K3 · Slot pan | Place this slot in the stereo field. |

</details>

<a id="controls-04"></a>

## TERRAIN through VOX

[![Machine control assignments for TERRAIN, PHASE, VOX](controls-04.webp)](controls-04.webp)

<details>
<summary>Read the image labels as text</summary>

**TERRAIN**

| Control | What it does |
| --- | --- |
| How to use it | Select TERRAIN on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · SURFACE | Choose the terrain whose height becomes the waveform. |
| K2 · X | Move the center of the scan horizontally. |
| K3 · Y | Move the center of the scan vertically. |
| K1 · WIDTH | Set the horizontal span of the terrain scan. |
| K2 · HEIGHT | Set the vertical span of the terrain scan. |
| K3 · WARP | Change the spatial scale of the scanned terrain. |
| K2 · SPIN | Rotate the scanning ellipse. |
| K3 · DRIFT | Let the center of the orbit wander. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

**PHASE**

| Control | What it does |
| --- | --- |
| How to use it | Select PHASE on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · D | Move the bend point along the phase axis. |
| K2 · V | Set the height of the phase bend for a formant-like tone. |
| K3 · V ENV | Sweep the height of the bend with the envelope. |
| K1 · ENV DEC | Set the duration of the phase envelope. |
| K2 · TWIN | Add a mirrored and detuned oscillator. |
| K3 · SUB | Mix in an oscillator one octave below. |
| K2 · FOLD | Wavefold the signal for more harmonics. |
| K3 · GRIT | Hold samples to roughen the waveform. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

**VOX**

| Control | What it does |
| --- | --- |
| How to use it | Select VOX on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · TUNE | Shift the tuning of this engine. |
| K2 · VOWEL | Blend between the vowel formants. |
| K3 · SHIFT | Move the formant frequencies. |
| K1 · PULSES | Choose how many pulses sound within each period. |
| K2 · P DECAY | Set how quickly successive pulses soften. |
| K3 · F ENV | Sweep the formants with the envelope. |
| K2 · F DEC | Set how long the formant sweep lasts. |
| K3 · LENGTH | Set the voice duration. INF sustains to note-off. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

</details>

<a id="controls-05"></a>

## MODAL through GENDY

[![Machine control assignments for MODAL, PLUCK, GENDY](controls-05.webp)](controls-05.webp)

<details>
<summary>Read the image labels as text</summary>

**MODAL**

| Control | What it does |
| --- | --- |
| How to use it | Select MODAL on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · TUNE | Shift the tuning of this engine. |
| K2 · MATERIAL | Choose the ratios of the resonant modes. |
| K3 · BRIGHT | Change the balance of upper harmonics. |
| K1 · DAMP | Shorten the ringing of the resonant modes. |
| K2 · POSITION | Move the strike or pluck point along the resonator. |
| K3 · MALLET | Change the hardness of the excitation. |
| K2 · NOISE | Mix noise into the pitched sound. |
| K3 · SCATTER | Move the resonances away from their nominal ratios. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

**PLUCK**

| Control | What it does |
| --- | --- |
| How to use it | Select PLUCK on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · TUNE | Shift the tuning of this engine. |
| K2 · DECAY | Set the loss per string cycle and thus its ringing time. |
| K3 · BRIGHT | Change the balance of upper harmonics. |
| K1 · PICK | Change the brightness of the noise that excites the string. |
| K2 · POSITION | Move the strike or pluck point along the resonator. |
| K3 · STIFF | Stretch the string’s overtones. |
| K2 · BODY | Adjust the contribution of the resonant body. |
| K3 · TENSION | Start the string above or below pitch and let it settle. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

**GENDY**

| Control | What it does |
| --- | --- |
| How to use it | Select GENDY on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · POINTS | Choose how many breakpoints define the waveform. |
| K2 · AMP WALK | Set the size of random changes to breakpoint levels. |
| K3 · TIMEWALK | Set the size of random changes to breakpoint timing. |
| K1 · WILD | Increase the chance of large random jumps. |
| K2 · LOCK | Keep the wandering waveform aligned with the played pitch. |
| K3 · SMOOTH | Round the segments between breakpoints. |
| K2 · BOUNDS | Set the limits of the random walks. |
| K3 · RATE | Change how often the breakpoints move. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

</details>

<a id="controls-06"></a>

## PULSAR through KICK

[![Machine control assignments for PULSAR, ORGAN, KICK](controls-06.webp)](controls-06.webp)

<details>
<summary>Read the image labels as text</summary>

**PULSAR**

| Control | What it does |
| --- | --- |
| How to use it | Select PULSAR on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · TUNE | Shift the tuning of this engine. |
| K2 · FORMANT | Set the pulsaret’s frequency ratio to the note. |
| K3 · DENSITY | Change the firing rate from pitched buzz toward separate pulses. |
| K1 · SHAPE | Change the pulsaret waveform from tonal to noisy. |
| K2 · ENVELOPE | Shape each pulsaret from flat to falling or bell-like. |
| K3 · MASK | Choose which pulses are left out. |
| K2 · JITTER | Displace pulse timing to add irregularity. |
| K3 · LENGTH | Set the voice duration. INF sustains to note-off. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

**ORGAN**

| Control | What it does |
| --- | --- |
| How to use it | Select ORGAN on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · 16' | Set the level of the 16' organ drawbar. |
| K2 · 5 1/3' | Set the level of the 5 1/3' organ drawbar. |
| K3 · 8' | Set the level of the 8' organ drawbar. |
| K1 · 4' | Set the level of the 4' organ drawbar. |
| K2 · 2 2/3' | Set the level of the 2 2/3' organ drawbar. |
| K3 · 2' | Set the level of the 2' organ drawbar. |
| K2 · 1 3/5' | Set the level of the 1 3/5' organ drawbar. |
| K3 · 1 1/3' | Set the level of the 1 1/3' organ drawbar. |
| PERC (0.2.7) | Strike the 2nd or 3rd harmonic with the first key, fast or slow to die away. V2 only. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

**KICK**

| Control | What it does |
| --- | --- |
| How to use it | Select KICK on the Machine row. Turn the wheel through its Data rows. The three knobs take the names shown below. |
| K1 · PITCH | Set the engine’s base pitch. |
| K2 · BEND | Set how far above pitch the resonator kick starts. |
| K3 · TIME | Set how quickly the kick settles to its base pitch. |
| K1 · DECAY | Set how long the struck sound takes to fade. |
| K2 · ATTACK | Set the attack of the kick’s amplitude envelope. |
| K3 · COLOUR | Move the excitation from a clean click toward a noisy burst. |
| K1 · PULSE | Set the excitation pulse level. |
| K2 · DRIVE | Strengthen saturation in the voice. |
| K3 · TONE | Change the tone color of this engine. |
| K3 · ACCENT | Set how strongly velocity pushes level and drive. |
| ENGINE (0.2.7) | V1 is the original, V2 the refined one. A new one starts on V2, an older project opens on V1. |

</details>

[Back to the project README](../../../README.md)
