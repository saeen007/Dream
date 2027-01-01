/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: ANALOG, a virtual-analog synth any melodic lane can play (think Juno-106, Jupiter-8, Prophet-5).
 * A voice: two oscillators (saw, pulse with PWM, triangle, sine, noise; every edge band-limited), osc 2 tuned by
 * semitones and cents and hard-synced on request, a square sub an octave down, noise; a drive into a resonant filter
 * (LP24, LP12, BP, HP) with its own ADSR, key tracking, velocity and LFO; an amp ADSR. Per lane: one LFO (sine,
 * triangle, saw, square, sample & hold) to pitch, PWM, the filter or the amp, fading in; poly, mono or legato with
 * glide; unison of up to 4 detuned, spread voices; analog drift; a vintage character (filter wander, a touch of
 * noise and grit); a level. The chorus (I, II, I+II) is the lane's, after its voices.
 * A patch is NVP bytes, each 0..its max: the pages show them four at a time, and songs keep them as they are.
 * The work: envelopes, glide, vibrato and the filter's coefficients every VA_CR samples, ramped in between where it
 * would click; the oscillators and the filter every sample. Included by app.c. */

#include "dsp/vdsp.h"
#define VA_CR 16                                     /* the control rate: every 16 samples */

enum { VW_SAW, VW_PULSE, VW_TRI, VW_SINE, VW_NOISE, NVW };
static const char *const VW_NAME[NVW] = {"SAW", "PULSE", "TRI", "SINE", "NOISE"};
enum { VF_LP24, VF_LP12, VF_BP, VF_HP, NVF };
static const char *const VF_NAME[NVF] = {"LP24", "LP12", "BP", "HP"};
enum { VL_SINE, VL_TRI, VL_SAW, VL_SQR, VL_SH, NVLFO };
static const char *const VL_NAME[NVLFO] = {"SINE", "TRI", "SAW", "SQUARE", "S&H"};
enum { VD_PITCH, VD_PWM, VD_CUT, VD_AMP, NVD };
static const char *const VD_NAME[NVD] = {"PITCH", "PWM", "FILTER", "AMP"};
enum { VM_POLY, VM_MONO, VM_LEGATO, NVM };
static const char *const VM_NAME[NVM] = {"POLY", "MONO", "LEGATO"};
static const char *const VC_NAME[4] = {"OFF", "I", "II", "I+II"};
static const char *const ONOFF_NAME[2] = {"OFF", "ON"};

enum {
    VP_W1, VP_OCT1, VP_PW, VP_PWM,                   /* OSC 1 */
    VP_W2, VP_SEMI2, VP_FINE2, VP_SYNC,              /* OSC 2 */
    VP_MIX1, VP_MIX2, VP_SUB, VP_NOISE,              /* MIX */
    VP_CUT, VP_RES, VP_FTYPE, VP_DRIVE,              /* FILTER */
    VP_FA, VP_FD, VP_FS, VP_FR,                      /* FILTER ENV */
    VP_FENV, VP_KTRK, VP_FVEL, VP_LFADE,             /* MOD: the filter's envelope, key, velocity; the LFO's fade-in */
    VP_AA, VP_AD, VP_AS, VP_AR,                      /* AMP */
    VP_LRATE, VP_LSHAPE, VP_LDEST, VP_FLFO,          /* LFO: rate, shape, where to, how much */
    VP_MODE, VP_GLIDE, VP_UNI, VP_UNIDET,            /* VOICE */
    VP_CHORUS, VP_DRIFT, VP_VINT, VP_LEVEL,          /* COLOUR */
    NVP
};
#define NVPAGE (NVP / 4)
static const char *const VPAGE_NAME[NVPAGE] = {"OSC 1", "OSC 2", "MIX", "FILTER", "FILTER ENV", "MOD", "AMP",
                                               "LFO", "VOICE", "COLOUR"};

/* each control: its name, its largest value, its value names (none: a number), how it shows (0 plain, 1 centred:
 * the middle is 0, 2 octaves -2..+2, 3 semitones -24..+24, 4 unison 1..4) */
