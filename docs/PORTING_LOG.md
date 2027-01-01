# Porting log

Every JavaScript function in `reference/beatbench-web/` with its C++ location and status:
**todo**, **ported**, **verified** (tested against the web app), or **dropped** (with the reason).
The per-file tables are generated at the start of Phase 1 and kept up to date by hand.

## Where we are

- Phase: 0 (setup and skeleton)
- Next step: see the last entry in the journal below.

## Journal

### 2027-01-01 (0.1.12, not released)

The user found that the assistant only made "hardtekk" beats in the Graph, and that the title stayed "hardtekk".
- Beats as equations in any style, artist or mood (graph/Beats, `beatIdea`), a new function `since`, many more wordings, restyling,
  "another one", clearing and renaming by asking; `"beat"` and `"clear"` for online assistants.
- The graph starts empty, its title fits or is gone, a click on it names it, and a Clear button.
- Checked: 262 unit tests, 2 speed tests, 29 self-tests. Nobody has judged the beats by ear yet.
- "The windows lag behind": 94-128 frames/s and 9-14 ms behind the mouse before, about 210 and 4 ms now, also with the user's song of 31,369 notes
  (240 Hz screen). Measured with `--frames-selftest --drags [--mouse-hz n] [--project file] [--plugin-windows plugins.xml]`.
- "The volume knobs aren't working": they did reach the sound (`--knobs-selftest [--project file]` turns and drags them while it plays), but a
  move cost 8 ms in that song (1-2 ms now), and only 3 of its 13 channels were in the playlist, so most knobs had nothing to change. How the
  other tracks left the playlist is not known: importing the file again places all of them (`[.midifile]`, BB_MIDI_FILE).

### 2026-12-31 (0.1.11, released)

