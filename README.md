# Oxi Life

A Game of Life sequencer for the OXI ONE (MK1), ported from
[plinky-life](https://github.com/charlesvestal/plinky-life).

The world is a 16×16 grid where columns are steps and rows are scale degrees. It
keeps evolving by Conway's rules on its own clock. Four voices walk through it at
their own speeds and play whatever cells they find alive. A column with nothing
alive in it is a rest, and that is where the rhythm comes from.

It plays over MIDI (USB and TRS) and CV/gate, and through Plinky's synth engine,
which the computer hears as a USB audio input.

> [!WARNING]
> **Saving writes to the OXI ONE's external flash, which also holds your projects
> from the official firmware.** Oxi Life only uses the last 68 KB of the 8 MB chip
> and only writes when you save, but a save can overwrite official-firmware data
> stored there.

## Quick start

1. Install it (below). It starts with a seeded world.
2. Press **Play**. Voice 1 plays MIDI channel 1 and CV/gate 1, voice 2 plays
   channel 2 and CV/gate 2, and so on.
3. Tap pads to bring cells to life. **Up** and **Down** move the pads' window
   over the 16-row world; the screen shows all of it.
4. Press **1**–**4** to edit a voice. **Back** returns to the home page.

## Install

Put the OXI ONE in bootloader mode: switch it off, hold **Mute**, and switch it
on. Then:

```sh
make upload    # builds, then sends build/oxi_life.bin
```

To go back to the official firmware, install its update file the same way.
Config → System → BOOT (pushed twice) also restarts into the bootloader.

## The panel

### Pads

The pads show 8 of the world's 16 rows. Tap a pad to toggle its cell.

- **Playheads:** each voice tints the column it stands on in its colour: 1 red,
  2 green, 3 blue, 4 yellow.
- **Sounding cells:** the cell a voice just played flashes magenta.

### The screen

- **Left half:** the whole world. The rows on the pads are drawn as full cells,
  with a bar on the right edge beside them. The others are drawn smaller. Dots
  mark the columns the voices stand on.
- **Right half:** the current page, with each value beside the encoder that
  turns it (encoder 1 at the top). Turning one shows its value large, with a
  description.

### Buttons

| Button | Does |
|---|---|
| Play / Stop | start or stop; Stop while stopped goes back to the start |
| Shift + Stop | all notes off |
| Up / Down | move the pads' window one row; with Shift, to the top or bottom |
| Left / Right | previous or next page |
| Back | home page |
| Shift + Back (CONFIG) | settings pages |
| 1–4 | select a voice and open its pages |
| Mute + 1–4 | mute or unmute a voice (it keeps walking, silently) |
| Shift + 1–4 | solo a voice (its number blinks) |
| Random | sprinkle in new cells |
| Shift + Random | a fresh world |
| Shift + Paste (CLEAR) | clear the world |
| Rec | freeze the world (lit while frozen) |
| Shift + Right | step one generation, also while stopped |
| Keyboard | play the selected voice from the pads |
| Save / Load | the scene page |
| Encoder push | reset that value; on LOOP, take a new loop |

### Pages

| Page | Enc 1 | Enc 2 | Enc 3 | Enc 4 |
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
| AUDIO | synth: off / USB / jack / both | jack carrier | jack level | jack mode |
| SYSTEM | system channel | save settings | bootloader | |

The settings work as on the Plinky; see plinky-life's
[manual](https://github.com/charlesvestal/plinky-life/blob/main/docs/manual.md) for
what pick, order, the rules, the loop and the chance behaviours do.

**What's different on the OXI ONE:**

- **Pitch** runs ±15 scale degrees, not ±7.
- **Swing:** the Plinky took swing and its seven shuffle patterns from its own
  firmware. Here swing is 16th-note swing (75% at full), and the shuffle patterns
  are new: 8TH, E, A, LAZY, 2+4, DRAG, HALF.
- **Settings** (key, scale, octave, output, clock, CCs) save only when you push
  SAVE on the SYSTEM page twice. Changes you don't save are gone at power-off.
  Firmware on the OXI ONE may not write to flash on its own.

### Saving scenes

Press **Save**, choose a slot with encoder 1, then push encoder 1 twice. Press
**Load**, choose a slot, and push encoder 1 once. A scene holds the world and
every voice and world setting, as on the Plinky.

If the screen says **SAVE REFUSED, TRY LATER**, the SDK has refused an erase
because there were too many in a row. Nothing was written. Wait a few seconds
and save again.

### Keyboard

Each column is a string one scale degree above the one to its left, and pitch
rises one degree per pad going up a column. Roots are lit brighter. It plays
the selected voice on its channel and CV/gate while the sequence runs.

## The synth

Each voice plays one of Plinky's sounds (Glass, Pluck, Pad, Bass, Plinky, Bell,
Keys, Square, Reed, Noise) through Plinky's engine: 8 synth voices shared by the four
sequencer voices, then its delay and shimmer reverb. Picking a sound sets SHAPE and
the envelope to that sound's own values; an encoder push returns them there.

The OXI ONE has no audio output of its own, so the synth plays over USB: "Oxi Life"
appears on the computer as a stereo 48 kHz input. Record it in any audio app. The
synth only renders while something plays it. SYNTH on the AUDIO page chooses where
it plays; while it renders, that slot shows the synth's share of the CPU (about 55%).

**The clock-out jack as audio (lo-fi).** SYNTH set to JACK or BOTH plays the synth on
the clock-out jack as PWM: tip left, ring right, into a line input with a plain 3.5 mm
stereo cable. The jack then sends no clock or start/stop. It works, but with a steady
hiss and some grit: the jack's output stage was made for clock pulses, and no carrier,
noise shaping or balanced mode improved it on a line input. Keep the carrier at 48K;
faster ones break up. Don't plug headphones straight in: the output sits at a DC
offset of about 2.5 V.

**CV 5 as audio (lo-fi).** With MODE set to CV5, JACK plays the synth in mono on CV 5
instead (from the OXI Pipe breakout): 12-bit, 24 kHz, dithered, up to +-4 V around
+1 V, so into a line input. No hiss, but grainy. CV 5-8 stop following the voices
meanwhile, and the clock jack keeps its clock. It runs the DAC's I2C bus at 1 MHz,
beyond the DAC's 400 kHz rating; it showed no errors on the unit it was tested on.

## Outputs

| Output | Carries |
|---|---|
| USB audio | the synth, stereo, 48 kHz |
| MIDI | each voice on its own channel (1–4 by default), USB and TRS; ALL chords go out whole |
| CV 1–4 | voice pitch, 1 V per octave, MIDI note 36 at 0 V. Range 0–5 V, or −3 to +5 V; notes outside it fold by octaves |
| CV 5–8 | voice velocity, 0–5 V. With CV 5–8 set to WORLD: how full the world is, how much it changed, births, deaths |
| Gates 1–4 | high while the voice's notes sound, with a 2 ms gap between notes; 5 V or 10 V |
| Clock out | pulses at 1, 2, 4 or 24 PPQN |
| Start/stop out | high while running |
| MIDI clock | sent with start, stop and continue, unless following MIDI clock |

The simulation CCs (20–27) and the CC control block (base 30, system channel 16)
are the same as on the Plinky.

## Clock

| Source | |
|---|---|
| INT | the tempo on the home page |
| MIDI | MIDI clock on USB or TRS; start, stop, continue and song position |
| JACK | the clock-in jack at 1, 2, 4 or 24 PPQN; it starts on the first pulse |

With an external clock, the transport stops when the clock has been silent for 2 s.

## Mirror: see and drive it from the computer

Over the same USB cable, a computer can watch the OLED, the pads and the
button lights live, and press pads and buttons and turn the encoders. A port
of the E16 launcher's mirror.

- **In a browser:** open `tools/mirror/index.html` in Chrome or Edge (Safari
  has no Web MIDI) and allow MIDI. It's laid out like the MK1 panel (after the
  Quick Guide 4.2), and labels light as the OXI ONE lights them. Click a pad or button to press it; it stays
  down while you hold the mouse. Shift-click or right-click latches it down,
  so you can hold Shift and press something else. Scroll or drag on an encoder to turn
  it, click to push. `index.html?demo` shows made-up data without an OXI ONE.
