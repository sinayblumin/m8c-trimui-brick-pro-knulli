#!/bin/sh
# Installed temporarily by M8.sh as /etc/pm/sleep.d/000m8c-pro
case "$1" in
    suspend)
        pid=$(pidof m8c-pro) || exit 0
        kill -TERM $pid
        i=0
        while [ $i -lt 30 ] && pidof m8c-pro >/dev/null; do sleep 0.1; i=$((i + 1)); done
        sleep 1 # time for the M8 to finish writing to its card
        ;;
    resume)
        # The Pro can wake with its audio clock about 8 % fast, which makes sound glitch until reboot.
        # Put it back only if both registers hold exactly the known bad values.
        # Found by mauSuaza/m8c-trimui-brick-pro (MIT).
        D=/sys/class/sunxi_dump
        [ -e $D/dump ] && [ -e $D/write ] || exit 0
        reg() { echo "$1" > $D/dump; tr -d '\n' < $D/dump; }
        (
            for i in 1 2 3 4 5; do
                if [ "$(reg 0x03001060)" = 0x89002701 ] && [ "$(reg 0x03001160)" = 0xc0014396 ]; then
                    echo "0x03001060 0x89002401" > $D/write
                fi
                sleep 2
            done
        ) >/dev/null 2>&1 &
        ;;
esac
exit 0
