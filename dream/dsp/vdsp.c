/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the synth voices' inner loops (vdsp.h). Each stage runs over the stretch on its own (the oscillators
 * into a buffer, then the drive, the filter, the amp), each loop with one job and no choices inside, so the few
 * registers the FM-1's core has hold what that loop needs.
 * The FM-1's FPU adds, multiplies and compares; a conversion between float and int, or a division, is a call to a
 * software routine (a hundred cycles and more). So nothing here converts or divides per sample: the noise and the
 * table's fraction are made from the bits, the modulation turned into a phase by a magic-number add, the divisions
 * done at the control rate (the reciprocals come in). */
#include "vdsp.h"

float vdsp_ktab[VDSP_KT_N + 1];

void vdsp_init(void)
{
    for (int i = 0; i <= VDSP_KT_N; i++) vdsp_ktab[i] = fm_sinf(6.2831853f * (float)i / (float)VDSP_KT_N);
}

/* ------------------------------------------------------------------ ANALOG */
static inline float vd_rand(uint32_t *r)             /* -1..1, from the top bits: 2..4 as a float's mantissa, less 3 */
{
    vd_bits_t b;
    *r = *r * 1664525u + 1013904223u;
    b.u = 0x40000000u | (*r >> 9);
    return b.f - 3.0f;
}
static inline float vd_blep(float t, float dt, float rdt)   /* rdt: 1 / dt */
{
    if (t < dt) { t *= rdt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) * rdt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
static inline float vd_sin01(float ph)
{
    float x = ph < 0.5f ? ph : ph - 1.0f, p = 8.0f * x - 16.0f * x * fm_fabsf(x);
    return 0.225f * (p * fm_fabsf(p) - p) + p;
}
static inline float vd_soft(float x)                 /* a cubic: slope 1 through 0, level at 1 from 1.5 on */
{
    if (x > 1.5f) return 1.0f;
    if (x < -1.5f) return -1.0f;
    return x - 0.148148148f * x * x * x;
}
static inline float vd_osc(int w, float ph, float dt, float rdt, float pw, uint32_t *rng)
{
    switch (w) {
    case VD_W_SAW: return 2.0f * ph - 1.0f - vd_blep(ph, dt, rdt);
    case VD_W_PULSE: { float t2 = ph - pw; if (t2 < 0.0f) t2 += 1.0f; return (ph < pw ? 1.0f : -1.0f) + vd_blep(ph, dt, rdt) - vd_blep(t2, dt, rdt); }
    case VD_W_TRI: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case VD_W_SINE: return vd_sin01(ph);
    default: return vd_rand(rng);
    }
}

/* one oscillator added into x: its wave chosen once, then a plain loop */
static void osc_add(float *x, float *php, float inc, float rinc, int w, float pw, float amt, uint32_t *rng, uint32_t m)
{
    float p = *php;
    uint32_t i;
    switch (w) {
    case VD_W_SAW:
        for (i = 0; i < m; i++) { p += inc; if (p >= 1.0f) p -= 1.0f; x[i] += amt * (2.0f * p - 1.0f - vd_blep(p, inc, rinc)); }
        break;
    case VD_W_PULSE:
        for (i = 0; i < m; i++) {
            float t2;
            p += inc; if (p >= 1.0f) p -= 1.0f;
            t2 = p - pw; if (t2 < 0.0f) t2 += 1.0f;
            x[i] += amt * ((p < pw ? 1.0f : -1.0f) + vd_blep(p, inc, rinc) - vd_blep(t2, inc, rinc));
        }
        break;
    case VD_W_TRI:
        for (i = 0; i < m; i++) { p += inc; if (p >= 1.0f) p -= 1.0f; x[i] += amt * (p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p); }
        break;
    case VD_W_SINE:
        for (i = 0; i < m; i++) { p += inc; if (p >= 1.0f) p -= 1.0f; x[i] += amt * vd_sin01(p); }
        break;
    default: {
        uint32_t r = *rng;
        for (i = 0; i < m; i++) { p += inc; if (p >= 1.0f) p -= 1.0f; x[i] += amt * vd_rand(&r); }
        *rng = r;
    }
    }
    *php = p;
}

void va_run(va_run_t *s, const va_cfg_t *c, float *ol, float *or_, uint32_t m)
{
    float x[VDSP_MAX];
    uint32_t i, rng = s->rng;
    if (m > VDSP_MAX) m = VDSP_MAX;
    for (i = 0; i < m; i++) x[i] = 0.0f;
    if (c->sync) {                                    /* hard sync: the two oscillators together */
        float p1 = s->ph1, p2 = s->ph2;
        for (i = 0; i < m; i++) {
            p1 += c->inc1;
            if (p1 >= 1.0f) { p1 -= 1.0f; p2 = p1 * c->inc2 * c->rinc1; }
            p2 += c->inc2; if (p2 >= 1.0f) p2 -= 1.0f;
            x[i] = c->m1 * vd_osc(c->w1, p1, c->inc1, c->rinc1, c->pw, &rng) + c->m2 * vd_osc(c->w2, p2, c->inc2, c->rinc2, c->pw, &rng);
        }
        s->ph1 = p1; s->ph2 = p2;
    } else {
        osc_add(x, &s->ph1, c->inc1, c->rinc1, c->w1, c->pw, c->m1, &rng, m);
        if (c->m2 > 0.0f) osc_add(x, &s->ph2, c->inc2, c->rinc2, c->w2, c->pw, c->m2, &rng, m);
        else for (i = 0; i < m; i++) { s->ph2 += c->inc2; if (s->ph2 >= 1.0f) s->ph2 -= 1.0f; }
    }
    if (c->msub > 0.0f) {                             /* the square sub, an octave down */
        float p = s->phs, a = c->msub, inc = c->incs, rinc = c->rincs;
        for (i = 0; i < m; i++) {
            float t2;
            p += inc; if (p >= 1.0f) p -= 1.0f;
            t2 = p + 0.5f; if (t2 >= 1.0f) t2 -= 1.0f;
            x[i] += a * ((p < 0.5f ? 1.0f : -1.0f) + vd_blep(p, inc, rinc) - vd_blep(t2, inc, rinc));
        }
        s->phs = p;
    } else for (i = 0; i < m; i++) { s->phs += c->incs; if (s->phs >= 1.0f) s->phs -= 1.0f; }
    if (c->mnoise > 0.0f) { float a = c->mnoise; for (i = 0; i < m; i++) x[i] += a * vd_rand(&rng); }
    if (c->drive > 1.01f) { float d = c->drive, k = c->dnorm; for (i = 0; i < m; i++) x[i] = vd_soft(x[i] * d) * k; }
    {   /* the filter (TPT state-variable): LP24 is two low-passes, the resonance in the second */
        float s1 = s->s1a, s2 = s->s2a;
        const float a1 = c->a1, a2 = c->a2, a3 = c->a3;
        switch (c->ftype) {
        case VD_F_LP24: {
            float t1 = s->s1b, t2 = s->s2b;
            for (i = 0; i < m; i++) {
                float v3 = x[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3, u3, u1, u2;
                s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2;
                u3 = v2 - t2; u1 = a1 * t1 + a2 * u3; u2 = t2 + a2 * t1 + a3 * u3;
                t1 = 2.0f * u1 - t1; t2 = 2.0f * u2 - t2;
                x[i] = u2;
            }
            s->s1b = t1; s->s2b = t2;
            break;
        }
        case VD_F_LP12:
            for (i = 0; i < m; i++) { float v3 = x[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2; x[i] = v2; }
            break;
        case VD_F_BP:
            for (i = 0; i < m; i++) { float v3 = x[i] - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2; x[i] = v1; }
            break;
        default: {
            const float k = c->kres;
            for (i = 0; i < m; i++) { float in = x[i], v3 = in - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3; s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2; x[i] = in - k * v1 - v2; }
        }
        }
        s->s1a = s1; s->s2a = s2;
    }
    {   /* the amp, ramped, and out */
        float a0 = s->a0, ar = s->aramp, gl = c->gl, gr = c->gr;
        for (i = 0; i < m; i++) { float y = x[i] * a0; a0 += ar; ol[i] += y * gl; or_[i] += y * gr; }
        s->a0 = a0;
    }
    s->rng = rng;
}

/* ---------------------------------------------------------------------- FM */
static inline float vd_ksin(uint32_t ph)             /* the table, interpolated: the fraction is the phase's low 23 bits */
{
    uint32_t i = ph >> 23;
    vd_bits_t f;
    f.u = 0x3F800000u | (ph & 0x7FFFFFu);                /* 1.fraction */
    return vdsp_ktab[i] + (vdsp_ktab[i + 1] - vdsp_ktab[i]) * (f.f - 1.0f);
}
/* a modulation in turns (-16..16) as a phase: 48 + m puts 1/2^18 turn in the mantissa's last bit, so its low 18 bits
 * are the fraction of a turn (rounded), with no conversion */
static inline uint32_t vd_turns(float m)
{
    vd_bits_t b;
    b.f = (m > 15.9f ? 15.9f : m < -15.9f ? -15.9f : m) + 48.0f;
    return (b.u & 0x3FFFFu) << 14;
}

void fm_run(fm_run_t *s, float *ol, float *or_, uint32_t m)
{
    uint32_t p0 = s->ph[0], p1 = s->ph[1], p2 = s->ph[2], p3 = s->ph[3];
    const uint32_t i0 = s->inc[0], i1 = s->inc[1], i2 = s->inc[2], i3 = s->inc[3];
    float e0 = s->e[0], e1 = s->e[1], e2 = s->e[2], e3 = s->e[3];
    const float a0 = s->a[0], a1 = s->a[1], a2 = s->a[2], a3 = s->a[3], fb = s->fb, gl = s->gl, gr = s->gr;
    const int m0 = s->m0, m1 = s->m1, m2 = s->m2, car = s->car;
    float fbz = s->fbz, y[8];
    if (m > 8) m = 8;
    for (uint32_t i = 0; i < m; i++) {
        float o3, o2, o1, o0, x = 0.0f;
        p0 += i0; p1 += i1; p2 += i2; p3 += i3;
        o3 = vd_ksin(p3 + vd_turns(fbz * fb)) * e3 * a3;
        fbz = o3;
        o2 = vd_ksin(p2 + ((m2 & 8) ? vd_turns(o3) : 0u)) * e2 * a2;
        o1 = vd_ksin(p1 + (m1 ? vd_turns(((m1 & 8) ? o3 : 0.0f) + ((m1 & 4) ? o2 : 0.0f)) : 0u)) * e1 * a1;
        o0 = vd_ksin(p0 + (m0 ? vd_turns(((m0 & 8) ? o3 : 0.0f) + ((m0 & 4) ? o2 : 0.0f) + ((m0 & 2) ? o1 : 0.0f)) : 0u)) * e0 * a0;
        if (car & 1) x += o0;
        if (car & 2) x += o1;
        if (car & 4) x += o2;
        if (car & 8) x += o3;
        y[i] = x;
        e0 += s->de[0]; e1 += s->de[1]; e2 += s->de[2]; e3 += s->de[3];
    }
    for (uint32_t i = 0; i < m; i++) { ol[i] += y[i] * gl; or_[i] += y[i] * gr; }
    s->ph[0] = p0; s->ph[1] = p1; s->ph[2] = p2; s->ph[3] = p3;
    s->e[0] = e0; s->e[1] = e1; s->e[2] = e2; s->e[3] = e3; s->fbz = fbz;
}

/* ------------------------------------------------------------------ chorus */
/* a lane's chorus: its delay swept by a triangle, the left and right the two ways round; the delay in 16.16 fixed point,
 * set every 16 samples (the only conversions) and stepped by an integer in between */
void ch_run(float *b, uint32_t *wp, float *chp, float rate, float dep, float *ol, float *or_, uint32_t n)
{
    uint32_t w = *wp, k = 0;
    float ph = *chp;
    while (k < n) {
        uint32_t len = n - k < 16u ? n - k : 16u, e = k + len;
        float t0 = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph, t1;
        int32_t dl, dr, sl, sr;
        ph += rate * (float)len; if (ph >= 1.0f) ph -= 1.0f;
        t1 = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
        dl = (int32_t)((154.0f + t0 * dep) * 65536.0f); dr = (int32_t)((154.0f - t0 * dep) * 65536.0f);
        sl = (int32_t)((t1 - t0) * dep * 65536.0f) / (int32_t)len; sr = -sl;
        for (; k < e; k++) {
            uint32_t pl = ((w + VDSP_CH_N) << 16) - (uint32_t)dl, pr = ((w + VDSP_CH_N) << 16) - (uint32_t)dr, il = pl >> 16, ir = pr >> 16;
            vd_bits_t fl, fr;
            float a, c;
            b[w] = 0.5f * (ol[k] + or_[k]);
            fl.u = 0x3F800000u | ((pl & 0xFFFFu) << 7); fr.u = 0x3F800000u | ((pr & 0xFFFFu) << 7);
            a = b[il & (VDSP_CH_N - 1u)]; c = b[(il + 1u) & (VDSP_CH_N - 1u)];
            ol[k] = 0.62f * (ol[k] + a + (c - a) * (fl.f - 1.0f));
            a = b[ir & (VDSP_CH_N - 1u)]; c = b[(ir + 1u) & (VDSP_CH_N - 1u)];
            or_[k] = 0.62f * (or_[k] + a + (c - a) * (fr.f - 1.0f));
            w = (w + 1u) & (VDSP_CH_N - 1u);
            dl += sl; dr += sr;
        }
    }
    *wp = w; *chp = ph;
}

/* ------------------------------------------------------------------ probes */
/* the cost of one kind of operation, 256 times (the SYSTEM page's BENCH): what the FM-1's FPU does fast and what not */
volatile float vdsp_sink;
void vdsp_probe(int what)
{
    float acc = 0.0f, x = 0.37f, y = 1.3f;
    uint32_t ph = 12345u, u = 0u;
    int32_t k = 0;
    static float pl[256], pr[256];
    switch (what) {
    case 0: {                                        /* the FM operators alone: 256 samples, 32 stretches, a modulated patch */
        fm_run_t s = {{1u, 2u, 3u, 4u}, {1u << 24, 2u << 24, 1u << 24, 3u << 24},
                      {0.8f, 0.6f, 0.7f, 0.5f}, {0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 0.5f, 1.0f, 0.4f}, 0.0f, 0.3f, 0.2f, 0.2f, 2, 4, 8, 5};
        for (int i = 0; i < 256; i += 8) fm_run(&s, pl + i, pr + i, 8u);
        acc = pl[7];
        break;
    }
    case 1: {                                        /* the ANALOG samples alone: 256 samples, 16 stretches, two saws, LP24 */
        va_run_t s = {0.1f, 0.3f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 0.0f, 12345u};
        va_cfg_t c = {VD_W_SAW, VD_W_SAW, 0, VD_F_LP24, 0.01f, 0.0101f, 0.005f, 0.5f, 100.0f, 99.0f, 200.0f,
                      0.5f, 0.5f, 0.3f, 0.02f, 2.0f, 0.707f, 0.8f, 0.2f, 0.1f, 1.0f, 0.2f, 0.2f};
        for (int i = 0; i < 256; i += 16) va_run(&s, &c, pl + i, pr + i, 16u);
        acc = pl[7];
        break;
    }
    case 2: for (int i = 0; i < 256; i++) { acc += fm_exp2f(x); x += 0.01f; } break;                                 /* fastmath's exp2 */
    case 3: for (int i = 0; i < 256; i++) { pl[i] += acc; pr[i] += acc; acc += 0.001f; } break;                      /* the stereo buffers */
    case 4: for (int i = 0; i < 256; i++) { ph += 0x1234567u; acc += vd_ksin(ph); } break;                            /* table sine */
    case 5: for (int i = 0; i < 256; i++) { k += (int32_t)x; x += 0.37f; } acc = (float)k; break;                     /* float to int */
    case 6: for (int i = 0; i < 256; i++) { u += vd_turns(x); x += 0.013f; } acc = (float)u; break;                   /* magic turns */
    default: for (int i = 0; i < 256; i++) { acc = acc * 0.999f + x; x += 0.01f; } break;                            /* multiply-add */
    }
    vdsp_sink = acc;
}

/* ------------------------------------------------------------------ low cut */
void vdsp_hp(float *st, float g, float *l, float *r, uint32_t n)
{
    const float k = 1.41421356f, a1 = vd_recip(1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float s1 = st[0], s2 = st[1], t1 = st[2], t2 = st[3];
    for (uint32_t i = 0; i < n; i++) {
        float x = l[i], v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0f * v1 - s1; s2 = 2.0f * v2 - s2;
        l[i] = x - k * v1 - v2;
        x = r[i]; v3 = x - t2; v1 = a1 * t1 + a2 * v3; v2 = t2 + a2 * t1 + a3 * v3;
        t1 = 2.0f * v1 - t1; t2 = 2.0f * v2 - t2;
        r[i] = x - k * v1 - v2;
    }
    if (fm_fabsf(s1) + fm_fabsf(s2) + fm_fabsf(t1) + fm_fabsf(t2) < 1e-15f) s1 = s2 = t1 = t2 = 0.0f;
    st[0] = s1; st[1] = s2; st[2] = t1; st[3] = t2;
}
