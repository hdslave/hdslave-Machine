# Notes for coding agents

**hdslave Machine** is an Elektron-style multi-machine synth (FM TONE, drum machines, KIT and more) with its own painted page: a CLAP plug-in for the Akai MPC Sample. It is made to run in hdslaveOS, the hdslave fork of Kerem Kiliç's Melodee. Its CLAP id is `com.hdslave.machine`, and it builds to `build/Machine.clap`.

## Read the workspace guide first

On the author's machine, this repository sits in one folder beside the other hdslave projects. That folder's `../AGENTS.md` and `../Workflow/` hold the shared workflow:
- building in the Linux VM;
- what hdslaveOS does to plug-ins;
- screen pages;
- reviews;
- publishing, the hub repository and staging for the SD card.

Read `../AGENTS.md`, then `../Workflow/plugins.md` and `../Workflow/host-facts.md`, before you change anything. The rules below hold either way.

## Build and test

- `./build.sh` builds the plug-in in a Linux arm64 container (image `melodee-builder`, Colima VM `melodee`). It runs `make all test`: the host tests in `tests/host.cpp` and the sound's fingerprint. Pass make targets to run others (`./build.sh sanitize` for ASan + UBSan over the host tests).
- `tools/bench.sh` counts the instructions of a 128-frame block with callgrind. A block is about 4.8 M cycles on one of the MPC's Cortex-A55 cores.
- Check the build's own exit code: `./build.sh | grep …` hides a failure.

- SP-16 builds use `make sp16` or `make sp16-test` in the SP-16 GCC 11 toolchain. See the README for conformance and packaging. The output is `build/Machine-sp16.clap`. The screen code is in `src/sp16*.h`, sharing the MPC row model, diagrams and artwork. The two builds use separate fingerprint files. Preserve both. Code and text only the MPC uses stay out of the SP-16 build (`MACHINE_SCREEN`, `#if ! MACHINE_SP16`). `tests/host.cpp` and `tools/package-sp16.sh` check it.
- Run `tests/panel.cpp` through `make sp16-test` for SP-16 touch, encoder and redraw coverage. The screen check in `tests/host.cpp` targets Melodee.

## Rules

- **Fixed for saved projects.** Parameter ids, preset keys and choice orders never change once released, because saved projects and presets refer to them.
  - Add new ones at the end.
  - Ranges stay as they are too: the host stores bindings normalized to the range.
- **The sound is held to the bit** by `tests/fingerprint.txt`.
  - A refactor or speed-up must leave every hash unchanged. With `-ffp-contract=fast`, even reshaping a loop can change the last bit, so check after every edit.
  - Only a change meant to change the sound runs `make fingerprint-update`, and its commit says which hashes moved and why.
- **Real-time and determinism.** The output is the same at every block size. No allocation, locks or file I/O on the audio thread.
- **Notes** must survive how hdslaveOS sends them:
  - every MIDI event of a block arrives at frame 0;
  - a re-pressed key arrives as on, on, off;
  - CC 120 and 123 arrive at 0 on every channel when the host silences.
- **Commits** are made as `hdslave <111106843+hdslave@users.noreply.github.com>`, with Conventional Commits. Never push, publish or stage for the card without the owner's word.
- **Other agents' work.** Others may be working here. Check `git status` and `git worktree list`, and never edit, commit or reset files you did not change.
- **Names and art.** No trademarked names in the plug-in's names, presets, UI text or art. Art is original; fonts are OFL, with their licences beside them in `assets/fonts/<font>/OFL.txt`.
- **Read the README** before you change the sound. It lists the sources, the inferred values and the deliberate deviations. Keep it current: version, costs, and "not yet run on the MPC" until it has been.

## This plug-in

- **Branches.** Engine work happens on branch `engine`, which is pushed as `main`. The page's art and interface code are designed on branch `screen`.
  - `screen` owns `ui/`, `assets/` and `tools/ui_*`.
  - `engine` owns `src/`, `tests/`, the `Makefile` and `build.sh`.
  - Their contract is `ui/machine_ui.h`.
