![SnurkPlayer artwork](assets/SnurkPlayer.png)

# SnurkPlayer

A standalone video player for Windows CE on little-endian MIPS. The first target is the original MediaNav. The firmware and the USB file browser live in [MAXmade](https://github.com/m-a-x-s-e-e-l-i-g/MediaNav-to-Evolution-Upgrade).

**Experimental. Test while parked or on a bench.** There is no motion interlock. A MAX57 test unit played video with sound. Playback can still stutter, and camera priority has not been verified. Close the player before driving.

## Screenshots

| Subtitles and audio tracks | Paused after seeking | Resume prompt |
| --- | --- | --- |
| ![English captions with the Dutch audio track](assets/tracks.png) | ![Paused MP4 with timeline and exit button](assets/pause.png) | ![Restart or resume from 18 seconds](assets/resume.png) |

These 800 × 480 captures use the MIPS executable with emulated Windows CE drawing calls. The subtitle font can differ on your unit. The frame counter belongs to the test clip.

In MAXmade, open **Media → USB → List**, then tap a video. Include a playable MP3 in the same folder so the stock music browser can find it.

## Launch API 1

Launch SnurkPlayer.exe with one unquoted UTF-16 path as the Windows CE command line, for example \MD\Video\My Clip.mp4. Only paths on the MediaNav USB mount are accepted. The player never installs firmware. The MAXmade file browser supplies the file path.

## Controls

| Gesture | Result |
| --- | --- |
| Tap the picture | Show or hide the controls. They hide after four seconds during playback. |
| Tap the yellow button | Pause or play. Controls stay visible during pause. |
| Double-tap left or right | Jump back or forward ten seconds. The -10 and +10 buttons do the same. |
| Tap or drag the timeline | Preview the time, then seek on release. Seeking while paused keeps playback paused. |
| Tap CC | Cycle through available subtitle files and Off. The label below CC shows the selected language or ON for an unlabelled file. |
| Tap the language and track number | Cycle through playable MP4 or MKV audio tracks at the current position. This button appears for two or more tracks. |
| Tap the red X | Close the player and return to the launching application. |

Escape or Back closes the player. Space, Enter or the media play/pause key toggles playback. The arrow keys skip ten seconds. Hardware key routing depends on the head unit. The controls apply to built-in AVI, MP4 and MKV playback. If an MP4 needs the installed DirectShow fallback, touching the picture exits that limited playback mode.

## Continue watching

Select **Resume** to continue or **Restart** to clear the saved position. Closing the prompt preserves it. SnurkPlayer uses the USB path, file size, modification time and duration to recognize up to 100 videos. It saves the last presented picture every 30 seconds, on pause and on exit, including loss of foreground. It discards positions before 15 seconds and from 95 percent onward. Focus loss ends playback. It never brings itself back over a call or camera view.

The two small alternating files in `\Storage Card3\SnurkPlayer-0.dat` and `\Storage Card3\SnurkPlayer-1.dat` store numeric identifiers and positions. Playback history stays on the unit. Optional diagnostics can write a report to USB. If file timestamps or writable storage are unavailable, playback can continue without history. To clear all history, close the player and remove both files.

## Subtitles and audio

Place a UTF-8 SubRip file beside the movie with the same base name, such as `Film.mkv` and `Film.srt`. Captions start enabled. The reader accepts a UTF-8 BOM, CRLF or LF and multiline text. It strips simple tags and shows one cue at a time. Use chronological cues and keep the file within 512 KiB and 8,192 cues. Long captions can be clipped. Glyphs depend on the installed CE fonts. For multiple languages, place `Film.en.srt` and `Film.nl.srt` beside `Film.mkv`. A plain `Film.srt` takes priority, followed by up to seven language files in directory order. CC skips unreadable files. There is no automatic translation or embedded subtitle support.

The player keeps a black strip behind the current caption and refreshes the text when it changes. It holds a line across gaps of up to 120 ms before the next cue. The audio button changes only the soundtrack.

Up to eight compatible audio tracks can be selected. The button shows the three-letter language code when present and the track number, such as ENG 2/2. MKV prefers the first supported default track. MP4 starts on the first supported track. Track changes reopen the decoder and audio device and can briefly interrupt playback. Volume stays with the head unit.

## Media

Start with H.264 and stereo AAC-LC at 400x240. MP4 and MKV use the bundled H.264, MPEG-4 Part 2 and MPEG-2 video decoders with optional AAC-LC, MP3 or FLAC audio. Use mono or stereo at 8 to 48 kHz. AVI supports Motion JPEG, PNG, MPEG-1 and selected MPEG-4 Part 2 files. 720p downscaling is experimental. Video and audio packets must each fit in 512 KiB. HEVC, VP9, AV1, AC-3, DTS and rotation metadata are unsupported.

- Use local files up to 24 hours long. The MP4 and MKV readers use 64-bit offsets for files below 1 TiB. The USB filesystem, driver and firmware can have lower limits. FAT32 caps individual files at 4 GiB minus one byte. Older MAX54 browsers only list AVI and MP4 below 2 GiB.
- MP4 needs an unfragmented movie with one local media extent and an index of at most 8 MiB. Both stco and co64 chunk offsets work. Limit each track to one million samples. For fast seeking include regular keyframes, a sync sample table and an audio timebase matching the sample rate.
- MKV needs a single local Matroska segment, duration and tracks before the first cluster, known cluster sizes, standard track time bases and uncompressed block headers. The player uses available video cues to jump near a seek target. A missing index or long keyframe intervals can slow seeking.
- AVI is limited to one classic RIFF. Files without a usable idx1 index or safe restart points can take longer to seek.
- Two shared 32 KiB buffers combine small reads for MP4 and MKV. Larger packets go directly to the decoder input buffer.

## Display

For decoded MP4, MKV and MPEG-4 AVI pictures the player requests a reusable RGB565 DIB and scales it with StretchBlt. This reduces colour precision to 16 bits. Devices that refuse the surface or the transfer use the original 24-bit CE imaging path. Motion JPEG and PNG continue to use CE imaging.

After three consecutive stretches of at least 45 ms, the player tries to expand the picture in memory and send the driver a 1:1 copy. This costs up to 750 KiB for a second surface. If allocation fails the original scaler stays active. The `scaled` counter in the playback report counts frames using this path.

With the controls visible, the player transfers only the visible picture above screen row 320 and skips colour conversion for the covered part of the DIB. The controls repaint when their content changes, including the elapsed second, seeking, touch input and window paint events. The original panel redraw remains available if the device cannot clip the drawing context.

Under sustained load, two late frames within half a second trigger a larger audio buffer and lighter H.264 filtering. Keyframes retain deblocking. Other frames can show more compression artefacts until the next keyframe. Normal filtering returns after 1.5 seconds without another late frame. If video stays behind, the player tries to show a picture every quarter second while catching up.

The build precomputes the fixed AAC dequantization and four Kaiser-Bessel window tables to reduce startup time on CPUs with software floating point.

## Build and test

On x86-64 Ubuntu with Python 3.12, curl, xz, make, gcc and binutils-mipsel-linux-gnu, use a Python virtual environment and run the following from the repository root.

    python -m pip install -r requirements.txt
    bash src/bundled/build-libs.sh
    python src/build_player.py
    python tests/test_bundled.py
    python tests/test_compatibility.py
    python tests/test_controls.py
    python tests/test_history.py
    python tests/test_media.py
    python tests/test_display.py

The result is build/out/SnurkPlayer.exe. The tests execute MIPS instructions under Unicorn with simulated CE APIs. They compare decoded pictures and PCM samples with desktop FFmpeg. They cannot establish real-time performance. The toolchain may warn about differing ABI flags in the Zig runtime.

## Releases

A version tag such as v0.1.0-alpha.1 triggers a tested prerelease. A plain version such as v0.1.0 triggers a stable release. Each includes the Windows CE executable, the matching sources and dependency archives, and checksums. To package locally, run python package.py v0.1.0-alpha.1 after all six test suites in a clean Git checkout.

## License

GPL-3.0. See [LICENSE](LICENSE) and [third-party notices](THIRD-PARTY.txt). The included codecs have separate patent considerations. No public distribution clearance is claimed.

## Rendering and playback diagnostics

The RGB565 renderer compares complete 16 by 2 pixel strips in the decoded YUV planes, including both chroma channels. It reuses the BMP fallback buffer to remember the last converted picture. With stable framing and an unchanged caption area, only a changed rectangle with exact scale boundaries needs to reach the screen. A repaint, seek, change of scale, or panel transition refreshes the visible area. High-motion footage temporarily bypasses comparison. The normal renderer handles unaligned, odd and downscaled input.

The build generates fixed-point AAC windows and MDCT factors and checks them against the hash of 9,328 values from the original MIPS decoder. Unknown transform sizes and scales retain FFmpeg's calculation. Rebuild the decoder libraries after changing the generator or the FFmpeg configuration.


The player opens PCM output 0 first and retries through the CE wave mapper if the format is refused. MediaNav handles its source selection and mute state outside the player. A successful write means the driver accepted the buffer. Only listening on the unit can verify physical output.

After repeated late frames, even-sized native-resolution pictures of at least 320 by 180 use one averaged colour sample per 2 by 2 block on the RGB565 path. Output still covers the same area. Normal resolution returns along with H.264 filtering after recovery.

If the USB drive already has a MAXmade logs directory, closing a movie attempts one small report in `MD\MAXmade\logs\snurk-XXXXXXXX.txt`. A filename collision or a write failure skips the report. It contains counters and timings without media names or content. Device 4294967295 denotes the mapper. The sampled PCM peak is measured before the mixer, and the reported clock position is relative to the last seek. Elapsed time includes pauses and startup. Drawing time includes subtitles and visible controls. The partial counter tracks cropped transfers. saved_pixels estimates the number of destination pixels those transfers avoided. No file is written per frame.
