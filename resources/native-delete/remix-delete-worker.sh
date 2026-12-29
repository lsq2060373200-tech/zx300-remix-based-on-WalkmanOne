#!/system/bin/sh
# Delete-current worker for the ZX300 native player.
# The HTTP handler starts this only after the delete-enabled gate exists.
# It marks the stock queue's current node, switches to the next track so the
# playing file can be unlinked, removes the file/MTPDB row, then removes the
# old node from the stock NodeTrackSequence tree in place.  No All Songs
# navigation or queue re-anchor is used.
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

bridge() {
    printf '%s\n' "$*" | "$BASE/network/remix-bridge-ctl" 2>> "$LOG"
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

library_count() {
    out=$("$BASE/network/remix-local-index" /db/MTPDB.dat /tmp/remix-count.json 2>&1)
    count=$(printf '%s\n' "$out" | $B sed -n 's/.*: \([0-9][0-9]*\) tracks.*/\1/p' | $B tail -1)
    $B rm -f /tmp/remix-count.json 2>/dev/null || true
    printf '%s\n' "$count"
}

sync_queue_ui() {
    $B mkdir -p /tmp/zx300-qml-ipc 2>/dev/null || return 1
    $B chmod 777 /tmp/zx300-qml-ipc 2>/dev/null || true
    $B rm -f /tmp/js /tmp/zx300-qml-ipc/trigger /tmp/zx300-qml-ipc/result /tmp/zx300-qml-ipc/result.part 2>/dev/null || true
    $B cp "$BASE/network/remix-queue-sync.js" /tmp/js || return 1
    $B chmod 644 /tmp/js || return 1
    $B sync 2>/dev/null || true
    : > /tmp/zx300-qml-ipc/trigger || return 1
    i=0
    while test ! -s /tmp/zx300-qml-ipc/result && test "$i" -lt 30; do
        $B usleep 100000
        i=$((i + 1))
    done
    r=$($B cat /tmp/zx300-qml-ipc/result 2>/dev/null)
    $B rm -f /tmp/js 2>/dev/null || true
    case "$r" in
        *QUEUE_SYNC\ OK*) return 0 ;;
    esac
    echo "queue sync failed: $r" >> "$LOG"
    return 1
}

home_queue_ui() {
    $B mkdir -p /tmp/zx300-qml-ipc 2>/dev/null || return 1
    $B chmod 777 /tmp/zx300-qml-ipc 2>/dev/null || true
    $B rm -f /tmp/js /tmp/zx300-qml-ipc/trigger /tmp/zx300-qml-ipc/result /tmp/zx300-qml-ipc/result.part 2>/dev/null || true
    $B cp "$BASE/network/remix-queue-home.js" /tmp/js || return 1
    $B chmod 644 /tmp/js || return 1
    $B sync 2>/dev/null || true
    : > /tmp/zx300-qml-ipc/trigger || return 1
    i=0
    while test ! -s /tmp/zx300-qml-ipc/result && test "$i" -lt 30; do
        $B usleep 100000
        i=$((i + 1))
    done
    r=$($B cat /tmp/zx300-qml-ipc/result 2>/dev/null)
    $B rm -f /tmp/js 2>/dev/null || true
    case "$r" in
        *HOME_OK*) return 0 ;;
    esac
    echo "home ui failed: $r" >> "$LOG"
    return 1
}

if test "${1:-}" = "now"; then
    current_file || { echo NONE; exit 1; }
    exit 0
fi

cleanup() {
    $B rm -rf "$ROOT/.delete.lock" 2>/dev/null || true
    $B rm -f "$REQ" "$ACK" "$ROOT/reanchor.out" "$ROOT/reanchor.path" "$ROOT/dbdel.path" 2>/dev/null || true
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
ev=$(keyboard_event) || { status FAIL no_wmport; exit 1; }
status RUNNING "$old"

mark=$(bridge STOCKMARK)
case "$mark" in
    OK*) ;;
    *) status FAIL bridge_mark; exit 1 ;;
esac

send_key "$ev" 163

solo=0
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
    # A queue with no successor is only valid when the whole local library
    # consists of this one song.  Remove it and leave the queue empty; the
    # native UI will show its no-music state.
    libcount=$(library_count)
    if test "$libcount" != 1; then
        echo "no next and library_count=$libcount" >> "$LOG"
        status FAIL no_next
        exit 1
    fi
    solo=1
    bridge PAUSE 1 >/dev/null 2>&1 || true
    $B usleep 500000
    echo "library has only one track; removing it without a next track" >> "$LOG"
fi

case "$old" in
    /contents/MUSIC/*|/contents_ext/MUSIC/*) ;;
    *) status FAIL bad_path; exit 1 ;;
esac

$B rm -f "$old" || { status FAIL unlink; exit 1; }
"$BASE/network/remix-clean-lyrics.sh" "$old" >> "$LOG" 2>&1 || true
status DB_DELETING "$old"

# Remove only this track's row from MTPDB instead of rebuilding the whole
# database.  This keeps the native DB available to the playing player and
# avoids the "database error" prompt that a full scan triggers.
$B printf '/db/MTPDB.dat\n%s\n' "$old" > "$ROOT/dbdel.path"
rc=0
i=0
while test "$i" -lt 5; do
    "$BASE/network/remix-dbdel" >> "$LOG" 2>&1
    rc=$?
    test "$rc" -ne 4 && break
    $B usleep 200000
    i=$((i + 1))
done
if test "$rc" -ne 0; then
    status DB_FAIL "$old"
    exit 1
fi

# Refresh the local All Songs index for search.
if ! build_index; then
    status INDEX_FAIL "$old"
    exit 1
fi

# Remove the just-deleted node from the stock queue tree.  The player has
# already moved to the next node, so this does not unlink the playing file.
queue=$(bridge STOCKREMOVE)
case "$queue" in
    OK*) ;;
    *) echo "queue remove failed: $queue" >> "$LOG"; status QUEUE_FAIL "$old"; exit 1 ;;
esac

# The low-level queue and playback order are now correct.  Ask the stock UI
# to recalculate its high-level queue counters/current index.  This is a
# direct signal call, not a navigation or a queue rebuild.
$B usleep 200000
sync_queue_ui || true
if test "$solo" = 1; then
    $B usleep 200000
    home_queue_ui || true
fi
$B usleep 200000
status DONE "$old"
exit 0
