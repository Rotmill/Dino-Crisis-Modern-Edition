/* gpu_vk_facehd.inl - 25.12.2026, GitHub issue 43 "Low res faces": THE EYES AND THE MOUTH IN A MOD'S HD PICTURE OF A FACE.
 *
 * The frames of the eyes and of the mouth are made for the game's own texture (assets\faces, dc_faces2.inc); over an HD picture of
 * a mod the texels they change were drawn as the game's own - a coarse patch in a sharp face (gpu.c dc_facehd_stage, faceLive in
 * dc_raster.frag). Now the game makes the frames of that very picture (dc_facehd.cpp: the picture, the contours of the face, the
 * pose): a mod only brings the picture. What it is made of:
 *   assets\faces\<id>_shape.bin - the contours, the emotions, the pose of every state of the mouth (tools\face_eyes\face_shape.py);
 *   "face <id> <costume> <file>" in mods\textures\index.txt - a mod's own contours, for a picture with the features elsewhere.
 * How: once a tick dc_faces2.inc tells where the faces are in the game's memory of textures, their pose now and 1/30 s ahead.
 * A picture of the mods over such a place gets the layers of the calculation (one thread, once, 50-300 ms with the reading of
 * the PNG); its frames are calculated ahead on another thread, right into memory the card reads; the frame that is drawn copies the two
 * rectangles into the image and down its mips. The main thread waits for nothing: a frame not ready yet comes one picture later. The
 * triangles of such a picture go without the mask of the living texels (trep_tri: no + 4096). No contours, an unknown speech, a
 * picture that cannot be read - as before, the game's texels.
 * DC_FACE_HDGEN=0 - as before for all of them. DC_TEXREP_LOG=1 - counts in the log every 600 pictures of the screen, 2 - and every
 * frame that came late. */
#include "dc_facehd.h"
#include <array>
#include <chrono>
bool dc_face_json(const wchar_t* path, int costume, FhShape& s, std::string& err);   /* dc_meshrep.cpp: the contours of a mod */

struct FhSay { uint32_t n = 0; std::vector<int8_t> v; };         /* the poses of a speech: ten numbers a state, twentieths */
struct FhWho {                                                  /* <id>_shape.bin */
    std::string id;
    unsigned gen = 0;
    std::array<double, 7> calm{};                               /* widen squint droop pupil bIn bMid bOut */
    std::unordered_map<std::string, std::array<double, 7>> emo;
    std::unordered_map<int, FhShape> cos;
    std::unordered_map<uint64_t, FhSay> say;
};
struct FhSlot { uint64_t key = 0; int st = 0; uint32_t tick = 0; };   /* a frame: 0 - none, 1 - being calculated, 2 - ready */
struct FhPic {                                                  /* a picture with one set of contours */
    std::wstring path, json;
    std::string id;
    int down = 0, var = 0, winw = 0, winh = 0;
    double ox = 0, oy = 0;
    FhShape shape;
    std::atomic<int> st{ 0 };                                   /* 0 - being made, 1 - made, 2 - its memory for the card is there too, -1 - no */
    int w = 0, h = 0;
    FhRect r[2], c[2];                                          /* the eyes, the mouth: the rectangle of a frame; what of it is copied */
    std::vector<uint8_t> orig[2];
    FaceHd hd;
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    uint8_t* map = nullptr;
    VkDeviceSize at[2] = {}, sz[2] = {}, orgAt[2] = {};         /* the frames: the first one, the size of one; the picture's own pixels */
    std::vector<FhSlot> sl[2];
    uint32_t used = 0;
};
struct FhFace {                                                 /* a face in the game's memory of textures now */
    FhWho* who = nullptr;
    int u0 = 0, v0 = 0, w = 0, h = 0, part[8] = {};             /* its window in the page; the game's rectangles of the eyes and of the mouth in it */
    int ncp = 0, cp[4][4] = {};                                 /* costume, x and y of the page, does the mouth of this costume talk */
    uint32_t since[4] = {};                                     /* the picture of the screen this copy came with: what was drawn before is another face */
    bool mute = false;                                          /* a speech the shape file does not know */
    FhEyes e[2]; FhMouth m[2];                                  /* now, in 1/30 s */
    uint64_t ke[2] = {}, km[2] = {};
};
struct FhLine { std::string id; int var = 0; std::wstring path; uint64_t stamp = 0; };
struct FhCopy { int idx = -1; std::shared_ptr<FhPic> p; VkDeviceSize off = 0; FhRect r; int rowlen = 0, phase = 0; };
struct FhJob { std::shared_ptr<FhPic> p; int kind = 0, slot = 0; FhEyes e; FhMouth m; };
struct FhThr {                                                  /* the threads' side; never freed: they outlive the static objects at the exit */
    std::mutex mu;
    std::condition_variable cvB, cvF;
    std::deque<std::shared_ptr<FhPic>> build;
    std::deque<FhJob> frames;
    long made = 0;
    double ms = 0.0, msMax = 0.0;
};
static FhThr& s_fhT = *new FhThr;
static std::vector<std::unique_ptr<FhWho>> s_fhWho;
static std::vector<FhFace> s_fhNow, s_fhNext;
static std::vector<FhLine> s_fhLine;
static unsigned s_fhLineGen = 1;
static std::unordered_map<uint64_t, std::shared_ptr<FhPic>> s_fhPics;
static std::vector<int> s_fhAtt;                                /* pictures of the mods with a face on them */
static std::vector<FhCopy> s_fhCopy;
static int s_fhThrOn = 0;                                       /* 1 - the threads run, -1 - could not be started */
static struct { long eyes, mouths, late; uint64_t bytes; double us; } s_fhSt;

