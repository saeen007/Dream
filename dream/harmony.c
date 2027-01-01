/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the chord track. A progression of 4 or 8 chords, one a bar, in a key; each chord a root and a quality
 * (maj7, m9, 6, sus2 ...). Voicings stay close to the one before (voice leading) in three spreads. Eight
 * dreamwave progressions to start from. The pad plays the voicings, the bass the roots. Included by app.c. */

enum { Q_MAJ, Q_MIN, Q_MAJ7, Q_MIN7, Q_DOM7, Q_MAJ9, Q_MIN9, Q_ADD9, Q_SIX, Q_SUS2, Q_SUS4, Q_M7B5, Q_MIN11, Q_DOM9, NQ };
static const char *const Q_NAME[NQ] = {"", "m", "maj7", "m7", "7", "maj9", "m9", "add9", "6", "sus2", "sus4", "m7b5",
                                       "m11", "9"};
static const int8_t Q_IV[NQ][5] = {   /* the notes above the root, -1 after the last */
    {0, 4, 7, -1, -1}, {0, 3, 7, -1, -1}, {0, 4, 7, 11, -1}, {0, 3, 7, 10, -1}, {0, 4, 7, 10, -1},
    {0, 4, 7, 11, 14}, {0, 3, 7, 10, 14}, {0, 4, 7, 14, -1}, {0, 4, 7, 9, -1}, {0, 2, 7, -1, -1},
    {0, 5, 7, -1, -1}, {0, 3, 6, 10, -1}, {0, 3, 7, 10, 17}, {0, 4, 7, 10, 14}};
