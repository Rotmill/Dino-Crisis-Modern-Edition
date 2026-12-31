/* dc_lampride.h - 25.12.2026 (S193): WHICH PIECE OF THE ROOM A LAMP HANGS ON - one rule for the game and the studio (the same file in both: changed in one,
 * it is copied into the other). The player, of the lifts whose walls run past while the cabin stands still: "I want the lamps to ride with this scenery ... there
 * are lamps drawn on it, and the real lamps I placed must ride with it, and respawn there". A lamp belonged to a piece by the piece's box (+-150 mm), so the
 * spots over the floor of ST60F's platform rode away with the walls: now to the piece whose polygons it stands nearest to.
 *
 * lights.json, a lamp's "ride": not there - by the rule below; "no" - it stays where it is; {"gp": "1037DC", "at": [0, -5000, 0]} - it hangs on that piece: its
 *   group (the address & 0x1FFFFF, hex) at the place its CREATE gives it (mm; as the light map has it).
 * The rule: the points of its body (a capsule - along its axis, else its middle), each to its nearest polygon of the light map (the ones that have a patch) within
 *   DC_LAMP_REACH; the piece most of the points are nearest to. A piece that rides comes before the ones that stand unless it is farther by more than DC_LAMP_GAP
 *   (the lamps of ST40C and ST409 are in the gap between the fence of the cabin and the wall they are drawn on). Two riding pieces as near (within DC_LAMP_TIE: a
 *   gate over the wall of the shaft) - the one placed more times (the ring that runs round), else the nearer. Nothing near: with a riding piece within DC_LAMP_FAR
 *   and nothing that stands within it - it is that one's (a lamp in the middle of the tunnel of ST614), else it stays.
 *   A LIGHT PAINTED ON THE WALL comes first (S197): with a polygon that glows (an emissive area of the room, lights.json "emissive") within DC_LAMP_REACH, the
 *   surface of the lamp's body (its size from the point) nearer to it than to the nearest of the others - the rule looks at the ones that glow alone. ST611 and
 *   ST614 have two stations and a tunnel at one place, never seen together: a lamp of 317 mm put on the lights painted at a station's ceiling (327 mm from them)
 *   hung on the wall of the tunnel that goes through it, 49 mm away (the player: "pin these lamps to the polygons with this very texture I marked as emissive,
 *   wherever they are in this room ... and wherever those places go"). The spots in the corners of ST60F's platform (no body) stay on it, the lights of the walls
 *   300 mm away.
 * On the way: the lamp goes with its piece. The piece put to the other end of its ring (more than DC_LAMP_JUMP in a tick) - the lamp with it, dark there and lit
 *   again within DC_LAMP_FADE ticks; put where lamps of the ring were a tick before (ST40C puts all of its walls back at the end) - as lit as those were, nothing is
 *   seen of it; put anywhere in the tick the camera is cut in (the trams of ST611 and ST614: the station of the other end) - lit at once, the picture is new.
 *   A version of a section of the ring (a riding piece of the same box at the same home place: the walls with the door of the floor in ST40C and ST409) that stands
 *   where no section of the ring does has the lamps of the ring's section that is under the floor, else the farthest from her (dc_lamp_ring) - while it is seen
 *   (S197): the script shows it and no other version is painted over all of it. The spare wall with the gates of ST60F's lift to 2F stands at the floor behind the
 *   walls that go by, and took their lamps (the player: "at the very start the lamps of the first two sections stick to the floor and do not stay on the walls").
 *   A piece MADE ANEW (S195): the script takes it away and puts another group of the same box at all of its places (dc_lamp_anew) - the walls and the platform of
 *   ST60F on the way down to B3, half way through the scene, changed for the same ones painted yellow. It is the same wall: while the piece itself is not in the
 *   room its lamps hang on the one made anew, ride with it and are as lit as they were (the player: "the light goes out half way and stays off, though they go on
 *   ... how do I turn it back on? I set the light in ST60F. It is one room"). A ring made anew is a ring: its sections are 1 for dc_lamp_ring, its versions 2.
 *   Neither its piece nor one made anew of it in the room (its section destroyed) - the lamp is out, and so is one on a piece that stands and is gone. A lamp of a
 *   piece that stands at one
 *   place only (a gate, not a ring) is out too while that piece is not drawn: hidden by the script, in a scene by a camera of the room as well (the tram's other
 *   station), or another version painted over all of it; in play the merged room draws what a camera of the room hides - lit. A piece its CREATE turned (the boat
 *   of ST610) carries its lamps as any other: by how far it has gone from its home place.
 * The light on the walls: a riding piece carries the light it was baked with while lamps that ride are with it - one hangs on its group (now: on the piece made anew
 *   too), or one whose piece is there (not gone, drawn) stands inside its box at the home place (a gate over a section of the ring). None - it is lit live all the way,
 *   passing its places too: the ribs of a tunnel take the lamps of the boat as they go by. The lamps that stood in its box are gone with their piece - live while it
 *   stands at its place as well. A section at a place the map has no light of (a later version of the room is not baked: the upper yellow walls of ST60F) has that of
 *   the brightest place of its group, as one put to the other end. A piece made anew whose group is not baked anywhere (its yellow platform) - each polygon has the light
 *   of the polygon of the former piece at the same corners, turned the same way. */
