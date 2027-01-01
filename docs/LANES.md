# D.R.E.A.M.S 2: lanes

A redesign around writing your own dreamwave songs. Decided with Junaid (2026-12-27):
six lanes; CHORD has its own sound; PAD, BASS and ARP can follow the chords or play your own notes;
PERFORM stays; DREAM (the generator) goes. The startup intro stays as it is.

## The lanes

| Lane | What it is | Notes from |
|---|---|---|
| CHORD | The harmony: your progression, each chord with its own length, push (early/late) and rhythm. Its own sound: chord stabs and comping (EP, brass, poly stab) | Chord steps you place |
| PAD | The lush bed (the sound-lab pad) | FOLLOW: the chords, in a rhythm (hold, halves, stabs, offbeats) - or OWN notes |
| BASS | The driving bass (8ths, octaves, roots) | FOLLOW: the chord's root in a pattern - or OWN notes |
| ARP | Arpeggios | FOLLOW: the chord, arpeggiated (up, down, up-down, random, patterns) - or OWN notes |
| LEAD | Your melody, mono, glide | OWN notes: played in or step-written; the keys light the scale and the chord playing |
| DRUM | The beat | A step grid per drum (11 drums, accents) |

Every lane has the same three things:
- **Notes**: a clip of 1-8 bars (16 steps a bar), played in live (quantised) or step-edited.
- **Sound**: an engine with dreamwave presets and knobs to shape them.
- **Mix**: level, pan, delay send, reverb send, mute, solo.

## The song

- Each lane has 4 clips (A-D). A **scene** says which clip each lane plays (or none).
- Scenes change on the next bar; a **chain** plays them in order (the song: intro, verse, chorus...).
- Songs saved in the flash with their sounds, mix and FX.

## The screens

- **HOME: the lanes.** One row a lane: its name and colour, its clip as a strip (notes or hits), the playhead, mute / solo,
  the scene. SELECT picks a lane, EDIT opens it. The planet stays behind it.
- **A lane's page** (EDIT steps through): NOTES (the clip: a piano roll, or the drum grid), SOUND (preset + knobs),
  MIX (level, pan, sends, follow / own and its pattern).
- **SONG**: scenes and the chain. **FX**: delay, reverb, tape, master. **PERFORM**: as now.

## The controls (a first map)

| Control | Everywhere |
|---|---|
| PLAY | Start / stop |
| REC | Arm recording into the lane you're on (records while playing, quantised); again: off |
| HOME | The lanes |
| SEQ | The lane's NOTES |
| ENV | The lane's SOUND |
| ARP | The lane's MIX (follow / own, pattern) |
| FX | FX |
| LFO | PERFORM |
| GLO | SONG (scenes, chain) and settings (tempo, swing, quantise, metronome) |
| SAVE | Tap: save. Hold: songs |
| OCT- / OCT+ | The keys' octave (for leads and bass) |
| SEL + white keys 1-6 | Mute a lane; SEL + black keys 1-4: a scene |
| SELECT | The lane (HOME), the step / note (NOTES) |
| PRESET | The lane's sound (preset) |
| ALGO | Note length (NOTES), the follow pattern (MIX) |
| K1-K4 | The page's four knobs |
| Keys | Play the lane you're on (drums: the drums; CHORD: chords from the key) |

## Memory

A song with 6 lanes x 4 clips is bigger than one store object (3840 B), so a song takes two objects:
4 song slots x 2 objects (the 8 objects D.R.E.A.M.S has). Clips hold notes as events (step, note, length, velocity).
Songs from 1.0 don't load in 2 (a different song).

## Using it now (layer 1, the lane core)

- **HOME** is the lanes. **SELECT** picks one; the keys play it (DRUM: the keys play the drums). **PRESET** or **ALGO**
  changes its rhythm. K1 tempo, K2 swing, K3 the lane's level, K4 its pan.
- **SEQ**: the lane's notes. DRUM: the drum grid; CHORD: the chord slots; ARP: the arp; PAD, BASS, LEAD: their rhythm on
  MIX until layer 2 brings their own notes. **EDIT** on HOME does the same.
- **ENV**: the lane's sound (DRUM: the drum grid, its sound on the knobs). **ARP**: the lane's MIX: K1 level, K2 pan,
  K3 delay, K4 reverb, PRESET the rhythm, SELECT the next lane.
