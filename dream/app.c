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
#include "scene.c"

/* =================================================================== sound === */
/* Two cores: the first works out where this block's steps fall, hands the drums to the second core (which plays the
 * steps on their samples), renders the pad meanwhile, then waits and mixes. With one core it does both itself. */
static float gain_now;
static float dbl[APP_BLOCK], dbr[APP_BLOCK];     /* the drums' own buffers: only the drum job writes them */
static volatile uint32_t drum_job_n;
static uint8_t two_cores;

static void drum_job(uint32_t arg)
{
    uint32_t n = drum_job_n, i = 0;
    (void)arg;
    for (uint32_t k = 0; k < n; k++)
        dbl[k] = dbr[k] = 0.0f;
    for (int s = 0; s < NDRUM; s++)                  /* the keys' hits, at the block's start */
        if (drum_req[s]) { drum_req[s] = 0; drum_hit(s, 1.0f); }
    for (uint32_t e = 0; e <= ev_n; e++) {           /* up to each step, then its hits */
        uint32_t at = e < ev_n ? ev_at[e] : n;
        if (at > i) { drum_render(dbl + i, dbr + i, at - i); i = at; }
        if (e < ev_n) step_play(ev_step[e]);
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    static float bl[APP_BLOCK], br[APP_BLOCK];
    float gain = (float)master_q12 / 4096.0f * 8000000.0f;
    int on2;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    clk_block(n);
    drum_job_n = n;
    plat_cpu2_sync();
    on2 = two_cores && plat_cpu2_on() && plat_cpu2_run(drum_job, 0);
    for (uint32_t k = 0; k < n; k++)
        bl[k] = br[k] = 0.0f;
    pad_render(bl, br, n);
    if (!on2 || plat_cpu2_wait() != 0)
        drum_job(0);                                 /* one core, or the second dropped it: here */
    for (uint32_t k = 0; k < n; k++) {
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * k] = (int32_t)(soft((bl[k] + dbl[k]) * 1.15f) * gain_now);
        lr[2 * k + 1] = (int32_t)(soft((br[k] + dbr[k]) * 1.15f) * gain_now);
    }
}

void app_panic(void)
{
    pad_panic();
    for (int s = 0; s < NDRUM; s++)
        dv[s].on = 0;
    clk.run = 0;
}

void app_init(void)
{
    pad_init();
    drum_defaults();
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
enum { ST_INTRO, ST_HOME, ST_SEQ };
static struct {
    uint8_t stage, diag, lane, page;              /* page: the grid's knob page (0 TUNE..LEVEL, 1 SNAP..PAN) */
    uint32_t audition_at;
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
    t[0] = 0; cat(t, "PAD "); catn(t, voices_on()); cat(t, "  DRUMS "); catn(t, drums_on());
    cat(t, two_cores && plat_cpu2_on() ? "  2 CORES" : "  1 CORE");
    cv_text(px0 + 56, py0 + 52, &FONT_XS, t, C_INK);
}

static void draw_home_panel(uint32_t now)
{
    int32_t px0 = 10, py0 = 158, k;
    char t[48];
    glass_panel(px0, py0, 220, 76, C_MAG);
    if (now < ui.msg_until) {                                     /* a message for a moment */
        cv_text(px0 + 8, py0 + 4, &FONT_XS, ui.msg[0], C_YELLOW);
        cv_text(px0 + 12 + text_w(&FONT_XS, ui.msg[0]), py0 + 4, &FONT_XS, ui.msg[1], C_INK);
    } else {
        cv_text(px0 + 8, py0 + 4, &FONT_XS, clk.run ? "PLAYING" : "STOPPED", clk.run ? C_CYAN : C_SOFT);
        cv_text(px0 + 70, py0 + 4, &FONT_XS, GROOVE[tempo.groove].name, C_INK);
    }
    t[0] = 0; cat(t, "TEMPO "); catn(t, tempo.bpm); cat(t, "  SWING "); catn(t, tempo.swing); cat(t, "%  ");
    cat(t, KIT_NAME[drm.kit]); cat(t, "  LVL "); catn(t, drm.level);
    cv_text(px0 + 8, py0 + 22, &FONT_XS, t, C_LAV);
    for (k = 0; k < NSTEP; k++) {                                 /* the bar: 16 lights, the step playing lit */
        int32_t x = px0 + 8 + k * 13, y = py0 + 42;
        int on = clk.run && clk.step == k, beat = (k & 3) == 0;
        box(x, y, 10, 6, on ? C_CYAN : beat ? RGB(75, 22, 112) : RGB(42, 14, 74), 256);
        if (on) frame_rect(x - 1, y - 1, 12, 8, C_CYAN, 120);
    }
    cv_text(px0 + 8, py0 + 56, &FONT_XS, "K1 TEMPO  K2 SWING  K3 KIT  K4 LEVEL", C_SOFT);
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

/* ============================================================ input, frame === */
static const uint8_t WHITE[16] = PLAT_WHITE_KEYS, BLACK[11] = PLAT_BLACK_KEYS;

static int white_index(uint32_t key) { for (int i = 0; i < 16; i++) if (WHITE[i] == key) return i; return -1; }
static int black_index(uint32_t key) { for (int i = 0; i < 11; i++) if (BLACK[i] == key) return i; return -1; }

static void knob(int e, int32_t d)
{
    char v[16];
    if (!d) return;
    v[0] = 0;
    if (e == EN_PRESET) { groove_load(clamp((int32_t)tempo.groove + (d > 0 ? 1 : -1), 0, NGROOVE - 1)); app_say("GROOVE", GROOVE[tempo.groove].name); return; }
    if (e == EN_SELECT) { ui.lane = (uint8_t)clamp((int32_t)ui.lane + (d > 0 ? 1 : -1), 0, NDRUM - 1); app_say("DRUM", DRUM_NAME[ui.lane]); return; }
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
        if (bdown >> B_SEQ & 1u) ui.stage = ST_SEQ;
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
            } else if (ui.stage == ST_HOME) {                     /* home: the keys play the test pad */
                if (kdown & bit) pad_on(53 + (int32_t)k, 0.05f, 1.4f);
                else if (kup & bit) pad_off(53 + (int32_t)k);
            }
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
    leds = btn | (clk.run ? LED_PLAY_GREEN : 0u) | (ui.stage == ST_SEQ ? 1u << B_SEQ : 0u) | (ui.diag ? 1u << B_GLO : 0u) | (ui.stage == ST_SEQ && ui.page ? 1u << B_EDIT : 0u);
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
    else if (!strcmp(what, "cores")) *got = two_cores && plat_cpu2_on() ? 2 : 1;
    else return 0;
    return 1;
}
#endif
