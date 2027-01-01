/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the lanes. Six lanes, each a part of the song with its notes, its sound and its mix: CHORD (the
 * harmony and its stabs), PAD, BASS, ARP, LEAD, DRUM. Each melodic lane plays one of two engines, ANALOG (va.c) or
 * FM (keys.c), with its own patch for each (switching keeps both), its own voices and its own chorus; the presets
 * to start from are here. This file: their names, mute bits, pans, sounds, and where each keeps its level, its sends
 * and its rhythm; applying a lane's events and rendering it. Included by app.c, after the engines and the FX. */

static const char *const LANE_NAME[NLANE] = {"CHORD", "PAD", "BASS", "ARP", "LEAD", "DRUM"};
static const uint8_t LANE_BIT[NLANE] = {M_CHD, M_PAD, M_BAS, M_ARP, M_LED, M_DRM};
static const uint8_t lane_pan_default[NLANE] = {42, 50, 50, 60, 50, 50};
static uint8_t lane_pan[NLANE] = {42, 50, 50, 60, 50, 50};   /* 0 left .. 50 middle .. 100 right */
static uint8_t lane_sel = LN_LEAD;                  /* the lane the keys and the pages are on */

/* ------------------------------------------------------------- the sounds */
enum { E_ANALOG, E_FM, NENG };
static const char *const ENG_NAME2[NENG] = {"ANALOG", "FM"};
static uint8_t lane_eng[NML];                       /* each melodic lane's engine */
static va_patch_t lane_va[NML];                     /* its ANALOG patch */
static fm_patch_t lane_fm[NML];                     /* its FM patch */
static uint8_t lane_pn[NML][NENG];                  /* each engine's patch: the preset it started from (for its name) */
static uint8_t lane_edited[NML][NENG];              /* and whether it has changed since */
#define LPN(l) lane_pn[l][lane_eng[l] % NENG]
#define LEDIT(l) lane_edited[l][lane_eng[l] % NENG]
static const uint8_t LANE_MAXV[NML] = {4, 6, 4, 4, 4};   /* the voices each lane may use (a unison note takes several) */

/* the ANALOG presets. Per control page: OSC 1 (wave, octave, width, PWM), OSC 2 (wave, semi, fine, sync), MIX (osc 1,
 * osc 2, sub, noise), FILTER (cutoff, reso, type, drive), FILTER ENV (ADSR), MOD (env, key, velo, LFO fade-in), AMP
 * (ADSR), LFO (rate, shape, to, depth), VOICE (mode, glide, unison, spread), COLOUR (chorus, drift, vintage, level).
 * Waves: 0 saw 1 pulse 2 tri 3 sine 4 noise; octave 2 = as played; semi 24 = unison; fine 50 = in tune; types: 0 LP24
 * 1 LP12 2 BP 3 HP; LFO to: 0 pitch 1 PWM 2 filter 3 amp; modes: 0 poly 1 mono 2 legato; unison: 0..3 = 1..4 voices */
