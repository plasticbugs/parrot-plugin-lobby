#!/bin/sh
# sim/test.sh [NAME...] -- the simulator, checked headless: the kit's
# examples and the template's plugin, each built with sim/run.sh and run
# with --headless and a script of inputs, as test/run.sh runs them on the
# models alone. No window opens and nothing plays.
#
# For each: the log must say what test/run.sh's does; the picture must be a
# 256x192 screenshot; and where test/run.sh has run first (its pictures in
# $TMPDIR/parrotcart-test), the simulator's picture and log must be the
# same as its. Beyond that, what only the simulator does: the Sound
# example's scale, in tune in the WAV; the SD card as a folder, the save
# landing in it as a file; a file opened with --open.
#
#   sim/test.sh                 everything
#   sim/test.sh sound sd-card   just those
#
# The names: hello screen sound usb-gamepad usb-keyboard-mouse usb-midi-out
# sd-card open-file frames samples two-controllers psram lua clash-ok vdp
# usb midi-timed font timers leave vendor, and Game Lobby's lobby,
# lobby-list, lobby-usb and lobby-play. Pictures and logs: build-sim/test/.
set -e
# (on Windows, in Git Bash or MSYS2: C:/... paths throughout, and the shell
# told not to turn the card's "/NOTES/..." into a path on this computer)
kit=$(cd "$(dirname "$0")/.." && { pwd -W 2>/dev/null || pwd; })
export MSYS_NO_PATHCONV=1 MSYS2_ARG_CONV_EXCL='*'
out=$kit/build-sim/test
host=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
export SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy  # (the simulator insists, headless, anyway)
py=
for p in python3 python; do "$p" -c 'import sys' >/dev/null 2>&1 && { py=$p; break; }; done
[ -n "$py" ] || { echo "sim/test.sh: needs Python 3"; exit 2; }
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) windows=1 ;; *) windows=0 ;; esac
status=0
ONLY="$*"
wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
fail() { echo "  FAIL: $*"; status=1; }
compared=0

# run NAME DIR [simulator options] -- the plugin in DIR, headless; o= its
# output, $out/NAME. A run clears that folder only if a run made it (it holds
# .sim-test, or run.txt from an older sim/test.sh), so a card folder with the
# test's name is left alone and the test fails. CLASH_OK=1 allows one
# failure, as test/run.sh's PC_CLASH_OK: three colours in an 8-pixel run,
# for a game drawn in lines that cross. Every other failure still counts.
run() {
    run_sim "$@"
    CLASH_OK=
}
run_sim() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    echo "$name"
    skip=
    if [ -e "$o" ] && [ ! -f "$o/.sim-test" ] && [ ! -f "$o/run.txt" ] && [ -n "$(ls -A "$o" 2>/dev/null)" ]; then
        fail "$o isn't a test's output, so it stays: give the test or that folder another name"
        skip=1; return 0
    fi
    rm -rf "$o"; mkdir -p "$o"; : > "$o/.sim-test"
    [ -d "$dir" ] || { echo "  (not here: $dir)"; skip=1; return 0; }
    code=0
    "$kit/sim/run.sh" "$dir" --headless --out "$o" "$@" >"$o/run.txt" 2>&1 || code=$?
    if [ $code != 0 ] && [ -n "${CLASH_OK:-}" ] && "$kit/test/clash-only.sh" "$o/run.txt" $code; then
        code=0
        sed -i.bak 's/ -- FAILED$//' "$o/run.txt"; rm -f "$o/run.txt.bak"
        echo "  (CLASH_OK: colour clash allowed, $(grep -c 'colour clash\|three colours' "$o/run.txt") lines about it in $o/run.txt)"
    fi
    if [ $code != 0 ]; then
        fail "the simulator stopped with an error:"; grep -v 'colour clash' "$o/run.txt" | sed 's/^/    /' | tail -15
    fi
    # (warnings fail the check, as in test/run.sh; not MSVC's, about code written for GCC)
    if grep -q 'compiler warnings' "$o/run.txt"; then
        if [ $windows = 1 ]; then grep 'compiler warnings' "$o/run.txt"; else fail "$(grep 'compiler warnings' "$o/run.txt")"; fi
    fi
    grep '^  [0-9]* ms' "$o/run.txt" || true
    [ -f "$o/screen.png" ] && { "$py" -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || fail "screen.png isn't a 256x192 screenshot"; }
    same_as "$name"
}

# midi_log FILE LINE... -- what --midi-log wrote: these lines, no others
midi_log() {
    [ -z "$skip" ] || return 0
    f=$1; shift
    printf '%s\n' "$@" > "$f.want"
    cmp -s "$f" "$f.want" || { fail "$f isn't what the plugin should have sent:"; diff "$f.want" "$f" | head -8 | sed 's/^/    /'; }
}

