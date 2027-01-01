/* SPDX-License-Identifier: GPL-3.0-or-later
 * D.R.E.A.M.S: the clock and the drum pattern. 16 steps, a bit a step for each sound and a second bit for accents,
 * swing on the off steps. The steps fall on their exact sample: app_render runs the sound in pieces up to each step.
 * Eight grooves to start from. Included by app.c. */

#define NSTEP 16
static uint8_t perf_step(uint32_t abs_step, uint8_t k);   /* (perform.c) */
static void perf_key_at_bar(uint32_t abs_step);
static int perf_filling(void);
static void perf_fill_step(uint32_t k);
static struct {
    uint16_t on[NDRUM], acc[NDRUM];   /* bit k: step k plays / is accented */
} pat;
static volatile struct {
    uint8_t run;                        /* playing */
    uint8_t step;                       /* the step playing now (shown) */
    uint32_t steps;                     /* steps since PLAY */
    float to_next;                      /* samples until the next step */
} clk;
static struct { uint16_t bpm; uint8_t swing, groove; } tempo = {92, 12, 0};
static volatile uint8_t clk_start, clk_stop;
static uint32_t clk_org;                 /* the step the clips start on: 16 after a count-in (REC from a stop), else 0 */
static volatile uint8_t clk_org_req;   /* the main loop asks, the render does it at a block's start */

/* the grooves: per sound 16 characters, '.' rest, 'x' a hit, 'X' an accent; a missing row is silent */
#define NGROOVE 12
enum { G_NIGHT_DRIVE, G_CHILL_HOP, G_DREAM_POP, G_SLOW_JAM, G_OUTRUN, G_VAPOR, G_SUNSET, G_MIDNIGHT, G_CITY_LIGHTS,
       G_TAPE_LOOP, G_STARFALL, G_EMPTY };   /* (GROOVE's order: DREAM picks them by name) */
static const struct { const char *name; const char *row[NDRUM]; } GROOVE[NGROOVE] = {
    {"NIGHT DRIVE", {"x...x...x...x...", "....X.......X...", 0, "x.x.x.x.x.x.x.x.", "..............x.",
                     ".x.x.x.x.x.x.x.x", 0, 0, 0, 0, "x..............."}},
    {"CHILL HOP",   {"x......x..x.....", "....X.......X...", 0, "x.xxx.x.x.xxx.x.", 0, 0, 0, 0, "..........x.....", 0, 0}},
    {"DREAM POP",   {"x.....x...x.....", "....X.......X..x", "....x.......x...", "..x...x...x...x.", 0,
                     "xxxxxxxxxxxxxxxx", 0, 0, 0, "....x.......x...", 0}},
    {"SLOW JAM",    {"x.........x.....", "........X.......", 0, "x.x.x.x.x.x.x.x.", "......x.........", 0, 0, 0,
                     "...x.......x....", 0, "x..............."}},
    {"OUTRUN",      {"x...x...x...x...", "....X.......X...", "............x...", "x.x.x.x.x.x.x.x.",
                     "..x...x...x...x.", 0, 0, 0, 0, 0, 0}},
    {"VAPOR",       {"x..x..x...x..x..", "....X.......X...", "............x...", "xxxxxxxxxxxxxxxx", 0, 0, 0, 0, 0, 0, 0}},
    {"SUNSET",      {"x.......x.x.....", "....X.......X...", 0, 0, 0, "x.xxx.xxx.xxx.xx", "..............x.",
                     ".............x..", "..x..x....x..x..", 0, 0}},
    {"MIDNIGHT",    {"x.........x.....", "........X.......", "........x.......", "x.x.x.x.x.x.x.x.", 0, 0, 0, 0, 0,
                     "....x.......x...", "x..............."}},
    {"CITY LIGHTS", {"x.....x...x.....", "....X.......X...", 0, "x.xxx.xxx.xxx.xx", "..............x.", 0, 0, 0,
                     "..x.......x.....", 0, 0}},
    {"TAPE LOOP",   {"x......x.x......", "....X.......X...", 0, "x.x.x.x.x.x.x.x.", 0, "..x...x...x...x.", 0, 0,
                     "...........x...x", 0, 0}},
    {"STARFALL",    {"x.......x.......", 0, "....x.......x...", 0, 0, "..x...x...x...x.", 0, 0, "......x......x..", 0,
                     "x..............."}},
    {"EMPTY",       {0}},
};

