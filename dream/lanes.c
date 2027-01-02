/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the lanes. Six lanes, each a part of the song with its notes, its sound and its mix: CHORD (the
 * harmony and its stabs), PAD, BASS, ARP, LEAD, DRUM. Each melodic lane plays one of two engines, ANALOG (va.c) or
 * FM (keys.c), with its own patch for each (switching keeps both), its own voices and its own chorus; the presets
 * to start from are here. This file: their names, mute bits, pans, sounds, and where each keeps its level, its sends
 * and its rhythm; applying a lane's events and rendering it. Included by app.c, after the engines and the FX. */

static const char *const LANE_NAME[NLANE] = {"CHORD", "PAD", "BASS", "ARP", "LEAD", "DRUM"};
static const uint8_t LANE_BIT[NLANE] = {M_CHD, M_PAD, M_BAS, M_ARP, M_LED, M_DRM};
static const uint8_t lane_pan_default[NLANE] = {42, 50, 50, 60, 50, 50};
static uint8_t lane_pan[NLANE] = {42, 50, 50, 60, 50, 50};   /* 0 left .. 50 middle .. 100 right */
static uint8_t lane_sel = LN_LEAD;                  /* the lane the keys and the pages are on */

/* ------------------------------------------------------------- the sounds */
enum { E_ANALOG, E_FM, NENG };
static const char *const ENG_NAME2[NENG] = {"ANALOG", "FM"};
static uint8_t lane_eng[NML];                       /* each melodic lane's engine */
static va_patch_t lane_va[NML];                     /* its ANALOG patch */
static fm_patch_t lane_fm[NML];                     /* its FM patch */
static uint8_t lane_pn[NML][NENG];                  /* each engine's patch: the preset it started from (for its name) */
static uint8_t lane_edited[NML][NENG];              /* and whether it has changed since */
#define LPN(l) lane_pn[l][lane_eng[l] % NENG]
#define LEDIT(l) lane_edited[l][lane_eng[l] % NENG]
static const uint8_t LANE_MAXV[NML] = {4, 4, 2, 3, 2};   /* the voices each lane may use (a unison note takes several): about 270 us a block each on the FM-1 */

/* the ANALOG presets. Per control page: OSC 1 (wave, octave, width, PWM), OSC 2 (wave, semi, fine, sync), MIX (osc 1,
 * osc 2, sub, noise), FILTER (cutoff, reso, type, drive), FILTER ENV (ADSR), MOD (env, key, velo, LFO fade-in), AMP
 * (ADSR), LFO (rate, shape, to, depth), VOICE (mode, glide, unison, spread), COLOUR (chorus, drift, vintage, level).
 * Waves: 0 saw 1 pulse 2 tri 3 sine 4 noise; octave 2 = as played; semi 24 = unison; fine 50 = in tune; types: 0 LP24
 * 1 LP12 2 BP 3 HP; LFO to: 0 pitch 1 PWM 2 filter 3 amp; modes: 0 poly 1 mono 2 legato; unison: 0..3 = 1..4 voices */
