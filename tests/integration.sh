#!/usr/bin/env bash
set -euo pipefail
BIN="$(cd "$(dirname "$0")/.." && pwd)/build/dvdmax"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
ffmpeg -v error -f lavfi -i testsrc2=size=720x480:rate=30000/1001 -f lavfi -i sine=frequency=440:sample_rate=48000 -t 1 -vf setsar=32/27 -c:v mpeg2video -c:a ac3 "$WORK/source.mkv"
printf '\n%s\n3\n' "$WORK/cancelled.mkv" | "$BIN" "$WORK/source.mkv" --size 1080p --engine lanczos
test ! -e "$WORK/cancelled.mkv"
"$BIN" "$WORK/source.mkv" "$WORK/output.mkv" --size 960x540 --engine lanczos --preview 1
test "$(ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=p=0 "$WORK/output.mkv")" = "960,540"
test "$(ffprobe -v error -select_streams a:0 -show_entries stream=codec_name -of csv=p=0 "$WORK/output.mkv")" = ac3
ffmpeg -v error -i "$WORK/source.mkv" -map 0:a:0 -c copy -f ac3 "$WORK/source.ac3"
ffmpeg -v error -i "$WORK/output.mkv" -map 0:a:0 -c copy -f ac3 "$WORK/output.ac3"
cmp "$WORK/source.ac3" "$WORK/output.ac3"
echo "Integration passed: conversion, aspect, original audio bytes, interactive cancellation"
