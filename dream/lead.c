/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: the LEAD, a monophonic analog-style synth for the melody on top.
 * One voice: a main oscillator (saw, pulse with PWM, triangle), a second saw (detuned, an octave up, or hard-synced to
 * the first and swept by the filter's envelope), breath noise, a resonant low-pass with its own envelope, glide when
 * played legato, and a vibrato that fades in after the note starts. Six sounds: NEON SAW, PWM SQUARE, SOFT WHISTLE,
 * SYNC LEAD, VOX SAX, OCT PLUCK; eight controls: TONE, RESO, ENV, GLIDE, VIB, DETUNE, ATTACK, LEVEL.
 * It plays two ways:
 *   LIVE: the keyboard (on HOME), last note wins, legato glides;
 *   AUTO: the scene's hook, four bars of scale degrees written by DREAM; on the beats a note that is not in the chord
 *         playing moves to the nearest one that is, so a hook still fits after the chords, the key or a chord key change.
 *         When you play, the hook steps aside, and it comes back a bar after you stop.
 * The render runs on the first core (it is one voice, cheap). Included by app.c. */

/* ------------------------------------------------------------- the sounds */
typedef struct {
    const char *name;
    float saw, sqr, tri, o2, ratio2, det2, sync, noise;    /* the mix; osc 2's ratio and detune (x DETUNE); sync depth */
    float pw, pwm;                                         /* the pulse's width, its sweep */
    float cut, res, env, fdec;                             /* the filter: Hz, 0..1, octaves, seconds */
    float a, d, s, r;                                      /* the amp: seconds, sustain level */
    float vib, vdel, drive;                                /* vibrato (semitones) and its delay; drive */
} lpatch_t;
#define NLP 6
static const lpatch_t LP[NLP] = {
    /* name          saw   sqr   tri   o2    ratio det    sync  noise  pw    pwm   cut    res   env  fdec  a      d     s     r     vib   vdel  drive */
    {"NEON SAW",     1.0f, 0.0f, 0.0f, 0.9f, 1.0f, .010f, 0.0f, 0.0f, .50f, 0.0f, 2200, .25f, 1.6f, .45f, .006f, .60f, .75f, .28f, .20f, .35f, 1.4f},
    {"PWM SQUARE",   0.0f, 1.0f, 0.0f, 0.0f, 1.0f, .000f, 0.0f, 0.0f, .50f, .36f, 2800, .20f, 1.2f, .35f, .010f, .50f, .80f, .22f, .16f, .30f, 1.2f},
    {"SOFT WHISTLE", 0.0f, 0.0f, 1.0f, 0.0f, 2.0f, .000f, 0.0f, .07f, .50f, 0.0f, 5200, .00f, 0.0f, .30f, .060f, .30f, .90f, .30f, .24f, .20f, 1.0f},
    {"SYNC LEAD",    0.3f, 0.0f, 0.0f, 1.0f, 1.0f, .000f, 1.0f, 0.0f, .50f, 0.0f, 3800, .30f, 1.0f, .50f, .003f, .40f, .80f, .16f, .13f, .40f, 1.8f},
    {"VOX SAX",      0.0f, 1.0f, 0.0f, 0.3f, 1.0f, .004f, 0.0f, .14f, .30f, .08f, 1400, .45f, 0.9f, .25f, .040f, .40f, .85f, .18f, .30f, .25f, 2.2f},
    {"OCT PLUCK",    1.0f, 0.0f, 0.0f, 0.6f, 2.0f, .003f, 0.0f, 0.0f, .50f, 0.0f, 700,  .30f, 3.6f, .22f, .001f, .35f, .00f, .25f, .00f, .30f, 1.3f},
};

enum { LD_TONE, LD_RES, LD_ENV, LD_GLIDE, LD_VIB, LD_DETUNE, LD_ATK, LD_LEVEL, NLD };
static const char *const LD_NAME[NLD] = {"TONE", "RESO", "ENV", "GLIDE", "VIB", "DETUNE", "ATTACK", "LEVEL"};
static uint8_t ld[NLD] = {50, 50, 50, 30, 50, 50, 50, 60};
static uint8_t lead_patch;

/* ---------------------------------------------------------- the hook (AUTO) */
#define LM_N 64                                  /* four bars of sixteenths */
#define LM_REST (-128)                           /* nothing (the last note let go) */
#define LM_TIE (-127)                            /* the note before goes on */
static int8_t lm[LM_N];                          /* the live scene's hook: scale degrees from the key's tonic */
static const uint8_t MAJ[7] = {0, 2, 4, 5, 7, 9, 11};
#define MAJ_BITS 0xAB5u                          /* the same, a bit per semitone */
#define LEAD_KEY0 65                             /* the keyboard's first key (F) as the lead plays it: F4 */

static int deg_semi(int d)                       /* a scale degree (any octave) in semitones above the tonic */
{
    int o = d >= 0 ? d / 7 : -((6 - d) / 7);
    return 12 * o + MAJ[d - 7 * o];
}
static int lead_tonic(void) { return 60 + (int)hx.key + (hx.key < 6 ? 12 : 0); }   /* F#4 .. F5 */

/* the chord playing as a set of pitch classes above the key's tonic (bit per semitone) */
static uint16_t chord_pcs(int slot)
{
    const chord_t *c = &hx.ch[slot];
    uint16_t m = 0;
    for (int j = 0; j < 5 && Q_IV[c->q][j] >= 0; j++) m |= (uint16_t)(1u << ((c->root + Q_IV[c->q][j]) % 12));
    return m;
}
static int deg_in(int d, uint16_t pcs) { return pcs >> (((deg_semi(d) % 12) + 12) % 12) & 1u; }

/* a degree on a beat that is not in the chord: the nearest degree that is (up first, then down) */
static int deg_fit(int d, uint16_t pcs)
{
    static const int8_t TRY[4] = {1, -1, 2, -2};
    if (deg_in(d, pcs)) return d;
    for (int i = 0; i < 4; i++) if (deg_in(d + TRY[i], pcs)) return d + TRY[i];
    return d;
}

/* ------------------------------------------------------------------ the voice */
static struct {
    float ph1, ph2, inc, inc_to, env, fenv, s1, s2, vib_ph, vib_amt, pwm_ph, g, bre;
    int8_t note;                                 /* -1 silent */
    uint8_t stage;                               /* 0 attack, 1 decay/sustain, 2 release */
    uint8_t auto_on;                             /* the note is the hook's */
    int32_t gate_left;                           /* samples until the hook's note is let go (<0: held) */
    uint32_t nrng;
} lv = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0.1f, 0, -1, 2, 0, -1, 22222u};
static float scope_lead[120];
static uint32_t scope_li;

