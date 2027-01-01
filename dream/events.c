/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the lanes, and the notes they get. Every note any lane plays this block is an event here, at its sample:
 * the keys you play (queued by the main loop), the PAD and BASS following the chords, the ARP, the CHORD stabs, the
 * LEAD's hook. The first core makes the list before the block is rendered; then each lane renders its own voices,
 * meeting its events on the way (one lane on one core, so no voice is touched by both). Included by app.c, early. */

enum { LN_CHORD, LN_PAD, LN_BASS, LN_ARP, LN_LEAD, LN_DRUM, NLANE };
#define NML 5                                        /* the melodic lanes: CHORD .. LEAD (the drums have their own) */

typedef struct {
    uint16_t at;                                     /* its sample in the block */
    uint8_t lane, on;                                /* on: 1 a note, 0 let it go, 2 every note of the lane lets go */
    int8_t note;
    float vel;
    int32_t gate;                                    /* samples it is held (<0: until let go) */
} lev_t;
#define NLEV 128
static lev_t lev[NLEV] PLAT_POOL;
static int lev_n;

static void lev_add(uint32_t at, int lane, int on, int note, float vel, int32_t gate)
{
    lev_t *e;
    int i;
    if (lev_n >= NLEV) return;
    i = lev_n++;                                     /* in time order: later ones move along */
    while (i > 0 && lev[i - 1].at > at) { lev[i] = lev[i - 1]; i--; }
    e = &lev[i];
    e->at = (uint16_t)at; e->lane = (uint8_t)lane; e->on = (uint8_t)on; e->note = (int8_t)note; e->vel = vel; e->gate = gate;
}

/* the main loop's notes: a key on a lane (on 1, off 0), played at the next block's start */
#define NLKQ 48
static volatile struct { uint8_t lane, on; int8_t note; } lkq[NLKQ];
static volatile uint8_t lkq_w, lkq_r;
static void lane_live(int lane, int note, int on)
{
    uint8_t w = lkq_w, nx = (uint8_t)((w + 1u) % NLKQ);
    if (nx == lkq_r) return;                         /* full: dropped */
    lkq[w].lane = (uint8_t)lane; lkq[w].on = (uint8_t)on; lkq[w].note = (int8_t)note;
    lkq_w = nx;
}
static uint32_t live_quiet[NML] = {999, 999, 999, 999, 999};   /* steps since you last played a lane (the LEAD's hook waits) */
static uint8_t live_held[NML];                       /* keys held on a lane now */

/* the live notes into this block's events (first core, at the block's start): each through live_note (clips.c: the
 * CHORD lane's chords, the ARP's keys, recording) */
static void live_note(int l, int note, int on);
static void lev_live(void)
{
    while (lkq_r != lkq_w) {
        uint8_t r = lkq_r;
        int l = lkq[r].lane;
        if (l < NML) {
            live_note(l, lkq[r].note, lkq[r].on);
            if (lkq[r].on) live_held[l]++; else if (live_held[l]) live_held[l]--;
            live_quiet[l] = 0;
        }
        lkq_r = (uint8_t)((r + 1u) % NLKQ);
    }
}

/* what a lane follows the chords with, held: so the next chord (or a stop) can let it go */
static int8_t fol_note[NML][6];
static uint8_t fol_n[NML];
static void fol_release(uint32_t at, int l)
{
    for (int i = 0; i < fol_n[l]; i++) lev_add(at, l, 0, fol_note[l][i], 0.0f, 0);
    fol_n[l] = 0;
}
/* a lane plays these notes now (what it held lets go first); gate <0: held until the next */
static void fol_play(uint32_t at, int l, const int8_t *notes, int n, float vel, int32_t gate)
{
    fol_release(at, l);
    for (int i = 0; i < n && i < 6; i++) {
        lev_add(at, l, 1, notes[i], vel, gate);
        if (gate < 0) fol_note[l][fol_n[l]++] = notes[i];
    }
}
