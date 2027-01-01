/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: songs, scenes and the DREAM button.
 * A SONG is everything you hear: tempo, swing, key, every lane's sound (its engine, both its patches) and pan, the
 * FX, the drum kits, each scene's lead hook, and four SCENES (A..D). A scene
 * is a section: its drum pattern, its chords (each with a length and a push), the bass's and the pad's patterns, a
 * chord rhythm row (kept for later), the arp's mode and the parts muted. The engines play the scene that is "live"
 * (pat, hx, arr, arp, mutes); switching copies the live one back into its scene and the next one out, on the next bar
 * while playing. Eight songs are kept in the flash; the last one comes back at power-on.
 * Version 4 (2.0, the lanes); songs from 1.x don't open. Included by app.c. */

#include <stddef.h>
#define SONG_MAGIC 0x534F4E47u              /* "SONG" */
#define SONG_VERSION 4u                      /* 4: the lanes with their engines and patches (2.0) */
#define NSCENE 4
#define NSONG 8
typedef struct {
    uint16_t on[NDRUM], acc[NDRUM];          /* the drums */
    chord_t ch[8];                           /* the chords (root, type, length, push) */
    uint8_t nch, prog, groove;               /* how many; the bank's progression and groove they came from (names) */
    uint8_t bpat, rpat;                      /* the bass's pattern, the pad's rhythm */
    uint16_t rhy_on, rhy_acc;                /* a chord rhythm row of its own (0: the pad's rhythm preset) */
    uint8_t rhy_len[16];                     /* each hit's length, in quarter steps */
    uint8_t arp_mode, mutes;
    uint8_t cpat;                            /* the CHORD lane's rhythm (version 3) */
    uint8_t rsv[5];
} scene_t;
typedef struct {
    uint32_t magic;
    uint16_t version, size;
    char name[12];
    uint16_t bpm;
    uint8_t swing, key, voicing, kit, arp_rate, arp_oct, arp_gate, arp_base, drm_level, cur;
    uint8_t fxp[NFX];
    uint8_t drm_par[NKIT][NDRUM][NPAR];
    scene_t sc[NSCENE];
    int8_t mel[NSCENE][LM_N];                /* each scene's hook */
    uint8_t lane_pan[NLANE];
    uint8_t lane_eng[NML], lane_pn[NML][NENG], lane_edited[NML][NENG];
    va_patch_t va[NML];                      /* every melodic lane's ANALOG patch */
    fm_patch_t fm[NML];                      /* and its FM patch */
    uint8_t rsv[32];
} song_t;
_Static_assert(sizeof(song_t) <= PLAT_STORE_MAX, "a song must fit one store object");

static song_t song;                          /* the song: the live scene is in the engines, the others here */
static volatile int8_t scene_cur, scene_next = -1;   /* the scene playing; the one asked for (on the next bar) */
static uint8_t song_slot;                    /* where it was loaded from / is saved to (0..7) */
static uint8_t song_dirty;                   /* changed since loaded or saved (SAVE lights) */

static const char *const SCENE_NAME[NSCENE] = {"INTRO", "VERSE", "CHORUS", "BREAK"};

/* the live scene into its place in the song, and a scene from the song into the engines */
static void scene_store(int i)
{
    scene_t *s = &song.sc[i];
    for (int k = 0; k < NDRUM; k++) { s->on[k] = pat.on[k]; s->acc[k] = pat.acc[k]; }
    for (int k = 0; k < 8; k++) s->ch[k] = hx.ch[k];
    s->nch = hx.len; s->prog = hx.prog; s->groove = tempo.groove;
    s->bpat = arr.bpat; s->rpat = arr.rpat;
    s->arp_mode = arp.mode; s->mutes = mutes; s->cpat = cpat;
    for (int k = 0; k < LM_N; k++) song.mel[i][k] = lm[k];
}
static void scene_load(int i)
{
    const scene_t *s = &song.sc[i];
    for (int k = 0; k < NDRUM; k++) { pat.on[k] = s->on[k]; pat.acc[k] = s->acc[k]; }
    for (int k = 0; k < 8; k++) hx.ch[k] = s->ch[k];
    hx.len = s->nch >= 1 && s->nch <= 8 ? s->nch : 4;
    hx.prog = s->prog % NPROG; tempo.groove = s->groove % NGROOVE;
    arr.bpat = s->bpat % NBPAT; arr.rpat = s->rpat % NRPAT;
    arp.mode = s->arp_mode % NAM; mutes = s->mutes & M_ALL; cpat = (uint8_t)(s->cpat % NCPAT);
    for (int k = 0; k < LM_N; k++) lm[k] = song.mel[i][k];
    scene_cur = (int8_t)i;
}