#ifndef DC_LAMPRIDE_H
#define DC_LAMPRIDE_H
#include <math.h>

#define DC_LAMP_REACH 1000.f
#define DC_LAMP_FAR   3000.f
#define DC_LAMP_GAP   150.f
#define DC_LAMP_TIE   12.f
#define DC_LAMP_JUMP  1000.f
#define DC_LAMP_FADE  20
#define DC_LAMP_PTS   9
#define DC_LAMP_SECS  40            /* the most sections of a room (the game has 36) */
#define DC_LAMP_HOME  8             /* one place: this near, mm */
#define DC_LAMP_BOX   50.f          /* one box: this near, mm */

typedef struct {
    float v[4][3]; int nv;       /* a polygon in the room (mm, as it was baked), its corners around (the game's quad 0 1 2 3 is a strip: 0 1 3 2) */
    int piece;                   /* the caller's number of the piece copy it is of (>= 0; the room's own body too) */
    int rides;                   /* 1 - the script moves that piece on its way (a big one), 0 - it stands */
    int copies;                  /* at how many places the light map has it, 1 - a piece that stands */
    int glow;                    /* 1 - an emissive area of the room glows on it (its texture, the texels it has of it, the polygons named), 0 - none */
} DcLampPoly;

/* the points of a lamp's body: c - its middle; ax, half - a capsule's axis (of length 1) and half its length (else half = 0) */
static inline int dc_lamp_points(const float *c, const float *ax, float half, float pts[DC_LAMP_PTS][3]) {
    int n = 0;
    if (!(half > 1.f)) { for (int q = 0; q < 3; q++) pts[0][q] = c[q]; return 1; }
    for (; n < DC_LAMP_PTS; n++) {
        const float t = half * (2.f * (float)n / (float)(DC_LAMP_PTS - 1) - 1.f);
        for (int q = 0; q < 3; q++) pts[n][q] = c[q] + ax[q] * t;
    }
    return n;
}
/* the distance squared from p to the triangle a b c (Ericson, Real-Time Collision Detection 5.1.5) */
static inline float dc_lamp_tri_d2(const float *p, const float *a, const float *b, const float *c) {
    float ab[3], ac[3], ap[3], bp[3], cp[3], r[3];
    float d1 = 0.f, d2 = 0.f, d3 = 0.f, d4 = 0.f, d5 = 0.f, d6 = 0.f;
    for (int q = 0; q < 3; q++) { ab[q] = b[q] - a[q]; ac[q] = c[q] - a[q]; ap[q] = p[q] - a[q]; bp[q] = p[q] - b[q]; cp[q] = p[q] - c[q]; }
    for (int q = 0; q < 3; q++) { d1 += ab[q] * ap[q]; d2 += ac[q] * ap[q]; d3 += ab[q] * bp[q]; d4 += ac[q] * bp[q]; d5 += ab[q] * cp[q]; d6 += ac[q] * cp[q]; }
    float v = 0.f, w = 0.f;                                   /* the nearest point: a + v ab + w ac */
    const float vc = d1 * d4 - d3 * d2, vb = d5 * d2 - d1 * d6, va = d3 * d6 - d5 * d4;
    if (d1 <= 0.f && d2 <= 0.f) { }
    else if (d3 >= 0.f && d4 <= d3) v = 1.f;
    else if (vc <= 0.f && d1 >= 0.f && d3 <= 0.f) v = d1 - d3 > 0.f ? d1 / (d1 - d3) : 0.f;
    else if (d6 >= 0.f && d5 <= d6) w = 1.f;
    else if (vb <= 0.f && d2 >= 0.f && d6 <= 0.f) w = d2 - d6 > 0.f ? d2 / (d2 - d6) : 0.f;
    else if (va <= 0.f && d4 - d3 >= 0.f && d5 - d6 >= 0.f) { const float s = (d4 - d3) + (d5 - d6); w = s > 0.f ? (d4 - d3) / s : 0.f; v = 1.f - w; }
    else { const float s = va + vb + vc; if (s != 0.f) { v = vb / s; w = vc / s; } }
    float d = 0.f;
    for (int q = 0; q < 3; q++) { r[q] = a[q] + v * ab[q] + w * ac[q] - p[q]; d += r[q] * r[q]; }
    return d;
}
/* the distance from p to the polygon, 1e9 - more than lim */
static inline float dc_lamp_poly_d(const float *p, const DcLampPoly *q, float lim) {
    for (int u = 0; u < 3; u++) {
        float lo = q->v[0][u], hi = lo;
        for (int e = 1; e < q->nv; e++) { if (q->v[e][u] < lo) lo = q->v[e][u]; if (q->v[e][u] > hi) hi = q->v[e][u]; }
        if (p[u] < lo - lim || p[u] > hi + lim) return 1e9f;
    }
    float d = dc_lamp_tri_d2(p, q->v[0], q->v[1], q->v[2]);
    if (q->nv == 4) { const float e = dc_lamp_tri_d2(p, q->v[0], q->v[2], q->v[3]); if (e < d) d = e; }
    d = sqrtf(d);
    return d <= lim ? d : 1e9f;
}
/* the piece (DcLampPoly::piece) the lamp hangs on, -1 - none is near: it stays. size - the radius of its body (a point lamp's "size"; a spot - 0). dist - how far
 * it stands from it (mm, the nearest of its points). By the distances alone, whatever the order of the polygons is */