#define NVAPS 16
static const struct { const char *name; va_patch_t p; } VAPS[NVAPS] = {
    {"JUNO PAD",      {{1, 2, 10, 55,  0, 24, 56, 0,  70, 55, 35, 0,  46, 15, 0, 10,  70, 75, 60, 80,  62, 40, 10, 60,  70, 70, 85, 82,  40, 1, 0, 0,   0, 0, 0, 30,  2, 35, 25, 70}}},
    {"DREAM STRINGS", {{0, 2, 0, 0,    0, 24, 58, 0,  80, 80, 0, 3,   52, 10, 1, 0,   80, 80, 70, 85,  56, 30, 0, 50,   80, 75, 90, 85,  35, 0, 0, 0,   0, 0, 1, 45,  3, 45, 30, 65}}},
    {"GLASS PAD",     {{2, 3, 0, 0,    3, 36, 52, 0,  70, 40, 0, 10,  70, 20, 0, 0,   60, 80, 50, 80,  55, 50, 0, 50,   75, 80, 85, 85,  45, 0, 2, 25,  0, 0, 1, 40,  1, 30, 20, 65}}},
    {"MOOG BASS",     {{0, 2, 20, 0,   1, 24, 48, 0,  80, 45, 60, 0,  28, 50, 0, 35,  0, 40, 15, 25,   82, 45, 40, 0,   0, 45, 75, 15,   50, 0, 0, 0,   1, 0, 0, 0,   0, 15, 25, 80}}},
    {"PULSE 8THS",    {{1, 2, 40, 0,   0, 24, 52, 0,  60, 60, 40, 0,  32, 35, 1, 20,  0, 38, 10, 20,   78, 40, 50, 0,   0, 40, 60, 12,   50, 0, 0, 0,   1, 0, 0, 0,   0, 10, 20, 80}}},
    {"SUB BASS",      {{3, 2, 0, 0,    2, 24, 50, 0,  90, 30, 40, 0,  40, 0, 1, 15,   0, 40, 40, 30,   55, 0, 0, 0,     2, 60, 85, 20,   50, 0, 0, 0,   2, 25, 0, 0,  0, 5, 10, 85}}},
    {"NEON SAW",      {{0, 2, 0, 0,    0, 24, 57, 0,  80, 70, 20, 0,  55, 25, 0, 25,  2, 60, 70, 40,   66, 40, 30, 15,  3, 60, 75, 45,   78, 0, 0, 8,   2, 30, 1, 40,  2, 25, 15, 75}}},
    {"PWM LEAD",      {{1, 2, 30, 50,  1, 36, 50, 0,  80, 25, 0, 0,   60, 20, 1, 10,  2, 55, 60, 40,   60, 40, 20, 15,  3, 55, 85, 40,   78, 0, 0, 8,   2, 25, 0, 0,  1, 20, 10, 72}}},
    {"SOFT WHISTLE",  {{2, 3, 0, 0,    3, 24, 50, 0,  70, 50, 0, 12,  75, 0, 1, 0,    40, 50, 40, 50,  50, 0, 0, 20,    60, 50, 90, 55,  78, 0, 0, 10,  2, 20, 0, 0,  0, 15, 10, 75}}},
    {"SYNC LEAD",     {{0, 2, 0, 0,    0, 43, 50, 1,  20, 90, 0, 0,   70, 30, 0, 40,  0, 55, 50, 30,   60, 40, 30, 15,  2, 50, 80, 30,   78, 0, 0, 8,   2, 20, 0, 0,  0, 10, 30, 70}}},
    {"VOX SAX",       {{1, 2, 70, 10,  0, 24, 52, 0,  70, 40, 0, 18,  52, 45, 2, 45,  35, 50, 60, 35,  62, 30, 60, 15,  40, 50, 85, 35,  76, 0, 0, 12,  2, 20, 0, 0,  0, 25, 30, 75}}},
    {"OCT PLUCK",     {{0, 2, 0, 0,    0, 36, 51, 0,  80, 55, 0, 0,   30, 30, 0, 10,  0, 48, 0, 40,    85, 40, 40, 0,   0, 55, 0, 45,    50, 0, 0, 0,   0, 0, 0, 0,   1, 10, 10, 75}}},
    {"POLY STAB",     {{0, 2, 0, 0,    0, 24, 56, 0,  75, 70, 15, 0,  40, 25, 0, 15,  0, 50, 20, 40,   75, 40, 40, 0,   2, 50, 40, 40,   50, 0, 0, 0,   0, 0, 0, 0,   1, 25, 20, 70}}},
    {"BRASS STAB",    {{0, 2, 0, 0,    0, 24, 54, 0,  80, 70, 0, 0,   38, 15, 0, 20,  30, 55, 50, 40,  72, 40, 50, 0,   20, 50, 80, 40,  78, 0, 0, 10,  0, 0, 0, 0,   1, 20, 15, 70}}},
    {"ARP PLUCK",     {{1, 2, 40, 0,   0, 36, 50, 0,  70, 30, 0, 0,   40, 35, 0, 0,   0, 45, 0, 30,    78, 50, 40, 0,   0, 50, 0, 45,    50, 0, 0, 0,   0, 0, 0, 0,   2, 10, 10, 70}}},
    {"CRYSTAL ARP",   {{3, 3, 0, 0,    2, 43, 50, 0,  70, 40, 0, 0,   80, 0, 1, 0,    0, 50, 30, 50,   50, 0, 0, 0,     0, 55, 20, 60,   50, 0, 0, 0,   0, 0, 0, 0,   2, 10, 10, 70}}},
};
static const char *lane_preset_name(int l) { return lane_eng[l] == E_FM ? KP[LPN(l) % NKP].name : VAPS[LPN(l) % NVAPS].name; }
static int lane_npreset(int l) { return lane_eng[l] == E_FM ? NKP : NVAPS; }
static void lane_load_preset(int l, int i)          /* a preset into the lane's patch for its engine */
{
    if (lane_eng[l] == E_FM) { i = clamp(i, 0, NKP - 1); fm_from_kp(&lane_fm[l], i); }
    else { i = clamp(i, 0, NVAPS - 1); lane_va[l] = VAPS[i].p; }
    LPN(l) = (uint8_t)i;
    LEDIT(l) = 0;
}
static int name_is(const char *a, const char *b)    /* the device has no strcmp */
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}
static int va_preset(const char *name) { for (int i = 0; i < NVAPS; i++) if (name_is(VAPS[i].name, name)) return i; return 0; }
static int fm_preset(const char *name) { for (int i = 0; i < NKP; i++) if (name_is(KP[i].name, name)) return i; return 0; }