_Static_assert(G_EMPTY == NGROOVE - 1, "the groove names follow GROOVE");

static void groove_load(int g)
{
    for (int s = 0; s < NDRUM; s++) {
        const char *r = GROOVE[g].row[s];
        pat.on[s] = pat.acc[s] = 0;
        for (int k = 0; r && k < NSTEP && r[k]; k++) {
            if (r[k] == 'x' || r[k] == 'X') pat.on[s] |= (uint16_t)(1u << k);
            if (r[k] == 'X') pat.acc[s] |= (uint16_t)(1u << k);
        }
    }
    tempo.groove = (uint8_t)g;
}

static float step_len(uint32_t step)   /* samples in a step: a 16th, the off ones longer by the swing */
{
    float base = SR * 60.0f / (float)tempo.bpm / 4.0f, sw = (float)tempo.swing / 100.0f * 0.5f;
    return base * ((step & 1u) ? 1.0f - sw : 1.0f + sw);
}

static uint16_t dr_fresh[NDRUM];         /* drum hits recorded ahead of the playhead: they sounded live already */
static void step_play(uint32_t k)       /* the render: a step's hits */
{
    if (perf_filling()) { perf_fill_step(k); return; }   /* FILL held: a roll instead */
    if (amutes & M_DRM)
        return;
    for (int s = 0; s < NDRUM; s++)
        if (dr_fresh[s] >> k & 1u) dr_fresh[s] &= (uint16_t)~(1u << k);
        else if (pat.on[s] >> k & 1u) {
            drum_hit(s, (pat.acc[s] >> k & 1u) ? 1.0f : 0.72f);
            act_n[0]++;
        }
}

/* the render: samples until the next step (the whole block when stopped); then the step itself */
static uint32_t clk_until(uint32_t left)
{
    if (clk_start) {
        clk_start = 0;
        clk.run = 1;
        clk.steps = 0;
        clk_org = clk_org_req; clk_org_req = 0;
        clk.step = 0;
        clk.to_next = 0.0f;
    }
    if (clk_stop) {
        clk_stop = 0;
        clk.run = 0;
    }
    if (!clk.run)
        return left;
    if (clk.to_next <= 0.0f)
        return 0;
    {
        uint32_t k = (uint32_t)(clk.to_next + 0.999f);
        return k < left ? k : left;
    }
}

/* this block's steps: where they fall (sample offsets) and which step; the drums play them (the second core) */
#define MAX_EV 8
static uint16_t ev_at[MAX_EV];
static uint32_t ev_abs[MAX_EV];             /* the step's number since PLAY */
static uint8_t ev_step[MAX_EV], ev_n;

static void scene_switch_at_bar(uint32_t abs_step);   /* (song.c) */
static float clk_pos0;                   /* the playhead at the block's start, in steps (recording quantises to it) */
static void clk_block(uint32_t n)       /* the render, first: the steps that fall in this block */
{
    uint32_t i = 0;
    ev_n = 0;
    clk_pos0 = clk.run ? (float)clk.steps - clk.to_next / step_len(clk.steps) : 0.0f;
    while (i < n) {
        uint32_t c = clk_until(n - i);
        if (c == 0) {                   /* a step falls here */
            uint32_t k = clk.steps % NSTEP;
            clk.step = (uint8_t)k;
            scene_switch_at_bar(clk.steps);   /* a scene asked for begins at a bar */
            perf_key_at_bar(clk.steps);       /* and a key change */
            if (ev_n < MAX_EV) { ev_at[ev_n] = (uint16_t)i; ev_step[ev_n] = perf_step(clk.steps, (uint8_t)k); ev_abs[ev_n] = clk.steps; ev_n++; }
            clk.to_next += step_len(clk.steps);
            clk.steps++;
            continue;
        }
        if (clk.run)
            clk.to_next -= (float)c;
        i += c;
    }
}

/* the beat's phase now, 0..1 (the screen: the grid rolls a line a beat) */
static float clk_beat_phase(void)
{
    if (!clk.run)
        return 0.0f;
    {
        float in_step = 1.0f - fm_clampf(clk.to_next / step_len(clk.steps - 1u), 0.0f, 1.0f);
        uint32_t s = (clk.steps + NSTEP - 1u) % 4u;
        return ((float)s + in_step) / 4.0f;
    }
}