typedef struct { const char *name; uint8_t max; const char *const *labels; uint8_t show; } vparam_t;
static const vparam_t VP[NVP] = {
    {"WAVE", NVW - 1, VW_NAME, 0}, {"OCTAVE", 4, 0, 2}, {"WIDTH", 100, 0, 0}, {"PWM", 100, 0, 0},
    {"WAVE", NVW - 1, VW_NAME, 0}, {"SEMI", 48, 0, 3}, {"FINE", 100, 0, 1}, {"SYNC", 1, ONOFF_NAME, 0},
    {"OSC 1", 100, 0, 0}, {"OSC 2", 100, 0, 0}, {"SUB", 100, 0, 0}, {"NOISE", 100, 0, 0},
    {"CUTOFF", 100, 0, 0}, {"RESO", 100, 0, 0}, {"TYPE", NVF - 1, VF_NAME, 0}, {"DRIVE", 100, 0, 0},
    {"ATTACK", 100, 0, 0}, {"DECAY", 100, 0, 0}, {"SUSTAIN", 100, 0, 0}, {"RELEASE", 100, 0, 0},
    {"ENV", 100, 0, 1}, {"KEY", 100, 0, 0}, {"VELO", 100, 0, 0}, {"LFO IN", 100, 0, 0},
    {"ATTACK", 100, 0, 0}, {"DECAY", 100, 0, 0}, {"SUSTAIN", 100, 0, 0}, {"RELEASE", 100, 0, 0},
    {"RATE", 100, 0, 0}, {"SHAPE", NVLFO - 1, VL_NAME, 0}, {"TO", NVD - 1, VD_NAME, 0}, {"DEPTH", 100, 0, 0},
    {"MODE", NVM - 1, VM_NAME, 0}, {"GLIDE", 100, 0, 0}, {"UNISON", 3, 0, 4}, {"SPREAD", 100, 0, 0},
    {"CHORUS", 3, VC_NAME, 0}, {"DRIFT", 100, 0, 0}, {"VINTAGE", 100, 0, 0}, {"LEVEL", 100, 0, 0},
};
typedef struct { uint8_t p[NVP]; } va_patch_t;

/* an envelope time from a control: 1 ms .. 10 s, most of the knob below a second */
static float va_time(uint8_t v) { return 0.001f * fm_exp2f((float)v * 0.1329f); }

/* ---------------------------------------------------------------- voices */
#define NVL 8                                        /* a lane's ANALOG voices (each lane its own: one core each) */
typedef struct {
    float ph1, ph2, phs, inc, inc_to;                /* the phases (0..1), the pitch now and where a glide goes */
    float det;                                       /* its unison / drift detune (x the pitch) */
    float wan, wan_to;                               /* its slow wander */
    float s1a, s2a, s1b, s2b;                        /* the filter: two stages */
    float aenv, fenv, vel, gl, gr, cutv;             /* the amp; the filter env; velocity; pan; vintage's offset */
    uint8_t ast, fst;                                /* 0 attack, 1 decay, 2 sustain, 3 release, 4 done */
    int8_t note;                                     /* -1 free */
    uint8_t lane, held;
    int32_t gate;                                    /* samples until it lets go (<0: held) */
    uint32_t age, rng;
    float lfade;                                     /* the LFO fading in, 0..1 */
    float nrel;                                      /* its note from middle C, in octaves (key tracking) */
    /* the control step carried across calls (a block split by events): samples left, the steps, the coefficients */
    uint32_t crc;
    float inc1, inc2, incs, pw, a1, a2, a3, a0, aramp;
} vav_t;
#define NVLANE 8                                     /* the lanes with ANALOG voices: the five melodic, and the bench's */
static vav_t va_v[NVLANE][NVL] PLAT_POOL;
static uint32_t va_age;
static struct { float ph, sh, pwph; uint32_t rng; } va_lfo[NVLANE];   /* a lane's LFO, and its PWM sweep (0.6 Hz) */