#define NVAPS 16
static const struct { const char *name; va_patch_t p; } VAPS[NVAPS] = {
    {"JUNO PAD",      {{1, 2, 10, 55,  0, 24, 56, 0,  70, 55, 35, 0,  46, 15, 0, 10,  70, 75, 60, 80,  62, 40, 10, 60,  70, 70, 85, 82,  40, 1, 0, 0,   0, 0, 0, 30,  2, 35, 25, 70}}},
    {"DREAM STRINGS", {{0, 2, 0, 0,    0, 24, 58, 0,  80, 80, 0, 3,   52, 10, 1, 0,   80, 80, 70, 85,  56, 30, 0, 50,   80, 75, 90, 85,  35, 0, 0, 0,   0, 0, 1, 45,  3, 45, 30, 65}}},
    {"GLASS PAD",     {{2, 3, 0, 0,    3, 36, 52, 0,  70, 40, 0, 10,  70, 20, 0, 0,   60, 80, 50, 80,  55, 50, 0, 50,   75, 80, 85, 85,  45, 0, 2, 25,  0, 0, 1, 40,  1, 30, 20, 65}}},
    {"MOOG BASS",     {{0, 2, 20, 0,   1, 24, 48, 0,  80, 45, 60, 0,  28, 50, 0, 35,  0, 40, 15, 25,   82, 45, 40, 0,   0, 45, 75, 15,   50, 0, 0, 0,   1, 0, 0, 0,   0, 15, 25, 80}}},
    {"PULSE 8THS",    {{1, 2, 40, 0,   0, 24, 52, 0,  60, 60, 40, 0,  32, 35, 1, 20,  0, 38, 10, 20,   78, 40, 50, 0,   0, 40, 60, 12,   50, 0, 0, 0,   1, 0, 0, 0,   0, 10, 20, 80}}},
    {"SUB BASS",      {{3, 2, 0, 0,    2, 24, 50, 0,  90, 30, 40, 0,  40, 0, 1, 15,   0, 40, 40, 30,   55, 0, 0, 0,     2, 60, 85, 20,   50, 0, 0, 0,   2, 25, 0, 0,  0, 5, 10, 85}}},
    {"NEON SAW",      {{0, 2, 0, 0,    0, 24, 57, 0,  80, 70, 20, 0,  55, 25, 0, 25,  2, 60, 70, 40,   66, 40, 30, 15,  3, 60, 75, 45,   78, 0, 0, 8,   2, 30, 1, 40,  2, 25, 15, 75}}},
    {"PWM LEAD",      {{1, 2, 30, 50,  1, 36, 50, 0,  80, 25, 0, 0,   60, 20, 1, 10,  2, 55, 60, 40,   60, 40, 20, 15,  3, 55, 85, 40,   78, 0, 0, 8,   2, 25, 0, 0,  1, 20, 10, 72}}},
    {"SOFT WHISTLE",  {{2, 3, 0, 0,    3, 24, 50, 0,  70, 50, 0, 12,  75, 0, 1, 0,    40, 50, 40, 50,  50, 0, 0, 20,    60, 50, 90, 55,  78, 0, 0, 10,  2, 20, 0, 0,  0, 15, 10, 75}}},
    {"SYNC LEAD",     {{0, 2, 0, 0,    0, 43, 50, 1,  20, 90, 0, 0,   70, 30, 0, 40,  0, 55, 50, 30,   60, 40, 30, 15,  2, 50, 80, 30,   78, 0, 0, 8,   2, 20, 0, 0,  0, 10, 30, 70}}},
    {"VOX SAX",       {{1, 2, 70, 10,  0, 24, 52, 0,  70, 40, 0, 18,  52, 45, 2, 45,  35, 50, 60, 35,  62, 30, 60, 15,  40, 50, 85, 35,  76, 0, 0, 12,  2, 20, 0, 0,  0, 25, 30, 75}}},
    {"OCT PLUCK",     {{0, 2, 0, 0,    0, 36, 51, 0,  80, 55, 0, 0,   30, 30, 0, 10,  0, 48, 0, 40,    85, 40, 40, 0,   0, 55, 0, 45,    50, 0, 0, 0,   0, 0, 0, 0,   1, 10, 10, 75}}},
    {"POLY STAB",     {{0, 2, 0, 0,    0, 24, 56, 0,  75, 70, 15, 0,  40, 25, 0, 15,  0, 50, 20, 40,   75, 40, 40, 0,   2, 50, 40, 40,   50, 0, 0, 0,   0, 0, 0, 0,   1, 25, 20, 70}}},
    {"BRASS STAB",    {{0, 2, 0, 0,    0, 24, 54, 0,  80, 70, 0, 0,   38, 15, 0, 20,  30, 55, 50, 40,  72, 40, 50, 0,   20, 50, 80, 40,  78, 0, 0, 10,  0, 0, 0, 0,   1, 20, 15, 70}}},
    {"ARP PLUCK",     {{1, 2, 40, 0,   0, 36, 50, 0,  70, 30, 0, 0,   40, 35, 0, 0,   0, 45, 0, 30,    78, 50, 40, 0,   0, 50, 0, 45,    50, 0, 0, 0,   0, 0, 0, 0,   2, 10, 10, 70}}},
    {"CRYSTAL ARP",   {{3, 3, 0, 0,    2, 43, 50, 0,  70, 40, 0, 0,   80, 0, 1, 0,    0, 50, 30, 50,   50, 0, 0, 0,     0, 55, 20, 60,   50, 0, 0, 0,   0, 0, 0, 0,   2, 10, 10, 70}}},
};
/* each lane's low cut, so the lanes don't pile up below (0 off; 1..100: 20 Hz to 640 Hz); and its filter's state */
static uint8_t lane_lcut[NML] = {63, 73, 12, 78, 69};
static const uint8_t LCUT0[NML] = {63, 73, 12, 78, 69};   /* CHORD 180 Hz, PAD 250, BASS 30, ARP 300, LEAD 220 */
static float lane_hp[NML][4];
static float lcut_hz(int v) { return 20.0f * vd_exp2((float)v * 0.05f); }

/* a lane's own presets (made for it, either engine: ANALOG's 40 controls, FM's first 28); lanes without their own
 * list still use the two engines' lists above */