# same_as NAME [picture] -- the last run's picture and log against test/run.sh's
# NAME, if it has run (the picture only: a card folder isn't macOS's image, so
# its sector reads, and the log's times, differ)
same_as() {
    [ -z "$skip" ] && [ -f "$host/$1/screen.png" ] || return 0
    compared=$((compared + 1))
    if "$py" -I "$kit/tools/png256.py" same "$o/screen.png" "$host/$1/screen.png" >"$o/same.txt" 2>&1; then
        echo "  test/host: the same picture"
    else fail "the picture isn't test/host's $1: $(cat "$o/same.txt")"; fi
    if [ "$2" != picture ] && [ -f "$host/$1/log.txt" ] && ! cmp -s "$o/log.txt" "$host/$1/log.txt"; then
        fail "the log isn't test/host's $1:"; diff "$host/$1/log.txt" "$o/log.txt" | head -8 | sed 's/^/    /'
    fi
}

# expect PATTERN... -- in the last run's log (grep -E); one that starts
# with ! must not be in it
expect() {
    [ -z "$skip" ] || return 0
    for want in "$@"; do
        case $want in
        !*) ! grep -Eq -- "${want#!}" "$o/log.txt" || fail "$o/log.txt has: ${want#!}" ;;
        *) grep -Eq -- "$want" "$o/log.txt" || fail "nothing in $o/log.txt matches: $want" ;;
        esac
    done
}

