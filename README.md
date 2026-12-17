# Oxi Life

A Game of Life sequencer for the OXI ONE (MK1), ported from
[plinky-life](https://github.com/charlesvestal/plinky-life).

A 16×16 world of cells evolves by Conway's rules on its own clock. Four voices
walk across it at their own speeds and play the live cells they find; a
column with nothing alive is a rest. Columns are steps and rows are notes of
the scale.

- **Outputs:** MIDI (USB and TRS), CV 1–4 pitch and gates 1–4, CV 5–8
  velocity or the world's state, clock out, and Plinky's synth as USB audio.
- **The world:** six rules, a loop that locks a phrase to the bar, freeze and
  step, and reseeding when it goes still.
- **The voices:** each with its own rate, direction, pick (which live cell
  plays, including whole-column chords), chance, ratchet and tie.
- **Scenes:** 16 slots in flash.
- **A mirror:** see the OXI ONE's screen and pads in a browser and play it
  from there.

**[Read the manual](docs/manual.md)** for everything it does.

> [!WARNING]
> **Saving writes to the OXI ONE's external flash, which also holds your
> projects from the official firmware.** Oxi Life only uses the last 68 KB of
> the 8 MB chip and only writes when you save, but a save can overwrite
> official-firmware data stored there.

## Quick start

1. Install it (below). It starts with a seeded world.
2. Press **Play**. Voice 1 plays MIDI channel 1 and CV/gate 1, voice 2 plays
   channel 2 and CV/gate 2, and so on.
3. Tap pads to bring cells to life. **Up** and **Down** move the pads' window
   over the 16-row world; the screen shows all of it.
4. Press **1**–**4** to edit a voice. **Back** returns to the home page.

## Install

Switch the OXI ONE off, hold **Mute**, and switch it on: it starts its
bootloader. Then:

```sh
make upload
```

After that, `make flash` updates a running Oxi Life without touching it. To go
back to the official firmware, install its update file the same way.

## Mirror

Open `tools/mirror/index.html` in Chrome or Edge to see the screen, pads and
button lights live and to press pads, buttons and encoders from the computer.
`tools/mirror.py` does the same from the command line. See the
[manual](docs/manual.md#13-seeing-and-driving-it-from-a-computer). While it's
built in, anything on the computer that can send MIDI to the OXI ONE can drive
it; build with `-DOXI_MIRROR=OFF` to leave it out.

## Building

Needs the [OXI ONE MK1 SDK](https://github.com/OXI-Instruments/OXI-ONE-MK1-SDK)
next to this folder (or `-DOXI_ONE_SDK=path`), the Arm GNU toolchain and CMake.

```sh
git submodule update --init
make            # build/oxi_life.bin, .syx, .hex
make upload     # install it on an OXI ONE in bootloader mode (Mute held at power-on)
make flash      # restart a running Oxi Life into the bootloader and install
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
src/mirror/       the mirror: live view and remote control over USB
tools/            flashing, and the mirror's page and command-line client
test/             desktop tests and the screen preview
docs/             the manual, the design spec and the hardware checklist
```

## Licence

MIT. The synth engine is Plinky's, also MIT; see [LICENSING.md](LICENSING.md).