static bool fh_on(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_FACE_HDGEN"); on = (e && *e == '0') ? 0 : 1; }
    return on && s_fhThrOn >= 0 && dc_facehd_enabled() == 1;
}
static int fh_logs(void) {                                       /* DC_TEXREP_LOG: 1 - the counts, 2 - and every frame that came late */
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_TEXREP_LOG"); on = (e && (*e == '1' || *e == '2')) ? *e - '0' : 0; }
    return on;
}
struct FhClock {                                                /* the time of the main thread, for the log */
    std::chrono::steady_clock::time_point t0;
    FhClock() { if (fh_logs()) t0 = std::chrono::steady_clock::now(); }
    ~FhClock() { if (fh_logs()) s_fhSt.us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count(); }
};
static uint64_t fh_mix(uint64_t h, const void* p, size_t n) {
    for (size_t i = 0; i < n; i++) { h ^= ((const uint8_t*)p)[i]; h *= 0x100000001B3ull; }
    return h;
}
#define FH_FNV0 0xCBF29CE484222325ull

/* ---- the threads ---- */
static void fh_build_thread(void) {
    dcpr_thread_name(L"dc_face_build");
    void* wic = trep_wic();
    for (;;) {
        std::shared_ptr<FhPic> p;
        {
            std::unique_lock<std::mutex> lk(s_fhT.mu);
            s_fhT.cvB.wait(lk, [] { return !s_fhT.build.empty(); });
            p = std::move(s_fhT.build.front());
            s_fhT.build.pop_front();
        }
        const auto t0 = std::chrono::steady_clock::now();
        auto ms = [&t0] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
        bool ok = false;
        double tdec = 0.0;
        const char* how = "";
        try {
            std::vector<uint8_t> px;
            unsigned w = 0, h = 0;
            const std::vector<uint8_t> none;
            ok = trep_decode(wic, p->path, none, px, w, h);
            int iw = (int)w, ih = (int)h;
            for (int d = 0; ok && d < p->down; d++) trep_half(px, iw, ih);      /* the image on the card was made smaller: the same way */
            tdec = ms();
            if (ok) {
                FhShape s = p->shape;
                if (!p->json.empty()) {
                    std::string err;
                    if (dc_face_json(p->json.c_str(), p->var, s, err)) how = ", the mod's own contours";
                    else {
                        s = p->shape;
                        std::fprintf(stderr, "facehd: %ls - %s; the game's contours are used%c", p->json.c_str(), err.c_str(), 10);
                    }
                }
                FhPicture pic;
                pic.rgba = px.data(); pic.w = iw; pic.h = ih; pic.ox = p->ox; pic.oy = p->oy;
                pic.sx = (double)iw / p->winw; pic.sy = (double)ih / p->winh;
                ok = p->hd.build(s, pic);
                p->w = iw; p->h = ih;
                p->r[0] = p->hd.eyes_rect(); p->r[1] = p->hd.mouth_rect();
                for (int k = 0; ok && k < 2; k++) {
                    const FhRect& q = p->r[k];
                    p->orig[k].resize((size_t)q.w * q.h * 4);
                    for (int y = 0; y < q.h; y++) memcpy(&p->orig[k][(size_t)y * q.w * 4], &px[((size_t)(q.y + y) * iw + q.x) * 4], (size_t)q.w * 4);
                }
            }
        } catch (...) { ok = false; }
        if (ok)
            std::fprintf(stderr, "facehd: %s %d in %ls, %dx%d (%.1f to a texel of the game) - eyes %dx%d, mouth %dx%d; read in %.0f ms, prepared in %.0f ms%s%c",
                         p->id.c_str(), p->var, p->path.c_str(), p->w, p->h, (double)p->w / p->winw, p->r[0].w, p->r[0].h, p->r[1].w, p->r[1].h, tdec,
                         ms() - tdec, how, 10);
        else
            std::fprintf(stderr, "facehd: %s %d in %ls - nothing to move there, the eyes and the mouth stay the game's%c", p->id.c_str(), p->var, p->path.c_str(), 10);
        p->st.store(ok ? 1 : -1);
    }
}
static void fh_frame_thread(void) {
    dcpr_thread_name(L"dc_face_frames");
    std::vector<uint8_t> px;
    for (;;) {
        FhJob j;
        {
            std::unique_lock<std::mutex> lk(s_fhT.mu);
            s_fhT.cvF.wait(lk, [] { return !s_fhT.frames.empty(); });
            j = std::move(s_fhT.frames.front());
            s_fhT.frames.pop_front();
        }
        FhPic& p = *j.p;
        const auto t0 = std::chrono::steady_clock::now();
        bool ok = true;
        try {
            px.resize((size_t)p.sz[j.kind]);                    /* beside, then in one go: reading back from the card's memory is slow */
            if (j.kind == 0) p.hd.eyes(j.e, px.data()); else p.hd.mouth(j.m, px.data());
            memcpy(p.map + p.at[j.kind] + p.sz[j.kind] * (VkDeviceSize)j.slot, px.data(), (size_t)p.sz[j.kind]);
        } catch (...) { ok = false; }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        std::lock_guard<std::mutex> lk(s_fhT.mu);
        FhSlot& s = p.sl[j.kind][(size_t)j.slot];
        s.st = ok ? 2 : 0;
        s_fhT.made++; s_fhT.ms += ms; s_fhT.msMax = std::max(s_fhT.msMax, ms);
    }
}
static bool fh_threads(void) {
    if (s_fhThrOn) return s_fhThrOn > 0;
    s_fhThrOn = 1;
    try {
        if (dc_thread_test_fail()) throw 1;
        std::thread(fh_build_thread).detach();
        std::thread(fh_frame_thread).detach();
    } catch (...) { dc_thread_fail("the faces in the pictures of mods"); s_fhThrOn = -1; }
    return s_fhThrOn > 0;
}

