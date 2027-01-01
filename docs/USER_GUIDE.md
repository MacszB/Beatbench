# Beatbench user guide

Beatbench is a pattern-based music workstation: build beats and parts in patterns, arrange them into a
song, mix, add vocals, and export. This guide follows the app's own help (the **?** button).

## Learn to make a beat (the tutorial)

Tell the assistant "teach me to make a beat" and pick a genre, or say it at once: "teach me to make drill".
(Also in the **?** menu: **Learn to make a beat**.) There are 21 genres, from trap, drill and lo-fi to house,
drum and bass and rock. A card then takes you from an empty pattern to a finished song: tempo, key, drums,
bass, melody, layering, mixing and arranging.

- Each step says what to do and why, and a ring shows where to click: the button that opens the piano roll,
  a channel's row, a knob in the mixer. Steps and notes to try are drawn as dashed outlines.
- You choose the sounds and place the notes yourself; the outlines are only ideas, and stay until you
  press **Next**. A line ticks itself off when it is done, whatever you chose.
- **Show me** does the marked line for you (Undo takes it back), **Skip** goes on, **Back** goes back.
  **-** folds the card up, and **x** closes it: say "continue the tutorial" to pick it up again.

## Make a beat in a minute

- **Sounds:** nearly 600 built-in sounds in 20 categories (kicks, 808s, snares, claps, hats, cymbals,
  percussion, bass, leads, pads, keys, plucks, bells, strings and brass, chords, vox and FX). Press
  **+ Add channel** to browse them, click the arrows beside a channel's sound to flip through similar
  ones while the beat plays, or drag a sound from the browser onto a channel to swap it.
- **Change a channel's sound:** click the sound's name under the channel rack, or right-click the channel and pick
  **Change sound...**. Every sound is there by category, with a search and your own sounds. Click one or use the arrow keys
  to hear it; Enter, a double-click or **Use this sound** takes it, Escape changes nothing. **Try it in the beat** plays the
  sound with the channel's own notes while the beat runs. The channel is renamed after its new sound, unless you
  named it yourself.
- **Synthetic or organic:** the switch under the browser's search box lists **All** sounds, only the
  **Synthetic** ones (made by the computer) or only the **Organic** ones: recordings of real instruments,
  such as a grand piano, guitars, strings, brass, woodwinds, a drum kit and hand percussion. Organic sounds
  have a leaf instead of a dot, and the sound menus list them first under their own heading.
- **Channel rack (F6):** click squares to switch steps on, drag across to paint, right-click to erase.
  **Clear all** deletes every channel (one undo brings them back).
  Turn the knobs to set pan and volume. Scroll over a lit step to change its velocity (Shift-click for a
  soft hit); right-click a channel name for step tools. While it plays, the playing step is outlined.
  Ctrl-click names to pick several channels (Shift-click for a range, Ctrl+A for all): Alt+Up/Down moves
  them, Delete removes them, right-click one of them for the rest. Double-click a name to open its sound
  (piano roll, sampler, vocal studio or plug-in). Click the pattern's name to pick another pattern;
  right-click it to rename, clone or delete it.
- **Piano roll (F7):** double-click a channel name to write notes. Click to add one and drag it to move it. Drag
  either end to make it longer or shorter: the end you are over lights up and the cursor becomes a double arrow.
  With several notes selected they all follow. Right-click deletes. The Pitch lane bends notes for slides. While the pattern
  plays you can drag the playhead to carry on from somewhere else. With notes selected the arrows nudge
  them; with none they move the view. The Tools menu quantizes, humanizes, chops, strums and more.
  The **Key** button picks a key and scale and lights up the rows that belong to it.
- **Layering:** right-click a channel's name and pick **Layer with another sound** for a fuller part: a new
  channel plays the same notes with a second sound, quieter and wider, an octave up or down if you like.
- **Glide:** makes a lead cry, or an 808 slide. Turn the **Glide** knob under the channel rack (or press
  **Glide** in the piano roll) and the channel plays one note at a time, each sliding into the next when they
  touch or overlap; the roll draws the way the pitch goes. On a short note a slow glide speeds up, so it always reaches the note. Lay a short note over a long one and the pitch goes
  there and back. The Glide button's menu has **Legato** (one long sound through connected notes, or a new
  attack on each) and **Always** (slide across gaps too). It works from a MIDI keyboard as well: hold one key
  and play another.
