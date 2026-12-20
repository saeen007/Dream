/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: songs, scenes and the DREAM button.
 * A SONG is everything you hear: tempo, swing, key, the sounds, the FX, the drum kits, and four SCENES (A..D). A scene
 * is a section: its drum pattern, its chords (each with a length and a push), the bass's and the pad's patterns, a
 * chord rhythm row (kept for later), the arp's mode and the parts muted. The engines play the scene that is "live"
 * (pat, hx, arr, arp, mutes); switching copies the live one back into its scene and the next one out, on the next bar
 * while playing. Eight songs are kept in the flash; the last one comes back at power-on.
 * DREAM rolls a song idea: key and tempo, chords, drums, bass, pad, keys and arp, each of which can be locked; a whole
 * roll writes the four scenes as intro, verse, chorus and break. Included by app.c. */

#include <stddef.h>
#define SONG_MAGIC 0x534F4E47u              /* "SONG" */
#define SONG_VERSION 2u                      /* 2: the lead (1 still loads, with a hook written for it) */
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
    uint8_t rsv[6];
} scene_t;
typedef struct {
    uint32_t magic;
    uint16_t version, size;
    char name[12];
    uint16_t bpm;
    uint8_t swing, key, voicing, kit, key_patch, arp_rate, arp_oct, arp_gate, arp_base, drm_level, cur;
    uint8_t pd[NPD], bs[NBS], ky[NKY], fxp[NFX_V1];
    uint8_t drm_par[NKIT][NDRUM][NPAR];
    scene_t sc[NSCENE];
    uint8_t rsv[16];
    /* version 2 */
    uint8_t lead_patch, ld[NLD], fx2[NFX - NFX_V1];
    int8_t mel[NSCENE][LM_N];                /* each scene's hook */
    uint8_t rsv2[16];
} song_t;
#define SONG_V1_SIZE ((offsetof(song_t, lead_patch) + 3u) & ~3u)   /* (version 1 ended there, padded to 4) */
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
    s->arp_mode = arp.mode; s->mutes = mutes;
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
    arp.mode = s->arp_mode % NAM; mutes = s->mutes & 31u;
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
    song.key_patch = key_patch; song.arp_rate = arp.rate; song.arp_oct = arp.oct; song.arp_gate = arp.gate;
    song.arp_base = arp.base; song.drm_level = drm.level; song.cur = (uint8_t)scene_cur;
    for (int i = 0; i < NPD; i++) song.pd[i] = pd[i];
    for (int i = 0; i < NBS; i++) song.bs[i] = bs[i];
    for (int i = 0; i < NKY; i++) song.ky[i] = ky[i];
    for (int i = 0; i < NFX_V1; i++) song.fxp[i] = fxp[i];
    for (int i = NFX_V1; i < NFX; i++) song.fx2[i - NFX_V1] = fxp[i];
    song.lead_patch = lead_patch;
    for (int i = 0; i < NLD; i++) song.ld[i] = ld[i];
    for (int k = 0; k < NKIT; k++) for (int s = 0; s < NDRUM; s++) for (int p = 0; p < NPAR; p++) song.drm_par[k][s][p] = drm.par[k][s][p];
}
static void song_apply(void)
{
    tempo.bpm = (uint16_t)clamp(song.bpm, 60, 160); tempo.swing = (uint8_t)clamp(song.swing, 0, 60);
    hx.key = song.key % 12u; hx.voicing = song.voicing % NVOICING; drm.kit = song.kit % NKIT;
    key_patch = song.key_patch % NKP; arp.rate = song.arp_rate % NAR; arp.oct = (uint8_t)clamp(song.arp_oct, 1, 3);
    arp.gate = (uint8_t)clamp(song.arp_gate, 5, 100); arp.base = (uint8_t)clamp(song.arp_base, 36, 84);
    drm.level = (uint8_t)clamp(song.drm_level, 0, 100);
    for (int i = 0; i < NPD; i++) pd[i] = (uint8_t)clamp(song.pd[i], 0, 100);
    for (int i = 0; i < NBS; i++) bs[i] = (uint8_t)clamp(song.bs[i], 0, 100);
    for (int i = 0; i < NKY; i++) ky[i] = (uint8_t)clamp(song.ky[i], 0, 100);
    for (int i = 0; i < NFX_V1; i++) fxp[i] = (uint8_t)clamp(song.fxp[i], 0, 100);
    for (int i = NFX_V1; i < NFX; i++) fxp[i] = (uint8_t)clamp(song.fx2[i - NFX_V1], 0, 100);
    lead_patch = song.lead_patch % NLP;
    for (int i = 0; i < NLD; i++) ld[i] = (uint8_t)clamp(song.ld[i], 0, 100);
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
    static const uint8_t M[NSCENE] = {M_DRM | M_BAS | M_ARP | M_LED, M_ARP, 0, M_DRM};
    const char nm[] = "NEW SONG";
    scene_cur = 0;
    mutes = 0;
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
    if (s->magic != SONG_MAGIC) return 0;
    if (s->version == SONG_VERSION) return s->size == sizeof(song_t) && n == (int)sizeof(song_t);
    return s->version == 1u && s->size == SONG_V1_SIZE && n == (int)SONG_V1_SIZE;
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
static int song_load(int slot)               /* 0 loaded; else the slot is empty or not a song */
{
    int n = plat_store_load(OBJ_SONG0 + (uint32_t)slot, &song_tmp, sizeof song_tmp), v1;
    if (n < 8 || !song_ok(&song_tmp, n))
        return -1;
    v1 = song_tmp.version == 1u;
    if (v1) {                                /* a version-1 song: the lead's defaults, and a hook from its chords */
        song_tmp.lead_patch = 0;
        for (int i = 0; i < NLD; i++) song_tmp.ld[i] = (uint8_t)(i == LD_LEVEL ? 60 : i == LD_GLIDE ? 30 : 50);
        song_tmp.fx2[0] = 30; song_tmp.fx2[1] = 40; song_tmp.fx2[2] = song_tmp.fx2[3] = 0;
        for (int i = 0; i < NSCENE; i++) for (int k = 0; k < LM_N; k++) song_tmp.mel[i][k] = LM_REST;
        song_tmp.sc[0].mutes |= M_LED;       /* (bit 8 was the KEYS: the intro stays without the lead) */
    }
    song = song_tmp;
    song_apply();
    if (v1) {
        lw_rng = 0x2545F491u;
        lead_scenes(45);
        scene_load(song.cur % NSCENE);
    }
    song_slot = (uint8_t)slot;
    song_dirty = 0;
    return 0;
}

static int song_exists(int slot)
{
    return plat_store_head(OBJ_SONG0 + (uint32_t)slot, &song_tmp, 8) == 8 && song_tmp.magic == SONG_MAGIC;
}

/* ================================================================== DREAM === */
enum { L_KEY, L_CHORDS, L_DRUMS, L_BASS, L_PAD, L_KEYS, L_LEAD, NLOCK };
static const char *const LOCK_NAME[NLOCK] = {"KEY", "CHORDS", "DRUMS", "BASS", "PAD", "KEYS", "LEAD"};
static struct { uint8_t lock, mood, busy, bright, swing; uint32_t rng, rolls; } dr = {0, 1, 45, 55, 12, 0x9E3779B9u, 0};
#define NMOOD 4
static const char *const MOOD_NAME[NMOOD] = {"NIGHT", "DREAM", "SUNNY", "DRIVE"};

static uint32_t dr_rand(uint32_t n)          /* 0 .. n-1 */
{
    dr.rng ^= dr.rng << 13; dr.rng ^= dr.rng >> 17; dr.rng ^= dr.rng << 5;
    return n ? dr.rng % n : 0u;
}
static int dr_chance(int pct) { return (int)dr_rand(100) < pct; }

/* progressions by scale degree (semitones above the key) and the moods they suit (bit per mood) */
static const struct { uint8_t moods, n; uint8_t root[4]; uint8_t minor[4]; } DPROG[] = {
    {15, 4, {5, 4, 9, 7}, {0, 1, 1, 0}},    /* IV iii vi V */
    {6, 4, {0, 9, 5, 7}, {0, 1, 0, 0}},     /* I vi IV V */
    {3, 4, {2, 7, 0, 0}, {1, 0, 0, 0}},     /* ii V I I */
    {13, 4, {9, 5, 0, 7}, {1, 0, 0, 0}},    /* vi IV I V */
    {6, 4, {0, 7, 9, 5}, {0, 0, 1, 0}},     /* I V vi IV */
    {7, 4, {5, 7, 4, 9}, {0, 0, 1, 1}},     /* IV V iii vi (city pop) */
    {3, 4, {0, 4, 5, 5}, {0, 1, 0, 1}},     /* I iii IV iv */
    {9, 4, {9, 7, 5, 7}, {1, 0, 0, 0}},     /* vi V IV V */
    {9, 4, {9, 5, 0, 7}, {1, 0, 0, 0}},     /* vi IV I V (minor feel) */
    {6, 4, {0, 10, 5, 0}, {0, 0, 0, 0}},    /* I bVII IV I */
    {11, 4, {2, 4, 5, 7}, {1, 1, 0, 0}},    /* ii iii IV V */
    {1, 4, {9, 4, 5, 2}, {1, 1, 0, 1}},     /* vi iii IV ii */
    {6, 4, {0, 5, 5, 0}, {0, 0, 1, 0}},     /* I IV iv I (the borrowed minor) */
    {3, 4, {2, 7, 0, 9}, {1, 0, 0, 1}},     /* ii V I vi */
};
#define NDPROG (sizeof DPROG / sizeof DPROG[0])

static uint8_t dr_quality(int minor, int degree)
{
    int ext = dr_chance(35 + dr.bright / 2);                  /* brighter: more 9ths and colours */
    if (minor) return ext ? (dr_chance(25) ? Q_MIN11 : Q_MIN9) : Q_MIN7;
    if (degree == 7) return ext ? (dr_chance(50) ? Q_SIX : Q_SUS4) : (dr_chance(40) ? Q_DOM9 : Q_SIX);
    if (degree == 10) return dr_chance(50) ? Q_SIX : Q_ADD9;
    return ext ? (dr_chance(60) ? Q_MAJ9 : Q_ADD9) : Q_MAJ7;
}

static void dream_chords(void)
{
    int pick, tries = 0;
    do pick = (int)dr_rand(NDPROG); while (!(DPROG[pick].moods >> dr.mood & 1u) && ++tries < 40);
    hx.len = 4;
    for (int i = 0; i < 4; i++) {
        hx.ch[i].root = DPROG[pick].root[i];
        hx.ch[i].q = dr_quality(DPROG[pick].minor[i], DPROG[pick].root[i]);
        hx.ch[i].len = 0; hx.ch[i].push = 0;
    }
    if (dr.busy > 55 && dr_chance(40)) {                       /* busier: 8 chords, the second half varied */
        hx.len = 8;
        for (int i = 4; i < 8; i++) hx.ch[i] = hx.ch[i - 4];
        hx.ch[7].q = dr_quality(0, hx.ch[7].root);
        if (dr_chance(50)) hx.ch[6].root = (uint8_t)((hx.ch[6].root + 2) % 12);
    }
    for (int i = 4; i < 8 && hx.len == 4; i++) hx.ch[i] = hx.ch[i - 4];
    hx.voicing = (uint8_t)(dr.mood == 3 ? V_WIDE : dr_rand(NVOICING));
    vl_np = 0;
}

static void dream_drums(void)
{
    static const uint8_t BY_MOOD[NMOOD][4] = {                     /* grooves for each mood */
        {G_SLOW_JAM, G_MIDNIGHT, G_VAPOR, G_TAPE_LOOP},                /* NIGHT */
        {G_DREAM_POP, G_SUNSET, G_STARFALL, G_TAPE_LOOP},              /* DREAM */
        {G_CHILL_HOP, G_CITY_LIGHTS, G_SUNSET, G_DREAM_POP},           /* SUNNY */
        {G_OUTRUN, G_NIGHT_DRIVE, G_OUTRUN, G_MIDNIGHT}};              /* DRIVE */
    int g = BY_MOOD[dr.mood][dr_rand(4)];
    groove_load(g);
    for (int k = 0; k < NSTEP; k++) {                          /* BUSY: ghost hats and shaker, a few kicks */
        uint16_t m = (uint16_t)(1u << k);
        if (dr_chance(dr.busy / 3) && !(pat.on[D_CH] & m) && !(pat.on[D_OH] & m)) pat.on[D_CH] |= m;
        if (dr.busy > 50 && dr_chance((dr.busy - 50) / 2)) pat.on[D_SHAKE] |= m;
        if (k % 4 == 3 && dr_chance(dr.busy / 6)) pat.on[D_KICK] |= m;
        if (dr.busy < 30 && (k & 1)) pat.on[D_CH] &= (uint16_t)~m;
    }
    drm.kit = (uint8_t)(dr.mood == 3 ? 1 : dr.mood == 0 ? 2 : dr_rand(NKIT));
    tempo.swing = (uint8_t)clamp((int32_t)dr.swing + (int32_t)dr_rand(7) - 3, 0, 60);
}

static void dream_bass(void)
{
    static const uint8_t BY_MOOD[NMOOD][3] = {{3, 0, 1}, {0, 3, 2}, {2, 0, 5}, {0, 4, 0}};
    arr.bpat = BY_MOOD[dr.mood][dr_rand(3)];
    bs[BS_CUT] = (uint8_t)clamp(18 + dr.bright / 3 + (int32_t)dr_rand(10), 0, 100);
    bs[BS_GLIDE] = (uint8_t)(dr_chance(50) ? 15 + dr_rand(20) : 0);
}

static void dream_pad(void)
{
    arr.rpat = (uint8_t)(dr.busy > 65 && dr_chance(50) ? 2 : dr.busy > 45 && dr_chance(30) ? 1 : 0);
    pd[PD_CUT] = (uint8_t)clamp(30 + dr.bright / 2 + (int32_t)dr_rand(12), 0, 100);
    pd[PD_CHORUS] = (uint8_t)(1 + dr_rand(3));
    pd[PD_PUMP] = (uint8_t)clamp(25 + (int32_t)dr_rand(40) + (dr.mood == 3 ? 15 : 0), 0, 100);
    pd[PD_ATK] = (uint8_t)(dr.mood == 0 ? 55 + dr_rand(20) : 30 + dr_rand(25));
}

static void dream_keys(void)
{
    static const uint8_t BY_MOOD[NMOOD][3] = {{4, 2, 1}, {0, 1, 2}, {0, 3, 5}, {6, 4, 2}};
    key_patch = BY_MOOD[dr.mood][dr_rand(3)];
    arp.mode = (uint8_t)(dr_chance(15) ? AM_CHORD : dr_rand(4));
    arp.rate = (uint8_t)(dr.busy > 40 ? 2 : 1);
    arp.oct = (uint8_t)(1 + dr_rand(2));
    arp.gate = (uint8_t)(30 + dr_rand(40));
    ky[KY_BRIGHT] = (uint8_t)clamp(30 + dr.bright / 2, 0, 100);
}

/* the lead's sound for a mood */
static void dream_lead_sound(void)
{
    static const uint8_t BY_MOOD[NMOOD][3] = {{2, 4, 1}, {1, 0, 2}, {4, 5, 1}, {0, 3, 0}};
    lead_patch = BY_MOOD[dr.mood][dr_rand(3)];
    ld[LD_TONE] = (uint8_t)clamp(35 + dr.bright / 3 + (int32_t)dr_rand(10), 0, 100);
    ld[LD_GLIDE] = (uint8_t)(dr.mood == 3 ? 15 + dr_rand(15) : 25 + dr_rand(25));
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

/* EDIT on DREAM: a new hook only (every scene), the rest as it is */
static void dream_hook(void)
{
    lw_rng ^= plat_ms() * 2246822519u + dr.rolls;
    scene_store(scene_cur);
    lead_scenes(dr.busy);
    song_dirty = 1;
}

/* a roll: every part not locked; the key and tempo first. whole = 1: the four scenes become intro, verse, chorus, break */
static void dream_roll(int whole)
{
    static const uint8_t M[NSCENE] = {M_DRM | M_BAS | M_ARP | M_LED, M_ARP, 0, M_DRM | M_BAS};
    dr.rng ^= plat_ms() * 2654435761u;
    lw_rng ^= dr.rng;
    dr.rolls++;
    if (!(dr.lock >> L_KEY & 1u)) {
        static const uint8_t BPM_LO[NMOOD] = {78, 86, 96, 100}, BPM_HI[NMOOD] = {92, 100, 112, 118};
        hx.key = (uint8_t)dr_rand(12);
        tempo.bpm = (uint16_t)(BPM_LO[dr.mood] + dr_rand(BPM_HI[dr.mood] - BPM_LO[dr.mood] + 1u));
    }
    if (!(dr.lock >> L_CHORDS & 1u)) dream_chords();
    if (!(dr.lock >> L_DRUMS & 1u)) dream_drums();
    if (!(dr.lock >> L_BASS & 1u)) dream_bass();
    if (!(dr.lock >> L_PAD & 1u)) dream_pad();
    if (!(dr.lock >> L_KEYS & 1u)) dream_keys();
    if (!(dr.lock >> L_LEAD & 1u)) dream_lead_sound();
    fxp[FX_NIGHT] = (uint8_t)(dr.mood == 0 ? 60 : dr.mood == 2 ? 25 : 40);
    hx.prog = 0;
    if (whole) {                                               /* the same idea, four ways */
        uint16_t chorus_hats = pat.on[D_CH];
        for (int i = 0; i < NSCENE; i++) {
            mutes = M[i];
            if (i == 2) { pat.on[D_CH] = (uint16_t)(chorus_hats | 0x5555u); pat.on[D_CRASH] |= 1u; }   /* the chorus: fuller */
            else { pat.on[D_CH] = chorus_hats; pat.on[D_CRASH] &= (uint16_t)~1u; }
            for (int k = 0; k < LM_N; k++) lm[k] = song.mel[i][k];   /* (each scene keeps its own hook) */
            scene_store(i);
        }
        if (!(dr.lock >> L_LEAD & 1u)) lead_scenes(dr.busy);   /* the hooks, on these chords */
        scene_next = -1;
        scene_load(2);
        song.cur = 2;
    } else {
        scene_store(scene_cur);
    }
    song_dirty = 1;
}
