/* ================================================================================================================================
 * 26.12.2026 - THE SCENERY THAT RUNS PAST (pt_belt.inl, included by pt_renderer.c; DC_BELT).
 * His words. Slot 59 (ST612, the run on the boat): "you never managed to make these walls move more or less properly ... it gives itself away when they vanish, when new ones appear. It all slides, it is
 * offset wrong"; "make this treadmill 2-3 times longer. And add these pieces evenly". Slot 51 (ST611, the T-Rex runs after the cart): "something loads, something does not, it blinks madly, slides". Slot 57
 * (ST612): "I put a front lamp, it is right on the windshield, but I do not see it light the characters".
 *
 * WHAT THE GAME DOES. In three rooms the boat or the cart stands and the scenery runs past it: ST60C, ST611, ST612. A routine of the room's script moves a row of pieces by one step a tick and after 4, 8 or 10 ticks puts
 * the whole row back by the way it has gone: the pieces are alike, so the picture goes on. But the row is short and it is not alike from end to end: before the boat it ended after 10 m; the pieces near by have a texture twice as
 * fine as those farther off, so every put back turned one of them, right beside the boat, from the coarse to the fine one; and the last piece fades to black, so the dark end jumped by 4 m to and fro. What goes past
 * by itself (pipes, a ladder) came out of nothing at 23 m, beyond the end of the walls. And between two ticks the code had to guess the put back from the last step - in ST611 it took the first throw of the row for the step
 * and led the walls by 8.6 m aside in every second picture.
 *
 * WHAT IS DONE. All of it stands in the script, so it is read there, once, when the room is loaded (blt_build): each routine that never ends is run tick by tick on its commands alone - which pieces it keeps in motion, by
 * what step, after how many ticks and by how much it puts them back, what follows what. Then in a walk of the room, while such a routine runs, its pieces are not drawn by their places in the table but as what they stand for:
 * one endless row. The best piece of the row (the finest texture, not the one that fades) is laid to both ends, DC_BELT_FAR (2.5) times as far as the game's own row reaches; what goes past comes from afar and goes away
 * as far; the paint fades to black from 0.45 of that way to its end, by the place and not by the piece. Between two ticks all of it goes by the step of the script. In Original - the game's own pieces at their places,
 * only the way between ticks is this one.
 * The rooms of the old list (DC_PIECE_WARP_ROOMS: ST611, ST612) are rooms as any other now: they have their model, so the light of the studio and its lamps work there - before, no lamp of his lit anything in the two.
 * A piece a routine keeps in motion for ever about one place, without a throw back (the water of ST60A goes round in a circle), never takes the light baked for the one place it passes: his slot 53, "the water ... at one moment vanishes and
 * shows ... it was baked, but as the water moves the bake goes off".
 * THE CLOCK (evening, his slot 65, ST612: "you go forward, and when the angle changes these walls of the surroundings are reset ... make it so that they are not, that there is no garbage blink"; ST60C, the last scene: "the plane of the water blinks
 * and glitches"). With every shot the script stops the routine of the row and starts another one that lays the same pieces from other places: for one tick none of the two had them where it says, so the walls were gone, and then all of it began from another
 * place and reached 11 m farther. In the last scene of the chase two routines lead the same water at once, it goes two steps a tick, and by the table the row was "not in place" every second four ticks. Now the routines that lead the same pieces along
 * the same line are one family: it is drawn once, by a clock of its own, which goes on by the step of the script, one a tick, whoever leads it (the walls and the water by one speed); from one routine to the next one it stays in the picture (up to 4 ticks, while one of them
 * runs), and it reaches as far in every shot of the room. DC_BELT_CLOCK=0 - by the places of the table, as before.
 * THE TURN (27.12, slot 65 again: "the roof still changes somehow, it switches"). The shot that looks ahead and the shot that looks back have a routine each, and one of the two turns every piece by half a turn, so that the dark end of the short row is
 * always the far one. The walls are the same picture turned, the roof is not: a pipe goes under it on one side alone and its texture runs one way. With our camera, which does not turn with the shot, the roof jumped over from side to side. The endless
 * row has no dark end to turn: when the routines of a family turn the pieces differently, it is drawn in every shot by one turn, the nearest to how the piece is modelled. In Original - as the game turns them. DC_BELT_TURN=0 - as every shot turns them.
 * THE END OF THE RUN (29.12, his slots 50 and 59: "it lags terribly, above all when we lose to the tyrannosaur: the walls around"). When the chase is won or lost, another routine takes the same pieces and slows them down: 500 mm a tick, 490, 480 ... till they stand
 * (ST60C 15..18, ST611 41, ST612 23). It ends, so it was no row: from that tick on the walls were again the short row of the game at the places of its table, with another light, and in every tick it was put back there was no way for it between two ticks - the walls stood
 * for 33 ms and jumped, twice a second. Now a routine that moves nothing but the pieces of the rows leads them as well: the row goes on by its clock, by as much as the table has gone in this tick (where it is put back - by the step before), and when all of it has come
 * to a stop, it stays in the picture where it stopped, as long as the table holds it. DC_BELT_SLOW=0 - as before.
 * DC_BELT=0 - as before (with DC_PIECE_WARP_ROOMS=89,90 - the two rooms as they were). DC_BELT_LOG=1 - a line a tick.
 * ================================================================================================================================ */
#define BLT_N     8                               /* treadmills of a room */
#define BLT_P     16                              /* the pieces of a row; the runs of a round of what goes past */
#define BLT_SUBS  32
#define BLT_T     1600                            /* ticks of the script looked through */
#define BLT_NEAR  16000.f                         /* nearer than that a piece is drawn wherever the camera looks: its shadow, its reflection */
typedef struct { int k, own, ts, te, hasv; uint32_t gp; int16_t rt[3]; float ps[3], pe[3], v[3]; } BltRun;
typedef struct { int k; uint32_t gp; int16_t rt[3]; float at[3], u, s1; int one; int16_t lr[3]; } BltPart;      /* gp 0 - what the table holds; at - where its run starts; s1 - where along the way it ends; u - along the way: from zero (a row), from the first one of the round; one - the routines of its family turn it differently: lr - the turn it is drawn by in all of them */
typedef struct { int cur, met; uint32_t gp[BLT_P]; int16_t rt[BLT_P][3]; float pl[3]; } BltSt;      /* one tick of it: cur - the piece in the game's hand (a row - its first), pl - its place; met - the table holds it so */
typedef struct { uint32_t gp; int16_t rt[3]; int n; float d[3], b[6], s0, s1, l0, l1, dens; } BltLook;      /* a group by its polygons, turned: its box, its reach along the way, the light of the paint at both ends, texels a metre */
typedef struct {
    int sub, row, np, nt; uint32_t lo, hi;        /* its routine; 1 - a row side by side, 0 - what goes past one after another; the ticks of one run of a row */
    float v[3], vl, d[3], round;                  /* the step of a tick, its length, its direction; how far the row is put back, or the way of a whole round */
    BltPart p[BLT_P];
    BltSt a, n;                                   /* in the picture (the table of the walk before: the walk draws a piece by the record of one tick back), and now - where the picture goes between two ticks */
    int best, fam, run; uint32_t gsig; float ext, len, sh, in0, in1;      /* the best piece of a row, its length; how far the game's row reaches; its family; its routine runs now; sh - how much farther the piece begins by the turn of the table than by the one it is drawn by; in0, in1 - the game's own row: what of the way it covers at every tick of its run */
} Blt;
typedef struct { int row, a, n, gap, ok, vis, slow, idle, stuck; uint32_t shown; float st, s, sn; } BltFam;      /* the routines that lead the same pieces along one line. a, n - the one in the picture and now (-1 - none); st - by how many steps it goes from one to the other (a part of one while it is slowed down);
                                                     s, sn - its clock, in the picture and now: the place along the way of its best piece (a row) or of the first of the round (what goes past); ok - sn is told; gap - walks the table does not have it in
                                                     place; shown - the pieces the walk has come to; vis - what goes past is shown; slow - a routine that slows it down leads it, or has left it standing; idle - walks nobody leads it; stuck - ticks its pieces wait though they were on their way */
