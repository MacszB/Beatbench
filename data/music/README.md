# Beatbench's map of music

What the assistant knows about kinds of music and artists: general traits only (tempo, drum rhythms, sounds, chord movement), never
anybody's melodies, lyrics or recordings. `python tools/make-music.py` checks these files and writes `data/music.txt`, which is built in.
Three kinds of file, each split into parts (`rap-styles.txt`, `rap-genres.txt`, `rap-artists.txt` ...):

## <part>-styles.txt: base styles that really sound different from each other

    [jerk]
    name: Jerk
    family: trap
    bpm: 145-165
    swing: 0
    scale: minor
    groove: kick x--x--x---x--x-- | clap --------x------- | hat x-x-x-xxx-x-x-xx | bass x--x--x---x--x-- | lead x--x--x-x--x--x-
    groove: ...
    sounds: kick trap-kick,blown-kick | clap snap-clap,trap-clap | bass distorted-808,fuzz-808 | chords ... | lead ...
    chords: 0 5; 0 3; 5 6 0 0
    feel: follow busy
    mix: bass drive .4 | lead reverb .3 delay .2
    why: a short phrase that says what to listen for, lower case, no full stop

- `family` (the nearest of these; its sounds fill what a style leaves out): house techno trance "drum and bass" trap drill phonk "hip hop" lofi R&B
  reggaeton afro amapiano "jersey club" "UK garage" dubstep disco funk rock metal synthwave hyperpop pop jazz "bossa nova" cinematic reggae country
- `groove`: 2 to 4 lines, each a different beat in that style. Roles: kick snare clap hat openhat rim shaker cowbell tom crash ride tambourine, and the rhythms of
  bass, chords and lead (when those play a note). 16 steps (one bar of 4/4, step 1 is the first beat, beats on 1 5 9 13) or 32 (two bars). `x` hit, `o` half as
  loud, `1`-`9` loudness, `-` nothing. Quiet ghost hits make hats and percussion human. Every groove has `bass`; most have `chords` and `lead` too.
  A chords rhythm with only `x---------------` is one long chord a bar. Styles without drums (ambient, classical) may have only bass, chords and lead.
  A style in 3/4 or 6/8 isn't possible: write its nearest 4/4 feel (triplet feel: swing .5 to .66).
- `bpm` as a producer would set it (trap 130-160, not 65-80; drum and bass 170-178). `swing` 0 to .66.
- `scale`: major, minor, dorian, phrygian, mixolydian, harmonic minor, major pentatonic, minor pentatonic
- `sounds`: 2 to 5 ids for each role the grooves use, from the sound list, that fit THIS style
- `chords`: progressions as degrees of the scale from 0 (0 = the first chord); 2 to 4 of them, parted by `;`
- `feel`, any of: sevenths (four-note chords), sparse / busy (how much the melody plays), simple, follow (long bass notes, 808), octaves (bass), walking (bass), glide
  (sliding 808), offbeat / pulse / broken (how chords are played when no chords rhythm is given)
- `mix`: role, then pairs of: reverb delay drive width tone (0 to 1; tone .5 is neutral, lower is darker)

## <part>-genres.txt: subgenres and scenes, one a line

    name; other names, spellings; style; bpm; tweaks; what it is in a few words
    sample drill; ny sample drill; drill; 140-146; bright sampled lead:vox-chop; drill beats over chopped, sped-up samples

## <part>-artists.txt: artists, producers and bands, one a line

    Name; other names, nicknames; genre or style; bpm; tweaks
    OsamaSon; osama son; rage; 150-170; distorted

- `bpm` and `tweaks` may be empty. The third field is a style's id or a genre's name (any part's).
- tweaks, any of: dark bright sad happy hard soft lofi clean distorted wet dry sparse busy sampled slow fast, a scale (`scale:dorian`), and a signature sound for a role
  (`lead:flute`, `chords:real-grand`, `bass:real-fbass`, `kick:...`, `snare:...`)
