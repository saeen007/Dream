/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: dreamwave / chillwave / synthwave firmware for the M-VAVE FM-1.
 * Layer 1: the boot intro, the home scene (its grid rolls with the beat, its sun pulses on the kick), the drums and
 * the clock (pad.c's test pad still on the keys at home), the drum grid. Part of the unity build (device/unity.c,
 * host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"
#include "logo.h"
#include "titles.h"
#define DREAM_VERSION "2.0-DEV"

/* ================================================================ settings === */
#define SET_MAGIC 0x44524D31u            /* "DRM1" */
typedef struct {
    uint32_t magic;
    uint32_t boots;                      /* starts counted and saved: the flash test */
    uint8_t scan, fps, last_song, rsv;   /* scanlines on / off; frames a second: 0 30, 1 20, 2 15; the song last saved */
} settings_t;
static settings_t set;
static int8_t save_state;                /* 0 not yet, 1 saved, -1 the save failed */
static uint8_t loaded;                   /* 1: the settings came back from the flash */

static void settings_load(void)
{
    loaded = plat_store_load(OBJ_SETTINGS, &set, sizeof set) == (int)sizeof set && set.magic == SET_MAGIC;
    if (!loaded || set.scan > 1u || set.fps > 2u || set.last_song > 7u) {
        set.magic = SET_MAGIC;
        set.boots = loaded ? set.boots : 0;
        set.scan = 1;
        set.fps = 0;
        set.last_song = 0;
    }
}

#include "pad.c"
#include "drums.c"
#include "seq.c"
#include "events.c"
#include "harmony.c"
#include "synth.c"
#include "va.c"
#include "keys.c"
#include "lead.c"
#include "fx.c"
#include "lanes.c"
#include "clips.c"
#include "song.c"
#include "perform.c"
#include "scene.c"

/* =================================================================== sound === */
/* The first core works out this block's steps and every lane's notes (events.c), then hands the second core the
 * drums and three lanes (CHORD, ARP, LEAD), renders PAD and BASS meanwhile, waits, and mixes. With one core it does
 * both itself. Each lane renders only on its own core, so no voice is touched by both. */
static float gain_now;
static float dbl[APP_BLOCK], dbr[APP_BLOCK], dbs[APP_BLOCK];   /* the drums' own buffers: only the second core's job writes them */
static float lnb[NML][2][APP_BLOCK] PLAT_POOL;                            /* each melodic lane's sound, left and right */
static volatile uint32_t drum_job_n;
static uint8_t two_cores;
/* the second core: the drums and three lanes; the first: two lanes and the FX (of the block before: they overlap) */
static const uint8_t LANES_CORE2[3] = {LN_CHORD, LN_ARP, LN_LEAD}, LANES_CORE1[2] = {LN_PAD, LN_BASS};
static uint32_t tm_l1, tm_wait, tm_fx;               /* the first core's time a block: its lanes, waiting for the second, the FX (us) */

static void drum_job(uint32_t arg)
{
    uint32_t n = drum_job_n, i = 0;
    (void)arg;
    for (uint32_t k = 0; k < n; k++)
        dbl[k] = dbr[k] = dbs[k] = 0.0f;
    for (int s = 0; s < NDRUM; s++)                  /* the keys' hits, at the block's start */
        if (drum_req[s]) { drum_req[s] = 0; drum_hit(s, 1.0f); }
    for (uint32_t e = 0; e <= ev_n; e++) {           /* up to each step, then its hits */
        uint32_t at = e < ev_n ? ev_at[e] : n;
        if (at > i) { drum_render(dbl + i, dbr + i, dbs + i, at - i); i = at; }
        if (e < ev_n) step_play(ev_step[e]);
    }
    for (int k = 0; k < 3; k++) lane_render(LANES_CORE2[k], lnb[LANES_CORE2[k]][0], lnb[LANES_CORE2[k]][1], n);
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    /* the mix of this block, and of the one before (its FX run while the second core renders this one): one block late */
    static float pl[APP_BLOCK], pr[APP_BLOCK], mix[2][5][APP_BLOCK];
    static uint8_t cur;
    static uint32_t prev_n;
    float *dl = mix[cur][0], *dr = mix[cur][1], *sl = mix[cur][2], *sr = mix[cur][3], *rv = mix[cur][4];
    float *ol = mix[cur ^ 1u][0], *or_ = mix[cur ^ 1u][1];
    uint32_t t0, t1;
    float gain = (float)master_q12 / 4096.0f * 8000000.0f;
    const float drm_d = (float)fxp[FX_DRM_D] / 100.0f, drm_r = (float)fxp[FX_DRM_R] / 100.0f;
    float pg[NLANE][2], sd[NML], sv[NML];
    int on2;
    amutes = (uint8_t)(mutes | (solo ? (uint8_t)(~solo & M_ALL) : 0u));
    for (int l = 0; l < NLANE; l++) {                /* each lane's pan: its left and right gains; its sends */
        float p = ((float)lane_pan[l] - 50.0f) / 50.0f;
        static const float LANE_GAIN[NLANE] = {1.0f, 1.0f, 2.8f, 2.2f, 2.2f, 1.0f};   /* one note at a time sits with the chords */
        pg[l][0] = (p > 0.0f ? 1.0f - p : 1.0f) * LANE_GAIN[l];
        pg[l][1] = (p < 0.0f ? 1.0f + p : 1.0f) * LANE_GAIN[l];
        if (l < NML) { sd[l] = (float)*lane_send(l, 0) / 100.0f; sv[l] = (float)*lane_send(l, 1) / 100.0f; }
    }
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    clk_block(n);
    lev_n = 0;                                       /* this block's notes, every lane: */
    lev_live();                                      /* the keys you play (and recording them) */
    follow_block();                                  /* a stop, a mute: the lanes let go */
    clip_block();                                    /* each lane's clip */
    arp_block();                                     /* the ARP: the keys held on it, played or recorded */
    drum_job_n = n;
    plat_cpu2_sync();
    on2 = two_cores && plat_cpu2_on() && plat_cpu2_run(drum_job, 0);
    t0 = plat_ticks24();
    if (on2) {                                       /* the block before: its FX, now, beside the second core */
        float *const *q = (float *const[5]){mix[cur ^ 1u][0], mix[cur ^ 1u][1], mix[cur ^ 1u][2], mix[cur ^ 1u][3], mix[cur ^ 1u][4]};
        if (prev_n != n) for (int b = 0; b < 5; b++) for (uint32_t k = 0; k < n; k++) q[b][k] = 0.0f;   /* (a new length: silence once) */
        fx_process(q[0], q[1], q[2], q[3], q[4], n);
        perf_master(q[0], q[1], n);
    }
    t1 = plat_ticks24(); tm_fx = (t1 - t0) / PLAT_TICKS_PER_US;
    for (uint32_t k = 0; k < n; k++)
        pl[k] = pr[k] = 0.0f;
    pad_render(pl, pr, n);                           /* the intro's chime and bell (pad.c) */
    for (int k = 0; k < 2; k++) lane_render(LANES_CORE1[k], lnb[LANES_CORE1[k]][0], lnb[LANES_CORE1[k]][1], n);
    t0 = plat_ticks24(); tm_l1 = (t0 - t1) / PLAT_TICKS_PER_US;
    if (!on2 || plat_cpu2_wait() != 0)
        drum_job(0);                                 /* one core, or the second dropped it: here */
    tm_wait = (plat_ticks24() - t0) / PLAT_TICKS_PER_US;
    {   /* PUMP: the kicks of this block duck the pad, the bass, the arp and the chords */
        uint16_t kicks[MAX_EV];
        int nk = 0;
        for (uint32_t e = 0; e < ev_n; e++)
            if ((pat.on[D_KICK] >> ev_step[e] & 1u) && !(amutes & M_DRM) && !perf.fill) kicks[nk++] = ev_at[e];
        perf_duck(lnb[LN_PAD][0], lnb[LN_PAD][1], lnb[LN_BASS][0], lnb[LN_BASS][1], lnb[LN_ARP][0], lnb[LN_ARP][1],
                  lnb[LN_CHORD][0], lnb[LN_CHORD][1], kicks, nk, n);
    }
    for (uint32_t k = 0; k < n; k++) {               /* the mix, and what each lane sends to the FX */
        float l0 = pl[k] + dbl[k] * pg[LN_DRUM][0], r0 = pr[k] + dbr[k] * pg[LN_DRUM][1];
        float s0 = dbs[k] * drm_d, s1 = s0, v0 = dbs[k] * drm_r;
        for (int l = 0; l < NML; l++) {
            float a = lnb[l][0][k] * pg[l][0], b = lnb[l][1][k] * pg[l][1];
            l0 += a; r0 += b;
            s0 += a * sd[l]; s1 += b * sd[l];
            v0 += 0.5f * (a + b) * sv[l];
        }
        dl[k] = l0; dr[k] = r0; sl[k] = s0; sr[k] = s1; rv[k] = v0;
    }
    perf_rise(dl, dr, rv, n);                        /* RISE: noise into the mix and the reverb */
    if (!on2) {                                      /* one core: this block's FX, here, and out */
        fx_process(dl, dr, sl, sr, rv, n);
        perf_master(dl, dr, n);                      /* FILTER and TAPE on the finished mix */
        ol = dl; or_ = dr;
    } else cur ^= 1u;                                /* two: out goes the block before (its FX done); this one's next time */
    prev_n = n;
    for (uint32_t k = 0; k < n; k++) {
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * k] = (int32_t)(soft(ol[k] * 1.1f) * gain_now);
        lr[2 * k + 1] = (int32_t)(soft(or_[k] * 1.1f) * gain_now);
    }
}

void app_panic(void)
{
    pad_panic();
    for (int s = 0; s < NDRUM; s++)
        dv[s].on = 0;
    for (int l = 0; l < NML; l++) {
        for (int i = 0; i < NFV; i++) kv[l][i].note = -1;
        for (int i = 0; i < NVL; i++) va_v[l][i].note = -1;
    }
    clk.run = 0;
}

void app_init(void)
{
    pad_init();
    fx_init();
    keys_init();
    lead_init();
    va_init();
    lanes_sound_defaults();
    drum_defaults();
    harmony_defaults();
    groove_load(0);
    two_cores = plat_cpu2_set(1) == 0;
    save_state = 0;                      /* (a restart in the simulator keeps RAM) */
    settings_load();
    if (song_load(set.last_song) != 0)   /* the song last saved, or a new one */
        song_defaults();
}

/* =============================================================== helpers === */
static void num(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do t[n++] = (char)('0' + u % 10u); while ((u /= 10u) && n < 11);
    if (v < 0) *b++ = '-';
    while (n) *b++ = t[--n];
    *b = 0;
}
static void cat(char *d, const char *s) { while (*d) d++; while ((*d++ = *s++)) ; }
static void catn(char *d, int32_t v) { char u[12]; num(v, u); cat(d, u); }

#define C_PINK RGB(255, 46, 151)
#define C_MAG RGB(228, 0, 255)
#define C_CYAN RGB(0, 240, 255)
#define C_ORANGE RGB(255, 138, 31)
#define C_YELLOW RGB(255, 229, 59)
#define C_LAV RGB(201, 184, 240)
#define C_SOFT RGB(150, 140, 190)
#define C_INK RGB(232, 230, 245)
#define C_VIOLET RGB(150, 120, 255)
/* the lanes' colours, and where each one's activity is counted (act_n) */
static const uint16_t LANE_COL[NLANE] = {RGB(150, 120, 255), RGB(228, 0, 255), RGB(0, 240, 255), RGB(255, 229, 59), RGB(255, 138, 31), RGB(255, 46, 151)};
static const uint8_t LANE_ACT[NLANE] = {5, 2, 1, 4, 3, 0};
/* the SOUND page's engines: PAD, BASS, KEYS (the ARP's), LEAD, CHORD; and the engine for a lane (-1: the drums' page) */
static const uint8_t ENG_LANE[5] = {LN_PAD, LN_BASS, LN_ARP, LN_LEAD, LN_CHORD};
static const int8_t LANE_ENG[NLANE] = {4, 0, 1, 2, 3, -1};
static const uint16_t LANE_C[NDRUM] = {RGB(255, 46, 151), RGB(228, 0, 255), RGB(255, 138, 31), RGB(0, 240, 255),
                                       RGB(0, 200, 255), RGB(255, 229, 59), RGB(255, 138, 31), RGB(255, 170, 60),
                                       RGB(255, 90, 170), RGB(255, 229, 59), RGB(0, 240, 255)};

/* a panel of dark glass with a neon edge */
static void glass_panel(int32_t x0, int32_t y0, int32_t w, int32_t h, uint16_t edge)
{
    int32_t er, eg, eb;
    px_unpack(edge, &er, &eg, &eb);
    for (int32_t y = y0; y < y0 + h; y++) {
        if (y < S0 || y >= S0 + SH) continue;
        for (int32_t x = x0; x < x0 + w; x++) {
            int e = y == y0 || y == y0 + h - 1 || x == x0 || x == x0 + w - 1;
            if (e) blend(x, y, er, eg, eb, 230);
            else blend(x, y, 5, 4, 13, 205);
        }
    }
}

static void box(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c, int32_t a)
{
    int32_t r, g, b;
    px_unpack(c, &r, &g, &b);
    for (int32_t j = y; j < y + h; j++)
        for (int32_t i = x; i < x + w; i++)
            blend(i, j, r, g, b, a);
}

static void frame_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c, int32_t a)
{
    box(x, y, w, 1, c, a); box(x, y + h - 1, w, 1, c, a);
    box(x, y + 1, 1, h - 2, c, a); box(x + w - 1, y + 1, 1, h - 2, c, a);
}

/* a small neon knob: a dim ring, the value's arc lit, a dot at its end */
static void mini_knob(int32_t cx, int32_t cy, int32_t r, int32_t v, uint16_t c)
{
    int32_t cr, cg, cb;
    float end = 2.356f + 4.712f * (float)v / 100.0f;
    px_unpack(c, &cr, &cg, &cb);
    for (float a = 2.356f; a <= 7.069f; a += 0.06f) {
        float x = (float)cx + (float)r * fm_cosf(a), y = (float)cy + (float)r * fm_sinf(a);
        if (a <= end) { glow((int32_t)x, (int32_t)y, cr, cg, cb, 256); glow((int32_t)x + 1, (int32_t)y, cr, cg, cb, 90); }
        else blend((int32_t)x, (int32_t)y, 75, 22, 112, 256);
    }
    disc((float)cx + 0.5f + (float)(r - 4) * fm_cosf(end), (float)cy + 0.5f + (float)(r - 4) * fm_sinf(end), 1.6f, 232, 230, 245, 256);
}

