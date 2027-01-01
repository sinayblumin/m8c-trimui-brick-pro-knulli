#!/bin/bash
# M8 Headless display for the TrimUI Brick Pro on Knulli.
DIR="$(cd "$(dirname "$0")" && pwd)/m8c-pro"
cd "$DIR" || exit 1
[ -f log.txt ] && mv -f log.txt log-previous.txt
exec > log.txt 2>&1

VIEW=crisp AUDIO_BUFFER=512 CPU_MAX_MHZ=1008 SAVE_ON_SLEEP=yes CONNECT=auto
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

# Two ways to reach the M8. Directly over USB works on the Brick Pro and is the default. The serial way needs
# a driver (ours), and there the port appears but refuses to open ("Invalid argument"): only if asked for.
if [ "$CONNECT" = serial ] && [ ! -d /sys/bus/usb/drivers/cdc_acm ]; then
    modprobe cdc-acm 2>/dev/null || insmod "$DIR/cdc-acm.ko" || echo "USB driver not loaded"
fi
usb_devices() {
    local d
    for d in /sys/bus/usb/devices/*; do
        [ -f "$d/idVendor" ] && echo "usb ${d##*/} $(cat "$d/idVendor"):$(cat "$d/idProduct") $(cat "$d/product" 2>/dev/null)"
    done
}
serial_port() { ls /dev/ttyACM* 2>/dev/null | head -n 1; }
APP=./direct/m8c-pro
if [ "$CONNECT" = serial ]; then
    APP=./m8c-pro
    for i in 1 2 3 4 5 6; do [ -n "$(serial_port)" ] && break; sleep 0.5; done
fi
echo "--- USB at start"; usb_devices
echo "serial port: $(serial_port)"; echo "using: $APP"; echo "---"

# While asleep the Teensy loses its connection. Closing m8c first lets the M8 save its current song.
# The hook lives in Knulli's temporary system layer: a reboot removes it.
HOOK=/etc/pm/sleep.d/000m8c-pro
if [ "$SAVE_ON_SLEEP" = yes ]; then
    install -m 755 "$DIR/sleep-hook.sh" "$HOOK" || echo "could not install sleep hook"
else
    rm -f "$HOOK"
fi

# The M8 is also a sound output. If Knulli has chosen it as *the* output, sound goes back into the M8 and
# the volume buttons change the wrong device. Give the Brick's own output back, each time an M8 appears.
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/var/run}"
m8_card() {
    local c
    for c in /proc/asound/card[0-9]*; do
        case "$(cat "$c/usbid" 2>/dev/null)" in 16c0:048a|16c0:048b) echo "${c##*card}"; return;; esac
    done
}
default_sink() { LANG=C pactl info 2>/dev/null | sed -n 's/^Default Sink: //p'; }
fix_output() { # $1 = the M8's card number
    local now wanted
    now=$(default_sink)
    case "$now" in
        *sound_card"$1".*|*sound_card"$1"|*M8*|*Dirtywave*)
            wanted=$(knulli-audio get 2>/dev/null)
            echo "sound output was the M8 ($now), switching back"
            knulli-audio set "${wanted:-auto}" >/dev/null 2>&1 || knulli-audio set auto >/dev/null 2>&1
            now=$(default_sink) ;;
    esac
    echo "M8 is sound card $1, sound output: ${now:-unknown}, volume $(knulli-audio getSystemVolume 2>/dev/null)"
}
watch_output() { # $1 = m8c's process
    local card last=
    while kill -0 "$1" 2>/dev/null; do
        card=$(m8_card)
        [ -n "$card" ] && [ "$card" != "$last" ] && { sleep 1; fix_output "$card"; }
        last=$card
        sleep 2
    done
}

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
chmod +x "$APP"
"$APP" &
PID=$!
watch_output "$PID" &
WATCH=$!
wait "$PID"; RESULT=$?
# A signal interrupts "wait"; keep waiting until m8c has really gone.
while kill -0 "$PID" 2>/dev/null; do wait "$PID"; RESULT=$?; done
kill "$WATCH" 2>/dev/null
echo "m8c finished with status $RESULT"
[ "$RESULT" = 142 ] && { echo "closing took too long, ended by the timer"; RESULT=0; }
cat /proc/asound/cards
LANG=C pactl list short sinks 2>/dev/null
echo "--- USB at end"; usb_devices
dmesg | grep -iE 'usb|acm|vbus|hci' | tail -n 40; echo "---"
[ "$RESULT" = 0 ] || { dmesg | tail -20; say "m8c stopped unexpectedly (code $RESULT)."; }
sync
exit 0
