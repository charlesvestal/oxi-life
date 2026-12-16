# Hardware checklist

The desktop tests cover the engine, transport, records and pages. These need
the OXI ONE itself. Work through them after flashing a new build.

## Start-up

- [ ] Flash with `make upload` from bootloader mode (hold Mute at power-on).
- [ ] It boots to the HOME page with a seeded world on the screen and the pads.
- [ ] No "CV AND GATES OFF" message (it means a DAC didn't answer).

## Controls

- [ ] Each pad toggles the cell under it, at every window position (Up/Down).
- [ ] Up/Down move the window; the bar beside the minimap follows; Shift jumps.
- [ ] Left/Right page; Back goes home; Shift+Back opens CONFIG.
- [ ] 1–4 open the voice pages; the bar under the number marks the voice.
- [ ] Mute+1–4 mutes (number goes dark); Shift+1–4 solos (number blinks).
- [ ] Random, Shift+Random, Shift+Paste, Rec, Shift+Right do what the README says.
- [ ] All four encoders turn their slot's value; clockwise goes up; pushes reset.
- [ ] Shift speeds up tempo and the 0–100 values by 10.

## Output

- [ ] MIDI on USB: voices on channels 1–4, no stuck notes after Stop, mute,
      rate change, scene load and Shift+Stop.
- [ ] MIDI on TRS: same, with MIDI PORTS set to TRS and to BOTH.
- [ ] CV 1: an octave on the world (12 semitones in chromatic) is 1.000 V on a
      meter; note 36 is 0 V.
- [ ] Gate 1 is high while a note sounds, with a gap between back-to-back notes.
- [ ] Gate level 10 V gives 10 V.
- [ ] CV 5 follows velocity; with CV 5–8 on WORLD it follows how full the world is.
- [ ] Keyboard mode plays the selected voice on MIDI and CV/gate; releasing
      every pad leaves nothing sounding.

## Clock

- [ ] INT: tempo changes are heard at once; clock out pulses at the set PPQN;
      start/stop out is high while running.
- [ ] MIDI clock out: a DAW following it stays in time; start, stop, continue.
- [ ] MIDI clock in (source MIDI): follows a DAW, including start from the
      top, continue, and song position; stops 2 s after the DAW stops sending.
- [ ] Clock-in jack (source JACK, 4 PPQN): starts on the first pulse, stops
      2 s after the last.

## Flash

- [ ] Save to a slot (push twice), switch off and on, Load it: the same world
      and settings come back.
- [ ] Save settings on the SYSTEM page, switch off and on: they come back.
- [ ] Save more than 32 times quickly: SAVE REFUSED, TRY LATER appears, and a
      later save works.
- [ ] After all this, the official firmware's projects that were not in the
      last 68 KB of flash are still there.
