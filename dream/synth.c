/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: the pad and the bass (the first core).
 * PAD: Juno-style, made lush. Each voice: a saw and a pulse (PWM from a slow LFO) from one oscillator, a second saw
 * detuned against it, and a square sub an octave down, every edge band-limited (polyBLEP: no fizz up high); its own
 * slow analog wander in pitch, and its own place left or right. DRIFT sets how analog: the second saw's level and
 * detune, the wander's depth. Then one resonant low-pass per side (two state-variable stages), opened by a filter
 * envelope at each chord, a little saturation, a stereo chorus (I, II, I+II) and the kick's pump.
 * BASS: mono. Saw and square from one phase, a sine sub, glide, a low-pass with its own envelope, drive.
 * The chord track plays both (harmony.c); the keys play the pad through a queue the render empties. Included by app.c. */

/* ----------------------------------------------------------- the controls */
enum { PD_SAW, PD_PULSE, PD_SUB, PD_PWM, PD_CUT, PD_RES, PD_ENV, PD_DRIFT, PD_ATK, PD_DEC, PD_SUS, PD_REL,
       PD_CHORUS, PD_PUMP, PD_BRIGHT, PD_LEVEL, NPD };
static const char *const PD_NAME[NPD] = {"SAW", "PULSE", "SUB", "PWM", "CUTOFF", "RES", "ENV", "DRIFT",
                                         "ATTACK", "DECAY", "SUSTAIN", "RELEASE", "CHORUS", "PUMP", "AIR", "LEVEL"};
enum { BS_SAW, BS_SQR, BS_SUB, BS_GLIDE, BS_CUT, BS_RES, BS_ENV, BS_FDEC, BS_ATK, BS_DEC, BS_SUS, BS_REL,
       BS_DRIVE, BS_OCT, BS_X, BS_LEVEL, NBS };
static const char *const BS_NAME[NBS] = {"SAW", "SQUARE", "SUB", "GLIDE", "CUTOFF", "RES", "ENV", "F.DECAY",
                                         "ATTACK", "DECAY", "SUSTAIN", "RELEASE", "DRIVE", "OCTAVE", "-", "LEVEL"};
static const char *const PAGE_NAME[4] = {"OSC", "FILTER", "AMP", "OUT"};
static const char *const CHORUS_NAME[4] = {"OFF", "I", "II", "I+II"};
static uint8_t pd[NPD] = {60, 45, 35, 40, 48, 18, 30, 25, 45, 55, 75, 55, 1, 45, 30, 70};
static uint8_t bs[NBS] = {70, 30, 60, 20, 30, 22, 50, 35, 2, 40, 70, 20, 30, 1, 0, 70};

/* the patterns: bass ('x' root, 'o' an octave up, '=' held on, '.' rest) and the pad's rhythm ('x' the chord) */
#define NBPAT 7
static const struct { const char *name, *s, *tag; } BPAT[NBPAT] = {   /* tag: the knob's short name */
    {"PULSE 8", "x.x.x.x.x.x.x.x.", "8THS"}, {"OFFBEAT", "..x...x...x...x.", "OFFBT"}, {"OCTAVES", "x.o.x.o.x.o.x.o.", "OCTS"},
    {"ROOTS", "x===============", "ROOTS"}, {"DRIVE 16", "xxxxxxxxxxxxxxxx", "16THS"}, {"SYNC", "x..x..x.x..x..x.", "SYNC"},
    {"OFF", "................", "OFF"}};
#define NRPAT 5
static const struct { const char *name, *s; uint8_t gate; const char *tag; } RPAT[NRPAT] = {   /* gate: % of a step held (0: to the next) */
    {"SUSTAIN", "x...............", 0, "HOLD"}, {"HALF", "x.......x.......", 0, "HALF"}, {"STABS", "x..x..x...x..x..", 70, "STABS"},
    {"OFFBEAT", "..x...x...x...x.", 80, "OFFBT"}, {"OFF", "................", 0, "OFF"}};
static struct { uint8_t bpat, rpat; } arr = {0, 0};

