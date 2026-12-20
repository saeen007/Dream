/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M, layer 0: the boot intro (a night on a distant planet: stars, two moons, a striped sun, a neon grid, an
 * astronaut, the chrome logo) over a pad swell, then a test page: a boot counter saved to flash (both flash chips),
 * the audio load and dropouts, and the keys playing a test pad. Part of the unity build (device/unity.c,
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

/* ==================================================================== sound === */
/* A small pad: 8 voices of three detuned saws, one shared two-pole low-pass per side, an FM bell, and a dark
 * ping-pong delay. Enough for the boot swell and the keys' test pad; the real engines come in layers 1-4. */
#define SR 44100.0f
#define NV 8
typedef struct {
    float inc, p[3], env, atk, rel;
    int32_t note;                        /* MIDI note, -1 free */
    uint8_t gate;
    uint32_t age;
} voice_t;
static voice_t vo[NV];
static uint32_t vo_clock;
static volatile float cut_hz = 2400.0f;  /* the main loop sets it, the render glides to it */
static float cut_g = 0.2f, lp[2][2];
static struct {
    float pc, pm, inc, env;
    volatile uint8_t go;
    volatile float note_inc;
} bell;
#define DLY_N 16538                      /* 375 ms */
static int16_t dly_l[DLY_N] PLAT_POOL, dly_r[DLY_N] PLAT_POOL;
static uint32_t dly_w;
static float dly_lp[2], gain_now;

static float note_inc(int32_t note) { return 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / SR; }
static float tau(float s) { return 1.0f - fm_expf(-1.0f / (s * SR)); }   /* a one-pole step for time constant s */

static void pad_on(int32_t note, float atk_s, float rel_s)
{
    int i, pick = 0;
    uint32_t oldest = 0;
    for (i = 0; i < NV; i++) {           /* a free voice, else the oldest released, else the oldest */
        uint32_t age = vo_clock - vo[i].age + (vo[i].gate ? 0x40000000u : 0u);
        if (vo[i].note < 0) { pick = i; break; }
        if (age > oldest) { oldest = age; pick = i; }
    }
    vo[pick].atk = tau(atk_s / 3.0f);                          /* reaches the top in about atk_s */
    vo[pick].rel = tau(rel_s / 6.0f);                          /* gone in about rel_s */
    vo[pick].inc = note_inc(note);
    vo[pick].age = ++vo_clock;
    vo[pick].note = note;
    vo[pick].gate = 1;
}

static void pad_off(int32_t note)
{
    for (int i = 0; i < NV; i++)
        if (vo[i].note == note && vo[i].gate)
            vo[i].gate = 0;
}

static void pad_all_off(float rel_s)
{
    for (int i = 0; i < NV; i++) {
        vo[i].rel = tau(rel_s / 6.0f);
        vo[i].gate = 0;
    }
}

static void bell_hit(int32_t note)
{
    bell.note_inc = note_inc(note);
    bell.go = 1;
}

static int voices_on(void)
{
    int n = 0;
    for (int i = 0; i < NV; i++)
        n += vo[i].note >= 0;
    return n;
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    static const float DET[3] = {0.99482f, 1.0f, 1.00520f};   /* -9, 0, +9 cents */
    float gain = (float)master_q12 / 4096.0f * 8000000.0f;
    float g_to = 1.0f - fm_expf(-6.2831853f * fm_clampf(cut_hz, 60.0f, 12000.0f) / SR);
    const float b_dec = tau(1.1f);
    uint32_t i;
    int k;
    if (bell.go) {
        bell.go = 0;
        bell.inc = bell.note_inc;
        bell.env = 1.0f;
        bell.pc = bell.pm = 0.0f;
    }
    for (i = 0; i < n; i++) {
        float l = 0.0f, r = 0.0f, b, wl, wr, dl, dr;
        cut_g += (g_to - cut_g) * 0.0005f;
        for (k = 0; k < NV; k++) {
            voice_t *v = &vo[k];
            float s0, s1, s2;
            if (v->note < 0)
                continue;
            v->env += ((v->gate ? 1.0f : 0.0f) - v->env) * (v->gate ? v->atk : v->rel);
            if (!v->gate && v->env < 0.0005f) {
                v->note = -1;
                continue;
            }
            for (int j = 0; j < 3; j++) {
                v->p[j] += v->inc * DET[j];
                if (v->p[j] >= 1.0f)
                    v->p[j] -= 1.0f;
            }
            s0 = 2.0f * v->p[0] - 1.0f;
            s1 = 2.0f * v->p[1] - 1.0f;
            s2 = 2.0f * v->p[2] - 1.0f;
            l += (s0 + 0.6f * s1) * v->env;
            r += (s2 + 0.6f * s1) * v->env;
        }
        l *= 0.11f;
        r *= 0.11f;
        lp[0][0] += (l - lp[0][0]) * cut_g;                     /* the shared filter: two poles a side */
        lp[0][1] += (lp[0][0] - lp[0][1]) * cut_g;
        lp[1][0] += (r - lp[1][0]) * cut_g;
        lp[1][1] += (lp[1][0] - lp[1][1]) * cut_g;
        l = lp[0][1];
        r = lp[1][1];
        b = 0.0f;                                               /* the bell: a 1 : 3.5 FM pair */
        if (bell.env > 0.0002f) {
            bell.pm += bell.inc * 3.5f;
            bell.pc += bell.inc;
            if (bell.pm >= 1.0f) bell.pm -= 1.0f;
            if (bell.pc >= 1.0f) bell.pc -= 1.0f;
            b = fm_sinf(6.2831853f * bell.pc + 2.2f * bell.env * fm_sinf(6.2831853f * bell.pm)) * bell.env * 0.16f;
            bell.env -= bell.env * b_dec;
        }
        l += b;
        r += b;
        dl = (float)dly_l[dly_w] * (1.0f / 32767.0f);           /* the ping-pong delay, darkened each pass */
        dr = (float)dly_r[dly_w] * (1.0f / 32767.0f);
        dly_lp[0] += (dl - dly_lp[0]) * 0.35f;
        dly_lp[1] += (dr - dly_lp[1]) * 0.35f;
        wl = fm_clampf(0.5f * (l + r) * 0.55f + dly_lp[1] * 0.5f, -0.99f, 0.99f);
        wr = fm_clampf(dly_lp[0] * 0.5f, -0.99f, 0.99f);
        dly_l[dly_w] = (int16_t)(wl * 32767.0f);
        dly_r[dly_w] = (int16_t)(wr * 32767.0f);
        if (++dly_w >= DLY_N)
            dly_w = 0;
        l = fm_tanhf((l + dl * 0.45f) * 1.2f);
        r = fm_tanhf((r + dr * 0.45f) * 1.2f);
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * i] = (int32_t)(l * gain_now);
        lr[2 * i + 1] = (int32_t)(r * gain_now);
    }
}

