/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: the keys and the arp.
 * KEYS: four sine operators (the DX family's sound), six voices, eight algorithms, eight sounds made for dreamwave:
 *       electric pianos, bells, mallets, plucks. Rendered on the second core with the drums: a voice at a time across
 *       the piece (its state in registers). Macro controls shape the sound: BRIGHT (the modulation), DECAY, RELEASE,
 *       DETUNE, VIBRATO, ATTACK, SPREAD, LEVEL.
 * ARP:  plays the chord track's notes (or the keys held on its page): UP, DOWN, UP-DOWN, RANDOM, CHORD; 1/4, 1/8,
 *       1/16; 1-3 octaves; a gate. Worked out on the first core before the second gets its job.
 * Two lanes share the engine, each with its own sound, controls and output: ARP (layer 0) and CHORD (layer 1, the
 * chord track's stabs and comping, in a rhythm). Included by app.c. */

/* ------------------------------------------------------------- the sounds */
typedef struct { float ratio, level, a, d, s, r; } kop_t;   /* level: a carrier's loudness or a modulator's depth (cycles) */
typedef struct { const char *name; uint8_t algo; float fb; kop_t op[4]; } kpatch_t;
/* the algorithms: which operators modulate each one (a bit a source; 4 > 3 > 2 > 1 is "1"), and which are heard */
static const uint8_t K_MOD[8][4] = {{2, 4, 8, 0}, {2, 12, 0, 0}, {6, 0, 8, 0}, {2, 0, 8, 0}, {8, 8, 8, 0}, {0, 4, 8, 0},
                                    {14, 0, 0, 0}, {0, 0, 0, 0}};
static const uint8_t K_CAR[8] = {1, 1, 1, 5, 7, 3, 1, 15};
#define NKP 8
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
};

enum { KY_BRIGHT, KY_DECAY, KY_REL, KY_DETUNE, KY_VIB, KY_ATK, KY_SPREAD, KY_LEVEL, NKY };
static const char *const KY_NAME[NKY] = {"BRIGHT", "DECAY", "TAIL", "DETUNE", "VIB", "ATTACK", "SPREAD", "LEVEL"};
static uint8_t ky[NKY] = {50, 50, 50, 30, 15, 0, 50, 65};     /* the ARP's controls */
static uint8_t key_patch;                            /* the ARP's sound (KP) */
static uint8_t kyc[NKY] = {45, 55, 50, 30, 10, 0, 60, 55};    /* the CHORD lane's */
static uint8_t chord_patch;                          /* the CHORD lane's sound */

/* ---------------------------------------------------------------- voices */
#define NKV 10
#define KT_N 512
static float ktab[KT_N + 1];
typedef struct {
    uint32_t ph[4];
    float env[4], inc, fbz;
    uint8_t st[4];                                   /* each operator: 0 attack, 1 decay, 2 sustain, 3 release, 4 off */
    int8_t note;                                     /* -1 free */
    uint8_t lane;                                    /* 0 the ARP's, 1 the CHORD lane's */
    float vel, pan;
    int32_t gate_left;                               /* samples until the note is let go (<0: held) */
    uint32_t age;
} kvoice_t;
static kvoice_t kv[NKV];
static uint32_t kv_clock;
static float k_vib;                                   /* the vibrato's phase */

static void keys_init(void)
{
    for (int i = 0; i <= KT_N; i++) ktab[i] = fm_sinf(6.2831853f * (float)i / (float)KT_N);
    for (int i = 0; i < NKV; i++) kv[i].note = -1;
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

static void key_on(int note, float vel, int32_t gate, int lane)   /* the second core only */
{
    const uint8_t *c = lane ? kyc : ky;
    int pick = -1;
    uint32_t oldest = 0;
    for (int i = 0; i < NKV; i++) {
        uint32_t age = kv_clock - kv[i].age + (kv[i].st[0] == 3 ? 0x40000000u : 0u);
        if (kv[i].note < 0) { pick = i; break; }
        if (age >= oldest) { oldest = age; pick = i; }
    }
    {
        kvoice_t *v = &kv[pick];
        float det = ((float)((kv_clock * 2654435761u) >> 24) - 128.0f) / 128.0f * 0.006f * (float)c[KY_DETUNE] / 50.0f;
        for (int o = 0; o < 4; o++) { v->st[o] = 0; v->env[o] = v->note < 0 ? 0.0f : v->env[o]; v->ph[o] = 0u; }
        v->note = (int8_t)note;
        v->inc = 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / SR * (1.0f + det);
        v->vel = vel;
        v->fbz = 0.0f;
        v->pan = ((float)((kv_clock * 40503u) >> 8 & 255u) / 255.0f - 0.5f) * (float)c[KY_SPREAD] / 50.0f;
        v->lane = (uint8_t)lane;
        v->gate_left = gate;
        v->age = ++kv_clock;
    }
    if (lane) act_n[5]++;
}

static void key_off(int note, int lane)
{
    for (int i = 0; i < NKV; i++)
        if (kv[i].note == note && kv[i].lane == lane)
            for (int o = 0; o < 4; o++) if (kv[i].st[o] < 3) kv[i].st[o] = 3;
}

/* a lane's sound, worked out once a block */
typedef struct {
    const kpatch_t *p;
    const uint8_t *mod;
    uint8_t car;
    float ar[4], dc[4], rc[4], su[4], amp[4], ratio[4], cg, vib, lvl;
} kset_t;
static void kset_make(kset_t *k, int patch, const uint8_t *c)
{
    const kpatch_t *p = &KP[patch % NKP];
    const float bright = fm_exp2f(((float)c[KY_BRIGHT] - 50.0f) / 50.0f * 1.5f);
    const float dmul = fm_exp2f(((float)c[KY_DECAY] - 50.0f) / 50.0f * 2.0f), rmul = fm_exp2f(((float)c[KY_REL] - 50.0f) / 50.0f * 2.0f);
    const float amin = (float)c[KY_ATK] / 100.0f * (float)c[KY_ATK] / 100.0f * 1.5f;
    int nc = 0;
    k->p = p;
    k->mod = K_MOD[p->algo & 7];
    k->car = K_CAR[p->algo & 7];
    k->vib = (float)c[KY_VIB] / 100.0f * 0.006f;
    k->lvl = (float)c[KY_LEVEL] / 100.0f * 0.30f;
    for (int o = 0; o < 4; o++) {
        int is_car = k->car >> o & 1;
        k->ar[o] = 1.0f / (fm_maxf(p->op[o].a, amin) * SR);
        k->dc[o] = 1.0f - fm_expf(-3.0f / (p->op[o].d * dmul * SR));
        k->rc[o] = 1.0f - fm_expf(-3.0f / (p->op[o].r * rmul * SR));
        k->su[o] = p->op[o].s;
        k->amp[o] = is_car ? p->op[o].level : p->op[o].level * bright;
        k->ratio[o] = p->op[o].ratio;
        nc += is_car;
    }
    k->cg = nc == 1 ? 0.55f : nc == 2 ? 0.40f : nc == 3 ? 0.33f : 0.28f;
}

/* the keys (n samples): the ARP's into ol, or_, the CHORD lane's into cl, cr; the second core */
static void keys_render(float *ol, float *or_, float *cl, float *cr, uint32_t n)
{
    static kset_t ks[2];
    float vibph = k_vib;
    kset_make(&ks[0], key_patch, ky);
    kset_make(&ks[1], chord_patch, kyc);
    /* the envelopes and the vibrato move every 8 samples (0.18 ms), ramped between: the operators run every sample */
    for (int v = 0; v < NKV; v++) {
        kvoice_t *k = &kv[v];
        const kset_t *S = &ks[k->lane & 1];
        const kpatch_t *p = S->p;
        const uint8_t *mod = S->mod, car = S->car;
        const float *ar = S->ar, *dc = S->dc, *rc = S->rc, *su = S->su, *amp = S->amp, *ratio = S->ratio;
        const float cg = S->cg, vib = S->vib, lvl = S->lvl;
        float *xl = k->lane ? cl : ol, *xr = k->lane ? cr : or_;
        uint32_t ph0 = k->ph[0], ph1 = k->ph[1], ph2 = k->ph[2], ph3 = k->ph[3];
        float fbz = k->fbz;
        float e[4] = {k->env[0], k->env[1], k->env[2], k->env[3]};
        float gl = (1.0f - k->pan) * 0.5f * k->vel * lvl * cg, gr = (1.0f + k->pan) * 0.5f * k->vel * lvl * cg;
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
                case 1: x += (su[o] - x) * fm_minf(dc[o] * fl, 1.0f); if (x - su[o] < 1e-4f) { x = su[o]; k->st[o] = 2; } break;
                case 2: break;
                case 3: x -= x * fm_minf(rc[o] * fl, 1.0f); if (x < 1e-4f) { x = 0.0f; k->st[o] = 4; } break;
                default: break;
                }
                e[o] = x;
            }
            de0 = (e[0] - e0) / (float)len; de1 = (e[1] - e1) / (float)len; de2 = (e[2] - e2) / (float)len; de3 = (e[3] - e3) / (float)len;
            vp += 5.2f / SR * (float)len;
            if (vp >= 1.0f) vp -= 1.0f;
            inc = k->inc * (1.0f + vib * sin01(vp));
            i0r = (uint32_t)(inc * ratio[0] * KTURN); i1r = (uint32_t)(inc * ratio[1] * KTURN);   /* the steps, in phase units */
            i2r = (uint32_t)(inc * ratio[2] * KTURN); i3r = (uint32_t)(inc * ratio[3] * KTURN);
            a0 = amp[0]; a1 = amp[1]; a2 = amp[2]; a3 = amp[3];
            for (uint32_t i = i0; i < i1; i++) {
                float o3, o2, o1, o0, x = 0.0f;
                ph0 += i0r; ph1 += i1r; ph2 += i2r; ph3 += i3r;
                /* operator 4 (with its feedback), then 3, 2, 1, each modulated as the algorithm says (in phase units) */
                o3 = ksin(ph3 + kturns(fbz * p->fb)) * e3 * a3;
                fbz = o3;
                o2 = ksin(ph2 + ((m2 & 8) ? kturns(o3) : 0u)) * e2 * a2;
                o1 = ksin(ph1 + (m1 ? kturns(((m1 & 8) ? o3 : 0.0f) + ((m1 & 4) ? o2 : 0.0f)) : 0u)) * e1 * a1;
                o0 = ksin(ph0 + (m0 ? kturns(((m0 & 8) ? o3 : 0.0f) + ((m0 & 4) ? o2 : 0.0f) + ((m0 & 2) ? o1 : 0.0f)) : 0u)) * e0 * a0;
                if (car & 1) x += o0;
                if (car & 2) x += o1;
                if (car & 4) x += o2;
                if (car & 8) x += o3;
                xl[i] += x * gl;
                xr[i] += x * gr;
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
    k_vib = vibph;
}

static int keys_voices(void)
{
    int c = 0;
    for (int i = 0; i < NKV; i++) c += kv[i].note >= 0;
    return c;
}

/* ------------------------------------------------- the main loop's notes */
#define NKQ 32
static volatile struct { uint8_t on, note, lane; } kq[NKQ];
static volatile uint8_t kq_w, kq_r;
static void keys_key(int note, int on, int lane)    /* main loop: a key on a lane's sound (no clock: held until let go) */
{
    uint8_t w = kq_w, nx = (uint8_t)((w + 1u) % NKQ);
    if (nx == kq_r) return;
    kq[w].on = (uint8_t)on;
    kq[w].lane = (uint8_t)lane;
    kq[w].note = (uint8_t)note;
    kq_w = nx;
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
/* what the second core plays this block: notes at sample offsets, with their gates */
#define MAX_KEV 24
static uint16_t kev_at[MAX_KEV];
static int8_t kev_note[MAX_KEV];
static uint8_t kev_lane[MAX_KEV];
static float kev_vel[MAX_KEV];
static int32_t kev_gate[MAX_KEV];
static uint8_t kev_n;
static int8_t arp_hist_note[32];                     /* the screen's piano roll: the last notes and when */
static uint32_t arp_hist_t[32], arp_hist_w;

static int arp_notes(uint32_t abs_step, int8_t *out)   /* the notes to walk: the keys held, else the chord, over the octaves */
{
    int n = 0, pcs[12], np = 0;
    uint32_t held = arp_held;
    if (held) {
        for (int k = 0; k < NKEYS && np < 12; k++) if (held >> k & 1u) pcs[np++] = 53 + k;   /* held notes, as played */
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
    kev_n = 0;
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
            for (k = 0; k < nn && k < 5 && kev_n < MAX_KEV; k++) {
                kev_at[kev_n] = ev_at[e]; kev_note[kev_n] = notes[k]; kev_gate[kev_n] = gate; kev_lane[kev_n] = 0; kev_vel[kev_n] = 0.85f; kev_n++;
            }
        } else {
            int idx, i = (int)arp_i;
            if (arp.mode == AM_UP) idx = i % nn;
            else if (arp.mode == AM_DOWN) idx = nn - 1 - i % nn;
            else if (arp.mode == AM_UPDOWN) { int per = nn > 1 ? 2 * nn - 2 : 1, q = i % per; idx = q < nn ? q : per - q; }
            else { arp_rng ^= arp_rng << 13; arp_rng ^= arp_rng >> 17; arp_rng ^= arp_rng << 5; idx = (int)(arp_rng % (uint32_t)nn); }
            if (kev_n < MAX_KEV) { kev_at[kev_n] = ev_at[e]; kev_note[kev_n] = notes[idx]; kev_gate[kev_n] = gate; kev_lane[kev_n] = 0; kev_vel[kev_n] = 0.85f; kev_n++; }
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
        for (int i = 0; i < nn && kev_n < MAX_KEV; i++) {
            kev_at[kev_n] = ev_at[e]; kev_note[kev_n] = notes[i]; kev_gate[kev_n] = gate;
            kev_lane[kev_n] = 1; kev_vel[kev_n] = (k & 3) == 0 ? 0.8f : 0.68f;
            kev_n++;
        }
    }
}
