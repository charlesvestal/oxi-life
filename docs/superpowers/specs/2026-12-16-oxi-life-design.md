# Oxi Life: design

A port of [plinky-life](https://github.com/charlesvestal/plinky-life), the Game of Life
sequencer for the Plinky 12, to the OXI ONE (MK1) as standalone firmware built with the
OXI ONE SDK.

## Goal

Full feature parity with plinky-life except the synth. The sound page and preset picker are
dropped, because the OXI ONE has no sound engine. Notes go out over MIDI and CV/gate instead.

Not in this version: porting the Plinky synth engine with USB audio, as the e16-launcher
does on the same chip (GD32F405). That is a separate project with its own spec. This design
leaves room for it: notes leave the engine through one output layer, which a synth can plug
into later.

## What carries over

- **The world:** 16×16 toroidal, columns are steps and rows are scale degrees.
- **Four voices:** each has rate, pick (11 rules), order (4), pitch, length, accent,
  channel, chance, ratchet, tie and every.
- **The world's rules:** six rules (LIFE, HIGH, MAZE, CORL, 34, SEED), generation rate,
  freeze, step, clear and seed.
- **The loop buffer:** off, or 1, 2, 3, 4, 6, 8, 12, 16, 24 or 32 generations. It arms on
  a boundary, and tapping again takes a new loop.
- **Respawn:** floor, seed amount and stall limit.
- **Feel:** swing and the swing pattern. Swing moves every voice, while the world keeps
  straight time.
- **Harmony:** 29 scales, root and octave.
- **Mixing:** mute and solo. A muted voice keeps walking.
- **CCs:** simulation CCs out (CC 20–27), and the 35-controller CC-in block with optional
  echo.
- **Note input:** played notes draw cells.
- **Play-by-hand:** a keyboard for the selected voice.
- **Scenes:** saved to and loaded from flash.

## Repository and shared code

- **Repo:** `oxi-one-parent/oxi-life`, next to `oxi-one-sdk`. It's a CMake project that
  pulls in the SDK with `add_subdirectory(../oxi-one-sdk)` and calls
  `oxi_one_add_firmware(oxi_life … USB_NAME "Oxi Life")`.
- **Shared headers:** plinky-life is a git submodule at `external/plinky-life`, pinned to a
  commit. The firmware includes its eight pure headers (`life.h`, `selection.h`,
  `traversal.h`, `scales.h`, `voice.h`, `loopbuf.h`, `chance.h`, `ccmap.h`) unchanged.
- **Changing a header:** if one needs a change for the OXI ONE, it is made in plinky-life
  first, plinky-life's own tests must still pass there, and then the submodule is bumped.

## Architecture

There is one main loop and no RTOS. Each module has one job.

| File | Job |
|---|---|
| `src/engine.c/.h` | The sequencer core, ported from `panel.cpp`. Holds all scene state in one `life_scene_t`, runs the world clock, voices, swing, loop buffer, respawn and chance. Advanced by `engine_tick()` at 24 PPQN. Emits note-on, note-off and CC events into a queue. No hardware calls, so it builds on the desktop. |
| `src/clock.c/.h` | Turns time into ticks. Sources: internal BPM (from `system_micros()`), MIDI clock on USB or TRS, and the clock-in jack. Sends MIDI clock, start and stop, plus the clock-out and start/stop jacks. |
| `src/output.c/.h` | Drains the engine's event queue to MIDI (USB, TRS out, or both) and to CV/gate. The only place notes leave the firmware. |
| `src/ui_grid.c` | Pad LEDs and pad presses: the world window, and the keyboard. |
| `src/ui_screen.c` | OLED: the minimap and the current page. |
| `src/ui_input.c` | Buttons and encoders, translated into engine and UI actions. |
| `src/pages.c` | The page table: what each encoder edits on each page, its range, its default and how its value is shown. |
| `src/scenes.c` | Scene and settings storage on the external flash. |
| `src/main.c` | Init, then the loop: read controls and MIDI, advance the clock, tick the engine, flush output, redraw. |

**Main loop order:**

1. Read MIDI (clock, transport, CC in, note input).
2. Read controls.
3. Run the engine for every tick that came due since the last pass, capped at 4 to catch up
   after a stall, as plinky-life does.
4. Flush output.
5. Redraw if 16 ms have passed.

LED and OLED redraws never block a tick: `leds_show()` is skipped while `leds_busy()`.

## Controls

The OXI ONE layout. The pads only ever show the world, or the keyboard in Keyboard mode.
Every other setting is on the OLED and the encoders.

### Pads

The pads show an 8-row window onto the 16×16 world. Tap a pad to toggle its cell.

- **Playheads:** each voice tints the column it is standing on, in its colour (red, green,
  blue, yellow).
- **Sounding cells:** the cell a voice takes flashes magenta.
- **Default window:** rows 4–11.

### OLED

- **Left 64×64 px:** the whole world at 4 px per cell. The 8 rows the pads show are boxed,
  and each voice's column is marked along the top edge.
- **Right 64×64 px:** the page name and four values. Each value sits in its encoder's slot,
  encoder 1 at the top.
- **While an encoder turns:** its value is shown large.

### Buttons

| Button | Does |
|---|---|
| Play | start (continue after a stop) |
| Stop | stop: release every note, drop all gates |
| Shift + Stop | panic: all-notes-off on all 16 channels of every port |
| Up / Down | move the pad window one row, between rows 0–7 and 8–15 |
| Shift + Up / Down | jump the window to the top or bottom half |
| Left / Right | previous or next page in the current group |
| Back | home page |
| 1–4 | select a voice and open its pages |
| Mute + 1–4 | toggle that voice's mute |
| Shift + 1–4 | toggle that voice's solo |
| Random | seed cells now |
| Shift + Random | fresh world: clear, then seed |
| Shift + Paste (CLEAR) | clear the world |
| Rec | toggle freeze |
| Shift + Right | step one generation, also while stopped |
| Keyboard | toggle play-by-hand for the selected voice |
| Save | scene page, in save mode |
| Load | scene page, in load mode |
| Shift + Back (CONFIG) | settings pages |
| Encoder push | reset that value to its default |

**Button LEDs:**

- **1–4:** the number is lit while that voice is audible. The bar under it marks the
  selected voice.
- **Others:** Play is lit while running, Rec while frozen, and Keyboard while in keyboard
  mode.

### Pages

Each page has four values, in encoder order.

| Group | Page | Enc 1 | Enc 2 | Enc 3 | Enc 4 |
|---|---|---|---|---|---|
| Global | Home | tempo | swing | scale | root |
| Global | World | gen rate | rule | loop | octave |
| Global | Alive | floor | seed amt | stall | swing pattern |
| Voice n | Play | rate | pick | order | pitch |
| Voice n | Shape | length | accent | channel | every |
| Voice n | Chance | chance | ratchet | tie | keys velocity |
| Config | Output | ports | CV range | gate level | |
| Config | Clock | clock source | clock out | MIDI clock out | |
| Config | Control | CC out | CC in base | CC echo | note input |
| Config | Storage | save settings | | | |

**Value ranges and labels.** These are the same as plinky-life: rate names (`32nd` …
`8BAR`), pick names (`FRST` … `ALL`), order names, rule names and the swing pattern names.

**Loop:** shows its length in bars at the current generation rate, as the Plinky status
line did. It arms on a boundary just as on the Plinky, and the OLED shows `ARMED` until the
loop locks.

**Encoder steps:** one step per detent. With Shift held, ranges over 32 values move 10 at a
time.

### Keyboard mode

Plays the selected voice by hand. The world and the sequence keep running.

- **Layout:** each column is a string one scale degree above the column to its left, and
  pitch rises one degree per pad going up the column.
- **Key:** always in key; it follows scale, root and octave.
- **Velocity:** the pads have no pressure, so velocity is fixed. It's set on the Chance
  page.
- **Releasing:** a released pad ends its note. Leaving keyboard mode releases every held
  note.

## Output

**MIDI:**

- **Channels:** each voice sends on its own channel, 1–4 by default.
- **Ports:** USB, TRS, or both (default: both).
- **ALL chords:** sent whole.
- **Simulation CCs:** sent once per generation on the system channel (default 16), only
  when a value changes.

**CV and gates:**

- **Pitch:** voice n drives CV n at 1 V per octave, with MIDI note 36 at 0 V.
- **Velocity:** voice n drives CV n+4 as velocity, mapped 0–127 to 0–5 V.
- **Gates:** voice n drives gate n, high while any of its notes sound.
- **Range:** the CV range setting is 0–5 V (default) or −3–+5 V. Pitches outside the range
  fold back by octaves, so a CV never leaves it.
- **Chords:** for an ALL chord, CV carries the lowest note.
- **Gate level:** 5 V by default. 10 V is a setting.
- **Safe states:** gates are low at power-on, on Stop and on panic.
- **World CVs (the Plinky `CV` setting):** take CV 5–8 when switched on, replacing velocity.
  CV 5 follows how full the world is and CV 6 how much it changed, both 0–5 V.

**Stuck notes.** Every note ends through `voice_release_all()` or a counted note-off from
`voice.h`, as in plinky-life. Stop, mute, rate change, scene load, leaving keyboard mode and
panic all go through it.

## Clock

| Setting | Values |
|---|---|
| Clock source | internal, MIDI (USB or TRS, whichever sends), or the clock-in jack |
| Clock out (jack) | off, 1, 2 or 4 PPQN |
| MIDI clock out | on or off |

- **Internal:** 20–300 BPM, default 120.
- **MIDI:** 0xFA, 0xFB and 0xFC start, continue and stop; 0xF8 ticks drive the engine
  directly.
- **Clock-in jack:** 4 PPQN by default. Each pulse advances 6 ticks, spread across the
  measured interval.
- **Fallback:** when the external clock stops for 2 s, the transport stops. It does not
  switch to the internal clock silently.
- **Clock out:** the start/stop jack is high while running. MIDI clock goes to the same
  ports as notes.

## Scenes and settings on flash

**Warning shown to the user before this ships:** Oxi Life writes to the OXI ONE's external
flash, which also holds the projects from the official firmware. Saving can overwrite some of
them.

**Where it writes:** only the last 17 sectors of the 8 MB flash (68 KB):

- 16 scene slots, one 4 KB sector each, so saving one slot erases only that slot.
- 1 sector for settings.

**Record format:** magic `OXLF`, a version byte, the length, the payload, then a CRC-32. A
slot that fails any check reads as empty. Settings that fail the check fall back to the
defaults.

**What a scene holds:** the same as plinky-life:

- the world (packed into 32 bytes)
- every voice's settings and mute
- rule, swing, swing pattern, generation rate, loop length
- respawn settings and tempo

**What settings hold:** scale, root, octave, ports, CV range, gate level, clock settings, CC
settings and note input.

**When it writes, and only then:**

- **A scene:** pressing encoder 1 on the Save page, then pressing it again to confirm.
- **Settings:** "save settings" on Config → Storage.

There is no automatic saving. Settings changed and not saved revert at the next power-on.

**Refused erase:** if `storage_erase()` refuses (the SDK's rate limit), the save is
abandoned. Nothing is written to that sector, the data stays in RAM, and the OLED shows
`SAVE REFUSED, TRY LATER`.

**Boot:** loads settings, then starts with a seeded world as plinky-life does. It does not
load a scene automatically.

## Errors and edge cases

| Situation | Behaviour |
|---|---|
| Event queue full | drop new note-ons; note-offs are never dropped |
| Two voices on one channel and note | each voice tracks its own notes, as on the Plinky |
| USB unplugged | TRS and CV keep running |
| CV calibration missing (`cv_calibrated()` false) | CV and gates are disabled and the OLED says so; MIDI still runs |
| A crash at start-up | the SDK's crash counter restarts into the bootloader after three |

**Debugging:** `debug_init()` is on in debug builds only.

## Testing

- **Desktop harness** in `test/`: builds `engine.c`, `pages.c` and the scene encoder
  natively against a recording output, under `-Wall -Werror -fsanitize=address,undefined`.
  It covers:
  - **Timing:** each rate fires on the right ticks at 24 PPQN, swing offsets, and generation
    rate against note rate.
  - **Notes:** no note left on after stop, mute, solo, rate change, scene load or a full
    event queue; ALL chords and the polyphony cap.
  - **Loop buffer:** arming, locking and taking a new loop, in step with the transport.
  - **Scenes:** round-trips, CRC rejection, version mismatch.
  - **Clock:** the clock-in jack's spreading and the 2 s timeout, with fake microsecond
    timestamps.
- **plinky-life's harness:** keeps covering the eight shared headers. `test/run.sh` runs
  both.
- **Firmware build:** `make` builds `oxi_life.bin` with no warnings.
- **On the device:** a written checklist. It covers flashing over USB, each button, MIDI out
  on USB and TRS, CV and gate on a scope or tuner, MIDI clock in and out, the clock jacks,
  save and load, and a refused erase.

## Where the build differs from this spec

- **Time:** the engine runs on a Q16 quarter-note phase, like the Plinky, not
  24 PPQN ticks. MIDI clock still drives it at 24 PPQN.
- **Pitch:** ±15 scale degrees, not ±7. Voice 4's default of −9 was outside ±7,
  so the CC block clamped it on the first echo. plinky-life has the same
  mismatch.
- **Swing:** plain 16th swing at up to 75%, plus seven shuffle patterns that
  are new here. The Plinky's came from its firmware, which isn't available.
- **World CVs:** CV 7 and 8 carry births and deaths.
- **Uncalibrated CV:** a missing calibration shows a warning instead of turning
  CV off. Only DACs that don't answer turn CV and gates off.
- **Encoder pushes:** encoder push on LOOP takes a new loop (the Plinky's tap on
  the lit pad) instead of resetting it; turning to OFF turns it off.
- **Shared MIDI notes:** two sources on one channel and note (two voices, or
  the keyboard over its voice) are counted. A second note-on retriggers, and
  only the last release sends the note-off.
- **Loop fix:** a locked loop now overwrites the newest ring frame after each
  jump. Without that it took hold only on every other boundary. The fix and
  the loop's per-generation step now live in plinky-life's loopbuf.h, shared
  by both firmwares.
- **Config pages:** keyboard velocity is on the voice CHANCE page, and the
  System page has the system channel and a bootloader entry.