void app_panic(void)
{
    for (int i = 0; i < NV; i++) {
        vo[i].note = -1;
        vo[i].env = 0.0f;
    }
    bell.env = 0.0f;
}

void app_init(void)
{
    for (int i = 0; i < NV; i++)
        vo[i].note = -1;
    for (int i = 0; i < DLY_N; i++)
        dly_l[i] = dly_r[i] = 0;
    save_state = 0;                                            /* (a restart in the simulator keeps RAM) */
    settings_load();
}

/* ================================================================= drawing === */
/* The screen is drawn as two strips of 240 x 120 (the canvas holds 240 x 144). Every routine draws in screen
 * coordinates and keeps to the strip being drawn: S0 is its top row. Colours are 8-bit components; gradients are
 * ordered-dithered down to the panel's 5-6-5. */
#define SW 240
#define SH 120
#define HOR 150                          /* the horizon */
static int32_t S0;

static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static inline int in_strip(int32_t x, int32_t y) { return (uint32_t)x < SW && y >= S0 && y < S0 + SH; }
static inline uint16_t *pix(int32_t x, int32_t y) { return &cv_px[(uint32_t)(y - S0) * SW + (uint32_t)x]; }

static inline uint16_t pack_dither(int32_t x, int32_t y, int32_t r, int32_t g, int32_t b)   /* r, g, b: 0..255 */
{
    int32_t d = BAYER[y & 3][x & 3];
    int32_t r5 = (r * 31 * 16 / 255 + d) >> 4, g6 = (g * 63 * 16 / 255 + d) >> 4, b5 = (b * 31 * 16 / 255 + d) >> 4;
    return (uint16_t)((clamp(r5, 0, 31) << 11) | (clamp(g6, 0, 63) << 5) | clamp(b5, 0, 31));
}

static inline void unpack(uint16_t c, int32_t *r, int32_t *g, int32_t *b)
{
    *r = (c >> 11) * 255 / 31;
    *g = ((c >> 5) & 63) * 255 / 63;
    *b = (c & 31) * 255 / 31;
}

/* colour (r, g, b) over the pixel at alpha a (0..256) */
static inline void blend(int32_t x, int32_t y, int32_t r, int32_t g, int32_t b, int32_t a)
{
    int32_t br, bg, bb;
    uint16_t *p;
    if (a <= 0 || !in_strip(x, y))
        return;
    if (a > 256) a = 256;
    p = pix(x, y);
    unpack(swap16(*p), &br, &bg, &bb);
    *p = swap16(pack_dither(x, y, br + (((r - br) * a) >> 8), bg + (((g - bg) * a) >> 8), bb + (((b - bb) * a) >> 8)));
}

/* light added (r, g, b) x a/256: glows, stars, the grid */
static inline void glow(int32_t x, int32_t y, int32_t r, int32_t g, int32_t b, int32_t a)
{
    int32_t br, bg, bb;
    uint16_t *p;
    if (a <= 0 || !in_strip(x, y))
        return;
    p = pix(x, y);
    unpack(swap16(*p), &br, &bg, &bb);
    *p = swap16(pack_dither(x, y, br + ((r * a) >> 8) > 255 ? 255 : br + ((r * a) >> 8),
                            bg + ((g * a) >> 8) > 255 ? 255 : bg + ((g * a) >> 8),
                            bb + ((b * a) >> 8) > 255 ? 255 : bb + ((b * a) >> 8)));
}