/* the frame of a pose: its place, -1 - not yet (asked for now) */
static int fh_ask(const std::shared_ptr<FhPic>& p, int kind, uint64_t key, const FhEyes& e, const FhMouth& m, bool now) {
    std::vector<FhSlot>& S = p->sl[kind];
    std::lock_guard<std::mutex> lk(s_fhT.mu);
    int best = -1;
    uint32_t old = 0;
    for (size_t i = 0; i < S.size(); i++) {
        FhSlot& s = S[i];
        if (s.st && s.key == key) { s.tick = s_trepTick; return s.st == 2 ? (int)i : -1; }
        if (s.st == 1) continue;
        const uint32_t a = s.st ? s_trepTick - s.tick : ~0u;    /* the last frames may still be read by the card */
        if (a >= 4 && a > old) { best = (int)i; old = a; }
    }
    if (best < 0) return -1;
    S[(size_t)best].key = key; S[(size_t)best].st = 1; S[(size_t)best].tick = s_trepTick;
    FhJob j;
    j.p = p; j.kind = kind; j.slot = best; j.e = e; j.m = m;
    if (now) s_fhT.frames.push_front(std::move(j)); else s_fhT.frames.push_back(std::move(j));
    s_fhT.cvF.notify_one();
    return -1;
}
/* the frames a picture needs for a face: of now and of 1/30 s ahead */
static void fh_ask_all(const TRep& r, const FhFace& f) {
    if (!r.fhw || r.fhw->st.load() != 2) return;
    for (int t = 0; t < 2; t++) {
        if (r.fhw->sz[0]) fh_ask(r.fhw, 0, f.ke[t], f.e[t], f.m[t], t == 0);
        if (r.fhw->sz[1] && r.fhTalk) fh_ask(r.fhw, 1, f.km[t], f.e[t], f.m[t], t == 0);
    }
}

