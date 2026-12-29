# Machine SP-16 performance

See [0.2.17](#fm-tone-v2-pitch-drop-0217), [0.2.16](#fm-tone-v2-air-and-release-peaks-0216), [0.2.15](#fm-tone-v2-release-and-width-0215) and [0.2.14](#fm-tone-v2-motion-0214) for FM TONE and [0.2.8](#voice-fixes-and-fm-routing-028) for the earlier voice changes.

## Earlier 0.2.1 builds

The second optimization pass used 11.36% fewer ARM instructions than local build 0.2.1-sp16.5. Modeled L1 data misses fell 27.96% and instruction misses fell 2.90%. Every measured callback used fewer instructions, including the peaks during repeated chord changes.

These are Cortex-A9 QEMU measurements. No physical SP-16 was timed, and no listening test for crackles was performed. The counts cannot establish a real-time deadline or a safe track count.

## Results across the same 65 workloads

Each build ran 64-frame callbacks at 44.1 kHz in two stack layouts. Each workload contributes blocks 48 through 192, for 18,850 comparisons per pair of builds. The suite includes many rapid FM and ORGAN edits. Equal weighting per callback reflects this test mix.

| Metric | [Released .4](https://github.com/hdslave/hdslave-Machine/releases/tag/sp16-v0.2.1-sp16.4) | Local .5 | Local .6 | Reduction from .5 | Reduction from .4 |
|---|---:|---:|---:|---:|---:|
| ARM instructions | 3,035,433,788 | 1,847,767,304 | 1,637,843,630 | 11.36% | 46.04% |
| Modeled L1 data misses | 180,834 | 153,319 | 110,450 | 27.96% | 38.92% |
| Modeled L1 instruction misses | 499,788 | 35,438 | 34,412 | 2.90% | 93.11% |

The .5 measurements repeated exactly in both runs. Mean and peak instructions fell in all 65 cases. Eight busy FM voices averaged 149,960 → 138,248 instructions with the editor closed and 150,768 → 139,010 with it open. The extra data miss on the held chord at block 128 with the editor open in layout B fell from one to zero.

## What changed in .6

- Each PLUCK string starts 128 floats farther from the preceding string than before. This spreads simultaneous writes across L1 cache sets. The circular buffer length, pitch and interpolation are unchanged. The extra space costs 8 KiB per instance across 16 voices, allocated at activation.
- The filter and drive run on the voice buffer before mixing. A steady sustain skips per-sample amp stage decisions. The filter envelope still advances on every sample, including during bypass.
- A pitched retrigger checks for a louder hit before changing voices. One pass then releases matching notes, counts active voices and chooses the oldest eligible voice to steal. KIT finds all sounding slots in a single scan.
- The main patch reuses its knob conversions across a chord until the selector or Data changes. Data modulation still refreshes the patch at each control tick.
- Activation now accepts 8,000 through 768,000 Hz, including both endpoints. This bounds string allocation at 8 MiB plus padding. The earlier positive-rate check admitted values that could narrow to zero or make the power-of-two length calculation wrap and hang.

## Attacks and automation

Each pair shows .5 → .6. The first two columns give the highest instruction count in the entire passage and in blocks 129–192. The cache counts and distinct lines describe block 128 alone. A slash separates the short and padded stack layouts.

| Workload | Peak instructions | Peak in next 64 | L1 data misses | L1 instruction misses | Distinct data lines |
|---|---:|---:|---:|---:|---:|
| FM chord replacement | 320,483 → 302,610 | 300,975 → 284,932 | 117/119 → 136/138 | 90 → 99 | 576/582 → 586/592 |
| FM replacement at frame 7 | 309,311 → 291,042 | 300,940 → 284,920 | 116/118 → 135/137 | 91 → 100 | 576/582 → 586/592 |
| Two FM chords 12 frames apart | 351,185 → 328,551 | 300,649 → 284,778 | 172/174 → 189/188 | 94 → 108 | 632/638 → 638/644 |
| Repeated FM chords, editor open | 357,623 → 334,905 | 354,555 → 331,902 | 9/10 → 4/1 | 11 → 0 | 641/647 → 647/653 |
| FM volume every block | 154,116 → 146,026 | 153,042 → 144,891 | 0/1 → 0/0 | 0 → 0 | 471/475 → 463/467 |
| FM cutoff every block | 154,509 → 142,753 | 153,002 → 141,191 | 0/1 → 0/0 | 0 → 0 | 477/481 → 466/470 |
| FM same volume each frame | 390,758 → 363,612 | 150,063 → 138,292 | 115/118 → 114/116 | 22 → 25 | 559/567 → 547/554 |
| FM moving volume each frame | 390,758 → 363,612 | 152,063 → 143,948 | 115/118 → 114/116 | 22 → 25 | 559/567 → 547/554 |
| Two ORGAN chords 12 frames apart | 199,139 → 170,684 | 146,095 → 124,769 | 226/229 → 232/235 | 191 → 208 | 681/686 → 673/678 |
| PLUCK held | 81,687 → 67,321 | 81,687 → 67,321 | 145/146 → 70/70 | 0 → 0 | 348/350 → 331/333 |
| PLUCK replacement | 256,369 → 233,223 | 164,319 → 142,993 | 635/638 → 537/542 | 348 → 356 | 758/763 → 754/759 |
| MODAL replacement | 399,928 → 376,750 | 228,599 → 207,241 | 326/328 → 350/353 | 289 → 302 | 594/600 → 593/599 |
| GENDY replacement | 197,782 → 174,604 | 176,450 → 155,092 | 175/178 → 197/201 | 193 → 202 | 501/507 → 504/510 |

For the two FM chords at frames 0 and 12, block 128 was the peak in both versions. It saved 22,634 instructions at a cost of 17 and 14 additional data misses in the two layouts and 14 additional instruction misses in each. The repeated FM passage with the editor open saved both instructions and cache misses. Across whole passages, data misses rose in 8 of 65 cases in each layout. Instruction misses rose in 17 of 65 cases.

## Separate drum attacks

The closed hi-hat in the original suite decays before block 48. The additional test strikes each of the eight drum engines and KIT again at block 128 and checks for nonzero audio in that block. It runs separately to preserve the original benchmark layout.

Over 2,610 paired callbacks, instructions fell from 53,889,946 to 45,287,214 (15.96%). Modeled data misses fell from 6,890 to 6,836 (0.78%) and instruction misses from 8,454 to 8,448 (0.07%). All nine attack blocks used fewer instructions but incurred extra cache misses. The closed hi-hat attack went from 39,963 to 37,817 instructions.

## Audio, controls and state

- The ARM host passed 1,132,528 checks. All 101 original ARM audio fingerprints, 18 engine demo WAVs and 38 static panel images matched. The separate A55 fingerprints also passed.
- The ARM regression test compares 323,584 phase inputs with the original conversion. Four release hashes cover voice reuse, sample rate and rounding changes, filter bypass and mid-block automation.
- The comparison now chooses the note pattern and duration from each loaded preset's actual engine. Against the .4 release, all 1,243,950 stereo frames matched bit for bit in 18,090 callbacks at 44.1, 48 and 96 kHz. Processing status, redraw requests, 3,672 host parameter reports, 53,376 parameter values and 384 animated panel draws including dirty rectangles matched.
- The DriftOS ARM host harness transferred all 36 factory presets both ways with identical 1,132-byte state and all 139 values. The four-track audio render matched the release byte for byte. The SP-16 SDK reported 43 passes, zero failures and zero warnings.

## FM TONE's V2 (0.2.5)

V2 takes fewer instructions than V1, which it replaces for new sounds. The same 64-frame callbacks at 44.1 kHz, V1 in the build before it and V2 in 0.2.5:

| Workload | Mean instructions, V1 → V2 | | Peak, V1 → V2 | |
|---|---:|---:|---:|---:|
| One default voice | 93,783 → 65,454 | −30.2% | 93,783 → 65,454 | −30.2% |
| FM Keys triad | 41,840 → 38,127 | −8.9% | 41,840 → 39,419 | −5.8% |
| Eight busy voices held | 138,230 → 117,626 | −14.9% | 139,401 → 118,780 | −14.8% |
| Chord replacement | 140,926 → 120,047 | −14.8% | 302,696 → 268,195 | −11.4% |
| Two chords 12 frames apart | 141,097 → 120,400 | −14.7% | 328,737 → 321,012 | −2.3% |
| Repeated chords | 165,783 → 143,268 | −13.6% | 335,099 → 327,266 | −2.3% |
| Cutoff every block | 140,929 → 120,317 | −14.6% | 142,735 → 122,166 | −14.4% |
| Filter bypassed | 112,279 → 83,968 | −25.2% | 116,825 → 88,528 | −24.2% |

Modeled L1 data misses rise from about 4–9 to 4–29 a callback. KIT (−0.2%) and ORGAN (+0.1%) stay where they were.

V2's last pass kept its sound to the bit: all 65 workloads have the same audio hash as the build before it, with 1.36% fewer instructions, 25.8% fewer data misses and 50.9% fewer instruction misses. It costs more in one place. Volume moved every 1, 2, 3, 7 or 15 frames cuts the block into short pieces, and that block takes 1.2% to 3.6% more. These are model counts too: no SP-16 was timed.

## The drums' MD and AR (0.2.6)

Each drum struck once at the start and again at block 128, 64-frame callbacks at 44.1 kHz over blocks 48–192. V1 is the same build's own.

| Drum | Mean instructions, V1 | MD | AR | Peak, V1 | MD | AR |
|---|---:|---:|---:|---:|---:|---:|
| PUNCH KICK | 16,020 | 5,659 | 6,412 | 37,795 | 13,893 | 14,821 |
| SNARE | 9,990 | 6,897 | 7,631 | 25,842 | 15,688 | 17,153 |
| CLAP | 5,871 | 5,336 | 6,059 | 18,796 | 13,173 | 14,981 |
| HI-HAT, closed | 3,012 | 5,176 | 5,055 | 37,817 | 8,868 | 9,137 |
| CYM/BELL | 8,707 | 6,956 | 7,390 | 25,787 | 15,882 | 16,734 |
| FM DRUM | 15,105 | 7,963 | 12,638 | 34,784 | 17,785 | 26,984 |
| KIT, all eight slots | 67,273 | 46,854 | 54,030 | 205,926 | 110,394 | 124,915 |

Every MD and AR drum peaks below its V1. The closed hat's mean is higher because it rings longer than V1's, which is over in a few milliseconds; AR's clap is 3% higher too. With every slot struck, modeled L1 data misses rise from 9 to 19 (MD) and 13 (AR) a callback.

V1 costs what it did in 0.2.5: its nine struck workloads changed by at most 0.1% in the mean and 0.6% at the peak. These are model counts: no SP-16 was timed.

## The other machines' V2 (0.2.7)

Eight held notes (RAW TONE and RESO KICK: one hit), 64-frame callbacks at 44.1 kHz over blocks 48–192, on V1 and on V2 of the same build.

| Machine | Mean instructions, V1 | V2 | Change | Peak, V1 | V2 | L1 data misses, V1 → V2 |
|---|---:|---:|---:|---:|---:|---:|
| RAW TONE, one hit | 10,857 | 4,136 | −61.9% | 12,250 | 4,493 | 3 → 1 |
| TERRAIN | 77,850 | 74,163 | −4.7% | 77,850 | 74,163 | 3 → 2 |
| PHASEBEND | 91,978 | 70,403 | −23.5% | 91,978 | 70,403 | 3 → 2 |
| VOWEL | 123,563 | 69,720 | −43.6% | 130,213 | 76,964 | 3 → 2 |
| MALLET | 98,438 | 50,039 | −49.2% | 98,438 | 69,891 | 2 → 69 |
| PLUCK | 67,402 | 56,805 | −15.7% | 67,402 | 57,503 | 87 → 324 |
| WANDER | 72,994 | 34,991 | −52.1% | 75,317 | 36,395 | 11 → 2 |
| PULSAR | 97,585 | 38,134 | −60.9% | 135,652 | 44,885 | 4 → 2 |
| ORGAN | 58,282 | 35,299 | −39.4% | 58,282 | 35,299 | 3 → 2 |
| RESO KICK, one hit | 16,640 | 9,187 | −44.8% | 16,640 | 9,187 | 3 → 1 |

Eight new notes struck in one callback over eight held ones, at the peak:

| Machine | V1 | V2 | Change |
|---|---:|---:|---:|
| PLUCK | 234,196 | 185,656 | −20.7% |
| MALLET | 377,715 | 194,094 | −48.6% |
| WANDER | 175,609 | 98,061 | −44.2% |
| ORGAN | 145,348 | 112,071 | −22.9% |

The filter, DRIVE, amp and pan after every new engine work four samples at a time from 0.2.7. The new engines of 0.2.5 and 0.2.6 gain from that too, 0.2.6 against 0.2.7 (KIT's last slot plays RAW TONE's V2 now):

| Workload | Mean instructions, 0.2.6 | 0.2.7 | Change | Peak, 0.2.6 | 0.2.7 | Change |
|---|---:|---:|---:|---:|---:|---:|
| FM TONE, eight held, filter open | 65,338 | 65,171 | −0.3% | 65,338 | 65,171 | −0.3% |
| FM TONE, eight busy voices held | 117,422 | 103,769 | −11.6% | 118,576 | 103,778 | −12.5% |
| FM Keys triad | 38,249 | 31,602 | −17.4% | 39,541 | 32,894 | −16.8% |
| KIT on MD, all eight slots struck | 46,854 | 38,732 | −17.3% | 110,394 | 88,376 | −19.9% |
| KIT on AR, all eight slots struck | 54,030 | 45,910 | −15.0% | 124,915 | 102,897 | −17.6% |

V2 works on four samples at a time and 32 frames ahead, whatever the callback's size. TERRAIN runs two points at twice the rate where V1 runs one, so it saves least. PLUCK's two strings hold more than V1's one, and with eight low notes they no longer fit the L1 cache beside the rest: how much of its saving that takes back, only a unit can show. What a knob means is worked out again only when it moves.

V1 costs what it did in 0.2.6, within 0.3%, and its drums within 1.6%. These are model counts: no SP-16 was timed. An instruction count can flatter an engine. On an Apple ARM64 core, V2 takes 30–64% fewer cycles a block than V1 on eight machines. The two cheapest gain nothing there: RAW TONE takes about as many, RESO KICK 12% more.

## Voice fixes and FM routing (0.2.8)

Compared `44d64f7` (0.2.7-sp16.1, SHA-256 `12d4928e89a3d401eebb3234f5e06d7b59cd68cb729bf60eff56df597808bbd1`) with 0.2.8-sp16.1 (`d4624d0b20ec287eda717da40e17bfd0297ce7857d3e46457d7a45678e1cc150`). Both builds ran 64 frames at 44.1 kHz in Cortex-A9 QEMU. Each row goes from 0.2.7 to 0.2.8. The peak pair is the largest sum of two consecutive callbacks within blocks 48–192. Modeled L1 data misses are means across both stack layouts. Each layout produced the same instruction counts. All 22 workloads kept the same audio hashes across builds and layouts.

| Workload | Mean instructions | Change | Peak | Peak pair | L1 data misses |
|---|---:|---:|---:|---:|---:|
| FM, filter open | 65,171 → 61,219 | −6.1% | 65,171 → 61,219 | 130,342 → 122,438 | 4.1 → 4.2 |
| FM Keys triad | 31,602 → 30,135 | −4.6% | 32,894 → 31,472 | 65,788 → 62,944 | 1.8 → 3.7 |
| FM, eight busy voices | 103,769 → 97,657 | −5.9% | 103,778 → 97,666 | 207,547 → 195,323 | 26.8 → 35.8 |
| FM, replace eight | 105,823 → 99,613 | −5.9% | 234,193 → 226,101 | 446,554 → 426,158 | 60.4 → 67.7 |
| FM, replace twice | 106,206 → 100,005 | −5.8% | 291,171 → 284,563 | 503,580 → 484,620 | 33.1 → 43.2 |
| FM, replace at frame 7 | 105,985 → 99,772 | −5.9% | 257,614 → 249,090 | 469,975 → 449,147 | 60.6 → 67.8 |
| FM, same volume every frame | 111,994 → 105,725 | −5.6% | 1,296,391 → 1,267,543 | 1,400,174 → 1,365,214 | 30.0 → 37.2 |
| FM, moving volume every frame | 112,022 → 105,753 | −5.6% | 1,296,391 → 1,267,543 | 1,404,142 → 1,369,182 | 30.1 → 37.2 |
| MALLET | 50,039 → 46,844 | −6.4% | 69,891 → 64,675 | 139,782 → 129,350 | 66.9 → 69.8 |
| MALLET, replace eight | 66,310 → 60,639 | −8.6% | 194,094 → 183,030 | 306,790 → 286,647 | 185.1 → 148.0 |
| PLUCK | 56,805 → 56,901 | +0.2% | 57,503 → 57,599 | 114,376 → 114,568 | 323.9 → 442.2 |
| PLUCK, replace eight | 58,408 → 58,504 | +0.2% | 185,656 → 185,776 | 309,629 → 309,909 | 402.5 → 409.1 |

FM TONE computes the operators feeding each output at compile time. Each voice reuses its tuning while the inputs and modulation bounds allow it. MALLET skips groups of resonators that have had no excitation. Once excited, they keep ringing across retunes.

The twelve FM volume tests keep the volume steady or alternate two settings every 1, 2, 3, 4, 7 or 15 frames in block 128. Peak instruction counts fell by 2.2–4.0% across those tests. Very short splits still multiply the work. PLUCK costs slightly more and its modeled cache misses increase with eight held notes. In a separate comparison of TERRAIN within 0.2.8, V1 averaged 71,251 instructions and V2 averaged 74,275. V2 used 4.2% more instructions. These counts cannot establish a safe voice count or a hardware deadline.

To repeat these rows, use the toolchain below and the 0.2.7 build as the reference. Run `tools/bench-sp16.py` for modes `0 19 20 22 23 24 34 35 212 213 70 71 72 73 74 75 80 81 82 83 84 85`. The separate sound fingerprints also exercise deliberate changes to drum and string tails.

## Reproducing the earlier 0.2.1 comparison

Use the [SP-16 build instructions](../README.md#sp-16) and the GCC 11.4.0 image. In a checkout of the previous local commit `792153f`, build with `make sp16` and save its CLAP as `build/previous.clap` in the new checkout. On the host, extract the released CLAP for the compatibility test.

```sh
mkdir -p build
unzip -p Machine-0.2.1-sp16.4-SP-16.zip Plugins/Machine.clap > build/reference.clap
```

Inside the image, put the matching QEMU 7.2 plug-in header at `build/qemu-plugin.h` or set `QEMU_PLUGIN_INCLUDE` to its directory. Run the following from the new checkout.

```sh
make -j2 sp16-test
make sp16-compare SP16_REFERENCE=build/reference.clap
python3 tools/bench-sp16.py build/previous.clap build/Machine-sp16.clap > build/callbacks.csv
python3 tools/bench-sp16.py --retrigger build/previous.clap build/Machine-sp16.clap > build/strikes.csv
python3 tools/bench-sp16.py --sweep build/previous.clap build/Machine-sp16.clap > build/sweeps.csv
```

The benchmark uses QEMU 7.2.22 in user mode. Append case numbers for a subset, for example `22 23 24 28`. The runner checks the stereo hash, peak and redraw count for each workload. The CSV contains a row for each measured callback. The hash covers the entire render, including the first 48 unmeasured blocks.

Add `--strict-cache` to any of these benchmark commands to reject an increase in either L1 data or L1 instruction misses on any matched callback. Each layout is compared separately, including cold block 48. The default instruction-count check still applies. For example, run `python3 tools/bench-sp16.py --strict-cache --retrigger build/previous.clap build/Machine-sp16.clap > build/strikes.csv` to check each single drum and the eight simultaneous KIT hits.

With `--sweep`, eight simultaneous FM notes sustain through 145 consecutive automation blocks. Modes 80–85 move volume every 1, 2, 3, 4, 7 or 15 frames. Mode 86 moves cutoff every frame, 87 alternates cutoff and volume, 88 moves cutoff only on frames 33–63 and 89 moves cutoff every third frame. The editor stays closed. Compare blocks 49–192 for warm totals and count block 48 separately. Without this option modes 80–85 still send just one burst at block 128.

After changing ARMv7 function placement, run the sweep and also run modes `25 26` without `--sweep`. They send one volume or cutoff change per block with the editor open. Check the full warm window as well as block 128. A layout that keeps the voice and mixer loops in cache during dense edits can still evict code used by the filter or the scope. Recheck both data layouts and the release peak whenever the compiler or link order changes.

The QEMU plug-in counts guest instructions between markers around the process call. It models separate 32 KiB four-way L1 caches with 32-byte lines, guest virtual addresses and least-recently-used replacement. Both start empty at block 48 and warm for 80 calls before block 128. Only that block records distinct data lines. Both binaries run at the same guest path with the same arguments. Layout B adds 80 bytes to the environment. The model excludes host work between callbacks, prefetch and other threads.

| ARM CLAP | SHA-256 |
|---|---|
| 0.2.1-sp16.4 | `eac28cfed9d5fa958af78fefbccccde18d952ea68d4a91f5ffdfeec0d4bf4e59` |
| 0.2.1-sp16.5 | `ca4e5fe888da1a7c62bf76697283e278d673db21896304114041fcee5168b218` |
| 0.2.1-sp16.7 | `bc333037c0a2078eabf581e1afb75ecad3567c2fd5744c7cf4d713af2df96877` |

## FM TONE V2 response (0.2.9)

Compared `73513c3` (0.2.8-sp16.1, SHA-256 `d4624d0b20ec287eda717da40e17bfd0297ce7857d3e46457d7a45678e1cc150`) with 0.2.9-sp16.1 (`e2d66a21227e630918409462ba29a645ac67c762324b89ee12991f6f3c03d3f9`). Cortex-A9 QEMU counted 64-frame callbacks at 44.1 kHz. Each pair goes from 0.2.8 to 0.2.9. The peak pair is the largest sum of any two consecutive callbacks in blocks 48–192. Both stack layouts gave identical instruction counts and audio within a build. L1 data and instruction misses are modeled means across both layouts.

| Workload | Mean instructions | Change | Peak | Peak pair | L1D misses | L1I misses |
|---|---:|---:|---:|---:|---:|---:|
| Default | 61,219 → 61,939 | +1.2% | 61,219 → 61,939 | 122,438 → 123,878 | 4.2 → 2.3 | 2.1 → 12.2 |
| FM Keys triad | 30,135 → 29,849 | −0.9% | 31,472 → 31,604 | 62,944 → 63,208 | 3.7 → 1.8 | 2.3 → 12.3 |
| Eight busy voices | 97,657 → 96,949 | −0.7% | 97,666 → 96,958 | 195,323 → 193,907 | 35.8 → 19.3 | 2.8 → 12.8 |
| Replace eight | 99,613 → 98,851 | −0.8% | 226,101 → 218,677 | 426,158 → 417,322 | 67.7 → 66.7 | 4.6 → 14.5 |
| Replace twice | 100,005 → 99,206 | −0.8% | 284,563 → 271,623 | 484,620 → 470,268 | 43.2 → 27.5 | 4.9 → 14.8 |
| Replace at frame 7 | 99,772 → 99,010 | −0.8% | 249,090 → 241,706 | 449,147 → 440,351 | 67.8 → 66.7 | 5.3 → 15.0 |
| Repeated chords, panel open | 118,864 → 117,441 | −1.2% | 285,427 → 272,515 | 486,463 → 472,140 | 112.9 → 120.1 | 9.7 → 20.2 |
| Same volume every frame | 105,725 → 104,717 | −1.0% | 1,267,543 → 1,223,265 | 1,365,214 → 1,320,227 | 37.2 → 21.0 | 3.6 → 13.4 |
| Moving volume every frame | 105,753 → 104,744 | −1.0% | 1,267,543 → 1,223,265 | 1,369,182 → 1,324,195 | 37.2 → 21.1 | 3.8 → 13.6 |
| Fast decay | 111,242 → 113,622 | +2.1% | 111,251 → 113,631 | 222,493 → 227,253 | 44.0 → 31.3 | 2.8 → 2.9 |
| Fast decay, moving levels | 130,947 → 133,716 | +2.1% | 130,995 → 133,725 | 261,902 → 267,440 | 66.6 → 51.2 | 100.2 → 254.7 |
| Algorithm 4, moving levels | 133,626 → 133,256 | −0.3% | 133,813 → 133,495 | 267,259 → 266,518 | 162.6 → 158.3 | 117.6 → 228.0 |
| Algorithm 7 | 111,114 → 110,470 | −0.6% | 111,123 → 110,479 | 222,237 → 220,949 | 43.0 → 45.6 | 2.9 → 12.9 |
| Strike every eight blocks | 136,749 → 135,029 | −1.3% | 250,521 → 243,093 | 450,803 → 441,963 | 142.8 → 152.2 | 17.9 → 25.2 |

The engine computes two coefficients for the level curve when a voice changes tuning or depth. It ramps the resulting phase depth for slow envelopes. Fast changes still need the curve at each frame. Each algorithm has precomputed operator masks for X, Y and both. A new strike can change which mask a held key needs between grid points.

For modes 70–75 and 80–85 the host sends volume at intervals of 1, 2, 3, 4, 7 or 15 frames. The peak fell by 2.0–3.6%. Every-frame events still cost over a million guest instructions in one callback. Fast decay costs about 2% more. Modeled instruction misses rose in several scenes, particularly during level changes. These counts cannot establish a hardware deadline.

The first nine rows use `tests/bench-sp16.cpp` modes 0, 19, 20, 22, 23, 24, 28, 70 and 80. The last five are additional runs of the busy patch. Fast decay sets both decays to zero and A/B END to 0.5/0.7. Moving levels alternate A/B between 0.4/0.5 and 0.8/0.95 each callback. Algorithm 4 uses that movement with the original envelopes. Algorithm 7 holds the levels fixed. The last row strikes eight keys at frame 5 every eight callbacks.

All 24 FM workloads changed audio with the new response. Four controls (MALLET and PLUCK, sustained and replaced) retained their audio hashes. The standard benchmark's identical-audio check still applies to speed-only changes. These comparisons used its counter with separate hashes for each build.

## FM TONE V2 routing (0.2.10)

We compared `a1c93c7` (0.2.9-sp16.1, SHA-256 `e2d66a21227e630918409462ba29a645ac67c762324b89ee12991f6f3c03d3f9`) with 0.2.10-sp16.1 (`cb8b4c1fa8c8e9735be522580e292b5ec7a53c8f38d86249734bf32b20600d7c`) under Cortex-A9 QEMU. Each pair goes from 0.2.9 to 0.2.10. We counted 145 consecutive 64-frame callbacks at 44.1 kHz in each of two stack layouts. The peak pair sums the two most expensive adjacent callbacks. Cache columns give modeled mean misses per callback over both layouts. None of these measures establish physical SP-16 timing.

| Workload | Mean instructions | Change | Peak | Peak pair | L1D misses | L1I misses |
|---|---:|---:|---:|---:|---:|---:|
| Default | 61,939 → 61,636 | −0.5% | 61,939 → 61,636 | 123,878 → 123,272 | 2.3 → 2.3 | 12.2 → 2.2 |
| FM Keys triad | 29,849 → 29,672 | −0.6% | 31,604 → 31,401 | 63,208 → 62,802 | 1.8 → 1.8 | 12.3 → 2.4 |
| Eight busy voices | 96,949 → 94,214 | −2.8% | 96,958 → 94,223 | 193,907 → 188,437 | 19.3 → 8.6 | 12.8 → 7.7 |
| Replace eight | 98,851 → 96,070 | −2.8% | 218,677 → 213,358 | 417,322 → 406,532 | 66.7 → 57.6 | 14.5 → 9.6 |
| Replace twice | 99,206 → 96,418 | −2.8% | 271,623 → 265,336 | 470,268 → 458,510 | 27.5 → 16.4 | 14.8 → 10.0 |
| Replace at frame 7 | 99,010 → 96,225 | −2.8% | 241,706 → 235,747 | 440,351 → 428,921 | 66.7 → 57.7 | 15.0 → 10.2 |
| Repeated chords, panel open | 117,441 → 114,239 | −2.7% | 272,515 → 266,228 | 472,140 → 460,382 | 120.1 → 105.1 | 20.2 → 18.4 |
| Same volume every frame | 104,717 → 101,678 | −2.9% | 1,223,265 → 1,176,514 | 1,320,227 → 1,270,741 | 21.0 → 9.7 | 13.4 → 9.1 |
| Moving volume every frame | 104,744 → 101,706 | −2.9% | 1,223,265 → 1,176,514 | 1,324,195 → 1,274,709 | 21.1 → 9.7 | 13.6 → 9.3 |
| Fast decay | 113,622 → 105,127 | −7.5% | 113,631 → 105,136 | 227,253 → 210,263 | 31.3 → 19.6 | 2.9 → 7.8 |
| Fast decay, moving levels | 133,716 → 126,037 | −5.7% | 133,725 → 126,046 | 267,440 → 252,082 | 51.2 → 33.8 | 254.7 → 267.6 |
| Algorithm 4, moving levels | 133,256 → 128,377 | −3.7% | 133,495 → 128,616 | 266,518 → 256,760 | 158.3 → 90.9 | 228.0 → 249.8 |
| Algorithm 7 | 110,470 → 101,159 | −8.4% | 110,479 → 101,168 | 220,949 → 202,327 | 45.6 → 20.2 | 12.9 → 7.8 |
| Strike every eight blocks | 135,029 → 131,363 | −2.7% | 243,093 → 237,142 | 441,963 → 430,541 | 152.2 → 136.9 | 25.2 → 26.8 |

This uses the [0.2.9 workloads](#fm-tone-v2-response-029). A third build contained the sound changes alone. All 28 workload hashes matched that build after optimization, as did all 186 fingerprints. Both stack layouts gave identical instruction counts and audio within each build. MALLET and PLUCK retained their 0.2.9 audio in the four control cases.

All 24 FM cases used fewer instructions at the mean, at the peak and across the worst two and eight consecutive callbacks.

The oscillator reads four interpolated wave samples at a time without storing two full arrays of lookup positions. A fast envelope can reuse a value once the next sample rounds to that same value. Unchanged modulation coefficients and audible gains skip their ramps. Some instruction cache estimates still increase with moving levels, and per-frame automation remains expensive.

## FM TONE V2 decay (0.2.11)

We compared `0d0a8a5` (0.2.10-sp16.1, SHA-256 `cb8b4c1fa8c8e9735be522580e292b5ec7a53c8f38d86249734bf32b20600d7c`) with 0.2.11-sp16.1 (`4e20526950090166d035a3369f3724534e587d232a7c340c40ff529e75341db0`) under Cortex-A9 QEMU. Each pair goes from 0.2.10 to 0.2.11. Both stack layouts cover the same 145 consecutive 64-frame callbacks at 44.1 kHz. Peak pair is the largest sum of two consecutive callbacks. Cache columns are modeled mean misses per callback over both layouts. These counts cannot establish a physical deadline.

| Workload | Mean instructions | Change | Peak | Peak pair | L1D misses | L1I misses |
|---|---:|---:|---:|---:|---:|---:|
| Default | 61,636 → 61,940 | +0.5% | 61,636 → 61,940 | 123,272 → 123,880 | 2.3 → 2.3 | 2.2 → 2.3 |
| FM Keys triad | 29,672 → 29,812 | +0.5% | 31,401 → 31,545 | 62,802 → 63,090 | 1.8 → 1.8 | 2.4 → 12.4 |
| Eight busy voices | 94,214 → 91,206 | −3.2% | 94,223 → 91,215 | 188,437 → 182,421 | 8.6 → 18.0 | 7.7 → 22.6 |
| Replace eight | 96,070 → 93,009 | −3.2% | 213,358 → 207,106 | 406,532 → 394,264 | 57.6 → 62.8 | 9.6 → 24.4 |
| Replace twice | 96,418 → 93,350 | −3.2% | 265,336 → 258,132 | 458,510 → 445,290 | 16.4 → 25.4 | 10.0 → 24.8 |
| Replace at frame 7 | 96,225 → 93,160 | −3.2% | 235,747 → 229,055 | 428,921 → 416,213 | 57.7 → 63.1 | 10.2 → 25.1 |
| Repeated chords, panel open | 114,239 → 110,695 | −3.1% | 266,228 → 259,024 | 460,382 → 447,162 | 105.1 → 111.3 | 19.1 → 35.2 |
| Same volume every frame | 101,678 → 98,465 | −3.2% | 1,176,514 → 1,143,698 | 1,270,741 → 1,234,917 | 9.7 → 19.9 | 9.1 → 23.4 |
| Moving volume every frame | 101,706 → 98,492 | −3.2% | 1,176,514 → 1,143,698 | 1,274,709 → 1,238,885 | 9.7 → 19.9 | 9.3 → 23.6 |
| Fast decay | 105,127 → 104,839 | −0.3% | 105,136 → 104,848 | 210,263 → 209,687 | 19.6 → 21.1 | 7.8 → 47.7 |
| Fast decay, moving levels | 126,037 → 125,749 | −0.2% | 126,046 → 125,758 | 252,082 → 251,506 | 33.8 → 40.9 | 264.6 → 237.0 |
| Algorithm 4, moving levels | 128,377 → 125,481 | −2.3% | 128,616 → 125,720 | 256,760 → 250,968 | 90.9 → 87.7 | 243.3 → 229.4 |
| Algorithm 7 | 101,159 → 96,087 | −5.0% | 101,168 → 96,096 | 202,327 → 192,183 | 20.2 → 12.2 | 7.8 → 22.7 |
| Strike every eight blocks | 131,363 → 127,313 | −3.1% | 237,142 → 230,458 | 430,541 → 417,841 | 136.9 → 136.7 | 28.2 → 43.7 |
| FM Bell | 85,397 → 81,861 | −4.1% | 85,397 → 81,861 | 170,794 → 163,722 | 2.4 → 2.4 | 2.4 → 2.5 |
| Algorithm 7, decaying | 109,815 → 105,479 | −3.9% | 109,824 → 105,488 | 219,639 → 210,967 | 8.4 → 12.0 | 7.9 → 22.9 |

The [0.2.10 workloads](#fm-tone-v2-routing-0210) now also cover the FM Bell preset and algorithm 7 with both END values at zero, A DEC at 71% and B DEC at 81% of knob travel. Both use eight notes starting at MIDI 48. The held algorithm 7 test keeps both ends at full level.

Algorithm 7 mixes B1 and B2 before applying their common gain. An operator with feedback and no external modulation advances its phase in the feedback loop. When feedback depth stays constant, the loop also skips the array of repeated depths. A separate build with the new sound and the original feedback code matched the optimized build on all 186 fingerprints and all 30 workload hashes. Both stack layouts agreed on instruction counts and audio for all three builds.

Compared with 0.2.10, mean, peak, worst pair and worst eight instruction counts fell for the held and decaying algorithm 7 tests and for FM Bell. The default and FM Keys used about 0.5% more instructions. Modeled instruction cache misses increased for both algorithm 7 cases. On the decaying chord the estimate rose from 7.9 to 22.9 per block. Check these and rapid note replacements on the unit before drawing timing conclusions.

## FM TONE V2 decay (0.2.12)

We compared `384188f` (0.2.11-sp16.1, SHA-256 `4e20526950090166d035a3369f3724534e587d232a7c340c40ff529e75341db0`) with 0.2.12-sp16.1 (`e2e94b9fd366aa68b07258ecae32aac8ec5597c20afe14c463caaff3808e7e8b`) under Cortex-A9 QEMU. Each pair goes from 0.2.11 to 0.2.12. Both stack layouts cover the same 145 consecutive 64-frame callbacks at 44.1 kHz. Peak pair is the largest sum of two consecutive callbacks. Cache columns are modeled mean misses per callback over both layouts. These counts cannot establish a physical deadline.

| Workload | Mean instructions | Change | Peak | Peak pair | L1D misses | L1I misses |
|---|---:|---:|---:|---:|---:|---:|
| Default | 61,940 → 62,212 | +0.4% | 61,940 → 62,212 | 123,880 → 124,424 | 2.3 → 5.3 | 2.3 → 2.3 |
| FM Keys triad | 29,812 → 29,914 | +0.3% | 31,545 → 31,647 | 63,090 → 63,294 | 1.8 → 1.8 | 12.4 → 2.5 |
| Eight busy voices | 91,206 → 91,334 | +0.1% | 91,215 → 91,343 | 182,421 → 182,677 | 18.0 → 9.7 | 22.6 → 8.7 |
| Replace eight | 93,009 → 93,139 | +0.1% | 207,106 → 207,362 | 394,264 → 394,776 | 62.8 → 50.1 | 24.4 → 14.9 |
| Replace twice | 93,350 → 93,481 | +0.1% | 258,132 → 258,516 | 445,290 → 445,930 | 25.4 → 16.5 | 24.8 → 11.2 |
| Replace at frame 7 | 93,160 → 93,291 | +0.1% | 229,055 → 229,375 | 416,213 → 416,789 | 63.1 → 50.4 | 25.1 → 15.4 |
| Repeated chords, panel open | 110,695 → 110,848 | +0.1% | 259,024 → 259,408 | 447,162 → 447,802 | 111.3 → 88.0 | 35.2 → 33.6 |
| Same volume every frame | 98,465 → 98,620 | +0.2% | 1,143,698 → 1,147,794 | 1,234,917 → 1,239,141 | 19.9 → 10.9 | 23.4 → 9.7 |
| Moving volume every frame | 98,492 → 98,647 | +0.2% | 1,143,698 → 1,147,794 | 1,238,885 → 1,243,109 | 19.9 → 11.0 | 23.6 → 9.9 |
| Fast decay | 104,839 → 105,287 | +0.4% | 104,848 → 105,296 | 209,687 → 210,583 | 21.1 → 18.4 | 47.7 → 17.8 |
| Fast decay, moving levels | 125,749 → 126,197 | +0.4% | 125,758 → 126,206 | 251,506 → 252,402 | 40.9 → 32.3 | 237.0 → 218.0 |
| Algorithm 4, moving levels | 125,481 → 125,609 | +0.1% | 125,720 → 125,848 | 250,968 → 251,224 | 87.7 → 83.7 | 229.4 → 192.2 |
| Algorithm 7 | 96,087 → 91,111 | −5.2% | 96,096 → 91,120 | 192,183 → 182,231 | 12.2 → 9.7 | 22.7 → 8.7 |
| Strike every eight blocks | 127,313 → 127,490 | +0.1% | 230,458 → 230,778 | 417,841 → 418,417 | 136.7 → 114.2 | 43.7 → 30.3 |
| FM Bell | 81,861 → 77,221 | −5.7% | 81,861 → 77,221 | 163,722 → 154,442 | 2.4 → 5.5 | 2.5 → 2.4 |
| Algorithm 7, decaying | 105,479 → 100,839 | −4.4% | 105,488 → 100,848 | 210,967 → 201,687 | 12.0 → 9.8 | 22.9 → 8.8 |

The [0.2.11 workloads](#fm-tone-v2-decay-0211) use eight notes in the last two rows. Algorithm 7, decaying, sets both END values to zero, with A DEC at 71% and B DEC at 81%. The held test keeps both END values at full level.

With both outputs audible and MIX steady, algorithm 7 combines C, A and both Bs in one pass. Held envelopes skip the gain buffers. For a slow decay, the rate updates every 32 frames. Fast decays and turns use the per-frame path. Before the mixer optimization, the new curves took 96,151 instructions per held block and 105,943 per decaying block. Optimizing the mixer preserved all 186 fingerprints, the audio hashes of all 30 workloads and the samples in 48 stereo renders. Only algorithm 7 and FM Bell changed fingerprints against 0.2.11.

The mean, peak, worst adjacent pair and worst run of eight all fell by about 5.2% on held algorithm 7, 4.4% during decay and 5.7% on FM Bell. Other FM means increased by less than 0.5%. The cache model shows lower instruction misses on both algorithm 7 cases and more data misses on FM Bell. Timing on the unit remains open.

## FM TONE V2 gates (0.2.13)

We compared `025459d` (0.2.12-sp16.1, SHA-256 `e2e94b9fd366aa68b07258ecae32aac8ec5597c20afe14c463caaff3808e7e8b`) with 0.2.13-sp16.1 (`a79361bd02227991d6e2d2b891da646d36668a60d158683e23a3da8d83982961`) under Cortex-A9 QEMU. Each pair goes from 0.2.12 to 0.2.13. Both stack layouts cover the same 145 consecutive 64-frame callbacks at 44.1 kHz. Peak pair is the largest sum of two consecutive callbacks. Cache columns are modeled mean misses per callback over both layouts. These counts cannot establish a physical deadline.

| Workload | Mean instructions | Change | Peak | Peak pair | L1D misses | L1I misses |
|---|---:|---:|---:|---:|---:|---:|
| Default | 62,212 → 62,268 | +0.1% | 62,212 → 62,268 | 124,424 → 124,536 | 5.3 → 2.3 | 2.3 → 2.3 |
| FM Keys triad | 29,914 → 29,940 | +0.1% | 31,647 → 31,673 | 63,294 → 63,346 | 1.8 → 1.8 | 2.5 → 2.5 |
| Eight busy voices | 91,334 → 91,486 | +0.2% | 91,343 → 91,495 | 182,677 → 182,981 | 9.7 → 16.8 | 8.7 → 29.6 |
| Replace eight | 93,139 → 93,294 | +0.2% | 207,362 → 207,810 | 394,776 → 395,520 | 50.1 → 45.8 | 14.9 → 32.5 |
| Replace twice | 93,481 → 93,638 | +0.2% | 258,516 → 259,199 | 445,930 → 446,909 | 16.5 → 23.6 | 11.2 → 31.4 |
| Replace at frame 7 | 93,291 → 93,446 | +0.2% | 229,375 → 229,834 | 416,789 → 417,544 | 50.4 → 45.9 | 15.4 → 33.6 |
| Repeated chords, panel open | 110,848 → 111,042 | +0.2% | 259,408 → 260,091 | 447,802 → 448,781 | 88.2 → 86.8 | 33.6 → 30.9 |
| Same volume every frame | 98,620 → 98,777 | +0.2% | 1,147,794 → 1,148,630 | 1,239,141 → 1,240,129 | 10.9 → 17.7 | 9.7 → 30.4 |
| Moving volume every frame | 98,647 → 98,804 | +0.2% | 1,147,794 → 1,148,630 | 1,243,109 → 1,244,097 | 11.0 → 17.7 | 9.9 → 30.6 |
| Fast decay | 105,287 → 105,823 | +0.5% | 105,296 → 105,832 | 210,583 → 211,655 | 18.4 → 28.5 | 17.8 → 43.8 |
| Fast decay, moving levels | 126,197 → 126,717 | +0.4% | 126,206 → 126,726 | 252,402 → 253,442 | 32.3 → 45.6 | 217.0 → 312.5 |
| Algorithm 4, moving levels | 125,609 → 125,745 | +0.1% | 125,848 → 125,984 | 251,224 → 251,496 | 83.7 → 83.1 | 191.2 → 254.2 |
| Algorithm 7 | 91,111 → 91,263 | +0.2% | 91,120 → 91,272 | 182,231 → 182,535 | 9.7 → 16.8 | 8.7 → 25.6 |
| Strike every eight blocks | 127,490 → 127,709 | +0.2% | 230,778 → 231,237 | 418,417 → 419,172 | 114.3 → 106.4 | 30.8 → 46.0 |
| FM Bell | 77,221 → 74,861 | −3.1% | 77,221 → 74,861 | 154,442 → 149,722 | 5.5 → 5.3 | 2.4 → 2.4 |
| Algorithm 7, decaying | 100,839 → 98,479 | −2.3% | 100,848 → 98,488 | 201,687 → 196,967 | 9.8 → 17.0 | 8.8 → 25.7 |
| Gate A, release | 102,644 → 98,123 | −4.4% | 129,015 → 139,850 | 233,502 → 241,977 | 10.0 → 19.0 | 9.5 → 27.7 |
| Gate B, release | 102,644 → 99,397 | −3.2% | 129,015 → 140,178 | 233,502 → 242,305 | 10.0 → 19.1 | 9.5 → 27.6 |
| Gate both, release | 102,644 → 96,326 | −6.2% | 129,015 → 138,994 | 233,502 → 241,121 | 10.0 → 19.1 | 9.5 → 27.7 |

The three gate rows release eight notes together at sample offset 7 in callback 128. Both versions receive the same note-offs. 0.2.12 triggers both envelopes. The 0.2.13 runs gate A, B or both. Each uses algorithm 7 with both END values at zero, A DEC at 71% and B DEC at 81%. The separate decaying row uses the same controls with both groups triggered, without releasing the keys.

The mixer now applies moving gains without separate gain buffers when both outputs are audible and MIX is steady. With no gate selected, the decaying workload uses 2.3% fewer instructions and FM Bell 3.1% fewer. Held algorithm 7 costs 0.2% more. Before the mixer change the same gated engine used 100,895 instructions per decaying callback. All 186 fingerprints, 33 workload hashes and 62 stereo renders matched across the optimization. All 186 existing fingerprints also matched 0.2.12.

Holding the gates reduces the mean count by 3.2–6.2% against the previous triggered build. A release inside a 32-frame ramp uses the per-frame path until the next boundary. With all eight notes released together the peak increased by 7.7–8.7%, and the worst adjacent pair rose by 3.3–3.8%. The worst run of eight callbacks fell by 0.6–0.8%. Modeled instruction and data misses rose in these gate tests. Unit timing, particularly for the single release block, remains unverified.

## FM TONE V2 motion (0.2.14)

The previous column in each pair is 0.2.13-sp16.1 (`355fb1d`, SHA-256 `a79361bd02227991d6e2d2b891da646d36668a60d158683e23a3da8d83982961`). The next is 0.2.14-sp16.1 (`538355c7f02bddeb85f3cd666e2ddb6c6a8b7e517be75156729ee7d897cd217b`). Cortex-A9 QEMU counted 145 consecutive callbacks of 64 frames at 44.1 kHz in two stack layouts. The peak pair sums the two most expensive adjacent blocks. Cache values are modeled mean misses per callback. The counts do not establish time on an SP-16.

| Workload | Mean instructions | Change | Peak | Peak pair | L1D misses | L1I misses |
|---|---:|---:|---:|---:|---:|---:|
| Default | 62,268 → 62,577 | +0.5% | 62,268 → 62,577 | 124,536 → 125,154 | 2.3 → 2.4 | 2.3 → 2.4 |
| FM Keys triad | 29,940 → 30,102 | +0.5% | 31,673 → 31,838 | 63,346 → 63,676 | 1.8 → 1.9 | 2.5 → 7.5 |
| Eight busy voices | 91,486 → 91,815 | +0.4% | 91,495 → 91,824 | 182,981 → 183,639 | 16.8 → 7.9 | 29.6 → 17.7 |
| Replace eight | 93,294 → 93,626 | +0.4% | 207,810 → 208,398 | 395,520 → 396,693 | 45.8 → 38.4 | 32.5 → 19.6 |
| Replace twice | 93,638 → 93,973 | +0.4% | 259,199 → 260,048 | 446,909 → 448,343 | 23.6 → 15.5 | 31.4 → 19.9 |
| Replace at frame 7 | 93,446 → 93,779 | +0.4% | 229,834 → 230,619 | 417,544 → 418,914 | 45.9 → 38.4 | 33.6 → 20.0 |
| Repeated chords, panel open | 111,042 → 111,398 | +0.3% | 260,091 → 260,917 | 448,781 → 450,171 | 61.5 → 66.2 | 33.6 → 44.7 |
| Same volume every frame | 98,777 → 99,173 | +0.4% | 1,148,630 → 1,158,681 | 1,240,129 → 1,250,512 | 17.7 → 8.8 | 30.4 → 23.5 |
| Moving volume every frame | 98,804 → 99,200 | +0.4% | 1,148,630 → 1,158,681 | 1,244,097 → 1,254,480 | 17.7 → 8.8 | 30.6 → 23.7 |
| Fast decay | 105,823 → 106,232 | +0.4% | 105,832 → 106,241 | 211,655 → 212,473 | 19.4 → 15.0 | 46.8 → 18.9 |
| Fast decay, moving levels | 126,717 → 127,043 | +0.3% | 126,726 → 127,052 | 253,442 → 254,094 | 43.9 → 29.7 | 310.5 → 222.0 |
| Algorithm 4, moving levels | 125,745 → 125,986 | +0.2% | 125,984 → 126,235 | 251,496 → 251,977 | 83.5 → 77.5 | 252.2 → 181.2 |
| Algorithm 7 | 91,263 → 91,576 | +0.3% | 91,272 → 91,585 | 182,535 → 183,161 | 19.1 → 14.7 | 28.6 → 13.7 |
| Strike every eight blocks | 127,709 → 128,144 | +0.3% | 231,237 → 232,032 | 419,172 → 420,552 | 70.4 → 88.1 | 48.2 → 24.1 |
| FM Bell | 74,861 → 75,138 | +0.4% | 74,861 → 75,138 | 149,722 → 150,276 | 4.8 → 2.4 | 2.4 → 2.5 |
| Algorithm 7, decaying | 98,479 → 98,792 | +0.3% | 98,488 → 98,801 | 196,967 → 197,593 | 19.2 → 14.8 | 28.7 → 13.9 |
| Gate A, release | 98,123 → 98,373 | +0.3% | 139,850 → 133,508 | 241,977 → 235,948 | 24.1 → 15.3 | 30.6 → 15.2 |
| Gate B, release | 99,397 → 99,664 | +0.3% | 140,178 → 133,852 | 242,305 → 236,292 | 24.1 → 15.2 | 30.6 → 15.1 |
| Gate both, release | 96,326 → 96,593 | +0.3% | 138,994 → 132,668 | 241,121 → 235,108 | 24.0 → 15.2 | 30.7 → 15.2 |
| Gate A with sweep and width | 98,123 → 110,696 | +12.8% | 139,850 → 146,136 | 241,977 → 260,834 | 24.1 → 31.1 | 30.6 → 81.0 |

The release tests use eight notes on algorithm 7. The notes end together at frame 7 of callback 128, with A/B DEC at 71% and 81% and both END levels zero. Both builds hold the same groups. After note-off, ARMv7 can evaluate the two falling curves together for the rest of the 32-frame control interval. The mixer reads the envelope values directly. The largest eight-block totals for gates A, B and both were 854,739 → 850,588, 855,067 → 850,932 and 853,883 → 849,748.

The final row measures extra work. Both builds start at MIX 72%. Only 0.2.14 has the B1 phase offset, MIX sweep and stereo width. For this deliberately busy patch the peak before the ARMv7 mixer and envelope changes was 159,720. After optimization it was 146,136, still 4.5% above the dry 0.2.13 peak. The sweep runs once and the stereo taps are shared across the voices. Leave Width and Mix Sweep at zero for the prior signal path.

All 186 SP-16 fingerprints and all 31 earlier stereo comparison mappings matched 0.2.13. The optimized build matched the same features before optimization in all 34 workload hashes and the 37- and 64-frame comparison renders.

An additional single-voice check uses MIDI note 60 at 44.1 kHz with the comparison controls. It deliberately releases at frame 7 of callback 128 (about 186 ms), during the sweep. The listening example holds the note for 2.51 seconds.

| Patch | Mean instructions | Peak | Peak pair |
|---|---:|---:|---:|
| Previous settings on 0.2.13 | 13,656 | 19,335 | 33,497 |
| Same settings on 0.2.14 | 13,745 | 18,631 | 32,892 |
| Revised settings with Width off | 11,702 | 16,231 | 28,588 |
| Revised settings with Width on | 18,970 | 23,581 | 43,206 |

Width accounts for about 7,300 extra instructions per active 64-frame block in the last two rows. It runs once per bus, including on one note. The control is optional. We have no physical measurements for this build.

## FM TONE V2 release and width (0.2.15)

The first value in each pair comes from 0.2.14-sp16.1 (`b72752c`, SHA-256 `538355c7f02bddeb85f3cd666e2ddb6c6a8b7e517be75156729ee7d897cd217b`). The second comes from 0.2.15-sp16.1 (`5e4b767160a582dec7004e11eeeb9ca1fe8344e1708cc0d5488faa295a16c821`). Cortex-A9 QEMU counted 145 consecutive 64-frame calls at 44.1 kHz per workload in each of two stack layouts. Peak pair sums the two most expensive adjacent calls. L1 values are modeled mean misses per call. These counts do not establish hardware time.

| Workload | Mean instructions | Change | Peak | Peak pair | L1D misses | L1I misses |
|---|---:|---:|---:|---:|---:|---:|
| Default | 62,577 → 62,629 | +0.1% | 62,577 → 62,629 | 125,154 → 125,258 | 2.4 → 2.4 | 2.4 → 2.3 |
| FM Keys triad | 30,102 → 30,111 | +0.0% | 31,838 → 31,844 | 63,676 → 63,688 | 1.9 → 1.9 | 7.5 → 2.5 |
| Eight busy voices | 91,815 → 91,899 | +0.1% | 91,824 → 91,908 | 183,639 → 183,807 | 7.9 → 28.2 | 17.7 → 10.8 |
| Replace eight | 93,626 → 93,712 | +0.1% | 208,398 → 208,650 | 396,693 → 397,125 | 38.4 → 62.8 | 19.6 → 12.6 |
| Replace twice | 93,973 → 94,060 | +0.1% | 260,048 → 260,407 | 448,343 → 448,882 | 15.5 → 36.0 | 19.9 → 12.9 |
| Replace at frame 7 | 93,779 → 93,865 | +0.1% | 230,619 → 230,802 | 418,914 → 419,277 | 38.4 → 63.1 | 20.0 → 13.1 |
| Repeated chords, panel open | 111,399 → 111,507 | +0.1% | 260,918 → 261,277 | 450,173 → 450,712 | 85.4 → 118.3 | 45.0 → 18.9 |
| Same volume every frame | 99,173 → 99,245 | +0.1% | 1,158,681 → 1,156,995 | 1,250,512 → 1,248,910 | 8.8 → 29.7 | 23.5 → 11.6 |
| Moving volume every frame | 99,200 → 99,272 | +0.1% | 1,158,681 → 1,156,995 | 1,254,480 → 1,252,878 | 8.8 → 29.7 | 23.7 → 11.8 |
| Fast decay | 106,233 → 106,269 | +0.0% | 106,242 → 106,278 | 212,475 → 212,547 | 54.0 → 36.4 | 14.0 → 3.0 |
| Fast decay, moving levels | 127,044 → 127,138 | +0.1% | 127,053 → 127,147 | 254,096 → 254,284 | 76.9 → 58.5 | 216.1 → 214.1 |
| Algorithm 4, moving levels | 125,987 → 126,134 | +0.1% | 126,236 → 126,373 | 251,979 → 252,274 | 95.2 → 93.9 | 169.8 → 200.6 |
| Algorithm 7 | 91,577 → 91,645 | +0.1% | 91,586 → 91,654 | 183,163 → 183,299 | 11.2 → 17.0 | 13.7 → 15.7 |
| Strike every eight blocks | 128,145 → 128,259 | +0.1% | 232,033 → 232,206 | 420,554 → 420,907 | 111.9 → 153.6 | 24.7 → 20.8 |
| FM Bell | 75,139 → 75,175 | +0.0% | 75,139 → 75,175 | 150,278 → 150,350 | 2.4 → 2.4 | 2.5 → 2.4 |
| Algorithm 7, decaying | 98,793 → 98,829 | +0.0% | 98,802 → 98,838 | 197,595 → 197,667 | 11.2 → 19.6 | 13.9 → 15.9 |
| Gate A, release | 98,374 → 98,436 | +0.1% | 133,509 → 133,500 | 235,950 → 235,977 | 11.9 → 18.8 | 15.2 → 17.2 |
| Gate B, release | 99,665 → 99,727 | +0.1% | 133,853 → 133,844 | 236,294 → 236,321 | 11.8 → 20.3 | 15.1 → 17.1 |
| Gate both, release | 96,594 → 96,665 | +0.1% | 132,669 → 132,668 | 235,110 → 235,145 | 12.0 → 18.9 | 15.3 → 17.3 |
| Gate A, fixed mix | 98,374 → 98,436 | +0.1% | 133,509 → 133,500 | 235,950 → 235,977 | 11.9 → 18.9 | 15.2 → 17.2 |
| Add sweep | 103,429 → 101,726 | −1.6% | 138,787 → 136,878 | 246,218 → 242,581 | 16.9 → 34.5 | 56.7 → 24.6 |
| Add width alone | 105,643 → 103,385 | −2.1% | 140,859 → 138,821 | 250,568 → 246,244 | 36.1 → 39.0 | 67.1 → 44.4 |
| Sweep and width | 110,697 → 106,674 | −3.6% | 146,137 → 142,199 | 260,836 → 252,848 | 42.4 → 55.2 | 81.0 → 49.9 |

The last four rows use algorithm 7, MIX at 72%, B1 Phase at 32%, A gated, B triggered, both End values at zero, A Decay at 71% and B Decay at 81%. All eight notes release at frame 7 of callback 128. Sweep is −73% over about 1.19 s and Width is 27.355%. Subtracting the fixed mix row isolates the extra work. Width fell from 7,269 to 4,949 instructions per block (−31.9%) and the sweep from 5,055 to 3,290 (−34.9%). The ARMv7 width bus calculates four tap positions and interpolations together. The moving mixer for algorithm 7 reuses one set of gains for even and odd oversamples.

Adding Release Mix at +49.5% and Focus at 100% to the last row raises the new mean to 108,551, the peak to 144,145 and the peak pair to 257,072. The identical sound before optimization took 113,194 on average and peaked at 148,714. The two new parameters default to zero. In a separate test with Width on and the sweep off, adding both controls to the 0.2.15 build gave a 1.6% higher peak pair and a 3.2% higher worst run of eight callbacks than 0.2.14, even though the mean fell 6.2%. Modeled data misses rose for several held and repeated chords. The largest peak during per-frame changes still exceeds one million instructions.

### One voice

The early test releases MIDI 60 at the same offset as the eight-note test. The late test releases it at 2.51 s and measures 3.135–3.345 s from note-on. The new patch changes the operator envelopes, filter, levels and mix controls. The middle row for each window repeats the old patch with exactly the same settings.

| Window and patch | Mean instructions | Peak | Peak pair |
|---|---:|---:|---:|
| Early, previous patch on 0.2.14 | 18,971 | 23,582 | 43,208 |
| Early, previous patch on 0.2.15 | 16,647 | 21,539 | 38,837 |
| Early, new patch on 0.2.15 | 18,138 | 23,058 | 41,976 |
| Late, previous patch on 0.2.14 | 21,134 | 21,143 | 42,277 |
| Late, previous patch on 0.2.15 | 18,806 | 18,815 | 37,621 |
| Late, new patch on 0.2.15 | 20,427 | 20,624 | 41,050 |

In a separate run with one stack layout, disabling Focus on the new patch took the late mean to 18,875. Turning off Release Mix alone took it to 20,359. Release Mix settles once the amp drops to one fifth of its first release level. That lets the steady mixer resume while the voice still rings.

All 186 SP-16 fingerprints matched the previous build. The optimized build matched all 47 workload hashes with the same controls before optimization. The 37- and 64-frame stereo renders agree across the optimization and with the previous build at its original settings.

## FM TONE V2 Air and release peaks (0.2.16)

The left number uses 0.2.15-sp16.1 (`393dc3e`, SHA-256 `5e4b767160a582dec7004e11eeeb9ca1fe8344e1708cc0d5488faa295a16c821`). The right number uses 0.2.16-sp16.1 (SHA-256 `dfd0ab6ea978aea98f83d4c396e85556555e085897b8eb6dec96597fc7647b24`). The Cortex-A9 QEMU fixture covers 145 consecutive 64-frame callbacks at 44.1 kHz per test, over two stack layouts. Mean and peak count ARM instructions per callback. Worst two and worst eight sum adjacent callbacks. L1 D and L1 I are modeled mean data and instruction cache misses per callback. These figures cannot establish the time the SP-16 spends in the plug-in.

### Same settings

The first table holds the parameters fixed. The gate cases release eight notes at frame 7 in callback 128. The last six rows use algorithm 7, Gate A and B1 Phase at 32%. Where enabled, Width is 27.355%, Mix Sweep is −73% over 1.19 s, Release Mix is +49.5% and Focus is 100%. Air defaults to zero.

| Test | Mean | Peak | Peak change | Worst two | Worst eight | L1 D | L1 I |
|---|---:|---:|---:|---:|---:|---:|---:|
| Held chord | 91,899 → 92,674 | 91,908 → 92,683 | +0.84% | 183,807 → 185,357 | 735,201 → 741,401 | 28.2 → 11.8 | 10.8 → 135.5 |
| Replace chord | 93,712 → 94,501 | 208,650 → 210,265 | +0.77% | 397,125 → 400,283 | 996,915 → 1,005,107 | 62.8 → 46.3 | 12.6 → 138.8 |
| Volume every sample | 99,272 → 99,561 | 1,156,995 → 1,087,363 | −6.02% | 1,252,878 → 1,184,021 | 1,804,272 → 1,740,065 | 29.7 → 14.0 | 11.8 → 172.8 |
| FM Bell | 75,175 → 74,478 | 75,175 → 74,478 | −0.93% | 150,350 → 148,956 | 601,400 → 595,824 | 2.4 → 2.5 | 2.5 → 16.4 |
| Gate A | 98,436 → 98,614 | 133,500 → 128,839 | −3.49% | 235,977 → 230,843 | 850,839 → 842,867 | 18.8 → 19.9 | 17.2 → 137.7 |
| Gate B | 99,727 → 99,887 | 133,844 → 129,167 | −3.49% | 236,321 → 231,171 | 851,183 → 843,195 | 20.3 → 27.9 | 17.1 → 139.8 |
| Gate A and B | 96,665 → 96,843 | 132,668 → 128,007 | −3.51% | 235,145 → 230,011 | 850,007 → 842,035 | 18.9 → 19.4 | 17.3 → 137.8 |
| Fixed mix | 98,436 → 98,614 | 133,500 → 128,839 | −3.49% | 235,977 → 230,843 | 850,839 → 842,867 | 18.9 → 20.0 | 17.2 → 137.7 |
| Sweep | 101,726 → 102,048 | 136,878 → 132,377 | −3.29% | 242,581 → 237,751 | 876,799 → 869,995 | 34.5 → 19.2 | 24.6 → 144.2 |
| Width | 103,385 → 103,668 | 138,821 → 134,139 | −3.37% | 246,244 → 241,195 | 890,782 → 883,531 | 39.0 → 36.8 | 39.4 → 177.7 |
| Width and sweep | 106,674 → 107,101 | 142,199 → 137,677 | −3.18% | 252,848 → 248,103 | 916,742 → 910,659 | 55.2 → 37.5 | 44.9 → 188.3 |
| Width, Release Mix and Focus | 99,095 → 99,572 | 140,767 → 136,271 | −3.19% | 254,622 → 250,307 | 937,762 → 934,533 | 42.2 → 33.3 | 38.2 → 204.6 |
| All four controls | 108,551 → 109,140 | 144,145 → 139,809 | −3.01% | 257,072 → 252,917 | 934,644 → 931,575 | 55.9 → 36.8 | 45.0 → 215.1 |

### Single note

The next two tables compare the previous fit with the current one, including Air at 100%. The first table plays MIDI 60 at velocity 0.8. Short gates release about 186 ms after note-on while Mix Sweep is active. The timed rows use a 2.51 s gate. The labels show seconds from note-on.

| Test | Mean | Peak | Peak change | Worst two | Worst eight | L1 D | L1 I |
|---|---:|---:|---:|---:|---:|---:|---:|
| Short gate, mono | 11,733 → 11,767 | 16,266 → 15,767 | −3.07% | 28,686 → 28,164 | 103,206 → 102,546 | 2.7 → 5.1 | 7.0 → 79.3 |
| Short gate, stereo | 18,138 → 18,309 | 23,058 → 22,572 | −2.11% | 41,976 → 41,625 | 155,484 → 155,943 | 9.3 → 11.8 | 27.4 → 144.8 |
| 3.14–3.35 s | 20,427 → 20,581 | 20,624 → 20,759 | +0.65% | 41,050 → 41,320 | 163,606 → 164,936 | 10.2 → 10.4 | 28.1 → 136.7 |
| 3.72–3.93 s | 20,426 → 20,651 | 20,426 → 20,659 | +1.14% | 40,852 → 41,318 | 163,408 → 165,272 | 10.3 → 10.6 | 27.9 → 136.5 |
| 4.11–4.32 s | 20,317 → 20,675 | 20,426 → 20,675 | +1.22% | 40,852 → 41,350 | 163,408 → 165,400 | 9.9 → 10.0 | 28.0 → 136.5 |

### Eight notes

The stack plays MIDI 48, 55, 60, 62, 64, 67, 71 and 74 at full velocity. Both fits use the same reduced level for chords. The 2.51 s gate row straddles the release itself, at frame 35 of callback 128.

| Test | Mean | Peak | Peak change | Worst two | Worst eight | L1 D | L1 I |
|---|---:|---:|---:|---:|---:|---:|---:|
| Short gate | 88,735 → 89,146 | 121,569 → 117,569 | −3.29% | 216,024 → 212,061 | 782,754 → 779,013 | 13.9 → 20.9 | 32.6 → 207.7 |
| 2.51 s gate | 105,104 → 103,806 | 136,404 → 129,742 | −4.88% | 246,815 → 239,658 | 912,377 → 906,306 | 19.8 → 26.7 | 40.0 → 213.8 |
| 3.72–3.93 s | 108,479 → 109,012 | 108,479 → 109,076 | +0.55% | 216,958 → 218,152 | 867,832 → 872,608 | 18.8 → 32.0 | 32.9 → 210.5 |
| 4.11–4.32 s | 107,622 → 109,092 | 108,479 → 109,092 | +0.57% | 216,958 → 218,184 | 867,832 → 872,736 | 17.8 → 30.6 | 33.0 → 210.5 |

### Implementation and limits

A note-off can split an audio block in the middle of a four-sample group. The decimator shifts just the valid lanes into its history. The width taps compute the final group together on ARMv7 and advance by the number of frames actually used. Algorithm 7 skips the unused B1 modulation depth. The paired operator envelopes and shared amp decay update adjacent samples together in the original multiplication order.

All 186 reference hashes on each target stayed fixed. The optimized version matched a build with only the intended sound changes across the stress cases, including audio with Air on. The full-note comparison also matched across 37- and 64-frame host buffers.

On the eight-note 2.51 s gate, changing the fit and the engine together reduces the release peak by 4.88%. The optimization alone reduces it by 3.53% against the same patch with the new sound and the previous inner loops. In the last window the new fit costs 0.57% more at peak and 1.37% more on average. At fixed settings with all four controls, the release peak falls 3.01% while the mean rises 0.54%.

The data cache and instruction cache move in different directions. With all four controls the modeled instruction-cache misses rise from 45 to 215 per call on average. With a volume change on every sample the worst callback still exceeds one million instructions. A smaller loop reduced instruction misses but raised the peak on the moving-mix release and increased the held chord cost by another 2%. This build keeps the faster release path. Check repeated chords, rapid automation and the end of the fade on hardware before relying on these savings.

## FM TONE V2 pitch drop (0.2.17)

Compared 0.2.16-sp16.1 (`724421b`, SHA-256 `dfd0ab6ea978aea98f83d4c396e85556555e085897b8eb6dec96597fc7647b24`) with 0.2.17-sp16.1 (SHA-256 `f93288208d7a672d45ce5441187633810d7f6fbb1fbffc8cb2dce7ffd60a5d8c`). The test plays one full-velocity MIDI 48 kick on FM Tone V2 algorithm 7 with both operator groups triggered, a fixed mix, no width and a 460 ms gate. On the second build the earlier fit keeps Pitch Drop at zero. The new fit adds a 6.84-octave drop over 83.3 ms and changes the other sound settings as well.

Each row measures 145 consecutive 64-frame plug-in callbacks at 44.1 kHz under Cortex-A9 QEMU. The attack window starts at note-on. The key-up window begins 80 blocks before note-off, which lands at frame 62. The body starts 145 blocks after note-on. Mean and peak count instructions per callback. Worst four is the highest four-block moving average. D and I are peak modeled L1 data and instruction misses across both layouts. The instruction traces matched across the layouts. These numbers do not establish real-time CPU usage on the unit.

| Window | Build and settings | Mean | Peak | Worst four | D | I |
|---|---|---:|---:|---:|---:|---:|
| Attack | 0.2.16, earlier fit | 13,372.4 | 21,690 | 15,646.5 | 699 | 724 |
| Attack | 0.2.17, earlier fit | 13,242.1 | 21,623 | 15,543.5 | 708 | 738 |
| Attack | 0.2.17, new fit | 13,683.2 | 26,984 | 17,808.5 | 721 | 824 |
| Key-up | 0.2.16, earlier fit | 13,144.5 | 16,255 | 13,914.2 | 272 | 399 |
| Key-up | 0.2.17, earlier fit | 13,013.3 | 16,102 | 13,777.8 | 272 | 406 |
| Key-up | 0.2.17, new fit | 13,013.3 | 16,102 | 13,777.8 | 256 | 406 |
| Body | 0.2.16, earlier fit | 13,114.0 | 13,114 | 13,114.0 | 251 | 399 |
| Body | 0.2.17, earlier fit | 12,983.0 | 12,983 | 12,983.0 | 252 | 406 |
| Body | 0.2.17, new fit | 12,983.0 | 12,983 | 12,983.0 | 256 | 406 |

The renderer skips the source search for unmodulated operators. On ARMv7 it reuses each pair of tap gains across both oversamples while the envelopes change at a fixed mix. With identical settings, key-up peak fell 0.94% and the busiest four-block mean fell 0.98%. Instruction cache pressure increased at release. The fitted attack costs 24.4% more at peak. Pitch changes trigger retuning and the high-note modulation limit check for the duration of the drop. The code returns to the existing tuning cache at the end of the fall.

All 186 earlier fingerprints per target were unchanged. The previous kick, a gated bass and a long stereo release rendered identically on both ARMv7 builds. The new kick matched across 37- and 64-frame blocks at 44.1 and 48 kHz, including separate retrigger and untrimmed release checks at 48 kHz. Physical attack and release timing, repeated hits, dense arrangements and listening still need a unit check.
