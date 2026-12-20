# Porting log

Every JavaScript function in `reference/beatbench-web/` with its C++ location and status:
**todo**, **ported**, **verified** (tested against the web app), or **dropped** (with the reason).
The per-file tables are generated at the start of Phase 1 and kept up to date by hand.

## Where we are

- Phase: 0 (setup and skeleton)
- Next step: see the last entry in the journal below.

## Journal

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
- **Next step:** Phase 1, task 1: project model (ValueTree mirroring `B.S`), `migrate()`,
  `voxFill`/`smpFill`, web JSON import/export with round-trip tests. Start by generating the
  function table below from the JavaScript files.

## Function table

_Generated in Phase 1._