/* the keyboard's notes (main loop -> render), and what is held */
#define NLQ 16
static volatile struct { uint8_t on, note; } lq[NLQ];
static volatile uint8_t lq_w, lq_r;
static int8_t lheld[8];
static int lheld_n;
static uint32_t live_quiet = 999;                /* steps since the keyboard last played (the hook waits a bar) */

static void lead_key(int note, int on)           /* main loop */
{
    uint8_t w = lq_w, nx = (uint8_t)((w + 1u) % NLQ);
    if (nx == lq_r) return;
    lq[w].on = (uint8_t)on; lq[w].note = (uint8_t)note;
    lq_w = nx;
}

static void lead_on(int note, int32_t gate, int is_auto)
{
    const lpatch_t *p = &LP[lead_patch];
    int legato = lv.note >= 0 && lv.stage < 2;
    float to = 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / SR;
    lv.inc_to = to;
    if (!legato || ld[LD_GLIDE] < 2) lv.inc = to;
    if (!legato) {
        lv.stage = 0;
        lv.fenv = 1.0f;
        lv.vib_amt = 0.0f;
        if (lv.note < 0) { lv.env = 0.0f; lv.ph1 = 0.0f; lv.ph2 = 0.37f; }
    } else if (p->s < 0.05f) {                   /* a pluck: legato still plucks */
        lv.stage = 0; lv.fenv = 1.0f;
    }
    lv.note = (int8_t)note;
    lv.gate_left = gate;
    lv.auto_on = (uint8_t)is_auto;
    act_n[3]++;
}
static void lead_off(void) { if (lv.note >= 0) lv.stage = 2; }

