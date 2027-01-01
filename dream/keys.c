/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: FM, and the ARP and CHORD lanes' notes.
 * FM:   four sine operators (the DX family's sound), eight algorithms; a deep patch any melodic lane can play: each
 *       operator's ratio, level, decay and sustain, the feedback, the brightness, attack, release, velocity, vibrato,
 *       detune, spread, poly / mono / legato with glide. Its eight starting sounds (electric pianos, bells, mallets,
 *       plucks, brass) below. Each lane has its own voices, rendered a voice at a time (its state in registers).
 * ARP:  plays the chord track's notes (or the keys held on its page): UP, DOWN, UP-DOWN, RANDOM, CHORD; 1/4, 1/8,
 *       1/16; 1-3 octaves; a gate. Worked out on the first core before the second gets its job.
 * CHORD: the chord track's stabs and comping, in a rhythm. ARP and CHORD give note events (events.c), whichever
 *       engine their lanes play. Included by app.c. */

/* ------------------------------------------------------------- the sounds */
typedef struct { float ratio, level, a, d, s, r; } kop_t;   /* level: a carrier's loudness or a modulator's depth (cycles) */
typedef struct { const char *name; uint8_t algo; float fb; kop_t op[4]; } kpatch_t;
/* the algorithms: which operators modulate each one (a bit a source; 4 > 3 > 2 > 1 is "1"), and which are heard */
static const uint8_t K_MOD[8][4] = {{2, 4, 8, 0}, {2, 12, 0, 0}, {6, 0, 8, 0}, {2, 0, 8, 0}, {8, 8, 8, 0}, {0, 4, 8, 0},
                                    {14, 0, 0, 0}, {0, 0, 0, 0}};
static const uint8_t K_CAR[8] = {1, 1, 1, 5, 7, 3, 1, 15};
#define NKP 10
static const kpatch_t KP[NKP] = {
    /* name          algo fb     op1 (ratio, level, A, D, S, R)       op2                         op3                          op4 */
    {"DX RHODES", 3, 0.0f, {{1.0f, 1.0f, .001f, 1.9f, 0.0f, .45f}, {1.0f, .42f, .001f, 1.1f, 0.0f, .4f},
                            {1.0f, .70f, .001f, 1.4f, 0.0f, .45f}, {14.0f, .16f, .001f, .22f, 0.0f, .2f}}},
    {"GLASS EP", 3, 0.0f, {{1.0f, 1.0f, .001f, 2.4f, 0.1f, .6f}, {3.5f, .22f, .001f, .9f, 0.0f, .5f},
                           {2.0f, .45f, .001f, 1.8f, 0.0f, .6f}, {7.0f, .12f, .001f, .4f, 0.0f, .3f}}},
    {"BELLS", 2, 0.0f, {{1.0f, 1.0f, .001f, 3.5f, 0.0f, 1.2f}, {3.5f, .55f, .001f, 2.6f, 0.0f, 1.0f},
                        {2.0f, .60f, .001f, 2.8f, 0.0f, 1.1f}, {9.0f, .25f, .001f, 1.2f, 0.0f, .8f}}},
    {"MARIMBA", 3, 0.0f, {{1.0f, 1.0f, .001f, .55f, 0.0f, .25f}, {4.0f, .38f, .001f, .08f, 0.0f, .08f},
                          {1.0f, .45f, .001f, .40f, 0.0f, .2f}, {10.0f, .20f, .001f, .05f, 0.0f, .05f}}},
    {"CRYSTAL", 4, 0.0f, {{1.0f, .9f, .002f, 2.2f, 0.0f, 1.0f}, {7.0f, .30f, .002f, 1.4f, 0.0f, .8f},
                          {2.0f, .55f, .002f, 2.0f, 0.0f, 1.0f}, {3.0f, .30f, .002f, 1.5f, 0.0f, .9f}}},
    {"KALIMBA", 3, 0.0f, {{1.0f, 1.0f, .001f, .9f, 0.0f, .3f}, {5.0f, .30f, .001f, .12f, 0.0f, .1f},
                          {6.0f, .18f, .001f, .35f, 0.0f, .2f}, {1.0f, .10f, .001f, .2f, 0.0f, .1f}}},
    {"PLUCK", 0, 0.25f, {{1.0f, 1.0f, .001f, .45f, 0.0f, .2f}, {2.0f, .55f, .001f, .22f, 0.0f, .15f},
                         {1.0f, .35f, .001f, .30f, 0.0f, .15f}, {3.0f, .30f, .001f, .12f, 0.0f, .1f}}},
    {"SOFT BRASS", 1, 0.2f, {{1.0f, 1.0f, .06f, 1.0f, .8f, .35f}, {1.0f, .55f, .09f, .8f, .6f, .35f},
                             {2.0f, .20f, .08f, .8f, .5f, .35f}, {1.0f, .25f, .07f, .8f, .5f, .35f}}},
    {"DX BASS", 3, 0.3f, {{0.5f, 1.0f, .001f, .6f, .4f, .15f}, {0.5f, .70f, .001f, .30f, .1f, .12f},
                          {1.0f, .50f, .001f, .40f, .2f, .15f}, {1.0f, .40f, .001f, .15f, 0.0f, .1f}}},
    {"FM PAD", 4, 0.1f, {{1.0f, .90f, .80f, 2.0f, .8f, 1.2f}, {2.0f, .50f, .90f, 2.0f, .7f, 1.2f},
                         {0.5f, .60f, .80f, 2.0f, .8f, 1.2f}, {1.0f, .30f, 1.0f, 3.0f, .6f, 1.2f}}},
};

/* --------------------------------------------------------- the deep patch */
enum {
    FP_ALGO, FP_FB, FP_BRIGHT, FP_LEVEL,
    FP_R1, FP_L1, FP_D1, FP_S1, FP_R2, FP_L2, FP_D2, FP_S2, FP_R3, FP_L3, FP_D3, FP_S3, FP_R4, FP_L4, FP_D4, FP_S4,
    FP_ATK, FP_REL, FP_VELO, FP_VIB,
    FP_DETUNE, FP_SPREAD, FP_MODE, FP_GLIDE,
    NFP
};
#define NFPAGE (NFP / 4)
static const char *const FPAGE_NAME[NFPAGE] = {"ALGO", "OP 1", "OP 2", "OP 3", "OP 4", "ENV", "VOICE"};
#define NFR 20
static const float FRATIO[NFR] = {0.5f, 0.71f, 1.0f, 1.41f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f,
                                  9.0f, 10.0f, 11.0f, 12.0f, 14.0f, 16.0f};
static const char *const FR_NAME[NFR] = {"0.5", "0.71", "1", "1.41", "1.5", "2", "2.5", "3", "3.5", "4", "5", "6", "7",
                                         "8", "9", "10", "11", "12", "14", "16"};
static const char *const FALGO_NAME[8] = {"1", "2", "3", "4", "5", "6", "7", "8"};
#define FPOP(n) {"RATIO", NFR - 1, FR_NAME, 0}, {"LEVEL", 100, 0, 0}, {"DECAY", 100, 0, 0}, {"SUSTAIN", 100, 0, 0}
static const vparam_t FPD[NFP] = {
    {"ALGO", 7, FALGO_NAME, 0}, {"FDBK", 100, 0, 0}, {"BRIGHT", 100, 0, 1}, {"LEVEL", 100, 0, 0},
    FPOP(1), FPOP(2), FPOP(3), FPOP(4),
    {"ATTACK", 100, 0, 0}, {"RELEASE", 100, 0, 0}, {"VELO", 100, 0, 0}, {"VIB", 100, 0, 0},
    {"DETUNE", 100, 0, 0}, {"SPREAD", 100, 0, 0}, {"MODE", NVM - 1, VM_NAME, 0}, {"GLIDE", 100, 0, 0},
};
typedef struct { uint8_t p[NFP]; } fm_patch_t;

/* a time in seconds as a control (the inverse of va_time: 1 ms .. 10 s) */
static uint8_t fm_tctl(float t) { float v = fm_log2f(fm_maxf(t, 0.001f) / 0.001f) / 0.1329f; return (uint8_t)clamp((int32_t)(v + 0.5f), 0, 100); }
/* one of the eight sounds as a deep patch */
static void fm_from_kp(fm_patch_t *o, int i)
{
    const kpatch_t *k = &KP[i % NKP];
    float amax = 0.0f, rsum = 0.0f;
    o->p[FP_ALGO] = k->algo; o->p[FP_FB] = (uint8_t)clamp((int32_t)(k->fb / 0.6f * 100.0f + 0.5f), 0, 100);
    o->p[FP_BRIGHT] = 50; o->p[FP_LEVEL] = 65;
    for (int n = 0; n < 4; n++) {
        int best = 0;
        for (int r = 1; r < NFR; r++) if (fm_fabsf(FRATIO[r] - k->op[n].ratio) < fm_fabsf(FRATIO[best] - k->op[n].ratio)) best = r;
        o->p[FP_R1 + 4 * n] = (uint8_t)best;
        o->p[FP_L1 + 4 * n] = (uint8_t)clamp((int32_t)(k->op[n].level * 100.0f + 0.5f), 0, 100);
        o->p[FP_D1 + 4 * n] = fm_tctl(k->op[n].d);
        o->p[FP_S1 + 4 * n] = (uint8_t)clamp((int32_t)(k->op[n].s * 100.0f + 0.5f), 0, 100);
        amax = fm_maxf(amax, k->op[n].a);
        rsum += k->op[n].r;
    }
    o->p[FP_ATK] = fm_tctl(amax); o->p[FP_REL] = fm_tctl(rsum / 4.0f);
    o->p[FP_VELO] = 40; o->p[FP_VIB] = 15; o->p[FP_DETUNE] = 30; o->p[FP_SPREAD] = 50; o->p[FP_MODE] = VM_POLY; o->p[FP_GLIDE] = 0;
}

/* ---------------------------------------------------------------- voices */
#define NFV 6                                         /* a lane's FM voices */
#define KT_N 512
static float ktab[KT_N + 1];
typedef struct {
    uint32_t ph[4];
    float env[4], inc, inc_to, fbz;
    uint8_t st[4];                                   /* each operator: 0 attack, 1 decay, 2 sustain, 3 release, 4 off */
    int8_t note;                                     /* -1 free */
    float vel, pan;
    int32_t gate_left;                               /* samples until the note is let go (<0: held) */
    uint32_t age;
} kvoice_t;
static kvoice_t kv[NML][NFV] PLAT_POOL;
static uint32_t kv_clock;
static float k_vib[NML];                              /* each lane's vibrato phase */

static void keys_init(void)
{
    for (int i = 0; i <= KT_N; i++) ktab[i] = fm_sinf(6.2831853f * (float)i / (float)KT_N);
    for (int l = 0; l < NML; l++) for (int i = 0; i < NFV; i++) kv[l][i].note = -1;
}

/* sine of a phase in 32-bit fixed point (a whole turn is 2^32, so it wraps by itself): the table, interpolated */
static inline float ksin(uint32_t ph)
{
    uint32_t i = ph >> 23;                            /* 512 entries */
    float f = (float)(ph & 0x7FFFFFu) * (1.0f / 8388608.0f);
    return ktab[i] + (ktab[i + 1] - ktab[i]) * f;
}
#define KTURN 4294967296.0f                           /* a step (in turns) into phase units */
/* a modulation (any number of turns, + or -) as a phase offset: only its fraction matters, so it never overflows */
static inline uint32_t kturns(float m)
{
    float f = m - (float)(int32_t)m;                  /* -1 < f < 1 (|m| stays far below 2^31) */
    return (uint32_t)(int32_t)(f * 2147483520.0f) * 2u;
}

/* mono and legato: the keys held on each lane, as ANALOG keeps them */
static int8_t fm_stk[NML][VSTK];
static uint8_t fm_nstk[NML], fm_mono[NML];
static void fm_stk_drop(int l, int note)
{
    int j = 0;
    for (int i = 0; i < fm_nstk[l]; i++) if (fm_stk[l][i] != note) fm_stk[l][j++] = fm_stk[l][i];
    fm_nstk[l] = (uint8_t)j;
}

/* a note on a lane's FM voices (the lane's renderer only); max: its voices */
static void fm_on(const fm_patch_t *pt, int l, int note, float vel, int32_t gate, int max)
{
    const uint8_t *c = pt->p;
    kvoice_t *pool = kv[l];
    float to = 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / SR;
    int pick = -1, mode = c[FP_MODE];
    uint32_t oldest = 0;
    if (max > NFV) max = NFV;
    fm_mono[l] = mode != VM_POLY;
    if (mode != VM_POLY && gate < 0) {
        fm_stk_drop(l, note);
        if (fm_nstk[l] == VSTK) fm_stk_drop(l, fm_stk[l][0]);
        fm_stk[l][fm_nstk[l]++] = (int8_t)note;
    }
    if (mode != VM_POLY) {                             /* mono, legato: the sounding voice takes the note */
        for (int i = 0; i < max; i++) {
            kvoice_t *v = &pool[i];
            if (v->note < 0) continue;
            v->inc_to = to;
            if (c[FP_GLIDE] < 2) v->inc = to;
            v->note = (int8_t)note; v->gate_left = gate;
            if (mode == VM_MONO || v->st[0] >= 3) { for (int o = 0; o < 4; o++) v->st[o] = 0; v->vel = vel; }
            return;
        }
    }
    for (int i = 0; i < max; i++) {
        uint32_t age = kv_clock - pool[i].age + (pool[i].st[0] == 3 ? 0x40000000u : 0u);
        if (pool[i].note < 0) { pick = i; break; }
        if (age >= oldest) { oldest = age; pick = i; }
    }
    {
        kvoice_t *v = &pool[pick < 0 ? 0 : pick];
        float det = ((float)((kv_clock * 2654435761u) >> 24) - 128.0f) / 128.0f * 0.006f * (float)c[FP_DETUNE] / 50.0f;
        for (int o = 0; o < 4; o++) { v->st[o] = 0; v->env[o] = v->note < 0 ? 0.0f : v->env[o]; v->ph[o] = 0u; }
        v->note = (int8_t)note;
        v->inc = v->inc_to = to * (1.0f + det);
        v->vel = vel;
        v->fbz = 0.0f;
        v->pan = ((float)((kv_clock * 40503u) >> 8 & 255u) / 255.0f - 0.5f) * (float)c[FP_SPREAD] / 50.0f;
        v->gate_left = gate;
        v->age = ++kv_clock;
    }
}
static void fm_off(int l, int note)
{
    int top = fm_nstk[l] ? fm_stk[l][fm_nstk[l] - 1] : -1;
    fm_stk_drop(l, note);
    if (fm_mono[l] && top == note && fm_nstk[l]) {     /* mono: back to the key still held */
        int back = fm_stk[l][fm_nstk[l] - 1];
        for (int i = 0; i < NFV; i++)
            if (kv[l][i].note == note && kv[l][i].st[0] < 3) { kv[l][i].note = (int8_t)back; kv[l][i].inc_to = 440.0f * fm_exp2f((float)(back - 69) / 12.0f) / SR; kv[l][i].gate_left = -1; }
        return;
    }
    for (int i = 0; i < NFV; i++)
        if (kv[l][i].note == note) for (int o = 0; o < 4; o++) if (kv[l][i].st[o] < 3) kv[l][i].st[o] = 3;
}
static void fm_lane_off(int l)
{
    fm_nstk[l] = 0;
    for (int i = 0; i < NFV; i++) if (kv[l][i].note >= 0) for (int o = 0; o < 4; o++) if (kv[l][i].st[o] < 3) kv[l][i].st[o] = 3;
}
static int fm_voices(int l) { int c = 0; for (int i = 0; i < NFV; i++) c += kv[l][i].note >= 0; return c; }

/* a lane's FM voices into l[], r[] (n samples), on whichever core renders the lane */
static void fm_render(const fm_patch_t *pt, int l, float *ol, float *or_, uint32_t n)
{
    const uint8_t *c = pt->p;
    const int algo = c[FP_ALGO] & 7;
    const uint8_t *mod = K_MOD[algo], car = K_CAR[algo];
    const float bright = fm_exp2f(((float)c[FP_BRIGHT] - 50.0f) / 50.0f * 1.5f), fb = (float)c[FP_FB] / 100.0f * 0.6f;
    const float vib = (float)c[FP_VIB] / 100.0f * 0.006f, lvl = (float)c[FP_LEVEL] / 100.0f * 0.30f;
    const float velo = (float)c[FP_VELO] / 100.0f * 2.0f;
    const float glide = c[FP_GLIDE] < 2 ? 1.0f : 1.0f - fm_expf(-8.0f * 3.0f / SR / (0.004f + (float)c[FP_GLIDE] * (float)c[FP_GLIDE] * 0.00004f));
    const float ta = va_time(c[FP_ATK]) * 0.5f, tr = va_time(c[FP_REL]);
    float ar[4], dc[4], rc[4], su[4], amp[4], ratio[4], cg;
    float vibph = k_vib[l];
    int nc = 0;
    for (int o = 0; o < 4; o++) {
        int is_car = car >> o & 1;
        ar[o] = 1.0f / (fm_maxf(ta, 0.0008f) * SR);
        dc[o] = 1.0f - fm_expf(-3.0f / (va_time(c[FP_D1 + 4 * o]) * SR));
        rc[o] = 1.0f - fm_expf(-3.0f / (tr * SR));
        su[o] = (float)c[FP_S1 + 4 * o] / 100.0f;
        amp[o] = (float)c[FP_L1 + 4 * o] / 100.0f * (is_car ? 1.0f : bright);
        ratio[o] = FRATIO[c[FP_R1 + 4 * o] % NFR];
        nc += is_car;
    }
    cg = nc == 1 ? 0.55f : nc == 2 ? 0.40f : nc == 3 ? 0.33f : 0.28f;
    /* the envelopes, the glide and the vibrato move every 8 samples (0.18 ms), ramped between: the operators every sample */
    for (int v = 0; v < NFV; v++) {
        kvoice_t *k = &kv[l][v];
        uint32_t ph0 = k->ph[0], ph1 = k->ph[1], ph2 = k->ph[2], ph3 = k->ph[3];
        float fbz = k->fbz;
        float e[4] = {k->env[0], k->env[1], k->env[2], k->env[3]};
        float gl = (1.0f - k->pan) * 0.5f * k->vel * lvl * cg, gr = (1.0f + k->pan) * 0.5f * k->vel * lvl * cg;
        float vm = 1.0f + velo * (k->vel - 0.8f);       /* velocity: brighter the harder */
        int32_t gate = k->gate_left;
        float vp = vibph;
        const int m0 = mod[0], m1 = mod[1], m2 = mod[2];
        if (k->note < 0) continue;
        for (uint32_t i0 = 0; i0 < n; i0 += 8) {
            uint32_t i1 = i0 + 8 < n ? i0 + 8 : n, len = i1 - i0;
            float e0, e1, e2, e3, de0, de1, de2, de3, inc, a0, a1, a2, a3;
            uint32_t i0r, i1r, i2r, i3r;
            e0 = e[0]; e1 = e[1]; e2 = e[2]; e3 = e[3];
            if (gate > 0 && (gate -= (int32_t)len) <= 0) { gate = 0; for (int o = 0; o < 4; o++) if (k->st[o] < 3) k->st[o] = 3; }
            for (int o = 0; o < 4; o++) {               /* the envelopes, 8 samples on */
                float x = e[o], fl = (float)len;
                switch (k->st[o]) {
                case 0: x += ar[o] * fl; if (x >= 1.0f) { x = 1.0f; k->st[o] = 1; } break;
                case 1: x += (su[o] - x) * fm_minf(dc[o] * fl, 1.0f); if (fm_fabsf(x - su[o]) < 1e-4f) { x = su[o]; k->st[o] = 2; } break;
                case 2: break;
                case 3: x -= x * fm_minf(rc[o] * fl, 1.0f); if (x < 1e-4f) { x = 0.0f; k->st[o] = 4; } break;
                default: break;
                }
                e[o] = x;
            }
            de0 = (e[0] - e0) / (float)len; de1 = (e[1] - e1) / (float)len; de2 = (e[2] - e2) / (float)len; de3 = (e[3] - e3) / (float)len;
            vp += 5.2f / SR * (float)len;
            if (vp >= 1.0f) vp -= 1.0f;
            k->inc += (k->inc_to - k->inc) * glide;
            inc = k->inc * (1.0f + vib * sin01(vp));
            i0r = (uint32_t)(inc * ratio[0] * KTURN); i1r = (uint32_t)(inc * ratio[1] * KTURN);   /* the steps, in phase units */
            i2r = (uint32_t)(inc * ratio[2] * KTURN); i3r = (uint32_t)(inc * ratio[3] * KTURN);
            a0 = amp[0] * ((car & 1) ? 1.0f : vm); a1 = amp[1] * ((car & 2) ? 1.0f : vm);
            a2 = amp[2] * ((car & 4) ? 1.0f : vm); a3 = amp[3] * ((car & 8) ? 1.0f : vm);
            for (uint32_t i = i0; i < i1; i++) {
                float o3, o2, o1, o0, x = 0.0f;
                ph0 += i0r; ph1 += i1r; ph2 += i2r; ph3 += i3r;
                /* operator 4 (with its feedback), then 3, 2, 1, each modulated as the algorithm says (in phase units) */
                o3 = ksin(ph3 + kturns(fbz * fb)) * e3 * a3;
                fbz = o3;
                o2 = ksin(ph2 + ((m2 & 8) ? kturns(o3) : 0u)) * e2 * a2;
                o1 = ksin(ph1 + (m1 ? kturns(((m1 & 8) ? o3 : 0.0f) + ((m1 & 4) ? o2 : 0.0f)) : 0u)) * e1 * a1;
                o0 = ksin(ph0 + (m0 ? kturns(((m0 & 8) ? o3 : 0.0f) + ((m0 & 4) ? o2 : 0.0f) + ((m0 & 2) ? o1 : 0.0f)) : 0u)) * e0 * a0;
                if (car & 1) x += o0;
                if (car & 2) x += o1;
                if (car & 4) x += o2;
                if (car & 8) x += o3;
                ol[i] += x * gl;
                or_[i] += x * gr;
                e0 += de0; e1 += de1; e2 += de2; e3 += de3;
            }
        }
        k->ph[0] = ph0; k->ph[1] = ph1; k->ph[2] = ph2; k->ph[3] = ph3;
        k->env[0] = e[0]; k->env[1] = e[1]; k->env[2] = e[2]; k->env[3] = e[3]; k->fbz = fbz;
        k->gate_left = gate;
        {
            int alive = 0;
            for (int o = 0; o < 4; o++) alive |= (car >> o & 1) && k->st[o] != 4;
            if (!alive) k->note = -1;
        }
    }
    for (uint32_t i = 0; i < n; i++) { vibph += 5.2f / SR; if (vibph >= 1.0f) vibph -= 1.0f; }
    k_vib[l] = vibph;
}

/* ------------------------------------------------------------------ the arp */
enum { AM_UP, AM_DOWN, AM_UPDOWN, AM_RANDOM, AM_CHORD, AM_OFF, NAM };
static const char *const AM_NAME[NAM] = {"UP", "DOWN", "UP-DN", "RANDOM", "CHORD", "OFF"};
#define NAR 3
static const char *const AR_NAME[NAR] = {"1/4", "1/8", "1/16"};
static const uint8_t AR_STEPS[NAR] = {4, 2, 1};
static struct { uint8_t mode, rate, oct, gate, base; } arp = {AM_UP, 2, 2, 55, 60};   /* base: the lowest note */
static volatile uint32_t arp_held;                   /* keys held on the arp page (bit k: key k), 0: the chord track */
static uint32_t arp_i;                               /* notes played since PLAY */
static uint32_t arp_rng = 0x2468ACE1u;
static int8_t arp_koct;                              /* the keys' octave, for the notes held on the arp */
static int8_t arp_hist_note[32];                     /* the screen's piano roll: the last notes and when */
static uint32_t arp_hist_t[32], arp_hist_w;

static int arp_notes(uint32_t abs_step, int8_t *out)   /* the notes to walk: the keys held, else the chord, over the octaves */
{
    int n = 0, pcs[12], np = 0;
    uint32_t held = arp_held;
    if (held) {
        for (int k = 0; k < NKEYS && np < 12; k++) if (held >> k & 1u) pcs[np++] = 53 + k + 12 * arp_koct;   /* held, as played */
        for (int o = 0; o < arp.oct; o++) for (int i = 0; i < np && n < 24; i++) out[n++] = (int8_t)(pcs[i] + 12 * o);
        return n;
    }
    {
        const chord_t *c = &hx.ch[chord_at(abs_step)];
        int root = (int)((hx.key + c->root) % 12u);
        for (int i = 0; i < 5 && Q_IV[c->q][i] >= 0; i++) pcs[np++] = root + Q_IV[c->q][i];
        for (int o = 0; o < arp.oct; o++)
            for (int i = 0; i < np && n < 24; i++) {
                int m = pcs[i] + 12 * o;
                while (m < arp.base) m += 12;
                while (m >= arp.base + 12 * (o + 1) + 12) m -= 12;
                out[n++] = (int8_t)m;
            }
    }
    for (int i = 1; i < n; i++)                          /* low to high */
        for (int j = i; j > 0 && out[j] < out[j - 1]; j--) { int8_t t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    return n;
}

/* the first core, after clk_block: the arp's notes for this block's steps */
static void chord_block(void);
static void arp_block(void)
{
    chord_block();
    if (arp.mode == AM_OFF || (amutes & M_ARP))
        return;
    for (uint32_t e = 0; e < ev_n; e++) {
        uint32_t abs = ev_abs[e], every = AR_STEPS[arp.rate % NAR];
        int8_t notes[24];
        int nn, k;
        int32_t gate;
        if (abs == 0) arp_i = 0;
        if (abs % every) continue;
        nn = arp_notes(abs, notes);
        if (!nn) continue;
        gate = (int32_t)(step_len(abs) * (float)every * (float)arp.gate / 100.0f) + 1;
        if (arp.mode == AM_CHORD) {
            for (k = 0; k < nn && k < 5; k++) {
                lev_add(ev_at[e], LN_ARP, 1, notes[k], 0.85f, gate);
            }
        } else {
            int idx, i = (int)arp_i;
            if (arp.mode == AM_UP) idx = i % nn;
            else if (arp.mode == AM_DOWN) idx = nn - 1 - i % nn;
            else if (arp.mode == AM_UPDOWN) { int per = nn > 1 ? 2 * nn - 2 : 1, q = i % per; idx = q < nn ? q : per - q; }
            else { arp_rng ^= arp_rng << 13; arp_rng ^= arp_rng >> 17; arp_rng ^= arp_rng << 5; idx = (int)(arp_rng % (uint32_t)nn); }
            lev_add(ev_at[e], LN_ARP, 1, notes[idx], (arp_i & 3u) == 0 ? 0.9f : 0.78f, gate);
            arp_hist_note[arp_hist_w % 32u] = notes[idx];
            arp_hist_t[arp_hist_w % 32u] = abs;
            arp_hist_w++;
            act_n[4]++;
        }
        arp_i++;
    }
}

/* ------------------------------------------------------- the CHORD lane */
/* its rhythm: 'x' a stab; HOLD and HALVES also stab when the chord changes. gate: % of the time to the next stab */
#define NCPAT 7
static const struct { const char *name, *s, *tag; uint8_t on_change, gate; } CPAT[NCPAT] = {
    {"HOLD", "x...............", "HOLD", 1, 96}, {"HALVES", "x.......x.......", "HALF", 1, 92},
    {"QUARTERS", "x...x...x...x...", "4THS", 0, 50}, {"OFFBEATS", "..x...x...x...x.", "OFFBT", 0, 45},
    {"SYNCOPATED", "x..x..x...x..x..", "SYNC", 0, 40}, {"PUSHES", "x.....x.x.....x.", "PUSH", 0, 55},
    {"OFF", "................", "OFF", 0, 0}};
static uint8_t cpat = 3;                             /* the CHORD lane's rhythm (OFFBEATS) */

/* the chord at a step, voiced for comping: its notes from G3 up, each the nearest to the middle (B3..A#4) */
static int chord_voice(uint32_t abs_step, int8_t *out)
{
    const chord_t *c = &hx.ch[chord_at(abs_step)];
    int n = 0, root = (int)((hx.key + c->root) % 12u);
    int nt = 0;
    while (nt < 5 && Q_IV[c->q][nt] >= 0) nt++;
    for (int i = 0; i < nt; i++) {
        int m;
        if (nt == 5 && Q_IV[c->q][i] == 7) continue;              /* four notes at most (CPU): a 5-note chord drops its fifth */
        m = 59 + ((root + Q_IV[c->q][i] - 59) % 12 + 12) % 12;  /* 59..70 */
        out[n++] = (int8_t)m;
    }
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && out[j] < out[j - 1]; j--) { int8_t t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    return n;
}

/* the first core, with the arp: the CHORD lane's stabs for this block's steps */
static void chord_block(void)
{
    const char *r = CPAT[cpat % NCPAT].s;
    if (cpat == NCPAT - 1 || (amutes & M_CHD)) return;
    for (uint32_t e = 0; e < ev_n; e++) {
        uint32_t abs = ev_abs[e], k = abs % NSTEP, next = 1;
        int hit = r[k] == 'x' || (CPAT[cpat].on_change && abs > 0 && chord_at(abs) != chord_at(abs - 1));
        int8_t notes[5];
        int nn;
        int32_t gate;
        if (!hit) continue;
        while (next < NSTEP && r[(k + next) % NSTEP] != 'x' &&
               !(CPAT[cpat].on_change && chord_at(abs + next) != chord_at(abs + next - 1))) next++;
        gate = (int32_t)(step_len(abs) * (float)next * (float)CPAT[cpat].gate / 100.0f) + 1;
        nn = chord_voice(abs, notes);
        for (int i = 0; i < nn; i++) lev_add(ev_at[e], LN_CHORD, 1, notes[i], (k & 3) == 0 ? 0.8f : 0.68f, gate);
        act_n[5]++;
    }
}
