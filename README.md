# DVDMax

Interactive DVD restoration and upscaling for Apple Silicon. Native C++20 command-line application; no Python runtime. Pass the mounted DVD, its backup folder, a VIDEO_TS directory, an ISO, or a readable video file. No need to select individual VOBs.

## Installation

On Apple Silicon macOS, install Xcode (with a current macOS SDK) and Homebrew, then:

```sh
git clone https://github.com/caleb-mau/dvdmax.git
cd dvdmax
./install.sh --with-deps --with-engine
export PATH="$HOME/.local/bin:$PATH"
dvdmax doctor
```

The dependency installer installs lsdvd, checks for the FFmpeg dvdvideo demuxer, and builds a DVD-capable FFmpeg via the homebrew-ffmpeg tap if necessary. An existing conflicting Homebrew FFmpeg installation may require manual resolution; the installer does not unlink or remove existing software. To use your own DVD-capable FFmpeg, omit --with-deps and ensure it is on PATH. A C++20 compiler and make are required for source builds; prebuilt release archives include the C++ executable. The separately installed Swift native engine is pinned to upstream [metafx-upscale](https://github.com/tsonubin/metafx-upscale) commit e205fce523407477ab8051085f15103c055e410e; requires compatible Xcode, and Apple AI requires macOS 26+ and supported hardware. The engine is an external Apache-2.0 project, not bundled or authored by DVDMax. The installer copies its license notices.

## Prebuilt release

Download the platform archive from [GitHub Releases](https://github.com/caleb-mau/dvdmax/releases). Extract it and run `./install.sh --with-deps --with-engine` on Apple Silicon. The macOS executable does not bundle FFmpeg or the separately built Apple-native Swift engine. Linux builds support Lanczos for testing and automation only. On Linux, install FFmpeg/ffprobe and lsdvd using your package manager and run `./install.sh`.

## One-command wizard

```sh
dvdmax "/Volumes/MY_DVD"
dvdmax "/Volumes/MY_DVD/VIDEO_TS"
dvdmax "/Users/me/Movies/Old DVD Backup"
dvdmax movie.iso
```

The wizard discovers available titles via lsdvd (or DVD IFO title count and FFprobe), defaults to the longest known title, lets you select the resolution and engine, chooses restoration defaults, and proposes a destination in ~/Movies/DVDMax. Unknown durations are not guessed. If title metadata cannot be read, enter the title number manually. Choose a 10-second preview, open it with the default MKV player on macOS (VLC/IINA recommended), and approve a full conversion with the same settings. The source is never modified. Existing output is not overwritten without consent.

The output is MKV with HEVC video, original audio and bitmap subtitles where present, and full-title chapter metadata. Original menus and navigation are not recreated. DVDMax reads authorized, readable DVD-Video content; it does not bypass encryption. A standalone VOB may represent only a fragment.

## Automation

```sh
dvdmax convert ./VIDEO_TS movie.mkv --title 2 --size 8k --engine apple --download-model
dvdmax convert ./VIDEO_TS preview.mkv --size 4k --preview 10 --engine metalfx
dvdmax source.mkv comparison.mkv --non-interactive --engine lanczos --size 1080p
```

Options include --deinterlace auto/bob/film/off, --denoise, --bitrate (Mbps), --work-dir, --overwrite, and custom even WIDTHxHEIGHT within the 8K pixel budget. Automatic deinterlacing uses source flags; mixed cadence or misflagged sources may need review. Film mode is for hard telecine only.

## Engines and resolution

- Apple VideoToolbox ML: 4x temporal super-resolution, 10-bit HEVC, additional resampling to requested dimensions. First use may require an Apple model download.
- MetalFX Spatial: fast GPU scaler, 8-bit HEVC in the upstream engine.
- Lanczos: explicit non-AI fallback, VideoToolbox hardware HEVC on Mac or libx265 on Linux.
- MetalFX Temporal is not appropriate for DVD frames without game-renderer depth/motion inputs.

1080p, 1440p, 4K and 8K are bounding boxes. 4:3 remains 4:3, so 4K means 2880x2160 for such content. 8K is an output target, not a guarantee of native detail or hardware support. No silent downgrade.

## Pipeline and limitations

DVD title navigation (FFmpeg dvdvideo/libdvdnav/libdvdread), stream-copy extraction, deinterlacing/aspect/color correction, ProRes intermediate, native scaling/encoding, original track remux and output verification. Full DVD reads preindex chapters; previews skip this expensive step. A preview may omit tracks that do not appear in its time range. The verification checks resolution, pixel aspect, duration, track codecs/count, audio start offset and chapter count, not full-frame visual fidelity or all subtitle timestamps. Temporary files are removed on normal errors or Ctrl-C, but a long movie may need tens of GB of scratch storage and there is no mid-file resume.

Run tests with make test. C++ unit tests cover sizing, path detection, IFO count, restoration options and safe subprocess argument handling; CI also runs an interactive cancellation smoke test; physical discs, native engine builds, ML and 8K hardware encoding require end-to-end Mac verification.

References: [FFmpeg DVD navigation](https://ffmpeg.org/ffmpeg-formats.html#dvdvideo), [Apple MetalFX](https://developer.apple.com/documentation/metalfx), [native engine](https://github.com/tsonubin/metafx-upscale).

## Code formatting

Use clang-format with the checked-in `.clang-format` configuration:

```sh
make format
make format-check
```

Vendored third-party headers are excluded.
