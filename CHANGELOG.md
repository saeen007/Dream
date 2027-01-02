# Changelog

## 2.0-dev (branch v2-lanes): the lanes
- A clearer mix: every melodic lane has a low cut (MIX page, PRESET: CHORD 180 Hz, PAD 250, BASS 30, ARP 300, LEAD 220 to start), the reverb keeps the low end dry (its input cut at ~300 Hz), the reverb sends start lower (PAD 40, CHORD 35, drums 15, bass 0). Songs version 7.
- Every melodic lane has 16 presets of its own: PAD (JUNO PAD, DREAM STRINGS, GLASS PAD, WARM SAW PAD, OBERHEIM PAD, NIGHT CHOIR, SLOW SWEEP, AIR PAD, CHILL WASH, VANGELIS PAD, PWM STRINGS, FIFTHS PAD, DARK PAD, SUNRISE PAD, FM PAD, CRYSTAL PAD), BASS (MOOG BASS, PULSE 8THS, SUB BASS, NEON SAW, OUTRUN BASS, SYNTHWAVE PICK, OCTAVE BASS, REESE BASS, ACID BASS, SQUARE BASS, FUNK BASS, DEEP SINE, SOFT PLUCK BASS, STEALTH BASS, DX BASS, FM SLAP BASS), ARP (ARP PLUCK, CRYSTAL ARP, GLASS EP, KALIMBA, MARIMBA, FM PLUCK, BELLS, SAW PLUCK, SQUARE BLIP, DIGITAL HARP, PWM SEQ, OCT PLUCK, ECHO DROP, RESO BLIP, CHILL KEYS, POLY STAB), LEAD (NEON SAW, PWM LEAD, SOFT WHISTLE, SYNC LEAD, VOX SAX, SQUARE LEAD, GLIDE SAW, FLUTE LEAD, BRASS LEAD, HOLLOW LEAD, SCREAMER, SOFT SINE LEAD, DETUNED LEAD, PAN FLUTE, CHIME LEAD, FM LEAD); levels matched within a lane; BASS, ARP and LEAD sit louder in the mix. Clips up to 8 bars (songs version 6).
- The CHORD lane's own 16 presets, either engine (PRESET moves through them and switches the engine): DX RHODES, MIAMI POLY, JUNO CHORDS, OB BRASS, GLASS EP, PROPHET SOFT, CS80 SWELL, STRING MACHINE, TAPE KEYS, SUNSET STAB, VHS ORGAN, HALO POLY, SYNTH PIANO, FM BRASS, BELL KEYS, FM PAD; levels matched (peaks within 1 dB). FM is 4.4 dB louder on every lane.
- D.R.E.A.M.S: the new name (the startup logo, the screen, USB).
- Nothing plays by itself: a new song is empty, and each lane plays the clip you record into it (1, 2 or 4 bars a scene). REC records the selected lane quantised to 16ths (a bar's count-in from a stop), overdubs, SEL + REC undoes; NOTES (SEQ) shows the clip as a piano roll, K1 its bars, EDIT twice clears it. The CHORD lane plays a key's chord in the song's key; the ARP walks the keys held (live or recorded); the drums record into their grid. The PAD and BASS following the chords, the CHORD stabs, the LEAD's hook and the default groove are gone.
- The FM-1's CPU: the synth voices' inner loops in an -O2 unit (dsp/vdsp.c), about 270 us a voice either engine; each lane's voices capped (CHORD 4, PAD 4, BASS 2, ARP 3, LEAD 2); the keys read between a frame's strips (no lag); the SYSTEM page's BENCH times a voice of each engine and the FPU's operations.
- Layer 1, the lane core: six lanes (CHORD, PAD, BASS, ARP, LEAD, DRUM). HOME is the lanes: a row each, its rhythm and its bar with the playhead, mute and solo. SELECT picks a lane; the keys play it; SEQ / ENV / ARP open its NOTES / SOUND / MIX.
- The CHORD lane has its own sound: FM stabs and comping (DX RHODES, GLASS EP, SOFT BRASS...) in a rhythm (HOLD, HALVES, QUARTERS, OFFBEATS, SYNCOPATED, PUSHES), four notes at most, its own sends.
- MIX: each lane's level, pan, delay and reverb sends, and rhythm (PRESET). Pans are new.
- Solo (SEL + white keys 9-14); mutes on SEL + white keys 1-6, in lane order; scenes on SEL + black keys 1-4.
- OCT- / OCT+: the keys' octave. The keyboard lights the scale and the chord playing for every melodic lane.
- DREAM (the generator) is gone; REC is kept for recording (layer 2).
- Sound lab 1: the pad band-limited, drifting and stereo; the reverb at the full rate with eight lines, diffusion and movement.
- Deep engines: every melodic lane picks ANALOG (two oscillators with sync and PWM, sub, noise, a 4-mode filter with drive and its own envelope, an LFO, poly / mono / legato with glide, unison, chorus, drift; 40 controls) or FM (4 operators, 8 algorithms, feedback; 28 controls), and keeps a patch for each. 16 ANALOG presets (JUNO PAD, DREAM STRINGS, MOOG BASS, NEON SAW, VOX SAX, BRASS STAB, CRYSTAL ARP...) and 10 FM ones.
- The SOUND page works the same on every lane: ALGO the engine, PRESET a start, SELECT / EDIT the pages, K1-K4 the controls.
- Mono and legato go back to the key still held when you let the top one go.
- Songs are version 4 (every lane's engine and patches). Songs from 1.x don't open.

## 1.0.1
- A new firmware identity: `FM-1_586243…` (1.0 was `FM-1_37326…`, which another firmware uses too). Nothing changes on the FM-1; installing 1.0.1 over 1.0 works as any update.
- Fixed: DREAM could roll an empty drum pattern (about one roll in four in the DREAM mood), and NIGHT picked the wrong grooves; 1.0's new grooves had shifted the list DREAM picks from. The grooves now go by name, and a test rolls each mood 100 times.

## 1.0 - tested on FM-1 units with both flash chips, from stock V15 and from another firmware
- More to start from: 4 new grooves (MIDNIGHT, CITY LIGHTS, TAPE LOOP, STARFALL) and 4 new progressions (MOONLIGHT, HEARTBEAT with the borrowed iv, NIGHTCALL, AFTERGLOW); DREAM uses them, and rolls two new progression shapes (I IV iv I, ii V I vi).
- Play it in your browser: https://saeen007.github.io/Dream/play/ (fm1-base's emulator, in D.R.E.A.M's colours).
- A one-page cheat sheet (web and A4 PDF), a quick start in the manual, the manual brought up to date.
- `fmhub.json` for The Firmware Hub; `sync.sh release X.Y` builds the release package, publishes the GitHub release and switches GitHub Pages on.
- fm1.toml: the screenshot's path fixed (a release build refused it); the description brought up to date.

## 0.9 (layer 8: LEAD)
- LEAD: a monophonic analog-style lead (one voice, glide when played legato, a vibrato that fades in): NEON SAW, PWM SQUARE, SOFT WHISTLE, SYNC LEAD, VOX SAX, OCT PLUCK; TONE, RESO, ENV, GLIDE, VIB, DETUNE, ATTACK, LEVEL (ENV, SELECT to LEAD). Its own sends (FX: SENDS 3).
- It takes the KEYS' place as a part (the light, the mute: SEL + white key 4). The keys' FM sound is the arp's; the arp mutes on its own key.
- On HOME the keys play the lead, and the keyboard lights show what fits: the scale glowing, the chord playing brighter, the keys played lit.
- The hook: DREAM writes the lead a four-bar melody (phrase, answer, phrase, ending), its own version for each scene (verse thinner, chorus whole, break an echo); on the beats its notes follow the chord playing, so it fits after a chord, key or chord-key change. EDIT on DREAM: a new hook only. A seventh lock: LEAD. A new song has a hook too.
- When you play, the hook steps aside; a bar after you stop, it comes back.
- Songs are now version 2; version-1 songs still load (they get the lead's defaults and a hook from their chords).
- FX: KEY D / KEY R are now ARP D / ARP R.

## 0.8 (layer 7: PERFORM)
- PERFORM (the LFO button): a page for playing live, with the scenes, the mutes, four big neon knobs, seven chord keys and six tricks.
- Macros: FILTER (a low-pass to the left, a high-pass to the right, on the whole mix; it catches at the middle, which is off), NIGHT, PUMP (the pad, bass and keys duck on every kick) and RISE (white noise swept upward into the reverb).
- Chord keys: the seven white keys play the key's seven chords (I to vii) instead of the chord track while held; the pad, bass and arp follow. Stopped, they play the pad.
- Tricks on the black keys: FILL (a snare and tom roll while held), LOOP (the drums repeat the beat they were in), TAPE (the mix slows to a stop like a tape machine, and comes back when let go), RISE (a riser that builds over 3 s while held), KEY- / KEY+ (the song a semitone down or up, at the next bar).
- SEL held on PERFORM works as on HOME: mutes and scenes.

## 0.7 (layer 6: songs, scenes, DREAM)
- Songs: everything you hear, with four scenes (A INTRO, B VERSE, C CHORUS, D BREAK). Eight song slots in the flash (SAVE: save; hold SAVE: SONGS; EDIT there: load; REC there: new); the last one comes back at power-on. Saving no longer silences the sound (the erase runs in 1 ms slices).
- Scenes: OCT- / OCT+, or SEL + white keys 6-9 on HOME; while playing they change on the next bar. Each scene has its drums, chords, bass and pad patterns, arp mode and mutes.
- Mutes: SEL + white keys 1-5 on HOME (DRUMS, BASS, PAD, KEYS, ARP); muted parts stop playing new notes and ring out.
- DREAM (REC): rolls key and tempo, chords (12 progression shapes, coloured by BRIGHT), drums (a groove, varied by BUSY), bass, pad and keys/arp; locks per part; MOOD (NIGHT, DREAM, SUNNY, DRIVE), BUSY, BRIGHT, SWING. A roll writes the four scenes as a song.
- The chords now carry a length and a push (played at their defaults, one bar and none, until they get their controls) and the scenes a chord rhythm row (for later).

## 0.6 (layer 5: the interface)
- Every page's title in the logo's chrome lettering (Audiowide), with a neon glow.
- CRT scanlines, and a glitch when you change pages.
- HOME: a light for each part (DRM BAS PAD KEY ARP) that flashes as it plays; the astronaut's visor glints at every chord change.
- SYSTEM (GLO): CPU, dropouts, cores, voices, flash and boots, and two saved settings: scanlines and frame rate (30 / 20 / 15).
- The version on the intro.

## 0.5 (layer 4: keys and arp)
- KEYS: a four-operator FM engine, six voices, eight sounds (DX RHODES, GLASS EP, BELLS, MARIMBA, CRYSTAL, KALIMBA, PLUCK, SOFT BRASS); BRIGHT, DECAY, TAIL, DETUNE, VIB, ATTACK, SPREAD, LEVEL. It renders on the second core with the drums; envelopes at a control rate and fixed-point phases make it about a third cheaper than the first version.
- ARP (the ARP button): walks the chord track's notes (or the keys held on its page) UP, DOWN, UP-DN, RANDOM or as CHORD stabs, at 1/4, 1/8 or 1/16, over 1-3 octaves, with a gate; a piano roll of the last two bars.
- FX: KEYS sends to the delay and the reverb; a MASTER page with NIGHT, D>REV and WIDTH.

## 0.4 (layer 3: the FX bus) - tested on an old-chip FM-1: CPU ~30 % with everything, XRUN 0
- Tape delay: ping-pong, synced to the tempo (1/16 .. 1/2, dotted), darkened and softly saturated repeats, gliding like tape when the tempo changes.
- Reverb: a four-line feedback delay network at half rate (dark, cheap), size, damping, pre-delay.
- Tape stage on the mix: drive, wow and flutter, hiss (off by default), age (the top rolled off).
- Sends: pad, drums (each drum its own share) and bass to the delay and the reverb; the echoes into the reverb; NIGHT opens it all.
- The FX page (FX) with a neon vectorscope. The intro's chime and bell now ring through the same bus.

## 0.3 (layer 2: chords, pad and bass) - tested on an old-chip FM-1: CPU 18-22 % with every part playing
- The chord track: 4 or 8 chords, one a bar, in a key; 14 chord types; voicings led from chord to chord (CLOSE, OPEN, WIDE); eight progressions (NIGHT DRIVE, SUNSET, DREAMY, NEON, MIDNIGHT, CITY POP, FLOAT, OUTRUN). A key on the chords page sets a slot's chord.
- The pad: Juno-style (saw, pulse with PWM and a sub from one oscillator), a shared resonant filter opened at each chord, ADSR, drift, chorus I / II / I+II, and the kick's pump. Rhythms: HOLD, HALF, STABS, OFFBEAT.
- The bass: saw, square and a sine sub, glide, its own filter envelope, drive; patterns 8THS, OFFBEAT, OCTAVES, ROOTS, 16THS, SYNC.
- New pages: CHORDS (SEQ twice) with the voicing on a keyboard, SOUND (ENV) with the wave and the envelope as a ridge. HOME shows the chords.
- The test pad is gone from the keys (it still sings the intro). The pad renders a voice at a time (about half the cost).

## 0.2 (layer 1: drums and clock) - tested on an old-chip FM-1: CPU ~20-24 % with the beat, XRUN 0
- Drums: 11 synthesised sounds in three kits (LINN, DMX, DREAM 808), with a gated-reverb snare and a shaker. Per-drum decay.
- Clock: 16 steps, sample-accurate, tempo 60-160, swing; eight grooves to start from.
- Drum grid (SEQ): white keys edit steps (SEL + key: accent), black keys play the drums.
- The planet's grid rolls with the beat and its sun pulses on the kick. GLO shows the test panel.
- Every drum has eight controls, kept per kit: TUNE, DECAY, TONE, LEVEL / SNAP, DRIVE, GATE, PAN (two pages, EDIT). Turning one while stopped plays the drum.
- A new snare: a two-tone body, a band-passed wire rattle, a lighter gated room (GATE turns it up); the body now leads.
- Two cores: the drums render on the chip's second core while the first renders the synths (one core if the second is unavailable; GLO shows which).
- HOME's knobs: tempo, swing, kit, drum level.
- Faster drums: cheap sine and soft clip, envelopes kept out of denormals (the kick went from ~15 to ~2.5 us a block).

## 0.1 (layer 0: skeleton)
- Boot intro: stars, a rising striped sun, a neon grid rolling toward you, two moons, an astronaut on a ridge, and the chrome D.R.E.A.M logo dropping in letter by letter, over an Fmaj9 pad swell with bells. Any key skips it.
- Test page: a boot counter saved to flash at every start (checks saving on both flash chips), the audio load and dropouts, and the keys playing a test pad. HOME replays the intro.
- Built on the current fm1-base (both flash chips). Fonts: Audiowide (logo) and Chakra Petch (screen), SIL OFL 1.1.
