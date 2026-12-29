#!/system/bin/sh
# SPDX-License-Identifier: MIT
# When Sony's USB mass-storage mode takes /contents as LUN0, lend the SD card as
# LUN1 too.  The system normally mounts the card at /contents_ext (NetEase only
# selects a folder inside it), so the card must be unmounted before the host can
# see it through the gadget.  When mass-storage
# mode ends, clear LUN1 and let Sony's StorageManager mount /contents_ext.
B=/system/xbin/busybox
LUN0=/sys/class/android_usb/android0/f_mass_storage/lun/file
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

while true; do
    func=$($B cat /sys/class/android_usb/android0/functions 2>/dev/null)
    usbstate=$($B cat /sys/class/android_usb/android0/state 2>/dev/null)
    l0=$($B cat "$LUN0" 2>/dev/null)
    is_msc=0
    case "$func" in
        *mass_storage*)
            if test -n "$l0" && test "$usbstate" = "CONFIGURED"; then
                is_msc=1
            fi
            ;;
    esac
    l1=$($B cat "$LUN1" 2>/dev/null)

    if test "$is_msc" = 1; then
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
            log "release LUN1"
        fi
    fi
    $B sleep 1
done
