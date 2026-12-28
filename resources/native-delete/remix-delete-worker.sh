#!/system/bin/sh
# Delete-current worker for the ZX300 native player.
# The HTTP handler starts this only after the delete-enabled gate exists.
# It switches away first, verifies MediaStore moved, then removes the old
# file and rescans MTPDB.  If the queue has no next row, it re-anchors to
# the next All Songs row before deleting.
B=/system/xbin/busybox
BASE=/system/vendor/rockbox-zx300
ROOT=/contents/ZX300-Remix
OUT=$ROOT/delstat
LOG=$ROOT/delete.log
REQ=$ROOT/auto_next_req
ACK=$ROOT/auto_next_ack
MEDIA_PID=

$B mkdir -p "$ROOT" 2>/dev/null || true

status() {
    printf '%s\n' "$*" > "$OUT.tmp" 2>/dev/null && $B mv -f "$OUT.tmp" "$OUT" 2>/dev/null
}

current_file() {
    pid=$MEDIA_PID
    if test -z "$pid"; then
        pid=$($B ps 2>/dev/null | $B awk '/\{MediaStoreServi\}/ {print $1; exit}')
        MEDIA_PID=$pid
    fi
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

build_index() {
    "$BASE/network/remix-local-index" /db/MTPDB.dat "$ROOT/library.json" >> "$LOG" 2>&1
}

resolve_target() {
    printf '%s\n' "$1" > "$ROOT/reanchor.path"
    $B sync 2>/dev/null || true
    i=0
    while test "$i" -lt 5; do
        "$BASE/network/remix-reanchor" > "$ROOT/reanchor.out" 2>> "$LOG" && return 0
        $B usleep 200000
        i=$((i + 1))
    done
    return 1
}

run_reanchor() {
    build_index || return 1
    resolve_target "$1"
}

if test "${1:-}" = "now"; then
    current_file || { echo NONE; exit 1; }
    exit 0
fi

cleanup() {
    $B rm -rf "$ROOT/.delete.lock" 2>/dev/null || true
    $B rm -f "$REQ" "$ACK" "$ROOT/reanchor.out" "$ROOT/reanchor.path" 2>/dev/null || true
}
trap cleanup EXIT

if test ! -f "$ROOT/delete-enabled"; then
    status FAIL not_ready
    exit 1
fi
if test -e /db/MTPDB.dat.scanning1; then
    status FAIL scanner_busy
    exit 1
fi
$B rm -f "$REQ" "$ACK" 2>/dev/null || true

old=$(current_file) || { status FAIL no_current; exit 1; }
skipre=0
ev=$(keyboard_event) || { status FAIL no_wmport; exit 1; }
status RUNNING "$old"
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
    # Queue is a single track or at its boundary.  Re-anchor to the
    # next All Songs row before deleting, then verify MediaStore moved.
    status SEEK_NEXT "$old"
    if ! build_index; then
        status INDEX_FAIL "$old"
        exit 1
    fi
    if ! resolve_target "$old"; then
        status INDEX_FAIL "$old"
        exit 1
    fi
    idx=$($B cut -f1 "$ROOT/reanchor.out")
    case "$idx" in
        ''|*[!0-9]*) status INDEX_FAIL "$old"; exit 1 ;;
    esac
    nidx=$((idx + 1))
    if ! resolve_target "@$nidx"; then
        status FAIL no_next
        exit 1
    fi
    gotidx=$($B cut -f1 "$ROOT/reanchor.out")
    ntitle=$($B cut -f2 "$ROOT/reanchor.out")
    npath=$($B cut -f3 "$ROOT/reanchor.out")
    if test "$gotidx" != "$nidx" || test -z "$npath"; then
        status FAIL no_next
        exit 1
    fi
    tok=$($B date +%s)
    $B rm -f "$ACK"
    $B printf '%s\t%s\t%s\n' "$tok" "$nidx" "$ntitle" > "$REQ.tmp"
    $B mv -f "$REQ.tmp" "$REQ"
    i=0
    while test ! -f "$ACK" && test "$i" -lt 75; do
        $B usleep 200000
        i=$((i + 1))
    done
    if test ! -f "$ACK"; then
        status FAIL no_next_ack
        exit 1
    fi
    ok=0
    i=0
    while test "$i" -lt 15; do
        now2=$(current_file) || true
        if test "$now2" = "$npath"; then
            ok=1
            break
        fi
        $B usleep 200000
        i=$((i + 1))
    done
    if test "$ok" != 1; then
        status FAIL no_next_verify
        exit 1
    fi
    skipre=1
fi

case "$old" in
    /contents/MUSIC/*|/contents_ext/MUSIC/*) ;;
    *) status FAIL bad_path; exit 1 ;;
esac

$B rm -f "$old" || { status FAIL unlink; exit 1; }
status SCANNING "$old"

LD_LIBRARY_PATH=/system/lib:/system/vendor/sony/lib:/lib \
    "$BASE/network/sony-db-scan" 12 >> "$LOG" 2>&1
rc=$?
if test "$rc" -ne 0; then
    status SCAN_FAIL "$old"
    exit 1
fi

# Rebuild the All Songs index and ask PlayerWindow's QML controller to
# re-anchor the queue to the now-playing file.  The controller calls
# /ack after it has selected the target row.
now=$(current_file) || { status FAIL no_current_after; exit 1; }
if test "$skipre" = 1; then
    status DONE "$old"
    exit 0
fi
status REANCHOR "$now"
if ! run_reanchor "$now"; then
    status INDEX_FAIL "$old"
    exit 1
fi
idx=$($B cut -f1 "$ROOT/reanchor.out")
title=$($B cut -f2 "$ROOT/reanchor.out")
case "$idx" in
    ''|*[!0-9]*) status INDEX_FAIL "$old"; exit 1 ;;
esac
tok=$($B date +%s)
$B rm -f "$ACK"
$B printf 'RE:%s\t%s\t%s\n' "$tok" "$idx" "$title" > "$REQ.tmp"
$B mv -f "$REQ.tmp" "$REQ"
i=0
while test ! -f "$ACK" && test "$i" -lt 75; do
    $B usleep 200000
    i=$((i + 1))
done
if test -f "$ACK"; then
    status DONE "$old"
else
    status RE_TIMEOUT "$old"
fi