- **SEL + white keys 1-6**: mute CHORD, PAD, BASS, ARP, LEAD, DRUM. **SEL + white keys 9-14**: solo them.
  **SEL + black keys 1-4**: the scene (INTRO, VERSE, CHORUS, BREAK), on the next bar.
- **OCT- / OCT+**: the keys' octave. The keys glow in the scale and brighter on the chord playing.
- **REC** (recording) comes with layer 2. The drum kit moved to ALGO on the drum grid.

## Recording (nothing plays by itself)

A new song is empty: no drums, no notes. Each lane plays only what you record into it.

- **REC** records the lane selected on HOME. From a stop it counts in one bar (a click a beat), then records; while
  playing it starts at once. Notes land on the nearest 16th. **REC** again stops recording (the song keeps playing);
  REC again adds to what is there (overdub). **SEL + REC** undoes the last recording.
- Each melodic lane has a clip in each scene: a loop of 1, 2, 4 or 8 bars. **SEQ** (or EDIT on HOME) opens its **NOTES**
  page: the clip as a piano roll with the playhead; **K1** its length in bars; **EDIT twice** clears it; SELECT moves
  to the next lane. On the ARP lane K2 is the arp's mode and K3 its rate.
- The **CHORD** lane: a key plays the chord of the song's key on that note (I, ii, iii, IV, V, vi, vii, as sevenths;
  four notes at most). Recording keeps the key, and plays its chord back.
- The **ARP** lane: stopped, a key plays a note; playing, the arp walks the keys you hold. Recording keeps the keys
  held, and the arp walks them on playback.
- The **DRUM** lane: recording puts each hit into the grid at the nearest step (the grid is a bar); the grid's PRESET
  still loads a groove to start from.
- Scenes (SEL + black keys 1-4) each have their own clips and drums; songs keep it all (version 5: older songs don't
  open).

## Shaping a sound (deep engines)

Every melodic lane (CHORD, PAD, BASS, ARP, LEAD) plays one of two engines, and keeps a patch for each, so you can flip
between them without losing either.

- **ENV** on a lane opens its SOUND page. **ALGO** flips the engine: **ANALOG** or **FM**. **PRESET** loads a starting
  sound for that engine (with edits made, turning PRESET back once reloads the preset as it was). An edited sound shows
  a `*` after its name.
- **SELECT** turns through the pages; **EDIT** goes to the next page, **SEL + EDIT** the one before. **K1-K4** are the
  four controls on the page. The scope shows the lane's sound, the ridge its amp envelope.
- **ANALOG** (10 pages, 40 controls): OSC 1 (wave, octave, width, PWM), OSC 2 (wave, semitones, fine, sync), MIX (osc 1,
  osc 2, sub, noise), FILTER (cutoff, resonance, LP24 / LP12 / BP / HP, drive), FILTER ENV (ADSR), MOD (env amount,
  key tracking, velocity, LFO fade-in), AMP (ADSR), LFO (rate, shape, to pitch / PWM / filter / amp, depth), VOICE (poly /
  mono / legato, glide, unison 1-4, spread), COLOUR (chorus I / II / I+II, drift, vintage, level).
- **FM** (7 pages, 28 controls): ALGO (algorithm 1-8, feedback, brightness, level), OP 1-4 (ratio, level, decay,
  sustain), ENV (attack, release, velocity, vibrato), VOICE (detune, spread, poly / mono / legato, glide).
- Mono and legato remember the keys held: let the top one go and it goes back to the one under it.
- Each song keeps every lane's engine and both its patches. Songs from 1.x don't open in 2.0.

## Build order (each layer tested on the FM-1)

1. **Lane core** (done): the six lanes, HOME as the lanes, the CHORD lane's sound, MIX, mute / solo, the sounds carried over.
2. **Writing notes**: live recording (quantise), the piano roll and drum grid, note length / velocity, undo.
3. **CHORD lane**: chords with length, push and rhythm; its stab sound.
4. **Sound lab per lane**: two deep engines (ANALOG, FM) on every melodic lane (done); a preset library you save to; dreamwave presets judged by ear (before / after clips); deeper drums.
5. **Song**: 4 clips a lane, scenes, the chain, saving.
6. **PERFORM, polish, 2.0 release.**
