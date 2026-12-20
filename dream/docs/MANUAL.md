# D.R.E.A.M manual (layer 0)

This build is the skeleton: it proves the firmware boots, draws, plays sound and saves on your FM-1.

## The intro
At power-on the night falls on a distant planet: stars, the sun rising over a neon grid, two moons, the astronaut, then the D.R.E.A.M logo. Press any key or button to skip it.

## The test page
| Line | What it shows |
|---|---|
| FLASH | `SAVED BOOT #n`: the start count, saved to flash at every start. Switch off and on: n must go up by one. `SAVE FAILED` means this unit's flash isn't accepted. |
| CPU | The audio load and the dropouts (XRUN) since power-on. XRUN should stay 0. |
| KEYS | The keys play a test pad. |

HOME plays the intro again.
