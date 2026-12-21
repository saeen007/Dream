/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: dreamwave / chillwave / synthwave firmware for the M-VAVE FM-1.
 * Layer 1: the boot intro, the home scene (its grid rolls with the beat, its sun pulses on the kick), the drums and
 * the clock (pad.c's test pad still on the keys at home), the drum grid. Part of the unity build (device/unity.c,
 * host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"
#include "logo.h"
#include "titles.h"
#define DREAM_VERSION "1.0.1"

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
#include "harmony.c"
#include "synth.c"
#include "keys.c"
#include "lead.c"
#include "fx.c"
#include "song.c"
#include "perform.c"
#include "scene.c"

/* =================================================================== sound === */
/* Two cores: the first works out where this block's steps fall, hands the drums to the second core (which plays the
 * steps on their samples), renders the pad meanwhile, then waits and mixes. With one core it does both itself. */
static float gain_now;
static float dbl[APP_BLOCK], dbr[APP_BLOCK], dbs[APP_BLOCK];   /* the drums' own buffers: only the second core's job writes them */
static float kbl[APP_BLOCK], kbr[APP_BLOCK];     /* the keys' */
static float scope_keys[120];
static uint32_t scope_ki;
static volatile uint32_t drum_job_n;
static uint8_t two_cores;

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
    for (uint32_t k = 0; k < n; k++)                 /* the keys: the queue's notes, then the arp's on their samples */
        kbl[k] = kbr[k] = 0.0f;
    while (kq_r != kq_w) {
        uint8_t r = kq_r;
        if (kq[r].on) { key_on(kq[r].note, 0.9f, -1); } else key_off(kq[r].note);
        kq_r = (uint8_t)((r + 1u) % NKQ);
    }
    i = 0;
    for (uint32_t e = 0; e <= kev_n; e++) {
        uint32_t at = e < kev_n ? kev_at[e] : n;
        if (at > i) { keys_render(kbl + i, kbr + i, at - i); i = at; }
        if (e < kev_n) key_on(kev_note[e], 0.85f, kev_gate[e]);
    }
    for (uint32_t k = 0; k < n; k += 4) scope_keys[scope_ki++ % 120u] = kbl[k] + kbr[k];
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    static float pl[APP_BLOCK], pr[APP_BLOCK], bb[APP_BLOCK], ll[APP_BLOCK], lr2[APP_BLOCK], dl[APP_BLOCK], dr[APP_BLOCK], sl[APP_BLOCK], sr[APP_BLOCK], rv[APP_BLOCK];
    float gain = (float)master_q12 / 4096.0f * 8000000.0f;
    const float pad_d = (float)fxp[FX_PAD_D] / 100.0f, pad_r = (float)fxp[FX_PAD_R] / 100.0f;
    const float drm_d = (float)fxp[FX_DRM_D] / 100.0f, drm_r = (float)fxp[FX_DRM_R] / 100.0f;
    const float bas_d = (float)fxp[FX_BAS_D] / 100.0f, bas_r = (float)fxp[FX_BAS_R] / 100.0f;
    const float key_d = (float)fxp[FX_KEY_D] / 100.0f, key_r = (float)fxp[FX_KEY_R] / 100.0f;
    const float led_d = (float)fxp[FX_LED_D] / 100.0f, led_r = (float)fxp[FX_LED_R] / 100.0f;
    int on2;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    clk_block(n);
    arp_block();                                     /* the arp's notes for this block, before the second core starts */
    drum_job_n = n;
    plat_cpu2_sync();
    on2 = two_cores && plat_cpu2_on() && plat_cpu2_run(drum_job, 0);
    for (uint32_t k = 0; k < n; k++)
        pl[k] = pr[k] = bb[k] = ll[k] = lr2[k] = 0.0f;
    pad_render(pl, pr, n);                           /* the intro's chime and bell (pad.c) */
    synths_block(pl, pr, bb, n);                     /* the pad and the bass, the chord track */
    lead_block(ll, lr2, n);                          /* the lead: the keyboard and the hook */
    if (!on2 || plat_cpu2_wait() != 0)
        drum_job(0);                                 /* one core, or the second dropped it: here */
    {   /* PUMP: the kicks of this block duck the pad, the bass and the keys */
        uint16_t kicks[MAX_EV];
        int nk = 0;
        for (uint32_t e = 0; e < ev_n; e++)
            if ((pat.on[D_KICK] >> ev_step[e] & 1u) && !(mutes & M_DRM) && !perf.fill) kicks[nk++] = ev_at[e];
        perf_duck(pl, pr, bb, kbl, kbr, kicks, nk, n);
    }
    for (uint32_t k = 0; k < n; k++) {               /* the mix, and what each part sends to the FX */
        dl[k] = pl[k] + bb[k] + dbl[k] + kbl[k] + ll[k];
        dr[k] = pr[k] + bb[k] + dbr[k] + kbr[k] + lr2[k];
        sl[k] = pl[k] * pad_d + bb[k] * bas_d + dbs[k] * drm_d + kbl[k] * key_d + ll[k] * led_d;
        sr[k] = pr[k] * pad_d + bb[k] * bas_d + dbs[k] * drm_d + kbr[k] * key_d + lr2[k] * led_d;
        rv[k] = 0.5f * (pl[k] + pr[k]) * pad_r + bb[k] * bas_r + dbs[k] * drm_r + 0.5f * (kbl[k] + kbr[k]) * key_r + ll[k] * led_r;
    }
    perf_rise(dl, dr, rv, n);                        /* RISE: noise into the mix and the reverb */
    fx_process(dl, dr, sl, sr, rv, n);
    perf_master(dl, dr, n);                          /* FILTER and TAPE on the finished mix */
    for (uint32_t k = 0; k < n; k++) {
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * k] = (int32_t)(soft(dl[k] * 1.1f) * gain_now);
        lr[2 * k + 1] = (int32_t)(soft(dr[k] * 1.1f) * gain_now);
    }
}

