/* gpu_vk_dlss_way.inl - where every point of a frame was in the frame before it (24.12.2026, for DLSS: gpu_vk_dlss.inl).
 *
 * A frame shows a snapshot of one tick moved by a share of the way to the next: the vertex shader (dc_raster.vert) takes a vertex from the snapshot's view by the row it belongs to - the camera
 * alone, a bone of hers, a node of an enemy, a moving piece, a pair of a scene. dl_pose is the same sum on the processor: for every row one matrix, the snapshot's view -> the view that is shown.
 *   The frame before showed the same snapshot: the place then is its matrix of the same row.
 *   It showed the snapshot of the tick before: a vertex of this snapshot is one of that at the END of its way, so the place then is (its matrix) after (the inverse of its matrix at the end).
 * The end is counted when the snapshot is taken: the game has the next pose by then. The camera's end is taken from the camera of the next tick itself, not from what the frames between ticks
 * show at their end - those may glide past it. */
static void dl_id(double* m) { for (int i = 0; i < 12; i++) m[i] = (i == 0 || i == 5 || i == 10) ? 1.0 : 0.0; }
static void dl_mul(const double* a, const double* b, double* o) {                /* b first, then a */
    for (int r = 0; r < 3; r++) for (int c = 0; c < 4; c++) o[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c] + (c == 3 ? a[r * 4 + 3] : 0.0);
}
static bool dl_inv(const double* a, double* o) {
    const double m[9] = { a[0], a[1], a[2], a[4], a[5], a[6], a[8], a[9], a[10] }; double i[9], det = 0.0; m3_inv(m, i, &det);
    if (fabs(det) < 1e-12) { dl_id(o); return false; }
    for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) o[r * 4 + c] = i[r * 3 + c]; o[r * 4 + 3] = -(i[r * 3] * a[3] + i[r * 3 + 1] * a[7] + i[r * 3 + 2] * a[11]); }
    return true;
}
static void dl_qt(const float* q, const float* t, double* o) {                   /* p -> q p + t */
    double n = sqrt((double)q[0] * q[0] + (double)q[1] * q[1] + (double)q[2] * q[2] + (double)q[3] * q[3]); if (!(n > 1e-9)) n = 1.0;
    const double d[4] = { q[0] / n, q[1] / n, q[2] / n, q[3] / n }; double m[9]; wq_to_m(d, m);
    for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) o[r * 4 + c] = m[r * 3 + c]; o[r * 4 + 3] = t[r]; }
}
/* wpc - the pushes of the frame (nullptr - the snapshot as it is), U - the rows of the block (from 528 on), cam - the camera instead of the one in wpc */
static void dl_pose(const float* wpc, const float* U, int pairs, const double* cam, DlPose& P) {
    P.kind = 0; P.pass = 0; P.stat = 0; memset(P.on, 0, sizeof P.on); dl_id(P.m[0]); P.on[0] = 1;
    if (!wpc) return;
    if (pairs) {
        P.kind = 2; P.pass = s_pairSet.passA & 3;
        for (int i = 0; i < s_pairSet.count && i < PAIR_MAX; i++) if (s_pairSet.p[i].on) { for (int k = 0; k < 12; k++) P.m[18 + i][k] = U[668 + i * 12 + k]; P.on[18 + i] = 1; }
        if (s_pairSet.room >= 0 && s_pairSet.room < s_pairSet.count && s_pairSet.p[s_pairSet.room].on) P.stat = 18 + s_pairSet.room;
        return;
    }
    P.kind = 1;
    if (cam) memcpy(P.m[0], cam, 12 * sizeof(double)); else dl_qt(wpc, wpc + 4, P.m[0]);
    double A[12]; dl_id(A);
    if (!(wpc[11] > 0.5f)) {                                                      /* she goes with the world, not with the camera */
        if (U[535] > 0.5f) { float q[4] = { U[528], U[529], U[530], U[531] }; const float z[3] = { 0.f, 0.f, 0.f }; dl_qt(q, z, A);       /* her turn about her own axis */
                             for (int r = 0; r < 3; r++) A[r * 4 + 3] = U[532 + r] - (A[r * 4] * U[532] + A[r * 4 + 1] * U[533] + A[r * 4 + 2] * U[534]); }
        for (int r = 0; r < 3; r++) A[r * 4 + 3] += wpc[8 + r];
        double t[12]; dl_mul(P.m[0], A, t); memcpy(A, t, sizeof A);
    }
    memcpy(P.m[1], A, sizeof A); P.on[1] = 1;
    double B[12];
    for (int b = 0; b < 16; b++) if (U[600 + b * 4 + 3] > 0.5f) { dl_qt(U + 536 + b * 4, U + 600 + b * 4, B); dl_mul(A, B, P.m[2 + b]); P.on[2 + b] = 1; }
    if (U[667] > 0.5f) for (int k = 0; k < 276; k++) { const float* r = U + 668 + k * 8; if (r[7] > 0.5f) { dl_qt(r, r + 4, B); dl_mul(P.m[0], B, P.m[18 + k]); P.on[18 + k] = 1; } }
}
static const double* dl_row(const DlPose& P, int r) {
    if (P.on[r]) return P.m[r];
    if (P.kind == 1 && r > 0 && r < 18) return P.m[1];                            /* a bone at rest goes with her */
    return P.kind == 2 ? P.m[0] : P.m[P.stat];                                    /* a run without a pair is shown where the snapshot has it */
}
static void dl_far(const double* m, double* o) { for (int r = 0; r < 3; r++) o[r] = m[r * 4 + 2] * 2000.0 + m[r * 4 + 3]; }      /* where a point 2000 before the eye goes */