typedef struct { int16_t at; uint8_t r, g, b; } stop_t;   /* at: 0..256 along the gradient */
static void grad(const stop_t *s, int n, int32_t t, int32_t *r, int32_t *g, int32_t *b)
{
    int i;
    if (t <= s[0].at) { *r = s[0].r; *g = s[0].g; *b = s[0].b; return; }
    for (i = 1; i < n; i++)
        if (t <= s[i].at) {
            int32_t u = ((t - s[i - 1].at) << 8) / (s[i].at - s[i - 1].at);
            *r = s[i - 1].r + (((s[i].r - s[i - 1].r) * u) >> 8);
            *g = s[i - 1].g + (((s[i].g - s[i - 1].g) * u) >> 8);
            *b = s[i - 1].b + (((s[i].b - s[i - 1].b) * u) >> 8);
            return;
        }
    *r = s[n - 1].r; *g = s[n - 1].g; *b = s[n - 1].b;
}

/* Xiaolin Wu's line, added as light */
static void wu_line(float x0, float y0, float x1, float y1, int32_t r, int32_t g, int32_t b, int32_t a)
{
    int steep = fm_fabsf(y1 - y0) > fm_fabsf(x1 - x0);
    float t, dx, dy, grad_, x, y;
    if (steep) { t = x0; x0 = y0; y0 = t; t = x1; x1 = y1; y1 = t; }
    if (x0 > x1) { t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
    dx = x1 - x0;
    dy = y1 - y0;
    grad_ = dx == 0.0f ? 1.0f : dy / dx;
    y = y0;
    for (x = (float)(int32_t)x0; x <= x1; x += 1.0f) {
        int32_t iy = (int32_t)(y >= 0.0f ? y : y - 1.0f);
        int32_t f = (int32_t)((y - (float)iy) * 256.0f);
        if (steep) {
            glow(iy, (int32_t)x, r, g, b, (a * (256 - f)) >> 8);
            glow(iy + 1, (int32_t)x, r, g, b, (a * f) >> 8);
        } else {
            glow((int32_t)x, iy, r, g, b, (a * (256 - f)) >> 8);
            glow((int32_t)x, iy + 1, r, g, b, (a * f) >> 8);
        }
        y += grad_;
    }
}

/* a filled disc, edge anti-aliased, colour (r, g, b) at alpha a */
static void disc(float cx, float cy, float rad, int32_t r, int32_t g, int32_t b, int32_t a)
{
    int32_t y0 = (int32_t)(cy - rad - 1.0f), y1 = (int32_t)(cy + rad + 2.0f), x0 = (int32_t)(cx - rad - 1.0f),
            x1 = (int32_t)(cx + rad + 2.0f), x, y;
    if (y0 < S0) y0 = S0;
    if (y1 > S0 + SH) y1 = S0 + SH;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy;
            float e = rad - __builtin_sqrtf(dx * dx + dy * dy) + 0.5f;
            if (e > 0.0f)
                blend(x, y, r, g, b, e >= 1.0f ? a : (int32_t)((float)a * e));
        }
}

static float ease_out(float u) { u = fm_clampf(u, 0.0f, 1.0f); return 1.0f - (1.0f - u) * (1.0f - u) * (1.0f - u); }
static float ramp(uint32_t t, uint32_t t0, uint32_t len) { return t <= t0 ? 0.0f : t >= t0 + len ? 1.0f : (float)(t - t0) / (float)len; }

/* ------------------------------------------------------------------- the sky */
static const stop_t SKY[] = {{0, 5, 4, 13}, {102, 11, 16, 51}, {192, 42, 14, 74}, {238, 122, 28, 110}, {256, 255, 46, 151}};
static const stop_t GROUND[] = {{0, 42, 14, 74}, {90, 11, 16, 51}, {256, 5, 4, 13}};

static void draw_background(float light)
{
    int32_t y, x, r, g, b, k = (int32_t)(light * 256.0f);
    for (y = S0; y < S0 + SH; y++) {
        if (y < HOR)
            grad(SKY, 5, y * 256 / HOR, &r, &g, &b);
        else
            grad(GROUND, 3, (y - HOR) * 256 / (240 - HOR), &r, &g, &b);
        r = (r * k) >> 8; g = (g * k) >> 8; b = (b * k) >> 8;
        for (x = 0; x < SW; x++)
            *pix(x, y) = swap16(pack_dither(x, y, r, g, b));
    }
}

#define NSTAR 56
static struct { uint8_t x, y, b, sp; uint16_t ph; } star[NSTAR];
static void stars_init(void)
{
    uint32_t s = 0x2545F491u;
    for (int i = 0; i < NSTAR; i++) {
        s = s * 1664525u + 1013904223u; star[i].x = (uint8_t)(s >> 24);
        s = s * 1664525u + 1013904223u; star[i].y = (uint8_t)((s >> 24) * 132u / 256u);
        s = s * 1664525u + 1013904223u; star[i].b = (uint8_t)(90u + (s >> 25));
        s = s * 1664525u + 1013904223u; star[i].sp = (uint8_t)(1u + (s >> 29));
        s = s * 1664525u + 1013904223u; star[i].ph = (uint16_t)(s >> 16);
    }
}

