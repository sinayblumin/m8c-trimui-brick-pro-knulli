#!/bin/bash
# Runs M8.sh and the sleep hook with every Knulli path redirected into new temporary folders.
# Deletes nothing and refuses to run if a real system path is left in the scripts.
HERE="$(cd "$(dirname "$0")/../.." && pwd)"; BASE=$(mktemp -d "${1:-${TMPDIR:-/tmp}}/launcher.XXXXXX") || exit 1; F=0; N=0; ORIG=$PATH
ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; F=1; fi; }
setup() {
  N=$((N + 1)); T="$BASE/$N"; mkdir -p "$T"/{bin,hooks,tmp,dump,bus,usbdev/1-1,asound,board,cpu/policy0} || exit 1
  echo 2000000 > "$T/cpu/policy0/scaling_max_freq"; echo M8 > "$T/asound/cards"; echo 16c0 > "$T/usbdev/1-1/idVendor"; echo 048a > "$T/usbdev/1-1/idProduct"; : > "$T/ttyACM0"; : > "$T/tty"; cp -R "$HERE/roms/ports" "$T/ports"
  sed -e "s#/etc/pm/sleep.d#$T/hooks#; s#/sys/devices/system/cpu/cpufreq#$T/cpu#; s#/sys/bus/usb/drivers#$T/bus#; s#/sys/bus/usb/devices#$T/usbdev#; s#/dev/ttyACM#$T/ttyACM#; s#/dev/tty0#$T/tty#g; s#/proc/asound#$T/asound#; s#/boot/boot#$T/board#; s#/tmp/m8c-pro.conf#$T/tmp/c#g; s#^    sleep 6#    :#" "$HERE/roms/ports/M8.sh" > "$T/ports/M8.sh"
  sed -e "s#/sys/class/sunxi_dump#$T/dump#" "$HERE/roms/ports/m8c-pro/sleep-hook.sh" > "$T/ports/m8c-pro/sleep-hook.sh"
  if grep -hvE '^ *#' "$T/ports/M8.sh" "$T/ports/m8c-pro/sleep-hook.sh" | sed "s#$T#SANDBOX#g" | grep -E '(^|[^A-Za-z0-9_])/(etc|sys|proc|boot|tmp|dev)/' | grep -v /dev/null; then echo "unredirected path, stopping"; exit 1; fi
  mkdir -p "$T"/asound/card{0,1}; echo 16c0:048a > "$T/asound/card1/usbid"; echo ${SINK:-out.sound_card0.playback.0.0} > "$T/sink"; echo 0 > "$T/sets"
  printf '#!/bin/sh\necho "Default Sink: $(cat %s/sink)"\n' "$T" > "$T/bin/pactl"
  printf '#!/bin/sh\ncase $1 in get) echo "$DEVICE";; set) echo "$2" >> %s/sets; [ "$2" = gone ] && exit 1; echo out.sound_card0.playback.0.0 > %s/sink;; *) echo 80;; esac\n' "$T" "$T" > "$T/bin/knulli-audio"
  printf '#!/bin/sh\nexit 1\n' > "$T/bin/modprobe"; printf '#!/bin/sh\necho "$1" > %s/insmod\nexit ${INSMOD:-0}\n' "$T" > "$T/bin/insmod"; printf '#!/bin/sh\n:\n' | tee "$T/bin/dmesg" > "$T/bin/sync"
  cat > "$T/ports/m8c-pro/m8c-pro" <<X
#!/bin/bash
env > $T/env; cat $T/cpu/policy0/scaling_max_freq > $T/during
echo "\$0" > $T/which
trap 'echo term > $T/term; exit 0' TERM
if [ -n "\$HOLD" ]; then echo \$\$ > $T/pid; for i in \$(seq 200); do sleep 0.05; done; fi
exit \${CODE:-0}
X
  cp "$T/ports/m8c-pro/m8c-pro" "$T/ports/m8c-pro/direct/m8c-pro"
  printf '#!/bin/sh\np=$(cat %s/pid 2>/dev/null) && kill -0 $p 2>/dev/null && echo $p\n' "$T" > "$T/bin/pidof"; chmod +x "$T"/bin/*; PATH="$T/bin:$ORIG"; }
started() { for i in $(seq 50); do [ -s "$T/pid" ] && return; sleep 0.1; done; }
freq() { cat "$T/cpu/policy0/scaling_max_freq"; }
C=ports/m8c-pro
setup; printf 'BIND_A=play\r\nVIEW=full\r\n' >> "$T/$C/settings.conf"; bash "$T/ports/M8.sh"
ok "settings reach m8c, Windows line endings ok" 'grep -qx BIND_A=play "$T/env" && grep -qx VIEW=full "$T/env" && grep -qx BIND_X=option+edit "$T/env"'
ok "audio latency set" 'grep -qx PIPEWIRE_LATENCY=512/48000 "$T/env"'; ok "cpu limited, then restored" '[ $(cat "$T/during") = 1008000 ] && [ $(freq) = 2000000 ]'; ok "sleep hook installed" '[ -x "$T/hooks/000m8c-pro" ]'
setup; printf 'CPU_MAX_MHZ=off\nSAVE_ON_SLEEP=no\n' >> "$T/$C/settings.conf"; bash "$T/ports/M8.sh"; ok "cpu limit off" '[ $(cat "$T/during") = 2000000 ]'; ok "sleep hook off" '[ ! -e "$T/hooks/000m8c-pro" ]'
setup; mv "$T/$C/settings.conf" "$T/$C/other"; bash "$T/ports/M8.sh"; ok "works without settings file" 'grep -qx VIEW=crisp "$T/env"'
setup; mkdir "$T/bus/cdc_acm"; echo CONNECT=serial >> "$T/$C/settings.conf"; bash "$T/ports/M8.sh"; ok "driver not loaded twice" '[ ! -e "$T/insmod" ]'
setup; bash "$T/ports/M8.sh"; ok "serial port present: direct version still used, driver left alone" 'grep -qx ./direct/m8c-pro "$T/which" && [ ! -e "$T/insmod" ]'
setup; mv "$T/ttyACM0" "$T/gone"; bash "$T/ports/M8.sh"; ok "no serial port: direct version used, M8 logged" 'grep -qx ./direct/m8c-pro "$T/which" && grep -q "usb 1-1 16c0:048a" "$T/$C/log.txt"'
setup; echo CONNECT=serial >> "$T/$C/settings.conf"; bash "$T/ports/M8.sh"; ok "serial asked for: driver loaded" 'grep -q cdc-acm.ko "$T/insmod" && grep -qx ./m8c-pro "$T/which"'
setup; echo CONNECT=direct >> "$T/$C/settings.conf"; bash "$T/ports/M8.sh"; ok "direct can be forced, driver left alone" 'grep -qx ./direct/m8c-pro "$T/which" && [ ! -e "$T/insmod" ]'
setup; mv "$T/ttyACM0" "$T/gone"; echo CONNECT=serial >> "$T/$C/settings.conf"; bash "$T/ports/M8.sh"; ok "serial can be forced" 'grep -qx ./m8c-pro "$T/which"'
setup; CODE=7 bash "$T/ports/M8.sh"; ok "crash reported, cpu restored" 'grep -q "finished with status 7" "$T/$C/log.txt" && [ $(freq) = 2000000 ]'
setup
HOLD=1 bash "$T/ports/M8.sh" & L=$!
started
sh "$T/hooks/000m8c-pro" suspend; wait $L; ok "sleep closes m8c cleanly, cpu restored" '[ -e "$T/term" ] && [ $(freq) = 2000000 ] && grep -q "status 0" "$T/$C/log.txt"'
setup
HOLD=1 bash "$T/ports/M8.sh" & L=$!
started; kill -TERM $L; wait $L; ok "stopping the launcher stops m8c" '[ -e "$T/term" ] && [ $(freq) = 2000000 ]'
hold() { HOLD=1 bash "$T/ports/M8.sh" & L=$!; started; sleep ${1:-2.5}; kill -TERM $L; wait $L; }
SINK=out.usb.sound_card1.playback.0.0; setup; hold; ok "sound output moved from the M8 back to the Brick" 'grep -q sound_card0 "$T/sink" && grep -qx auto "$T/sets"'
setup; DEVICE=gone hold; ok "chosen output missing: automatic one used" 'grep -q sound_card0 "$T/sink" && grep -qx gone "$T/sets" && grep -qx auto "$T/sets"'
SINK=bluez_output.headphones; setup; hold; ok "other outputs left alone" '[ "$(cat "$T/sets")" = 0 ] && grep -q "sound output: bluez_output.headphones" "$T/$C/log.txt"'
SINK=out.usb.sound_card1.playback.0.0; setup; mv "$T/asound/card1" "$T/later"; (sleep 1.5; mv "$T/later" "$T/asound/card1") & hold 5; ok "M8 plugged in later is handled too" 'grep -qx auto "$T/sets"'
setup; printf '#!/bin/bash\nkill -ALRM $$\nsleep 5\n' > "$T/$C/direct/m8c-pro"; bash "$T/ports/M8.sh"; ok "stuck exit ended by timer, no error shown" 'grep -q "ended by the timer" "$T/$C/log.txt" && ! grep -q ERROR "$T/$C/log.txt"'
exit $F
