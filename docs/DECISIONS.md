# Decisions

Decisions taken while building, with the reason. Open decisions from the plan use the
recommended option until the user decides otherwise.

| Date | Decision | Why |
|---|---|---|
| 2026-12-20 | Repository at `C:\Dev\BeatbenchNative` | Chosen by the user |
| 2026-12-20 | Visual Studio 2026 **Community** 18.13 | Chosen by the user |
| 2026-12-20 | JUCE pinned to **8.0.18-security** | Newest JUCE 8 tag (JUCE 9.0.7 also exists, but the plan targets JUCE 8). The `-security` tags are JUCE 8 maintenance releases (CHANGE_LIST.md: hardening of FLAC/MP3/Vorbis/WAV/ZIP/XML parsing) |
| 2026-12-20 | Catch2 v3.16.1 via FetchContent | Newest v3 tag |
| 2026-12-20 | All JUCE modules compiled once into the static library `bb_juce`; its include paths and definitions are re-exported | Avoids compiling JUCE three times (app, bb-cli, tests) and duplicate symbols |
| 2026-12-20 | `AppPaths` uses JUCE's `userApplicationDataDirectory` (no Windows-only code) | Already per-platform; nothing to put in `platform/windows/` yet |
| 2026-12-20 | ASIO source selectable with `BB_ASIO` (AUTO/EXTERNAL/BUNDLED/OFF) | JUCE 8.0.18 bundles Steinberg's ASIO headers under "Steinberg ASIO License or GPLv3" |
| 2026-12-20 | Use both: AUTO = Steinberg's SDK from `external/asiosdk` when present, otherwise JUCE's bundled copy | The user asked for both. Private builds need nothing more; which licence applies (Steinberg's signed agreement or GPLv3) is settled with the licence route before any release |
| 2026-12-20 | Default app name "Beatbench", project format `.bbz`, built-in helper as default assistant, offline auto-tune first, 48 kHz default rate | Recommended options in the plan's Open decisions table |

## Still open

- Licence route (AGPLv3 or JUCE free tier): ask before any release.
- Installer and code signing: ask in Phase 8.
- ASIO licence for released builds: Steinberg ASIO License (needs Steinberg's signed agreement
  before publishing) or GPLv3 (fits the AGPL route). Decide with the licence route.
