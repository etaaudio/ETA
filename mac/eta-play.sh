#!/bin/sh
# eta-play: play files or folders to the ETA receiver. For lossless files, `eta play` does this itself
# (no ffmpeg, a queue, gapless); this script remains for formats it refuses, such as MP3 and Ogg.
#   eta-play <file or folder>...     WAV plays unchanged (bit-perfect);
#                                    FLAC/MP3/M4A/AIFF/OGG/Opus are decoded with ffmpeg first.
# With etad installed and running, tracks go through it (eta play): no sudo, no interface to choose.
# Without etad, it uses the test sender eta-send-mac and needs root and the interface:
#   ETA_IFACE=en3 eta-play ...       (networksetup -listallhardwareports lists them)
# Ctrl-C stops (the stream closes cleanly).
set -u
here=$(cd "$(dirname "$0")" && pwd)
[ $# -gt 0 ] || { echo "usage: eta-play <file or folder>..."; exit 2; }
tmp=$(mktemp -d)

if command -v eta >/dev/null 2>&1 && eta status >/dev/null 2>&1; then
    mode=etad   # a second sender on the same Mac would confuse the receiver: use the daemon
    trap 'eta play --stop >/dev/null 2>&1; rm -rf "$tmp"' EXIT
    trap 'exit 130' INT TERM
else
    mode=send
    send="$here/../eta-sender/linux/eta-send/eta-send-mac"
    iface=${ETA_IFACE:-}
    [ -n "$iface" ] || { echo "etad isn't running: set ETA_IFACE to the Mac interface wired to the receiver, e.g. ETA_IFACE=en3 eta-play ..."; exit 2; }
    [ -x "$send" ] || make -C "$here/../linux" eta-send-mac >/dev/null || exit 1
    sudo -v || exit 1   # ask for the password once, up front...
    ( while sleep 60; do sudo -n true 2>/dev/null || exit; done ) &   # ...and keep it fresh through long playlists
    keep=$!
    trap 'kill $keep 2>/dev/null; rm -rf "$tmp"' EXIT INT TERM
fi

play() {
    f=$1
    case $(printf '%s' "$f" | tr '[:upper:]' '[:lower:]') in
        *.wav) wav=$f ;;
        *.flac|*.mp3|*.m4a|*.aif|*.aiff|*.ogg|*.opus)
            command -v ffmpeg >/dev/null || { echo "skip (needs ffmpeg): $f"; return; }
            wav="$tmp/track.wav"
            # Keep the source rate and depth; 24-bit for anything deeper than 16 (FLAC stays bit-perfect).
            bits=$(ffprobe -v error -select_streams a:0 -show_entries stream=bits_per_raw_sample,bits_per_sample -of csv=p=0 "$f" | tr ',' '\n' | sort -n | tail -n 1)
            codec=pcm_s16le
            [ "${bits:-16}" -gt 16 ] && codec=pcm_s24le
            ffmpeg -nostdin -v error -y -i "$f" -map 0:a:0 -ac 2 -acodec "$codec" "$wav" || { echo "skip (decode failed): $f"; return; }
            ;;
        *) return ;;
    esac
    echo "▶ $(basename "$f")"
    if [ "$mode" = etad ]; then
        eta play --file "$wav" < /dev/null >/dev/null 2>&1
        sleep 1   # let the play start before polling
        while eta status 2>/dev/null | grep -q '"playing": *true'; do sleep 0.5; done
    else
        sudo "$send" --iface "$iface" --file "$wav" < /dev/null 2>&1 | grep -E "error|failed|refused|doesn't list|gave up|WAV"
    fi
}

for arg in "$@"; do
    if [ -d "$arg" ]; then
        find "$arg" -maxdepth 1 -type f | sort | while IFS= read -r f; do play "$f"; done
    else
        play "$arg"
    fi
done
