#!/bin/sh
# Permanent SONIX ZERO image: always start the player from internal rootfs.
ulimit -s 1024
export MALLOC_ARENA_MAX=1
killall sonix_player >/dev/null 2>&1
killall -9 sonix_player >/dev/null 2>&1
if [ -f /usr/bin/batd ]; then
 killall batd >/dev/null 2>&1
 killall -9 batd >/dev/null 2>&1
fi
[ -x /usr/bin/sonix_launch ] && exec /usr/bin/sonix_launch /usr/bin/sonix_player
/usr/bin/sonix_player
sleep 1
reboot