- **The screen glue** is built in when `ui/` exists. `make UI_DIR=…` builds against another copy.
- **Machine names.** `kindNames` and `slotNames` (`src/params.h`), `machineNames` (`ui/kinds.h`), `labels` (`ui/machine_ui.cpp`) and `titles` (`src/sp16_draw.h`) say the same names, and `mac-clap/` has copies of the first three. `tools/emblems.py` draws the FM TONE and PHASEBEND emblems in the chrome of the generated masters.
- **State compatibility.** The presence of the main Data K parameter marks the engine-aware format from 0.2.7 onward. Without it, load V1 even if the host filled unused Data slots. This also applies to unreleased 0.2.5 and 0.2.6 saves. Preserve RESO KICK’s existing I/J values and keep an explicit FM B2 of zero (ratio 0.25) in marked saves. ENGINE changes apply to new notes.
- **FM TONE has two engines.** `src/fm.h` is V2, `renderFm` in `src/engine.h` V1. V1 must never change. The `v1-algorithm-N` fingerprints hold it. `mac-clap/src/fm.h` is a copy of `src/fm.h`; `renderFm2` and the presets are copied too.
- **Six drums have three engines.** PUNCH KICK to FM DRUM (`bd` to `efm`) are V1 in `src/engine.h` (the `renderBd` … functions), MD and AR in `src/drums.h`. ENGINE is Data J: 0, 0.5, 1. V1 is the default for the main drum and in each drum slot. Preserve V1 exactly. The `machine-1` to `-6` and `kit-groove` fingerprints hold it, and `md-…` and `ar-…` the other two. MD and AR are fitted to measurements of a Machinedrum model and of Rytm recordings; the README has the sources and the distances. Keep both references, and anything cut from them, out of the repository. MD and AR work in blocks of 32 frames counted from the hit's own start, which is what keeps them the same at every host block size. `mac-clap/src/drums.h` is a copy.
- **The other ten have two engines.** RAW TONE and TERRAIN to RESO KICK are V1 in `src/engine.h`, V2 in `src/tones.h` (0.2.7). ENGINE is Data J, but RESO KICK had used that up, so its ENGINE is Data K (`engineOf()` in `src/params.h`). All ten start on V2. Preserve V1 exactly. The `v1-…` fingerprints hold it, and their hashes are those the same scenarios had before 0.2.7. V2 works in blocks of 32 frames from the note's own start, like the drums. ORGAN's wheels turn from the engine's reset, so two instances only match if both were reset together. `mac-clap/src/tones.h` is a copy.
- **Every second engine leaves through `src/finish.h`** (V2, MD and AR, and FM TONE's V2): the filter, DRIVE at twice the host's rate, the amp and the pan, four samples at a time on the 32-frame grid. V1 has its own loop in `renderVoice`, which must stay as it is. Fours that a host block cuts are worked out again from what went into them (`State::waiting`), so what a voice keeps between samples may only move on at the end of a whole four. `mac-clap/src/finish.h` is a copy.
- **Fixed positions.** Machine numbers and KIT slot layouts are positional forever: append only.
  - Machine knobs are the fixed slots Data A-K, whose text changes per machine, because hosts don't re-read parameter names.
- A machine change resets Data to that machine's defaults, through output param events.
- **The pads.** `src/machine.cpp` embeds Melodee's drum-map JSON (`padMapJson`, kept by `padsJson()`), so hdslaveOS plays the track's pads as keys 36-51 and − / + move the bank. Every incoming key goes through `playKey()` in `src/params.h` before the engine uses it, note-offs, chokes and CC 84 included. Only KIT maps keys (slot = ((key-36) mod 16) mod 8, every bank the same hit); every other machine plays each key exactly as 0.1.7 did, because a key that already sounded must never change. Keep the map's notes at 36-51.
- **148 parameters** (36 shared + 8 KIT slots of 14) is not a multiple of three for hdslaveOS's Edit rows. Accepted as it stands: never pad the table with filler parameters to reach one; only real appended parameters may land it on a multiple.

## Release packaging

Every release ZIP includes the full repository `LICENSE.txt` beside the third-party notices, outside signed plug-in bundles. Preserve both when packaging the plug-in for another project.
