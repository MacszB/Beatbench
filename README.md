# Beatbench Native

A C++20 / JUCE 8 Windows desktop port of the Beatbench web app. The plan lives in the
Claude Doc "Beatbench Native: JUCE/C++ port plan"; the web app in
`reference/beatbench-web/` is the source of truth for behaviour and numbers.

## Status

Phases 0-7 done (engine, sounds, every window, export and projects, sampler, MIDI, sidechain, vocals,
assistant); Phase 8 (polish and release) under way. See `docs/PORTING_LOG.md` for progress and the next
step, and `docs/USER_GUIDE.md` for how to use the app.

## Build, test, install

```powershell
. .\tools\devshell.ps1                  # the MSVC environment
cmake --preset win-release
cmake --build --preset win-release
ctest --preset win-release              # unit and golden tests
.\tools\make-installer.ps1             # build\installer\Beatbench-<version>-setup.exe (needs Inno Setup 6)
```

The app also has self-tests that drive it without real input and save a report and pictures to %TEMP%,
for example `Beatbench.exe --play-selftest`, `--mix-selftest`, `--list-selftest`, `--voc-selftest`,
`--assist-selftest`, `--learn-selftest`, `--export-selftest`. The C++ runtime is linked in (/MT), so the
installed app needs nothing else on a clean PC. Release builds keep `Beatbench.pdb` beside the exe for
reading crash dumps (`%TEMP%\beatbench-crash.dmp`); it isn't shipped.

## Requirements

Run `tools/check-env.ps1` to check them all:

- Windows 10/11 x64, 10 GB free disk
- Visual Studio 2026 with the Desktop C++ workload and C++ AddressSanitizer
  (brings MSVC, CMake and Ninja)
- Git, Node.js LTS (tooling only), Edge or Chrome (reference renders)
- Optional: the Steinberg ASIO SDK in `external/asiosdk` (see ASIO below) and the
  Yamaha Steinberg USB driver for the UR22mkII

## Pinned dependencies

| Component | Version | How |
|---|---|---|
| JUCE | **8.0.18-security** (commit e929d107, newest JUCE 8 tag on 2026-12-20) | git submodule `external/JUCE` |
| Catch2 | v3.16.1 | CMake FetchContent |

Every third-party component has an entry in `THIRD_PARTY.json` and its licence text in
`licenses/`; `tools/check-licenses.ps1` runs as a CMake test and fails when one is missing.

## Building

```powershell
git clone --recurse-submodules <repo> C:\Dev\BeatbenchNative
cd C:\Dev\BeatbenchNative
. .\tools\devshell.ps1          # VS 2026 x64 developer shell: cl, cmake, ninja
cmake --preset win-debug         # or win-release, win-asan
cmake --build --preset win-debug
ctest --preset win-debug
```

Outputs:

- `build/<preset>/BeatbenchNative_artefacts/<Config>/Beatbench.exe` - the app
- `build/<preset>/bb-cli_artefacts/<Config>/bb-cli.exe` - headless tool (`bb-cli tone out.wav`)
- `build/<preset>/bb-tests.exe` - unit tests (Catch2)

## ASIO

`BB_ASIO` (CMake cache variable) picks where the ASIO headers come from:

- `AUTO` (default): `EXTERNAL` when `external/asiosdk/common/asio.h` exists, otherwise `BUNDLED`,
  so ASIO is always on
- `EXTERNAL`: the Steinberg SDK you unpacked into `external/asiosdk` (kept out of git)
- `BUNDLED`: the copy JUCE 8.0.18 ships (Steinberg ASIO License or GPLv3)
- `OFF`: WASAPI only

## Layout

See the plan's "Repository layout and build" section. Libraries are added as their first
sources arrive: today `bb_juce` (JUCE modules, compiled once), `bb_engine`, `bb_io`.