/* ================================================================ the UI === */
enum { ST_INTRO, ST_HOME, ST_SEQ, ST_CHORDS, ST_SOUND, ST_FX, ST_ARP, ST_SYS, ST_MIX, ST_SONG, ST_PERF, ST_NOTES };
static struct {
    uint8_t stage, diag, lane, page;              /* page: the grid's knob page (0 TUNE..LEVEL, 1 SNAP..PAN) */
    uint32_t audition_at;
    uint8_t slot, cpage, spage, eng, fpage, apage, prev_stage, set_dirty;
    uint32_t trans_at, frame, glint_at, act_seen[6], act_at[6];
    uint8_t last_chord, sslot, have[NSONG];
    uint32_t save_down;
    uint32_t clear_at;                               /* NOTES: EDIT once, then again within 1.5 s clears the clip */
    uint32_t frame_ms;                               /* the last frame took (SYSTEM) */
    uint8_t dirty;                                   /* a knob, button or key moved: draw now, not at the next frame */
    int8_t koct;                          /* the keys' octave (OCT- / OCT+): -2 .. +2 */
    uint8_t mpage;                        /* the MIX page's knob page */
    int8_t key_lane[NKEYS], key_note[NKEYS];   /* what each key held started (a lane + 1, its note): let go on it */
    uint32_t dimk, midk;                  /* (the keys' lights: glowing, brighter) */                   /* the keys playing the lead (they let go on it, whatever the page) */
    uint32_t rise_t0;                     /* the RISE key went down (0: not held) */                   /* SAVE went down (0: not held, or its hold already acted) */   /* eng: PAD 0, BASS 1, KEYS 2 */   /* the chord slot, the chords' and sound's pages, PAD 0 / BASS 1 */
    uint32_t t0, last_draw, keys, btn;
    uint8_t chime_off, bell1, bell2;
    char msg[2][24];
    uint32_t msg_until;
} ui;

#define T_LOGO 1700u                     /* the logo starts to fall */
#define T_LAND (T_LOGO + 75u * 8u + 220u)   /* the last part has landed */
#define T_TAG (T_LAND + 300u)
#define T_END 5600u                      /* the intro hands over to the home screen */

static void finish_strip(void);
static const char TAGLINE[] = "DREAMWAVE  .  CHILLWAVE  .  SYNTHWAVE";

void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 23u && a && a[i]; i++) ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++) ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    if (ann_on()) {
        char t[52] = "";
        cat(t, ui.msg[0]);
        cat(t, " ");
        cat(t, ui.msg[1]);
        ann_say(t, 0, ANN_NOW);
    }
}

static void intro_start(void)
{
    static const int32_t CHORD[] = {41, 53, 57, 60, 64, 67};     /* Fmaj9: F2, F3 A3 C4 E4 G4 */
    ui.stage = ST_INTRO;
    ui.t0 = plat_ms();
    ui.chime_off = ui.bell1 = ui.bell2 = 0;
    cut_hz = 260.0f;
    for (unsigned i = 0; i < sizeof CHORD / sizeof CHORD[0]; i++)
        pad_on(CHORD[i], 1.4f + 0.15f * (float)i, 3.0f);
}

static void home_start(void)
{
    if (ui.stage == ST_INTRO && !ui.chime_off) {
        pad_all_off(1.2f);
        ui.chime_off = 1;
    }
    cut_hz = 2200.0f;
    ui.stage = ST_HOME;
    if (!save_state) {                                           /* once a start: the boot counted and saved */
        set.boots++;
        save_state = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0 ? 1 : -1;
    }
}

/* -------------------------------------------------------- the home panels */
/* a lane's step k of the bar playing, for its strip: 0 nothing, 1 a hit, 2 a strong one, 3 held on; *h a height (0..9) */
/* a clip's bar showing: the one playing (the first when stopped) */
static int clip_bar_now(int l)
{
    int bars = clip_steps(scene_cur & 3, l) / NSTEP;
    return clk.run && clk.steps > clk_org ? (int)((clk.steps - 1u - clk_org) / NSTEP % (uint32_t)bars) : 0;
}
/* a clip's lowest and highest note (an octave at least), for drawing it */
static void clip_range(int l, int *lo, int *hi)
{
    int a = 127, b = 0, sc = scene_cur & 3;
    for (int i = 0; i < ncn; i++) if (cn_scene(&cn[i]) == sc && cn_lane(&cn[i]) == l) { int n = cn_note(&cn[i]); if (n < a) a = n; if (n > b) b = n; }
    if (a > b) { a = 60; b = 72; }
    if (b - a < 12) { int m = (a + b) / 2; a = m - 6; b = m + 6; }
    *lo = a; *hi = b;
}
/* a lane's step on HOME (this bar of it): 2 a note starts (h: its height 0..9), 3 a note held, 0 nothing */
static int lane_cell(int l, int k, int *h)
{
    *h = 4;
    switch (l) {
    case LN_CHORD: case LN_PAD: case LN_BASS: case LN_ARP: case LN_LEAD: {
        int sc = scene_cur & 3, L = clip_steps(sc, l), s = clip_bar_now(l) * NSTEP + k, kind = 0, lo, hi;
        clip_range(l, &lo, &hi);
        for (int i = 0; i < ncn; i++) {
            const cn_t *c = &cn[i];
            int d;
            if (cn_scene(c) != sc || cn_lane(c) != l) continue;
            d = (s - cn_st(c) + L) % L;
            if (d == 0) { *h = (cn_note(c) - lo) * 9 / (hi - lo); return 2; }
            if (d < cn_len(c)) { kind = 3; *h = (cn_note(c) - lo) * 9 / (hi - lo); }
        }
        return kind;
    }
    default:
        if (pat.on[D_KICK] >> k & 1u) { *h = 0; return 2; }
        if ((pat.on[D_SNARE] | pat.on[D_CLAP]) >> k & 1u) { *h = 5; return 2; }
        for (int d = 0; d < NDRUM; d++) if (pat.on[d] >> k & 1u) { *h = 9; return 1; }
        return 0;
    }
}

static void draw_home_panel(uint32_t now)
{
    char t[48];
    int32_t k;
    /* the top: playing or stopped, the key and tempo (or a message); the scenes */
    if (now < ui.msg_until) {
        cv_text(8, 4, &FONT_XS, ui.msg[0], C_YELLOW);
        cv_text(12 + text_w(&FONT_XS, ui.msg[0]), 4, &FONT_XS, ui.msg[1], C_INK);
    } else {
        cv_text(8, 4, &FONT_XS, clk.run ? "PLAYING" : "STOPPED", clk.run ? C_CYAN : C_SOFT);
        t[0] = 0; cat(t, NOTE_NAME[hx.key]); cat(t, " . "); catn(t, tempo.bpm);
        if (ui.koct) { cat(t, " . OCT "); if (ui.koct > 0) cat(t, "+"); catn(t, ui.koct); }
        cv_text(70, 4, &FONT_XS, t, C_LAV);
    }
    for (k = 0; k < NSCENE; k++) {                                /* the scenes: this one lit, the next one blinking */
        int32_t x = 145 + k * 23, y = 4;
        char sc[2] = {(char)('A' + k), 0};
        int on = k == scene_cur, next = k == scene_next && (now / 200u) & 1u;
        if (on || next) box(x, y, 19, 14, next ? C_YELLOW : C_MAG, 256);
        else frame_rect(x, y, 19, 14, RGB(75, 22, 112), 256);
        cv_text(x + (19 - text_w(&FONT_XS, sc)) / 2, y - 1, &FONT_XS, sc, on || next ? RGB(5, 4, 13) : C_LAV);
    }
    glass_panel(6, 24, 228, 212, C_MAG);
    for (int l = 0; l < NLANE; l++) {                            /* the lanes */
        int32_t y = 28 + l * 34, r, g, b;
        uint16_t c = LANE_COL[l];
        int sel = l == lane_sel, heard = lane_heard(l), muted = mutes & LANE_BIT[l], solod = solo & LANE_BIT[l];
        uint32_t age = now - ui.act_at[LANE_ACT[l]];
        px_unpack(c, &r, &g, &b);
        if (sel) { box(9, y, 222, 32, c, 34); frame_rect(9, y, 222, 32, c, 256); }
        box(10, y + 2, 3, 28, c, heard ? (age < 200u ? 256 : 170) : 50);
        cv_text(17, y + 1, &FONT_XS, LANE_NAME[l], heard ? c : RGB(90, 76, 130));
        t[0] = 0;                                                 /* under the name: its rhythm, the CHORD lane its chord */
        if (l < NML) cat(t, lane_preset_name(l));                  /* its sound */
        else cat(t, KIT_NAME[drm.kit]);
        t[9] = 0;
        cv_text(17, y + 15, &FONT_XS, t, heard ? C_SOFT : RGB(75, 60, 110));
        for (k = 0; k < NSTEP; k++) {                             /* its bar: 16 steps, the playhead brighter */
            int32_t x = 80 + k * 8, h, kind = lane_cell(l, k, &h), ph = clk.run && clk.step == k;
            int32_t a = heard ? (ph ? 256 : 190) : 60;
            box(x, y + 28, 6, 1, (k & 3) == 0 ? RGB(75, 22, 112) : RGB(42, 14, 74), 256);
            if (ph) box(x, y + 3, 6, 26, c, heard ? 40 : 14);
            if (kind == 3) box(x - 2, y + 24 - h * 2, 8, 2, c, a * 3 / 4);
            else if (kind) {
                int32_t hh = kind == 2 ? 6 : 4;
                box(x, y + 26 - h * 2 - hh, 6, hh, c, a);
                if (ph && heard) for (int q = 1; q < 3; q++) box(x, y + 26 - h * 2 - hh - q, 6, 1, c, 120 / q);
            }
        }
        if (solod) { box(212, y + 4, 15, 12, C_YELLOW, 256); cv_text(215, y + 3, &FONT_XS, "S", RGB(5, 4, 13)); }
        if (muted) { frame_rect(212, y + 17, 15, 12, RGB(110, 96, 150), 256); cv_text(215, y + 16, &FONT_XS, "M", C_SOFT); }
    }
}