static void va_init(void)
{
    for (int l = 0; l < NVLANE; l++) {
        va_lfo[l].rng = 0x2545F491u * (uint32_t)(l + 3);
        for (int i = 0; i < NVL; i++) { va_v[l][i].note = -1; va_v[l][i].rng = 0x9E3779B9u * (uint32_t)(l * NVL + i + 1); }
    }
}

static inline float va_rand(uint32_t *r) { *r = *r * 1664525u + 1013904223u; return (float)(int32_t)*r * (1.0f / 2147483648.0f); }

static inline float va_blep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

/* an oscillator's sample: its wave at phase ph (0..1), stepping by dt; pw the pulse's width */
static inline float va_osc(int w, float ph, float dt, float pw, uint32_t *rng)
{
    switch (w) {
    case VW_SAW: return 2.0f * ph - 1.0f - va_blep(ph, dt);
    case VW_PULSE: {
        float t2 = ph - pw;
        if (t2 < 0.0f) t2 += 1.0f;
        return (ph < pw ? 1.0f : -1.0f) + va_blep(ph, dt) - va_blep(t2, dt);
    }
    case VW_TRI: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case VW_SINE: return sin01(ph);
    default: return va_rand(rng);
    }
}

/* a voice of a lane: a silent one, else its oldest (of its first max), releasing ones first */
static vav_t *va_alloc(int lane, int max)
{
    vav_t *pool = va_v[lane], *best = 0;
    if (max > NVL) max = NVL;
    if (max < 1) max = 1;
    for (int i = 0; i < max; i++) if (pool[i].note < 0) return &pool[i];
    for (int i = 0; i < max; i++) {
        vav_t *v = &pool[i];
        if (!best || (v->ast >= 3 && best->ast < 3) || ((v->ast >= 3) == (best->ast >= 3) && v->age < best->age)) best = v;
    }
    return best;
}

static float va_note_inc(int note) { return 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / SR; }

/* mono and legato: the keys held on each lane, the newest last; let one go and it goes back to the one before */
#define VSTK 8
static int8_t va_stk[NVLANE][VSTK];
static uint8_t va_nstk[NVLANE], va_mono[NVLANE];
static void va_stk_drop(int lane, int note)
{
    int j = 0;
    for (int i = 0; i < va_nstk[lane]; i++) if (va_stk[lane][i] != note) va_stk[lane][j++] = va_stk[lane][i];
    va_nstk[lane] = (uint8_t)j;
}

