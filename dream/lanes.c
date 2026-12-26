/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M: the lanes. Six lanes, each a part of the song with its notes, its sound and its mix: CHORD (the
 * harmony and its stabs), PAD, BASS, ARP, LEAD, DRUM. This is what they have in common: their names, mute bits,
 * pans, and where each keeps its level, its sends and its rhythm (each engine keeps its own; the lane pages reach
 * them through here). Included by app.c, after the engines and the FX. */

enum { LN_CHORD, LN_PAD, LN_BASS, LN_ARP, LN_LEAD, LN_DRUM, NLANE };
static const char *const LANE_NAME[NLANE] = {"CHORD", "PAD", "BASS", "ARP", "LEAD", "DRUM"};
static const uint8_t LANE_BIT[NLANE] = {M_CHD, M_PAD, M_BAS, M_ARP, M_LED, M_DRM};
static const uint8_t lane_pan_default[NLANE] = {42, 50, 50, 60, 50, 50};
static uint8_t lane_pan[NLANE] = {42, 50, 50, 60, 50, 50};   /* 0 left .. 50 middle .. 100 right */
static const uint8_t kyc_default[NKY] = {45, 55, 50, 30, 10, 0, 60, 55};
static uint8_t lane_sel = LN_LEAD;                  /* the lane the keys and the pages are on */

/* its level (0..100), where its engine keeps it */
static uint8_t *lane_level(int l)
{
    switch (l) {
    case LN_CHORD: return &kyc[KY_LEVEL];
    case LN_PAD: return &pd[PD_LEVEL];
    case LN_BASS: return &bs[BS_LEVEL];
    case LN_ARP: return &ky[KY_LEVEL];
    case LN_LEAD: return &ld[LD_LEVEL];
    default: return &drm.level;
    }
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
