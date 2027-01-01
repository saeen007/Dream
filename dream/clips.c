/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: clips. Nothing plays by itself: each melodic lane plays the notes you recorded into it, a loop of 1, 2
 * or 4 bars in each scene. The notes of every clip of the song share one pool (they are what a song saves), each note
 * a start step, a length in steps, a pitch and a velocity, tagged with its scene and lane.
 * Recording: REC records the selected lane while the song plays, quantised to the nearest step; each pass adds to
 * what is there (overdub); SEL + REC undoes the last recording. The CHORD lane keeps the key you pressed and plays the
 * chord of the key on it (diatonic, four notes at most); the ARP lane keeps the keys you held, and the arp walks them.
 * The drums record into their grid. Included by app.c, before song.c. */

#ifndef NSCENE
#define NSCENE 4
#endif
static volatile int8_t scene_cur;                    /* (song.c: the scene playing) */

#define NCLIPN 560                                   /* the song's notes, every clip's */
typedef struct { uint32_t w; } cn_t;                 /* start (7 bits) | length - 1 (7) | note (7) | lane (3) | scene (2) | velocity / 2 (6) */
static cn_t cn[NCLIPN];
static uint16_t ncn;
static uint8_t clen[NSCENE][NML];                    /* each clip's length in bars: 1, 2, 4 or 8 */
static uint8_t cn_fresh[NCLIPN];                     /* recorded ahead of the playhead: not played again this pass */

static inline int cn_st(const cn_t *c) { return (int)(c->w & 127u); }
static inline int cn_len(const cn_t *c) { return (int)(c->w >> 7 & 127u) + 1; }
static inline int cn_note(const cn_t *c) { return (int)(c->w >> 14 & 127u); }
static inline int cn_lane(const cn_t *c) { return (int)(c->w >> 21 & 7u); }
static inline int cn_scene(const cn_t *c) { return (int)(c->w >> 24 & 3u); }
static inline int cn_vel(const cn_t *c) { return (int)(c->w >> 26) * 2 + 1; }
static inline int clip_steps(int sc, int l) { int b = clen[sc & 3][l]; return (b == 2 || b == 4 || b == 8 ? b : 1) * NSTEP; }

static int clip_add(int sc, int l, int st, int len, int note, int vel)   /* its index, -1 when the pool is full */
{
    cn_t *c;
    if (ncn >= NCLIPN) return -1;
    c = &cn[ncn];
    c->w = (uint32_t)(st & 127) | (uint32_t)((len - 1) & 127) << 7 | (uint32_t)(note & 127) << 14 | (uint32_t)(l & 7) << 21
         | (uint32_t)(sc & 3) << 24 | (uint32_t)((vel >> 1) & 63) << 26;
    cn_fresh[ncn] = 0;
    return ncn++;
}
static void clip_set_len(int i, int len) { cn[i].w = (cn[i].w & ~(127u << 7)) | (uint32_t)((len - 1) & 127) << 7; }
static int clip_count(int sc, int l)
{
    int n = 0;
    for (int i = 0; i < ncn; i++) n += cn_scene(&cn[i]) == sc && cn_lane(&cn[i]) == l;
    return n;
}
static void clip_clear(int sc, int l)                /* a clip's notes out of the pool, the rest moved down */
{
    int j = 0;
    for (int i = 0; i < ncn; i++)
        if (!(cn_scene(&cn[i]) == sc && cn_lane(&cn[i]) == l)) { cn[j] = cn[i]; cn_fresh[j] = cn_fresh[i]; j++; }
    ncn = (uint16_t)j;
}
static void clips_defaults(void)
{
    ncn = 0;
    for (int s = 0; s < NSCENE; s++) for (int l = 0; l < NML; l++) clen[s][l] = 1;
}

/* ------------------------------------------------------------ the CHORD lane's key */
/* the key's chord in the song's key, from the key up (root position; four notes at most, a fifth dropped first) */
static int chord_of_key(int key, int8_t *out)
{
    chord_t c = diatonic(key % 12);
    int n = 0, nt = 0;
    while (nt < 5 && Q_IV[c.q][nt] >= 0) nt++;
    for (int i = 0; i < nt && n < 4; i++) {
        if (nt == 5 && Q_IV[c.q][i] == 7) continue;
        out[n++] = (int8_t)(key + Q_IV[c.q][i]);
    }
    return n;
}
/* the chords sounding from keys held (live), so letting a key go lets its chord go */
static struct { int8_t key, n, notes[4]; } chd_live[8];
static int8_t chd_clip[4], chd_nclip;               /* the chord a clip plays now (its notes until the next) */
/* one chord at a time: a new one lets the last go first (four voices hold one four-note chord; a key let go late, or
 * two recorded chords that overlap, would otherwise take each other's voices) */