/* a note on a lane: vel 0..1, gate in samples (<0: held until va_off); max: the lane's voices */
static void va_on(const va_patch_t *pt, int lane, int note, float vel, int32_t gate, int max)
{
    const uint8_t *p = pt->p;
    int uni = 1 + p[VP_UNI], mode = p[VP_MODE];
    float to = va_note_inc(note);
    va_mono[lane] = mode != VM_POLY;
    if (mode != VM_POLY && gate < 0) {               /* a key held: on the stack */
        va_stk_drop(lane, note);
        if (va_nstk[lane] == VSTK) va_stk_drop(lane, va_stk[lane][0]);
        va_stk[lane][va_nstk[lane]++] = (int8_t)note;
    }
    if (mode != VM_POLY) {                           /* mono and legato: the lane's voices go to the new note */
        int any = 0;
        for (int i = 0; i < NVL; i++) {
            vav_t *v = &va_v[lane][i];
            if (v->note < 0) continue;
            any = 1;
            v->inc_to = to;
            if (p[VP_GLIDE] < 2) v->inc = to;
            v->note = (int8_t)note; v->nrel = (float)(note - 60) * (1.0f / 12.0f);
            v->gate = gate;
            v->held = 1;
            if (mode == VM_MONO || v->ast >= 3) { v->ast = 0; v->fst = 0; v->vel = vel; }   /* mono: again from the start */
        }
        if (any) return;
    }
    for (int u = 0; u < uni; u++) {
        vav_t *v = va_alloc(lane, max);
        float spread = uni > 1 ? ((float)u / (float)(uni - 1) * 2.0f - 1.0f) : 0.0f;
        float pan = spread * (float)p[VP_UNIDET] / 100.0f * 0.8f;
        float drift = va_rand(&v->rng) * (float)p[VP_DRIFT] / 100.0f * 0.0045f;
        v->det = 1.0f + spread * (float)p[VP_UNIDET] / 100.0f * 0.018f + drift;
        v->inc_to = to;
        v->inc = p[VP_GLIDE] >= 2 && v->note >= 0 ? v->inc : to;
        if (v->note < 0) { v->ph1 = va_rand(&v->rng) * 0.5f + 0.5f; v->ph2 = va_rand(&v->rng) * 0.5f + 0.5f; v->phs = 0.0f; v->aenv = 0.0f; v->fenv = 0.0f; v->s1a = v->s2a = v->s1b = v->s2b = 0.0f; v->a0 = 0.0f; }
        v->crc = 0;                                  /* its control step now */
        v->note = (int8_t)note; v->nrel = (float)(note - 60) * (1.0f / 12.0f);
        v->lane = (uint8_t)lane;
        v->vel = vel;
        v->gl = 1.0f - pan; v->gr = 1.0f + pan;
        v->ast = 0; v->fst = 0;
        v->gate = gate;
        v->held = 1;
        v->age = ++va_age;
        v->lfade = 0.0f;
        v->cutv = va_rand(&v->rng);                  /* vintage: each voice's filter a little off */
    }
}

static void va_off(int lane, int note)
{
    int top = va_nstk[lane] ? va_stk[lane][va_nstk[lane] - 1] : -1;
    va_stk_drop(lane, note);
    if (va_mono[lane] && top == note && va_nstk[lane]) {   /* mono: back to the key still held, gliding, not again */
        int back = va_stk[lane][va_nstk[lane] - 1];
        float to = va_note_inc(back);
        for (int i = 0; i < NVL; i++) {
            vav_t *v = &va_v[lane][i];
            if (v->note == note && v->ast < 3) { v->note = (int8_t)back; v->nrel = (float)(back - 60) * (1.0f / 12.0f); v->inc_to = to; v->gate = -1; }
        }
        return;
    }
    for (int i = 0; i < NVL; i++) {
        vav_t *v = &va_v[lane][i];
        if (v->note == note && v->ast < 3) { v->ast = 3; v->fst = 3; v->held = 0; }
    }
}
static void va_lane_off(int lane)                    /* every note of a lane lets go */
{
    va_nstk[lane] = 0;
    for (int i = 0; i < NVL; i++) if (va_v[lane][i].note >= 0 && va_v[lane][i].ast < 3) { va_v[lane][i].ast = 3; va_v[lane][i].fst = 3; }
}
static int va_voices(int lane) { int n = 0; for (int i = 0; i < NVL; i++) n += va_v[lane][i].note >= 0; return n; }

/* a lane's voices into l[], r[] (n samples, any n: a control step goes on across calls); the lane's LFO moves */
/* what a patch works out to (the levels, the times as rates, the tunings): worked out again only when the patch
 * changes, since every exp and division here is a software routine on the FM-1 */
