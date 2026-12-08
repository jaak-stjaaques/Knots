# KNOTS operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: a trefoil knot tied from three strands, amber, coral and teal, over the words GRIDS, PLAITS, RINGS and the credit: code by Émilie Gillet"></p>

> This is the **three-track** KNOTS, as Grids: track 1 plays Grids' kick part, track 2 its snare part, track 3 its
> hats part, each with any Plaits engine. MAP X, MAP Y and CHAOS are shared; FILL is per track. All synth tracks
> play from **one line** of 32 steps.

KNOTS is a groovebox made of three Mutable Instruments modules by Émilie Gillet:
**GRIDS** makes the rhythm, **PLAITS** is every voice, **RINGS** is the effect.

```
the line's 32 STEPS (a note or a rest) -> SCALE --.
GRIDS map (X, Y, CHAOS) -> track 1..3: its FILL -> hit -> PLAITS voice 1..3 -> MIX ------------> OUT
                                                                     `-> SEND -> RINGS -> REVERB --^
```

## On every page

Every screen has the same parts: the page and the selected track's number on top (EDIT  2, FX  RINGS 2, ...), the chain **GRIDS → PLAITS → RINGS** (the part this
page changes is lit), a picture, the four knobs numbered **1 2 3 4** with what they do, a hint at the bottom.
Amber is Grids, coral is Plaits, teal is Rings.

## The panel

| Control | What it does |
| --- | --- |
| **PLAY** | Start / stop. All three tracks start together on their first step. |
| **SELECT** (encoder) | The track the pages edit: 1 to 3. |
| **ALGORITHM** (encoder) | The selected track's Plaits engine. On the FX page: Rings' model. |
| **PRESETS** (encoder) | The kit: 8 to start from, then USER 1 to 8. |
| **SAVE** | The kit (the three tracks, the line, the map, Rings, the tempo) into a USER slot: the one loaded, or the last one used. |
| **SEL** | Mute / unmute the selected track. Hold: all tracks on. |
| **LFO** | The LFO page; pressed again there: LFO EDIT ↔ LFO ARP. |
| **EDIT** (hold 300 ms, on the EDIT page) | The selected track's sound at random: EDIT, ENV and LFO. |
| **REC** | Stopped: write the line step by step (a key: a note, **SEQ**: a rest). Playing: record live (overdub). Hold 300 ms: erase under the head (recording live, on SEQ), else the whole line. |
| **OCT− / OCT+** | The keys' octave (also while recording). |
| **Keys** | Play the selected track: a synth on the scale, a drum tuned around C4. |
| **MASTER** | Volume. |
| **HOME EDIT ENV LFO ARP SEQ FX GLO** | The pages. |

## How a note happens

1. **Grids** decides *when*. Its 25 grooves sit on a 5 × 5 map; MAP X and MAP Y (shared) choose the groove, CHAOS
   (shared) shakes it. Track 1 plays its kick part, track 2 its snare part, track 3 its hats part: the steps whose
   level is above the track's **FILL** line (accents far above it). **CHANCE** (HOME, knob 4) lets that share of the
   hits play: 100 % all of them, 0 % none.
2. **The line** decides *what*, for every synth track: the note on the step Grids hits (a rest: silence). Three
   ANALOG tracks play notes of the same line, each on its own hits; on a step they share, the same note. A drum
   plays its own pitch. The notes are moved onto the kit's **SCALE**, from its **ROOT**; each track's TRANSPOSE
   moves its own notes (one line: bass, middle and top).
3. **Plaits** makes the sound; **Rings** rings with what each track sends it.

## The pages

### HOME — the groove

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME: the three tracks, their 32 steps as Grids plays them, the playhead; KICK, SNARE and ANALOG levels and CHANCE"></p>

The three tracks, their 32 steps as Grids plays them this time round (amber: accents), the playhead.

| Knob | |
| --- | --- |
| 1–3 | Level of track 1–3 |
| 4 CHANCE | How many of Grids' hits play, on all tracks: 100 % all, 0 % none |

### EDIT — Plaits (coral)

<p align="center"><img src="screenshots/edit.png" width="320" alt="EDIT: Plaits' wave for the selected track"></p>

The selected voice as it sounds. **ALGORITHM** picks its engine. Knobs 1–3 are Plaits' HARMONICS, TIMBRE and MORPH,
named for what they do in that engine:

| Engine | 1 HARMONICS | 2 TIMBRE | 3 MORPH |
| --- | --- | --- | --- |
| ANALOG | DETUNE (a second oscillator, an interval away) | SQUARE (its width, then sync) | SAW (its shape) |
| SHAPER | WAVEFORM (the waveshaper) | FOLD (the wavefolder) | ASYMMETRY |
| FM | RATIO | AMOUNT | FEEDBACK |
| GRAIN | RATIO (of the two formants) | FORMANT | WIDTH |
| ADDITIVE | BUMPS | PARTIAL (the brightest one) | SLOPE |
| CHORDS | CHORD (OCT, 5, SUS4, MIN, MIN7, MIN9, MIN11, 69, MAJ9, MAJ7, MAJ) | INVERSION | TONE |
| SWARM | SPREAD | DENSITY | GRAIN |
| NOISE | FILTER (low-pass → band → high-pass) | CLOCK | RESONANCE |
| KICK | PUNCH | TONE | DECAY |
| SNARE | SNAPPY | TONE | DECAY |
| HI-HAT | NOISE | TONE | DECAY |

Knob 4: **TRANSPOSE** (a synth: its notes, in semitones) or **TUNE** (a drum: its pitch).

**Hold EDIT (300 ms) on the EDIT page: a new sound.** The selected track's HARMONICS, TIMBRE, MORPH, its ENV
(DECAY, LPG, ENV > TIMBRE, ENV > MORPH) and its LFO (RATE, SHAPE, DEPTH, TO) at random, in useful ranges. Its engine,
notes, TRANSPOSE or TUNE, level and send stay. Pressing EDIT on another page only opens the EDIT page.

### ENV — Plaits' envelope

<p align="center"><img src="screenshots/env.png" width="320" alt="ENV: Plaits' envelope; DECAY, LPG: FILTER, ENV > TIMBRE and ENV > MORPH"></p>

The note's level over 0.9 s, as Plaits' low-pass gate opens and closes.

| Knob | |
| --- | --- |
| 1 DECAY | How long the note lasts |
| 2 LPG | Under 50 %: more like a VCA; over: more like a filter that closes as it fades (Plaits' LPG COLOUR) |
| 3 ENV > TIMBRE | How much the envelope sweeps TIMBRE (−100 … +100 %) |
| 4 ENV > MORPH | How much it sweeps MORPH |

Drums have their own envelopes (their DECAY is EDIT's knob 3); ENV > TIMBRE and > MORPH still work on them.

### LFO — one a track, and one for Grids, in time with the tempo

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO EDIT: two cycles of the wave and where it is now; RATE, SHAPE, DEPTH and TO"> <img src="screenshots/lfo2.png" width="320" alt="LFO ARP: one LFO for Grids; RATE, SHAPE, DEPTH and TO"></p>

Press **LFO** again to switch: **LFO EDIT** (coral: the selected track's sound) ↔ **LFO ARP** (amber: Grids). LFO ARP
is one LFO for the whole kit, so its title has no track number.

| Knob | LFO EDIT | LFO ARP |
| --- | --- | --- |
| 1 RATE | 16 BARS … 1/16 | 16 BARS … 1/16 |
| 2 SHAPE | SINE, TRIANGLE, RAMP UP, RAMP DOWN, SQUARE, RANDOM, DRIFT | the same |
| 3 DEPTH | 0 … 100 % | 0 … 100 % (100 %: ± 50 % on its target) |
| 4 TO | HARMONICS, TIMBRE, MORPH, PITCH, LEVEL | MAP X, MAP Y, CHAOS, FILL 1, FILL 2, FILL 3 |

MAP X, MAP Y and CHAOS move the groove of all three tracks, FILL n only track n's density. The ARP page shows the
moving position.

### ARP — Grids (amber)

<p align="center"><img src="screenshots/arp.png" width="320" alt="ARP: Grids' 5 x 5 map with the X/Y cursor, and the selected track's 32 steps as bars over its FILL line"></p>

Left: the map and where X and Y are. Right: the selected track's 32 steps; the bars are each step's level, the
dotted line its FILL. Bright bars play, amber ones are accents, the red one plays now.

| Knob | |
| --- | --- |
| 1 MAP X | Across the map (all tracks) |
| 2 MAP Y | Down the map (all tracks) |
| 3 CHAOS | A random amount on every step, new each time round (all tracks) |
| 4 FILL n | The selected track's density (SELECT: another track) |

### SEQ — the line

<p align="center"><img src="screenshots/seq.png" width="320" alt="SEQ: the line every synth track plays from; STEPS, RATE, SCALE and ROOT"></p>

The line every synth track plays from: a note is a bar at its pitch, a rest a dot. Bright: a synth track's hit falls
on it (you hear it); dim: it waits. Under it, the three tracks' hits (synth tracks bright). Red: where REC writes.

| Knob | |
| --- | --- |
| 1 STEPS | 1, 2, 4, 8, 16, 32: the line's length (and Grids' loop) |
| 2 RATE n | The selected track's speed: HALF, NORMAL, DOUBLE |
| 3 SCALE | For every synth track (typical and exotic scales) |
| 4 ROOT | For every synth track: C … B (the keys don't change it) |

**Recording**
- **PLAY stopped, REC:** step by step from step 1: a key writes a note, **SEQ** a rest. It ends after the last step.
- **Playing, REC: live, overdub.** Only what you play changes the line: on each step that goes by, the key you hold
  then. Steps you don't play keep their notes or rests. A key pressed late in a step lands on the next. You hear
  what you play (on the selected track, or the first synth track). REC again ends it.
- **Recording live, on the SEQ page, hold REC (300 ms): the eraser.** Every step that passes under the head while
  you hold it becomes a rest. Let go: back to overdub.
- **Otherwise, hold REC (300 ms):** the whole line erased (all rests): when PLAY is stopped (step by step, or not
  recording), or when playing but not recording.

### FX — Rings (teal)

<p align="center"><img src="screenshots/fx.png" width="320" alt="FX: Rings' partials ringing on a frequency line"></p>

Rings' partials (or strings) on a frequency line, and the note it is tuned to. **ALGORITHM** picks the model:

- **MODAL**: tuned band-pass filters, one a partial. STRUCTURE goes from harmonic (a string, a tube) to inharmonic (bells, plates).
- **SYMPATHETIC**: eight strings tuned around the note; STRUCTURE picks their intervals.
- **STRING**: one string; STRUCTURE from a buzzing, curved bridge to a stiff, piano-like string.

| Knob | |
| --- | --- |
| 1 STRUCTURE | as above |
| 2 BRIGHTNESS | How bright the resonance and what reaches it |
| 3 DAMPING | How long it rings |
| 4 SEND | How much of the selected track goes into Rings |

Rings follows the tune: it retunes to every note a synth track plays.

### GLO — global

<p align="center"><img src="screenshots/glo.png" width="320" alt="GLO: the beat; TEMPO, SWING, REVERB and RINGS"></p>

One bar of 16ths, the off-beats moved by the swing.

| Knob | |
| --- | --- |
| 1 TEMPO | 40 … 240 BPM (a MIDI clock takes over when there is one) |
| 2 SWING | The off-beat 16ths later |
| 3 REVERB | Rings' reverb, on Rings and the sends |
| 4 RINGS | How much of Rings you hear |

## Kits
FIGURE EIGHT · REEF KNOT · BOWLINE · CLOVE HITCH · MONKEY FIST · SHEEPSHANK · HALF HITCH · GRANNY KNOT, then USER 1 to 8.
Each kit sets the SCALE and ROOT, and every synth track's 32 steps: notes where Grids plays at the kit's place on
the map, and a few more where it doesn't (move MAP X and Y to bring them in). A USER slot holds a copy of a kit until
SAVE puts yours there.

## MIDI
In (USB and the TRS jack): notes play the keys' part on the selected track; clock, START, STOP and CONTINUE.
Out (USB): every hit as a note, track 1 to 3 on channels 1 to 3.

## Sound and CPU
Everything runs at 22.05 kHz and is brought back to 44.1 kHz by a small interpolator; voices that have gone quiet
rest until their next hit. If the sound ever needs more time than it has, Rings gets lighter (6 partials, 4 strings)
until things are calm again: a little less shimmer instead of crackles.

## Rescue
If KNOTS fails to start, hold **OCT−** while switching on: the USB rescue mode.
