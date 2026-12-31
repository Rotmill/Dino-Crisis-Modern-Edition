/* gpu_vk_lampmap.inl - 26.12.2026: THE LIGHT OF THE DRAWN LAMPS OF A ROOM (Lighting: Characters) IS MADE BEFORE THE GAME, ONE FILE A ROOM (gpu_vk_raster.cpp includes it after gpu_vk_aomap.inl: a polygon
 * is known the same way there, by its corners in the room).
 * The player: "the game must not bake when a room is entered", "the data is static ... read once, everything is ready at once"; in a room there are the pieces that change "in the course of a script".
 * Before: a map belonged to the numbers of ALL the polygons of the model and to the places of all its pieces: a crate that stopped elsewhere, a piece the story put - another map, and the game baked it
 * there and then, with the room in the plain light till it was ready (27 maps of ST30B, 29 of ST10F were on the disk).
 * Now: in a map lie all the polygons that stood there when it was made, and only what no command of the room's script touches (pt_renderer.c dc_ao_still) throws shadows in it. A piece that has moved or
 * was changed is not found by its corners and takes the live light of the lamps, as all that rides; what stands keeps its light, whatever the story puts beside it. The lamps of a map are those the room
 * shows; other lamps by the story - another map in the same file; none has exactly these - the nearest one: a lamp it does not know stays live, one that is not lit now is taken out by the corrections.
 * The file is read in the background from the first sector of the room and is there before its first frame. Nothing is baked in the game: DC_LM_BAKE_LIVE=1 is for the tool that makes the files
 * (WORK_2026-12-25_LAMPRIDE\tools\bakeall.py LAMPS=1). DC_LM_ROOM_FILE=0 - as before (RoomBake\light_v107, what is missing is baked in the game).
 * File: <DC_LM_ROOM_DIR or RoomBake\lamps>\STxxx.dcll - "DCLLMAP1", 1, room, maps, 0 0 0; a map: 24 numbers (key 2, lamps' key 2, polygons, of them for good, rows, lamps, W, H, words of the lamp mask,
 * occluders, texels, power, texel, side, 0 ..), the lamps (8 numbers each), the corners of every polygon (64 bits), the rows (polygon, 16 numbers of the table), the light W x H x 3 halves, the masks. */