/* ---- from the faces (dc_faces2.inc), the emulation thread ---- */
extern "C" int dcvk_facehd_on(void) { return fh_on() && s_trepOn > 0; }
/* <id>_shape.bin, unpacked: 'DCS1', see face_shape.py */
extern "C" void dcvk_facehd_shape(const char* id, const uint8_t* b, size_t n) {
    if (!fh_on()) return;
    FhWho* c = nullptr;
    for (auto& q : s_fhWho) if (q->id == id) c = q.get();
    if (!c) { s_fhWho.push_back(std::unique_ptr<FhWho>(new FhWho)); c = s_fhWho.back().get(); c->id = id; }
    c->gen++;
    c->emo.clear(); c->cos.clear(); c->say.clear();
    size_t o = 0;
    bool bad = false;
    auto get = [&](void* d, size_t k) { if (bad || n - o < k) { bad = true; memset(d, 0, k); return; } memcpy(d, b + o, k); o += k; };
    char tag[4]; uint16_t hd[6]; float ax[3];
    get(tag, 4); get(hd, 12); get(ax, 12);
    if (memcmp(tag, "DCS1", 4) != 0 || hd[0] != 1) bad = true;
    for (int i = 0; i < hd[4] && !bad; i++) {
        char nm[25] = {}; float k[7];
        get(nm, 24); get(k, 28);
        std::array<double, 7> e;
        for (int q = 0; q < 7; q++) e[(size_t)q] = k[q];
        if (!i) c->calm = e;                                    /* the first one is the calm face */
        c->emo[nm] = e;
    }
    for (int i = 0; i < hd[3] && !bad; i++) {
        uint16_t v[2]; get(v, 4);
        FhShape s;
        s.w = hd[1]; s.h = hd[2]; s.ax = ax[0]; s.ay = ax[1]; s.aa = ax[2];
        std::vector<FhCurve>* const kind[7] = { &s.iris, &s.open, &s.lash, &s.brow, &s.hair, &s.mouth, &s.lipline };
        for (auto* k : kind) {
            uint16_t nc; get(&nc, 2);
            for (int q = 0; q < nc && !bad; q++) {
                uint16_t np; get(&np, 2);
                FhCurve l;
                for (int j = 0; j < np && !bad; j++) { float xy[2]; uint16_t t; get(xy, 8); get(&t, 2); l.push_back({ xy[0], xy[1], t }); }
                k->push_back(std::move(l));
            }
        }
        c->cos[v[0]] = std::move(s);
    }
    for (int i = 0; i < hd[5] && !bad; i++) {
        uint64_t key; uint32_t ns; get(&key, 8); get(&ns, 4);
        FhSay s;
        if (bad || (uint64_t)ns * 10 > n - o) { bad = true; break; }
        s.n = ns; s.v.resize((size_t)ns * 10); get(s.v.data(), s.v.size());
        c->say[key] = std::move(s);
    }
    if (bad) { c->emo.clear(); c->cos.clear(); c->say.clear(); }
    std::fprintf(stderr, "facehd: %s_shape.bin - %s: %d costume(s), %d emotions, %d recordings of the speech%c", id, bad ? "BROKEN" : "read", (int)c->cos.size(),
                 (int)c->emo.size(), (int)c->say.size(), 10);
}
static FhEyes fh_eyes_of(const FhWho& c, const double* q, const char* emo) {   /* q: dx, dy, lid, the level of the emotion */
    std::array<double, 7> k = c.calm;
    if (emo && *emo && q[3] > 0.0) {
        auto it = c.emo.find(emo);
        if (it != c.emo.end()) for (size_t i = 0; i < 7; i++) k[i] += (it->second[i] - k[i]) * q[3];
    }
    FhEyes e;
    e.dx = q[0]; e.dy = q[1]; e.lid = q[2];
    e.widen = k[0]; e.squint = k[1]; e.droop = k[2]; e.pupil = k[3]; e.bIn = k[4]; e.bMid = k[5]; e.bOut = k[6];
    return e;
}
static FhMouth fh_mouth_of(const FhSay& s, int st) {
    FhMouth m;
    if (st < 0 || (uint32_t)st >= s.n) return m;
    const int8_t* q = &s.v[(size_t)st * 10];
    double* const d[10] = { &m.jaw, &m.lift, &m.wide, &m.pucker, &m.press, &m.flat, &m.tu, &m.tl, &m.tq, &m.smile };
    for (int i = 0; i < 10; i++) *d[i] = q[i] / 20.0;
    return m;
}
extern "C" void dcvk_facehd_begin(void) { s_fhNext.clear(); }
/* win: u0 v0 w h of the window in its page, x y w h of the eyes and of the mouth in the window; cp: ncp x (costume, x and y of the page
 * in the game's memory, 1 - the mouth of this costume talks); eye: dx dy lid level, now and in 1/30 s; emo: the names of the emotions
 * (NULL - calm); mouth: its state now and in 1/30 s; speech - the key of the recording the states belong to, 0 - no speech */