/* --------------------------------------------- the main loop's notes, queued */
#define NQ_EV 32
static volatile struct { uint8_t on, note; } nq[NQ_EV];
static volatile uint8_t nq_w, nq_r;
static void pad_key(int note, int on)              /* main loop: a key: 1 pad on, 0 pad off, 2 bass on, 3 bass off */
{
    uint8_t w = nq_w, nx = (uint8_t)((w + 1u) % NQ_EV);
    if (nx == nq_r) return;                         /* full: dropped */
    nq[w].on = (uint8_t)on;
    nq[w].note = (uint8_t)note;
    nq_w = nx;
}

/* ------------------------------------------------------------------ the pad */
#define NPV 8
typedef struct {
    float ph, inc, drift, env;
    float ph2, phs;                                 /* the detuned saw's and the sub's phases */
    float wan, wan_to;                              /* the slow pitch wander: now, heading to (in cents/10) */
    int8_t note;                                    /* -1 free */
    uint8_t stage;                                  /* 0 attack, 1 decay, 2 sustain, 3 release */
    uint8_t owner;                                  /* 1 the chord track, 2 a key */
    uint32_t age;
} pvoice_t;
static pvoice_t pv[NPV];
static uint32_t pv_clock;
static struct {
    float s1[2], s2[2];                             /* the left filter: two stages */
    float r1[2], r2[2];                             /* the right filter */
    float fenv, lfo, cut_now;
    float atk, dec, sus, rel, f_dec;                /* per-sample steps, set each block */
} pf;
#define CH_N 1024
static float ch_buf[CH_N];
static uint32_t ch_w;
static float ch_ph;
static float pump;                                   /* the pad's gain from the kick: 1 open, dips on each kick */
static float scope_pad[120], scope_bass[120];        /* the last of each engine's sound, for the screen */
static uint32_t scope_i, scope_bi;

static void pv_start(int8_t note, uint8_t owner)
{
    int pick = -1;
    uint32_t oldest = 0;
    for (int i = 0; i < NPV; i++)                     /* the same note sounding: restart it */
        if (pv[i].note == note && pv[i].owner == owner) { pick = i; break; }
    if (pick < 0)
        for (int i = 0; i < NPV; i++) {               /* else a free voice, else the oldest released, else the oldest */
            uint32_t age = pv_clock - pv[i].age + (pv[i].stage == 3 ? 0x40000000u : 0u);
            if (pv[i].note < 0) { pick = i; break; }
            if (age > oldest) { oldest = age; pick = i; }
        }
    {
        pvoice_t *v = &pv[pick];
        if (v->note < 0) { v->env = 0.0f; v->ph = 0.0f; v->ph2 = 0.43f; v->phs = 0.0f; }
        v->note = note;
        v->inc = 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / SR;
        v->drift = 1.0f + ((float)((pv_clock * 2654435761u) >> 24) - 128.0f) / 128.0f * 0.004f * (float)pd[PD_DRIFT] / 50.0f;
        v->stage = 0;
        v->owner = owner;
        v->age = ++pv_clock;
    }
}

static void pv_release(int8_t note, uint8_t owner)
{
    for (int i = 0; i < NPV; i++)
        if (pv[i].note == note && pv[i].owner == owner && pv[i].stage < 3) pv[i].stage = 3;
}

static void pv_release_owner(uint8_t owner)
{
    for (int i = 0; i < NPV; i++)
        if (pv[i].note >= 0 && pv[i].owner == owner && pv[i].stage < 3) pv[i].stage = 3;
}

/* the chord track: the new chord's notes on (those already sounding go on), the rest of the old one off */
static int8_t chord_notes[5];
static int chord_nn;
static void pad_chord(const int8_t *notes, int n, int retrig)
{
    for (int i = 0; i < NPV; i++) {
        int keep = 0;
        if (pv[i].note < 0 || pv[i].owner != 1 || pv[i].stage == 3) continue;
        for (int j = 0; j < n; j++) keep |= pv[i].note == notes[j];
        if (!keep || retrig) pv[i].stage = 3;
    }
    for (int j = 0; j < n; j++) {
        int on = 0;
        for (int i = 0; i < NPV; i++) on |= pv[i].note == notes[j] && pv[i].owner == 1 && pv[i].stage < 3;
        if (!on) pv_start(notes[j], 1);
    }
    pf.fenv = 1.0f;                                   /* the filter opens at each chord */
    act_n[2]++;
}