typedef struct {
    uint8_t p[NVP], ok;
    float o1mul, o2mul, m1, m2, msub, mnoise, pw0, pwm, drive, dnorm, vint, cut0, kres, fenv_oct, ktrk, fvel;
    float fa, fdk, fs, frk, aa, adk, as, ark, glide, lrate, lamt, lfade, lvl, wan_d, o2mul_1, o2mul_r;
} va_k_t;
static va_k_t va_k[NVLANE];
static const va_k_t *va_consts(const uint8_t *p, int L)
{
    va_k_t *k = &va_k[L];
    const float dt = (float)VA_CR / SR, res = (float)p[VP_RES] / 100.0f;
    int same = k->ok;
    for (int i = 0; same && i < NVP; i++) same = k->p[i] == p[i];
    if (same) return k;
    for (int i = 0; i < NVP; i++) k->p[i] = p[i];
    k->ok = 1;
    k->o1mul = fm_exp2f((float)p[VP_OCT1] - 2.0f);
    k->o2mul = fm_exp2f(((float)p[VP_SEMI2] - 24.0f + ((float)p[VP_FINE2] - 50.0f) / 100.0f) / 12.0f) * k->o1mul;
    k->o2mul_1 = k->o2mul / k->o1mul; k->o2mul_r = k->o1mul / k->o2mul;
    k->m1 = (float)p[VP_MIX1] / 100.0f; k->m2 = (float)p[VP_MIX2] / 100.0f; k->msub = (float)p[VP_SUB] / 100.0f * 0.8f;
    k->mnoise = (float)p[VP_NOISE] / 100.0f * 0.7f;
    k->pw0 = 0.5f - (float)p[VP_PW] / 100.0f * 0.45f; k->pwm = (float)p[VP_PWM] / 100.0f * 0.4f;
    k->drive = 1.0f + (float)p[VP_DRIVE] / 100.0f * 5.0f; k->dnorm = 1.0f / fm_sqrtf(k->drive);
    k->vint = (float)p[VP_VINT] / 100.0f;
    k->cut0 = 30.0f * fm_exp2f((float)p[VP_CUT] / 100.0f * 9.3f);                  /* 30 Hz .. 19 kHz */
    k->kres = p[VP_FTYPE] == VF_LP24 ? 2.0f - 1.96f * res : 2.0f - 1.94f * res;
    k->fenv_oct = ((float)p[VP_FENV] - 50.0f) / 50.0f * 7.0f;                       /* -7 .. +7 octaves */
    k->ktrk = (float)p[VP_KTRK] / 100.0f; k->fvel = (float)p[VP_FVEL] / 100.0f * 3.0f;
    k->fa = dt / va_time(p[VP_FA]); k->fdk = 1.0f - fm_expf(-dt * 4.0f / va_time(p[VP_FD])); k->fs = (float)p[VP_FS] / 100.0f;
    k->frk = 1.0f - fm_expf(-dt * 4.0f / va_time(p[VP_FR]));
    k->aa = dt / va_time(p[VP_AA]); k->adk = 1.0f - fm_expf(-dt * 4.0f / va_time(p[VP_AD])); k->as = (float)p[VP_AS] / 100.0f;
    k->ark = 1.0f - fm_expf(-dt * 4.0f / va_time(p[VP_AR]));
    k->glide = p[VP_GLIDE] < 2 ? 1.0f : 1.0f - fm_expf(-dt * 3.0f / (0.004f + (float)p[VP_GLIDE] * (float)p[VP_GLIDE] * 0.00004f));
    k->lrate = 0.05f * fm_exp2f((float)p[VP_LRATE] / 100.0f * 8.6f);               /* 0.05 .. 20 Hz */
    k->lamt = (float)p[VP_FLFO] / 100.0f; k->lfade = dt / (0.01f + (float)p[VP_LFADE] / 100.0f * 4.0f);
    k->lvl = (float)p[VP_LEVEL] / 100.0f * 0.22f;
    k->wan_d = (float)p[VP_DRIFT] / 100.0f * 0.0025f;
    return k;
}