static inline float lblep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static void lead_engine(float *ol, float *or_, uint32_t n)
{
    const lpatch_t *p = &LP[lead_patch];
    const float tone = fm_exp2f(((float)ld[LD_TONE] - 50.0f) / 25.0f);        /* x0.25 .. x4 */
    const float res = fm_clampf(p->res + ((float)ld[LD_RES] - 50.0f) / 100.0f, 0.0f, 0.95f) * 1.9f;
    const float env_oct = p->env * (float)ld[LD_ENV] / 50.0f;
    const float atk = 1.0f / (fm_maxf(p->a * fm_exp2f(((float)ld[LD_ATK] - 50.0f) / 12.0f), 0.0008f) * SR);
    const float dec = 1.0f - fm_expf(-1.0f / (p->d * SR / 4.0f)), rel = 1.0f - fm_expf(-1.0f / (p->r * SR / 5.0f));
    const float fdec = 1.0f - fm_expf(-1.0f / (p->fdec * SR / 4.0f));
    const float glide = 1.0f - fm_expf(-1.0f / ((0.004f + 0.4f * (float)ld[LD_GLIDE] * (float)ld[LD_GLIDE] / 10000.0f) * SR / 3.0f));
    const float vib = p->vib * (float)ld[LD_VIB] / 50.0f, vdel = 1.0f / (fm_maxf(p->vdel, 0.01f) * SR);
    const float det = 1.0f + p->det2 * (float)ld[LD_DETUNE] / 50.0f;
    const float lvl = (float)ld[LD_LEVEL] / 100.0f * 0.40f, dnorm = 1.0f / fm_sqrtf(p->drive);
    float vmul = 1.0f;
    if (lv.note < 0) return;
    for (uint32_t i = 0; i < n; i++) {
        float x, inc1, inc2, s2;
        if (lv.gate_left > 0 && --lv.gate_left == 0) lead_off();
        switch (lv.stage) {
        case 0: lv.env += atk; if (lv.env >= 1.0f) { lv.env = 1.0f; lv.stage = 1; } break;
        case 1: lv.env += (p->s - lv.env) * dec; if (p->s < 0.001f && lv.env < 0.0003f) { lv.note = -1; lv.env = 0.0f; lv.s1 = lv.s2 = 0.0f; return; } break;
        default: lv.env -= lv.env * rel; if (lv.env < 0.0003f) { lv.note = -1; lv.env = 0.0f; lv.s1 = lv.s2 = 0.0f; return; }
        }
        if ((i & 15u) == 0u) {                    /* every 16 samples: the vibrato, the glide, the cutoff */
            float f;
            lv.vib_ph += 16.0f * 5.6f / SR;
            if (lv.vib_ph >= 1.0f) lv.vib_ph -= 1.0f;
            lv.vib_amt = fm_minf(lv.vib_amt + 16.0f * vdel, 1.0f);
            vmul = fm_exp2f(vib * lv.vib_amt * fm_sinf(6.2831853f * lv.vib_ph) / 12.0f);
            lv.inc += (lv.inc_to - lv.inc) * (1.0f - fm_powf(1.0f - glide, 16.0f));
            f = fm_clampf(p->cut * tone * fm_exp2f(env_oct * lv.fenv), 40.0f, 16000.0f);
            lv.g = fm_tanf(3.14159265f * f / SR);
            lv.pwm_ph += 16.0f * 0.7f / SR;
            if (lv.pwm_ph >= 1.0f) lv.pwm_ph -= 1.0f;
            if (lv.fenv > 1e-5f) lv.fenv -= lv.fenv * (1.0f - fm_powf(1.0f - fdec, 16.0f)); else lv.fenv = 0.0f;
        }
        inc1 = lv.inc * vmul;
        inc2 = p->sync > 0.0f ? inc1 * (1.0f + p->sync * (0.8f + 2.6f * lv.fenv) * det) : inc1 * p->ratio2 * det;
        lv.ph1 += inc1;
        if (lv.ph1 >= 1.0f) { lv.ph1 -= 1.0f; if (p->sync > 0.0f) lv.ph2 = lv.ph1 * inc2 / inc1; }
        lv.ph2 += inc2;
        if (lv.ph2 >= 1.0f) lv.ph2 -= 1.0f;
        x = 0.0f;
        if (p->saw > 0.0f) x += p->saw * (2.0f * lv.ph1 - 1.0f - lblep(lv.ph1, inc1));
        if (p->sqr > 0.0f) {
            float pw = p->pw + p->pwm * (lv.pwm_ph < 0.5f ? 4.0f * lv.pwm_ph - 1.0f : 3.0f - 4.0f * lv.pwm_ph), t2 = lv.ph1 - pw;
            if (t2 < 0.0f) t2 += 1.0f;
            x += p->sqr * 0.8f * ((lv.ph1 < pw ? 1.0f : -1.0f) + lblep(lv.ph1, inc1) - lblep(t2, inc1));
        }
        if (p->tri > 0.0f) x += p->tri * (lv.ph1 < 0.5f ? 4.0f * lv.ph1 - 1.0f : 3.0f - 4.0f * lv.ph1);
        s2 = 2.0f * lv.ph2 - 1.0f;
        if (p->sync <= 0.0f) s2 -= lblep(lv.ph2, inc2);
        x += p->o2 * s2;
        if (p->noise > 0.0f) {                     /* breath: noise, stronger as the note starts */
            lv.nrng = lv.nrng * 1664525u + 1013904223u;
            x += p->noise * ((float)(int32_t)lv.nrng * (1.0f / 2147483648.0f)) * (0.5f + 1.5f * lv.fenv);
        }
        x = svf(x * 0.45f, lv.g, 2.0f - res, &lv.s1, &lv.s2, 0);
        x = soft(x * p->drive) * dnorm * lv.env * lvl;
        ol[i] += x;
        or_[i] += x;
        if ((i & 7u) == 0u && scope_li < 120u) scope_lead[scope_li++] = x / (lvl + 1e-6f);
    }
    if (fm_fabsf(lv.s1) + fm_fabsf(lv.s2) < 1e-12f) lv.s1 = lv.s2 = 0.0f;   /* (never a denormal: those are slow) */
}

