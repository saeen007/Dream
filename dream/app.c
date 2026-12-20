/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: dreamwave / chillwave / synthwave firmware for the M-VAVE FM-1.
 * Layer 1: the boot intro, the home scene (its grid rolls with the beat, its sun pulses on the kick), the drums and
 * the clock (pad.c's test pad still on the keys at home), the drum grid. Part of the unity build (device/unity.c,
 * host/plat_host.c), after the platform: gfx.c and announce.c are in scope. */
#include "fastmath.h"
#include "logo.h"

/* ================================================================ settings === */
#define SET_MAGIC 0x44524D31u            /* "DRM1" */
typedef struct {
    uint32_t magic;
    uint32_t boots;                      /* starts counted and saved: the flash test */
} settings_t;
static settings_t set;
static int8_t save_state;                /* 0 not yet, 1 saved, -1 the save failed */
static uint8_t loaded;                   /* 1: the settings came back from the flash */

static void settings_load(void)
{
    loaded = plat_store_load(OBJ_SETTINGS, &set, sizeof set) == (int)sizeof set && set.magic == SET_MAGIC;
    if (!loaded) {
        set.magic = SET_MAGIC;
        set.boots = 0;
    }
}

#include "pad.c"
#include "drums.c"
#include "seq.c"
#include "harmony.c"
#include "synth.c"
#include "keys.c"
#include "fx.c"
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
        if (kq[r].on) key_on(kq[r].note, 0.9f, -1); else key_off(kq[r].note);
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
    static float pl[APP_BLOCK], pr[APP_BLOCK], bb[APP_BLOCK], dl[APP_BLOCK], dr[APP_BLOCK], sl[APP_BLOCK], sr[APP_BLOCK], rv[APP_BLOCK];
    float gain = (float)master_q12 / 4096.0f * 8000000.0f;
    const float pad_d = (float)fxp[FX_PAD_D] / 100.0f, pad_r = (float)fxp[FX_PAD_R] / 100.0f;
    const float drm_d = (float)fxp[FX_DRM_D] / 100.0f, drm_r = (float)fxp[FX_DRM_R] / 100.0f;
    const float bas_d = (float)fxp[FX_BAS_D] / 100.0f, bas_r = (float)fxp[FX_BAS_R] / 100.0f;
    const float key_d = (float)fxp[FX_KEY_D] / 100.0f, key_r = (float)fxp[FX_KEY_R] / 100.0f;
    int on2;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    clk_block(n);
    arp_block();                                     /* the arp's notes for this block, before the second core starts */
    drum_job_n = n;
    plat_cpu2_sync();
    on2 = two_cores && plat_cpu2_on() && plat_cpu2_run(drum_job, 0);
    for (uint32_t k = 0; k < n; k++)
        pl[k] = pr[k] = bb[k] = 0.0f;
    pad_render(pl, pr, n);                           /* the intro's chime and bell (pad.c) */
    synths_block(pl, pr, bb, n);                     /* the pad and the bass, the chord track */
    if (!on2 || plat_cpu2_wait() != 0)
        drum_job(0);                                 /* one core, or the second dropped it: here */
    for (uint32_t k = 0; k < n; k++) {               /* the mix, and what each part sends to the FX */
        dl[k] = pl[k] + bb[k] + dbl[k] + kbl[k];
        dr[k] = pr[k] + bb[k] + dbr[k] + kbr[k];
        sl[k] = pl[k] * pad_d + bb[k] * bas_d + dbs[k] * drm_d + kbl[k] * key_d;
        sr[k] = pr[k] * pad_d + bb[k] * bas_d + dbs[k] * drm_d + kbr[k] * key_d;
        rv[k] = 0.5f * (pl[k] + pr[k]) * pad_r + bb[k] * bas_r + dbs[k] * drm_r + 0.5f * (kbl[k] + kbr[k]) * key_r;
    }
    fx_process(dl, dr, sl, sr, rv, n);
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
    clk.run = 0;
}