static struct { int have = 0; unsigned long long frame = 0; DlPose P; float wp[4]; int dx, dy, dw, dh; double v2r[12]; int v2rOk = 0; } s_dlL;     /* the frame recorded before this one */
static struct { int have = 0; unsigned long long frame = 0; DlPose P; int to[PAIR_MAX]; } s_dlE;                                 /* the end of the way of that snapshot; to: its run -> the run of the next */

/* a part of a body at two ticks: at each a turn and a place in the view the game counted it in (R, t), then the re-aim of that view to ours (D, T); o: the first tick's view -> the next one's */
static bool dl_part(const double* RA, const float* tA, const double* DA, const double* TA, const double* RN, const float* tN, const double* DN, const double* TN, double* o) {
    double a[12], n[12], inv[12], x[3];
    auto put = [&](const double* R, const float* t, const double* D, const double* T, double* m) {
        double M[9]; m3_mul(D, R, M); const double t3[3] = { t[0], t[1], t[2] }; m3_v(D, t3, x);
        for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) m[r * 4 + c] = M[r * 3 + c]; m[r * 4 + 3] = x[r] + T[r]; }
    };
    put(RA, tA, DA, TA, a); put(RN, tN, DN, TN, n);
    if (!dl_inv(a, inv)) return false;
    dl_mul(n, inv, o);
    for (int i = 0; i < 12; i++) if (!(fabs(o[i]) < 1e7)) return false;
    return true;
}
static void dl_9(const float* m, double* o) { for (int i = 0; i < 9; i++) o[i] = m[i]; }      /* as it is: the vertices were counted with it, not with a clean turn (thousands of units from the room's camera - a point) */
/* the end of the way as the game has it. The frames between ticks go there too, but by rules of their own: two animations are not mixed (the body stays till the tick), a big step is not taken */
static void dl_true_end(const WarpIn& in, DlPose& P) {
    static const double I9[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, Z3[3] = { 0, 0, 0 };
    if (in.pN != in.pA + 1) return;
    if (arm_warp_vmode() && (in.dhA != 0) == (in.dhN != 0)) {                     /* her bones */
        double DA[9], DN[9], TA[3] = { 0, 0, 0 }, TN[3] = { 0, 0, 0 };
        if (in.dhA) { dl_9(in.dA, DA); dl_9(in.dNd, DN); for (int r = 0; r < 3; r++) { TA[r] = in.tA[r]; TN[r] = in.tNd[r]; } } else { memcpy(DA, I9, sizeof DA); memcpy(DN, I9, sizeof DN); }
        for (int f = 0; f < 16; f++) if (((in.okA >> f) & 1u) && ((in.okN >> f) & 1u)) {
            double RA[9], RN[9]; dl_9(in.rA[f], RA); dl_9(in.rNb[f], RN);
            if (dl_part(RA, in.tAb[f], DA, TA, RN, in.tNb[f], DN, TN, P.m[2 + f])) P.on[2 + f] = 1;
        }
    }
    if (in.actOn) for (int k = 0; k < ACTW_SLOTS; k++) {                          /* the enemies */
        const ActIn& A = in.act[0][k]; const ActIn& N = in.act[1][k];
        if (!A.mask || !N.mask || A.model != N.model || A.nn != N.nn || A.nn <= 0 || A.nn > ACTW_NMAX || A.sig != N.sig || A.load != N.load || A.scl[0] <= 0 || N.scl[0] != A.scl[0]) continue;
        if (in.cams != 2 && !(A.dh && N.dh)) continue;
        double DA[9], DN[9], TA[3] = { 0, 0, 0 }, TN[3] = { 0, 0, 0 };
        if (in.cams == 2) { memcpy(DA, I9, sizeof DA); memcpy(DN, I9, sizeof DN); } else { dl_9(A.D, DA); dl_9(N.D, DN); for (int r = 0; r < 3; r++) { TA[r] = A.T[r]; TN[r] = N.T[r]; } }
        for (int f = 0; f < A.nn; f++) if (((A.mask >> f) & 1u) && ((N.mask >> f) & 1u)) {
            double RA[9], RN[9]; dl_9(A.r[f], RA); dl_9(N.r[f], RN);                 /* with the size of the enemy in it, the same at both */
            const int r = 18 + k * ACTW_NMAX + f; if (r < 18 + ACTW_ROWS && dl_part(RA, A.t[f], DA, TA, RN, N.t[f], DN, TN, P.m[r])) P.on[r] = 1;
        }
    }
    if (in.pwN > 0 && (in.cams == 2 || in.dnN)) for (int k = 0; k < PIECEW_ROWS; k++) {      /* doors and the like; one thrown to the other end of its track keeps the way it is shown with */
        const int r = 18 + ACTW_ROWS + k; if (!in.pwOk[k] || in.pwTread || r >= DL_ROWS) continue;
        double DA[9], DN[9], TA[3], TN[3], RA[9], RN[9], o[12];
        for (int i = 0; i < 9; i++) { DA[i] = in.pwD[i]; DN[i] = in.cams == 2 ? I9[i] : in.dN[i]; RA[i] = in.pwRa[k][i]; RN[i] = in.pwRn[k][i]; }
        for (int i = 0; i < 3; i++) { TA[i] = in.pwT[i]; TN[i] = in.cams == 2 ? Z3[i] : in.tN[i]; }
        if (dl_part(RA, in.pwTa[k], DA, TA, RN, in.pwTn[k], DN, TN, o)) { memcpy(P.m[r], o, sizeof o); P.on[r] = 1; }
    }
}
/* the snapshot has just been taken (dcvk_render, after its number went up): where its vertices are at the next tick */
static void dl_end(void) {
    s_dlE.have = 0; s_dlE.frame = s_wsnap.frame;
    if (!dl_mode() || !s_wsnap.world) return;
    static float U[668 + PAIR_MAX * 12 + 8]; float wpc[16]; int st = 0;
    if (s_wsnap.pairs) {
        if (!pair_pc_make(1.f, wpc, U + 668, &st)) return;
        dl_pose(wpc, U, 1, nullptr, s_dlE.P); memcpy(s_dlE.to, s_pairSet.to, sizeof s_dlE.to);
        s_dlE.have = 1;
        return;
    }
    static WarpIn loc; const WarpIn* in = wia_get(); if (!in) { warp_in_take(&loc); in = &loc; }
    if (!in->cams) return;
    const float* Nn = in->hold ? (in->hgo ? in->hN : in->Nr) : in->Nn; const float* en = in->hold ? (in->hgo ? in->he : in->er) : in->en3;
    double c[12]; const double de[3] = { (double)en[0] - in->er[0], (double)en[1] - in->er[1], (double)en[2] - in->er[2] };
    for (int r = 0; r < 3; r++) {
        for (int k = 0; k < 3; k++) c[r * 4 + k] = (double)Nn[r * 3] * in->Nr[k * 3] + (double)Nn[r * 3 + 1] * in->Nr[k * 3 + 1] + (double)Nn[r * 3 + 2] * in->Nr[k * 3 + 2];
        c[r * 4 + 3] = -((double)Nn[r * 3] * de[0] + (double)Nn[r * 3 + 1] * de[1] + (double)Nn[r * 3 + 2] * de[2]);
    }
    memset(U + 528, 0, (668 - 528) * sizeof(float));
    const auto keep = s_bs; s_wayU = U;
    const int ok = warp_pc_make(1.f, wpc, &st, 0, nullptr, nullptr, nullptr, nullptr, nullptr, in);
    s_wayU = nullptr; s_bs = keep;
    if (!ok) { static const float w0[16] = { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f }; memset(U + 528, 0, (668 - 528 + 1) * sizeof(float)); memcpy(wpc, w0, sizeof wpc); }
    dl_pose(wpc, U, 0, c, s_dlE.P);
    dl_true_end(*in, s_dlE.P);
    s_dlE.have = 1;
}

static int dl_way(int frameA, const float* wpc, int pairs, const float* wp4, int dispX, int dispY, int dispW, int dispH, int w, int h, DlBlock& B, int* objects) {
    static DlPose N; static double M[DL_ROWS][12];
    const unsigned long long fr = s_wsnap.frame + (frameA ? 1 : 0);
    dl_pose(wpc, s_shUboMap, pairs, nullptr, N);
    const int v2rOk = s_shUboMap && s_shUboMap[259] > 0.5f; double now[12]; if (v2rOk) for (int i = 0; i < 12; i++) now[i] = s_shUboMap[272 + i];      /* the room -> the snapshot's view */
    int reset = 0, kind = 0, pass = 0, stat = 0; const char* why = ""; double off = -1.0;
    for (int r = 0; r < DL_ROWS; r++) dl_id(M[r]);
    if (!s_dlL.have) { reset = 1; why = "the first"; }
    else if (s_dlL.dw != dispW || s_dlL.dh != dispH) { reset = 1; why = "another screen"; }
    else if (s_dlL.frame == fr) {                                                 /* the same tick */
        kind = s_dlL.P.kind ? s_dlL.P.kind : N.kind; pass = s_dlL.P.kind ? s_dlL.P.pass : N.pass; stat = s_dlL.P.stat;
        for (int r = 0; r < DL_ROWS; r++) memcpy(M[r], dl_row(s_dlL.P, r), sizeof M[r]);
    } else if (s_dlL.frame + 1 == fr) {                                           /* the next one */
        double inv[12], seen[12]; const int bySeen = v2rOk && s_dlL.v2rOk; if (bySeen) dl_mul(now, s_dlL.v2r, seen);
        const int E = s_dlE.have && s_dlE.frame == s_dlL.frame;
        const double* end = E ? dl_row(s_dlE.P, s_dlE.P.stat) : bySeen ? seen : nullptr;
        if (E && bySeen) {                                                        /* the camera said one thing, the room is somewhere else: a save was loaded, she was put in another place */
            double a[3], b[3]; dl_far(end, a); dl_far(seen, b); off = sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
            if (off > 150.0) { end = seen; reset = 1; why = "the room is not where the camera went"; }
        }
        if (!end) { reset = 1; why = "no way from the tick before"; }
        else {
            double S[12]; dl_inv(end, inv); dl_mul(dl_row(s_dlL.P, s_dlL.P.stat), inv, S);          /* what stands */
            for (int r = 0; r < DL_ROWS; r++) memcpy(M[r], S, sizeof S);
            if (E && end != seen) {
                kind = s_dlE.P.kind; pass = (s_dlE.P.pass + 1) & 3;
                if (s_dlL.P.kind == 0 || s_dlL.P.kind == kind) {
                    if (kind == 1) { for (int r = 1; r < DL_ROWS; r++) if (s_dlE.P.on[r] || s_dlL.P.on[r]) { dl_inv(dl_row(s_dlE.P, r), inv); dl_mul(dl_row(s_dlL.P, r), inv, M[r]); } }
                    else for (int i = 0; i < PAIR_MAX; i++) { const int j = s_dlE.to[i]; if (j < 0 || j >= PAIR_MAX || !s_dlE.P.on[18 + i]) continue; dl_inv(s_dlE.P.m[18 + i], inv); dl_mul(dl_row(s_dlL.P, 18 + i), inv, M[18 + j]); }
                }
                if (kind == 2) { const int i = s_dlE.P.stat - 18, j = i >= 0 ? s_dlE.to[i] : -1; stat = j >= 0 && j < PAIR_MAX ? 18 + j : 0; }
            }
        }
        if (frameA && s_cutNext == fr) { reset = 1; why = "a cut"; }
    } else { reset = 1; why = "ticks were not shown"; }
    double inv[12], F[12]; dl_inv(dl_row(N, N.stat), inv); dl_mul(M[stat], inv, F);
    B.view[0] = (float)dispX; B.view[1] = (float)dispY; B.view[2] = (float)dispW; B.view[3] = (float)dispH;
    B.shift[0] = s_jit[0]; B.shift[1] = s_jit[1]; B.shift[2] = (float)w; B.shift[3] = (float)h;
    memcpy(B.wp, wp4, sizeof B.wp); memcpy(B.wq, s_dlL.have ? s_dlL.wp : wp4, sizeof B.wq);
    if (s_dlL.have) { B.wq[0] += (float)(dispX - s_dlL.dx); B.wq[1] += (float)(dispY - s_dlL.dy); }      /* the ticks go by turns into two pages of the video memory */
    B.info[0] = *(const float*)dcvk_depth_spec()->pData; B.info[1] = kind == 2 ? (float)(pass + 1) : 0.f; B.info[2] = (float)PAIR_MAX; B.info[3] = 0.f;
    for (int i = 0; i < 12; i++) B.fill[i] = (float)F[i];
    int obj = 0; double most = 0.0;
    for (int r = 0; r < DL_ROWS; r++) {                                           /* rows that go with what stands are left to the pass over the screen */
        double q[12]; const double* n = dl_row(N, r); int same = 1;
        dl_mul(F, n, q);
        for (int i = 0; i < 12 && same; i++) if (fabs(q[i] - M[r][i]) > ((i & 3) == 3 ? 2e-3 : 1e-6)) same = 0;
        if (r == stat || r == 0) same = 1;
        for (int i = 0; i < 12; i++) B.row[r * 12 + i] = same ? 0.f : (float)M[r][i];
        if (!same) obj++;
    }
    *objects = obj;
    { double a[3], b[3]; double I[12]; dl_id(I); dl_far(F, a); dl_far(I, b); most = fabs(a[0] - b[0]) + fabs(a[1] - b[1]) + fabs(a[2] - b[2]); }
    DL.still = (reset || obj || most > 0.02 || memcmp(B.wp, B.wq, sizeof B.wp) != 0) ? 0 : DL.still + 1;
    static int dbg = -1; if (dbg < 0) { const char* e = getenv("DC_DLSS_DBG"); dbg = e ? atoi(e) : 0; }
    if (dbg && (dbg >= 2 || reset)) std::fprintf(stderr, "dlss way: %c tick %llu after %llu kind %d->%d rows %d moved %.2f reset %d %s off %.2f still %ld shift %.3f,%.3f%c", frameA ? 'A' : 'B', fr, s_dlL.frame, s_dlL.P.kind, N.kind, obj, most,
                                                 reset, why, off, DL.still, DL.jx, DL.jy, 10);
    s_dlL.P = N; s_dlL.frame = fr; s_dlL.have = 1; memcpy(s_dlL.wp, wp4, sizeof s_dlL.wp); s_dlL.dx = dispX; s_dlL.dy = dispY; s_dlL.dw = dispW; s_dlL.dh = dispH;
    if (frameA || !s_dlL.v2rOk) { s_dlL.v2rOk = v2rOk; if (v2rOk) for (int i = 0; i < 12; i++) s_dlL.v2r[i] = s_shUboMap[260 + i]; }
    return reset;
}
