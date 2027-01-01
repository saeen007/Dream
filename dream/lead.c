/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the LEAD lane's hook (its sound is the lane's engine: lanes.c).
 * The hook: four bars of scale degrees for each scene (the default song writes one). On the beats a note that is not
 * in the chord playing moves to the nearest one that is, so a hook still fits after the chords, the key or a chord
 * key change. When you play the LEAD, the hook steps aside; it comes back a bar after you stop.
 * Included by app.c. */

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

/* --------------------------------------------------------- playing the hook */
/* a step: the hook's note, as an event (if the keyboard has been quiet a bar on the LEAD) */
static void lead_step(uint32_t at, uint32_t abs_step)
{
    uint32_t k = abs_step % LM_N, len = 1;
    int8_t v = lm[k];
    if (live_quiet[LN_LEAD] < 1000u) live_quiet[LN_LEAD]++;
    if ((amutes & M_LED) || live_held[LN_LEAD] > 0 || live_quiet[LN_LEAD] <= NSTEP) return;
    if (v == LM_TIE || v == LM_REST) return;
    while (len < 16u && lm[(k + len) % LM_N] == LM_TIE) len++;
    {
        int d = v;
        if ((k & 3u) == 0u) d = deg_fit(d, chord_pcs(chord_at(abs_step)));   /* on a beat: in the chord */
        lev_add(at, LN_LEAD, 1, lead_tonic() + deg_semi(d), (k & 3u) == 0 ? 0.9f : 0.8f, (int32_t)((float)len * step_len(abs_step) * 0.86f));
        act_n[3]++;
    }
}
static void lead_block(void)                      /* the first core, before the lanes render */
{
    for (uint32_t e = 0; e < ev_n; e++) lead_step(ev_at[e], ev_abs[e]);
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