void app_init(void)
{
    pad_init();
    fx_init();
    keys_init();
    drum_defaults();
    harmony_defaults();
    for (int i = 0; i < NPV; i++)
        pv[i].note = -1;
    groove_load(0);
    two_cores = plat_cpu2_set(1) == 0;
    save_state = 0;                      /* (a restart in the simulator keeps RAM) */
    settings_load();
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
enum { ST_INTRO, ST_HOME, ST_SEQ, ST_CHORDS, ST_SOUND, ST_FX, ST_ARP };
static struct {
    uint8_t stage, diag, lane, page;              /* page: the grid's knob page (0 TUNE..LEVEL, 1 SNAP..PAN) */
    uint32_t audition_at;
    uint8_t slot, cpage, spage, eng, last_grid, fpage, apage;   /* eng: PAD 0, BASS 1, KEYS 2 */   /* the chord slot, the chords' and sound's pages, PAD 0 / BASS 1 */
    uint32_t t0, last_draw, keys, btn;
    uint8_t chime_off, bell1, bell2;
    char msg[2][24];
    uint32_t msg_until;
} ui;

#define T_LOGO 1700u                     /* the logo starts to fall */
#define T_LAND (T_LOGO + 75u * 8u + 220u)   /* the last part has landed */
#define T_TAG (T_LAND + 300u)
#define T_END 5600u                      /* the intro hands over to the home screen */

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
static void draw_diag_panel(void)
{
    int32_t x, px0 = 10, py0 = 158;
    uint32_t cpu = plat_cpu_pct();
    char t[48];
    glass_panel(px0, py0, 220, 76, C_CYAN);
    cv_text(px0 + 8, py0 + 4, &FONT_XS, "TEST", C_YELLOW);
    cv_text(px0 + 70, py0 + 4, &FONT_XS, "GLO: BACK", C_LAV);
    cv_text(px0 + 8, py0 + 20, &FONT_XS, "FLASH", C_LAV);
    t[0] = 0;
    if (save_state > 0) { cat(t, "SAVED  BOOT #"); catn(t, (int32_t)set.boots); }
    else if (save_state < 0) cat(t, "SAVE FAILED");
    else cat(t, "...");
    cv_text(px0 + 56, py0 + 20, &FONT_XS, t, save_state < 0 ? RGB(255, 80, 80) : C_CYAN);
    cv_text(px0 + 8, py0 + 36, &FONT_XS, "CPU", C_LAV);
    for (x = 0; x < 90; x++) {
        int32_t lit = (int32_t)(cpu > 100u ? 100u : cpu) * 90 / 100;
        uint16_t c = x < lit ? (x < 54 ? C_CYAN : x < 72 ? C_ORANGE : C_PINK) : RGB(42, 14, 74);
        if (x % 3 != 2)
            box(px0 + 56 + x, py0 + 39, 1, 7, c, 256);
    }
    t[0] = 0; catn(t, (int32_t)cpu); cat(t, "%  XRUN "); catn(t, (int32_t)plat_xruns());
    cv_text(px0 + 152, py0 + 36, &FONT_XS, t, C_INK);
    cv_text(px0 + 8, py0 + 52, &FONT_XS, "VOICES", C_LAV);
    t[0] = 0; cat(t, "PAD "); catn(t, pad_voices()); cat(t, " DRM "); catn(t, drums_on()); cat(t, " KEY "); catn(t, keys_voices());
    cat(t, two_cores && plat_cpu2_on() ? "  2 CORES" : "  1 CORE");
    cv_text(px0 + 56, py0 + 52, &FONT_XS, t, C_INK);
}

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
        t[0] = 0; cat(t, NOTE_NAME[hx.key]); cat(t, " . "); catn(t, tempo.bpm); cat(t, " BPM . "); cat(t, GROOVE[tempo.groove].name);
        cv_text(px0 + 70, py0 + 3, &FONT_XS, t, C_LAV);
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
    cv_text(px0 + 8, py0 + 56, &FONT_XS, "SEQ . ARP . ENV SOUND . FX", C_SOFT);
}