static void chord_release_all(uint32_t at)
{
    for (int s = 0; s < 8; s++)
        if (chd_live[s].n) { for (int i = 0; i < chd_live[s].n; i++) lev_add(at, LN_CHORD, 0, chd_live[s].notes[i], 0.0f, 0); chd_live[s].n = 0; }
    for (int i = 0; i < chd_nclip; i++) lev_add(at, LN_CHORD, 0, chd_clip[i], 0.0f, 0);
    chd_nclip = 0;
}
static void chord_key_on(uint32_t at, int key, float vel, int32_t gate)
{
    int8_t nt[4];
    int n = chord_of_key(key, nt);
    chord_release_all(at);
    for (int i = 0; i < n; i++) lev_add(at, LN_CHORD, 1, nt[i], vel, gate);
    if (gate >= 0) { for (int i = 0; i < n; i++) chd_clip[i] = nt[i]; chd_nclip = (int8_t)n; }
    if (gate < 0)
        for (int s = 0; s < 8; s++)
            if (chd_live[s].n == 0) { chd_live[s].key = (int8_t)key; chd_live[s].n = (int8_t)n; for (int i = 0; i < n; i++) chd_live[s].notes[i] = nt[i]; break; }
}
static void chord_key_off(uint32_t at, int key)
{
    for (int s = 0; s < 8; s++)
        if (chd_live[s].n && chd_live[s].key == key) {
            for (int i = 0; i < chd_live[s].n; i++) lev_add(at, LN_CHORD, 0, chd_live[s].notes[i], 0.0f, 0);
            chd_live[s].n = 0;
        }
}

/* ------------------------------------------------------------------- the ARP's keys */
static int8_t arp_live[12];                          /* the keys held on the ARP lane now (while playing) */
static uint8_t arp_nlive;
static void arp_live_set(int note, int on)
{
    int j = 0;
    for (int i = 0; i < arp_nlive; i++) if (arp_live[i] != note) arp_live[j++] = arp_live[i];
    arp_nlive = (uint8_t)j;
    if (on && arp_nlive < 12) arp_live[arp_nlive++] = (int8_t)note;
}
static int arp_clip_held(uint32_t abs_step, int8_t *out, int max)   /* the ARP clip's notes held at a step */
{
    int sc = scene_cur & 3, L = clip_steps(sc, LN_ARP), k, n = 0;
    if (abs_step < clk_org) return 0;                /* the count-in */
    k = (int)((abs_step - clk_org) % (uint32_t)L);
    for (int i = 0; i < ncn && n < max; i++) {
        const cn_t *c = &cn[i];
        int d;
        if (cn_scene(c) != sc || cn_lane(c) != LN_ARP) continue;
        d = (k - cn_st(c) + L) % L;
        if (d < cn_len(c)) out[n++] = (int8_t)cn_note(c);
    }
    return n;
}

static int arp_sources(uint32_t abs_step, int8_t *out, int max)   /* keys.c's arp: what it walks */
{
    int n = 0;
    for (int i = 0; i < arp_nlive && n < max; i++) out[n++] = arp_live[i];
    return n + arp_clip_held(abs_step, out + n, max - n);
}

/* --------------------------------------------------------------------- recording */
static struct {
    volatile uint8_t on, lane;                       /* recording, and which lane */
    int16_t held[128];                               /* a key held while recording: its note's index + 1 */
    uint32_t held_q[128];                            /* and the step it started on (absolute) */
} rec;
static cn_t undo_cn[NCLIPN];                         /* the pool before the last recording (SEL + REC) */
static uint16_t undo_n;
static uint8_t undo_ok;

