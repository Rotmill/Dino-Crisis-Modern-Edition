// 23.12.2026: the room's lamps as dc_raster.frag rlChrLit takes them (the same falloff, beam, way and size of the source) - for the shaders of the rays. Keep the
// formulas here and there the same (rlSpot, rlHorizonWrap, rlEdgeFF, rlFaceFF, the capsule)
// ---------------- a character: the lamps of the room as dc_raster.frag rlChrLit takes them (the same falloff, beam, way and size of the source) ----------------
// 23.12.2026: FULL WITHOUT THE MAP (T.kc.w - the exposure of the room, 0 - the light in the numbers of the game, as his map): the light adds up as light does, linear, and goes down by the square of
// the way - down to nothing at the reach (Karis 2013, UE4) - as bright as his lamp at 0.3 of its reach. hl - half of a capsule: near a line of light it falls slower; s - the size of the source
float litFall(float d, float R, float hl, float s) {
    const float x = d / R, w = max(1.0 - x * x * x * x, 0.0), d0 = 0.3 * R, s2 = max(s * s, 62500.0);
    return min(0.4637 * w * w * (d0 * d0 + d0 * hl + s2) / (d * d + d * hl + s2), 12.0);
}
bool g_old = false;                                // 24.12.2026: Partial - the characters by the law of Full, a piece of the room without a patch in the map by the numbers of the game, as the picture shows it (dc_rt_refl.comp)
bool cLin() { return T.kc.w != 0.0 && !g_old; }
float cAtt(float d, float R, float hl, float s, float str) { return cLin() ? litFall(d, R, hl, s) * pow(max(str, 0.0), 2.2) : (1.0 - d / R) * str; }
vec3 litCol(vec3 c) { return pow(max(c, vec3(0.0)), vec3(2.2)); }      // one law for every light: where it shines alone it is as bright as in his picture
vec3 cCol(vec3 c) { return cLin() ? litCol(c * T.kc.rgb) : c; }     // linear: without the tone of the room - that goes on the sum
struct Lit { float att; vec3 L; float sinA2; vec3 S, E1, E2; bool rect; };   // the light at the point: its strength, way, size; the part of the source it sees: the middle, two half axes
float cEdge(float a, float i, float o) {
    if (a <= i) return 1.0;
    if (a >= o) return 0.0;
    const float t = (o - a) / max(o - i, 1e-6);
    return t * t * (3.0 - 2.0 * t);
}
const float CWR = 0.3;                             // the soft edge of the light - the middle one of the materials
float cDif(float ndl) { const float w = clamp((ndl + CWR) / (1.0 + CWR), 0.0, 1.0); return max(cLin() ? pow(w * w, 2.2) : w * w, ndl); }      // linear: the soft edge as bright on the screen as in the numbers of the game (dc_raster.frag rtDif)
float cWrap(float nol, float sinA2) {              // rlHorizonWrap
    const float sa = sqrt(clamp(sinA2, 0.0, 1.0));
    if (nol >= sa) return nol;
    if (nol <= -sa) return nol + sa;
    return (sa + nol) * (sa + nol) / (4.0 * max(sa, 1e-4));
}
vec3 cEdgeFF(vec3 v1, vec3 v2) {                   // rlEdgeFF
    const float x = dot(v1, v2), y = abs(x), a = 0.8543985 + (0.4965155 + 0.0145206 * y) * y, b = 3.4175940 + (4.1616724 + y) * y, v = a / b;
    return cross(v1, v2) * ((x > 0.0) ? v : 0.5 * inversesqrt(max(1.0 - x * x, 1e-7)) - v);
}
void cFace(int b, vec3 r, inout Lit q) {           // rlFaceFF: the part of a spot's face whose beam reaches the point; r = the point - the middle
    const vec4 t2 = T.cl[b].sd, t3 = T.cl[b].su, t4 = T.cl[b].sv, t5 = T.cl[b].ar;
    const float z = dot(r, t2.xyz);
    if (!(z > 1.0)) return;
    const vec2 c = vec2(dot(r, t3.xyz), dot(r, t4.xyz));
    const bool rect = t5.z > 0.5;
    const vec2 h = vec2(t5.x, rect ? t5.y : t5.x) * 0.5;
    const float a0 = clamp(t2.w, 1.0, 89.0), a1 = clamp(rect ? t3.w : t2.w, 1.0, 89.0), sf = clamp(t4.w, 0.0, 89.0);
    const vec2 reach = z * vec2(tan(radians(max(a0 - 0.5 * min(sf, a0), 0.5))), tan(radians(max(a1 - 0.5 * min(sf, a1), 0.5))));
    vec2 lo, hi;
    if (rect) { lo = max(-h, c - reach); hi = min(h, c + reach); }
    else {
        const float rf = h.x, rb = reach.x, dd = length(c);
        vec2 m = vec2(0.0); float rr = rf;
        if (rf >= dd + rb) { m = c; rr = rb; }
        else if (rb < dd + rf) { rr = min(rf, rb) * 0.5; m = dd > 1e-3 ? c * clamp((dd * dd + rf * rf - rb * rb) / (2.0 * dd * dd), 0.0, 1.0) : vec2(0.0); }
        rr *= 0.8862269;
        lo = m - rr; hi = m + rr;
    }
    if (any(greaterThan(lo, hi))) { const vec2 m = clamp(c, -h, h); lo = hi = m; }      // the beam's soft edge only: its nearest place
    const vec2 mm = 0.5 * (lo + hi), hh = 0.5 * (hi - lo);
    q.S += t3.xyz * mm.x + t4.xyz * mm.y; q.E1 = t3.xyz * hh.x; q.E2 = t4.xyz * hh.y; q.rect = true;
    const vec3 su = t3.xyz, sv = t4.xyz, sz = -z * t2.xyz;
    const vec3 q0 = normalize(su * (lo.x - c.x) + sv * (lo.y - c.y) + sz), q1 = normalize(su * (hi.x - c.x) + sv * (lo.y - c.y) + sz),
               q2 = normalize(su * (hi.x - c.x) + sv * (hi.y - c.y) + sz), q3 = normalize(su * (lo.x - c.x) + sv * (hi.y - c.y) + sz);
    vec3 F = (cEdgeFF(q0, q1) + cEdgeFF(q1, q2) + cEdgeFF(q2, q3) + cEdgeFF(q3, q0)) * 0.15915494;
    if (dot(F, sz) < 0.0) F = -F;
    const float f = length(F);
    if (f > 1e-6) { q.L = F / f; q.sinA2 = min(f, 1.0); }
    else { const vec3 w = su * (mm.x - c.x) + sv * (mm.y - c.y) + sz; q.L = w / max(length(w), 1e-3); }
}
bool cLamp(int b, vec3 P, vec4 mv, out Lit q) {    // false - lamp b gives nothing here
    const vec4 t0 = T.cl[b].c, t6 = T.cl[b].ax;
    const vec3 C = t0.xyz + mv.xyz;
    vec3 toL = C - P, ca = vec3(0.0), cb = vec3(0.0);
    const bool cap = t6.w > 0.5;
    if (cap) {
        ca = toL - t6.xyz * t6.w; cb = toL + t6.xyz * t6.w;
        const vec3 ab = cb - ca;
        toL = ca + ab * clamp(-dot(ca, ab) / max(dot(ab, ab), 1e-6), 0.0, 1.0);
    }
    const float d2 = dot(toL, toL), r = T.cl[b].ar.w;
    q.att = 0.0; q.S = C; q.sinA2 = 0.0; q.rect = false; q.E1 = q.E2 = vec3(0.0);
    if (d2 >= t0.w * t0.w) return false;
    const float dd = sqrt(d2);
    q.L = dd > 1e-3 ? toL / dd : vec3(0.0, -1.0, 0.0);
    q.att = cAtt(dd, t0.w, cap ? t6.w : 0.0, cap ? r : max(r, max(T.cl[b].ar.x, T.cl[b].ar.y) * 0.5), mv.w);
    if (cap) {
        const vec3 m = 0.5 * (normalize(ca) + normalize(cb)); const float lm = length(m);
        if (lm > 1e-4) q.L = m / lm;
        q.sinA2 = clamp(1.0 - lm * lm, 0.0, 1.0);
        const vec3 s = cross(q.L, t6.xyz); const float sl = length(s);
        q.E1 = t6.xyz * t6.w; q.E2 = sl > 1e-4 ? s * (r / sl) : vec3(0.0); q.rect = true;
        return true;
    }
    if (int(T.cl[b].col.w + 0.5) == 2) {                             // rlSpot
        const vec4 t2 = T.cl[b].sd, t3 = T.cl[b].su, t4 = T.cl[b].sv, t5 = T.cl[b].ar;
        const vec3 rr = -(C - P);
        const float z = dot(rr, t2.xyz);
        if (z <= 0.0) return false;
        const float x = dot(rr, t3.xyz), y = dot(rr, t4.xyz);
        const bool rect = t5.z > 0.5;
        const float aa = clamp(t2.w, 1.0, 89.0), ab = clamp(rect ? t3.w : t2.w, 1.0, 89.0), h0 = max(t5.x, 0.0) * 0.5, h1 = max(rect ? t5.y : t5.x, 0.0) * 0.5;
        const float o0 = h0 + z * tan(radians(aa)), i0 = h0 + z * tan(radians(aa - clamp(t4.w, 0.0, aa)));
        if (rect) q.att *= cEdge(abs(x), i0, o0) * cEdge(abs(y), h1 + z * tan(radians(ab - clamp(t4.w, 0.0, ab))), h1 + z * tan(radians(ab)));
        else q.att *= cEdge(length(vec2(x, y)), i0, o0);
        if (!(q.att > 0.0)) return false;
        if (t5.x > 0.0) { cFace(b, rr, q); return true; }
    }
    const vec3 a = normalize(abs(q.L.y) < 0.9 ? cross(q.L, vec3(0.0, 1.0, 0.0)) : cross(q.L, vec3(1.0, 0.0, 0.0)));
    q.E1 = a * r; q.E2 = cross(q.L, a) * r;
    return true;
}
float boxIn(vec3 o, vec3 d, vec3 lo, vec3 hi) {    // where the way o + t d comes into the lamp's own box (lm_vis): the ray ends there
    float t = 0.0;
    for (int q = 0; q < 3; q++) if (abs(d[q]) > 1e-6) t = max(t, min((lo[q] - o[q]) / d[q], (hi[q] - o[q]) / d[q]));
    return min(t, 1.0);
}
