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
- **Next step:** the user installs the Yamaha Steinberg USB driver and connects the
  UR22mkII; then pick it in Audio settings, play the tone, and start Phase 1 (project model,
  `migrate()`, web JSON round trip).

## Function table

_Generated in Phase 1._