/* a lane's sound at the start: CHORD a Rhodes, PAD the Juno pad, BASS the Moog bass, ARP a glass EP, LEAD the neon saw.
 * Each lane's other engine starts from a sound that suits it too */
static void lanes_sound_defaults(void)
{
    static const char *const VA0[NML] = {"POLY STAB", "JUNO PAD", "MOOG BASS", "ARP PLUCK", "NEON SAW"};
    static const char *const FM0[NML] = {"DX RHODES", "FM PAD", "DX BASS", "GLASS EP", "PLUCK"};
    static const uint8_t ENG0[NML] = {E_FM, E_ANALOG, E_ANALOG, E_FM, E_ANALOG};
    for (int l = 0; l < NML; l++) {
        lane_eng[l] = E_ANALOG; lane_load_preset(l, va_preset(VA0[l]));
        lane_eng[l] = E_FM; lane_load_preset(l, fm_preset(FM0[l]));
        lane_eng[l] = ENG0[l];
    }
    lane_fm[LN_CHORD].p[FP_LEVEL] = 55;
}
/* the control i of a lane's patch for its engine, and how many it has */
static uint8_t *lane_ctl(int l, int i) { return lane_eng[l] == E_FM ? &lane_fm[l].p[i % NFP] : &lane_va[l].p[i % NVP]; }
static const vparam_t *lane_ctl_desc(int l, int i) { return lane_eng[l] == E_FM ? &FPD[i % NFP] : &VP[i % NVP]; }
static int lane_nctl(int l) { return lane_eng[l] == E_FM ? NFP : NVP; }
static const char *lane_page_name(int l, int pg) { return lane_eng[l] == E_FM ? FPAGE_NAME[pg % NFPAGE] : VPAGE_NAME[pg % NVPAGE]; }

/* ------------------------------------------------------------- the render */
#define LCH_N 512
static float lch_buf[NML][LCH_N] PLAT_POOL;                   /* each lane's chorus (ANALOG's COLOUR: I, II, I+II) */
static uint32_t lch_w[NML];
static float lch_ph[NML];
static float lane_scope[NML][120] PLAT_POOL;                  /* each lane's sound, the last of it (the SOUND page's scope) */

static void lane_apply(int l, const lev_t *e)
{
    if (e->on == 2) { va_lane_off(l); fm_lane_off(l); return; }
    if (lane_eng[l] == E_FM) { if (e->on) fm_on(&lane_fm[l], l, e->note, e->vel, e->gate, LANE_MAXV[l]); else fm_off(l, e->note); }
    else if (e->on) va_on(&lane_va[l], l, e->note, e->vel, e->gate, LANE_MAXV[l]);
    else va_off(l, e->note);
    if (e->on) { /* (activity for HOME's lights: the followers count theirs) */ }
}
static void lane_part(int l, float *ol, float *or_, uint32_t n)
{
    va_render(&lane_va[l], l, ol, or_, n);           /* both engines: one switched away from rings out */
    fm_render(&lane_fm[l], l, ol, or_, n);
}
/* a melodic lane's block into l[], r[] (zeroed here): its voices meeting its events, then its chorus */
static void lane_render(int l, float *ol, float *or_, uint32_t n)
{
    uint32_t i = 0;
    for (uint32_t k = 0; k < n; k++) ol[k] = or_[k] = 0.0f;
    for (int e = 0; e < lev_n; e++) {
        if (lev[e].lane != l) continue;
        if (lev[e].at > i) { lane_part(l, ol + i, or_ + i, lev[e].at - i); i = lev[e].at; }
        lane_apply(l, &lev[e]);
    }
    if (n > i) lane_part(l, ol + i, or_ + i, n - i);
    {   /* the chorus (ANALOG's): a delay swept one way left, the other right, Juno-style */
        int ch = lane_eng[l] == E_ANALOG ? lane_va[l].p[VP_CHORUS] & 3 : 0;
        float *b = lch_buf[l], chp = lch_ph[l];
        uint32_t w = lch_w[l];
        if (ch) {
            const float rate = (ch == 1 ? 0.51f : ch == 2 ? 0.83f : 1.9f) / SR, dep = (ch == 3 ? 0.0011f : 0.0019f) * SR;
            for (uint32_t k = 0; k < n; k++) {
                float tri, pl, pr, wl, wr, f;
                uint32_t il, ir;
                b[w] = 0.5f * (ol[k] + or_[k]);
                chp += rate; if (chp >= 1.0f) chp -= 1.0f;
                tri = chp < 0.5f ? 4.0f * chp - 1.0f : 3.0f - 4.0f * chp;
                pl = (float)(w + LCH_N) - (154.0f + tri * dep);
                pr = (float)(w + LCH_N) - (154.0f - tri * dep);
                il = (uint32_t)pl; ir = (uint32_t)pr;
                f = pl - (float)il;
                wl = b[il & (LCH_N - 1u)] + (b[(il + 1u) & (LCH_N - 1u)] - b[il & (LCH_N - 1u)]) * f;
                f = pr - (float)ir;
                wr = b[ir & (LCH_N - 1u)] + (b[(ir + 1u) & (LCH_N - 1u)] - b[ir & (LCH_N - 1u)]) * f;
                ol[k] = 0.62f * (ol[k] + wl);
                or_[k] = 0.62f * (or_[k] + wr);
                w = (w + 1u) & (LCH_N - 1u);
            }
            lch_w[l] = w; lch_ph[l] = chp;
        }
    }
    for (uint32_t k = 0; k < 120 && 2u * k < n; k++) lane_scope[l][k] = ol[2u * k] + or_[2u * k];
}
static int lane_voices(int l) { return va_voices(l) + fm_voices(l); }
static int lane_note(int l)                          /* the newest note a lane holds (not letting go), else -1 */
{
    int n = -1; uint32_t best = 0;
    for (int i = 0; i < NVL; i++) { const vav_t *v = &va_v[l][i]; if (v->note >= 0 && v->ast < 3 && (n < 0 || v->age >= best)) { n = v->note; best = v->age; } }
    for (int i = 0; i < NFV; i++) { const kvoice_t *v = &kv[l][i]; if (v->note >= 0 && v->st[0] < 3 && (n < 0 || v->age >= best)) { n = v->note; best = v->age; } }
    return n;
}

