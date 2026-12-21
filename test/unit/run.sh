#!/bin/sh
# SPDX-License-Identifier: MIT
# test/unit/run.sh OUT [IMAGE] -- Game Lobby's own parts on this computer
# (test/unit/unit.c): the lobby's pages and Play's plan, and with IMAGE (a
# card image with no /FujiNet on it) the app keys written to it, then listed
# back through the cart's file system (tools/cardcat.sh). test/run.sh runs it
# as lobby-unit, on FAT32, FAT16 and exFAT, and fscks the cards after.
set -e
kit=$(cd "$(dirname "$0")/../.." && pwd)
out=${1:?usage: test/unit/run.sh OUT [IMAGE]}
img=${2:-}
mkdir -p "$out"
sd=$kit/sdk/firmware/revc
if [ ! -x "$out/unit" ] || [ -n "$(find "$kit/src" "$kit/test/unit" "$sd/sdplayer" -newer "$out/unit" 2>/dev/null)" ]; then
    ${CC:-cc} -std=c11 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=undefined \
        -I"$kit/src" -I"$sd/sdk" -I"$sd/sdplayer" \
        "$kit/test/unit/unit.c" "$kit/src/lobby.c" "$kit/src/play.c" "$kit/src/appkey.c" "$sd/sdplayer/fsro.c" \
        -o "$out/unit"
fi
"$out/unit" $img
[ -n "$img" ] || exit 0
"$kit/tools/cardcat.sh" "$img" /FujiNet/Settings >"$out/keys.txt"
want='          10  00010100.key
           9  00010110.key
          39  00010111.key
          64  00010112.key'
if [ "$(cat "$out/keys.txt")" != "$want" ]; then
    echo "  FAIL: /FujiNet/Settings on the card isn't what was written:"; sed 's/^/    /' "$out/keys.txt"; exit 1
fi
"$kit/tools/cardcat.sh" "$img" /FujiNet/Settings/00010100.key | grep -qx PARROTTEST ||
    { echo "  FAIL: the name key isn't PARROTTEST"; exit 1; }
echo "  /FujiNet/Settings: the 4 keys at their sizes, the name PARROTTEST, and no .new"