typedef struct { const char *name; uint8_t eng; uint8_t p[NVP]; } lpreset_t;
#define NCHDP 16
static const lpreset_t CHDP[NCHDP] = {   /* CHORD: keys, polys, brass and strings for four-note sevenths (no unison: 4 voices) */
    /*                       OSC 1          OSC 2          MIX            FILTER         FILTER ENV     MOD            AMP            LFO            VOICE         COLOUR */
    {"DX RHODES",     E_FM,     {3, 0, 50, 83,  2, 100, 82, 0,  2, 42, 76, 0,  2, 70, 79, 0,  18, 16, 59, 0,  0, 64, 40, 15,  30, 50, 0, 0}},
    {"MIAMI POLY",    E_ANALOG, {0, 2, 0, 0,    0, 24, 57, 0,   75, 70, 10, 0, 52, 20, 0, 15, 0, 72, 45, 65,  62, 45, 30, 0,  2, 72, 85, 65,  45, 0, 2, 6,   0, 0, 0, 0,   2, 35, 20, 64}},
    {"JUNO CHORDS",   E_ANALOG, {1, 2, 25, 45,  1, 24, 50, 0,   85, 0, 35, 2,  50, 15, 0, 5,  0, 70, 50, 60,  60, 40, 20, 0,  5, 72, 90, 70,  50, 0, 2, 0,   0, 0, 0, 0,   1, 25, 20, 50}},
    {"OB BRASS",      E_ANALOG, {0, 2, 0, 0,    0, 24, 56, 0,   80, 75, 0, 0,  42, 15, 0, 20, 50, 70, 60, 60, 68, 40, 50, 60, 45, 65, 85, 60, 78, 0, 0, 5,   0, 0, 0, 0,   0, 30, 15, 64}},
    {"GLASS EP",      E_FM,     {3, 0, 50, 78,  2, 100, 84, 10, 8, 22, 74, 0,  5, 45, 81, 0,  12, 12, 65, 0,  0, 67, 40, 15,  30, 50, 0, 0}},
    {"PROPHET SOFT",  E_ANALOG, {0, 2, 0, 0,    1, 24, 53, 0,   70, 60, 20, 0, 50, 20, 1, 0,  55, 75, 60, 70, 58, 45, 25, 0, 55, 72, 85, 72, 40, 0, 2, 10,  0, 0, 0, 0,   2, 30, 25, 50}},
    {"CS80 SWELL",    E_ANALOG, {0, 2, 0, 0,    0, 24, 58, 0,   75, 75, 0, 0,  45, 25, 0, 10, 75, 80, 70, 80, 64, 40, 40, 70, 75, 80, 90, 82, 76, 0, 0, 8,   0, 0, 0, 0,   2, 40, 25, 62}},
    {"STRING MACHINE",E_ANALOG, {0, 2, 0, 0,    0, 36, 52, 0,   75, 55, 0, 3,  60, 5, 1, 0,   0, 60, 100, 80, 50, 40, 0, 0,  62, 70, 95, 78, 40, 0, 2, 0,   0, 0, 0, 0,   3, 40, 30, 60}},
    {"TAPE KEYS",     E_ANALOG, {2, 2, 0, 0,    3, 36, 50, 0,   80, 35, 0, 6,  55, 10, 1, 0,  0, 75, 20, 60,  60, 55, 40, 0,  2, 80, 30, 65,  20, 0, 0, 6,   0, 0, 0, 0,   1, 70, 80, 79}},
    {"SUNSET STAB",   E_ANALOG, {0, 2, 0, 0,    0, 24, 56, 0,   80, 70, 0, 0,  38, 25, 0, 25, 0, 55, 10, 55,  72, 40, 50, 0,  0, 58, 0, 55,   50, 0, 0, 0,   0, 0, 0, 0,   2, 20, 15, 99}},
    {"VHS ORGAN",     E_ANALOG, {1, 2, 0, 0,    1, 36, 51, 0,   75, 45, 30, 0, 60, 5, 1, 0,   0, 50, 100, 40, 50, 20, 0, 0,  20, 50, 100, 45, 35, 0, 0, 8,  0, 0, 0, 0,   1, 60, 60, 45}},
    {"HALO POLY",     E_ANALOG, {2, 2, 0, 0,    3, 43, 50, 0,   80, 40, 0, 0,  75, 10, 1, 0,  0, 60, 60, 70,  52, 40, 20, 0,  30, 75, 80, 80, 45, 0, 2, 5,   0, 0, 0, 0,   2, 30, 20, 66}},
    {"SYNTH PIANO",   E_ANALOG, {0, 2, 0, 0,    1, 24, 53, 0,   75, 50, 20, 0, 35, 20, 0, 10, 0, 78, 15, 55,  75, 60, 50, 0,  0, 82, 15, 60,  50, 0, 0, 0,   0, 0, 0, 0,   1, 25, 20, 76}},
    {"FM BRASS",      E_FM,     {1, 33, 50, 64, 2, 100, 75, 80, 2, 55, 73, 60, 5, 20, 73, 50, 2, 25, 73, 50, 49, 64, 40, 15, 30, 50, 0, 0}},
    {"BELL KEYS",     E_FM,     {2, 0, 45, 59,  2, 100, 86, 0,  8, 50, 80, 0,  5, 55, 82, 0,  14, 20, 72, 0,  0, 70, 40, 10,  35, 50, 0, 0}},
    {"FM PAD",        E_FM,     {4, 17, 50, 52, 2, 90, 83, 80,  5, 50, 83, 70, 0, 60, 83, 80, 2, 30, 87, 60,  75, 77, 40, 15,  30, 50, 0, 0}},
};
/* the other lanes' own presets (generated by tools/presets.py; levels matched by tools/balance.py: peaks within about 1 dB) */
/* PAD: four voices, no unison; BASS and LEAD: mono or legato, unison up to 2; ARP: three voices, plucks and keys */
static const lpreset_t PADP[16] = {
    {"JUNO PAD", E_ANALOG, {1, 2, 10, 55, 0, 24, 56, 0, 70, 55, 35, 0, 46, 15, 0, 10, 70, 75, 60, 80, 62, 40, 10, 60, 70, 70, 85, 82, 40, 1, 0, 0, 0, 0, 0, 30, 2, 35, 25, 65}},
    {"DREAM STRINGS", E_ANALOG, {0, 2, 0, 0, 0, 24, 58, 0, 80, 80, 0, 3, 52, 10, 1, 0, 80, 80, 70, 85, 56, 30, 0, 50, 80, 75, 90, 85, 35, 0, 0, 0, 0, 0, 0, 45, 3, 45, 30, 55}},
    {"GLASS PAD", E_ANALOG, {2, 3, 0, 0, 3, 36, 52, 0, 70, 40, 0, 10, 70, 20, 0, 0, 60, 80, 50, 80, 55, 50, 0, 50, 75, 80, 85, 85, 45, 0, 2, 25, 0, 0, 0, 40, 1, 30, 20, 64}},
    {"WARM SAW PAD", E_ANALOG, {0, 2, 0, 0, 0, 24, 57, 0, 75, 75, 0, 0, 42, 15, 0, 5, 70, 80, 60, 85, 58, 40, 10, 70, 75, 80, 90, 85, 30, 0, 2, 6, 0, 0, 0, 0, 2, 40, 20, 92}},
    {"OBERHEIM PAD", E_ANALOG, {0, 2, 0, 0, 1, 24, 55, 0, 75, 65, 0, 0, 48, 25, 0, 10, 80, 80, 70, 85, 60, 40, 10, 60, 72, 75, 90, 82, 40, 1, 1, 30, 0, 0, 0, 0, 0, 30, 20, 61}},
    {"NIGHT CHOIR", E_ANALOG, {1, 2, 60, 20, 0, 24, 53, 0, 70, 50, 0, 8, 55, 55, 2, 0, 75, 80, 70, 80, 55, 30, 0, 50, 80, 80, 90, 85, 76, 0, 0, 4, 0, 0, 0, 0, 3, 35, 20, 97}},
    {"SLOW SWEEP", E_ANALOG, {0, 2, 0, 0, 0, 24, 58, 0, 80, 80, 0, 0, 30, 45, 0, 10, 90, 90, 80, 90, 75, 30, 0, 0, 80, 80, 95, 88, 15, 1, 2, 20, 0, 0, 0, 0, 2, 35, 25, 67}},
    {"AIR PAD", E_ANALOG, {2, 2, 0, 0, 3, 36, 50, 0, 60, 40, 0, 35, 70, 20, 1, 0, 0, 60, 100, 80, 50, 40, 0, 0, 82, 80, 95, 88, 30, 0, 2, 10, 0, 0, 0, 0, 2, 30, 25, 80}},
    {"CHILL WASH", E_ANALOG, {1, 2, 10, 40, 2, 36, 50, 0, 70, 45, 25, 6, 45, 10, 1, 0, 0, 60, 100, 80, 50, 40, 0, 0, 78, 80, 95, 85, 18, 0, 0, 8, 0, 0, 0, 0, 1, 75, 80, 52}},
    {"VANGELIS PAD", E_ANALOG, {0, 2, 0, 0, 0, 24, 58, 0, 75, 75, 0, 0, 40, 30, 0, 10, 85, 85, 70, 85, 66, 40, 40, 80, 80, 80, 90, 88, 76, 0, 0, 10, 0, 0, 0, 0, 2, 40, 25, 65}},
    {"PWM STRINGS", E_ANALOG, {1, 2, 20, 70, 1, 24, 54, 0, 75, 70, 0, 2, 58, 10, 1, 0, 0, 60, 100, 80, 50, 40, 0, 0, 70, 75, 95, 82, 40, 0, 1, 0, 0, 0, 0, 0, 3, 35, 25, 29}},
    {"FIFTHS PAD", E_ANALOG, {0, 2, 0, 0, 0, 31, 51, 0, 75, 55, 0, 0, 45, 15, 0, 5, 70, 80, 60, 85, 58, 40, 10, 0, 75, 80, 90, 85, 30, 0, 2, 5, 0, 0, 0, 0, 2, 35, 20, 83}},
    {"DARK PAD", E_ANALOG, {0, 2, 0, 0, 1, 12, 52, 0, 80, 55, 40, 0, 32, 20, 0, 15, 80, 80, 60, 85, 56, 30, 0, 0, 80, 80, 90, 85, 25, 0, 2, 8, 0, 0, 0, 0, 2, 35, 20, 86}},
    {"SUNRISE PAD", E_ANALOG, {2, 2, 0, 0, 3, 43, 50, 0, 80, 40, 0, 3, 70, 10, 1, 0, 0, 60, 100, 80, 50, 40, 0, 0, 80, 80, 95, 88, 40, 0, 2, 5, 0, 0, 0, 0, 3, 30, 20, 63}},
    {"FM PAD", E_FM, {4, 17, 50, 68, 2, 90, 83, 80, 5, 50, 83, 70, 0, 60, 83, 80, 2, 30, 87, 60, 75, 77, 40, 15, 30, 50, 0, 0}},
    {"CRYSTAL PAD", E_FM, {4, 0, 50, 100, 2, 90, 84, 0, 12, 30, 79, 0, 5, 55, 83, 0, 7, 30, 79, 0, 69, 81, 40, 15, 30, 50, 0, 0}},
};
static const lpreset_t BASP[16] = {
    {"MOOG BASS", E_ANALOG, {0, 2, 20, 0, 1, 24, 48, 0, 80, 45, 60, 0, 28, 50, 0, 35, 0, 40, 15, 25, 82, 45, 40, 0, 0, 45, 75, 15, 50, 0, 0, 0, 1, 0, 0, 0, 0, 15, 25, 74}},
    {"PULSE 8THS", E_ANALOG, {1, 2, 40, 0, 0, 24, 52, 0, 60, 60, 40, 0, 32, 35, 1, 20, 0, 38, 10, 20, 78, 40, 50, 0, 0, 40, 60, 12, 50, 0, 0, 0, 1, 0, 0, 0, 0, 10, 20, 88}},
    {"SUB BASS", E_ANALOG, {3, 2, 0, 0, 2, 24, 50, 0, 90, 30, 40, 0, 40, 0, 1, 15, 0, 40, 40, 30, 55, 0, 0, 0, 2, 60, 85, 20, 50, 0, 0, 0, 2, 25, 0, 0, 0, 5, 10, 82}},
    {"NEON SAW", E_ANALOG, {0, 2, 0, 0, 0, 24, 57, 0, 80, 70, 20, 0, 55, 25, 0, 25, 2, 60, 70, 40, 66, 40, 30, 15, 3, 60, 75, 45, 78, 0, 0, 8, 2, 30, 1, 40, 2, 25, 15, 49}},
    {"OUTRUN BASS", E_ANALOG, {0, 2, 0, 0, 0, 24, 56, 0, 80, 60, 30, 0, 36, 35, 0, 35, 0, 42, 5, 20, 82, 45, 50, 0, 0, 42, 40, 12, 50, 0, 0, 0, 1, 0, 1, 30, 0, 15, 15, 53}},
    {"SYNTHWAVE PICK", E_ANALOG, {0, 2, 0, 0, 0, 24, 53, 0, 80, 50, 40, 0, 30, 30, 0, 30, 0, 45, 0, 25, 80, 45, 40, 0, 0, 50, 60, 15, 50, 0, 0, 0, 1, 0, 0, 0, 0, 10, 15, 91}},
    {"OCTAVE BASS", E_ANALOG, {0, 2, 0, 0, 0, 36, 50, 0, 80, 50, 30, 0, 34, 25, 0, 25, 0, 48, 10, 25, 78, 40, 40, 0, 0, 50, 70, 15, 50, 0, 0, 0, 1, 0, 0, 0, 0, 10, 15, 91}},
    {"REESE BASS", E_ANALOG, {0, 2, 0, 0, 0, 24, 62, 0, 80, 80, 30, 0, 38, 15, 0, 30, 0, 60, 50, 40, 60, 40, 20, 0, 2, 50, 90, 20, 20, 0, 2, 5, 1, 0, 1, 40, 0, 20, 20, 51}},
    {"ACID BASS", E_ANALOG, {0, 2, 0, 0, 0, 24, 50, 0, 90, 0, 0, 0, 28, 80, 0, 40, 0, 45, 0, 20, 78, 40, 60, 0, 0, 50, 80, 15, 50, 0, 0, 0, 2, 25, 0, 0, 0, 5, 10, 35}},
    {"SQUARE BASS", E_ANALOG, {1, 2, 0, 0, 1, 12, 50, 0, 70, 40, 50, 0, 40, 20, 0, 15, 0, 50, 30, 25, 70, 40, 30, 0, 0, 50, 80, 15, 50, 0, 0, 0, 1, 0, 0, 0, 0, 10, 15, 83}},
    {"FUNK BASS", E_ANALOG, {1, 2, 55, 0, 0, 24, 50, 0, 80, 30, 40, 0, 32, 40, 1, 25, 0, 40, 0, 20, 80, 40, 70, 0, 0, 45, 50, 15, 50, 0, 0, 0, 1, 0, 0, 0, 0, 10, 15, 84}},
    {"DEEP SINE", E_ANALOG, {3, 2, 0, 0, 2, 24, 50, 0, 90, 20, 30, 0, 60, 0, 1, 30, 0, 50, 50, 30, 50, 0, 0, 0, 0, 75, 60, 35, 50, 0, 0, 0, 2, 35, 0, 0, 0, 5, 5, 97}},
    {"SOFT PLUCK BASS", E_ANALOG, {2, 2, 0, 0, 0, 24, 50, 0, 70, 40, 40, 0, 30, 20, 0, 10, 0, 55, 10, 40, 72, 40, 40, 0, 0, 60, 20, 35, 50, 0, 0, 0, 1, 0, 0, 0, 0, 10, 20, 80}},
    {"STEALTH BASS", E_ANALOG, {0, 1, 0, 0, 3, 24, 50, 0, 60, 0, 70, 0, 25, 10, 0, 20, 0, 60, 40, 30, 60, 30, 20, 0, 0, 55, 80, 20, 50, 0, 0, 0, 1, 10, 0, 0, 0, 10, 15, 92}},
    {"DX BASS", E_FM, {3, 50, 50, 100, 0, 100, 69, 40, 0, 70, 62, 10, 2, 50, 65, 20, 2, 40, 54, 0, 0, 53, 40, 15, 30, 50, 1, 0}},
    {"FM SLAP BASS", E_FM, {3, 33, 50, 95, 0, 100, 67, 30, 2, 90, 52, 0, 2, 50, 64, 20, 7, 50, 44, 0, 0, 50, 40, 15, 30, 50, 1, 0}},
};
static const lpreset_t ARPP[16] = {
    {"ARP PLUCK", E_ANALOG, {1, 2, 40, 0, 0, 36, 50, 0, 70, 30, 0, 0, 40, 35, 0, 0, 0, 45, 0, 30, 78, 50, 40, 0, 0, 50, 0, 45, 50, 0, 0, 0, 0, 0, 0, 0, 2, 10, 10, 71}},
    {"CRYSTAL ARP", E_ANALOG, {3, 3, 0, 0, 2, 43, 50, 0, 70, 40, 0, 0, 80, 0, 1, 0, 0, 50, 30, 50, 50, 0, 0, 0, 0, 55, 20, 60, 50, 0, 0, 0, 0, 0, 0, 0, 2, 10, 10, 85}},
    {"GLASS EP", E_FM, {3, 0, 50, 60, 2, 100, 84, 10, 8, 22, 74, 0, 5, 45, 81, 0, 12, 12, 65, 0, 0, 67, 40, 15, 30, 50, 0, 0}},
    {"KALIMBA", E_FM, {3, 0, 50, 81, 2, 100, 74, 0, 10, 30, 52, 0, 11, 18, 64, 0, 2, 10, 58, 0, 0, 56, 40, 15, 30, 50, 0, 0}},
    {"MARIMBA", E_FM, {3, 0, 50, 78, 2, 100, 68, 0, 9, 38, 48, 0, 2, 45, 65, 0, 15, 20, 42, 0, 0, 54, 40, 15, 30, 50, 0, 0}},
    {"FM PLUCK", E_FM, {0, 42, 50, 80, 2, 100, 66, 0, 5, 55, 59, 0, 2, 35, 62, 0, 7, 30, 52, 0, 0, 54, 40, 15, 30, 50, 0, 0}},
    {"BELLS", E_FM, {2, 0, 50, 46, 2, 100, 89, 0, 8, 55, 85, 0, 5, 60, 86, 0, 14, 25, 77, 0, 0, 75, 40, 15, 30, 50, 0, 0}},
    {"SAW PLUCK", E_ANALOG, {0, 2, 0, 0, 0, 24, 56, 0, 80, 60, 0, 0, 35, 25, 0, 10, 0, 45, 0, 30, 78, 45, 40, 0, 0, 50, 0, 40, 50, 0, 0, 0, 0, 0, 0, 0, 2, 15, 10, 100}},
    {"SQUARE BLIP", E_ANALOG, {1, 2, 0, 0, 1, 36, 50, 0, 80, 30, 0, 0, 55, 20, 1, 0, 0, 40, 0, 30, 65, 30, 20, 0, 0, 40, 0, 35, 50, 0, 0, 0, 0, 0, 0, 0, 1, 10, 10, 68}},
    {"DIGITAL HARP", E_ANALOG, {2, 2, 0, 0, 3, 36, 50, 0, 80, 40, 0, 0, 60, 10, 1, 0, 0, 60, 10, 50, 60, 40, 20, 0, 0, 68, 0, 60, 50, 0, 0, 0, 0, 0, 0, 0, 2, 15, 15, 66}},
    {"PWM SEQ", E_ANALOG, {1, 2, 30, 60, 0, 24, 50, 0, 80, 0, 20, 0, 45, 30, 0, 10, 0, 45, 0, 30, 72, 40, 40, 0, 0, 48, 0, 35, 50, 0, 1, 0, 0, 0, 0, 0, 1, 10, 10, 89}},
    {"OCT PLUCK", E_ANALOG, {0, 2, 0, 0, 0, 36, 51, 0, 80, 55, 0, 0, 30, 30, 0, 10, 0, 48, 0, 40, 85, 40, 40, 0, 0, 55, 0, 45, 50, 0, 0, 0, 0, 0, 0, 0, 1, 10, 10, 89}},
    {"ECHO DROP", E_ANALOG, {3, 2, 0, 0, 2, 36, 50, 0, 80, 25, 0, 0, 70, 0, 1, 0, 0, 50, 0, 50, 50, 0, 0, 0, 0, 60, 0, 70, 50, 0, 0, 0, 0, 0, 0, 0, 0, 10, 10, 68}},
    {"RESO BLIP", E_ANALOG, {0, 2, 0, 0, 0, 24, 50, 0, 90, 0, 0, 0, 38, 70, 0, 20, 0, 40, 0, 30, 75, 45, 50, 0, 0, 45, 0, 35, 50, 0, 0, 0, 0, 0, 0, 0, 1, 10, 10, 63}},
    {"CHILL KEYS", E_ANALOG, {2, 2, 0, 0, 3, 36, 50, 0, 80, 35, 0, 6, 55, 10, 1, 0, 0, 60, 10, 50, 62, 50, 40, 0, 0, 62, 0, 55, 20, 0, 0, 6, 0, 0, 0, 0, 1, 70, 80, 89}},
    {"POLY STAB", E_ANALOG, {0, 2, 0, 0, 0, 24, 56, 0, 75, 70, 15, 0, 40, 25, 0, 15, 0, 50, 20, 40, 75, 40, 40, 0, 2, 50, 40, 40, 50, 0, 0, 0, 0, 0, 0, 0, 1, 25, 20, 80}},
};
static const lpreset_t LEDP[16] = {
    {"NEON SAW", E_ANALOG, {0, 2, 0, 0, 0, 24, 57, 0, 80, 70, 20, 0, 55, 25, 0, 25, 2, 60, 70, 40, 66, 40, 30, 15, 3, 60, 75, 45, 78, 0, 0, 8, 2, 30, 1, 40, 2, 25, 15, 49}},
    {"PWM LEAD", E_ANALOG, {1, 2, 30, 50, 1, 36, 50, 0, 80, 25, 0, 0, 60, 20, 1, 10, 2, 55, 60, 40, 60, 40, 20, 15, 3, 55, 85, 40, 78, 0, 0, 8, 2, 25, 0, 0, 1, 20, 10, 67}},
    {"SOFT WHISTLE", E_ANALOG, {2, 3, 0, 0, 3, 24, 50, 0, 100, 70, 0, 12, 75, 0, 1, 0, 40, 50, 40, 50, 50, 0, 0, 20, 60, 50, 90, 55, 78, 0, 0, 10, 2, 20, 0, 0, 0, 15, 10, 99}},
    {"SYNC LEAD", E_ANALOG, {0, 2, 0, 0, 0, 43, 50, 1, 20, 90, 0, 0, 70, 30, 0, 40, 0, 55, 50, 30, 60, 40, 30, 15, 2, 50, 80, 30, 78, 0, 0, 8, 2, 20, 0, 0, 0, 10, 30, 100}},
    {"VOX SAX", E_ANALOG, {1, 2, 70, 10, 0, 24, 52, 0, 100, 40, 0, 18, 52, 45, 2, 45, 35, 50, 60, 35, 62, 30, 60, 15, 40, 50, 85, 35, 76, 0, 0, 12, 2, 20, 0, 0, 0, 25, 30, 100}},
    {"SQUARE LEAD", E_ANALOG, {1, 2, 0, 0, 1, 36, 52, 0, 80, 30, 0, 0, 62, 15, 1, 10, 0, 55, 60, 40, 60, 40, 20, 15, 3, 55, 85, 40, 78, 0, 0, 10, 2, 20, 0, 0, 0, 15, 15, 63}},
    {"GLIDE SAW", E_ANALOG, {0, 2, 0, 0, 0, 24, 56, 0, 80, 70, 0, 0, 58, 20, 0, 20, 0, 60, 70, 40, 62, 40, 20, 15, 3, 55, 85, 45, 76, 0, 0, 8, 2, 55, 1, 30, 2, 20, 15, 53}},
    {"FLUTE LEAD", E_ANALOG, {3, 2, 0, 0, 2, 36, 50, 0, 80, 20, 0, 12, 65, 0, 1, 0, 40, 50, 60, 40, 50, 0, 0, 30, 30, 50, 90, 40, 76, 0, 0, 12, 2, 20, 0, 0, 0, 15, 10, 76}},
    {"BRASS LEAD", E_ANALOG, {0, 2, 0, 0, 0, 24, 55, 0, 80, 70, 0, 0, 45, 20, 0, 25, 45, 60, 70, 40, 68, 40, 50, 40, 30, 55, 85, 40, 78, 0, 0, 10, 2, 15, 1, 20, 0, 20, 15, 51}},
    {"HOLLOW LEAD", E_ANALOG, {2, 2, 0, 0, 1, 24, 50, 0, 70, 50, 0, 0, 55, 30, 1, 10, 0, 50, 60, 40, 55, 40, 20, 15, 3, 55, 85, 40, 78, 0, 0, 10, 2, 20, 0, 0, 0, 15, 15, 100}},
    {"SCREAMER", E_ANALOG, {0, 2, 0, 0, 0, 48, 50, 1, 20, 90, 0, 0, 58, 35, 0, 50, 0, 60, 40, 30, 65, 40, 30, 15, 2, 50, 85, 30, 78, 0, 0, 8, 2, 20, 0, 0, 0, 10, 30, 100}},
    {"SOFT SINE LEAD", E_ANALOG, {3, 2, 0, 0, 2, 36, 50, 0, 85, 20, 0, 0, 70, 0, 1, 0, 0, 50, 50, 40, 50, 0, 0, 20, 10, 50, 90, 45, 78, 0, 0, 10, 2, 25, 0, 0, 1, 15, 10, 82}},
    {"DETUNED LEAD", E_ANALOG, {0, 2, 0, 0, 0, 24, 53, 0, 80, 60, 0, 0, 60, 20, 0, 15, 0, 55, 70, 40, 60, 40, 20, 15, 3, 55, 85, 40, 78, 0, 0, 6, 2, 25, 1, 60, 1, 20, 15, 52}},
    {"PAN FLUTE", E_ANALOG, {3, 2, 0, 0, 3, 48, 50, 0, 80, 15, 0, 20, 60, 10, 1, 0, 0, 30, 0, 20, 50, 0, 0, 0, 20, 50, 90, 40, 70, 0, 0, 8, 2, 15, 0, 0, 0, 10, 20, 96}},
    {"CHIME LEAD", E_FM, {3, 0, 50, 100, 2, 100, 84, 10, 8, 22, 74, 0, 5, 45, 81, 0, 12, 12, 65, 0, 0, 67, 40, 25, 30, 50, 2, 20}},
    {"FM LEAD", E_FM, {0, 33, 38, 96, 2, 100, 75, 80, 2, 45, 73, 60, 5, 25, 69, 40, 2, 20, 67, 30, 25, 62, 40, 30, 30, 50, 2, 20}},
};
static const lpreset_t *lane_list(int l, int *n)     /* a lane's own presets, or none */
{
    static const lpreset_t *const L[NML] = {CHDP, PADP, BASP, ARPP, LEDP};
    *n = 16;
    return L[l % NML];
}
static const char *lane_preset_name(int l)
{
    int n;
    const lpreset_t *pl = lane_list(l, &n);
    if (pl) return pl[LPN(l) % n].eng == lane_eng[l] ? pl[LPN(l) % n].name : lane_eng[l] == E_FM ? "FM" : "ANALOG";
    return lane_eng[l] == E_FM ? KP[LPN(l) % NKP].name : VAPS[LPN(l) % NVAPS].name;
}
static int lane_npreset(int l) { int n; return lane_list(l, &n) ? n : lane_eng[l] == E_FM ? NKP : NVAPS; }
static void lane_load_preset(int l, int i)          /* a preset into the lane's patch for its engine (a lane's own: its engine too) */
{
    int n;
    const lpreset_t *pl = lane_list(l, &n);
    if (pl) {
        const lpreset_t *q = &pl[((i % n) + n) % n];
        lane_eng[l] = q->eng;
        if (q->eng == E_FM) for (int k = 0; k < NFP; k++) lane_fm[l].p[k] = (uint8_t)clamp(q->p[k], 0, FPD[k].max);
        else for (int k = 0; k < NVP; k++) lane_va[l].p[k] = (uint8_t)clamp(q->p[k], 0, VP[k].max);
        LPN(l) = (uint8_t)(((i % n) + n) % n);
        LEDIT(l) = 0;
        return;
    }
    if (lane_eng[l] == E_FM) { i = clamp(i, 0, NKP - 1); fm_from_kp(&lane_fm[l], i); }
    else { i = clamp(i, 0, NVAPS - 1); lane_va[l] = VAPS[i].p; }
    LPN(l) = (uint8_t)i;
    LEDIT(l) = 0;
}
static int name_is(const char *a, const char *b)    /* the device has no strcmp */
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static int va_preset(const char *name) { for (int i = 0; i < NVAPS; i++) if (name_is(VAPS[i].name, name)) return i; return 0; }
static int fm_preset(const char *name) { for (int i = 0; i < NKP; i++) if (name_is(KP[i].name, name)) return i; return 0; }

