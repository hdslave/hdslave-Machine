# Machine for SP-16

**0.2.18-sp16.1** · 18 engines · 41 presets · 8 kit slots

## Play your first sound

1. Unzip the download on your computer. On the USB stick you start DriftOS from, open the `Plugins` folder (make it at the root of the stick if there is none) and drag `Machine.clap` and the `Machine` folder into it. If the computer asks, replace the older copies of these two. This guide and the licences are in `Machine/docs/`.
2. In DriftOS, select **hdslave Machine** on an instrument track and open the editor.
3. Start with **FM Keys** for chords, **Terrain Bass** for bass or **Kit Explorer** for drums. For the newest drum sounds, try **Kit Chrome**. For a low kick, long hats and two toms, try **Kit Low Wire Alt**. Use the host preset browser to switch sounds.

Try **Moving Bass** and hold MIDI note 48 to hear a dip followed by a second swell. **Moving Bass Lite** uses the same algorithm with operator A feedback off to save CPU.

![FM Tone with Algorithm selected and six numbered knobs](fm.png)

Tap the **machine name** in the upper left to change engines. You can also press the selector to open the list, turn to browse and press to confirm. The **cyan check** marks the current choice. The **lime outline** follows the selector. Tap **Back** to cancel.

![All 18 engines in the machine picker](machines.png)

**Punch Kick** sweeps a sine and adds a click. **Reso Kick** strikes a resonator with a pulse and lets it ring.

Some engines had other names up to 0.2.3: Bass drum is now **Punch Kick**, Ground is **Raw Tone**, Phase is **Phasebend**, Vox is **Vowel**, Modal is **Mallet**, Gendy is **Wander** and Kick is **Reso Kick**. Projects saved before the Engine control was added open on V1. Choosing a factory preset again can load its newer sound.

Changing engines loads that engine’s default voice controls. Your filter, amp and LFO settings stay in place. If you switch to Kit and go straight back to the same engine, Machine restores its voice settings.

## Edit a sound

| To do this | Use this gesture |
| --- | --- |
| Select a control | Tap its name. The label turns lime. |
| Change its value | Drag right or up to increase it, left or down to decrease it. Turn the selector for fine adjustments. |
| Find the default | Look for the short mark below the slider. |
| Use a hardware knob | Match its number to the badge beside the control. |
| Switch knob banks | Tap the active **VOICE**, **SLOT**, **AMP**, **LFO** or **FM ENV** tab again when it shows a bank number. You can also tap a label with double chevrons. |
| Choose from a list | Tap the value beside a downward triangle. A small slip of the finger still counts as a tap. Tap an option to apply it. |

The host controls which knob bank is active and can override a request from Machine.

### Compare FM routings

On **FM Tone**, tap the **Algorithm** value. Read each diagram from top to bottom. Violet operators modulate others. Cyan operators feed the output. The loop marks the operator that feeds back into itself.

![Eight FM algorithms and their output paths](algorithms.png)

Try **1** to hear two modulation paths meet at C, then **8** to hear operators side by side. **Mix** moves between the two outputs. **FM ENV** shapes A on bank 1 and B1 and B2 together on bank 2.

On **FM ENV**, knob 5 now sets **A mode** or **B mode** for the next V2 note. You can also tap the two selectors. **Mix** and **Feedback** are on **VOICE**. In **TRIG**, decay starts when attack finishes. In **GATE**, hold the key to sustain the layer, then let go to hear it decay toward End. A pedal can extend the hold. Try algorithm 7 with A gated, B triggered, A End low and a long amp release. V1 ignores the modes.

| Control | What it does |
| --- | --- |
| Ratio C, A, B1, B2 | Tune each operator against the note. Whole numbers sound harmonic, others bell-like or metallic. |
| Harmonics | Left adds partials to C, right to A and B1. The middle is plain sines. |
| Detune | Raises A and B2 at different rates on V2. Use the lower half for slow beating. |
| Feedback | Turns the looped operator into a saw around 40, and into noise from about 80. |
| Engine | **V2** is the current sound. **V1** is FM Tone as it was up to 0.2.4. Changing Engine affects the next note. |

Projects without an engine marker open on **V1**. On V2, algorithm 4 takes Y from B1. In algorithm 7, turn **Mix** to X to hear A alongside C, or to Y to hear both B operators. Since 0.2.11, **Level** sets modulation depth. At zero the layers still ring. Set **End** to zero and shorten **Decay** to fade the selected layer sooner. A rings longer than B at the same setting. In 0.2.12 the layers start quieter and fade gently at first, then more quickly. Raise **End** to keep a layer audible.

