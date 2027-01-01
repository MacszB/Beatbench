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
| 2026-12-21 | **Render-ahead revisited for live MIDI: kept, made tight** instead of moving the engine onto the audio thread. The audio callback wakes the renderer after every block, and the ahead time follows the device and Settings > Audio engine: Responsive = one device block + 128 samples, Balanced (default) = one block + 384 samples (at least 8 ms), Stable = 40 ms. Live notes start in the renderer's next quantum. Measured: 512-sample WASAPI block, Balanced = 18.7 ms ahead, no short blocks while the demo plays; a 128-sample ASIO block gives 10.7 ms (Balanced) or 5.3 ms (Responsive) plus the block | Playback keeps sounding exactly like an export and the audio thread still never allocates or locks; the latency for playing is within the plan's 10 ms target at a small ASIO buffer. `LivePlayer::underruns()` counts short blocks; the play self-test reports it |
| 2026-12-21 | Sampler time-stretch with **Signalsmith Stretch** (the plan's library), not the web app's WSOLA | The plan names it; it keeps the pitch better than WSOLA on tonal material. Stretches are made in the background like the web app's |
| 2026-12-21 | Live MIDI notes are held with a long duration and faded over a short release when let go (synths); drum one-shots ring out; a sampler with its envelope or loop releases by its own envelope | The ported engines take a note's length when it starts (as the web app's do); this keeps them unchanged |

## Still open

- Licence route (AGPLv3 or JUCE free tier): ask before any release.
- Installer and code signing: ask in Phase 8.
- ASIO licence for released builds: Steinberg ASIO License (needs Steinberg's signed agreement
  before publishing) or GPLv3 (fits the AGPL route). Decide with the licence route.

## Installer and signing (Phase 8, 2026-12-21)

- Installer: **Inno Setup** (the user's choice, the plan's recommendation): setup.exe with Start-menu
  shortcut, uninstaller, the app's licence page, licenses\ and THIRD_PARTY_NOTICES.txt next to the exe.
- Code signing: **unsigned** (the user's choice): private use; SmartScreen warns once per download.

## Monitoring through the track's effects (monitorFx)

The web app sends the monitored voice into the track's live chain and strip, reverb and delay
included. The native app runs a copy of the track's voice effects (compressor, de-esser, tone, the voice
changer) with its volume and pan in the audio callback instead, so monitoring adds no delay; the reverb
and delay sends are left out, as they would cost the render-ahead (about 20 ms). Settings' help text says
what is heard.


## VST3 plugin hosting (2026-12-21, the user's choices)

- Scope: instruments and effects. A channel can play a VST3 instrument; each mixer strip and the master
  get effect slots.
- Crash safety: plugins are scanned in a separate helper process (a plugin that crashes while loading is
  marked broken); added plugins run inside Beatbench, as in most DAWs.
- The VST3 SDK bundled with JUCE is MIT-licensed (Steinberg, 2025): no licence acceptance is needed, and
  THIRD_PARTY.json already lists it.

## Audio tracks for instruments (2026-12-21, the user's choice on the card)

