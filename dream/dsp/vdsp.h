/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the synth voices' inner loops, a unit of its own compiled at -O2 (fm1.toml o2), where the unity build
 * is -Os. va.c and keys.c keep the voices, the envelopes and the coefficients (every 16 / 8 samples); these run the
 * samples in between. */
#ifndef VDSP_H
#define VDSP_H
#include <stdint.h>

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

#endif