void app_panic(void)
{
    pad_panic();
    for (int s = 0; s < NDRUM; s++)
        dv[s].on = 0;
    for (int i = 0; i < NKV; i++)
        kv[i].note = -1;
    lv.note = -1;
    clk.run = 0;
}

void app_init(void)
{
    pad_init();
    fx_init();
    keys_init();
    lead_init();
    drum_defaults();
    harmony_defaults();
    for (int i = 0; i < NPV; i++)
        pv[i].note = -1;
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
enum { ST_INTRO, ST_HOME, ST_SEQ, ST_CHORDS, ST_SOUND, ST_FX, ST_ARP, ST_SYS, ST_DREAM, ST_SONG, ST_PERF };
static struct {
    uint8_t stage, diag, lane, page;              /* page: the grid's knob page (0 TUNE..LEVEL, 1 SNAP..PAN) */
    uint32_t audition_at;
    uint8_t slot, cpage, spage, eng, last_grid, fpage, apage, prev_stage, set_dirty;
    uint32_t trans_at, frame, glint_at, act_seen[5], act_at[5];
    uint8_t last_chord, sslot, have[NSONG];
    uint32_t save_down;
    uint32_t lead_keys;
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
static void draw_home_panel(uint32_t now)
{
    int32_t px0 = 10, py0 = 158, k;
    char t[48];
    glass_panel(px0, py0, 220, 76, C_MAG);
    if (now < ui.msg_until) {                                     /* a message for a moment */
        cv_text(px0 + 8, py0 + 3, &FONT_XS, ui.msg[0], C_YELLOW);
        cv_text(px0 + 12 + text_w(&FONT_XS, ui.msg[0]), py0 + 3, &FONT_XS, ui.msg[1], C_INK);
    } else {
        cv_text(px0 + 8, py0 + 3, &FONT_XS, clk.run ? "PLAYING" : "STOPPED", clk.run ? C_CYAN : C_SOFT);
        t[0] = 0; cat(t, NOTE_NAME[hx.key]); cat(t, " . "); catn(t, tempo.bpm); cat(t, " BPM");
        cv_text(px0 + 70, py0 + 3, &FONT_XS, t, C_LAV);
    }
    for (k = 0; k < NSCENE; k++) {                                /* the scenes: this one lit, the next one blinking */
        int32_t x = px0 + 132 + k * 21, y = py0 + 3;
        char sc[2] = {(char)('A' + k), 0};
        int on = k == scene_cur, next = k == scene_next && (now / 200u) & 1u;
        if (on || next) box(x, y, 17, 14, next ? C_YELLOW : C_MAG, 256);
        else frame_rect(x, y, 17, 14, RGB(75, 22, 112), 256);
        cv_text(x + (17 - text_w(&FONT_XS, sc)) / 2, y - 1, &FONT_XS, sc, on || next ? RGB(5, 4, 13) : C_LAV);
    }
    for (k = 0; k < hx.len; k++) {                                /* the chords: the one playing lit */
        int32_t w = hx.len == 8 ? 25 : 50, x = px0 + 7 + k * (w + 2), y = py0 + 21;
        int on = k == chord_now && (clk.run || audition_req >= 0);
        char nm[12];
        chord_name(&hx.ch[k], nm);
        if (on) { box(x, y, w, 18, C_MAG, 256); }
        else frame_rect(x, y, w, 18, RGB(75, 22, 112), 256);
        if (hx.len == 8) { nm[3] = 0; }
        cv_text(x + (w - text_w(&FONT_XS, nm)) / 2, y + 1, &FONT_XS, nm, on ? RGB(5, 4, 13) : C_LAV);
    }
    for (k = 0; k < NSTEP; k++) {                                 /* the bar: 16 lights, the step playing lit */
        int32_t x = px0 + 8 + k * 13, y = py0 + 46;
        int on = clk.run && clk.step == k, beat = (k & 3) == 0;
        box(x, y, 10, 5, on ? C_CYAN : beat ? RGB(75, 22, 112) : RGB(42, 14, 74), 256);
    }
    {   /* the parts: a light each, flashing as it plays */
        static const char *const TR[5] = {"DRM", "BAS", "PAD", "LEAD", "ARP"};
        static const uint16_t TC[5] = {RGB(255, 46, 151), RGB(0, 240, 255), RGB(228, 0, 255), RGB(255, 138, 31), RGB(255, 229, 59)};
        for (k = 0; k < 5; k++) {
            int32_t x = px0 + 8 + k * 42, y = py0 + 58;
            uint32_t age = now - ui.act_at[k];
            int32_t a = age < 260u ? 256 - (int32_t)age * 180 / 260 : 76, r, g, b;
            int muted = mutes >> k & 1u;
            px_unpack(TC[k], &r, &g, &b);
            if (muted) {                                          /* muted: a dark ring, the name struck through */
                frame_rect(x + 1, y + 3, 7, 7, RGB(75, 22, 112), 256);
                cv_text(x + 11, y, &FONT_XS, TR[k], RGB(75, 60, 110));
                box(x + 10, y + 8, text_w(&FONT_XS, TR[k]) + 2, 1, RGB(150, 140, 190), 200);
                continue;
            }
            disc((float)x + 4.0f, (float)y + 6.0f, 3.6f, r, g, b, a);
            if (age < 260u) for (int q = 1; q < 4; q++) glow(x + 4, y + 6 - 4 - q, r, g, b, a / (q + 1));
            cv_text(x + 11, y, &FONT_XS, TR[k], a > 120 ? TC[k] : RGB(150, 140, 190));
        }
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
        if (tl)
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
            cv_text((SW - text_w(&FONT_XS, TAGLINE)) / 2, 50, &FONT_XS, TAGLINE, C_CYAN);
            if (S0 + SH > 158)
                draw_home_panel(now);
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
static void finish_strip(void)
{
    uint32_t now = plat_ms(), since = now - ui.trans_at;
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
        nm[0] = "BASS"; nm[1] = "PAD"; nm[2] = "PUMP"; nm[3] = "LENGTH";
        cat(val[0], BPAT[arr.bpat].tag); pos[0] = arr.bpat * 100 / (NBPAT - 1);
        cat(val[1], RPAT[arr.rpat].tag); pos[1] = arr.rpat * 100 / (NRPAT - 1);
        catn(val[2], pd[PD_PUMP]); pos[2] = pd[PD_PUMP];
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
static void sound_knobs(const char **nm, int32_t *pos, char val[4][12])
{
    for (int k = 0; k < 4; k++) {
        int pi = ui.spage * 4 + k;
        uint8_t v = ui.eng == 3 ? ld[pi % NLD] : ui.eng == 2 ? ky[pi % NKY] : ui.eng ? bs[pi] : pd[pi];
        nm[k] = ui.eng == 3 ? LD_NAME[pi % NLD] : ui.eng == 2 ? KY_NAME[pi % NKY] : ui.eng ? BS_NAME[pi] : PD_NAME[pi];
        val[k][0] = 0;
        if (ui.eng == 0 && pi == PD_CHORUS) { cat(val[k], CHORUS_NAME[v & 3]); pos[k] = (v & 3) * 33; }
        else if (ui.eng == 1 && pi == BS_OCT) { catn(val[k], (int32_t)v - 1); pos[k] = v * 50; }
        else { catn(val[k], v); pos[k] = v; }
    }
}

static void draw_sound(void)
{
    static const stop_t RIDGE_SKY[] = {{0, 11, 16, 51}, {256, 75, 22, 112}};
    char t[48], val[4][12];
    const char *nm[4];
    int32_t pos[4];
    static const char *const ENG_NAME[4] = {"PAD", "BASS", "KEYS", "LEAD"};
    const uint8_t *p = ui.eng == 1 ? bs : pd;
    uint16_t ec = ui.eng == 3 ? C_ORANGE : ui.eng == 2 ? C_YELLOW : ui.eng ? C_CYAN : C_MAG;
    /* the envelope as a ridge: attack, decay to sustain, release (in screen x) */
    float a = (float)p[ui.eng ? BS_ATK : PD_ATK], d = (float)p[ui.eng ? BS_DEC : PD_DEC], su = (float)p[ui.eng ? BS_SUS : PD_SUS],
          re = (float)p[ui.eng ? BS_REL : PD_REL];
    if (ui.eng == 2) { a = (float)ky[KY_ATK]; d = (float)ky[KY_DECAY]; su = 0.0f; re = (float)ky[KY_REL]; }
    if (ui.eng == 3) { a = (float)ld[LD_ATK] * 0.6f; d = 40.0f; su = LP[lead_patch].s * 100.0f; re = LP[lead_patch].r * 100.0f; }
    float x1 = 14.0f + a * 0.6f, x2 = x1 + 10.0f + d * 0.5f, x3 = x2 + 40.0f, x4 = fm_minf(x3 + 10.0f + re * 0.9f, 226.0f);
    float ytop = 132.0f, ybot = 188.0f, ys = ybot - (ybot - ytop) * su / 100.0f;
    sound_knobs(nm, pos, val);
    t[0] = 0;
    if (ui.eng == 2) { cat(t, KP[key_patch].name); cat(t, ui.spage ? "  .  2/2" : "  .  1/2"); }
    else if (ui.eng == 3) { cat(t, LP[lead_patch].name); cat(t, ui.spage ? "  .  2/2" : "  .  1/2"); }
    else { cat(t, PAGE_NAME[ui.spage]); cat(t, "  .  SELECT: "); cat(t, ENG_NAME[(ui.eng + 1) % 4]); }
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(ui.eng == 3 ? T_LEAD : ui.eng == 2 ? T_KEYS : ui.eng ? T_BASS : T_PAD, ec, t);
        if (S0 < 124) {                                           /* the scope: the engine's last sound */
            const float *sc = ui.eng == 3 ? scope_lead : ui.eng == 2 ? scope_keys : ui.eng ? scope_bass : scope_pad;
            uint32_t at = ui.eng == 2 ? scope_ki : ui.eng ? 110u : scope_i;
            int32_t er, eg, eb;
            frame_rect(8, 42, 224, 76, RGB(75, 22, 112), 256);
            for (int gx = 1; gx < 8; gx++) box(8 + gx * 28, 43, 1, 74, RGB(30, 22, 56), 256);
            box(9, 80, 222, 1, RGB(46, 35, 80), 256);
            px_unpack(ec, &er, &eg, &eb);
            for (int i = 1; i < 110; i++) {
                float v0 = sc[(at + 10u + (uint32_t)i - 1u) % 120u] * (ui.eng ? 30.0f : 90.0f);
                float v1 = sc[(at + 10u + (uint32_t)i) % 120u] * (ui.eng ? 30.0f : 90.0f);
                float y0 = 80.0f - fm_clampf(v0, -34.0f, 34.0f), y1 = 80.0f - fm_clampf(v1, -34.0f, 34.0f);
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
        footer(nm, pos, val, ec, ui.spage, ui.eng >= 2 ? 2 : 4);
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
        nm[0] = "SOUND"; nm[1] = "LOW"; nm[2] = "BRIGHT"; nm[3] = "LEVEL";
        catn(val[0], key_patch + 1); pos[0] = key_patch * 100 / (NKP - 1);
        cat(val[1], NOTE_NAME[arp.base % 12]); catn(val[1], arp.base / 12 - 1); pos[1] = (arp.base - 36) * 100 / 48;
        catn(val[2], ky[KY_BRIGHT]); pos[2] = ky[KY_BRIGHT];
        catn(val[3], ky[KY_LEVEL]); pos[3] = ky[KY_LEVEL];
    }
}

static void draw_arp(void)
{
    char t[48], val[4][12];
    const char *nm[4];
    int32_t pos[4];
    uint32_t now_step = clk.steps;
    arp_knobs(nm, pos, val);
    t[0] = 0; cat(t, KP[key_patch].name); cat(t, "  .  "); cat(t, AM_NAME[arp.mode]); cat(t, " "); cat(t, AR_NAME[arp.rate]);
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
static void dream_row(int r, char *v)               /* what a row of the DREAM page shows */
{
    char nm[12];
    v[0] = 0;
    switch (r) {
    case L_KEY: cat(v, NOTE_NAME[hx.key]); cat(v, " . "); catn(v, tempo.bpm); cat(v, " BPM"); break;
    case L_CHORDS:
        for (int i = 0; i < 4 && i < hx.len; i++) { chord_name(&hx.ch[i], nm); nm[6] = 0; cat(v, nm); cat(v, " "); }
        break;
    case L_DRUMS: cat(v, GROOVE[tempo.groove].name); cat(v, " . "); cat(v, KIT_NAME[drm.kit]); break;
    case L_BASS: cat(v, BPAT[arr.bpat].name); break;
    case L_PAD: cat(v, RPAT[arr.rpat].name); cat(v, " . CHORUS "); cat(v, CHORUS_NAME[pd[PD_CHORUS] & 3]); break;
    case L_KEYS: cat(v, KP[key_patch].name); cat(v, " . "); cat(v, AM_NAME[arp.mode]); break;
    default: {                                                  /* the lead: its sound and the hook's first notes */
        int nn = 0;
        cat(v, LP[lead_patch].name); cat(v, " .");
        for (int k = 0; k < LM_N && nn < 5; k++)
            if (lm[k] > LM_TIE) { cat(v, " "); cat(v, NOTE_NAME[(hx.key + 120 + deg_semi(lm[k])) % 12]); nn++; }
        break;
    }
    }
}

static void draw_dream(void)
{
    static const uint16_t RC[NLOCK] = {RGB(255, 229, 59), RGB(228, 0, 255), RGB(255, 46, 151), RGB(0, 240, 255), RGB(228, 0, 255), RGB(255, 229, 59), RGB(255, 138, 31)};
    char t[48], val[4][12];
    const char *nm[4] = {"MOOD", "BUSY", "BRIGHT", "SWING"};
    int32_t pos[4] = {dr.mood * 33, dr.busy, dr.bright, dr.swing * 100 / 60};
    for (int k = 0; k < 4; k++) val[k][0] = 0;
    cat(val[0], MOOD_NAME[dr.mood]); catn(val[1], dr.busy); catn(val[2], dr.bright); catn(val[3], dr.swing);
    t[0] = 0; cat(t, "REC: ROLL . EDIT: HOOK . 1-7: LOCK");
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(T_DREAM, C_YELLOW, t);
        for (int r = 0; r < NLOCK; r++) {
            int32_t y = 41 + r * 22;
            int lk = dr.lock >> r & 1u;
            char v[48];
            if (lk) box(6, y, 228, 20, RC[r], 40);
            frame_rect(6, y, 228, 20, lk ? RC[r] : RGB(46, 35, 80), 256);
            cv_text(12, y + 2, &FONT_XS, LOCK_NAME[r], RC[r]);
            dream_row(r, v);
            cv_text(70, y + 2, &FONT_XS, v, C_INK);
            /* the lock: shut and lit, or open */
            frame_rect(216, y + 9, 10, 8, lk ? RC[r] : RGB(110, 96, 150), 256);
            if (lk) box(217, y + 10, 8, 6, RC[r], 256);
            box(218, y + 4, 1, 5, lk ? RC[r] : RGB(110, 96, 150), 256);
            box(lk ? 223 : 224, y + 4, 1, lk ? 5 : 3, lk ? RC[r] : RGB(110, 96, 150), 256);
            box(218, y + 3, lk ? 6 : 7, 1, lk ? RC[r] : RGB(110, 96, 150), 256);
        }
        footer(nm, pos, val, C_YELLOW, 0, 1);
        finish_strip();
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* ---------------------------------------------------------------- SONGS */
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
            static const char *const LB[6] = {"CPU", "DROPOUTS", "CORES", "VOICES", "FLASH", "BOOTS"};
            for (int r = 0; r < 6; r++) {
                int32_t y = 46 + r * 24;
                char v[40];
                v[0] = 0;
                box(8, y + 18, 224, 1, RGB(42, 14, 74), 256);
                cv_text(10, y, &FONT_XS, LB[r], C_LAV);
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
                else if (r == 2) { cat(v, two_cores && plat_cpu2_on() ? "2" : "1  (THE SECOND IS OFF)"); }
                else if (r == 3) { cat(v, "PAD "); catn(v, pad_voices()); cat(v, "  BASS "); catn(v, bv.note >= 0); cat(v, "  DRM "); catn(v, drums_on()); cat(v, "  KEY "); catn(v, keys_voices()); }
                else if (r == 4) { cat(v, save_state > 0 ? "SAVES" : save_state < 0 ? "SAVE FAILED" : "..."); }
                else { catn(v, (int32_t)set.boots); }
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
    if (ui.stage != ST_SYS && ui.stage != ST_SONG && ui.stage != ST_DREAM && ui.stage != ST_PERF) song_dirty = 1;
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
            else if (e == EN_K3) { pd[PD_PUMP] = (uint8_t)clamp((int32_t)pd[PD_PUMP] + d * 2, 0, 100); catn(v, pd[PD_PUMP]); app_say("PUMP", v); }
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
    if (ui.stage == ST_DREAM) {                                   /* DREAM: how it rolls; PRESET rolls again */
        if (e == EN_PRESET) { dream_roll(1); if (!clk.run) clk_start = 1; app_say("DREAM", MOOD_NAME[dr.mood]); return; }
        if (e == EN_K1) { dr.mood = (uint8_t)clamp((int32_t)dr.mood + st, 0, NMOOD - 1); app_say("MOOD", MOOD_NAME[dr.mood]); }
        else if (e == EN_K2) { dr.busy = (uint8_t)clamp((int32_t)dr.busy + d * 2, 0, 100); catn(v, dr.busy); app_say("BUSY", v); }
        else if (e == EN_K3) { dr.bright = (uint8_t)clamp((int32_t)dr.bright + d * 2, 0, 100); catn(v, dr.bright); app_say("BRIGHT", v); }
        else if (e == EN_K4) { dr.swing = (uint8_t)clamp((int32_t)dr.swing + d, 0, 60); catn(v, dr.swing); app_say("SWING", v); }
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
        if (e == EN_PRESET) { key_patch = (uint8_t)clamp((int32_t)key_patch + st, 0, NKP - 1); app_say("KEYS", KP[key_patch].name); return; }
        if (e < EN_K1 || e > EN_K4) return;
        if (ui.apage == 0) {
            if (e == EN_K1) { arp.mode = (uint8_t)clamp((int32_t)arp.mode + st, 0, NAM - 1); app_say("ARP", AM_NAME[arp.mode]); }
            else if (e == EN_K2) { arp.rate = (uint8_t)clamp((int32_t)arp.rate + st, 0, NAR - 1); app_say("RATE", AR_NAME[arp.rate]); }
            else if (e == EN_K3) { arp.oct = (uint8_t)clamp((int32_t)arp.oct + st, 1, 3); catn(v, arp.oct); app_say("OCTAVES", v); }
            else { arp.gate = (uint8_t)clamp((int32_t)arp.gate + d * 2, 5, 100); catn(v, arp.gate); app_say("GATE", v); }
        } else {
            if (e == EN_K1) { key_patch = (uint8_t)clamp((int32_t)key_patch + st, 0, NKP - 1); app_say("KEYS", KP[key_patch].name); }
            else if (e == EN_K2) { arp.base = (uint8_t)clamp((int32_t)arp.base + st, 36, 84); cat(v, NOTE_NAME[arp.base % 12]); catn(v, arp.base / 12 - 1); app_say("LOW", v); }
            else if (e == EN_K3) { ky[KY_BRIGHT] = (uint8_t)clamp((int32_t)ky[KY_BRIGHT] + d * 2, 0, 100); catn(v, ky[KY_BRIGHT]); app_say("BRIGHT", v); }
            else { ky[KY_LEVEL] = (uint8_t)clamp((int32_t)ky[KY_LEVEL] + d * 2, 0, 100); catn(v, ky[KY_LEVEL]); app_say("LEVEL", v); }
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
    if (ui.stage == ST_SOUND) {                                   /* the pad's or the bass's sound */
        static const char *const EN3[4] = {"PAD", "BASS", "KEYS", "LEAD"};
        if (e == EN_SELECT) { ui.eng = (uint8_t)((ui.eng + 4 + st) % 4); ui.spage = 0; app_say("SOUND", EN3[ui.eng]); return; }
        if (e == EN_PRESET && ui.eng == 2) { key_patch = (uint8_t)clamp((int32_t)key_patch + st, 0, NKP - 1); app_say("KEYS", KP[key_patch].name); return; }
        if (e == EN_PRESET && ui.eng == 3) { lead_patch = (uint8_t)clamp((int32_t)lead_patch + st, 0, NLP - 1); app_say("LEAD", LP[lead_patch].name); return; }
        if (e < EN_K1 || e > EN_K4) return;
        if (ui.eng == 3) {
            int pi = (ui.spage * 4 + (e - EN_K1)) % NLD;
            ld[pi] = (uint8_t)clamp((int32_t)ld[pi] + d * 2, 0, 100);
            catn(v, ld[pi]);
            app_say(LD_NAME[pi], v);
            return;
        }
        if (ui.eng == 2) {
            int pi = (ui.spage * 4 + (e - EN_K1)) % NKY;
            ky[pi] = (uint8_t)clamp((int32_t)ky[pi] + d * 2, 0, 100);
            catn(v, ky[pi]);
            app_say(KY_NAME[pi], v);
            return;
        }
        {
            int pi = ui.spage * 4 + (e - EN_K1);
            uint8_t *u = ui.eng ? &bs[pi] : &pd[pi];
            if (!ui.eng && pi == PD_CHORUS) { *u = (uint8_t)((*u + 4 + st) % 4); app_say("CHORUS", CHORUS_NAME[*u]); return; }
            if (ui.eng && pi == BS_OCT) { *u = (uint8_t)clamp((int32_t)*u + st, 0, 2); catn(v, (int32_t)*u - 1); app_say("OCTAVE", v); return; }
            *u = (uint8_t)clamp((int32_t)*u + d * 2, 0, 100);
            catn(v, *u);
            app_say(ui.eng ? BS_NAME[pi] : PD_NAME[pi], v);
        }
        return;
    }
    if (e == EN_PRESET) { groove_load(clamp((int32_t)tempo.groove + st, 0, NGROOVE - 1)); app_say("GROOVE", GROOVE[tempo.groove].name); return; }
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

static void input(void)
{
    uint32_t keys = plat_keys(), btn = plat_buttons(), now = plat_ms(), lit = 0, leds;
    uint32_t kdown = keys & ~ui.keys, kup = ~keys & ui.keys, bdown = btn & ~ui.btn;
    int sel_held = btn >> B_SEL & 1u;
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
        if (bdown >> B_SEQ & 1u)                                  /* SEQ: the drums, again the chords */
            ui.stage = ui.stage == ST_SEQ ? ST_CHORDS : ui.stage == ST_CHORDS ? ST_SEQ : (ui.last_grid ? ui.last_grid : ST_SEQ);
        if (ui.stage == ST_SEQ || ui.stage == ST_CHORDS) ui.last_grid = ui.stage;
        if (bdown >> B_ENV & 1u) ui.stage = ST_SOUND;
        if (bdown >> B_FX & 1u) ui.stage = ST_FX;
        if (bdown >> B_ARP & 1u) ui.stage = ST_ARP;
        if (bdown >> B_LFO & 1u) ui.stage = ST_PERF;
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_DREAM) { dream_hook(); app_say("HOOK", "NEW"); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_ARP) { ui.apage ^= 1u; app_say("EDIT", ui.apage ? "SOUND LOW BRIGHT LEVEL" : "MODE RATE OCTAVE GATE"); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_FX) { ui.fpage = (uint8_t)((ui.fpage + 1u) % NFXPAGE); app_say("PAGE", FX_PAGE[ui.fpage]); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_CHORDS) { ui.cpage ^= 1u; app_say("EDIT", ui.cpage ? "BASS PAD PUMP LENGTH" : "ROOT TYPE VOICE KEY"); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_SOUND) { ui.spage = (uint8_t)((ui.spage + 1u) % (ui.eng >= 2 ? 2u : 4u)); app_say("PAGE", ui.eng >= 2 ? (ui.spage ? "2/2" : "1/2") : PAGE_NAME[ui.spage]); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_SEQ) { ui.page ^= 1u; app_say("EDIT", ui.page ? "SNAP DRIVE GATE PAN" : "TUNE DECAY TONE LEVEL"); }
        if (bdown >> B_HOME & 1u) { if (ui.stage == ST_HOME) intro_start(); else ui.stage = ST_HOME; }
        if (bdown >> B_GLO & 1u) ui.stage = ui.stage == ST_SYS ? ST_HOME : ST_SYS;
        if (bdown >> B_REC & 1u) {                                /* REC: the DREAM page; there, a roll; on SONGS, a new song */
            if (ui.stage == ST_DREAM) { dream_roll(1); if (!clk.run) clk_start = 1; app_say("DREAM", MOOD_NAME[dr.mood]); }
            else if (ui.stage == ST_SONG) { song_defaults(); song_slot = ui.sslot; song_dirty = 1; app_say("NEW SONG", "SAVE TO KEEP"); }
            else ui.stage = ST_DREAM;
        }
        if (bdown >> B_OCTDN & 1u) { scene_go((scene_cur + NSCENE - 1) % NSCENE); app_say("SCENE", SCENE_NAME[scene_next >= 0 ? scene_next : scene_cur]); }
        if (bdown >> B_OCTUP & 1u) { scene_go((scene_cur + 1) % NSCENE); app_say("SCENE", SCENE_NAME[scene_next >= 0 ? scene_next : scene_cur]); }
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
        for (int e = 0; e < NE; e++) knob(e, plat_enc(e));
        for (uint32_t k = 0; k < NKEYS; k++) {
            uint32_t bit = 1u << k;
            if ((kup & bit) && (ui.lead_keys & bit)) { lead_key(LEAD_KEY0 + (int32_t)k, 0); ui.lead_keys &= ~bit; continue; }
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
            if ((ui.stage == ST_HOME || ui.stage == ST_PERF) && sel_held) {   /* SEL + a white key: 1-5 mute a part, 6-9 a scene */
                int w = white_index(k);
                if (kdown & bit) {
                    static const char *const TR[5] = {"DRUMS", "BASS", "PAD", "LEAD", "ARP"};
                    if (w >= 0 && w < 5) { mutes ^= (uint8_t)(1u << w); song_dirty = 1; app_say(TR[w], mutes >> w & 1u ? "MUTED" : "ON"); }
                    else if (w >= 5 && w < 9) { scene_go(w - 5); app_say("SCENE", SCENE_NAME[w - 5]); }
                }
                continue;
            }
            if (ui.stage == ST_DREAM) {                           /* DREAM: white keys 1-6 lock a part */
                int w = white_index(k);
                if ((kdown & bit) && w >= 0 && w < NLOCK) { dr.lock ^= (uint8_t)(1u << w); app_say(LOCK_NAME[w], dr.lock >> w & 1u ? "LOCKED" : "FREE"); }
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
            } else if (ui.stage == ST_ARP || (ui.stage == ST_SOUND && ui.eng == 2)) {   /* the keys' sound; the arp takes held keys */
                if (kdown & bit) { if (!clk.run || ui.stage == ST_SOUND) keys_key(53 + (int32_t)k, 1); }
                else if (kup & bit) keys_key(53 + (int32_t)k, 0);
            } else if (ui.stage == ST_HOME || (ui.stage == ST_SOUND && ui.eng == 3)) {   /* HOME and the lead's sound: the lead */
                if (kdown & bit) { lead_key(LEAD_KEY0 + (int32_t)k, 1); ui.lead_keys |= bit; }
                else if (kup & bit) pad_key(53 + (int32_t)k, 0);  /* (a pad note held from another page) */
            } else if (ui.stage == ST_SOUND && ui.eng == 1) {     /* the sound page, BASS: the keys play the bass */
                if (kdown & bit) pad_key(29 + (int32_t)k, 2);
                else if (kup & bit) pad_key(29 + (int32_t)k, 3);
            } else {                                              /* home and the pad's sound: the keys play the pad */
                if (kdown & bit) pad_key(53 + (int32_t)k, 1);
                else if (kup & bit) pad_key(53 + (int32_t)k, 0);
            }
        }
        arp_held = ui.stage == ST_ARP && clk.run ? keys : 0u;     /* the arp walks the keys held on its page */
        if (ui.stage == ST_DREAM)                                 /* the locks on the white keys */
            for (int i = 0; i < NLOCK; i++) if (dr.lock >> i & 1u) lit |= 1u << WHITE[i];
        if (ui.stage == ST_PERF && !sel_held) {                   /* PERFORM: the chord key held, the tricks on */
            if (perf.live >= 0) lit |= 1u << WHITE[perf.live];
            if (perf.fill) lit |= 1u << BLACK[0];
            if (perf.rep) lit |= 1u << BLACK[1];
            if (perf.tape) lit |= 1u << BLACK[2];
            if (ui.rise_t0) lit |= 1u << BLACK[3];
        }
        if ((ui.stage == ST_HOME || ui.stage == ST_PERF) && sel_held) {   /* SEL held: the parts playing, and the scene */
            for (int i = 0; i < 5; i++) if (!(mutes >> i & 1u)) lit |= 1u << WHITE[i];
            lit |= 1u << WHITE[5 + scene_cur];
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
    leds = btn | (clk.run ? LED_PLAY_GREEN : 0u) | (ui.stage == ST_SEQ || ui.stage == ST_CHORDS ? 1u << B_SEQ : 0u) | (ui.stage == ST_SOUND ? 1u << B_ENV : 0u) | (ui.stage == ST_FX ? 1u << B_FX : 0u) | (ui.stage == ST_ARP ? 1u << B_ARP : 0u) | (ui.stage == ST_SYS ? 1u << B_GLO : 0u) | (song_dirty ? 1u << B_SAVE : 0u) | (ui.stage == ST_DREAM ? 1u << B_REC : 0u) | (ui.stage == ST_PERF ? 1u << B_LFO : 0u) | (scene_next >= 0 && (now / 200u) & 1u ? 3u << B_OCTDN : 0u) | (ui.stage == ST_SEQ && ui.page ? 1u << B_EDIT : 0u);
    {   /* HOME (SEL not held): the lead's keys: the scale glowing, the chord playing brighter, the keys played lit */
        uint32_t dimk = 0, midk = 0;
        if (ui.stage == ST_HOME && !(ui.btn >> B_SEL & 1u)) {
            uint16_t pcs = chord_pcs(chord_now);
            for (uint32_t k = 0; k < NKEYS; k++) {
                int pc = (int)((LEAD_KEY0 + k + 120u - hx.key) % 12u);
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
    for (int k = 0; k < 5; k++)                                  /* the parts that played: their lights */
        if (act_n[k] != ui.act_seen[k]) { ui.act_seen[k] = act_n[k]; ui.act_at[k] = now; }
    perf.rise_now = (uint8_t)(ui.rise_t0 ? clamp((int32_t)perf.rise + (int32_t)((now - ui.rise_t0) / 30u), 0, 100) : perf.rise);   /* the RISE key builds over 3 s */
    if (ui.stage != ST_PERF && (perf.fill | perf.rep | perf.tape | (ui.rise_t0 != 0) | (perf.live >= 0))) {   /* left the page: the tricks let go */
        perf.fill = perf.rep = perf.tape = 0; ui.rise_t0 = 0;
        if (perf.live >= 0) { perf.live = -1; chord_live = 0; if (!clk.run) audition_req = -2; }
    }
    if (chord_now != ui.last_chord) { ui.last_chord = chord_now; if (clk.run) ui.glint_at = now; }
    if (now - ui.last_draw >= (set.fps == 0 ? 33u : set.fps == 1 ? 50u : 66u)) {
        ui.last_draw = now;
        ui.frame++;
        if (ui.stage == ST_SEQ) draw_seq(now);
        else if (ui.stage == ST_CHORDS) draw_chords();
        else if (ui.stage == ST_SOUND) draw_sound();
        else if (ui.stage == ST_FX) draw_fx();
        else if (ui.stage == ST_ARP) draw_arp();
        else if (ui.stage == ST_SYS) draw_sys();
        else if (ui.stage == ST_DREAM) draw_dream();
        else if (ui.stage == ST_SONG) draw_songs();
        else if (ui.stage == ST_PERF) draw_perf(now);
        else draw_scene(ui.stage == ST_INTRO ? t : 100000u, now, ui.stage == ST_HOME);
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
    else if (!strcmp(what, "padv")) *got = pad_voices();
    else if (!strcmp(what, "bass")) *got = bv.note;
    else if (!strcmp(what, "prog")) *got = hx.prog;
    else if (!strcmp(what, "slot_root")) *got = hx.ch[ui.slot].root;
    else if (!strcmp(what, "fpage")) *got = ui.fpage;
    else if (!strcmp(what, "keysv")) *got = keys_voices();
    else if (!strcmp(what, "scene")) *got = scene_cur;
    else if (!strcmp(what, "filter")) *got = perf.filter;
    else if (!strcmp(what, "live")) *got = perf.live;
    else if (!strcmp(what, "chordnow")) *got = chord_now;
    else if (!strcmp(what, "tape")) *got = ts.on;
    else if (!strcmp(what, "rollempty")) {   /* DREAM's drums, rolled 100 times in each mood: how often EMPTY came up */
        uint8_t mood = dr.mood, kit = drm.kit, sw = tempo.swing, g0 = tempo.groove;
        uint16_t on[NDRUM], acc[NDRUM];
        int c = 0;
        for (int i = 0; i < NDRUM; i++) { on[i] = pat.on[i]; acc[i] = pat.acc[i]; }
        for (int m = 0; m < NMOOD; m++) for (int r = 0; r < 100; r++) { dr.mood = (uint8_t)m; dream_drums(); c += tempo.groove == G_EMPTY; }
        for (int i = 0; i < NDRUM; i++) { pat.on[i] = on[i]; pat.acc[i] = acc[i]; }
        dr.mood = mood; drm.kit = kit; tempo.swing = sw; tempo.groove = g0;
        *got = c;
    }
    else if (!strcmp(what, "lnote")) *got = lv.note >= 0 && lv.stage < 2 ? lv.note : -1;
    else if (!strcmp(what, "lauto")) *got = lv.auto_on;
    else if (!strcmp(what, "lpatch")) *got = lead_patch;
    else if (!strcmp(what, "lnotes")) { int c = 0; for (int k = 0; k < LM_N; k++) c += lm[k] > LM_TIE; *got = c; }
    else if (!strcmp(what, "dimk")) *got = (int32_t)ui.dimk;
    else if (!strcmp(what, "midk")) *got = (int32_t)ui.midk;
    else if (!strcmp(what, "mutes")) *got = mutes;
    else if (!strcmp(what, "songslot")) *got = song_slot;
    else if (!strcmp(what, "dirty")) *got = song_dirty;
    else if (!strcmp(what, "rolls")) *got = (int)dr.rolls;
    else if (!strcmp(what, "key")) *got = hx.key;
    else if (!strcmp(what, "c0q")) *got = hx.ch[0].q;
    else if (!strcmp(what, "arpn")) *got = (int)arp_hist_w;
    else if (!strcmp(what, "arpmode")) *got = arp.mode;
    else if (!strcmp(what, "patch")) *got = key_patch;
    else if (!strncmp(what, "fx", 2) && what[2] >= '0' && what[2] <= '9') *got = fxp[atoi(what + 2) % NFX];   /* fxN */
    else if (!strcmp(what, "cores")) *got = two_cores && plat_cpu2_on() ? 2 : 1;
    else return 0;
    return 1;
}
#endif
