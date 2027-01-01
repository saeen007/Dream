/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the PAD and BASS lanes following the chord track. On each step: a new chord (on its step, or pushed
 * early) and the lanes' rhythms give note events (events.c): the PAD the chord voiced (voice_chord), in its rhythm
 * (held to the next, or stabbed); the BASS the chord's root, or its octave, in its pattern. Whatever engine the
 * lanes play. Also: the chords page hearing a slot (stopped), and what a stop or a mute lets go. Included by app.c. */

/* ----------------------------------------------------------- the controls */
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


static volatile uint8_t chord_now;                  /* the chord playing (or last played) */
static volatile int8_t audition_req = -1;           /* main loop: play this slot's chord now (stopped), -2 let go */
static uint8_t last_run;
static int8_t bass_root_now = 40;
static int8_t chord_notes[5];
static int chord_nn;

static void chord_take(int slot)                     /* a slot's chord ready to play: its voicing, its root */
{
    chord_nn = voice_chord(&hx.ch[slot], chord_notes);
    bass_root_now = (int8_t)bass_root(&hx.ch[slot]);
    chord_now = (uint8_t)slot;
}

static void follow_step(uint32_t at, uint32_t abs_step)
{
    uint32_t k = abs_step % NSTEP;
    char rc = RPAT[arr.rpat].s[k], bc = BPAT[arr.bpat].s[k];
    int pad_on = !(amutes & M_PAD) && arr.rpat != NRPAT - 1, bass_on = !(amutes & M_BAS) && arr.bpat != NBPAT - 1;
    {   /* a new chord: the pad takes it (held patterns), a held bass moves to its root */
        int c = chord_at(abs_step);
        if (abs_step == 0 || c != chord_now) {
            chord_take(c);
            if (rc != 'x' && pad_on && RPAT[arr.rpat].gate == 0) fol_play(at, LN_PAD, chord_notes, chord_nn, 0.8f, -1);
            if (bc != 'x' && bc != 'o' && bass_on && fol_n[LN_BASS]) { int8_t r = bass_root_now; fol_play(at, LN_BASS, &r, 1, 0.9f, -1); }
        }
    }
    if (rc == 'x' && pad_on) {
        int32_t g = RPAT[arr.rpat].gate ? (int32_t)(step_len(abs_step) * (float)RPAT[arr.rpat].gate / 100.0f) : -1;
        fol_play(at, LN_PAD, chord_notes, chord_nn, k == 0 ? 0.85f : 0.75f, g);
        act_n[2]++;
    }
    if ((bc == 'x' || bc == 'o') && bass_on) {
        int8_t note = (int8_t)(bass_root_now + (bc == 'o' ? 12 : 0));
        int held = BPAT[arr.bpat].s[(k + 1) % NSTEP] == '=';
        fol_play(at, LN_BASS, &note, 1, (k & 3) == 0 ? 0.95f : 0.82f, held ? -1 : (int32_t)(step_len(abs_step) * 0.72f));
        act_n[1]++;
    }
}

/* the first core, before the lanes render: the PAD's and BASS's notes for this block */
static void follow_block(void)
{
    if (last_run && !clk.run) {                        /* stopped: what follows the chords lets go */
        for (int l = 0; l < NML; l++) { fol_release(0, l); lev_add(0, l, 2, 0, 0.0f, 0); }
        vl_np = 0;
    }
    last_run = clk.run;
    {   /* a lane just muted: what it holds is let go (and rings out) */
        static uint8_t last_mutes;
        uint8_t m = amutes, newly = (uint8_t)(m & ~last_mutes);
        static const uint8_t BIT[NML] = {M_CHD, M_PAD, M_BAS, M_ARP, M_LED};
        for (int l = 0; l < NML; l++) if (newly & BIT[l]) { fol_n[l] = 0; lev_add(0, l, 2, 0, 0.0f, 0); }
        last_mutes = m;
    }
    if (audition_req >= 0 && !clk.run) {               /* the chords page: hear a slot */
        int8_t r;
        chord_take(audition_req);
        fol_play(0, LN_PAD, chord_notes, chord_nn, 0.8f, -1);
        r = bass_root_now;
        fol_play(0, LN_BASS, &r, 1, 0.9f, -1);
        audition_req = -1;
    } else if (audition_req == -2) {
        fol_release(0, LN_PAD);
        fol_release(0, LN_BASS);
        audition_req = -1;
    }
    /* (PAD and BASS no longer follow the chord track: they play their clips) */
}