static int ll_on(void) {
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("DC_LM_ROOM_FILE"); v = (e && *e == '0') ? 0 : 1;
        std::fprintf(stderr, "lampmap: the light of the drawn lamps of a room (Lighting: Characters) - %s (DC_LM_ROOM_FILE)%c",
                     v ? "from a map made before the game, nothing is baked while playing" : "0: a missing map is baked in the game, as before", 10);
    }
    return v;
}
static int ll_live(void) { static int v = -1; if (v < 0) { const char* e = getenv("DC_LM_BAKE_LIVE"); v = (e && *e == '1') ? 1 : 0; } return v; }
static int ll_say(void) { static int v = -1; if (v < 0) { const char* e = getenv("DC_LM_LOG"); v = (e && *e == '1') || ll_live() ? 1 : 0; } return v; }      /* a line also when only the lamps have settled */
struct LlRow { uint32_t i; float t[16]; };                             /* a polygon with light, or out of reach of every lamp: its number in ph, its line of the table */
struct LlMap {
    uint64_t key = 0u, lk = 0u;                                        /* what stands for good; the lamps the room showed */
    int room = -1, nb = 0, nstill = 0, W = 0, H = 0, mw = 1, nocc = 0; float lstr = 1.f, tau = 48.f, sg = 1.f; long long ntex = 0;
    float lamp[LM_FIXMAX][8];                                          /* its number, place, radius, light */
    std::vector<uint64_t> ph; std::vector<LlRow> row;
    std::vector<uint16_t> E; std::vector<uint32_t> M;                  /* as the graphics card takes them: 4 halves and 2 words a texel (3 and mw in the file) */
    std::unordered_map<uint64_t, int> at;                              /* corners -> the row + 1; 0 - known, no light of the map */
};
typedef std::shared_ptr<LlMap> LlMapP;
struct LlRoom { int room = -1, ready = 0, use = 0; double ms = 0.0; long long bytes = 0; std::vector<LlMapP> m; };
static std::mutex s_llMx;
static std::condition_variable s_llCv;
static std::vector<std::shared_ptr<LlRoom>> s_llRooms;                 /* under s_llMx: this room and the ones before it */
static int s_llUse = 0;
static void ll_path(int room, char* out, size_t n, int dirOnly) {
    const char* e = getenv("DC_LM_ROOM_DIR");
    char dir[600];
    if (e && *e) snprintf(dir, sizeof dir, "%s", e);
    else {
        const char* d = dc_room_bake_dir();
#ifdef DCME_RELEASE
        char par[512];
        snprintf(par, sizeof par, "%s", d ? d : ".");
        { char *s1 = strrchr(par, '\\'), *s2 = strrchr(par, '/'), *s = s1 > s2 ? s1 : s2; if (s) *s = 0; else snprintf(par, sizeof par, "."); }
        snprintf(dir, sizeof dir, "%s\\lamps", par);
#else
        snprintf(dir, sizeof dir, "%s\\..\\lamps", d ? d : ".");
#endif
    }
    if (dirOnly) snprintf(out, n, "%s", dir);
    else snprintf(out, n, "%s\\ST%03X.dcll", dir, (unsigned)room);
}
static void ll_index(LlMap& L) {
    L.at.clear(); L.at.reserve(L.ph.size() * 2u);
    for (uint64_t p : L.ph) L.at.emplace(p, 0);
    for (size_t r = 0; r < L.row.size(); r++) if (L.row[r].i < L.ph.size()) L.at[L.ph[L.row[r].i]] = (int)r + 1;
}
static bool ll_read(int room, std::vector<LlMapP>& out, long long& bytes) {
    char path[700];
    ll_path(room, path, sizeof path, 0);
    DcSF* f = dc_sf_open(path, "rb");                                  /* 28.12.2026: through the store of the rooms' data - in a release the map lies in the program */
    if (!f) return false;
    uint32_t h[8];
    bool ok = dc_sf_read(h, 4, 8, f) == 8 && !memcmp(h, "DCLLMAP1", 8) && h[2] == 1u && h[3] == (uint32_t)room && h[4] <= 64u;
    bytes += 32;
    for (uint32_t k = 0; ok && k < h[4]; k++) {
        uint32_t q[24];
        ok = dc_sf_read(q, 4, 24, f) == 24 && q[4] > 0u && q[4] <= 200000u && q[5] <= q[4] && q[6] <= q[4] && q[7] <= (uint32_t)LM_FIXMAX && q[8] >= 1u && q[8] <= 4096u && q[9] >= 1u && q[9] <= 4096u && q[10] >= 1u && q[10] <= 2u;
        if (!ok) break;
        LlMapP L = std::make_shared<LlMap>();
        L->room = room; L->key = (uint64_t)q[0] | ((uint64_t)q[1] << 32); L->lk = (uint64_t)q[2] | ((uint64_t)q[3] << 32); L->nstill = (int)q[5]; L->nb = (int)q[7]; L->W = (int)q[8]; L->H = (int)q[9]; L->mw = (int)q[10];
        L->nocc = (int)q[11]; L->ntex = (long long)q[12]; memcpy(&L->lstr, &q[13], 4); memcpy(&L->tau, &q[14], 4); memcpy(&L->sg, &q[15], 4);
        const size_t nt = (size_t)L->W * (size_t)L->H;
        std::vector<uint16_t> e3(nt * 3u); std::vector<uint32_t> m1(nt * (size_t)L->mw);
        L->ph.resize(q[4]); L->row.resize(q[6]);
        ok = dc_sf_read(L->lamp, 32, (size_t)L->nb, f) == (size_t)L->nb && dc_sf_read(L->ph.data(), 8, L->ph.size(), f) == L->ph.size() && dc_sf_read(L->row.data(), sizeof(LlRow), L->row.size(), f) == L->row.size()
          && dc_sf_read(e3.data(), 2, e3.size(), f) == e3.size() && dc_sf_read(m1.data(), 4, m1.size(), f) == m1.size();
        if (!ok) break;
        bytes += 96 + (long long)((size_t)L->nb * 32u + L->ph.size() * 8u + L->row.size() * sizeof(LlRow) + e3.size() * 2u + m1.size() * 4u);
        L->E.resize(nt * 4u); L->M.assign(nt * 2u, 0u);
        for (size_t i = 0; i < nt; i++) {
            for (int c = 0; c < 3; c++) L->E[i * 4u + (size_t)c] = e3[i * 3u + (size_t)c];
            L->E[i * 4u + 3u] = 0x3C00u;
            for (int c = 0; c < L->mw; c++) L->M[i * 2u + (size_t)c] = m1[i * (size_t)L->mw + (size_t)c];
        }
        ll_index(*L);
        out.push_back(L);
    }
    dc_sf_close(f);
    if (!ok) std::fprintf(stderr, "lampmap: %s cannot be read to its end - %d map(s) taken%c", path, (int)out.size(), 10);
    return ok;
}
static bool ll_write(int room, const std::vector<LlMapP>& m) {         /* the whole file anew, put in its place at once */
    char dir[600], path[700], tmp[720];
    ll_path(room, dir, sizeof dir, 1); ll_path(room, path, sizeof path, 0); snprintf(tmp, sizeof tmp, "%s.new", path);
    CreateDirectoryA(dir, nullptr);
    FILE* f = fopen(tmp, "wb");
    if (!f) return false;
    uint32_t h[8] = {}; memcpy(h, "DCLLMAP1", 8); h[2] = 1u; h[3] = (uint32_t)room; h[4] = (uint32_t)m.size();
    bool ok = fwrite(h, 4, 8, f) == 8;
    for (const LlMapP& L : m) {
        uint32_t q[24] = {};
        q[0] = (uint32_t)L->key; q[1] = (uint32_t)(L->key >> 32); q[2] = (uint32_t)L->lk; q[3] = (uint32_t)(L->lk >> 32); q[4] = (uint32_t)L->ph.size(); q[5] = (uint32_t)L->nstill; q[6] = (uint32_t)L->row.size();
        q[7] = (uint32_t)L->nb; q[8] = (uint32_t)L->W; q[9] = (uint32_t)L->H; q[10] = (uint32_t)L->mw; q[11] = (uint32_t)L->nocc; q[12] = (uint32_t)L->ntex; memcpy(&q[13], &L->lstr, 4); memcpy(&q[14], &L->tau, 4); memcpy(&q[15], &L->sg, 4);
        const size_t nt = (size_t)L->W * (size_t)L->H;
        std::vector<uint16_t> e3(nt * 3u); std::vector<uint32_t> m1(nt * (size_t)L->mw);
        for (size_t i = 0; i < nt; i++) { for (int c = 0; c < 3; c++) e3[i * 3u + (size_t)c] = L->E[i * 4u + (size_t)c]; for (int c = 0; c < L->mw; c++) m1[i * (size_t)L->mw + (size_t)c] = L->M[i * 2u + (size_t)c]; }
        ok = ok && fwrite(q, 4, 24, f) == 24 && fwrite(L->lamp, 32, (size_t)L->nb, f) == (size_t)L->nb && fwrite(L->ph.data(), 8, L->ph.size(), f) == L->ph.size() && fwrite(L->row.data(), sizeof(LlRow), L->row.size(), f) == L->row.size()
           && fwrite(e3.data(), 2, e3.size(), f) == e3.size() && fwrite(m1.data(), 4, m1.size(), f) == m1.size();
    }
    if (fclose(f)) ok = false;
    if (ok) ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
    if (!ok) remove(tmp);
    return ok;
}
static std::shared_ptr<LlRoom> ll_want(int room) {                     /* the file of the room - to a thread of its own, once; it stays in the memory with those of the rooms before it */
    std::lock_guard<std::mutex> lk(s_llMx);
    for (auto& R : s_llRooms) if (R->room == room) { R->use = ++s_llUse; return R; }
    auto R = std::make_shared<LlRoom>(); R->room = room; R->use = ++s_llUse;
    while (s_llRooms.size() >= 3) {
        size_t old = 0;
        for (size_t i = 1; i < s_llRooms.size(); i++) if (s_llRooms[i]->use < s_llRooms[old]->use) old = i;
        s_llRooms.erase(s_llRooms.begin() + (ptrdiff_t)old);
    }
    s_llRooms.push_back(R);
    auto run = [R]() {
        const double t0 = lmst_now();
        std::vector<LlMapP> m; long long by = 0;
        try { (void)ll_read(R->room, m, by); } catch (...) { m.clear(); }
        { std::lock_guard<std::mutex> l2(s_llMx); R->m.swap(m); R->bytes = by; R->ms = (lmst_now() - t0) * 1000.0; R->ready = 1; }
        s_llCv.notify_all();
    };
    try { std::thread(run).detach(); } catch (...) { R->ready = 1; }
    return R;
}
static int ll_mode(void) { return ll_on() && lm_on() && !s_rasterSafe && mat_eff() && gl_room_fixed_on(); }      /* the light of the drawn lamps may lie on a room */
static void ll_hint(void) {                                            /* the game began to read a room from the disc, or a save says which one it is (dc_ao_room_hint) */
    if (!s_ppInit || g_dc_orig_mode || dc_light_relight() || !ll_mode()) return;
    const int st = dc_room_stcode();
    const int ss = st > 0 && dc_ao_subst_on() ? dc_room_subst_map_src(st) : -1;      /* 26.12.2026: a room drawn by the model of another one - the map of that one */
    if (st > 0 && lm_room_ok(ss > 0 ? ss : st)) (void)ll_want(ss > 0 ? ss : st);
}