static void draw_stars(uint32_t t, float fade)
{
    for (int i = 0; i < NSTAR; i++) {
        float tw = 0.65f + 0.35f * fm_sinf((float)t * 0.0011f * (float)star[i].sp + (float)star[i].ph * 0.0001f);
        int32_t a = (int32_t)((float)star[i].b * tw * fade), x = star[i].x, y = star[i].y;
        glow(x, y, 230, 225, 255, a);
        if (star[i].b > 200) {                                   /* the brightest get a small cross */
            glow(x - 1, y, 160, 220, 255, a / 3); glow(x + 1, y, 160, 220, 255, a / 3);
            glow(x, y - 1, 160, 220, 255, a / 3); glow(x, y + 1, 160, 220, 255, a / 3);
        }
    }
}

/* ----------------------------------------------------------------- the moons */
static void draw_moons(uint32_t t, float show)
{
    float slide = (1.0f - ease_out(show)) * 30.0f, drift = 2.0f * fm_sinf((float)t * 0.0003f);
    float cx = 196.0f + slide + drift, cy = 84.0f + 0.5f * drift, rad = 17.0f, th;
    int32_t a = (int32_t)(show * 256.0f), x, y;
    if (a <= 0)
        return;
    /* the big moon: violet, lit from the upper left, a cyan rim */
    for (y = (int32_t)(cy - rad - 2.0f); y <= (int32_t)(cy + rad + 2.0f); y++)
        for (x = (int32_t)(cx - rad - 2.0f); x <= (int32_t)(cx + rad + 2.0f); x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = __builtin_sqrtf(dx * dx + dy * dy);
            float hx = dx + 6.0f, hy = dy + 6.0f, h = fm_clampf(1.0f - __builtin_sqrtf(hx * hx + hy * hy) / 30.0f, 0.0f, 1.0f);
            float e = rad - d + 0.5f;
            if (e > 0.0f)
                blend(x, y, 11 + (int32_t)(64.0f * h), 16 + (int32_t)(6.0f * h), 51 + (int32_t)(61.0f * h),
                      (int32_t)((float)a * fm_clampf(e, 0.0f, 1.0f)));
            if (fm_fabsf(d - rad + 0.6f) < 1.3f)
                glow(x, y, 0, 240, 255, (int32_t)((float)a * (1.3f - fm_fabsf(d - rad + 0.6f)) * 0.75f));
        }
    disc(cx - 6.0f, cy - 4.0f, 3.2f, 11, 16, 51, a * 2 / 3);
    disc(cx + 5.0f, cy + 6.0f, 2.2f, 11, 16, 51, a * 2 / 3);
    /* its ring, tilted: the half behind the moon hidden */
    for (th = 0.0f; th < 6.2831853f; th += 0.012f) {
        float c = fm_cosf(th), s = fm_sinf(th), rx = 29.0f * c, ry = 5.0f * s;
        float px = cx + rx * 0.951f - ry * 0.309f, py = cy + rx * 0.309f + ry * 0.951f;
        float dx = px - cx, dy = py - cy;
        if (s < 0.0f && dx * dx + dy * dy < rad * rad)
            continue;
        glow((int32_t)px, (int32_t)py, 0, 240, 255, a * 3 / 5);
    }
    /* the small moon: orange, low on the left */
    {
        float sx = 40.0f - slide * 0.6f, sy = 74.0f - 0.5f * drift;
        for (y = (int32_t)sy - 7; y <= (int32_t)sy + 7; y++)
            for (x = (int32_t)sx - 7; x <= (int32_t)sx + 7; x++) {
                float dx = (float)x + 0.5f - sx, dy = (float)y + 0.5f - sy, d = __builtin_sqrtf(dx * dx + dy * dy);
                float e = 5.5f - d + 0.5f, u = fm_clampf((dx + dy + 8.0f) / 16.0f, 0.0f, 1.0f);
                if (e > 0.0f)
                    blend(x, y, 255, 229 - (int32_t)(91.0f * u), 59 - (int32_t)(28.0f * u), (int32_t)((float)a * fm_clampf(e, 0.0f, 1.0f)));
                else if (d < 10.0f)
                    glow(x, y, 255, 138, 31, (int32_t)((float)a * (10.0f - d) / 10.0f * 0.25f));
            }
    }
}

