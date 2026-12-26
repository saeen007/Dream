# D.R.E.A.M 2: lanes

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
4 song slots x 2 objects (the 8 objects D.R.E.A.M has). Clips hold notes as events (step, note, length, velocity).
Songs from 1.0 don't load in 2 (a different song).

## Build order (each layer tested on the FM-1)

1. **Lane core**: the six lanes' clips and playback (follow / own), HOME as the lanes, mute / solo, the sounds carried over.
2. **Writing notes**: live recording (quantise), the piano roll and drum grid, note length / velocity, undo.
3. **CHORD lane**: chords with length, push and rhythm; its stab sound.
4. **Sound lab per lane**: dreamwave presets for every engine, judged by ear (before / after clips) - the pad and reverb done.
5. **Song**: 4 clips a lane, scenes, the chain, saving.
6. **PERFORM, polish, 2.0 release.**
