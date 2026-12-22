#!/bin/sh
# SOLFEGGIO WINDOW on the stock TrimUI system (Brick Pro).
# Everything it writes (your blend, logs) stays in this folder. It never touches Wi-Fi or
# Bluetooth, and leaves the processor at its own speed: the sound needs very little of it.
DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$DIR" || exit 1
export LD_LIBRARY_PATH="$DIR/lib:/usr/trimui/lib:/usr/lib:$LD_LIBRARY_PATH"
export HOME="$DIR"
chmod +x ./solfeggio 2>/dev/null

# DWELL, FERRIC, SKIFF, GRAFT, RASTER or ETHER already know this pad's buttons? Borrow them.
for app in DWELL FERRIC SKIFF GRAFT RASTER ETHER; do
    if [ ! -f "$DIR/pad.cfg" ] && [ -f "$DIR/../$app/pad.cfg" ]; then
        cp "$DIR/../$app/pad.cfg" "$DIR/pad.cfg"
    fi
done

# The screen was dimmed or off and the app stopped unexpectedly? Put its light back.
light_back() { if [ -f "$DIR/.light-was" ]; then ./solfeggio --light-back; fi; }
light_back

# The Brick's own output: the stock system only opens the codec's DAC volume
# while its own player runs, so the app opens it here and puts it back when it ends.
MIX_SAVED="$DIR/.mixer-saved"
mixer_open() {
    command -v amixer >/dev/null 2>&1 || return
    v=$(amixer -c 0 sget 'DAC volume' 2>/dev/null | sed -n 's/.*Front Left: \([0-9]*\).*/\1/p')
    [ -z "$v" ] && return
    [ -f "$MIX_SAVED" ] || echo "$v" > "$MIX_SAVED"
    if [ "$v" -lt 120 ]; then amixer -c 0 sset 'DAC volume' 160 >/dev/null 2>&1; fi
}
mixer_restore() {
    [ -f "$MIX_SAVED" ] || return
    read v < "$MIX_SAVED"
    [ -n "$v" ] && amixer -c 0 sset 'DAC volume' "$v" >/dev/null 2>&1
    rm -f "$MIX_SAVED"
}
mixer_restore   # left over from a run that didn't finish? put it back first

# A note of what this system looks like, for when something needs fixing.
{
    echo "=== SOLFEGGIO WINDOW launch $(date)"
    uname -a
    echo "--- sound cards"; cat /proc/asound/cards
    echo "--- SDL"; ls -l /usr/lib/libSDL2* /usr/trimui/lib/libSDL2* 2>&1
    echo "--- input"; cat /proc/bus/input/devices 2>/dev/null | grep -E "^N:|^H:"
    echo "--- backlight"; ls /sys/class/backlight /dev/disp 2>&1
    echo "--- output routing"; amixer -c 0 contents 2>&1 | head -150
} > launch-log.txt 2>&1

trap 'light_back; mixer_restore; sync; exit' INT TERM HUP

mixer_open
{ echo "--- the built-in output"; amixer -c 0 sget 'DAC volume' 2>&1 | tail -2; amixer -c 0 sget Headphone 2>&1 | tail -1; } >> launch-log.txt 2>&1
./solfeggio >> launch-log.txt 2>&1
code=$?
light_back
mixer_restore
echo "=== exit $code" >> launch-log.txt
sync
