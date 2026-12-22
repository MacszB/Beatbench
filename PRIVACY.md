# Privacy policy

*Beatbench, version 0.1 and later. Last updated: 22 December 2026.*

Beatbench is a desktop app that runs on your own PC. It has no accounts, no analytics, no ads and no
tracking, and it does not "phone home".

## What stays on your PC

- **Your projects, sounds, recordings and settings** are saved on your computer only: in
  `%APPDATA%\BeatbenchNative` (settings, autosave, backups, your sounds and vocal takes) and wherever
  you save project files and exports.
- **Microphone and audio input** are used only while you record or monitor, and what you record is
  saved only on your PC.
- **Crash reports**: if Beatbench crashes, it writes a report and a crash dump to your temporary folder
  (`%TEMP%\beatbench-crash.txt` and `.dmp`). They are never sent anywhere; you can share them yourself
  if you want help with a crash.
- **API keys** you enter for the assistant are kept in Windows Credential Manager on your PC.

## When Beatbench uses the internet

Only in one case, and only if you turn it on: the **assistant** with an online provider.

- By default the assistant is the **built-in helper**, which runs entirely on your PC and sends nothing.
- If you choose **Claude (Anthropic)** or **Gemini (Google)** in Settings, Assistant, and enter your own
  API key, the messages you type to the assistant and a short description of your project (tempo,
  channels, patterns) are sent to that provider to get an answer, along with your key. Their own terms
  and privacy policies apply; links to them are shown in Settings, Assistant:
  - Anthropic: https://www.anthropic.com/legal/privacy
  - Google: https://policies.google.com/privacy
- If you turn on **web research**, the chosen provider may search the web for artists or songs you
  mention, on its side.
- If you choose a **local model** (Ollama, LM Studio and the like), messages go to the address you
  enter, usually a program on your own PC.

Links in the app (help pages, licences, provider sites) open in your web browser like any other link.

## Third-party plug-ins

VST3 plug-ins you add are separate programs made by others. They run inside Beatbench but are not part
of it, and they may have their own privacy practices.

## Children

Beatbench collects no personal information from anyone, including children.

## Changes

Changes to this policy are made in this file, and its history is public in this repository.

## Contact

Open an issue at https://github.com/MacszB/Beatbench/issues.