# save_check FILE MAGIC RUNS -- a save file a plugin wrote in a card folder:
# 512 bytes, starting with MAGIC, a run count at byte 8 (as test/run.sh's
# card_check reads it on a card image)
save_check() {
    got=$("$py" -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$1" "$2" 2>&1) || true
    if [ "$got" = "512 $2 $3" ]; then echo "  the folder: $(basename "$1") is 512 bytes, run $3"
    else fail "$1: $got (wanted run $3)"; fi
}

# lua_save_check FILE [TEXT] -- a save a Lua script wrote with file.save()
# in a card folder (tools/lua-save.py reads it), holding TEXT if given;
# lua_no_file FILE -- no such file
lua_save_check() {
    [ -z "$skip" ] || return 0
    if got=$("$py" -I "$kit/tools/lua-save.py" "$1" ${2+"$2"}); then echo "  the folder: $(basename "$1") is $got"
    else fail "$1: $got"; fi
}
lua_no_file() {
    [ -z "$skip" ] || return 0
    if [ -e "$1" ]; then fail "$1 is there"; else echo "  the folder: no $(basename "$1")"; fi
}

# a card, as a folder: test/run.sh's tree
tree() {
    rm -rf "$1"
    mkdir -p "$1/NOTES" "$1/PLUGINS"
    printf 'Hello from the card.\nThis is the first file.\n' > "$1/A first file.txt"
    i=1; : > "$1/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$1/NOTES/Long story.txt"; i=$((i + 1)); done
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). With expect,
# add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C'). A
# pattern that starts with ! must not show ('!psg.* F0').
# No adapter on the hub: the Wi-Fi page (the same picture and log as test/run.sh's)
if wanted lobby; then
    run lobby "$kit/src" --ms 4000 --script "500:joy=up+fire 900:joy= 1200:key=# 1500:key= 2000:joy=fire2 2300:joy= 3800:snap=noadapter"
    expect 'note "Game Lobby: no Wi-Fi adapter"' 'back to the menu'
fi
# Online, through the Wi-Fi adapter's model (test/wifi), with test/lobby's
# stand-in lobby: the list from the controller, then from a USB pad and
# keyboard. The pictures are test/run.sh's lobby-list and lobby-usb (the logs'
# times differ, as the fetches take real time). Not on Windows: the model
# talks over a Unix socket.
lobby_net() {
    lname=$1; shift
    lextra=
    while [ $# -gt 0 ] && [ "$1" != -- ]; do lextra="$lextra $1"; shift; done
    [ $# -gt 0 ] && shift
    if [ $windows = 1 ]; then echo "$lname"; echo "  (skipped on Windows: the Wi-Fi adapter's model needs a Unix socket)"; skip=1; return 0; fi
    model=$("$kit/test/wifi/build.sh" "$out/wifi-model/parrotwifi-model" 2>/dev/null) || { echo "$lname"; fail "test/wifi/build.sh didn't build the adapter's model"; return 0; }
    "$py" -I "$kit/test/lobby/fake.py" creds "$out/lobby.creds" ParrotNet parrot123
    rm -f "$out/lobby.sock" "$out/$lname-port" "$out/$lname-lobby.log" "$out/$lname-model.log"
    # shellcheck disable=SC2086
    "$py" -I "$kit/test/lobby/fake.py" serve "$kit/test/lobby/rooms.json" "$out/$lname-port" --log "$out/$lname-lobby.log" $lextra &
    lpid=$!
    i=0; while [ ! -s "$out/$lname-port" ] && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.1; done
    "$model" --socket "$out/lobby.sock" --join-ms 30 --creds "$out/lobby.creds" --log "$out/$lname-model.log" \
        --map "https://lobby.fujinet.online/=http://127.0.0.1:$(cat "$out/$lname-port")/" >/dev/null 2>&1 &
    mpid=$!
    i=0; while [ ! -S "$out/lobby.sock" ] && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.05; done
    PC_NET=$out/lobby.sock PC_REALTIME=1 run "$lname" "$kit/src" "$@"
    kill "$mpid" "$lpid" 2>/dev/null || true
    wait "$mpid" "$lpid" 2>/dev/null || true
    rm -f "$out/lobby.sock"
    if [ -z "$skip" ] && grep -qv '^GET ' "$out/$lname-lobby.log"; then fail "the lobby was sent more than GETs"; fi
}
if wanted lobby-list; then
    lobby_net lobby-sim-list -- --ms 7000 --script "1500:snap=list 1600:joy=down 1700:joy= 1800:joy=down 1900:joy= 2000:joy=fire 2100:joy= 2600:snap=room 2700:joy=fire 2800:joy= 3200:snap=play 3300:joy=fire2 3400:joy= 3500:joy=right 3600:joy= 4500:snap=page2 4600:joy=left 4700:joy= 5500:key=# 5600:key= 6500:snap=refresh"
    expect 'note "Game Lobby: 15 rooms"' 'its bottom line "Game Lobby: 12\+ rooms"'
    same_as lobby-list picture
fi
if wanted lobby-usb; then
    lobby_net lobby-sim-usb -- --ms 7500 --script "1000:pad= 1500:pad=down 1600:pad= 1700:pad=down 1800:pad= 1900:pad=south 2000:pad= 2500:snap=usbroom 2600:pad=east 2700:pad= 2800:keydown=4F 2850:keyup=4F 3800:snap=usbpage2 3900:keydown=52 3950:keyup=52 4900:snap=usbup 5000:keydown=28 5050:keyup=28 5500:snap=usbroom2 5600:keydown=15 5650:keyup=15 6400:keydown=29 6450:keyup=29 6600:pad=west 6700:pad= 7300:snap=usbend"
    expect 'usb: the port is a host' 'note "Game Lobby: 15 rooms"' 'its bottom line "Game Lobby: 12\+ rooms"'
    same_as lobby-usb picture
fi
# Play on a card folder, with a TNFS server (test/wifi/tnfsserv.py) holding
# the rooms' clients: the name typed (PARROTTEST: 8 at most, so PARROTTE),
# the client fetched into the folder's /FujiNet/ColecoVision, the app keys
# in /FujiNet/Settings, and the menu asked to start it (test/run.sh's
# lobby-play, its first run)
if wanted lobby-play; then
    if [ $windows = 1 ]; then echo "lobby-sim-play"; echo "  (skipped on Windows: the Wi-Fi adapter's model needs a Unix socket)"
    else
        card=$out/lobby-play-card; tree "$card"
        tnfs=$out/lobby-play-tnfs; rm -rf "$tnfs" "$out/lobby-play-tnfs-port"
        "$py" -I "$kit/test/lobby/fake.py" clients "$tnfs"
        "$py" -I "$kit/test/wifi/tnfsserv.py" "$tnfs" "$out/lobby-play-tnfs-port" &
        tpid=$!
        i=0; while [ ! -s "$out/lobby-play-tnfs-port" ] && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.1; done
        lobby_net lobby-sim-play --tnfs "tnfs://127.0.0.1:$(cat "$out/lobby-play-tnfs-port")/" -- --card "$card" --ms 9000 \
            --script "1500:joy=down 1600:joy= 1700:joy=down 1800:joy= 2100:joy=fire 2200:joy= 2700:snap=playroom 2800:joy=fire 2900:joy= 3800:snap=askname 3900:type=parrottest 5000:snap=named 5100:keydown=28 5150:keyup=28"
        kill "$tpid" 2>/dev/null || true; wait "$tpid" 2>/dev/null || true
        expect 'cvk_menu_start\("/FujiNet/ColecoVision/tankduel.col"\): the console goes back to the menu'
        if [ -z "$skip" ]; then
            cmp -s "$card/FujiNet/ColecoVision/tankduel.col" "$tnfs/tankduel/coleco/tankduel.col" &&
                echo "  the folder: FujiNet/ColecoVision/tankduel.col, as the TNFS server's" || fail "the folder's tankduel.col isn't the TNFS server's"
            [ "$(cat "$card/FujiNet/Settings/00010100.key" 2>/dev/null)" = PARROTTE ] &&
                echo "  the folder: FujiNet/Settings/00010100.key is PARROTTE" || fail "the folder's name key isn't PARROTTE"
            [ "$(cat "$card/FujiNet/Settings/00010107.key" 2>/dev/null)" = "tcp://games.test:9100/?table=bots" ] &&
                echo "  the folder: FujiNet/Settings/00010107.key is the room's server" || fail "the folder's 00010107.key isn't the room's server"
            [ "$(wc -c < "$card/PLUGINS/LOBBY.SAV" 2>/dev/null | tr -d ' ')" = 1024 ] &&
                echo "  the folder: PLUGINS/LOBBY.SAV, 1024 bytes" || fail "no 1024-byte PLUGINS/LOBBY.SAV in the folder"
        fi
        same_as lobby-play picture
    fi
fi
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $compared = 0 ] && echo "(no test/host pictures to compare with: test/run.sh hasn't run here)"
[ $status = 0 ] && echo "all simulator checks passed (pictures: $out/*/screen.png)"
exit $status