/* ---- the map of this room, its table by the numbers of the polygons now ---- */
struct LlPick { int room = -1, exact = 0, hit = 0, n = 0, bad = 0, miss = 0; unsigned msig = 0u, dsig = 0u; uint64_t key = 0u, lk = 0u; LlMapP m; };
static LlPick s_llP;
static int s_llLkRoom = -1, s_llNel = 0; static uint64_t s_llLk = 0u; static unsigned s_llEl[GLR_FIX];      /* the lamps the room shows, once they have settled (lm_room_frame); 0 - not known yet */
static uint64_t ll_lamp_key(const unsigned* k, int n) { uint64_t h = (uint64_t)(n + 1) * 0x9E3779B97F4A7C15ull; for (int i = 0; i < n; i++) h += ao_mix((uint64_t)k[i] + 1u); return h ? h : 1ull; }
static int s_llSame = 0;                                               /* ticks with the same lamps */
static void ll_lamps(int room, const int* el, int nel, const unsigned* fxK) {
    static int r0 = -1; static uint64_t h0 = 0u;
    unsigned k[GLR_FIX]; int n = 0;
    for (int i = 0; i < nel && n < GLR_FIX; i++) k[n++] = fxK[el[i]];
    const uint64_t h = ll_lamp_key(k, n);
    if (room == r0 && h == h0) { if (s_llSame < 100000) s_llSame++; } else { r0 = room; h0 = h; s_llSame = 0; }
    if (s_llSame < 6 && (s_llLkRoom == room || nel <= 0)) return;      /* the first look at a room - at once; then - when they have settled */
    if (s_llLkRoom == room && s_llLk == h) return;
    s_llLkRoom = room; s_llLk = h; s_llNel = n; memcpy(s_llEl, k, sizeof(unsigned) * (size_t)n);
}
static void ll_prepare(void) {                                         /* before the commands of a frame (lm_frame_prepare): another room, another set of pieces or lamps - its map and its table */
    if (g_dc_orig_mode || !ll_mode()) return;
    unsigned ms = 0u, ds = 0u; int room = -1;
    const int tot = dc_lm_model(nullptr, nullptr, 0, &ms, &ds, &room);
    if (tot <= 0 || tot >= 65535 || room < 0 || !lm_room_ok(room) || (dc_lm_model_borrowed() && !dc_ao_subst_on())) return;
    if (dc_light_relight()) {                                          /* Full: only a room without a light of its own (lm_relight_frame; all of the game's have one) - once that is certain */
        static int r1 = -1, n1 = 0;
        if (s_rlFrame || room != r1) { r1 = room; n1 = 0; return; }
        if (n1 < 8) { n1++; return; }
    }
    const uint64_t lk = s_llLkRoom == room ? s_llLk : 0u;
    const bool there = !s_llP.m || (s_lmCur && !s_lmCur->relight && s_lmCur->ll == (const void*)s_llP.m.get());
    static int again = 0, hold = 0; static unsigned ds0 = 0u;
    const bool was = s_llP.room == room && s_llP.msig == ms && s_llP.dsig == ds && s_llP.lk == lk;
    if (was && there) { again = 0; if (hold > 0) hold--; return; }
    if (s_llP.room == room && s_llP.msig == ms && s_llP.lk == lk && there) {      /* only the place of a piece is another one: at once; one that goes on changing - when it has stopped */
        if (ds != ds0) { ds0 = ds; if (hold > 0) { hold = 6; return; } }
        else if (hold > 0 && --hold > 0) return;
    }
    ds0 = ds; hold = 6;
    if (!was) again = 0; else if (++again > 3) return;                  /* it did not fit into the graphics card: not anew every frame */
    const double t0 = lmst_now();
    std::shared_ptr<LlRoom> R = ll_want(room);
    double tw = 0.0;
    { std::unique_lock<std::mutex> l(s_llMx); if (!R->ready) { s_llCv.wait_for(l, std::chrono::milliseconds(700), [&] { return R->ready != 0; }); tw = (lmst_now() - t0) * 1000.0; } if (!R->ready) return; }
    std::vector<LlMapP> m; { std::lock_guard<std::mutex> l(s_llMx); m = R->m; }
    LlPick P; P.room = room; P.msig = ms; P.dsig = ds; P.lk = lk;
    static std::vector<float> V; static std::vector<unsigned char> M; static std::vector<uint64_t> ph, st; static std::vector<int> idx;
    st.clear();
    if (!m.empty() || ll_live()) {
        V.resize((size_t)tot * 12u); M.resize((size_t)tot);
        if (ao_model(V.data(), M.data(), tot) != tot) return;
        ph.assign((size_t)tot, 0u);
        for (int k = 0; k < tot; k++) if ((M[(size_t)k] & 3u) == 1u) ph[(size_t)k] = ao_ph(&V[(size_t)k * 12u]);
        int n = dc_ao_still(nullptr, 0, nullptr, nullptr, nullptr);
        if (n > 0) { idx.resize((size_t)n); if (dc_ao_still(idx.data(), n, nullptr, nullptr, nullptr) != n) n = 0; }
        for (int i = 0; i < n; i++) { const int k = idx[(size_t)i]; if (k >= 0 && k < tot && ph[(size_t)k]) st.push_back(ph[(size_t)k]); }
        if (st.empty()) for (uint64_t p : ph) if (p) st.push_back(p);
        P.key = ao_key(st); P.n = (int)st.size();
    }
    for (const LlMapP& L : m) {                                        /* the lamps first, then the polygons */
        int bad = 0, miss = 0, c = P.n;
        if (lk) { for (int b = 0; b < L->nb; b++) { unsigned k; memcpy(&k, &L->lamp[b][0], 4); int f = 0; while (f < s_llNel && s_llEl[f] != k) f++; if (f >= s_llNel) bad++; } miss = s_llNel - (L->nb - bad); if (miss < 0) miss = 0; }
        if (L->key != P.key) { c = 0; for (uint64_t p : st) c += L->at.count(p) ? 1 : 0; }
        if (bad > LM_DMAX || c * 5 < P.n * 3 || (lk && s_llNel <= 0)) continue;
        const bool better = !P.m || bad + miss < P.bad + P.miss || (bad + miss == P.bad + P.miss && (c > P.hit || (c == P.hit && L->nb > P.m->nb)));
        if (better) { P.m = L; P.hit = c; P.bad = bad; P.miss = miss; P.exact = (c == P.n && (!lk || L->lk == lk)) ? 1 : 0; }      /* all that stands now is known (a scene may hide the rest), the lamps are the same */
    }
    const LlMapP was_m = s_llP.m;
    static std::vector<float> T, T0; static int put0 = 0, dark0 = 0, tot0 = 0;
    int put = 0, dark = 0; const int TH = (tot + 1 + 255) / 256;
    if (P.m) {
        const LlMap& L = *P.m;
        T.assign((size_t)LM_TW * (size_t)TH * 4u, 0.f);
        for (int k = 0; k < tot; k++) {
            if (!ph[(size_t)k]) continue;
            auto it = L.at.find(ph[(size_t)k]);
            if (it == L.at.end() || it->second <= 0) continue;
            const float* t = L.row[(size_t)(it->second - 1)].t; const unsigned mk = M[(size_t)k];
            if (mk & (t[3] < -0.5f ? 64u : (8u | 32u | 64u))) continue;  /* seen through, two-sided, hidden: a twin of a lit one by its corners - the live light, as lm_bake leaves it */
            memcpy(&T[(size_t)(k + 1) * 16u], t, 64);
            if (t[3] < -0.5f) dark++; else put++;
        }
    }
    const bool same = P.m && was_m == P.m && s_llP.room == room && s_llP.msig == ms && tot0 == tot && there && T.size() == T0.size() && !memcmp(T.data(), T0.data(), T.size() * 4u);      /* the lamps have settled, a piece without light of the map has moved: it lies there already */
    if (same) { s_lmCur->dsig = ds; put = put0; dark = dark0; }
    if (P.m && !same) {
        const LlMap& L = *P.m;
        LmMap* J = new LmMap();
        J->room = room; J->msig = ms; J->dsig = ds; J->tot = tot; J->nb = L.nb; J->lstr = L.lstr; J->tau = L.tau; J->sg = L.sg; J->W = L.W; J->H = L.H; J->TH = TH; J->nocc = L.nocc; J->ntex = L.ntex; J->disk = 1;
        J->ll = (const void*)P.m.get();
        for (int b = 0; b < L.nb; b++) { LmFix& F = J->fx[b]; memset(&F, 0, sizeof F); memcpy(&F.key, &L.lamp[b][0], 4); for (int q = 0; q < 3; q++) { F.c[q] = L.lamp[b][1 + q]; F.N[q] = L.lamp[b][5 + q]; } F.R = L.lamp[b][4]; }
        J->T = T; J->ndark = dark; T0 = T; put0 = put; dark0 = dark; tot0 = tot;
        J->npatch = put;
        J->Eext = L.E.data(); J->EextN = L.E.size(); J->Mext = L.M.data(); J->MextN = L.M.size();      /* lm_frame_prepare takes them in this very call */
        delete s_lmPend; s_lmPend = J;
    } else if (!P.m && s_lmCur && !s_lmCur->relight) s_lmWantFree = 1;
    const bool say = P.m ? (s_llP.m != P.m || s_llP.room != room || s_llP.exact != P.exact || (ll_say() && s_llP.lk != lk)) : lk && (s_llNel > 0 || ll_say());
    s_llP = P;
    if (!say) return;
    const int bst = dc_lm_model_borrowed_room(); const unsigned shown = (unsigned)(bst >= 0 ? bst : room); const char* of = bst >= 0 ? " (drawn by the model of another room, by its map)" : "";
    if (P.m) std::fprintf(stderr, "lampmap: ST%03X - %s%s: %d lamps (%d of them not lit now, %d lit ones it does not know), %d polygons with their light%s, %d of %d that stand for good it does not know; the file %.1f ms in the background, "
                                  "%lld KB, %d map(s)%s, found in %.2f ms (key %016llX, lamps %016llX)%c", shown, P.exact ? "its map of the drawn lamps' light is ready" : "no map of exactly this - the nearest one", of,
                          P.m->nb, P.bad, P.miss, put, same ? ", it lies there already" : "", P.n - P.hit, P.n, R->ms, R->bytes / 1024, (int)m.size(), tw > 0.05 ? " (waited for)" : "",
                          (lmst_now() - t0) * 1000.0 - tw, (unsigned long long)P.key, (unsigned long long)lk, 10);
    else std::fprintf(stderr, "lampmap: ST%03X - %s%c", shown, s_llNel <= 0 ? "no drawn lamps are lit in the room" : m.empty() ? "there is no map of this room - the live light of the lamps" : "no map fits - the live light of the lamps", 10);
}