Check saved V2 sounds that use 7. For a brighter decay, raise **A End** a little. Turn **Detune** up gradually for faster beating. To soften the buzz around the middle of **Feedback**, turn it down.

### Move the balance within a note

In FM Tone V2, tap the selected **VOICE** tab to switch to bank 2. Knob 5 sets **B1 Phase**, the starting point of B1 within one cycle. Knob 6 sets **Width** for the stereo output. For the clearest change, play a sustained note in algorithm 7 with A and B1 tuned together. Move Mix until you hear part of the tone drop out, then change B1 Phase and strike the note again.

On **LFO**, knob 5 sets **Mix sweep** and knob 6 sets **Sweep time**. Each note makes one triangle sweep and returns to the selected Mix. Positive sweeps head toward Y first and negative ones toward X. The usual LFO can still move another control. Phase, sweep and time apply to new notes. Width changes as you play. These four assignments replace the extra Machine, Volume and Cutoff shortcuts on those two encoder pages.

Tap **LFO** again in FM Tone to open bank 2. For a kick, choose V2, set **Pitch drop** to +6.8 octaves and **Drop time** to 83 ms, then strike a low note. Bring Pitch drop back to zero and strike again to hear the body alone. Both controls take effect on the next note. The LFO stays available.

| Knob 1 | Knob 2 | Knob 3 | Knob 4 | Knob 5 | Knob 6 |
| --- | --- | --- | --- | --- | --- |
| Pitch drop | Drop time | Mix sweep | Sweep time | Speed | Depth |

Tap **LFO** once more for FM Tone V2 bank 3.
Try Ratio A at 3 with **A offset** at +0.25 for a 3.25× ratio before Detune.
Use the selector to fine-tune A offset in steps of 0.001.
Set **Chorus** to 80, **Ch rate** to 1 Hz and **Ch depth** to 1.15 ms.
Listen for two swells per cycle as the delay times move in opposite directions.
Zero Chorus bypasses the delays. Width remains independent.

| Knob 1 | Knob 2 | Knob 3 | Knob 4 | Knob 5 | Knob 6 |
| --- | --- | --- | --- | --- | --- |
| A offset | Chorus | Ch rate | Ch depth | Pitch drop | Drop time |

On **FM ENV**, knob 6 replaces the duplicate Mix shortcuts in 0.2.15. Bank 1 sets **Rel Mix** and bank 2 sets **Focus**. Both start at zero. For a brighter tail on algorithm 7, raise A End, set Mix near X, set Rel Mix to +40 and play a note with a long amp release. Listen for more of the B pair after you lift the key. Negative values pull toward X. Strike again after changing Rel Mix. With Width up, turn Focus while playing to center the bass and bring the stereo image inward as the last note fades.

For FM Tone V2, tap **AMP** a second time to reach the release controls. Set **Air** before striking the note. Compare 0 with 100 using a long release. The low end recedes once the note has fallen by 20 dB, then the level drops faster near silence. With Width and Focus up, the stereo image opens again at the very end. The sustain pedal holds off the change.

| Knob 1 | Knob 2 | Knob 3 | Knob 4 | Knob 5 | Knob 6 |
| --- | --- | --- | --- | --- | --- |
| Air | Rel Mix | Width | Focus | Release | Volume |

### Choose a drum's engine

**Punch Kick**, **Snare**, **Clap**, **Hi-Hat**, **Cym/Bell** and **FM Drum** have an **Engine** control at the end of the page. The other controls keep their places on all three.

| Engine | Sound |
| --- | --- |
| V1 | The original drum. New drums start here. |
| MD | Digital and hard: a click ahead of the kick, metal that shuts off instead of fading, clipping, and every hit the same. |
| AR | Analog and round: bodies that hold, then end, soft overdrive, metal with a sharp ring, and hits that vary a little. |

MD’s Snare rings an octave above **Tune**, so it sounds higher than the other two at the same setting.

A few controls do more on AR:

- **Punch Kick:** at 0, **Drive** leaves a buzzing triangle. The first fifth of its travel rounds it off, and the rest drives it.
- **Snare:** **Body** brings up a second tone a fifth higher and a sharper crack at the start.
- **FM Drum:** **Sweep** at 0 gives a hard snare. From about a third up it gives a kick that holds its level.

In a kit, each slot has its own **Engine**, so one kit can mix all three. **Kit Chrome** is all MD and **Kit Ember** all AR. Your older projects and the drums in the other presets play V1 and sound as they did. FM Drum's **Feedback** works on MD and AR and shows a dash on V1.

### Choose the other machines' engine