extern "C" void dcvk_facehd_face(const char* id, const int* win, int ncp, const int* cp, const double* eye, const char* const* emo, const int* mouth,
                                 unsigned long long speech) {
    FhWho* c = nullptr;
    for (auto& q : s_fhWho) if (q->id == id) c = q.get();
    if (!c || c->cos.empty()) return;
    FhFace f;
    f.who = c; f.u0 = win[0]; f.v0 = win[1]; f.w = win[2]; f.h = win[3];
    memcpy(f.part, win + 4, sizeof f.part);
    f.ncp = ncp > 4 ? 4 : ncp;
    memcpy(f.cp, cp, (size_t)f.ncp * sizeof f.cp[0]);
    const FhSay* say = nullptr;
    if (speech) {
        auto it = c->say.find(speech);
        if (it != c->say.end()) say = &it->second;
        else {
            f.mute = true;
            static std::string said;
            if (said.find(id) == std::string::npos) {
                said += id; said += ' ';
                std::fprintf(stderr, "facehd: %s - its shape file does not know this speech (%016llx): the eyes and the mouth stay the game's in HD pictures "
                             "(face_shape.py poses, make)%c", id, speech, 10);
            }
        }
    }
    for (int k = 0; k < 2; k++) {
        f.e[k] = fh_eyes_of(*c, eye + 4 * k, emo[k]);
        f.ke[k] = fh_mix(FH_FNV0, &f.e[k], sizeof f.e[k]) | 1u;
        if (!say) continue;
        f.m[k] = fh_mouth_of(*say, mouth[k]);
        f.km[k] = fh_mix(FH_FNV0, &f.m[k], sizeof f.m[k]) | 1u;
    }
    s_fhNext.push_back(f);
}
extern "C" void dcvk_facehd_end(void) {
    FhClock clock;
    for (FhFace& f : s_fhNext)
        for (int j = 0; j < f.ncp; j++) {
            f.since[j] = s_trepTick;
            for (const FhFace& o : s_fhNow)
                for (int k = 0; o.who == f.who && k < o.ncp; k++)
                    if (!memcmp(o.cp[k], f.cp[j], 3 * sizeof(int))) f.since[j] = o.since[k];
        }
    s_fhNow.swap(s_fhNext);
    for (int idx : s_fhAtt) {                                   /* here, not only when a picture of the screen is made: there may be none in this tick */
        const TRep& r = s_trep[(size_t)idx];
        for (const FhFace& f : s_fhNow) if (f.who == r.fhWho && !f.mute) fh_ask_all(r, f);
    }
}
extern "C" void dcvk_facehd_off(void) { s_fhNow.clear(); }        /* the option is off: the pictures themselves */

/* ---- the lists of the mods ---- */
static void fh_lines_clear(void) { s_fhLine.clear(); s_fhLineGen++; }
static bool fh_line(const std::string& base, const char* line) {     /* "face <id> <costume> <file, from the folder textures>" */
    char id[32]; int var = 0, pos = 0;
    if (strncmp(line, "face", 4) != 0 || (line[4] != ' ' && line[4] != '\t')) return false;
    if (sscanf(line + 5, "%31s %d %n", id, &var, &pos) < 2 || pos <= 0) return true;
    FhLine l;
    l.id = id; l.var = var; l.path = trep_wpath(base, "textures\\", line + 5 + pos); l.stamp = trep_stamp(l.path);
    s_fhLine.push_back(std::move(l));
    return true;
}

static void fh_lines_log(void) {
    for (const FhLine& l : s_fhLine)
        std::fprintf(stderr, "mods: the contours of a face - %s, costume %d, %ls%s%c", l.id.c_str(), l.var, l.path.c_str(), l.stamp ? "" : " (NOT FOUND)", 10);
}

