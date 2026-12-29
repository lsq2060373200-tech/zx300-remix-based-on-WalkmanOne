#!/system/bin/sh
# SPDX-License-Identifier: MIT
# When Sony's USB mass-storage mode (sys.sony.config=msc) takes /contents as
# LUN0, lend the SD card as LUN1 too.  Remix normally mounts the card at
# /contents_ext, so it must be unmounted before the host can see it through the
# gadget.  When mass-storage mode ends, clear LUN1 and mount /contents_ext again.
B=/system/xbin/busybox
LUN1=/sys/class/android_usb/android0/f_mass_storage/lun1/file
SD=/contents_ext
SD_DEV=/dev/block/mmcblk1p1
PIDFILE=/tmp/zx300-remix-usb-sd.pid
LOG=/tmp/zx300-remix-usb-sd.log

if test -f "$PIDFILE"; then
    old=$($B cat "$PIDFILE" 2>/dev/null)
    if test -n "$old" && kill -0 "$old" 2>/dev/null; then
        exit 0
    fi
fi
echo $$ > "$PIDFILE"
trap 'rm -f "$PIDFILE"' EXIT

mounted() {
    $B grep -q " $SD " /proc/mounts 2>/dev/null
}

log() {
    printf '%s %s\n' "$($B date '+%H:%M:%S' 2>/dev/null)" "$*" >> "$LOG"
}

mount_sd() {
    test -e "$SD_DEV" || return 1
    mounted && return 0
    $B setsid /system/bin/exfatfuse exfat "$SD_DEV" "$SD" \
        -o batch_sync,waitonfat,noatime,iocharset=UTF-8 \
        -- -o hard_remove,allow_other,use_ino -s -f \
        </dev/null >/dev/null 2>&1 &
    $B sleep 1
    mounted
}

need_remount=0
remount_tries=0

while true; do
    mode=$(getprop sys.sony.config 2>/dev/null)
    l1=$($B cat "$LUN1" 2>/dev/null)

    if test "$mode" = "msc"; then
        if mounted; then
            umount "$SD" 2>/dev/null
            $B usleep 200000
        fi
        if ! mounted && test -e "$LUN1"; then
            if test -z "$l1"; then
                printf '%s\n' "$SD_DEV" > "$LUN1" 2>/dev/null
                log "export SD as LUN1"
            fi
        fi
    else
        if test -n "$l1"; then
            printf '\n' > "$LUN1" 2>/dev/null
            need_remount=1
            remount_tries=0
            log "clear LUN1"
        fi
        if test "$need_remount" = 1; then
            if mounted; then
                need_remount=0
            elif test "$remount_tries" -lt 5; then
                mount_sd && need_remount=0
                remount_tries=$((remount_tries + 1))
            else
                need_remount=0
                log "SD remount failed"
            fi
        fi
    fi
    $B sleep 1
done
