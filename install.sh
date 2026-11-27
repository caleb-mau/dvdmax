#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
prefix="${DVDMAX_PREFIX:-$HOME/.local/bin}"
meta="$HOME/.local/share/dvdmax"
deps=0
native=0
for arg in "$@"; do
  case "$arg" in
    --with-deps) deps=1 ;;
    --with-engine) native=1 ;;
    *) echo "Usage: ./install.sh [--with-deps] [--with-engine]" >&2; exit 2 ;;
  esac
done
mkdir -p "$prefix" "$meta"
if (( deps )); then
  command -v brew >/dev/null || { echo "Install Homebrew first: https://brew.sh" >&2; exit 1; }
  brew install lsdvd
  if ! command -v ffmpeg >/dev/null || ! ffmpeg -hide_banner -demuxers 2>/dev/null | grep -E ' dvdvideo ' >/dev/null; then
    echo "Installing DVD-capable FFmpeg from the homebrew-ffmpeg tap."
    brew tap homebrew-ffmpeg/ffmpeg
    brew install homebrew-ffmpeg/ffmpeg/ffmpeg --with-dvd
    ffbin="$(brew --prefix homebrew-ffmpeg/ffmpeg/ffmpeg)/bin"
    "$ffbin/ffmpeg" -hide_banner -demuxers 2>/dev/null | grep -E ' dvdvideo ' >/dev/null || { echo "Installed FFmpeg lacks dvdvideo" >&2; exit 1; }
    printf '%s\n' "$ffbin" > "$meta/ffmpeg-bin"
  fi
fi
if (( native )); then
  [[ "$(uname -s)" == Darwin && "$(uname -m)" == arm64 ]] || { echo 'Native engine requires Apple Silicon macOS' >&2; exit 1; }
  command -v swift >/dev/null || { echo 'Install Xcode first' >&2; exit 1; }
  WORK=$(mktemp -d)
  trap 'rm -rf "$WORK"' EXIT
  git clone https://github.com/tsonubin/metafx-upscale.git "$WORK/engine"
  REV=e205fce523407477ab8051085f15103c055e410e
  git -C "$WORK/engine" checkout --detach "$REV"
  (cd "$WORK/engine" && swift build -c release --product metalfx-upscale)
  BIN=$(cd "$WORK/engine" && swift build -c release --show-bin-path)
  install -m 755 "$BIN/metalfx-upscale" "$prefix/metalfx-upscale"
  mkdir -p "$meta/engine"
  printf '%s\n' "$REV" > "$meta/engine/revision.txt"
  for file in LICENSE NOTICE; do [[ ! -f "$WORK/engine/$file" ]] || cp "$WORK/engine/$file" "$meta/engine/$file"; done
fi
if [[ -x ./dvdmax && ! -f ./src/main.cpp ]]; then
  install -m 755 ./dvdmax "$prefix/dvdmax"
else
  command -v make >/dev/null || { echo "Install Xcode command line tools or a C++20 toolchain" >&2; exit 1; }
  make -j2
  install -m 755 build/dvdmax "$prefix/dvdmax"
fi
printf 'Installed DVDMax in %s\nAdd to PATH: export PATH="%s:$PATH"\n' "$prefix" "$prefix"
PATH="$prefix:$PATH" dvdmax doctor || echo 'Doctor found a missing dependency; see README.'
