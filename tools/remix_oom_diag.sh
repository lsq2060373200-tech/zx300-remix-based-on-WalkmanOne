#!/system/xbin/busybox sh
# ZX300 Remix experimental OOM/track-switch diagnostics.
#
# Run from root ADB.  Writes a CSV every 2 s and marks the first sample after
# the player's currently-open audio file changes as SW.  This is deliberately
# a standalone logger: it does not change playback or the system partition.
B=/system/xbin/busybox
OUT=/contents/.remix-diag/oom.csv
LAST=/tmp/remix-oom-diag.last
mkdir -p /contents/.remix-diag 2>/dev/null || exit 1
umask 077
if test ! -f "$OUT"; then
    echo 'ts,evt,memfree_kb,cached_kb,buffers_kb,slab_kb,srecl_kb,load1,h_rss_kb,h_vm_kb,h_thr,h_fd,l_rss_kb,l_vm_kb,l_thr,l_fd,z_rss_kb,z_vm_kb,z_thr,z_fd,p_rss_kb,p_vm_kb,p_thr,p_fd,m_rss_kb,m_vm_kb,m_thr,m_fd,current' > "$OUT"
fi
if test -r /proc/last_kmsg; then
    $B cp /proc/last_kmsg /contents/.remix-diag/last_kmsg.txt 2>/dev/null || true
fi
: > "$LAST"

field() {
    # field <vid> <field-name>
    $B awk -v k="$2" '$1==k {print $2; exit}' /proc/"$1"/status 2>/dev/null || echo -1
}
fdcount() {
    n=$($B ls /proc/"$1"/fd 2>/dev/null | $B wc -l)
    test -n "$n" || n=0
    echo "$n"
}
proc_row() {
    pid=$1
    if test -z "$pid"; then
        echo '-1 -1 -1 -1'
        return
    fi
    rss=$(field "$pid" VmRSS:); test -n "$rss" || rss=-1
    vm=$(field "$pid" VmSize:); test -n "$vm" || vm=-1
    thr=$(field "$pid" Threads:); test -n "$thr" || thr=-1
    echo "${rss} ${vm} ${thr} $(fdcount "$pid")"
}
current_file() {
    # Prefer the app that is actually playing; fall back to other Remix
    # processes.  Only paths under the two MUSIC roots are considered.
    for name in MediaStoreServi HgrmMediaPlayerApp cloud-player cloud-music launcher; do
        pid=$($B pidof "$name" 2>/dev/null | $B awk '{print $1}')
        if test -z "$pid" && test "$name" = MediaStoreServi; then
            pid=$($B ps 2>/dev/null | $B awk '/\{MediaStoreServi\}/ {print $1; exit}')
        fi
        test -n "$pid" || continue
        for f in /proc/"$pid"/fd/*; do
            t=$($B readlink "$f" 2>/dev/null) || continue
            case "$t" in
                /contents/MUSIC/*|/contents/MUSIC/*/*|/contents_ext/MUSIC/*|/contents_ext/MUSIC/*/*) ;;
                *) continue ;;
            esac
            case "$t" in
                *.flac|*.FLAC|*.mp3|*.MP3|*.wav|*.WAV|*.aif|*.aiff|*.dsf|*.dff|*.m4a|*.aac|*.wma|*.ape)
                    $B basename "$t" | $B tr ',' '_'
                    return
                    ;;
            esac
        done
    done
}
while true; do
    ts=$($B date +%s)
    mem=$($B awk '/MemFree:/{print $2}' /proc/meminfo)
    cached=$($B awk '/^Cached:/{print $2}' /proc/meminfo)
    buffers=$($B awk '/^Buffers:/{print $2}' /proc/meminfo)
    slab=$($B awk '/^Slab:/{print $2}' /proc/meminfo)
    srecl=$($B awk '/^SReclaimable:/{print $2}' /proc/meminfo)
    load=$($B cut -d' ' -f1 /proc/loadavg)
    h=$($B pidof HgrmMediaPlayerApp 2>/dev/null | $B awk '{print $1}')
    l=$($B pidof launcher 2>/dev/null | $B awk '{print $1}')
    z=$($B pidof zxdav 2>/dev/null | $B awk '{print $1}')
    p=$($B pidof cloud-player 2>/dev/null | $B awk '{print $1}')
    m=$($B pidof cloud-music 2>/dev/null | $B awk '{print $1}')
    set -- $(proc_row "$h"); h_rss=$1 h_vm=$2 h_thr=$3 h_fd=$4
    set -- $(proc_row "$l"); l_rss=$1 l_vm=$2 l_thr=$3 l_fd=$4
    set -- $(proc_row "$z"); z_rss=$1 z_vm=$2 z_thr=$3 z_fd=$4
    set -- $(proc_row "$p"); p_rss=$1 p_vm=$2 p_thr=$3 p_fd=$4
    set -- $(proc_row "$m"); m_rss=$1 m_vm=$2 m_thr=$3 m_fd=$4
    now=$(current_file); now=${now:-}
    old=$($B cat "$LAST" 2>/dev/null || true)
    evt=S
    if test -n "$now" && test "$now" != "$old"; then
        evt=SW
    fi
    printf '%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s,%s\n' \
        "$ts" "$evt" "$mem" "$cached" "$buffers" "$slab" "$srecl" "$load" \
        "$h_rss" "$h_vm" "$h_thr" "$h_fd" "$l_rss" "$l_vm" "$l_thr" "$l_fd" \
        "$z_rss" "$z_vm" "$z_thr" "$z_fd" "$p_rss" "$p_vm" "$p_thr" "$p_fd" \
        "$m_rss" "$m_vm" "$m_thr" "$m_fd" "$now" >> "$OUT"
    printf '%s\n' "$now" > "$LAST"
    $B sleep 2
done
