# Oxi Life manual

Oxi Life is a Game of Life sequencer for the OXI ONE (MK1). A 16×16 world of
cells evolves by Conway's rules on its own clock, and four voices walk across
it, playing the live cells they find. It plays MIDI, CV and gates, and a
built-in synth that the computer hears over USB.

It is a port of [plinky-life](https://github.com/charlesvestal/plinky-life),
the same sequencer on the Plinky.

> [!WARNING]
> **Saving writes to the OXI ONE's external flash, which also holds the
> official firmware's projects.** Oxi Life uses only the last 68 KB of the
> 8 MB chip, and writes only when you save. But a save can overwrite
> official-firmware data stored there.

## Contents

1. [Getting started](#1-getting-started)
2. [The world](#2-the-world)
3. [The panel](#3-the-panel)
4. [Pages and settings](#4-pages-and-settings)
5. [The voices](#5-the-voices)
6. [Keeping the world alive](#6-keeping-the-world-alive)
7. [The keyboard](#7-the-keyboard)
8. [Scenes and saving](#8-scenes-and-saving)
9. [The synth](#9-the-synth)
10. [Outputs](#10-outputs)
11. [Clock](#11-clock)
12. [MIDI control](#12-midi-control)
13. [Seeing and driving it from a computer](#13-seeing-and-driving-it-from-a-computer)
14. [Installing and updating](#14-installing-and-updating)
15. [If something seems wrong](#15-if-something-seems-wrong)

## 1. Getting started

1. Switch it on. It starts with a world already seeded.
2. Press **Play**. Voice 1 plays MIDI channel 1 and CV/gate 1, voice 2 channel
   2 and CV/gate 2, and so on. The synth plays over USB audio.
3. Tap pads to bring cells to life or kill them.
4. Press **1** to **4** to edit a voice; turn the encoders to change it.
   **Back** returns to the home page.
5. Press **Stop** to stop. Press it again to go back to the start.

## 2. The world

The world is 16 columns by 16 rows.

- **Columns are steps.** A voice moves from column to column at its own rate.
- **Rows are notes:** scale degrees, rising from the bottom row to the top.
- **A live cell sounds** when a voice reaches its column. A column with nothing
  alive in it is a rest; that's where the rhythm comes from.

The world evolves once each generation, at the generation rate (WORLD page).
With the classic rule (LIFE), a cell with two or three live neighbours
survives, and an empty cell with exactly three comes to life. The world wraps
at its edges, so a glider that leaves on one side comes back on the other.

The pads show 8 of the 16 rows at a time. **Up** and **Down** move that window
one row; **Shift+Up** and **Shift+Down** jump to the top or bottom. The screen's
left half always shows the whole world.

## 3. The panel

### Pads

- **Tap** a pad to toggle its cell.
- **Live cells** are lit white.
- **Playheads:** each voice tints the column it stands on in its colour:
  1 red, 2 green, 3 blue, 4 yellow.
- **Sounding cells** flash magenta when a voice plays them.

### The screen

- **Left half:** the whole world. The 8 rows on the pads are drawn full size,
  with a bar beside them on the right edge; the others are drawn smaller. Dots
  mark the columns the voices stand on.
- **Right half:** the current page. Each value sits beside the encoder that
  turns it, encoder 1 at the top. Turning one shows its value large, with a
  short description.
- **Messages** (such as SAVED or ALL NOTES OFF) appear there for a moment.

### Buttons

| Button | Does |
|---|---|
| **Play** | start |
| **Stop** | stop; pressed while stopped, go back to the start |
| **Shift+Stop** | all notes off |
| **Up / Down** | move the pads' window one row |
| **Shift+Up / Down** | jump to the top or bottom |
| **Left / Right** | previous or next page |
| **Shift+Right** | step the world one generation, also while stopped |
| **Back** | the HOME page |
| **Shift+Back** (config) | the settings pages |
| **1–4** | select that voice and open its pages |
| **Mute+1–4** | mute or unmute a voice; it keeps walking, silently |
| **Shift+1–4** | solo a voice; its number blinks |
| **Random** | sprinkle in new cells |
| **Shift+Random** | start a fresh world |
| **Shift+Paste** (clear) | clear the world |
| **Rec** | freeze the world; lit while frozen |
| **Keyboard** | play the selected voice from the pads |
| **Save / Load** | the scene pages |
| **Encoder push** | reset that value; on LOOP, take a new loop |
| **Shift+encoder** | bigger steps, for values with a wide range |

A muted voice keeps moving, so unmuting it brings it back where it would have
been, not where it stopped. A solo silences the other three.

### Button lights

- **1–4:** lit while that voice can be heard; blinking while soloed. The bar
  under the number marks the voice being edited.
- **Play / Stop:** which state the transport is in.
- **Rec:** the world is frozen.
- **Keyboard:** always lit. **Preview**, its second label, lights while the pads
  are a keyboard.
- **Save / Load:** always lit. Save blinks while it waits for the second push.
- **Back:** lit everywhere except the HOME page. **Config:** the settings pages.
- **Up / Down:** there's more of the world above or below the pads.

## 4. Pages and settings

**Left** and **Right** move through the pages of the current group. **Back**
opens the global pages, **1–4** a voice's pages, **Shift+Back** the settings.

| Page | Encoder 1 | Encoder 2 | Encoder 3 | Encoder 4 |
|---|---|---|---|---|
| HOME | tempo | swing | scale | root |
| WORLD | generation rate | rule | loop | octave |
| ALIVE | floor | seed amount | stall | shuffle pattern |
| FX | reverb | space | echo | echo time |
| *voice* PLAY | rate | pick | order | pitch |
| *voice* SHAPE | length | accent | MIDI channel | every |
| *voice* CHANCE | skip | ratchet | tie | keyboard velocity |
| *voice* SOUND | sound | shape | level | |
| *voice* ENV | attack | decay | sustain | release |
| OUTPUT | MIDI ports | CV range | gate level | CV 5–8 |
| CLOCK | source | clock-in PPQN | clock-out PPQN | MIDI clock out |
| CONTROL | simulation CCs | CC-in base | CC echo | note input |
| AUDIO | synth | jack carrier | jack level | jack mode |
| SYSTEM | system channel | save settings | bootloader | |

### The global pages

- **Tempo:** 20–300 BPM. **Swing:** off to 100%.
- **Scale:** 27 scales, from Chromatic, Major and the modes to the pentatonics,
  Blues, Hirajoshi, Pelog and others. **Root:** C to B. **Octave:** 1–7, where
  the bottom row sits.
- **Generation rate:** how often the world evolves, from 32nd notes to 8 bars.
- **Rule:** the law the world lives by.

  | Rule | |
  |---|---|
  | LIFE | Conway. Gliders drifting through a sparse world |
  | HIGH | HighLife. Shapes copy themselves, so it keeps regenerating |
  | MAZE | dense, slow-churning corridors; good for drones |
  | CORL | Coral. Grows slowly outward into thick shapes |
  | 34 | restless; never settles for long |
  | SEED | everything dies each generation and explodes outward |

- **Loop:** off, or 1, 2, 3, 4, 6, 8, 12, 16, 24 or 32 generations. See
  [The loop](#the-loop).
- **Floor, seed amount, stall:** see
  [Keeping the world alive](#6-keeping-the-world-alive).
- **Shuffle pattern:** what swing does. 16TH is plain 16th-note swing (75% at
  full). The others are shuffle patterns: 8TH, E, A, LAZY, 2+4, DRAG, HALF.
- **Reverb, space, echo, echo time:** the synth's shimmer reverb and its
  tempo-synced delay (16th to 1 bar). They don't affect MIDI or CV.

### The loop

The loop repeats the world over a set number of generations. Its length counts
generations, not notes, so the time it takes follows the generation rate:
16 generations at 16th notes is one bar, at quarter notes four bars. The screen
spells out the length in bars or beats.

- **Turn LOOP up** from off: the loop is armed, and takes hold at the next
  boundary, so it stays on the bar line. Since the world is always recorded,
  what you get is the phrase you just heard.
- **Locked:** the world repeats. The voices keep walking at their own rates
  and the chances keep rolling, so what you hear still moves.
- **Push encoder 3** to take a new loop: the world runs free for one length,
  including anything you draw meanwhile, then locks onto that.
- **Turn it back to OFF** to let the world run free.

Drawing on a locked loop changes the current pass only; it's gone when the
loop comes round. To keep an edit, take a new loop.

### Freeze and step

**Rec** freezes the world: it stops changing, but the voices keep playing it.
Use it to write against a fixed set of cells. **Shift+Right** advances it
exactly one generation, even while stopped, so you can hunt for a shape.

### The settings pages

| Setting | Values |
|---|---|
| MIDI ports | BOTH, USB, TRS, OFF |
| CV range | 0..5V, or -3..5V |
| Gate level | 5V or 10V |
| CV 5–8 | VEL (the voices' velocities) or WORLD (the world's state) |
| Source | INT, MIDI, JACK |
| Clock-in PPQN | 1, 2, 4 or 24 |
| Clock-out PPQN | OFF, 1, 2, 4 or 24 |
| MIDI clock out | OFF or ON |
| Simulation CCs | OFF or ON |
| CC-in base | OFF, or the first CC of the control block (30 by default) |
| CC echo | OFF or ON |
| Note input | OFF or ON |
| Synth | OFF, USB, JACK, BOTH |
| Jack carrier, level, mode | see [The synth](#9-the-synth) |
| System channel | 1–16 (16 by default) |
| Save settings | push twice to save |
| Bootloader | push twice to restart into the bootloader |

**Settings are only kept if you save them** with SAVE on the SYSTEM page.
Changes you don't save are gone at power-off. These settings (the key, scale,
octave, outputs, clock and CCs) are shared by every scene.

## 5. The voices

Each voice has its own rate, its own way through the world, and its own sound
and channel.

### PLAY

- **Rate:** how fast the voice moves, from 32nd notes to 8 bars, with triplets.
  Different rates on different voices give different rhythms; the same rate
  gives the same rhythm.
- **Order:** which column it moves to next. FWD left to right, REV right to
  left, PING back and forth, RAND any column.
- **Pick:** which live cell in the column it plays.

  | Pick | Plays |
  |---|---|
  | FRST | the topmost live cell, the highest note |
  | LAST | the bottommost, the lowest note |
  | UP | climbs through the live cells, one per step |
  | DOWN | descends through them |
  | UPDN | climbs, then falls back, without repeating the ends |
  | DNUP | falls, then climbs back |
  | RAND | any live cell |
  | WALK | the one closest in pitch to the last note: smooth lines |
  | RISE | the next one above the last note, wrapping to the bottom |
  | FALL | the next one below, wrapping to the top |
  | ALL | every live cell at once: the only pick that plays chords |

- **Pitch:** moves the voice ±15 scale degrees.

### SHAPE

- **Length:** 10–100% of the step.
- **Accent:** how much louder a crowded cell plays than a lone one.
- **MIDI channel:** 1–16. Voices 1–4 start on channels 1–4.
- **Every:** play only every 2nd, 3rd or 4th crossing of the world, for
  phrases longer than one crossing. Give two voices different values and they
  drift in and out of each other.

### CHANCE

These read the cell the voice landed on, so the world's shape changes the
rhythm as it evolves.

- **Skip:** how often lone cells are skipped. A cell with eight neighbours
  always plays.
- **Ratchet:** how often a crowded cell repeats inside its step.
- **Tie:** how often a cell that survived from the last generation holds its
  note instead of playing again. A newborn cell always plays.
- **Keyboard velocity:** the velocity of notes played on the keyboard.

### SOUND and ENV

- **Sound:** one of Plinky's sounds: Glass, Pluck, Pad, Bass, Plinky, Bell,
  Keys, Square, Reed, Noise. Picking one sets SHAPE and the envelope to that
  sound's own values.
- **Shape:** −100 to +100, between wave and pulse.
- **Level:** the voice's volume in the synth.
- **Attack, decay, sustain, release:** the envelope. Pushing an encoder returns
  it to the sound's own value.

These affect only the synth, not MIDI or CV.

### Chords and how many notes

Every pick except ALL plays one note per step. ALL plays the whole column.
The synth has 8 voices shared by the four sequencer voices: each voice you
can hear is sure of one of them, so a chord never cuts off a melody, and the
spare ones go to the voices playing ALL. Over MIDI, chords go out whole.

## 6. Keeping the world alive

Left alone, a Game of Life world settles into shapes that never change. Oxi
Life watches for that and sprinkles in new cells (ALIVE page):

- **Floor:** when fewer cells than this are alive, add some. OFF turns it off.
- **Seed amount:** how many cells to add each time.
- **Stall:** after this many generations with nothing changing, add some. OFF
  turns it off.

A blinking pattern still counts as alive, so a world that oscillates is left
alone. Set floor and stall to OFF to let a world die.

**Random** adds cells now, **Shift+Random** starts a fresh world, and
**Shift+Paste** clears it.

## 7. The keyboard

Press **Keyboard** to play the selected voice from the pads; press it again to
go back to the world.

- Each column is one scale degree above the one to its left.
- Going up a column, pitch rises one degree per pad.
- Root notes are lit brighter.

It plays the voice's MIDI channel, its CV/gate and the synth, at the voice's
keyboard velocity, while the sequence keeps running. **1–4** switch the voice.

## 8. Scenes and saving

A scene holds the world and every voice and world setting. There are 16
slots.

- **Save:** press **Save**, choose a slot with encoder 1, then push encoder 1
  twice.
- **Load:** press **Load**, choose a slot with encoder 1, then push encoder 1
  once. Loading an empty slot says SLOT IS EMPTY.

The settings pages are saved separately: push SAVE on the SYSTEM page twice.

Saving writes to the external flash (see the warning at the top). Oxi Life
never writes on its own, only when you save.

| Message | Means |
|---|---|
| SAVE REFUSED, TRY LATER | The SDK refused an erase because there were too many in a row. Nothing was written. Wait a few seconds and save again. |
| NO FLASH | The flash didn't answer at start-up, so saving and loading are off. |
| SAVE FAILED | The write didn't go through. |

## 9. The synth

Each voice plays one of Plinky's sounds through Plinky's engine: 8 voices
shared by the four sequencer voices, then a delay and a shimmer reverb. It
renders only while something plays it, and uses about 55% of the CPU while
it does.

SYNTH on the AUDIO page picks where it plays. To use Oxi Life as a sequencer
only, set it to OFF: MIDI, CV, gates and clock work the same, and the FX, SOUND
and ENV pages do nothing. Save it with SAVE on the SYSTEM page.

| Synth | |
|---|---|
| OFF | MIDI and CV only |
| USB | the computer hears "Oxi Life" as a stereo 48 kHz audio input |
| JACK | the clock-out jack (or CV 5, see MODE), not USB |
| BOTH | USB and the jack |

### On the clock-out jack (lo-fi)

The OXI ONE has no audio output, so the jack options are a workaround.

- **MODE STEREO:** the clock-out jack plays the synth as PWM: tip left, ring
  right. Use a plain 3.5 mm stereo cable into a line input. The jack then
  sends no clock or start/stop. It has a steady hiss and some grit: the jack
  was made for clock pulses. Keep the carrier at 48K; faster ones break up.
  **Don't plug headphones straight in:** the output sits at about 2.5 V DC.
- **MODE BAL:** the same jack as balanced mono.
- **MODE CV5:** the synth in mono on CV 5 (from the OXI Pipe breakout), into a
  line input: 12-bit, 24 kHz, up to ±4 V around +1 V. No hiss, but grainy.
  The clock jack keeps its clock; CV 5–8 stop following the voices meanwhile.
  It runs the DAC's bus at 1 MHz, beyond the DAC's 400 kHz rating; it showed
  no errors on the unit it was tested on.
- **Jack level:** 1X, 1.6X or 2.5X. 2.5X is loud and limits peaks.

## 10. Outputs

Every voice goes to MIDI, CV and gates at the same time.

| Output | Carries |
|---|---|
| MIDI (USB and TRS) | each voice on its own channel (1–4 by default); ALL chords go out whole |
| CV 1–4 | each voice's pitch: 1 V per octave, C2 (MIDI note 36) at 0 V. Range 0–5 V, or −3 to +5 V; notes outside it fold back by octaves |
| CV 5–8 | each voice's velocity, 0–5 V. With CV 5–8 set to WORLD: how full the world is, how much it changed, births and deaths |
| Gates 1–4 | high while the voice's notes sound, with a 2 ms gap between notes; 5 V or 10 V |
| Clock out jack | tip: clock pulses at 1, 2, 4 or 24 PPQN; ring: high while running |
| MIDI clock | start, stop, continue and clock, unless following MIDI clock |
| USB audio | the synth, stereo, 48 kHz |

The CV and gates come out on the OXI Pipe breakout. If the screen says **CV
AND GATES OFF: NO DAC** at start-up, a DAC didn't answer and CV is off.
**CV NOT CALIBRATED** means the OXI ONE has no calibration stored; CV still
works, but pitch may be off slightly.

## 11. Clock

| Source | |
|---|---|
| INT | the tempo on the HOME page |
| MIDI | MIDI clock on USB or TRS, with start, stop, continue and song position |
| JACK | the clock-in jack at 1, 2, 4 or 24 PPQN; it starts on the first pulse |

With an external clock, the transport stops when the clock has been silent
for 2 seconds.

## 12. MIDI control

### Notes in

With NOTES on (CONTROL page), notes you play into it draw cells: one column per
note, left to right. Notes off the scale snap to the nearest degree; notes
above or below the world's 16 rows are ignored.

### Simulation CCs out

With SIMCC on, Oxi Life sends eight CCs describing the world, once per
generation, only when a value changes:

| CC | |
|---|---|
| 20 | how full the world is |
| 21 | births this generation |
| 22 | deaths this generation |
| 23 | how still it is |
| 24–27 | how far each voice's last note moved |

### The control block

With CC IN set (30 by default), 35 CCs on the system channel (16 by default)
drive Oxi Life. Counting up from the base:

| Offset | |
|---|---|
| +0 | key |
| +1 | scale |
| +2 | octave |
| +3 | generation rate |
| +4 | floor |
| +5 | seed amount |
| +6 | stall |
| +7 | clear the world |
| +8 | seed now |
| +9 | freeze |
| +10 | step one generation |
| +11 … +14 | mute, voices 1–4 |
| +15 … +18 | rate, voices 1–4 |
| +19 … +22 | pick, voices 1–4 |
| +23 … +26 | order, voices 1–4 |
| +27 … +30 | pitch, voices 1–4 |
| +31 … +34 | length, voices 1–4 |

Clear, seed and step fire once when the value crosses halfway going up, so a
button sending 127 then 0 fires once.

With ECHO on, a change made on the OXI ONE goes back out as the same CC, so a
DAW or a controller with motorised faders stays in step.

## 13. Seeing and driving it from a computer

The mirror shows the OXI ONE's screen, pads and button lights live on a
computer, over the same USB cable, and lets the computer press pads and
buttons and turn the encoders.

### In a browser

Open [the mirror](https://charlesvestal.github.io/oxi-life/mirror.html)
(`tools/mirror/index.html` in the repository) in Chrome or Edge and allow MIDI when asked.
Safari has no Web MIDI, so it doesn't work there.

- **Click** a pad or button to press it; it stays down while you hold the
  mouse.
- **Shift-click or right-click** latches it down; click again to let go. Use
  it to hold Shift and press something else.
- **Scroll or drag** up and down on an encoder to turn it; **click** to push.
- A white outline marks what's held on the OXI ONE or on the page.
- Labels light as the OXI ONE lights them: white for the main label, teal for
  the second.
- `index.html?demo` shows made-up data without an OXI ONE.

### On the command line

Needs `pip install python-rtmidi`. The steps run in order:

```sh
tools/mirror.py screen                  # the screen as text, lit buttons, pad colours
tools/mirror.py "screen panel.png"      # also a picture of the screen and pads
tools/mirror.py "press play"            # press and let go of a button
tools/mirror.py "pad 3 1"               # tap the pad in column 3, row 1
tools/mirror.py "down shift" "press random" "up shift"
tools/mirror.py "hold seq1 0.8"         # hold a button for 0.8 s
tools/mirror.py "turn 1 -2"             # encoder 1, two steps anticlockwise
tools/mirror.py "watch 10"              # print every press and turn for 10 s
```

### Things to know

- The stream runs only while something asks for it, and stops 3 seconds after
  the computer stops asking. A closed tab costs nothing.
- Anything the computer holds down is let go when it disconnects.
- A Save or Load pressed from the computer works exactly like one pressed on
  the OXI ONE.
- **Anything on the computer that can send MIDI to the OXI ONE can watch and
  drive it** while the mirror is built in. To leave it out, build with
  `-DOXI_MIRROR=OFF`.

## 14. Installing and updating

**The first time:** switch the OXI ONE off, hold **Mute**, and switch it on.
It starts its bootloader. Then install the release as the
[README](../README.md#install) describes, or, from this repository, build and install with `make upload`.

**After that,** from this repository, with Oxi Life running and connected over USB:

```sh
make flash
```

restarts it into the bootloader and installs the new build, with no buttons to
hold.

**To go back to the official firmware,** install its update file the same way.
BOOT on the SYSTEM page (pushed twice) also restarts into the bootloader.

## 15. If something seems wrong

**Nothing plays.** Check the transport is running: Play is lit. With SOURCE
set to MIDI or JACK, it waits for that clock.

**No MIDI.** Check MIDI ports on the OUTPUT page; OFF sends none.

**No synth audio.** Check SYNTH on the AUDIO page is USB or BOTH, and that the
computer is recording from the "Oxi Life" input.

**One voice is silent.** Check its mute (its number is dark) and whether
another voice is soloed (a number blinks).

**It went static.** Rec may be lit (frozen), or the world got stuck and floor
and stall are too low to rescue it. Press **Random** to add cells now.

**It's too busy.** Lower the seed amount, slow the generation rate, or mute a
voice. Voices set to ALL play chords; four at once is a lot.

**It sounds like one voice.** Give the voices different rates.

**Settings are gone after power-off.** Save them with SAVE on the SYSTEM page.
