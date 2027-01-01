#!/bin/sh
# Small albums with known tempos and covers: make_music.sh <folder>
set -eu
rm -rf "$1"; mkdir -p "$1"; cd "$1"
click() { # bpm file [ffmpeg output options]: 40 s of short noisy beats
	b=$1 f=$2; shift 2
	mkdir -p "$(dirname "$f")"
	ffmpeg -v error -y -f lavfi -i "aevalsrc='(random(0)-0.5)*exp(-40*mod(t,60/$b))+0.2*sin(220*2*PI*t)*exp(-8*mod(t,60/$b))':s=44100:d=40:c=stereo" "$@" "$f"
}
cover() { ffmpeg -v error -y -f lavfi -i "color=$1:s=300x300:d=1" -frames:v 1 "$2/cover.jpg"; }
click 124 Blue/01.flac -metadata title="First" -metadata artist="Blöma" -metadata album="Blue One" -metadata date=2017-03-03 -metadata ORIGINALDATE=1997-09-22 -metadata genre=Electronic
click 124 Blue/02.flac -metadata title="Second" -metadata artist="Blöma" -metadata album="Blue One" -metadata date=1997
cover 0x2040d0 Blue
click 90 Red/01.wav; cover 0xd02020 Red
click 100 Tagged/01.flac -metadata BPM=172 -metadata title="Tag Wins" -metadata album="Tagged" -metadata artist="Someone"; cover 0x20a030 Tagged
ffmpeg -v error -y -i Tagged/01.flac -i Red/cover.jpg -map 0 -map 1 -c copy -disposition:v attached_pic -metadata:s:v comment="Cover (front)" ../art.flac   # the same song, now with a picture in it: macOS reads only a front cover
click 100 "Box/CD 1/01.m4a" -c:a alac -metadata title=A -metadata album=Box -metadata album_artist="The Box"
click 100 "Box/CD 2/01.m4a" -c:a alac -metadata title=B -metadata album=Box -metadata album_artist="The Box"
click 100 Aiff/01.aiff -write_id3v2 1 -metadata TBPM=133 -metadata title=C -metadata album=Aiff
ffmpeg -v error -y -f lavfi -i "sine=440:d=40" Drone/01.wav 2>/dev/null || { mkdir -p Drone; ffmpeg -v error -y -f lavfi -i "sine=440:d=40" Drone/01.wav; }
echo "not music" > Red/02.flac
mkdir Blue/@eaDir; cp Blue/01.flac Blue/@eaDir/   # Synology's own folder, not an album
find . -exec touch -t 202001010000 {} +   # settled: a folder that changed just now is looked through again at the next start