- **Playlist (F5):** pick the pattern to paint with in its toolbar, click the timeline to place it, then
  switch to **Song** to hear the arrangement.

## The playlist

- **Tools:** Draw (P) places and moves clips, Slice (C) cuts a clip where you click, Select (E) draws a
  box around clips. Ctrl-drag draws a box with any tool; Shift-drag drags a copy.
- **Snap:** the Snap switch and Bar / Beat / Step set the grid for placing, moving, trimming and cutting;
  hold Alt while dragging to place freely.
- **Clips:** drag either edge to trim; drag the right edge past the end to repeat the pattern.
- **Loop:** drag across the ruler to loop that part in Song mode; the loop chip in the toolbar removes it.
  Click the ruler to move the start marker (where Play begins); double-click it to clear the loop.
- **Playhead:** drag the line that shows where the song is, by its handle in the ruler or anywhere along it. The
  song waits while you hold it and plays on from where you let go. It snaps to the grid (Alt: anywhere).
- **Tracks:** the light beside a track's name turns it on or off; double-click the name to rename it.
- **Clips:** double-click one to open its pattern in the channel rack (or its take in the vocal studio).
  Ctrl+C copies the selected clips and Ctrl+V pastes them at the start marker; paste again to keep
  tiling forward. With clips selected the arrows nudge them; with none they move the view.
- **Automation:** **+ Automation** adds a lane for the selected channel, the master volume or the
  sidechain depth. Click the lane to add points, drag them, right-click a point to delete it; the × beside
  the lane's name removes it. Lanes play in Song mode.
- **Moving around:** scroll moves up and down (Shift: sideways), Ctrl + scroll zooms where the mouse is,
  Alt + scroll changes the track height. The overview strip above the grid shows the whole song: drag its
  box, click to jump, double-click (or press F, or Fit) to see everything. **Follow** keeps the playhead
  in view.

## Mixer (F9)

Dragging a knob, or the BPM box in the toolbar, hides the mouse pointer; it is back where it was when you let go.
Hold Shift for fine steps.

Faders, pan, on/off and solo per channel, with left and right meters. Click a strip for its effects: a
live spectrum with the EQ curve on top (low, mid, high), drive, width, tone, reverb and delay sends, and
the channel's own **sidechain** (dip when another channel plays: amount and release). The master has
volume, width, a soft or hard **clipper** with clip drive and a scope (red when it cuts), and the
**automatic sidechain** box.

### Finish the song (mixing and mastering)

Select **Master** in the mixer and press **Finish the song...** (also in the Export menu), or tell the assistant "master
my song". Beatbench plays the whole song to itself, listens to every channel and then:

- **Balances the channels:** how loud each one is for its part and the style, bass out of the sounds that don't need it,
  the kick and bass dry and in the middle, some width and room for pads and melodies, and the bass dipping under the
  kick. Sounds you placed left or right yourself stay there (except the kick and bass), and automated volumes stay too.
- **Masters it:** a gentle tone correction, and as loud as you choose: **Streaming** (-14 LUFS), **Loud** (-9) or **Very
  loud** (-7.5). Peaks stay under -1 dB, so it doesn't clip. When louder would only squash the drums, it stops and says so.
- **Sound like:** choose a finished song you like and it goes for that song's tone and loudness.

It lists what it did. **Hear it before** and **Hear it after** switch while the song plays, one undo takes everything back,
and **Turn the finish off** removes only the mastering. Changed the song a lot since? Finish it again.

## Automatic sidechain

The pumping-curve button next to the metronome opens the Sidechain window. Switch it **On** and bass,
synths, pads and vocals duck under the kick (with no kick they pump on every beat). Draw the dip, pick its
length in time with the song, choose the trigger (the kick, any channels, or a rhythm of its own), set
each channel's depth, duck only the lows or highs, follow velocity and nudge the timing. **Autopilot**
listens to your kick and every channel and keeps everything set as the beat changes; anything you change
by hand stays yours. Presets, Smart depths, Fit to hits and Hold to bypass are there too. **Preview**
plays a kick and a held chord through your settings without the song, so you can shape the curve by ear
(Play stops it). While it previews or the song plays, a dot follows the dip on the curve and a bar under
each ducking channel shows how far it is down.

