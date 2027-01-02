/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the synth voices' inner loops, a unit of its own compiled at -O2 (fm1.toml o2), where the unity build
 * is -Os. va.c and keys.c keep the voices, the envelopes and the coefficients (every 16 / 8 samples); these run the
 * samples in between. */
#ifndef VDSP_H
#define VDSP_H
#include <stdint.h>
#include "fastmath.h"

/* the FM-1's FPU adds, multiplies and compares; converting float and int, and dividing, are software routines (a hundred
 * cycles and more). These do the control-rate maths with neither: */
typedef union { float f; uint32_t u; int32_t i; } vd_bits_t;
static inline float vd_exp2(float x)                 /* 2^x, |x| < 100: the integer part by a magic-number add */
{
    vd_bits_t b, r;
    float fl, f, p;
    int32_t n;
    if (x < -100.0f) return 0.0f;
    if (x > 100.0f) x = 100.0f;
    b.f = x + 12582912.0f;                           /* 1.5 x 2^23: the mantissa's low bits are round(x) */
    n = (int32_t)(b.u & 0x7FFFFFu) - 0x400000;
    fl = b.f - 12582912.0f;
    f = x - fl;                                      /* -0.5 .. 0.5 */
    p = 1.534580891e-04f;                            /* fastmath's fitted 2^f */
    p = p * f + 1.339993158e-03f;
    p = p * f + 9.618488972e-03f;
    p = p * f + 5.550328776e-02f;
    p = p * f + 2.402264689e-01f;
    p = p * f + 6.931472057e-01f;
    p = p * f + 1.0f;
    r.f = p;
    r.i += n * 8388608;
    return r.f;
}
static inline float vd_recip(float x)                /* 1 / x, x > 0: a guess from the bits, three Newton steps */
{
    vd_bits_t b;
    float y;
    b.f = x;
    b.u = 0x7EF311C3u - b.u;
    y = b.f;
    y = y * (2.0f - x * y);
    y = y * (2.0f - x * y);
    y = y * (2.0f - x * y);
    return y;
}
static inline float vd_tan(float x)                  /* tan on [0, 1.5]: sine over sine, the division as above */
{
    return fm_sin_pi(x) * vd_recip(fm_sin_pi((1.57079637f - x) - 4.37113883e-8f));
}

/* ANALOG: a voice's running state, and what it plays with for a stretch of at most VDSP_MAX samples */
#define VDSP_MAX 16
enum { VD_W_SAW, VD_W_PULSE, VD_W_TRI, VD_W_SINE, VD_W_NOISE };
enum { VD_F_LP24, VD_F_LP12, VD_F_BP, VD_F_HP };
typedef struct {
    float ph1, ph2, phs, s1a, s2a, s1b, s2b, a0, aramp;
    uint32_t rng;
} va_run_t;
typedef struct {
    int w1, w2, sync, ftype;
    float inc1, inc2, incs, pw;                      /* the steps (turns a sample), the pulse width */
    float rinc1, rinc2, rincs;                       /* 1 / each step (the control rate divides, the samples multiply) */
    float m1, m2, msub, mnoise, drive, dnorm;        /* the mix; the drive (1: none) and its make-up */
    float a1, a2, a3, kres;                          /* the filter's coefficients */
    float gl, gr;                                    /* the voice's level, left and right */
} va_cfg_t;
void va_run(va_run_t *s, const va_cfg_t *c, float *ol, float *or_, uint32_t m);

/* FM: four operators for a stretch of at most 8 samples */
#define VDSP_KT_N 512
extern float vdsp_ktab[VDSP_KT_N + 1];
void vdsp_init(void);
typedef struct {
    uint32_t ph[4], inc[4];
    float e[4], de[4], a[4], fbz, fb, gl, gr;
    int m0, m1, m2, car;
} fm_run_t;
void fm_run(fm_run_t *s, float *ol, float *or_, uint32_t m);

/* a lane's chorus over its sound (lanes.c): b its VDSP_CH_N samples, w where it writes, chp the sweep (0..1) */
#define VDSP_CH_N 512
void ch_run(float *b, uint32_t *w, float *chp, float rate, float dep, float *ol, float *or_, uint32_t n);

void vdsp_probe(int what);                          /* 8 kinds of operation, 256 each (the BENCH) */

/* a lane's low cut: 12 dB an octave (state-variable, Butterworth), g = tan(pi f / SR); st: four floats */
void vdsp_hp(float *st, float g, float *l, float *r, uint32_t n);

#endif
