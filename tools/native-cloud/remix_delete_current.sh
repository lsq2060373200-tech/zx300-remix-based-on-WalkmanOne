#!/bin/sh
# SPDX-License-Identifier: MIT
# Experimental deletion of the file currently owned by Sony MediaStore.
# It switches away first, verifies MediaStore moved, then unlinks and asks the
# stock scanner to reconcile MTPDB.  No song is touched unless a next track is
# already playing.  The QML side must ask for explicit confirmation.
set -u
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300
OUT=/contents/.remix-diag/delete-status
LOG=/contents/.remix-diag/delete.log
$B mkdir -p /contents/.remix-diag
: > "$LOG"

status() {
    printf '%s %s\n' "$1" "$2" > "$OUT.tmp" 2>/dev/null && $B mv -f "$OUT.tmp" "$OUT" 2>/dev/null
}

current_file() {
    pid=$($B ps 2>/dev/null | $B awk '/\{MediaStoreServi\}/ {print $1; exit}')
    test -n "$pid" || return 1
    for f in /proc/$pid/fd/*; do
        target=$($B readlink "$f" 2>/dev/null) || continue
        case "$target" in
            /contents/MUSIC/*|/contents_ext/MUSIC/*)
                case "$target" in
                    *.flac|*.FLAC|*.mp3|*.MP3|*.wav|*.WAV|*.dsf|*.DSF|*.dff|*.DFF|*.aac|*.AAC|*.m4a|*.M4A|*.wma|*.WMA|*.ogg|*.OGG|*.opus|*.OPUS|*.ape|*.APE)
                        printf '%s\n' "$target"
                        return 0
                        ;;
                esac
                ;;
        esac
    done
    return 1
}

keyboard_event() {
    i=0
    while test "$i" -lt 32; do
        name=$(cat /sys/class/input/event$i/device/name 2>/dev/null || true)
        if test "$name" = "WMPORT"; then
            printf '/dev/input/event%s\n' "$i"
            return 0
        fi
        i=$((i + 1))
    done
    return 1
}

send_key() {
    ev=$1
    code=$2
    /system/bin/sendevent "$ev" 1 "$code" 1
    /system/bin/sendevent "$ev" 0 0 0
    /system/bin/sendevent "$ev" 1 "$code" 0
    /system/bin/sendevent "$ev" 0 0 0
}

if test -e /db/MTPDB.dat.scanning1; then
    status FAIL scanner_busy
    exit 7
fi
old=$(current_file) || { status FAIL no_current; exit 2; }
ev=$(keyboard_event) || { status FAIL no_wmport; exit 3; }
status BUSY "$old"
send_key "$ev" 163

moved=0
i=0
while test "$i" -lt 30; do
    $B usleep 200000
    next=$(current_file) || true
    if test -n "$next" && test "$next" != "$old"; then
        moved=1
        break
    fi
    i=$((i + 1))
done
if test "$moved" != 1; then
    status FAIL no_next
    exit 4
fi

# The player has moved to another file.  Do not touch a path outside MUSIC.
case "$old" in
    /contents/MUSIC/*|/contents_ext/MUSIC/*) ;;
    *) status FAIL bad_path; exit 5 ;;
esac
$B rm -f "$old" || { status FAIL unlink; exit 6; }
status SCANNING "$old"

LD_LIBRARY_PATH=/system/lib:/system/vendor/sony/lib:/lib \
    "$BASE/network/sony-db-scan" 12 >> "$LOG" 2>&1
rc=$?
if test "$rc" -eq 0; then
    status INDEXING "$old"
    if test -x "$BASE/network/remix-local-index"; then
        "$BASE/network/remix-local-index" /db/MTPDB.dat /contents/.remix-diag/local-library.json >/dev/null 2>> "$LOG"
        irc=$?
    else
        irc=127
    fi
    if test "$irc" -eq 0; then
        status DONE "$old"
    else
        status INDEX_FAIL "$old"
    fi
else
    status SCAN_FAIL "$old"
fi
exit 0