static inline int dc_lamp_piece(const float pts[][3], int npts, float size, const DcLampPoly *P, int n, float *dist) {
    int own[DC_LAMP_PTS]; float far_[DC_LAMP_PTS]; int m = 0;
    for (int i = 0; i < npts && i < DC_LAMP_PTS; i++) {
        const float *p = pts[i]; float near2[2] = {1e9f, 1e9f}; int bi = -1, bc = 0; float bd = 1e9f;       /* near2: what stands, what rides */
        float glow = 1e9f, other = 1e9f;                       /* the nearest that glows, the nearest of the others */
        for (int k = 0; k < n; k++) if (P[k].glow) { const float d = dc_lamp_poly_d(p, &P[k], glow < DC_LAMP_REACH ? glow : DC_LAMP_REACH); if (d < glow) glow = d; }
        if (glow <= DC_LAMP_REACH)
            for (int k = 0; k < n; k++) if (!P[k].glow) { const float d = dc_lamp_poly_d(p, &P[k], other < glow ? other : glow); if (d < other) other = d; }
        const int lit = glow <= DC_LAMP_REACH && (glow < other || fabsf(glow - size) < fabsf(other - size));
        for (int k = 0; k < n; k++) {
            if (lit && !P[k].glow) continue;
            float *b = &near2[P[k].rides ? 1 : 0];
            const float d = dc_lamp_poly_d(p, &P[k], *b < DC_LAMP_FAR ? *b : DC_LAMP_FAR); if (d < *b) *b = d;
        }
        const int r = near2[1] <= DC_LAMP_FAR && near2[1] <= near2[0] + DC_LAMP_GAP; const float best = near2[r];
        if (best > DC_LAMP_REACH && !(r && near2[0] > DC_LAMP_FAR)) continue;
        for (int k = 0; k < n; k++) {
            if ((P[k].rides ? 1 : 0) != r || (lit && !P[k].glow)) continue;
            const float d = dc_lamp_poly_d(p, &P[k], best + DC_LAMP_TIE);
            if (d > 1e8f) continue;
            if (bi < 0 || P[k].copies > bc || (P[k].copies == bc && (d < bd - 0.01f || (d < bd + 0.01f && P[k].piece < bi)))) { bi = P[k].piece; bc = P[k].copies; bd = d; }
        }
        own[m] = bi; far_[m] = bd; m++;
    }
    int top = -1, votes = 0; float near_ = 1e9f;
    for (int i = 0; i < m; i++) {
        int v = 0; float d = 1e9f;
        for (int k = 0; k < m; k++) if (own[k] == own[i]) { v++; if (far_[k] < d) d = far_[k]; }
        if (v > votes || (v == votes && (d < near_ - 0.01f || (d < near_ + 0.01f && own[i] < top)))) { votes = v; top = own[i]; near_ = d; }
    }
    if (dist) *dist = top >= 0 ? near_ : -1.f;
    return top >= 0 && votes * 2 >= npts ? top : -1;
}
/* is the group B the group A made anew: at as many places as A, each place of A one of B's, the same box. a, b - the places their CREATEs give them (n of each); abox,
 * bbox - their boxes from their place (lo xyz, hi xyz); to[i] - which place of B the i-th of A is */