/* a lane's sound at the start: CHORD a Rhodes, PAD the Juno pad, BASS the Moog bass, ARP a glass EP, LEAD the neon saw.
 * Each lane's other engine starts from a sound that suits it too */
static void lanes_sound_defaults(void)
{
    for (int l = 0; l < NML; l++) lane_lcut[l] = LCUT0[l];
    static const char *const VA0[NML] = {"POLY STAB", "JUNO PAD", "MOOG BASS", "ARP PLUCK", "NEON SAW"};
    static const char *const FM0[NML] = {"DX RHODES", "FM PAD", "DX BASS", "GLASS EP", "PLUCK"};
    static const uint8_t ENG0[NML] = {E_FM, E_ANALOG, E_ANALOG, E_FM, E_ANALOG};
    for (int l = 0; l < NML; l++) {
        int n;
        if (lane_list(l, &n)) {                      /* its own list: its first ANALOG and first FM, the first of all on */
            int first_va = -1, first_fm = -1;
            const lpreset_t *pl = lane_list(l, &n);
            for (int i = 0; i < n; i++) { if (pl[i].eng == E_FM && first_fm < 0) first_fm = i; if (pl[i].eng == E_ANALOG && first_va < 0) first_va = i; }
            if (first_va >= 0) lane_load_preset(l, first_va);
            if (first_fm >= 0) lane_load_preset(l, first_fm);
            lane_load_preset(l, 0);
            continue;
        }
        lane_eng[l] = E_ANALOG; lane_load_preset(l, va_preset(VA0[l]));
        lane_eng[l] = E_FM; lane_load_preset(l, fm_preset(FM0[l]));
        lane_eng[l] = ENG0[l];
    }
}
/* the control i of a lane's patch for its engine, and how many it has */
static uint8_t *lane_ctl(int l, int i) { return lane_eng[l] == E_FM ? &lane_fm[l].p[i % NFP] : &lane_va[l].p[i % NVP]; }
static const vparam_t *lane_ctl_desc(int l, int i) { return lane_eng[l] == E_FM ? &FPD[i % NFP] : &VP[i % NVP]; }
static int lane_nctl(int l) { return lane_eng[l] == E_FM ? NFP : NVP; }
static const char *lane_page_name(int l, int pg) { return lane_eng[l] == E_FM ? FPAGE_NAME[pg % NFPAGE] : VPAGE_NAME[pg % NVPAGE]; }