static float knob_s(uint8_t v, float lo, float hi) { return lo * fm_powf(hi / lo, (float)v / 100.0f); }   /* log, lo..hi */

static void pad_block_setup(void)                   /* the controls into per-sample steps, once a block */
{
    pf.atk = 1.0f / (knob_s(pd[PD_ATK], 0.003f, 4.0f) * SR);
    pf.dec = 1.0f - fm_expf(-1.0f / (knob_s(pd[PD_DEC], 0.05f, 4.0f) * SR / 4.0f));
    pf.sus = (float)pd[PD_SUS] / 100.0f;
    pf.rel = 1.0f - fm_expf(-1.0f / (knob_s(pd[PD_REL], 0.03f, 5.0f) * SR / 5.0f));
    pf.f_dec = 1.0f - fm_expf(-1.0f / (knob_s(pd[PD_DEC], 0.05f, 4.0f) * SR / 3.0f));
}

static inline float pblep(float t, float dt)        /* the band-limited step's correction near an edge */
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
static uint32_t pw_rng = 0x9E3779B9u;

/* the pad into l[], r[]: n samples. Each voice is rendered across the whole piece with its state in registers (fast),
 * into a left and a right sum; then a filter each side, the chorus and the pump, sample by sample */
static void pad_engine(float *ol, float *or_, uint32_t n)
{
    static float mono[APP_BLOCK], monr[APP_BLOCK], pwb[APP_BLOCK];
    const float saw = (float)pd[PD_SAW] / 100.0f, pul = (float)pd[PD_PULSE] / 100.0f * 0.8f, sub = (float)pd[PD_SUB] / 100.0f * 0.6f;
    const float pwm = (float)pd[PD_PWM] / 100.0f * 0.42f, res = (float)pd[PD_RES] / 100.0f * 1.85f;
    const float base = knob_s(pd[PD_CUT], 80.0f, 12000.0f), env_oct = (float)pd[PD_ENV] / 100.0f * 5.0f;
    const float lvl = (float)pd[PD_LEVEL] / 100.0f * 0.50f, pump_d = (float)pd[PD_PUMP] / 100.0f;
    const float air = (float)pd[PD_BRIGHT] / 100.0f * 0.25f;
    const float an = (float)pd[PD_DRIFT] / 100.0f;                       /* how analog */
    const float saw2 = saw * fm_minf(an * 2.5f, 0.85f), det = 0.0012f + 0.0060f * an, wan_d = 0.0009f * an;
    const int chorus = pd[PD_CHORUS] & 3;
    const float ch_rate = (chorus == 1 ? 0.51f : chorus == 2 ? 0.83f : 1.9f) / SR, ch_dep = (chorus == 3 ? 0.0011f : 0.0019f) * SR;
    const float atk = pf.atk, dec = pf.dec, sus = pf.sus, rel = pf.rel;
    float g, k = 2.0f - res, lfo = pf.lfo, chp = ch_ph, pmp = pump, fenv = pf.fenv;
    float s10 = pf.s1[0], s20 = pf.s2[0], s11 = pf.s1[1], s21 = pf.s2[1];
    float r10 = pf.r1[0], r20 = pf.r2[0], r11 = pf.r1[1], r21 = pf.r2[1];
    uint32_t i, w = ch_w;
    if (n > APP_BLOCK) n = APP_BLOCK;
    pf.cut_now = fm_clampf(base * fm_exp2f(env_oct * fenv), 40.0f, 16000.0f);   /* the cutoff: once a piece */
    g = fm_tanf(3.14159265f * pf.cut_now / SR);
    for (i = 0; i < n; i++) {                       /* the PWM's sweep, and silence to add into */
        pwb[i] = 0.5f + pwm * 0.95f * (lfo < 0.5f ? 4.0f * lfo - 1.0f : 3.0f - 4.0f * lfo);
        lfo += 0.6f / SR;
        if (lfo >= 1.0f) lfo -= 1.0f;
        mono[i] = monr[i] = 0.0f;
    }
    for (int v = 0; v < NPV; v++) {
        pvoice_t *p = &pv[v];
        float ph = p->ph, ph2 = p->ph2, phs = p->phs, env = p->env, inc, inc2, incs, gl, gr;
        int stage = p->stage, dead = 0;
        if (p->note < 0) continue;
        /* the wander: toward a new random place now and then, slowly (once a piece) */
        pw_rng = pw_rng * 1664525u + 1013904223u;
        if ((pw_rng >> 24) < 6u) p->wan_to = ((float)(int32_t)pw_rng * (1.0f / 2147483648.0f));
        p->wan += (p->wan_to - p->wan) * 0.02f;
        inc = p->inc * p->drift * (1.0f + wan_d * p->wan);
        inc2 = inc * (1.0f + det * (v & 1 ? 1.0f : -1.0f) * (0.7f + 0.1f * (float)(v >> 1)));
        incs = inc * 0.5f;
        {   /* its place: alternate sides, wider as the voices go up */
            float pan = (v & 1 ? 1.0f : -1.0f) * (0.18f + 0.08f * (float)(v >> 1));
            gl = 1.0f - pan; gr = 1.0f + pan;
        }
        for (i = 0; i < n; i++) {
            float x, pw, t2, s2;
            if (stage == 0) { env += atk; if (env >= 1.0f) { env = 1.0f; stage = 1; } }
            else if (stage == 1) { env += (sus - env) * dec; if (env - sus < 0.001f) stage = 2; }
            else if (stage == 3) { env -= env * rel; if (env < 0.0003f) { dead = 1; break; } }
            ph += inc; if (ph >= 1.0f) ph -= 1.0f;
            ph2 += inc2; if (ph2 >= 1.0f) ph2 -= 1.0f;
            phs += incs; if (phs >= 1.0f) phs -= 1.0f;
            pw = pwb[i];
            t2 = ph - pw; if (t2 < 0.0f) t2 += 1.0f;
            x = saw * (2.0f * ph - 1.0f - pblep(ph, inc))
              + pul * ((ph < pw ? 1.0f : -1.0f) + pblep(ph, inc) - pblep(t2, inc))
              + saw2 * (2.0f * ph2 - 1.0f - pblep(ph2, inc2));
            if (sub > 0.0f) {
                s2 = phs + 0.5f; if (s2 >= 1.0f) s2 -= 1.0f;
                x += sub * ((phs < 0.5f ? 1.0f : -1.0f) + pblep(phs, incs) - pblep(s2, incs));
            }
            x *= env;
            mono[i] += x * gl;
            monr[i] += x * gr;
        }
        if (dead) { p->note = -1; p->env = 0.0f; continue; }
        p->ph = ph; p->ph2 = ph2; p->phs = phs; p->env = env; p->stage = (uint8_t)stage;
    }
    for (i = 0; i < n; i++) {
        float xl = mono[i] * 0.26f, xr = monr[i] * 0.26f, yl, yr, tri, wl, wr, pg, mid;
        yl = svf(xl, g, 1.4f, &s10, &s20, 0);       /* a filter each side: two stages, the resonance in the second */
        yl = svf(yl, g, k, &s11, &s21, 0);
        yr = svf(xr, g, 1.4f, &r10, &r20, 0);
        yr = svf(yr, g, k, &r11, &r21, 0);
        yl += (xl - yl) * air;                       /* AIR: a little of the unfiltered top */
        yr += (xr - yr) * air;
        yl = soft(yl * 1.25f) * 0.8f;                /* a little saturation, as analog does */
        yr = soft(yr * 1.25f) * 0.8f;
        mid = 0.5f * (yl + yr);
        ch_buf[w] = mid;                             /* the chorus: a delay swept one way left, the other right */
        if (chorus) {
            float dl, dr, pl, pr;
            uint32_t il, ir;
            chp += ch_rate;
            if (chp >= 1.0f) chp -= 1.0f;
            tri = chp < 0.5f ? 4.0f * chp - 1.0f : 3.0f - 4.0f * chp;
            dl = 154.0f + tri * ch_dep;              /* 3.5 ms */
            dr = 154.0f - tri * ch_dep;
            pl = (float)(w + CH_N) - dl;
            pr = (float)(w + CH_N) - dr;
            il = (uint32_t)pl; ir = (uint32_t)pr;
            wl = ch_buf[il & (CH_N - 1u)] + (ch_buf[(il + 1u) & (CH_N - 1u)] - ch_buf[il & (CH_N - 1u)]) * (pl - (float)il);
            wr = ch_buf[ir & (CH_N - 1u)] + (ch_buf[(ir + 1u) & (CH_N - 1u)] - ch_buf[ir & (CH_N - 1u)]) * (pr - (float)ir);
            wl = 0.62f * (yl + wl);
            wr = 0.62f * (yr + wr);
        } else {
            wl = yl; wr = yr;
        }
        w = (w + 1u) & (CH_N - 1u);
        pmp += (1.0f - pmp) * 0.00012f;              /* the pump: back up over ~200 ms */
        pg = lvl * (1.0f - pump_d * (1.0f - pmp));
        ol[i] += wl * pg;
        or_[i] += wr * pg;
        if (fenv > 1e-6f) fenv -= fenv * pf.f_dec; else fenv = 0.0f;
    }
    for (i = 0; i < n; i += 4) scope_pad[scope_i++ % 120u] = mono[i] * 0.3f;
    if (fm_fabsf(s10) + fm_fabsf(s20) + fm_fabsf(s11) + fm_fabsf(s21) < 1e-12f) s10 = s20 = s11 = s21 = 0.0f;
    if (fm_fabsf(r10) + fm_fabsf(r20) + fm_fabsf(r11) + fm_fabsf(r21) < 1e-12f) r10 = r20 = r11 = r21 = 0.0f;
    pf.s1[0] = s10; pf.s2[0] = s20; pf.s1[1] = s11; pf.s2[1] = s21;
    pf.r1[0] = r10; pf.r2[0] = r20; pf.r1[1] = r11; pf.r2[1] = r21;
    pf.lfo = lfo; ch_ph = chp; pump = pmp; pf.fenv = fenv; ch_w = w;
}

