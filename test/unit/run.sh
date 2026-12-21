#!/bin/sh
# SPDX-License-Identifier: MIT
# test/unit/run.sh OUT [IMAGE] -- Game Lobby's own parts on this computer
# (test/unit/unit.c): the lobby's pages, Play's plan and the player's name,
# and with IMAGE (a card image with no /FujiNet on it) the kit's app keys,
# LOBBY.SAV and the clients on it, then listed back through the cart's file
# system (tools/cardcat.sh). test/run.sh runs it as lobby-unit, on FAT32,
# FAT16 and exFAT, and fscks the cards after.
set -e
kit=$(cd "$(dirname "$0")/../.." && pwd)
out=${1:?usage: test/unit/run.sh OUT [IMAGE]}
img=${2:-}
mkdir -p "$out"
sd=$kit/sdk/firmware/revc
if [ ! -x "$out/unit" ] || [ -n "$(find "$kit/src" "$kit/test/unit" "$sd/sdplayer" -newer "$out/unit" 2>/dev/null)" ]; then
    ${CC:-cc} -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined \
        -I"$kit/src" -I"$sd/sdk" -I"$sd/sdplayer" \
        "$kit/test/unit/unit.c" "$kit/src/lobby.c" "$kit/src/play.c" "$kit/src/store.c" "$sd/sdplayer/fsro.c" \
        -o "$out/unit"
fi
"$out/unit" $img
[ -n "$img" ] || exit 0
"$kit/tools/cardcat.sh" "$img" /FujiNet/Settings >"$out/keys.txt"
want='           8  00010100.key
          39  00010110.key'
if [ "$(cat "$out/keys.txt")" != "$want" ]; then
    echo "  FAIL: /FujiNet/Settings on the card isn't what was written:"; sed 's/^/    /' "$out/keys.txt"; exit 1
fi
"$kit/tools/cardcat.sh" "$img" /FujiNet/Settings/00010100.key | grep -qx PARROTTE ||
    { echo "  FAIL: the name key isn't PARROTTE"; exit 1; }
"$kit/tools/cardcat.sh" "$img" /PLUGINS | grep -q '^ *1024  LOBBY.SAV$' ||
    { echo "  FAIL: no 1024-byte LOBBY.SAV in /PLUGINS"; exit 1; }
"$kit/tools/cardcat.sh" "$img" /FujiNet/ColecoVision | grep -q '^ *40960  fujiblst.col$' ||
    { echo "  FAIL: no fujiblst.col in /FujiNet/ColecoVision"; exit 1; }
echo "  the card: the 2 keys (the name PARROTTE), LOBBY.SAV and the clients, as written"
