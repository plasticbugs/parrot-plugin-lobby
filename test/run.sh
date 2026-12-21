#!/bin/sh
# test/run.sh -- everything about the kit that a Mac can check.
#
#   test/run.sh [example ...]      default: the template's plugin and every example
#
# For each plugin:
#   1. its own main.c is built for the Mac and run against models of the
#      console, the card, the pads and the PSRAM (test/host/host.c), with a
#      script of inputs; what it showed, played, sent and wrote is checked
#   2. the lists it sent the console are played to the SDK's real Z80
#      kernel in headless MAME (tools/mame-replay.sh), and MAME's picture
#      must be the model's, pixel for pixel
# and for the card examples, on FAT16, FAT32 and exFAT images made by
# tools/mkcard.sh (hdiutil on a Mac), macOS's own fsck and a mount afterwards.
# On Linux, with dosfstools and mtools, the FAT16 and FAT32 cards in an MBR
# (the ones tools/new-plugin.py's tests make) work too: fsck.fat checks
# them and mtools reads the save. exFAT and GPT images need a Mac, and are
# skipped elsewhere. NO_HDIUTIL=1 takes the Linux way on a Mac.
#
# Output in $TMPDIR/parrotcart-test (pictures: */screen.png).
# NO_MAME=1 skips step 2. Step 2 needs mame, sjasmplus and the ColecoVision
# BIOS, coleco.zip (MAME's name for it), which the kit doesn't have. Put
# coleco.zip in a folder of your own and name that folder in MAME_ROMPATH:
#   MAME_ROMPATH=$HOME/mame/roms test/run.sh
# or put it where MAME already looks: the rompath in its mame.ini, or with
# no mame.ini, a roms folder in the folder you run this from. Without it,
# step 2 is skipped and the script says why.
# What this can't check is the cart itself: USB, the real card, the PSRAM
# chip, timing on the bus. docs/testing.md has the console test plan.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
# a name that isn't a test here would run nothing and pass: say so instead
names=$(sed -n 's/^if wanted \([A-Za-z0-9_-]*\);.*/\1/p' "$0" | sort -u)
for want in "$@"; do
    printf '%s\n' "$names" | grep -qx -- "$want" || {
        echo "test/run.sh: no test called \"$want\". The tests:" $names >&2
        exit 2
    }
done
nl='
'
status=0
have_mame=1
[ -n "$NO_MAME" ] && have_mame=0
command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1 || have_mame=0
[ $have_mame = 1 ] || echo "(no MAME step: NO_MAME is set, or mame or sjasmplus isn't installed)"
# is the BIOS where MAME looks? (asked headless, as tools/mame-replay.sh runs MAME)
. "$kit/tools/mame/bios.sh"
if [ $have_mame = 1 ] && ! bios_check; then
    have_mame=0
    echo "(no MAME step, so the lists aren't played to the real kernel:"
    printf '%s\n' "$bios_why" | sed 's/^/  /'
    echo "  docs/testing.md has more.)"
fi

# run NAME DIR [build options] [patterns] -- with PC_* in the environment;
# then the log must match each pattern (grep -E), and must not match a
# pattern that starts with ! ('!psg.* F0': no such line). The build options come
# first, as test/host/build.sh and sim/run.sh take them, for a plugin with
# sources outside DIR: --src PATTERN, --vendor PATTERN (someone else's
# code: no UBSan, no warnings), --include DIR, --define NAME[=V]. (sh keeps
# a function's PC_*=... after it returns: they are cleared, so one run's
# script isn't the next's.)
# A frame plugin whose lists run back to back says so in its CMakeLists.txt
# (parrotcart_frames(TARGET BACK_TO_BACK)), or PC_BACK_TO_BACK=1 here: the
# model and the MAME step then check that the console goes straight from
# one list into the next, instead of failing lists longer than a frame.
# MAME plays the lists for as long as the run took in the model, so its
# limit is the run's PC_END and a minute more (120 s at the least).
# PC_MAME_SECONDS=N sets it for a run that needs more.
# PC_CLASH_OK=1 allows one failure: three colours in an 8-pixel run, for a
# game drawn in lines that cross, where the console shows two of the three
# (a Lua game's lines(), say). The model's other rules still fail the run,
# and so do a sanitizer's report and a crash. Give it only to the runs
# that need it.
run() {
    run_one "$@"
    unset PC_SCRIPT PC_END PC_CARD PC_OPEN PC_ID PC_NO_PSRAM PC_NO_LAUNCH PC_LIGHT_OFF PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3 PC_MAME_SECONDS PC_CLASH_OK PC_PICO PC_STICK PC_NET_AFTER
}