/* the render (clk_block): a step at a bar's start: the scene asked for takes over here */
static void scene_switch_at_bar(uint32_t abs_step)
{
    if (scene_next >= 0 && abs_step % NSTEP == 0u) {
        scene_store(scene_cur);
        scene_load(scene_next);
        scene_next = -1;
        vl_np = 0;
    }
}

/* the main loop: go to scene i (stopped: now; playing: at the next bar) */
static void scene_go(int i)
{
    if (i == scene_cur && scene_next < 0) return;
    if (clk.run) { scene_next = (int8_t)i; return; }
    scene_store(scene_cur);
    scene_load(i);
}

/* the whole song from the engines, and into them */
static void song_capture(void)
{
    scene_store(scene_cur);
    song.magic = SONG_MAGIC; song.version = SONG_VERSION; song.size = sizeof song;
    song.bpm = tempo.bpm; song.swing = tempo.swing; song.key = hx.key; song.voicing = hx.voicing; song.kit = drm.kit;
    song.arp_rate = arp.rate; song.arp_oct = arp.oct; song.arp_gate = arp.gate;
    song.arp_base = arp.base; song.drm_level = drm.level; song.cur = (uint8_t)scene_cur;
    for (int i = 0; i < NFX; i++) song.fxp[i] = fxp[i];
    for (int i = 0; i < NLANE; i++) song.lane_pan[i] = lane_pan[i];
    for (int l = 0; l < NML; l++) {
        song.lane_eng[l] = lane_eng[l]; for (int e = 0; e < NENG; e++) { song.lane_pn[l][e] = lane_pn[l][e]; song.lane_edited[l][e] = lane_edited[l][e]; }
        song.va[l] = lane_va[l]; song.fm[l] = lane_fm[l];
    }
    for (int k = 0; k < NKIT; k++) for (int s = 0; s < NDRUM; s++) for (int p = 0; p < NPAR; p++) song.drm_par[k][s][p] = drm.par[k][s][p];
}
static void song_apply(void)
{
    tempo.bpm = (uint16_t)clamp(song.bpm, 60, 160); tempo.swing = (uint8_t)clamp(song.swing, 0, 60);
    hx.key = song.key % 12u; hx.voicing = song.voicing % NVOICING; drm.kit = song.kit % NKIT;
    arp.rate = song.arp_rate % NAR; arp.oct = (uint8_t)clamp(song.arp_oct, 1, 3);
    arp.gate = (uint8_t)clamp(song.arp_gate, 5, 100); arp.base = (uint8_t)clamp(song.arp_base, 36, 84);
    drm.level = (uint8_t)clamp(song.drm_level, 0, 100);
    for (int i = 0; i < NFX; i++) fxp[i] = (uint8_t)clamp(song.fxp[i], 0, 100);
    for (int i = 0; i < NLANE; i++) lane_pan[i] = (uint8_t)clamp(song.lane_pan[i], 0, 100);
    for (int l = 0; l < NML; l++) {           /* each lane's sound, every control within its range */
        lane_eng[l] = song.lane_eng[l] % NENG; for (int e = 0; e < NENG; e++) { lane_pn[l][e] = song.lane_pn[l][e]; lane_edited[l][e] = song.lane_edited[l][e] & 1u; }
        for (int i = 0; i < NVP; i++) lane_va[l].p[i] = (uint8_t)clamp(song.va[l].p[i], 0, VP[i].max);
        for (int i = 0; i < NFP; i++) lane_fm[l].p[i] = (uint8_t)clamp(song.fm[l].p[i], 0, FPD[i].max);
    }
    for (int k = 0; k < NKIT; k++) for (int s = 0; s < NDRUM; s++) for (int p = 0; p < NPAR; p++) drm.par[k][s][p] = (uint8_t)clamp(song.drm_par[k][s][p], 0, 100);
    scene_next = -1;
    scene_load(song.cur % NSCENE);
    vl_np = 0;
}

