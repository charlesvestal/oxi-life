#!/usr/bin/env python3
"""Watch and drive an OXI ONE running a firmware with the mirror (src/mirror_core.h).

Needs python-rtmidi (pip install python-rtmidi). Runs the steps in order:

  tools/mirror.py screen                      the OLED as text, lit buttons, pads
  tools/mirror.py "screen panel.png"          the same, plus a picture of OLED and pads
  tools/mirror.py "press play"                press and let go of a button
  tools/mirror.py "pad 3 1" screen            pad column 3, row 1 (1-16, 1-8), then look
  tools/mirror.py "down shift" "pad 1 1" "up shift"
  tools/mirror.py "hold seq1 0.8"             hold for 0.8 s
  tools/mirror.py "turn 2 5" "turn 1 -3"      encoder 2 five steps clockwise, ...
  tools/mirror.py "wait 0.5"
  tools/mirror.py "watch 10"                  print every input for 10 s

Buttons: play stop rec shift mute copy paste init undo random seq1-seq4
keyboard arranger arp step_chord mod lfo division back left right up down
end save load enc1-enc4.

--port NAME picks the MIDI port (default: the first with "oxi" in its name,
not the bootloader's).
"""
import argparse
import queue
import struct
import sys
import time
import zlib

BUTTONS = ["arp", "seq4", "left", "end", "keyboard", "seq3", "up", "init", "arranger", "seq2", "down", "save",
           "back", "seq1", "right", "load", "enc1", "shift", "mod", "copy", "enc2", "stop", "division", "paste",
           "enc3", "play", "lfo", "undo", "enc4", "rec", "step_chord", "random", "mute"]
LIGHTS = ["back", "config", "arranger", "arranger_state", "keyboard", "preview", "arp", "arp_hold", "shift",
          "stop", "seq1", "rec", "play", "seq3", "nudge", "sync", "seq1_sel", "seq2", "seq2_sel", "mute", "load",
          "seq4", "seq4_sel", "seq3_sel", "save", "clear", "duplicate", "paste", "copy", "undo", "random", "redo",
          "random2", "init", "x2", "end", "div2", "mod", "division", "follow", "lfo", "condense", "cvout",
          "step_chord", "expand", "16", "left", "32", "up", "48", "right", "64", "down", "unused", "play2"]
HDR = [0xF0, 0x7D, 0x4F]


def unpack7(d):
    out = []
    for i in range(0, len(d), 8):
        for j, b in enumerate(d[i + 1:i + 8]):
            out.append(b | ((d[i] >> j) & 1) << 7)
    return out