run_one() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$name"
    # the build's options, a line each (so a value keeps its spaces), and no globbing until build.sh
    bopts=
    while [ $# -gt 1 ]; do
        case "$1" in --src|--vendor|--include|--define) bopts="$bopts$1$nl$2$nl"; shift 2 ;; *) break ;; esac
    done
    [ -d "$dir" ] || { echo "  (not here: $dir)"; return 0; }
    set -f; IFS=$nl
    # shellcheck disable=SC2086
    if ! "$kit/test/host/build.sh" "$dir" "$o/run" $bopts 2>"$o/build.log"; then built=0; else built=1; fi
    set +f; IFS=' 	'"$nl"
    if [ $built = 0 ]; then
        echo "  the Mac build FAILED:"; sed 's/^/    /' "$o/build.log" | head -20; status=1
        unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3 PC_CLASH_OK; return 0
    fi
    if grep -v '^ld: warning' "$o/build.log" | grep -q 'warning:'; then echo "  FAIL: warnings:"; grep 'warning:' "$o/build.log" | sed 's/^/    /' | head; status=1; fi
    if [ -n "${PC_CLASH_OK:-}" ]; then
        code=0
        PC_OUT=$o "$o/run" >"$o/out.txt" 2>&1 || code=$?
        if "$kit/test/clash-only.sh" "$o/out.txt" $code; then
            grep -v 'colour clash\|three colours' "$o/out.txt" | sed 's/ -- FAILED$//' || true
            n=$(grep -c 'colour clash\|three colours' "$o/out.txt" || true)
            [ "$n" = 0 ] || echo "  (PC_CLASH_OK: colour clash allowed, $n lines about it in $o/out.txt)"
        else
            cat "$o/out.txt"; echo "  FAIL: the run failed for more than colour clash"; status=1
        fi
    else
        PC_OUT=$o "$o/run" || status=1
    fi
    # MAME's time for the replay: the run's (PC_END, 3 s by default) and a minute more, 120 s at
    # the least, or PC_MAME_SECONDS
    mame_s=$(( ${PC_END:-3000} / 1000 + 60 )); [ $mame_s -lt 120 ] && mame_s=120
    mame_s=${PC_MAME_SECONDS:-$mame_s}
    # (sh keeps a function's VAR=value prefixes set after it: not into the next run)
    unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3 PC_CLASH_OK
    log_check "$o/log.txt" "$@" || status=1
    python3 -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || { echo "  FAIL: screen.png isn't a 256x192 screenshot"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" "$mame_s" >"$o/mame.log" 2>&1 &&
           python3 -I "$kit/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'longer than their TV frame' "$o/mame.log" && ! grep -q 'replay: 0 lists took longer' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'longer than' "$o/mame.log")"; status=1
            fi
            if grep -q 'lists back to back' "$o/mame.log"; then
                if grep -q ' 0 of them followed by a wait' "$o/mame.log"; then
                    echo "  MAME: $(grep -o '[0-9]* lists back to back' "$o/mame.log"), none followed by a wait"
                else echo "  FAIL in MAME: $(grep 'back to back' "$o/mame.log" | sed 's/^replay: //')"; status=1; fi
            fi
        else
            echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1
        fi
    fi
}

# log_check LOG PATTERN... -- LOG must match each pattern (grep -E), and
# not one that starts with !; 1 if it doesn't, saying why
log_check() (
    log=$1; shift
    ok=0
    for want in "$@"; do
        case $want in
        !*) ! grep -Eq -- "${want#!}" "$log" ||
                { echo "  FAIL: $log has: ${want#!}"; grep -E -- "${want#!}" "$log" | head -3 | sed 's/^/    /'; ok=1; } ;;
        *) grep -Eq -- "$want" "$log" || { echo "  FAIL: nothing in $log matches: $want"; ok=1; } ;;
        esac
    done
    exit $ok
)

wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
ONLY="$*"