/* ------------------------------------------------------------------- the sun */
static const stop_t SUN[] = {{0, 255, 229, 59}, {128, 255, 138, 31}, {256, 255, 46, 151}};
static void draw_sun(uint32_t t, float rise, float pulse)
{
    float rad = 46.0f * (1.0f + 0.025f * pulse), cy = (float)HOR - 3.0f + 70.0f * (1.0f - ease_out(rise)), cx = 120.0f;
    float scroll = (float)(t % 1800u) / 1800.0f * 8.0f;
    int32_t y, x, y0 = (int32_t)(cy - rad - 14.0f), y1 = HOR;
    if (rise <= 0.0f)
        return;
    if (y0 < S0) y0 = S0;
    if (y1 > S0 + SH) y1 = S0 + SH;
    for (y = y0; y < y1; y++) {
        float dy = (float)y + 0.5f - cy, rel = (float)y - (cy - rad * 0.78f);
        int32_t r, g, b;
        int gap = 0;
        grad(SUN, 3, (int32_t)(((float)y - (cy - rad)) / (2.0f * rad) * 256.0f), &r, &g, &b);
        if (rel > 0.0f) {                                         /* the stripes, widening as they fall */
            float u = rel + scroll, m = u - 8.0f * (float)(int32_t)(u / 8.0f);
            gap = m < fm_clampf(0.8f + rel / 8.0f, 0.8f, 4.5f);
        }
        for (x = (int32_t)(cx - rad - 14.0f); x <= (int32_t)(cx + rad + 14.0f); x++) {
            float dx = (float)x + 0.5f - cx, d = __builtin_sqrtf(dx * dx + dy * dy), e = rad - d + 0.5f;
            if (e > 0.0f && !gap)
                blend(x, y, r, g, b, e >= 1.0f ? 256 : (int32_t)(256.0f * e));
            else if (d >= rad && d < rad + 14.0f) {
                float h = 1.0f - (d - rad) / 14.0f;
                glow(x, y, 255, 46, 151, (int32_t)(h * h * 120.0f));
            }
        }
    }
}

/* ------------------------------------------------------- mountains and ridge */
static const int16_t MTN[][2] = {{0, 138}, {20, 131}, {39, 137}, {55, 128}, {75, 135}, {94, 145}, {120, 148},
                                 {146, 145}, {162, 131}, {180, 138}, {202, 129}, {223, 136}, {240, 132}};
static const int16_t RIDGE[][2] = {{26, 150}, {34, 143}, {44, 140}, {51, 135}, {66, 134}, {75, 138}, {86, 142}, {96, 150}};

static float poly_y(const int16_t (*p)[2], int n, float x)
{
    for (int i = 1; i < n; i++)
        if (x <= (float)p[i][0])
            return (float)p[i - 1][1] + ((float)p[i][1] - (float)p[i - 1][1]) * (x - (float)p[i - 1][0]) / (float)(p[i][0] - p[i - 1][0]);
    return (float)p[n - 1][1];
}

static void draw_land(const int16_t (*p)[2], int n, int32_t fr, int32_t fg, int32_t fb, float show)
{
    int32_t a = (int32_t)(show * 256.0f), x, y;
    if (a <= 0)
        return;
    for (x = p[0][0]; x < p[n - 1][0]; x++) {
        float top = poly_y(p, n, (float)x + 0.5f);
        int32_t it = (int32_t)top;
        for (y = it; y < HOR; y++)
            blend(x, y, fr, fg, fb, y == it ? (int32_t)((float)a * (1.0f - (top - (float)it))) : a);
        glow(x, it, 228, 0, 255, a * 3 / 4);                     /* the neon edge */
        glow(x, it - 1, 228, 0, 255, a / 5);
    }
}

/* ------------------------------------------------------------------ the grid */
static void draw_grid(uint32_t t, float show, float reach)
{
    int32_t a = (int32_t)(show * 256.0f), i, y;
    float yend = (float)HOR + 90.0f * ease_out(reach), phase = (float)(t % 900u) / 900.0f;
    if (a <= 0)
        return;
    for (i = -6; i <= 12; i++) {                                 /* to the vanishing point */
        float xb = 120.0f + (float)(i * 40 - 120) * 1.0f + 0.0f;
        float u = (yend - (float)HOR) / 90.0f;
        wu_line(120.0f, (float)HOR, 120.0f + (xb - 120.0f) * u, yend, 228, 0, 255, a * 3 / 4);
    }
    for (i = 0; i < 24; i++) {                                   /* across, rolling toward us */
        float d = (float)i + 1.0f - phase, yy = (float)HOR + 270.0f / (d + 2.0f) - 270.0f / 18.0f * 0.0f;
        int32_t iy = (int32_t)yy, f = (int32_t)((yy - (float)iy) * 256.0f), aa;
        if (yy > yend || yy < (float)HOR + 1.0f)
            continue;
        aa = (int32_t)((float)a * fm_clampf(1.4f - d * 0.08f, 0.15f, 1.0f) * 0.8f);
        for (int32_t x = 0; x < SW; x++) {
            glow(x, iy, 228, 0, 255, (aa * (256 - f)) >> 8);
            glow(x, iy + 1, 228, 0, 255, (aa * f) >> 8);
        }
    }
    for (y = HOR - 2; y <= HOR + 1; y++)                         /* the horizon's glow */
        for (int32_t x = 0; x < SW; x++)
            glow(x, y, 255, 46, 151, y == HOR ? a : a / 3);
}

/* -------------------------------------------------------------- the astronaut */
static void rect_a(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, int32_t g, int32_t b, int32_t a)
{
    for (int32_t j = y; j < y + h; j++)
        for (int32_t i = x; i < x + w; i++)
            blend(i, j, r, g, b, a);
}