class Oxi:
    def __init__(self, want):
        import rtmidi
        self.out, self.inp = rtmidi.MidiOut(), rtmidi.MidiIn()
        self.inp.ignore_types(sysex=False, timing=True, active_sense=True)
        for m in (self.out, self.inp):
            ports = m.get_ports()
            ok = [i for i, n in enumerate(ports)
                  if (want.lower() in n.lower() if want else "oxi" in n.lower()) and "update" not in n.lower()]
            if not ok:
                sys.exit("no OXI ONE MIDI port (ports: %s)" % ", ".join(ports))
            m.open_port(ok[0])
        self.q = queue.Queue()
        self.inp.set_callback(lambda ev, _: self.q.put(ev[0]))
        self.oled = [[0] * 128 for _ in range(8)]
        self.pads = [[(0, 0, 0)] * 16 for _ in range(8)]
        self.lights = set()
        self.name = None
        self.seen = set()

    def send(self, *b):
        self.out.send_message(HDR + list(b) + [0xF7])

    def subscribe(self, full=False):
        self.send(0x20, 1) if full else self.send(0x20)

    def pump(self, seconds, on_event=None, until=None):
        end = time.time() + seconds
        last_keep = time.time()
        while time.time() < end:
            if time.time() - last_keep > 1:
                self.subscribe()
                last_keep = time.time()
            try:
                m = self.q.get(timeout=0.05)
            except queue.Empty:
                continue
            if m[:3] != HDR or len(m) < 5:
                continue
            cmd, d = m[3], m[4:-1]
            self.seen.add(cmd)
            if cmd == 0x70:
                name, _, ver = bytes(d[1:]).partition(b"\0")
                self.name = "%s %s" % (name.decode(), ver.decode())
            elif cmd == 0x71:
                self.oled[d[0]][d[1]:d[1] + 32] = unpack7(d[2:])[:32]
            elif cmd == 0x72:
                v = unpack7(d[1:])
                self.pads[d[0]] = [tuple(v[i * 3:i * 3 + 3]) for i in range(16)]
            elif cmd == 0x75:
                bits = int.from_bytes(bytes(unpack7(d)), "little")
                self.lights = {n for i, n in enumerate(LIGHTS) if bits >> i & 1}
            elif cmd == 0x73 and on_event:
                on_event(d)
            elif cmd == 0x74 and until and until():
                return

    def remote(self, kind, a, b, v):
        self.send(0x10, kind, a, b, v)

    def text(self):
        rows = []
        for y in range(0, 64, 2):
            line = ""
            for x in range(128):
                top = self.oled[y // 8][x] >> (y % 8) & 1
                bot = self.oled[(y + 1) // 8][x] >> ((y + 1) % 8) & 1
                line += " ▀▄█"[top | bot << 1]
            rows.append(line.rstrip())
        return "\n".join(rows)

    def pad_text(self):
        out = []
        for row in self.pads:
            out.append(" ".join("%02x%02x%02x" % c if any(c) else "  ··  " for c in row))
        return "\n".join(out)

    def png(self, path):
        s, ps, gap = 3, 24, 12   # OLED pixel, pad size, gap
        w, h = 128 * s + gap + 16 * ps, 64 * s
        px = [[(10, 10, 10)] * w for _ in range(h)]
        for y in range(64):
            for x in range(128):
                if self.oled[y // 8][x] >> (y % 8) & 1:
                    for dy in range(s):
                        for dx in range(s):
                            px[y * s + dy][x * s + dx] = (120, 200, 255)
        for py in range(8):
            for x in range(16):
                r, g, b = (min(255, c * 255 // 76) for c in self.pads[py][x])
                c = (r, g, b) if (r or g or b) else (34, 34, 34)
                for dy in range(2, ps - 2):
                    for dx in range(2, ps - 2):
                        px[py * ps + dy][128 * s + gap + x * ps + dx] = c
        raw = b"".join(b"\0" + bytes(v for p in row for v in p) for row in px)
        def chunk(t, d):
            return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
        with open(path, "wb") as f:
            f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                    + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def button(name):
    n = name.lower()
    if n not in BUTTONS:
        sys.exit("unknown button %r (one of: %s)" % (name, " ".join(BUTTONS)))
    return BUTTONS.index(n)


def describe(d):
    kind, a, b, v, src = d
    who = "remote" if src else "panel"
    if kind == 0:
        return "%s pad %d %d %s" % (who, a + 1, b + 1, "down" if v else "up")
    if kind == 1:
        return "%s %s %s" % (who, BUTTONS[a] if a < len(BUTTONS) else a, "down" if v else "up")
    return "%s turn %d %+d" % (who, a + 1, v - 64)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("steps", nargs="+")
    args = ap.parse_args()
    oxi = Oxi(args.port)
    oxi.subscribe(full=True)
    for step in args.steps:
        w = step.split()
        cmd = w[0]
        if cmd == "press":
            b = button(w[1])
            oxi.remote(1, b, 0, 1); time.sleep(0.05); oxi.remote(1, b, 0, 0)
        elif cmd == "hold":
            b = button(w[1])
            oxi.remote(1, b, 0, 1); oxi.pump(float(w[2]) if len(w) > 2 else 1.0); oxi.remote(1, b, 0, 0)
        elif cmd in ("down", "up"):
            v = 1 if cmd == "down" else 0
            if w[1] == "pad":
                oxi.remote(0, int(w[2]) - 1, int(w[3]) - 1, v)
            else:
                oxi.remote(1, button(w[1]), 0, v)
        elif cmd == "pad":
            x, y = int(w[1]) - 1, int(w[2]) - 1
            hold = float(w[3]) if len(w) > 3 else 0.05
            oxi.remote(0, x, y, 1); oxi.pump(hold); oxi.remote(0, x, y, 0)
        elif cmd == "turn":
            oxi.remote(2, int(w[1]) - 1, 0, max(1, min(127, 64 + int(w[2]))))
        elif cmd == "wait":
            oxi.pump(float(w[1]))
        elif cmd == "watch":
            oxi.pump(float(w[1]) if len(w) > 1 else 10, on_event=lambda d: print(describe(d), flush=True))
        elif cmd == "screen":
            oxi.subscribe(full=True)
            oxi.pump(0.6)
            if 0x71 not in oxi.seen:
                sys.exit("no picture from the OXI ONE: is the firmware built with the mirror?")
            print(oxi.name or "")
            print(oxi.text())
            print("lit:", " ".join(sorted(oxi.lights)))
            print(oxi.pad_text())
            if len(w) > 1:
                oxi.png(w[1])
                print("wrote", w[1])
        else:
            sys.exit("unknown step %r" % step)
        oxi.pump(0.05)
    oxi.send(0x21)


if __name__ == "__main__":
    main()