static void ll_note_over(int room, int nd) {                           /* DC_LM_LOG=1: more lamps shine otherwise than in the map than the corrections of a frame can take */
    static int r0 = -1, n0 = 0;
    if (!ll_say() || (r0 == room && nd <= n0)) return;
    r0 = room; n0 = nd;
    std::fprintf(stderr, "lampmap: ST%03X - %d lamps shine otherwise than in the map, %d can be corrected%c", (unsigned)room, nd, (int)LM_DMAX, 10);
}

/* ---- the tool (DC_LM_BAKE_LIVE=1): the map of what the room shows now is baked and put into its file ---- */
static uint64_t s_llBad[64]; static int s_llBadN = 0;
static LlMapP s_llDone;                                                /* from the thread, under s_lmState */
static int ll_tool_due(int room, int nel, int js) {
    if (!ll_live() || dc_lm_model_borrowed() || js != 0 || s_llSame < 24 || nel <= 0 || s_llP.room != room || s_llP.lk != s_llLk || !s_llP.lk || s_llP.exact || s_lmPend) return 0;
    for (int i = 0; i < 64; i++) if (s_llBad[i] == (s_llP.key ^ s_llP.lk)) return 0;
    return 1;
}
static void ll_tool_meta(LmMap& J) {                                   /* what the script touches takes the light where it stands and throws no shadow: it will go, the shadow would stay */
    J.llTool = 1; J.llKey = s_llP.key; J.llLk = s_llP.lk;
    J.still.assign((size_t)J.tot, (unsigned char)0);
    int n = dc_ao_still(nullptr, 0, nullptr, nullptr, nullptr);
    std::vector<int> idx((size_t)std::max(n, 0));
    if (n > 0 && dc_ao_still(idx.data(), n, nullptr, nullptr, nullptr) != n) n = 0;
    for (int i = 0; i < n; i++) if (idx[(size_t)i] >= 0 && idx[(size_t)i] < J.tot) J.still[(size_t)idx[(size_t)i]] = 1;
    if (n <= 0) for (int k = 0; k < J.tot; k++) J.still[(size_t)k] = (J.meta[(size_t)k] & 3u) == 1u ? 1 : 0;
    for (int k = 0; k < J.tot; k++) if (!J.still[(size_t)k]) J.meta[(size_t)k] |= 16u;
}
static int ll_store(const LmMap& J) {                                  /* the thread: the baked map - by the corners of the polygons, into the file of the room */
    LlMapP L = std::make_shared<LlMap>();
    L->room = J.room; L->key = J.llKey; L->lk = J.llLk; L->nb = J.nb; L->W = J.W; L->H = J.H; L->mw = J.nb > 32 ? 2 : 1; L->nocc = J.nocc; L->ntex = J.ntex; L->lstr = J.lstr; L->tau = J.tau; L->sg = J.sg;
    for (int b = 0; b < J.nb; b++) { memcpy(&L->lamp[b][0], &J.fx[b].key, 4); for (int q = 0; q < 3; q++) { L->lamp[b][1 + q] = J.fx[b].c[q]; L->lamp[b][5 + q] = J.fx[b].N[q]; } L->lamp[b][4] = J.fx[b].R; }
    for (int pass = 0; pass < 2; pass++) {
        for (int k = 0; k < J.tot; k++) {
            if ((J.meta[(size_t)k] & 3u) != 1u || (J.still[(size_t)k] ? 0 : 1) != pass) continue;
            const float* t = &J.T[(size_t)(k + 1) * 16u];
            if (pass && t[3] == 0.f) continue;
            L->ph.push_back(ao_ph(&J.v12[(size_t)k * 12u]));
            if (t[3] == 0.f) continue;
            LlRow r; r.i = (uint32_t)(L->ph.size() - 1u); memcpy(r.t, t, 64); L->row.push_back(r);
        }
        if (!pass) L->nstill = (int)L->ph.size();
    }
    L->E = J.E; L->M = J.M;
    ll_index(*L);
    std::vector<LlMapP> m; long long by = 0; (void)ll_read(J.room, m, by);
    size_t at = 0; while (at < m.size() && !(m[at]->key == L->key && m[at]->lk == L->lk)) at++;
    if (at < m.size()) m[at] = L; else m.push_back(L);
    if (!ll_write(J.room, m)) std::fprintf(stderr, "lampmap: ST%03X - the file could not be written%c", (unsigned)J.room, 10);
    s_llDone = L;
    return 1;
}
static void ll_tool_done(const LmMap& J, int ok) {                     /* lm_poll, the thread of the frame */
    if (ok && s_llDone) {
        std::fprintf(stderr, "lampmap: ST%03X - baked in %.0f ms: %d lamps, %d polygons with their light, %lld texels %dx%d, step %.0f, %d triangles cast shadows, %lld rays (key %016llX, lamps %016llX)%c", (unsigned)J.room, J.ms, J.nb,
                     J.npatch, J.ntex, J.W, J.H, J.tau, J.nocc, J.nray, (unsigned long long)J.llKey, (unsigned long long)J.llLk, 10);
        std::lock_guard<std::mutex> l(s_llMx);
        for (auto& R : s_llRooms) if (R->room == J.room && R->ready) {
            size_t at = 0; while (at < R->m.size() && !(R->m[at]->key == s_llDone->key && R->m[at]->lk == s_llDone->lk)) at++;
            if (at < R->m.size()) R->m[at] = s_llDone; else R->m.push_back(s_llDone);
        }
        s_llP.room = -1;
    } else if (!s_lmCancel.load()) {
        std::fprintf(stderr, "lampmap: ST%03X - no light of these %d lamps falls on the room, or the map did not come out (key %016llX, lamps %016llX)%c", (unsigned)J.room, J.nb, (unsigned long long)J.llKey, (unsigned long long)J.llLk, 10);
        s_llBad[s_llBadN++ % 64] = J.llKey ^ J.llLk;
    }
    s_llDone.reset();
}