static void draw_astronaut(float show, float glint)
{
    int32_t a = (int32_t)(show * 256.0f);
    if (a <= 0)
        return;
    rect_a(56, 116, 4, 10, 150, 144, 190, a);                    /* the pack */
    rect_a(59, 116, 10, 12, 232, 230, 245, a);                   /* the body */
    rect_a(61, 119, 5, 3, 75, 22, 112, a);                       /* the chest panel */
    blend(62, 120, 0, 240, 255, a); blend(64, 120, 255, 46, 151, a);
    rect_a(68, 117, 3, 9, 232, 230, 245, a);                     /* the arms */
    rect_a(57, 118, 3, 8, 200, 196, 226, a);
    rect_a(60, 127, 4, 8, 210, 206, 232, a);                     /* the legs, the boots */
    rect_a(65, 127, 4, 8, 232, 230, 245, a);
    rect_a(59, 133, 6, 3, 75, 22, 112, a);
    rect_a(64, 133, 7, 3, 75, 22, 112, a);
    disc(65.5f, 111.5f, 6.0f, 232, 230, 245, a);                 /* the helmet */
    for (int32_t y = 108; y <= 115; y++)                         /* the visor: cyan to magenta */
        for (int32_t x = 64; x <= 71; x++) {
            float dx = (float)x + 0.5f - 67.6f, dy = (float)y + 0.5f - 111.6f;
            if (dx * dx / 16.0f + dy * dy / 10.5f < 1.0f) {
                float u = fm_clampf(((float)(x - 64) + (float)(y - 108)) / 14.0f, 0.0f, 1.0f);
                blend(x, y, (int32_t)(228.0f * u), (int32_t)(240.0f * (1.0f - u)), 255, a);
            }
        }
    blend(69, 110, 255, 255, 255, (int32_t)((float)a * (0.35f + 0.65f * glint)));
    if (glint > 0.05f) {                                         /* the glint flares */
        int32_t g = (int32_t)(200.0f * glint * show);
        for (int32_t k = 1; k <= 4; k++) {
            glow(69 + k, 110, 255, 255, 255, g >> k); glow(69 - k, 110, 255, 255, 255, g >> k);
            glow(69, 110 + k, 255, 255, 255, g >> k); glow(69, 110 - k, 255, 255, 255, g >> k);
        }
    }
    for (int32_t y = 106; y < 135; y++)                          /* the sunset's rim light on the right side */
        for (int32_t x = 71; x > 55; x--)
            if (in_strip(x, y) && in_strip(x - 1, y)) {
                uint16_t c = swap16(*pix(x - 1, y));
                if ((c >> 11) > 24) { glow(x - 1, y, 255, 46, 151, a / 3); break; }
            }
}

/* ----------------------------------------------------------------- the logo */
static const stop_t CHROME[] = {{0, 255, 255, 255}, {104, 170, 240, 255}, {126, 120, 200, 240}, {128, 59, 26, 102},
                                {140, 120, 30, 130}, {170, 255, 46, 151}, {215, 255, 138, 31}, {256, 255, 229, 59}};
static inline int32_t nib(const uint8_t *m, int32_t i) { return (i & 1) ? (m[i >> 1] & 15) : (m[i >> 1] >> 4); }

/* the logo at (lx, ly); t: ms since the drop began (each part falls in turn); shine: the sweep's x, < -50 for none */
static void draw_logo(int32_t lx, int32_t ly, int32_t t, float shine, float fade)
{
    int32_t p, x, y;
    for (p = 0; p < LOGO_NPART; p++) {
        int32_t tp = t - p * 75, dy;
        float u = fm_clampf((float)tp / 220.0f, 0.0f, 1.0f), al;
        int32_t x0 = p ? (LOGO_PART_X1[p - 1] + LOGO_PART_X0[p]) / 2 : 0;
        int32_t x1 = p < LOGO_NPART - 1 ? (LOGO_PART_X1[p] + LOGO_PART_X0[p + 1]) / 2 : LOGO_W;
        if (tp <= 0)
            continue;
        dy = (int32_t)(-22.0f * (1.0f - ease_out(u)));
        al = fm_clampf(u * 1.6f, 0.0f, 1.0f) * fade;
        for (y = 0; y < LOGO_H; y++) {
            int32_t sy = ly + y + dy, r, g, b;
            if (sy < S0 || sy >= S0 + SH)
                continue;
            grad(CHROME, 8, (y - 7) * 256 / (LOGO_H - 14), &r, &g, &b);
            for (x = x0; x < x1; x++) {
                int32_t i = y * LOGO_W + x, gl = nib(LOGO_GLOW, i), ink = nib(LOGO_INK, i), sx = lx + x;
                if (gl)
                    glow(sx, sy, 255, 46, 151, (int32_t)((float)(gl * 15) * al));
                if (ink) {
                    int32_t rr = r, gg = g, bb = b;
                    float s = fm_fabsf((float)x - shine - (float)y * 0.6f);
                    if (s < 9.0f) {                               /* the shine passing over the chrome */
                        int32_t k = (int32_t)((9.0f - s) / 9.0f * 220.0f);
                        rr += ((255 - rr) * k) >> 8; gg += ((255 - gg) * k) >> 8; bb += ((255 - bb) * k) >> 8;
                    }
                    if (u < 1.0f) {                               /* landing: white hot, cooling to chrome */
                        int32_t k = (int32_t)((1.0f - u) * 256.0f);
                        rr += ((255 - rr) * k) >> 8; gg += ((255 - gg) * k) >> 8; bb += ((255 - bb) * k) >> 8;
                    }
                    blend(sx, sy, rr, gg, bb, (int32_t)((float)(ink * 17) * al));
                }
            }
        }
    }
}