static Blt s_blt[BLT_N]; static int s_blt_n = 0, s_blt_live = 0;
static BltFam s_blt_f[BLT_N]; static int s_blt_fn = 0; static float s_blt_ext = 0.f;      /* how far the rows of the room reach: the farthest of them */
static struct { uint32_t lo, hi; uint64_t mask; } s_evr[BLT_SUBS]; static int s_evr_n = 0;
static struct { int sub; uint32_t lo, hi, fam; } s_blt_t[BLT_SUBS]; static int s_blt_tn = 0;      /* the routines that slow rows down: which families */
static uint64_t s_evr_now = 0;                    /* the entries of the table a running routine keeps in motion */
static int8_t s_blt_of[64], s_blt_any[64];        /* 1 + the treadmill of the entry: in the picture; in the picture or now */
static long s_blt_v[64][2];                       /* the last two walks that have come to the entry */
static BltLook s_blt_lk[48]; static int s_blt_lkn = 0;
static struct { int q, have; float far_, R[9], T[3], Rn[9], Tn[3], R0[9], T0[3]; } s_blt_z;      /* the room's zero in the game's view: in the picture and in the next tick; R0, T0 - the next tick of the walk before */
static int blt_env(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DC_BELT"); on = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "running scenery: what a routine of the script lets run past for ever is read from the script when the room is loaded and drawn as one endless row, longer than the game's own, dark at its ends; between ticks it "
                                  "goes by the step of the script: %s (DC_BELT=0 - the pieces of the table, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static int blt_clk_env(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DC_BELT_CLOCK"); on = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "running scenery: the routines that lead the same pieces along one line are one row with a clock of its own - a new shot, a new routine does not put it back: %s (DC_BELT_CLOCK=0 - by the places of the table, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static int blt_turn_env(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DC_BELT_TURN"); on = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "running scenery: the pieces of a row keep one turn in every shot of the room, whatever routine leads them: %s (DC_BELT_TURN=0 - as each shot turns them: the roof jumped over)%c", on ? "on" : "off", 10); }
    return on;
}
static int blt_slow_env(void) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("DC_BELT_SLOW"); on = (e && *e == '0') ? 0 : 1;
                  fprintf(stderr, "running scenery: a routine that slows a row down (a chase is over) leads the same endless row, by the step of the table: %s (DC_BELT_SLOW=0 - the pieces of the table from there on, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static int blt_log(void) { static int v = -1; if (v < 0) { const char *e = getenv("DC_BELT_LOG"); v = e ? atoi(e) : 0; } return v; }
static float blt_far(void) { static float v = -1.f; if (v < 0.f) { const char *e = getenv("DC_BELT_FAR"); v = e ? (float)atof(e) : 2.5f; if (!(v >= 1.f)) v = 1.f; if (v > 6.f) v = 6.f; } return v; }
static int blt_same(const float *a, const float *b, float t) { return fabsf(a[0] - b[0]) <= t && fabsf(a[1] - b[1]) <= t && fabsf(a[2] - b[2]) <= t; }
static float blt_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
/* ==== THE ROOM IS LOADED: a routine run on its commands alone. A question about a flag of the story is answered "no"; ask - such a question was met in the second half. -> the runs of the pieces: from a tick to a tick by one step */
static int blt_sim(const uint8_t *ram, int sub, const uint32_t *mg, const int16_t (*mp)[6], BltRun *R, int cap, uint64_t *ever, int *ask) {
    static int32_t P[64][3], mn[64][3], mx[64][3], lp3[64][3], mj[64]; static int16_t rt[64][3]; static uint32_t G[64]; static uint8_t vis[64], tch[64], own[64], seen[64]; static int open[64];
    struct { uint32_t pc; int n; } lp[16]; struct { uint32_t pc; int lp; } st[8]; int nl = 0, ns = 0, sel = -1, t = 0, nr = 0, known = 0; unsigned cmp = 0u; int32_t sp[3] = { 0, 0, 0 }, ac[3] = { 0, 0, 0 };
    uint32_t pc = s_ss_subpc[sub];
    memset(tch, 0, sizeof tch); memset(own, 0, sizeof own); memset(seen, 0, sizeof seen); memset(mj, 0, sizeof mj); *ever = 0; *ask = 0;
    for (int k = 0; k < 64; k++) { G[k] = mg[k]; vis[k] = 1; open[k] = -1; for (int q = 0; q < 3; q++) { P[k][q] = mp[k][q]; rt[k][q] = mp[k][3 + q]; } }
#define BLT_S16(o) ((int32_t)(int16_t)(uint16_t)(ram[pc + (o)] | (ram[pc + (o) + 1u] << 8)))
    for (long step = 0; step < 300000 && t < BLT_T; step++) {
        if (pc < 0x100000u || pc + 36u >= 0x200000u) break;
        const uint8_t op = ram[pc]; const uint32_t len = ss_cmd_len(ram, pc); int wait = 0;
        if (op == 0x22) sel = ram[pc + 1] == 3 && ram[pc + 2] < 64 ? ram[pc + 2] : -1;
        else if (op == 0x23 && ram[pc + 1] < 64) { const int k = ram[pc + 1]; for (int q = 0; q < 3; q++) { P[k][q] = BLT_S16(12u + 2u * (uint32_t)q); rt[k][q] = (int16_t)BLT_S16(18u + 2u * (uint32_t)q); } G[k] = rrm_u32(ram, pc + 8u) & 0x1FFFFFu; vis[k] = tch[k] = own[k] = 1; }
        else if (op == 0x2F && ram[pc + 1] == 3 && ram[pc + 2] < 64) vis[ram[pc + 2]] = 0;
        else if (op == 0x48 && ram[pc + 1] == 3 && ram[pc + 2] < 64) { vis[ram[pc + 2]] = ram[pc + 3] != 0; tch[ram[pc + 2]] = 1; }
        else if (op == 0x36 && sel >= 0) { for (int q = 0; q < 3; q++) P[sel][q] = BLT_S16(2u + 2u * (uint32_t)q); tch[sel] = 1; }
        else if (op == 0x37 && sel >= 0) { for (int q = 0; q < 3; q++) rt[sel][q] = (int16_t)BLT_S16(2u + 2u * (uint32_t)q); }
        else if ((op == 0x2A || op == 0x2B) && sel >= 0 && ram[pc + 2] >= 3 && ram[pc + 2] <= 5) {
            const int a = ram[pc + 2] - 3; const int32_t v = (int32_t)rrm_u32(ram, pc + 4u);
            P[sel][a] = (int32_t)(int16_t)(uint16_t)(uint32_t)(op == 0x2A ? v : P[sel][a] + (ram[pc + 1] == 1 ? -v : v)); tch[sel] = 1;
        }
        else if (op == 0x43) for (int q = 0; q < 3; q++) sp[q] = BLT_S16(2u + 2u * (uint32_t)q);
        else if (op == 0x44) for (int q = 0; q < 3; q++) ac[q] = BLT_S16(2u + 2u * (uint32_t)q);
        else if (op == 0x32) for (int q = 0; q < 3; q++) sp[q] += ac[q];
        else if (op == 0x31 && sel >= 0) { for (int q = 0; q < 3; q++) P[sel][q] = (int32_t)(int16_t)(uint16_t)(uint32_t)(P[sel][q] + sp[q]); tch[sel] = 1; }
        else if (op == 0x02 || op == 0x03) { wait = op == 0x02 ? BLT_S16(2u) & 0xFFFF : 1; if (wait < 1) wait = 1; }
        else if (op == 0x09) { if (nl < 16) { lp[nl].pc = pc + len; lp[nl].n = BLT_S16(4u) & 0xFFFF; nl++; } }
        else if (op == 0x0A) { if (nl > (ns ? st[ns - 1].lp : 0)) { if (--lp[nl - 1].n > 0) { pc = lp[nl - 1].pc; continue; } nl--; } }
        else if (op == 0x29) {
            known = sel >= 0 && ram[pc + 2] >= 3 && ram[pc + 2] <= 5; cmp = 1u << 6;
            if (known) { const int32_t d = P[sel][ram[pc + 2] - 3] - (int32_t)rrm_u32(ram, pc + 4u); cmp = d == 0 ? (1u << 1) | (1u << 3) | (1u << 5) : d < 0 ? (1u << 4) | (1u << 5) | (1u << 6) : (1u << 2) | (1u << 3) | (1u << 6); }
        }
        else if (op == 0x26) { cmp = 1u << 6; known = 0; }
        else if (op == 0x0E) { const int c = (int8_t)ram[pc + 1]; if (c && !known && t > BLT_T / 2) *ask = 1; if (c == 0 || (c > 0 && c < 31 && ((cmp >> c) & 1u))) { pc += (uint32_t)BLT_S16(2u); continue; } }
        else if (op == 0x0C) { pc += (uint32_t)BLT_S16(2u); continue; }
        else if (op == 0x0F) { const int a = BLT_S16(2u); if (ns >= 8 || a < 0 || a >= s_ss_nsub) break; st[ns].pc = pc + 4u; st[ns].lp = nl; ns++; pc = s_ss_subpc[a]; continue; }
        else if (op == 0x05) { const int a = BLT_S16(2u); if (a < 0 || a >= s_ss_nsub) break; pc = s_ss_subpc[a]; continue; }
        else if (op == 0x04 || op == 0x10 || op == 0x11) { if (!ns) break; ns--; pc = st[ns].pc; nl = st[ns].lp; continue; }
        for (int w = 0; w < wait && w < 2; w++) {                  /* a tick of the game: where the pieces are (a longer wait - a tick they stand) */
            const int tt = t + w;
            for (int k = 0; k < 64; k++) {
                if (!tch[k]) continue;
                if (tt > BLT_T / 2 && seen[k]) for (int q = 0; q < 3; q++) { const int32_t j = abs(P[k][q] - lp3[k][q]); if (j > mj[k]) mj[k] = j; }
                memcpy(lp3[k], P[k], sizeof lp3[k]);
                if (tt > BLT_T / 2) for (int q = 0; q < 3; q++) { if (!seen[k] || P[k][q] < mn[k][q]) mn[k][q] = P[k][q]; if (!seen[k] || P[k][q] > mx[k][q]) mx[k][q] = P[k][q]; if (q == 2) seen[k] = 1; }
                if (!vis[k]) { open[k] = -1; continue; }
                BltRun *r = open[k] >= 0 ? &R[open[k]] : NULL;
                if (r && tt == r->te + 1 && r->gp == G[k]) {
                    const float d[3] = { (float)P[k][0] - r->pe[0], (float)P[k][1] - r->pe[1], (float)P[k][2] - r->pe[2] };
                    if (!r->hasv && !d[0] && !d[1] && !d[2]) { r->ts = r->te = tt; continue; }
                    if (!r->hasv) { memcpy(r->v, d, sizeof d); r->hasv = 1; }
                    if (blt_same(d, r->v, 0.5f)) { r->te = tt; for (int q = 0; q < 3; q++) r->pe[q] = (float)P[k][q]; continue; }
                }
                if (nr >= cap) return nr;
                r = &R[nr]; open[k] = nr++; memset(r, 0, sizeof *r); r->k = k; r->own = own[k]; r->gp = G[k]; r->ts = r->te = tt;
                for (int q = 0; q < 3; q++) { r->rt[q] = rt[k][q]; r->ps[q] = r->pe[q] = (float)P[k][q]; }
            }
        }
        t += wait;
        if (!len) break;
        pc += len;
    }
#undef BLT_S16
    if (t >= BLT_T) for (int k = 0; k < 64; k++) if (seen[k]) {     /* round and round about one place, without a throw: water; a shaft or a wall that is put back is not that */
        int32_t w = 0; for (int q = 0; q < 3; q++) if (mx[k][q] - mn[k][q] > w) w = mx[k][q] - mn[k][q];
        if (w > SHK_STEP && mj[k] * 4 < w) *ever |= 1ull << k;
    }
    return t >= BLT_T ? nr : 0;                                    /* it ends: not for ever */
}
static void blt_add(int sub, const BltRun *R, int nr) {
    float V[8][3]; long c[8]; int nv = 0, vi = -1;                 /* the step: the one most ticks go by */
    for (int i = 0; i < nr; i++) {
        const BltRun *r = &R[i]; if (!r->hasv || r->te - r->ts < 2 || r->ts < BLT_T / 4) continue;
        int j = 0; while (j < nv && !blt_same(V[j], r->v, 0.5f)) j++;
        if (j == nv) { if (nv >= 8) continue; memcpy(V[nv], r->v, sizeof V[0]); c[nv++] = 0; }
        c[j] += r->te - r->ts;
    }
    for (int j = 0; j < nv; j++) if (vi < 0 || c[j] > c[vi]) vi = j;
    if (vi < 0) return;
    const float *v = V[vi], vl = sqrtf(blt_dot(v, v)); if (vl < 100.f) return;      /* scenery that runs, not a lift or a slow water: 3 m a second at least */
    float d[3] = { v[0] / vl, v[1] / vl, v[2] / vl };
    /* a row: pieces that go the same few ticks and are put back in the same tick, over and over */
    int rk[64], rn = 0, n0 = 0; float rp[64][3]; int16_t rr[64][3]; uint8_t inrow[64]; memset(inrow, 0, sizeof inrow);
    for (int k = 0; k < 64; k++) {
        const BltRun *L[3] = { NULL, NULL, NULL };
        for (int i = 0; i < nr; i++) if (R[i].k == k && R[i].hasv && R[i].te < BLT_T - 2 && R[i].ts > BLT_T / 4 && blt_same(R[i].v, v, 0.5f)) { L[0] = L[1]; L[1] = L[2]; L[2] = &R[i]; }
        if (!L[0]) continue;
        const int n = L[2]->te - L[2]->ts + 1;
        if (n > 64 || L[1]->te - L[1]->ts + 1 != n || L[0]->te - L[0]->ts + 1 != n || L[2]->ts - L[1]->ts != n || L[1]->ts - L[0]->ts != n || !blt_same(L[2]->ps, L[1]->ps, 0.5f) || (rn && n != n0)) continue;
        n0 = n; rk[rn] = k; memcpy(rp[rn], L[2]->ps, sizeof rp[0]); memcpy(rr[rn], L[2]->rt, sizeof rr[0]); rn++; inrow[k] = 1;
    }
    if (rn >= 3) {                                                 /* the walls and the water of ST60C go together: two rows, a piece of one stands where a piece of the other does */
        int fam[64], nf = 0;
        for (int i = 0; i < rn; i++) { int f = 0; for (; f < nf; f++) { int hit = 0; for (int j = 0; j < i; j++) if (fam[j] == f && blt_same(rp[j], rp[i], 0.5f)) hit = 1; if (!hit) break; } fam[i] = f; if (f == nf) nf++; }
        for (int f = 0; f < nf && s_blt_n < BLT_N; f++) {
            Blt *b = &s_blt[s_blt_n]; memset(b, 0, sizeof *b); b->sub = sub; b->row = 1; b->nt = n0; b->vl = vl; b->round = vl * (float)n0; memcpy(b->v, v, sizeof b->v); memcpy(b->d, d, sizeof b->d);
            for (int i = 0; i < rn && b->np < BLT_P; i++) if (fam[i] == f) { BltPart *p = &b->p[b->np++]; p->k = rk[i]; p->gp = 0u; memcpy(p->at, rp[i], sizeof p->at); memcpy(p->rt, rr[i], sizeof p->rt); p->u = blt_dot(rp[i], d); p->s1 = p->u + vl * (float)(n0 - 1); }
            if (b->np >= 3) s_blt_n++;
        }
    } else memset(inrow, 0, sizeof inrow);
    /* what goes past one after another: the order of the runs and the way between them */
    static const BltRun *Q[256]; int m = 0;
    for (int i = 0; i < nr && m < 256; i++) if (R[i].hasv && !inrow[R[i].k] && R[i].te < BLT_T - 2 && R[i].ts > BLT_T / 4 && R[i].te - R[i].ts > 8 && blt_same(R[i].v, v, 0.5f)) Q[m++] = &R[i];
    for (int r = 1; r <= BLT_P && r * 2 <= m && s_blt_n < BLT_N; r++) {
#define BLT_U(i) (blt_dot(Q[i]->ps, d) - vl * (float)Q[i]->ts)
        const float U = BLT_U(0) - BLT_U(r); int ok = U > vl;
        for (int i = 0; i + r < m && ok; i++) if (Q[i]->k != Q[i + r]->k || Q[i]->gp != Q[i + r]->gp || fabsf(BLT_U(i) - BLT_U(i + r) - U) > 1.5f * vl) ok = 0;
        if (!ok) continue;
        Blt *b = &s_blt[s_blt_n]; memset(b, 0, sizeof *b); b->sub = sub; b->row = 0; b->np = r; b->vl = vl; b->round = U; memcpy(b->v, v, sizeof b->v); memcpy(b->d, d, sizeof b->d);
        for (int i = 0; i < r; i++) { BltPart *p = &b->p[i]; p->k = Q[i]->k; p->gp = Q[i]->own ? Q[i]->gp : 0u; memcpy(p->at, Q[i]->ps, sizeof p->at); memcpy(p->rt, Q[i]->rt, sizeof p->rt); p->u = BLT_U(i) - BLT_U(0); p->s1 = blt_dot(Q[i]->pe, d); }
#undef BLT_U
        s_blt_n++; break;
    }
}
static int blt_akin(const Blt *a, const Blt *b) {                  /* they lead the same pieces along the same line by the same step */
    if (a->row != b->row || a->np != b->np || !blt_same(a->v, b->v, 0.5f)) return 0;
    for (int i = 0; i < a->np; i++) {
        int j = 0; while (j < b->np && (b->p[j].k != a->p[i].k || b->p[j].gp != a->p[i].gp)) j++;
        if (j == b->np) return 0;
        float w[3]; for (int q = 0; q < 3; q++) w[q] = a->p[i].at[q] - b->p[j].at[q];
        const float s = blt_dot(w, a->d); for (int q = 0; q < 3; q++) if (fabsf(w[q] - s * a->d[q]) > 2.f) return 0;
    }
    return 1;
}
static long blt_far_turn(const Blt *b) {                          /* how far its pieces are turned from how they are modelled (4096 - a full turn) */
    long s = 0; for (int i = 0; i < b->np; i++) for (int q = 0; q < 3; q++) s += labs((long)((b->p[i].rt[q] + 2048) & 4095) - 2048L);
    return s;
}
static void blt_one_turn(void) {                                  /* the families whose routines turn the same pieces differently: one turn for all of them */
    if (!blt_turn_env()) return;
    for (int f = 0; f < s_blt_fn; f++) {
        const Blt *c = NULL; int mix = 0;
        for (int j = 0; j < s_blt_n; j++) if (s_blt[j].fam == f && (!c || blt_far_turn(&s_blt[j]) < blt_far_turn(c))) c = &s_blt[j];
        for (int w = 0; w < 2 && c; w++) for (int j = 0; j < s_blt_n; j++) if (s_blt[j].fam == f) for (int i = 0; i < s_blt[j].np; i++) {
            BltPart *p = &s_blt[j].p[i]; int q = 0; while (q < c->np && (c->p[q].k != p->k || c->p[q].gp != p->gp)) q++;
            if (q == c->np) continue;
            if (!w) { for (int r = 0; r < 3; r++) mix |= (c->p[q].rt[r] ^ p->rt[r]) & 4095; }
            else if (mix) { p->one = 1; memcpy(p->lr, c->p[q].rt, sizeof p->lr); }
        }
        if (mix) fprintf(stderr, "running scenery: ST%03X row %d - its routines turn the pieces differently: it is drawn as routine %d has them, turned by (%d,%d,%d), in every shot%c", (unsigned)s_bk_st, f,
                         c->sub, c->p[0].rt[0], c->p[0].rt[1], c->p[0].rt[2], 10);
    }
}
static const int16_t *blt_rt(const Blt *b, const BltSt *t, int p) { return b->p[p].one ? b->p[p].lr : t->rt[p]; }      /* the turn a piece of the endless row is drawn by */
static void blt_build(const uint8_t *ram) {                        /* once for the room's script */
    extern int g_savestate_loads; static uint32_t sig = 0u; static int ld = -1, room = -1;
    if (!s_ss_sig || s_ss_nsub <= 0 || ss_room_sig(ram) != s_ss_sig) { s_blt_n = s_blt_fn = s_evr_n = s_blt_tn = 0; sig = 0u; return; }      /* the script is not read yet */
    if (sig == s_ss_sig && room == s_bk_st && ld == g_savestate_loads) return;
    sig = s_ss_sig; room = s_bk_st; ld = g_savestate_loads; s_blt_n = s_blt_fn = s_evr_n = s_blt_tn = 0; s_blt_lkn = 0; s_blt_ext = 0.f;
    static uint32_t mg[64]; static int16_t mp[64][6]; memset(mg, 0, sizeof mg); memset(mp, 0, sizeof mp);
    uint8_t ends[256]; memset(ends, 1, sizeof ends); int any = 0;
    for (int i = 0; i < s_ss_nsub && i < 256; i++) {               /* where the script makes the pieces; the routines that turn back for ever */
        uint32_t pc = s_ss_subpc[i]; const uint32_t end = ss_sub_end(i);
        for (int st = 0; pc + 4u <= end && pc + 36u < 0x200000u && st < 8000; st++) {
            const uint8_t op = ram[pc]; const int32_t rel = (int32_t)(int16_t)(uint16_t)(ram[pc + 2] | (ram[pc + 3] << 8));
            if (op == 0x23 && ram[pc + 1] < 64 && !mg[ram[pc + 1]]) { const int k = ram[pc + 1]; mg[k] = rrm_u32(ram, pc + 8u) & 0x1FFFFFu; for (int q = 0; q < 6; q++) mp[k][q] = rrm_s16(ram, pc + 12u + 2u * (uint32_t)q); }
            else if (((op == 0x0E && ram[pc + 1] == 0) || op == 0x0C) && rel < 0) { ends[i] = 0; any = 1; }
            const uint32_t n = ss_cmd_len(ram, pc); if (!n) break; pc += n;
        }
    }
    if (!any) return;
    enum { CAP = 9000 };
    BltRun *R = (BltRun *)malloc(CAP * sizeof *R); if (!R) return;
    const double t0 = rm_ms(); int nrow = 0;
    for (int i = 1; i < s_ss_nsub && i < 256; i++) {
        if (ends[i]) continue;
        uint64_t ev = 0; int ask = 0; const int nr = blt_sim(ram, i, mg, (const int16_t (*)[6])mp, R, CAP, &ev, &ask);
        if (!nr) continue;
        const uint32_t lo = s_ss_subpc[i], hi = ss_sub_end(i);
        if (ev && !ask && s_evr_n < BLT_SUBS) { s_evr[s_evr_n].lo = lo; s_evr[s_evr_n].hi = hi; s_evr[s_evr_n].mask = ev; s_evr_n++; }
        const int n0 = s_blt_n; blt_add(i, R, nr);
        for (int j = n0; j < s_blt_n; j++) { s_blt[j].lo = lo; s_blt[j].hi = hi; nrow += s_blt[j].row; }
    }
    free(R);
    if (!nrow) s_blt_n = 0;                                        /* a single thing that goes past, without a row beside it (the shaft of a lift) - as before */
    for (int j = 0; j < s_blt_n; j++) {
        int f = -1; for (int i = 0; i < j && f < 0; i++) if (blt_akin(&s_blt[i], &s_blt[j])) f = s_blt[i].fam;
        if (f < 0) { f = s_blt_fn++; memset(&s_blt_f[f], 0, sizeof s_blt_f[f]); s_blt_f[f].row = s_blt[j].row; s_blt_f[f].a = s_blt_f[f].n = -1; }
        s_blt[j].fam = f;
    }
    blt_one_turn();
    if (s_blt_n && blt_slow_env()) for (int i = 1; i < s_ss_nsub && i < 256; i++) {      /* 29.12.2026: the other routines that move the pieces of the rows, and nothing else */
        uint64_t mk = 0; uint32_t pc = s_ss_subpc[i], fm = 0u; const uint32_t end = ss_sub_end(i); int sel = -1, own = 0; for (int j = 0; j < s_blt_n; j++) own |= s_blt[j].sub == i;
        for (int st = 0; !own && pc + 4u <= end && pc + 36u < 0x200000u && st < 8000; st++) {
            const uint8_t op = ram[pc]; if (op == 0x22) sel = ram[pc + 1] == 3 && ram[pc + 2] < 64 ? ram[pc + 2] : -1; else if (op == 0x31 && sel >= 0) mk |= 1ull << sel;
            const uint32_t n = ss_cmd_len(ram, pc); if (!n) break; pc += n;
        }
        for (int f = 0; f < s_blt_fn && mk; f++) for (int j = 0; j < s_blt_n; j++) if (s_blt[j].fam == f) { uint64_t m = 0; for (int p = 0; p < s_blt[j].np; p++) m |= 1ull << s_blt[j].p[p].k; if ((mk & m) == m) fm |= 1u << f; break; }
        for (int j = 0; j < s_blt_n; j++) if ((fm >> s_blt[j].fam) & 1u) for (int p = 0; p < s_blt[j].np; p++) mk &= ~(1ull << s_blt[j].p[p].k);
        if (!fm || mk || s_blt_tn >= BLT_SUBS) continue;
        s_blt_t[s_blt_tn].sub = i; s_blt_t[s_blt_tn].lo = s_ss_subpc[i]; s_blt_t[s_blt_tn].hi = end; s_blt_t[s_blt_tn++].fam = fm;
        fprintf(stderr, "running scenery: ST%03X routine %d slows down, or leads in another way, the rows%s%s%s%s of it%c", (unsigned)s_bk_st, i, fm & 1u ? " 0" : "", fm & 2u ? " 1" : "", fm & 4u ? " 2" : "", fm & ~7u ? " 3.." : "", 10);
    }
    for (int j = 0; j < s_blt_n; j++) {
        const Blt *b = &s_blt[j]; char l[400]; int n = 0; l[0] = 0;
        for (int i = 0; i < b->np && n < 360; i++) n += snprintf(l + n, sizeof l - (size_t)n, " %d@%.0f", b->p[i].k, b->row ? b->p[i].u : -b->p[i].u);
        fprintf(stderr, "running scenery: ST%03X routine %d, row %d - %s: a step (%.0f,%.0f,%.0f) a tick, %s %.0f; slots%s%c", (unsigned)s_bk_st, b->sub, b->fam, b->row ? "a row of pieces" : "what goes past one after another", b->v[0], b->v[1], b->v[2],
                b->row ? "put back by" : "a round of", b->round, l, 10);
    }
    for (int j = 0; j < s_evr_n; j++) { char l[200]; int n = 0; l[0] = 0; for (int k = 0; k < 64 && n < 180; k++) if ((s_evr[j].mask >> k) & 1u) n += snprintf(l + n, sizeof l - (size_t)n, " %d", k);
        fprintf(stderr, "running scenery: ST%03X - kept in motion about one place for ever: slots%s%c", (unsigned)s_bk_st, l, 10); }
    if (s_blt_n || s_evr_n) fprintf(stderr, "running scenery: ST%03X - read from the script in %.1f ms%c", (unsigned)s_bk_st, rm_ms() - t0, 10);
}
static const BltLook *blt_look(const uint8_t *ram, uint32_t gp, const int16_t *rt, const float *d) {
    gp &= 0x1FFFFFu;
    for (int i = 0; i < s_blt_lkn; i++) if (s_blt_lk[i].gp == gp && !memcmp(s_blt_lk[i].rt, rt, 6) && blt_same(s_blt_lk[i].d, d, 1e-3f)) return s_blt_lk[i].n > 0 ? &s_blt_lk[i] : NULL;
    if (s_blt_lkn >= (int)(sizeof s_blt_lk / sizeof s_blt_lk[0])) return NULL;
    BltLook *L = &s_blt_lk[s_blt_lkn++]; memset(L, 0, sizeof *L); L->gp = gp; memcpy(L->rt, rt, 6); memcpy(L->d, d, sizeof L->d);
    if (gp < 0x100000u || gp + 12u >= 0x200000u) return NULL;
    const uint32_t tri = rrm_u32(ram, gp) & 0x1FFFFFu, quad = rrm_u32(ram, gp + 4u) & 0x1FFFFFu; const int nt = rrm_u16(ram, gp + 8u), nq = rrm_u16(ram, gp + 10u);
    if (nt + nq <= 0 || nt > 4000 || nq > 4000 || (nt && (tri < 0x100000u || tri + 40u * (uint32_t)nt > 0x200000u)) || (nq && (quad < 0x100000u || quad + 52u * (uint32_t)nq > 0x200000u))) return NULL;
    float M[9] = { 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f }; if (rt[0] | rt[1] | rt[2]) bp_rot(rt[0], rt[1], rt[2], M);
    L->b[0] = L->b[1] = L->b[2] = L->s0 = 1e9f; L->b[3] = L->b[4] = L->b[5] = L->s1 = -1e9f;
    double A = 0.0, U = 0.0, li[2] = { 0.0, 0.0 }; long nl[2] = { 0, 0 };
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < nt + nq; i++) {
        const int nv = i < nt ? 3 : 4; const uint32_t rec = i < nt ? tri + 40u * (uint32_t)i : quad + 52u * (uint32_t)(i - nt); float p[4][3], u[4], v[4];
        for (int c = 0; c < nv; c++) {
            const uint32_t a = rec + 8u * (uint32_t)c; const float m[3] = { (float)rrm_s16(ram, a), (float)rrm_s16(ram, a + 2u), (float)rrm_s16(ram, a + 4u) };
            for (int r = 0; r < 3; r++) p[c][r] = M[r * 3] * m[0] + M[r * 3 + 1] * m[1] + M[r * 3 + 2] * m[2];
            u[c] = (float)ram[a + 6u]; v[c] = (float)ram[a + 7u]; const float s = blt_dot(p[c], d);
            if (!pass) { for (int r = 0; r < 3; r++) { if (p[c][r] < L->b[r]) L->b[r] = p[c][r]; if (p[c][r] > L->b[3 + r]) L->b[3 + r] = p[c][r]; } if (s < L->s0) L->s0 = s; if (s > L->s1) L->s1 = s; }
            else {
                const float e = 0.06f * (L->s1 - L->s0) + 1.f; const uint32_t col = rrm_u32(ram, rec + 8u * (uint32_t)nv + 4u + 4u * (uint32_t)c); const double w = (col & 255u) + ((col >> 8) & 255u) + ((col >> 16) & 255u);
                if (s < L->s0 + e) { li[0] += w; nl[0]++; }
                if (s > L->s1 - e) { li[1] += w; nl[1]++; }
            }
        }
        if (!pass) for (int h = 0; h + 2 < nv; h++) {
            const float *a = p[h], *b = p[h + 1], *c = p[h + 2]; const float x[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, y[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            const float cr[3] = { x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0] };
            A += 0.5 * sqrt((double)blt_dot(cr, cr)); U += 0.5 * fabs((double)((u[h + 1] - u[h]) * (v[h + 2] - v[h]) - (u[h + 2] - u[h]) * (v[h + 1] - v[h])));
        }
    }
    L->n = nt + nq; L->dens = A > 1.0 ? (float)(1000.0 * sqrt(U / A)) : 0.f; L->l0 = nl[0] ? (float)(li[0] / nl[0]) : 0.f; L->l1 = nl[1] ? (float)(li[1] / nl[1]) : 0.f;
    return L;
}
/* ==== A WALK OF THE ROOM */
static uint32_t blt_ent(uint32_t S, int k) { return S + 0x7CDCu + 136u * (uint32_t)k; }
static void blt_now(const uint8_t *ram, uint32_t S, Blt *b) {      /* b->n - by the table as it is now */
    BltSt *n = &b->n; memset(n, 0, sizeof *n);
    float j0 = 0.f; int ok = b->row, got = -1; const float lo = blt_clk_env() ? -(float)b->nt : 0.f, hi = blt_clk_env() ? 4.f * (float)b->nt : (float)b->nt - 1.f;      /* two routines on one row put it farther than one does: the pieces must stand as one row, that is all */
    for (int p = 0; p < b->np; p++) {
        const BltPart *P = &b->p[p]; const uint32_t e = blt_ent(S, P->k), gp = rrm_u32(ram, e + 60u) & 0x1FFFFFu, par = rrm_u32(ram, e + 64u) & 0x1FFFFFFFu;
        n->gp[p] = P->gp ? P->gp : gp; for (int q = 0; q < 3; q++) n->rt[p][q] = P->gp ? P->rt[q] : rrm_s16(ram, e + 40u + 2u * (uint32_t)q);
        if (!b->run) continue;
        float w[3], c[3]; for (int q = 0; q < 3; q++) { c[q] = (float)rrm_s16(ram, e + 32u + 2u * (uint32_t)q); w[q] = c[q] - P->at[q]; }
        const float s = blt_dot(w, b->d); int at = gp >= 0x100000u && gp + 12u < 0x200000u && (!par || par == ((S + 180u) & 0x1FFFFFFFu)); for (int q = 0; q < 3; q++) if (fabsf(w[q] - s * b->d[q]) > 2.f) at = 0;
        if (b->row) { const float j = s / b->vl; if (!p) { j0 = j; memcpy(n->pl, c, sizeof c); } if (!at || fabsf(j - j0) > 0.01f || j < lo - 0.01f || j > hi + 0.01f) ok = 0; }
        else if (at && got < 0 && (rrm_u32(ram, e + 48u) & 3u) == 3u && (!P->gp || P->gp == gp) && s > -1.5f * b->vl && blt_dot(c, b->d) < P->s1 + 1.5f * b->vl) { got = p; memcpy(n->pl, c, sizeof c); }
    }
    if (!b->run) return;
    if (b->row) n->met = ok; else if (got >= 0) { n->met = 1; n->cur = got; }
}
/* the best piece of a row, how long it is, how far the row of the game reaches - when the table holds other groups than before */
static void blt_choose(const uint8_t *ram, Blt *b) {
    const BltSt *t = &b->n; uint32_t g = 2166136261u; for (int p = 0; p < b->np; p++) g = (g ^ t->gp[p]) * 16777619u;
    if (g == b->gsig) return;
    b->gsig = g; b->best = -1; b->ext = b->len = b->sh = 0.f; b->in0 = 1e9f; b->in1 = -1e9f; float bd = 0.f; int bn = 0; float bz = 0.f;
    for (int p = 0; p < b->np; p++) {
        const BltLook *L = blt_look(ram, t->gp[p], t->rt[p], b->d); if (!L) continue;
        const float u = blt_dot(b->p[p].at, b->d), lo = u + L->s0, hi = b->p[p].s1 + L->s1, len = roundf((L->s1 - L->s0) / b->round) * b->round, mid = fabsf(u + 0.5f * (L->s0 + L->s1));
        b->ext = fmaxf(b->ext, fmaxf(fabsf(lo), fabsf(hi))); b->in0 = fminf(b->in0, b->p[p].s1 + L->s0); b->in1 = fmaxf(b->in1, u + L->s1);      /* it runs along +d: its back is farthest forward at the end of the run, its front farthest back at the start */
        if (!b->row || len < 1.f || fabsf(len - (L->s1 - L->s0)) > 0.02f * len || fminf(L->l0, L->l1) < 0.5f * fmaxf(L->l0, L->l1)) continue;      /* not a whole number of steps back, or it fades: not for the row */
        const int better = b->best < 0 || L->dens > bd * 1.05f || (L->dens > bd * 0.95f && (L->n > bn || (L->n == bn && mid < bz)));
        if (better) { b->best = p; b->len = len; bd = L->dens; bn = L->n; bz = mid; }
    }
    if (b->ext > s_blt_ext) s_blt_ext = b->ext;
    if (b->best >= 0 && b->p[b->best].one) { const BltLook *L = blt_look(ram, t->gp[b->best], t->rt[b->best], b->d); if (L) { const float s0 = L->s0; L = blt_look(ram, t->gp[b->best], b->p[b->best].lr, b->d); if (L) b->sh = s0 - L->s0; } }
    static int said = 0;
    if (said < 60) { said++; fprintf(stderr, "running scenery: ST%03X routine %d - the row of the game reaches %.0f; its best piece is that of slot %d (group %06X, %.0f long, %.1f texels a metre): laid %.0f to both ends%c", (unsigned)s_bk_st, b->sub, b->ext,
                        b->best >= 0 ? b->p[b->best].k : -1, b->best >= 0 ? t->gp[b->best] : 0u, b->len, bd, s_blt_ext * blt_far(), 10); }
}
/* the clock by the table: the place along the way of the best piece of a row, of the first of the round of what goes past */
static float blt_tell(const Blt *b, const BltSt *t) { return blt_dot(t->pl, b->d) - b->p[t->cur].u + (b->row && b->best >= 0 ? b->p[b->best].u + b->sh : 0.f); }
static float blt_turn(const Blt *b) { return b->row && b->len >= 1.f ? b->len : b->round; }      /* after this way it is the same picture again */
/* the clock s of o told by the pieces of b, the routine that takes over: a row goes on piece by piece; of what goes past the one nearest to the boat stays where it is */
static float blt_over(const uint8_t *ram, const Blt *o, const Blt *b, float s) {
    if (o->row) {
        const BltLook *K = o->best >= 0 ? blt_look(ram, o->n.gp[o->best], blt_rt(o, &o->n, o->best), o->d) : NULL, *L = b->best >= 0 ? blt_look(ram, b->n.gp[b->best], blt_rt(b, &b->n, b->best), b->d) : NULL;
        return K && L ? s + K->s0 - L->s0 : s;
    }
    float bq = 1e30f, r = blt_tell(b, &b->n);
    for (int i = 0; i < o->np; i++) {
        const float q0 = s + o->p[i].u, q = q0 - o->round * roundf(q0 / o->round); if (fabsf(q) >= fabsf(bq)) continue;
        for (int j = 0; j < b->np; j++) if (b->p[j].k == o->p[i].k && b->p[j].gp == o->p[i].gp) { bq = q; r = q - b->p[j].u; break; }
    }
    return r;
}
static void blt_begin(const uint8_t *ram, uint32_t S) {            /* before the room is drawn: which of them are at work */
    extern int g_savestate_loads, g_dc_orig_mode; static long pass = -10; static int room = -1, ld = -1;
    memset(s_blt_of, 0, sizeof s_blt_of); memset(s_blt_any, 0, sizeof s_blt_any); s_blt_live = 0;
    if (s_rl_target != 1 || g_dc_calc_on || !ram || !blt_env()) return;
    s_evr_now = 0; blt_build(ram);
    const int cont = pass == s_rl_passno - 1 && room == s_bk_st && ld == g_savestate_loads;      /* the walk before was one of this room: the picture is made of its records */
    pass = s_rl_passno; room = s_bk_st; ld = g_savestate_loads;
    if (cont && s_blt_z.q >= 0) { s_blt_z.have = 1; memcpy(s_blt_z.R0, s_blt_z.Rn, sizeof s_blt_z.R0); memcpy(s_blt_z.T0, s_blt_z.Tn, sizeof s_blt_z.T0); } else if (!cont) s_blt_z.have = 0;
    s_blt_z.q = -1;
    if (!s_evr_n && !s_blt_n) return;
    uint32_t pcs[10]; int np = 0, run;                             /* the routines that run now: the tasks of the script */
    for (int t = 0; t < 10; t++) { const uint32_t tk = 0xC5010u + 176u * (uint32_t)t; if (ram[tk + 5u] == 1 || ram[tk + 5u] == 2) pcs[np++] = rrm_u32(ram, tk + 0x58u) & 0x1FFFFFu; }
#define BLT_RUNS(a, b) do { run = 0; for (int q = 0; q < np; q++) run |= pcs[q] >= (a) && pcs[q] < (b); } while (0)
    for (int i = 0; i < s_evr_n; i++) { BLT_RUNS(s_evr[i].lo, s_evr[i].hi); if (run) s_evr_now |= s_evr[i].mask; }
    static BltSt was[BLT_N];                                       /* the table of the walk before */
    uint32_t led = 0u, slow = 0u, hold = 0u;                       /* 29.12.2026: the families an endless routine leads; a routine that slows them down; nobody: it has come to a stop, or the next routine begins a tick later */
    for (int i = 0; i < s_blt_tn; i++) { BLT_RUNS(s_blt_t[i].lo, s_blt_t[i].hi); if (run) slow |= s_blt_t[i].fam; }
    for (int i = 0; i < s_blt_n; i++) { Blt *b = &s_blt[i]; BLT_RUNS(b->lo, b->hi); b->run = run; if (run) led |= 1u << b->fam; }
#undef BLT_RUNS
    slow &= ~led;
    if (s_blt_tn && cont) for (int f = 0; f < s_blt_fn; f++) { BltFam *F = &s_blt_f[f]; if (F->n < 0 || (((led | slow) >> f) & 1u)) { F->idle = 0; continue; } if (F->slow || F->idle < 4) { F->idle++; hold |= 1u << f; } }
    for (int i = 0; i < s_blt_n; i++) { Blt *b = &s_blt[i]; if (((slow | hold) >> b->fam) & 1u) b->run = 1; was[i] = b->n; blt_now(ram, S, b); }
    const int clk = blt_clk_env(); int rows = 0, goes = -1;
    for (int f = 0; f < s_blt_fn; f++) {
        BltFam *F = &s_blt_f[f]; const int pv = cont ? F->n : -1; int now = -1, lead = 0;
        for (int i = 0; i < s_blt_n; i++) if (s_blt[i].fam == f) { lead += s_blt[i].run; if (s_blt[i].n.met && (now < 0 || i == pv)) now = i; }      /* the one that had it keeps it */
        if (now >= 0) F->gap = 0;
        else if (pv >= 0 && !((hold >> f) & 1u) && (clk ? lead : s_blt[pv].run) && F->gap < (F->row ? (clk ? 4 : 0) : ((slow >> f) & 1u) ? 4 : 120)) {      /* the next routine has not laid it yet; between two things that go past the game shows none: it goes on by the step */
            Blt *b = &s_blt[now = pv]; F->gap++; b->n = was[now]; b->n.met = 0; for (int q = 0; q < 3; q++) b->n.pl[q] += b->v[q] * F->st;
        }
        F->a = cont ? pv : now; F->n = now; const int slw = ((slow | (F->slow ? hold : 0u)) >> f) & 1u; if (!slw && F->st != 2.f) F->st = 1.f;
        Blt *A = F->a >= 0 ? &s_blt[F->a] : NULL; if (A) A->a = cont ? was[F->a] : A->n;
        if (F->row) { rows += A || now >= 0; if (A || now >= 0) for (int i = 0; i < s_blt_n; i++) if (s_blt[i].fam == f) blt_choose(ram, &s_blt[i]); }
        if (slw) {                                                 /* 29.12.2026: by as much as the table has gone; where it is put back or laid anew - by the step before; it stands - it stands */
            if (!F->slow) { F->st = 1.f; F->stuck = 0; }
            if (A && F->a == now && A->a.met && A->n.met && A->a.cur == A->n.cur) {
                const float g = blt_tell(A, &A->n) - blt_tell(A, &A->a);
                if (g > -1.5f && g < 1.5f) { if (F->st > 0.1f && F->stuck < 2) F->stuck++; else F->st = 0.f; }      /* the routine has only begun, its first step comes with the next tick */
                else if (g > 0.f && g < 1.02f * A->vl) { F->st = g / A->vl; F->stuck = 0; }
                else if ((hold >> f) & 1u) F->n = -1;              /* laid anew, and nobody leads it: the row is over */
            } else if (((hold >> f) & 1u) && !(A && F->a == now)) F->n = -1;
        } else if ((hold >> f) & 1u) { if (now < 0 || !A) F->n = -1; }      /* between two routines: on by the step */
        else if (A && F->a == now && A->a.met && A->n.met) {     /* by one step; in Original, where the pieces are at the places of the table, by two where two routines lead it; the same place - the game stands */
            float g = blt_tell(A, &A->n) - blt_tell(A, &A->a); g -= A->round * floorf(g / A->round + 1e-3f); const int k = (int)roundf(g / A->vl), stands = !k && fabsf(g) < 1.5f;
            F->st = stands ? 0.f : k == 2 && lead > 1 && g_dc_orig_mode ? 2.f : 1.f; if (goes < 1) goes = !stands;
        }
        F->slow = F->n >= 0 && slw;
    }
    for (int f = 0; f < s_blt_fn; f++) {                           /* one time for all of them: a thing that waits at the start of its way stands by the table while the walls go */
        BltFam *F = &s_blt_f[f]; const Blt *A = F->a >= 0 ? &s_blt[F->a] : NULL, *N = F->n >= 0 ? &s_blt[F->n] : NULL; if (!F->slow) { if (goes == 0) F->st = 0.f; else if (goes == 1 && F->st == 0.f && !g_dc_orig_mode) F->st = 1.f; }
        if (A) F->s = clk && F->ok ? F->sn : blt_tell(A, &A->a);
        F->ok = 0;
        if (N) { F->sn = A ? F->s + A->vl * F->st : blt_tell(N, &N->n); if (A && A != N) F->sn = blt_over(ram, A, N, F->sn); const float w = blt_turn(N); F->sn -= w * floorf(F->sn / w); F->ok = 1; }
    }
    if (!rows) { for (int f = 0; f < s_blt_fn; f++) s_blt_f[f].a = s_blt_f[f].n = -1; return; }      /* nothing goes past without a row beside it */
    s_blt_live = 1;
    for (int f = 0; f < s_blt_fn; f++) for (int w = 0; w < 2; w++) {
        const int i = w ? s_blt_f[f].n : s_blt_f[f].a; if (i < 0) continue;
        for (int p = 0; p < s_blt[i].np; p++) { const int k = s_blt[i].p[p].k; if (!w) s_blt_of[k] = (int8_t)(1 + i); s_blt_any[k] = (int8_t)(1 + i); }
    }
}
static int blt_is(int k) { return k >= 0 && k < 64 && s_blt_of[k]; }
static int blt_ever(int k) { return k >= 0 && k < 64 && ((s_evr_now >> k) & 1u); }
static int blt_rec(const uint8_t *ram, uint32_t rec) {              /* a polygon of a piece of the rows in the picture (pt_rt_room.inl) */
    rec &= 0x1FFFFFu;
    for (int f = 0; f < s_blt_fn; f++) {
        const BltFam *F = &s_blt_f[f]; const int i = F->a >= 0 ? F->a : F->n; if (!F->row || i < 0) continue;
        const Blt *b = &s_blt[i]; const BltSt *t = F->a >= 0 ? &b->a : &b->n;
        for (int p = 0; p < b->np; p++) {
            const uint32_t g = t->gp[p] & 0x1FFFFFu; if (g < 0x100000u || g + 12u >= 0x200000u) continue;
            const uint32_t a = rrm_u32(ram, g) & 0x1FFFFFu, q = rrm_u32(ram, g + 4u) & 0x1FFFFFu;
            if ((rec >= a && rec < a + 40u * rrm_u16(ram, g + 8u)) || (rec >= q && rec < q + 52u * rrm_u16(ram, g + 10u))) return 1;
        }
    }
    return 0;
}
/* 30.12.2026 (gpu_vk_raster.cpp lt_way_make): a polygon of a piece of the rows of this room, whether they run now or not; rec 0 - has the room any */
int dc_belt_poly(int room, uint32_t rec) {
    const uint8_t *ram = memory_get_ram_ptr(); if (!ram || room != s_bk_st || s_blt_n <= 0) return 0;
    if (!rec) return 1;
    rec &= 0x1FFFFFu;
    for (int j = 0; j < s_blt_n; j++) {
        const Blt *b = &s_blt[j]; if (!b->row) continue;
        for (int p = 0; p < b->np; p++) {
            const uint32_t g = (b->p[p].gp ? b->p[p].gp : rrm_u32(ram, 0xB7850u + 0x7CDCu + 136u * (uint32_t)b->p[p].k + 60u)) & 0x1FFFFFu; if (g < 0x100000u || g + 12u >= 0x200000u) continue;
            const uint32_t a = rrm_u32(ram, g) & 0x1FFFFFu, q = rrm_u32(ram, g + 4u) & 0x1FFFFFu;
            if ((rec >= a && rec < a + 40u * rrm_u16(ram, g + 8u)) || (rec >= q && rec < q + 52u * rrm_u16(ram, g + 10u))) return 1;
        }
    }
    return 0;
}
static int blt_rows(void) { return s_blt_live; }      /* a row runs past now (pt_renderer.c: what the event left behind with the hall) */
static int blt_group(uint32_t gp) {                                /* a group of a treadmill in the picture: nobody else draws it */
    if (s_blt_live) for (int f = 0; f < s_blt_fn; f++) if (s_blt_f[f].a >= 0) { const Blt *b = &s_blt[s_blt_f[f].a]; for (int p = 0; p < b->np; p++) if (b->a.gp[p] == (gp & 0x1FFFFFu)) return 1; }
    return 0;
}
/* the walk has come to an entry of the table and knows its matrices: where the room's zero is in the picture (R, TR - with the place pl) and in the next tick (Rn, Tn - with pn). The nearest piece with a history tells it the most exactly */
static void blt_zero(const uint8_t *ram, uint32_t S, int k, int hist, const float *R, const float *TR, const float *pl, const float *Rn, const float *Tn, const float *pn) {
    if (!s_blt_live) return;
    if (k >= 0 && k < 64 && s_blt_v[k][1] != s_rl_passno) { s_blt_v[k][0] = s_blt_v[k][1]; s_blt_v[k][1] = s_rl_passno; }
    const uint32_t e = blt_ent(S, k), par = rrm_u32(ram, e + 64u) & 0x1FFFFFFFu; const int rt[3] = { rrm_s16(ram, e + 40u), rrm_s16(ram, e + 42u), rrm_s16(ram, e + 44u) }, turn = rt[0] | rt[1] | rt[2];
    if (ram[e + 46u] || (par && par != ((S + 180u) & 0x1FFFFFFFu))) return;
    const float f = fmaxf(fabsf(pl[0]), fmaxf(fabsf(pl[1]), fabsf(pl[2]))); const int q0 = (hist ? 2 : 0) + (turn ? 0 : 1);
    if (q0 < s_blt_z.q || (q0 == s_blt_z.q && f >= s_blt_z.far_)) return;
    float M[9] = { 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f }; if (turn) bp_rot(rt[0], rt[1], rt[2], M);
    s_blt_z.q = q0; s_blt_z.far_ = f;
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
        s_blt_z.R[i * 3 + j] = R[i * 3] * M[j * 3] + R[i * 3 + 1] * M[j * 3 + 1] + R[i * 3 + 2] * M[j * 3 + 2];
        s_blt_z.Rn[i * 3 + j] = Rn[i * 3] * M[j * 3] + Rn[i * 3 + 1] * M[j * 3 + 1] + Rn[i * 3 + 2] * M[j * 3 + 2];
    }
    for (int i = 0; i < 3; i++) { s_blt_z.T[i] = TR[i] - blt_dot(&s_blt_z.R[i * 3], pl); s_blt_z.Tn[i] = Tn[i] - blt_dot(&s_blt_z.Rn[i * 3], pn); }
}
/* the motion of the room in this tick by the zero of the room, when the piece it is told by (k, the pair of the pass) runs itself: A - the picture, N - the next tick. 1 - it does */
static int blt_pair(const uint8_t *ram, uint32_t S, int k, const float *Ra, const float *Ta, const float *Rc, const float *Tc, float *oRa, float *oTa, float *oRn, float *oTn) {
    if (k < 0 || k >= 64 || !s_blt_any[k]) return 0;
    const uint32_t e = blt_ent(S, k); const int rt[3] = { rrm_s16(ram, e + 40u), rrm_s16(ram, e + 42u), rrm_s16(ram, e + 44u) }; float M[9] = { 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f };
    if (rt[0] | rt[1] | rt[2]) bp_rot(rt[0], rt[1], rt[2], M);
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) {
        oRa[i * 3 + j] = Ra[i * 3] * M[j * 3] + Ra[i * 3 + 1] * M[j * 3 + 1] + Ra[i * 3 + 2] * M[j * 3 + 2];
        oRn[i * 3 + j] = Rc[i * 3] * M[j * 3] + Rc[i * 3 + 1] * M[j * 3 + 1] + Rc[i * 3 + 2] * M[j * 3 + 2];
    }
    const float pa[3] = { (float)s_rl_prevPL[k][0], (float)s_rl_prevPL[k][1], (float)s_rl_prevPL[k][2] }, pn[3] = { (float)rrm_s16(ram, e + 32u), (float)rrm_s16(ram, e + 34u), (float)rrm_s16(ram, e + 36u) };
    for (int i = 0; i < 3; i++) { oTa[i] = Ta[i] - blt_dot(&oRa[i * 3], pa); oTn[i] = Tc[i] - blt_dot(&oRn[i * 3], pn); }
    return 1;
}
typedef struct { const float *D, *T; float h, ofx, ofy, wsx; uint32_t lm; } BltCam;
static int blt_out(const BltCam *c, const float *p, const float *b) {      /* the box b at the place p is beside the picture or behind the eye */
    unsigned all = 31u;
    for (int i = 0; i < 8 && all; i++) {
        const float w[3] = { p[0] + b[(i & 1) ? 3 : 0], p[1] + b[(i & 2) ? 4 : 1], p[2] + b[(i & 4) ? 5 : 2] }; float v[3], q[3]; unsigned o = 0u;
        for (int r = 0; r < 3; r++) v[r] = blt_dot(&s_blt_z.R[r * 3], w) + s_blt_z.T[r];
        for (int r = 0; r < 3; r++) q[r] = blt_dot(&c->D[r * 3], v) + c->T[r];
        const float x = c->h * q[0] * c->wsx, y = c->h * q[1], z = q[2];
        if (z < 1.f) o |= 1u;
        if (x < -(c->ofx + 24.f) * z) o |= 2u;
        if (x > (c->ofx + 24.f) * z) o |= 4u;
        if (y < -(c->ofy + 24.f) * z) o |= 8u;
        if (y > (c->ofy + 24.f) * z) o |= 16u;
        all &= o;
    }
    return all != 0u;
}
/* one piece of it at the place p of the picture */
static int blt_put(const uint8_t *ram, const BltCam *c, const BltLook *L, const float *p, const float *d, float reach, float f0, int nearest) {
    const float s = blt_dot(p, d), a = s + L->s0, z = s + L->s1; if (reach > 0.f && (a >= reach || z <= -reach)) return 0;
    const int far_ = a > BLT_NEAR || z < -BLT_NEAR; if (far_ && blt_out(c, p, L->b)) return 0;
    float M[9] = { 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f }, R[9], TR[3]; if (L->rt[0] | L->rt[1] | L->rt[2]) bp_rot(L->rt[0], L->rt[1], L->rt[2], M);
    for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) R[i * 3 + j] = s_blt_z.R[i * 3] * M[j] + s_blt_z.R[i * 3 + 1] * M[3 + j] + s_blt_z.R[i * 3 + 2] * M[6 + j]; TR[i] = blt_dot(&s_blt_z.R[i * 3], p) + s_blt_z.T[i]; }
    s_rl_fd.on = c->lm == 0xF000u ? 2 : 0; s_rl_fd.a = 1.f; s_rl_fd.g[0] = s_rl_fd.g[1] = s_rl_fd.g[2] = 0.f;
    if (reach > 0.f && (z > f0 || a < -f0)) {                      /* its paint goes dark by the way: 1 at f0, 0 at the end */
        const float sg = a + z >= 0.f ? 1.f : -1.f, k = 1.f / (reach - f0); if (!s_rl_fd.on) s_rl_fd.on = 1; s_rl_fd.a = (reach - sg * s) * k;
        for (int j = 0; j < 3; j++) s_rl_fd.g[j] = -sg * k * (d[0] * M[j] + d[1] * M[3 + j] + d[2] * M[6 + j]);
    }
    const uint32_t tri = rrm_u32(ram, L->gp) & 0x1FFFFFFFu, quad = rrm_u32(ram, L->gp + 4u) & 0x1FFFFFFFu; const int nt = rrm_u16(ram, L->gp + 8u), nq = rrm_u16(ram, L->gp + 10u);
    s_rl_belt = far_ ? 2 : 1; s_rl_no_camfb = nearest ? 0 : 1; s_rl_piece_npoly = nt + nq; s_rl_dim = 1.f; s_rl_lmid = c->lm; s_rl_emit_src = "belt";
    const RmCall rc = { ram, tri, quad, nt, nq, R, TR, c->D, c->T, c->h, c->ofx, c->ofy, c->wsx, 1, 1, -1, NULL, c->lm, NULL, 0u };
    if (!rm_piece(&rc)) {
        for (int i = 0; i < nt; i++) { s_rl_lmid = c->lm; rl_emit_poly(ram, tri + (uint32_t)i * 40u, 3, R, TR, c->D, c->T, c->h, c->ofx, c->ofy, c->wsx, 1, 1); }
        for (int i = 0; i < nq; i++) { s_rl_lmid = c->lm; rl_emit_poly(ram, quad + (uint32_t)i * 52u, 4, R, TR, c->D, c->T, c->h, c->ofx, c->ofy, c->wsx, 1, 1); }
    }
    s_rl_fd.on = 0; s_rl_belt = 0; s_rl_no_camfb = 0; s_rl_lmid = 0u;
    return 1;
}
/* 29.12.2026 (gpu_vk_raster.cpp -> dc_raster.frag rlFar; his slot 51, ST611, and the boat of ST60C under the rays: "it must go gradually into the dark there in the distance"): the way of the rows of this room, where they end on both sides and from where to where the
 * picture goes into black by the way from the eye. f: the ends along the way, the dark begins, the way x and z, 1 - without the rays too (the Original type: the short row of the game has no dark of its own), black. 0 - nothing runs past here. The ends are the same
 * at every tick: in Modern the ends of the long row, in Original what the row of the game covers all the time. DC_BELT_DARK=0 - as before; DC_BELT_DARK_FROM, DC_BELT_DARK_TO - from where to where, mm */