/* ------------------------------------------------------------- the render */
#define LCH_N VDSP_CH_N
static float lch_buf[NML][LCH_N] PLAT_POOL;                   /* each lane's chorus (ANALOG's COLOUR: I, II, I+II) */
static uint32_t lch_w[NML];
static float lch_ph[NML];
static float lane_scope[NML][120] PLAT_POOL;                  /* each lane's sound, the last of it (the SOUND page's scope) */

static void lane_apply(int l, const lev_t *e)
{
    if (e->on == 2) { va_lane_off(l); fm_lane_off(l); return; }
    if (lane_eng[l] == E_FM) { if (e->on) fm_on(&lane_fm[l], l, e->note, e->vel, e->gate, LANE_MAXV[l]); else fm_off(l, e->note); }
    else if (e->on) va_on(&lane_va[l], l, e->note, e->vel, e->gate, LANE_MAXV[l]);
    else va_off(l, e->note);
    if (e->on) { /* (activity for HOME's lights: the followers count theirs) */ }
}
static void lane_part(int l, float *ol, float *or_, uint32_t n)
{
    va_render(&lane_va[l], l, ol, or_, n);           /* both engines: one switched away from rings out */
    fm_render(&lane_fm[l], l, ol, or_, n);
}
/* a melodic lane's block into l[], r[] (zeroed here): its voices meeting its events, then its chorus */
static void lane_render(int l, float *ol, float *or_, uint32_t n)
{
    uint32_t i = 0;
    for (uint32_t k = 0; k < n; k++) ol[k] = or_[k] = 0.0f;
    for (int e = 0; e < lev_n; e++) {
        if (lev[e].lane != l) continue;
        if (lev[e].at > i) { lane_part(l, ol + i, or_ + i, lev[e].at - i); i = lev[e].at; }
        lane_apply(l, &lev[e]);
    }
    if (n > i) lane_part(l, ol + i, or_ + i, n - i);
    {   /* the chorus (ANALOG's): a delay swept one way left, the other right, Juno-style */
        int ch = lane_eng[l] == E_ANALOG ? lane_va[l].p[VP_CHORUS] & 3 : 0;
        if (ch) ch_run(lch_buf[l], &lch_w[l], &lch_ph[l], (ch == 1 ? 0.51f : ch == 2 ? 0.83f : 1.9f) / SR,
                       (ch == 3 ? 0.0011f : 0.0019f) * SR, ol, or_, n);   /* (dsp/vdsp.c) */
    }
    if (lane_lcut[l]) vdsp_hp(lane_hp[l], vd_tan(lcut_hz(lane_lcut[l]) * (3.14159265f / SR)), ol, or_, n);   /* the low cut */
    for (uint32_t k = 0; k < 120 && 2u * k < n; k++) lane_scope[l][k] = ol[2u * k] + or_[2u * k];
}
static int lane_voices(int l) { return va_voices(l) + fm_voices(l); }
static int lane_note(int l)                          /* the newest note a lane holds (not letting go), else -1 */
{
    int n = -1; uint32_t best = 0;
    for (int i = 0; i < NVL; i++) { const vav_t *v = &va_v[l][i]; if (v->note >= 0 && v->ast < 3 && (n < 0 || v->age >= best)) { n = v->note; best = v->age; } }
    for (int i = 0; i < NFV; i++) { const kvoice_t *v = &kv[l][i]; if (v->note >= 0 && v->st[0] < 3 && (n < 0 || v->age >= best)) { n = v->note; best = v->age; } }
    return n;
}