**Raw Tone**, **Terrain**, **Phasebend**, **Vowel**, **Mallet**, **Pluck**, **Wander**, **Pulsar**, **Organ** and **Reso Kick** have an **Engine** control too, with **V1** and **V2**. V1 is the original sound. V2 is cleaner on high notes and fuller: Vowel has two more formants and some breath, Mallet and Pluck move as they die away, Organ has tonewheels and a key click, and Reso Kick rounds off as it falls.

New sounds and the presets play V2. Your older projects open on V1 and sound as they did.

On V2 a soft hit is mellower as well as quieter. Organ and Raw Tone only get quieter.

On V2, Organ’s **Percussion** strikes a short second or third harmonic when you play. It sounds on the first key and stays quiet until you lift them all.

### Move two controls together

Drag a diagram marked **XY**. Move right to raise X and up to raise Y. A tap alone leaves both values unchanged. While you drag, the axis names replace the output waveform and activity meters.

![Cutoff on the horizontal axis and resonance on the vertical axis](xy.png)

| Page | X | Y |
| --- | --- | --- |
| FM Tone | Feedback | Mix |
| Terrain | X position | Y position |
| Other single voices | First control | Second control |
| FM ENV | A attack | A decay |
| FILTER | Cutoff | Resonance |
| AMP | Attack | Release |
| LFO | Speed | Depth |

### Shape the filter and add movement

On **FILTER**, tap the **Type** value. Low-pass softens the highs, high-pass cuts the lows and band-pass keeps a band around the cutoff.

![Low-pass, high-pass and band-pass shapes](filter-types.png)

On **LFO**, tap the value beside **Wave** to compare shapes. For a gentle sweep, choose **Sine**, set **Target** to **Cutoff** and raise **Depth**. Adjust **Speed** to change how quickly the filter moves.

![Five LFO waveforms](waves.png)

The **Target** list shows what each Data letter controls on the current engine. In Kit the same letter affects every slot that uses it. The filter, amp and LFO are shared across the kit.

![FM Tone maps Data G to Feedback and Data H to Mix](destinations.png)

## Build a kit

Choose **Kit**, open **SLOT** and tap one of the eight cells on the left. Tap **Change slot 4 voice**, for example, to choose from 12 engines for slot 4. A new voice starts with its default settings and keeps the slot’s level and pan. Playing another slot lights its meter without changing the slot you’re editing.

![The 12 voices available for slot 4. The numbers match the main machine list.](slots.png)

![Slot 4 set to Reso Kick with its controls across two banks](slot-kick.png)

Play MIDI notes **36–43** or **60–67** for slots 1–8. The mapping repeats every eight semitones. A closed hi-hat cuts off an open one.

Kit gives the host a name for each of its sixteen pads, such as **1 KICK** or **4 R-KICK** for Reso Kick, on notes 36–51. Pads 9–16 are slots 1–8 again. A host that reads these names can put the kit on its pads and label them. The other engines follow the note and name no pads.

On **MIX**, drag a vertical fader for level or the horizontal slider below it for pan. Lime shows the selected slot and an underline marks the active control. Knobs 1–3 adjust that slot’s level, pan and voice. Knobs 4–6 adjust cutoff, amp drive and master volume. Tap **SLOT** to edit the selected voice.

![Mixer with slot 2 selected and its level set to 27](mix.png)

## Leave room for peaks

Machine has no limiter. Start with these **VOLUME** settings for loud patches, then check the mix with the other tracks playing. Each example stayed below 0 dBFS at the instrument output at velocity 127. The FM Keys, FM Bell and Kit Chrome figures come from offline renders. The others come from the DriftOS host test. FM Keys in 0.2.12 peaked at +0.4 dBFS at its preset volume and −0.6 dBFS at the setting below. FM Bell now loads at −18.5 dB. Eight notes peaked at −4.45 dBFS. For saved sounds, check VOLUME manually. Solo notes are quieter at this setting.

| Preset | Played together | VOLUME |
| --- | --- | ---: |
| FM Keys | Three notes | −3 dB |
| FM Bell | Eight notes | −18.5 dB (preset) |
| Pulsar Rhythm | Three notes | −9 dB |
| Pulsar Rhythm | Eight notes | −18 dB |
| Kit | Eight pads | −13 dB |
| Kit Chrome | Eight pads | −10 dB |

The three-note examples use MIDI notes 48, 52 and 55. The eight-note example adds 59, 62, 65, 69 and 72. Other chords and effects can change the peak.

## Perform and save

Melodic engines play up to eight notes. The seven drum engines play one hit at a time. Reso Kick follows note pitch. Leave headroom when stacking notes because Machine has no output limiter.

Press **Stop** to release sustained notes, including those held by the pedal. Press it again to cut the tails.

Save a project or user preset through the host. The saved sound includes the synthesis and mixer settings. The selected field, knob bank and slot are temporary editor choices.