# The card helpers leave the caller's variables alone: each runs in a
# subshell, ( ... ), so the names it uses are its own, and a check that
# fails sets status=1 through its exit code.

# a card image: FILESYSTEM:LAYOUT:NAME -> $out/card-NAME.cdr, from a small
# tree, with more folders and files if asked:
#   card SPEC [/FOLDER ...] [FILE=/PATH ...]
# a FILE=/PATH copies FILE (on this computer) to /PATH on the card, making
# its folders: card "MS-DOS FAT32:MBRSPUD:game" "$out/game.rom=/GAMES/Game one.rom".
# FILESYSTEM and LAYOUT are hdiutil's names; tools/mkcard.sh makes it (a
# plugin's own cards too: it gives the volume a name, which hdiutil needs
# when the folder's name is longer than 11 characters)
card() (
    fsname=${1%%:*}; rest=${1#*:}; layout=${rest%%:*}; cname=${rest#*:}
    shift
    tree=$out/tree
    rm -rf "$tree" "$out/card-$cname.cdr"
    mkdir -p "$tree/NOTES" "$tree/PLUGINS"
    for d in "$@"; do
        case $d in
        *=/*) src=${d%%=/*}; dst=/${d#*=/}     # (first: FILE is often a full path)
            [ -f "$src" ] || { echo "  FAIL: card: no file $src"; exit 1; }
            mkdir -p "$tree$(dirname "$dst")"; cp "$src" "$tree$dst" ;;
        /*) mkdir -p "$tree$d" ;;
        *) echo "  FAIL: card: $d is neither /FOLDER nor FILE=/PATH"; exit 1 ;;
        esac
    done
    printf 'Hello from the card.\nThis is the first file.\n' > "$tree/A first file.txt"
    i=1; : > "$tree/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$tree/NOTES/Long story.txt"; i=$((i + 1)); done
    case $fsname in "MS-DOS FAT16") fs=fat16 ;; "MS-DOS FAT32") fs=fat32 ;; *) fs=exfat ;; esac
    case $layout in GPT*) lay=gpt ;; *) lay=mbr ;; esac
    "$kit/tools/mkcard.sh" "$tree" "$out/card-$cname.cdr" $fs $lay
)

# hdiutil detach, again with -force if the disk is busy (Spotlight, or
# another test's attach at the same moment)
detach() { hdiutil detach -quiet "$1" 2>/dev/null || { sleep 1; hdiutil detach -quiet -force "$1"; }; }

# without hdiutil (Linux): the first partition's byte offset in an MBR image
part_offset() { python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(512); print(struct.unpack_from("<I", d, 454)[0] * 512 if d[510:512] == b"\x55\xaa" else 0)' "$1"; }
# (NO_HDIUTIL=1: the Linux way on a Mac too, with Homebrew's dosfstools
# and mtools)
have_hdiutil=0
[ -n "${NO_HDIUTIL:-}" ] || ! command -v hdiutil >/dev/null 2>&1 || have_hdiutil=1
# a card spec only a Mac can make (exFAT, or GPT): say so, and skip it
mac_only() {
    [ $have_hdiutil = 0 ] || return 1
    case $1 in ExFAT:*|*:GPT*) echo "  (skipped on this computer: $1 needs a Mac's hdiutil)"; return 0 ;; esac
    return 1
}

# macOS's opinion of an image the plugin wrote to: fsck (card_fsck NAME FS,
# FS as hdiutil names it: "MS-DOS FAT32", ExFAT)
card_fsck() { fsck_card "$@" || status=1; }
fsck_card() (
    cname=$1; fs=$2
    img=$out/card-$cname.cdr
    if [ $have_hdiutil = 0 ]; then
        # (Linux: fsck.fat on a copy of the partition, as it takes no offset)
        case $fs in ExFAT) echo "  FAIL: an exFAT card needs a Mac's hdiutil"; exit 1 ;; esac
        command -v fsck.fat >/dev/null 2>&1 || { echo "  FAIL: no fsck.fat: install dosfstools (and mtools)"; exit 1; }
        off=$(part_offset "$img")
        dd if="$img" of="$out/fsck-$cname.part" bs=512 skip=$((off / 512)) 2>/dev/null
        fsck_ok=1
        fsck.fat -n "$out/fsck-$cname.part" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck.fat"; fsck_ok=0; }
        rm -f "$out/fsck-$cname.part"
        [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  fsck.fat: clean"
        [ $fsck_ok = 1 ]
        exit
    fi
    dev=$(hdiutil attach -nomount -readonly "$img" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    whole=${dev%s*}
    fsck_ok=1
    case $fs in ExFAT) fsck_exfat -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_exfat"; fsck_ok=0; } ;;
                *) fsck_msdos -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_msdos"; fsck_ok=0; } ;; esac
    detach "$whole"
    [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  macOS: fsck clean"
    [ $fsck_ok = 1 ]
)

# a file from a card image, to check its bytes: card_get NAME /PATH FILE
# copies /PATH on card-NAME.cdr to FILE (a save, a <set>.dip, a <set>.nv),
# and fails if the card hasn't one:
#   card_get game /ARCADE/digdug.dip "$out/digdug.dip" &&
#       python3 -I -c 'import sys; d = open(sys.argv[1], "rb").read(); sys.exit(d[:4] != b"DIPS")' "$out/digdug.dip" ||
#       { echo "  FAIL: no digdug.dip"; status=1; }
card_get() (
    img=$out/card-$1.cdr
    rm -f "$3"
    if [ $have_hdiutil = 1 ]; then
        mnt=$out/mnt-$1
        mkdir -p "$mnt"
        hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
        got=0
        [ -f "$mnt$2" ] && cp "$mnt$2" "$3" && got=1
        detach "$mnt"
        [ $got = 1 ]
    else
        # (Linux: mtools copies it out, the partition at its byte offset)
        MTOOLS_SKIP_CHECK=1 mcopy -n -i "$img@@$(part_offset "$img")" "::$2" "$3" 2>/dev/null
    fi
)

# card_fsck, then the save file's bytes: 512 of them, starting with MAGIC,
# a run count at byte 8 (card_check NAME FS RUNS [/PATH/OF.SAV MAGIC]:
# /SDCARD.SAV and PCSAVE1)
card_check() { check_card "$@" || status=1; }
check_card() (
    cname=$1; fs=$2; runs=$3; save=${4:-/SDCARD.SAV}; magic=${5:-PCSAVE1}
    ok=1
    fsck_card "$cname" "$fs" quiet || ok=0
    file=$out/save-$cname.bin
    card_get "$cname" "$save" "$file" || true
    got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$file" "$magic" 2>&1) || true
    # (and tools/cardcat.sh, the cart's file system code, must read the same bytes)
    if ! "$kit/tools/cardcat.sh" "$out/card-$cname.cdr" "$save" "$out/cardcat-$cname.bin" || ! cmp -s "$file" "$out/cardcat-$cname.bin"; then
        echo "  FAIL: tools/cardcat.sh doesn't read $save as $([ $have_hdiutil = 1 ] && echo macOS || echo mtools) does"; ok=0
    fi
    if [ "$got" = "512 $magic $runs" ]; then echo "  $([ $have_hdiutil = 1 ] && echo macOS || echo fsck.fat): fsck clean, $save is 512 bytes, run $runs"
    else echo "  FAIL: $save on the card: $got (wanted run $runs)"; ok=0; fi
    [ $ok = 1 ]
)

# card_lua_save NAME /PATH [TEXT] -- card_fsck (a FAT32 card), then a save
# a Lua script wrote with file.save(), at /PATH on card-NAME.cdr
# (tools/lua-save.py reads it), holding TEXT if that's given
card_lua_save() { lua_save_card "$@" || status=1; }
lua_save_card() (
    fsck_card "$1" "MS-DOS FAT32" quiet || exit 1
    file=$out/save-$1.bin
    card_get "$1" "$2" "$file" || { echo "  FAIL: no $2 on the card"; exit 1; }
    got=$(python3 -I "$kit/tools/lua-save.py" "$file" ${3+"$3"}) || { echo "  FAIL: $2 on the card: $got"; exit 1; }
    echo "  fsck clean, and $2 is $got"
)
# card_no_file NAME /PATH -- card_fsck (a FAT32 card), and no /PATH on it
card_no_file() { no_file_card "$@" || status=1; }
no_file_card() (
    fsck_card "$1" "MS-DOS FAT32" quiet || exit 1
    if card_get "$1" "$2" "$out/nofile-$1.bin" 2>/dev/null; then echo "  FAIL: $2 is on the card"; exit 1; fi
    echo "  fsck clean, and no $2 on the card"
)

# test/b2b, made wrong on purpose: the model must fail it with PATTERN
# (b2b_fails NAME LIST_T BLANK_WRITES PATTERN [K]: K, its sound as 100
# writes of K bytes), and MAME see the gaps
b2b_fails() {
    o=$out/$1
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$1"
    "$kit/test/host/build.sh" "$kit/test/b2b" "$o/run" 2>"$o/build.log" || { echo "  the Mac build FAILED"; status=1; return 0; }
    if PC_OUT=$o PC_END=500 PC_BACK_TO_BACK=1 PC_B2B_T=$2 PC_B2B_VB=$3 PC_B2B_PSG=${5:-0} "$o/run" >"$o/out.txt"; then
        echo "  FAIL: the model passed it"; status=1
    elif grep -q "$4" "$o/out.txt"; then
        echo "  the model fails it, as it should: $(grep -o "$4" "$o/out.txt" | head -1)"
    else
        echo "  FAIL: the model failed it for something else:"; head -3 "$o/out.txt" | sed 's/^/    /'; status=1
    fi
    if [ $have_mame = 1 ] && [ "$3" = 0 ]; then
        "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 60 >"$o/mame.log" 2>&1 || true
        if grep -q ' [1-9][0-9]* of them followed by a wait' "$o/mame.log"; then
            echo "  MAME: $(grep -o '[0-9]* of them followed by a wait' "$o/mame.log")"
        else echo "  FAIL in MAME: no wait seen"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1; fi
    fi
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). After a
# run's folder, add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C'). A
# pattern that starts with ! must not show ('!psg.* F0').
# ---- Game Lobby: the Wi-Fi adapter's model and a stand-in lobby ----
# lobby_up NAME ROOMS [fake.py's options] [-- the model's options]: the
# stand-in lobby (test/lobby/fake.py) on 127.0.0.1, logging each request to
# $out/NAME-lobby.log, and the Wi-Fi adapter's model (test/wifi) on
# $out/lobby.sock, which fetches https://lobby.fujinet.online/ from the
# stand-in and can reach nothing else. The runs are made in $out (a socket's
# path must be short), with PC_NET set; lobby_down stops both.
lobby_model=
lobby_up() {
    lname=$1 lrooms=$2; shift 2
    lfake=
    while [ $# -gt 0 ] && [ "$1" != -- ]; do lfake="$lfake $1"; shift; done
    [ $# -gt 0 ] && shift
    [ -n "$lobby_model" ] || lobby_model=$("$kit/test/wifi/build.sh" "$out/wifi-model/parrotwifi-model" 2>/dev/null) || lobby_model=
    if [ -z "$lobby_model" ]; then
        echo "$lname"; echo "  FAIL: test/wifi/build.sh didn't build the adapter's model"; status=1; return 1
    fi
    lobby_here=$(pwd)
    cd "$out"
    rm -f lobby.sock "$lname-port" "$lname-lobby.log" "$lname-model.log"
    # shellcheck disable=SC2086
    python3 -I "$kit/test/lobby/fake.py" serve "$lrooms" "$lname-port" --log "$lname-lobby.log" $lfake &
    lobby_pid=$!
    i=0; while [ ! -s "$lname-port" ] && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.1; done
    "$lobby_model" --socket lobby.sock --join-ms 30 --log "$lname-model.log" \
        --map "https://lobby.fujinet.online/=http://127.0.0.1:$(cat "$lname-port")/" "$@" >/dev/null 2>&1 &
    model_pid=$!
    i=0; while [ ! -S lobby.sock ] && [ $i -lt 100 ]; do i=$((i + 1)); sleep 0.05; done
    PC_NET=lobby.sock
    export PC_NET
}
lobby_down() {
    unset PC_NET
    kill "$model_pid" "$lobby_pid" 2>/dev/null || true
    wait "$model_pid" "$lobby_pid" 2>/dev/null || true
    cd "$lobby_here"
}
# lobby_asked NAME OFFSET...: the stand-in lobby was asked for each page, and
# for nothing but GETs
lobby_asked() {
    lname=$1; shift
    for o in "$@"; do
        grep -q "^GET /view?bin=1&platform=coleco&pagesize=13&offset=$o\$" "$out/$lname-lobby.log" ||
            { echo "  FAIL: the lobby wasn't asked for the page at $o ($out/$lname-lobby.log)"; status=1; }
    done
    if grep -qv '^GET ' "$out/$lname-lobby.log"; then
        echo "  FAIL: the lobby was sent more than GETs:"; grep -v '^GET ' "$out/$lname-lobby.log" | sed 's/^/    /'; status=1
    else echo "  the lobby: $(wc -l < "$out/$lname-lobby.log" | tr -d ' ') GETs, nothing else"; fi
}
# lobby_like NAME SNAP...: each of the run's pictures is the one in test/lobby/want
lobby_like() {
    lname=$1; shift
    for p in "$@"; do
        if python3 -I "$kit/tools/png256.py" same "$out/$lname/$p.png" "$kit/test/lobby/want/$p.png" >/dev/null 2>&1; then
            echo "  $p.png: as test/lobby/want/$p.png"
        else echo "  FAIL: $out/$lname/$p.png isn't test/lobby/want/$p.png"; status=1; fi
    done
}
lobby_rooms=$kit/test/lobby/rooms.json

# No adapter on the hub: the Wi-Fi page says to plug it in, and the
# controller's presses do no harm
if wanted lobby; then
    PC_END=4000 PC_SCRIPT="500:joy=up+fire 900:joy= 1200:key=# 1500:key= 2000:joy=fire2 2300:joy= 3800:snap=noadapter" \
        run lobby "$kit/src" 'note "Game Lobby: no Wi-Fi adapter"' 'back to the menu'
    lobby_like lobby noadapter
fi
# The adapter, but not online: no network saved, then one that isn't in range
if wanted lobby-offline; then
    if lobby_up lobby-offline "$lobby_rooms"; then
        PC_END=3000 PC_SCRIPT="2800:snap=nonetwork" run lobby-offline "$kit/src" 'note "Game Lobby: not online"' \
            'back to the menu'
        lobby_down
        [ -s "$out/lobby-offline-lobby.log" ] && { echo "  FAIL: the lobby was asked for something while not online"; status=1; }
        lobby_like lobby-offline nonetwork
    fi
    python3 -I "$kit/test/lobby/fake.py" creds "$out/faraway.creds" Faraway secret123
    if lobby_up lobby-faraway "$lobby_rooms" -- --creds "$out/faraway.creds"; then
        PC_REALTIME=1 PC_END=4000 PC_SCRIPT="3800:snap=faraway" run lobby-faraway "$kit/src" 'note "Game Lobby: not online"' \
            'back to the menu'
        lobby_down
        lobby_like lobby-faraway faraway
    fi
fi
# Online, with the stand-in lobby's 15 rooms: the list, a room, Play, the
# next page and back, and a refresh, from the console's controller
python3 -I "$kit/test/lobby/fake.py" creds "$out/lobby.creds" ParrotNet parrot123
if wanted lobby-list; then
    if lobby_up lobby-list "$lobby_rooms" -- --creds "$out/lobby.creds"; then
        PC_REALTIME=1 PC_END=7000 PC_SCRIPT="1500:snap=list 1600:joy=down 1700:joy= 1800:joy=down 1900:joy= 2000:joy=fire 2100:joy= 2600:snap=room 2700:joy=fire 2800:joy= 3200:snap=play 3300:joy=fire2 3400:joy= 3500:joy=right 3600:joy= 4500:snap=page2 4600:joy=left 4700:joy= 5500:key=# 5600:key= 6500:snap=refresh" \
            run lobby-list "$kit/src" 'note "Game Lobby: 12\+ rooms"' 'note "Game Lobby: 15 rooms"' \
            'its bottom line "Game Lobby: 12\+ rooms"'
        lobby_down
        lobby_asked lobby-list 0 12
        lobby_like lobby-list list room play page2 refresh
    fi
fi
# The same from a USB pad and a USB keyboard: up at the top of page 2 goes
# to page 1's last room
if wanted lobby-usb; then
    if lobby_up lobby-usb "$lobby_rooms" -- --creds "$out/lobby.creds"; then
        PC_REALTIME=1 PC_END=7500 PC_SCRIPT="1000:pad= 1500:pad=down 1600:pad= 1700:pad=down 1800:pad= 1900:pad=south 2000:pad= 2500:snap=usbroom 2600:pad=east 2700:pad= 2800:keydown=4F 2850:keyup=4F 3800:snap=usbpage2 3900:keydown=52 3950:keyup=52 4900:snap=usbup 5000:keydown=28 5050:keyup=28 5500:snap=usbroom2 5600:keydown=15 5650:keyup=15 6400:keydown=29 6450:keyup=29 6600:pad=west 6700:pad= 7300:snap=usbend" \
            run lobby-usb "$kit/src" 'usb: the port is a host' 'note "Game Lobby: 15 rooms"' \
            'its bottom line "Game Lobby: 12\+ rooms"'
        lobby_down
        lobby_asked lobby-usb 0 12
        lobby_like lobby-usb usbroom usbpage2 usbup usbroom2 usbend
    fi
fi
# No ColecoVision rooms in the lobby (404 from the first page), and a lobby
# that fails (503)
if wanted lobby-empty; then
    echo '[]' > "$out/norooms.json"
    if lobby_up lobby-empty "$out/norooms.json" -- --creds "$out/lobby.creds"; then
        PC_REALTIME=1 PC_END=3000 PC_SCRIPT="2800:snap=empty" run lobby-empty "$kit/src" 'note "Game Lobby: no rooms"'
        lobby_down
        lobby_asked lobby-empty 0
        lobby_like lobby-empty empty
    fi
    if lobby_up lobby-down "$lobby_rooms" --fail 503 -- --creds "$out/lobby.creds"; then
        PC_REALTIME=1 PC_END=3000 PC_SCRIPT="2800:snap=down" run lobby-down "$kit/src" 'note "Game Lobby: no answer"'
        lobby_down
        lobby_like lobby-down down
    fi
fi
# The adapter pulled out and plugged in again: the Wi-Fi page, then the list
if wanted lobby-unplug; then
    if lobby_up lobby-unplug "$lobby_rooms" -- --creds "$out/lobby.creds"; then
        PC_REALTIME=1 PC_END=7000 PC_SCRIPT="2000:net=off 3500:snap=unplugged 4000:net=on 6500:snap=back" \
            run lobby-unplug "$kit/src" 'net: the Wi-Fi adapter is plugged in' 'note "Game Lobby: no Wi-Fi adapter"' \
            'its bottom line "Game Lobby: 12\+ rooms"'
        lobby_down
        n=$(grep -c 'GET /view' "$out/lobby-unplug-lobby.log" || true)
        [ "$n" -ge 2 ] && echo "  the list was fetched again after the adapter came back ($n GETs)" ||
            { echo "  FAIL: the list wasn't fetched again after the adapter came back"; status=1; }
        lobby_like lobby-unplug unplugged back
    fi
fi
# Game Lobby's own parts (test/unit): the lobby's pages, Play's plan, and
# the FujiNet app keys written to cards, which fsck checks after
if wanted lobby-unit; then
    echo "lobby-unit"
    "$kit/test/unit/run.sh" "$out/lobby-unit" || { echo "  FAIL: test/unit"; status=1; }
    for spec in "MS-DOS FAT32:MBRSPUD:keys32" "MS-DOS FAT16:MBRSPUD:keys16" "ExFAT:MBRSPUD:keysx"; do
        mac_only "$spec" && continue
        cname=${spec##*:}
        card "$spec" >/dev/null || { echo "  FAIL: no card for $spec"; status=1; continue; }
        echo "  ${spec%%:*}:"
        ucode=0
        "$kit/test/unit/run.sh" "$out/lobby-unit" "$out/card-$cname.cdr" >"$out/lobby-unit/$cname.txt" 2>&1 || ucode=$?
        sed 's/^/  /' "$out/lobby-unit/$cname.txt"
        [ $ucode = 0 ] || { echo "  FAIL: test/unit on $spec"; status=1; }
        card_fsck "$cname" "${spec%%:*}"
        rm -f "$out/card-$cname.cdr"    # (64 MB each)
    done
fi
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $status = 0 ] && if [ $have_mame = 1 ]; then echo "all checks passed (pictures: $out/*/screen.png)"
else echo "all checks passed on the models, with no MAME step (above: why) (pictures: $out/*/screen.png)"; fi
exit $status
