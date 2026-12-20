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
| 2026-12-20 | **Correct behaviour over Chromium's defects** (the user: "make the best version and not build in delays"). Not reproduced: the extra 128-frame block on every delay-feedback pass, the stereo DelayNode reading its delayTime automation twice per block (glides at double speed), and oscillators reading their parameters from the wrong frame in their start block. Oscillators start sub-sample accurately always (Chromium only without automation and not in the first block). Kept, because they are not defects: buffer-source offsets rounded to whole frames, sub-sample buffer-source starts | The web app stays the reference for what things should sound like, not for its engine's bugs. Golden checks compare within tolerance; the deliberate differences are listed in the tests |
| 2026-12-20 | **Standing rule: never reproduce a browser defect.** The web app is the reference for how things are meant to sound, not for its browser's bugs. Audit of what is ported: removed the three above and the compressor's start-up dip (Chromium starts the detector at 0, clamping the gain for the first second of every render; here it starts at 1). Kept as intended behaviour: wavetable band-limiting and normalisation, the compressor's curve and envelope, the resamplers' latency, buffer-source offsets on whole frames, sub-sample starts, the spec's one-block minimum delay in feedback loops | The user: "that goes for all tries to reproduce defects introduced by the browser" |
| 2026-12-20 | **Live playback renders ahead** (`engine/LivePlayer`): a highest-priority thread runs the offline renderer (mixer, scheduler, voices) about 40 ms ahead into a lock-free ring buffer; the audio callback only copies. Not the plan's snapshot + audio-thread scheduler | Playback then sounds exactly like an export, and the audio thread cannot allocate or lock. 40 ms is below the web app's own 100 ms look-ahead. **Revisit in Phase 5** (live MIDI playing needs lower latency): move voices and the mixer onto the audio thread with preallocated strips and drive curves |

## Still open

- Licence route (AGPLv3 or JUCE free tier): ask before any release.
- Installer and code signing: ask in Phase 8.
- ASIO licence for released builds: Steinberg ASIO License (needs Steinberg's signed agreement
  before publishing) or GPLv3 (fits the AGPL route). Decide with the licence route.