int dc_belt_fade(float *f) {
    static int on = -1; static float from = 12000.f, to = 45000.f;
    if (on < 0) { const char *e = getenv("DC_BELT_DARK"); on = (e && *e == '0') ? 0 : 1; if ((e = getenv("DC_BELT_DARK_FROM"))) from = fmaxf(0.f, (float)atof(e)); if ((e = getenv("DC_BELT_DARK_TO"))) to = fmaxf(from + 1000.f, (float)atof(e));
                  fprintf(stderr, "running scenery: under the rays, and in the Original type, it goes into black from %.0f to %.0f of the way from the eye: %s (DC_BELT_DARK=0 - lit alike all along, as before)%c", from, to, on ? "on" : "off", 10); }
    if (!on || !s_blt_live) return 0;
    extern int g_dc_orig_mode; const int orig = g_dc_orig_mode ? 1 : 0; const float *d = NULL; float big = 0.f, lo = -1e9f, hi = 1e9f;
    for (int i = 0; i < s_blt_fn; i++) { const BltFam *F = &s_blt_f[i]; if (F->a < 0 || !F->row) continue; const Blt *b = &s_blt[F->a]; if (b->in1 - b->in0 > big) { big = b->in1 - b->in0; d = b->d; } }
    if (!d) return 0;
    for (int i = 0; i < s_blt_fn; i++) {
        const BltFam *F = &s_blt_f[i]; if (F->a < 0 || !F->row) continue; const Blt *b = &s_blt[F->a]; if (b->in1 - b->in0 < 0.5f * big) continue;      /* a short one among them says nothing about the end */
        const int back = blt_dot(b->d, d) < 0.f; lo = fmaxf(lo, back ? -b->in1 : b->in0); hi = fminf(hi, back ? -b->in0 : b->in1);
    }
    if (!orig) { hi = s_blt_ext * blt_far(); lo = -hi; }
    f[0] = lo; f[1] = hi; f[2] = from; f[3] = d[0]; f[4] = d[2]; f[5] = (float)orig; f[6] = to;
    { static int rm = -1, om = -1; if (rm != (int)s_bk_st || om != orig) { rm = (int)s_bk_st; om = orig; fprintf(stderr, "running scenery: ST%03X - the rows end at %.0f and %.0f of the way %.2f %.2f (%s): the dark from %.0f, black at %.0f from the eye or at the end%c",
        (unsigned)s_bk_st, lo, hi, d[0], d[2], orig ? "the game's own" : "the long ones", from, to, 10); } }
    return 1;
}
/* what is see-through in it lies behind everything else that is: its triangles, last in the list of the walk, go to the front of it (the glass of the boat was laid first and the roof of the canal over it) */
static void blt_semi_first(int a) {
    const int n = s_rl_semi_n, m = n - a; if (a <= 0 || m <= 0) return;
    static float (*v)[3 * RR_VF] = NULL; static int cap = 0;
    if (cap < m) { free(v); v = malloc((size_t)m * sizeof *v); cap = v ? m : 0; }
    static int md[RL_MAXSEMI]; static uint32_t tg[RL_MAXSEMI]; static int8_t sd[RL_MAXSEMI]; static float dk[RL_MAXSEMI];
    if (!v) return;
    memcpy(v, s_rl_semi_v[a], (size_t)m * sizeof *v); memmove(s_rl_semi_v[m], s_rl_semi_v[0], (size_t)a * sizeof *v); memcpy(s_rl_semi_v[0], v, (size_t)m * sizeof *v);
#define BLT_ROT(A, B) do { for (int i = 0; i < m; i++) B[i] = A[a + i]; memmove(&A[m], &A[0], (size_t)a * sizeof A[0]); for (int i = 0; i < m; i++) A[i] = B[i]; } while (0)
    BLT_ROT(s_rl_semi_m, md); BLT_ROT(s_rl_semi_tag, tg); BLT_ROT(s_rl_semi_side, sd); BLT_ROT(s_rl_semi_dk, dk);
#undef BLT_ROT
}
static void blt_draw(const uint8_t *ram, uint32_t S, float h, float ofx, float ofy, float wsx, const float *D, const float *T, uint32_t room_tag, PwSnap *pw) {
    if (!s_blt_live) return;
    extern int g_dc_orig_mode; int nput = 0, any = 0;
    for (int f = 0; f < s_blt_fn; f++) {
        BltFam *F = &s_blt_f[f]; if (F->a < 0) continue;
        const Blt *b = &s_blt[F->a];
        if (b->a.met) { F->shown = 0u; for (int p = 0; p < b->np; p++) { const int k = b->p[p].k; if (s_blt_v[k][0] == s_rl_passno - 1 || s_blt_v[k][1] >= s_rl_passno - 1) F->shown |= 1u << p; } F->vis = F->shown != 0u; }      /* the walk before has come to it, or this one */
        any |= F->row && F->shown;
    }
    if (!any || (s_blt_z.q < 0 && !s_blt_z.have)) return;          /* the shot does not show it */
    const int moves = s_blt_z.q >= 0;                              /* the next tick is known */
    if (s_blt_z.q < 2 && s_blt_z.have) { memcpy(s_blt_z.R, s_blt_z.R0, sizeof s_blt_z.R); memcpy(s_blt_z.T, s_blt_z.T0, sizeof s_blt_z.T); }      /* no piece with a history: the next tick of the walk before is this picture */
    if (room_tag && moves) {                                       /* 30.12.2026: the biggest piece is the boat, and it rocks: the room itself goes by its zero - what has no pair of its own between two ticks goes with it (gte.cpp dc_pair_room_set) */
        extern int g_dc_dma_pass; extern void dc_pair_room_set(int pass, uint32_t tag); const uint32_t z = rl_ptag_of(37, 0x5A45524Fu, 0u, s_blt_z.R, s_blt_z.T, s_blt_z.Rn, s_blt_z.Tn);
        if (z) dc_pair_room_set(g_dc_dma_pass, z);
    }
    const int wide = !g_dc_orig_mode; const float reach = wide ? s_blt_ext * blt_far() : 0.f, f0 = 0.45f * reach;
    const uint32_t tag0 = s_rl_ptag; const int prow0 = s_rl_prow;
    const void *lh = rlobj_env() ? dc_lmst_pick(s_bk_st) : NULL;
    BltCam c; c.D = D; c.T = T; c.h = h; c.ofx = ofx; c.ofy = ofy; c.wsx = wsx; c.lm = lh && dc_relight_moving_on() ? (s_rl_law ? 0xF000u : 65535u) : 0u;      /* the lamps live, as the studio's light: without the game's paint */
    const int lk0 = s_rl_live_k, om0 = s_rl_ot_mode, os0 = s_rl_ot_slot, oo0 = s_rl_ot_order, ok0 = s_oc_k; const float pull0 = s_cur_plate_pull_units; const char *src0 = s_rl_emit_src;
    const int semi0 = s_rl_semi_n; struct { int prow; float st, v[3]; uint32_t tag; } W[BLT_N]; int nw = 0;      /* the ways between two ticks: what goes by the same step goes as one body */
    s_rl_live_k = -1; s_cur_plate_pull_units = 0.f; s_ga_cwv = 1; for (int q = 0; q < 3; q++) s_ga_cwT[q] = s_blt_z.T[q];
    for (int f = 0; f < s_blt_fn; f++) {
        const BltFam *F = &s_blt_f[f]; if (F->a < 0 || !F->vis) continue;
        const Blt *b = &s_blt[F->a]; const BltSt *a = &b->a;
        int w = 0; while (w < nw && (W[w].st != F->st || !blt_same(W[w].v, b->v, 0.5f))) w++;
        if (w == nw) {
            nw++; W[w].st = F->st; memcpy(W[w].v, b->v, sizeof W[w].v); W[w].tag = 0u; W[w].prow = -1; const int k0 = b->p[0].k; float Tn[3];
            if (moves) for (int i = 0; i < 3; i++) Tn[i] = s_blt_z.Tn[i] + F->st * blt_dot(&s_blt_z.Rn[i * 3], b->v);
            if (room_tag) W[w].tag = F->st != 0.f && moves ? rl_ptag_of(k0, 0x424C5431u, a->gp[0], s_blt_z.R, s_blt_z.T, s_blt_z.Rn, Tn) : room_tag;
            else if (pw && F->st != 0.f && moves && k0 < PW_SLOTS) {      /* under our camera: the row of its first piece carries all of it */
                if (!pw->ok[k0]) pw->n++;
                pw->ok[k0] = 1; pw->gp[k0] = a->gp[0]; W[w].prow = 240 + k0;
                for (int q = 0; q < 9; q++) { pw->Ra[k0][q] = s_blt_z.R[q]; pw->Rn[k0][q] = s_blt_z.Rn[q]; }
                for (int q = 0; q < 3; q++) { pw->Ta[k0][q] = s_blt_z.T[q]; pw->Tn[k0][q] = Tn[q]; }
            }
        }
        s_rl_ptag = W[w].tag; s_rl_prow = W[w].prow;
        const uint32_t e = blt_ent(S, b->p[b->row && b->best >= 0 ? b->best : a->cur].k); s_rl_ot_mode = ram[e + 72u]; s_rl_ot_slot = rrm_u16(ram, e + 74u); s_rl_ot_order = s_oc_k = b->p[a->cur].k;
        const float sa = blt_dot(a->pl, b->d);
        if (b->row && wide && b->best >= 0) {                      /* the endless row: its best piece from end to end; a place whose piece the game or the studio does not show stays empty */
            const BltLook *L = blt_look(ram, a->gp[b->best], blt_rt(b, a, b->best), b->d); if (!L) continue;
            const float *at = b->p[b->best].at, u0 = b->p[b->best].u, s0 = F->s;
            const int m0 = (int)ceilf((-reach - L->s1 - s0) / b->len), m1 = (int)floorf((reach - L->s0 - s0) / b->len);
            for (int m = m0; m <= m1; m++) {
                const float s = s0 + (float)m * b->len, mid = s + 0.5f * (L->s0 + L->s1); int near_ = -1; float nd = 1e30f;
                for (int p = 0; p < b->np; p++) {
                    const BltLook *K = blt_look(ram, a->gp[p], a->rt[p], b->d); if (!K) continue;
                    const float q = sa + b->p[p].u - b->p[0].u, d0 = fmaxf(0.f, fabsf(mid - (q + 0.5f * (K->s0 + K->s1))) - 0.5f * (K->s1 - K->s0)); if (d0 < nd) { nd = d0; near_ = p; }
                }
                if (near_ < 0 || !((F->shown >> near_) & 1u)) continue;
                float p[3]; for (int q = 0; q < 3; q++) p[q] = at[q] + b->d[q] * (s - u0);
                nput += blt_put(ram, &c, L, p, b->d, reach, f0, fabsf(mid) <= 0.5f * b->len + 1.f);
            }
        } else if (b->row) {                                       /* Original: the pieces of the game */
            for (int p = 0; p < b->np; p++) if ((F->shown >> p) & 1u) {
                const BltLook *L = blt_look(ram, a->gp[p], a->rt[p], b->d); if (!L) continue;
                float q[3]; for (int r = 0; r < 3; r++) q[r] = b->p[p].at[r] + b->d[r] * (sa - b->p[0].u);
                nput += blt_put(ram, &c, L, q, b->d, 0.f, 0.f, 1);
            }
        } else for (int r = 0; r < b->np; r++) {                   /* what goes past: the one in the game's hand, those before it and after it */
            if (!wide && (r != a->cur || !a->met)) continue;
            const BltLook *L = blt_look(ram, a->gp[r], wide ? blt_rt(b, a, r) : a->rt[r], b->d); if (!L) continue;
            const float *at = b->p[r].at, u0 = blt_dot(at, b->d), s = (wide ? F->s : sa - b->p[a->cur].u) + b->p[r].u; const int m0 = wide ? (int)ceilf((-reach - L->s1 - s) / b->round) : 0, m1 = wide ? (int)floorf((reach - L->s0 - s) / b->round) : 0;
            for (int m = m0; m <= m1; m++) {
                const float z = s + (float)m * b->round; float p[3]; for (int q = 0; q < 3; q++) p[q] = at[q] + b->d[q] * (z - u0);
                nput += blt_put(ram, &c, L, p, b->d, reach, f0, !wide || fabsf(z + 0.5f * (L->s0 + L->s1)) < BLT_NEAR);
            }
        }
    }
    s_ga_cwv = 0; s_rl_ptag = tag0; s_rl_prow = prow0; s_rl_live_k = lk0; s_rl_ot_mode = om0; s_rl_ot_slot = os0; s_rl_ot_order = oo0; s_oc_k = ok0; s_cur_plate_pull_units = pull0; s_rl_emit_src = src0;
    blt_semi_first(semi0);
    if (blt_log()) {
        char l[400]; int n = 0; l[0] = 0;
        for (int f = 0; f < s_blt_fn && n < 330; f++) { const BltFam *F = &s_blt_f[f]; if (F->a < 0 && F->n < 0) continue; n += snprintf(l + n, sizeof l - (size_t)n, "; row %d by %d/%d at %.0f +%.2f%s%s shown %X", f, F->a >= 0 ? s_blt[F->a].sub : -1, F->n >= 0 ? s_blt[F->n].sub : -1, F->s, F->st, F->slow ? " slowed" : "", F->gap ? " (not laid)" : "", F->shown); }
        fprintf(stderr, "running scenery: pass %ld ST%03X - zero by %d, %d pieces drawn, reach %.0f, light %u%s%c", s_rl_passno, (unsigned)s_bk_st, s_blt_z.q, nput, reach, c.lm, l, 10);
    }
}
