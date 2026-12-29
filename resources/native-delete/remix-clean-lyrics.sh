#!/system/bin/sh
# SPDX-License-Identifier: MIT
# Remove sidecar lyrics whose audio no longer exists.
# One argument: clean only the lyrics for that audio file.
# No arguments: sweep /contents/MUSIC and /contents_ext/MUSIC for stale lyrics.
B=/system/xbin/busybox
AUDIO_EXTS="flac FLAC mp3 MP3 wav WAV dsf DSF dff DFF aac AAC m4a M4A wma WMA ogg OGG opus OPUS ape APE aif AIF aiff AIFF alac ALAC mka MKA wv WV tak TAK m4b M4B"

clean_lrc() {
    l=$1
    d=${l%/*}
    b=${l##*/}
    stem=${b%.*}
    keep=0
    for ext in $AUDIO_EXTS; do
        if test -f "$d/$stem.$ext"; then
            keep=1
            break
        fi
    done
    if test "$keep" -eq 0; then
        $B rm -f "$l" 2>/dev/null && printf '%s\n' "$l"
    fi
}

clean_for_audio() {
    a=$1
    d=${a%/*}
    b=${a##*/}
    stem=${b%.*}
    for suf in lrc LRC Lrc; do
        l="$d/$stem.$suf"
        if test -f "$l"; then
            clean_lrc "$l"
        fi
    done
}

if test $# -ge 1; then
    clean_for_audio "$1"
    exit 0
fi

for root in /contents/MUSIC /contents_ext/MUSIC; do
    test -d "$root" || continue
    $B find "$root" -iname '*.lrc' -print 2>/dev/null
done | while IFS= read -r l; do
    clean_lrc "$l"
done