/* text in a strip: cv_text keeps to the strip through cv_oy */
static void text_c(int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text((SW - text_w(f, s)) / 2, y, f, s, c);
}

/* =============================================================== the screens === */
enum { ST_INTRO, ST_TEST };
static struct {
    uint8_t stage;
    uint32_t t0, last_draw, keys, btn, saved_at;
    uint8_t chime_off, bell1, bell2;
    char msg[2][24];
    uint32_t msg_until;
} ui;

#define T_LOGO 1700u                     /* the logo starts to fall */
#define T_LAND (T_LOGO + 75u * 8u + 220u)   /* the last part has landed */
#define T_TAG (T_LAND + 300u)
#define T_END 5600u                      /* the intro hands over to the test page */

static const char TAGLINE[] = "DREAMWAVE  .  CHILLWAVE  .  SYNTHWAVE";
static void draw_test_panel(uint32_t now);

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

static void test_start(void)
{
    if (!ui.chime_off) {
        pad_all_off(1.2f);
        ui.chime_off = 1;
    }
    cut_hz = 2200.0f;
    ui.stage = ST_TEST;
    ui.t0 = plat_ms();
    if (!save_state) {                                           /* once a start: the boot counted and saved */
        set.boots++;
        save_state = plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0 ? 1 : -1;
        ui.saved_at = plat_ms();
    }
}

/* the scene, both strips; parts appear as the intro's time goes on (t), all of them on the test page */
static void draw_scene(uint32_t t, uint32_t now, int test)
{
    float light = test ? 1.0f : ease_out(ramp(t, 0, 900));
    float pulse = test ? fm_clampf(1.0f - (float)(now % 652u) / 160.0f, 0.0f, 1.0f) : 0.0f;
    float glint = test ? 0.0f : fm_clampf(1.0f - fm_fabsf((float)t - (float)T_LAND) / 260.0f, 0.0f, 1.0f);
    float shine = t > T_LAND ? -30.0f + (float)(t - T_LAND) * 0.42f : -100.0f;
    uint32_t tl = t > T_LOGO ? t - T_LOGO : 0;
    if (test) {                                                  /* the test page: the shine comes round every 6 s */
        uint32_t c = (now - ui.t0) % 6000u;
        shine = -30.0f + (float)c * 0.42f;
        tl = 100000u;
    }
    for (S0 = 0; S0 < 240; S0 += SH) {
        cv_begin(SW, SH, C_BLACK);
        cv_oy = -S0;
        cv_y0 = 0;
        cv_y1 = SH;
        draw_background(light);
        draw_stars(now, light);
        draw_moons(now, test ? 1.0f : ramp(t, 900, 900));
        draw_sun(now, test ? 1.0f : ramp(t, 250, 1500), pulse);
        draw_land(MTN, 13, 11, 16, 51, test ? 1.0f : ramp(t, 900, 700));
        draw_grid(now, test ? 1.0f : ramp(t, 350, 500), test ? 1.0f : ramp(t, 350, 1100));
        draw_land(RIDGE, 8, 5, 4, 13, test ? 1.0f : ramp(t, 1100, 600));
        draw_astronaut(test ? 1.0f : ramp(t, 1200, 700), glint);
        if (tl)
            draw_logo((SW - LOGO_W) / 2, 6, (int32_t)tl, shine, 1.0f);
        if (!test) {
            uint32_t n = t > T_TAG ? (t - T_TAG) / 28u : 0u;
            if (n) {                                             /* the tagline types itself out */
                char s[sizeof TAGLINE];
                uint32_t k;
                for (k = 0; k < n && k < sizeof TAGLINE - 1u; k++)
                    s[k] = TAGLINE[k];
                s[k] = 0;
                cv_text((SW - text_w(&FONT_XS, TAGLINE)) / 2, 50, &FONT_XS, s, RGB(0, 240, 255));
            }
            if (t > 4000u && (now / 450u) & 1u)
                text_c(224, &FONT_XS, "PRESS ANY KEY", RGB(255, 229, 59));
        } else {
            cv_text((SW - text_w(&FONT_XS, TAGLINE)) / 2, 50, &FONT_XS, TAGLINE, RGB(0, 240, 255));
        }
        if (S0 + SH > 160 && test) {                             /* the test page's panel over the ground */
            draw_test_panel(now);
        }
        cv_blit(0, (uint32_t)S0);
    }
    S0 = 0;
    cv_oy = 0;
}

