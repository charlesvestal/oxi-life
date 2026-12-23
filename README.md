# Oxi Life

A Game of Life sequencer for the OXI ONE MK1. Cells live and die on a 16×16
grid while four voices walk across it and play the live ones, over MIDI, CV and
gates. It also has a built-in synth you can hear over USB.

![The screen and pads: the whole world and the current page on the left, the pads on the right, one colour per voice](docs/screen.png)

It replaces the official firmware until you install that again. It is a port of
[plinky-life](https://github.com/charlesvestal/plinky-life).

**[Install](#install)** · **[First steps](#first-steps)** ·
**[Manual](docs/manual.md)**

> [!WARNING]
> **Back up your OXI ONE projects first.** Saving in Oxi Life writes to the last
> 68 KB of the flash chip that also holds your official projects, and can
> overwrite some of them. It never writes unless you save.

## Install

You need an OXI ONE **MK1** (not the MKII), a USB cable, and Chrome or Edge on a
computer.

1. Connect the OXI ONE over USB and switch it off. Hold **Mute** and switch it
   on: it is now in update mode.
2. Open **[the install page](https://charlesvestal.github.io/oxi-life/)**, press
   **Connect** and allow MIDI.
3. Press **Install Oxi Life**. When it finishes, the OXI ONE restarts into Oxi
   Life.

If it stops part-way, start again from step 1. Update mode works whatever is
installed.

**To go back to the official firmware,** put the OXI ONE in update mode and
install OXI's update file.

### Install from the command line

For when you can't use Chrome or Edge. Needs
[Python 3](https://www.python.org/downloads/).

1. Download
   **[oxi-life.zip](https://github.com/charlesvestal/oxi-life/releases/latest/download/oxi-life.zip)**,
   unzip it, and open a terminal in the unzipped `oxi-life` folder.

2. Set up the uploader (only needed once).

   macOS or Linux:

   ```sh
   python3 -m venv venv
   venv/bin/pip install python-rtmidi
   ```

   Windows:

   ```bat
   py -m venv venv
   venv\Scripts\pip install python-rtmidi
   ```

3. Connect the OXI ONE over USB and switch it off. Hold **Mute** and switch it
   on: it is now in update mode.

4. Upload.

   macOS or Linux:

   ```sh
   venv/bin/python oxi_one_upload.py upload oxi_life.syx
   ```

   Windows:

   ```bat
   venv\Scripts\python oxi_one_upload.py upload oxi_life.syx
   ```

**If it says `no MIDI output matching "OXI ONE FW Update"`,** the OXI ONE isn't
in update mode or isn't connected: repeat step 3. Use this uploader, not a
general SysEx tool: those don't wait for the OXI ONE to confirm each page.

## First steps

1. Press **Play**. The world is already seeded, so it starts playing.
2. Listen to it one of these ways:
   - **MIDI or CV:** voices 1–4 play MIDI channels 1–4 (USB and TRS), and CV and
     gates 1–4.
   - **The built-in synth:** on the computer, record or monitor the "Oxi Life"
     audio input.
3. Tap pads to add or remove cells. Press **Random** to add some.
4. Press **1**–**4** to choose a voice and turn the encoders to change it.
   **Left** and **Right** show more pages; **Back** goes home.

| Button | Does |
|---|---|
| **Play / Stop** | start / stop; Stop again goes back to the start |
| **Up / Down** | move the pads over the 16 rows (they show 8 at a time) |
| **Left / Right** | previous / next page |
| **1–4** | edit a voice |
| **Mute + 1–4** | mute a voice |
| **Random** | add cells; with **Shift**, start a fresh world |
| **Shift + Paste** | clear the world |
| **Rec** | freeze the world; the voices keep playing |
| **Shift + Back** | settings |
| **Save / Load** | 16 scene slots |

The arrows are the small labels on the 16, 32, 48 and 64 buttons: 16 is Left, 32
Up, 48 Down and 64 Right.

The [manual](docs/manual.md) covers the rest: rules, loops, chords, clock
sync and MIDI control.

## Just the sequencer

You don't need the synth. MIDI, CV, gates and clock work the same without it, and
it only runs while a computer records from it.

To switch it off, press **Shift+Back**, press **Right** until you reach AUDIO,
and turn **SYNTH** (encoder 1) to OFF. To keep it off after a power cycle, go
**Right** to SYSTEM and push **SAVE** (encoder 2) twice.

With it off, the FX, SOUND and ENV pages do nothing, and the computer still
lists a silent "Oxi Life" audio input.

## See and play it from a computer

Open [the mirror](https://charlesvestal.github.io/oxi-life/mirror.html) in Chrome
or Edge and allow MIDI. It shows the
screen, pads and lights live, and you can click the pads and buttons.
[More in the manual](docs/manual.md#13-seeing-and-driving-it-from-a-computer).

Any program that can send MIDI to the OXI ONE can control it this way. To leave
the mirror out, build with `-DOXI_MIRROR=OFF`.

## Building from source

Only needed if you want to change Oxi Life.

Needs the Arm GNU toolchain, CMake 3.20+ and Python 3. The
[OXI ONE MK1 SDK](https://github.com/OXI-Instruments/OXI-ONE-MK1-SDK) goes next
to this folder, named `oxi-one-sdk`:

```sh
git clone --recursive https://github.com/OXI-Instruments/OXI-ONE-MK1-SDK.git oxi-one-sdk
pip install -r oxi-one-sdk/tools/requirements.txt
git clone --recursive https://github.com/charlesvestal/oxi-life.git
cd oxi-life
make            # build/oxi_life.bin, .syx, .hex
make upload     # install it on an OXI ONE in bootloader mode (Mute held at power-on)
make flash      # restart a running Oxi Life into the bootloader and install
make dist       # build/oxi-life.zip, the release download
make site       # build/site, the install page and the mirror (GitHub Pages)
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
web/              the install page
test/             desktop tests and the screen preview
docs/             the manual, the design spec and the hardware checklist
```

## Licence

MIT. The synth engine is Plinky's, also MIT; see [LICENSING.md](LICENSING.md).
The built firmware also contains third-party code; its notices are in
[THIRD-PARTY-LICENSES.txt](THIRD-PARTY-LICENSES.txt).
