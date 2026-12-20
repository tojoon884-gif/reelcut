# ReelCut

ReelCut is a small Windows video editor for two jobs: **cutting sections out** of a video and **merging clips** into one MP4. It is a Qt 6 desktop app that uses ffmpeg for exporting. When the cuts allow it, the export is **lossless** (the streams are copied, not re-encoded).

## Download

Get the latest version from the [Releases page](https://github.com/tojoon884-gif/reelcut/releases/latest):

- **ReelCut-Setup-<version>.exe**: the installer. It also installs the Microsoft Visual C++ runtime if needed. `ReelCut-Setup-<version>.exe /CURRENTUSER` installs for your user only, without admin rights; this skips the runtime step.
- **ReelCut-windows-x64.zip**: the same files to unzip anywhere. Run `ReelCut\bin\reelcut.exe`. This needs the [Visual C++ runtime](https://aka.ms/vs/17/release/vc_redist.x64.exe).

**ffmpeg is not included.** ReelCut uses `ffmpeg.exe` and `ffprobe.exe` to read and export videos. Install them with `winget install Gyan.FFmpeg.Essentials`, or put both files next to `reelcut.exe`. Common ffmpeg builds are GPL-licensed, so they are left out of these downloads. See `installer/THIRD-PARTY-NOTICES.txt`.

## Build

You need:

- Visual Studio 2022 with "Desktop development with C++"
- Qt 6.5 or later for MSVC 2022 64-bit, with **Qt Multimedia** (this PC has `C:\Qt\6.12.1\msvc2022_64`)
- CMake 3.21 or later
- ffmpeg and ffprobe on the PATH (`winget install Gyan.FFmpeg.Essentials`)

Then double-click `build-windows.bat` or run it from a terminal. If Qt is somewhere else, set `QTDIR` first:

```bat
set QTDIR=C:\Qt\6.12.1\msvc2022_64
build-windows.bat
```

The result is `dist\ReelCut\bin\reelcut.exe`, with the Qt DLLs beside it. Copy the whole `dist\ReelCut` folder to use it elsewhere. ffmpeg is not bundled: it must be on the PATH, or you can put `ffmpeg.exe` and `ffprobe.exe` next to `reelcut.exe`.

## Making the installer

After `build-windows.bat`, run:

```powershell
.\installer\make-installer.ps1 -Version 0.1.0
```

It writes `installer\Output\ReelCut-Setup-0.1.0.exe` and `installer\Output\ReelCut-windows-x64.zip`. It needs Inno Setup 6 (`winget install JRSoftware.InnoSetup`) and the Visual C++ runtime installer that comes with Visual Studio 2022.

## Icon

The icon is a film strip cut in two, with an orange cut mark. Its source is `icons/reelcut.svg`. `icons/reelcut.ico` (16 to 256 px) is built into `reelcut.exe` through `src/reelcut.rc`, so Explorer, the taskbar and shortcuts show it. The PNGs in `icons/` are the window icon. After changing the SVG, regenerate the PNGs and the .ico with the `make_icon` tool, which is built when Qt Svg is installed, then rebuild:

```bat
set PATH=C:\Qt\6.12.1\msvc2022_64\bin;%PATH%
build\Release\make_icon.exe icons
build-windows.bat
```

If a shortcut still shows the old icon, Windows is showing a cached copy. Signing out and back in clears it, or you can run `ie4uinit.exe -show`.

## Use

**Help → Manual** (F1) has a short guide inside the app. Every command is in the **File**, **Edit**, **Playback** and **Help** menus, with its shortcut shown.

1. **Add clips:** use *File → Add clips…* (Ctrl+O), drop files on the window, or pass them on the command line (`reelcut.exe a.mp4 b.mp4`). The clips are exported top to bottom. Reorder them by dragging, or with *Move clip up* / *Move clip down*. **New session** (Ctrl+N, on the toolbar and in the File menu) clears all clips and cuts so you can start over. If you have edits that aren't exported yet, it asks first.
2. **Find the spot:** select a clip to preview it. Play/pause with **Space**, the *Play* button on the toolbar, or *Playback → Play*. Step one frame with **←/→**, or one second with **Shift+←/→**. Click or drag on the timeline to seek. The position line shows the time and the frame number.
3. **Mark a section:** press **I** for In and **O** for Out. The frame under the playhead when you press O is part of the section.
4. **Edit:**
   - **X**, *Cut out In–Out*, removes the section.
   - **K**, *Keep only In–Out*, removes everything outside it.

   Repeat as often as you like. **Ctrl+Z** undoes. *Reset clip* keeps the whole clip again.
   - **Speed:** to play a section faster or slower, mark it with I and O, then pick a speed in the **Speed** menu or from the *Speed of In–Out* button. The presets are 0.25×, 0.5×, 0.75×, 1×, 1.5×, 2× and 4×; *Custom speed…* takes 0.1 to 16. Video and sound both change speed, and the sound keeps its pitch. Choose 1× on a section, or *Speed → Reset speed of this clip*, to go back to normal speed.
5. **Check:** on the timeline, green is kept at normal speed, orange is faster and blue is slower (each labelled with its speed, such as "2×"), red is cut out, and the white ticks are keyframes. With *Preview edits* on, playback jumps over the red parts and plays the orange and blue parts at their speed, so you see roughly what the export will be.
6. **Export** (**Ctrl+E**): pick the output file and press *Export*. The line above the progress bar says before you start whether the export will be lossless or re-encoded, and why.

### Convert WebM to MP4

**File → Convert WebM to MP4…** converts one or more whole WebM files, without adding them to the clip list. Each MP4 is saved next to its WebM file with the same name (`a.webm` → `a.mp4`, or `a_2.mp4` if that exists), so nothing is overwritten.

The conversion always re-encodes, to H.264 (CRF 18) with AAC 192 kbit/s audio, because many players can't open VP8, VP9 or Opus in an MP4. It also works for recordings made in a browser, which often don't store their length; those show a busy bar instead of a percentage. Transparency is lost, because H.264 has none.

### Lossless or re-encode?

In the default mode (*Lossless when possible*), the editor copies the streams when it can. A copy keeps the original quality and is fast. Two things are needed for that:

- Every cut (the start and end of each kept part) is on a **keyframe**, or at the very start or end of a clip.
- All clips have the **same format**: codec, profile, resolution, pixel format, frame rate, and audio codec, sample rate and channels.

Otherwise it **re-encodes** to H.264 (CRF 18) with AAC 192 kbit/s audio. Re-encoded cuts are exact to the frame, and any mix of formats works. Clips are scaled and padded to the first clip's size and frame rate, and silence is added for clips without sound. *Always re-encode* forces this mode.

**Speed changes are always re-encoded.** When any section has a speed other than 1×, the whole export is re-encoded, and the window says so. In the export, video timing changes with `setpts`, and audio is stretched with `atempo`, chained for speeds outside 0.5–2. Clips without sound get silence of the new length.

**Snap cuts to keyframes** moves every cut of every clip outward to the nearest keyframe, so the export can be lossless. Kept parts only ever get a little longer, never shorter. If a whole cut lies between two keyframes, snapping undoes that cut; use re-encode for it instead. Videos with few keyframes (screen recordings, renders) can only be cut losslessly at those few points. The status bar says how much extra was kept, and Ctrl+Z undoes the snap.

How the lossless path works: each source file is split at the needed keyframes with ffmpeg's segment muxer (`-c copy`), and the wanted pieces are joined with the concat demuxer. ffmpeg's concat `inpoint`/`outpoint` options are not used, because with B-frames they let frames from past the cut leak into the output.

Temporary pieces go into a hidden `.reelcut-…` folder next to the output file. The folder is deleted when the export ends, and a failed or cancelled export leaves no output file behind.

## Command line

`reelcut_cli.exe` runs the same export code without a window, which is handy for scripts and tests:

```bat
reelcut_cli -o out.mp4 a.mp4 --cut 25-50 b.mp4 --keep 0-10
reelcut_cli --snap -o out.mp4 a.mp4 --cut 30-60
reelcut_cli --reencode -o out.mp4 a.mp4 --cut 10.5-20
reelcut_cli -o out.mp4 a.mp4 --speed 10-20:2 --speed 40-50:0.5
reelcut_cli --convert a.webm b.webm
```

Times are in seconds. `--cut`, `--keep` and `--speed A-B:SPEED` apply to the file before them. `--convert` writes an MP4 next to each file.

## Tested

These tests used copies of `t3_build_animation.mp4` (1080p30 H.264, 90 s, a keyframe every 8.33 s). Each output was checked with ffprobe (`-count_frames`) and decoded in full with ffmpeg; there were no errors:

| Edit | Mode | Result |
|---|---|---|
| cut 25–50 s (on keyframes) | lossless | 65.000 s, 1950 frames; frames at the join identical (MD5) to the source |
| cut 10–20 s (not on keyframes) | re-encode | 80.000 s, 2400 frames |
| cut 30–60 s + snap | lossless | 65.000 s, 1950 frames (cut became 33.3–58.3 s) |
| keep 0–25 + keep 75–90 merged | lossless | 40.000 s, 1200 frames |
| same with an AAC track, 3 parts | lossless | 73.33 s video, 2200 frames; audio within one AAC frame per join |
| 1080p30+audio merged with 720p25 silent | re-encode | 15.000 s, 450 frames, 1080p30, stereo |
| cut 10.5–80.2 s | forced re-encode | 20.300 s, 609 frames |
| In the window: cut frames 900–1800, snap, merge with a 2nd clip | lossless, then re-encode | 2:35, 4650 frames |
| 10–20 s at 2×, 40–50 s at 0.5× (with and without audio; also in the window) | re-encode | 95.000 s, 2850 frames, audio 95.000 s; output frames match the right source frames |
| 0–8 s at 4×, 80–84 s at 0.25×, 60–70 s cut | re-encode | 86.000 s, 2580 frames, audio 86.000 s |

## Known limits

- One video and one audio track are exported. Subtitles, extra audio tracks and chapters are dropped.
- With lossless export, audio can be off by up to one audio frame (about 20 ms) at each join, because audio is copied in whole frames.
- Lossless output goes to MP4 only with codecs MP4 can hold: H.264, HEVC, AV1, MPEG-4 or VP9 video, and AAC, MP3, Opus, AC-3, E-AC-3, ALAC or FLAC audio. Anything else is re-encoded.
- Speed preview uses the player's playback rate, so it is approximate; the export is exact. Very slow or very fast audio (below 0.5× or above 2×) can sound smeared.
- Edits are not saved as a project file; the edit list lasts until you close the window.

## License

ReelCut is released under the [MIT License](LICENSE). Copyright (c) 2026 Wonjoon Choi.

Third-party parts keep their own licenses; see `installer/THIRD-PARTY-NOTICES.txt`. Qt and its FFmpeg DLLs are LGPL and are linked dynamically. The `ffmpeg.exe` and `ffprobe.exe` programs are not included. ReelCut only starts them as separate programs, so their license (often GPL) does not apply to ReelCut itself.