/* ---- a picture gets its face ---- */
static bool fh_covers(const TRep& r, const FhFace& f) {          /* the eyes and the mouth of the game are in the window of the picture */
    if (((r.tp >> 7) & 3) != 1) return false;
    for (int k = 0; k < 2; k++) {
        const int* q = f.part + 4 * k;
        if (q[2] <= 0) continue;
        if (f.u0 + q[0] < r.u0 || f.u0 + q[0] + q[2] - 1 > r.u1 || f.v0 + q[1] < r.v0 || f.v0 + q[1] + q[3] - 1 > r.v1) return false;
    }
    return true;
}
static void fh_attach(TRep& r, int idx, const FhFace& f, int var) {
    uint64_t sig = FH_FNV0;
    const uint64_t in[6] = { r.gen, (uint64_t)r.down, (uint64_t)(uintptr_t)f.who, f.who->gen, (uint64_t)var, s_fhLineGen };
    sig = fh_mix(sig, in, sizeof in) | 1u;
    if (r.fhSig == sig) return;
    if (!r.fhSig) s_fhAtt.push_back(idx);
    r.fhSig = sig; r.fhT0 = s_trepTick; r.fhWho = f.who;
    const FhLine* own = nullptr;
    for (const FhLine& l : s_fhLine) if (l.var == var && l.id == f.who->id) own = &l;
    auto it = f.who->cos.find(var);
    if (it == f.who->cos.end() && !own) { r.fhw.reset(); return; }
    const uint64_t stamp = trep_stamp(r.path), k2[7] = { stamp, (uint64_t)r.down, (uint64_t)(uintptr_t)f.who, f.who->gen, (uint64_t)var, own ? own->stamp : 0,
                                                         ((uint64_t)(uint32_t)(f.u0 - r.u0) << 32) | (uint32_t)(f.v0 - r.v0) };
    const int win[2] = { r.u1 - r.u0 + 1, r.v1 - r.v0 + 1 };
    uint64_t key = fh_mix(fh_mix(FH_FNV0, k2, sizeof k2), win, sizeof win);
    key = fh_mix(key, r.path.data(), r.path.size() * sizeof(wchar_t));
    if (own) key = fh_mix(key, own->path.data(), own->path.size() * sizeof(wchar_t));
    auto& p = s_fhPics[key];
    if (!p) {
        p = std::make_shared<FhPic>();
        p->path = r.path; p->id = f.who->id; p->var = var; p->down = r.down;
        p->winw = win[0]; p->winh = win[1]; p->ox = f.u0 - r.u0; p->oy = f.v0 - r.v0;
        if (it != f.who->cos.end()) p->shape = it->second;
        else {                                                  /* a costume of the mod's own file only: the window and the axis of another one */
            const FhShape& a = f.who->cos.begin()->second;
            p->shape.w = a.w; p->shape.h = a.h; p->shape.ax = a.ax; p->shape.ay = a.ay; p->shape.aa = a.aa;
        }
        if (own) p->json = own->path;
        std::lock_guard<std::mutex> lk(s_fhT.mu);
        s_fhT.build.push_back(p);
        s_fhT.cvB.notify_one();
    }
    p->used = s_trepTick;
    r.fhw = p;
}
/* made: its memory for the card - the two rectangles of the picture itself and places for frames */
static void fh_stage(FhPic& p) {
    VkDeviceSize tot = 0;
    for (int k = 0; k < 2; k++) { p.sz[k] = (VkDeviceSize)p.r[k].w * p.r[k].h * 4; p.orgAt[k] = tot; tot += p.sz[k]; }
    const VkDeviceSize mb[2] = { 8u << 20, 16u << 20 };         /* the mouth has more poses at a time than the eyes */
    const int lo[2] = { 4, 6 }, hi[2] = { 24, 64 };
    int cnt[2] = {};
    for (int k = 0; k < 2; k++) {
        if (!p.sz[k]) continue;
        cnt[k] = (int)std::min<VkDeviceSize>((VkDeviceSize)hi[k], std::max<VkDeviceSize>((VkDeviceSize)lo[k], mb[k] / p.sz[k]));
        p.at[k] = tot; tot += p.sz[k] * (VkDeviceSize)cnt[k];
    }
    void* m = nullptr;
    if (!tot || !makeBuf(tot, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &p.buf, &p.mem, &m) || !m) {
        std::fprintf(stderr, "facehd: %s %d - no memory for its frames (%u KB)%c", p.id.c_str(), p.var, (unsigned)(tot >> 10), 10);
        p.st.store(-1);
        return;
    }
    p.map = (uint8_t*)m;
    for (int k = 0; k < 2; k++) {
        if (p.sz[k]) memcpy(p.map + p.orgAt[k], p.orig[k].data(), (size_t)p.sz[k]);
        std::vector<uint8_t>().swap(p.orig[k]);
        p.sl[k].assign((size_t)cnt[k], FhSlot());
        p.c[k] = p.r[k];
    }
    /* rows both have (Regina in the size of the game's texture: one) are the mouth's */
    FhRect& e = p.c[0]; const FhRect& q = p.r[1];
    if (e.w && q.w && q.y > e.y && q.y < e.y + e.h && q.x < e.x + e.w && e.x < q.x + q.w) e.h = q.y - e.y;
    p.st.store(2);
}
/* before trep_frame_prepare: which pictures are over a face now, the frames they will need */
static void fh_match(void) {
    if (s_fhNow.empty() || !fh_on()) return;
    FhClock clock;
    for (size_t i = 0; i < s_fhNow.size(); i++) {
        const FhFace& f = s_fhNow[i];
        for (int j = 0; j < f.ncp; j++) {
            const int page = ((f.cp[j][1] / 64) & 15) | (f.cp[j][2] >= 256 ? 16 : 0);
            for (int idx : s_trepPage[page]) {
                TRep& r = s_trep[(size_t)idx];
                if (!r.valid || r.state < 0 || (int32_t)(r.used - f.since[j]) <= 0 || !fh_covers(r, f)) continue;   /* not drawn since the face is there */
                if (r.fhSeen == s_trepTick) continue;                                 /* two costumes of a face alike at one place */
                if (!r.fhSig && (r.state == 0 || s_trepTick - r.used > 2)) continue;     /* not drawn now */
                if (f.mute || !fh_threads()) {                                        /* fh_apply: as before, the game's texels */
                    if (r.fhSig) { r.fhw.reset(); r.fhSig = 1; }
                    continue;
                }
                r.fhSeen = s_trepTick; r.fhFace = (int)i; r.fhTalk = f.cp[j][3] != 0 && f.km[0];
                fh_attach(r, idx, f, f.cp[j][0]);
                if (!r.fhw) continue;
                r.fhw->used = s_trepTick;
                if (r.fhw->st.load() == 1) fh_stage(*r.fhw);
                fh_ask_all(r, f);
            }
        }
    }
}
/* made for this very image: trep_frame_prepare may have put a smaller one on the card (video memory) after the face was asked for - then another is made */
static bool fh_fits(const TRep& r) { return r.fhw && r.fhw->st.load() == 2 && r.fhw->w == r.w && r.fhw->h == r.h; }
/* trep_frame_prepare: a decoded picture waits for its living frames, half a second at most - it comes with them */
static bool fh_hold(TRep& r) {
    if (!r.fhw || r.fhSeen + 2 < s_trepTick || s_trepTick - r.fhT0 > 30 || r.fhFace < 0 || (size_t)r.fhFace >= s_fhNow.size()) return false;
    const int st = r.fhw->st.load();
    if (st != 2) return st >= 0;
    if (!fh_fits(r)) return false;
    const FhFace& f = s_fhNow[(size_t)r.fhFace];
    return (r.fhw->sz[0] && fh_ask(r.fhw, 0, f.ke[0], f.e[0], f.m[0], true) < 0) || (r.fhw->sz[1] && r.fhTalk && fh_ask(r.fhw, 1, f.km[0], f.e[0], f.m[0], true) < 0);
}
static void fh_put(int idx, const std::shared_ptr<FhPic>& p, int kind, int slot, int phase) {   /* slot -1 - the picture itself */
    const TRep& r = s_trep[(size_t)idx];
    const FhRect& q = p->c[kind];
    if (!p->sz[kind] || q.w <= 0 || q.h <= 0 || q.x < 0 || q.y < 0 || q.x + q.w > r.w || q.y + q.h > r.h) return;   /* past the image - the card is lost */
    FhCopy c;
    c.idx = idx; c.p = p; c.r = p->c[kind]; c.rowlen = p->r[kind].w; c.phase = phase;
    c.off = slot < 0 ? p->orgAt[kind] : p->at[kind] + p->sz[kind] * (VkDeviceSize)slot;
    s_fhCopy.push_back(std::move(c));
    s_fhSt.bytes += p->sz[kind];
}
static void fh_log(void) {
    static uint32_t at = 0;
    if (!fh_logs() || s_trepTick - at < 600) return;
    at = s_trepTick;
    int alive = 0;
    for (int idx : s_fhAtt) alive += s_trep[(size_t)idx].living ? 1 : 0;
    std::lock_guard<std::mutex> lk(s_fhT.mu);
    if (alive || s_fhSt.eyes || s_fhSt.mouths || s_fhT.made)
        std::fprintf(stderr, "facehd: 600 pictures of the screen - %d HD picture(s) alive, eyes %ld, mouth %ld, came late %ld; frames made %ld in %.1f ms (the longest %.2f), "
                     "copied %.1f MB; the main thread %.1f us a picture; prepared faces %d%c", alive, s_fhSt.eyes, s_fhSt.mouths, s_fhSt.late, s_fhT.made,
                     s_fhT.ms, s_fhT.msMax, (double)s_fhSt.bytes / 1048576.0, s_fhSt.us / 600.0, (int)s_fhPics.size(), 10);
    memset(&s_fhSt, 0, sizeof s_fhSt);
    s_fhT.made = 0; s_fhT.ms = s_fhT.msMax = 0.0;
}
/* after trep_frame_prepare: what goes into the images in this frame's commands */
static void fh_apply(void) {
    static std::vector<FhFace> none(1);
    if (s_fhAtt.empty() && s_fhPics.empty()) return;
    FhClock clock;
    for (size_t a = 0; a < s_fhAtt.size();) {
        const int idx = s_fhAtt[a];
        TRep& r = s_trep[(size_t)idx];
        const bool here = r.state == 3 || r.state == 4;
        const bool drawn = s_trepTick - r.used <= 3, face = s_trepTick - r.fhSeen <= 1 && r.fhFace >= 0 && (size_t)r.fhFace < s_fhNow.size();
        if (here && r.fhw != r.fh && fh_fits(r)) {              /* a new one: the old rectangles back to the picture first */
            if (r.fh) for (int k = 0; k < 2; k++) if (r.fhKey[k]) fh_put(idx, r.fh, k, -1, 0);
            r.fh = r.fhw; r.fhKey[0] = r.fhKey[1] = 0;
        }
        const bool gone = !here ? (r.state <= 0 || r.state == 5) : (s_trepTick - r.used > 1800 || !r.fhw || r.fhw->st.load() < 0);
        if (here && r.fh) {
            r.living = true;
            const FhFace& f = face ? s_fhNow[(size_t)r.fhFace] : none[0];
            for (int k = 0; k < 2; k++) {
                const uint64_t want = gone || !face || !r.fh->sz[k] ? 0 : k == 0 ? f.ke[0] : r.fhTalk ? f.km[0] : 0;
                if (want == r.fhKey[k] || (!drawn && !gone)) continue;
                int slot = -1;
                if (want && (slot = fh_ask(r.fh, k, want, f.e[0], f.m[0], true)) < 0) {
                    s_fhSt.late++;
                    if (fh_logs() > 1) std::fprintf(stderr, "facehd: picture %u - %s %d: the %s came late (%016llx)%c", s_trepTick, f.who->id.c_str(), idx, k ? "mouth" : "eyes",
                                                    (unsigned long long)want, 10);
                    continue;
                }
                fh_put(idx, r.fh, k, slot, 1);
                r.fhKey[k] = want;
                (k ? s_fhSt.mouths : s_fhSt.eyes)++;
            }
            r.fh->used = s_trepTick;
        }
        if (gone) {                                             /* off the card, not seen for half a minute, or nothing to move */
            r.living = false; r.fh.reset(); r.fhw.reset(); r.fhKey[0] = r.fhKey[1] = 0;
            if (here && s_trepTick - r.used <= 1800) { a++; continue; }        /* it stays as tried: not again and again */
            r.fhSig = 0;
            s_fhAtt[a] = s_fhAtt.back(); s_fhAtt.pop_back();
            continue;
        }
        a++;
    }
    static uint32_t at = 0;
    if (s_trepTick - at >= 300) {
        at = s_trepTick;
        for (auto it = s_fhPics.begin(); it != s_fhPics.end();) {   /* nobody has it: the memory of the layers and of the frames */
            FhPic& p = *it->second;
            if (it->second.use_count() > 1 || s_trepTick - p.used < 300) { ++it; continue; }
            if (p.buf) vkDestroyBuffer(C->device, p.buf, nullptr);
            if (p.mem) vkFreeMemory(C->device, p.mem, nullptr);
            it = s_fhPics.erase(it);
        }
    }
    fh_log();
}
/* in the commands of the frame, after trep_frame_upload: the rectangles into mip 0, then the same places down the mips */
static void fh_upload(VkCommandBuffer cmd) {
    if (s_fhCopy.empty()) return;
    FhClock clock;
    for (size_t i = 0; i < s_fhCopy.size();) {
        const int idx = s_fhCopy[i].idx;
        size_t e = i;
        while (e < s_fhCopy.size() && s_fhCopy[e].idx == idx) e++;
        TRep& r = s_trep[(size_t)idx];
        if (r.state != 3 || !r.img) { i = e; continue; }
        VkImageMemoryBarrier b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
        b.image = r.img; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.srcAccessMask = VK_ACCESS_SHADER_READ_BIT; b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)r.mips, 0, 1 };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        std::vector<FhRect> R;
        for (int ph = 0; ph < 2; ph++) {
            int any = 0;
            for (size_t q = i; q < e; q++) {
                const FhCopy& c = s_fhCopy[q];
                if (c.phase != ph) continue;
                VkBufferImageCopy bic{};
                bic.bufferOffset = c.off; bic.bufferRowLength = (uint32_t)c.rowlen;
                bic.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
                bic.imageOffset = { c.r.x, c.r.y, 0 };
                bic.imageExtent = { (uint32_t)c.r.w, (uint32_t)c.r.h, 1 };
                vkCmdCopyBufferToImage(cmd, c.p->buf, r.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bic);
                R.push_back(c.r);
                any++;
            }
            if (!ph && any) {                                   /* the frames of the new contours over the old places */
                VkMemoryBarrier mb{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
                mb.srcAccessMask = mb.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
                vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
            }
        }
        int mw = r.w, mh = r.h;
        for (int m = 1; m < r.mips; m++) {
            VkImageMemoryBarrier s = b;
            s.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)(m - 1), 1, 0, 1 };
            s.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; s.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            s.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT; s.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &s);
            const int nw = mw > 1 ? mw / 2 : 1, nh = mh > 1 ? mh / 2 : 1;
            if (mw != 2 * nw || mh != 2 * nh) R.assign(1, FhRect{ 0, 0, mw, mh });      /* an odd size: the whole level, as when it was loaded */
            std::vector<VkImageBlit> bl;
            for (FhRect& q : R) {
                const bool all = q.w == mw && q.h == mh;
                const int x0 = q.x / 2, y0 = q.y / 2, x1 = all ? nw : std::min(nw, (q.x + q.w + 1) / 2), y1 = all ? nh : std::min(nh, (q.y + q.h + 1) / 2);
                VkImageBlit l{};
                l.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)(m - 1), 0, 1 };
                l.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)m, 0, 1 };
                l.dstOffsets[0] = { x0, y0, 0 }; l.dstOffsets[1] = { x1, y1, 1 };
                l.srcOffsets[0] = { x0 * 2, y0 * 2, 0 }; l.srcOffsets[1] = { all ? mw : x1 * 2, all ? mh : y1 * 2, 1 };
                q = FhRect{ x0, y0, x1 - x0, y1 - y0 };
                bl.push_back(l);
            }
            vkCmdBlitImage(cmd, r.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, r.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)bl.size(), bl.data(), VK_FILTER_LINEAR);
            mw = nw; mh = nh;
        }
        VkImageMemoryBarrier f[2];
        f[0] = b; f[1] = b;
        f[0].subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)(r.mips - 1), 0, 1 };
        f[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        f[1].subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)(r.mips - 1), 1, 0, 1 };
        f[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        for (auto& x : f) {
            x.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            x.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_TRANSFER_READ_BIT;
            x.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        }
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, r.mips > 1 ? 2 : 1, r.mips > 1 ? f : &f[1]);
        i = e;
    }
    s_fhCopy.clear();
}
