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

## Function table

_Generated in Phase 1._
