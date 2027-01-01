/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the synth voices' inner loops (vdsp.h). Each stage runs over the stretch on its own (the oscillators
 * into a buffer, then the drive, the filter, the amp), each loop with one job and no choices inside, so the few
 * registers the FM-1's core has hold what that loop needs. */
#include "vdsp.h"
#include "fastmath.h"

float vdsp_ktab[VDSP_KT_N + 1];

void vdsp_init(void)
{
    for (int i = 0; i <= VDSP_KT_N; i++) vdsp_ktab[i] = fm_sinf(6.2831853f * (float)i / (float)VDSP_KT_N);
}

/* ------------------------------------------------------------------ ANALOG */
static inline float vd_rand(uint32_t *r) { *r = *r * 1664525u + 1013904223u; return (float)(int32_t)*r * (1.0f / 2147483648.0f); }
static inline float vd_blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
static inline float vd_sin01(float ph)
{
    float x = ph < 0.5f ? ph : ph - 1.0f, p = 8.0f * x - 16.0f * x * fm_fabsf(x);
    return 0.225f * (p * fm_fabsf(p) - p) + p;
}
static inline float vd_soft(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}
static inline float vd_osc(int w, float ph, float dt, float pw, uint32_t *rng)
{
    switch (w) {
    case VD_W_SAW: return 2.0f * ph - 1.0f - vd_blep(ph, dt);
    case VD_W_PULSE: { float t2 = ph - pw; if (t2 < 0.0f) t2 += 1.0f; return (ph < pw ? 1.0f : -1.0f) + vd_blep(ph, dt) - vd_blep(t2, dt); }
    case VD_W_TRI: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case VD_W_SINE: return vd_sin01(ph);
    default: return vd_rand(rng);
    }
}

/* one oscillator added into x: its wave chosen once, then a plain loop */
static void osc_add(float *x, float *php, float inc, int w, float pw, float amt, uint32_t *rng, uint32_t m)
{
    float p = *php;
    uint32_t i;
    switch (w) {
    case VD_W_SAW:
        for (i = 0; i < m; i++) { p += inc; if (p >= 1.0f) p -= 1.0f; x[i] += amt * (2.0f * p - 1.0f - vd_blep(p, inc)); }
        break;
    case VD_W_PULSE:
        for (i = 0; i < m; i++) {
            float t2;
            p += inc; if (p >= 1.0f) p -= 1.0f;
            t2 = p - pw; if (t2 < 0.0f) t2 += 1.0f;
            x[i] += amt * ((p < pw ? 1.0f : -1.0f) + vd_blep(p, inc) - vd_blep(t2, inc));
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
            if (p1 >= 1.0f) { p1 -= 1.0f; p2 = p1 * c->inc2 / c->inc1; }
            p2 += c->inc2; if (p2 >= 1.0f) p2 -= 1.0f;
            x[i] = c->m1 * vd_osc(c->w1, p1, c->inc1, c->pw, &rng) + c->m2 * vd_osc(c->w2, p2, c->inc2, c->pw, &rng);
        }
        s->ph1 = p1; s->ph2 = p2;
    } else {
        osc_add(x, &s->ph1, c->inc1, c->w1, c->pw, c->m1, &rng, m);
        if (c->m2 > 0.0f) osc_add(x, &s->ph2, c->inc2, c->w2, c->pw, c->m2, &rng, m);
        else { s->ph2 += c->inc2 * (float)m; s->ph2 -= (float)(int)s->ph2; }
    }
    if (c->msub > 0.0f) {                             /* the square sub, an octave down */
        float p = s->phs, a = c->msub, inc = c->incs;
        for (i = 0; i < m; i++) {
            float t2;
            p += inc; if (p >= 1.0f) p -= 1.0f;
            t2 = p + 0.5f; if (t2 >= 1.0f) t2 -= 1.0f;
            x[i] += a * ((p < 0.5f ? 1.0f : -1.0f) + vd_blep(p, inc) - vd_blep(t2, inc));
        }
        s->phs = p;
    } else { s->phs += c->incs * (float)m; s->phs -= (float)(int)s->phs; }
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
static inline float vd_ksin(uint32_t ph)
{
    uint32_t i = ph >> 23;
    float f = (float)(ph & 0x7FFFFFu) * (1.0f / 8388608.0f);
    return vdsp_ktab[i] + (vdsp_ktab[i + 1] - vdsp_ktab[i]) * f;
}
static inline uint32_t vd_turns(float m)
{
    float f = m - (float)(int32_t)m;
    return (uint32_t)(int32_t)(f * 2147483520.0f) * 2u;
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