/* ----------------------------------------------------------------- the bass */
static struct {
    float ph, inc, inc_to, env, fenv, sub_ph, s1, s2;
    int8_t note;                                     /* -1 silent */
    uint8_t gate, stage;
    int32_t gate_left;                               /* samples until the note is let go (<0: held) */
} bv = {0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 3, -1};

static void bass_on(int note)
{
    float to = 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / SR;
    if (bv.note < 0 || bv.stage == 3 || bs[BS_GLIDE] < 2) bv.inc = to;   /* glide only from a held note */
    bv.inc_to = to;
    if (bv.note < 0) { bv.env = 0.0f; bv.ph = 0.0f; }
    bv.note = (int8_t)note;
    bv.stage = 0;
    bv.fenv = 1.0f;
    scope_bi = 0;
    act_n[1]++;                                    /* the scope: this note from its start */
}
static void bass_off(void) { if (bv.note >= 0) bv.stage = 3; }

static float bs_g = 0.05f;
static void bass_engine(float *o, uint32_t n)
{
    const float saw = (float)bs[BS_SAW] / 100.0f, sqr = (float)bs[BS_SQR] / 100.0f, sub = (float)bs[BS_SUB] / 100.0f;
    const float base = knob_s(bs[BS_CUT], 50.0f, 6000.0f), env_oct = (float)bs[BS_ENV] / 100.0f * 5.0f;
    const float res = (float)bs[BS_RES] / 100.0f * 1.8f, drive = 1.0f + (float)bs[BS_DRIVE] / 100.0f * 4.0f;
    const float atk = 1.0f / (knob_s(bs[BS_ATK], 0.001f, 1.0f) * SR), dec = 1.0f - fm_expf(-1.0f / (knob_s(bs[BS_DEC], 0.02f, 3.0f) * SR / 4.0f));
    const float sus = (float)bs[BS_SUS] / 100.0f, rel = 1.0f - fm_expf(-1.0f / (knob_s(bs[BS_REL], 0.01f, 2.0f) * SR / 5.0f));
    const float fdec = 1.0f - fm_expf(-1.0f / (knob_s(bs[BS_FDEC], 0.02f, 2.0f) * SR / 4.0f));
    const float glide = 1.0f - fm_expf(-1.0f / (knob_s(bs[BS_GLIDE], 0.002f, 0.4f) * SR / 3.0f));
    const float lvl = (float)bs[BS_LEVEL] / 100.0f * 0.25f, dnorm = 1.0f / fm_sqrtf(drive);
    if (bv.note < 0)
        return;
    for (uint32_t i = 0; i < n; i++) {
        float x, f, g;
        (void)g;
        if (bv.gate_left > 0 && --bv.gate_left == 0) bass_off();
        switch (bv.stage) {
        case 0: bv.env += atk; if (bv.env >= 1.0f) { bv.env = 1.0f; bv.stage = 1; } break;
        case 1: bv.env += (sus - bv.env) * dec; break;
        default: bv.env -= bv.env * rel; if (bv.env < 0.0003f) { bv.note = -1; bv.env = 0.0f; return; }
        }
        bv.inc += (bv.inc_to - bv.inc) * glide;
        bv.ph += bv.inc;
        if (bv.ph >= 1.0f) bv.ph -= 1.0f;
        bv.sub_ph += bv.inc * 0.5f;
        if (bv.sub_ph >= 1.0f) bv.sub_ph -= 1.0f;
        x = saw * (2.0f * bv.ph - 1.0f) + sqr * (bv.ph < 0.5f ? 0.8f : -0.8f);
        if ((i & 15u) == 0u) {                          /* the cutoff, moved every 16 samples */
            f = fm_clampf(base * fm_exp2f(env_oct * bv.fenv), 30.0f, 15000.0f);
            g = fm_tanf(3.14159265f * f / SR);
            bs_g = g;
        }
        x = svf(x * 0.5f, bs_g, 2.0f - res, &bv.s1, &bv.s2, 0);
        x += sub * sin01(bv.sub_ph) * 0.6f;             /* the sub: a sine an octave down */
        x = soft(x * drive) * dnorm * bv.env * lvl;
        o[i] += x;
        if ((i & 15u) == 0u && scope_bi < 120u) scope_bass[scope_bi++] = x / (lvl + 1e-6f);
        if (bv.fenv > 1e-6f) bv.fenv -= bv.fenv * fdec; else bv.fenv = 0.0f;
    }
    if (fm_fabsf(bv.s1) + fm_fabsf(bv.s2) < 1e-12f) bv.s1 = bv.s2 = 0.0f;
    if (bv.fenv < 1e-6f) bv.fenv = 0.0f;                /* (never a denormal: those are slow) */
}

