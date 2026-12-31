# Beatbench

A beat-making studio for Windows: a channel rack, piano roll, playlist and mixer, nearly 600 built-in
sounds (over 100 of them recordings of real instruments), a sampler, a vocal studio (record, noise cancel, auto-tune, voice changer, harmonies),
AI vocals (type words and a voice says or sings them), a graph that plays equations, automatic
sidechain, MIDI keyboards, VST3 instruments and effects with a library of free ones to get, one-button mixing and mastering, and
export to MP3, WAV or FLAC. A built-in assistant explains things and can make beats and melodies for you, with a real AI
that runs offline on your own PC if you like.

## Get it

Download the installer from the [Releases](../../releases) page and run it. Until the installer is
code-signed, Windows may show "Windows protected your PC": click **More info**, then **Run anyway**.

How to use it: [docs/USER_GUIDE.md](docs/USER_GUIDE.md).

**Code signing:** free code signing provided by [SignPath.io](https://signpath.io), certificate by [SignPath Foundation](https://signpath.org) (applied for: installers are signed once the project is accepted; until then they are unsigned).

Privacy: no accounts, no tracking; your work stays on your PC (the optional online assistant is the one exception). See [PRIVACY.md](PRIVACY.md).

## Community

[Join the Beatbench Discord](https://discord.gg/qKWFxNWgzs) to get help, report bugs, suggest ideas and share your beats.

## For developers

Beatbench is a C++20 / JUCE 8 port of the Beatbench web app (kept in `reference/beatbench-web/` as the
reference for behaviour). Progress and decisions: `docs/PORTING_LOG.md`, `docs/DECISIONS.md`.

### Build, test, install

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

### Requirements

Run `tools/check-env.ps1` to check them all:

- Windows 10/11 x64, 10 GB free disk
- Visual Studio 2026 with the Desktop C++ workload and C++ AddressSanitizer
  (brings MSVC, CMake and Ninja)
- Git, Node.js LTS (tooling only), Edge or Chrome (reference renders)
- Optional: the Steinberg ASIO SDK in `external/asiosdk` (see ASIO below) and the
  Yamaha Steinberg USB driver for the UR22mkII

### Pinned dependencies

| Component | Version | How |
|---|---|---|
| JUCE | **8.0.18-security** (commit e929d107, newest JUCE 8 tag on 2026-12-20) | git submodule `external/JUCE` |
| Catch2 | v3.16.1 | CMake FetchContent |

Every third-party component has an entry in `THIRD_PARTY.json` and its licence text in
`licenses/`; `tools/check-licenses.ps1` runs as a CMake test and fails when one is missing.

### Building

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

### ASIO

`BB_ASIO` (CMake cache variable) picks where the ASIO headers come from:

- `AUTO` (default): `EXTERNAL` when `external/asiosdk/common/asio.h` exists, otherwise `BUNDLED`,
  so ASIO is always on
- `EXTERNAL`: the Steinberg SDK you unpacked into `external/asiosdk` (kept out of git)
- `BUNDLED`: the copy JUCE 8.0.18 ships (Steinberg ASIO License or GPLv3)
- `OFF`: WASAPI only

### Layout

See the plan's "Repository layout and build" section. Libraries are added as their first
sources arrive: today `bb_juce` (JUCE modules, compiled once), `bb_engine`, `bb_io`.

## Licence

Beatbench is free software under the GNU Affero General Public License v3 ([LICENSE](LICENSE)). It is
built with [JUCE](https://juce.com) (AGPLv3), and uses LAME for MP3 export (LGPL) and the ASIO headers
JUCE ships (GPLv3). Every third-party component and its licence is listed in
THIRD_PARTY_NOTICES.txt next to the installed program (made by cmake/MakeNotices.cmake) and in the app
under Settings, About.