/* the render: a step: the hook's note (if the keyboard has been quiet a bar) */
static void lead_step(uint32_t abs_step)
{
    uint32_t k = abs_step % LM_N, len = 1;
    int8_t v = lm[k];
    if (live_quiet < 1000u) live_quiet++;
    if ((amutes & M_LED) || lheld_n > 0 || live_quiet <= NSTEP) return;
    if (v == LM_TIE) return;
    if (v == LM_REST) { if (lv.auto_on) lead_off(); return; }
    while (len < 16u && lm[(k + len) % LM_N] == LM_TIE) len++;
    {
        int d = v;
        if ((k & 3u) == 0u) d = deg_fit(d, chord_pcs(chord_at(abs_step)));   /* on a beat: in the chord */
        lead_on(lead_tonic() + deg_semi(d), (int32_t)((float)len * step_len(abs_step) * 0.86f), 1);
        scope_li = 0;
    }
}

/* the render: the keyboard's notes, the hook's steps, the voice */
static void lead_block(float *ol, float *or_, uint32_t n)
{
    uint32_t i = 0;
    while (lq_r != lq_w) {
        uint8_t r = lq_r;
        int note = lq[r].note;
        if (lq[r].on) {
            if (lheld_n < 8) lheld[lheld_n++] = (int8_t)note;
            lead_on(note, -1, 0);
            scope_li = 0;
        } else {
            int j, m = 0;
            for (j = 0; j < lheld_n; j++) if (lheld[j] != note) lheld[m++] = lheld[j];
            lheld_n = m;
            if (lheld_n > 0) { if (lv.note != lheld[lheld_n - 1]) lead_on(lheld[lheld_n - 1], -1, 0); }   /* back to the one still held */
            else if (!lv.auto_on) lead_off();
        }
        live_quiet = 0;
        lq_r = (uint8_t)((r + 1u) % NLQ);
    }
    {
        static uint8_t was_run, was_muted;
        uint8_t m = (uint8_t)((amutes & M_LED) != 0);
        if ((was_run && !clk.run && lv.auto_on) || (m && !was_muted && lv.auto_on)) lead_off();   /* stopped or muted: the hook lets go */
        was_run = clk.run; was_muted = m;
    }
    for (uint32_t e = 0; e <= ev_n; e++) {
        uint32_t at = e < ev_n ? ev_at[e] : n;
        if (at > i) { lead_engine(ol + i, or_ + i, at - i); i = at; }
        if (e < ev_n) lead_step(ev_abs[e]);
    }
}

/* ---------------------------------------------------------- writing a hook */
/* rhythms, a bar each: x a note, - it goes on, . nothing */
static const char *const LR_CALL[] = {"x.x.x-..x.x.x-..", "x--.x.x.x--.....", "x.xx-.x.x-x-....", "..x.x.x.x---....",
                                      "x-x-x-..x-x-x---", "x..x..x.x.x-....", "x.x-x.x-x-x-....", "x--x--x-x-......"};
static const char *const LR_ANSWER[] = {"x-x.x---........", "x.x.x.x.x-------", "..x.x.x-x---....", "x---x---x-------",
                                        "x.x.x---x.x-....", "..x-x-x-x-------"};
static const char *const LR_CADENCE[] = {"x.x.x.x.x-------", "x-x-x-x-x-------", "x---x.x.x-------", "..x.x.x-x-------"};
#define NCALL (sizeof LR_CALL / sizeof LR_CALL[0])
#define NANSWER (sizeof LR_ANSWER / sizeof LR_ANSWER[0])
#define NCADENCE (sizeof LR_CADENCE / sizeof LR_CADENCE[0])

