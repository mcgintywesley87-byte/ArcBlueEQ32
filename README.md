# Arc Blue EQ32 (Tejas Blue Labs)

32-band 1/3-octave graphic EQ, VST3 + Standalone, JUCE 8 (pinned 8.0.17-security, JUCE 8 Starter licence).

- Bands: ISO 16 Hz ... 20 kHz, RBJ peaking biquads, Q = 4.318 (1/3 octave), +/-12 dB.
  Bands above 0.45 x sample rate are left flat (e.g. 20 kHz at 44.1 kHz).
- Input trim (-24..+6 dB, set by presets), EQ bypass (click-free crossfade).
- Master volume 0-200 %: linear gain pct/100 (100 % = 0 dB, 200 % = +6.02 dB, 0 % = silence).
- True-peak limiter, ceiling -1.0 dBTP: 8x oversampled detection (96 taps per phase, Kaiser beta 4,
  cutoff = Nyquist), 1.5 ms look-ahead, 100 ms release, 0.2 dB detection margin, sample clamp at the
  ceiling. Reports its latency to the host (~113 samples at 44.1 kHz). Measured (offline, 16x reference):
  full-band white noise through Late Night at 200 % = -1.06 dBTP (was ~0), band-limited noise and
  sines -1.15 to -1.2 dBTP.
- Stereo Levels (Standalone and VST3): L/R peak bars after the deck mix and before the limiter
  (amber-to-red fill, white peak-hold tick, 1.5 s hold then decay), a click-to-reset TRUE PEAK
  readout of the held max at the output (same 8x oversampled detector), a fixed CEILING of
  -1.0 dBTP, and a limiter lamp (amber while limiting, red and sticky when the ceiling is hit).
  Levels cross the audio/UI threads with atomics; the editor repaints the panel at 30 Hz.
  The oversized MASTER dial sits on the right of the same bay. The small header IN / OUT lights
  stay in the Standalone app.
- Header logo: Wes's wide one-line Tejas Blue Labs / ARC BLUE EQ32 artwork (Resources/logo.png, 1972 x 503
  RGBA, the black background keyed to transparency so it blends into the chassis). It is embedded with
  BinaryData, area-averaged once per display scale to the exact pixel size (sharp at 100 / 125 / 150 / 200 %)
  and drawn at 423 x 108 in the 112 px header. Preset / FLAT / EQ BYPASS and the OUTPUT picker + IN / OUT
  lights sit in a right-hand column of two rows (the preset row is vertically centred in the VST3, which has
  no output picker). Static, no animation. Standalone expanded height is 800.
- Standalone only: output-device guard + picker (Source/StandaloneBridge.cpp). The app never leaves its
  output on a virtual cable (CABLE ...), retries at 48 / 44.1 kHz if a device will not open, goes back to
  the preferred device when it returns, and logs to %APPDATA%\Arc Blue EQ32\audio-guard.log.
  Header button "OUTPUT: ..." picks speakers/headset; IN / OUT lights show whether signal arrives and leaves.
