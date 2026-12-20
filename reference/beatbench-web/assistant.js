/* Beatbench assistant: chat dock, Claude via the sample capability, project actions, guided tours, offline helper */
(() => {
const B = BB, $ = B.$;
const msgs = $('#amsgs'), input = $('#ainput');
let sample = null, ready = false, busy = false, ctl = null, canSearch = false;
const hist = [], befores = [];

/* ---------- connection ---------- */
const RES_DESC = {auto:'Looks up artists and songs you mention', always:'Searches the web for every message (slower)', off:"Answers from Claude's own knowledge"};
function setMode() {
  const m = $('#aMode');
  m.textContent = !ready ? 'Connecting' : sample ? 'Claude' : 'Built-in helper';
  m.classList.toggle('live', !!sample);
  const r = B.L.research || 'auto';
  $('#abar').hidden = !(sample && canSearch);
  $('#aResT').textContent = 'Research: ' + r;
  $('#aRes').classList.toggle('act', r != 'off');
  $('#aResD').textContent = RES_DESC[r];
}
$('#aRes').onclick = () => { const o = ['auto', 'always', 'off']; B.L.research = o[(o.indexOf(B.L.research || 'auto') + 1) % 3]; B.saveL(); setMode(); };
B.on('boot', () => {
  setMode(); greet(); sugg();
  const use = window.claude && window.claude.use;
  if (!use) { ready = true; setMode(); return; }
  Promise.resolve(window.claude.use('sample')).then(async s => {
    sample = s || null;
    if (sample) { try { const lim = await sample.limits(); canSearch = !!(lim && lim.webSearch); } catch (e) { canSearch = false; } }
  }).catch(() => { sample = null; }).finally(() => { ready = true; setMode(); });
  setTimeout(() => { if (!ready) { ready = true; setMode(); } }, 15000);
});

/* ---------- rendering ---------- */
function md(text) {
  const lines = B.esc(text).replace(/\*\*(.+?)\*\*/g, '<b>$1</b>').replace(/`([^`]+)`/g, '<code>$1</code>').split('\n');
  let h = '', list = null;
  const close = () => { if (list) { h += `</${list}>`; list = null; } };
  lines.forEach(l => {
    const ul = l.match(/^\s*[-*•]\s+(.*)/), ol = l.match(/^\s*\d+[.)]\s+(.*)/);
    if (ul || ol) { const t = ul ? 'ul' : 'ol'; if (list != t) { close(); h += `<${t}>`; list = t; } h += `<li>${(ul || ol)[1]}</li>`; }
    else if (!l.trim()) close();
    else { close(); h += `<p>${l}</p>`; }
  });
  close();
  return h;
}
function addMsg(who, html) {
  const d = document.createElement('div');
  d.className = 'msg ' + who; d.innerHTML = html;
  msgs.append(d); msgs.scrollTop = msgs.scrollHeight;
  return d;
}
const dots = '<span class="dots"><i></i><i></i><i></i></span>';
function greet() {
  addMsg('a', md("Hi! I can show you where things are, explain how something works, or make ideas for you: beats, chords, bass lines, melodies and arrangements. Anything I change can be undone with one click."));
}
const SUGG = ['Beat inspired by Daft Punk', 'What makes Kaytranada’s drums bounce?', 'Make a trap beat', 'Chords in A minor', 'Write a bass line for my chords', 'Where do I change the tempo?', 'Show me around'];
function sugg() { $('#asugg').hidden = !B.cfg('chips'); $('#asugg').innerHTML = SUGG.map(s => `<button class="sug" type="button">${B.esc(s)}</button>`).join(''); }
B.on('cfg', k => { if (k == 'chips' || k == '*') sugg(); if (k == 'research' || k == '*') setMode(); });
$('#asugg').addEventListener('click', e => { const b = e.target.closest('.sug'); if (b) send(b.textContent); });

/* ---------- prompt ---------- */
const RULES = `You are the assistant built into Beatbench, a pattern-based music workstation that runs in the browser. Help the user find things in the interface, learn the workflow, and come up with musical ideas. Be warm, concise and concrete: usually under 110 words, plain sentences or a short list, no headings.

INTERFACE (guide target ids in square brackets):
- Toolbar: hint display [hint], Pattern/Song switch [mode], play [play], stop [stop], tempo display (drag up/down, scroll, or double-click to type) [tempo], position display [time], metronome [metronome], master volume knob and meter [master], Sidechain window button next to the metronome (click opens or closes the Sidechain window, where the automatic sidechain is switched on or off; right-click or Shift-click keeps that window on top like the other window buttons; a mint bar under it means the sidechain is on) [auto-sc], window buttons for playlist [btn-list], channel rack [btn-rack], piano roll [btn-roll], mixer [btn-mix], vocal studio [btn-voc], browser [btn-browser], assistant [btn-assist], undo [undo], project menu to copy/load/start over [project], help [help].
- Browser panel on the left: search [browser-search], sound library in folders by category (click to hear, drag onto the channel rack to add, or onto a channel to swap its sound, + adds) with a Browse all button [browser-sounds], patterns (click to edit, double-click to rename and recolor, right-click for rename/open/clone/delete, drag onto the playlist) [browser-patterns], grooves (one click adds a ready drum pattern and sets its tempo) [browser-grooves].
- Windows: drag the title bar to move, drag any edge or corner to resize (edges light up; they snap to the workspace and other windows, Alt places freely), double-click an edge to stretch it to that side (the channel rack's bottom edge fits all its channels), double-click the title bar to maximize, and the pin button in a window's title bar keeps it on top of the other windows even when another one is clicked (click it again to let go) [win-pin]; several windows can be pinned at once (the one used last is on top among them, except that a pinned window never buries another pinned window it would mostly cover, so a pinned channel rack stays visible over a pinned full-size playlist), and right-clicking or Shift-clicking a window's button in the top bar pins or unpins it even when it's hidden under other pinned windows; pinned windows show a mint dot on their top-bar button, and the right-click menu has Unpin all. The channel rack grows by itself when channels are added while all rows fit.
- Moving around in the piano roll and playlist: scroll moves up and down, Shift+scroll sideways, Ctrl+scroll (or a trackpad pinch) zooms where the mouse is, Alt+scroll (or Ctrl+Shift+scroll) makes rows taller or shorter (note height, track height), hold the middle mouse button and drag to move the view (a flick glides), the overview strip above the grid shows everything (drag its box to move, drag the box's sides to zoom, click to jump, scroll on it to zoom, double-click to fit) [roll-nav] [list-nav], the Fit button or F shows everything (all notes or the whole song) [roll-zoom] [list-zoom], + and - zoom, Home/End jump to the start/end, PageUp/PageDown scroll, arrow keys move the view when nothing is selected, and dragging notes, clips or a selection box to an edge scrolls along. The playlist's bar ruler stays on top while tracks scroll. Middle-drag also pans the channel rack and mixer.
- Channel rack window: pattern picker with new/clone/rename (Rename button or F2 renames the pattern and picks its color; right-click the picker for clone/delete) [rack-pattern], pattern length [rack-length], swing knob [rack-swing], channel rows with on/off light, pan and volume knobs, mixer insert number, name and step buttons (click steps, drag to paint, right-click erases; double-click a name opens its piano roll; scroll over a lit step to change its velocity, Shift-click for a soft hit; right-click a name for rename/clone/move/delete and step tools: shift, reverse, fill every 2/4/8, accent, humanize; Ctrl-click names to pick several channels and Shift-click for a range, then Alt+Up/Down moves them, Ctrl+C/Ctrl+V copies their steps and notes into other channels, Delete removes them, and right-click shows group actions such as mute, clone and clear) [rack-steps], add channel button that opens the sound picker (categories, search, arrow keys preview each sound, Enter adds) [rack-add], groove template per pattern with amount (shuffle, triplet, laid back, push, drunk) [rack-groove], selected channel bar with the sound name (click it to pick another; its left/right arrows flip through similar sounds while the beat plays), tone, tune, attack, release/decay and a Step tools menu [rack-inspector], + Vocal track button [rack-add-voc]. A vocal track's row shows its takes and opens the vocal studio instead of steps.
- Piano roll window: channel picker [roll-channel], snap switch and grid size from 1/32 to a bar (hold Alt while dragging to ignore snap) [roll-snap], key and scale highlight [roll-scale], tools Draw (P), Slice (C: click a note to cut it, swipe up or down to cut a chord) and Select (E) [roll-tools], Tools menu with quantize, humanize, legato, chop, strum and octave up/down [roll-fx], note grid (click adds, drag moves, drag right edge resizes, right-click deletes; Ctrl-drag box-selects from anywhere, Ctrl+Shift-drag adds to it, Ctrl-click adds or removes one note, dragging a selected note moves them all, Shift-drag drags a copy; Ctrl+A select all, Ctrl+D deselect, Ctrl+C/X/V copy, cut, paste, Ctrl+B duplicate after itself, Ctrl+Q quantize, arrows nudge by a semitone or grid step and Shift+arrows by an octave or beat, Delete removes) [roll-grid], velocity lane [roll-velocity] and a Pitch lane that bends notes for slides [roll-pitch], zoom [roll-zoom].
- Playlist window: pattern to paint with [list-pattern], snap switch and grid size bar/beat/step [list-snap], tools Draw (P), Slice (C: click a clip to cut it) and Select (E: drag a box around clips) [list-tools], timeline (click to place, drag to move; Ctrl-drag box-selects clips across tracks, Ctrl-click adds or removes one, dragging a selected clip moves the whole selection in time and between tracks, Shift-drag drags a copy, dragging a selected clip's edge trims them all; Ctrl+A, Ctrl+D, Ctrl+C/X/V (paste lands at the start marker), Ctrl+B duplicate after itself, arrows nudge by the snap size or a track, Delete removes; drag a clip's left or right edge to trim it or repeat the pattern, right-click deletes, click the ruler to set the start, drag the start marker's triangle in the ruler to move it (snaps to the grid), drag across the ruler to loop a section; while the song plays, drag the white playhead line (or its cap) to jump: playback waits while it's held and plays on from where it's let go (Alt ignores snap; the piano roll's playhead drags the same way); the Loop chip removes the loop) [list-grid], follow playhead [list-follow], add automation lane [list-auto] (automation lanes sit under the tracks: click to add points, drag them, right-click to delete; they play in Song mode; right-click any knob and choose Automate to create one), add bars [list-bars]. Vocal takes appear in the playlist as clips with their waveform: move, trim and cut them like pattern clips (with snap off or Alt held they move in fine steps), double-click one to open it in the vocal studio; audio files dropped on the playlist are imported as vocal takes. Vocal clips play in Song mode.
- Mixer window: strips with fader, pan, on/off and solo [mix-strips], effects panel for the selected strip with live spectrum, 3-band EQ, drive (saturation), stereo width, tone, reverb and delay sends, pan [mix-fx] and a sidechain duck section (pick the source, amount, release) [mix-sidechain]; selecting the master strip shows volume, master stereo width and a soft/hard clipper with a scope [mix-clipper] and a compact automatic sidechain box: on/off, preset, a preview of the dip, depth, and Edit… which opens the Sidechain window [mix-autosc].
- Sidechain window (its button next to the metronome, or Edit… in the mixer box): on/off, the only place besides the mixer box that switches the automatic sidechain [sc-on], Preview: plays a kick and a held chord through the current settings without the song, so the curve can be shaped by ear (stops when the song plays) [sc-preview], Hold to bypass: hear the mix without the sidechain while it's held [sc-bypass], presets (Classic duck, Big pump, Subtle glue, Gentle wave, Hard chop, Clean low end, 808 room, Bouncy, Breathing, Airy pulse, Offbeat pump, Half-time, Trance gate, Trance gate (accents), Stutter) plus the user's own, with ‹ › arrows to flip through them while listening, Save preset, and an edited preset shown as "name (edited)" [sc-preset], shape buttons Pump, Smooth, Hard, Gentle, Bounce, Swell, Gate, Ramp and Reverse (hovering one previews it on the curve), Draw for freehand sketching (or D) and a Snap switch [sc-shapes], the curve editor: the dip after each hit drawn across its length (drag points, double-click to add or remove one, right-click removes, drag the small circles to bend a segment, Snap or Shift snaps, Alt places freely; click a point and use the arrow keys to nudge it, Shift+arrows for bigger steps, Delete removes it, Tab picks the next point; hovering reads out the time and level; the mint area is what you hear at the current depth, a dot follows playback, and red dashed lines show where the next hit cuts the dip short) [sc-curve], Depth knob with its level in dB and an Automate button for a depth lane in the playlist (deeper in the drop, lighter in the verse), Length from 1/16 to 1 bar in time with the song with Fit to hits (sets the length to the usual gap between hits), Timing (duck up to 40 ms before or after the hit) and Follow velocity [sc-controls], Trigger: the kick, any chosen channels, or its own 16-step rhythm (click a step for a dip, right-click or Shift-click for a soft half-depth one, drag to paint, quick fills, ◀ ▶ to shift it, Invert; a playhead shows the step) [sc-trigger], Ducks: every channel with an on/off chip, its own depth and a live meter, plus Smart (depths by instrument: bass and 808s full, pads and chords a lot, leads and vocals a little, drums out), All and Reset; drums are out until added, channels with their own mixer sidechain keep it, and a channel's right-click menu in the channel rack can add it or leave it out [sc-targets], Band: duck the whole sound, only the lows under a split frequency (keeps pads full while clearing room for the kick) or only the highs [sc-band]. Autopilot (top of the side panel, on by default for new beats): it renders the kick and each channel on their own, measures the kick's punch, tail and body pitch and how much each sound's spectrum overlaps the kick and how loud it is, then sets the curve to match the kick, the length to the kick spacing, the split to the kick's body and every depth, and redoes it when channels, patterns, tempo or takes change. A Feel switch picks Clean (only clears room), Groove (adds an audible pulse) or Pump (big EDM breathing). Its depths show in mint with the reason on hover; anything the user changes by hand becomes theirs and autopilot leaves it alone until Hand back; Listen again redoes everything; Follow the song makes a Sidechain depth automation lane that is lighter where the song is sparse and full where it's busy [sc-autopilot].
- Vocal studio window (F8): vocal track picker [voc-track], + Track for harmonies, doubles or ad-libs [voc-new], Record from the microphone (a four-click count-in, then the song plays from the start marker; press again to stop; the take lands in the playlist) [voc-rec]. Claude blocks the microphone for every page inside it, so there Record opens Record for real: Download Beatbench.html, the whole app in one file carrying the current song and takes, which records for real when opened in Chrome or Edge on the user's computer, or record with a phone or any recorder and import the file. Project, then Save file / Open file moves a project with its vocal takes between copies. A microphone picker sits next to Record when a computer has several [voc-mic], count-in switch [voc-count], monitor switch to hear the microphone through the track's live effects (use headphones) [voc-mon], Noise cancel switch [voc-noise], Import audio for a vocal recorded elsewhere (WAV, MP3, M4A, OGG; files can also be dropped on the studio or the playlist) [voc-import], Demo vocal: a synthesized, slightly out-of-tune line to try the tools on [voc-demo], takes list (play, place at the start marker, save as MP3 with its effects, delete; double-click a name to rename) [voc-takes], pitch graph: sung notes in grey, tuned notes in mint, each note a block that can be dragged up or down by semitones (double-click puts it back; Reset note edits undoes them all), a readout of the note and cents under the pointer; click it to hear the take from there [voc-graph]. Under the graph: the preset menu with arrows to flip through presets (Tuning: Natural, Soft tune, Flex tune, Hard tune, Pop polish, Clean; Character: Hyperpop, Chipmunk, Kid, Deep voice, Giant, Demon, Robot, Vocoder, Alien, Ghost; Effects: Radio, Telephone, Megaphone, Whisper, Lo-fi, Bitcrushed; Harmony: Third above, Third below, Harmony stack, Octave stack, Choir) plus the user's own (Save preset), and Hold for original, which plays the raw recording while held [voc-preset] [voc-ab]. Four tabs: Auto-tune: on/off, key (Detect finds the key the takes are sung in [voc-detect]) and scale, twelve note buttons to take notes out of or put them into the scale [voc-notes], retune speed (Instant is the hard robotic sound, 50-120 ms natural), amount, humanize, flex-tune (leaves notes sung far from the scale on purpose alone) and natural vibrato (0% flattens the singer's vibrato, 100% keeps it, 200% doubles it) [voc-tune]; Voice: a pad to drag pitch (left/right) and size or formant (up/down) [voc-pad] and sliders in four groups: Character (pitch, formant, octave down, octave up), Style (robot, vocoder, whisper, growl, bitcrush, radio, alien), Movement (vibrato, vibrato speed, stereo doubler) and Polish (compress, de-esser, air, tone) [voc-fx]; Harmony: up to two extra voices a scale step away (3rd, 4th, 5th, 6th or an octave, above or below), level, width and loose (sounds like other singers), quick buttons [voc-harm]; Noise cancel: on/off, what it found in the take (noise level, where it learned it, hum), reduction, sensitivity, gate (quiets gaps between phrases), breaths, low cut, hum (finds 50 or 60 Hz mains hum), Hear what's removed, and an optional browser noise filter while recording [voc-clean]. Noise cancel learns the room's noise during the count-in and never changes the stored recording. Takes are stored in this browser, so suggest saving important takes as MP3. Beatbench cannot sing typed lyrics or generate a voice: the user records or imports it, and the Vox sound category has synthesized vocal chops for notes.
- Sampler window (the waveform button in the toolbar [btn-smp], the Sampler button under the channel rack, or double-click a sampler channel's name): a sampler channel plays a sound of the user's own. Channel picker and + Sampler [smp-ch], the sample's name with arrows that flip through its My sounds folder [smp-sample], Load file [smp-import], Play (Enter) [smp-play], the waveform [smp-wave] (drag Start, End, the fade dots and the orange loop handles; drag across the wave to pick the part that plays; click to hear it from there; scroll zooms), a keyboard (Alt-click a key makes it the root) [smp-keys], and boxes: Sample (fades, Reverse, Normalize, Snap to zero crossings, Trim silence, Save as new sound: keeps the edit in My sounds) [smp-trim], Pitch (root note, Detect finds the note [smp-detect], tune, fine tune, Fit to tempo: Auto or 1 beat to 8 bars, by Stretch that keeps the pitch (then tune changes pitch without changing the length) or Resample) [smp-pitch], Playback (One-shot or an Envelope with attack, decay, sustain, release; volume; Cut itself) [smp-env], Filter (low, high, band; cutoff, resonance) [smp-filter], Loop (on/off, crossfade) [smp-loop], Chop (equal parts, beats or hits; slice 1 plays on the root note, slice 2 a semitone up…; Make a pattern writes the slices in their original order; Save slices puts each slice in My sounds as its own sound) [smp-chop]. Right-clicking any channel offers "Sample this sound", which turns a built-in sound into a sampler.
- MIDI import: Import MIDI… under the channel rack [rack-midi], Import MIDI file… in the Project window, Tools ▾ > Import MIDI notes into this channel in the piano roll, or drop a .mid file on the channel rack, the playlist (it lands where it's dropped) or the piano roll (its notes go onto the channel being edited). A window lists the file's parts with a picture of their notes; for each the user picks what it becomes: an instrument category (Beatbench picks the closest sound, from the General MIDI instrument or the part's name), one drum sound, a drum kit split into kick, snare, hats, toms, cymbals and percussion channels (General MIDI channel 10; drums on the grid become steps, the rest notes), or one of their own channels. Options: use the file's tempo and key, quantize (off keeps the feel), every part in one pattern or one pattern per part, pattern length (auto; longer files are cut into sections, and sections that repeat share a pattern), arrange it in the playlist, skip empty bars at the start. One Ctrl+Z undoes the whole import. Patterns can be up to 16 bars long. The assistant can't open files itself, so it points the user to these.
- My sounds (top of the browser's sound list) [browser-my]: the user's own samples, kept in this browser. Import… or drop audio files (WAV, MP3, OGG, FLAC, M4A) on it, make folders (New folder), drag sounds and folders onto folders to move them, Ctrl-click to pick several, right-click for rename, move, duplicate, delete (with Undo), and back up or restore My sounds as a file. Click a sound to hear it, double-click or + to add it as a sampler channel, drag it onto the channel rack or onto a channel. The Browse all picker has My sounds and its folders too. Audio files dropped on the channel rack become sampler channels.
- Project menu [project] also lists automatic backups that can be restored.
- Settings (the gear button next to Help, or Ctrl+,) [settings]: Interface (accent colour, help on hover as the hint bar and/or pop-up tips, animations, position display as bars or minutes:seconds, sharps or flats, what middle C is called, meters), Audio (engine Responsive/Balanced/Stable against crackling, output device, metronome volume, sound and accent, playing sounds while editing, pausing when hidden), Recording (count-in 1 or 2 bars, recording timing offset, monitoring through effects, microphone, browser noise filter, preset and noise cancel for new vocal tracks), Editing (knob speed, scroll wheel on knobs, follow the playhead, new pattern length, new project tempo, undo steps), Assistant (web research, answer length, suggestion buttons), Export (MP3 quality, sample rate, ring-out), Storage (backup frequency and count, space used, free up space, reset window layout, reset settings, erase everything), a keyboard shortcut list and About. A search box finds any setting. Point users there for preferences; you can't change settings with actions.
- Export button in the toolbar [export] renders the whole song, the loop range or the current pattern (repeated 1-8 times) to an MP3 file at 320, 192 or 128 kbps, with an optional reverb tail; it opens a dialog where the user confirms the save.
- Keys: Space play/pause, L pattern/song, F5 playlist, F6 channel rack, F7 piano roll, F8 vocal studio, F9 mixer, F2 rename the current pattern, Ctrl+Z / Ctrl+Y undo/redo.
SOUND LIBRARY (${B.soundCount()} synthesized sounds; refer to one as "Category: Name", e.g. "808s: Distorted 808" or "Kicks: Punchy"; a short description like "dark 808" also works and picks the closest match):
${B.soundCatalog()}
Kicks, Snares, Claps, Rims & Snaps, Hats, Open Hats, Cymbals, Toms, Percussion and FX are one-shot hits for steps (FX risers and sweeps last 1-2 bars, so start them a bar or two before the drop). 808s and Bass play C2 on a step; write their notes in octaves 1 to 3, and 808 slides use the pitch bend value. Chords & Stabs play a whole chord from a single note, so write one note at a time with them. Log drums, Mallets & Bells, Keys, Plucks, Leads, Pads, Strings & Brass and Vox are played with notes.

HOW TO ACT: write your reply to the user first. When showing the user where something is, or when changing the project would help, end the reply with exactly one fenced block:
\`\`\`actions
[{"do":"guide","steps":[{"target":"rack-steps","text":"Click the squares here to add drum hits."}]}]
\`\`\`
Actions (all optional, run in order):
{"do":"guide","steps":[{"target":id,"text":"one short sentence"}]}  spotlight tour, 1-4 steps
{"do":"open","window":"rack|roll|list|mix|voc|sc|smp|browser|export"}  voc is the vocal studio, sc the Sidechain window, smp the Sampler, export opens the MP3 export dialog
{"do":"tempo","bpm":40-240}  {"do":"swing","amount":0-0.6}
{"do":"addChannel","sound":"Category: Name","name":"optional name"}
{"do":"sound","channel":name,"sound":"Category: Name"}  swaps the sound of an existing channel and keeps its notes and mix
{"do":"newPattern","name":"Verse drums","length":16|32|64}  later actions without "pattern" go into it
{"do":"selectPattern","pattern":name}
{"do":"renamePattern","pattern":name,"name":"New name","color":"#rrggbb optional"}  renames (and optionally recolors) a pattern; its playlist clips follow
{"do":"steps","channel":name,"pattern":optional name,"steps":"x---o---x--3x---"}  one char per 16th step: x = full hit, o = soft hit, 1-9 = velocity in ninths, - = rest; length = pattern length; for drums
{"do":"notes","channel":name,"pattern":optional name,"replace":true,"notes":[["A3",0,4,0.8],["C4",0,4,0.7]]}  [note, start step, length in steps, velocity 0-1, optional pitch bend in semitones -12..12 that glides over the note]; 16 steps = 1 bar; starts and lengths may use eighths of a step (e.g. 4.25) for an off-grid feel; for melodic channels
{"do":"place","pattern":name,"track":1-8,"bar":1-based,"repeat":count}  arrange in the playlist
{"do":"clearSong"}
{"do":"mix","channel":name,"vol":0-1,"pan":-1..1,"reverb":0-1,"delay":0-1,"tone":0-1,"drive":0-1,"width":0-1,"tune":-24..24,"attack":0-1,"release":0-1,"eq":{"low":dB,"mid":dB,"high":dB},"mute":bool,"solo":bool}
{"do":"sidechain","channel":target name,"source":source name or null to remove,"amount":0-1,"release":0.04-0.6}  ducks the target every time the source plays
{"do":"automate","channel":name or "master","param":"vol|pan|tone|rev|dly|drv|wid|eq0|eq1|eq2" (master: "master"),"points":[[bar,value],...]}  bar is 1-based and may be fractional; value 0-1 across the knob's range; replaces that lane
{"do":"groove","pattern":optional name,"type":"none|shuffle|triplet|laid|push|drunk","amount":0-1}
{"do":"master","vol":0-1.2,"width":0-2,"clip":"off|soft|hard","clipDrive":0-1}
{"do":"scale","key":"C".."B","scale":"major|minor|dorian|phrygian|mixolydian|harmonic minor|major pentatonic|minor pentatonic|off"}
{"do":"mode","value":"song|pattern"}  {"do":"play"}  {"do":"stop"}
{"do":"loop","from":bar,"to":bar}  loop that range in Song mode (1-based, end exclusive); {"do":"loop","off":true} removes it
{"do":"metronome","on":true|false}
{"do":"autoSidechain","on":true|false,"preset":name,"depth":0-1,"length":"1/16|1/8|1/8 dotted|1/4|1/4 dotted|1/2|1 bar","shape":"pump|smooth|hard|gentle|bounce|swell|gate|ramp","curve":[[x 0-1,volume 0-1,tension -1..1],...],"trigger":"kick|rhythm|channel name or [names]","rhythm":"x---x---x---x---","band":"full|lows|highs","crossover":Hz,"velocity":bool,"timing":-40..40 (ms),"channels":{"Bass":1,"Pad":0.5,"Hats":0},"smartDepths":true,"fitLength":true,"autopilot":true|false,"feel":"clean|groove|pump","listen":true,"followSong":true}  all optional; the preset applies first; smartDepths sets each channel's depth by instrument; fitLength sets the length to the gap between hits; in rhythm strings o is a soft (half-depth) step; channels sets each one's depth (0 leaves it out, drums are out unless given a depth); kick = every kick hit (every beat if there is no kick); rhythm sets its own 16-step trigger pattern
{"do":"sampler","channel":existing channel name or omit for a new sampler,"sample":"a sound in My sounds by name, or "Category: Name" to sample a built-in sound","name":"optional channel name",...}  then any of: "start","end" (0-1 of the sample),"fadeIn","fadeOut" (seconds),"reverse","normalize","cutItself" (true/false),"root":"C4","tune":-24..24,"fine":-100..100 (cents),"gain":dB,"envelope":true|false,"attack","decay","release" (seconds),"sustain":0-1,"filter":"off|lp|hp|bp","cutoff":0-1,"resonance":0-1,"loop":true|false,"loopStart","loopEnd" (0-1),"crossfade":seconds,"fit":"off|auto"|beats (1,2,4,8,16,32),"fitMode":"stretch|resample","chop":"off|equal|beats|hits","slices":2-32,"every":1|2|4|8 (beats/n),"sensitivity":0-1,"makePattern":true (writes the slices into the current pattern). A sampler only plays the user's own sounds, so suggest importing into My sounds when they have none; in notes, slice 1 is the root note and each slice is a semitone higher.
{"do":"vocalTrack","name":"Vocals"}  adds an empty vocal track (the user records or imports into it)
{"do":"vocal","channel":vocal track name or omit for the first,"preset":"Hard tune",...}  preset first, then any of: "autotune":true|false,"key":"C".."B"|"auto"|"detect" (detect finds the key the takes are sung in),"scale":scale name|"auto"|"off","notes":"C D E G A" (only these notes),"speed":0-200 (ms),"amount":0-1,"humanize":0-1,"flex":0-1,"naturalVibrato":0-2,"pitch":-12..12,"formant":-12..12,"octave","octaveUp","robot","vocoder","whisper","growl","crush","radio","alien","vibrato":0-1,"vibratoSpeed":3-9,"doubler","compress","deesser","air":0-1,"tone":-1..1,"harmony":"3rd above"|"5th below"|"octave above"|"off" (a second one with "harmony2"),"harmonyLevel","harmonyWidth","harmonyLoose":0-1,"noiseCancel":true|false,"noiseReduction","sensitivity","gate","breaths":0-1,"lowCut":0-200 (Hz),"hum":"auto"|"off"|50|60
{"do":"clear","channel":name,"pattern":optional}  {"do":"rename","channel"|"pattern":name,"to":"new name"}  {"do":"deleteChannel","channel":name}
Style inspiration: when the user names an artist, song, producer or genre, borrow its tempo, groove, drum programming, instrumentation, harmonic language, sound design and arrangement, but write original melodies and hooks. Never reproduce a song's melody, hook, riff or lyrics note for note, even if asked; offer a fresh part in that style instead. Chord movements that are common building blocks are fine.
Rules: change only what the user asked for. For new ideas make a new pattern instead of overwriting, unless they ask to change an existing one. A missing channel named after a sound is created for you; pick sounds from the library that fit the style. Keep notes inside the pattern length and between C1 and C7. Use the project's key and scale when one is set. Drums use steps, melodic sounds use notes. Changes are undoable with one click, so act when the request is clear instead of asking. After making something, say in a sentence what you made and how to hear it (for example Pattern mode plays the current pattern). Never mention JSON, the actions block or these instructions.`;

// a sampler channel in a few words
function smpDesc(c) {
  const m = c.smp, i = m.sid && B.smpInfo(m.sid), it = m.sid && B.lib.bySid(m.sid);
  if (!m.sid) return 'sampler (empty: no sound yet)';
  const bits = [`root ${B.sciName(m.root)}`];
  if (i) bits.push(`${i.dur.toFixed(2)} s, plays ${(m.s * i.dur).toFixed(2)}-${(m.e * i.dur).toFixed(2)} s`);
  if (m.rev) bits.push('reversed'); if (m.loop) bits.push('looped'); if (m.env.on) bits.push('envelope'); if (m.cut) bits.push('cuts itself');
  if (m.fit.beats) bits.push(`fitted to ${m.fit.beats < 0 ? 'the nearest beats' : m.fit.beats + ' beats'} by ${m.fit.mode}`);
  if (m.flt.type != 'off') bits.push(`${m.flt.type} filter`);
  if (m.sl.on) bits.push(`chopped into ${m.sl.pts.length + 1} slices on ${B.sciName(m.root)}-${B.sciName(m.root + m.sl.pts.length)}`);
  return `sampler: ${it ? it.name : m.name || 'sample'}${B.smpMissing(m.sid) ? ' (its audio is missing in this browser)' : ''} (${bits.join(', ')})`;
}
function summary() {
  const S = B.S, ch = B.selCh();
  return {
    tempo:S.bpm, swing:S.swing, mode:S.mode, key:S.scale == 'off' ? null : B.NN[S.key] + ' ' + S.scale,
    currentPattern:B.curPat().name, selectedChannel:ch ? ch.name : null, frontWindow:B.L.front,
    openWindows:Object.keys(B.L.wins).filter(k => B.L.wins[k].open),
    channels:S.channels.map((c, i) => ({name:c.name, sound:c.type == 'sampler' ? smpDesc(c) : c.type == 'vocal' ? `vocal track (${c.vox.preset}${c.vox.tune.on ? ', auto-tune on' : ''}${c.vox.harm && (c.vox.harm.a != 'off' || c.vox.harm.b != 'off') ? ', harmonies' : ''}${c.vox.clean && c.vox.clean.on ? ', noise cancel on' : ''})` : B.SOUNDS[c.type] ? `${B.SOUNDS[c.type].cat}: ${B.SOUNDS[c.type].name}` : c.type, insert:i + 1, vol:+c.vol.toFixed(2), pan:+c.pan.toFixed(2), reverb:+c.rev.toFixed(2), delay:+c.dly.toFixed(2), drive:+(c.drv || 0).toFixed(2) || undefined, width:+(c.wid || 0).toFixed(2) || undefined, tune:c.tune || undefined, duckedBy:c.duck && c.duck.src ? B.chan(c.duck.src)?.name : undefined, muted:c.mute || undefined, solo:c.solo || undefined})),
    master:{vol:S.master, width:S.mwid, clip:S.clip.mode},
    automation:S.autos.map(a => ({lane:B.autoName(a), points:a.pts.length})),
    patterns:S.patterns.map(p => ({name:p.name, length:p.len, groove:p.groove && p.groove.type != 'none' ? `${p.groove.type} ${Math.round(p.groove.amt * 100)}%` : undefined, content:Object.entries(p.data).map(([id, d]) => {
      const c = B.chan(id); if (!c) return null;
      const steps = d.steps.some(v => +v) ? d.steps.map(v => +v >= .75 ? 'x' : +v > 0 ? 'o' : '-').join('') : undefined;
      const notes = d.notes.length ? d.notes.slice(0, 64).map(n => { const r = [B.sciName(n.p), n.s, n.l, Math.round((n.v ?? .8) * 100) / 100]; if (n.b) r.push(n.b); return r; }) : undefined;
      return steps || notes ? {channel:c.name, steps, notes} : null;
    }).filter(Boolean)})),
    playlist:S.clips.slice(0, 80).map(k => k.a ? {vocalTake:B.take(k.a)?.name, track:k.t + 1, bar:+(k.s / 16 + 1).toFixed(3), seconds:+B.clipSec(k).toFixed(2)} : {pattern:B.pat(k.p)?.name, track:k.t + 1, bar:k.s / 16 + 1, bars:B.clipLen(k) / 16, startsAtStep:k.off || undefined}),
    vocalTakes:(S.takes || []).length ? S.takes.map(t => ({name:t.name, track:B.chan(t.ch)?.name, seconds:+t.dur.toFixed(1)})) : undefined,
    autoSidechain:S.asc && S.asc.on ? (() => { const a = B.asc(); return {summary:B.ascSummary(), preset:a.preset, depth:+a.amt.toFixed(2), lengthSteps:a.len, shape:a.shape, trigger:a.src == 'auto' ? 'kick' : a.src == 'rhythm' ? a.steps.map(v => +v >= .99 ? 'x' : +v > 0 ? 'o' : '-').join('') : B.ascSources().map(c => c.name), band:a.band, crossover:a.band == 'full' ? undefined : a.xover, autopilot:a.ap && a.ap.on ? {feel:a.ap.feel || 'groove', userOwns:[a.ap.locks && a.ap.locks.shape ? 'curve and length' : '', ...Object.keys(a.ap.locks && a.ap.locks.chans || {}).map(id => B.chan(id)?.name)].filter(Boolean)} : 'off'}; })() : 'off',
    mySounds:B.lib && B.lib.data().items.length ? {count:B.lib.data().items.length, sounds:B.lib.deep(null).slice(0, 60).map(it => it.folder ? `${B.lib.path(it.folder)}/${it.name}` : it.name)} : undefined,
    loop:S.loop ? {fromBar:S.loop.a / 16 + 1, toBar:S.loop.b / 16 + 1} : null, metronome:!!B.L.metro,
    tracks:S.tracks.map(t => t.name)
  };
}
const RES_CUE = /\b(style of|in the style|inspired|inspiration|sounds? like|vibe of|research|look up|looks? up|similar to|reference track|à la|a la|song|track|artist|album|band|producer|rapper|singer|remix of)\b|\b(beat|drums?|bass|chords?|melody|groove|something|vibe|style|production|mix)\s+like\b|["“‘][^"“”‘’]{2,}["”’]/i;
B.resCue = t => RES_CUE.test(t);
function buildInput(text, mode) {
  const prior = hist.slice(0, -1).slice(-10);
  while (prior.length && prior[0].role != 'user') prior.shift();
  const extra = mode == 'research'
    ? `RESEARCH: Use web search to look up the artists, songs or genres in the user's message: tempo, key or mode, drum groove and swing, chord language, bass and sound design, instrumentation and arrangement. Start your reply with 2-4 short bullets of what you found (approximate values are fine), then make original parts in that spirit and say in a sentence what you made. Search only for the music itself; never put project details into searches.\n\n`
    : mode == 'memory' ? `Web search is not available here, so answer about any artist or song from your own knowledge and say so in a few words.\n\n` : '';
  const len = B.cfg('replyLen'), style = len == 'short' ? 'ANSWER LENGTH: the user wants short answers: two or three sentences unless they ask for more.\n\n' : len == 'long' ? 'ANSWER LENGTH: the user likes detailed answers: explain the why and give examples.\n\n' : '';
  return [{role:'user', content:RULES}, ...prior, {role:'user', content:`${extra}${style}PROJECT RIGHT NOW:\n${JSON.stringify(summary())}\n\nUSER MESSAGE:\n${text}`}];
}
function sourcesHTML(src) {
  const ok = (src || []).filter(s => s && /^https?:\/\//i.test(String(s.url || ''))).slice(0, 6);
  if (!ok.length) return '';
  const host = u => { try { return new URL(u).hostname.replace(/^www\./, ''); } catch (e) { return 'link'; } };
  return `<div class="srcs"><span>Sources</span>${ok.map(s => `<a href="${B.esc(s.url)}" target="_blank" rel="noopener noreferrer" title="${B.esc(s.title || s.url)}">${B.esc(s.title || host(s.url))}</a>`).join('')}</div>`;
}
function split(text) {
  const i = text.search(/```\s*(actions|json)/i);
  if (i < 0) return {say:text.replace(/`{1,3}[a-z]*\s*$/i, '').trim(), raw:null};
  let rest = text.slice(i).replace(/^```\s*(actions|json)?/i, '');
  const j = rest.indexOf('```'); if (j >= 0) rest = rest.slice(0, j);
  return {say:text.slice(0, i).trim(), raw:rest.trim()};
}
function parseActs(raw) {
  if (!raw) return [];
  const tryP = s => { try { return JSON.parse(s); } catch (e) { return undefined; } };
  let v = tryP(raw) ?? tryP(raw.replace(/,\s*([\]}])/g, '$1'));
  if (v === undefined) { const a = raw.indexOf('['), b = raw.lastIndexOf(']'); if (a >= 0 && b > a) v = tryP(raw.slice(a, b + 1)); }
  if (v && !Array.isArray(v)) v = Array.isArray(v.actions) ? v.actions : [v];
  return Array.isArray(v) ? v.filter(x => x && typeof x == 'object') : [];
}

/* ---------- actions ---------- */
const KEYIX = k => { const m = String(k || '').trim().match(/^([A-Ga-g])([#b♯♭]?)/); if (!m) return null; let n = B.NN.indexOf(m[1].toUpperCase()); if (m[2] == '#' || m[2] == '♯') n++; if (m[2] == 'b' || m[2] == '♭') n--; return (n + 12) % 12; };
const fitLen = n => n <= 16 ? 16 : n <= 32 ? 32 : 64;
function run(acts) {
  const out = {done:[], errors:[], guide:null, before:null};
  let ctxPat = B.curPat();
  const touch = () => { if (!out.before) { out.before = B.snap(); B.commit(); } };
  const patOf = a => { if (a.pattern == null) return ctxPat; const p = B.findPat(a.pattern); if (p) return p; touch(); const np = B.mkPat(String(a.pattern).slice(0, 40), 16); B.S.patterns.push(np); out.done.push(`Made pattern ${np.name}`); return np; };
  const chOf = (name, want) => {
    let c = B.findCh(name);
    if (!c) { const t = B.findSound(name) || want; if (!t) return null; touch(); c = B.mkCh(t); if (name && B.norm(name) != B.norm(B.SOUNDS[t].name) && !B.SOUNDS[name] && !/^[^:]{2,30}:/.test(name)) c.name = String(name).slice(0, 32); B.S.channels.push(c); out.done.push(`Added channel ${c.name}`); }
    return c;
  };
  for (const a of acts) {
    try {
      switch (String(a.do || '').trim()) {
        case 'guide': out.guide = (a.steps || []).filter(s => s && s.target).slice(0, 6); break;
        case 'open': { const w = String(a.window || ''); if (['rack','roll','list','mix','voc','sc','smp'].includes(w)) B.win.open(w); else if (w == 'browser') B.side('browser', true); else if (w == 'export' && B.openExport) B.openExport(); break; }
        case 'tempo': { const v = +a.bpm; if (!(v >= 40 && v <= 240)) throw 'tempo out of range'; touch(); B.S.bpm = Math.round(v * 10) / 10; out.done.push(`Tempo ${B.S.bpm} BPM`); break; }
        case 'swing': { touch(); B.S.swing = B.clamp(+a.amount || 0, 0, .6); out.done.push(`Swing ${Math.round(B.S.swing / .6 * 100)}%`); break; }
        case 'addChannel': { const t = B.findSound(a.sound); if (!t) throw `no sound like ${a.sound}`; touch(); const c = B.mkCh(t); if (a.name) c.name = String(a.name).slice(0, 32); B.S.channels.push(c); B.S.sel = c.id; B.recent && B.recent(t); out.done.push(`Added ${B.SOUNDS[t].name} as ${c.name}`); break; }
        case 'sound': { const c = B.findCh(a.channel); if (!c) throw `no channel ${a.channel}`; if (c.type == 'vocal') throw `${c.name} is a vocal track and has no sound to swap`; const t = B.findSound(a.sound); if (!t) throw `no sound like ${a.sound}`; if (c.type != t) { touch(); const old = B.SOUNDS[c.type]; if (!old || c.name == old.name) c.name = B.SOUNDS[t].name; c.type = t; c.color = B.SOUNDS[t].color; out.done.push(`${c.name} now plays ${B.SOUNDS[t].name}`); } break; }
        case 'newPattern': { touch(); const p = B.mkPat(String(a.name || 'Pattern ' + (B.S.patterns.length + 1)).slice(0, 40), [16, 32, 64].includes(+a.length) ? +a.length : 16); B.S.patterns.push(p); ctxPat = p; B.S.cur = p.id; out.done.push(`New pattern ${p.name}`); break; }
        case 'renamePattern': {
          const p = a.pattern == null ? ctxPat : B.findPat(a.pattern); if (!p) throw `no pattern ${a.pattern}`;
          const nm = String(a.name || '').replace(/\s+/g, ' ').trim().slice(0, 40); if (!nm) throw 'renamePattern needs a name';
          touch(); const was = p.name; p.name = nm;
          if (typeof a.color == 'string' && /^#[0-9a-f]{6}$/i.test(a.color)) p.color = a.color.toLowerCase();
          out.done.push(was == nm ? `${nm} recolored` : `Renamed ${was} to ${nm}`); break;
        }
        case 'selectPattern': { const p = B.findPat(a.pattern); if (!p) throw `no pattern ${a.pattern}`; ctxPat = p; B.S.cur = p.id; break; }
        case 'steps': {
          const p = patOf(a), c = chOf(a.channel, 'kick'); if (!c) throw `no channel ${a.channel}`; if (c.type == 'vocal') throw `${c.name} is a vocal track (takes, not steps)`;
          const str = String(a.steps || '').replace(/\s|\|/g, '');
          touch();
          if (str.length > p.len && Object.keys(p.data).length == 0) p.len = fitLen(str.length);
          const cell = B.cell(p, c.id), binary = /^[01]+$/.test(str);
          const val = ch => !ch ? 0 : /[xX#*]/.test(ch) || (binary && ch == '1') ? 1 : /[oO]/.test(ch) ? .55 : /[1-9]/.test(ch) ? Math.round(+ch / 9 * 100) / 100 : 0;
          for (let i = 0; i < p.len; i++) cell.steps[i] = val(str[i]);
          if (!B.S.patterns.includes(p)) B.S.patterns.push(p);
          B.S.cur = p.id; ctxPat = p;
          out.done.push(`${c.name} steps in ${p.name}`); break;
        }
        case 'notes': {
          const p = patOf(a), c = chOf(a.channel, 'lead'); if (!c) throw `no channel ${a.channel}`; if (c.type == 'vocal') throw `${c.name} is a vocal track (takes, not notes); use a Vox sound for vocal chops`;
          const ns = (a.notes || []).map(n => {
            const o = Array.isArray(n) ? {p:n[0], s:n[1], l:n[2], v:n[3], b:n[4]} : {p:n.note ?? n.pitch ?? n.p, s:n.start ?? n.s, l:n.length ?? n.len ?? n.l, v:n.velocity ?? n.vel ?? n.v, b:n.bend ?? n.b};
            let pitch = B.parseNote(o.p); if (!isFinite(pitch)) return null;
            while (pitch < 24) pitch += 12; while (pitch > 96) pitch -= 12;
            const q8 = v => Math.round(v * 8) / 8, s = Math.max(0, q8(+o.s || 0)), l = Math.max(.125, q8(+o.l || 1));
            const nn = {p:pitch, s, l, v:B.clamp(o.v == null ? .8 : +o.v, .05, 1)}, bd = B.clamp(Math.round((+o.b || 0) * 10) / 10, -12, 12);
            if (bd) nn.b = bd;
            return nn;
          }).filter(Boolean);
          if (!ns.length) throw 'no usable notes';
          touch();
          const end = Math.max(...ns.map(n => n.s + n.l));
          if (end > p.len && end <= 64) { p.len = fitLen(end); Object.keys(p.data).forEach(id => B.cell(p, id)); }
          const cell = B.cell(p, c.id);
          ns.forEach(n => { n.s = Math.min(n.s, p.len - 1); n.l = Math.min(n.l, p.len - n.s); });
          cell.notes = a.replace === false ? cell.notes.concat(ns) : ns;
          B.S.cur = p.id; B.S.sel = c.id; ctxPat = p;
          out.done.push(`${ns.length} notes for ${c.name} in ${p.name}`); break;
        }
        case 'place': {
          const p = a.pattern != null ? B.findPat(a.pattern) : ctxPat; if (!p) throw `no pattern ${a.pattern}`;
          const t = B.clamp((+a.track || 1) - 1, 0, B.S.tracks.length - 1), s0 = Math.max(0, ((+a.bar || 1) - 1) * 16), n = B.clamp(+a.repeat || 1, 1, 32);
          touch();
          for (let i = 0; i < n; i++) { const s = s0 + i * p.len; if (!B.S.clips.some(k => k.t == t && k.s == s && k.p == p.id)) B.S.clips.push({t, s, p:p.id}); }
          B.S.bars = Math.max(B.S.bars, Math.ceil((s0 + n * p.len) / 16) + 4);
          out.done.push(`Placed ${p.name} ×${n} on track ${t + 1} from bar ${s0 / 16 + 1}`); break;
        }
        case 'clearSong': touch(); B.S.clips = []; out.done.push('Cleared the playlist'); break;
        case 'mix': {
          const c = B.findCh(a.channel); if (!c) throw `no channel ${a.channel}`;
          touch();
          if (a.vol != null) c.vol = B.clamp(+a.vol, 0, 1);
          if (a.pan != null) c.pan = B.clamp(+a.pan, -1, 1);
          if (a.reverb != null) c.rev = B.clamp(+a.reverb, 0, 1);
          if (a.delay != null) c.dly = B.clamp(+a.delay, 0, 1);
          if (a.tone != null) c.tone = B.clamp(+a.tone, 0, 1);
          if (a.drive != null) c.drv = B.clamp(+a.drive, 0, 1);
          if (a.width != null) c.wid = B.clamp(+a.width, 0, 1);
          if (a.tune != null) c.tune = B.clamp(Math.round(+a.tune), -24, 24);
          if (a.attack != null) c.att = B.clamp(+a.attack, 0, 1);
          if (a.release != null) c.rel = B.clamp(+a.release, 0, 1);
          if (a.eq) ['low', 'mid', 'high'].forEach((k, i) => { if (a.eq[k] != null) c.eq[i] = B.clamp(+a.eq[k], -12, 12); });
          if (a.mute != null) c.mute = !!a.mute;
          if (a.solo != null) c.solo = !!a.solo;
          out.done.push(`Mix for ${c.name}`); break;
        }
        case 'scale': {
          touch();
          const sc = String(a.scale || '').toLowerCase();
          if (sc == 'off') B.S.scale = 'off'; else { if (!B.SCALES[sc]) throw `unknown scale ${a.scale}`; B.S.scale = sc; }
          const k = KEYIX(a.key); if (k != null) B.S.key = k;
          out.done.push(B.S.scale == 'off' ? 'Scale highlight off' : `Key ${B.NN[B.S.key]} ${B.S.scale}`); break;
        }
        case 'mode': B.S.mode = a.value == 'song' ? 'song' : 'pattern'; B.audio.modeChanged(); break;
        case 'sidechain': {
          const c = B.findCh(a.channel); if (!c) throw `no channel ${a.channel}`;
          const s = a.source ? B.findCh(a.source) : null; if (a.source && !s) throw `no source ${a.source}`;
          if (s == c) throw 'a channel cannot duck itself';
          touch(); B.setDuck(c, s ? s.id : null, a.amount != null ? B.clamp(+a.amount, 0, 1) : undefined, a.release != null ? B.clamp(+a.release, .04, .6) : undefined);
          out.done.push(s ? `${c.name} ducks when ${s.name} plays` : `Sidechain off for ${c.name}`); break;
        }
        case 'automate': {
          const k = String(a.param || '').toLowerCase(), isM = /^master$/i.test(String(a.channel || '')) || k == 'master';
          const c = isM ? null : B.findCh(a.channel); if (!isM && !c) throw `no channel ${a.channel}`;
          const kk = isM ? 'master' : k; if (!isM && !B.AUTOK.includes(kk)) throw `cannot automate ${a.param}`;
          const pts = (a.points || []).map(p => Array.isArray(p) ? {s:Math.max(0, Math.round(((+p[0] || 1) - 1) * 16 * 4) / 4), v:B.clamp(+p[1], 0, 1)} : null).filter(p => p && isFinite(p.v)).sort((x, y) => x.s - y.s);
          if (!pts.length) throw 'no automation points';
          touch();
          const ch = isM ? 'g' : c.id;
          B.S.autos = B.S.autos.filter(x => !(x.ch == ch && x.k == kk));
          const lane = {id:B.nid(), ch, k:kk, pts}; B.S.autos.push(lane);
          B.S.bars = Math.max(B.S.bars, Math.ceil(pts[pts.length - 1].s / 16) + 2);
          out.done.push(`Automation for ${B.autoName(lane)} (${pts.length} points)`); break;
        }
        case 'groove': {
          const p = a.pattern != null ? B.findPat(a.pattern) : ctxPat; if (!p) throw `no pattern ${a.pattern}`;
          const t = String(a.type || 'none'); if (!B.GROOVES_T[t]) throw `unknown groove ${a.type}`;
          touch(); p.groove = {type:t, amt:a.amount != null ? B.clamp(+a.amount, 0, 1) : (p.groove?.amt ?? .5)};
          out.done.push(t == 'none' ? `Groove off for ${p.name}` : `${B.GROOVES_T[t]} groove on ${p.name}`); break;
        }
        case 'master': {
          touch();
          if (a.vol != null) B.S.master = B.clamp(+a.vol, 0, 1.2);
          if (a.width != null) B.S.mwid = B.clamp(+a.width, 0, 2);
          if (a.clip != null && ['off', 'soft', 'hard'].includes(a.clip)) B.S.clip.mode = a.clip;
          if (a.clipDrive != null) B.S.clip.drive = B.clamp(+a.clipDrive, 0, 1);
          out.done.push('Master settings'); break;
        }
        case 'loop': {
          touch();
          if (a.off || a.from == null) { B.S.loop = null; out.done.push('Loop removed'); break; }
          const f = Math.max(1, +a.from || 1), t = Math.max(f + .25, +a.to || f + 1);
          B.S.loop = {a:Math.round((f - 1) * 16), b:Math.round((t - 1) * 16)}; out.done.push(`Loop from bar ${f} to ${t}`); break;
        }
        case 'metronome': B.L.metro = !!a.on; $('#metro').classList.toggle('act', B.L.metro); B.saveL(); out.done.push(B.L.metro ? 'Metronome on' : 'Metronome off'); break;
        case 'play': B.audio.start(); break;
        case 'stop': B.audio.stop(); break;
        case 'clear': { const c = B.findCh(a.channel); if (!c) throw `no channel ${a.channel}`; const p = patOf(a); touch(); delete p.data[c.id]; out.done.push(`Cleared ${c.name} in ${p.name}`); break; }
        case 'rename': {
          const to = String(a.to || '').slice(0, 40); if (!to) throw 'no new name';
          const o = a.channel != null ? B.findCh(a.channel) : B.findPat(a.pattern); if (!o) throw 'nothing to rename';
          touch(); out.done.push(`Renamed ${o.name} to ${to}`); o.name = to; break;
        }
        case 'deleteChannel': {
          const c = B.findCh(a.channel); if (!c) throw `no channel ${a.channel}`;
          touch(); B.S.channels = B.S.channels.filter(x => x != c); B.S.patterns.forEach(p => delete p.data[c.id]);
          if (c.type == 'vocal') { B.S.takes = (B.S.takes || []).filter(t => t.ch != c.id); B.S.clips = B.S.clips.filter(k => !k.a || B.take(k.a)); }
          if (B.S.sel == c.id) B.S.sel = B.S.channels[0] && B.S.channels[0].id;
          out.done.push(`Deleted ${c.name}`); break;
        }
        case 'autoSidechain': {
          touch(); const o = B.asc(); let custom = false;
          if (a.preset) { const all = [...B.ASC_PRESETS, ...(B.L.ascPresets || [])], pr = all.find(x => B.norm(x.name) == B.norm(a.preset)) || all.find(x => B.norm(x.name).includes(B.norm(a.preset))); if (!pr) throw `no sidechain preset ${a.preset}`; B.ascApply(o, pr); }
          o.on = a.on != null ? !!a.on : true;
          const dep = a.depth ?? a.amount; if (dep != null) { o.amt = B.clamp(+dep, 0, 1); custom = true; }
          const LEN = {'1/16':1, '1/8':2, '1/8 dotted':3, '3/16':3, '1/4':4, beat:4, '1/4 dotted':6, '3/8':6, '1/2':8, '1 bar':16, bar:16};
          if (a.length != null) { const v = LEN[String(a.length).trim().toLowerCase()] ?? +a.length; if (![1, 2, 3, 4, 6, 8, 16].includes(v)) throw `unknown length ${a.length}`; o.len = v; custom = true; }
          else if (a.release != null) { const r = +a.release; o.len = r <= .1 ? 1 : r <= .26 ? 2 : r <= .45 ? 4 : 8; custom = true; }
          if (a.shape) { const k = String(a.shape).toLowerCase(); if (!B.ASC_SHAPES[k]) throw `unknown shape ${a.shape}`; o.curve = JSON.parse(JSON.stringify(B.ASC_SHAPES[k])); o.shape = k; custom = true; }
          if (Array.isArray(a.curve) && a.curve.length >= 2) {
            const pts = a.curve.map(q => Array.isArray(q) ? [B.clamp(+q[0] || 0, 0, 1), B.clamp(+q[1], 0, 1), B.clamp(+q[2] || 0, -1, 1)] : null).filter(q => q && isFinite(q[1])).sort((p, q) => p[0] - q[0]);
            if (pts.length < 2) throw 'a curve needs two points or more';
            pts[0][0] = 0; pts[pts.length - 1][0] = 1; o.curve = pts; o.shape = 'custom'; custom = true;
          }
          const trig = a.trigger ?? a.source;
          if (trig != null) {
            const v = Array.isArray(trig) ? null : String(trig).toLowerCase();
            if (v == 'kick' || v == 'auto') o.src = 'auto';
            else if (v == 'rhythm') o.src = 'rhythm';
            else if (v == 'beat' || v == 'half') { o.src = 'rhythm'; o.steps = Array.from({length:16}, (_, i) => i % (v == 'beat' ? 4 : 2) ? 0 : 1); }
            else { const cs = (Array.isArray(trig) ? trig : [trig]).map(n => B.findCh(n)); if (cs.some(c => !c)) throw `no channel ${trig}`; o.src = 'chans'; o.trig = cs.map(c => c.id); }
            custom = true;
          }
          if (a.rhythm != null) { const st = String(a.rhythm).replace(/[\s|]/g, ''); if (st.length < 4) throw 'a rhythm needs 16 steps'; o.steps = Array.from({length:16}, (_, i) => { const c = st[i % st.length]; return /[xX1#*]/.test(c) ? 1 : /[oO]/.test(c) ? .5 : 0; }); if (trig == null) o.src = 'rhythm'; custom = true; }
          if (a.band != null) { const v = String(a.band).toLowerCase(); o.band = /low/.test(v) ? 'low' : /high/.test(v) ? 'high' : 'full'; if (o.band == 'high' && (o.xover || 0) < 600 && a.crossover == null) o.xover = 1800; if (o.band == 'low' && (o.xover || 0) > 600 && a.crossover == null) o.xover = 180; custom = true; }
          if (a.crossover != null) { o.xover = Math.round(B.clamp(+a.crossover, 40, 4000)); custom = true; }
          if (a.velocity != null) { o.vel = !!a.velocity; custom = true; }
          if (a.timing != null) { o.off = B.clamp(+a.timing / 1000, -.04, .04); custom = true; }
          const setCh = (n, d) => { const c = B.findCh(n); if (!c) throw `no channel ${n}`; o.chans[c.id] = d > 0 ? {on:true, depth:B.clamp(d, 0, 1)} : {...o.chans[c.id], on:false}; custom = true; };
          if (a.channels && typeof a.channels == 'object') Object.entries(a.channels).forEach(([n, d]) => setCh(n, +d));
          if (Array.isArray(a.exclude)) a.exclude.forEach(n => setCh(n, 0));
          if (Array.isArray(a.include)) a.include.forEach(n => { const c = B.findCh(n); if (c) { o.chans[c.id] = {...o.chans[c.id], on:true}; custom = true; } });
          if (a.smartDepths) { B.ascSmart(); custom = true; }
          if (a.fitLength) { B.ascFit(); custom = true; }
          if (custom) o.preset = 'Custom';
          // autopilot: what was asked for here by name becomes the user's, the rest it keeps managing
          const ap = B.ascAp();
          if (a.autopilot != null) { ap.on = !!a.autopilot; if (ap.on) ap.locks = {chans:{}}; else Object.values(o.chans).forEach(x => delete x.ap); }
          if (a.feel && ['clean', 'groove', 'pump'].includes(String(a.feel).toLowerCase())) ap.feel = String(a.feel).toLowerCase();
          if (ap.on) {
            if (a.preset || a.shape || a.curve || a.length != null || a.release != null || a.fitLength) B.ascOwn('shape');
            if (a.crossover != null) B.ascOwn('xover');
            [...Object.keys(a.channels || {}), ...(a.exclude || []), ...(a.include || [])].forEach(n => { const c = B.findCh(n); if (c) B.ascOwn('chan', c.id); });
            if (a.smartDepths) B.ascCandidates().forEach(c => B.ascOwn('chan', c.id));
            setTimeout(() => B.ascAutopilot({fresh:!!a.listen}), 50);
          }
          if (a.followSong) setTimeout(() => { const r = B.ascSongDepth(); if (!r.ok) B.toast(r.msg); }, 80);
          out.done.push(o.on ? `Automatic sidechain on${o.preset != 'Custom' ? ` (${o.preset})` : ''} · ${B.ascSummary()}` : 'Automatic sidechain off'); break;
        }
        case 'sampler': {
          let c = a.channel != null ? B.findCh(a.channel) : null, bounce = null;
          if (a.channel != null && !c) throw `no channel ${a.channel}`;
          if (c && c.type == 'vocal') throw `${c.name} is a vocal track (it plays takes)`;
          touch();
          if (a.sample != null) {
            const it = B.lib.find(a.sample);
            if (it) {
              if (!c) { c = B.mkSampler(it.sid, it.name); c.color = B.smpColor(it.name); B.S.channels.push(c); out.done.push(`Added the sampler ${c.name}`); }
              else { B.setSample(c, it.sid, it.name, {keep:c.type == 'sampler'}); out.done.push(`${c.name} plays ${it.name}`); }
              B.smpLoad(it.sid);
            } else { bounce = B.findSound(a.sample); if (!bounce) throw `nothing called ${a.sample} in My sounds or the sound library`; }
          }
          if (!c) { c = B.mkSampler(null, a.name || 'Sampler'); B.S.channels.push(c); out.done.push(`Added the sampler ${c.name}`); }
          if (c.type != 'sampler') { if (!bounce) throw `${c.name} plays a built-in sound; give it a sample from My sounds first`; c.type = 'sampler'; c.smp = B.smpFill(); }
          if (a.name) c.name = String(a.name).slice(0, 32);
          const m = c.smp, N = (v, lo, hi) => { const x = +v; if (!Number.isFinite(x)) throw `not a number: ${v}`; return B.clamp(x, lo, hi); }, on = v => v === true || /^(true|on|yes|1)$/i.test(String(v));
          if (a.start != null) m.s = N(a.start, 0, .999); if (a.end != null) m.e = N(a.end, .001, 1);
          if (a.fadeIn != null) m.fi = N(a.fadeIn, 0, 30); if (a.fadeOut != null) m.fo = N(a.fadeOut, 0, 30);
          if (a.reverse != null && on(a.reverse) != m.rev) { const fl = x => 1 - x; [m.s, m.e] = [fl(m.e), fl(m.s)]; [m.la, m.lb] = [fl(m.lb), fl(m.la)]; [m.fi, m.fo] = [m.fo, m.fi]; m.sl.pts = m.sl.pts.map(fl).reverse(); m.rev = !m.rev; }
          if (a.normalize != null) m.norm = on(a.normalize); if (a.cutItself != null) m.cut = on(a.cutItself);
          if (a.root != null) { const r = B.parseNote(a.root); if (!Number.isFinite(r)) throw `unknown note ${a.root}`; m.root = B.clamp(r, 12, 108); }
          if (a.tune != null) c.tune = Math.round(N(a.tune, -24, 24)); if (a.fine != null) m.fine = N(a.fine, -100, 100); if (a.gain != null) m.gain = N(a.gain, -24, 24);
          if (a.envelope != null) m.env.on = on(a.envelope);
          for (const [k, f, hi] of [['attack', 'a', 4], ['decay', 'd', 4], ['release', 'r', 4], ['sustain', 's', 1]]) if (a[k] != null) { m.env[f] = N(a[k], 0, hi); m.env.on = true; }
          if (a.filter != null) { const f = String(a.filter).toLowerCase(), t = {off:'off', none:'off', lp:'lp', lowpass:'lp', 'low-pass':'lp', low:'lp', hp:'hp', highpass:'hp', 'high-pass':'hp', high:'hp', bp:'bp', bandpass:'bp', band:'bp'}[f]; if (!t) throw `unknown filter ${a.filter}`; m.flt.type = t; }
          if (a.cutoff != null) { m.flt.cut = N(a.cutoff, 0, 1); if (m.flt.type == 'off') m.flt.type = 'lp'; } if (a.resonance != null) m.flt.res = N(a.resonance, 0, 1);
          if (a.loop != null) { m.loop = on(a.loop); if (m.loop && (a.loopStart == null && a.loopEnd == null)) { m.la = m.s; m.lb = m.e; } }
          if (a.loopStart != null) { m.la = N(a.loopStart, 0, 1); m.loop = true; } if (a.loopEnd != null) { m.lb = N(a.loopEnd, 0, 1); m.loop = true; } if (a.crossfade != null) m.xf = N(a.crossfade, 0, 2);
          if (a.fit != null) { const f = String(a.fit).toLowerCase(); m.fit.beats = f == 'off' || f == '0' ? 0 : f == 'auto' ? -1 : (() => { const b = +f; if (![1, 2, 4, 8, 16, 32].includes(b)) throw `fit to 1, 2, 4, 8, 16 or 32 beats (or auto/off), not ${a.fit}`; return b; })(); }
          if (a.fitMode != null) { const f = String(a.fitMode).toLowerCase(); if (!['stretch', 'resample'].includes(f)) throw `fitMode is stretch or resample`; m.fit.mode = f; }
          Object.assign(m, B.smpFill(m));
          let chop = false;
          if (a.chop != null) { const v = String(a.chop).toLowerCase(), by = {equal:'equal', beats:'beats', beat:'beats', hits:'trans', transients:'trans', trans:'trans'}[v]; if (v == 'off' || v == 'false') m.sl.on = false; else { if (!by) throw `chop by equal, beats or hits, not ${a.chop}`; m.sl.on = true; m.sl.by = by; m.cut = true; chop = true; } }
          if (a.slices != null) { m.sl.n = Math.round(N(a.slices, 2, 32)); chop = m.sl.on; } if (a.every != null) { m.sl.div = [1, 2, 4, 8].includes(+a.every) ? +a.every : 4; chop = m.sl.on; } if (a.sensitivity != null) { m.sl.sens = N(a.sensitivity, 0, 1); chop = m.sl.on; }
          const finish = () => {
            if (chop || (m.sl.on && !m.sl.pts.length && !m.sl.man)) B.smpAutoSlice(m);
            if (a.makePattern && m.sl.on) { const n = B.smpSlicePattern(c); if (n) out.done.push(`${n} slices written into ${B.curPat().name}`); }
          };
          if (B.smpInfo(m.sid)) finish(); else if (m.sid && (chop || a.makePattern)) B.smpLoad(m.sid).then(() => { finish(); B.dirty('rack', 'roll', 'smp'); B.save(); });
          B.S.sel = c.id; B.L.smpCh = c.id; out.openSmp = c.id;
          if (bounce) { const ch = c; setTimeout(() => B.bounceInto(ch, bounce), 40); out.done.push(`Sampling ${B.SOUNDS[bounce].name} into ${c.name}`); }
          else out.done.push(`${c.name}: sampler settings set`);
          break;
        }
        case 'vocalTrack': { touch(); const c = B.mkVocal(String(a.name || (B.S.channels.some(x => x.type == 'vocal') ? 'Vocals ' + (B.S.channels.filter(x => x.type == 'vocal').length + 1) : 'Vocals')).slice(0, 32)); B.S.channels.push(c); B.S.sel = c.id; B.L.vocCh = c.id; out.done.push(`Added the vocal track ${c.name}`); out.openVoc = c.id; break; }
        case 'vocal': {
          const vs = B.S.channels.filter(x => x.type == 'vocal'), c = a.channel != null ? vs.find(x => x == B.findCh(a.channel)) || vs.find(x => B.norm(x.name).includes(B.norm(a.channel))) : vs[0];
          if (!c) throw vs.length ? `no vocal track ${a.channel}` : 'there is no vocal track yet';
          touch();
          if (a.preset) { const all = [...B.VOCAL_PRESETS, ...(B.L.vocPresets || [])], pr = all.find(x => B.norm(x.name) == B.norm(a.preset)) || all.find(x => B.norm(x.name).includes(B.norm(a.preset))); if (!pr) throw `no vocal preset ${a.preset}`; B.vocalPresetInto(c, pr); }
          const T = c.vox.tune, F = c.vox.fx, Hm = c.vox.harm, Cl = c.vox.clean; let custom = false, said = null;
          if (a.autotune != null) { T.on = !!a.autotune; custom = true; }
          if (a.key != null) {
            const kv = String(a.key).toLowerCase();
            if (kv == 'detect') { const r = B.vocDetectKey && B.vocDetectKey(c); if (!r) throw 'no sung notes to detect the key from yet (record or import a take first)'; T.key = r.key; T.scale = r.scale; said = `${c.name}: sung in ${B.NN[r.key]} ${r.scale}, auto-tune uses it`; }
            else { const k = kv == 'auto' ? 'auto' : KEYIX(a.key); if (k == null) throw `unknown key ${a.key}`; T.key = k; }
          }
          if (a.scale != null) { const v = String(a.scale).toLowerCase(); if (v != 'auto' && v != 'off' && !B.SCALES[v]) throw `unknown scale ${a.scale}`; T.scale = v; T.notes = null; }
          if (a.notes != null) { const m = Array(12).fill(0); String(a.notes).split(/[\s,]+/).filter(Boolean).forEach(n => { const k = KEYIX(n); if (k == null) throw `unknown note ${n}`; m[k] = 1; }); if (!m.some(Boolean)) throw 'no notes given'; T.scale = 'custom'; T.notes = m.join(''); }
          if (a.speed != null) { T.speed = B.clamp(+a.speed / 1000, 0, .2); custom = true; }
          if (a.amount != null) { T.amt = B.clamp(+a.amount, 0, 1); custom = true; }
          if (a.humanize != null) { T.human = B.clamp(+a.humanize, 0, 1); custom = true; }
          if (a.flex != null) { T.flex = B.clamp(+a.flex, 0, 1); custom = true; }
          if (a.naturalVibrato != null) { T.natvib = B.clamp(+a.naturalVibrato, 0, 2); custom = true; }
          const FK = {pitch:['pitch', -12, 12], formant:['formant', -12, 12], robot:['robot', 0, 1], vocoder:['vocoder', 0, 1], whisper:['whisper', 0, 1], growl:['growl', 0, 1], crush:['crush', 0, 1], bitcrush:['crush', 0, 1], radio:['radio', 0, 1], alien:['alien', 0, 1], doubler:['double', 0, 1], octave:['octave', 0, 1], octaveDown:['octave', 0, 1], octaveUp:['octup', 0, 1], vibrato:['vib', 0, 1], vibratoSpeed:['vibRate', 3, 9], compress:['comp', 0, 1], deesser:['deess', 0, 1], air:['air', 0, 1], tone:['tone', -1, 1]};
          for (const [k, [f, lo, hi]] of Object.entries(FK)) if (a[k] != null) { F[f] = B.clamp(+a[k], lo, hi); if (f == 'pitch') F[f] = Math.round(F[f]); custom = true; }
          const HV = v => { const t = String(v).toLowerCase().trim().replace(/\s+/g, ' '); if (/^(off|none|no)$/.test(t)) return 'off'; const m = t.match(/(\d)(?:st|nd|rd|th)?|octave/); if (!m) throw `unknown harmony ${v}`; const n = m[0] == 'octave' ? '8' : m[1]; if (!'34568'.includes(n)) throw `unknown harmony ${v}`; return (/below|under|down|lower|-/.test(t) ? '-' : '+') + n; };
          if (a.harmony != null) { Hm.a = HV(a.harmony); custom = true; }
          if (a.harmony2 != null) { Hm.b = HV(a.harmony2); custom = true; }
          if (a.harmonyLevel != null) { Hm.level = B.clamp(+a.harmonyLevel, 0, 1); custom = true; }
          if (a.harmonyWidth != null) { Hm.width = B.clamp(+a.harmonyWidth, 0, 1); custom = true; }
          if (a.harmonyLoose != null) { Hm.loose = B.clamp(+a.harmonyLoose, 0, 1); custom = true; }
          if (a.noiseCancel != null) Cl.on = !!a.noiseCancel;
          const CK = {noiseReduction:['amt', 0, 1], sensitivity:['sens', 0, 1], gate:['gate', 0, 1], breaths:['breath', 0, 1], lowCut:['low', 0, 200]};
          for (const [k, [f, lo, hi]] of Object.entries(CK)) if (a[k] != null) { Cl[f] = B.clamp(+a[k], lo, hi); Cl.on = true; }
          if (a.hum != null) { const h = String(a.hum).toLowerCase(); if (!['auto', 'off', '50', '60'].includes(h)) throw `unknown hum setting ${a.hum}`; Cl.hum = h; Cl.on = true; }
          if (custom) c.vox.preset = 'Custom';
          const cleanSaid = a.noiseCancel != null || Object.keys(CK).some(k => a[k] != null) || a.hum != null ? `${c.name}: noise cancel ${Cl.on ? 'on' : 'off'}` : null;
          out.done.push(said || (custom ? `${c.name}: voice settings changed` : a.preset ? `${c.name}: ${c.vox.preset}` : cleanSaid || `${c.name}: tuned to ${T.key == 'auto' ? 'the song key' : B.NN[T.key]} ${T.scale == 'auto' ? '' : T.scale == 'custom' ? 'its own notes' : T.scale}`.trim()));
          if (said && cleanSaid) out.done.push(cleanSaid);
          out.openVoc = c.id; break;
        }
        default: if (a.do) throw `unknown action ${a.do}`;
      }
    } catch (e) { out.errors.push(String(e && e.message || e)); }
  }
  if (out.before) B.reload(); else { B.hdr(); }
  return out;
}

/* ---------- guided tour ---------- */
let tour = null;
const WIN_OF = t => t.startsWith('rack-') ? 'rack' : t.startsWith('roll-') ? 'roll' : t.startsWith('list-') ? 'list' : t.startsWith('mix-') ? 'mix' : t.startsWith('voc-') ? 'voc' : t.startsWith('sc-') ? 'sc' : t.startsWith('smp-') ? 'smp' : null;
function showStep() {
  const st = tour.steps[tour.i], w = WIN_OF(st.target);
  if ((st.target == 'mix-clipper' || st.target == 'mix-autosc') && B.L.selMix != 'master') { B.L.selMix = 'master'; B.dirty('mix'); }
  if ((st.target == 'mix-sidechain' || st.target == 'mix-fx') && !B.chan(B.L.selMix) && B.S.channels.length) { B.L.selMix = (B.S.channels.find(c => B.sndCat(c.type) != 'Kicks') || B.S.channels[0]).id; B.dirty('mix'); }
  if (w) { B.win.open(w); if (w == 'mix') B.views.mix.render(); if (w == 'voc' && B.vocTabFor) B.vocTabFor(st.target); }
  if (st.target.startsWith('browser')) B.side('browser', true);
  if (st.target == 'browser-my' && B.lib && !B.lib.isOpen(null)) { B.lib.open(null, true); B.browser(); }
  const el = document.querySelector(`[data-g="${CSS.escape(st.target)}"]`);
  tour.el = el && el.getClientRects().length ? el : null;
  if (tour.el) { const r = tour.el.getBoundingClientRect(); if (r.width < 480 && r.height < 240) tour.el.scrollIntoView({block:'nearest', inline:'nearest'}); }
  $('#bubT').textContent = st.text || '';
  $('#bubN').textContent = tour.steps.length > 1 ? `${tour.i + 1} of ${tour.steps.length}` : '';
  $('#bubNext').textContent = tour.i == tour.steps.length - 1 ? 'Done' : 'Next';
  $('#bubble').hidden = false;
  place();
}
function place() {
  if (!tour) return;
  const sp = $('#spot'), bu = $('#bubble'), pad = 6;
  if (!tour.el || !tour.el.getClientRects().length) { sp.style.display = 'none'; bu.style.left = (innerWidth - bu.offsetWidth) / 2 + 'px'; bu.style.top = innerHeight * .3 + 'px'; return; }
  const r0 = tour.el.getBoundingClientRect(), clip = tour.el.closest('.sc,.wbody,.win,aside');
  const c = clip && clip != tour.el ? clip.getBoundingClientRect() : {left:0, top:0, right:innerWidth, bottom:innerHeight};
  const L = Math.max(r0.left, c.left), T = Math.max(r0.top, c.top), R = Math.min(r0.right, c.right), Bt = Math.min(r0.bottom, c.bottom);
  const r = {left:L, top:T, width:Math.max(0, R - L), height:Math.max(0, Bt - T), bottom:Bt};
  Object.assign(sp.style, {display:'block', left:r.left - pad + 'px', top:r.top - pad + 'px', width:r.width + pad * 2 + 'px', height:r.height + pad * 2 + 'px'});
  const bw = bu.offsetWidth, bh = bu.offsetHeight;
  let top = r.bottom + 14; if (top + bh > innerHeight - 8) top = Math.max(8, r.top - bh - 14);
  bu.style.left = B.clamp(r.left + r.width / 2 - bw / 2, 8, innerWidth - bw - 8) + 'px';
  bu.style.top = top + 'px';
}
function startTour(steps) { if (!steps || !steps.length) return; tour = {steps, i:0}; showStep(); }
function endTour() { tour = null; $('#spot').style.display = 'none'; $('#bubble').hidden = true; }
$('#bubNext').onclick = () => { if (!tour) return; if (++tour.i >= tour.steps.length) endTour(); else showStep(); };
$('#bubSkip').onclick = endTour;
B.on('escape', endTour);
let fc = 0;
B.on('frame', () => { if (tour && ++fc % 3 == 0) place(); });
B.tour = startTour;

/* ---------- finishing a reply ---------- */
function finish(bubble, say, acts, note, sources) {
  bubble.innerHTML = md(say || (acts.length ? 'Done.' : 'Hmm, I have nothing to add there.')) + (note ? `<p class="err">${B.esc(note)}</p>` : '') + sourcesHTML(sources);
  if (acts.length) {
    const r = run(acts);
    if (r.done.length || r.errors.length) {
      const i = befores.push(r.before) - 1;
      const box = document.createElement('div'); box.className = 'applied';
      box.innerHTML = (r.done.length ? `<ul>${r.done.map(d => `<li>${B.esc(d)}</li>`).join('')}</ul>` : '') +
        (r.errors.length ? `<span class="err">Skipped: ${B.esc(r.errors.join('; '))}</span>` : '') +
        (r.before ? `<button class="tb xs" data-undo="${i}">Undo these changes</button>` : '');
      bubble.append(box);
    }
    if (r.openVoc && B.openVocal && !(r.guide && r.guide.length)) B.openVocal(r.openVoc);
    if (r.openSmp && B.openSampler && !(r.guide && r.guide.length)) B.openSampler(r.openSmp);
    if (r.guide && r.guide.length) setTimeout(() => startTour(r.guide), 250);
  }
  msgs.scrollTop = msgs.scrollHeight;
}
msgs.addEventListener('click', e => {
  const u = e.target.closest('[data-undo]'); if (!u) return;
  const s = befores[+u.dataset.undo]; if (!s) return;
  B.restore(s); befores[+u.dataset.undo] = null;
  u.disabled = true; u.textContent = 'Undone'; B.toast('Assistant changes undone');
});

/* ---------- sending ---------- */
const COPY = {
  rate_limited:'You have reached a usage limit for now. Try again in a little while.',
  session_expired:'Your Claude session expired. Sign in again, then retry.',
  refused:'Claude declined that one. Try asking in a different way.',
  empty_completion:'No answer came back. Try asking for less at once.',
  prompt_too_large:'This project is too big to send in one go. Try a smaller question.'
};
const OFF = ['not_granted', 'sampling_disabled', 'not_declared', 'capability_disabled', 'capability_removed', 'tools_unavailable'];
async function send(text) {
  text = String(text || '').trim();
  if (!text || busy) return;
  addMsg('u', md(text)); hist.push({role:'user', content:text});
  input.value = ''; grow();
  const bubble = addMsg('a', dots);
  if (!sample) { const r = local(text); finish(bubble, r.say, r.actions); hist.push({role:'assistant', content:r.say}); return; }
  busy = true; ctl = new AbortController(); $('#astop').hidden = false; $('#asend').disabled = true;
  const cue = RES_CUE.test(text), rm = B.L.research || 'auto';
  const research = canSearch && (rm == 'always' || (rm == 'auto' && cue));
  const tier = research || /make|write|create|generate|compose|chord|progress|melod|beat|bass|drum|groove|idea|arrang|song|pattern|fill|variat|remix|harmon|hook|riff/i.test(text) ? 'default' : 'quick';
  if (research) bubble.innerHTML = `<p>Researching on the web ${dots}</p>`;
  const opts = {signal:ctl.signal, cache:false, modelTier:tier, onText:({text:t}) => { bubble.innerHTML = md(split(t).say) || dots; msgs.scrollTop = msgs.scrollHeight; }};
  if (research) opts.webSearch = true;
  try {
    const res = await sample(buildInput(text, research ? 'research' : cue && !canSearch ? 'memory' : ''), opts);
    const {say, raw} = split(res.text), acts = parseActs(raw);
    const note = res.truncated ? 'The answer was cut short. Ask for a smaller piece at a time.' : cue && !canSearch ? "Web research isn't available in this view, so this comes from Claude's own knowledge." : '';
    finish(bubble, say, acts, note, research ? res.sources : null);
    hist.push({role:'assistant', content:(say || 'Done.') + (acts.length ? '\n(I made the changes described above.)' : '')});
  } catch (e) {
    const code = e && e.code, partial = e && e.text ? split(e.text).say : '';
    if (code == 'cancelled') { bubble.innerHTML = (partial ? md(partial) : '') + '<p class="err">Stopped.</p>'; hist.pop(); }
    else if (OFF.includes(code)) { sample = null; setMode(); const r = local(text); finish(bubble, r.say, r.actions, 'Claude is not available in this view, so the built-in helper answered.'); hist.push({role:'assistant', content:r.say}); }
    else { bubble.innerHTML = (partial ? md(partial) : '') + `<p class="err">${B.esc(COPY[code] || 'Something went wrong reaching Claude. Try again.')}</p>`; hist.pop(); }
  } finally {
    busy = false; ctl = null; $('#astop').hidden = true; $('#asend').disabled = false; msgs.scrollTop = msgs.scrollHeight;
  }
}
$('#aform').addEventListener('submit', e => { e.preventDefault(); send(input.value); });
input.addEventListener('keydown', e => { if (e.key == 'Enter' && !e.shiftKey) { e.preventDefault(); send(input.value); } });
function grow() { input.style.height = 'auto'; input.style.height = Math.min(140, input.scrollHeight) + 'px'; }
input.addEventListener('input', grow);
$('#astop').onclick = () => ctl && ctl.abort();
$('#aClear').onclick = () => { if (busy && ctl) ctl.abort(); hist.length = 0; msgs.innerHTML = ''; greet(); };
$('#aClose').onclick = () => B.side('assist', false);

/* ---------- built-in helper (works without Claude) ---------- */
const pick = a => a[Math.floor(Math.random() * a.length)];
const NAV = [
  [/setting|preference|options menu|\bconfig|accent colou?r|theme|colou?r scheme|tooltip|pop.?up tip|reduce motion|animation|latency|crackl|glitch|stutter|output device|speaker|headphone out|metronome (volume|sound|louder|quieter)|count.?in (length|2 bars|two bars)|knob (speed|sensitiv)|middle c is|undo (steps|limit)|erase everything|free up space|storage/, [{target:'settings', text:'The gear opens Settings (or press Ctrl+,). Search finds any setting by name.'}], 'Settings live behind the gear button next to Help (or press Ctrl+,): the accent colour, pop-up tips, animations, the position display, note names, the audio engine (Stable stops crackling on slower computers), output device, metronome volume and sound, count-in length, recording timing, knob speed, undo steps, export defaults, backups and storage. The search box at the top finds any of them.'],
  [/play ?head|scrub|(move|drag|jump|skip|go) (the )?(position|play ?head|marker|line)|start (marker|position|point)|play (it )?from (a |the |bar |here)|jump to (a |the )?(bar|part|chorus|drop|verse)/, [{target:'list-grid', text:'While the song plays, drag the white playhead line (or its cap at the top). Playback waits while you hold it and plays on from where you let go.'}, {target:'list-grid', text:'When stopped, drag the triangle in the ruler to move the start marker, where Play begins. Click the ruler to put it on a bar.'}], 'While the song plays, drag the white playhead in the playlist (or the piano roll): playback waits while you hold it and plays on from where you let go. It snaps to the grid unless you hold Alt. When stopped, drag the triangle in the playlist ruler to move the start marker, which is where Play begins.'],
  [/\bmidi\b|\.mid\b|import (a |my |the |some )?(song|melody|chords?|notes)|(load|open) (a |my )?(song|track) file/, [{target:'rack-midi', text:'Import MIDI… opens a .mid file. You can also drop one on the channel rack or the playlist.'}], 'Press Import MIDI… under the channel rack (or drop a .mid file on the channel rack or the playlist). Each part of the file becomes a channel with a fitting sound, and General MIDI drums split into kick, snare, hats and the rest. Pick what each part becomes, whether to use its tempo and key, and whether to arrange it in the playlist. Drop a file on the piano roll to put its notes onto the channel you are editing.'],
  [/my sounds|my own (sounds?|samples?)|own samples?|import (a |my |some |the |an )?(samples?|sounds?|audio|wav|mp3|files?)|sample (pack|folder|library)|organi[sz]e (my )?(sounds|samples)|folders? (for|of) (my )?(sounds|samples)|(my|a) samples? folder/, [{target:'browser-my', text:'My sounds: import your own audio files here (or drop them on it), make folders and drag sounds between them.'}], "My sounds sits at the top of the browser's sound list. Press Import… or drop WAV, MP3, OGG, FLAC or M4A files on it, make folders with New folder, and drag sounds onto folders to move them (Ctrl-click picks several, right-click renames, moves or deletes). Double-click a sound to add it as a sampler channel, or drag it onto the channel rack."],
  [/sampler|\bchop|slic(e|ing) (a |the |my |up )?(loop|sample|vocal|beat)|time.?stretch|stretch (a |the |my )?(loop|sample)|fit (a |the |my )?(loop|sample)|reverse (a |the |my )?(sample|sound)|trim (a |the |my )?sample|loop points?|root note|one.?shot/, [{target:'btn-smp', text:'This opens the Sampler, where you trim, tune, stretch, loop and chop a sample.'}, {target:'smp-wave', text:'Drag Start and End here and the dots for fades; drag across the wave to pick the part that plays.'}, {target:'smp-chop', text:'Turn Chop on to cut it into slices, then Make a pattern to play them from the piano roll.'}], 'A sampler channel plays one of your own sounds. Add one with + Sampler under the channel rack (or drop an audio file on the rack), then open the Sampler: drag Start, End and the fades on the waveform, set the root note (Detect finds it), fit loops to the tempo, loop held notes, and Chop to cut a loop into slices that play from the piano roll.'],
  [/export|mp3|bounce|render|mixdown|share (my|the) (song|beat|track)/, [{target:'export', text:'Export renders your song, loop or pattern to an MP3 file.'}], 'Press Export in the toolbar: pick the whole song, the loop range or the current pattern, choose a quality and save the MP3.'],
  [/(can'?t|cannot|doesn'?t|won'?t|not able to|unable to) (record|use (the |my )?mic)|record(ing)? (button )?(doesn'?t|does not|isn'?t|won'?t) work|mic(rophone)? (is )?(blocked|not working|doesn'?t work|isn'?t working)|actually record|record (for )?real|record (my )?voice/, [{target:'voc-rec', text:'Press Record: inside Claude it opens Record for real, which explains the options.'}], 'Claude blocks the microphone for every page inside it, so Record can\'t capture audio here. Press Record anyway: it offers **Download Beatbench.html**, the whole app in one file that opens with your song and takes. Open that file in Chrome or Edge on your computer, allow the microphone, and Record works for real, with the count-in, monitoring and noise cancel. To bring takes back here, use Project, then Save file there and Open file here. Or record on your phone or with any recorder and choose Import audio.'],
  [/noise|hiss|\bhum\b|humming sound|background sound|denois|clean (up )?(the |my )?(vocal|recording|take|audio)|fan sound|room sound/, [{target:'voc-noise', text:'Noise cancel is on by default for new vocal tracks: it cleans background noise, hum and rumble out of every take.'}, {target:'voc-clean', text:'Fine-tune it here: reduction, gate, breaths, low cut and hum. Hear what\'s removed plays only the noise, so you can check it isn\'t eating the voice.'}], 'Noise cancel in the vocal studio (F8) cleans your takes after you record: it learns the room\'s noise during the count-in (so leave the count-in on), turns it down, removes 50 or 60 Hz mains hum and rumble, and can quiet the gaps and breaths. Your recording is kept as it was, so you can change it any time, and Hold for original lets you compare.'],
  [/vocal harmon|harmon(y|ies) (voice|vocal|for (my|the) vocal)|backing vocal|harmoni[sz]er|double (my|the) vocal|thirds? above/, [{target:'voc-harm', text:'Add up to two harmony voices here. They follow the scale, so a third stays in key, and each is sung twice, left and right.'}], 'In the vocal studio (F8), the Harmony tab adds up to two extra voices a 3rd, 4th, 5th, 6th or an octave above or below what you sing. Loose makes them sound like other singers. The Harmony presets (Third above, Harmony stack, Choir) are a quick start.'],
  [/vocal|vox|\bsing|singing|record|\bmic\b|microphone|auto.?tune|autotune|pitch correct|voice|formant|robot voice|chipmunk|demon voice|t.?pain/, [{target:'btn-voc', text:'Open the vocal studio here (or press F8).'}, {target:'voc-rec', text:'Record from your microphone, or import a vocal you recorded elsewhere. The demo vocal lets you try everything first.'}, {target:'voc-tune', text:'Auto-tune: pick the key and scale (or press Detect), then set the retune speed. Instant gives the hard robotic sound; natural vibrato and flex-tune keep it human.'}, {target:'voc-fx', text:'Pick a preset or shape the voice: drag the pad for pitch and size, or use the sliders (robot, vocoder, octave layers, de-esser, air and more). Save your own presets too.'}, {target:'voc-graph', text:'Drag any note up or down to fix it by hand.'}], 'The vocal studio (F8) records or imports vocals, with noise cancel, auto-tune (key detection, flex-tune, natural vibrato, hand-moved notes), a voice changer, harmony voices, presets and a pitch graph. Takes land in the playlist. Beatbench can\'t sing typed lyrics, so record or import the voice.'],
  [/auto(matic)? ?side.?chain|sidechain (everything|all|curve|shape|editor|window)|duck (everything|all)|make (the )?kick punch|pump(ing)?|trance gate|gate effect|duck (only )?(the )?lows/, [{target:'auto-sc', text:'This button opens the Sidechain window. Right-click it to keep the window on top.'}, {target:'sc-on', text:'Switch the automatic sidechain on here.'}, {target:'sc-curve', text:'Draw the dip yourself: drag points, double-click to add one, drag the small circles to bend it.'}, {target:'sc-trigger', text:'Pick what triggers it: the kick, any channels, or a rhythm of its own for gates and stutters.'}, {target:'sc-targets', text:'Set how deep each channel ducks, or leave it out.'}, {target:'sc-band', text:'Duck only the lows to clear room for the kick while pads stay full.'}], 'Click the sidechain button next to the metronome to open the Sidechain window, then switch it On: everything melodic ducks under the kick. In the same window you draw the curve, pick the trigger (kick, channels or its own rhythm), set each channel\'s depth and duck only the lows. Right-click the button to keep the window on top. The presets are a quick start, and the Depth knob can be automated.'],
  [/sidechain|side.chain|duck|pump/, [{target:'mix-sidechain', text:'Pick the source here (usually the kick) and set how hard and how long it ducks.'}], 'Sidechain is one click: open the mixer, select the channel to duck and choose "When Kick plays". Or right-click a channel name in the channel rack and pick "Duck when Kick plays".'],
  [/automat|envelope/, [{target:'list-auto', text:'Add an automation lane here, or right-click any knob and choose Automate.'}], 'Right-click any knob and choose "Automate in the playlist", or use + Automation in the playlist. Click the lane to add points and drag them; it plays in Song mode.'],
  [/groove|shuffle|swing feel|humaniz|dilla|drunk/, [{target:'rack-groove', text:'Choose a groove template for this pattern and set its strength with the knob.'}], 'Each pattern can have its own groove: shuffle, triplet, laid back, push or drunk. Pick it at the top of the channel rack and turn the knob for strength.'],
  [/slide|bend|glide|portamento|808/, [{target:'roll-pitch', text:'Switch the lane to Pitch, then drag a note stem up or down to bend it.'}], 'Open the piano roll, switch the bottom lane to Pitch and drag a note up or down: it glides that many semitones over its length, which is how 808 slides are done.'],
  [/clipper|clipping|louder|loudness/, [{target:'mix-clipper', text:'Turn the clipper on, soft or hard, and push it with Clip drive. The scope turns red when peaks are cut.'}], 'Select the Master strip in the mixer: the clipper (soft or hard) with its drive and scope lives there.'],
  [/saturat|drive|distort|warmth|width|stereo|spectrum|analy/, [{target:'mix-fx', text:'Each insert has drive, width and a live spectrum behind its EQ.'}], 'Select a strip in the mixer: drive (saturation), stereo width and a live spectrum behind the EQ curve are in its effects panel.'],
  [/backup|restore|recover|lost/, [{target:'project', text:'Backups are listed in the Project menu: restore any of them.'}], 'Open the Project menu: automatic backups are listed there, with a Restore button on each.'],
  [/\b(cut|slice|split|chop|trim)/, [{target:'list-tools', text:'Pick Slice (or press C) and click a clip to cut it. In Draw mode, drag a clip edge to trim it or repeat the pattern.'}, {target:'roll-tools', text:'The piano roll has a Slice tool too: click a note to cut it, or swipe up or down to cut a chord.'}], 'Use the Slice tool (C) in the playlist or piano roll to cut clips and notes. In the playlist, dragging a clip edge trims it, or repeats the pattern if you drag past its end.'],
  [/snap|grid|quantiz|off.?grid|freely/, [{target:'roll-snap', text:'Turn snap on or off and pick the grid size here. Hold Alt while dragging to ignore it.'}, {target:'list-snap', text:'The playlist has its own snap switch.'}], 'The piano roll and the playlist each have a Snap switch and a grid size. Hold Alt while dragging to place things freely, and use Tools in the piano roll to quantize notes back to the grid.'],
  [/zoom|scroll|\bpan (around|the view)|navigat|camera|move around|look around|minimap|overview strip|see (the )?whole|\bfit\b/, [{target:'list-nav', text:'This strip shows the whole song: drag the box to move around, drag its sides to zoom, click to jump, double-click to see everything.'}, {target:'list-zoom', text:'Ctrl + scroll zooms where the mouse is, Alt + scroll changes track height, Fit (F) shows the whole song.'}], 'Hold the middle mouse button and drag to move the view (flick it to glide). Scroll moves up and down, Shift + scroll sideways, Ctrl + scroll zooms where the mouse is, Alt + scroll makes rows taller. F fits everything, Home and End jump to the start or end, and dragging notes or clips to an edge scrolls along.'],
  [/on top|always on top|\bpin|keep .{0,20}(above|in front)|stay(s)? (above|in front)|float/, [{target:'win-pin', text:'Click the pin in a window\'s title bar to keep that window on top of the others. Click it again to let it go.'}], 'Click the pin button in the top right of any window to keep it on top, even when you click another window. You can pin several at once; the one you used last sits on top. If a window is hidden under pinned ones, right-click (or Shift-click) its button in the top bar to pin it. Pinned windows show a mint line along the top and a mint dot on their top-bar button.'],
  [/resiz|bigger window|smaller window|window size|stretch/, [{target:'rack-steps', text:'Drag any edge or corner of a window to resize it. Double-click the bottom edge of the channel rack to fit all its channels.'}], 'Drag any edge or corner of a window to resize it. The edge lights up when you can grab it, and sides snap to the workspace and other windows (hold Alt to place freely). Double-click an edge to stretch the window to that side.'],
  [/renam|pattern name|name (the |a |my )?pattern|recolou?r|pattern colou?r/, [{target:'browser-patterns', text:'Double-click a pattern here to rename it and pick its color. Right-click for clone and delete.'}, {target:'rack-pattern', text:'Or use Rename here, or press F2 to rename the current pattern.'}], 'Double-click a pattern in the list on the left (or press F2, or click Rename in the channel rack) to rename it and pick its color. Its clips in the playlist update too.'],
  [/select|multiple|several|many|copy|paste|duplicat|move (them|all|notes|clips)|group|shortcut|ctrl/, [{target:'roll-grid', text:'Ctrl-drag a box around notes (Ctrl-click adds or removes one). Drag any selected note to move them all, Shift-drag to copy, Ctrl+C/V to copy and paste, Ctrl+B to duplicate.'}, {target:'list-grid', text:'Same in the playlist: Ctrl-drag around clips, drag to move them together across tracks, Shift-drag to copy, Ctrl+V pastes at the start marker.'}, {target:'rack-steps', text:'In the channel rack, Ctrl-click or Shift-click channel names, then Alt+Up/Down moves them and right-click shows group actions.'}], 'Selecting works like FL: Ctrl-drag draws a box, Ctrl-click adds or removes one item, Shift-drag copies, Ctrl+C/X/V copy, cut and paste, Ctrl+B duplicates, Delete removes. The help (?) lists every shortcut.'],
  [/loop/, [{target:'list-grid', text:'Drag across the ruler at the top of the playlist to loop that section in Song mode.'}], 'Drag across the playlist ruler to loop a section; click the Loop chip to remove it.'],
  [/metronome|click track/, [{target:'metronome', text:'Switch the metronome on or off here.'}], 'The metronome button sits next to the position display.'],
  [/velocity|accent|softer|louder|quieter|dynamics/, [{target:'rack-steps', text:'Scroll over a lit step to change its velocity, or Shift-click for a soft hit.'}, {target:'roll-velocity', text:'In the piano roll, drag the stems in the velocity lane.'}], 'Scroll over a lit step to change its velocity (Shift-click makes a soft hit). In the piano roll, drag the velocity stems under the notes.'],
  [/tempo|bpm|speed|faster|slower/, [{target:'tempo', text:'This is the tempo. Drag it up or down, scroll on it, or double-click to type a number.'}], 'The tempo sits in the toolbar. Drag it up or down, scroll over it, or double-click it to type a number.'],
  [/mixer|fader|level|volume|\beq\b|equali|reverb|delay|pan/, [{target:'btn-mix', text:'Open the mixer here (or press F9).'}, {target:'mix-strips', text:'Each channel has a strip with a fader, pan knob, on/off and solo.'}, {target:'mix-fx', text:'Click a strip to shape it with EQ, reverb and delay.'}], 'Levels, panning, EQ and effects live in the mixer (F9). Click a strip to edit its EQ, reverb and delay.'],
  [/piano|roll|note|melod|chord/, [{target:'btn-roll', text:'Open the piano roll here (or press F7).'}, {target:'roll-grid', text:'Click to add notes, drag to move them, drag the right edge to make them longer.'}, {target:'roll-scale', text:'Pick a key and scale to highlight the notes that fit.'}], 'Notes are written in the piano roll (F7). Double-clicking a channel name in the channel rack also opens it.'],
  [/playlist|arrang|song|timeline|structure/, [{target:'list-pattern', text:'Choose which pattern to paint with.'}, {target:'list-grid', text:'Click to place it on the timeline, drag to move, right-click to delete.'}, {target:'mode', text:'Switch to Song to hear the whole arrangement.'}], 'Songs are arranged in the playlist (F5): pick a pattern, click the timeline to place it, then switch to Song and press play.'],
  [/save|export|load|open|file|backup|new project/, [{target:'project', text:'Copy your project out, load one back, or start over here.'}], 'Your work saves automatically in this browser. The Project menu copies it out as text, loads a project back, or starts a new one.'],
  [/swing|groove feel|shuffle/, [{target:'rack-swing', text:'Turn this knob to swing the off-beat 16ths.'}], 'Swing is the small knob at the top of the channel rack.'],
  [/add (a )?(channel|instrument|sound)|new (channel|instrument|sound)|instrument|sound|sample|library|preset/, [{target:'rack-add', text:'Add channel opens the sound picker: pick a category, use the arrow keys to hear each sound, Enter adds it.'}, {target:'browser-sounds', text:'The browser has the same sounds in folders. Drag one onto a channel to swap its sound.'}, {target:'rack-inspector', text:'The arrows beside a channel\'s sound flip through similar sounds while the beat plays.'}], `There are ${B.soundCount()} built-in sounds in ${B.CATS.length} categories. Add channel in the channel rack opens the sound picker; the browser on the left has them in folders too.`],
  [/step|drum|beat|rack/, [{target:'btn-rack', text:'Open the channel rack here (or press F6).'}, {target:'rack-steps', text:'Click squares to add hits, drag across to paint, right-click to erase.'}], 'Beats are built in the channel rack (F6): click the squares to add hits.'],
  [/undo|mistake|go back/, [{target:'undo', text:'Undo is here, or press Ctrl+Z.'}], 'Undo is in the toolbar, or press Ctrl+Z (Ctrl+Y redoes).'],
  [/around|tour|start|begin|basics|overview/, [{target:'play', text:'Play and stop live here. Space also plays.'}, {target:'rack-steps', text:'Build beats in the channel rack.'}, {target:'list-grid', text:'Arrange patterns into a song in the playlist.'}, {target:'btn-mix', text:'Balance everything in the mixer.'}], 'Here is the quick tour.']
];
function keyFrom(t) {
  const m = t.match(/\b([a-g])\s*(#|sharp|b|flat)?\s*(major|minor|maj|min|m)\b/i);
  if (!m) return null;
  let k = B.NN.indexOf(m[1].toUpperCase()); if (/#|sharp/i.test(m[2] || '')) k++; if (/^(b|flat)$/i.test(m[2] || '')) k--;
  return {key:(k + 12) % 12, scale:/^maj|major/i.test(m[3]) ? 'major' : 'minor'};
}
function prog(scale) {
  return scale == 'major' ? pick([[0, 4, 5, 3], [0, 5, 3, 4], [3, 4, 0, 5], [0, 3, 4, 3]]) : pick([[0, 5, 2, 6], [0, 3, 4, 0], [0, 6, 5, 6], [0, 5, 3, 4]]);
}
function local(q) {
  const r = localCore(q);
  if (RES_CUE.test(q)) r.say = "Researching artists and songs needs Claude, which isn't available in this view, so here's a generic take. " + r.say;
  return r;
}
function localCore(q) {
  const t = q.toLowerCase();
  const kf = keyFrom(t), proj = B.S.scale != 'off' && B.SCALES[B.S.scale] && B.SCALES[B.S.scale].length == 7;
  const key = kf ? kf.key : proj ? B.S.key : 9, scale = kf ? kf.scale : proj ? B.S.scale : 'minor';
  const keyName = `${B.NN[key]} ${scale}`, acts = [];
  const bpm = t.match(/(\d{2,3})\s*bpm/);
  const ask = /^(where|how|what|which|why|can you show|show me|is there)\b/.test(t.trim());
  const make = !ask;
  if (bpm && +bpm[1] >= 40 && +bpm[1] <= 240 && !/beat|drum|groove/.test(t)) return {say:`Tempo set to ${bpm[1]} BPM.`, actions:[{do:'tempo', bpm:+bpm[1]}]};
  if (make && /beat|drum|groove|rhythm|pattern/.test(t) && !/bass|melod|lead|hook|riff|chord/.test(t)) {
    const tags = [['trap', 'trap'], ['house', 'house'], ['techno', 'techno'], ['boom', 'hip hop'], ['hip', 'hip hop'], ['rap', 'hip hop'], ['reggaeton', 'reggaeton'], ['dembow', 'reggaeton'], ['dnb', 'drum and bass'], ['drum and bass', 'drum and bass'], ['jungle', 'drum and bass'], ['lofi', 'lofi'], ['lo-fi', 'lofi'], ['chill', 'lofi'], ['afro', 'afro']];
    const hit = tags.find(([w]) => t.includes(w)), g = hit ? B.GROOVES.find(x => x.tag.includes(hit[1])) : pick(B.GROOVES);
    acts.push({do:'newPattern', name:g.name}, ...Object.entries(g.parts).map(([s, st]) => ({do:'steps', channel:s, steps:st})), {do:'tempo', bpm:g.bpm}, {do:'swing', amount:g.swing}, {do:'mode', value:'pattern'}, {do:'open', window:'rack'});
    return {say:`Here is a **${g.name}** groove (${g.tag}) at ${g.bpm} BPM, in a new pattern. Press Space to hear it, then change any step you like.`, actions:acts};
  }
  if (make && /chord|progression|harmon/.test(t) && !/bass|melod|lead|hook|riff/.test(t)) {
    const inst = /key|piano|rhodes|keys/.test(t) ? 'keys' : 'pad', pr = prog(scale), base = 48 + key + (48 + key < 53 ? 12 : 0);
    const notes = []; pr.forEach((d, i) => B.triad(scale, d).forEach(iv => notes.push([base + iv, i * 8, 8, .75])));
    acts.push({do:'newPattern', name:'Chords ' + B.NN[key] + (scale == 'minor' ? 'm' : ''), length:32}, {do:'notes', channel:inst, notes}, {do:'scale', key:B.NN[key], scale}, {do:'mode', value:'pattern'}, {do:'open', window:'roll'});
    const names = pr.map(d => { const tr = B.triad(scale, d), root = (key + tr[0]) % 12, minor = (tr[1] - tr[0]) == 3, dim = (tr[2] - tr[0]) == 6; return B.NN[root] + (dim ? 'dim' : minor ? 'm' : ''); });
    return {say:`A ${keyName} progression: **${names.join(' – ')}**. That's four chords over two bars on the ${inst == 'keys' ? 'Keys' : 'Pad'}, in a new pattern. Press Space to hear it, then drag notes in the piano roll to try variations.`, actions:acts};
  }
  if (make && /bass/.test(t)) {
    const pr = prog(scale), root = 33 + ((key - 9 + 12) % 12), notes = [];
    pr.forEach((d, i) => { const r = root + B.triad(scale, d)[0]; notes.push([r, i * 8, 3, .9], [r, i * 8 + 3, 1, .6], [r + 12, i * 8 + 6, 2, .7]); });
    acts.push({do:'newPattern', name:'Bass ' + B.NN[key], length:32}, {do:'notes', channel:'bass', notes}, {do:'mode', value:'pattern'}, {do:'open', window:'roll'});
    return {say:`A bouncy ${keyName} bass line over two bars in a new pattern, with an octave jump at the end of each chord. Press Space to hear it.`, actions:acts};
  }
  if (make && /melod|lead|hook|tune|riff/.test(t)) {
    const sc = B.SCALES[scale].length == 7 ? B.SCALES[scale] : B.SCALES.minor, rhythm = pick([[0, 2, 3, 6, 8, 10, 12], [0, 3, 6, 8, 11, 12, 14], [0, 2, 4, 6, 7, 10, 12, 14], [0, 1, 4, 6, 8, 9, 12]]);
    let deg = pick([0, 2, 4]); const notes = [], root = 60 + key;
    rhythm.forEach((s, i) => {
      if (i > 0) { const st = pick([-2, -1, -1, 1, 1, 2, 0, 3, -3]); let nd = deg + st; if (nd < 0 || nd > 9) nd = deg - st; deg = B.clamp(nd, 0, 9); }
      if (i == rhythm.length - 1) deg = pick([0, 2, 4, 7]);
      const next = rhythm[i + 1] ?? 16;
      notes.push([root + sc[deg % 7] + 12 * Math.floor(deg / 7), s, Math.max(1, Math.min(next - s, 4)), +(.7 + Math.random() * .25).toFixed(2)]);
    });
    acts.push({do:'newPattern', name:'Melody idea'}, {do:'notes', channel:'lead', notes}, {do:'scale', key:B.NN[key], scale}, {do:'mode', value:'pattern'}, {do:'open', window:'roll'});
    return {say:`A short ${keyName} melody idea in a new pattern. It's random within the scale, so ask again for another take, then keep the bits you like.`, actions:acts};
  }
  for (const [re, steps, say] of NAV) if (re.test(t)) return {say, actions:[{do:'guide', steps}]};
  return {say:"I'm the built-in helper, since Claude isn't connected in this view, so my vocabulary is small. Try “where is the mixer?”, “show me around”, “make a house beat”, “chords in D minor”, “write a bass line” or “give me a melody”.", actions:[]};
}
B.assistantLocal = local;
})();