/* its level (0..100): its patch's LEVEL (the drums: their level) */
static uint8_t *lane_level(int l)
{
    if (l >= NML) return &drm.level;
    return lane_eng[l] == E_FM ? &lane_fm[l].p[FP_LEVEL] : &lane_va[l].p[VP_LEVEL];
}

/* its delay (rev = 0) or reverb (rev = 1) send, in the FX's table */
static uint8_t *lane_send(int l, int rev)
{
    static const uint8_t D[NLANE] = {FX_CHD_D, FX_PAD_D, FX_BAS_D, FX_KEY_D, FX_LED_D, FX_DRM_D};
    static const uint8_t R[NLANE] = {FX_CHD_R, FX_PAD_R, FX_BAS_R, FX_KEY_R, FX_LED_R, FX_DRM_R};
    return &fxp[rev ? R[l] : D[l]];
}

/* its rhythm: how many there are, which plays, its name (none for the LEAD: its notes are its own) */
static int lane_npat(int l)
{
    switch (l) {
    case LN_CHORD: return NCPAT;
    case LN_PAD: return NRPAT;
    case LN_BASS: return NBPAT;
    case LN_ARP: return NAM;
    case LN_DRUM: return NGROOVE;
    default: return 0;
    }
}
static int lane_pat(int l)
{
    switch (l) {
    case LN_CHORD: return cpat;
    case LN_PAD: return arr.rpat;
    case LN_BASS: return arr.bpat;
    case LN_ARP: return arp.mode;
    case LN_DRUM: return tempo.groove;
    default: return 0;
    }
}
static const char *lane_pat_name(int l, int i)
{
    switch (l) {
    case LN_CHORD: return CPAT[i % NCPAT].name;
    case LN_PAD: return RPAT[i % NRPAT].name;
    case LN_BASS: return BPAT[i % NBPAT].name;
    case LN_ARP: return AM_NAME[i % NAM];
    case LN_DRUM: return GROOVE[i % NGROOVE].name;
    default: return "OWN NOTES";
    }
}
static void lane_set_pat(int l, int i)
{
    int n = lane_npat(l);
    if (!n) return;
    i = clamp(i, 0, n - 1);
    switch (l) {
    case LN_CHORD: cpat = (uint8_t)i; break;
    case LN_PAD: arr.rpat = (uint8_t)i; break;
    case LN_BASS: arr.bpat = (uint8_t)i; break;
    case LN_ARP: arp.mode = (uint8_t)i; break;
    case LN_DRUM: groove_load(i); break;
    default: break;
    }
}

/* is it heard (its mute, and the solo) */
static int lane_heard(int l) { return !(amutes & LANE_BIT[l]); }