AI vocals: vocals/Pronounce (assets/speech.zip, tools/make-speech.py), vocals/AiVocal (Kokoro through ONNX Runtime, WORLD),
ui/AiVocalWindow, assistant/HelperVocals and the `aiVocal` action. Self-test: --aivocal-selftest --voices <folder>. By hand:
`[.voices]` (BB_VOICES, BB_VOICE_OUT, BB_VOICE_LINES) makes real vocals, `[.voicedownload]` (BB_VOICE_DOWNLOAD) does the real download.
Previews (`VoicesHome::preview`, only the newest waiting one is made; the model's speech is remembered, so effects and pitch are quick).
Names and other languages: data/voice/*.txt, tools/make-speech.py, vocals/OtherLanguages. "To your song": vocals/Perform (rhythm and
notes), `assistant::songFeel` (what the song is like). A speech recogniser understood nearly every word of 20 performed lines; notes
are a median 0.13 semitone off, and the loudest rise is 25 ms before the plan.
The Graph (F4), asked for with a video of a beat made only of equations: src/graph (Formula reads an equation, Graph makes the sound, the
notes and the examples), ui/GraphView, a looping clip in the engine, the assistant's `graph` action, `--graph-selftest`. In the self-test
the graph and the song were less than 0.001 beat apart, and drawing all curves took 7 to 11 ms (only when something changes).

Plug-in effects are placed by ticks and can be set alike (model/EffectPlaces, engine/LinkedPlugins, ui/EffectPlacesPanel, ui/PluginWindow). Tried with
the two test plug-ins only, not with commercial ones.

Plug-ins had no playhead: a stutter on a lead at 140 BPM repeated every 1.17 sixteenths (as at 120) instead of every one. They get the tempo,
position, bar and loop now (engine/SongTime), less the delay of the plug-ins before them. Found and measured with STACKS.

A channel can have a mix and plug-in effects of its own in a pattern (model/PatternMix, the mixer's "Only in ...").

Plug-ins are chips on the mixer's strips, with plain choices for what they affect. "Add all to the beat" in the Graph writes notes (graph/Voices).
The built-in helper reads, changes, writes and explains graphs (graph/Compose, assistant/HelperGraph). A line drawn where it is silent says so.

Not done: nobody has judged the vocals or the graph's sounds by ear yet. Next step: listen, then release 0.1.11 when asked.

### 2026-12-25 (0.1.10)

Drawing made cheap (ui/LayerCache: a window is kept as a picture, the playheads and meters are drawn on top), playheads that move
with the screen (MainComponent::onScreen), the sound picker (ui/SoundPicker), channels named after their sound
(`model::renameToSound`, `ownName`), the guide bringing its window to the front, and a part for one channel in the helper
(`partForOne`). Self-tests: --frames-selftest [--project <file>] (what drawing and edits cost; the window must be in view, Windows
draws nothing behind a full-screen game) and --picker-selftest.
Fixed on the way: many previews within one audio block could free one the audio thread was still reading.
Not done: nobody has used the picker with a mouse yet.

### 2026-12-24 (0.1.9)

The map of music (assistant/MusicMap, data/music, tools/make-music.py), the freeze (Autopilot on a background thread,
platform/SaveLater, `--smooth-selftest [--project <file>]`), glide on short notes, "split the lead into 4", "the same chords".
`[.helperread]` prints how a sentence is read; `[.musicnames]` with BB_MUSIC_LIST looks every artist up.
Not done: nobody has judged the new styles by ear yet. Next step: listen, then release 0.1.9 when asked.

### 2026-12-24 (0.1.8)

Offline AI (assistant/OfflineAi, io/Download, platform/HiddenProcess), vocal words and chops (data/vocals.json,
tools/make-vocals.py), the free plug-in library (data/plugins, model/FreePlugins, io/PluginInstall, ui/FreePluginsWindow) and
Finish the song (dsp/Loudness, dsp/MasterStage, mix/Finish, ui/FinishWindow). Self-tests: --freeplug-selftest,
--finish-selftest. `bb-tests "[.finishshow]"` prints what the finish does to 18 genres.
Not done: nobody has judged the finish, the vocals or the new styles by ear yet. None of the free plug-ins has been loaded
in Beatbench (the 61 one-click ones were downloaded, checked and unpacked only).

After the first 0.1.8 installer (not released): the new-project crash (Mixer strips are shared, `--new-selftest`), Clear all in the
rack, and the helper's longer requests (assistant/HelperSeveral). `[.helperspeed]` prints how long answers take. The Discord
setup script sends Discord's join messages to #welcome.

### 2026-12-24 (0.1.7)

The assistant: styles of artists and songs (assistant/HelperStyles), sounds that vary with the style, learning from a song
(assistant/SongFeel, platform/Loopback, dropped on ui/AssistantDock or with Listen), whole sentences
(assistant/HelperMeaning), channels that stay out of a part of the song (`leaveOut`), and Gemini on the free plan.
Self-test: --hear-selftest <song>. Scoring: tests/unit/HelperBench.cpp.
Not done: nobody has judged the new styles by ear yet, tried Listen with a song in a browser, or used a real Gemini key.

### 2026-12-23 (0.1.6)

Sampler reworked (pages, Save to new channel, pitch slice, ui/SamplerView), playhead drag in the playlist, stopping
browser sounds, a wider built-in helper (assistant/HelperCommands), the genre tutorial (assistant/Lesson,
ui/LessonPanel), layering and polish, and the `ascEnsure` fix. Self-tests: --smpedit-selftest, --smppitch-selftest, --seek-selftest,
--lesson-selftest [--genre=<id>] [--size WxH].
Not done: nobody has judged pitch slice, layering or the tutorial's beats by ear yet.

### 2026-12-23 (0.1.5)

Recorded instruments (engine/Instruments, `engReal`), All / Synthetic / Organic in the browser, sound menus by
kind (ui/SoundMenu), Check for updates (io/UpdateCheck), Report a problem and Discord in the ? menu, and
Glide (model/Portamento.h; VoiceMixer::Slide), and app/StutterWatch, which ends with a word about a computer that is too busy. Self-test: --sounds-selftest.
Not done: nobody has judged the recordings by ear yet; their pitch and loudness are measured only.

### 2026-12-20

- Environment checked with `tools/check-env.ps1`; installed Node.js LTS 26.15.1 and
  Visual Studio 2026 Community 18.13 (Desktop C++, ASan).
- Repository created; JUCE 8.0.18-security as a submodule; web app files copied to
  `reference/beatbench-web/` (23 files, SHA-256 checked against the artifact listing,
  artifact version 1797737417-41e8).
- Phase 0 skeleton: CMake presets (win-debug, win-release, win-asan), `bb_juce`,
  `bb_engine` (AudioEngine, TestTone), `bb_io` (WAV writer, AppPaths), the app window with
  Audio settings and a 440 Hz test tone, `bb-cli` (version, tone), `bb-tests` (Catch2),
  THIRD_PARTY.json, `licenses/` and `tools/check-licenses.ps1` as a CMake test.

- Phase 0 gate: Debug and Release build cleanly with /W4 /WX, 5/5 tests pass in both, the
  app opens and plays the test tone through WASAPI. **Open:** the tone through ASIO on the
  UR22mkII.
- ASIO is now always built in: Steinberg's SDK from `external/asiosdk` when present,
  otherwise the headers bundled with JUCE (user asked for both). Debug and Release rebuilt,
  5/5 tests pass, the app starts and closes cleanly.
- Driver installed and UR22mkII connected. New `bb-cli devices` and `bb-cli play-tone`.
  Through WASAPI the tone plays on the UR22mkII at 100% of real time, peak -12.00 dBFS.
  Through ASIO, "Yamaha Steinberg USB ASIO" does not load (no rates or buffers offered,
  "Device could not be opened"), while "FL Studio ASIO" loads fine, so our ASIO path works.
  Windows has not been restarted since the driver (and VS) install; both installers ask for it.
- After the restart the Yamaha driver loads, but opening it at a new sample rate failed
  ("Can't create i/o buffers", ASE_InvalidMode). With `BB_ASIO_DEBUG=ON` the driver log shows
  why: the rate change makes the driver send kAsioResetRequest, and it refuses buffers until
  it is reloaded. JUCE reloads on a timer that dies with the failed device. Fix: retry once
  with a fresh device after 600 ms, in `bb-cli play-tone` and in the app's startup.
  **Known gap:** changing the rate in the Audio settings dialog can still fail the first
  time (pick it again); handle it properly with the Settings audio page in Phase 3.
- **Phase 0 gate passed** (2026-12-20): Debug and Release build cleanly, 5/5 tests pass in
  both, and the test tone plays through ASIO on the UR22mkII: 48 kHz, 512-sample buffer,
  18.5 ms output latency, peak -12.00 dBFS. The app opens the UR22mkII over ASIO on its own.
- **Phase 1, task 1 done:** `bb_model` (`src/model/`). The project is a `juce::var` shaped
  exactly like the web app's `B.S` (a ValueTree layer comes with undo and the UI).
  `JsValue`: JavaScript semantics on `juce::var` plus our own JSON reader and writer,
  byte-identical to `JSON.stringify`. `SoundCatalog`: `data/sounds.json` embedded with
  `juce_add_binary_data`. `Project`: core.js lines 54-191 ported line for line (`migrate`,
  `voxFill`, `smpFill`, factories, `demo`, `blank`) and `readProjectText` (bare projects and
  saved bundles, as shell.js `loadAny`). Tests against golden output of the web app's own
  code (`tools/make-model-fixtures.mjs`): 8 `migrate()` cases and the demo song match byte
  for byte; 14/14 tests pass in Debug and Release. Function table: 8 verified, 6 ported.
- Phase 1, task 2 in progress. **Done:** `bb_dsp` with `AutomatedParam` (`src/dsp/`):
  spec-exact timeline (setValue, linear/exponential ramps, setTarget, value curves, cancel,
  cancelAndHold), cached closed-form segments, whole-sample time (sample k at k/sr), old
  events folded away so the fixed 64-event list never fills; 14 tests against the spec
  formulas, including X.hit and the release pattern. audio.js uses: Gain, BufferSource,
  Oscillator (sine/square/sawtooth/triangle/custom PeriodicWave, detune), WaveShaper (2x and
  4x oversampling), Biquad (bandpass, highpass, lowpass, highshelf, lowshelf, notch,
  peaking), Delay (max 2 s, 0.05 s, 0.06 s), Analyser, Splitter/Merger, DynamicsCompressor
  (glue, limiter, vocal comp), Convolver (one, the reverb), StereoPanner (one per strip).
- `Biquad` done (spec cookbook formulas, Chromium edge cases, per-sample coefficients while
  params move, 128-sample quanta; 4 tests: textbook gains, edge cases, response, moving
  frequency vs a per-sample reference).
- `Gain`, `StereoPanner` (spec mono/stereo rules), `Delay` (linear interpolation, minimum
  delay for feedback loops) and `WaveShaper` (spec lookup; 2x/4x with half-band resamplers:
  Blackman sinc, up 128 taps, down 256 taps, latency 128 / 192 frames) done with tests.
  **To verify** against golden renders: the resampler kernel sizes and alignment follow my
  reading of Chromium's UpSampler/DownSampler, not its source. **To optimise:** the
  resamplers shift their history every sample (use a ring buffer before Phase 2 load tests).
- `Oscillator` + `PeriodicWave` done: Chromium-style tables (4096 at 44.1/48 kHz, 36 ranges,
  a third of an octave each, Chromium's +1 range offset, mix of two tables, linear
  interpolation), built-ins normalised on the fullest table (a 100 Hz saw peaks near 0.95),
  custom waves with optional normalisation, start/stop, detune, audio-rate inputs.
  **To verify** against golden renders: built-in normalisation and the range offset.
  43/43 tests pass in Debug and Release.
- `Compressor` done: Chromium's DynamicsCompressorKernel as I know it (knee k solved for
  slope 1/ratio, 6 ms pre-delay, 32-frame divisions, adaptive release polynomial, sine warp,
  makeup (1/curve(1))^0.6, detector starting at 0 so the gain dips at start-up).
  **To verify** against golden renders (written from memory of Chromium's source).
  Divisions align to 128-frame quanta only when callers pass multiples of 128.
- `Convolver` + `Fft` done: Chromium's normalisation (-58 dB, x 44.1k/IR rate, RMS power,
  min 0.000125), stereo IR per channel, zero-latency uniform partitioned overlap-save in
  128-frame blocks (FIFO with one block of latency for other sizes). **To optimise:**
  non-uniform partitions if the 2.6 s reverb costs too much (about 1000 MACs/sample/channel).
- **Phase 1, task 2 done:** `BufferSource` (start/offset/duration, stop, k-rate playbackRate
  and detune, buffer-rate scaling, loops, linear interpolation) completes `bb_dsp`:
  AutomatedParam, Biquad, Gain, StereoPanner, Delay, WaveShaper (+ resamplers), Oscillator +
  PeriodicWave, Compressor, Convolver + Fft, BufferSource. `Analyser` moves to Phase 3 (meters).
  All tests pass in Debug and Release.
- **Phase 1, task 3 done:** `src/engine/Mixer` ports audio.js `build`, `strip`, `setDrive`
  and `syncE`: strips (shelves 180/5200 Hz, peaking 1100 Hz Q .8, drive 2x with its
  compensation gain, forced stereo, right-side width delay, StereoPanner, vol², reverb and
  delay sends after the fader), reverb bus (HP 220, LP 6500, 2.6 s seeded noise IR
  normalised, x .9), delay bus (read-then-write loop, LP 3200, feedback .38, out .7, time
  3/4 beat), master (width matrix, glue, clip pre-gain, 4x clipper, limiter, master gain).
  Parameters start at Web Audio defaults and `sync` moves them with the same setTarget time
  constants, as the web app does. WaveShaper without a curve now bypasses with no latency;
  Delay has read/write for loops. 59/59 tests pass in Debug and Release. **Later:** vocal
  chain (vchain/vset), sidechain (ascSync, duck), meters; strips are created in `sync`
  (allocates: make it real-time safe in Phase 2).
- **Phase 1, task 4 done:** `src/engine/Scheduler` ports grooveAt (all five grooves, the drunk
  hash), fire, stepSong (swing, automation, track mutes, clip offsets), stepPattern, applyAuto,
  the channel duck map and A.render's step loop, behind a `ScheduleTarget` (the mixer takes
  parameter calls, drives and ducks, with audio.js `env`). `Transport` ports start, seek and
  tick (pattern wrap, song loop). Golden check: `tools/make-scheduler-fixtures.mjs` lifts the
  web app's own scheduler functions out of audio.js and runs them on six projects; the C++
  output matches event for event (triggers, params, drives, ducks). core.js song queries
  (autoAt, songLen, clipLen...) are in the model. 63/63 tests pass in Debug and Release.
  **Later:** automatic sidechain (ascHit, rhythm), metronome, audio clips (vocal takes).
- **Phase 1, task 5 done:** the 14 legacy sounds. `engine/VoiceGraph` is a per-note Web Audio
  graph (oscillators, buffer sources, biquads, gains, shapers; audio and audio-rate param
  connections; topological order; built off the audio thread, process() allocation-free);
  `engine/Voices` ports `legacy()` and `trig()`'s dispatch; `engine/RenderOne` ports
  `A.renderOne`. Golden check: `tools/reference-server.mjs` + `tools/render-reference.html`
  run the web app's own `renderOne` in Chromium (the built-in browser pane), 24 runs per sound;
  `bb-cli golden-metrics` measures them into `tests/fixtures/sounds/legacy-44100.json`;
  `bb-cli compare-sounds` and `GoldenSoundsTests` render natively and compare. All 14 pass:
  loudness within 0.73 dB (most 0.05), centroid 0.2%, tail 0.2%. Noise sounds need averaging:
  two native seeds alone differ by 2-4 dB in single 5 ms windows.
  Two **Chromium behaviours** found and reproduced: (1) in the quantum where an oscillator starts,
  its frequency/detune values are read from the quantum's first frame, so events at the start
  arrive min(offset, 128 - offset) frames late (measured on 11 start positions); (2) a buffer
  source's start offset is rounded to a whole frame. These also confirm the wavetables and
  their normalisation match Chromium (tonal sounds within 0.02 dB).
  To regenerate: `preview_start reference-server` (`.claude/launch.json`), open
  `/tools/render-reference.html?set=legacy&runs=24`, then `bb-cli golden-metrics reference\renders\legacy-44100 tests\fixtures\sounds\legacy-44100.json`.
- **Phase 1, task 6 done:** `engine/SongRender` ports `A.render` (mixer sync at 0, duck gains at base, the whole range scheduled up front, voices built just before their block) and the export's
  level rule; `VoiceMixer` splits building voices (allocates) from playing them (doesn't);
  `bb-cli render` writes WAV (16/24/32-bit; MP3 later); `bb-cli compare-song` compares with the
  browser. `dsp::JsRandom` (mulberry32) is the engine's Math.random: with `?seed=N` the reference
  page seeds the browser the same way, so the reverb impulse, noise and offsets match exactly.
- Chromium behaviours found while matching the demo song sample for sample (to about -63 dB): the
  delay feedback a 128-frame block late per pass; a stereo DelayNode reading its delay-time
  automation once per channel (gliding at double speed); oscillators reading parameters from the
  wrong frame of their start block; sub-sample starts only without automation; the compressor's
  detector starting at 0 (gain dip at start-up). **The user decided** (docs/DECISIONS.md): never
  reproduce a browser defect. All five are now correct behaviour instead; kept are the real
  behaviours (buffer-source offsets on whole frames, sub-sample starts, wavetables, compressor).
  Deliberate differences from the web app: bass attack and keys timbre (oscillator defect), delay
  echoes 128 frames earlier per feedback pass, no compressor dip at the start.
- **Phase 1 gate passed** (2026-12-20): Debug and Release build cleanly, 71/71 tests pass in both.
  The web demo song renders natively: against the browser's seeded export, energy within 0.06 dB,
  centroid 1.6%, tail 0.5%, 93% of 5 ms windows within 1.5 dB (the rest: the deliberate
  differences and attacks crossing window edges). The 14 legacy sounds pass the golden check (12
  strictly; bass and keys with the deliberate differences). Playing the whole demo song allocates
  nothing (counting allocator). Render speed: 5x real time (to improve in Phase 2: float FFT
  convolver, ring-buffer resamplers). Debug test run takes about 4 minutes (golden renders).
- Correction: Phase 2 in the plan is the **full sound library** (ENGINES.md, every engine ported,
  golden renders for all sounds, an A/B debug panel), not the live engine.
- **Phase 2, task 1 done:** `src/engine/Engines.cpp` ports `vctx` (envelopes, bends, LFOs, tremolo,
  clicks, the sat/crush/vlp/vhp post-stage, the level fade) and all 14 engines line for line (kick,
  e808, snare, clap, metal, membrane, noisy, va, fm, organ, ks, modal, vox, fx), including the
  Karplus-Strong and vinyl buffers. VoiceGraph gained LFO-driven filter frequency; custom periodic
  waves (pulse, organ drawbars). `docs/ENGINES.md` is generated by `tools/list-engines.mjs`.
- Golden renders for all 488 sounds: the browser's `renderOne` with Math.random seeded
  (`render-reference.html?set=all&seed=1`), measured into `tests/fixtures/sounds/all-44100-seed1.json`.
  **466 pass**; **22 are deliberate differences** (`tests/fixtures/sounds/deliberate-differences.json`):
  16 FM sounds, 4 unison pads and basses, legacy bass and keys, all shaped by Chromium's oscillator
  defect. Proven by a temporary local build with Chromium's oscillator behaviour put back: all 22
  then pass (that build was not kept). One real bug found and fixed on the way: wavetables must keep
  partials up to and including the cut-off (high sines were silent). `[slow]` golden tests run in
  Release only; 72/72 Release, 70/70 Debug.
- **Phase 2, task 2 done:** golden renders for all 488 sounds (above) and the **Sound A/B debug panel**
  in the app (`src/app/SoundAbPanel`): every sound, search, "only the deliberate differences",
  Browser / Native / A/B (browser render, a 0.3 s gap, then Beatbench's) through the open audio
  device, with the reason shown for each deliberate difference. It finds the browser renders in
  `reference/renders/all-44100` above the program. `AudioEngine` gained a lock-free one-shot clip
  player. 73/73 tests in Release.
- Build note: the Debug `bb_engine.lib` twice came out corrupt (LNK1235); deleting it and building
  again fixes it. Defender's log shows no detection in the repository; real-time protection and
  tamper protection are on and Defender has group-policy settings, so an exclusion is the user's
  (or their admin's) call, not changed here.
- A/B panel follow-up: the user found nothing happening; clicking a sound now plays its A/B, the
  buttons sit at the top, a status line explains silence, and `Beatbench.exe --ab-selftest <id>`
  checks playback without clicking (kick peak 0.62 through the UR22mkII).
- **Phase 2 gate passed** (2026-12-20): 466 of 488 sounds pass the golden check; the user listened to
  the 22 deliberate differences in the A/B panel and accepted them ("They're fine, go on").
- **Next step:** Phase 3, UI shell (plan ids: list `mpdn4es4nd9.34387`, items `.34388` look-and-feel,
  fonts, toolbar, LCDs, knobs, faders, meters; `.34448` window manager with snapping and pinning,
  browser, assistant dock placeholder; `.34527` hints, tooltips, toasts, keyboard map, Settings).
  Gate: screenshots of the empty workspace match the web app; every window opens, moves, snaps,
  pins. Notes from the plan's "Native UI" section:
  - Tokens (style.css): bg0-3 #171a20 #1d2128 #242932 #2c323d, line #353c48, ink #dfe3ea, dim
    #929bad, mint #5fd6bd (accent; other shades are color-mix of it, port the mix), coral #ff7a85,
    sun #f0c66e; buttons gradient #3a414e→#323844, border #485060, radius 6, heights 32/28/26; LCD
    gradient #0e1115→#14181d, mint Space Grotesk 600 17px; Inter 14px base; rows 36 px.
    `BeatbenchLookAndFeel` draws buttons, knobs, faders, combos, editors, menus, scrollbars, tips.
  - Layout: toolbar (logo, hint LCD, transport, master knob + meter, window buttons, undo/redo,
    Project, Export, Settings, Help); browser left 224 px; workspace with floating windows and a tab
    strip; assistant dock right 344 px.
  - `FloatingWindow` + `Workspace` port shell.js: title-bar drag, resize from every edge/corner,
    snapping to workspace and windows (Alt = free), double-click edge stretches; pin (several,
    a pinned window never hides another pinned one, mint line + mint dot on its toolbar button,
    right/Shift-click pins), maximize, close, F5-F9, layout saved per user.
  - Widgets: Knob (drag, Shift fine, double-click reset, wheel if enabled, right-click Automate),
    Fader, Meter, Lcd, NavStrip, SegmentedButtons, ColourChip. Hints from `data-h`, guide ids
    from `data-g` (index.html). Direct2D, one 60 fps VBlankAttachment; test at 100/150/200%.
  - Fonts (user OK'd the download, 2026-12-20): `assets/fonts/` holds Inter 4.1 Regular, Medium,
    SemiBold (from the official v4.1 release zip, extras/ttf) and Space Grotesk Medium and Bold (official
    repo, fonts/ttf/static; there is no static 600, Bold stands in). Licences `licenses/Inter-OFL.txt`,
    `licenses/SpaceGrotesk-OFL.txt`; THIRD_PARTY.json updated (licence check passes, 14 components).
    Embedded with `juce_add_binary_data` (`bb_fonts`, namespace FontData).
  - Task 1 in progress: `src/ui/Theme` (colour tokens, CSS color-mix, the embedded faces, and
    `BeatbenchLookAndFeel`: Inter for every default font, bold = SemiBold, buttons with the web
    gradient/border/radius 6, knobs with an accent value arc, faders) is the app's default look
    (Main.cpp). `src/ui/Widgets` done (builds): `Lcd` (.lcd), `TempoLcd` (drag/scroll/double-click to
    type, Shift fine), `Knob` (drag, Shift fine, double-click reset), `StereoMeter` (.mm),
    `IconButton` (.tb with the index.html SVG icons, pinned dot, #play.on coral), `ModeSwitch`
    (.psw), `Logo`. `src/ui/Toolbar` done: the web app's header (icons generated from index.html by
    `tools/extract-icons.mjs` into `src/ui/Icons.h`), the hint LCD shows the data-h text under the
    mouse, Settings opens the audio settings for now; the window is 1560x900 (the toolbar needs about
    1500 px; **to do:** wrap it onto two rows when narrower, as #top's flex-wrap; the hint LCD's
    font is small). Task 2 source: shell.js lines 174-410 (restack, hides, defaults, place, pickFront,
    updBtns, buried, tabs, B.win, B.side, fitWins; EOUT 7 / EIN 5 / ECOR 16 / SNAP 9, MIN sizes,
    edgeAt, showEdge, snapLines, snapTo, resizeWin, stretchWin, title-bar drag), WINS at line 5.
    Task 2 logic done: ``src/ui/WindowLayout`` (bb_ui_logic, 5 tests) ports all of it.
    Task 2 window manager done: `src/ui/Workspace` (one `FloatingWindow` per id, title bar 32 px with
    drawn pin/maximize/close icons, mint line when pinned; drag, resize from every edge and corner,
    snapping, Alt free, double-click edge stretches, double-click title maximizes; layout saved to
    %APPDATA%\BeatbenchNative\layout.json). Toolbar window buttons toggle, Shift- or right-click pins,
    mint dots; F5-F9 toggle; Help menu has "Debug" (F12: the old device info, test tone, meter and
    sound A/B panel in their own window) and "Reset the window layout". Checked in the running app
    with real mouse input (drag moved the rack exactly; pinned rack stays above a clicked playlist).
    79/79 Release, 77/77 Debug.
    Build note (2026-12-20): Debug static libraries kept coming out corrupt (LNK1235, `bb_engine.lib`
    three times, then `bb_model.lib`). The user then added a Defender exclusion for
    `C:\Dev\BeatbenchNative\build`. Watch whether LNK1235 comes back; if it does, Defender was not
    the cause (next suspects: lib.exe on large /Zi objects, /bigobj).
    **Task 2 done:** `src/ui/Browser` (224 px: search; Sounds by the 20 categories from
    data/sounds.json, opening and closing, a search lists up to 60 matches; Patterns of the open
    project, which is the demo song for now; the 8 built-in Grooves; clicking a sound previews it at
    the device rate, level .64 as A.preview) and `src/ui/AssistantDock` (344 px placeholder: header,
    Clear, close, input and Send, which explains the assistant comes in Phase 7). Both toggle from the
    toolbar; their state and the open categories are saved in %APPDATA%\BeatbenchNative\ui.json.
    SoundCatalog gained categories(), inCategory(), search() and builtInGrooves() (+ test). Checked
    in the running app (Kicks opened, Kick previewed, state saved). 80/80 Release, 78/78 Debug.
    **Task 3 done:** `tools/extract-settings.mjs` -> `data/settings.json` (B.CFG0 defaults, SECS, ITEMS,
    ACCENTS, KEYS); `model/Settings` (defaults, saved values in settings.json, change notices, reset);
    `ui/SettingsPanel` (dialog over the app: search, the 10 sections, rows with segmented buttons,
    switches, sliders, accent swatches; Shortcuts list; About; Start over; Audio device opens the
    device dialog; mics/presets/storage/My sounds rows wait for their features) and `ui/Toast`.
    Applied now: accent (whole app recolours), Help on hover (hint LCD / tooltips / both), knob
    speed and scroll wheel, position display; the rest are saved and take effect with their
    features (a toast says so). Keyboard map on the top-level window (gets keys even with nothing
    focused): Ctrl+, Space, L, Ctrl+Z/Y/Shift+Z, ?, F5-F9, F12; pin messages are toasts. Checked in
    the running app (gear, swatch saved, Esc, Ctrl+, and L). Note for test scripts: synthetic
    modifier keys need ~80 ms between down and the key, or JUCE reads the modifier as up.
    LNK1235 did not come back in the first Debug build after the Defender exclusion.
    81/81 Release, 79/79 Debug.
    Gate fixes: the buttons of open windows are lit (.act) and the toolbar wraps onto a second row
    below about 1500 px, as #top's flex-wrap. LNK1235 did not come back in three Debug builds.
- **Phase 3 gate** (2026-12-20, reported to the user): `docs/screenshots/phase3-web-1560.jpg` (the
  web app at 1560x900 in Chromium) next to `phase3-native-1560.png` and `phase3-native-1200.png`.
  Toolbar, browser, assistant dock and window frames match; window contents (channel rack steps,
  playlist tracks, the assistant's helper and suggestions) come in Phases 4 and 7; the browser's
  My sounds row and Browse all come with the sampler and sound picker. Windows open, move, snap and
  pin (WindowLayoutTests + checks with real mouse input). 81/81 Release, 79/79 Debug.
- **Phase 4: Editors** (plan items: list `mpdn4es4nd9.34703`; `.34704` channel rack and inspector,
  piano roll with lanes and tools, playlist with clips, loop and automation lanes, overview strips,
  mixer; `.34837` undo on every edit). Gate: the user builds a beat from scratch, arranges it and
  mixes it without touching the web app, so Phase 4 also needs **live playback**. Plan architecture
  (Backbone section): message thread owns UI, project, undo, the snapshot compiler; `SongCompiler`
  flattens the project into an `EngineSong` (per-pattern events in steps, clips, automation,
  channel params, sidechain), rebuilt on change (debounced to one per frame), handed to the audio
  thread by an atomic pointer swap, old snapshots freed on the message thread; knob/fader moves go
  through a lock-free parameter FIFO (E.RT overrides); a sample-accurate scheduler walks events per
  block; preallocated voice pool (256, oldest-first stealing; a playhead jump fades voices over 15
  ms as cutVoices()); meters via lock-free ring buffers read by a 60 fps UI timer.
  - **Done:** `model/ProjectState` ports core.js undo exactly (JSON snapshots, B.commit / c1 /
    endGesture / undo / redo / restore, no-op steps skipped, limit from the `undo` setting; +test).
    The app holds the open project there (the demo song, as the web app opens it); toolbar
    undo/redo and Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z work with "Undone" / "Nothing to undo" toasts.
    82/82 Release.
  - **Live playback done:** `engine/LivePlayer` (render-ahead thread, 40 ms, lock-free ring read by
    AudioEngine; see DECISIONS). Play/stop/Space, the position LCD (bar:beat:step heard), tempo LCD,
    Pat/Song and the master knob edit the project through `edit()` (undoable; drags are one step).
    `Beatbench.exe --play-selftest` plays 4 s and reports: peak 0.79, step 31.8 (expected ~32).
  - **Open issue (Debug builds):** LNK1235 "corrupt or invalid COFF symbol table" on a Debug static
    library (bb_engine.lib most often) still happens now and then, also with the user's Defender
    exclusion for build\ and with each archive deleted before it is written (PRE_LINK). Building
    again fixes it. Next try: embedded debug info in Debug (CMAKE_MSVC_DEBUG_INFORMATION_FORMAT
    Embedded, /Z7; needs a full Debug rebuild), in case parallel compiles writing one PDB through
    mspdbsrv corrupt objects.
  - **Channel rack (first part) done:** `ui/ChannelRack` in the rack window: a bar (previous/next
    pattern, pattern name, New, + Add channel with a category > sound menu) and a row per channel
    (on/off light, right-click solos; pan and volume knobs; insert number; name button selects and
    plays it; step cells as rack.js: click toggles, drag paints, right-click erases, Shift-click
    soft hit 50%, wheel over a lit step changes velocity in tenths; channels with notes show a mini
    piano roll), drawn from style.css. Every edit goes through ProjectState (undoable). Checked in
    the app: a click lit a step, Ctrl+Z took it back.
    Keyboard fixes: clicks on things that take no typing give focus back to the main view (a text
    box no longer keeps the shortcuts); Ctrl+letter can arrive as its control code (Ctrl+Z = 26),
    now mapped back to the letter.
  - **Rack, second part done:** channel right-click menu (rename, change sound, clone, move up/down,
    delete with an Undo toast, Steps: shift, reverse, fill every 2/4/8, accent, humanize, reset,
    clear); pattern bar: Clone, Rename, length 1-16 bars, groove, swing knob.
  - **User preference (2026-12-21):** just proceed when there is no real decision; plan installs
    and downloads need no OK (still stop for admin/licence prompts, gate listening, usage limits).
  - **Piano roll notes (roll.js):** HI 96, LO 24, key column KW 64, velocity lane VH 84, FREE .125
    (off-grid step), note row RH 16 (Alt+scroll 8-40), step width SW = clamp(max(14, (view-6)/len) *
    zoom, 4, 240); background: rows #282d36 (white) / #20242c (black), C rows line #3a4253, step
    lines #5d6679 (bar) / #3b4252 (beat) / #2a2f39; notes in the channel colour, alpha .55+.45*v,
    radius 4, a light top line, a dark grip at the right end, the note name when wider than 36 px,
    selected notes in the accent with a #e9fffa outline; other channels' notes as ghosts
    rgba(255,255,255,.07); keys: white #d8dce3, black #1a1d23 at 62% width, C labels.
  - **Piano roll (first part) done:** `ui/PianoRoll` in the roll window, for the selected channel
    (S.sel) in the current pattern: keys (click hears the note), grid with ghosts of other channels,
    draw tool (click adds a note of the last length, drag moves with snap, drag the right end resizes,
    right-click/drag erases, Alt = 1/8 step), velocity lane (drag sets velocities), scroll / Shift
    sideways / Ctrl zoom at the mouse / Alt row height. Notes are heard at their pitch (channel tune
    added). Checked in the app (Bass line notes and velocities shown).
    Scroll to the channel's notes when the channel or pattern changes (or the roll is first shown):
    checked in the app (the Bass line opens centred on A2-C3).
    **Selection done and confirmed** (`Beatbench.exe --roll-selftest`: Ctrl+A, Up raised all 7 notes a
    semitone, one undo restored them): Ctrl-click toggles a note,
    Ctrl-drag box-selects (Ctrl+Shift adds), dragging a selected note moves the group, and with the
    roll in front: Ctrl+A / Ctrl+D, Delete, arrows nudge (Shift: octave / beat), Ctrl+C/X/V (paste
    where they came from), Ctrl+B duplicates after the selection (rounded up to a beat). Selected
    notes show in the accent with a light outline. Coordinate-click checks are flaky (first clicks
    get lost): prefer scripted self-tests (--play-selftest, --roll-selftest, --ab-selftest).
    **Tools menu done** (button above the keys; Ctrl+Q): quantize starts, quantize starts and
    lengths, humanize, legato, strum, octave up/down, on the selection or all notes, one undo step;
    --roll-selftest confirms Ctrl+Q (0.375 -> 0). **Testing rule:** no synthetic mouse/keyboard
    input (the user games on another monitor): use --*-selftest modes only.
    **Next:** slice
    tool
    (box select, Ctrl-click, Ctrl+A/C/V/B, Delete, arrows), slice tool, tools menu, pitch lane,
    playhead; double-click a rack name opens the roll.
  - **Playlist notes (list.js, 642 lines):** RU 26 ruler, AH 46 automation lane, TLW 112 track names;
    bar width BW = 64 * zoom (zoom .125-8), step sw = BW/16, track height TH 50 (Alt+scroll 28-140);
    W = S.bars * BW; rows #242932 / #272c36 alternating with a #1d2128 line; lanes #1e2229 / #20252d;
    lines: steps #252a32 (sw >= 12), beats #2b303a (BW >= 32), bars #4a5265 every 4 else #323846.
    Ruler #1a1e25, loop range accent .28, bar numbers 500 13px (#c9ced8 every 4, else #7d8596;
    labels every 1/4/8/16 bars by zoom), the start marker an accent triangle at S.start * BW.
    Clips: x = s*sw+1, y = RU + t*TH + 3, w = len*sw-2, h = TH-6; body pattern colour at .24 alpha
    (.34 hovered), a 17 px header in the colour with the name in #10131a 600 13px (" ·" when trimmed
    or offset), mini events below (patEvents), white lines at pattern repeats, the current pattern
    outlined white .85, muted tracks at .35. Functions: geom, drawBg, drawRuler, patEvents, drawClip,
    drawAudioClip, draw, drawLane, tracks, chips, pickClip, sliceAt, boxSelect, onMove, end,
    zoomX/Y, fit, copy/paste/dup/delClips, key.
  - **Playlist (first part) done:** `ui/Playlist` in the list window: ruler (click: start marker,
    Alt: step), tracks, pattern clips with mini events and repeats, current pattern outlined, playhead
    in Song mode; draw tool (click places the current pattern at the bar, drag moves across tracks,
    right edge trims/repeats, right-click deletes, Alt by steps), scroll/zoom/track height. Seen in
    a screenshot (no input). Not yet: selection, slice, loop range, automation lanes, track menu,
    overview strip; `Beatbench.exe --list-selftest` (made-up mouse events through the playlist's own handlers)
    confirms place / move a bar / right-click delete.
  - **Mixer done (first part):** `ui/MixerView` in the mix window: master + a strip per channel (name,
    number, pan, fader, mute/solo lights, master meter; selected strip outlined), the selected strip's
    effects (EQ low/mid/high, reverb, delay, drive, width; master: width and the clipper mode), all
    undoable. `--mix-selftest` saves a snapshot (Kick selected, effects shown). Not yet: per-channel
    meters (needs per-strip metering in the engine), EQ curve and spectrum, sidechain box.
  - **Playlist selection done:** Ctrl-click, Ctrl-drag box (Ctrl+Shift adds), group moves; with the
    playlist in front Ctrl+A/D, Delete, Ctrl+C/X, Ctrl+V at the start marker, Ctrl+B after the
    selection (bar-rounded). --list-selftest: Ctrl+A, Ctrl+B doubles 18 clips to 36.
  - **Rack inspector done:** a bottom bar with the selected channel and its Tone, Tune (-24..24 in
    semitones), Attack and Release knobs (undoable); --mix-selftest also saves beatbench-rack-selftest.png.
  - **Project menu done:** New empty project (undoable, tempo from the newBpm setting), Open project
    file (a web project or bundle, migrated), Save project file (the web app's JSON).
  - **Phase 4 gate passed** (2026-12-21, the user: "It worked, go on"). Was: the Phase 4 gate (the user builds a beat, arranges and
    mixes it, and says how it went). Later refinements: rack multi-select, roll slice tool and pitch
    lane, playlist loop range / automation lanes / track menu / overview strip, per-channel meters,
    EQ curve. Tick `.34704` and `.34837` at the gate.

- **Phase 5: Samples, MIDI and export** (plan list `mpdn4es4nd9.34989`). Items: `.34990` My sounds
  library, audio import (incl. the Media Foundation decoder), drag and drop; `.35079` sampler window
  and voice, time-stretch, chop; `.35125` MIDI file import with its dialog, live MIDI input with
  per-device, per-channel routing, key splits, layers and multi-channel recording; `.35199` MP3
  export with LAME, WAV and FLAC export, `.bbz` projects, autosave, backups. Gate (`.35276`): a web
  project with samples and MIDI imports and exports identically; two MIDI inputs play two
  different instruments live and both record into their own channels.
  Order: (1) export dialog in the app (WAV/FLAC via renderSong + juce writers; then MP3 with LAME:
  download per the plan's licence notes, LGPL, add to THIRD_PARTY.json; the user OK'd plan
  downloads), (2) `.bbz` save/open + autosave + backups (bkEvery/bkKeep settings), (3) samples:
  sampler voice (samples.js / audio.js smpTrig) + My sounds + import, (4) MIDI file import
  (midi.js), (5) live MIDI routing and recording (midi.js; revisit the render-ahead latency
  decision, docs/DECISIONS.md). Phase 4 gaps (above) remain refinements.
  - **Done:** (1) export: MP3 (LAME 3.100 DLL, fetched + SHA-checked, loaded at run time), WAV, FLAC
    of song/loop/pattern; --export-selftest. (2) model/ProjectStore: .bbz (zip with project.json;
    audio/ comes with samples), autosave.json (400 ms after a change, loaded at start), backups
    (bkEvery/bkKeep, on exit, Project > Backups with restore, Back up now), Ctrl+S / Ctrl+Shift+S /
    Ctrl+O, web JSON export. Self-tests never read or write them.
  - **Done:** (3a) sampler/SampleStore (hashPCM ids as the web, 16-bit WAVs + index.json in
    %APPDATA%\BeatbenchNative\samples) and io/AudioImport (JUCE formats + Media Foundation for MP3/M4A/
    WMA...). (3b) sampler/SamplerVoice: smpPlay + smpTrig (stereo = two mono graphs), cut itself, Stop
    fades. (3c) model/SoundLibrary (My sounds, library\index.json), browser section (folders, import,
    preview, double-click adds a sampler, menus, My sounds backups), Explorer drops (browser folder /
    rack = new samplers / elsewhere = My sounds), sampler audition, pattern click selects, groove click
    adds (model::applyGroove). Self-tests use %TEMP%\beatbench-selftest-data and never save the layout.
  - **Done:** (3d) ui/SamplerView (sampler.js): header (channel, + Sampler, prev/next sound, name =
    pick from My sounds, Load file, Save to My sounds, Play), waveform with Start/End tabs, fade dots,
    loop handles, slice lines, drag-select, click to hear, right-click menu, wheel zoom; overview;
    keyboard (root, slices, Alt-click root); cards Sample/Pitch/Playback/Filter/Loop/Chop with Detect
    (dsp/PitchTrack YIN), Trim, Whole, Save as new sound / Save slices, Make a pattern, Re-chop.
    Rack menu: Open in the sampler / Sample this sound. Crash handler writes %TEMP%\beatbench-crash.txt.
  - **Done:** (3e) sampler/Stretch: Signalsmith Stretch 1.4.0 + Linear 0.6.4 (FetchContent, MIT,
    licences in licenses/), stretches made in the background and kept (8), the nearest or a resample
    stands in; exports wait for them (smpWait); prepared on every project change.
  - **Done:** (3f) .bbz carries audio/<sid>.wav + audio/samples.json; opening restores missing samples;
    web bundles (beatbench:2) import samples and My sounds, 'Export for the web app' writes one with
    the project's samples. Plan boxes .34990, .35079, .35199 ticked.
  - **Done:** sound search ported exactly (54 queries match the web, tools/make-search-fixtures.mjs);
    (4a) midi/MidiFile: parse, partsOf, guess, import (tools/make-midi-fixtures.mjs: song.mid and
    long.mid import identically to the web's midi.js).
  - **Done:** (4b) ui/MidiImportDialog (parts with tick, note lane, destination + label; options; the
    "what" line from a dry run); Project > Import MIDI file; .mid drops (roll = channel mode, playlist =
    at the bar); one undo step. --midi-selftest. Not done: the per-part Listen button (preview).
  - **Done:** (5) live MIDI: midi/MidiRoutes (routes in the project, splits, layers, default = selected
    channel), midi/LiveMidiInput (all enabled inputs, sustain pedal, note-offs reach their notes),
    live notes in VoiceMixer, toolbar Record (pattern: overdub the current pattern; song: new patterns
    at the playhead) and MIDI light, ui/MidiPanel (inputs on/off, routes table, Learn split, record
    quantize, Panic), render-ahead tightened (DECISIONS.md). --livemidi-selftest: two made-up keyboards
    play Bass and Pad live and both record. Plan box .35125 ticked.
    Not done yet: pitch bend and mod wheel live, count-in, per-channel arm toggles and the rack's
    "MIDI in" line, the import window's Listen button.
    Also not done in the sampler: the smpRoot setting (detect the note when a sound is added),
    dragging My sounds items onto rack channels (double-click and the menu work).
  - **Phase 5 gate passed** (2026-12-21). The user could not test with keyboards then: "just assume it
    works". Live MIDI with real hardware is still untested; check it when they can.

- **Phase 6: Sidechain and vocals** (plan list `mpdn4es4nd9.35418`: `.35419` sidechain engine, editor,
  presets, autopilot; `.35465` recorder with count-in and monitoring, take storage; `.35518` vdsp.js:
  noise reduction, YIN (dsp/PitchTrack done), auto-tune, key detection, PSOLA, harmonies, vocoder,
  whisper; live vocal chain; presets. Gate `.35645`: a UR22mkII vocal cleaned, tuned and harmonized
  like the same take in the web app.)
  Order: (1) the automatic sidechain in the engine (audio.js ascSync/ascHit/ascBuf/band: a curve as
  a control signal at 8 kHz into each target's dk gain, or its low/high band through an LR crossover;
  sources = kicks or chosen channels, or a rhythm grid; Scheduler fires the hits; 'ascamt' automation),
  (2) the sidechain window (sidechain.js: curve editor, presets, rhythm grid, targets, preview, autopilot),
  (3) takes + recorder + vocal studio, (4) vdsp ports, (5) live vocal chain and presets.
  - **Done:** (1) model/Sidechain (B.asc with migration, shapes, curve, sources/targets/rhythm);
    Mixer ascSync/ascHit/ascControl (8 kHz curve, 3 ms in, crossfades, depth per target, LR band
    split for low/high), Scheduler hits from kicks/channels/rhythm, 'ascamt' automation, bypass hook.
    Test: a pad ducks under silent kicks (the master section delays all output ~10 ms).
  - **Done:** (2) ui/SidechainView in the sc window: on/off, presets (built in + yours in settings
    ascPresets), shapes + Reverse + Snap, the curve editor (drag points, double-click adds, right-click
    removes, Shift-drag bends), depth/length/Fit to hits/timing/velocity, trigger (kick / channels /
    rhythm grid), ducks with depths (Smart, All), band + split; held Bypass. --sc-selftest.
  - **Done:** sidechain/Autopilot (listenKick, depths from third-octave overlap, kickCurve, feel,
    locks for hand edits, Hand back, Follow the song = ascamt lane); the app re-runs it when its
    signature changes. Plan box .35419 ticked. Not done: Preview (audio.js ascPreview), the curve's live
    playhead and the channels' gain-reduction bars.
  - **Next step: vocals** (gate: a UR22mkII vocal cleaned, tuned and harmonized like the web app's).
    Pieces, in order:
    (a) DONE (vocals/TakeStore, test; not yet wired into the app, .bbz or bundles): take audio (raw float, `pre` = room noise from the count-in) by take id, as
        16-bit WAVs in %APPDATA%\BeatbenchNative\takes; .bbz audio/takes/<id>.wav; bundles carry
        takes [{id, sr, raw: base64 i16, pre}] (vocals.js b64/unb64, vocBundle/loadBundle).
    (b) DONE (engine/VocalChain = vchain/vset; VoiceMixer::audioClip/stopClips/markFresh with 4 ms
        fades, takeAudio hook for processed takes; test) - was: the engine: audio clips of takes (Scheduler::audioClip -> VoiceMixer, audio.js ~1200
        playClips/srcs with offset/len/fades) into the vocal channel's chain: audio.js vchain/vset
        (lines 91-160: the live vocal chain on the strip, from ch.vox), and processed takes.
    (c) PART 1 DONE in dsp/VocalDsp (bb_engine): fft, stft, biq/filtfilt, findHum, noiseProfile, denoise,
        clean (test: hum 50 Hz from the count-in, room down >12 dB, voice kept); shiftCurve, segments,
        psola (test: a note 40 cents flat comes out in tune). breaths, whisper, harmInterval, Rng, vocoder, process, neutral (tests). detectKey (test). vdsp.js is fully ported. Was to port: whisper, vocoder, harmInterval,
        process, neutral; rng (line 10). Was: port vdsp.js: rng, fft, biq/filtfilt, findHum, noiseProfile, denoise, clean,
        analyze (done: dsp/PitchTrack), detectKey, shiftCurve, segments, psola, breaths, whisper,
        vocoder, harmInterval, process, neutral. Fixture idea: run vdsp.js in Node (no DOM) on a
        synthetic vocal and compare.
    (d) PARTLY DONE: vocals/VocalProcessor (the queue: clean -> analyze -> process on a background thread
        from settings snapshots; maskOf, processKey; audioFor = processed or raw; bypass) and stereo
        processed takes (harmonies: mid through the vocal chain, side straight to the strip). voxFill
        was already in model/Project. App wiring done: TakeStore folder (%APPDATA%\...\takes),
        VocalProcessor.update on every change, takes in .bbz (audio/takes/<id>.wav, .pre.wav) and in
        web bundles both ways. NOT YET: Hold for original in the UI, a processing test, the next items. Remaining from vocals.js:
        VOX0/voxFill (core.js 167), the processing queue (pump: clean -> analyze -> process),
        addTake/newTrack/laneFor, importAudio, demoVocal, presets (363-423), settings (424-485),
        detectKey.
    RECORDING FIX (after the user's first try: silent takes, -88 dB): the recorder keeps inputs 1 and 2
        apart and uses the one with the voice (pickInput), drains 30x a second (takes were cut at 20 s),
        refuses silent takes with advice, always-on input meter. Mic picker (settings recInput): any
        Windows input opened as its own WASAPI shared device beside ASIO (MicCallback -> engine.pushInput;
        monitoring through a short ring when the rates match; the take keeps the mic's rate; latency =
        render-ahead + ASIO out + the mic's input latency). --rec-selftest reports the device's inputs and
        each Windows mic's level. The user's headset (Crusher ANC 2) is on the UR22mkII's headphone jack,
        which has no mic; Windows lists its mic only over Bluetooth. --rec-selftest on the device:
        ASIO inputs 1+2 open (noise only, -84 dB: nothing plugged in); Windows mics open beside ASIO
        and record (UR22 Line 48 kHz, Steam mic 44.1 kHz). voc/play/export/sc self-tests pass.
    PHASE 8 (started 2026-12-21). Decisions: Inno Setup, unsigned (docs/DECISIONS.md). Order:
        1. DONE: metronome (toolbar button, metroVol/metroSound/metroAccent, test clicks; count-in for MIDI recording still to do) - the assistant's
           metronome action then works
        2. DONE: playlist window (toolbar: pattern, Snap + size, Draw/Slice/Select, loop chip, zoom/Fit, Follow,
           + Automation, + 8 bars; overview strip; ruler loop drag; slice; left-edge trim; Shift-drag copy;
           automation lanes; track lights + rename; vocal clips with waveforms; P/C/E/F keys)
        3. DONE: mixer meters per strip (L/R), live spectrum + EQ curve, channel sidechain box, auto-sidechain
           box on the master, clipper scope, tone/pan/master knobs, scrolls when the window is small
        4. DONE: MIDI learn (midi/MidiLearn; right-click a fader, knob, on/off or solo light, tempo, master,
           Play/Stop/Record: MIDI learn / Forget MIDI; soft takeover; relative encoders; toggle/momentary;
           mappings by insert number in settings midiMaps, listed in the MIDI panel). Deviation: applied on
           the message thread at 30 Hz through the project (not a parameter FIFO); no automation writing.
        5. smaller gaps: sidechain Preview / playhead / GR bars, pitch bend + mod wheel, MIDI import
           Listen, sampler root + drag from My sounds, your own vocal presets, demo vocal, win-pin
        6. performance pass (64-sample buffers, UI frame times), memory, AddressSanitizer (.36072)
        7. Inno Setup installer WRITTEN (installer/Beatbench.iss, before-install.txt, tools/make-installer.ps1;
           per-user, no admin; the C++ runtime is now static /MT so a clean PC needs no VC++ redistributable).
           BUILT 2026-12-21: build\installer\Beatbench-0.1.0-setup.exe (5.2 MB). Checked: silent install to a
           temp folder, the installed copy's --play-selftest (0 short blocks) and --export-selftest (wav, flac,
           mp3 ok), silent uninstall leaves nothing. Crash logging
           DONE: Release keeps Beatbench.pdb (not shipped), the crash log has our function names and a minidump
           beatbench-crash.dmp is written beside it (--crash-selftest checks). Plan box .36167 ticked.
        8. DONE: About + Licences windows, generated notices file (cmake/MakeNotices.cmake), README, docs/USER_GUIDE.md
           (installed as "Beatbench user guide.txt" with a Start-menu shortcut). Plan box .36237 ticked.
        Gate: clean install on a second Windows PC runs the demo, records, exports, reopens a project.
        NEXT (in order):
          6 DONE performance pass (.36072 ticked), 2026-12-21:
            - render: the demo at 48 kHz, 7035 quanta: average 0.60 ms, 99% under ~1.0 ms, worst usually 1.7 ms
              of the 2.67 ms a 128-sample quantum allows. Found and fixed: the basic wavetables were built on a
              note's first use (4.2 ms in one quantum); LivePlayer::prepare builds them first now. Rare single
              spikes (a different quantum each run, no voices built) are OS preemption of the normal-priority
              test thread; the live render thread runs at the highest priority and renders ahead.
            - AddressSanitizer (win-asan): all 137 tests pass, no reports.
            - UI: --frame-selftest, a whole-window paint (1560x900, list + rack + mixer open, playing): average
              9.4 ms, worst 11.1 ms (60 fps allows 16.7 ms; real repaints are partial).
          5 smaller gaps still open: (sidechain Preview / curve playhead / GR bars: done), (pitch bend + mod wheel: done)
            (MIDI import Listen: done), (sampler root + drags: done), your own vocal presets,
            the demo vocal, (Voice pad: done), (monitorFx: done), (count-in for MIDI recording: done).
            (win-pin guide id: done.)
        PAUSED 2026-12-21 at the user's request (PC off). State when paused:
          - Laptop test (Phase 8 gate, in progress): the installer ran on the user's laptop. Recording through the
            laptop's built-in mic sounded hollow; the webcam mic was fine. Cause: a built-in mic array's two
            channels were averaged (comb filtering). Fixed: bb::pickInput (engine/AudioEngine) now mixes the two
            inputs only when they correlate above 0.95, otherwise takes the louder one; monitoring plays the
            stronger input instead of the sum. tests/unit/InputPickTests.cpp [recorder].
          - bb-cli analyze <file> measures a recording or export (clicks, dropouts, spectrum, pitch).
          - DONE after resume (2026-12-21): live pitch bend (VoiceGraph::setLiveBend: oscillators glide per
            quantum, buffer sources per quantum; LiveMidiInput sends LiveEvent::bend to every key a device's
            MIDI channel holds or is letting go, with its route's bendRange; the routes table has a Bend
            column; the MIDI window is 1120 wide) and the mod wheel (CC 1 not mapped by MIDI learn sets the
            Tone of the channels that keyboard plays; new notes only: the ported engines read tone at note
            start). tests/unit/LiveBendTests.cpp: a held A4 measured 69.01 -> 71.01 -> 69.02.
          - DONE: sidechain Preview (engine/AscPreview: scpKick, the chord through a lowpass and a 4th-order
            split, dips from the current curve / length / depth / timing / band / rhythm; LivePlayer plays it
            into the master bus while stopped; play() stops it), the curve's playhead, the Ducks rows'
            gain-reduction bars and the rhythm grid's step (LivePlayer::ascNow from the preview or
            Mixer::ascNowAt during the song, at the heard time). tests/unit/AscPreviewTests.cpp: the chord
            at 2% while the dip is down, 100% after; --sc-selftest previews and pictures it.
          - DONE: MIDI import Listen (midi::voicesOf, engine::renderPartInto: the part's first four bars
            through preview strips into the master; it streams: AudioEngine::Clip::ready lets a clip play
            while it renders, about 5x faster than real time, from 0.2 s in). The import window's rows have a
            play button and a playhead; closing, Import or another part stops it. MidiPreviewTests;
            --midi-selftest listens before importing.
          - NOTE 2026-12-21: the [perf] test failed its p99 (about 2.8-3.6 ms, average 1.0-1.4 ms) while
            the PC ran a game (CPU 38%); with the bend path switched off it was the same, so it is the
            machine (the normal-priority test thread on efficiency cores), not the engine. Rerun it on a
            quiet PC; this morning it was 0.60 ms average, 1.0 ms p99.
          - DONE: dragging from the browser (DragAndDropContainer on MainComponent; "snd:", "lib:", "pat:"):
            sounds onto the rack (empty space: B.addChannel; a channel: B.setSound, now with the web's name
            rule), My sounds onto the rack or a channel (B.useLibItem) or the Sampler, built-in sounds onto
            the Sampler (bounceInto), patterns onto the playlist (list.js drop). autoRoot (smpRoot) when a
            sound goes on a sampler. --drop-selftest: every drop, and a 220 Hz tone found as A3 (57).
          - DONE: count-in for MIDI Record (from stopped: the vocal studio's switch and length), and the
            count-in's clicks (A.clickAt) for vocals too, which were silent before; the clicks start late by
            the render-ahead so the song comes in on the next beat. --livemidi-selftest counts in.
          - DONE: your own vocal presets (Save / Delete in the vocal studio; Settings' vocPresets, listed
            under Mine) and B.mkVocal's defaults (newVocPreset, newVocClean were never read: new tracks were
            always Soft tune with noise cancel on); the assistant's vocalTrack uses them too (Hooks::newVocal).
            VocalPresetTests.
          - DONE: the Voice tab's pitch/size pad (VoicePad: pitch across, formant up and down, double-click
            for the original; it and the Pitch / Formant sliders move each other). --voc-selftest pictures it
            (beatbench-voc-voice.png).
          - DONE: monitorFx: with Monitor on, the recording track's voice effects (a VocalChain copy) and its
            volume and pan run on the monitored input in the audio callback (no added delay). DEVIATION: the
            reverb and delay sends are left out (they would need the render-ahead); Settings' help says so.
            The Monitor button now acts during a recording too. A new vocal track monitors 5.5 dB over the
            bare mic, as the take plays back. InputPickTests.
          - DONE: the demo vocal (engine/DemoVocal, B.demoVocal node for node; each note's automation is
            scheduled just before it, as a parameter holds 64 events), the Demo vocal button; addTake's new
            track takes Settings' defaults too. DemoVocalTests: every note within 4 cents of the web's.
          - Every smaller gap from Phases 5-7 is done.
          - 2026-12-21: the user confirmed the laptop's built-in mic now records cleanly (the mic-array fix).
          - **Phase 8 gate passed** (2026-12-21): a clean install on the user's laptop runs the demo, records,
            exports and reopens a saved project ("All of it worked").
          - Still to do: rerun the [perf] test on a quiet PC.

- **Phase 9: VST3 plugin hosting** (plan: heading `mpdn4es4nd9.65413`, checklist `.65810`; DECISIONS.md:
  instruments and effects, safe scanning). Tasks: scanning in a helper process; instrument channels;
  effect slots with latency compensation; projects and export; automation and MIDI learn; tests with
  plugins built in the repo (a test instrument, a test effect, one that crashes on load).
  - AddressSanitizer after the Phase 5-7 gaps: all 145 tests pass, no reports (2026-12-21).
  - DONE (1) scanning: JUCE_PLUGINHOST_VST3=1; src/plugins/PluginScan (bb_plugins): defaultFolders,
    findPluginFiles, Catalog (plugins.xml: KnownPluginList + broken files + scan times; quick rescan skips
    unchanged files). tools/bb-plugin-scan (shipped next to Beatbench.exe, installer too): loads one file,
    creates each plug-in, prepares it and runs a block (moduleinfo.json alone would let crash-on-load
    plug-ins through), Windows error boxes off. Test plug-ins (tests/plugins/TestPlugin.cpp: BB Test Synth,
    BB Test Gain with 64 samples latency, BB Test Crash without a manifest). Settings > Plug-ins
    (ui/PluginsPanel): folders, Scan / Full rescan, found and broken. Scans only when asked (loading a
    plug-in can open its windows). PluginScanTests; --plugins-selftest <folder>.
  - DONE (2) instrument channels: type "vst3" with plug {id (PluginDescription identifier), name, vendor,
    state (base64)}. engine/PluginVoice: one instance per channel, notes queued as timed MIDI (per-note bend as
    the pitch wheel at the usual 2-semitone range, clamped), live notes / bend / panic; VoiceMixer plays each
    into its strip every quantum; Stop sends all-notes-off. The app (syncPlugins on every project change)
    makes instances on the message thread from the catalogue, restores state, prepares them at the device
    rate in blocks of 128, hands LivePlayer a snapshot map; retired instances are freed on the message
    thread 2 s later; a new device rate makes them again. syncPluginStates before save / autosave.
    + Add channel > Plug-ins; the channel menu's Show the plug-in's window (native editor window; JUCE
    snapshots can't picture it). PluginVoiceTests; --vst3-selftest <folder>.
  - DONE (3) effect slots: channel fx[] and the project's masterFx[] = {uid, id, name, state, bypass}.
    engine/PluginFx (in place, n <= 128; bypass = the dry sound delayed by the plug-in's latency, as JUCE's
    processBlockBypassed for hosted VST3 passes through undelayed); Mixer::setFx (FxChains snapshot via
    LivePlayer): strips run their chain after EQ and drive, then a compensation delay (fxMax - own
    latency, a 32768-sample ring made on first use) so every strip stays in time; the master's chain runs
    after the width stage, before the glue, clipper and limiter. KNOWN: the duck and automation are not
    delayed with the audio (off by a strip's own latency); master effects' latency is not compensated.
    The app (syncFx inside syncPlugins) reuses a slot's instance while it stays; the mixer's Plug-in
    effects button (the selected strip or the master) opens the menu: + Add effect, each slot's window,
    Bypass, Move up / down, Remove. PluginFxTests; --vst3-selftest adds effects too.
  - DONE (4) projects and export: plug-in state is in the project JSON (so in .bbz and autosave too),
    collected by syncPluginStates before saving. Export: makeRenderPlugins makes fresh non-realtime
    instances at the export rate (message thread), renderSong uses them (SongRenderOptions plugins / fx)
    and takes the effects' delay off the start; they are freed back on the message thread. A plug-in
    missing on this PC: no instance, the channel or slot is silent, its state kept.
    PluginExportTests (onsets equal with and without a 64-sample effect); --vst3-selftest exports a WAV.
    Checked: playback (master meter, mixer closed: it reads the same meter) 0.360 vs the export's steady
    0.348; the export's 0.495 peak is the master glue's attack in its first 30 ms (an export starts with
    it at rest; a control without plug-ins shows the same, 0.793 vs 0.866, --vst3-selftest <dir> --control).
  - DONE (5) automation and MIDI learn: a lane {ch (channel id or g), k "plug:<inst | slot uid>:<index>",
    name (the parameter's, from the plug-in)} holds the plug-in's own 0..1 value; Scheduler::applyAuto calls
    ScheduleTarget::pluginParam; VoiceMixer queues it and sets the parameter in the quantum it is due (in
    playback and export alike; the queue is dropped when plug-ins are replaced). + Automation lists the
    selected channel's instrument and effects and the master's effects (32 parameters to a submenu). MIDI
    learn target "plug:<strip>:<slot>:<index>:<name>": from the channel menu or an effect slot's menu
    (MIDI learn a parameter); the knob drives the parameter (soft takeover) and the plug-in's state keeps it.
    PluginExportTests (lanes raise the Level 6x+, take the effect down); --vst3-selftest learns CC 21.
  - DONE (6) tests: the test plug-ins and PluginScan / PluginVoice / PluginFx / PluginExport tests.
  - **Phase 9 gate passed** (2026-12-21): with Surge XT installed, the scan found it, it played as a
    channel, an effect on its strip worked, the project saved and reopened with its sound, and the export
    worked ("The effect, save and export all worked"). A plug-in crashing during the scan is covered by
    BB Test Crash (the user's plug-ins scanned cleanly). Found on the way: the channel rack's knobs drew
    over the inspector (fixed, 0481de1).
  - Still to do: rerun the [perf] test on a quiet PC.

- **Bug fixes and polish (the user's list, 2026-12-21; no questions while they are away):**
  - DONE: right-drag erase in the rack (filled in between points, across rows), middle-drag panning (rack,
    roll, playlist, mixer), rack knobs over the inspector + last row scroll, Voice changer on switch,
    text never squashed (LookAndFeel drawLabel / drawButtonText, drawFittedText min scale 1), window
    dragging measured from the screen (jitter and the snap gap), the double-encoded toasts, audio tracks
    (type "audio": input 1/2/stereo, arm, Record via the vocal recorder path, takes raw incl. a right
    channel <id>.right.wav also in .bbz, monitoring through the strip via engine/InputFeed with ~512
    samples in hand). Self-tests: --rackerase-selftest, --rackscroll-selftest, --audiotrack-selftest.
  - (7) web quality-of-life, DONE so far: Home/End + Page Up/Down (roll, playlist), the rack's keys
    (Ctrl C/V cell, Alt Up/Down, Delete, Up/Down select), middle-drag glide (ui/Glide.h; roll, playlist),
    channel menu: Piano roll, Open in the mixer (MixerView::select), Copy/Paste steps and notes, Clear in
    this pattern. Still to compare: the rack's multi-select (Ctrl A / Ctrl D), the playlist's and piano
    roll's right-click menus, the browser's menus, toolbar right-click menus, hints.
    (8) design quality and feel (spacing, hover states, consistency), checked with pictures. Rebuild the
    installer at the end.
  - DONE since: rack multi-select (Ctrl-click / Ctrl A / Ctrl D, group menu, one undo step each), never
    smaller button text, + Add channel keeps its width, --frame-selftest saves beatbench-frame.png.
    Installer rebuilt (97fb0ae).
  - NEXT (the user's request, 2026-12-21, about 2 hours, no questions): find and fix as many bugs, rough
    spots and missing features as possible; add worthwhile improvements; make it look better, run faster
    and feel more intuitive. Check each with self-tests and pictures (--frame-selftest whole window,
    --mix / --sc / --voc / --livemidi / --list / --rack* self-tests), commit each, note it here. Ideas
    queued: hover highlights and pressed states on custom-painted controls; empty states with hints (an
    empty rack, an empty playlist); tooltips on every unlabelled icon; mixer bottom scroll bar overlap;
    piano roll and playlist zoom-to-mouse checks; first-run guidance; startup time; idle CPU (timers
    that repaint when nothing changes); the [perf] test on a quiet PC.
  - Improvement pass DONE (2026-12-21, commits 30a27f3 .. 266d900; each checked by self-tests, pictures,
    the unit tests (154/154 incl. [perf]) and an ASan run of rackerase/roll/list/frame/idle/play/livemidi):
    * Speed: window up in 0.2 s instead of 0.65 (audio device opens after the first paint;
      --startup-selftest + app/StartupMarks.h); idle CPU 18% -> ~1% of a core (LivePlayer idles once
      stopped and silent for 3 s: VoiceMixer::quiet, Mixer::skip; --idle-selftest checks a live note
      still sounds within 0.1 s); playing 32% -> 29% (meters repaint alone; playlist/rack/roll repaint
      only the playhead columns; FFT stops in silence; hidden windows' timers idle; flat unlit steps).
    * Layout: windows scale with a smaller workspace (laptop) and snap with no gap (drag self-test);
      rack and playlist bars give way when narrow; the hint moves to the 2nd toolbar row; no cut-off
      text (self-tests log any to %TEMP%\beatbench-cut.txt).
    * From the web app: rack multi-select (Ctrl-click, Shift-click range, Ctrl A/D, group menu, group
      copy/paste), the playing step outlined, the inspector's sound arrows / Step tools / Delete, drum
      Decay, insert number opens the mixer, double-clicks, pattern picker / menu / delete; roll playhead
      (draggable; model::localPos, LivePlayer::seek) and roll/playlist keys and messages as roll.js and
      list.js (tiling paste, nudge with edge check, view arrows, tools menu); F2; Escape; knob and fader
      values formatted as shell.js fmt; mixer hints; the hint falls back to the front window's guide.
    * Feel: hover on steps, clips, notes and mixer strips; empty-view hints; title shows name and *.
    * Fixes: clips without "off" (NaN offsets when slicing); Ctrl+X with no selection cut every note;
      the sidechain's help text over the curve; Undo offered on refusals.
  - Evening fixes (2026-12-21, 319444a .. 92b1a5a): feedback-howl warning while recording (vocals/Feedback;
    the user's screech was acoustic feedback outside Beatbench); take Play/Stop and stop on delete (engine
    fade now names its clip); middle-drag smooth (the playlist saved settings on every drag event) and in
    every scrolling panel (ui/ViewportPan, browser); snapping to the playlist's track list (innerEdges) and
    no stops at hidden windows; smooth rack paint/erase strokes (155 -> 1.5 us per event); settings window
    redesigned (sidebar with icons, section header, cards, segmented pills, confirm reset); window shadows
    (cached ring) and front-window mark. Self-tests no longer write settings.json.
  - NEXT (design pass, the user's request): carry the settings look to the other panels (the vocal studio,
    sampler, sidechain, MIDI and plug-in windows: section cards, segmented pills instead of loose button
    rows); --frame-selftest / --settings-selftest pictures to check.
  - Left for later: the web holds playback while the roll's playhead is held (here it carries on until
    let go); sampler channels' arrows through My sounds (stepSample); bypassing flat EQ filters while
    playing (would need the golden-sound tests rechecked).
          then the Phase 8 gate report: the user installs build\installer\Beatbench-0.1.0-setup.exe on a second
          PC; it must play the demo, record, export and reopen a project.
    PHASE 7 BUILT (plan boxes .35772, .35850, .35891 ticked): bb_assistant (Prompt, Actions: all 32
        actions, Helper + NAV from data/assistant-nav.json, Providers: Claude / Gemini / local
        OpenAI-compatible), ui/AssistantDock, ui/AssistantSettings (Settings > Assistant), keys in
        Credential Manager (platform/KeyStore), ui/Guide tours. Prompt and NAV are generated from
        assistant.js by tools/make-assistant-prompt.mjs (browser-only sentences rewritten there).
        Checked: unit tests (fake HTTP server for each provider's format and errors), --assist-selftest
        with the built-in helper and with --assist-local=<url> against tools/fake-llm-server.py.
        PHASE 7 GATE PASSED 2026-12-21 with the user's Gemini key ("It was working") and the built-in
        helper; Claude and Ollama not tried by the user (Claude checked against the fake server only).
        After the gate: a crash deleting a take (fixed, a5ea897) and static that came from the FL Studio
        ASIO driver (Windows Audio fixed it; Beatbench had 0 short blocks).
        Gaps: metronome (not ported; the action says so), a pin-button guide id (win-pin), finer
        guide ids inside rack/roll/list/mix/sc/smp (tours point at the window there), your own
        vocal presets for the vocal action.
    PHASE 6 GATE PASSED 2026-12-21: the user recorded with a headset mic (in the PC's own jack, picked
        under Mic) and it "sounds the same as the web app". Next: Phase 7 (Assistant).
    (e) RECORDER ENGINE DONE (AudioEngine::startRecording/stopRecording/takeRecorded/getInputPeak).
        PITCH GRAPH DONE (ui/PitchGraph: sung, tuned, notes dragged by semitones as take edits, double-click puts back,
        harmony outlines, pointer readout; no preview playhead yet). DETECT KEY, key/scale/notes, harmony quick picks DONE.
        PRESETS DONE (model/VocalPresets, generated from vocals.js; picker with < >; your own presets not yet).
        --voc-selftest PASSES (processed 0.2 s, stereo harmony, noise from the count-in).
        VOCAL STUDIO FIRST CUT DONE (ui/VocalView in 'voc'): track combo, + Vocal track, Record (count-in
        from the countIn setting captures `pre`; latency = render-ahead + device + recOffset trimmed),
        Import audio, takes list (play processed, delete with undo), tabs with all sliders, harmony
        voices, Hold for original, status.
        DONE too: Count-in and Monitor toggles (monitoring dry in the audio callback; the web app's monitorFx path through the
        live effects is not ported), take rename/delete menu.
        LEFT (gaps, not blocking the gate): (your own vocal presets: done), the demo vocal, preview playhead in
        the graph, the Voice tab's pitch/size pad, monitorFx, the vocal settings in the Settings panel
        (newVocPreset, newVocClean, monitorFx).
        Was NEXT: ui/VocalView in the 'voc' window: track combo, + Vocal track (model::mkVocal), Import
        audio (io::decodeAudioFile -> mono -> addTake: S.takes {id, ch, name, dur, sr} + clip {a, t: lane,
        s: start*16}), Record (count-in = settings countIn bars capturing `pre`, then live.play and the
        take; Stop -> addTake at the start marker; recOffset setting), takes list (select, play a preview
        via playClip, rename, delete), tabs Auto-tune / Voice / Harmony / Noise cancel with sliders on
        ch.vox (ranges from vocals.js 424-478), presets (363-423), Detect key (VocalProcessor info +
        vdsp::detectKey), status line from VocalProcessor.onStatus; then the pitch graph (580-700).
    Was: (e) the recorder (JUCE audio input from the device: count-in from the countIn setting, recOffset,
        monitoring through the chain or dry, `pre` = the count-in's room sound) and the vocal studio
        window (vocals.js 501-860: takes, the pitch graph with draggable notes, tabs, presets).

## Function table

<!-- functions:begin -->
1014 functions (todo 958, ported 31, verified 25). Regenerate with `node tools/list-functions.mjs`.

| File | Function | Line | C++ | Status | Notes |
| --- | --- | --- | --- | --- | --- |
| assistant.js | `setMode` | 10 |  | todo |  |
| assistant.js | `md` | 33 |  | todo |  |
| assistant.js | `close` | 36 |  | todo |  |
| assistant.js | `addMsg` | 46 |  | todo |  |
| assistant.js | `greet` | 53 |  | todo |  |
| assistant.js | `sugg` | 57 |  | todo |  |
| assistant.js | `smpDesc` | 121 |  | todo |  |
| assistant.js | `summary` | 132 |  | todo |  |
| assistant.js | `B.resCue` | 156 |  | todo |  |
| assistant.js | `buildInput` | 157 |  | todo |  |
| assistant.js | `sourcesHTML` | 166 |  | todo |  |
| assistant.js | `host` | 169 |  | todo |  |
| assistant.js | `split` | 172 |  | todo |  |
| assistant.js | `parseActs` | 179 |  | todo |  |
| assistant.js | `tryP` | 181 |  | todo |  |
| assistant.js | `KEYIX` | 189 |  | todo |  |
| assistant.js | `fitLen` | 190 |  | todo |  |
| assistant.js | `run` | 191 |  | todo |  |
| assistant.js | `touch` | 194 |  | todo |  |
| assistant.js | `patOf` | 195 |  | todo |  |
| assistant.js | `chOf` | 196 |  | todo |  |
| assistant.js | `val` | 225 |  | todo |  |
| assistant.js | `q8` | 237 |  | todo |  |
| assistant.js | `setCh` | 371 |  | todo |  |
| assistant.js | `finish` | 427 |  | todo |  |
| assistant.js | `HV` | 459 |  | todo |  |
| assistant.js | `WIN_OF` | 485 |  | todo |  |
| assistant.js | `showStep` | 486 |  | todo |  |
| assistant.js | `place` | 502 |  | todo |  |
| assistant.js | `startTour` | 516 |  | todo |  |
| assistant.js | `endTour` | 517 |  | todo |  |
| assistant.js | `send` | 560 |  | todo |  |
| assistant.js | `grow` | 591 |  | todo |  |
| assistant.js | `pick` | 598 |  | todo |  |
| assistant.js | `keyFrom` | 639 |  | todo |  |
| assistant.js | `prog` | 645 |  | todo |  |
| assistant.js | `local` | 648 |  | todo |  |
| assistant.js | `localCore` | 653 |  | todo |  |
| audio.js | `bq` | 8 | src/engine/Mixer.cpp | ported | MixerTests; vocal chain and sidechain later |
| audio.js | `meterTap` | 9 |  | todo |  |
| audio.js | `impulse` | 14 | src/engine/Mixer.cpp | ported | MixerTests; vocal chain and sidechain later |
| audio.js | `driveCurve` | 20 | src/engine/Mixer.cpp | ported | MixerTests; vocal chain and sidechain later |
| audio.js | `clipCurve` | 27 | src/engine/Mixer.cpp | ported | MixerTests; vocal chain and sidechain later |
| audio.js | `build` | 32 | src/engine/Mixer.cpp | ported | MixerTests; vocal chain and sidechain later |
| audio.js | `setDrive` | 67 | src/engine/Mixer.cpp | ported | MixerTests; vocal chain and sidechain later |
| audio.js | `strip` | 71 | src/engine/Mixer.cpp | ported | MixerTests; vocal chain and sidechain later |
| audio.js | `audible` | 89 | src/engine/Scheduler.cpp | verified | tests/fixtures/scheduler (web app output) |
| audio.js | `vchain` | 91 |  | todo |  |
| audio.js | `growlCurve` | 120 |  | todo |  |
| audio.js | `vcrushCurve` | 122 |  | todo |  |
| audio.js | `deessCurve` | 124 |  | todo |  |
| audio.js | `vset` | 126 |  | todo |  |
| audio.js | `syncE` | 142 | src/engine/Mixer.cpp | ported | MixerTests; vocal chain and sidechain later |
| audio.js | `A.ctx` | 166 |  | todo |  |
| audio.js | `engine` | 169 |  | todo |  |
| audio.js | `A.ensure` | 170 |  | todo |  |
| audio.js | `A.restartEngine` | 180 |  | todo |  |
| audio.js | `A.canPickOutput` | 189 |  | todo |  |
| audio.js | `A.setOutput` | 190 |  | todo |  |
| audio.js | `A.sync` | 191 |  | todo |  |
| audio.js | `keepVoice` | 196 |  | todo |  |
| audio.js | `cutVoices` | 201 |  | todo |  |
| audio.js | `legacy` | 214 | src/engine/Voices.cpp | verified | golden check, tests/fixtures/sounds |
| audio.js | `G` | 220 |  | todo |  |
| audio.js | `osc` | 221 |  | todo |  |
| audio.js | `noise` | 222 |  | todo |  |
| audio.js | `count` | 223 |  | todo |  |
| audio.js | `hit` | 224 |  | todo |  |
| audio.js | `bendTo` | 225 |  | todo |  |
| audio.js | `mtof` | 302 | src/engine/Engines.cpp | verified | golden check of all 488 sounds (docs/ENGINES.md) |
| audio.js | `crushCurve` | 305 | src/engine/Engines.cpp | verified | golden check of all 488 sounds (docs/ENGINES.md) |
| audio.js | `pulse` | 311 |  | todo |  |
| audio.js | `pwave` | 313 | src/engine/Engines.cpp | verified | golden check of all 488 sounds (docs/ENGINES.md) |
| audio.js | `trig` | 315 | src/engine/Voices.cpp | ported | legacy and step pitch; engines and sampler later |
| audio.js | `vctx` | 325 | src/engine/Engines.cpp | verified | golden check of all 488 sounds (docs/ENGINES.md) |
| audio.js | `ins` | 332 |  | todo |  |
| audio.js | `X.osc` | 338 |  | todo |  |
| audio.js | `X.noise` | 339 |  | todo |  |
| audio.js | `X.gain` | 340 |  | todo |  |
| audio.js | `X.hit` | 342 |  | todo |  |
| audio.js | `X.adsr` | 349 |  | todo |  |
| audio.js | `X.bendTo` | 356 |  | todo |  |
| audio.js | `X.count` | 361 |  | todo |  |
| audio.js | `X.ns` | 362 |  | todo |  |
| audio.js | `X.lfo` | 363 |  | todo |  |
| audio.js | `X.trem` | 364 |  | todo |  |
| audio.js | `X.click` | 365 |  | todo |  |
| audio.js | `ENG.kick` | 372 |  | todo |  |
| audio.js | `ENG.e808` | 384 |  | todo |  |
| audio.js | `ENG.snare` | 405 |  | todo |  |
| audio.js | `ENG.clap` | 429 |  | todo |  |
| audio.js | `ENG.metal` | 443 |  | todo |  |
| audio.js | `env` | 445 | src/engine/Mixer.cpp | ported | MixerTests |
| audio.js | `ENG.membrane` | 466 |  | todo |  |
| audio.js | `ENG.noisy` | 476 |  | todo |  |
| audio.js | `ENG.va` | 496 |  | todo |  |
| audio.js | `cl` | 499 |  | todo |  |
| audio.js | `ENG.fm` | 527 |  | todo |  |
| audio.js | `voice` | 535 |  | todo |  |
| audio.js | `ENG.organ` | 553 |  | todo |  |
| audio.js | `ksRender` | 576 | src/engine/Engines.cpp | verified | golden check of all 488 sounds (docs/ENGINES.md) |
| audio.js | `rnd` | 581 |  | todo |  |
| audio.js | `at` | 589 |  | todo |  |
| audio.js | `ENG.ks` | 599 |  | todo |  |
| audio.js | `ENG.modal` | 613 |  | todo |  |
| audio.js | `ENG.vox` | 639 |  | todo |  |
| audio.js | `vinylBuf` | 659 | src/engine/Engines.cpp | verified | golden check of all 488 sounds (docs/ENGINES.md) |
| audio.js | `ENG.fx` | 670 |  | todo |  |
| audio.js | `swell` | 672 |  | todo |  |
| audio.js | `saws` | 673 |  | todo |  |
| audio.js | `pruneStrip` | 773 |  | todo |  |
| audio.js | `A.audition` | 774 |  | todo |  |
| audio.js | `A.preview` | 781 |  | todo |  |
| audio.js | `A.stopPreview` | 790 |  | todo |  |
| audio.js | `A.previewPart` | 793 |  | todo |  |
| audio.js | `A.stopPart` | 804 |  | todo |  |
| audio.js | `velGain` | 810 |  | todo |  |
| audio.js | `smpTrig` | 811 |  | todo |  |
| audio.js | `A.smpRender` | 862 |  | todo |  |
| audio.js | `stopSmp` | 876 |  | todo |  |
| audio.js | `A.smpNote` | 879 |  | todo |  |
| audio.js | `A.smpRelease` | 885 |  | todo |  |
| audio.js | `A.smpStop` | 890 |  | todo |  |
| audio.js | `A.smpPos` | 892 |  | todo |  |
| audio.js | `A.previewSample` | 904 |  | todo |  |
| audio.js | `A.previewPos` | 919 |  | todo |  |
| audio.js | `A.renderOne` | 921 | src/engine/RenderOne.cpp | verified | golden check |
| audio.js | `hash` | 933 | src/engine/Scheduler.cpp | verified | tests/fixtures/scheduler (web app output) |
| audio.js | `grooveAt` | 934 | src/engine/Scheduler.cpp | verified | tests/fixtures/scheduler (web app output) |
| audio.js | `B.isDrum` | 948 |  | todo |  |
| audio.js | `B.isKick` | 949 |  | todo |  |
| audio.js | `bend` | 962 |  | todo |  |
| audio.js | `B.ascCurve` | 964 |  | todo |  |
| audio.js | `B.ascSources` | 975 |  | todo |  |
| audio.js | `B.ascRhythm` | 981 |  | todo |  |
| audio.js | `B.ascCandidates` | 983 |  | todo |  |
| audio.js | `B.ascIn` | 984 |  | todo |  |
| audio.js | `B.ascDepth` | 985 |  | todo |  |
| audio.js | `B.ascTargets` | 986 |  | todo |  |
| audio.js | `ascLen` | 995 |  | todo |  |
| audio.js | `ascBuf` | 996 |  | todo |  |
| audio.js | `ascHit` | 1005 |  | todo |  |
| audio.js | `A.ascBypass` | 1025 |  | todo |  |
| audio.js | `A.ascBypassed` | 1031 |  | todo |  |
| audio.js | `scpKick` | 1034 |  | todo |  |
| audio.js | `scpHit` | 1040 |  | todo |  |
| audio.js | `scpTick` | 1052 |  | todo |  |
| audio.js | `A.ascPreview` | 1069 |  | todo |  |
| audio.js | `g` | 1081 |  | todo |  |
| audio.js | `A.ascPreviewing` | 1097 |  | todo |  |
| audio.js | `A.ascStep` | 1099 |  | todo |  |
| audio.js | `A.ascNow` | 1104 |  | todo |  |
| audio.js | `band` | 1111 |  | todo |  |
| audio.js | `ascSync` | 1124 |  | todo |  |
| audio.js | `duck` | 1140 |  | todo |  |
| audio.js | `applyAuto` | 1141 | src/engine/Scheduler.cpp | verified | tests/fixtures/scheduler (web app output) |
| audio.js | `A.autoValue` | 1159 |  | todo |  |
| audio.js | `duckMap` | 1160 | src/engine/Scheduler.cpp | verified | tests/fixtures/scheduler (web app output) |
| audio.js | `fire` | 1167 | src/engine/Scheduler.cpp | verified | tests/fixtures/scheduler (web app output) |
| audio.js | `stepSong` | 1181 | src/engine/Scheduler.cpp | verified | tests/fixtures/scheduler (web app output) |
| audio.js | `audioClip` | 1194 |  | todo |  |
| audio.js | `clipSrc` | 1202 |  | todo |  |
| audio.js | `fadeOut` | 1211 |  | todo |  |
| audio.js | `stopClips` | 1214 |  | todo |  |
| audio.js | `A.refreshClips` | 1217 |  | todo |  |
| audio.js | `stepPattern` | 1244 | src/engine/Scheduler.cpp | verified | tests/fixtures/scheduler (web app output) |
| audio.js | `stepDur` | 1251 |  | todo |  |
| audio.js | `A.loopLen` | 1252 | src/engine/Scheduler.cpp | ported | Transport; metronome, fades, hold later |
| audio.js | `A.isPlaying` | 1253 |  | todo |  |
| audio.js | `A.start` | 1254 | src/engine/Scheduler.cpp | ported | Transport; metronome, fades, hold later |
| audio.js | `reset` | 1266 |  | todo |  |
| audio.js | `A.pause` | 1273 |  | todo |  |
| audio.js | `A.held` | 1277 |  | todo |  |
| audio.js | `A.hold` | 1278 |  | todo |  |
| audio.js | `A.seek` | 1283 | src/engine/Scheduler.cpp | ported | Transport; metronome, fades, hold later |
| audio.js | `A.stop` | 1294 |  | todo |  |
| audio.js | `A.modeChanged` | 1295 |  | todo |  |
| audio.js | `A.clickAt` | 1296 |  | todo |  |
| audio.js | `click` | 1298 |  | todo |  |
| audio.js | `tick` | 1312 | src/engine/Scheduler.cpp | ported | Transport; metronome, fades, hold later |
| audio.js | `A.renderRange` | 1328 | src/engine/Scheduler.cpp | ported | Transport; metronome, fades, hold later |
| audio.js | `A.render` | 1334 | src/engine/SongRender.cpp | verified | golden song check (seeded browser render) |
| audio.js | `A.playTake` | 1370 |  | todo |  |
| audio.js | `A.vocalIn` | 1385 |  | todo |  |
| audio.js | `A.stopTake` | 1386 |  | todo |  |
| audio.js | `A.takePos` | 1387 |  | todo |  |
| audio.js | `A.renderTake` | 1388 |  | todo |  |
| audio.js | `A.renderPart` | 1401 |  | todo |  |
| audio.js | `has` | 1403 |  | todo |  |
| audio.js | `A.posNow` | 1420 |  | todo |  |
| audio.js | `pk` | 1428 |  | todo |  |
| audio.js | `A.peaks` | 1429 |  | todo |  |
| audio.js | `A.spectrum` | 1431 |  | todo |  |
| audio.js | `A.wave` | 1433 |  | todo |  |
| audio.js | `A.rate` | 1434 |  | todo |  |
| audio.js | `A.voices` | 1435 |  | todo |  |
| core.js | `B.$` | 5 |  | todo |  |
| core.js | `B.$$` | 6 |  | todo |  |
| core.js | `B.esc` | 7 |  | todo |  |
| core.js | `B.clamp` | 8 | src/model/JsValue.cpp | ported | js::clamp |
| core.js | `B.nid` | 9 | src/model/Project.cpp | ported | ModelTests |
| core.js | `B.musSpan` | 12 |  | todo |  |
| core.js | `B.on` | 22 |  | todo |  |
| core.js | `B.emit` | 23 |  | todo |  |
| core.js | `B.autoAt` | 45 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.autoName` | 51 |  | todo |  |
| core.js | `B.mkCh` | 54 | src/model/Project.cpp | verified | tests/fixtures/model (web app output) |
| core.js | `B.mkPat` | 58 | src/model/Project.cpp | verified | tests/fixtures/model (web app output) |
| core.js | `B.cell` | 59 | src/model/Project.cpp | verified | tests/fixtures/model (web app output) |
| core.js | `B.applyNames` | 71 |  | todo |  |
| core.js | `B.octOf` | 72 |  | todo |  |
| core.js | `B.noteName` | 73 |  | todo |  |
| core.js | `B.sciName` | 74 |  | todo |  |
| core.js | `B.parseNote` | 75 |  | todo |  |
| core.js | `B.inScale` | 90 |  | todo |  |
| core.js | `B.triad` | 96 |  | todo |  |
| core.js | `B.valid` | 114 | src/model/Project.cpp | verified | tests/fixtures/model (web app output) |
| core.js | `B.migrate` | 115 | src/model/Project.cpp | verified | tests/fixtures/model (web app output) |
| core.js | `N` | 134 |  | todo |  |
| core.js | `B.demo` | 135 | src/model/Project.cpp | verified | tests/fixtures/model (web app output) |
| core.js | `st` | 139 |  | todo |  |
| core.js | `B.blank` | 151 | src/model/Project.cpp | ported | ModelTests |
| core.js | `B.pat` | 157 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.curPat` | 158 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.chan` | 159 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.selCh` | 160 |  | todo |  |
| core.js | `B.pcol` | 161 |  | todo |  |
| core.js | `B.norm` | 163 |  | todo |  |
| core.js | `B.findCh` | 164 |  | todo |  |
| core.js | `B.findPat` | 165 |  | todo |  |
| core.js | `B.voxFill` | 173 | src/model/Project.cpp | verified | tests/fixtures/model (web app output) |
| core.js | `B.mkVocal` | 177 | src/model/Project.cpp | ported | ModelTests |
| core.js | `B.smpFill` | 183 | src/model/Project.cpp | verified | tests/fixtures/model (web app output) |
| core.js | `B.mkSampler` | 191 | src/model/Project.cpp | ported | ModelTests |
| core.js | `B.rootOf` | 193 | src/model/Project.cpp | ported | ModelTests |
| core.js | `B.take` | 194 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.stepSec` | 195 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.clipOk` | 196 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.clipSec` | 197 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.clipLen` | 198 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.posText` | 200 |  | todo |  |
| core.js | `B.songLen` | 201 | src/model/Project.cpp | ported | SchedulerTests |
| core.js | `B.chFor` | 202 |  | todo |  |
| core.js | `B.applyGroove` | 205 |  | todo |  |
| core.js | `B.snap` | 219 |  | todo |  |
| core.js | `B.undoTakeIds` | 221 |  | todo |  |
| core.js | `B.histText` | 223 |  | todo |  |
| core.js | `B.commit` | 224 |  | todo |  |
| core.js | `B.c1` | 226 |  | todo |  |
| core.js | `B.endGesture` | 227 |  | todo |  |
| core.js | `B.undo` | 229 |  | todo |  |
| core.js | `B.redo` | 230 |  | todo |  |
| core.js | `B.restore` | 231 |  | todo |  |
| core.js | `B.cfg` | 240 |  | todo |  |
| core.js | `B.setCfg` | 241 |  | todo |  |
| core.js | `B.motion` | 244 |  | todo |  |
| core.js | `B.hosted` | 246 |  | todo |  |
| core.js | `B.save` | 247 |  | todo |  |
| core.js | `B.saveL` | 250 |  | todo |  |
| core.js | `B.reload` | 251 |  | todo |  |
| core.js | `B.toast` | 253 |  | todo |  |
| core.js | `B.toastAct` | 255 |  | todo |  |
| core.js | `b.onclick` | 258 |  | todo |  |
| export.js | `loadLame` | 19 |  | todo |  |
| export.js | `s.onload` | 24 |  | todo |  |
| export.js | `s.onerror` | 25 |  | todo |  |
| export.js | `encode` | 29 |  | todo |  |
| export.js | `to16` | 37 |  | todo |  |
| export.js | `reps` | 52 |  | todo |  |
| export.js | `seconds` | 53 |  | todo |  |
| export.js | `mmss` | 54 |  | todo |  |
| export.js | `summary` | 55 |  | todo |  |
| export.js | `defaultName` | 59 |  | todo |  |
| export.js | `fileName` | 63 |  | todo |  |
| export.js | `setWhat` | 67 |  | todo |  |
| export.js | `prog` | 74 |  | todo |  |
| export.js | `msg` | 79 |  | todo |  |
| export.js | `B.openExport` | 80 |  | todo |  |
| export.js | `run` | 100 |  | todo |  |
| export.js | `B.mp3` | 124 |  | todo |  |
| export.js | `B.saveFile` | 125 |  | todo |  |
| export.js | `save` | 134 |  | todo |  |
| list.js | `pruneL` | 9 |  | todo |  |
| list.js | `size` | 11 |  | todo |  |
| list.js | `rr` | 16 |  | todo |  |
| list.js | `snapOn` | 17 |  | todo |  |
| list.js | `snapSize` | 18 |  | todo |  |
| list.js | `snapOf` | 19 |  | todo |  |
| list.js | `tool` | 20 |  | todo |  |
| list.js | `geom` | 23 |  | todo |  |
| list.js | `drawBg` | 32 |  | todo |  |
| list.js | `drawRuler` | 50 |  | todo |  |
| list.js | `patEvents` | 66 |  | todo |  |
| list.js | `selOutline` | 76 |  | todo |  |
| list.js | `drawAudioClip` | 81 |  | todo |  |
| list.js | `drawClip` | 105 |  | todo |  |
| list.js | `draw` | 134 |  | todo |  |
| list.js | `laneY` | 158 |  | todo |  |
| list.js | `drawLane` | 159 |  | todo |  |
| list.js | `tracks` | 169 |  | todo |  |
| list.js | `chips` | 174 |  | todo |  |
| list.js | `f` | 181 |  | todo |  |
| list.js | `render` | 185 |  | todo |  |
| list.js | `phFn` | 197 |  | todo |  |
| list.js | `xy` | 209 |  | todo |  |
| list.js | `inRuler` | 210 |  | todo |  |
| list.js | `phNear` | 215 |  | todo |  |
| list.js | `startNear` | 220 |  | todo |  |
| list.js | `phKind` | 221 |  | todo |  |
| list.js | `phMove` | 222 |  | todo |  |
| list.js | `phEnd` | 236 |  | todo |  |
| list.js | `clipAt` | 243 |  | todo |  |
| list.js | `edgeOf` | 249 |  | todo |  |
| list.js | `showCut` | 255 |  | todo |  |
| list.js | `grow` | 256 |  | todo |  |
| list.js | `tidy` | 257 |  | todo |  |
| list.js | `pickClip` | 262 |  | todo |  |
| list.js | `fineOf` | 269 |  | todo |  |
| list.js | `ptAt` | 272 |  | todo |  |
| list.js | `vAt` | 277 |  | todo |  |
| list.js | `autoDown` | 278 |  | todo |  |
| list.js | `autoMove` | 289 |  | todo |  |
| list.js | `pickPattern` | 297 |  | todo |  |
| list.js | `sliceAt` | 298 |  | todo |  |
| list.js | `boxSelect` | 348 |  | todo |  |
| list.js | `onMove` | 354 |  | todo |  |
| list.js | `end` | 417 |  | todo |  |
| list.js | `setScroll` | 454 |  | todo |  |
| list.js | `zoomX` | 463 |  | todo |  |
| list.js | `zoomY` | 469 |  | todo |  |
| list.js | `songEnd` | 476 |  | todo |  |
| list.js | `fit` | 478 |  | todo |  |
| list.js | `setTool` | 539 |  | todo |  |
| list.js | `done` | 569 |  | todo |  |
| list.js | `inp.onkeydown` | 570 |  | todo |  |
| list.js | `inp.onblur` | 571 |  | todo |  |
| list.js | `nClips` | 574 |  | todo |  |
| list.js | `spanOf` | 575 |  | todo |  |
| list.js | `copyClips` | 576 |  | todo |  |
| list.js | `pasteClips` | 585 |  | todo |  |
| list.js | `dupClips` | 596 |  | todo |  |
| list.js | `delClips` | 603 |  | todo |  |
| list.js | `key` | 607 |  | todo |  |
| list.js | `B.listPos` | 640 |  | todo |  |
| midi.js | `text` | 25 |  | todo |  |
| midi.js | `B.isMidiFile` | 29 |  | todo |  |
| midi.js | `B.midiFiles` | 30 |  | todo |  |
| midi.js | `B.midiParse` | 32 |  | todo |  |
| midi.js | `need` | 34 |  | todo |  |
| midi.js | `str` | 35 |  | todo |  |
| midi.js | `u32` | 36 |  | todo |  |
| midi.js | `u16` | 37 |  | todo |  |
| midi.js | `vlq` | 38 |  | todo |  |
| midi.js | `finish` | 77 |  | todo |  |
| midi.js | `bendAt` | 111 |  | todo |  |
| midi.js | `pieceOf` | 136 |  | todo |  |
| midi.js | `soundIn` | 161 |  | todo |  |
| midi.js | `pieceSound` | 165 |  | todo |  |
| midi.js | `median` | 166 |  | todo |  |
| midi.js | `partsOf` | 168 |  | todo |  |
| midi.js | `guess` | 187 |  | todo |  |
| midi.js | `soundFor` | 198 |  | todo |  |
| midi.js | `destLabel` | 203 |  | todo |  |
| midi.js | `fit` | 214 |  | todo |  |
| midi.js | `bendOf` | 215 |  | todo |  |
| midi.js | `mineCh` | 217 |  | todo |  |
| midi.js | `stepTOf` | 219 |  | todo |  |
| midi.js | `barsOf` | 220 |  | todo |  |
| midi.js | `q8` | 221 |  | todo |  |
| midi.js | `B.midiImport` | 223 |  | todo |  |
| midi.js | `pos` | 229 |  | todo |  |
| midi.js | `vel` | 234 |  | todo |  |
| midi.js | `chanFor` | 240 |  | todo |  |
| midi.js | `newCh` | 241 |  | todo |  |
| midi.js | `tMatch` | 244 |  | todo |  |
| midi.js | `fill` | 285 |  | todo |  |
| midi.js | `freeFrom` | 339 |  | todo |  |
| midi.js | `finishUp` | 358 |  | todo |  |
| midi.js | `keyOf` | 366 |  | todo |  |
| midi.js | `voicesOf` | 374 |  | todo |  |
| midi.js | `rootT` | 377 |  | todo |  |
| midi.js | `add` | 378 |  | todo |  |
| midi.js | `nn` | 396 |  | todo |  |
| midi.js | `B.openMidi` | 397 |  | todo |  |
| midi.js | `optsHTML` | 411 |  | todo |  |
| midi.js | `sel` | 413 |  | todo |  |
| midi.js | `destOpts` | 430 |  | todo |  |
| midi.js | `render` | 440 |  | todo |  |
| midi.js | `lanes` | 459 |  | todo |  |
| midi.js | `drawLane` | 460 |  | todo |  |
| midi.js | `stopPlay` | 477 |  | todo |  |
| midi.js | `startPlay` | 478 |  | todo |  |
| midi.js | `tick` | 486 |  | todo |  |
| midi.js | `what` | 494 |  | todo |  |
| midi.js | `match` | 500 |  | todo |  |
| midi.js | `v` | 528 |  | todo |  |
| midi.js | `B.pickMidi` | 546 |  | todo |  |
| midi.js | `input.onchange` | 547 |  | todo |  |
| nav.js | `B.touchNav` | 9 |  | todo |  |
| nav.js | `B.navRecent` | 10 |  | todo |  |
| nav.js | `B.wheelPx` | 13 |  | todo |  |
| nav.js | `B.wheelZoom` | 15 |  | todo |  |
| nav.js | `dpr` | 19 |  | todo |  |
| nav.js | `size` | 20 |  | todo |  |
| nav.js | `B.scroller` | 28 |  | todo |  |
| nav.js | `run` | 30 |  | todo |  |
| nav.js | `B.isNotch` | 49 |  | todo |  |
| nav.js | `B.pan` | 52 |  | todo |  |
| nav.js | `stop` | 54 |  | todo |  |
| nav.js | `up` | 77 |  | todo |  |
| nav.js | `step` | 86 |  | todo |  |
| nav.js | `B.edgeScroll` | 101 |  | todo |  |
| nav.js | `speed` | 104 |  | todo |  |
| nav.js | `tick` | 106 |  | todo |  |
| nav.js | `B.vbar` | 122 |  | todo |  |
| nav.js | `draw` | 125 |  | todo |  |
| nav.js | `B.navStrip` | 149 |  | todo |  |
| nav.js | `geo` | 151 |  | todo |  |
| nav.js | `at` | 177 |  | todo |  |
| picker.js | `B.setSound` | 8 |  | todo |  |
| picker.js | `B.stepSound` | 21 |  | todo |  |
| picker.js | `B.recent` | 28 |  | todo |  |
| picker.js | `durT` | 32 |  | todo |  |
| picker.js | `B.libImport` | 35 |  | todo |  |
| picker.js | `libFile.onchange` | 36 |  | todo |  |
| picker.js | `libRestore.onchange` | 37 |  | todo |  |
| picker.js | `addItems` | 38 |  | todo |  |
| picker.js | `delItems` | 39 |  | todo |  |
| picker.js | `delFolder` | 43 |  | todo |  |
| picker.js | `moveTo` | 48 |  | todo |  |
| picker.js | `moveMenu` | 49 |  | todo |  |
| picker.js | `folderMoveMenu` | 54 |  | todo |  |
| picker.js | `B.libItemMenu` | 58 |  | todo |  |
| picker.js | `B.libFolderMenu` | 73 |  | todo |  |
| picker.js | `startRename` | 87 |  | todo |  |
| picker.js | `fin` | 98 |  | todo |  |
| picker.js | `inp.onkeydown` | 99 |  | todo |  |
| picker.js | `inp.onblur` | 100 |  | todo |  |
| picker.js | `recentIds` | 107 |  | todo |  |
| picker.js | `isLib` | 108 |  | todo |  |
| picker.js | `libOf` | 109 |  | todo |  |
| picker.js | `libCat` | 110 |  | todo |  |
| picker.js | `fOfCat` | 111 |  | todo |  |
| picker.js | `row` | 114 |  | todo |  |
| picker.js | `cats` | 123 |  | todo |  |
| picker.js | `list` | 130 |  | todo |  |
| picker.js | `info` | 142 |  | todo |  |
| picker.js | `reveal` | 147 |  | todo |  |
| picker.js | `hear` | 148 |  | todo |  |
| picker.js | `select` | 149 |  | todo |  |
| picker.js | `choose` | 155 |  | todo |  |
| picker.js | `setCat` | 165 |  | todo |  |
| picker.js | `validCat` | 166 |  | todo |  |
| picker.js | `open` | 167 |  | todo |  |
| picker.js | `close` | 184 |  | todo |  |
| picker.js | `refresh` | 185 |  | todo |  |
| picker.js | `item` | 240 |  | todo |  |
| picker.js | `libRow` | 242 |  | todo |  |
| picker.js | `libTree` | 243 |  | todo |  |
| picker.js | `mySounds` | 253 |  | todo |  |
| picker.js | `B.soundTree` | 263 |  | todo |  |
| picker.js | `toggleCat` | 275 |  | todo |  |
| picker.js | `visibleLib` | 276 |  | todo |  |
| picker.js | `paintSel` | 277 |  | todo |  |
| picker.js | `dropTarget` | 322 |  | todo |  |
| picker.js | `clearLDrop` | 323 |  | todo |  |
| rack.js | `selChans` | 8 |  | todo |  |
| rack.js | `sub` | 9 |  | todo |  |
| rack.js | `paintSel` | 10 |  | todo |  |
| rack.js | `stepW` | 11 |  | todo |  |
| rack.js | `stepI` | 12 |  | todo |  |
| rack.js | `paintStep` | 13 |  | todo |  |
| rack.js | `row` | 14 |  | todo |  |
| rack.js | `voxLane` | 27 |  | todo |  |
| rack.js | `mini` | 31 |  | todo |  |
| rack.js | `insp` | 35 |  | todo |  |
| rack.js | `render` | 84 |  | todo |  |
| rack.js | `localStep` | 102 |  | todo |  |
| rack.js | `stepTools` | 147 |  | todo |  |
| rack.js | `mod` | 148 |  | todo |  |
| rack.js | `every` | 149 |  | todo |  |
| rack.js | `setStep` | 170 |  | todo |  |
| rack.js | `B.setDuck` | 177 |  | todo |  |
| rack.js | `kickOf` | 180 |  | todo |  |
| rack.js | `selectCh` | 183 |  | todo |  |
| rack.js | `B.toggleMute` | 190 |  | todo |  |
| rack.js | `selHint` | 229 |  | todo |  |
| rack.js | `after` | 230 |  | todo |  |
| rack.js | `moveSel` | 232 |  | todo |  |
| rack.js | `muteSel` | 240 |  | todo |  |
| rack.js | `cloneSel` | 241 |  | todo |  |
| rack.js | `clearSel` | 252 |  | todo |  |
| rack.js | `deleteSel` | 253 |  | todo |  |
| rack.js | `copyCells` | 266 |  | todo |  |
| rack.js | `pasteCells` | 271 |  | todo |  |
| rack.js | `rackKey` | 281 |  | todo |  |
| rack.js | `dropTakes` | 296 |  | todo |  |
| rack.js | `delCh` | 302 |  | todo |  |
| rack.js | `move` | 336 |  | todo |  |
| rack.js | `ascItems` | 374 |  | todo |  |
| rack.js | `clearDrop` | 384 |  | todo |  |
| rack.js | `stepPat` | 414 |  | todo |  |
| rack.js | `eqResp` | 433 |  | todo |  |
| rack.js | `eqPath` | 437 |  | todo |  |
| rack.js | `drawEq` | 442 |  | todo |  |
| rack.js | `eqBox` | 448 |  | todo |  |
| rack.js | `miniPath` | 450 |  | todo |  |
| rack.js | `ascBox` | 455 |  | todo |  |
| rack.js | `ascLine` | 463 |  | todo |  |
| rack.js | `fx` | 470 |  | todo |  |
| rack.js | `renderMix` | 515 |  | todo |  |
| rack.js | `sizeCv` | 559 |  | todo |  |
| rack.js | `drawSpec` | 560 |  | todo |  |
| rack.js | `drawScope` | 576 |  | todo |  |
| roll.js | `isBlack` | 7 |  | todo |  |
| roll.js | `q8` | 8 |  | todo |  |
| roll.js | `size` | 12 |  | todo |  |
| roll.js | `rr` | 17 |  | todo |  |
| roll.js | `snapOn` | 18 |  | todo |  |
| roll.js | `snapSize` | 19 |  | todo |  |
| roll.js | `snapOf` | 20 |  | todo |  |
| roll.js | `tool` | 21 |  | todo |  |
| roll.js | `geom` | 23 |  | todo |  |
| roll.js | `drawBg` | 32 |  | todo |  |
| roll.js | `drawKeys` | 47 |  | todo |  |
| roll.js | `draw` | 58 |  | todo |  |
| roll.js | `vis` | 67 |  | todo |  |
| roll.js | `status` | 99 |  | todo |  |
| roll.js | `drawVel` | 101 |  | todo |  |
| roll.js | `drawVelIn` | 107 |  | todo |  |
| roll.js | `render` | 129 |  | todo |  |
| roll.js | `phFn` | 151 |  | todo |  |
| roll.js | `xy` | 163 |  | todo |  |
| roll.js | `gxy` | 164 |  | todo |  |
| roll.js | `notesOf` | 165 |  | todo |  |
| roll.js | `pruneSel` | 166 |  | todo |  |
| roll.js | `SW` | 167 |  | todo |  |
| roll.js | `noteAt` | 168 |  | todo |  |
| roll.js | `showCut` | 169 |  | todo |  |
| roll.js | `cutPos` | 170 |  | todo |  |
| roll.js | `phLocal` | 174 |  | todo |  |
| roll.js | `phNear` | 177 |  | todo |  |
| roll.js | `phMove` | 183 |  | todo |  |
| roll.js | `phEnd` | 192 |  | todo |  |
| roll.js | `onMove` | 241 |  | todo |  |
| roll.js | `doSlice` | 279 |  | todo |  |
| roll.js | `endDrag` | 290 |  | todo |  |
| roll.js | `setVelAt` | 315 |  | todo |  |
| roll.js | `vxy` | 331 |  | todo |  |
| roll.js | `setScroll` | 342 |  | todo |  |
| roll.js | `zoomX` | 351 |  | todo |  |
| roll.js | `zoomY` | 357 |  | todo |  |
| roll.js | `fit` | 365 |  | todo |  |
| roll.js | `wheel` | 381 |  | todo |  |
| roll.js | `byPan` | 391 |  | todo |  |
| roll.js | `changed` | 427 |  | todo |  |
| roll.js | `plural` | 428 |  | todo |  |
| roll.js | `selectAll` | 429 |  | todo |  |
| roll.js | `deselect` | 430 |  | todo |  |
| roll.js | `jump` | 431 |  | todo |  |
| roll.js | `copyNotes` | 432 |  | todo |  |
| roll.js | `pasteNotes` | 442 |  | todo |  |
| roll.js | `dupNotes` | 454 |  | todo |  |
| roll.js | `deleteNotes` | 462 |  | todo |  |
| roll.js | `quantize` | 463 |  | todo |  |
| roll.js | `noteTools` | 470 |  | todo |  |
| roll.js | `tg` | 472 |  | todo |  |
| roll.js | `apply` | 473 |  | todo |  |
| roll.js | `setTool` | 501 |  | todo |  |
| roll.js | `key` | 518 |  | todo |  |
| sampler.js | `curCh` | 9 |  | todo |  |
| sampler.js | `vw` | 15 |  | todo |  |
| sampler.js | `info` | 16 |  | todo |  |
| sampler.js | `dur0` | 17 |  | todo |  |
| sampler.js | `regSec` | 18 |  | todo |  |
| sampler.js | `loopSec` | 19 |  | todo |  |
| sampler.js | `fmtS` | 20 |  | todo |  |
| sampler.js | `pct` | 21 |  | todo |  |
| sampler.js | `hz` | 22 |  | todo |  |
| sampler.js | `snapOn` | 23 |  | todo |  |
| sampler.js | `zero` | 24 |  | todo |  |
| sampler.js | `sq` | 27 |  | todo |  |
| sampler.js | `lin` | 28 |  | todo |  |
| sampler.js | `getK` | 29 |  | todo |  |
| sampler.js | `setK` | 30 |  | todo |  |
| sampler.js | `val` | 46 |  | todo |  |
| sampler.js | `slider` | 47 |  | todo |  |
| sampler.js | `seg` | 51 |  | todo |  |
| sampler.js | `tog` | 52 |  | todo |  |
| sampler.js | `ROOTS` | 53 |  | todo |  |
| sampler.js | `controls` | 56 |  | todo |  |
| sampler.js | `render` | 100 |  | todo |  |
| sampler.js | `busy` | 125 |  | todo |  |
| sampler.js | `geo` | 129 |  | todo |  |
| sampler.js | `draw` | 136 |  | todo |  |
| sampler.js | `dot` | 191 |  | todo |  |
| sampler.js | `tab` | 215 |  | todo |  |
| sampler.js | `drawOv` | 224 |  | todo |  |
| sampler.js | `zoomAt` | 242 |  | todo |  |
| sampler.js | `scrollBy` | 247 |  | todo |  |
| sampler.js | `fitView` | 248 |  | todo |  |
| sampler.js | `showPart` | 250 |  | todo |  |
| sampler.js | `mv` | 261 |  | todo |  |
| sampler.js | `up` | 263 |  | todo |  |
| sampler.js | `hitAt` | 273 |  | todo |  |
| sampler.js | `after` | 283 |  | todo |  |
| sampler.js | `setFrom` | 289 |  | todo |  |
| sampler.js | `addSlice` | 352 |  | todo |  |
| sampler.js | `listen` | 357 |  | todo |  |
| sampler.js | `liveLabels` | 374 |  | todo |  |
| sampler.js | `keys` | 381 |  | todo |  |
| sampler.js | `letGo` | 398 |  | todo |  |
| sampler.js | `ph` | 402 |  | todo |  |
| sampler.js | `fl` | 452 |  | todo |  |
| sampler.js | `act` | 461 |  | todo |  |
| sampler.js | `loadFiles` | 495 |  | todo |  |
| sampler.js | `B.stepSample` | 505 |  | todo |  |
| sampler.js | `bounceInto` | 539 |  | todo |  |
| sampler.js | `B.openSampler` | 550 |  | todo |  |
| sampler.js | `key` | 551 |  | todo |  |
| samples.js | `DB` | 9 |  | todo |  |
| samples.js | `open` | 11 |  | todo |  |
| samples.js | `r.onupgradeneeded` | 14 |  | todo |  |
| samples.js | `r.onsuccess` | 15 |  | todo |  |
| samples.js | `r.onerror` | 16 |  | todo |  |
| samples.js | `run` | 19 |  | todo |  |
| samples.js | `B.eraseSamples` | 27 |  | todo |  |
| samples.js | `toF` | 37 |  | todo |  |
| samples.js | `toI` | 38 |  | todo |  |
| samples.js | `entryOf` | 40 |  | todo |  |
| samples.js | `B.smpLoad` | 50 |  | todo |  |
| samples.js | `entry` | 62 |  | todo |  |
| samples.js | `B.smpMissing` | 64 |  | todo |  |
| samples.js | `B.smpInfo` | 65 |  | todo |  |
| samples.js | `hashPCM` | 67 |  | todo |  |
| samples.js | `B.smpStore` | 73 |  | todo |  |
| samples.js | `B.isAudioFile` | 86 |  | todo |  |
| samples.js | `B.audioFiles` | 87 |  | todo |  |
| samples.js | `decode` | 88 |  | todo |  |
| samples.js | `fileName` | 94 |  | todo |  |
| samples.js | `B.importSamples` | 96 |  | todo |  |
| samples.js | `tidyLater` | 194 |  | todo |  |
| samples.js | `B.smpUsed` | 198 |  | todo |  |
| samples.js | `B.cleanSamples` | 205 |  | todo |  |
| samples.js | `B.libStats` | 215 |  | todo |  |
| samples.js | `b64` | 218 |  | todo |  |
| samples.js | `unb64` | 219 |  | todo |  |
| samples.js | `B.smpPack` | 220 |  | todo |  |
| samples.js | `B.smpUnpack` | 229 |  | todo |  |
| samples.js | `B.projectSids` | 241 |  | todo |  |
| samples.js | `B.libBundle` | 242 |  | todo |  |
| samples.js | `B.libMerge` | 244 |  | todo |  |
| samples.js | `map` | 248 |  | todo |  |
| samples.js | `B.saveLibFile` | 265 |  | todo |  |
| samples.js | `B.loadLibFile` | 271 |  | todo |  |
| samples.js | `view` | 278 |  | todo |  |
| samples.js | `B.smpView` | 286 |  | todo |  |
| samples.js | `peakIn` | 288 |  | todo |  |
| samples.js | `B.smpPeak` | 298 |  | todo |  |
| samples.js | `B.smpFitBeats` | 304 |  | todo |  |
| samples.js | `dropPrep` | 315 |  | todo |  |
| samples.js | `trimCache` | 316 |  | todo |  |
| samples.js | `kKey` | 317 |  | todo |  |
| samples.js | `mkBuf` | 318 |  | todo |  |
| samples.js | `xfade` | 320 |  | todo |  |
| samples.js | `bufFor` | 325 |  | todo |  |
| samples.js | `want` | 337 |  | todo |  |
| samples.js | `B.smpBusy` | 341 |  | todo |  |
| samples.js | `runJobs` | 342 |  | todo |  |
| samples.js | `B.wsola` | 359 |  | todo |  |
| samples.js | `at` | 364 |  | todo |  |
| samples.js | `dbLin` | 387 |  | todo |  |
| samples.js | `B.smpPlay` | 390 |  | todo |  |
| samples.js | `B.smpZero` | 415 |  | todo |  |
| samples.js | `B.smpBounds` | 422 |  | todo |  |
| samples.js | `loud` | 425 |  | todo |  |
| samples.js | `B.smpDetectRoot` | 432 |  | todo |  |
| samples.js | `B.smpOnsets` | 448 |  | todo |  |
| samples.js | `B.smpAutoSlice` | 469 |  | todo |  |
| samples.js | `B.smpSlicePattern` | 480 |  | todo |  |
| samples.js | `colorOf` | 499 |  | todo |  |
| samples.js | `B.setSample` | 502 |  | todo |  |
| samples.js | `autoRoot` | 513 |  | todo |  |
| samples.js | `B.addSampler` | 519 |  | todo |  |
| samples.js | `B.useLibItem` | 533 |  | todo |  |
| samples.js | `B.bounceSound` | 546 |  | todo |  |
| samples.js | `B.sampleChannel` | 560 |  | todo |  |
| samples.js | `B.smpBake` | 573 |  | todo |  |
| samples.js | `B.smpPrepare` | 588 |  | todo |  |
| samples.js | `prepAll` | 589 |  | todo |  |
| samples.js | `B.smpWait` | 593 |  | todo |  |
| samples.js | `loadProject` | 601 |  | todo |  |
| settings.js | `accentHex` | 8 |  | todo |  |
| settings.js | `B.ac` | 10 |  | todo |  |
| settings.js | `applyLook` | 11 |  | todo |  |
| settings.js | `pct` | 26 |  | todo |  |
| settings.js | `getV` | 88 |  | todo |  |
| settings.js | `setV` | 89 |  | todo |  |
| settings.js | `row` | 97 |  | todo |  |
| settings.js | `seg` | 98 |  | todo |  |
| settings.js | `sw` | 99 |  | todo |  |
| settings.js | `ctlOf` | 100 |  | todo |  |
| settings.js | `kbd` | 132 |  | todo |  |
| settings.js | `keysHTML` | 133 |  | todo |  |
| settings.js | `aboutHTML` | 138 |  | todo |  |
| settings.js | `words` | 143 |  | todo |  |
| settings.js | `render` | 144 |  | todo |  |
| settings.js | `fillDynamic` | 160 |  | todo |  |
| settings.js | `fill` | 164 |  | todo |  |
| settings.js | `storageInfo` | 173 |  | todo |  |
| settings.js | `mb` | 177 |  | todo |  |
| settings.js | `B.openSettings` | 182 |  | todo |  |
| settings.js | `itemOf` | 187 |  | todo |  |
| settings.js | `B.save` | 221 |  | todo |  |
| settings.js | `testMetro` | 243 |  | todo |  |
| shell.js | `B.dirty` | 10 |  | todo |  |
| shell.js | `B.dirtyAll` | 11 |  | todo |  |
| shell.js | `P` | 14 |  | todo |  |
| shell.js | `arc` | 15 |  | todo |  |
| shell.js | `frac` | 16 |  | todo |  |
| shell.js | `paintCtl` | 17 |  | todo |  |
| shell.js | `B.setCtl` | 27 |  | todo |  |
| shell.js | `B.knob` | 28 |  | todo |  |
| shell.js | `B.fader` | 29 |  | todo |  |
| shell.js | `B.paintCtls` | 30 |  | todo |  |
| shell.js | `fmt` | 32 |  | todo |  |
| shell.js | `getParam` | 44 |  | todo |  |
| shell.js | `setParam` | 52 |  | todo |  |
| shell.js | `B.refreshCtls` | 66 |  | todo |  |
| shell.js | `scopeOf` | 67 |  | todo |  |
| shell.js | `ctlInput` | 69 |  | todo |  |
| shell.js | `mv` | 83 |  | todo |  |
| shell.js | `up` | 84 |  | todo |  |
| shell.js | `B.addAuto` | 96 |  | todo |  |
| shell.js | `B.hint` | 134 |  | todo |  |
| shell.js | `B.hintDefault` | 135 |  | todo |  |
| shell.js | `tipHide` | 138 |  | todo |  |
| shell.js | `tipShow` | 139 |  | todo |  |
| shell.js | `B.menu` | 160 |  | todo |  |
| shell.js | `m.onclick` | 167 |  | todo |  |
| shell.js | `B.closeMenu` | 170 |  | todo |  |
| shell.js | `restack` | 176 |  | todo |  |
| shell.js | `top` | 180 |  | todo |  |
| shell.js | `must` | 184 |  | todo |  |
| shell.js | `hides` | 194 |  | todo |  |
| shell.js | `r` | 196 |  | todo |  |
| shell.js | `winEl` | 201 |  | todo |  |
| shell.js | `defaults` | 202 |  | todo |  |
| shell.js | `box` | 204 |  | todo |  |
| shell.js | `B.resetLayout` | 215 |  | todo |  |
| shell.js | `place` | 216 |  | todo |  |
| shell.js | `pickFront` | 222 |  | todo |  |
| shell.js | `updBtns` | 226 |  | todo |  |
| shell.js | `buried` | 234 |  | todo |  |
| shell.js | `tabs` | 242 |  | todo |  |
| shell.js | `B.side` | 270 |  | todo |  |
| shell.js | `fitWins` | 278 |  | todo |  |
| shell.js | `minOf` | 295 |  | todo |  |
| shell.js | `edgeAt` | 297 |  | todo |  |
| shell.js | `showEdge` | 315 |  | todo |  |
| shell.js | `snapLines` | 323 |  | todo |  |
| shell.js | `snapTo` | 328 |  | todo |  |
| shell.js | `resizeWin` | 329 |  | todo |  |
| shell.js | `sx` | 337 |  | todo |  |
| shell.js | `stretchWin` | 352 |  | todo |  |
| shell.js | `B.win.fit` | 363 |  | todo |  |
| shell.js | `bar.onpointermove` | 386 |  | todo |  |
| shell.js | `hdr` | 411 |  | todo |  |
| shell.js | `B.setMode` | 422 |  | todo |  |
| shell.js | `B.setTempo` | 423 |  | todo |  |
| shell.js | `tempo.onpointermove` | 433 |  | todo |  |
| shell.js | `editTempo` | 439 |  | todo |  |
| shell.js | `done` | 443 |  | todo |  |
| shell.js | `i.onkeydown` | 444 |  | todo |  |
| shell.js | `i.onblur` | 445 |  | todo |  |
| shell.js | `ASC0` | 468 |  | todo |  |
| shell.js | `B.asc` | 469 |  | todo |  |
| shell.js | `B.ascSummary` | 484 |  | todo |  |
| shell.js | `B.setAsc` | 491 |  | todo |  |
| shell.js | `B.backups` | 501 |  | todo |  |
| shell.js | `B.backup` | 502 |  | todo |  |
| shell.js | `bkRender` | 510 |  | todo |  |
| shell.js | `loadData` | 531 |  | todo |  |
| shell.js | `loadAny` | 533 |  | todo |  |
| shell.js | `browser` | 548 |  | todo |  |
| shell.js | `B.addChannel` | 580 |  | todo |  |
| shell.js | `B.selectPattern` | 587 |  | todo |  |
| shell.js | `B.newPattern` | 588 |  | todo |  |
| shell.js | `B.editPattern` | 597 |  | todo |  |
| shell.js | `closePat` | 613 |  | todo |  |
| shell.js | `patAnchor` | 632 |  | todo |  |
| shell.js | `B.renameCurrentPattern` | 633 |  | todo |  |
| shell.js | `B.patMenu` | 634 |  | todo |  |
| shell.js | `B.deletePattern` | 646 |  | todo |  |
| shell.js | `lvl` | 686 |  | todo |  |
| shell.js | `frame` | 688 |  | todo |  |
| shell.js | `B.boot` | 721 |  | todo |  |
| shell.js | `start` | 723 |  | todo |  |
| sidechain.js | `R` | 8 |  | todo |  |
| sidechain.js | `mine` | 28 |  | todo |  |
| sidechain.js | `allPresets` | 29 |  | todo |  |
| sidechain.js | `shapeOf` | 30 |  | todo |  |
| sidechain.js | `changed` | 31 |  | todo |  |
| sidechain.js | `custom` | 32 |  | todo |  |
| sidechain.js | `B.ascLabel` | 34 |  | todo |  |
| sidechain.js | `dB` | 35 |  | todo |  |
| sidechain.js | `B.ascApply` | 37 |  | todo |  |
| sidechain.js | `B.ascPreset` | 44 |  | todo |  |
| sidechain.js | `B.ascSetChan` | 50 |  | todo |  |
| sidechain.js | `B.ascSmart` | 53 |  | todo |  |
| sidechain.js | `gaps` | 58 |  | todo |  |
| sidechain.js | `B.ascFit` | 72 |  | todo |  |
| sidechain.js | `apOf` | 83 |  | todo |  |
| sidechain.js | `B.ascAp` | 84 |  | todo |  |
| sidechain.js | `B.ascOwn` | 85 |  | todo |  |
| sidechain.js | `spec` | 88 |  | todo |  |
| sidechain.js | `bandE` | 98 |  | todo |  |
| sidechain.js | `thirds` | 100 |  | todo |  |
| sidechain.js | `plays` | 101 |  | todo |  |
| sidechain.js | `listenKick` | 102 |  | todo |  |
| sidechain.js | `listenPart` | 122 |  | todo |  |
| sidechain.js | `blur` | 135 |  | todo |  |
| sidechain.js | `depthFor` | 136 |  | todo |  |
| sidechain.js | `kickCurve` | 147 |  | todo |  |
| sidechain.js | `lenName` | 154 |  | todo |  |
| sidechain.js | `B.ascAutopilot` | 155 |  | todo |  |
| sidechain.js | `hash` | 187 |  | todo |  |
| sidechain.js | `apSigNow` | 188 |  | todo |  |
| sidechain.js | `B.ascSongDepth` | 194 |  | todo |  |
| sidechain.js | `lenMs` | 233 |  | todo |  |
| sidechain.js | `snapOn` | 235 |  | todo |  |
| sidechain.js | `render` | 236 |  | todo |  |
| sidechain.js | `apText` | 259 |  | todo |  |
| sidechain.js | `side` | 272 |  | todo |  |
| sidechain.js | `geo` | 303 |  | todo |  |
| sidechain.js | `X` | 309 |  | todo |  |
| sidechain.js | `ux` | 310 |  | todo |  |
| sidechain.js | `mid` | 311 |  | todo |  |
| sidechain.js | `curvePath` | 312 |  | todo |  |
| sidechain.js | `draw` | 313 |  | todo |  |
| sidechain.js | `eff` | 333 |  | todo |  |
| sidechain.js | `label` | 359 |  | todo |  |
| sidechain.js | `hit` | 368 |  | todo |  |
| sidechain.js | `pos` | 377 |  | todo |  |
| sidechain.js | `edited` | 378 |  | todo |  |
| sidechain.js | `snaps` | 380 |  | todo |  |
| sidechain.js | `snapX` | 381 |  | todo |  |
| sidechain.js | `rdp` | 383 |  | todo |  |
| sidechain.js | `applyStroke` | 390 |  | todo |  |
| sidechain.js | `end` | 439 |  | todo |  |
| sidechain.js | `byOff` | 528 |  | todo |  |
| sidechain.js | `paintStep` | 541 |  | todo |  |
| sidechain.js | `savePreset` | 561 |  | todo |  |
| sidechain.js | `done` | 566 |  | todo |  |
| sidechain.js | `i.onkeydown` | 576 |  | todo |  |
| sidechain.js | `red` | 582 |  | todo |  |
| sidechain.js | `chanSig` | 607 |  | todo |  |
| sounds.js | `hsh` | 39 |  | todo |  |
| sounds.js | `tint` | 40 |  | todo |  |
| sounds.js | `f` | 48 |  | todo |  |
| sounds.js | `slug` | 51 |  | todo |  |
| sounds.js | `add` | 52 |  | todo |  |
| sounds.js | `kit` | 68 |  | todo |  |
| sounds.js | `one` | 73 |  | todo |  |
| sounds.js | `TM` | 226 |  | todo |  |
| sounds.js | `PD` | 355 |  | todo |  |
| sounds.js | `VX` | 495 |  | todo |  |
| sounds.js | `FX` | 511 |  | todo |  |
| sounds.js | `B.catIds` | 551 |  | todo |  |
| sounds.js | `B.sndCat` | 552 |  | todo |  |
| sounds.js | `B.shortName` | 553 |  | todo |  |
| sounds.js | `tok` | 555 |  | todo |  |
| sounds.js | `index` | 564 |  | todo |  |
| sounds.js | `catOf` | 565 |  | todo |  |
| sounds.js | `some` | 566 |  | todo |  |
| sounds.js | `B.searchSounds` | 568 |  | todo |  |
| sounds.js | `B.findSound` | 593 |  | todo |  |
| sounds.js | `B.soundCatalog` | 595 |  | todo |  |
| sounds.js | `B.soundCount` | 596 |  | todo |  |
| vdsp.js | `yieldUI` | 8 |  | todo |  |
| vdsp.js | `rng` | 10 |  | todo |  |
| vdsp.js | `twiddles` | 15 |  | todo |  |
| vdsp.js | `fft` | 21 |  | todo |  |
| vdsp.js | `sineWin` | 38 |  | todo |  |
| vdsp.js | `stft` | 42 |  | todo |  |
| vdsp.js | `biq` | 62 |  | todo |  |
| vdsp.js | `runBiq` | 70 |  | todo |  |
| vdsp.js | `filtfilt` | 71 |  | todo |  |
| vdsp.js | `goertzel` | 76 |  | todo |  |
| vdsp.js | `V.findHum` | 80 |  | todo |  |
| vdsp.js | `score` | 92 |  | todo |  |
| vdsp.js | `V.noiseProfile` | 106 |  | todo |  |
| vdsp.js | `frames` | 108 |  | todo |  |
| vdsp.js | `mean` | 111 |  | todo |  |
| vdsp.js | `spec` | 115 |  | todo |  |
| vdsp.js | `V.denoise` | 138 |  | todo |  |
| vdsp.js | `V.clean` | 160 |  | todo |  |
| vdsp.js | `to16k` | 176 |  | todo |  |
| vdsp.js | `V.analyze` | 186 |  | todo |  |
| vdsp.js | `V.midi` | 229 |  | todo |  |
| vdsp.js | `V.hz` | 230 |  | todo |  |
| vdsp.js | `V.detectKey` | 234 |  | todo |  |
| vdsp.js | `corr` | 238 |  | todo |  |
| vdsp.js | `V.shiftCurve` | 250 |  | todo |  |
| vdsp.js | `ok` | 252 |  | todo |  |
| vdsp.js | `near` | 253 |  | todo |  |
| vdsp.js | `V.segments` | 294 |  | todo |  |
| vdsp.js | `V.psola` | 301 |  | todo |  |
| vdsp.js | `f0At` | 303 |  | todo |  |
| vdsp.js | `shAt` | 304 |  | todo |  |
| vdsp.js | `V.breaths` | 344 |  | todo |  |
| vdsp.js | `V.whisper` | 362 |  | todo |  |
| vdsp.js | `blep` | 374 |  | todo |  |
| vdsp.js | `V.vocoder` | 375 |  | todo |  |
| vdsp.js | `V.harmInterval` | 398 |  | todo |  |
| vdsp.js | `V.process` | 410 |  | todo |  |
| vdsp.js | `layer` | 416 |  | todo |  |
| vdsp.js | `blend` | 420 |  | todo |  |
| vdsp.js | `pan` | 429 |  | todo |  |
| vdsp.js | `V.neutral` | 452 |  | todo |  |
| vocals.js | `IDB` | 8 |  | todo |  |
| vocals.js | `open` | 10 |  | todo |  |
| vocals.js | `run` | 14 |  | todo |  |
| vocals.js | `mkBuf` | 21 |  | todo |  |
| vocals.js | `vocals` | 22 |  | todo |  |
| vocals.js | `takesOf` | 23 |  | todo |  |
| vocals.js | `maskOf` | 25 |  | todo |  |
| vocals.js | `cleanKey` | 31 |  | todo |  |
| vocals.js | `keyOf` | 32 |  | todo |  |
| vocals.js | `settingsOf` | 38 |  | todo |  |
| vocals.js | `B.vocalBuffer` | 42 |  | todo |  |
| vocals.js | `B.takeReady` | 47 |  | todo |  |
| vocals.js | `B.takePeaks` | 49 |  | todo |  |
| vocals.js | `noiseBuf` | 59 |  | todo |  |
| vocals.js | `setStatus` | 68 |  | todo |  |
| vocals.js | `want` | 69 |  | todo |  |
| vocals.js | `pump` | 70 |  | todo |  |
| vocals.js | `say` | 77 |  | todo |  |
| vocals.js | `reprocess` | 104 |  | todo |  |
| vocals.js | `B.reprocessVocals` | 105 |  | todo |  |
| vocals.js | `loadTakes` | 108 |  | todo |  |
| vocals.js | `B.takeMissing` | 116 |  | todo |  |
| vocals.js | `newTrack` | 121 |  | todo |  |
| vocals.js | `B.addVocalTrack` | 127 |  | todo |  |
| vocals.js | `curTrack` | 128 |  | todo |  |
| vocals.js | `laneFor` | 130 |  | todo |  |
| vocals.js | `addTake` | 139 |  | todo |  |
| vocals.js | `B.importAudio` | 154 |  | todo |  |
| vocals.js | `B.demoVocal` | 167 |  | todo |  |
| vocals.js | `micBlocked` | 198 |  | todo |  |
| vocals.js | `openMic` | 199 |  | todo |  |
| vocals.js | `record` | 205 |  | todo |  |
| vocals.js | `proc.onaudioprocess` | 225 |  | todo |  |
| vocals.js | `noMic` | 234 |  | todo |  |
| vocals.js | `listMics` | 241 |  | todo |  |
| vocals.js | `stopRecording` | 250 |  | todo |  |
| vocals.js | `B.recording` | 267 |  | todo |  |
| vocals.js | `b64` | 272 |  | todo |  |
| vocals.js | `unb64` | 277 |  | todo |  |
| vocals.js | `B.vocBundle` | 280 |  | todo |  |
| vocals.js | `B.takesBytes` | 289 |  | todo |  |
| vocals.js | `B.loadBundle` | 290 |  | todo |  |
| vocals.js | `merge` | 297 |  | todo |  |
| vocals.js | `B.saveProjectFile` | 302 |  | todo |  |
| vocals.js | `B.offlineCopy` | 304 |  | todo |  |
| vocals.js | `recHelp` | 328 |  | todo |  |
| vocals.js | `saveTake` | 353 |  | todo |  |
| vocals.js | `mine` | 393 |  | todo |  |
| vocals.js | `allPresets` | 394 |  | todo |  |
| vocals.js | `B.mkVocal` | 397 |  | todo |  |
| vocals.js | `fxBase` | 404 |  | todo |  |
| vocals.js | `B.vocalPresetInto` | 405 |  | todo |  |
| vocals.js | `applyPreset` | 412 |  | todo |  |
| vocals.js | `stepPreset` | 419 |  | todo |  |
| vocals.js | `pct` | 425 |  | todo |  |
| vocals.js | `getK` | 475 |  | todo |  |
| vocals.js | `setK` | 476 |  | todo |  |
| vocals.js | `custom` | 478 |  | todo |  |
| vocals.js | `afterChange` | 479 |  | todo |  |
| vocals.js | `B.vocalChanged` | 484 |  | todo |  |
| vocals.js | `B.vocDetectKey` | 487 |  | todo |  |
| vocals.js | `detectKey` | 492 |  | todo |  |
| vocals.js | `slider` | 502 |  | todo |  |
| vocals.js | `seg` | 503 |  | todo |  |
| vocals.js | `tabOn` | 507 |  | todo |  |
| vocals.js | `cleanMsg` | 509 |  | todo |  |
| vocals.js | `render` | 514 |  | todo |  |
| vocals.js | `editAt` | 582 |  | todo |  |
| vocals.js | `nn` | 583 |  | todo |  |
| vocals.js | `segsOf` | 584 |  | todo |  |
| vocals.js | `redraw` | 585 |  | todo |  |
| vocals.js | `drawGraph` | 586 |  | todo |  |
| vocals.js | `line` | 636 |  | todo |  |
| vocals.js | `tag` | 661 |  | todo |  |
| vocals.js | `hitSeg` | 662 |  | todo |  |
| vocals.js | `moveNote` | 669 |  | todo |  |
| vocals.js | `previewOpts` | 677 |  | todo |  |
| vocals.js | `preview` | 678 |  | todo |  |
| vocals.js | `replay` | 685 |  | todo |  |
| vocals.js | `setBypass` | 693 |  | todo |  |
| vocals.js | `done` | 748 |  | todo |  |
| vocals.js | `i.onkeydown` | 749 |  | todo |  |
| vocals.js | `i.onblur` | 750 |  | todo |  |
| vocals.js | `secAt` | 780 |  | todo |  |
| vocals.js | `endDrag` | 794 |  | todo |  |
| vocals.js | `padShow` | 805 |  | todo |  |
| vocals.js | `padSet` | 812 |  | todo |  |
| vocals.js | `padUp` | 826 |  | todo |  |
| vocals.js | `savePreset` | 831 |  | todo |  |
| vocals.js | `B.openVocal` | 859 |  | todo |  |
| vocals.js | `B.vocTabFor` | 861 |  | todo |  |
| vocals.js | `B.cleanAudio` | 866 |  | todo |  |
| vocals.js | `B.takeInfo` | 878 |  | todo |  |
| vocals.js | `B.vocNoteBoxes` | 880 |  | todo |  |
<!-- functions:end -->