/* -------------------------------------------------------- the planet scene */
static void draw_scene(uint32_t t, uint32_t now, int home)
{
    static uint32_t kicks_seen, kick_at;
    float light = home ? 1.0f : ease_out(ramp(t, 0, 900));
    float pulse, glint = home ? fm_clampf(1.0f - (float)(now - ui.glint_at) / 300.0f, 0.0f, 1.0f)   /* a chord change */
                              : fm_clampf(1.0f - fm_fabsf((float)t - (float)T_LAND) / 260.0f, 0.0f, 1.0f);
    float shine = t > T_LAND ? -30.0f + (float)(t - T_LAND) * 0.42f : -100.0f;
    uint32_t tl = t > T_LOGO ? t - T_LOGO : 0;
    if (kick_count != kicks_seen) { kicks_seen = kick_count; kick_at = now; }
    pulse = clk.run ? fm_clampf(1.0f - (float)(now - kick_at) / 180.0f, 0.0f, 1.0f) : 0.0f;
    grid_phase = clk.run ? clk_beat_phase() : -1.0f;
    if (home) {
        shine = -30.0f + (float)(now % 6000u) * 0.42f;            /* the shine comes round every 6 s */
        tl = 100000u;
    }
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0;
        cv_y0 = 0;
        cv_y1 = SH;
        draw_background(light);
        draw_stars(now, light);
        draw_moons(now, home ? 1.0f : ramp(t, 900, 900));
        draw_sun(now, home ? 1.0f : ramp(t, 250, 1500), pulse);
        draw_land(MTN, 13, 11, 16, 51, home ? 1.0f : ramp(t, 900, 700));
        draw_grid(now, home ? 1.0f : ramp(t, 350, 500), home ? 1.0f : ramp(t, 350, 1100));
        draw_land(RIDGE, 8, 5, 4, 13, home ? 1.0f : ramp(t, 1100, 600));
        draw_astronaut(home ? 1.0f : ramp(t, 1200, 700), glint);
        if (tl && !home)
            draw_logo((SW - LOGO_W) / 2, 6, (int32_t)tl, shine, 1.0f);
        if (!home) {
            uint32_t n = t > T_TAG ? (t - T_TAG) / 28u : 0u;
            if (n) {                                             /* the tagline types itself out */
                char s[sizeof TAGLINE];
                uint32_t k;
                for (k = 0; k < n && k < sizeof TAGLINE - 1u; k++) s[k] = TAGLINE[k];
                s[k] = 0;
                cv_text((SW - text_w(&FONT_XS, TAGLINE)) / 2, 50, &FONT_XS, s, C_CYAN);
            }
            if (t > 4000u && (now / 450u) & 1u)
                text_c(224, &FONT_XS, "PRESS ANY KEY", C_YELLOW);
            if (t > T_TAG)
                cv_text(SW - 6 - text_w(&FONT_XS, "V" DREAM_VERSION), 224, &FONT_XS, "V" DREAM_VERSION, RGB(110, 96, 150));
        } else {
            draw_home_panel(now);                                 /* HOME: the lanes, the planet behind them */
        }
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* --------------------------------------------------------- the drum grid */
#define GX 31                            /* the grid's left edge, its rows, its cells */
#define GY 40
#define GROW 14
#define GCELL 13
static const stop_t SEQ_SKY[] = {{0, 5, 4, 13}, {150, 42, 14, 74}, {256, 122, 28, 110}};

/* the strip's last touch: CRT scanlines (every other row a little darker), and for 220 ms after a page change a
 * glitch: some rows pushed sideways and tinted */
static void input(void);
static uint8_t strip_poll;                           /* drawing a frame: read the keys between its strips */
static void finish_strip(void)
{
    uint32_t now, since;
    if (strip_poll) input();                          /* a frame takes a while with the audio busy: the keys can't wait for it */
    now = plat_ms(); since = now - ui.trans_at;
    if (set.scan)
        for (int32_t y = S0 | 1; y < S0 + SH; y += 2)
            for (int32_t x = 0; x < SW; x++) {
                uint16_t c = swap16(*pix(x, y));
                uint32_t r = c >> 11, g = (c >> 5) & 63u, b = c & 31u;
                r -= r >> 3; g -= g >> 3; b -= b >> 3;
                *pix(x, y) = swap16((uint16_t)(r << 11 | g << 5 | b));
            }
    if (since < 220u) {
        int32_t k = (int32_t)(220u - since) * 7 / 220;
        for (int32_t y = S0; y < S0 + SH; y++) {
            uint32_t h = (uint32_t)y * 2654435761u ^ ui.frame * 40503u;
            int32_t dx;
            uint16_t row[SW];
            if ((int32_t)(h >> 27) >= k) continue;
            dx = (int32_t)((h >> 8) % 17u) - 8;
            for (int32_t x = 0; x < SW; x++) row[x] = *pix((x - dx + SW) % SW, y);
            for (int32_t x = 0; x < SW; x++) *pix(x, y) = row[x];
            for (int32_t x = 0; x < SW; x++)
                if ((h >> 3) & 1u) glow(x, y, 0, 120, 140, 60); else glow(x, y, 140, 20, 80, 60);
        }
    }
}

static void header(int title, uint16_t tc, const char *sub);
static void draw_seq(uint32_t now)
{
    char t[48];
    (void)now;
    for (S0 = 0; S0 < 240; S0 += SH) {
        int32_t s, k;
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0;
        cv_y0 = 0;
        cv_y1 = SH;
        t[0] = 0; cat(t, GROOVE[tempo.groove].name); cat(t, "  .  "); catn(t, tempo.bpm); cat(t, " BPM");
        header(T_DRUMS, C_PINK, t);
        if (clk.run)                                              /* the playhead */
            box(GX + clk.step * GCELL - 1, GY - 2, GCELL, NDRUM * GROW + 2, C_CYAN, 46);
        for (s = 0; s < NDRUM; s++) {
            int32_t ry = GY + s * GROW;
            uint16_t lc = LANE_C[s];
            if (s == ui.lane) {
                box(0, ry - 2, SW, GROW, RGB(42, 14, 74), 200);
                box(0, ry - 2, 3, GROW, lc, 256);
            }
            cv_text(6, ry - 1, &FONT_XS, DRUM_SHORT[s], s == ui.lane ? C_INK : lc);
            for (k = 0; k < NSTEP; k++) {
                int32_t cx = GX + k * GCELL, cy = ry;
                int on = pat.on[s] >> k & 1u, acc = pat.acc[s] >> k & 1u, here = clk.run && clk.step == k;
                if (on) {
                    box(cx, cy, 10, 11, lc, acc ? 256 : 160);
                    if (here || acc) frame_rect(cx - 1, cy - 1, 12, 13, here ? C_INK : lc, here ? 220 : 90);
                } else {
                    frame_rect(cx, cy, 10, 11, (k & 3) == 0 ? RGB(75, 22, 112) : RGB(46, 35, 80), 256);
                }
            }
        }
        if (S0 + SH > 196) {                                      /* the footer: the selected drum's four knobs */
            const uint8_t *u = drm.par[drm.kit][ui.lane];
            box(0, 196, SW, 1, RGB(75, 22, 112), 256);
            for (k = 0; k < 4; k++) {
                int pi = ui.page * 4 + k;
                int32_t cx = 12 + k * 57, cy = 220;
                mini_knob(cx, cy, 9, u[pi], LANE_C[ui.lane]);
                cv_text(cx + 13, 201, &FONT_XS, PAR_NAME[pi], C_LAV);
                t[0] = 0; catn(t, u[pi]);
                cv_text(cx + 13, 216, &FONT_XS, t, C_INK);
            }
            box(228, 234, 4, 3, ui.page ? RGB(75, 22, 112) : C_INK, 256);   /* the page: two dots */
            box(234, 234, 4, 3, ui.page ? C_INK : RGB(75, 22, 112), 256);
        }
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* ----------------------------------------------- the screens' common parts */
/* a page title in the logo's lettering: chrome from white through cyan to a dark line, then pink to gold, on a glow */
static void draw_title(int32_t x0, int32_t y0, int ti, uint16_t glow_c)
{
    int32_t gr_, gg, gb, w = TITLE_W[ti];
    const uint8_t *ink = TITLE_INK + TITLE_OFF[ti], *gl = TITLE_GLOW + TITLE_OFF[ti];
    px_unpack(glow_c, &gr_, &gg, &gb);
    for (int32_t y = 0; y < TITLE_H; y++) {
        int32_t sy = y0 + y, r, g, b;
        if (sy < S0 || sy >= S0 + SH) continue;
        grad(CHROME, 8, (y - 3) * 256 / (TITLE_H - 6), &r, &g, &b);
        for (int32_t x = 0; x < w; x++) {
            int32_t i = y * w + x, ga = nib(gl, i), ia = nib(ink, i);
            if (ga) glow(x0 + x, sy, gr_, gg, gb, ga * 12);
            if (ia) blend(x0 + x, sy, r, g, b, ia * 17);
        }
    }
}

static void header(int title, uint16_t tc, const char *sub)
{
    int32_t y, x, r, g, b;
    for (y = S0; y < S0 + SH; y++) {                               /* night over the page */
        if (y < 38) grad(SEQ_SKY, 3, y * 256 / 38, &r, &g, &b);
        else { r = 5; g = 4; b = 13; }
        for (x = 0; x < SW; x++) *pix(x, y) = swap16(pack_dither(x, y, r, g, b));
    }
    if (S0 != 0)
        return;
    for (y = 6; y < 37; y++)                                       /* a small striped sun */
        for (x = 196; x < 236; x++) {
            float dx = (float)x + 0.5f - 216.0f, dy = (float)y + 0.5f - 37.0f, d = fm_sqrtf(dx * dx + dy * dy);
            int32_t sr, sg, sb;
            grad(SUN, 3, (y - 17) * 256 / 20, &sr, &sg, &sb);
            if (d < 20.0f && !(y > 25 && (y - 25) % 4 < 1 + (y - 25) / 4)) blend(x, y, sr, sg, sb, 256);
        }
    box(0, 37, SW, 1, tc, 256);
    draw_title(5, 0, title, tc);
    cv_text(10 + TITLE_W[title], 5, &FONT_XS, clk.run ? "PLAYING" : "STOPPED", clk.run ? C_CYAN : C_SOFT);
    if (plat_ms() < ui.msg_until) {
        cv_text(8, 22, &FONT_XS, ui.msg[0], C_YELLOW);
        cv_text(12 + text_w(&FONT_XS, ui.msg[0]), 22, &FONT_XS, ui.msg[1], C_INK);
    } else {
        cv_text(8, 22, &FONT_XS, sub, C_LAV);
    }
}

/* four knobs along the foot: names, positions 0..100, the values as text; the page as dots */
static void footer(const char *const nm[4], const int32_t pos[4], char val[4][12], uint16_t c, int page, int npages)
{
    if (S0 + SH <= 196)
        return;
    box(0, 196, SW, 1, RGB(75, 22, 112), 256);
    for (int k = 0; k < 4; k++) {
        int32_t cx = 11 + k * 56;
        mini_knob(cx, 220, 9, pos[k], c);
        cv_text(cx + 13, 201, &FONT_XS, nm[k], C_LAV);
        cv_text(cx + 13, 216, &FONT_XS, val[k], C_INK);
    }
    for (int p = 0; p < npages; p++)
        box(240 - 6 * (npages - p) - 2, 234, 4, 3, p == page ? C_INK : RGB(75, 22, 112), 256);
}

/* ------------------------------------------------------------ the chords */
static void chord_knobs(const char **nm, int32_t *pos, char val[4][12])
{
    const chord_t *c = &hx.ch[ui.slot];
    for (int k = 0; k < 4; k++) val[k][0] = 0;
    if (ui.cpage == 0) {
        nm[0] = "ROOT"; nm[1] = "TYPE"; nm[2] = "VOICE"; nm[3] = "KEY";
        cat(val[0], NOTE_NAME[(hx.key + c->root) % 12u]); pos[0] = c->root * 100 / 11;
        cat(val[1], c->q == Q_MAJ ? "maj" : Q_NAME[c->q]); pos[1] = c->q * 100 / (NQ - 1);
        cat(val[2], VOICING_NAME[hx.voicing]); pos[2] = hx.voicing * 50;
        cat(val[3], NOTE_NAME[hx.key]); pos[3] = hx.key * 100 / 11;
    } else {
        nm[0] = "BASS"; nm[1] = "PAD"; nm[2] = "STABS"; nm[3] = "LENGTH";
        cat(val[0], BPAT[arr.bpat].tag); pos[0] = arr.bpat * 100 / (NBPAT - 1);
        cat(val[1], RPAT[arr.rpat].tag); pos[1] = arr.rpat * 100 / (NRPAT - 1);
        cat(val[2], CPAT[cpat % NCPAT].tag); pos[2] = cpat * 100 / (NCPAT - 1);
        catn(val[3], hx.len); pos[3] = hx.len == 8 ? 100 : 0;
    }
}

static void draw_chords(void)
{
    char t[48], val[4][12];
    const char *nm[4];
    int32_t pos[4];
    int8_t notes[5];
    int nn, playing = clk.run || audition_req >= 0;
    {   /* the voicing shown: the chord playing, else the slot selected (worked out without moving the voice leading) */
        int8_t keep[5]; int kn = vl_np;
        for (int i = 0; i < 5; i++) keep[i] = vl_prev[i];
        nn = voice_chord(&hx.ch[playing ? chord_now : ui.slot], notes);
        for (int i = 0; i < 5; i++) vl_prev[i] = keep[i];
        vl_np = kn;
    }
    chord_knobs(nm, pos, val);
    t[0] = 0; cat(t, "KEY "); cat(t, NOTE_NAME[hx.key]); cat(t, "  .  "); cat(t, PROG[hx.prog].name);
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(T_CHORDS, C_MAG, t);
        for (int i = 0; i < 8; i++) {                             /* the cards */
            int32_t x = 6 + (i % 4) * 58, y = 42 + (i / 4) * 56, w = 54, h = 50;
            int used = i < hx.len, on = playing && i == chord_now, sel = i == ui.slot;
            char nmc[12], num_[4] = {(char)('1' + i), 0};
            chord_name(&hx.ch[i], nmc);
            if (on) box(x, y, w, h, C_MAG, 230);
            else box(x, y, w, h, RGB(42, 14, 74), used ? 200 : 90);
            frame_rect(x, y, w, h, sel ? C_YELLOW : on ? C_PINK : RGB(75, 22, 112), 256);
            if (sel) frame_rect(x + 1, y + 1, w - 2, h - 2, C_YELLOW, 120);
            cv_text(x + 4, y + 2, &FONT_XS, num_, used ? C_SOFT : RGB(75, 22, 112));
            cv_text(x + (w - text_w(&FONT_B, nmc)) / 2, y + 22, &FONT_B, nmc, !used ? RGB(75, 22, 112) : on ? RGB(5, 4, 13) : C_INK);
        }
        if (S0 + SH > 158) {                                     /* the voicing on a keyboard, C3 .. B5 */
            static const int8_t WK[7] = {0, 2, 4, 5, 7, 9, 11};
            for (int o = 0; o < 3; o++)
                for (int w = 0; w < 7; w++) {
                    int note = 48 + o * 12 + WK[w], lit = 0;
                    int32_t x = 15 + (o * 7 + w) * 10;
                    for (int i = 0; i < nn; i++) lit |= notes[i] == note;
                    box(x, 160, 9, 30, lit ? C_CYAN : RGB(200, 196, 226), lit ? 256 : 70);
                }
            for (int o = 0; o < 3; o++)
                for (int b = 0; b < 5; b++) {
                    static const int8_t BK[5] = {1, 3, 6, 8, 10}, BX[5] = {0, 1, 3, 4, 5};
                    int note = 48 + o * 12 + BK[b], lit = 0;
                    int32_t x = 15 + (o * 7 + BX[b]) * 10 + 6;
                    for (int i = 0; i < nn; i++) lit |= notes[i] == note;
                    box(x, 160, 7, 18, lit ? C_PINK : RGB(5, 4, 13), 256);
                }
        }
        footer(nm, pos, val, C_MAG, ui.cpage, 2);
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* ------------------------------------------------------------- the sound */
/* a control's value as it shows: its name for it, or a number (centred, octaves, semitones, voices); and where
 * its knob points (0..100) */
static void ctl_text(const vparam_t *d, uint8_t v, char *out, int32_t *pos)
{
    out[0] = 0;
    *pos = d->max ? v * 100 / d->max : 0;
    if (d->labels) { cat(out, d->labels[v % (d->max + 1u)]); return; }
    switch (d->show) {
    case 1: if (v > 50) cat(out, "+"); catn(out, (int32_t)v - 50); break;
    case 2: if (v > 2) cat(out, "+"); catn(out, (int32_t)v - 2); break;
    case 3: if (v > 24) cat(out, "+"); catn(out, (int32_t)v - 24); break;
    case 4: catn(out, (int32_t)v + 1); break;
    default: catn(out, v);
    }
}
static int lane_npage(int l) { return lane_nctl(l) / 4; }
static int sound_lane(void) { return ENG_LANE[ui.eng % 5u]; }

static void sound_knobs(const char **nm, int32_t *pos, char val[4][12])
{
    int l = sound_lane();
    for (int k = 0; k < 4; k++) {
        int pi = (ui.spage % lane_npage(l)) * 4 + k;
        const vparam_t *d = lane_ctl_desc(l, pi);
        nm[k] = d->name;
        ctl_text(d, *lane_ctl(l, pi), val[k], &pos[k]);
    }
}

/* the SOUND page: one lane's sound, either engine; the scope above, the amp envelope as a ridge below */
static void draw_sound(void)
{
    static const stop_t RIDGE_SKY[] = {{0, 11, 16, 51}, {256, 75, 22, 112}};
    static const uint8_t TITLE[5] = {T_PAD, T_BASS, T_ARP, T_LEAD, T_CHORDS};
    char t[48], val[4][12];
    const char *nm[4];
    int32_t pos[4];
    int l = sound_lane(), fm = lane_eng[l] == E_FM, pg = ui.spage % lane_npage(l);
    uint16_t ec = LANE_COL[l];
    float a, d, su, re;
    if (fm) { const uint8_t *p = lane_fm[l].p; a = p[FP_ATK]; d = p[FP_D1]; su = p[FP_S1]; re = p[FP_REL]; }
    else { const uint8_t *p = lane_va[l].p; a = p[VP_AA]; d = p[VP_AD]; su = p[VP_AS]; re = p[VP_AR]; }
    float x1 = 14.0f + a * 0.6f, x2 = x1 + 10.0f + d * 0.5f, x3 = x2 + 40.0f, x4 = fm_minf(x3 + 10.0f + re * 0.9f, 226.0f);
    float ytop = 132.0f, ybot = 188.0f, ys = ybot - (ybot - ytop) * su / 100.0f;
    sound_knobs(nm, pos, val);
    t[0] = 0;
    cat(t, fm ? "FM " : "AN "); cat(t, lane_preset_name(l)); if (LEDIT(l)) cat(t, "*");
    cat(t, "  .  "); cat(t, lane_page_name(l, pg));
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(TITLE[ui.eng % 5u], ec, t);
        if (S0 < 124) {                                           /* the scope: the lane's last sound */
            const float *sc = lane_scope[l];
            float pk = 0.02f, g;
            int32_t er, eg, eb;
            for (int i = 0; i < 120; i++) pk = fm_maxf(pk, fm_fabsf(sc[i]));
            g = 30.0f / pk;                                       /* scaled to fit, as a scope would */
            frame_rect(8, 42, 224, 76, RGB(75, 22, 112), 256);
            for (int gx = 1; gx < 8; gx++) box(8 + gx * 28, 43, 1, 74, RGB(30, 22, 56), 256);
            box(9, 80, 222, 1, RGB(46, 35, 80), 256);
            px_unpack(ec, &er, &eg, &eb);
            for (int i = 1; i < 110; i++) {
                float y0 = 80.0f - fm_clampf(sc[i + 4] * g, -34.0f, 34.0f), y1 = 80.0f - fm_clampf(sc[i + 5] * g, -34.0f, 34.0f);
                wu_line(10.0f + (float)(i - 1) * 2.0f, y0, 10.0f + (float)i * 2.0f, y1, er, eg, eb, 256);
                wu_line(10.0f + (float)(i - 1) * 2.0f, y0 + 1.0f, 10.0f + (float)i * 2.0f, y1 + 1.0f, er, eg, eb, 70);
            }
        }
        if (S0 + SH > 124) {                                      /* the envelope: a ridge at sunset */
            int32_t y, x;
            for (y = 124; y < 192; y++) {
                int32_t r, g, b;
                grad(RIDGE_SKY, 2, (y - 124) * 256 / 68, &r, &g, &b);
                for (x = 8; x < 232; x++) blend(x, y, r, g, b, 256);
            }
            for (y = 150; y < 192; y++)                           /* the sun behind it */
                for (x = 160; x < 232; x++) {
                    float dx = (float)x - 196.0f, dy = (float)y - 192.0f;
                    int32_t sr, sg, sb;
                    grad(SUN, 3, (y - 152) * 256 / 40, &sr, &sg, &sb);
                    if (dx * dx + dy * dy < 1100.0f && !(y > 172 && (y - 172) % 5 < 1 + (y - 172) / 6)) blend(x, y, sr, sg, sb, 256);
                }
            for (x = 8; x < 232; x++) {
                float fx = (float)x, top;
                if (fx < 14.0f || fx > x4) continue;
                top = fx < x1 ? ybot - (ybot - ytop) * (fx - 14.0f) / (x1 - 14.0f + 0.01f)
                    : fx < x2 ? ytop + (ys - ytop) * (fx - x1) / (x2 - x1)
                    : fx < x3 ? ys : ys + (ybot - ys) * (fx - x3) / (x4 - x3 + 0.01f);
                for (y = (int32_t)top + 1; y < 191; y++) blend(x, y, 26, 8, 46, 240);
                glow(x, (int32_t)top, (ec >> 11) * 8, ((ec >> 5) & 63) * 4, (ec & 31) * 8, 256);
            }
            box(8, 191, 224, 1, C_PINK, 256);
        }
        footer(nm, pos, val, ec, pg, lane_npage(l));
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* --------------------------------------------------------------- the arp */
static void arp_knobs(const char **nm, int32_t *pos, char val[4][12])
{
    for (int k = 0; k < 4; k++) val[k][0] = 0;
    if (ui.apage == 0) {
        nm[0] = "MODE"; nm[1] = "RATE"; nm[2] = "OCTAVE"; nm[3] = "GATE";
        cat(val[0], AM_NAME[arp.mode]); pos[0] = arp.mode * 100 / (NAM - 1);
        cat(val[1], AR_NAME[arp.rate]); pos[1] = arp.rate * 50;
        catn(val[2], arp.oct); pos[2] = (arp.oct - 1) * 50;
        catn(val[3], arp.gate); pos[3] = arp.gate;
    } else {
        uint8_t *tone = lane_eng[LN_ARP] == E_FM ? &lane_fm[LN_ARP].p[FP_BRIGHT] : &lane_va[LN_ARP].p[VP_CUT];
        nm[0] = "SOUND"; nm[1] = "LOW"; nm[2] = "TONE"; nm[3] = "LEVEL";
        catn(val[0], LPN(LN_ARP) + 1); pos[0] = LPN(LN_ARP) * 100 / (lane_npreset(LN_ARP) - 1);
        cat(val[1], NOTE_NAME[arp.base % 12]); catn(val[1], arp.base / 12 - 1); pos[1] = (arp.base - 36) * 100 / 48;
        catn(val[2], *tone); pos[2] = *tone;
        catn(val[3], *lane_level(LN_ARP)); pos[3] = *lane_level(LN_ARP);
    }
}

static void draw_arp(void)
{
    char t[48], val[4][12];
    const char *nm[4];
    int32_t pos[4];
    uint32_t now_step = clk.steps;
    arp_knobs(nm, pos, val);
    t[0] = 0; cat(t, lane_preset_name(LN_ARP)); cat(t, "  .  "); cat(t, AM_NAME[arp.mode]); cat(t, " "); cat(t, AR_NAME[arp.rate]);
    if (arp_held) cat(t, "  .  HELD");
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(T_ARP, C_YELLOW, t);
        {   /* the last two bars as a piano roll: a lane a semitone over three octaves, the notes as glowing bars */
            int32_t y0 = 44, h = 144, lo = arp.base - 2, span = 12 * arp.oct + 4;
            for (int b = 0; b <= 32; b += 4)
                box(8 + b * 7, y0, 1, h, (b & 15) == 0 ? RGB(75, 22, 112) : RGB(36, 26, 64), 256);
            for (int nn = 0; nn < span; nn += 12)
                box(8, y0 + h - (nn + 2) * h / span, 224, 1, RGB(46, 35, 80), 256);
            for (uint32_t k = 0; k < 32u && k < arp_hist_w; k++) {
                uint32_t idx = (arp_hist_w - 1u - k) % 32u;
                int32_t age = (int32_t)(now_step - arp_hist_t[idx]);
                int32_t x = 8 + (32 - age) * 7, y = y0 + h - (arp_hist_note[idx] - lo) * h / span;
                int32_t a = age < 2 ? 256 : 256 - age * 7;
                if (age < 0 || age > 32 || y < y0 || y > y0 + h) continue;
                box(x, y - 2, 6, 4, C_YELLOW, a);
                frame_rect(x - 1, y - 3, 8, 6, C_ORANGE, a / 3);
            }
            box(8 + 32 * 7, y0, 1, h, C_CYAN, 200);              /* now */
        }
        footer(nm, pos, val, C_YELLOW, ui.apage, 2);
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* ---------------------------------------------------------------- the FX */
static void fx_knobs(const char **nm, int32_t *pos, char val[4][12])
{
    for (int k = 0; k < 4; k++) {
        int pi = ui.fpage * 4 + k;
        nm[k] = FX_NAME[pi];
        val[k][0] = 0;
        if (pi == FX_DTIME) { cat(val[k], DTIME_NAME[fxp[pi] % NDTIME]); pos[k] = fxp[pi] * 100 / (NDTIME - 1); }
        else if (pi == FX_X) { cat(val[k], "-"); pos[k] = 0; }
        else { catn(val[k], fxp[pi]); pos[k] = fxp[pi]; }
    }
}

static void draw_fx(void)
{
    char t[48], val[4][12];
    const char *nm[4];
    int32_t pos[4];
    fx_knobs(nm, pos, val);
    t[0] = 0; cat(t, FX_PAGE[ui.fpage]); cat(t, "  .  NIGHT "); catn(t, fxp[FX_NIGHT]);
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(T_FX, C_CYAN, t);
        {   /* the vectorscope: the master's left against its right, turned 45 degrees, in a neon ring */
            float cx = 120.0f, cy = 116.0f, rad = 74.0f;
            for (float a = 0.0f; a < 6.2831853f; a += 0.02f) {
                glow((int32_t)(cx + rad * fm_cosf(a)), (int32_t)(cy + rad * fm_sinf(a)), 75, 22, 112, 256);
                glow((int32_t)(cx + rad * 0.5f * fm_cosf(a)), (int32_t)(cy + rad * 0.5f * fm_sinf(a)), 42, 14, 74, 256);
            }
            wu_line(cx - rad, cy, cx + rad, cy, 46, 35, 80, 256);
            wu_line(cx, cy - rad, cx, cy + rad, 46, 35, 80, 256);
            for (uint32_t i = 1; i < 96u; i++) {
                uint32_t a0 = (scope_m + i - 1u) % 96u, a1 = (scope_m + i) % 96u;
                float g = 260.0f;
                float x0 = cx + fm_clampf((scope_lr[1][a0] - scope_lr[0][a0]) * g, -rad, rad);
                float y0 = cy - fm_clampf((scope_lr[0][a0] + scope_lr[1][a0]) * g, -rad, rad);
                float x1 = cx + fm_clampf((scope_lr[1][a1] - scope_lr[0][a1]) * g, -rad, rad);
                float y1 = cy - fm_clampf((scope_lr[0][a1] + scope_lr[1][a1]) * g, -rad, rad);
                int32_t k = (int32_t)(i * 256u / 96u);
                wu_line(x0, y0, x1, y1, 0, 240, 255, k);
                wu_line(x0 + 1.0f, y0, x1 + 1.0f, y1, 228, 0, 255, k / 3);
            }
        }
        footer(nm, pos, val, C_CYAN, ui.fpage, NFXPAGE);
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* ------------------------------------------------------------------ MIX */
static void big_knob(float cx, float cy, float rad, int32_t v, uint16_t c, int bipolar);
/* NOTES: a melodic lane's clip as a piano roll, its bars across, the playhead; REC blinking when it records */
static void draw_notes(void)
{
    static const uint8_t TITLE_OF[NLANE] = {T_CHORDS, T_PAD, T_BASS, T_ARP, T_LEAD, T_DRUMS};
    int l = lane_sel, sc = scene_cur & 3, L = clip_steps(sc, l), lo, hi, n = clip_count(sc, l);
    uint16_t c = LANE_COL[l];
    char t[48], val[4][12];
    const char *nm[4] = {"BARS", "-", "-", "-"};
    int32_t pos[4] = {L == 128 ? 100 : L == 64 ? 67 : L == 32 ? 33 : 0, 0, 0, 0};
    uint32_t play = clk.run && clk.steps > clk_org ? (clk.steps - 1u - clk_org) % (uint32_t)L : 0xFFFFu;
    float sw = 224.0f / (float)L;
    clip_range(l, &lo, &hi);
    for (int k = 0; k < 4; k++) val[k][0] = 0;
    catn(val[0], L / NSTEP); cat(val[1], "-"); cat(val[2], "-"); cat(val[3], "-");
    if (l == LN_ARP) { nm[1] = "MODE"; nm[2] = "RATE"; val[1][0] = val[2][0] = 0; cat(val[1], AM_NAME[arp.mode % NAM]); cat(val[2], AR_NAME[arp.rate % NAR]); pos[1] = arp.mode * 100 / (NAM - 1); pos[2] = arp.rate * 50; }
    t[0] = 0;
    if (rec.on && rec.lane == l) cat(t, "REC . ");
    if (clk.run && clk.steps <= clk_org) { cat(t, "COUNT-IN "); catn(t, 4 - (int)(clk.steps - 1u) / 4); cat(t, " . "); }
    catn(t, n); cat(t, n == 1 ? " NOTE" : " NOTES"); cat(t, " . SCENE "); { char s2[2] = {(char)('A' + sc), 0}; cat(t, s2); }
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(TITLE_OF[l], c, t);
        if (S0 < 200 && S0 + SH > 40) {
            for (int b = 0; b <= L / NSTEP; b++) box(8 + (int32_t)((float)(b * NSTEP) * sw), 44, 1, 150, RGB(75, 22, 112), 256);   /* the bars */
            for (int p = lo; p <= hi; p++)                              /* the black keys' rows, darker */
                if ((1 << (p % 12)) & 0x54A) box(8, 190 - (p - lo) * 146 / (hi - lo + 1) - 146 / (hi - lo + 1), 224, 146 / (hi - lo + 1), RGB(14, 10, 30), 256);
            if (play != 0xFFFFu) box(8 + (int32_t)((float)play * sw), 44, (int32_t)sw + 1, 150, c, 45);
            for (int i = 0; i < ncn; i++) {
                const cn_t *q = &cn[i];
                int32_t x, w, y, hgt = 146 / (hi - lo + 1);
                if (cn_scene(q) != sc || cn_lane(q) != l) continue;
                x = 8 + (int32_t)((float)cn_st(q) * sw);
                w = (int32_t)((float)cn_len(q) * sw) - 1;
                if (x + w > 232) w = 232 - x;
                y = 190 - (cn_note(q) - lo) * 146 / (hi - lo + 1) - hgt;
                box(x, y, w < 2 ? 2 : w, hgt < 3 ? 3 : hgt, c, 230);
                box(x, y, 2, hgt < 3 ? 3 : hgt, C_INK, 256);
            }
            if (!n) cv_text(120 - text_w(&FONT_XS, "REC TO RECORD, SEL+REC UNDO") / 2, 110, &FONT_XS, "REC TO RECORD, SEL+REC UNDO", C_SOFT);
        }
        footer(nm, pos, val, c, 0, 1);
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

static void draw_mix(uint32_t now)
{
    static const uint8_t TITLE_OF[NLANE] = {T_CHORDS, T_PAD, T_BASS, T_ARP, T_LEAD, T_DRUMS};
    int l = lane_sel;
    uint16_t c = LANE_COL[l];
    char t[48];
    int32_t mv[4] = {*lane_level(l), lane_pan[l], *lane_send(l, 0), *lane_send(l, 1)};
    t[0] = 0;
    cat(t, lane_heard(l) ? "MIX" : solo ? "MIX . NOT IN THE SOLO" : "MIX . MUTED");
    if (solo & LANE_BIT[l]) cat(t, " . SOLO");
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(TITLE_OF[l], c, t);
        for (int k = 0; k < NLANE; k++) {                         /* the lanes: SELECT moves along them */
            int32_t x = 6 + k * 38, y = 42;
            if (k == l) box(x, y, 35, 15, LANE_COL[k], 256);
            else frame_rect(x, y, 35, 15, lane_heard(k) ? LANE_COL[k] : RGB(75, 22, 112), lane_heard(k) ? 150 : 256);
            {
                char nm[6]; int i;
                for (i = 0; i < 5 && LANE_NAME[k][i]; i++) nm[i] = LANE_NAME[k][i];
                nm[i] = 0;
                cv_text(x + (35 - text_w(&FONT_XS, nm)) / 2, y, &FONT_XS, nm, k == l ? RGB(5, 4, 13) : C_LAV);
            }
        }
        {
            static const char *const MN[4] = {"LEVEL", "PAN", "DELAY", "REVERB"};
            for (int k = 0; k < 4; k++) {
                float cx = 32.0f + (float)k * 58.0f, cy = 96.0f;
                char v[12];
                v[0] = 0;
                big_knob(cx, cy, 20.0f, mv[k], c, k == 1);
                if (k == 1) { if (mv[1] == 50) cat(v, "MID"); else { cat(v, mv[1] < 50 ? "L" : "R"); catn(v, mv[1] < 50 ? 50 - mv[1] : mv[1] - 50); } }
                else catn(v, mv[k]);
                cv_text((int32_t)cx - text_w(&FONT_XS, MN[k]) / 2, 120, &FONT_XS, MN[k], c);
                cv_text((int32_t)cx - text_w(&FONT_XS, v) / 2, 134, &FONT_XS, v, C_INK);
            }
        }
        if (S0 + SH > 152) {                                      /* the low cut: its frequency, its curve */
            char lc[24];
            glass_panel(6, 154, 228, 80, c);
            cv_text(14, 158, &FONT_XS, "LOW CUT  (PRESET)", C_SOFT);
            lc[0] = 0;
            if (l >= NML) cat(lc, "-");
            else if (lane_lcut[l]) { catn(lc, (int32_t)lcut_hz(lane_lcut[l])); cat(lc, " HZ"); } else cat(lc, "OFF");
            cv_text(14, 174, &FONT_XS, lc, c);
            {   /* the response, 20 Hz .. 20 kHz across: flat above the cut, 12 dB an octave below */
                float fc = l < NML && lane_lcut[l] ? lcut_hz(lane_lcut[l]) : 1.0f;
                for (int32_t x = 0; x < 212; x++) {
                    float f = 20.0f * vd_exp2((float)x * (9.97f / 212.0f)), rr = f / fc, r4 = rr * rr * rr * rr;
                    float mag = r4 / (1.0f + r4);                             /* |H|^2 of a Butterworth high-pass */
                    int32_t y = 224 - (int32_t)(mag * 30.0f);
                    box(14 + x, y, 1, 2, c, 230);
                    if (y < 224) box(14 + x, y + 2, 1, 224 - y - 2, c, 40);
                }
            }
        }
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
    (void)now;
}

/* -------------------------------------------------------------- PERFORM */
/* a big neon knob: the dim ring, the value's arc (from the top when it goes both ways), a pointer and a glow */
static void big_knob(float cx, float cy, float rad, int32_t v, uint16_t c, int bipolar)
{
    int32_t cr, cg, cb;
    float a0 = bipolar ? 4.712f : 2.356f, a1 = 2.356f + 4.712f * (float)v / 100.0f, lo = fm_minf(a0, a1), hi = fm_maxf(a0, a1);
    px_unpack(c, &cr, &cg, &cb);
    disc(cx, cy, rad - 4.0f, 11, 16, 51, 256);
    for (float a = 2.356f; a <= 7.069f; a += 0.025f) {
        int lit = a >= lo && a <= hi;
        for (float w = -2.0f; w <= 2.0f; w += 1.0f) {
            int32_t x = (int32_t)(cx + (rad + w) * fm_cosf(a)), y = (int32_t)(cy + (rad + w) * fm_sinf(a));
            if (lit) glow(x, y, cr, cg, cb, w == 0.0f ? 256 : 150);
            else blend(x, y, 30, 26, 61, 256);
        }
        if (lit) glow((int32_t)(cx + (rad + 4.0f) * fm_cosf(a)), (int32_t)(cy + (rad + 4.0f) * fm_sinf(a)), cr, cg, cb, 50);
    }
    wu_line(cx, cy, cx + (rad - 6.0f) * fm_cosf(a1), cy + (rad - 6.0f) * fm_sinf(a1), 232, 230, 245, 256);
    disc(cx, cy, 3.5f, cr, cg, cb, 256);
}

static void draw_perf(uint32_t now)
{
    static const char *const TRICK[6] = {"FILL", "LOOP", "TAPE", "RISE", "KEY-", "KEY+"};
    static const char *const TR[5] = {"DRM", "BAS", "PAD", "LEAD", "ARP"};
    char t[48];
    t[0] = 0; cat(t, "KEY "); cat(t, NOTE_NAME[hx.key]); cat(t, "  .  "); catn(t, tempo.bpm); cat(t, " BPM  .  "); cat(t, SCENE_NAME[scene_cur]);
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(T_PERFORM, C_MAG, t);
        for (int k = 0; k < NSCENE; k++) {                        /* the scenes */
            int32_t x = 6 + k * 58, y = 42;
            char sc[12];
            int on = k == scene_cur, nx = k == scene_next && (now / 200u) & 1u;
            sc[0] = 0; cat(sc, SCENE_NAME[k]);
            if (on || nx) box(x, y, 54, 16, nx ? C_YELLOW : C_MAG, 256);
            else frame_rect(x, y, 54, 16, RGB(75, 22, 112), 256);
            cv_text(x + (54 - text_w(&FONT_XS, sc)) / 2, y, &FONT_XS, sc, on || nx ? RGB(5, 4, 13) : C_LAV);
        }
        for (int k = 0; k < 5; k++) {                             /* the mutes */
            static const uint16_t TC[5] = {RGB(255, 46, 151), RGB(0, 240, 255), RGB(228, 0, 255), RGB(255, 138, 31), RGB(255, 229, 59)};
            int32_t x = 6 + k * 46, y = 62;
            int m = mutes >> k & 1u;
            if (m) frame_rect(x, y, 43, 15, RGB(75, 22, 112), 256);
            else { box(x, y, 43, 15, TC[k], now - ui.act_at[k] < 200u ? 230 : 110); }
            cv_text(x + (43 - text_w(&FONT_XS, TR[k])) / 2, y, &FONT_XS, TR[k], m ? RGB(90, 76, 130) : RGB(5, 4, 13));
        }
        {   /* the macros */
            static const char *const MN[4] = {"FILTER", "NIGHT", "PUMP", "RISE"};
            static const uint16_t MC[4] = {RGB(0, 240, 255), RGB(228, 0, 255), RGB(255, 46, 151), RGB(255, 138, 31)};
            int32_t mv[4] = {perf.filter, fxp[FX_NIGHT], perf.pump, perf.rise_now};
            for (int k = 0; k < 4; k++) {
                float cx = 32.0f + (float)k * 58.0f, cy = 110.0f;
                char v[12];
                v[0] = 0;
                big_knob(cx, cy, 20.0f, mv[k], MC[k], k == 0);
                if (k == 0) cat(v, perf.filter < 48 ? "LOW" : perf.filter > 52 ? "HIGH" : "OFF"); else catn(v, mv[k]);
                cv_text((int32_t)cx - text_w(&FONT_XS, MN[k]) / 2, 134, &FONT_XS, MN[k], MC[k]);
                cv_text((int32_t)cx - text_w(&FONT_XS, v) / 2, 148, &FONT_XS, v, C_INK);
            }
        }
        if (S0 + SH > 166) {
            for (int d = 0; d < 7; d++) {                         /* the chord keys */
                int32_t x = 6 + d * 33, y = 168;
                char nm[12];
                chord_t c = degree_chord(d);
                int on = perf.live == d;
                chord_name(&c, nm);
                nm[5] = 0;
                if (on) box(x, y, 31, 30, C_CYAN, 256);
                else { box(x, y, 31, 30, RGB(42, 14, 74), 200); box(x, y, 31, 2, RGB(228, 0, 255), 200); }
                cv_text(x + (31 - text_w(&FONT_XS, DEG_NAME[d])) / 2, y + 1, &FONT_XS, DEG_NAME[d], on ? RGB(5, 4, 13) : C_SOFT);
                cv_text(x + (31 - text_w(&FONT_XS, nm)) / 2, y + 14, &FONT_XS, nm, on ? RGB(5, 4, 13) : C_INK);
            }
            for (int k = 0; k < 6; k++) {                         /* the tricks (black keys) */
                int32_t x = 6 + k * 38, y = 204;
                int on = (k == 0 && perf.fill) || (k == 1 && perf.rep) || (k == 2 && perf.tape) || (k == 3 && ui.rise_t0) ||
                         (k == 4 && perf.key_req < 0) || (k == 5 && perf.key_req > 0);
                if (on) box(x, y, 36, 16, C_YELLOW, 256);
                else frame_rect(x, y, 36, 16, RGB(110, 96, 150), 256);
                cv_text(x + (36 - text_w(&FONT_XS, TRICK[k])) / 2, y, &FONT_XS, TRICK[k], on ? RGB(5, 4, 13) : C_LAV);
            }
            cv_text(6, 223, &FONT_XS, "SEL + WHITE KEYS: MUTES, SCENES", RGB(110, 96, 150));
        }
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* --------------------------------------------------------------- DREAM */
static void songs_look(void) { for (int i = 0; i < NSONG; i++) ui.have[i] = (uint8_t)song_exists(i); }

static void draw_songs(void)
{
    char t[48];
    t[0] = 0; cat(t, "SAVE: HERE . EDIT: LOAD . REC: NEW");
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(T_SONG, C_PINK, t);
        for (int i = 0; i < NSONG; i++) {
            int32_t x = 8 + (i % 2) * 114, y = 44 + (i / 2) * 44, w = 110, h = 40;
            int cur = i == song_slot, sel = i == ui.sslot;
            char nmx[16];
            nmx[0] = 0; cat(nmx, "SONG "); catn(nmx, i + 1);
            if (cur) box(x, y, w, h, C_PINK, 60);
            frame_rect(x, y, w, h, sel ? C_YELLOW : cur ? C_PINK : RGB(75, 22, 112), 256);
            if (sel) frame_rect(x + 1, y + 1, w - 2, h - 2, C_YELLOW, 120);
            cv_text(x + 8, y + 3, &FONT_B, nmx, ui.have[i] ? C_INK : RGB(90, 76, 130));
            cv_text(x + 8, y + 21, &FONT_XS, cur ? (song_dirty ? "PLAYING . CHANGED" : "PLAYING") : ui.have[i] ? "SAVED" : "EMPTY",
                    cur ? C_PINK : ui.have[i] ? C_LAV : RGB(90, 76, 130));
        }
        if (S0 + SH > 220) cv_text(8, 222, &FONT_XS, "SELECT: CHOOSE . OCT -/+: SCENE", C_SOFT);
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* ------------------------------------------------------------ the system */
static const char *const FPS_NAME[3] = {"30", "20", "15"};
/* the benchmark (EDIT on SYSTEM): the ANALOG engine timed here, a heavy patch (two oscillators, sub, noise, LP24,
 * drive), in voices of a lane nobody plays (7); the fastest of 40 blocks, so the audio's interruptions don't count.
 * bench_us10[0]: one ANALOG voice, [1]: one FM voice, in tenths of a microsecond a block */
static int32_t bench_us10[2] = {-1, -1};
static int32_t probe_us10[8];                       /* vdsp_probe: each kind of operation, 256 times */
static void bench_run(void)                  /* one voice of each engine, a heavy patch, the best of 40 blocks */
{
    static float bl[APP_BLOCK], br[APP_BLOCK];
    static const va_patch_t bp = {{VW_SAW, 2, 30, 40, VW_SAW, 24, 58, 0, 80, 70, 40, 5, 55, 40, VF_LP24, 20, 10, 50, 60, 40,
                                   70, 50, 30, 20, 5, 50, 80, 45, 40, 0, VD_CUT, 30, VM_POLY, 0, 0, 40, 2, 30, 30, 70}};
    fm_patch_t fp;
    uint32_t best = 0xFFFFFFFFu;
    va_on(&bp, 7, 48, 0.8f, -1, 1);
    for (int r = 0; r < 40; r++) {
        uint32_t t0 = plat_ticks24(), dt;
        va_render(&bp, 7, bl, br, APP_BLOCK);
        dt = plat_ticks24() - t0;
        if (dt < best) best = dt;
    }
    for (int i = 0; i < NVL; i++) va_v[7][i].note = -1;
    bench_us10[0] = (int32_t)(best * 10u / PLAT_TICKS_PER_US);
    fm_from_kp(&fp, 1);                              /* FM: GLASS EP, on a lane of its own */
    fm_on(&fp, NML, 60, 0.8f, -1, 1);
    best = 0xFFFFFFFFu;
    for (int r = 0; r < 40; r++) {
        uint32_t t0 = plat_ticks24(), dt;
        fm_render(&fp, NML, bl, br, APP_BLOCK);
        dt = plat_ticks24() - t0;
        if (dt < best) best = dt;
    }
    fm_lane_off(NML);
    for (int i = 0; i < NFV; i++) kv[NML][i].note = -1;
    bench_us10[1] = (int32_t)(best * 10u / PLAT_TICKS_PER_US);
    for (int w = 0; w < 8; w++) {
        best = 0xFFFFFFFFu;
        for (int r = 0; r < 20; r++) {
            uint32_t t0 = plat_ticks24(), dt;
            vdsp_probe(w);
            dt = plat_ticks24() - t0;
            if (dt < best) best = dt;
        }
        probe_us10[w] = (int32_t)(best * 10u / PLAT_TICKS_PER_US);
    }
}

static void draw_sys(void)
{
    char t[48], val[4][12];
    const char *nm[4] = {"SCAN", "FRAMES", "-", "-"};
    int32_t pos[4] = {set.scan * 100, set.fps * 50, 0, 0};
    uint32_t cpu = plat_cpu_pct();
    for (int k = 0; k < 4; k++) val[k][0] = 0;
    cat(val[0], set.scan ? "ON" : "OFF"); cat(val[1], FPS_NAME[set.fps]); cat(val[2], "-"); cat(val[3], "-");
    t[0] = 0; cat(t, "V" DREAM_VERSION "  .  FM-1_586243");
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(T_SYSTEM, C_CYAN, t);
        {
            static const char *const LB[6] = {"CPU", "DROPOUTS", "CORES", "VOICES", "FLASH", "BENCH"};
            for (int r = 0; r < 6; r++) {
                int32_t y = 46 + r * 24;
                char v[40];
                v[0] = 0;
                box(8, y + 18, 224, 1, RGB(42, 14, 74), 256);
                cv_text(10, y, &FONT_XS, r == 4 && bench_us10[0] >= 0 ? "OPS x256" : LB[r], C_LAV);
                if (r == 0) {
                    for (int32_t x = 0; x < 100; x++) {
                        int32_t lit = (int32_t)(cpu > 100u ? 100u : cpu);
                        uint16_t c = x < lit ? (x < 60 ? C_CYAN : x < 80 ? C_ORANGE : C_PINK) : RGB(42, 14, 74);
                        if (x % 3 != 2) box(84 + x, y + 3, 1, 8, c, 256);
                    }
                    catn(v, (int32_t)cpu); cat(v, "%");
                    cv_text(196, y, &FONT_XS, v, C_INK);
                    continue;
                }
                if (r == 1) { catn(v, (int32_t)plat_xruns()); }
                else if (r == 2) {                                /* the cores; the first's time a block (of 5805 us): lanes, waiting, FX; a frame's */
                    cat(v, two_cores && plat_cpu2_on() ? "2  " : "1  ");
                    cat(v, "L"); catn(v, (int32_t)tm_l1); cat(v, " W"); catn(v, (int32_t)tm_wait); cat(v, " F"); catn(v, (int32_t)tm_fx);
                    cat(v, "  FR"); catn(v, (int32_t)ui.frame_ms); cat(v, "MS");
                }
                else if (r == 3) {                                /* the voices playing: each lane's, by its first letter */
                    static const char LET[NML] = {'C', 'P', 'B', 'A', 'L'};
                    for (int l = 0; l < NML; l++) { char c2[3] = {LET[l], 0, 0}; cat(v, c2); catn(v, lane_voices(l)); cat(v, " "); }
                    cat(v, "D"); catn(v, drums_on());
                }
                else if (r == 4 && bench_us10[0] >= 0) {          /* after a BENCH: 256 of each operation, microseconds */
                    static const char PL[8] = {'R', 'A', 'E', 'O', 'S', 'I', 'T', 'M'};
                    for (int w = 0; w < 8; w++) { char c2[2] = {PL[w], 0}; cat(v, c2); catn(v, probe_us10[w] / 10); cat(v, " "); }
                }
                else if (r == 4) { cat(v, save_state > 0 ? "SAVES" : save_state < 0 ? "SAVE FAILED" : "..."); cat(v, "  BOOT "); catn(v, (int32_t)set.boots); }
                else if (bench_us10[0] < 0) cat(v, "EDIT: TIME A VOICE");
                else {                                            /* a voice of each engine: microseconds a block (of 5805) */
                    cat(v, "AN "); catn(v, bench_us10[0] / 10); cat(v, "US  FM "); catn(v, bench_us10[1] / 10); cat(v, "US");
                }
                cv_text(84, y, &FONT_XS, v, r == 4 && save_state < 0 ? RGB(255, 80, 80) : C_INK);
            }
        }
        footer(nm, pos, val, C_CYAN, 0, 1);
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* ============================================================ input, frame === */
static const uint8_t WHITE[16] = PLAT_WHITE_KEYS, BLACK[11] = PLAT_BLACK_KEYS;

static int white_index(uint32_t key) { for (int i = 0; i < 16; i++) if (WHITE[i] == key) return i; return -1; }
static int black_index(uint32_t key) { for (int i = 0; i < 11; i++) if (BLACK[i] == key) return i; return -1; }

static void knob(int e, int32_t d)
{
    char v[16];
    if (!d) return;
    if (ui.stage != ST_SYS && ui.stage != ST_SONG && ui.stage != ST_PERF && !(ui.stage == ST_HOME && e == EN_SELECT)) song_dirty = 1;
    v[0] = 0;
    int st = d > 0 ? 1 : -1;
    if (ui.stage == ST_CHORDS) {                                  /* the chord track */
        chord_t *c = &hx.ch[ui.slot];
        char nmc[12];
        if (e == EN_PRESET) { prog_load(clamp((int32_t)hx.prog + st, 0, NPROG - 1)); vl_np = 0; app_say("CHORDS", PROG[hx.prog].name); return; }
        if (e == EN_SELECT) { ui.slot = (uint8_t)clamp((int32_t)ui.slot + st, 0, hx.len - 1); chord_name(c, nmc); app_say("SLOT", nmc); return; }
        if (e < EN_K1 || e > EN_K4) return;
        if (ui.cpage == 0) {
            if (e == EN_K1) c->root = (uint8_t)((c->root + 12 + st) % 12);
            else if (e == EN_K2) c->q = (uint8_t)((c->q + NQ + st) % NQ);
            else if (e == EN_K3) hx.voicing = (uint8_t)clamp((int32_t)hx.voicing + st, 0, NVOICING - 1);
            else hx.key = (uint8_t)((hx.key + 12 + st) % 12);
            c = &hx.ch[ui.slot];
            chord_name(c, nmc);
            if (e == EN_K4) app_say("KEY", NOTE_NAME[hx.key]);
            else if (e == EN_K3) app_say("VOICING", VOICING_NAME[hx.voicing]);
            else app_say("CHORD", nmc);
            if (!clk.run) audition_req = (int8_t)ui.slot;
        } else {
            if (e == EN_K1) { arr.bpat = (uint8_t)clamp((int32_t)arr.bpat + st, 0, NBPAT - 1); app_say("BASS", BPAT[arr.bpat].name); }
            else if (e == EN_K2) { arr.rpat = (uint8_t)clamp((int32_t)arr.rpat + st, 0, NRPAT - 1); app_say("PAD", RPAT[arr.rpat].name); }
            else if (e == EN_K3) { cpat = (uint8_t)clamp((int32_t)cpat + st, 0, NCPAT - 1); app_say("STABS", CPAT[cpat].name); }
            else { hx.len = hx.len == 4 ? 8 : 4; if (ui.slot >= hx.len) ui.slot = 0; catn(v, hx.len); cat(v, " CHORDS"); app_say("LENGTH", v); }
        }
        return;
    }
    if (ui.stage == ST_PERF) {                                    /* PERFORM: the macros */
        if (e == EN_K1) {                                         /* it catches at the middle (off): 4 detents to go on */
            static int32_t held;
            int32_t f = (int32_t)perf.filter + d * 2;
            if (perf.filter == 50 && held < 4) { held += d > 0 ? d : -d; f = 50; }
            else if ((perf.filter < 50 && f >= 50) || (perf.filter > 50 && f <= 50)) { f = 50; held = 0; }
            perf.filter = (uint8_t)clamp(f, 0, 100);
            app_say("FILTER", perf.filter < 48 ? "LOW" : perf.filter > 52 ? "HIGH" : "OFF");
        } else if (e == EN_K2) { fxp[FX_NIGHT] = (uint8_t)clamp((int32_t)fxp[FX_NIGHT] + d * 2, 0, 100); catn(v, fxp[FX_NIGHT]); app_say("NIGHT", v); }
        else if (e == EN_K3) { perf.pump = (uint8_t)clamp((int32_t)perf.pump + d * 2, 0, 100); catn(v, perf.pump); app_say("PUMP", v); }
        else if (e == EN_K4) { perf.rise = (uint8_t)clamp((int32_t)perf.rise + d * 2, 0, 100); catn(v, perf.rise); app_say("RISE", v); }
        return;
    }
    if (ui.stage == ST_NOTES) {                                   /* NOTES: SELECT the lane, K1 the clip's bars (the ARP: K2 mode, K3 rate) */
        int l = lane_sel, sc = scene_cur & 3;
        if (e == EN_SELECT) {
            lane_sel = (uint8_t)clamp((int32_t)lane_sel + st, 0, NLANE - 1);
            if (lane_sel == LN_DRUM) ui.stage = ST_SEQ;
            app_say("NOTES", LANE_NAME[lane_sel]);
            return;
        }
        if (e == EN_K1) {
            static const uint8_t B[4] = {1, 2, 4, 8};
            int i = clen[sc][l] == 8 ? 3 : clen[sc][l] == 4 ? 2 : clen[sc][l] == 2 ? 1 : 0;
            i = clamp(i + st, 0, 3);
            clen[sc][l] = B[i];
            catn(v, B[i]); cat(v, B[i] == 1 ? " BAR" : " BARS");
            song_dirty = 1;
            app_say("LENGTH", v);
        } else if (e == EN_K2 && l == LN_ARP) { arp.mode = (uint8_t)clamp((int32_t)arp.mode + st, 0, NAM - 1); app_say("ARP", AM_NAME[arp.mode]); }
        else if (e == EN_K3 && l == LN_ARP) { arp.rate = (uint8_t)clamp((int32_t)arp.rate + st, 0, NAR - 1); app_say("RATE", AR_NAME[arp.rate]); }
        return;
    }
    if (ui.stage == ST_MIX) {                                     /* MIX: the lane's level, pan, sends, rhythm */
        int l = lane_sel;
        if (e == EN_SELECT) { lane_sel = (uint8_t)clamp((int32_t)lane_sel + st, 0, NLANE - 1); app_say("MIX", LANE_NAME[lane_sel]); return; }
        if (e == EN_PRESET || e == EN_ALGO) {                      /* the lane's low cut */
            if (l >= NML) { app_say("LOW CUT", "THE MELODIC LANES"); return; }
            lane_lcut[l] = (uint8_t)clamp((int32_t)lane_lcut[l] + d * 2, 0, 100);
            if (lane_lcut[l]) { catn(v, (int32_t)lcut_hz(lane_lcut[l])); cat(v, " HZ"); } else cat(v, "OFF");
            song_dirty = 1;
            app_say("LOW CUT", v);
            return;
        }
        if (e == EN_K1) { uint8_t *u = lane_level(l); *u = (uint8_t)clamp((int32_t)*u + d * 2, 0, 100); catn(v, *u); app_say("LEVEL", v); }
        else if (e == EN_K2) {
            lane_pan[l] = (uint8_t)clamp((int32_t)lane_pan[l] + d * 2, 0, 100);
            if (lane_pan[l] == 50) cat(v, "MIDDLE"); else { cat(v, lane_pan[l] < 50 ? "L " : "R "); catn(v, lane_pan[l] < 50 ? 50 - lane_pan[l] : lane_pan[l] - 50); }
            app_say("PAN", v);
        } else if (e == EN_K3) { uint8_t *u = lane_send(l, 0); *u = (uint8_t)clamp((int32_t)*u + d * 2, 0, 100); catn(v, *u); app_say("DELAY", v); }
        else if (e == EN_K4) { uint8_t *u = lane_send(l, 1); *u = (uint8_t)clamp((int32_t)*u + d * 2, 0, 100); catn(v, *u); app_say("REVERB", v); }
        return;
    }
    if (ui.stage == ST_SONG) {                                    /* SONGS: which slot */
        if (e == EN_SELECT || e == EN_PRESET) ui.sslot = (uint8_t)((ui.sslot + NSONG + st) % NSONG);
        return;
    }
    if (ui.stage == ST_SYS) {                                     /* the system's settings */
        if (e == EN_K1) { set.scan ^= 1u; ui.set_dirty = 1; app_say("SCANLINES", set.scan ? "ON" : "OFF"); }
        else if (e == EN_K2) { set.fps = (uint8_t)clamp((int32_t)set.fps + st, 0, 2); ui.set_dirty = 1; app_say("FRAMES", FPS_NAME[set.fps]); }
        return;
    }
    if (ui.stage == ST_ARP) {                                     /* the arp and the keys' sound */
        if (e == EN_PRESET) { lane_load_preset(LN_ARP, (LPN(LN_ARP) + lane_npreset(LN_ARP) + st) % lane_npreset(LN_ARP)); app_say("ARP", lane_preset_name(LN_ARP)); return; }
        if (e < EN_K1 || e > EN_K4) return;
        if (ui.apage == 0) {
            if (e == EN_K1) { arp.mode = (uint8_t)clamp((int32_t)arp.mode + st, 0, NAM - 1); app_say("ARP", AM_NAME[arp.mode]); }
            else if (e == EN_K2) { arp.rate = (uint8_t)clamp((int32_t)arp.rate + st, 0, NAR - 1); app_say("RATE", AR_NAME[arp.rate]); }
            else if (e == EN_K3) { arp.oct = (uint8_t)clamp((int32_t)arp.oct + st, 1, 3); catn(v, arp.oct); app_say("OCTAVES", v); }
            else { arp.gate = (uint8_t)clamp((int32_t)arp.gate + d * 2, 5, 100); catn(v, arp.gate); app_say("GATE", v); }
        } else {
            if (e == EN_K1) { lane_load_preset(LN_ARP, clamp((int32_t)LPN(LN_ARP) + st, 0, lane_npreset(LN_ARP) - 1)); app_say("ARP", lane_preset_name(LN_ARP)); }
            else if (e == EN_K2) { arp.base = (uint8_t)clamp((int32_t)arp.base + st, 36, 84); cat(v, NOTE_NAME[arp.base % 12]); catn(v, arp.base / 12 - 1); app_say("LOW", v); }
            else if (e == EN_K3) {                                /* its tone: FM's brightness, ANALOG's cutoff */
                uint8_t *u = lane_eng[LN_ARP] == E_FM ? &lane_fm[LN_ARP].p[FP_BRIGHT] : &lane_va[LN_ARP].p[VP_CUT];
                *u = (uint8_t)clamp((int32_t)*u + d * 2, 0, 100); LEDIT(LN_ARP) = 1; catn(v, *u); app_say("TONE", v);
            } else { uint8_t *u = lane_level(LN_ARP); *u = (uint8_t)clamp((int32_t)*u + d * 2, 0, 100); LEDIT(LN_ARP) = 1; catn(v, *u); app_say("LEVEL", v); }
        }
        return;
    }
    if (ui.stage == ST_FX) {                                      /* the FX bus */
        if (e < EN_K1 || e > EN_K4) return;
        {
            int pi = ui.fpage * 4 + (e - EN_K1);
            if (pi == FX_DTIME) { fxp[pi] = (uint8_t)clamp((int32_t)fxp[pi] + st, 0, NDTIME - 1); app_say("DELAY", DTIME_NAME[fxp[pi]]); return; }
            fxp[pi] = (uint8_t)clamp((int32_t)fxp[pi] + d * 2, 0, 100);
            catn(v, fxp[pi]);
            app_say(FX_NAME[pi], v);
        }
        return;
    }
    if (ui.stage == ST_SOUND) {                                   /* a lane's sound: SELECT the page, ALGO the engine, PRESET a start */
        int l = sound_lane(), np = lane_npage(l);
        if (e == EN_SELECT) { ui.spage = (uint8_t)((ui.spage % np + np + st) % np); app_say("PAGE", lane_page_name(l, ui.spage)); return; }
        if (e == EN_ALGO) {
            lane_eng[l] = (uint8_t)((lane_eng[l] + NENG + st) % NENG);
            ui.spage = 0;
            fm_lane_off(l); va_lane_off(l);
            app_say(ENG_NAME2[lane_eng[l]], lane_preset_name(l));
            return;
        }
        if (e == EN_PRESET) {
            int n = lane_npreset(l), i = LEDIT(l) && st < 0 ? LPN(l) : (LPN(l) + n + st) % n;   /* (back first undoes the edits) */
            {
                int e0 = lane_eng[l];
                lane_load_preset(l, i);
                if (lane_eng[l] != e0) { ui.spage = 0; fm_lane_off(l); va_lane_off(l); }   /* the preset's engine */
            }
            app_say(LANE_NAME[l], lane_preset_name(l));
            return;
        }
        if (e < EN_K1 || e > EN_K4) return;
        {
            int pi = (ui.spage % np) * 4 + (e - EN_K1);
            const vparam_t *dsc = lane_ctl_desc(l, pi);
            uint8_t *u = lane_ctl(l, pi);
            int32_t pos;
            *u = (uint8_t)clamp((int32_t)*u + (dsc->max >= 50 ? d * 2 : st), 0, dsc->max);
            LEDIT(l) = 1;
            ctl_text(dsc, *u, v, &pos);
            app_say(dsc->name, v);
        }
        return;
    }
    if (ui.stage == ST_HOME) {                                    /* HOME: SELECT the lane; tempo, swing, the lane's level and pan */
        if (e == EN_SELECT) { lane_sel = (uint8_t)clamp((int32_t)lane_sel + st, 0, NLANE - 1); app_say("LANE", LANE_NAME[lane_sel]); return; }
        if (e == EN_PRESET || e == EN_ALGO) {
            if (!lane_npat(lane_sel)) { app_say(LANE_NAME[lane_sel], "OWN NOTES"); return; }
            lane_set_pat(lane_sel, lane_pat(lane_sel) + st);
            app_say(LANE_NAME[lane_sel], lane_pat_name(lane_sel, lane_pat(lane_sel)));
            return;
        }
        if (e == EN_K1) { tempo.bpm = (uint16_t)clamp((int32_t)tempo.bpm + d, 60, 160); catn(v, tempo.bpm); cat(v, " BPM"); app_say("TEMPO", v); }
        else if (e == EN_K2) { tempo.swing = (uint8_t)clamp((int32_t)tempo.swing + d, 0, 60); catn(v, tempo.swing); cat(v, "%"); app_say("SWING", v); }
        else if (e == EN_K3) { uint8_t *u = lane_level(lane_sel); *u = (uint8_t)clamp((int32_t)*u + d * 2, 0, 100); catn(v, *u); app_say(LANE_NAME[lane_sel], v); }
        else if (e == EN_K4) {
            int l = lane_sel;
            lane_pan[l] = (uint8_t)clamp((int32_t)lane_pan[l] + d * 2, 0, 100);
            if (lane_pan[l] == 50) cat(v, "MIDDLE"); else { cat(v, lane_pan[l] < 50 ? "L " : "R "); catn(v, lane_pan[l] < 50 ? 50 - lane_pan[l] : lane_pan[l] - 50); }
            app_say("PAN", v);
        }
        return;
    }
    if (e == EN_PRESET) { groove_load(clamp((int32_t)tempo.groove + st, 0, NGROOVE - 1)); app_say("GROOVE", GROOVE[tempo.groove].name); return; }
    if (e == EN_ALGO) { drm.kit = (uint8_t)clamp((int32_t)drm.kit + st, 0, NKIT - 1); app_say("KIT", KIT_NAME[drm.kit]); return; }
    if (e == EN_SELECT) { ui.lane = (uint8_t)clamp((int32_t)ui.lane + st, 0, NDRUM - 1); app_say("DRUM", DRUM_NAME[ui.lane]); return; }
    if (e < EN_K1 || e > EN_K4) return;
    if (ui.stage == ST_SEQ) {                                     /* the grid: the selected drum's sound */
        int pi = ui.page * 4 + (e - EN_K1);
        uint8_t *u = &drm.par[drm.kit][ui.lane][pi];
        uint32_t now = plat_ms();
        *u = (uint8_t)clamp((int32_t)*u + d * 2, 0, 100);
        catn(v, *u);
        app_say(PAR_NAME[pi], v);
        if (!clk.run && now - ui.audition_at > 140u) {            /* stopped: hear it */
            ui.audition_at = now;
            drum_req[ui.lane] = 1;
        }
        return;
    }
    if (e == EN_K1) { tempo.bpm = (uint16_t)clamp((int32_t)tempo.bpm + d, 60, 160); catn(v, tempo.bpm); cat(v, " BPM"); app_say("TEMPO", v); }
    else if (e == EN_K2) { tempo.swing = (uint8_t)clamp((int32_t)tempo.swing + d, 0, 60); catn(v, tempo.swing); cat(v, "%"); app_say("SWING", v); }
    else if (e == EN_K3) { drm.kit = (uint8_t)clamp((int32_t)drm.kit + (d > 0 ? 1 : -1), 0, NKIT - 1); app_say("KIT", KIT_NAME[drm.kit]); }
    else { drm.level = (uint8_t)clamp((int32_t)drm.level + d * 2, 0, 100); catn(v, drm.level); app_say("DRUMS", v); }
}

/* a key on a lane's sound: its note from the key and the octave; let go, the note it started */
/* recording the drums: a hit into the grid at the nearest step (it sounded live already, so not again this pass) */
static void drum_rec(int d)
{
    float pos;
    uint32_t q, bit;
    if (!rec.on || rec.lane != LN_DRUM || !clk.run) return;
    pos = (float)clk.steps - clk.to_next / step_len(clk.steps);
    q = pos + 0.5f > 0.0f ? (uint32_t)(pos + 0.5f) : 0u;
    if (q < clk_org) return;                          /* the count-in */
    bit = 1u << (q % NSTEP);
    if (!(pat.on[d] & bit)) { pat.on[d] = (uint16_t)(pat.on[d] | bit); if (q >= clk.steps) dr_fresh[d] = (uint16_t)(dr_fresh[d] | bit); }
    song_dirty = 1;
}
static void lane_key(int l, uint32_t k, int on)
{
    int n = 53 + (int)k + 12 * ui.koct;
    if (on) { ui.key_lane[k] = (int8_t)(l + 1); ui.key_note[k] = (int8_t)n; }
    else { if (!ui.key_lane[k]) return; l = ui.key_lane[k] - 1; n = ui.key_note[k]; ui.key_lane[k] = 0; }
    switch (l) {                                     /* each lane's register: the BASS two octaves down, the LEAD one up */
    case LN_DRUM: if (on) { drum_req[k % NDRUM] = 1; drum_rec((int)(k % NDRUM)); } break;
    case LN_BASS: lane_live(l, n - 24, on); break;
    case LN_LEAD: lane_live(l, n + 12, on); break;
    default: lane_live(l, n, on); break;
    }
}
/* a lane's notes page (SEQ, EDIT on HOME): the drums' grid, the chords, the arp; the others' rhythm on MIX for now */
static int lane_notes_stage(int l) { return l == LN_DRUM ? ST_SEQ : ST_NOTES; }
static void lane_sound(int l)                       /* ENV: the lane's sound */
{
    if (LANE_ENG[l] < 0) { ui.stage = ST_SEQ; return; }
    if (ui.stage != ST_SOUND || ui.eng != (uint8_t)LANE_ENG[l]) ui.spage = 0;
    ui.eng = (uint8_t)LANE_ENG[l];
    ui.stage = ST_SOUND;
}

static void input(void)
{
    uint32_t keys = plat_keys(), btn = plat_buttons(), now = plat_ms(), lit = 0, leds;
    uint32_t kdown = keys & ~ui.keys, kup = ~keys & ui.keys, bdown = btn & ~ui.btn;
    if (kdown | kup | bdown | (btn ^ ui.btn)) ui.dirty = 1;
    int sel_held = btn >> B_SEL & 1u, stage0 = ui.stage;
    if (ui.stage == ST_INTRO) {
        uint32_t t = now - ui.t0;
        if ((kdown || bdown) && t > 300u) {                       /* any key or button: on to the home screen */
            home_start();
            kdown = bdown = 0;
        } else if (t > T_LOGO) {                                  /* the keys light up under the falling logo */
            uint32_t n2 = (t - T_LOGO) / 30u;
            lit = n2 >= NKEYS ? (1u << NKEYS) - 1u : (1u << n2) - 1u;
            if (t > T_END - 900u) lit = (now / 200u) & 1u ? lit : 0u;
        }
    }
    if (ui.stage != ST_INTRO) {
        if (bdown >> B_PLAY & 1u) {
            if (clk.run) clk_stop = 1; else clk_start = 1;
        }
        if (bdown >> B_SEQ & 1u) ui.stage = (uint8_t)lane_notes_stage(lane_sel);   /* the lane's NOTES */
        if (bdown >> B_ENV & 1u) lane_sound(lane_sel);            /* its SOUND */
        if (bdown >> B_FX & 1u) ui.stage = ST_FX;
        if (bdown >> B_ARP & 1u) ui.stage = ST_MIX;               /* its MIX */
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_HOME) ui.stage = (uint8_t)lane_notes_stage(lane_sel);
        if (bdown >> B_LFO & 1u) ui.stage = ST_PERF;
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_ARP) { ui.apage ^= 1u; app_say("EDIT", ui.apage ? "SOUND LOW BRIGHT LEVEL" : "MODE RATE OCTAVE GATE"); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_FX) { ui.fpage = (uint8_t)((ui.fpage + 1u) % NFXPAGE); app_say("PAGE", FX_PAGE[ui.fpage]); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_CHORDS) { ui.cpage ^= 1u; app_say("EDIT", ui.cpage ? "BASS PAD PUMP LENGTH" : "ROOT TYPE VOICE KEY"); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_SOUND) {           /* the next page (with SEL held, the one before) */
            int l = sound_lane(), np = lane_npage(l);
            ui.spage = (uint8_t)((ui.spage % np + (sel_held ? np - 1 : 1)) % np);
            app_say("PAGE", lane_page_name(l, ui.spage));
        }
        else if ((bdown >> B_EDIT & 1u) && ui.stage == ST_MIX) ui.stage = (uint8_t)lane_notes_stage(lane_sel);   /* (ST_MIX: stays) */
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_NOTES && stage0 == ST_NOTES) {            /* EDIT twice: the clip cleared */
            if (ui.clear_at && now - ui.clear_at < 1500u) { clip_req_lane = lane_sel; clip_req = 3; ui.clear_at = 0; song_dirty = 1; app_say("CLEARED", LANE_NAME[lane_sel]); }
            else { ui.clear_at = now ? now : 1u; app_say("EDIT AGAIN", "TO CLEAR THE CLIP"); }
        }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_SEQ) { ui.page ^= 1u; app_say("EDIT", ui.page ? "SNAP DRIVE GATE PAN" : "TUNE DECAY TONE LEVEL"); }
        if (bdown >> B_HOME & 1u) { if (ui.stage == ST_HOME) intro_start(); else ui.stage = ST_HOME; }
        if (bdown >> B_GLO & 1u) ui.stage = ui.stage == ST_SYS ? ST_HOME : ST_SYS;
        else if ((bdown >> B_EDIT & 1u) && ui.stage == ST_SYS) { bench_run(); app_say("BENCH", "DONE"); }
        if (bdown >> B_REC & 1u) {                                /* REC: on SONGS a new song; recording comes with the notes */
            if (ui.stage == ST_SONG) { song_defaults(); song_slot = ui.sslot; song_dirty = 1; app_say("NEW SONG", "SAVE TO KEEP"); }
            else if (sel_held) {                                   /* SEL + REC: undo the last recording */
                if (undo_ok) { clip_req = 2; song_dirty = 1; app_say("UNDO", "THE LAST RECORDING"); } else app_say("UNDO", "NOTHING TO UNDO");
            } else if (rec.on) { clip_req = 1; app_say("REC", "STOPPED"); }
            else {
                rec_start(lane_sel);
                if (!clk.run) { clk_org_req = NSTEP; clk_start = 1; }   /* from a stop: a bar's count-in first */
                song_dirty = 1;
                app_say("REC", LANE_NAME[lane_sel]);
            }
        }
        if (bdown >> (B_OCTDN) & 1u || bdown >> B_OCTUP & 1u) {   /* OCT- / OCT+: the keys' octave */
            char o[8] = "";
            ui.koct = (int8_t)clamp(ui.koct + (bdown >> B_OCTUP & 1u ? 1 : -1), -2, 2);
            if (ui.koct > 0) cat(o, "+");
            catn(o, ui.koct);
            app_say("OCTAVE", o);
        }
        if (bdown >> B_SAVE & 1u) ui.save_down = now;              /* SAVE: a tap saves, held it opens SONGS */
        if (ui.save_down && (btn >> B_SAVE & 1u) && now - ui.save_down >= 600u) {
            ui.save_down = 0;
            ui.sslot = song_slot;
            songs_look();
            ui.stage = ST_SONG;
        }
        if (ui.save_down && !(btn >> B_SAVE & 1u)) {
            int slot = ui.stage == ST_SONG ? ui.sslot : song_slot;
            char nmx[12] = "SONG ";
            ui.save_down = 0;
            catn(nmx, slot + 1);
            if (song_save(slot) == 0) {
                app_say("SAVED", nmx);
                if (set.last_song != slot) { set.last_song = (uint8_t)slot; plat_store_save(OBJ_SETTINGS, &set, sizeof set); }
            } else {
                app_say("SAVE", "FAILED");
            }
            songs_look();
        }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_SONG) {      /* SONGS: EDIT loads */
            char nmx[12] = "SONG ";
            catn(nmx, ui.sslot + 1);
            if (song_load(ui.sslot) == 0) {
                app_say("LOADED", nmx);
                if (set.last_song != ui.sslot) { set.last_song = ui.sslot; plat_store_save(OBJ_SETTINGS, &set, sizeof set); }
            } else {
                app_say(nmx, "EMPTY");
            }
        }
        for (int e = 0; e < NE; e++) { int32_t d = plat_enc(e); if (d) ui.dirty = 1; knob(e, d); }
        for (uint32_t k = 0; k < NKEYS; k++) {
            uint32_t bit = 1u << k;
            if ((kup & bit) && ui.key_lane[k]) { lane_key(0, k, 0); continue; }   /* a key let go: the note it started */
            if (ui.stage == ST_PERF && !sel_held) {               /* PERFORM: white keys the chords, black keys the tricks */
                int w = white_index(k), bi = black_index(k);
                if ((kdown & bit) && w >= 0 && w < 7) {
                    hx.ch[8] = degree_chord(w);
                    perf.live = (int8_t)w;
                    chord_live = 1;
                    if (!clk.run) audition_req = 8;
                } else if ((kup & bit) && w >= 0 && w < 7 && perf.live == w) {
                    perf.live = -1;
                    chord_live = 0;
                    if (!clk.run) audition_req = -2;
                }
                if (bi >= 0 && bi < 6 && (kdown & bit)) {
                    if (bi == 0) perf.fill = 1;
                    else if (bi == 1) perf.rep = 1;
                    else if (bi == 2) perf.tape = 1;
                    else if (bi == 3) ui.rise_t0 = now;
                    else {
                        int8_t dk = bi == 4 ? -1 : 1;
                        if (clk.run) perf.key_req = dk;
                        else { hx.key = (uint8_t)((hx.key + 12 + dk) % 12); vl_np = 0; }
                        song_dirty = 1;
                        app_say("KEY", NOTE_NAME[(hx.key + 12 + (clk.run ? dk : 0)) % 12]);
                    }
                } else if (bi >= 0 && bi < 4 && (kup & bit)) {
                    if (bi == 0) perf.fill = 0;
                    else if (bi == 1) perf.rep = 0;
                    else if (bi == 2) perf.tape = 0;
                    else ui.rise_t0 = 0;
                }
                continue;
            }
            if (sel_held && ui.stage != ST_SEQ) {                 /* SEL + white 1-6: mute a lane, 9-14: solo it; black 1-4: a scene */
                int w = white_index(k), bi = black_index(k);
                if (kdown & bit) {
                    if (w >= 0 && w < NLANE) { mutes ^= LANE_BIT[w]; song_dirty = 1; app_say(LANE_NAME[w], mutes & LANE_BIT[w] ? "MUTED" : "ON"); }
                    else if (w >= 8 && w < 8 + NLANE) { solo ^= LANE_BIT[w - 8]; app_say(LANE_NAME[w - 8], solo & LANE_BIT[w - 8] ? "SOLO" : "SOLO OFF"); }
                    else if (bi >= 0 && bi < NSCENE) { scene_go(bi); app_say("SCENE", SCENE_NAME[bi]); }
                }
                continue;
            }
            if (ui.stage == ST_SONG)
                continue;
            if (ui.stage == ST_SEQ || ui.stage == ST_CHORDS) { if (kdown & bit) song_dirty = 1; }
            if (ui.stage == ST_SEQ) {                             /* white keys: steps; black keys: the drums */
                int w = white_index(k), bi = black_index(k);
                if (kdown & bit) {
                    if (w >= 0) {
                        uint16_t m = (uint16_t)(1u << w);
                        if (sel_held) { pat.acc[ui.lane] ^= m; pat.on[ui.lane] |= m; }
                        else { pat.on[ui.lane] ^= m; pat.acc[ui.lane] &= (uint16_t)~m; }
                    } else if (bi >= 0) {
                        ui.lane = (uint8_t)bi;
                        drum_req[bi] = 1;
                    }
                }
            } else if (ui.stage == ST_CHORDS) {                   /* a key: the slot's chord from that note, heard */
                if (kdown & bit) {
                    char nmc[12];
                    hx.ch[ui.slot] = diatonic((int)((53 + k) % 12u));
                    chord_name(&hx.ch[ui.slot], nmc);
                    app_say("CHORD", nmc);
                    if (!clk.run) audition_req = (int8_t)ui.slot;
                } else if ((kup & bit) && !(keys & ~bit) && !clk.run) {
                    audition_req = -2;
                }
            } else if (kdown & bit) {                             /* elsewhere: the keys play a lane: the sound page's, the ARP page's, */
                int l = ui.stage == ST_SOUND ? ENG_LANE[ui.eng % 5u] : ui.stage == ST_ARP ? LN_ARP : lane_sel;   /* else the lane's */
                lane_key(l, k, 1);
            }
        }
        arp_koct = (int8_t)ui.koct;
        arp_held = clk.run && (ui.stage == ST_ARP || (ui.stage == ST_SOUND && ui.eng == 2) || ((ui.stage == ST_HOME || ui.stage == ST_MIX) && lane_sel == LN_ARP)) ? keys : 0u;   /* the arp walks the keys held */
        if (ui.stage == ST_PERF && !sel_held) {                   /* PERFORM: the chord key held, the tricks on */
            if (perf.live >= 0) lit |= 1u << WHITE[perf.live];
            if (perf.fill) lit |= 1u << BLACK[0];
            if (perf.rep) lit |= 1u << BLACK[1];
            if (perf.tape) lit |= 1u << BLACK[2];
            if (ui.rise_t0) lit |= 1u << BLACK[3];
        }
        if (sel_held && ui.stage != ST_SEQ) {                     /* SEL held: the lanes on, the solos, the scene */
            for (int i = 0; i < NLANE; i++) {
                if (!(mutes & LANE_BIT[i])) lit |= 1u << WHITE[i];
                if (solo & LANE_BIT[i]) lit |= 1u << WHITE[8 + i];
            }
            lit |= 1u << BLACK[scene_cur];
        }
        if (ui.stage == ST_SEQ) {                                 /* the lane's steps on the white keys, the playhead blinking */
            for (int i = 0; i < 16; i++) {
                int on = pat.on[ui.lane] >> i & 1u;
                if (clk.run && clk.step == i) on = !on;
                if (on) lit |= 1u << WHITE[i];
            }
            lit |= 1u << BLACK[ui.lane];
        }
    } else {
        for (int e = 0; e < NE; e++) (void)plat_enc(e);           /* (turns during the intro are dropped) */
    }
    ui.keys = keys;
    ui.btn = btn;
    leds = btn | (clk.run ? LED_PLAY_GREEN : 0u) | (ui.stage == ST_SEQ || ui.stage == ST_CHORDS || ui.stage == ST_NOTES ? 1u << B_SEQ : 0u) | (ui.stage == ST_SOUND ? 1u << B_ENV : 0u)
         | (ui.stage == ST_FX ? 1u << B_FX : 0u) | (ui.stage == ST_MIX ? 1u << B_ARP : 0u) | (ui.stage == ST_SYS ? 1u << B_GLO : 0u)
         | (song_dirty ? 1u << B_SAVE : 0u) | (ui.stage == ST_PERF ? 1u << B_LFO : 0u)
         | (rec.on && (now / 250u & 1u) ? 1u << B_REC : 0u)
         | (ui.koct < 0 ? 1u << B_OCTDN : 0u) | (ui.koct > 0 ? 1u << B_OCTUP : 0u) | (ui.stage == ST_SEQ && ui.page ? 1u << B_EDIT : 0u);
    {   /* a melodic lane's keys (SEL not held): the scale glowing, the chord playing brighter, the keys played lit */
        uint32_t dimk = 0, midk = 0;
        int ml = ui.stage == ST_SOUND ? ENG_LANE[ui.eng % 5u] : lane_sel;
        if ((ui.stage == ST_HOME || ui.stage == ST_MIX || ui.stage == ST_SOUND || ui.stage == ST_NOTES) && ml != LN_DRUM && !(ui.btn >> B_SEL & 1u)) {
            uint16_t pcs = chord_pcs(chord_now);
            for (uint32_t k = 0; k < NKEYS; k++) {
                int pc = (int)((53u + k + 120u - hx.key) % 12u);
                if (pcs >> pc & 1u) midk |= 1u << k;
                else if (MAJ_BITS >> pc & 1u) dimk |= 1u << k;
            }
        }
        ui.dimk = dimk; ui.midk = midk;
        plat_lights(leds, keys | lit, ~leds, dimk, 2);
        plat_lights_mid(0, midk & ~(keys | lit));
    }
}

void app_input_only(void) { input(); }

void app_splash(void)                    /* the first frame of the intro: the dark sky, before the stars */
{
    stars_init();
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        draw_background(0.08f);
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
}

void app_ui_init(void)
{
    stars_init();
    intro_start();
}

void app_frame(void)
{
    uint32_t now = plat_ms(), t;
    input();
    ann_tick(now);
    t = now - ui.t0;
    if (ui.stage == ST_INTRO) {                                  /* the intro's sound: the filter opens, bells, release */
        cut_hz = 260.0f + 3200.0f * ease_out(ramp(t, 0, 2600)) - 1600.0f * ramp(t, 3200, 2000);
        if (!ui.bell1 && t >= T_LAND - 80u) { ui.bell1 = 1; bell_hit(84); }
        if (!ui.bell2 && t >= T_LAND + 90u) { ui.bell2 = 1; bell_hit(91); }
        if (!ui.chime_off && t >= 4300u) { ui.chime_off = 1; pad_all_off(2.6f); }
        if (t >= T_END)
            home_start();
    }
    if (ui.stage != ui.prev_stage) {                              /* a page change: the glitch; leaving SYSTEM: save */
        if (ui.prev_stage == ST_SYS && ui.set_dirty) {
            ui.set_dirty = 0;
            save_state = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0 ? 1 : -1;
        }
        if (ui.prev_stage != ST_INTRO) ui.trans_at = now;
        ui.prev_stage = ui.stage;
    }
    for (int k = 0; k < 6; k++)                                  /* the parts that played: their lights */
        if (act_n[k] != ui.act_seen[k]) { ui.act_seen[k] = act_n[k]; ui.act_at[k] = now; }
    perf.rise_now = (uint8_t)(ui.rise_t0 ? clamp((int32_t)perf.rise + (int32_t)((now - ui.rise_t0) / 30u), 0, 100) : perf.rise);   /* the RISE key builds over 3 s */
    if (ui.stage != ST_PERF && (perf.fill | perf.rep | perf.tape | (ui.rise_t0 != 0) | (perf.live >= 0))) {   /* left the page: the tricks let go */
        perf.fill = perf.rep = perf.tape = 0; ui.rise_t0 = 0;
        if (perf.live >= 0) { perf.live = -1; chord_live = 0; if (!clk.run) audition_req = -2; }
    }
    if (chord_now != ui.last_chord) { ui.last_chord = chord_now; if (clk.run) ui.glint_at = now; }
    if (now - ui.last_draw >= (set.fps == 0 ? 33u : set.fps == 1 ? 50u : 66u) || (ui.dirty && now - ui.last_draw >= 12u)) {
        ui.dirty = 0;
        ui.last_draw = now;
        ui.frame++;
        strip_poll = 1;
        ui.frame_ms = plat_ms();
        if (ui.stage == ST_SEQ) draw_seq(now);
        else if (ui.stage == ST_CHORDS) draw_chords();
        else if (ui.stage == ST_SOUND) draw_sound();
        else if (ui.stage == ST_FX) draw_fx();
        else if (ui.stage == ST_ARP) draw_arp();
        else if (ui.stage == ST_SYS) draw_sys();
        else if (ui.stage == ST_MIX) draw_mix(now);
        else if (ui.stage == ST_NOTES) draw_notes();
        else if (ui.stage == ST_SONG) draw_songs();
        else if (ui.stage == ST_PERF) draw_perf(now);
        else draw_scene(ui.stage == ST_INTRO ? t : 100000u, now, ui.stage == ST_HOME);
        strip_poll = 0;
        ui.frame_ms = plat_ms() - ui.frame_ms;
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "stage")) *got = ui.stage;
    else if (!strcmp(what, "boots")) *got = (int)set.boots;
    else if (!strcmp(what, "saved")) *got = save_state;
    else if (!strcmp(what, "loaded")) *got = loaded;
    else if (!strcmp(what, "voices")) *got = voices_on();
    else if (!strcmp(what, "running")) *got = clk.run;
    else if (!strcmp(what, "steps")) *got = (int)clk.steps;
    else if (!strcmp(what, "kicks")) *got = (int)kick_count;
    else if (!strcmp(what, "bpm")) *got = tempo.bpm;
    else if (!strcmp(what, "groove")) *got = tempo.groove;
    else if (!strcmp(what, "kick_bits")) *got = pat.on[D_KICK];
    else if (!strcmp(what, "page")) *got = ui.page;
    else if (!strncmp(what, "par", 3)) *got = drm.par[drm.kit][ui.lane][atoi(what + 3) % NPAR];   /* parN: the selected drum's */
    else if (!strcmp(what, "lane")) *got = ui.lane;
    else if (!strcmp(what, "level")) *got = drm.level;
    else if (!strcmp(what, "chord")) *got = chord_now;
    else if (!strcmp(what, "padv")) *got = lane_voices(LN_PAD);
    else if (!strcmp(what, "bass")) *got = lane_note(LN_BASS);
    else if (!strcmp(what, "prog")) *got = hx.prog;
    else if (!strcmp(what, "slot_root")) *got = hx.ch[ui.slot].root;
    else if (!strcmp(what, "fpage")) *got = ui.fpage;
    else if (!strcmp(what, "keysv")) *got = lane_voices(LN_ARP) + lane_voices(LN_CHORD);
    else if (!strcmp(what, "scene")) *got = scene_cur;
    else if (!strcmp(what, "filter")) *got = perf.filter;
    else if (!strcmp(what, "live")) *got = perf.live;
    else if (!strcmp(what, "chordnow")) *got = chord_now;
    else if (!strcmp(what, "tape")) *got = ts.on;
    else if (!strcmp(what, "lanesel")) *got = lane_sel;
    else if (!strcmp(what, "solo")) *got = solo;
    else if (!strcmp(what, "amutes")) *got = amutes;
    else if (!strcmp(what, "koct")) *got = ui.koct;
    else if (!strcmp(what, "cpat")) *got = cpat;
    else if (!strcmp(what, "chordv")) *got = lane_voices(LN_CHORD);
    else if (!strcmp(what, "arpv")) *got = lane_voices(LN_ARP);
    else if (!strcmp(what, "pan")) *got = lane_pan[lane_sel];
    else if (!strcmp(what, "bench")) *got = bench_us10[1] > 0;
    else if (!strcmp(what, "llevel")) *got = *lane_level(lane_sel);
    else if (!strcmp(what, "lnote")) *got = lane_note(LN_LEAD);
    else if (!strcmp(what, "lauto")) *got = !(amutes & M_LED) && live_held[LN_LEAD] == 0 && live_quiet[LN_LEAD] > NSTEP;
    else if (!strcmp(what, "lpatch")) *got = LPN(LN_LEAD);
    else if (!strcmp(what, "lnotes")) { int c = 0; for (int k = 0; k < LM_N; k++) c += lm[k] > LM_TIE; *got = c; }
    else if (!strcmp(what, "dimk")) *got = (int32_t)ui.dimk;
    else if (!strcmp(what, "midk")) *got = (int32_t)ui.midk;
    else if (!strcmp(what, "mutes")) *got = mutes;
    else if (!strcmp(what, "songslot")) *got = song_slot;
    else if (!strcmp(what, "dirty")) *got = song_dirty;
    else if (!strcmp(what, "key")) *got = hx.key;
    else if (!strcmp(what, "c0q")) *got = hx.ch[0].q;
    else if (!strcmp(what, "arpn")) *got = (int)arp_hist_w;
    else if (!strcmp(what, "arpmode")) *got = arp.mode;
    else if (!strcmp(what, "patch")) *got = LPN(LN_ARP);
    else if (!strcmp(what, "eng")) *got = lane_eng[sound_lane()];
    else if (!strcmp(what, "spage")) *got = ui.spage;
    else if (!strcmp(what, "ncn")) *got = ncn;
    else if (!strcmp(what, "lcut")) *got = lane_sel < NML ? lane_lcut[lane_sel] : -1;
    else if (!strcmp(what, "chordnotes")) { int c = 0, lo = 127; for (int i = 0; i < NFV; i++) if (kv[LN_CHORD][i].note >= 0 && kv[LN_CHORD][i].st[0] < 3) { c++; if (kv[LN_CHORD][i].note < lo) lo = kv[LN_CHORD][i].note; } *got = c == 4 ? lo : -c; }
    else if (!strcmp(what, "cpreset")) *got = LPN(LN_CHORD);
    else if (!strcmp(what, "pos100")) *got = (int)(clk_pos0 * 100.0f);
    else if (!strcmp(what, "csteps")) *got = (int)clk.steps;
    else if (!strcmp(what, "clipn")) *got = clip_count(scene_cur & 3, lane_sel);
    else if (!strcmp(what, "rec")) *got = rec.on;
    else if (!strcmp(what, "bars")) *got = clip_steps(scene_cur & 3, lane_sel) / NSTEP;
    else if (!strcmp(what, "cst0")) *got = ncn ? cn_st(&cn[0]) : -1;
    else if (!strcmp(what, "clen0")) *got = ncn ? cn_len(&cn[0]) : -1;
    else if (!strcmp(what, "cnote0")) *got = ncn ? cn_note(&cn[0]) : -1;
    else if (!strncmp(what, "ctl", 3)) { int l = sound_lane(); *got = *lane_ctl(l, (ui.spage % lane_npage(l)) * 4 + atoi(what + 3) % 4); }   /* ctlK: knob K on the SOUND page */
    else if (!strcmp(what, "edited")) *got = LEDIT(sound_lane());
    else if (!strncmp(what, "fx", 2) && what[2] >= '0' && what[2] <= '9') *got = fxp[atoi(what + 2) % NFX];   /* fxN */
    else if (!strcmp(what, "cores")) *got = two_cores && plat_cpu2_on() ? 2 : 1;
    else return 0;
    return 1;
}
#endif