/* ------------------------------------------------------- the arrangement */
/* The render (first core) plays the chord track: at each bar the next chord, on each step the pad's rhythm and the
 * bass's pattern, and the kick's steps dip the pad (the pump). Requests from the main loop come in flags. */
static volatile uint8_t chord_now;                  /* the chord playing (or last played) */
static volatile int8_t audition_req = -1;           /* main loop: play this slot's chord now (stopped), -2 let go */
static int32_t pad_gate_left;                       /* samples until a stab's chord is let go (0: held) */
static uint8_t last_run;
static int8_t bass_root_now = 40;

static void chord_take(int slot)                     /* a slot's chord ready to play: its voicing, its root */
{
    chord_nn = voice_chord(&hx.ch[slot], chord_notes);
    bass_root_now = (int8_t)bass_root(&hx.ch[slot]);
    chord_now = (uint8_t)slot;
}

static void harmony_step(uint32_t abs_step)
{
    uint32_t k = abs_step % NSTEP;
    char rc = RPAT[arr.rpat].s[k], bc = BPAT[arr.bpat].s[k];
    {   /* a new chord (on its step, or pushed early): the pad takes it, a held bass moves to its root */
        int c = chord_at(abs_step);
        if (abs_step == 0 || c != chord_now) {
            chord_take(c);
            if (rc != 'x' && arr.rpat != NRPAT - 1 && !(amutes & M_PAD)) pad_chord(chord_notes, chord_nn, 0);
            if (bc != 'x' && bc != 'o' && bv.note >= 0 && bv.stage < 3 && !(amutes & M_BAS))
                bass_on(bass_root_now + 12 * ((int)bs[BS_OCT] - 1));
        }
    }
    if (pat.on[D_KICK] >> k & 1u)
        pump = 0.0f;                                   /* the kick: the pad ducks */
    if (rc == 'x' && !(amutes & M_PAD)) {
        pad_chord(chord_notes, chord_nn, k != 0);
        pad_gate_left = RPAT[arr.rpat].gate ? (int32_t)(step_len(abs_step) * (float)RPAT[arr.rpat].gate / 100.0f) : 0;
    }
    if ((bc == 'x' || bc == 'o') && !(amutes & M_BAS)) {
        int note = bass_root_now + (bc == 'o' ? 12 : 0) + 12 * ((int)bs[BS_OCT] - 1);
        bass_on(note);
        bv.gate_left = BPAT[arr.bpat].s[(k + 1) % NSTEP] == '=' ? -1 : (int32_t)(step_len(abs_step) * 0.72f);
    }
}

