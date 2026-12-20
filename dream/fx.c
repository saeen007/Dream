/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: the FX bus (the first core, after the parts are mixed).
 * DELAY: a ping-pong tape delay synced to the tempo, at half rate (darker, half the memory), each repeat darkened and
 *        softly saturated; when its time changes it glides like tape.
 * REVERB: a four-line feedback delay network at half rate, a Hadamard mix, damped in the loop, with pre-delay.
 * TAPE: on the master: soft saturation, wow and flutter (a short swept delay), hiss, and the top rolled off.
 * Each part sends to the delay and the reverb; NIGHT opens the returns together. Included by app.c. */

enum { FX_DTIME, FX_DFB, FX_DTONE, FX_DMIX, FX_RSIZE, FX_RDAMP, FX_RPRE, FX_RMIX, FX_DRIVE, FX_WOW, FX_HISS, FX_AGE,
       FX_PAD_D, FX_PAD_R, FX_DRM_D, FX_DRM_R, FX_BAS_D, FX_BAS_R, FX_KEY_D, FX_KEY_R, FX_NIGHT, FX_D2R, FX_WIDTH, FX_X,
       FX_LED_D, FX_LED_R, FX_X2, FX_X3, NFX };
#define NFX_V1 24                                 /* (the FX a version-1 song keeps)*/
static const char *const FX_NAME[NFX] = {"TIME", "FEEDBK", "TONE", "MIX", "SIZE", "DAMP", "PRE", "MIX", "DRIVE", "WOW",
                                         "HISS", "AGE", "PAD D", "PAD R", "DRM D", "DRM R", "BAS D", "BAS R", "ARP D", "ARP R",
                                         "NIGHT", "D>REV", "WIDTH", "-", "LEAD D", "LEAD R", "-", "-"};
#define NFXPAGE 7
static const char *const FX_PAGE[NFXPAGE] = {"DELAY", "REVERB", "TAPE", "SENDS", "SENDS 2", "MASTER", "SENDS 3"};
static uint8_t fxp[NFX] = {2, 40, 45, 45, 70, 55, 30, 45, 25, 20, 0, 30, 25, 55, 10, 30, 0, 5, 35, 45, 40, 40, 55, 0, 30, 40, 0, 0};
#define NDTIME 6
static const char *const DTIME_NAME[NDTIME] = {"1/16", "1/8", "1/8.", "1/4", "1/4.", "1/2"};
static const float DTIME_BEATS[NDTIME] = {0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};

#define HSR (SR * 0.5f)
#define DY_N 26460                                    /* a side, at half rate: 1.2 s */
static int16_t dy_l[DY_N] PLAT_POOL, dy_r[DY_N] PLAT_POOL;
#define RV_L 3900                                     /* the longest reverb line, at half rate */
static float rv_m[4][RV_L] PLAT_POOL;
#define RV_PRE 1800                                   /* 80 ms of pre-delay at half rate */
static float rv_pb[RV_PRE] PLAT_POOL;
#define WF_N 512                                      /* the tape's swept delay: 11 ms */
static float wf_l[WF_N], wf_r[WF_N];

