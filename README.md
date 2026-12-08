# KNOTS

<p align="center">
  <img src="docs/screenshots/boot.png" width="320" alt="KNOTS boot screen: a trefoil knot tied from three strands, amber, coral and teal, over the words GRIDS, PLAITS, RINGS and the credit: code by Émilie Gillet, Mutable Instruments">
  <img src="docs/screenshots/home.png" width="320" alt="HOME page: three tracks, their 32 steps as Grids plays them, the playhead, the three track levels and CHANCE">
</p>
<p align="center">
  <img src="docs/screenshots/arp.png" width="320" alt="ARP page: Grids' 5 x 5 map with the X/Y cursor, and the selected track's 32 steps as bars over its FILL line">
  <img src="docs/screenshots/fx.png" width="320" alt="FX page: Rings' partials ringing on a frequency line, MODAL on A#3">
</p>

> [!WARNING]
> Tested on a real FM‑1, but use at your own risk.

KNOTS is a **three-track groovebox** for the **M‑VAVE FM‑1**, tied from three
[Mutable Instruments](https://pichenettes.github.io/mutable-instruments-documentation/) modules. Its sound is
**Émilie Gillet's code**, ported to the FM‑1:

- **GRIDS plays the steps.** As on the real Grids: three tracks, track 1 plays the kick part, track 2 the snare
  part, track 3 the hats part. Grids' 25 grooves sit on a 5 × 5 map; MAP X, MAP Y and CHAOS move all three tracks,
  each track has its own FILL. CHANCE (HOME) lets 100 % to 0 % of the hits play.
- **One line for every synth.** 32 steps (or 1, 2, 4, 8, 16), a note or a rest on each. Every synth track plays it
  on its own Grids hits: move the map, hear other notes of the same line. Each track transposes it (bass, middle,
  top).
- **PLAITS is every voice.** Any track can be any Plaits engine: 8 synth engines (ANALOG, SHAPER, FM, GRAIN,
  ADDITIVE, CHORDS, SWARM, NOISE) and 3 drums (KICK, SNARE, HI-HAT), with Plaits' HARMONICS, TIMBRE and MORPH, its
  low-pass gate and its decay envelope.
- **RINGS is the effect.** Each track has a SEND into Rings: MODAL, SYMPATHETIC strings or a STRING, tuned to the
  last note a synth track played, then Rings' reverb.
- **No menu diving.** Every button opens its own page and does what it says: ENV is the envelope, LFO the LFOs
  (press again: LFO EDIT for the selected track's sound, LFO ARP, one for the whole kit, on MAP X, MAP Y, CHAOS or a
  FILL), ARP the arpeggiator (Grids), SEQ the line, FX the effect (Rings). Four knobs a page, numbered.
- **Keys write the line.** Stopped: press REC, then a key for a note or SEQ for a rest, step after step. Playing:
  REC records live, over what is there (hold REC to erase under the head). SCALE and ROOT move every note onto a
  scale: typical and exotic ones.
- **8 kits** named after knots, and **8 USER kits** that SAVE keeps. MIDI in and out (tracks 1 to 3 on channels
  1 to 3) with clock.

[Read the operator manual](https://github.com/jaak-stjaaques/Knots/blob/three-tracks/docs/OPERATOR-MANUAL.md) ·
[Build and test](docs/BUILDING.md) · [Credits and licenses](LICENSING.md)

**Version 0.3.2** is the release: `knots_0.3.2.fwsc` on the
[Releases page](https://github.com/jaak-stjaaques/Knots/releases). Its code is on the branch
[`three-tracks`](https://github.com/jaak-stjaaques/Knots/tree/three-tracks); `main` still holds the earlier
four-track KNOTS (0.3.0).

## The code is Émilie Gillet's

Grids (2011), Rings (2015) and Plaits (2016–2021) were designed and written by **Émilie Gillet** for
**Mutable Instruments**, and published as open source at <https://github.com/pichenettes/eurorack>. KNOTS rewrites
them for the FM‑1's chip, which has no floating point: in fixed-point C, following her code's structure, its
parameter maps and its tables (read from her source by `tools/gen_tables.py`). To make room for its voices, Rings and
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
