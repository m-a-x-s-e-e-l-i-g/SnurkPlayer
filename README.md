![SnurkPlayer artwork](assets/SnurkPlayer.png)

# SnurkPlayer

A standalone video player for Windows CE on little-endian MIPS. The first target is the original MediaNav. The firmware and the USB file browser live in [MAXmade](https://github.com/m-a-x-s-e-e-l-i-g/MediaNav-to-Evolution-Upgrade).

**Experimental. Test while parked or on a bench.** There is no motion interlock. Actual playback speed, sound routing and camera priority need testing on hardware.

## Launch API 1

Launch SnurkPlayer.exe with one unquoted UTF-16 path as the Windows CE command line, for example \MD\Video\My Clip.mp4. Only paths on the MediaNav USB mount are accepted. The player never installs firmware. The MAXmade file browser supplies the file path.

## Controls

| Gesture | Result |
| --- | --- |
| Tap the picture | Show or hide the controls. They hide after four seconds during playback. |
| Tap the yellow button | Pause or play. Controls stay visible during pause. |
| Double-tap left or right | Jump back or forward ten seconds. The -10 and +10 buttons do the same. |
| Tap or drag the timeline | Preview the time, then seek on release. Seeking while paused keeps playback paused. |
| Tap minus or plus beside the meter | Adjust this player's audio level in ten steps. The system volume stays unchanged. |
| Tap the red X | Close the player and return to the launching application. |

Escape or Back closes the player. Space, Enter or the media play/pause key toggles playback. The arrow keys skip ten seconds. Hardware key routing depends on the head unit. The controls apply to built-in AVI and MP4 playback. If an MP4 needs the installed DirectShow fallback, touching the picture exits that limited playback mode.

## Continue watching

Select **Resume** to continue or **Restart** to clear the saved position. Closing the prompt preserves it. SnurkPlayer uses the USB path, file size, modification time and duration to recognize up to 100 videos. It saves the last presented picture every 30 seconds, on pause and on exit, including loss of foreground. It discards positions before 15 seconds and from 95 percent onward. Focus loss ends playback. It never brings itself back over a call or camera view.

The two small alternating files in `\Storage Card3\SnurkPlayer-0.dat` and `\Storage Card3\SnurkPlayer-1.dat` store numeric identifiers and positions. The player writes nothing to USB. If file timestamps or writable storage are unavailable, playback can continue without history. To clear all history, close the player and remove both files.

## Media

Start with H.264 and stereo AAC-LC at 400x240. MP4 supports H.264, MPEG-4 Part 2 and MPEG-2 video with optional AAC-LC, MP3 or FLAC audio. AVI supports Motion JPEG, PNG, MPEG-1 and selected MPEG-4 Part 2 files. 720p downscaling is experimental. Use local, unfragmented files with at most one audio track. HEVC, VP9, AV1 and rotation metadata are unsupported.

The standalone reader handles 32-bit file offsets, including offsets above 2 GiB. Maximum file size is 4 GiB minus two bytes. The MP4 movie index must fit within 8 MiB, use 32-bit chunk offsets and contain at most one million samples per track. The original MAX54 browser also has its own file size filter. For fast seeking use MP4 with regular keyframes, a sync sample table and an audio timebase matching the sample rate. AVI files without a usable classic index and interframe video without safe restart points may take longer to seek.

## Build and test

On x86-64 Ubuntu with Python 3.12, curl, xz, make, gcc and binutils-mipsel-linux-gnu, use a Python virtual environment and run the following from the repository root.

    python -m pip install -r requirements.txt
    bash src/bundled/build-libs.sh
    python src/build_player.py
    python tests/test_bundled.py
    python tests/test_compatibility.py
    python tests/test_controls.py
    python tests/test_history.py

The result is build/out/SnurkPlayer.exe. The tests execute MIPS instructions under Unicorn with simulated CE APIs. They compare decoded pictures and PCM samples with desktop FFmpeg. They cannot establish real-time performance. The toolchain may warn about differing ABI flags in the Zig runtime.

## Releases

A version tag such as v0.1.0-alpha.1 triggers a tested prerelease. A plain version such as v0.1.0 triggers a stable release. Each includes the Windows CE executable, the matching sources and dependency archives, and checksums. To package locally, run python package.py v0.1.0-alpha.1 after all four test suites in a clean Git checkout.

## License

GPL-3.0. See [LICENSE](LICENSE) and [third-party notices](THIRD-PARTY.txt). The included codecs have separate patent considerations. No public distribution clearance is claimed.