static uint32_t lw_rng = 0x2545F491u;
static uint32_t lw_rand(uint32_t n) { lw_rng ^= lw_rng << 13; lw_rng ^= lw_rng >> 17; lw_rng ^= lw_rng << 5; return n ? lw_rng % n : 0u; }

/* a bar of notes on a rhythm: from a start degree, moving by steps toward a target, the beats in the chord */
static int lw_bar(int8_t *m, const char *r, int start, int target, uint16_t pcs, int last_fit)
{
    int d = start, first = 1, last_k = -1;
    for (int k = 0; k < NSTEP; k++) {
        if (r[k] == '-') { m[k] = LM_TIE; continue; }
        if (r[k] != 'x') { m[k] = LM_REST; continue; }
        if (!first) {
            int dir = target > d ? 1 : target < d ? -1 : (lw_rand(2) ? 1 : -1);
            uint32_t roll = lw_rand(10);
            d += roll < 5 ? dir : roll < 7 ? 2 * dir : roll < 8 ? 0 : -dir;
        }
        if (d < -3) d = -1;
        if (d > 9) d = 7;
        if ((k & 3) == 0) d = deg_fit(d, pcs);
        m[k] = (int8_t)d;
        first = 0;
        last_k = k;
    }
    if (last_fit && last_k >= 0) { d = deg_fit(d, pcs); m[last_k] = (int8_t)d; }
    return d;
}

/* the first chord tone at or above a degree */
static int lw_chord_tone(int d, uint16_t pcs) { for (int i = 0; i < 7; i++) if (deg_in(d + i, pcs)) return d + i; return d; }

/* a hook into m: call, answer, the call again (fitted to its bar's chord), a cadence home. dens 0..100 thins it out */
static void lead_write(int8_t *m, int busy, int dens)
{
    int call = (int)lw_rand(NCALL), ans = (int)lw_rand(NANSWER), cad = (int)lw_rand(NCADENCE), d, top;
    uint16_t pc[4];
    if (busy < 35 && call < 4) call += 4 * (int)(lw_rand(2) == 0);   /* quieter: sometimes the sparser calls */
    for (int b = 0; b < 4; b++) pc[b] = chord_pcs(b % (hx.len ? hx.len : 4));
    top = 4 + (int)lw_rand(4);                                        /* the hook's high point */
    d = lw_chord_tone(1 + (int)lw_rand(3), pc[0]);
    d = lw_bar(m, LR_CALL[call], d, top, pc[0], 0);
    d = lw_bar(m + 16, LR_ANSWER[ans], d, 2, pc[1], 1);
    {   /* the call again, moved to start on a chord tone of bar 3 */
        int first = 0, shift;
        for (int k = 0; k < 16; k++) if (m[k] > LM_TIE) { first = m[k]; break; }
        shift = deg_fit(first, pc[2]) - first;
        if (shift == 0 && lw_rand(3) == 0) shift = deg_fit(first + 2, pc[2]) - first;
        for (int k = 0; k < 16; k++) m[32 + k] = m[k] > LM_TIE ? (int8_t)(m[k] + shift) : m[k];
        if (lw_rand(2)) {                                             /* a small change at its end */
            for (int k = 15; k >= 8; k--) if (m[32 + k] > LM_TIE) { m[32 + k] = (int8_t)deg_fit(m[32 + k] + (lw_rand(2) ? 1 : -1), pc[2]); break; }
        }
    }
    {   /* the cadence: down toward the tonic, ending in the chord */
        int st = 0;
        for (int k = 47; k >= 32; k--) if (m[k] > LM_TIE) { st = m[k]; break; }
        lw_bar(m + 48, LR_CADENCE[cad], st, lw_rand(2) ? 0 : 2, pc[3], 1);
    }
    if (dens < 100) {                                                 /* thinner: notes off the first of each bar drop */
        for (int b = 0; b < 4; b++) {
            int seen = 0;
            for (int k = 0; k < 16; k++) {
                int8_t *v = &m[b * 16 + k];
                if (*v > LM_TIE) {
                    if (seen++ && (int)lw_rand(100) >= dens) {
                        *v = LM_REST;
                        for (int j = k + 1; j < 16 && m[b * 16 + j] == LM_TIE; j++) m[b * 16 + j] = LM_REST;
                    }
                }
            }
        }
    }
}

static void lead_init(void)
{
    for (int k = 0; k < LM_N; k++) lm[k] = LM_REST;
}
