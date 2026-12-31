#!/bin/sh
# KNULLIK Brick Pro fixes 1.0
# Knulli runs this file at the very start of every boot (S00bootcustom), before
# anything it changes is used. It edits the copy of the system held in memory:
# delete this file and restart, and everything is back to how it was.
# Each fix checks first and does nothing if the system no longer needs it.

[ "$1" = "start" ] || exit 0
R="${BRICKFIX_ROOT:-}"
LOG="$R/var/run/brickpro-fix.log"
mkdir -p "$R/var/run"
: > "$LOG"
say() { echo "$*" >> "$LOG"; }

BOARD=$(tr -d ' \r\n' < "$R/boot/boot/knulli.board" 2>/dev/null)
if [ "$BOARD" != "trimui-brick-pro" ]; then
    say "skipped: this is '$BOARD', not a Brick Pro"
    exit 0
fi

# 1. Games and ports close with "Unknown error 255".
# The launcher looks games up by "name", but the game list now uses "id".
CC=$(ls "$R"/usr/lib/python3*/site-packages/configgen/controllersConfig.py 2>/dev/null | head -n 1)
if [ -z "$CC" ]; then
    say "launcher: file not found, nothing changed"
elif ! grep -q -e 'nodesystem\.get("name")\.split' -e 'nodegame\.get("name") in game' "$CC"; then
    say "launcher: already fixed in this version"
else
    TMP="$CC.brickfix"
    sed -e 's/nodesystem\.get("name")\.split/(nodesystem.get("id") or nodesystem.get("name") or "").split/' \
        -e '/nodegame\.get("id")/!s/nodegame\.get("name")/(nodegame.get("id") or nodegame.get("name") or "default")/g' \
        "$CC" > "$TMP"
    if [ -s "$TMP" ] && ! grep -q -e 'nodesystem\.get("name")\.split' -e 'nodegame\.get("name") in game' "$TMP"; then
        cat "$TMP" > "$CC" && say "launcher: fixed"
    else
        say "launcher: could not be fixed, left as it was"
    fi
    rm -f "$TMP"
fi

# 2. The Brick can't be reached as KNULLI.local on the network.
# This kernel only lets members of these two groups open network connections.
G="$R/etc/group"
if [ -f "$G" ] && grep -q '^avahi:' "$G"; then
    N=0
    grep -q '^inet:' "$G" || { echo 'inet:x:3003:root,avahi' >> "$G"; N=1; }
    grep -q '^net_raw:' "$G" || { echo 'net_raw:x:3004:root,avahi' >> "$G"; N=1; }
    [ $N = 1 ] && say "network name: fixed" || say "network name: already fixed in this version"
fi

# 3. USB drives are never opened: the helper was renamed, but its caller was not.
if [ -x "$R/usr/bin/knulli-mount" ] && [ ! -e "$R/usr/bin/batocera-mount" ]; then
    ln -s knulli-mount "$R/usr/bin/batocera-mount" && say "usb drives: fixed"
else
    say "usb drives: already fixed in this version"
fi

# 4. A new card starts in Korean, with Korean time zone, keyboard and Wi-Fi region.
# Without this step Knulli uses its own defaults. Settings already saved stay.
K="$R/etc/init.d/S30kr-defaults"
if [ -f "$K" ]; then
    printf '#!/bin/sh\nexit 0\n' > "$K" && say "korean defaults: off"
fi
exit 0