static inline int dc_lamp_anew(const int (*a)[3], const float *abox, const int (*b)[3], const float *bbox, int n, int *to) {
    int used[DC_LAMP_SECS];
    if (n < 1 || n > DC_LAMP_SECS) return 0;
    for (int q = 0; q < 6; q++) if (fabsf(abox[q] - bbox[q]) > DC_LAMP_BOX) return 0;
    for (int i = 0; i < n; i++) used[i] = 0;
    for (int i = 0; i < n; i++) {
        to[i] = -1;
        for (int k = 0; k < n && to[i] < 0; k++) {
            int same = !used[k];
            for (int q = 0; q < 3; q++) if (a[i][q] - b[k][q] > DC_LAMP_HOME || b[k][q] - a[i][q] > DC_LAMP_HOME) same = 0;
            if (same) { to[i] = k; used[k] = 1; }
        }
        if (to[i] < 0) return 0;
    }
    return 1;
}
/* The lamps of a ring (or of a piece at one place) in a tick. One DcLampSec for each section of the room that is of the ring's group or a version of its section */
typedef struct {
    int on;                      /* in: 1 - a section of the ring, in the room; 2 - a version of its section, in the room and seen: the script shows it, no other
                                  * version is painted over all of it (asked where no section of the ring is within DC_LAMP_JUMP / 2 of it); 0 - not there */
    float at[3];                 /* in: its place now */
    float p[3]; int fade;        /* the ring's sections: the place its lamps are at (they stand at p as at its home place), how lit they are, 0..DC_LAMP_FADE */
    int was;                     /* kept for the next tick: p and fade are of the tick before */
} DcLampSec;
/* how lit a lamp is by the floor: floor_y - the floor the characters stand on, home_y - where the lamp is at its home place, y - now (down is more). Carried under the
 * floor (a wall gone under the platform) it goes out over 1200 mm; one whose home place is under it already (ST610: in the hull of the boat, she is on its deck;
 * ST611, ST614: beside the rails) is as at rest till it goes lower than that */
static inline float dc_lamp_floor(float floor_y, float home_y, float y) {
    float t = ((floor_y > home_y ? floor_y : home_y) - y) / 1200.f + 1.f;
    t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
    return t * t * (3.f - 2.f * t);
}
static inline float dc_lamp_way(const float *a, const float *b) { return fabsf(a[0] - b[0]) + fabsf(a[1] - b[1]) + fabsf(a[2] - b[2]); }
/* once a tick of the game; n - up to DC_LAMP_SECS; mid - the middle of the section's box from its place; her - where she stands (y - the floor, down is more); cut - 1: the
 * camera was cut in this tick (another camera, or put elsewhere) */
static inline void dc_lamp_ring(DcLampSec *S, int n, const float *mid, const float *her, int cut) {
    DcLampSec old[DC_LAMP_SECS]; int go[DC_LAMP_SECS]; float key[DC_LAMP_SECS];
    if (n > DC_LAMP_SECS) n = DC_LAMP_SECS;
    for (int i = 0; i < n; i++) {
        float c[3]; for (int q = 0; q < 3; q++) c[q] = S[i].at[q] + mid[q];
        old[i] = S[i]; go[i] = i;
        key[i] = sqrtf((c[0] - her[0]) * (c[0] - her[0]) + (c[1] - her[1]) * (c[1] - her[1]) + (c[2] - her[2]) * (c[2] - her[2])) + (c[1] > her[1] ? 1e6f : 0.f);
    }
    for (int v = 0; v < n; v++) {
        int by = -1, there = 0;
        if (S[v].on != 2) continue;
        for (int i = 0; i < n; i++) if (S[i].on == 1) {
            if (dc_lamp_way(S[i].at, S[v].at) <= DC_LAMP_JUMP * 0.5f) there = 1;
            if (go[i] == i && key[i] > key[v] && (by < 0 || key[i] > key[by])) by = i;
        }
        if (!there && by >= 0) go[by] = v;
    }
    for (int i = 0; i < n; i++) {
        const float *to = S[go[i]].at;
        if (S[i].on != 1) { S[i].was = 0; continue; }
        if (!old[i].was || cut) S[i].fade = DC_LAMP_FADE;                                       /* its first tick in the room, a new picture: as it is */
        else if (dc_lamp_way(old[i].p, to) > DC_LAMP_JUMP) {
            S[i].fade = 0;
            for (int k = 0; k < n; k++) if (old[k].was && dc_lamp_way(old[k].p, to) <= DC_LAMP_JUMP * 0.5f && old[k].fade > S[i].fade) S[i].fade = old[k].fade;
        } else if (S[i].fade < DC_LAMP_FADE) S[i].fade++;
        for (int q = 0; q < 3; q++) S[i].p[q] = to[q];
        S[i].was = 1;
    }
}
#endif