static const char *const NOTE_NAME[12] = {"C", "Db", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
enum { V_CLOSE, V_OPEN, V_WIDE, NVOICING };
static const char *const VOICING_NAME[NVOICING] = {"CLOSE", "OPEN", "WIDE"};

typedef struct { uint8_t root, q, len, push; } chord_t;   /* root: 0..11 above the key; len: its steps (0: a bar);
                                                          * push: it comes 0..2 sixteenths early */
static struct {
    uint8_t key, len, voicing, prog;              /* key 0..11 (C..B), 4 or 8 chords, the spread, the bank's number */
    chord_t ch[9];                                /* 8 slots; [8]: a chord key's chord (PERFORM) */
} hx;
static volatile uint8_t chord_live;            /* a chord key is held: it plays instead of the chord track */

/* the progressions, roots above the key (C here): Fmaj7 Em7 Am9 G6 is IV iii vi V */
#define NPROG 12
static const struct { const char *name; uint8_t len; chord_t ch[8]; } PROG[NPROG] = {
    {"NIGHT DRIVE", 4, {{5, Q_MAJ7}, {4, Q_MIN7}, {9, Q_MIN9}, {7, Q_SIX}}},
    {"SUNSET", 4, {{0, Q_MAJ7}, {9, Q_MIN7}, {5, Q_MAJ7}, {7, Q_SUS4}}},
    {"DREAMY", 4, {{2, Q_MIN9}, {7, Q_DOM9}, {0, Q_MAJ9}, {0, Q_MAJ9}}},
    {"NEON", 4, {{9, Q_MIN7}, {5, Q_MAJ7}, {0, Q_ADD9}, {7, Q_SIX}}},
    {"MIDNIGHT", 4, {{9, Q_MIN9}, {7, Q_MAJ}, {5, Q_MAJ7}, {4, Q_MIN7}}},
    {"CITY POP", 4, {{5, Q_MAJ7}, {7, Q_DOM7}, {4, Q_MIN7}, {9, Q_MIN7}}},
    {"FLOAT", 4, {{0, Q_MAJ9}, {5, Q_MAJ9}, {0, Q_MAJ9}, {5, Q_MAJ9}}},
    {"OUTRUN", 8, {{9, Q_MIN}, {9, Q_MIN}, {5, Q_MAJ7}, {5, Q_MAJ7}, {0, Q_ADD9}, {0, Q_ADD9}, {7, Q_SUS2}, {7, Q_MAJ}}},
    {"MOONLIGHT", 4, {{2, Q_MIN9}, {7, Q_DOM9}, {0, Q_MAJ9}, {9, Q_MIN9}}},
    {"HEARTBEAT", 4, {{0, Q_MAJ7}, {5, Q_MAJ7}, {5, Q_MIN7}, {0, Q_MAJ9}}},   /* IV to iv: the borrowed minor */
    {"NIGHTCALL", 4, {{9, Q_MIN9}, {5, Q_MAJ7}, {7, Q_SIX}, {4, Q_MIN7}}},
    {"AFTERGLOW", 8, {{0, Q_MAJ9}, {4, Q_MIN7}, {5, Q_MAJ7}, {5, Q_MIN7}, {0, Q_MAJ9}, {9, Q_MIN9}, {2, Q_MIN9}, {7, Q_SUS4}}},
};

static void prog_load(int p)
{
    hx.prog = (uint8_t)p;
    hx.len = PROG[p].len;
    for (int i = 0; i < 8; i++)
        hx.ch[i] = i < hx.len ? PROG[p].ch[i] : PROG[p].ch[i % hx.len];
}

static uint32_t chord_steps(int i) { return hx.ch[i].len ? hx.ch[i].len : NSTEP; }
static uint32_t prog_steps(void)                     /* the progression's length in steps: its chords' lengths added */
{
    uint32_t t = 0;
    for (int i = 0; i < hx.len; i++) t += chord_steps(i);
    return t ? t : NSTEP;
}
/* the chord playing at a step since PLAY: each starts at its place, its push earlier */
static int chord_at(uint32_t abs_step)
{
    if (chord_live) return 8;
    {
    uint32_t L = prog_steps(), pos = abs_step % L, start[8], st = 0;
    for (int i = 0; i < hx.len; i++) { start[i] = st; st += chord_steps(i); }
    if (hx.ch[0].push && pos >= L - hx.ch[0].push) return 0;            /* the first, pushed over the loop's end */
    for (int i = hx.len - 1; i >= 1; i--)
        if (pos + hx.ch[i].push >= start[i]) return i;
    return 0;
    }
}

static void harmony_defaults(void)
{
    hx.key = 0;
    hx.voicing = V_CLOSE;
    prog_load(0);
}

/* a chord's name in the key: "Fmaj7" */
static void chord_name(const chord_t *c, char *b)
{
    const char *n = NOTE_NAME[(hx.key + c->root) % 12u], *q = Q_NAME[c->q];
    while (*n) *b++ = *n++;
    while (*q) *b++ = *q++;
    *b = 0;
}

/* the pad's notes for a chord (up to 5), led from the last voicing: each note in the octave closest to where the
 * voice was; OPEN drops the second note an octave, WIDE puts the root an octave below the rest. Returns the count */
static int8_t vl_prev[5];
static int vl_np;
static int voice_chord(const chord_t *c, int8_t *out)
{
    int n = 0, root = (int)((hx.key + c->root) % 12u);
    float center = 62.0f;
    if (vl_np) {                                      /* follow the last chord's middle, gently back toward C4-D4 */
        float s = 0.0f;
        for (int i = 0; i < vl_np; i++) s += (float)vl_prev[i];
        center = 0.7f * (s / (float)vl_np) + 0.3f * 62.0f;
    }
    for (int i = 0; i < 5 && Q_IV[c->q][i] >= 0; i++) {
        int pc = (root + Q_IV[c->q][i]) % 12, best = 0;
        float bd = 1e9f;
        for (int o = 3; o <= 6; o++) {                /* the octave nearest the center */
            int m = pc + 12 * o;
            float d = fm_fabsf((float)m - center);
            if (d < bd) { bd = d; best = m; }
        }
        out[n++] = (int8_t)best;
    }
    for (int i = 1; i < n; i++)                       /* low to high */
        for (int j = i; j > 0 && out[j] < out[j - 1]; j--) { int8_t t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
    for (int i = 1; i < n; i++)                       /* no two the same */
        if (out[i] == out[i - 1]) out[i] = (int8_t)(out[i] + 12);
    if (hx.voicing == V_OPEN && n >= 3) out[1] = (int8_t)(out[1] - 12);
    if (hx.voicing == V_WIDE) {
        int r = root + 36;                            /* the root low (C3 .. B3), the rest above */
        if (r < 48) r += 12;
        out[0] = (int8_t)(out[0] < r ? out[0] : r);
        for (int i = 1; i < n; i++) if (out[i] < 60) out[i] = (int8_t)(out[i] + 12);
    }
    for (int i = 0; i < n; i++) vl_prev[i] = out[i];
    vl_np = n;
    return n;
}

/* the bass's note for a chord: its root, E1 .. D#2 */
static int bass_root(const chord_t *c)
{
    int r = (int)((hx.key + c->root) % 12u) + 28;
    return r < 28 ? r + 12 : r;
}

/* a diatonic chord for a note in the key (a key pressed on the chords page): major key, sevenths */
static chord_t diatonic(int pc)
{
    static const uint8_t DEG_Q[12] = {Q_MAJ7, Q_MAJ7, Q_MIN7, Q_MAJ7, Q_MIN7, Q_MAJ7, Q_M7B5, Q_DOM7, Q_MAJ7, Q_MIN7,
                                      Q_DOM7, Q_M7B5};
    chord_t c;
    c.root = (uint8_t)((pc - hx.key + 12) % 12);
    c.q = DEG_Q[c.root];
    return c;
}
