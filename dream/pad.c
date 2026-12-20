/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: the test pad (layer 0's sound): 8 voices of three detuned saws, a shared low-pass, an FM bell, a dark ping-pong delay. Included by app.c (the unity build). */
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
static float dly_lp[2];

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

/* the pad and the bell, with their delay, added into l[] and r[] (n samples) */
static void pad_render(float *ol, float *or_, uint32_t n)
{
    static const float DET[3] = {0.99482f, 1.0f, 1.00520f};   /* -9, 0, +9 cents */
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
            if (!v->gate && v->env < 0.0005f) {               /* (released: off before it reaches denormals) */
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
        if (fm_fabsf(l) < 1e-15f && fm_fabsf(r) < 1e-15f)        /* silence: the filters to zero, never denormal */
            lp[0][0] = lp[0][1] = lp[1][0] = lp[1][1] = l = r = 0.0f;
        b = 0.0f;                                               /* the bell: a 1 : 3.5 FM pair */
        if (bell.env > 0.0002f) {
            bell.pm += bell.inc * 3.5f;
            bell.pc += bell.inc;
            if (bell.pm >= 1.0f) bell.pm -= 1.0f;
            if (bell.pc >= 1.0f) bell.pc -= 1.0f;
            b = fm_sinf(6.2831853f * bell.pc + 2.2f * bell.env * fm_sinf(6.2831853f * bell.pm)) * bell.env * 0.16f;
            bell.env -= bell.env * b_dec;
            if (bell.env <= 0.0002f) bell.env = 0.0f;
        }
        l += b;
        r += b;
        dl = (float)dly_l[dly_w] * (1.0f / 32767.0f);           /* the ping-pong delay, darkened each pass */
        dr = (float)dly_r[dly_w] * (1.0f / 32767.0f);
        dly_lp[0] += (dl - dly_lp[0]) * 0.35f;
        dly_lp[1] += (dr - dly_lp[1]) * 0.35f;
        if (fm_fabsf(dly_lp[0]) < 1e-15f) dly_lp[0] = 0.0f;
        if (fm_fabsf(dly_lp[1]) < 1e-15f) dly_lp[1] = 0.0f;
        wl = fm_clampf(0.5f * (l + r) * 0.55f + dly_lp[1] * 0.5f, -0.99f, 0.99f);
        wr = fm_clampf(dly_lp[0] * 0.5f, -0.99f, 0.99f);
        dly_l[dly_w] = (int16_t)(wl * 32767.0f);
        dly_r[dly_w] = (int16_t)(wr * 32767.0f);
        if (++dly_w >= DLY_N)
            dly_w = 0;
        ol[i] += l + dl * 0.45f;
        or_[i] += r + dr * 0.45f;
    }
}

static void pad_panic(void)
{
    for (int i = 0; i < NV; i++) {
        vo[i].note = -1;
        vo[i].env = 0.0f;
    }
    bell.env = 0.0f;
}

static void pad_init(void)
{
    for (int i = 0; i < NV; i++)
        vo[i].note = -1;
    for (int i = 0; i < DLY_N; i++)
        dly_l[i] = dly_r[i] = 0;
}
