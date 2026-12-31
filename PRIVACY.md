# Privacy policy

*Beatbench, version 0.1 and later. Last updated: 31 December 2026.*

Beatbench is a desktop app that runs on your own PC. It has no accounts, no analytics, no ads and no
tracking, and it does not contact anyone on its own: everything it does on the internet is something you
turn on or press.

## What stays on your PC

- **Your projects, sounds, recordings and settings** are saved on your computer only: in
  `%APPDATA%\BeatbenchNative` (settings, autosave, backups, your sounds and vocal takes) and wherever
  you save project files and exports.
- **Microphone and audio input** are used only while you record or monitor, and what you record is
  saved only on your PC.
- **Songs you give the assistant**: a file you drop on it is read on your PC and not copied. **Listen** hears the
  sound your PC is playing (not the microphone) for about 20 seconds after you press it, and stops by itself or when you
  press Stop. The sound is not saved and never sent; only a short description (tempo, key, drums and so on) is kept while
  the chat is open.
- **Crash reports**: if Beatbench crashes, it writes a report and a crash dump to your temporary folder
  (`%TEMP%\beatbench-crash.txt` and `.dmp`). They are never sent anywhere; you can share them yourself
  if you want help with a crash.
- **API keys** you enter for the assistant are kept in Windows Credential Manager on your PC.

## When Beatbench uses the internet

Only if you ask for it: the **assistant** with an online provider, the one-time downloads of the **offline AI** and the **AI vocals' voices**, the
**free plug-ins** you install or look up, and the **check for updates**.

### The assistant

- By default the assistant is the **built-in helper**, which runs entirely on your PC and sends nothing.
- If you choose **Claude (Anthropic)** or **Gemini (Google)** in Settings, Assistant, and enter your own
  API key, the messages you type to the assistant and a short description of your project (tempo,
  channels, patterns) are sent to that provider to get an answer, along with your key. Their own terms
  and privacy policies apply; links to them are shown in Settings, Assistant:
  - Anthropic: https://www.anthropic.com/legal/privacy
  - Google: https://policies.google.com/privacy
- If the assistant heard a song in that chat, its name and the short description go along with your messages. The song
  or its sound never does.
- If you turn on **web research**, the chosen provider may search the web for artists or songs you
  mention, on its side.
- The **offline AI** (Settings, Assistant) is downloaded once, when you press Download: the program that runs it
  (llama.cpp) from GitHub and the model (Qwen3.5 4B) from Hugging Face. Those sites see your IP address and which file
  was fetched, as with any download. After that it runs on your PC: what you write to it and your project never leave
  it, and it works without internet. **Delete it** in the same place removes its files
  (`%LOCALAPPDATA%\BeatbenchNative\offline-ai`).
- If you choose a **local model** (Ollama, LM Studio and the like), messages go to the address you
  enter, usually a program on your own PC.

### AI vocals

The voices are downloaded once, when you press **Download the voices**, from Hugging Face, which sees your IP address and
which files were fetched, as with any download. After that they run on your PC: the words you type and the vocals never leave it.
**Delete the voices** in the same window removes the files (`%LOCALAPPDATA%\BeatbenchNative\voices`).
(If you ask an online assistant for a vocal, what you write to it goes to that provider as described above.)

### Free plug-ins

The list of free plug-ins comes with Beatbench; looking through it sends nothing. **Get it** opens the maker's page in
your web browser, where the maker's own terms and privacy policy apply. **Install**, offered for some open-source
plug-ins, downloads that one file from its project's release page on GitHub, which sees your IP address and which file
was fetched.

### The check for updates

**Check for updates** (the ? menu, and Settings, About) asks GitHub for the number of the newest version.
**Look for updates when Beatbench starts** does the same at each start; it is off until you turn it on.
Nothing about you, your PC or your music is sent. As with any web address you visit, GitHub sees your
IP address and that the request came from Beatbench: https://docs.github.com/site-policy/privacy-policies/github-general-privacy-statement

**Report a problem** sends nothing: it writes a text with your Beatbench and Windows versions, processor,
memory and sound device, which you can read and change, copy, and post yourself.

## Links

Links in the app (help pages, licences, provider sites, Discord) open in your web browser like any other link.

## Beatbattles

**Start a battle** opens https://beat-battle.net in your web browser; Beatbench itself sends nothing to the site.
While a battle is on, Beatbench looks in your Downloads folder for a kit from that site: it reads the names of new
files and the note Windows keeps on where a file was downloaded from. It opens only files that came from the site or
are named like its kits, and downloaded sounds whose note doesn't say where they are from. Nothing about them leaves your PC, and it stops looking when you press **Finish**.

## Third-party plug-ins

VST3 plug-ins you add are separate programs made by others. They run inside Beatbench but are not part
of it, and they may have their own privacy practices.

## Children

Beatbench collects no personal information from anyone, including children.

## Changes

Changes to this policy are made in this file, and its history is public in this repository.

## Contact

Open an issue at https://github.com/MacszB/Beatbench/issues.