static void va_render(const va_patch_t *pt, int lane, float *ol, float *or_, uint32_t n)
{
    const uint8_t *p = pt->p;
    const int w1 = p[VP_W1], w2 = p[VP_W2], ftype = p[VP_FTYPE], sync = p[VP_SYNC], ldest = p[VP_LDEST], lshape = p[VP_LSHAPE];
    const int L = lane & (NVLANE - 1);
    const va_k_t *K = va_consts(p, L);
    const float o1mul = K->o1mul, m1 = K->m1, m2 = K->m2, msub = K->msub, mnoise = K->mnoise;
    const float pw0 = K->pw0, pwm = K->pwm, drive = K->drive, dnorm = K->dnorm, vint = K->vint, cut0 = K->cut0, kres = K->kres;
    const float fenv_oct = K->fenv_oct, ktrk = K->ktrk, fvel = K->fvel, fa = K->fa, fdk = K->fdk, fs = K->fs, frk = K->frk;
    const float aa = K->aa, adk = K->adk, as = K->as, ark = K->ark, glide = K->glide, lrate = K->lrate, lamt = K->lamt;
    const float lfade = K->lfade, lvl = K->lvl, wan_d = K->wan_d;
    const float o2mul_1 = K->o2mul_1, o2mul_r = K->o2mul_r;          /* osc 2's step from osc 1's, and its reciprocal */
    float lfo, pws;
    {   /* the lane's LFO and PWM sweep, once a call: -1..1 */
        float *ph = &va_lfo[L].ph;
        const float fn = (float)n * (1.0f / SR);
        *ph += lrate * fn;
        while (*ph >= 1.0f) { *ph -= 1.0f; va_lfo[L].sh = va_rand(&va_lfo[L].rng); }
        va_lfo[L].pwph += 0.6f * fn;
        if (va_lfo[L].pwph >= 1.0f) va_lfo[L].pwph -= 1.0f;
        switch (lshape) {
        case VL_SINE: lfo = sin01(*ph); break;
        case VL_TRI: lfo = *ph < 0.5f ? 4.0f * *ph - 1.0f : 3.0f - 4.0f * *ph; break;
        case VL_SAW: lfo = 1.0f - 2.0f * *ph; break;
        case VL_SQR: lfo = *ph < 0.5f ? 1.0f : -1.0f; break;
        default: lfo = va_lfo[L].sh; break;
        }
        pws = sin01(va_lfo[L].pwph);
    }
    {
        int any = 0;
        for (int vi = 0; vi < NVL && !any; vi++) any = va_v[L][vi].note >= 0;
        if (!any) return;                            /* no voices: nothing more to work out (the LFO runs on) */
    }
    for (int vi = 0; vi < NVL; vi++) {
        vav_t *v = &va_v[L][vi];
        va_run_t rs;
        va_cfg_t cf;
        uint32_t i = 0;
        if (v->note < 0) continue;
        rs.ph1 = v->ph1; rs.ph2 = v->ph2; rs.phs = v->phs; rs.s1a = v->s1a; rs.s2a = v->s2a; rs.s1b = v->s1b; rs.s2b = v->s2b;
        rs.rng = v->rng; rs.a0 = v->a0; rs.aramp = v->aramp;
        cf.w1 = w1; cf.w2 = w2; cf.sync = sync; cf.ftype = ftype; cf.m1 = m1; cf.m2 = m2; cf.msub = msub; cf.mnoise = mnoise;
        cf.drive = drive; cf.dnorm = dnorm; cf.kres = kres;
        cf.inc1 = v->inc1; cf.inc2 = v->inc2; cf.incs = v->incs; cf.pw = v->pw;
        cf.rinc1 = v->inc1 > 0.0f ? 1.0f / v->inc1 : 0.0f; cf.rinc2 = v->inc2 > 0.0f ? 1.0f / v->inc2 : 0.0f; cf.rincs = 2.0f * cf.rinc1; cf.a1 = v->a1; cf.a2 = v->a2; cf.a3 = v->a3;
        cf.gl = v->gl * lvl * v->vel; cf.gr = v->gr * lvl * v->vel;
        while (i < n) {
            uint32_t m;
            if (v->crc == 0) {
                /* a control step: the gate, the envelopes, the glide, the wander, the LFO, the filter's coefficients */
                float lf, pmul = 1.0f, cut, g, target;
                rs.a0 = v->aenv * (ldest == VD_AMP ? 1.0f - 0.5f * (lfo * lamt * v->lfade + lamt * v->lfade) : 1.0f);
                if (v->gate > 0) { v->gate -= VA_CR; if (v->gate <= 0 && v->ast < 3) { v->ast = 3; v->fst = 3; } }
                switch (v->ast) {
                case 0: v->aenv += aa; if (v->aenv >= 1.0f) { v->aenv = 1.0f; v->ast = 1; } break;
                case 1: v->aenv += (as - v->aenv) * adk; if (fm_fabsf(v->aenv - as) < 0.001f) v->ast = 2; break;
                case 2: v->aenv = as; break;
                case 3: v->aenv -= v->aenv * ark; if (v->aenv < 0.0004f) { v->aenv = 0.0f; v->ast = 4; } break;
                default: v->aenv = 0.0f; break;
                }
                switch (v->fst) {
                case 0: v->fenv += fa; if (v->fenv >= 1.0f) { v->fenv = 1.0f; v->fst = 1; } break;
                case 1: v->fenv += (fs - v->fenv) * fdk; if (fm_fabsf(v->fenv - fs) < 0.001f) v->fst = 2; break;
                case 2: v->fenv = fs; break;
                default: v->fenv -= v->fenv * frk; if (v->fenv < 1e-5f) v->fenv = 0.0f; break;
                }
                v->inc += (v->inc_to - v->inc) * glide;
                if ((rs.rng >> 26) == 0u) v->wan_to = va_rand(&rs.rng);
                v->wan += (v->wan_to - v->wan) * 0.003f;
                v->lfade = fm_minf(v->lfade + lfade, 1.0f);
                lf = lfo * lamt * v->lfade;
                if (ldest == VD_PITCH) pmul = vd_exp2(lf * 0.5f);                /* up to half an octave */
                cf.inc1 = v->inc * v->det * (1.0f + wan_d * v->wan) * pmul * o1mul;
                cf.inc2 = cf.inc1 * o2mul_1;
                cf.incs = cf.inc1 * 0.5f;
                cf.rinc1 = vd_recip(cf.inc1); cf.rinc2 = cf.rinc1 * o2mul_r; cf.rincs = 2.0f * cf.rinc1;
                cf.pw = fm_clampf(pw0 + pwm * (ldest == VD_PWM ? lf : pws), 0.05f, 0.95f);
                cut = cut0 * vd_exp2(fenv_oct * v->fenv + ktrk * v->nrel + fvel * (v->vel - 0.7f)
                                      + (ldest == VD_CUT ? lf * 3.0f : 0.0f) + vint * 0.25f * v->cutv);
                cut = fm_clampf(cut, 25.0f, 18000.0f);
                g = vd_tan(cut * (3.14159265f / SR));
                cf.a1 = vd_recip(1.0f + g * (g + kres)); cf.a2 = g * cf.a1; cf.a3 = g * cf.a2;
                target = v->aenv * (ldest == VD_AMP ? 1.0f - 0.5f * (lf + lamt * v->lfade) : 1.0f);
                rs.aramp = (target - rs.a0) * (1.0f / VA_CR);
                v->crc = VA_CR;
            }
            m = v->crc < n - i ? v->crc : n - i;
            va_run(&rs, &cf, ol + i, or_ + i, m);
            i += m;
            v->crc -= m;
        }
        if (fm_fabsf(rs.s1a) + fm_fabsf(rs.s2a) + fm_fabsf(rs.s1b) + fm_fabsf(rs.s2b) < 1e-12f) rs.s1a = rs.s2a = rs.s1b = rs.s2b = 0.0f;   /* no denormals */
        v->ph1 = rs.ph1; v->ph2 = rs.ph2; v->phs = rs.phs; v->s1a = rs.s1a; v->s2a = rs.s2a; v->s1b = rs.s1b; v->s2b = rs.s2b; v->rng = rs.rng;
        v->a0 = rs.a0; v->aramp = rs.aramp; v->inc1 = cf.inc1; v->inc2 = cf.inc2; v->incs = cf.incs; v->pw = cf.pw; v->a1 = cf.a1; v->a2 = cf.a2; v->a3 = cf.a3;
        if (v->ast == 4 && rs.a0 < 1e-4f) v->note = -1;       /* faded out: free */
    }
}