- Standalone only: top-bay media deck (Source/MediaDeck.cpp + MediaEngine.cpp). Open a file (button or
  drag-and-drop) or a web link, play/pause, stop, seek, time, deck volume, title/artist and source format
  (SRC rate vs OUT rate). libVLC 3.x is loaded at run time from the exe folder (libvlc.dll, libvlccore.dll,
  plugins\, lua\); its audio comes through libVLC's audio callbacks (16-bit S16N, resampled to the device
  rate), into a lock-free FIFO, and is mixed into the processor input before the EQ, so it gets trim, the
  32 bands, master and the limiter. Missing libVLC = "Media engine not found", the EQ keeps working.
  `--play <file or url>` on the command line starts playback. Log: %APPDATA%\Arc Blue EQ32\media-deck.log.
  The VST3 has no deck and loads no libVLC.
  - Video: libVLC vmem (RV32) frames -> thumbnail in the readout; VIDEO pill or double-click opens a
    resizable pop-out window (double-click / F = full screen, Esc = leave). Never opens by itself.
  - Queue: open menu (play files / add files / add folder / web link), drag several files or folders,
    prev / next (prev restarts if more than 3 s in), QUEUE n/m pill lists the queue, auto-advance once
    the previous track's buffered tail has played.
  - Tracks: matching subtitle files next to the media (Movie.srt, Movie.en.srt, .ass/.ssa/.vtt/.sub) are
    loaded automatically; TRACKS pill picks the audio track and subtitle track (or off) or loads a file.
  - Discs: Open menu > "Play disc" lists optical drives (letter + volume label, DVD video / audio CD).
    DVD plays via dvd:///X: (menus), falling back to dvdsimple:///X: (no menus) if that fails; audio CD via
    cdda:///X:. MENU pill (disc menu, else the title menu), < CH / CH > chapter pills, TRACKS > Disc /
    Title / Chapter pickers; in the video window use arrow keys + Enter (menu navigation), M = menu,
    PageUp / PageDown = chapters. Needs plugins\access\libdvdnav / libdvdread / libcdda (copied with the
    plugins folder). Audio goes through the EQ like everything else.
  - REC: records the final output (post-EQ, post-limiter, everything you hear) to a 24-bit WAV in
    Documents\Arc Blue EQ32\Recordings ("Arc Blue EQ32 YYYY-MM-DD HH-MM-SS.wav"), blinking REC light
    and elapsed time. Standalone only (not in the VST3).
- Presets: Resources/presets.json, embedded via juce_add_binary_data; `applyPreset(index)` always
  sets band gains + input trim, and never touches bypass or the limiter. Optional `master_percent`
  and `deck_volume_percent` fields, if present, also set the master dial and (Standalone only) the
  media deck volume; presets without those fields leave those controls alone.

Plugin codes: manufacturer `TjBl`, plugin `AB32`, bundle id `com.tejasbluelabs.arcblueeq32`.

## Polish update (Dec 2026)

- **Themed menus:** every menu, dropdown, dialog and (in the Standalone) the title bar, Options menu and Audio settings are glossy black with neon blue.
- **Resizable:** drag the corner of the Standalone or plug-in window (50 % - 200 %, aspect locked). **COMPACT** turns the app into a small ~460x196 strip (logo, preset box, transport, meters, master dial); **FULL VIEW** goes back. Size, compact mode and window position are remembered; the Standalone opens fully on a visible screen. Options menu: Compact/Full view, Fit window to screen, Normal size (100 %).
- **User presets:** the preset box has *Save changes*, *Save as new preset*, *Rename*, *Delete* (your own presets), *Reset to factory* and *Reset all presets to factory*. Stored in `%APPDATA%\Arc Blue EQ32\user-presets.json`; the built-in factory set is never modified. (`ARCBLUE_USER_PRESETS_FILE` overrides the location, used by tests.)
- **USB / SD:** the media deck has a **USB / SD** button listing removable drives; play or queue all the music and video on one, or pick files/folders on it. "Play disc / DVD" items only appear when the PC has an optical drive.

- **Always on top:** Standalone Options menu, right after "Normal size (100%)" - ticked when on, remembered, off by default. The window always has a taskbar button and is never hidden when another window takes focus.
- **Walnut trim:** glossy dark walnut veneer frame around the window and the media deck (drawn in code, no image files); thin trim in compact view.

## Build (Windows, VS 2022)

    cmake -B build -G "Visual Studio 17 2022" -A x64 -DARCBLUE_LIBVLC_DIR="C:/Program Files/VideoLAN/VLC"
    cmake --build build --config Release

Outputs: `build/ArcBlueEQ32_artefacts/Release/Standalone/Arc Blue EQ32.exe` and
`build/ArcBlueEQ32_artefacts/Release/VST3/Arc Blue EQ32.vst3`.
COPY_PLUGIN_AFTER_BUILD is off; copy the .vst3 folder to `C:\Program Files\Common Files\VST3` (admin) to install.