/* a new song: what the firmware starts with (NIGHT DRIVE in every scene), the intro without drums, bass and arp, the
 * verse without the arp, the chorus with everything, the break without drums; it opens on the chorus */
static void lead_scenes(int busy);
static void song_defaults(void)
{
    static const uint8_t M[NSCENE] = {M_DRM | M_BAS | M_ARP | M_LED | M_CHD, M_ARP, 0, M_DRM | M_CHD};
    const char nm[] = "NEW SONG";
    scene_cur = 0;
    mutes = 0;
    lanes_sound_defaults();
    song_capture();
    for (int i = 0; i < NSCENE; i++) { song.sc[i] = song.sc[0]; song.sc[i].mutes = M[i]; }
    lw_rng = 0x2545F491u;                    /* the same hook every time */
    lead_scenes(45);
    song.cur = 2;
    scene_next = -1;
    scene_load(2);
    for (unsigned i = 0; i < sizeof song.name; i++) song.name[i] = i < sizeof nm ? nm[i] : 0;
    song_dirty = 0;
}

static int song_ok(const song_t *s, int n)
{
    return s->magic == SONG_MAGIC && s->version == SONG_VERSION && s->size == sizeof(song_t) && n == (int)sizeof(song_t);
}

static int song_save(int slot)               /* the main loop: 0 saved */
{
    int r;
    song_capture();
    song.name[0] = 'S'; song.name[1] = 'O'; song.name[2] = 'N'; song.name[3] = 'G'; song.name[4] = ' ';
    song.name[5] = (char)('1' + slot); song.name[6] = 0;
    r = plat_store_save(OBJ_SONG0 + (uint32_t)slot, &song, sizeof song);
    if (r == 0) { song_slot = (uint8_t)slot; song_dirty = 0; }
    return r;
}

static song_t song_tmp;
static int song_load(int slot)               /* 0 loaded; else the slot is empty, not a song, or a 1.x song */
{
    int n = plat_store_load(OBJ_SONG0 + (uint32_t)slot, &song_tmp, sizeof song_tmp);
    if (n < 8 || !song_ok(&song_tmp, n))
        return -1;
    song = song_tmp;
    song_apply();
    song_slot = (uint8_t)slot;
    song_dirty = 0;
    return 0;
}

static int song_exists(int slot)              /* a song of this version there */
{
    return plat_store_head(OBJ_SONG0 + (uint32_t)slot, &song_tmp, 8) == 8 && song_tmp.magic == SONG_MAGIC && song_tmp.version == SONG_VERSION;
}

/* a hook for each scene (the live one's chords): the intro and verse thinner, the chorus whole, the break just its
 * first half, as an echo. The live scene's hook ends in lm */
static void lead_scenes(int busy)
{
    static const uint8_t DENS[NSCENE] = {35, 45, 100, 40};
    int8_t full[LM_N];
    uint32_t seed;
    lead_write(full, busy, 100);
    seed = lw_rng;
    for (int i = 0; i < NSCENE; i++) {
        for (int k = 0; k < LM_N; k++) song.mel[i][k] = full[k];
        if (DENS[i] < 100) {                 /* thinned: the same notes, fewer of them */
            for (int b = 0; b < 4; b++) {
                int seen = 0;
                for (int k = 0; k < 16; k++) {
                    int8_t *v = &song.mel[i][b * 16 + k];
                    if (*v > LM_TIE && seen++ && (int)lw_rand(100) >= DENS[i]) {
                        *v = LM_REST;
                        for (int j = k + 1; j < 16 && song.mel[i][b * 16 + j] == LM_TIE; j++) song.mel[i][b * 16 + j] = LM_REST;
                    }
                }
            }
        }
        if (i == 3) for (int k = 32; k < LM_N; k++) song.mel[i][k] = LM_REST;   /* the break: an echo of its start */
    }
    lw_rng = seed;
    for (int k = 0; k < LM_N; k++) lm[k] = song.mel[scene_cur][k];
}
