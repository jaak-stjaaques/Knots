# KNOTS operator manual

## The idea in one minute

<p align="center"><img src="screenshots/boot.png" width="320" alt="The boot screen: a trefoil knot tied from three strands, amber, coral and teal, over the words GRIDS, PLAITS, RINGS and the credit: code by Émilie Gillet"></p>

KNOTS is a four-track groovebox made of three Mutable Instruments modules by Émilie Gillet:
**GRIDS** makes the rhythm, **PLAITS** is every voice, **RINGS** is the effect.

```
track's 32 STEPS (a note or a rest) -> SCALE ----.
GRIDS map -> track 1..4: its X, Y, CHAOS, FILL -> hit -> PLAITS voice 1..4 -> MIX --------------> OUT
                                                                     `-> SEND -> RINGS -> REVERB --^
```

## On every page

Every screen has the same parts: the page and the selected track's number on top (EDIT  2, FX  RINGS 2, ...), the chain **GRIDS → PLAITS → RINGS** (the part this
page changes is lit), a picture, the four knobs numbered **1 2 3 4** with what they do, a hint at the bottom.
Amber is Grids, coral is Plaits, teal is Rings.

## The panel

| Control | What it does |
| --- | --- |
| **PLAY** | Start / stop. All four tracks start together on their first step. |
| **SELECT** (encoder) | The track the pages edit: 1 to 4. |
| **ALGORITHM** (encoder) | The selected track's Plaits engine. On the FX page: Rings' model. |
| **PRESETS** (encoder) | The kit: 8 to start from, then USER 1 to 8. |
| **SAVE** | The kit (all four tracks, their notes, the map, Rings, the tempo) into a USER slot: the one loaded, or the last one used. |
| **SEL** | Mute / unmute the selected track. Hold: all tracks on. |
| **LFO** | The LFO page; pressed again there: LFO EDIT ↔ LFO ARP. |
| **EDIT** (hold 300 ms, on the EDIT page) | The selected track's sound at random: EDIT, ENV and LFO. |
| **REC** | Write the selected synth track's steps from step 1: each key is the next step's note, **SEQ** a rest. It ends after the last step, or press REC again. Hold REC: every step a rest. |
| **OCT− / OCT+** | The keys' octave (also while recording). |
| **Keys** | Play the selected track: a synth on the scale, a drum tuned around C4. |
| **MASTER** | Volume. |
| **HOME EDIT ENV LFO ARP SEQ FX GLO** | The pages. |

## How a note happens

1. **Grids** decides *when*. Its 25 grooves (measured from real drummers) sit on a 5 × 5 map; each track has its own
   place on it. Every step of a groove has a level: how much it belongs to the groove. Each track follows one part:
   track 1 the kick, 2 the snare, 3 the hats, 4 the kick. It plays the steps whose level is above its **FILL**
   line; steps far above it are **accents**.
2. **The track** decides *what*. A drum plays its own pitch. A synth plays the note written on the step Grids hits:
   a rest there stays silent. Move MAP X and Y and Grids hits other steps: you hear other notes of the same 32.
   The notes are moved onto the kit's **SCALE**, from its **ROOT**.
3. **Plaits** makes the sound: the trigger pings its low-pass gate and starts its envelope.
4. **Rings** rings with what each track **SENDs** it, tuned to the last note a synth track played.

## The pages

### HOME — the groove

<p align="center"><img src="screenshots/home.png" width="320" alt="HOME: the tracks, their 32 steps as Grids plays them, the playhead, the track levels"></p>

The four tracks, their 32 steps as Grids plays them this time round (amber: accents), the playhead.

| Knob | |
| --- | --- |
| 1–4 | Level of track 1–4 |

### EDIT — Plaits (coral)

<p align="center"><img src="screenshots/edit.png" width="320" alt="EDIT: Plaits' wave for the selected track; DETUNE, SQUARE, SAW and TRANSPOSE on the ANALOG engine"></p>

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

### LFO — two a track, in time with the tempo

<p align="center"><img src="screenshots/lfo.png" width="320" alt="LFO EDIT: two cycles of the wave and where it is now; RATE, SHAPE, DEPTH and TO"> <img src="screenshots/lfo2.png" width="320" alt="LFO ARP: the LFO on Grids; RATE, SHAPE, DEPTH and TO"></p>

Press **LFO** again to switch: **LFO EDIT** (coral: the sound) → **LFO ARP** (amber: Grids) → LFO EDIT ...
The picture: two cycles of the wave, and where it is now.

| Knob | LFO EDIT | LFO ARP |
| --- | --- | --- |
| 1 RATE | 16 BARS … 1/16 | 16 BARS … 1/16 |
| 2 SHAPE | SINE, TRIANGLE, RAMP UP, RAMP DOWN, SQUARE (Tides' shapes), RANDOM, DRIFT (Marbles-like: a new random value each cycle, stepped or gliding) | the same |
| 3 DEPTH | 0 … 100 % | 0 … 100 % (100 %: ± 50 % on its target) |
| 4 TO | HARMONICS, TIMBRE, MORPH (shown by their names in that engine), PITCH (± an octave), LEVEL | MAP X, MAP Y, CHAOS, FILL |

LFO ARP moves where the track reads Grids: its groove (and so which of its steps are heard) changes as it goes. The
ARP page's map shows the moving position.

### ARP — Grids (amber), for the selected track

<p align="center"><img src="screenshots/arp.png" width="320" alt="ARP: Grids' 5 x 5 map with the X/Y cursor, and the selected track's 32 steps as bars over its FILL line"></p>

Left: the map; the bright cursor is the selected track, the dim dots the other tracks. Right: the selected track's
32 steps; the bars are each step's level, the dotted line is its FILL. Bright bars play, amber ones are accents, the
red one plays now. Turn **SELECT** to set another track's groove.

| Knob | |
| --- | --- |
| 1 MAP X | Across the map |
| 2 MAP Y | Down the map |
| 3 CHAOS | A random amount on every step, new each time round: the groove breathes |
| 4 FILL | Density |

Every track has its own MAP X, MAP Y, CHAOS and FILL. A kit starts with all four on the same spot (one groove,
read four ways); move a track away and it plays a groove of its own.

### SEQ — the selected track's steps

<p align="center"><img src="screenshots/seq.png" width="320" alt="SEQ LIVE: the selected track's steps; STEPS, RATE, SCALE and ROOT"></p>

A synth track's 32 steps: a note is a bar at its pitch, a rest a dot. Bright: Grids hits that step (you hear it);
dim: it waits for a hit. The line under them: Grids' hits (taller: accents). While recording, the red mark is the
step REC writes next. **SELECT** picks the track.

| Knob | |
| --- | --- |
| 1 STEPS | 1 … 32: shorter loops drift against the others |
| 2 RATE | HALF, NORMAL, DOUBLE |
| 3 SCALE | For every synth track: CHROMATIC, MAJOR, MINOR, the pentatonics, BLUES, the modes, and exotic ones (Japanese, Indonesian, ragas, Hungarian, Persian, just intonation, the harmonic series ...) |
| 4 ROOT | For every synth track: C … B (the keys don't change it) |

To write the steps: **REC**, then a key for a note or **SEQ** for a rest, step after step (OCT− and OCT+ change the
keys' octave as you go). It stops after the last step. Hold **REC** to make every step a rest (silence).
A drum track has no steps to write: Grids is its sequence.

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
Out (USB): every hit as a note, track 1 to 4 on channels 1 to 4.

## Sound and CPU
Everything runs at 22.05 kHz and is brought back to 44.1 kHz by a small interpolator; voices that have gone quiet
rest until their next hit. If the sound ever needs more time than it has, Rings gets lighter (6 partials, 4 strings)
until things are calm again: a little less shimmer instead of crackles.

## Rescue
If KNOTS fails to start, hold **OCT−** while switching on: the USB rescue mode.