Audio tracks live in the channel rack (+ Add channel > Audio track): each picks its input (Input 1,
Input 2, or both as stereo) and has an arm switch; the toolbar's Record records the armed track while
the song plays, with the count-in. Takes land in the playlist like vocal takes but raw (no vocal
processing); the track's strip and its VST3 effects (amp simulators) shape the sound, and monitoring
goes through them (at the render-ahead's delay, since effects run on the render thread).

## Working without questions (2026-12-21)

The user asked for no more questions while they are away: open choices are made here, checked with
self-tests and pictures, and written down in this file.

## Recorded instruments (2026-12-23, the user asked for sounds that don't sound made by a robot)

- 105 organic sounds beside the 488 synthesized ones (native only: the web app has none). `tools/make-instruments.py`
  downloads free recordings, trims, levels, tunes and loops them, and writes `data/instruments.json` and
  `assets/instruments.zip` (Ogg Vorbis, mono, 21.8 MB, built into the program).
- Only collections that may be shipped inside a program: CC0, the Unlicense and CC BY 4.0 (jRhodes3d: credited in
  About's licences). Collections that allow music but not redistribution were left out.
- A project's recordings are decoded when it loads; others when first played, and those not used make room at 160 MB.
- MIDI import still picks synthetic sounds, as the web app does. The assistant sees the organic ones marked `*`.
- A project that uses an organic sound doesn't open with that sound in the web app.
- Glide (mono, legato, portamento; native only, asked for with a TikTok about it) is one knob per channel, 0 = off =
  exactly the old sound. Legato is on by itself for sounds that last as long as their note and off for ones that die
  away (keys, plucks, bells, 808s), as those would fall silent. Plug-ins keep their own glide. The web app ignores it.
- Everything on the internet stays opt-in: the check for updates runs when it is pressed, and at start only with the
  setting on (off by default). Report a problem only copies text.

## Sampler, tutorial and layering (2026-12-23, 0.1.6)

- The sampler stays non-destructive. Save to new channel renders what is heard to a new file on a new channel; the
  edited channel goes on with its own settings.
- Pitch slice (native only) is a pitch per slice, as in FL Studio's slicer, stored as `sl.pitch` and `sl.keep`. Both
  are written only when used, so other projects are still exactly what the web app writes; the web app ignores them.
- While a stretch is being made its stand-in has the right pitch and, after a pitch change, the wrong length (it was
  the other way round: a new pitch sounded like the old one). A tempo change alone sounds as in the web app.
- A new root note is demonstrated on the key that was the root: the root itself always sounds the same.
- Knobs and the BPM box hide the pointer while dragged (JUCE's unbounded mode) and put it back.
- The tutorial (assistant/Lesson, ui/LessonPanel) checks the project, not the clicks: any sound or rhythm ticks a
  line off. It points at the button of a closed window instead of opening it, so people learn where things are.
- Automatic sidechain switches in the mixer and the assistant wrote to the project's root instead of `asc`
  (`ascEnsure` returned the wrong object, in every release so far). It now returns `asc`.
- A narrow Sidechain window shows either the curve or the side panel; a small main window moves the window buttons to
  the toolbar's second row.

## Beatbattles (2026-12-23, asked for by the user)

- Beatbench never talks to beat-battle.net: it opens the site in the web browser and takes in the kit the user
  downloads there. No scraping and no logging in, so nothing breaks the site's rules or when its pages change.
- While a battle is on, new files in Downloads are looked at every 1.5 s. A file is taken when Windows' note of its
  origin names the site, when it is a ZIP named like the site's kits, or when it is a downloaded sound whose note names
  no site (private windows leave it out). Files that weren't downloaded, such as exports, are never taken.
- A battle's sounds are a library of their own (`battle` folder), separate from My sounds. Finishing removes them from
  the browser; the samples are deleted at the next start, and only those no song in the autosave, no backup and no
  library uses. Undo and the open song therefore never lose a sound. Project files carry their own samples.

## The built-in helper's vocabulary (2026-12-23, asked for by the user)

- It stays a set of rules on this computer: no model is shipped or downloaded. `HelperWords` knows the names of things,
  `HelperEdits` changes parts and the song, `HelperCommands` has the mix, the project and how a message is split.
- A message with several requests is tried out on a copy of the project, so each request sees what the ones before it did.
- "Change the lead" means other notes, not another sound; the reply says how to get the other. A part is edited in the
  pattern that has it, not in the one that is open.
- It deletes a channel only when the message says nothing else; otherwise it asks. A test holds this for every phrase.
- What a chat is about is kept only while the chat is open, and New chat forgets it.

## The assistant, second round (2026-12-24, 0.1.7, asked for by the user)

- The helper looks at a sentence in two ways. Short direct commands go to the phrases (`HelperCommands`) first; anything
  longer goes to `HelperMeaning` first, which works out who is meant, what is wrong or wished, and what is only a reason,
  a comparison or a question, and then says it in the phrases' own words.
- A long sentence in which only one word is known changes nothing: saying "I didn't get that" beats a wrong guess.
- `tests/unit/HelperBench.cpp` scores it on sentences with the changes that would be right (`BB_HELPER_BENCH=<file>`).
  A part of the sentences was never read while working on it: 70 of 150 right in 0.1.6, 91 of 150 now.
- Artists and songs are described by feel (`HelperStyles`: tempo, drums, chords, sounds). No melody or recording of theirs
  is stored or rebuilt.
- A song is analysed on this computer (`SongFeel`) and only a short description is kept. Beatbench doesn't download
  from links: sites such as YouTube don't allow it. Listen (`platform/Loopback`) records what the PC plays, without
  Beatbench's own sound, only after a press.
- Web research isn't part of Gemini's free plan, so asking for it made every message that named an artist fail. The app
  now goes on without it.

## 0.1.8 (2026-12-24, asked for by the user)

- **Offline AI:** Qwen3.5 4B run by llama.cpp's server as a hidden process that only this PC can reach. Downloaded on request
  (sizes and SHA-256 checked), not shipped. Messages of six words or fewer go to the rules first, which are exact for them.
- **Vocal words and chops** are made with Kokoro (Apache-2.0) by `tools/make-vocals.py`: no recordings of real people.
- **Free plug-ins:** `data/plugins.json` is made from `data/plugins/*.jsonl` by `tools/make-plugins.py`. One-click install only
  for open-source plug-ins whose project publishes a plain zip, pinned to a version, size and SHA-256. Everything else opens
  its maker's page: their licences don't let us pass them on. Installed under the user's own VST3 folder, no admin rights.
- **Finish the song** (`mix/Finish`): decides from measurements (`dsp/Loudness`, BS.1770), not from guesses. The balance is
  written into ordinary channel settings; the master is a project field, `finish`, run by `dsp/MasterStage` in place of
  the plain limiter. Projects without it sound exactly as before (the golden tests hold this).
  The levels for each kind of sound and the tone for each genre are our own starting values, not taken from a study.
- A song heard through Listen gives its tone only: the PC may be turned down, so its loudness means nothing.
- **Mixer strips are shared** (`Mixer::hold`): a note still ringing keeps the strip of a deleted channel until it has faded.
  Before, the strip was freed under it, which crashed on a new project (found with AddressSanitizer).
- **Long messages** (`assistant/HelperSeveral`): split into requests, each run on a copy that has the ones before it. When less
  than half of them make sense, the sentence is read as a whole, as before. Measured on sentences written by someone who
  hadn't seen the rules: 16 of 30 right (13 before), the offline AI 18; those were studied afterwards, so a new
  measurement needs new sentences.
- **The map of music** (`data/music/*.txt`, made into `data/music.txt` by `tools/make-music.py`, read by `assistant/MusicMap`):
  base styles have grooves, chords and sounds of their own; genres and artists point to one, with a tempo and a few changes.
  Written from general knowledge, not measured from recordings. Names that are ordinary words (`common.txt`) only count where
  the sentence says they are music ("an Air type beat", "like Air").
- **An unknown name is asked about**, never replaced by a random genre.
- **The offline AI and the helper:** a single request that names a genre or an artist goes to the helper first
  (`helperKnows`): the small model doesn't have the lists.
- **Autopilot in the background:** it works on a copy of the project; its result is thrown away when the song has changed
  meanwhile. On the project that showed the freeze it took 3 s on the window's thread.
- **Saving in the background** (`platform/SaveLater`): one thread, the newest text of a file wins, finished before the
  program closes or reads the file again.
- **A slide takes at most three quarters of its note** (`model::glideWithin`). The web app lets a slow glide run past
  the note's end, so it never arrives; that was a defect, not a feature. Live keys have no known length and keep the full time.

## 0.1.10 (2026-12-25, asked for by the user)

- **A window is a picture with a moving layer on top** (`ui/LayerCache`): `repaint()` makes the changed part of the picture again,
  `moved()` only draws the playhead or meters over it. Before, every step of a playhead drew all the notes, grid lines and
  rows beneath it. Playing with five windows on a 2560 x 1392 screen, one picture went from about 13 ms to about 0.6 ms.
- **Playheads follow the screen**: about 72 times a second on a 144 Hz one, 60 on a 60 Hz one, 30 with Light meters. The clock runs on between audio
  blocks and is pulled gently to what is heard.
- **A new sound renames the channel**, as the user asked. A name typed in Rename, or asked of the assistant, is marked `ownName`
  in the project and stays. Projects from before have no mark, so their channels are renamed when their sound changes.
- **Trying a sound in the beat** changes the project without an undo step and puts the channel back before anything is
  chosen, so choosing is one undo.
- **A preview clip is freed when the audio thread has let go of it**, not after a fixed number of newer ones.

## 0.1.11 (2026-12-31, asked for by the user)

- **AI vocals use Kokoro-82M** (Apache-2.0, 8-bit ONNX, 92 MB, and 16 voices), downloaded on request. The 326 MB original was no clearer in
  a speech-recognition check of 20 clips. The voices are not real people, and copying someone's voice isn't offered.
- **ONNX Runtime 1.30.0, not newer.** The 1.32 build holds code that sends usage data to Microsoft; this one has no
  network code (no winhttp, no collector address in the DLL). Its telemetry switch is turned off as well.
- **Words become sounds in our own code** (vocals/Pronounce: a word list, endings, letter rules), so no other program has to be
  shipped for it. Words that were guessed are named in the window, so they can be respelled.
- **Names come from the CMU dictionary and a list of our own** (data/voice/names.txt); misaki's lists have few of them.
- **Other languages: rules of our own** (data/voice/letters.txt), checked by letting a speech recogniser write the result down; other
  alphabets go through Windows' own ICU. It is an accent, not a native voice, and the guide says so. A second, larger voice model per
  language was not worth the download.
- **"To your song" plans, then reshapes** (vocals/Perform): the voice model works out how long each sound is and is made to tell, so
  the syllables are known exactly. A search then picks the sixteenths and the notes. Same words, song and take: the same result.
  Beatbench's own rules decide rapped or sung from the drums and notes (assistant::songFeel). It is the default style.
- **Singing is speech reshaped** with the WORLD vocoder, as for the built-in vocal chops: one small download does
  everything. A real singing model wasn't tried.
- **My sounds keeps an AI vocal's note** (`root`), so the sampler doesn't listen for it: speech has no single note, and a guess would
  shift the voice.
- **The Graph (F4)** follows a video the user sent (a beat built from equations, one curve at a time); the examples are formulas of our
  own. x is beats and y is semitones over the song's key, so one curve is both what you see and what you hear, at any tempo and in any
  key. The equations are read by a small parser of our own (graph/Formula): plain words for mistakes, and no other library.
- **A line is made again only when it changes**, away from the window, and swapped in at the same place in the loop.
- **Into the beat: notes, on a sampler channel made of the line's own sound** (graph/Voices). A line of steady notes becomes one looping tone with
  an envelope fitted to its loudness curve; hits that slide (kicks, 808s) become one sample with the slide in it. Loudness becomes velocity. In the
  tests every line of the examples stays within about 1 dB of the graph. "As one loop" keeps the exact curve for what notes can't say.
- **One effect in several places is one instance for each place**, linked: knob changes are passed on right away, the rest of the state (a
  loaded sample, a drawn curve) when a preset is picked or the window closes. A shared instance would mix the channels together.
- **A channel's own mix in a pattern** is kept in the pattern (`pattern.mix[channel]`, which the web app ignores). Only the engine sees it as a
  strip: `model::forEngine` makes a channel of it with that pattern's notes, so playback, exports, ducking, automation and plug-ins need nothing
  special. A VST3 instrument is loaded once more for each own mix and linked to the first, as one instance has only one output. It is opt-in: older
  projects sound the same, and one change still reaches every pattern unless the user says otherwise.
- **Plug-ins are shown where they work.** The user found the menus confusing, so a plug-in is a chip on the strip of the sound it changes, and
  adding one from a strip asks nothing. `model::setEffectScope` turns the plain choices (this sound, this pattern, several, the song) into strips.
- **The assistant changes the graph by rewriting equations, not by keeping notes behind them** (graph/Compose, assistant/HelperGraph). It answers
  with the whole changed sheet, so one Undo takes it back. A move or a new speed is checked by computing both equations; if the short form
  isn't the same, the longer one is written. Composed lines are the same few shapes a person would type (`12 + pick(2x, ...)`). Bare words ("make
  it sadder") mean the graph only when its window is in front; "make a trap beat" never does. Online assistants get the lines by number.
- **A curve that is drawn where its loudness is 0 says so.** The user copied a riser through the loop and only the last one sounded, because its
  loudness still began at beat 6.

## 0.1.12 (2027-01-01, asked for by the user)

- **Beats in the graph come from the same style tables as normal beats** (`beatIdea`, graph/Beats). The assistant first had six fixed examples
  and fell back to Hardtekk, which the user rightly found odd. `since(...)`, a new function, writes any drum pattern as one short equation.
- **An example's name is only shown while it is that example**, and a new graph is empty and has no name. Clicking the title names it.
- **With the Graph window in front, "make a trap beat" now means the graph** (in 0.1.11 it never did): the user asks for beats while looking at it.
  "In the channel rack" gives a normal beat. A mood on its own ("make it epic") changes the melody, a style ("make it epic house") the beat.
- **A window drag is applied once per screen refresh and drawn at once** (Workspace, platform/DrawNow), and every window is kept as a picture
  (LayerCache), so moving one doesn't draw its contents again.
- **A knob reports `soundChanged`, not `changed`.** The live player then reuses its copy of the notes (`model::copyKeepingNotes`) and copies only the
  rest. Copies are made before taking the lock and freed on the window thread, so the render thread never waits for a long song.
- **A volume that can't be heard says why** (`model::whySilent`), once per drag and only while playing.
