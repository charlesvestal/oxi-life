#!/bin/sh
# Install build/oxi_life.bin on a running OXI ONE without touching it: ask the
# firmware to restart into the bootloader over USB MIDI, wait for the
# bootloader's port, upload. Also works on an OXI ONE already in update mode.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
sdk=${OXI_ONE_SDK:-$root/../oxi-one-sdk}
bin=${1:-$root/build/oxi_life.bin}

ports() { python3 -c 'import rtmidi; print("\n".join(rtmidi.MidiOut().get_ports()))'; }

if ! ports | grep -q "OXI ONE FW Update"; then
    python3 "$sdk/tools/oxi_one_debug.py" --port "Oxi Life" bootloader
    i=0
    until ports | grep -q "OXI ONE FW Update"; do
        i=$((i + 1))
        if [ $i -gt 40 ]; then
            echo "no bootloader after 10 s: hold Mute while switching the OXI ONE on" >&2
            exit 1
        fi
        sleep 0.25
    done
fi
python3 "$sdk/tools/oxi_one_upload.py" upload "$bin"
