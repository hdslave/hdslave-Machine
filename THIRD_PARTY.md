# Third-party notices

## Plug-in headers

The CLAP headers in `third_party/clap/` are MIT, copyright © 2021 Alexandre BIQUE (Free Audio). The text is in `third_party/clap/LICENSE`.

## GCC runtime

The plug-in links libstdc++ and libgcc, under GPL 3 with the GCC Runtime Library Exception. The texts are [GPL 3](licenses/GPL-3.0.txt) and the [exception](licenses/GCC-runtime-exception.txt).

## Machine screen

The machine emblems, header prints and exploration mockups are original art created for hdslave with OpenAI ImageGen, except the FM TONE and PHASEBEND emblems, which `tools/emblems.py` draws. Copyright © 2026 hdslave. The production renderer embeds the indexed emblems from `assets/art` and the 18 machine prints from `assets/art/banners`. The selected masters and print crops are in `assets/explore`. The reference posters supplied during design are inspiration only.

The machine title uses Audiowide, copyright 2012 Brian J. Bonislawsky DBA Astigmatic. The interface and numbers use Departure Mono, copyright 2022–2024 Helena Zhang. The concept proofs and contact-sheet title use Michroma, copyright 2011 The Michroma Project Authors. Each font and its derived bitmaps is distributed under SIL Open Font License 1.1. Original files and full licences accompany [Audiowide](assets/fonts/audiowide), [Departure Mono](assets/fonts/departure), and [Michroma](assets/fonts/michroma). [Audiowide source](https://github.com/google/fonts/tree/main/ofl/audiowide) · [Departure Mono source](https://github.com/rektdeckard/departure-mono/tree/75152a3f1e6dacdd248a6c397c97dbf27e33eea0/public/assets) · [Michroma source](https://github.com/google/fonts/tree/main/ofl/michroma)

The plug-in, desktop host and demo use Melodee’s MIT-licensed screen SDK headers (`src/melodee_screen.h`, and in the plug-in `src/sample_screen.h`), copyright © 2026 Kerem Kilic (Ellic Studio). The license accompanies the [MPC build](licenses/MIT-melodee-screen.txt) and the [desktop build](mac-clap/licenses/MIT-melodee-screen.txt). Melodee's soft-key strip in the preview composites comes from the supplied Melodee renders. Melodee is by Kerem Kiliç (Ellic Studio). The strip is used for preview context only.

## SP-16 screen

The SP-16 edition uses the original Machine artwork and Audiowide title font described above. The offline tool `tools/sp16-art.cpp` builds the SP-16 emblems and prints from the masters in `assets/explore`. The SP-16 labels and values use Barlow SemiBold, copyright 2017 The Barlow Project Authors, under the [SIL Open Font License 1.1](assets/fonts/barlow). The script `tools/sp16-fonts.py` generates the Barlow and Audiowide bitmaps in `src/sp16_fonts.h`. The screen interfaces in `third_party/sp16plugins/sixteen/` are unchanged from [sp16plugins](https://github.com/PimpMySP16/sp16plugins) at `7e9603d`. Copyright © 2026 technopop and the freesp16 contributors, [MIT licence](licenses/MIT-freesp16-sdk.txt).