## Vocal studio (F8)

- **Your microphone:** pick it under **Mic**: the audio interface's own inputs, or another microphone on
  the computer such as a headset. The meter under Record shows what comes in; **Monitor** lets you hear
  yourself (use headphones).
- **Record** counts in (the count-in also teaches noise cancel your room's sound), then the song plays and
  the take records; press again to stop. **Import audio** brings in a vocal file, and **Demo vocal** adds a
  synthesized, slightly out-of-tune line to try everything on.
- **Noise cancel** cleans background noise, mains hum and rumble out of every take, with gate and breath
  control, without touching the recording itself.
- **Auto-tune** follows the song's key (or press **Detect**), with retune speed, amount, humanize,
  flex-tune, natural vibrato and your own pick of notes. Drag any note in the pitch graph to move it;
  double-click it to put it back.
- **Voice** changes pitch and size and adds octave layers, robot, vocoder, whisper, growl, bitcrush, radio,
  alien, vibrato, a doubler, compression, de-esser, air and tone. **Harmony** adds up to two voices that
  stay in key. **Presets** cover all of it, and **Save** keeps the voice you made as a preset of your own
  (new vocal tracks can start with it: Settings > Recording); **Hold for original** compares with the raw take.
- Takes show up in the playlist, where you move, trim and cut them like clips. Right-click a take to
  rename or delete it.

## AI vocals: type it, and a voice says or sings it

Press **Make an AI vocal...** under My sounds in the browser, **AI vocal...** in the vocal studio, or pick it under
**+ Add channel**. The first time, press **Download the voices** (about 101 MB, once).

1. Type a word or a sentence (up to 200 characters).
2. Pick one of 16 voices and a style. **To your song** performs it: Beatbench looks at your song's tempo, swing, key, notes and
   drums, puts every syllable on the beat and gives it a note that fits. It raps over hard half-time drums and sings more over
   a house beat or slow chords. **Another take** does the same words with another rhythm and melody. **Spoken** says it. **On one note** sings and holds it on a note you choose, so it plays
   in tune in the piano roll. **Auto-tuned** moves the voice's ups and downs onto the song's key.
3. Add an effect if you like (whisper, robot, demon, tiny, phone, stutter, wide, harmony) and change the speed and pitch.
4. **Hear it first:** every voice, style and effect plays when you click it, and so do speed, pitch, note and length when you let go of
   them. They all say "Turn the music up tonight", so you can compare. **Preview** plays the settings again. Previews aren't kept.
5. Press Enter or **Make it**. It plays, and it is in My sounds, in the folder **AI vocals**. **Add to the beat** puts it on the
   channel rack.

A vocal made **To your song** fits the tempo and key the song had then: put it on the first step of a bar, and make it again if you
change the tempo or the key. The window says how many bars it takes.

The voices know about 240,000 words, with many brands, artists and slang words. They also read other languages and alphabets
(Spanish, French, Danish, Polish, Greek, Russian, Hindi, Japanese, Korean, Chinese and more), but they are English voices, so it
comes with a strong accent. **Language** is found out by itself; choose it if the guess is wrong. Arabic, Hebrew, Thai and rare
Japanese kanji can only be guessed, because their spelling doesn't tell everything.

If a name or a slang word comes out wrong, spell it the way it sounds ("kay tra nah da"). You can also ask the assistant: "make a
vocal that says lose control", "add a girl singing \"take me higher\" to the beat", "say drop the bass in a deep voice".

The voices run on your computer, so what you type isn't sent anywhere. None of them is a real person. They speak more
naturally than they sing: the singing is made from speech, so expect a vocal chop, not a lead singer. **Delete the voices**
in the window frees the space; the vocals you made stay.

## Graph (F4): music from equations

Every line is an equation, and its curve is the sound: **x** is time in beats (4 to a bar), up is higher, and where there is no
curve there is silence. 0 is your song's key note and 12 is an octave above it. A dot runs along each curve while it plays.

1. Press **F4**. The graph starts empty: add a line, pick one of the **Examples** (Hardtekk, Phonk, House, Trap, Game console, Slow waves), or
   ask the assistant for a beat. Then press **Play**. **Clear** empties it again, and Undo brings the equations back.
2. Change a number while it plays: you hear it the next moment. While an equation is half typed, the last good one keeps playing,
   and the row says what is missing.
3. **Build up** starts with the first line and adds one more every time round.
4. Click a line or its curve to choose its sound (sine, square, bell, cowbell, noise and more), how loud it is (an equation of its own, from 0
   to 1), its volume and its grit. **In key** makes the curve step through the notes of your song's key.
5. **Add all to the beat** makes a new pattern with every line as notes in the piano roll, played by an instrument made of that line's
   own sound, so it sounds like the graph and you can move, stretch and delete notes. **To the piano roll** does it for one line. A long
   glide that wanders like a tune becomes a row of notes, and tiny wobbles in the pitch are left out; for those, **As one loop** adds the
   line as one sound, exactly as it is here. Each is one step for Undo.

Some things to type (**Formulas** lists them all, and a click puts one in your equation):

| Equation | What it gives |
|---|---|
| `42e^(-14{x}) - 14` | a kick on every beat: `{x}` starts over every beat |
| `12 + 7sin(pi x)` | a siren going up and down |
| `pick(2x, 0, 3, 7, 10)` | those four notes in turn, two a beat |
| `36 {{2x} < 0.3}` | with the sound on Noise, a hi-hat: the part in braces says when it sounds |
| `y1 + 12` | the first line, an octave higher |
| `e^(-9 since(mod(x, 4), 0, 1.5, 3))` | in **How loud**: a hit on beats 0, 1.5 and 3 of every bar |
| `24 + 6mod(x, 2)` | a riser that starts over every 2 beats: `mod(x, 2)` goes from 0 to 2 again and again |

The letters a, b, c and d are sliders: they appear under the graph when an equation uses them. An example made for another tempo
shows a button that sets the song to it. If your song is playing, the graph stays in time with it. The graph is saved with the
project.

**No sound where there is a curve?** **How loud** is 0 there, and the curve is drawn faint. The line says so in yellow, and **Make it sound**
fixes it. To hear a riser from the end of the loop all the way through, choose **Repeat it back to back** in the line's menu (the three dots).

**Ask the assistant.** It reads the graph you have open and writes the equations for you. It works without internet.

- Whole beats, in any style, by any artist or in any mood: "make a drill beat with equations", "something like Travis Scott with math",
  "make a chill beat in the graph". "Another one" gives a new take, and "turn it into house" keeps your melody under other drums, bass and
  chords. If you don't name a style, it picks one.
- New: "make a sad melody with equations". It knows happy, sad, dark, dreamy, calm, epic, angry, mysterious, eastern, jazzy, bouncy and
  video game. Also "add an arpeggio", "add a bass line", "add chords", "add a harmony", "add a kick", "add trap drums".
- Change: "make line 2 an octave higher", "the melody twice as fast", "make it sadder", "fewer notes", "change line 1 to a bell",
  "mute the hats", "make the riser repeat", "line 2 = 12 + 7sin(pi x)", "remove the chords", "clear the graph".
- Explain: "what does line 1 do?", "explain the graph".

With the Graph window in front, "make it sadder" and "make a beat" mean the graph (add "in the channel rack" for a normal beat). Otherwise say "line 1", "in the graph" or "with equations". Undo takes any
of it back.

## Your own sounds and the sampler

**My sounds** at the top of the browser holds samples you import (Import… or drop WAV, MP3, OGG, FLAC or
M4A files on it). Double-click a sound, or drag it onto the channel rack, to add it as a sampler channel;
drop it on a channel to make that channel a sampler playing it (its notes and mix stay), or on the Sampler
window. **Vocal Words** and **Vocal Chops** hold 113 spoken words and 42 sung syllables to chop, pitch and repeat like any other
sound (computer-made voices, free to use in your songs). Built-in sounds drag the same way: onto empty rack space for a new channel, onto a channel to swap
its sound, or onto the Sampler to sample them. Drag a pattern from the browser onto the playlist to place
it. With **Find the note of new samplers** on (Settings > Samples), a sound put on a sampler is listened
to and its root note set, so melodic samples play in tune.
Click a sound in the browser to hear it; click it again, press Escape or use the **Stop** bar under the list
to stop it.

The **Sampler** (the waveform button) edits a sample without touching the original: every change can be undone,
and **Reset changes** undoes everything since you opened it. Its pages, each with a line on what it does:

- **Trim:** the part that plays (drag Start and End on the wave, or drag across it), fades and reverse.
- **Pitch & tempo:** **Pitch** plays the whole sample higher or lower. Or click a key on the little keyboard to try
  a pitch, then press **Keep** at the bottom (it shows the key, such as Keep C6) and the sample plays like that
  from now on. A loop can be fitted to the song's tempo. The **root note** is the key that plays the sample as it
  is: it moves where your notes sit on the keyboard, not the sound (**Detect** finds it).
- **Volume, Filter, Loop:** loudness and how notes start and end, a filter, and a loop for held notes.
- **Chop:** four steps. Cut the sample into equal parts, beats or at every hit; click slices to hear them and
  drag the cuts; give each slice a pitch of its own (**pitch slice**: drag the number on a slice up or down); then **Make a pattern** to play the slices from the piano roll. **Keep length** keeps
  a pitched slice in time.

**Save to new channel** writes what you hear to a new sound in My sounds and puts it on a new channel in the
rack. The channel you were editing and its file stay as they were.

## Beatbattles

For battles at [beat-battle.net](https://beat-battle.net/), where everyone makes a beat from the same sounds.
**Beatbattles** is under My sounds in the browser.

1. Press **Start a battle**. The site opens in your web browser; start a battle there.
2. Press **Download ZIP** on the site. The kit comes into Beatbench by itself. You can also press **Import…**, or
   drop the ZIP (or single sounds) on the browser panel.
3. Click a sound to hear it. Double-click it, or drag it onto the channel rack, to use it; **Add all** puts every
   sound on a channel of its own.
4. Press **Finish** when you're done. The battle's sounds go away, except the ones your song uses, so the song still
   opens later. Undo in the message at the bottom brings the battle back.

A battle stays on until you finish it, also when you close Beatbench. To keep a sound for other songs, right-click
it and choose **Keep in My sounds**. The ZIP in your Downloads folder is yours: Beatbench never deletes it.

## MIDI

- **Keyboards:** notes play the selected channel (or the routes in the MIDI panel: splits, layers,
  transpose, velocity). Press Record in the toolbar to record what you play; from stopped, it counts you in
  with the vocal studio's count-in (clicks for 1 or 2 bars, Settings > Recording).
- **Wheels and pedal:** the sustain pedal holds notes; the pitch wheel bends the notes you hold (2
  semitones each way, or set **Bend** per route); the mod wheel sets the channel's **Tone** (brightness)
  for the notes you play next, unless you have MIDI-learned it to something else.
- **MIDI files:** drop a .mid file on the channel rack or the playlist, or use Import MIDI…. The ▶ on each
  part plays its first four bars with the sound it would get, before you import.
- **MIDI learn:** right-click a fader, knob, on/off or solo light, the tempo, the master knob, or Play,
  Stop or Record, choose **MIDI learn**, then move a knob or press a button on your controller (Escape
  cancels). Knobs take over softly (nothing jumps); endless encoders, toggle and momentary buttons are
  set per mapping in the MIDI panel, which lists every mapping. **Forget MIDI** removes one.

## Audio tracks (a guitar, keys or a line in)

+ Add channel > Audio track. Click the circle on its row to arm it (one at a time) and the rest of the row
to pick its input: Input 1, Input 2, or both as stereo. While armed you hear the input through the
track's strip and its plug-in effects (an amp simulator, say). The toolbar's Record then counts in and
records it while the song plays; the take lands in the playlist as it was played.

## VST3 plug-ins

- **Finding them:** Settings > Plug-ins scans the usual VST3 folders and any you add. Each plug-in is loaded
  on its own first, so one that crashes is only marked broken.
- **Instruments:** + Add channel > Plug-ins. The channel plays from steps, the piano roll and MIDI keyboards;
  right-click it to open the plug-in's window or to MIDI-learn one of its parameters.
- **They follow the song:** plug-ins get its tempo, bar and loop, so stutters, echoes and arpeggios stay on the beat.
- **Effects:** every strip in the mixer shows its plug-ins, and a plug-in on a strip changes that sound. Press **+ Plug-in** on a strip to
  put one there (on **Master** it changes the whole song). Click it to open it, right-click for more. Hold the mouse over one and the sounds it
  changes light up. Below the strips, the picked sound's plug-ins are listed with an on/off button, what each one affects, and a cross to remove it.
- **What it affects:** click **Affects...** in that list, or **Change...** on top of the plug-in's window, and choose: only this sound, only this
  sound in the open pattern, several sounds, or the whole song. With several, a knob you turn turns for all of them, unless you untick **Same
  settings for all of them**.
- **One pattern only:** open the pattern, pick the sound in the mixer and press **Only** and the pattern's name, at the top right of the panel
  under the strips. Its volume, pan, EQ, sends, tone, sidechain and plug-ins are then its own there, starting as a copy; the strip says "own". The
  line next to the buttons always says what you are changing. **Every pattern** goes back (Ctrl+Z brings the own mix back). Mute, solo, the sound
  itself and song automation stay shared.
- **Free plug-ins:** the **?** menu, Settings > Plug-ins and + Add channel open a library of 544 free VST3 plug-ins. Pick
  your genre on the left (29 of them, plus a starter set, vocals and dreamy electronic) to see which ones to use and why,
  or search. 61 open-source ones install with one click: Beatbench downloads them from the project's own page, checks
  that the file is the right one and unpacks it, without administrator rights. For the others the button opens the
  maker's page, and it says whether you need an account. **Look for new plug-ins** finds what you installed. Beatbench
  checked the downloads, but hasn't played every plug-in: if one misbehaves, press **Remove**.
- **Automation:** + Automation in the playlist lists the plug-ins' parameters. Plug-ins and their settings
  are saved in the project and included in exports.

## Assistant

Ask where something is, or for ideas such as “make a house beat” or “chords in D minor”. Every change it
makes can be undone with one click. Without an account the built-in helper answers; in **Settings >
Assistant** you can download the **offline AI**, or connect Gemini (free key), Claude or a local model. The built-in helper understands everyday requests: sounds and volumes ("make the kick louder", "swap the
snare"), steps and notes, tempo and key, effects, patterns, the song, layering ("layer the melody"), "make it
fuller", and "mix and master it", which listens to your song and finishes it (see Mixer). Ask "which free plug-ins for
drill?" to get suggestions. Say "help" for the list.

**The offline AI** is a real AI model (Qwen3.5 4B) that runs on your own PC: no account, no limits, no internet after the
download. Choose **Offline AI** in Settings > Assistant and press **Download** (2.8 GB, once; it goes on where it stopped).
It understands free sentences better than the built-in helper: 122 of 150 test sentences right, against 95. It needs about
4 GB of free memory while it is awake, and wakes up at your first question (up to 15 seconds). With a graphics card it
answers almost at once, without one in a few seconds. It is a small model and can be wrong; Undo is under every change.

It also works on what you already have, and you can write to it as you would to a person:

- **A part:** "change the lead" writes other notes in the same place, "change the lead up" keeps the tune and varies it,
  "change the ending" touches only the end. Also simpler, busier, higher, faster, reversed, with a harmony, "make the
  bass follow the chords", "copy the lead to the pad". "Change the lead's sound" keeps the notes.
- **Drums:** "add a drum fill", "a hat roll at the end", "fewer kicks", "trap hats", "change the drums".
- **Mood and style:** "make it sadder", "darker", "more chill", "turn it into drill" (your melodies stay).
- **The song:** "arrange it into a song", "add an intro", "add a drop", "make it 3 minutes long".
- **Going on from there:** "a bit more", "too much", "again", "same for the bass", "not like that", "undo the last 3
  changes". Several requests in one message work too: "make the kick louder, the hats quieter and add a flute".

- **In your own words:** say what bothers you ("the kick gets lost as soon as the bass comes in", "the lead hurts my
  ears") or what you'd like ("hold the melody back until bar 5"). It works out who is meant and what would help.
- **In the style of:** "a beat like Metro Boomin", "make it sound like Blinding Lights". It knows the feel (tempo, drums,
  chords, sounds) of about 1,900 genres and scenes, 8,300 artists and 68 songs, and makes something new with it rather than a
  copy. Many artists share the style of their scene, and it is all from general knowledge, so it can be off. A name it
  doesn't know, it asks about.
- **Notes in pieces, or the same chords again:** "split the lead into 4" turns every note into four, "chop the pad into 8ths",
  "make a rhythmic synth playing the same chords".

**Learning from a song you like.** Drop an MP3, M4A, MP4, WAV, FLAC or Ogg file on the assistant. It works out the tempo, swing,
key, chords, drums and where the song grows, on your computer, and you can keep working meanwhile. Then press **Make a
beat like it**, or say "give my beat that feel". **Mix mine like it** mixes and masters your own song towards its tone. No file? Play the song in your browser and press **Listen**: it hears the
PC's sound (not Beatbench's own) for about 20 seconds. A file is more exact, as it hears the whole song. These are good
guesses, not a transcription: now and then the tempo comes out half or double, or the key is a neighbour of the real one.

**Several things in one message.** Write them one after the other: "slow it down to 90, take the hats out of the intro and add
some reverb to the lead". It does them in order and tells you if it didn't get a part. "Add 5 different snares and make
a pattern for them" gives each snare its own place in a new pattern. "Them" is what was added last, and "but leave the
kick alone" keeps the kick as it is.

When it isn't sure what to take out, it asks instead of deleting. The built-in helper is a set of rules, not an AI model:
it gets most everyday requests, but long or unusual sentences still miss about four times in ten. Shorter ones work
best, and a connected provider can hold a free conversation.

**Gemini's free plan** answers and makes changes, but has no web research; Beatbench then goes by what the model already
knows about an artist. When Google is busy it tries again by itself.

Only your messages, a summary of the project and, if you had the assistant hear a song, its name and that short
description go to the provider you pick; never the song itself. Keys stay in Windows Credential Manager.

## Projects, export and settings

- Your work saves automatically (with backups in the Project menu). The window's title shows the
  project's name, with * while it has changes not yet saved to its file. **Ctrl+S** saves a project file
  (.bbz, with your samples and vocal takes), **Ctrl+O** opens one; the Project menu also exports a file
  for the web app.
- **Export** renders the whole song, the loop range or the current pattern to MP3, WAV or FLAC.
- **Settings** (the gear or Ctrl+,): interface, audio device and engine (Stable if you hear crackling),
  metronome sound and volume, recording, editing, assistant, export and storage. If you hear static with
  a third-party ASIO driver, try Windows Audio.
- **If playback stutters**, Beatbench first gives the sound more room (Stable), then redraws its meters less
  (Light), and tells you each time. If it still stutters it says your computer is too busy: close games and
  other heavy programs, and plug a laptop in.
- **The ? menu** has **Report a problem** (a form with your computer's details filled in, to copy and post
  yourself), **Join the Discord**, **Check for updates** and **About Beatbench**.

## Keys

| Keys | What they do |
|---|---|
| Space | Play / pause |
| L | Pattern or Song mode |
| F4 F5 F6 F7 F8 F9 | Graph, playlist, channel rack, piano roll, vocal studio, mixer |
| Ctrl Z / Ctrl Y | Undo / redo |
| P · C · E | Draw, Slice and Select tools |
| Ctrl + drag | Box-select notes or clips (Ctrl+Shift adds) |
| Shift + drag | Drag a copy of the selection |
| Ctrl C · X · V · B | Copy, cut, paste, duplicate after itself |
| Ctrl A · Ctrl D | Select all · deselect |
| Delete | Delete the selection |
| Ctrl + scroll · Alt + scroll | Zoom · taller or shorter rows |
| F | Fit everything |
| F2 | Rename the current pattern |
| Escape | Let go of the selection |
| + / - | Zoom the playlist in or out |
| Home · End · Page Up · Page Down | To the start or end; a screen up or down |
| Middle-drag | Move the view (it glides on when you let go) |
| Alt + drag | Move or resize without snapping |
| Knobs | Drag up or down (Shift for fine), double-click to reset, right-click for MIDI learn. The hint shows the value |
| Ctrl , | Settings |
