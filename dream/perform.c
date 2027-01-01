/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: PERFORM, the live tools (the first core, around the mix).
 * Macros: FILTER (a low-pass to the left of the middle, a high-pass to the right, on the whole mix), PUMP (the pad,
 * bass and keys duck on every kick), RISE (white noise swept upward, washed into the reverb), NIGHT (the FX's own).
 * Tricks, while a black key is held: FILL (a snare and tom roll), LOOP (the drums repeat the beat), TAPE (the mix
 * slows to a stop like a tape machine), RISE (a riser that builds while held), KEY- / KEY+ (the song a semitone down
 * or up, at the next bar). Chord keys: the key's seven chords, played instead of the chord track while held.
 * Included by app.c. */

static struct {
    uint8_t filter, pump, rise;                  /* the macros: FILTER 50 is off; PUMP, RISE 0 are off */
    volatile uint8_t fill, rep, tape;            /* the tricks held */
    volatile uint8_t rise_now;                   /* RISE as it is now (the knob, or the key's build) */
    volatile int8_t key_req;                     /* KEY-/KEY+ asked for (the next bar) */
    volatile int8_t live;                        /* a chord key held (0..6), -1 none */
    volatile uint8_t live_req;                   /* the render: take the chord key's chord now */
    uint32_t rep_abs0, rep_k0;                   /* REPEAT: where the beat began */
} perf = {50, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 0};

#define LIVE_SLOT 8                              /* hx.ch[8]: the chord key's chord */
static const uint8_t DEG_SEMI[7] = {0, 2, 4, 5, 7, 9, 11};
static const char *const DEG_NAME[7] = {"I", "ii", "iii", "IV", "V", "vi", "vii"};

/* the chord a chord key plays: that degree of the key, as the key has it (maj7, m7, ...) */
static chord_t degree_chord(int d) { return diatonic((int)((hx.key + DEG_SEMI[d % 7]) % 12u)); }

/* -------------------------------------------- the render: the clock's steps */
/* REPEAT: the drums play the beat they were in when it was pressed, over and over; FILL: a roll instead */
static uint8_t perf_step(uint32_t abs_step, uint8_t k)
{
    if (perf.rep) {
        if (perf.rep == 1) { perf.rep_abs0 = abs_step; perf.rep_k0 = k & ~3u; perf.rep = 2; }   /* (2: it has its beat) */
        return (uint8_t)((perf.rep_k0 + (abs_step - perf.rep_abs0) % 4u) % NSTEP);
    }
    return k;
}

static int perf_filling(void) { return perf.fill; }

static void perf_fill_step(uint32_t k)         /* the second core, a step of the fill: the snare louder each step */
{
    float v = 0.45f + 0.55f * (float)(k & 3u) / 3.0f;
    if (amutes & M_DRM) return;
    drum_hit(D_SNARE, v);
    if ((k & 3u) == 0u) drum_hit(D_KICK, 1.0f);
    if (k & 1u) drum_hit((k & 2u) ? D_LTOM : D_HTOM, 0.8f);
    act_n[0]++;
}

static void perf_key_at_bar(uint32_t abs_step)   /* the render, at a bar: a key change asked for */
{
    if (perf.key_req && abs_step % NSTEP == 0u) {
        hx.key = (uint8_t)((hx.key + 12 + perf.key_req) % 12);
        perf.key_req = 0;
        vl_np = 0;
    }
}

/* ---------------------------------------------- the render: around the mix */
static struct {
    float duck, ns1[2], ns2[2], fs1[2], fs2[2], g, rise_lvl;
    uint32_t rng;
} pm = {1.0f, {0, 0}, {0, 0}, {0, 0}, {0, 0}, 0.5f, 0.0f, 0x51F15EEDu};
#define TS_N 12000                                /* the tape stop's memory: 0.54 s, at half rate */
static int16_t ts_l[TS_N] PLAT_POOL, ts_r[TS_N] PLAT_POOL;
static struct { uint32_t w; float r, v, fade, half[2]; int on, phase; } ts = {0, 0, 1, 0, {0, 0}, 0, 0};

/* PUMP: the parts but the drums duck on the kicks of this block (kicks: their sample offsets) */
static void perf_duck(float *pl, float *pr, float *bl, float *br, float *kl, float *kr, float *cl, float *cr, const uint16_t *kicks, int nk, uint32_t n)
{
    const float depth = (float)perf.pump / 100.0f * 0.85f;
    int e = 0;
    if (perf.pump == 0) return;
    for (uint32_t i = 0; i < n; i++) {
        float g;
        if (e < nk && kicks[e] == i) { pm.duck = 0.0f; e++; }
        pm.duck += (1.0f - pm.duck) * 0.00014f;  /* back up over ~180 ms */
        g = 1.0f - depth * (1.0f - pm.duck);
        pl[i] *= g; pr[i] *= g; bl[i] *= g; br[i] *= g; kl[i] *= g; kr[i] *= g; cl[i] *= g; cr[i] *= g;
    }
}

/* RISE: noise, high-passed higher the more it rises, into the mix and the reverb */
static void perf_rise(float *l, float *r, float *rv, uint32_t n)
{
    const float target = (float)perf.rise_now / 100.0f;
    float g;
    if (target <= 0.0f && pm.rise_lvl < 1e-4f) { pm.rise_lvl = 0.0f; return; }
    g = fm_tanf(3.14159265f * (250.0f + 9000.0f * target * target) / SR);
    for (uint32_t i = 0; i < n; i++) {
        float nz, a, b;
        pm.rise_lvl += (target - pm.rise_lvl) * 0.0005f;
        pm.rng ^= pm.rng << 13; pm.rng ^= pm.rng >> 17; pm.rng ^= pm.rng << 5;
        nz = (float)(int32_t)pm.rng * (1.0f / 2147483648.0f) * pm.rise_lvl * pm.rise_lvl * 0.16f;
        a = svf(nz, g, 1.0f, &pm.ns1[0], &pm.ns2[0], 1);
        pm.rng ^= pm.rng << 13; pm.rng ^= pm.rng >> 17; pm.rng ^= pm.rng << 5;
        b = svf((float)(int32_t)pm.rng * (1.0f / 2147483648.0f) * pm.rise_lvl * pm.rise_lvl * 0.16f, g, 1.0f, &pm.ns1[1], &pm.ns2[1], 1);
        l[i] += a; r[i] += b;
        rv[i] += (a + b) * 0.6f;
    }
}

/* FILTER, then TAPE: on the finished mix */
static void perf_master(float *l, float *r, uint32_t n)
{
    int mode = perf.filter < 48 ? 0 : perf.filter > 52 ? 1 : -1;   /* 0 low-pass, 1 high-pass, -1 off */
    if (mode >= 0) {
        float fc = mode == 0 ? 18000.0f * fm_powf(200.0f / 18000.0f, (48.0f - (float)perf.filter) / 48.0f)
                             : 20.0f * fm_powf(2500.0f / 20.0f, ((float)perf.filter - 52.0f) / 48.0f);
        float gt = fm_tanf(3.14159265f * fm_minf(fc, 19000.0f) / SR);
        for (uint32_t i = 0; i < n; i++) {
            pm.g += (gt - pm.g) * 0.002f;
            l[i] = svf(l[i], pm.g, 1.25f, &pm.fs1[0], &pm.fs2[0], mode);
            r[i] = svf(r[i], pm.g, 1.25f, &pm.fs1[1], &pm.fs2[1], mode);
        }
    } else {
        pm.fs1[0] = pm.fs2[0] = pm.fs1[1] = pm.fs2[1] = 0.0f;
        pm.g = fm_tanf(3.14159265f * (perf.filter < 50 ? 18000.0f : 20.0f) / SR);
    }
    /* TAPE: the mix is always kept (at half rate); held, it is played back slowing to a stop; let go, it comes back */
    for (uint32_t i = 0; i < n; i++) {
        if (ts.phase == 0) { ts.half[0] = l[i]; ts.half[1] = r[i]; ts.phase = 1; }
        else {
            ts_l[ts.w] = (int16_t)(fm_clampf(0.5f * (ts.half[0] + l[i]), -0.99f, 0.99f) * 32767.0f);
            ts_r[ts.w] = (int16_t)(fm_clampf(0.5f * (ts.half[1] + r[i]), -0.99f, 0.99f) * 32767.0f);
            ts.w = (ts.w + 1u) % TS_N;
            ts.phase = 0;
        }
        if (perf.tape && !ts.on) { ts.on = 1; ts.r = (float)ts.w; ts.v = 1.0f; }
        if (ts.on) {
            float lag, fr, a, b;
            uint32_t ip;
            if (perf.tape) ts.v = fm_maxf(ts.v - 1.0f / (0.8f * SR), 0.0f);
            ts.r += 0.5f * ts.v * ts.v;              /* slower and slower (the square: a tape's fall) */
            if (ts.r >= (float)TS_N) ts.r -= (float)TS_N;
            lag = (float)ts.w - ts.r;
            if (lag < 0.0f) lag += (float)TS_N;
            if (lag > (float)(TS_N - 4)) ts.r = (float)((ts.w + 4u) % TS_N);   /* (never past what is kept) */
            ip = (uint32_t)ts.r;
            fr = ts.r - (float)ip;
            a = ((float)ts_l[ip % TS_N] + ((float)ts_l[(ip + 1u) % TS_N] - (float)ts_l[ip % TS_N]) * fr) * (1.0f / 32767.0f);
            b = ((float)ts_r[ip % TS_N] + ((float)ts_r[(ip + 1u) % TS_N] - (float)ts_r[ip % TS_N]) * fr) * (1.0f / 32767.0f);
            a *= fm_minf(ts.v * 3.0f, 1.0f);          /* the last of it fades */
            b *= fm_minf(ts.v * 3.0f, 1.0f);
            if (!perf.tape) {                         /* let go: back to the mix over 10 ms */
                ts.fade += 1.0f / (0.01f * SR);
                if (ts.fade >= 1.0f) { ts.on = 0; ts.fade = 0.0f; }
                a += (l[i] - a) * ts.fade;
                b += (r[i] - b) * ts.fade;
            }
            l[i] = a;
            r[i] = b;
        }
    }
}