static void rec_start(int lane)                      /* the main loop */
{
    for (int i = 0; i < ncn; i++) undo_cn[i] = cn[i];
    undo_n = ncn; undo_ok = 1;
    for (int i = 0; i < 128; i++) rec.held[i] = 0;
    rec.lane = (uint8_t)lane;
    rec.on = 1;
}
static void rec_undo(void)                           /* the main loop (recording stopped first) */
{
    if (!undo_ok) return;
    for (int i = 0; i < undo_n; i++) { cn[i] = undo_cn[i]; cn_fresh[i] = 0; }
    ncn = undo_n;
    undo_ok = 0;
}
/* the render, in lev_live: a key on the lane recording */
static void rec_note(int l, int note, int on, float vel)
{
    int sc = scene_cur & 3, L = clip_steps(sc, l);
    float pos = clk_pos0;
    if (!rec.on || rec.lane != l || !clk.run || note < 0 || note > 127) return;
    if (on) {
        uint32_t q = pos + 0.5f > 0.0f ? (uint32_t)(pos + 0.5f) : 0u;
        int i;
        if (q < clk_org) return;                     /* the count-in: not recorded */
        i = clip_add(sc, l, (int)((q - clk_org) % (uint32_t)L), 1, note, (int)(vel * 127.0f));
        if (i < 0) return;
        cn_fresh[i] = q >= clk.steps;                /* its step is still to come this pass: it sounds live already */
        rec.held[note] = (int16_t)(i + 1);
        rec.held_q[note] = q;
    } else if (rec.held[note]) {
        int i = rec.held[note] - 1, len = (int)(pos - (float)rec.held_q[note] + 0.5f);
        clip_set_len(i, len < 1 ? 1 : len > L ? L : len);
        rec.held[note] = 0;
    }
}
static void rec_stop(void)                           /* keys still held: their notes end here */
{
    for (int n = 0; n < 128; n++) if (rec.held[n]) rec_note(rec.lane, n, 0, 0.0f);
    rec.on = 0;
}

/* the render, lev_live: a key on a lane (the main loop's queue) */
static void live_note(int l, int note, int on)
{
    if (l == LN_CHORD) { if (on) chord_key_on(0, note, 0.9f, -1); else chord_key_off(0, note); }
    else if (l == LN_ARP && clk.run) { arp_live_set(note, on); if (!on) lev_add(0, l, 0, note, 0.0f, 0); }   /* the arp walks it */
    else lev_add(0, l, on, note, 0.9f, -1);
    rec_note(l, note, on, 0.9f);
}

/* the main loop asks, the render does (so the pool changes only between blocks) */
static volatile uint8_t clip_req;                    /* 1 stop recording, 2 undo, 3 clear the lane's clip */
static volatile uint8_t clip_req_lane;
static void clip_requests(void)
{
    uint8_t r = clip_req;
    if (!r) return;
    if (rec.on) rec_stop();
    if (r == 2) rec_undo();
    if (r == 3) { clip_clear(scene_cur & 3, clip_req_lane); if (clip_req_lane == LN_ARP) arp_nlive = 0; }
    clip_req = 0;
}

/* --------------------------------------------------------------------- playing */
/* the first core, after lev_live: every clip's notes on this block's steps (the ARP's are the arp's to walk) */
static void clip_block(void)
{
    static const uint8_t BIT[NML] = {M_CHD, M_PAD, M_BAS, M_ARP, M_LED};
    int sc = scene_cur & 3;
    clip_requests();
    if (!clk.run) { if (rec.on) rec_stop(); arp_nlive = 0; return; }
    for (uint32_t e = 0; e < ev_n; e++) {
        uint32_t abs = ev_abs[e];
        int k[NML];
        float sl = step_len(abs);
        if (abs < clk_org) {                         /* the count-in: a click a beat, the first louder */
            if ((abs & 3u) == 0) drum_req[abs == 0 ? D_RIM : D_CH] = 1;
            continue;
        }
        for (int l = 0; l < NML; l++) k[l] = (int)((abs - clk_org) % (uint32_t)clip_steps(sc, l));
        for (int i = 0; i < ncn; i++) {
            const cn_t *c = &cn[i];
            int l = cn_lane(c);
            int32_t gate;
            float v;
            if (cn_scene(c) != sc || l >= NML || l == LN_ARP || cn_st(c) != k[l]) continue;
            if (cn_fresh[i]) { cn_fresh[i] = 0; continue; }
            if (amutes & BIT[l]) continue;
            gate = (int32_t)(sl * (float)cn_len(c) * 0.96f);
            v = (float)cn_vel(c) * (1.0f / 127.0f);
            if (l == LN_CHORD) chord_key_on(ev_at[e], cn_note(c), v, gate);
            else lev_add(ev_at[e], l, 1, cn_note(c), v, gate);
            act_n[l == LN_CHORD ? 5 : l == LN_PAD ? 2 : l == LN_BASS ? 1 : 3]++;
        }
    }
}
