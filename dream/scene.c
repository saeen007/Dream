/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: drawing: dithered 5-6-5 strips, glows, the planet scene (sky, stars, moons, sun, mountains, grid, astronaut) and the logo. Included by app.c (the unity build). */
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

static inline void px_unpack(uint16_t c, int32_t *r, int32_t *g, int32_t *b)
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
    px_unpack(swap16(*p), &br, &bg, &bb);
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
    px_unpack(swap16(*p), &br, &bg, &bb);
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
            float e = rad - fm_sqrtf(dx * dx + dy * dy) + 0.5f;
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
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = fm_sqrtf(dx * dx + dy * dy);
            float hx = dx + 6.0f, hy = dy + 6.0f, h = fm_clampf(1.0f - fm_sqrtf(hx * hx + hy * hy) / 30.0f, 0.0f, 1.0f);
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
                float dx = (float)x + 0.5f - sx, dy = (float)y + 0.5f - sy, d = fm_sqrtf(dx * dx + dy * dy);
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
            float dx = (float)x + 0.5f - cx, d = fm_sqrtf(dx * dx + dy * dy), e = rad - d + 0.5f;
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
static float grid_phase = -1.0f;        /* 0..1: the grid's roll set by the beat (< 0: its own clock) */
static void draw_grid(uint32_t t, float show, float reach)
{
    int32_t a = (int32_t)(show * 256.0f), i, y;
    float yend = (float)HOR + 90.0f * ease_out(reach), phase = grid_phase >= 0.0f ? grid_phase : (float)(t % 900u) / 900.0f;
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