static void num(uint32_t v, char *b)
{
    char t[12];
    int n = 0;
    do t[n++] = (char)('0' + v % 10u); while ((v /= 10u) && n < 11);
    while (n) *b++ = t[--n];
    *b = 0;
}
static void cat(char *d, const char *s) { while (*d) d++; while ((*d++ = *s++)) ; }

static void draw_test_panel(uint32_t now)
{
    static const char *const NOTE[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    int32_t x, y, px0 = 10, py0 = 158, pw = 220, ph = 76;
    uint32_t cpu = plat_cpu_pct(), k;
    char t[48], u[12];
    for (y = py0; y < py0 + ph; y++)                             /* the panel: dark glass, a cyan edge */
        for (x = px0; x < px0 + pw; x++) {
            int edge = y == py0 || y == py0 + ph - 1 || x == px0 || x == px0 + pw - 1;
            if (edge)
                blend(x, y, 0, 240, 255, 230);
            else
                blend(x, y, 5, 4, 13, 205);
        }
    cv_text(px0 + 8, py0 + 4, &FONT_XS, "LAYER 0", RGB(255, 229, 59));
    cv_text(px0 + 70, py0 + 4, &FONT_XS, "SKELETON TEST", RGB(201, 184, 240));
    /* the flash: the boot counter, saved this start */
    cv_text(px0 + 8, py0 + 20, &FONT_XS, "FLASH", RGB(201, 184, 240));
    t[0] = 0;
    if (save_state > 0) { cat(t, "SAVED  BOOT #"); num(set.boots, u); cat(t, u); }
    else if (save_state < 0) cat(t, "SAVE FAILED");
    else cat(t, "...");
    cv_text(px0 + 56, py0 + 20, &FONT_XS, t, save_state < 0 ? RGB(255, 80, 80) : RGB(0, 240, 255));
    /* the audio load: a bar, its %, the dropouts */
    cv_text(px0 + 8, py0 + 36, &FONT_XS, "CPU", RGB(201, 184, 240));
    for (x = 0; x < 90; x++) {
        int32_t lit = (int32_t)(cpu > 100u ? 100u : cpu) * 90 / 100;
        uint16_t c = x < lit ? (x < 54 ? RGB(0, 240, 255) : x < 72 ? RGB(255, 138, 31) : RGB(255, 46, 151)) : RGB(42, 14, 74);
        for (y = py0 + 39; y < py0 + 46; y++)
            if (x % 3 != 2) blend(px0 + 56 + x, y, (c >> 11) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31, 256);
    }
    t[0] = 0; num(cpu, u); cat(t, u); cat(t, "%  XRUN "); num(plat_xruns(), u); cat(t, u);
    cv_text(px0 + 152, py0 + 36, &FONT_XS, t, RGB(232, 230, 245));
    /* the keys: the notes held, or a hint */
    cv_text(px0 + 8, py0 + 52, &FONT_XS, "KEYS", RGB(201, 184, 240));
    t[0] = 0;
    for (k = 0; k < NKEYS && t[0] < 127; k++)
        if (ui.keys >> k & 1u) {
            int32_t n = 53 + (int32_t)k;
            { int len = 0; while (t[len]) len++; if (len > 30) break; }
            cat(t, NOTE[n % 12]); num((uint32_t)(n / 12 - 1), u); cat(t, u); cat(t, " ");
        }
    if (!t[0])
        cat(t, "PLAY A KEY  .  HOME: INTRO");
    cv_text(px0 + 56, py0 + 52, &FONT_XS, t, ui.keys ? RGB(255, 229, 59) : RGB(150, 140, 190));
    (void)now;
}

/* ============================================================== input, frame === */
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

static void input(void)
{
    uint32_t keys = plat_keys(), btn = plat_buttons(), k, now = plat_ms(), lit = 0;
    uint32_t pressed = (keys & ~ui.keys) | (btn & ~ui.btn);
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        if (ui.stage == ST_TEST) {
            if ((keys & bit) && !(ui.keys & bit)) pad_on(53 + (int32_t)k, 0.05f, 1.4f);
            else if (!(keys & bit) && (ui.keys & bit)) pad_off(53 + (int32_t)k);
        }
    }
    if (ui.stage == ST_INTRO) {
        uint32_t t = now - ui.t0;
        if (pressed && t > 300u)                                 /* any key or button: on to the test page */
            test_start();
        else if (t > T_LOGO) {                                   /* the keys light up under the falling logo */
            uint32_t n = (t - T_LOGO) / 30u;
            lit = n >= NKEYS ? (1u << NKEYS) - 1u : (1u << n) - 1u;
            if (t > T_END - 900u) lit = (now / 200u) & 1u ? lit : 0u;
        }
    } else if ((btn & ~ui.btn) >> B_HOME & 1u) {
        intro_start();
    }
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);
    plat_leds(btn | (ui.stage == ST_TEST ? 1u << B_HOME : 0u), keys | lit);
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
            test_start();
    }
    if (now - ui.last_draw >= 33u) {                             /* ~30 frames a second */
        ui.last_draw = now;
        draw_scene(ui.stage == ST_INTRO ? now - ui.t0 : 100000u, now, ui.stage == ST_TEST);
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
    else return 0;
    return 1;
}
#endif