/* its level (0..100): its patch's LEVEL (the drums: their level) */
static uint8_t *lane_level(int l)
{
    if (l >= NML) return &drm.level;
    return lane_eng[l] == E_FM ? &lane_fm[l].p[FP_LEVEL] : &lane_va[l].p[VP_LEVEL];
}

/* its delay (rev = 0) or reverb (rev = 1) send, in the FX's table */
static uint8_t *lane_send(int l, int rev)
{
    static const uint8_t D[NLANE] = {FX_CHD_D, FX_PAD_D, FX_BAS_D, FX_KEY_D, FX_LED_D, FX_DRM_D};
    static const uint8_t R[NLANE] = {FX_CHD_R, FX_PAD_R, FX_BAS_R, FX_KEY_R, FX_LED_R, FX_DRM_R};
    return &fxp[rev ? R[l] : D[l]];
}

/* its rhythm: how many there are, which plays, its name (none for the LEAD: its notes are its own) */
static int lane_npat(int l)
{
    switch (l) {
    case LN_CHORD: return NCPAT;
    case LN_PAD: return NRPAT;
    case LN_BASS: return NBPAT;
    case LN_ARP: return NAM;
    case LN_DRUM: return NGROOVE;
    default: return 0;
    }
}
static int lane_pat(int l)
{
    switch (l) {
    case LN_CHORD: return cpat;
    case LN_PAD: return arr.rpat;
    case LN_BASS: return arr.bpat;
    case LN_ARP: return arp.mode;
    case LN_DRUM: return tempo.groove;
    default: return 0;
    }
}
static const char *lane_pat_name(int l, int i)
{
    switch (l) {
    case LN_CHORD: return CPAT[i % NCPAT].name;
    case LN_PAD: return RPAT[i % NRPAT].name;
    case LN_BASS: return BPAT[i % NBPAT].name;
    case LN_ARP: return AM_NAME[i % NAM];
    case LN_DRUM: return GROOVE[i % NGROOVE].name;
    default: return "OWN NOTES";
    }
}
static void lane_set_pat(int l, int i)
{
    int n = lane_npat(l);
    if (!n) return;
    i = clamp(i, 0, n - 1);
    switch (l) {
    case LN_CHORD: cpat = (uint8_t)i; break;
    case LN_PAD: arr.rpat = (uint8_t)i; break;
    case LN_BASS: arr.bpat = (uint8_t)i; break;
    case LN_ARP: arp.mode = (uint8_t)i; break;
    case LN_DRUM: groove_load(i); break;
    default: break;
    }
}

/* is it heard (its mute, and the solo) */
static int lane_heard(int l) { return !(amutes & LANE_BIT[l]); }
