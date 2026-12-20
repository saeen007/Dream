/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: the drums. Eleven synthesised sounds a kit (no samples), three kits after the drum machines of the
 * era: LINN (tight and warm), DMX (punchy), DREAM 808 (long and soft). The snare carries its own gated room (the
 * gated-reverb snare of the 80s) and there is a shaker. Adapted from AFTAB's drums. Included by app.c. */

#define NDRUM 11
#define NKIT 3
enum { D_KICK, D_SNARE, D_CLAP, D_CH, D_OH, D_SHAKE, D_LTOM, D_HTOM, D_RIM, D_TAMB, D_CRASH };
static const char *const DRUM_SHORT[NDRUM] = {"KIK", "SNR", "CLP", "CH", "OH", "SHK", "LT", "HT", "RIM", "TMB", "CRS"};
static const char *const DRUM_NAME[NDRUM] = {"KICK", "SNARE", "CLAP", "CLOSED HAT", "OPEN HAT", "SHAKER", "LOW TOM",
                                             "HIGH TOM", "RIM", "TAMBOURINE", "CRASH"};
static const char *const KIT_NAME[NKIT] = {"LINN", "DMX", "DREAM 808"};

/* a sound: a sine with a pitch drop, noise through a filter, six square "metal" oscillators, and the snare's room */
typedef struct {
    float f0, pe, tp, d1, a1;          /* sine: Hz, pitch-drop size (x f0), drop time s, decay s, level */
    float nz, nd, nf;                  /* noise: level, decay s, filter Hz */
    uint8_t nm, kind;                  /* filter 0 LP 1 HP 2 BP; kind: 0 plain, 1 clap, 2 metal, 4 cymbal, 5 gated snare, 6 shaker */
    float mt, md, mf;                  /* metal: level, decay s, filter Hz */
    float dr;                          /* drive */
    float gr, gt;                      /* gated room: level, gate length s */
} drum_p;

#define _ 0
static const drum_p DP[NKIT][NDRUM] = {
    {   /* LINN */
        {56, 1.8f, .030f, .34f, 1.3f, .10f, .006f, 3000, 0, 0, _, _, _, .35f, _, _},
        {190, .30f, .020f, .12f, .50f, .80f, .15f, 3400, 2, 5, _, _, _, .15f, .55f, .20f},
        {0, _, _, _, _, 1.0f, .26f, 1200, 2, 1, _, _, _, .10f, _, _},
        {0, _, _, _, _, .15f, .03f, 9000, 1, 2, .80f, .045f, 7500, 0, _, _},
        {0, _, _, _, _, .15f, .20f, 9000, 1, 2, .80f, .34f, 7500, 0, _, _},
        {0, _, _, _, _, .55f, .07f, 6500, 1, 6, _, _, _, 0, _, _},
        {95, .60f, .060f, .45f, .80f, .05f, .010f, 2000, 0, 0, _, _, _, .10f, _, _},
        {160, .60f, .050f, .34f, .80f, .05f, .010f, 2000, 0, 0, _, _, _, .10f, _, _},
        {520, 0, .010f, .025f, .70f, .50f, .020f, 2600, 2, 0, _, _, _, .20f, _, _},
        {0, _, _, _, _, .35f, .12f, 9000, 1, 2, .60f, .16f, 9500, 0, _, _},
        {0, _, _, _, _, .35f, 1.1f, 6000, 1, 4, .70f, 1.3f, 5500, 0, _, _},
    },
    {   /* DMX */
        {54, 3.2f, .030f, .30f, 1.3f, .16f, .008f, 3500, 0, 0, _, _, _, .80f, _, _},
        {205, .40f, .020f, .10f, .50f, 1.0f, .14f, 3800, 2, 5, _, _, _, .25f, .70f, .24f},
        {0, _, _, _, _, 1.0f, .22f, 1500, 2, 1, _, _, _, .15f, _, _},
        {0, _, _, _, _, .20f, .03f, 10000, 1, 2, .90f, .035f, 8500, 0, _, _},
        {0, _, _, _, _, .20f, .18f, 10000, 1, 2, .90f, .26f, 8500, 0, _, _},
        {0, _, _, _, _, .60f, .06f, 7500, 1, 6, _, _, _, 0, _, _},
        {100, .50f, .050f, .32f, .80f, .05f, .010f, 2500, 0, 0, _, _, _, .20f, _, _},
        {170, .50f, .045f, .26f, .80f, .05f, .010f, 2500, 0, 0, _, _, _, .20f, _, _},
        {460, 0, .010f, .020f, .70f, .60f, .015f, 3000, 2, 0, _, _, _, .30f, _, _},
        {0, _, _, _, _, .40f, .10f, 10000, 1, 2, .70f, .14f, 10000, 0, _, _},
        {0, _, _, _, _, .30f, 1.5f, 7000, 1, 4, .80f, 1.6f, 6000, 0, _, _},
    },
    {   /* DREAM 808 */
        {47, 2.2f, .045f, .75f, 1.3f, .05f, .006f, 2500, 0, 0, _, _, _, .25f, _, _},
        {180, .30f, .030f, .15f, .55f, .85f, .20f, 2600, 2, 5, _, _, _, .10f, .50f, .34f},
        {0, _, _, _, _, 1.0f, .32f, 1000, 2, 1, _, _, _, .10f, _, _},
        {0, _, _, _, _, .10f, .03f, 8000, 1, 2, .70f, .060f, 7000, 0, _, _},
        {0, _, _, _, _, .10f, .25f, 8000, 1, 2, .70f, .45f, 7000, 0, _, _},
        {0, _, _, _, _, .45f, .09f, 5500, 1, 6, _, _, _, 0, _, _},
        {85, .70f, .070f, .60f, .80f, .04f, .010f, 2000, 0, 0, _, _, _, .10f, _, _},
        {140, .70f, .060f, .48f, .80f, .04f, .010f, 2000, 0, 0, _, _, _, .10f, _, _},
        {500, 0, .010f, .030f, .70f, .50f, .020f, 2400, 2, 0, _, _, _, .20f, _, _},
        {0, _, _, _, _, .30f, .14f, 8000, 1, 2, .55f, .20f, 8500, 0, _, _},
        {0, _, _, _, _, .35f, 1.4f, 5500, 1, 4, .70f, 1.6f, 5000, 0, _, _},
    },
};
#undef _
static const float DRUM_PAN[NDRUM] = {0, 0, -.12f, .30f, .30f, -.38f, -.30f, .30f, -.15f, .22f, -.10f};