static void synths_block(float *bl, float *br, float *bb, uint32_t n)   /* the pad into bl, br; the bass into bb */
{
    uint32_t i = 0;
    while (nq_r != nq_w) {                             /* the keys */
        uint8_t r = nq_r;
        switch (nq[r].on) {
        case 1: pv_start((int8_t)nq[r].note, 2); break;
        case 0: pv_release((int8_t)nq[r].note, 2); break;
        case 2: bass_on(nq[r].note); bv.gate_left = -1; break;
        default: if (bv.note == (int8_t)nq[r].note) bass_off(); break;
        }
        nq_r = (uint8_t)((r + 1u) % NQ_EV);
    }
    if (last_run && !clk.run) {                        /* stopped: the chord and the bass let go */
        pv_release_owner(1);
        bass_off();
        vl_np = 0;
    }
    last_run = clk.run;
    {   /* a part just muted: what it holds is let go (and rings out) */
        static uint8_t last_mutes;
        uint8_t m = amutes, newly = (uint8_t)(m & ~last_mutes);
        if (newly & M_PAD) pv_release_owner(1);
        if (newly & M_BAS) bass_off();
        last_mutes = m;
    }
    if (audition_req >= 0 && !clk.run) {               /* the chords page: hear a slot */
        chord_take(audition_req);
        pad_chord(chord_notes, chord_nn, 1);
        bass_on(bass_root_now + 12 * ((int)bs[BS_OCT] - 1));
        bv.gate_left = -1;
        audition_req = -1;
    } else if (audition_req == -2) {
        pv_release_owner(1);
        bass_off();
        audition_req = -1;
    }
    pad_block_setup();
    for (uint32_t e = 0; e <= ev_n; e++) {
        uint32_t at = e < ev_n ? ev_at[e] : n;
        if (at > i) {
            pad_engine(bl + i, br + i, at - i);
            bass_engine(bb + i, at - i);
            if (pad_gate_left > 0 && (pad_gate_left -= (int32_t)(at - i)) <= 0) { pad_gate_left = 0; pv_release_owner(1); }
            i = at;
        }
        if (e < ev_n)
            harmony_step(ev_abs[e]);
    }
}

static int pad_voices(void)
{
    int k = 0;
    for (int i = 0; i < NPV; i++) k += pv[i].note >= 0;
    return k;
}