- **On the command line** (`pip install python-rtmidi`):

  ```sh
  tools/mirror.py screen                  # the OLED as text, lit buttons, pad colours
  tools/mirror.py "screen panel.png"      # also a picture of the OLED and pads
  tools/mirror.py "press arranger" "pad 3 1" "turn 1 -2" "hold shift 0.5" screen
  tools/mirror.py "watch 10"              # print every press and turn for 10 s
  ```

The stream runs only while something asks for it (a keepalive every second;
it stops 3 s after the last), so a closed tab costs nothing. Anything the
computer holds down is let go when it stops. Clock timing is the same with
the stream on (measured: 0.29 ms spread either way). The protocol is in
`src/mirror/mirror_core.h`.

**Security:** while the mirror is built in, anything on the computer that can
send MIDI to the OXI ONE can watch and drive it. Build with
`-DOXI_MIRROR=OFF` to leave it out.

A save or load pressed from the computer writes or reads the flash like one
pressed on the OXI ONE.

## Building

Needs the [OXI ONE MK1 SDK](https://github.com/OXI-Instruments/OXI-ONE-MK1-SDK)
next to this folder (or `-DOXI_ONE_SDK=path`), the Arm GNU toolchain and CMake.

```sh
git submodule update --init
make            # build/oxi_life.bin, .syx, .hex
make test       # desktop tests, and plinky-life's own
sh test/preview.sh out.png    # render the screen and pads from the UI code
sh test/render.sh out.wav     # play the default scene through the synth
```

`-DOXI_LIFE_DEBUG=ON` builds in the SDK's USB debugger (`tools/oxi_one_debug.py`).
It lets anything on USB read the OXI ONE's memory, so use it for development only.

### Layout

```
src/engine.c      the sequencer, ported from plinky-life's panel.cpp
src/transport.c   internal tempo, MIDI clock, the clock jack
src/swing.c       swing and the shuffle patterns
src/params.c      the pages and every value on them
src/record.c      scenes and settings as bytes
src/output.c      MIDI, CV, gates and clock out
src/store.c       the flash
src/ui_*.c        pads, buttons, encoders and the screen
src/synth/        Plinky's engine (pk.c), its render interrupt, and USB audio
external/plinky-life   the shared headers: world, selection, scales, voices, loop
test/             desktop tests and the screen preview
docs/             design spec and the hardware checklist
```

## Licence

MIT. The synth engine is Plinky's, also MIT; see [LICENSING.md](LICENSING.md).