static struct {
    uint8_t kit, level;                /* the kit, the drums' level 0..100 */
    uint8_t decay[NDRUM];              /* each sound's decay 0..100 (50: as the kit has it) */
} drm = {0, 80, {50, 50, 50, 50, 50, 50, 50, 50, 50, 50, 50}};

typedef struct {
    int on, tc;                        /* sounding; samples since the hit */
    float ph, pe, e1, en, em, eg;      /* sine phase, pitch drop, the envelopes (sine, noise, metal, room) */
    float k_pe, k1, kn, km;            /* their per-sample decay */
    float f0, ng, mg, rg;              /* sine Hz, the noise, metal and room filters' gains */
    float s1, s2, m1, m2, r1, r2;      /* filter states */
    float mph[6], mf[6];               /* metal oscillators */
    uint32_t rng;
    float vel;
} drum_v;
static drum_v dv[NDRUM];
static volatile uint32_t kick_count;   /* kicks played: the sun pulses on each (the screen reads it) */

/* cheap and good enough for drums: a sine from a phase 0..1 (error ~0.1 %) and a soft clip (tanh-like) */
static inline float sin01(float ph)
{
    float x = ph < 0.5f ? ph : ph - 1.0f, p = 8.0f * x - 16.0f * x * fm_fabsf(x);
    return 0.225f * (p * fm_fabsf(p) - p) + p;
}
static inline float soft(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

static float dec_k(float sec) { return fm_expf(-6.9078f / (fm_maxf(sec, 0.002f) * SR)); }   /* time to -60 dB */

static void drum_hit(int s, float vel)
{
    const drum_p *p;
    drum_v *d;
    float dmul;
    static const float M6[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f};
    if (s < 0 || s >= NDRUM)
        return;
    p = &DP[drm.kit][s];
    d = &dv[s];
    dmul = fm_exp2f(((float)drm.decay[s] - 50.0f) * 0.04f);   /* x0.25 .. x4 */
    d->vel = vel;
    d->on = 1; d->tc = 0; d->ph = 0.0f; d->pe = 1.0f;
    d->e1 = p->a1 > 0.0f ? 1.0f : 0.0f;
    d->en = p->nz > 0.0f ? 1.0f : 0.0f;
    d->em = p->mt > 0.0f ? 1.0f : 0.0f;
    d->eg = p->gr > 0.0f ? 1.0f : 0.0f;
    d->k_pe = dec_k(p->tp); d->k1 = dec_k(p->d1 * dmul); d->kn = dec_k(p->nd * dmul); d->km = dec_k(p->md * dmul);
    d->f0 = p->f0;
    d->ng = fm_tanf(3.14159265f * fm_minf(p->nf, 18000.0f) / SR);
    d->mg = fm_tanf(3.14159265f * fm_minf(p->mf, 18000.0f) / SR);
    d->rg = fm_tanf(3.14159265f * 1900.0f / SR);
    d->s1 = d->s2 = d->m1 = d->m2 = d->r1 = d->r2 = 0.0f;
    d->rng = 0x9E3779B9u + (uint32_t)s * 7919u + kick_count * 13u;
    for (int i = 0; i < 6; i++) { d->mph[i] = 0.0f; d->mf[i] = M6[i] * (p->kind == 4 ? 1.7f : 1.0f) / SR; }
    if (s == D_CH)
        dv[D_OH].on = 0;                                       /* a closed hat chokes the open one */
    if (s == D_KICK)
        kick_count++;
}

static inline float svf(float x, float g, float k, float *s1, float *s2, int mode)   /* 0 LP 1 HP 2 BP */
{
    float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float v3 = x - *s2, v1 = a1 * *s1 + a2 * v3, v2 = *s2 + a2 * *s1 + a3 * v3;
    *s1 = 2.0f * v1 - *s1;
    *s2 = 2.0f * v2 - *s2;
    return mode == 0 ? v2 : mode == 1 ? x - k * v1 - v2 : v1;
}

/* the drums added into l[] and r[] (n samples) */
static void drum_render(float *ol, float *or_, uint32_t n)
{
    const float lv = (float)drm.level / 80.0f;
    for (int s = 0; s < NDRUM; s++) {
        drum_v *d = &dv[s];
        const drum_p *p = &DP[drm.kit][s];
        float gl, gr_, gate_n, g_close;
        if (!d->on)
            continue;
        gl = (1.0f - DRUM_PAN[s]) * 0.5f * lv * d->vel * 0.85f;
        gr_ = (1.0f + DRUM_PAN[s]) * 0.5f * lv * d->vel * 0.85f;
        gate_n = p->gt * SR * fm_exp2f(((float)drm.decay[s] - 50.0f) * 0.02f);
        g_close = dec_k(0.018f);
        for (uint32_t i = 0; i < n; i++) {
            float x = 0.0f;
            if (p->a1 > 0.0f) {                                 /* the sine */
                d->ph += d->f0 * (1.0f + p->pe * d->pe) / SR;
                if (d->ph >= 1.0f) d->ph -= 1.0f;
                x += sin01(d->ph) * d->e1 * p->a1;
                d->pe = d->pe > 1e-5f ? d->pe * d->k_pe : 0.0f;   /* (zero, never a denormal: those are slow) */
                d->e1 *= d->k1;
            }
            if (p->nz > 0.0f || p->gr > 0.0f) {                 /* the noise, and the snare's room */
                float nz, env;
                d->rng ^= d->rng << 13; d->rng ^= d->rng >> 17; d->rng ^= d->rng << 5;
                nz = (float)(int32_t)d->rng * (1.0f / 2147483648.0f);
                if (p->kind == 1 && d->tc < 1389) {             /* clap: three quick bursts, then the tail */
                    float ph = 1.0f - (float)(d->tc % 463) / 463.0f;
                    env = ph * ph;
                } else if (p->kind == 6) {                      /* shaker: a soft 8 ms attack */
                    env = d->en * fm_minf((float)d->tc / 353.0f, 1.0f);
                    d->en *= d->kn;
                } else {
                    env = d->en;
                    d->en *= d->kn;
                }
                if (p->nz > 0.0f)
                    x += svf(nz, d->ng, 1.2f, &d->s1, &d->s2, p->nm) * env * p->nz;
                if (p->gr > 0.0f) {                             /* the gated room: held, then shut */
                    float room = svf(nz, d->rg, 0.9f, &d->r1, &d->r2, 0);
                    if ((float)d->tc > gate_n) d->eg *= g_close;
                    else d->eg *= 0.99997f;
                    x += room * d->eg * p->gr * fm_minf((float)d->tc / 160.0f, 1.0f);
                }
            }
            if (p->mt > 0.0f) {                                 /* the metal: six squares */
                float m = 0.0f, y;
                for (int o = 0; o < 6; o++) {
                    d->mph[o] += d->mf[o];
                    if (d->mph[o] >= 1.0f) d->mph[o] -= 1.0f;
                    m += d->mph[o] < 0.5f ? 1.0f : -1.0f;
                }
                y = svf(m * 0.3f, d->mg, 1.0f, &d->m1, &d->m2, 1);
                x += y * d->em * p->mt * 0.5f;
                d->em *= d->km;
            }
            if (p->dr > 0.0f)
                x = soft(x * (1.0f + p->dr * 3.0f)) * (0.8f / (1.0f + p->dr * 0.5f));
            ol[i] += x * gl;
            or_[i] += x * gr_;
            d->tc++;
        }
        if (d->e1 < 1e-5f) d->e1 = 0.0f;                           /* the envelopes done: zero, not denormal */
        if (d->en < 1e-5f) d->en = 0.0f;
        if (d->em < 1e-5f) d->em = 0.0f;
        if (d->eg < 1e-5f) d->eg = 0.0f;
        if (fm_fabsf(d->s1) < 1e-12f) d->s1 = 0.0f;
        if (fm_fabsf(d->s2) < 1e-12f) d->s2 = 0.0f;
        if (d->e1 < 3e-4f && d->en < 3e-4f && d->em < 3e-4f && d->eg < 3e-4f && d->tc > 1500)   /* -70 dB: done */
            d->on = 0;
    }
}

static int drums_on(void)
{
    int k = 0;
    for (int s = 0; s < NDRUM; s++) k += dv[s].on;
    return k;
}
