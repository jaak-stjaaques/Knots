# Licensing

KNOTS and its Dinghy foundation are free software under the GNU General Public License, version 3 only (`GPL-3.0-only`, full text in
`LICENSE`). You may use, study, change and share the firmware. If you give someone a firmware built from it, give them its
complete source under the same licence too.

## The sound: Émilie Gillet's code (Mutable Instruments)

Nearly everything KNOTS sounds like is the work of **Émilie Gillet** for her company **Mutable Instruments**, published at
<https://github.com/pichenettes/eurorack> and documented at <https://pichenettes.github.io/mutable-instruments-documentation/>.
KNOTS ports it to the FM‑1, whose chip has no floating point: the code was rewritten in fixed-point C, following the
original structure and parameter maps closely, and its tables are read from her source by `tools/gen_tables.py`.

| KNOTS | From | Licence of the original |
| --- | --- | --- |
| `firmware/src/grids.h`: the pattern generator, the 25-node drum map (`firmware/gen/knots_tables.h`: `grids_nodes`, `grids_map`), the fill, chaos and accent rules | **Grids** (`grids/pattern_generator.cc`, `grids/resources.cc`), Copyright 2011-2012 Emilie Gillet | GPL-3.0 |
| `firmware/src/plaits.h`: the voice (LPG, decay envelope, the way the envelope sweeps TIMBRE and MORPH), the engines (virtual analog, waveshaping, 2-op FM, grain/formant, additive, chords, swarm, filtered noise, analog bass drum, analog snare drum, hi-hat), the wavefolder and waveshaper curves and the FM ratios in `knots_tables.h` | **Plaits** (`plaits/dsp/`, `plaits/resources.cc`), Copyright 2016-2021 Emilie Gillet | MIT |
| `firmware/src/rings.h`: the modal resonator, the sympathetic strings and their chords, the string with dispersion, the limiter, the reverb; the stiffness, damping and filter-delay curves in `knots_tables.h` | **Rings** (`rings/dsp/`, `rings/resources.cc`), Copyright 2015 Emilie Gillet | MIT |
| `firmware/src/mi_dsp.h`: the state-variable filter, polyBLEPs, soft clip, parameter interpolation | **stmlib** (`stmlib/dsp/`), Copyright 2012-2014 Emilie Gillet | MIT |

The MIT licence of Plaits, Rings and stmlib asks that its notice stays with the code:

> Copyright 2015-2021 Emilie Gillet.
>
> Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
> documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
> rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit
> persons to whom the Software is furnished to do so, subject to the following conditions:
>
> The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
> Software.
>
> THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
> WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
> COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
> OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

What KNOTS adds of its own: the four-track groovebox around them (`firmware/src/dinghy.c`: the tracks reading Grids'
lanes, the notes, the kits, the LFOs after Tides' shapes and Marbles' random ones, the pages), and the changes the FM‑1
needs (22.05 kHz, 12 partials, 8 strings, a 2x interpolator to 44.1 kHz). Mutable Instruments has no part in KNOTS and
does not endorse it.

## KNOTS and its influences

- **Dinghy by zvenson** provides the firmware foundation, including hardware support, host testing, and the USB update and rescue path. Its inherited code and credits are listed below. [Dinghy source](https://github.com/zvenson/dinghy)
- **BUOY**, **LOOPHEADS** and **Endless Memory** (same author as KNOTS) give the clock, the look of the pages and the panel code.

## Inherited code

| | |
| --- | --- |
| The platform: `firmware/hal/`, `firmware/loader/`, `crt0.S`, `app.ld`, `firmware/src/` (`usb.c`, `ota.c`, `recovery.c`, `lcd.c`, `gfx.c`, `libc.c`, `bootguard.h`, `uac_fir.h`), `tools/` | Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments ([Felucca](https://github.com/hugelton/Felucca)), with the changes of [SLOOP](https://github.com/isod89/sloop-fm1) (isod89) |
| The SMK-37 board layer: `firmware/hal/smk_input.h`, `fm1_flash_map.h`, the SMK-37 parts of `fm1_cc.h`, `fm1_flash.h`, `fm1_lcd_hw.h`, `lcd.c`, `ota.c`, `bootguard.h`, `firmware/loader/`, `tools/fm1pkg_make.py`, `tools/fm1_install.py`, `tools/build.py`; `firmware/src/smk_wheel.h`; `tests/ota_test.c`, `ldr_test.c`, `install_test.py`, `smk_wheel_test.c`, `smk_pkg_test.py` | Copyright (C) 2026 M. Geisler (genkigenki/makkuro), from [genkigenki/sloop-fm1](https://github.com/genkigenki/sloop-fm1) branch `smk37` (the reference port of the [fm1-to-smk37](https://github.com/genkigenki/fm1-to-smk37) kit) |
| The TRS MIDI IN `firmware/src/midi_uart.c` | Felucca's, as sloopDX carries it, with the ring read by content from Felucca [Salt] 0.9-salt14 by ChanceTheMaker (found by keremimo) |
| The update loader's screen: `firmware/loader/ldr_screen.c`, `tests/ldr_screen_test.c` | Copyright (C) 2026 zvenson (from OberVave, the Firmware Hub's look); the idea, a loader that draws, its 5 x 7 letters and the order of things from [Skiff](https://github.com/illuminus5/skiff) by illuminus5, GPL-3.0 |
| From OberVave: the storage (blobs, slots), `LCD_IDLE`, the SMK-37 wiring of `platform.c`, `store.h`, the pad event queue in `smk_input.h`, `tests/smk_flash_test.c`, `tests/run_tests.sh`, the CI workflow | Copyright (C) 2026 zvenson |
| The app `firmware/src/dinghy.c`, the wiring `platform.c`, the host mode `tests/`, the docs | zvenson |

## Third-party material

| What | Licence | Where |
| --- | --- | --- |
| Terminus font 8x16 (ter-u16n), rendered into `firmware/gen/felucca_font.h` | SIL OFL 1.1 | `assets/fonts/Terminus-LICENSE.txt` |
| [IBM Plex Mono Medium](https://github.com/IBM/plex) by IBM Corp., rendered for the menus by `tools/gen_ui_font.py` | SIL OFL 1.1 | `assets/fonts/IBMPlexMono-Medium.ttf`, `assets/fonts/IBMPlexMono-OFL.txt` |
| JieLi AC79 SDK: `uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin` are read from your SDK checkout at build time and placed in the package; no SDK files are in this tree | Apache-2.0 | <https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK> |

## Logos

The KNOTS boot screen is [a trefoil knot tied from three strands](assets/knots-boot.png) (`assets/logo.png`), one for each module: Grids, Plaits, Rings. It says whose code this is. Drawn by `tools/gen_boot_logo.py`.

## Trademarks

"Felucca" and "Hügelton Instruments" are names of Hügelton Instruments; "M-VAVE", "FM-1", "SMK-37" and "MKE-P37"
belong to their owners. "Mutable Instruments", "Grids", "Plaits" and "Rings" are names of Mutable Instruments, used here
to say where the code comes from. KNOTS is an independent firmware project.
