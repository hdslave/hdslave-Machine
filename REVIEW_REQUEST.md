# REVIEW REQUEST — full review by a frontier model required

Branch `tonal/elektron-character` is parked experimental work. It must be
reviewed end to end by a frontier model before anything on it merges,
ships, or is staged. No commit here has had that review yet.

## What it is

Eight commits on top of `1c096e2` (Machine 0.2.1-sp16.4), moving the
engines toward Elektron-style tonal character plus a bit-exact speed-up:

- `54141fd` FM TONE toward Digitone 4-op behaviour (B1/B2 ratio pair,
  B LEV crossfade, HARM polarity, held FM envelope at INF, key tracking,
  exact-mute MIX)
- `a1fd032` BD/SD/CP/HH/CY-CB toward Syntakt-style drums
- `b4f981d` EFM DRUM and GND toward Machinedrum behaviour (modulator
  feedback on Data I, reworked GND sources)
- `2d77b2b` + `cf1b2bb` KICK as a pinged saturating resonator
- `45d1ae4` bit-exact perf pass (0 fingerprints moved, MPC and SP-16)
- `1ce8c7e` 0.3.0 costs and version
- `fbbc70d` review fixes and PULSAR SHAPE coverage

HARM, RATIO B, DETUNE, all drum DSP and KICK change how existing
projects sound. State format stays v1.

## Known findings (from an earlier non-frontier review, 2026-12-12)

1. FM TONE's key tracking also attenuates the heard B side (`fmKt` in
   the `y` expression, `src/engine.h`), so MIX balance shifts with
   pitch: −3 dB at C6, −6 dB at C7 on the B side, carrier flat. The
   README claims index thinning only. Likely one-line fix (drop `fmKt`
   from `y`, keep it on the indexes) plus a fingerprint-update.
2. GND noise make-up clamps at 12x; low PITCH noise may sit hot.
3. KICK cutoff follows the bend on the 32-sample grid; untested by ear.
4. HH/CY metal phases come from the voice noise stream: deterministic
   but coupled to earlier polyphony in the slot.
5. 1-frame notes: FM env decays while the deferred amp attack plays.
6. CP room tail is now a quieter, brighter high-passed wash; confirm
   the intended balance.

## Verification state

- 1,534,355 host checks, 0 failed; ASan/UBSan clean
- Both fingerprint files green (MPC + SP-16)
- Real hdslaveOS host loads and plays it (peak 1.083, state 1136 B)
- A/B listening pairs regenerate byte-identically (see
  `Previews/Machine A-B/`, kept outside this repo)
- Not heard by a human on monitors, not run on the MPC, presets not
  auditioned one by one, Elektron comparisons not checked against
  the manufacturers' manuals

## For the reviewer

Read `AGENTS.md`, `Workflow/host-facts.md`, and the README first. Then
review the full diff `1c096e2..HEAD`: DSP correctness, determinism,
block-size invariance, voice steal/choke paths, preset/state
compatibility, bit-exactness of the perf pass, and whether each known
finding above is real. Render independent A/B audio before believing
any tonal claim.
