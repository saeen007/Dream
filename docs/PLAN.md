# D.R.E.A.M plan

## Goals
1. Get from nothing to a song idea in seconds.
2. Play it live: chords, scenes, macros, mutes and fills.
3. Sound like Downtown Binary or ALLISON: polished, wide, dreamy synthwave.
4. Run on both FM-1 units, the original flash chip and the newer one.

## Hardware limits
| Item | Limit | Effect on the design |
|---|---|---|
| CPU | JieLi AC791N, two cores | FM and part of the synth render on the second core, as AFTAB does |
| Flash | 1 MB in total | No stored pictures. The scene is drawn in code, and only the astronaut is a small sprite (about 2 KB) |
| Screen | 240×240, 16-bit colour, drawn in strips | Only moving parts redraw; gradients are dithered |
| Flash chips | Puya P25Q80 and UC25HQ80 | The current fm1-base accepts both; test every release on both units |

## Tracks
| Track | Engine | Source |
|---|---|---|
| DRUMS | Linn/DMX-style kit: kick, gated snare, clap, shaker, hats, toms | AFTAB drums + gated-reverb send |
| BASS | Mono synth with sub and glide; pulsing 8ths | AFTAB voice |
| PAD | 4–6 voices, saw + PWM + sub, shared filter, Juno chorus | AFTAB voice in poly/unison |
| KEYS | 4-op FM: DX electric piano, bells, glass plucks | AFTAB FM |
| ARP / LEAD | FM or synth, switchable | AFTAB arp |

## Shared bus
Juno chorus (I, II, I+II) · tape delay (dotted 8th default) · dark reverb (half sample rate) · sidechain from kick triggers · tape stage (saturation, wobble, hiss, low-pass). NIGHT macro opens chorus, delay and reverb together.

## Song ideas
- Chord track of 4–8 chords; every part follows it.
- DREAM: rolls key, tempo (85–105 BPM), progression, drums, bass, keys and arp, with per-part locks. Knobs: MOOD, BUSY, BRIGHT, SWING.
- Variations: mutate drums, arp or voicings alone.
- Scenes A–D (intro, verse, chorus, break).

## Live play
- Chord keys in the song's key; bass and arp follow.
- Macros: FILTER, NIGHT, PUMP, RISE.
- Mutes, fills, beat repeat, tape stop, scene switch on the next bar, key change.

## Interface
Palette: #05040D, #0B1033, #2A0E4A, #4B1670 · neon #FF2E97, #E400FF, #00F0FF, #FF8A1F, #FFE53B.
Track colours: DRUMS pink, BASS cyan, PAD magenta, KEYS orange, ARP yellow.
Screens: Home (planet scene), DREAM, Perform, Sound pages, Sequencer.
Motion: grid scrolls at tempo, sun pulses with the kick, stars twinkle, moons drift, visor glints on chord change.

## Build order
1. Port the AFTAB engines onto current fm1-base; boot on both units.
2. Sound: drums, bass, pad, shared bus, chord track.
3. Interface kit: knob, meter, scope, fonts, home scene.
4. DREAM, scenes, live controls.
5. Keys and arp, factory sounds, browser emulator page.

## Open items
- Firmware identity (`FM-1_...`), unique and different from AFTAB's `FM-1_77`.
- CPU budget per voice, measured on the device.