static struct {
    uint32_t dw, rw[4], pw, ww;                       /* write places */
    float dtime, dlp[2];                              /* the delay's time now (half-rate samples, gliding), its tone */
    float rlp[4];                                     /* the reverb lines' damping */
    float half_in[2];                                 /* the input's first half-rate sample (pairs) */
    float hold_d[2], hold_r[2], prev_d[2], prev_r[2]; /* the half-rate outputs, held and interpolated */
    int phase;                                        /* 0 / 1: which sample of a pair */
    float wow, flut, tlp[2], hp[2];
    uint32_t rng;
    float in_l;                                       /* the reverb send's first of a pair */
} fx = {0, {0, 0, 0, 0}, 0, 0, 16000.0f, {0, 0}, {0, 0, 0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, 0, 0, 0, {0, 0}, {0, 0}, 0x1234567u, 0};
static const int RV_LEN[4] = {1187, 1621, 1999, 2593};
static float scope_lr[2][96];                         /* the master, for the FX page's vectorscope */
static uint32_t scope_m;

static void fx_init(void)
{
    for (int i = 0; i < DY_N; i++) dy_l[i] = dy_r[i] = 0;
    for (int k = 0; k < 4; k++) for (int i = 0; i < RV_L; i++) rv_m[k][i] = 0.0f;
    for (int i = 0; i < RV_PRE; i++) rv_pb[i] = 0.0f;
    for (int i = 0; i < WF_N; i++) wf_l[i] = wf_r[i] = 0.0f;
}

static inline float dz(float x) { return fm_fabsf(x) < 1e-15f ? 0.0f : x; }   /* (no denormals in the loops) */

/* the bus: the parts' dry sums (l, r), their delay and reverb sends (dl, dr, rv); out into l, r. n samples (even) */
static void fx_process(float *l, float *r, const float *dsl, const float *dsr, const float *rvs, uint32_t n)
{
    const float night = (float)fxp[FX_NIGHT] / 100.0f;
    const float dmix = (float)fxp[FX_DMIX] / 100.0f * (0.6f + 0.8f * night), rmix = (float)fxp[FX_RMIX] / 100.0f * (0.5f + 1.0f * night);
    const float fb = (float)fxp[FX_DFB] / 100.0f * 0.92f, d2r = (float)fxp[FX_D2R] / 100.0f * 0.5f;
    const float dtone = 0.08f + 0.7f * (float)fxp[FX_DTONE] / 100.0f;
    const float t60 = 0.8f + 7.0f * (float)fxp[FX_RSIZE] / 100.0f * (0.8f + 0.4f * night);
    const float size = 0.55f + 0.45f * (float)fxp[FX_RSIZE] / 100.0f;
    const float damp = 0.08f + 0.85f * (1.0f - (float)fxp[FX_RDAMP] / 100.0f);
    const uint32_t pre = 1u + (uint32_t)((float)fxp[FX_RPRE] / 100.0f * (float)(RV_PRE - 2));
    const float drive = 1.0f + (float)fxp[FX_DRIVE] / 100.0f * 3.0f, dnorm = 1.0f / (0.25f + 0.75f * drive);
    const float wow_d = (float)fxp[FX_WOW] / 100.0f * 22.0f, hiss = (float)fxp[FX_HISS] / 100.0f * 0.006f;
    const float width = (float)fxp[FX_WIDTH] / 50.0f;
    const float age = 1.0f - fm_expf(-6.2831853f * (18000.0f - 15000.0f * (float)fxp[FX_AGE] / 100.0f * (0.7f + 0.3f * night)) / SR);
    float target, rg[4];
    int len[4];
    /* the delay's time: synced to the tempo, at most 1.2 s */
    target = fm_minf(DTIME_BEATS[fxp[FX_DTIME] % NDTIME] * 60.0f / (float)tempo.bpm * HSR, (float)(DY_N - 4));
    for (int k = 0; k < 4; k++) {
        len[k] = (int)((float)RV_LEN[k] * size * 1.5f);
        if (len[k] > RV_L - 1) len[k] = RV_L - 1;
        rg[k] = fm_powf(10.0f, -3.0f * (float)len[k] / (t60 * HSR)) * 0.5f;   /* the Hadamard's 1/2 folded in */
    }
    for (uint32_t i = 0; i < n; i++) {
        float ol, or_;
        if (fx.phase == 0) {                           /* the first of a pair: keep its input, sound halfway between */
            fx.half_in[0] = dsl[i]; fx.half_in[1] = dsr[i]; fx.in_l = rvs[i];
            ol = 0.5f * (fx.prev_d[0] + fx.hold_d[0]) * dmix + 0.5f * (fx.prev_r[0] + fx.hold_r[0]) * rmix;
            or_ = 0.5f * (fx.prev_d[1] + fx.hold_d[1]) * dmix + 0.5f * (fx.prev_r[1] + fx.hold_r[1]) * rmix;
            fx.phase = 1;
        } else {                                       /* the second: run the half-rate effects once */
            float inl = 0.5f * (fx.half_in[0] + dsl[i]), inr = 0.5f * (fx.half_in[1] + dsr[i]);
            float rin = 0.5f * (fx.in_l + rvs[i]);
            float rp, rd, rdl, rdr, frac, a, b, c, d, x[4];
            uint32_t ip;
            /* the delay: the read point glides to the time (tape), the repeats cross sides */
            fx.dtime += (target - fx.dtime) * 0.0004f;
            rp = (float)(fx.dw + DY_N) - fx.dtime;
            ip = (uint32_t)rp;
            frac = rp - (float)ip;
            rdl = ((float)dy_l[ip % DY_N] + ((float)dy_l[(ip + 1u) % DY_N] - (float)dy_l[ip % DY_N]) * frac) * (1.0f / 32767.0f);
            rdr = ((float)dy_r[ip % DY_N] + ((float)dy_r[(ip + 1u) % DY_N] - (float)dy_r[ip % DY_N]) * frac) * (1.0f / 32767.0f);
            fx.dlp[0] = dz(fx.dlp[0] + (rdl - fx.dlp[0]) * dtone);
            fx.dlp[1] = dz(fx.dlp[1] + (rdr - fx.dlp[1]) * dtone);
            dy_l[fx.dw] = (int16_t)(soft(inl + fx.dlp[1] * fb) * 32000.0f);
            dy_r[fx.dw] = (int16_t)(soft(inr * 0.3f + fx.dlp[0] * fb) * 32000.0f);
            fx.dw = (fx.dw + 1u) % DY_N;
            /* the reverb: pre-delay, then four lines mixed by a Hadamard matrix, damped */
            rv_pb[fx.pw] = rin + d2r * 0.5f * (fx.dlp[0] + fx.dlp[1]);
            rd = rv_pb[(fx.pw + RV_PRE - pre) % RV_PRE];
            fx.pw = (fx.pw + 1u) % RV_PRE;
            for (int k = 0; k < 4; k++) {
                uint32_t rr = (fx.rw[k] + (uint32_t)RV_L - (uint32_t)len[k]) % RV_L;
                fx.rlp[k] = dz(fx.rlp[k] + (rv_m[k][rr] - fx.rlp[k]) * damp);
                x[k] = fx.rlp[k];
            }
            a = x[0] + x[1]; b = x[0] - x[1]; c = x[2] + x[3]; d = x[2] - x[3];
            rv_m[0][fx.rw[0]] = dz((a + c) * rg[0] + rd);
            rv_m[1][fx.rw[1]] = dz((b + d) * rg[1] - rd * 0.7f);
            rv_m[2][fx.rw[2]] = dz((a - c) * rg[2] + rd * 0.5f);
            rv_m[3][fx.rw[3]] = dz((b - d) * rg[3]);
            for (int k = 0; k < 4; k++) fx.rw[k] = (fx.rw[k] + 1u) % RV_L;
            fx.prev_d[0] = fx.hold_d[0]; fx.prev_d[1] = fx.hold_d[1];   /* the step before sounds now, the new one next */
            fx.prev_r[0] = fx.hold_r[0]; fx.prev_r[1] = fx.hold_r[1];
            fx.hold_d[0] = fx.dlp[0]; fx.hold_d[1] = fx.dlp[1];
            fx.hold_r[0] = x[0] + x[2] * 0.6f; fx.hold_r[1] = x[1] + x[3] * 0.6f;
            ol = fx.prev_d[0] * dmix + fx.prev_r[0] * rmix;
            or_ = fx.prev_d[1] * dmix + fx.prev_r[1] * rmix;
            fx.phase = 0;
        }
        l[i] += ol;
        r[i] += or_;
    }
    /* the tape: saturation, wow and flutter, hiss, the top rolled off */
    for (uint32_t i = 0; i < n; i++) {
        float a = soft(l[i] * drive) * dnorm, b = soft(r[i] * drive) * dnorm, rp, fr, nz;
        uint32_t ip;
        fx.wow += 0.55f / SR; if (fx.wow >= 1.0f) fx.wow -= 1.0f;
        fx.flut += 6.3f / SR; if (fx.flut >= 1.0f) fx.flut -= 1.0f;
        wf_l[fx.ww] = a; wf_r[fx.ww] = b;
        rp = (float)(fx.ww + WF_N) - (24.0f + wow_d * (sin01(fx.wow) + 0.12f * sin01(fx.flut)) + wow_d);
        ip = (uint32_t)rp;
        fr = rp - (float)ip;
        a = wf_l[ip & (WF_N - 1u)] + (wf_l[(ip + 1u) & (WF_N - 1u)] - wf_l[ip & (WF_N - 1u)]) * fr;
        b = wf_r[ip & (WF_N - 1u)] + (wf_r[(ip + 1u) & (WF_N - 1u)] - wf_r[ip & (WF_N - 1u)]) * fr;
        fx.ww = (fx.ww + 1u) & (WF_N - 1u);
        fx.rng ^= fx.rng << 13; fx.rng ^= fx.rng >> 17; fx.rng ^= fx.rng << 5;
        nz = (float)(int32_t)fx.rng * (1.0f / 2147483648.0f) * hiss;
        fx.hp[0] += (nz - fx.hp[0]) * 0.3f;            /* the hiss: its top half */
        fx.tlp[0] = dz(fx.tlp[0] + (a + nz - fx.hp[0] - fx.tlp[0]) * age);
        fx.tlp[1] = dz(fx.tlp[1] + (b + nz - fx.hp[0] - fx.tlp[1]) * age);
        {   /* the width: the sides against the middle */
            float m = 0.5f * (fx.tlp[0] + fx.tlp[1]), sd = 0.5f * (fx.tlp[0] - fx.tlp[1]) * width;
            l[i] = m + sd;
            r[i] = m - sd;
        }
        if ((i & 7u) == 0u) { scope_lr[0][scope_m % 96u] = l[i]; scope_lr[1][scope_m % 96u] = r[i]; scope_m++; }
    }
}
