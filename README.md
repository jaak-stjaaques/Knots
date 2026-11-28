# KNOTS (three-track version, branch `three-tracks`)

> This branch builds the three-track KNOTS (knots_VERSION.fwsc): three tracks as on Grids (kick, snare, hats parts; any Plaits engine on each),
> MAP X, MAP Y and CHAOS shared, FILL per track, one 32-step line for every synth track, live recording (overdub), a CHANCE
> knob. The four-track KNOTS is on `main`.

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="KNOTS boot screen: a trefoil knot tied from three strands, amber, coral and teal, over the words GRIDS, PLAITS, RINGS and the credit: code by Émilie Gillet, Mutable Instruments">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: four tracks, their 32 steps as Grids plays them, the playhead, and the four track levels">
</p>
<p align="center">
  <img src="docs/screenshots/arp.png" width="320" alt="ARP page: Grids' 5 x 5 map with the X/Y cursor, and the selected track's 32 steps as bars over its FILL line">
  <img src="docs/screenshots/fx.png" width="320" alt="FX page: Rings' partials ringing on a frequency line, MODAL on D#2">
</p>

> [!WARNING]
> **Not tested on a real FM‑1 yet.** KNOTS has only been tested on a computer. Install it on your FM‑1 at your own risk, and keep the stock firmware or another firmware ready to flash back.

KNOTS is a **four-track groovebox** for the **M‑VAVE FM‑1**, tied from three
[Mutable Instruments](https://pichenettes.github.io/mutable-instruments-documentation/) modules. Its sound is
**Émilie Gillet's code**, ported to the FM‑1:

- **GRIDS plays the steps.** Grids' 25 grooves sit on a 5 × 5 map. Every track has its own MAP X, MAP Y, CHAOS
  and FILL, and follows one part of its groove (1 kick, 2 snare, 3 hats, 4 kick). A synth track has 32 steps, a
  note or a rest on each: Grids decides which steps are heard. Move the map, hear other notes of the same line.
- **PLAITS is every voice.** Each track is a Plaits voice: 8 synth engines (ANALOG, SHAPER, FM, GRAIN, ADDITIVE,
  CHORDS, SWARM, NOISE) and 3 drums (KICK, SNARE, HI-HAT), with Plaits' HARMONICS, TIMBRE and MORPH, its low-pass
  gate and its decay envelope.
- **RINGS is the effect.** Each track has a SEND into Rings: MODAL, SYMPATHETIC strings or a STRING, tuned to the
  last note a synth track played, then Rings' reverb.
- **No menu diving.** Every button opens its own page and does what it says: ENV is the envelope, LFO the LFOs (press again: LFO EDIT for the sound, LFO ARP for the groove),
  ARP the arpeggiator (Grids), SEQ how each track reads it, FX the effect (Rings). Four knobs a page, numbered.
- **Keys write the steps.** Press REC, then a key for a note or SEQ for a rest, step after step. SCALE and ROOT
  (SEQ page) move every synth track's notes onto a scale: typical and exotic ones.
- **8 kits** named after knots, and **8 USER kits** that SAVE keeps. MIDI in and out (tracks 1 to 4 on channels
  1 to 4) with clock.

[Read the operator manual](docs/OPERATOR-MANUAL.md) · [Build and test](docs/BUILDING.md) · [Credits and licenses](LICENSING.md)

**Version 0.3.0** builds as `knots_0.3.0.fwsc`. The host tests pass. It has **not yet been installed on a physical
FM‑1**.

## The code is Émilie Gillet's

Grids (2011), Rings (2015) and Plaits (2016–2021) were designed and written by **Émilie Gillet** for
**Mutable Instruments**, and published as open source at <https://github.com/pichenettes/eurorack>. KNOTS rewrites
them for the FM‑1's chip, which has no floating point: in fixed-point C, following her code's structure, its
parameter maps and its tables (read from her source by `tools/gen_tables.py`). To make room for four voices, Rings and
its reverb at once, KNOTS runs at 22.05 kHz (then brings the sound back to 44.1 kHz), uses 12 of Rings' partials and
plain band-limited saws in CHORDS and SWARM. Any fault in the port is KNOTS's, not hers. The boot screen says whose
code this is. Mutable Instruments has no part in KNOTS and does not endorse it.

## Credits

KNOTS is designed by [jaak-stjaaques](https://github.com/jaak-stjaaques) and written with Claude.

The sound is [Grids, Plaits and Rings](https://github.com/pichenettes/eurorack) by Émilie Gillet (Mutable
Instruments). KNOTS builds on [Dinghy](https://github.com/zvenson/dinghy) by zvenson and the
[Felucca](https://github.com/hugelton/Felucca) and [SLOOP](https://github.com/isod89/sloop-fm1)
platform work it carries, and on the page design of
[LOOPHEADS](https://github.com/jaak-stjaaques/LOOPHEADS-public) and [BUOY](https://github.com/jaak-stjaaques/BUOY).
The screen font is [IBM Plex Mono](https://github.com/IBM/plex).

The firmware is distributed under [GPL-3.0-only](LICENSE). The
[full credits](LICENSING.md) retain the upstream notices (Grids: GPL-3.0; Plaits, Rings and stmlib: MIT) and list the
separately licensed assets.