/* -------------------------------------------------------- the planet scene */
static void draw_scene(uint32_t t, uint32_t now, int home)
{
    static uint32_t kicks_seen, kick_at;
    float light = home ? 1.0f : ease_out(ramp(t, 0, 900));
    float pulse, glint = home ? 0.0f : fm_clampf(1.0f - fm_fabsf((float)t - (float)T_LAND) / 260.0f, 0.0f, 1.0f);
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
        } else {
            cv_text((SW - text_w(&FONT_XS, TAGLINE)) / 2, 50, &FONT_XS, TAGLINE, C_CYAN);
            if (S0 + SH > 158) {
                if (ui.diag) draw_diag_panel();
                else draw_home_panel(now);
            }
        }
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

static void draw_seq(uint32_t now)
{
    char t[48];
    for (S0 = 0; S0 < 240; S0 += SH) {
        int32_t y, x, s, k, r, g, b;
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0;
        cv_y0 = 0;
        cv_y1 = SH;
        for (y = S0; y < S0 + SH; y++) {                          /* night over the grid */
            if (y < 36) grad(SEQ_SKY, 3, y * 256 / 36, &r, &g, &b);
            else { r = 5; g = 4; b = 13; }
            for (x = 0; x < SW; x++) *pix(x, y) = swap16(pack_dither(x, y, r, g, b));
        }
        if (S0 == 0) {                                            /* the header: a small striped sun, the title */
            for (y = 6; y < 36; y++)
                for (x = 196; x < 236; x++) {
                    float dx = (float)x + 0.5f - 216.0f, dy = (float)y + 0.5f - 36.0f, d = fm_sqrtf(dx * dx + dy * dy);
                    int32_t sr, sg, sb;
                    grad(SUN, 3, (y - 16) * 256 / 20, &sr, &sg, &sb);
                    if (d < 20.0f && !(y > 24 && (y - 24) % 4 < 1 + (y - 24) / 4)) blend(x, y, sr, sg, sb, 256);
                }
            box(0, 35, SW, 1, C_PINK, 256);
            cv_text(8, 4, &FONT_B, "DRUMS", C_PINK);
            cv_text(70, 6, &FONT_XS, clk.run ? "PLAYING" : "STOPPED", clk.run ? C_CYAN : C_SOFT);
            if (now < ui.msg_until) {
                cv_text(8, 21, &FONT_XS, ui.msg[0], C_YELLOW);
                cv_text(12 + text_w(&FONT_XS, ui.msg[0]), 21, &FONT_XS, ui.msg[1], C_INK);
            } else {
                t[0] = 0; cat(t, GROOVE[tempo.groove].name); cat(t, "  .  "); catn(t, tempo.bpm); cat(t, " BPM");
                cv_text(8, 21, &FONT_XS, t, C_LAV);
            }
        }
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
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

/* ----------------------------------------------- the screens' common parts */
static void header(const char *title, uint16_t tc, const char *sub)
{
    int32_t y, x, r, g, b;
    for (y = S0; y < S0 + SH; y++) {                               /* night over the page */
        if (y < 36) grad(SEQ_SKY, 3, y * 256 / 36, &r, &g, &b);
        else { r = 5; g = 4; b = 13; }
        for (x = 0; x < SW; x++) *pix(x, y) = swap16(pack_dither(x, y, r, g, b));
    }
    if (S0 != 0)
        return;
    for (y = 6; y < 36; y++)                                       /* a small striped sun */
        for (x = 196; x < 236; x++) {
            float dx = (float)x + 0.5f - 216.0f, dy = (float)y + 0.5f - 36.0f, d = fm_sqrtf(dx * dx + dy * dy);
            int32_t sr, sg, sb;
            grad(SUN, 3, (y - 16) * 256 / 20, &sr, &sg, &sb);
            if (d < 20.0f && !(y > 24 && (y - 24) % 4 < 1 + (y - 24) / 4)) blend(x, y, sr, sg, sb, 256);
        }
    box(0, 35, SW, 1, tc, 256);
    cv_text(8, 4, &FONT_B, title, tc);
    cv_text(12 + text_w(&FONT_B, title), 6, &FONT_XS, clk.run ? "PLAYING" : "STOPPED", clk.run ? C_CYAN : C_SOFT);
    if (plat_ms() < ui.msg_until) {
        cv_text(8, 21, &FONT_XS, ui.msg[0], C_YELLOW);
        cv_text(12 + text_w(&FONT_XS, ui.msg[0]), 21, &FONT_XS, ui.msg[1], C_INK);
    } else {
        cv_text(8, 21, &FONT_XS, sub, C_LAV);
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
        header("CHORDS", C_MAG, t);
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
        uint8_t v = ui.eng == 2 ? ky[pi % NKY] : ui.eng ? bs[pi] : pd[pi];
        nm[k] = ui.eng == 2 ? KY_NAME[pi % NKY] : ui.eng ? BS_NAME[pi] : PD_NAME[pi];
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
    static const char *const ENG_NAME[3] = {"PAD", "BASS", "KEYS"};
    const uint8_t *p = ui.eng == 1 ? bs : pd;
    uint16_t ec = ui.eng == 2 ? C_ORANGE : ui.eng ? C_CYAN : C_MAG;
    /* the envelope as a ridge: attack, decay to sustain, release (in screen x) */
    float a = (float)p[ui.eng ? BS_ATK : PD_ATK], d = (float)p[ui.eng ? BS_DEC : PD_DEC], su = (float)p[ui.eng ? BS_SUS : PD_SUS],
          re = (float)p[ui.eng ? BS_REL : PD_REL];
    if (ui.eng == 2) { a = (float)ky[KY_ATK]; d = (float)ky[KY_DECAY]; su = 0.0f; re = (float)ky[KY_REL]; }
    float x1 = 14.0f + a * 0.6f, x2 = x1 + 10.0f + d * 0.5f, x3 = x2 + 40.0f, x4 = fm_minf(x3 + 10.0f + re * 0.9f, 226.0f);
    float ytop = 132.0f, ybot = 188.0f, ys = ybot - (ybot - ytop) * su / 100.0f;
    sound_knobs(nm, pos, val);
    t[0] = 0;
    if (ui.eng == 2) { cat(t, KP[key_patch].name); cat(t, ui.spage ? "  .  2/2" : "  .  1/2"); }
    else { cat(t, PAGE_NAME[ui.spage]); cat(t, "  .  SELECT: "); cat(t, ENG_NAME[(ui.eng + 1) % 3]); }
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0; cv_y0 = 0; cv_y1 = SH;
        header(ENG_NAME[ui.eng], ec, t);
        if (S0 < 124) {                                           /* the scope: the engine's last sound */
            const float *sc = ui.eng == 2 ? scope_keys : ui.eng ? scope_bass : scope_pad;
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
        footer(nm, pos, val, ec, ui.spage, ui.eng == 2 ? 2 : 4);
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
        header("ARP", C_YELLOW, t);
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
        header("FX", C_CYAN, t);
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
        static const char *const EN3[3] = {"PAD", "BASS", "KEYS"};
        if (e == EN_SELECT) { ui.eng = (uint8_t)((ui.eng + 3 + st) % 3); ui.spage = 0; app_say("SOUND", EN3[ui.eng]); return; }
        if (e == EN_PRESET && ui.eng == 2) { key_patch = (uint8_t)clamp((int32_t)key_patch + st, 0, NKP - 1); app_say("KEYS", KP[key_patch].name); return; }
        if (e < EN_K1 || e > EN_K4) return;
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
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_ARP) { ui.apage ^= 1u; app_say("EDIT", ui.apage ? "SOUND LOW BRIGHT LEVEL" : "MODE RATE OCTAVE GATE"); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_FX) { ui.fpage = (uint8_t)((ui.fpage + 1u) % NFXPAGE); app_say("PAGE", FX_PAGE[ui.fpage]); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_CHORDS) { ui.cpage ^= 1u; app_say("EDIT", ui.cpage ? "BASS PAD PUMP LENGTH" : "ROOT TYPE VOICE KEY"); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_SOUND) { ui.spage = (uint8_t)((ui.spage + 1u) % (ui.eng == 2 ? 2u : 4u)); app_say("PAGE", PAGE_NAME[ui.spage]); }
        if ((bdown >> B_EDIT & 1u) && ui.stage == ST_SEQ) { ui.page ^= 1u; app_say("EDIT", ui.page ? "SNAP DRIVE GATE PAN" : "TUNE DECAY TONE LEVEL"); }
        if (bdown >> B_HOME & 1u) { if (ui.stage == ST_HOME) intro_start(); else ui.stage = ST_HOME; }
        if (bdown >> B_GLO & 1u) { ui.stage = ST_HOME; ui.diag ^= 1u; }
        for (int e = 0; e < NE; e++) knob(e, plat_enc(e));
        for (uint32_t k = 0; k < NKEYS; k++) {
            uint32_t bit = 1u << k;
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
            } else if (ui.stage == ST_SOUND && ui.eng == 1) {     /* the sound page, BASS: the keys play the bass */
                if (kdown & bit) pad_key(29 + (int32_t)k, 2);
                else if (kup & bit) pad_key(29 + (int32_t)k, 3);
            } else {                                              /* home and the pad's sound: the keys play the pad */
                if (kdown & bit) pad_key(53 + (int32_t)k, 1);
                else if (kup & bit) pad_key(53 + (int32_t)k, 0);
            }
        }
        arp_held = ui.stage == ST_ARP && clk.run ? keys : 0u;     /* the arp walks the keys held on its page */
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
    leds = btn | (clk.run ? LED_PLAY_GREEN : 0u) | (ui.stage == ST_SEQ || ui.stage == ST_CHORDS ? 1u << B_SEQ : 0u) | (ui.stage == ST_SOUND ? 1u << B_ENV : 0u) | (ui.stage == ST_FX ? 1u << B_FX : 0u) | (ui.stage == ST_ARP ? 1u << B_ARP : 0u) | (ui.diag ? 1u << B_GLO : 0u) | (ui.stage == ST_SEQ && ui.page ? 1u << B_EDIT : 0u);
    plat_glow(1);
    plat_leds(leds, keys | lit);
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
    if (now - ui.last_draw >= 33u) {                             /* ~30 frames a second */
        ui.last_draw = now;
        if (ui.stage == ST_SEQ) draw_seq(now);
        else if (ui.stage == ST_CHORDS) draw_chords();
        else if (ui.stage == ST_SOUND) draw_sound();
        else if (ui.stage == ST_FX) draw_fx();
        else if (ui.stage == ST_ARP) draw_arp();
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
    else if (!strcmp(what, "arpn")) *got = (int)arp_hist_w;
    else if (!strcmp(what, "arpmode")) *got = arp.mode;
    else if (!strcmp(what, "patch")) *got = key_patch;
    else if (!strncmp(what, "fx", 2) && what[2] >= '0' && what[2] <= '9') *got = fxp[atoi(what + 2) % NFX];   /* fxN */
    else if (!strcmp(what, "cores")) *got = two_cores && plat_cpu2_on() ? 2 : 1;
    else return 0;
    return 1;
}
#endif
