# Machine SP-16 0.2.1-sp16.5

Compared with the [0.2.1-sp16.4 release](https://github.com/hdslave/hdslave-Machine/releases/tag/sp16-v0.2.1-sp16.4), the new build used fewer ARM instructions in every one of 18,850 paired callbacks. The biggest drop in peak work came when replacing eight MODAL voices. The 101 existing audio fingerprints stayed unchanged.

These measurements come from Cortex-A9 QEMU. No physical SP-16 was timed, and no listening test for crackles was performed. The counts cannot establish a real-time deadline or a safe track count.

## What changed

- FM converts signed phase offsets directly on ARMv7. Shared tuning, mix, pitch, LFO, filter and ORGAN calculations are reused when their inputs match. Each voice retains its own filter history and fades.
- Starting a voice leaves unrelated MODAL and GENDY arrays alone. Strikes with the same MODAL settings reuse pitch-independent coefficients.
- PLUCK tracks how much of the string has been written. Unwritten samples read as zero, saving a full delay-line clear on every strike. The loop is retuned when its inputs change.
- Volume and cutoff automation update the controls they affect. The engine accounts for changes to the host's floating-point rounding mode.

## Cost per passage

Each build ran 65 workloads using 64-frame callbacks at 44.1 kHz. The totals include blocks 48 through 192 in both stack layouts, with equal weight per callback. The mix of workloads includes many rapid FM and ORGAN edits. The percentages describe this test suite.

| Metric | 0.2.1-sp16.4 | 0.2.1-sp16.5 | Reduction |
|---|---:|---:|---:|
| ARM instructions | 3,035,433,788 | 1,847,767,304 | 39.13% |
| Modeled L1 data misses | 180,834 | 153,319 | 15.22% |
| Modeled L1 instruction misses | 499,788 | 35,438 | 92.91% |

Mean and peak instructions fell for all 65 workloads. Holding eight busy FM voices averaged 282,520 → 149,960 instructions per callback with the editor closed and 283,330 → 150,768 with it open. During repeated chord changes with the editor open, the peak fell 48.6%.

## Attacks and automation

Each pair shows the release followed by the new build. Peak covers all 145 measured blocks. The next column covers the 64 blocks immediately after block 128, so an attack that defers work to the next callback still shows up. The other columns describe block 128 alone. In the paired cache counts, the slash separates the short and padded stack layouts.

| Workload | Peak instructions | Peak in next 64 | L1 data misses | L1 instruction misses | Distinct data lines |
|---|---:|---:|---:|---:|---:|
| FM chord replacement | 583,190 → 320,483 | 563,687 → 300,975 | 333/340 → 117/119 | 191 → 90 | 782/787 → 576/582 |
| FM replacement at frame 7 | 567,879 → 309,311 | 563,586 → 300,940 | 330/339 → 116/118 | 173 → 91 | 782/787 → 576/582 |
| Two FM chords 12 frames apart | 660,959 → 351,185 | 563,465 → 300,649 | 549/554 → 172/174 | 228 → 94 | 982/987 → 632/638 |
| Repeated FM chords, editor open | 695,134 → 357,623 | 686,941 → 354,555 | 194/198 → 9/10 | 156 → 11 | 991/996 → 641/647 |
| FM volume every block | 318,571 → 154,116 | 310,814 → 153,042 | 2/2 → 0/1 | 104 → 0 | 514/517 → 471/475 |
| FM cutoff every block | 321,287 → 154,509 | 309,010 → 153,002 | 3/3 → 0/1 | 104 → 0 | 514/517 → 477/481 |
| FM same volume each frame | 583,272 → 390,758 | 306,466 → 150,063 | 142/144 → 115/118 | 318 → 22 | 603/609 → 559/567 |
| FM moving volume each frame | 583,272 → 390,758 | 308,466 → 152,063 | 142/144 → 115/118 | 318 → 22 | 603/609 → 559/567 |
| Two ORGAN chords 12 frames apart | 258,628 → 199,139 | 172,808 → 146,095 | 557/562 → 226/229 | 224 → 191 | 967/973 → 681/686 |
| PLUCK replacement | 432,194 → 256,369 | 343,612 → 164,319 | 4,977/4,980 → 635/638 | 175 → 348 | 4,785/4,791 → 758/763 |
| MODAL replacement | 1,162,561 → 399,928 | 253,836 → 228,599 | 469/467 → 326/328 | 553 → 289 | 741/745 → 594/600 |
| GENDY replacement | 215,857 → 197,782 | 193,515 → 176,450 | 328/330 → 175/178 | 166 → 193 | 659/665 → 501/507 |

For the two FM chords at frames 0 and 12, block 128 was also the peak in both builds. Its instruction count fell from 660,959 to 351,185. Instruction counts and L1 instruction misses for that block were the same in both layouts.

Over the full window, L1 data misses fell in every short-layout workload and in 59 of 65 padded-layout workloads. The six increases with padding were the FM editor, MIDI clock, cutoff and three volume automation cases. The largest was MIDI clock at 614 → 817 misses over 145 callbacks. L1 instruction misses increased on the PLUCK and GENDY replacement blocks, but fell across both complete passages, from 3,684 to 524 and 998 to 388 respectively per layout.

## Compatibility checks

- The ARM host passed 1,132,517 checks. All 18 engine demo WAVs and 38 static panel images matched the release byte for byte. The existing ARM fingerprints were left intact.
- The additional regression test compares 323,584 phase inputs with the original conversion. Four release hashes cover voice reuse, changes of sample rate and rounding, filter bypass and mid-block automation.
- The side-by-side test compared 18,090 callbacks at 44.1, 48 and 96 kHz. All 1,240,751 stereo frames matched bit for bit. Both builds returned the same processing status and redraw requests. The test also matched 3,672 host parameter reports, 53,376 parameter values and 384 animated panel draws including their dirty rectangles.
- In the DriftOS ARM host harness, all 36 factory presets transferred both ways with identical 1,132-byte state and all 139 parameter values. The four-track audio render matched byte for byte. The SP-16 SDK reported 43 passes, zero failures and zero warnings.
- Both ARM binaries passed the glibc 2.13 check. The A55 host and its separate audio fingerprints also passed.

## Reproducing the comparison

Use the SP-16 GCC 11.4.0 build image and compiler options in the [build instructions](../README.md#sp-16). Extract the reference CLAP from the release ZIP on the host.

```sh
mkdir -p build
unzip -p Machine-0.2.1-sp16.4-SP-16.zip Plugins/Machine.clap > build/reference.clap
```

Inside the image, place the matching QEMU 7.2 plug-in header at `build/qemu-plugin.h` or set `QEMU_PLUGIN_INCLUDE` to its directory. Run the following from the repository root.

```sh
make -j2 sp16-test
make sp16-compare SP16_REFERENCE=build/reference.clap
python3 tools/bench-sp16.py build/reference.clap build/Machine-sp16.clap > build/callbacks.csv
```

The benchmark uses QEMU 7.2.22 in user mode. Add case numbers after the two paths for a subset, for example `22 23 24 28`. The runner checks the stereo hash, peak and redraw count for each workload. The CSV contains a row for each measured callback. The hash is for the full render, including the first 48 unmeasured blocks.

The QEMU plug-in counts guest instructions between markers around the process call. It models separate 32 KiB four-way L1 caches with 32-byte lines, guest virtual addresses and least-recently-used replacement. Both start empty at block 48 and warm for 80 calls before block 128. Only that block records distinct data lines. Both binaries run at the same guest path with the same arguments. Layout B adds 80 bytes to the environment. The model excludes host work between callbacks, prefetch and other threads.

| ARM CLAP | SHA-256 |
|---|---|
| 0.2.1-sp16.4 | `eac28cfed9d5fa958af78fefbccccde18d952ea68d4a91f5ffdfeec0d4bf4e59` |
| 0.2.1-sp16.5 | `ca4e5fe888da1a7c62bf76697283e278d673db21896304114041fcee5168b218` |
