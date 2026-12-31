#!/bin/bash
# M8 Headless display for the TrimUI Brick Pro on Knulli.
DIR="$(cd "$(dirname "$0")" && pwd)/m8c-pro"
cd "$DIR" || exit 1
[ -f log.txt ] && mv -f log.txt log-previous.txt
exec > log.txt 2>&1

VIEW=crisp AUDIO_BUFFER=512 CPU_MAX_MHZ=1008 SAVE_ON_SLEEP=yes
set -a
if [ -f settings.conf ]; then tr -d '\r' < settings.conf > /tmp/m8c-pro.conf && . /tmp/m8c-pro.conf; fi
set +a
export VIEW AUDIO_BUFFER

echo "m8c Brick Pro $(cat VERSION)  $(date)"
uname -a
cat /boot/boot/knulli.board 2>/dev/null; echo
cat /proc/asound/cards

say() { # message on screen and in the log
    echo "ERROR: $*"
    printf '\033c\n\n  %s\n\n  Details: roms/ports/m8c-pro/log.txt\n' "$*" > /dev/tty0 2>/dev/null
    sleep 6
}

# Knulli's Brick Pro kernel has no USB serial driver, so load ours.
if [ ! -d /sys/bus/usb/drivers/cdc_acm ]; then
    modprobe cdc-acm 2>/dev/null || insmod "$DIR/cdc-acm.ko" || {
        dmesg | tail -5
        say "The USB driver does not fit this Knulli version ($(uname -r))."
        exit 1
    }
fi

# While asleep the Teensy loses its connection. Closing m8c first lets the M8 save its current song.
# The hook lives in Knulli's temporary system layer: a reboot removes it.
HOOK=/etc/pm/sleep.d/000m8c-pro
if [ "$SAVE_ON_SLEEP" = yes ]; then
    install -m 755 "$DIR/sleep-hook.sh" "$HOOK" || echo "could not install sleep hook"
else
    rm -f "$HOOK"
fi

LIMITS=()
restore() {
    local item
    for item in "${LIMITS[@]}"; do echo "${item#*=}" > "${item%%=*}"; done
    printf '\033c' > /dev/tty0 2>/dev/null
}
trap restore EXIT
trap 'kill -TERM "$PID" 2>/dev/null' TERM INT HUP
if [[ "$CPU_MAX_MHZ" =~ ^[0-9]+$ ]]; then
    for f in /sys/devices/system/cpu/cpufreq/policy*/scaling_max_freq; do
        [ -w "$f" ] || continue
        now=$(cat "$f")
        [ $((CPU_MAX_MHZ * 1000)) -lt "$now" ] || continue
        LIMITS+=("$f=$now")
        echo $((CPU_MAX_MHZ * 1000)) > "$f"
    done
fi

export XDG_DATA_HOME="$DIR/data" XDG_CONFIG_HOME="$DIR/data"
export SDL_VIDEO_DRIVER=offscreen SDL_AUDIO_DRIVER=alsa
export PIPEWIRE_LATENCY="$AUDIO_BUFFER/48000"
export LD_LIBRARY_PATH="$DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
mkdir -p "$DIR/data"
chmod +x ./m8c-pro
./m8c-pro &
PID=$!
wait "$PID"; RESULT=$?
# A signal interrupts "wait"; keep waiting until m8c has really gone.
while kill -0 "$PID" 2>/dev/null; do wait "$PID"; RESULT=$?; done
echo "m8c finished with status $RESULT"
[ "$RESULT" = 0 ] || { dmesg | tail -20; say "m8c stopped unexpectedly (code $RESULT)."; }
sync
exit 0
