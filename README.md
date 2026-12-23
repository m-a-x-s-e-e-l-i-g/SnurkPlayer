![SnurkPlayer artwork](assets/SnurkPlayer.png)

# SnurkPlayer

A standalone video player for Windows CE on little-endian MIPS. The first target is the original MediaNav. The firmware and the USB file browser live in [MAXmade](https://github.com/m-a-x-s-e-e-l-i-g/MediaNav-to-Evolution-Upgrade).

**Experimental. Test while parked or on a bench.** There is no motion interlock. Actual playback speed, sound routing and camera priority need testing on hardware.

## Launch API 1

Launch SnurkPlayer.exe with one unquoted UTF-16 path as the Windows CE command line, for example \MD\Video\My Clip.mp4. Only paths on the MediaNav USB mount are accepted. Tap the picture or press a key to exit. There is no file picker and the player never installs firmware.

Start with H.264 and stereo AAC-LC at 400x240. MP4 supports H.264, MPEG-4 Part 2 and MPEG-2 video with optional AAC-LC, MP3 or FLAC audio. AVI supports Motion JPEG, PNG, MPEG-1 and selected MPEG-4 Part 2 files. 720p downscaling is experimental. Use local, unfragmented files with at most one audio track. HEVC, VP9, AV1 and rotation metadata are unsupported.

## Build and test

On x86-64 Ubuntu with Python 3.12, curl, xz, make, gcc and binutils-mipsel-linux-gnu, use a Python virtual environment and run the following from the repository root.

    python -m pip install -r requirements.txt
    bash src/bundled/build-libs.sh
    python src/build_player.py
    python tests/test_bundled.py
    python tests/test_compatibility.py

The result is build/out/SnurkPlayer.exe. The tests execute MIPS instructions under Unicorn with simulated CE APIs. They compare decoded pictures and PCM samples with desktop FFmpeg. They cannot establish real-time performance. The toolchain may warn about differing ABI flags in the Zig runtime.

## Releases

A version tag such as v0.1.0-alpha.1 triggers a tested prerelease. A plain version such as v0.1.0 triggers a stable release. Each includes the Windows CE executable, the matching sources and dependency archives, and checksums. To package locally, run python package.py v0.1.0-alpha.1 after both test suites in a clean Git checkout.

## License

GPL-3.0. See [LICENSE](LICENSE) and [third-party notices](THIRD-PARTY.txt). The included codecs have separate patent considerations. No public distribution clearance is claimed.
