/* dc_facehd.cpp - 25.12.2026: the living face in the size of a mod's picture; what it is - in dc_facehd.h.
 *
 * Two calculations. A picture of the size of the game's texture: the very calculation of the face app (eyes_app.html: buildHeavy,
 * buildLight, buildMouth, eyesFrame, widenEye, mouthFrame), texel for texel - Eyes, Mouth. A larger one: the same motions by the same
 * numbers, but by layers without the grid of texels - EyesHd, MouthHd. */
#include "dc_facehd.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace {

typedef std::vector<float> Vf;
typedef std::vector<uint8_t> Vb;
struct V2 { double x, y; };
struct R4 { int x0 = 0, y0 = 0, x1 = -1, y1 = -1; bool ok() const { return x1 >= x0 && y1 >= y0; } };

const double kNaN = std::numeric_limits<double>::quiet_NaN();
inline double clampd(double v, double a, double b) { return v < a ? a : v > b ? b : v; }
inline int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
inline double smooth(double a, double b, double v) { const double t = clampd((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }
inline double jround(double v) { return std::floor(v + 0.5); }
inline int ifloor(double v) { return (int)std::floor(v); }
inline int iceil(double v) { return (int)std::ceil(v); }

/* a working window of the picture: its corner and size in pixels, the scale and the place of the face window */
struct Win {
    int W = 0, H = 0, gx = 0, gy = 0;
    double kx = 1, ky = 1, ox = 0, oy = 0;
    double px(double x) const { return (x + ox) * kx - gx; }
    double py(double y) const { return (y + oy) * ky - gy; }
    double tx(double p) const { return (p + gx) / kx - ox; }
    double ty(double p) const { return (p + gy) / ky - oy; }
    int rows(double t) const { return std::max(1, (int)std::lround(t * ky)); }      /* so many texels, in whole rows / columns */
    int cols(double t) const { return std::max(1, (int)std::lround(t * kx)); }
    int sub() const { const double k = std::max(kx, ky); return k <= 1.0 ? 10 : 10 * std::min(4, (int)std::ceil(k / 2)); }
};

std::vector<V2> curve_pts(const FhCurve& c, bool closed, const Win& w) {
    const int n = (int)c.size(), SUB = w.sub();
    std::vector<V2> p((size_t)n), out;
    for (int i = 0; i < n; i++) p[i] = { w.px(c[i].x), w.py(c[i].y) };
    if (n < 3) return p;
    const int segs = closed ? n : n - 1;
    out.reserve((size_t)segs * SUB + 1);
    for (int i = 0; i < segs; i++) {
        const int i2 = (i + 1) % n, i0 = closed ? (i - 1 + n) % n : std::max(0, i - 1), i3 = closed ? (i + 2) % n : std::min(n - 1, i + 2);
        const V2 p0 = p[i0], p1 = p[i], p2 = p[i2], p3 = p[i3];
        const V2 m1 = c[i].corner ? V2{ 0, 0 } : V2{ (p2.x - p0.x) / 2, (p2.y - p0.y) / 2 };
        const V2 m2 = c[i2].corner ? V2{ 0, 0 } : V2{ (p3.x - p1.x) / 2, (p3.y - p1.y) / 2 };
        for (int k = 0; k < SUB; k++) {
            const double t = (double)k / SUB, t2 = t * t, t3 = t2 * t;
            const double h00 = 2 * t3 - 3 * t2 + 1, h10 = t3 - 2 * t2 + t, h01 = -2 * t3 + 3 * t2, h11 = t3 - t2;
            out.push_back({ h00 * p1.x + h10 * m1.x + h01 * p2.x + h11 * m2.x, h00 * p1.y + h10 * m1.y + h01 * p2.y + h11 * m2.y });
        }
    }
    if (!closed) out.push_back(p[(size_t)n - 1]);
    return out;
}

/* how much of a pixel the closed curves cover: 4 x 4 samples, the curves together; false - there are none */
bool coverage(const std::vector<FhCurve>& cs, const Win& w, Vf& cov) {
    const int W = w.W, H = w.H;
    std::vector<uint16_t> bits((size_t)W * H, 0);
    std::vector<double> X;
    bool any = false;
    for (const FhCurve& c : cs) {
        if (c.size() < 3) continue;
        any = true;
        const std::vector<V2> q = curve_pts(c, true, w);
        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
        for (const V2& v : q) { x0 = std::min(x0, v.x); y0 = std::min(y0, v.y); x1 = std::max(x1, v.x); y1 = std::max(y1, v.y); }
        const int X0 = std::max(0, ifloor(x0)), X1 = std::min(W - 1, ifloor(x1)), Y0 = std::max(0, ifloor(y0)), Y1 = std::min(H - 1, ifloor(y1));
        const size_t n = q.size();
        for (int y = Y0; y <= Y1; y++)
            for (int s = 0; s < 4; s++) {
                const double yy = y + (s + .5) / 4;
                X.clear();
                for (size_t i = 0, j = n - 1; i < n; j = i++)
                    if ((q[i].y > yy) != (q[j].y > yy)) X.push_back((q[j].x - q[i].x) * (yy - q[i].y) / (q[j].y - q[i].y) + q[i].x);
                if (X.empty()) continue;
                std::sort(X.begin(), X.end());
                size_t k = 0;
                for (int x = X0; x <= X1; x++)
                    for (int r = 0; r < 4; r++) {
                        const double xx = x + (r + .5) / 4;
                        while (k < X.size() && !(xx < X[k])) k++;
                        if ((X.size() - k) & 1) bits[(size_t)y * W + x] |= (uint16_t)(1u << (s * 4 + r));
                    }
            }
    }
    if (!any) return false;
    cov.assign((size_t)W * H, 0.f);
    for (size_t i = 0; i < bits.size(); i++) { int b = bits[i], n = 0; while (b) { n += b & 1; b >>= 1; } cov[i] = (float)(n / 16.0); }
    return true;
}

/* the y of a line in the middle of every column (NaN - no line there; two - the upper one) */
void line_y(const FhCurve& c, const Win& w, Vf& out) {
    const std::vector<V2> p = curve_pts(c, false, w);
    out.assign((size_t)w.W, (float)kNaN);
    for (size_t k = 0; k + 1 < p.size(); k++) {
        const double x0 = p[k].x, y0 = p[k].y, x1 = p[k + 1].x, y1 = p[k + 1].y, xa = std::min(x0, x1), xb = std::max(x0, x1);
        for (int x = std::max(0, iceil(xa - .5)); x <= std::min(w.W - 1, ifloor(xb - .5)); x++) {
            const double t = xb > xa ? (x + .5 - x0) / (x1 - x0) : 0, y = y0 + (y1 - y0) * t;
            if (!((double)out[x] <= y)) out[x] = (float)y;
        }
    }
}

template <class F> R4 rect_of(int W, int H, F test, int mx, int my) {
    R4 r; r.x0 = W; r.y0 = H;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (test((size_t)y * W + x)) { if (x < r.x0) r.x0 = x; if (x > r.x1) r.x1 = x; if (y < r.y0) r.y0 = y; if (y > r.y1) r.y1 = y; }
    if (r.x1 < 0) return R4();
    r.x0 = std::max(0, r.x0 - mx); r.y0 = std::max(0, r.y0 - my); r.x1 = std::min(W - 1, r.x1 + mx); r.y1 = std::min(H - 1, r.y1 + my);
    return r;
}
R4 join(const R4& a, const R4& b) {
    if (!a.ok()) return b;
    if (!b.ok()) return a;
    R4 r; r.x0 = std::min(a.x0, b.x0); r.y0 = std::min(a.y0, b.y0); r.x1 = std::max(a.x1, b.x1); r.y1 = std::max(a.y1, b.y1);
    return r;
}

/* filling a hole from its edges: the nearest source to begin with, then smoothing with its own weight along a row and a column */
struct Plate { std::vector<int> list; Vf c; };
void relax(const Vf& O, int W, int H, const Vb& reg, const Vb& src, Plate& p, double wx, double wy, int iters) {
    const float* o = O.data();
    float* h = p.c.data();
    for (int it = 0; it < iters; it++)
        for (int i : p.list) {
            const int x = i % W, y = i / W;
            double s0 = 0, s1 = 0, s2 = 0, n = 0;
            auto add = [&](int j, double w) {
                const float* a = reg[j] ? h : src[j] ? o : nullptr;
                if (!a) return;
                s0 += w * a[j * 3]; s1 += w * a[j * 3 + 1]; s2 += w * a[j * 3 + 2]; n += w;
            };
            if (x > 0) add(i - 1, wx);
            if (x < W - 1) add(i + 1, wx);
            if (y > 0) add(i - W, wy);
            if (y < H - 1) add(i + W, wy);
            if (n != 0) { h[i * 3] = (float)(s0 / n); h[i * 3 + 1] = (float)(s1 / n); h[i * 3 + 2] = (float)(s2 / n); }
        }
}
bool inpaint(const Vf& O, int W, int H, const Vb& reg, const Vb& src, double wx, double wy, int iters, int levels, Plate& p) {
    const int N = W * H;
    p.list.clear();
    for (int i = 0; i < N; i++) if (reg[i]) p.list.push_back(i);
    if (p.list.empty()) return false;
    p.c.assign((size_t)N * 3, 0.f);
    if (levels > 0 && W > 8 && H > 8) {            /* a large picture: first the same at half the size, then a little smoothing */
        const int w2 = (W + 1) / 2, h2 = (H + 1) / 2;
        Vf o2((size_t)w2 * h2 * 3, 0.f); Vb r2((size_t)w2 * h2, 0), s2((size_t)w2 * h2, 0);
        for (int y = 0; y < h2; y++)
            for (int x = 0; x < w2; x++) {
                double c[3] = { 0, 0, 0 }; int n = 0, any = 0;
                for (int k = 0; k < 4; k++) {
                    const int xx = std::min(W - 1, 2 * x + (k & 1)), yy = std::min(H - 1, 2 * y + (k >> 1)), j = yy * W + xx;
                    if (reg[j]) { any = 1; continue; }
                    if (!src[j]) continue;
                    for (int q = 0; q < 3; q++) c[q] += O[(size_t)j * 3 + q];
                    n++;
                }
                const size_t i2 = (size_t)y * w2 + x;
                r2[i2] = (uint8_t)any; s2[i2] = (uint8_t)(!any && n);
                if (n) for (int q = 0; q < 3; q++) o2[i2 * 3 + q] = (float)(c[q] / n);
            }
        Plate q;
        if (inpaint(o2, w2, h2, r2, s2, wx, wy, iters, levels - 1, q)) {
            for (int i : p.list) {                 /* bilinear between the filled cells */
                const double u = (i % W + .5) / 2 - .5, v = (i / W + .5) / 2 - .5;
                const int x0 = ifloor(u), y0 = ifloor(v);
                const double fx = u - x0, fy = v - y0;
                double c[3] = { 0, 0, 0 }, n = 0;
                for (int k = 0; k < 4; k++) {
                    const int xx = clampi(x0 + (k & 1), 0, w2 - 1), yy = clampi(y0 + (k >> 1), 0, h2 - 1);
                    const double wt = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy);
                    const size_t j = (size_t)yy * w2 + xx;
                    const float* a = r2[j] ? &q.c[j * 3] : s2[j] ? &o2[j * 3] : nullptr;
                    if (!a || !(wt > 0)) continue;
                    for (int e = 0; e < 3; e++) c[e] += wt * a[e];
                    n += wt;
                }
                if (n > 0) for (int e = 0; e < 3; e++) p.c[(size_t)i * 3 + e] = (float)(c[e] / n);
            }
            relax(O, W, H, reg, src, p, wx, wy, 24);
            return true;
        }
    }
    std::vector<int> own((size_t)N, -1), q;
    auto bfs = [&](bool all) {
        q.clear();
        for (int i = 0; i < N; i++) if (!reg[i] && (all || src[i])) { own[i] = i; q.push_back(i); }
        for (size_t h = 0; h < q.size(); h++) {
            const int t = q[h], x = t % W, y = t / W;
            auto go = [&](int n) { if (reg[n] && own[n] < 0) { own[n] = own[t]; q.push_back(n); } };
            if (x > 0) go(t - 1);
            if (x < W - 1) go(t + 1);
            if (y > 0) go(t - W);
            if (y < H - 1) go(t + W);
        }
    };
    bfs(false);
    for (int i : p.list) if (own[i] < 0) { bfs(true); break; }
    for (int i : p.list) if (own[i] >= 0) for (int k = 0; k < 3; k++) p.c[(size_t)i * 3 + k] = O[(size_t)own[i] * 3 + k];
    relax(O, W, H, reg, src, p, wx, wy, iters);
    return true;
}
void apply_plate(Vf& P, const Vf& O, const Plate& p, const Vf& alpha) {
    for (int i : p.list) {
        const double w = std::min(1.0, alpha[i] / 0.35);
        for (int k = 0; k < 3; k++) { const size_t j = (size_t)i * 3 + k; P[j] = (float)(O[j] + ((double)p.c[j] - O[j]) * w); }
    }
}
/* the sprite of a part: its color times its alpha - what is left of the picture without the background under the part */
void unmix(const Vf& O, const Vf& P, const Vf& a, Vf& S) {
    S.assign(O.size(), 0.f);
    for (size_t i = 0; i < a.size(); i++) if (a[i] > 0) for (int k = 0; k < 3; k++) S[i * 3 + k] = (float)(O[i * 3 + k] - (1.0 - a[i]) * P[i * 3 + k]);
}
struct Smp { double a = 0, r = 0, g = 0, b = 0; };
/* bilinear, the coordinates are those of pixel middles (x + .5) */
inline Smp sample_spr(const Vf& A, const Vf& S, int W, int H, double xf, double yf) {
    const double u = xf - .5, v = yf - .5;
    const int x0 = ifloor(u), y0 = ifloor(v);
    const double fx = u - x0, fy = v - y0;
    Smp s;
    const double wt[4] = { (1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy };
    for (int k = 0; k < 4; k++) {
        const int cx = x0 + (k & 1), cy = y0 + (k >> 1);
        if (!(wt[k] > 0) || cx < 0 || cy < 0 || cx >= W || cy >= H) continue;
        const size_t j = (size_t)cy * W + cx;
        const double sa = A[j];
        if (sa == 0) continue;
        s.a += wt[k] * sa; s.r += wt[k] * S[j * 3]; s.g += wt[k] * S[j * 3 + 1]; s.b += wt[k] * S[j * 3 + 2];
    }
    return s;
}
inline void sample_col(const Vf& C, int W, int H, double xf, double yf, double* o) {
    const double u = xf - .5, v = yf - .5;
    const int x0 = ifloor(u), y0 = ifloor(v);
    const double fx = u - x0, fy = v - y0;
    const size_t xa = (size_t)clampi(x0, 0, W - 1), xb = (size_t)clampi(x0 + 1, 0, W - 1), ya = (size_t)clampi(y0, 0, H - 1), yb = (size_t)clampi(y0 + 1, 0, H - 1);
    for (int k = 0; k < 3; k++)
        o[k] = (C[(ya * W + xa) * 3 + k] * (1 - fx) + C[(ya * W + xb) * 3 + k] * fx) * (1 - fy)
             + (C[(yb * W + xa) * 3 + k] * (1 - fx) + C[(yb * W + xb) * 3 + k] * fx) * fy;
}
/* a value of every column without the unevenness a large picture gives between neighbouring columns: the middle one of a texel
 * to each side, then their average (only the columns that have it) */
template <class T> void calm_columns(std::vector<T>& v, const std::vector<int>& top, int r) {
    if (r < 1) return;
    const int W = (int)v.size();
    std::vector<double> t((size_t)W, 0.0), q;
    for (int x = 0; x < W; x++) {
        if (top[x] < 0) continue;
        q.clear();
        for (int k = -r; k <= r; k++) { const int j = x + k; if (j >= 0 && j < W && top[j] >= 0) q.push_back((double)v[j]); }
        std::nth_element(q.begin(), q.begin() + (long)(q.size() / 2), q.end());
        t[x] = q[q.size() / 2];
    }
    for (int x = 0; x < W; x++) {
        if (top[x] < 0) continue;
        double s = 0; int n = 0;
        for (int k = -r; k <= r; k++) { const int j = x + k; if (j >= 0 && j < W && top[j] >= 0) { s += t[j]; n++; } }
        v[x] = (T)(s / n);
    }
}

/* ---------------------------------------------------------------------------------------------------------- the eyes */
struct Eyes {
    Win w;
    double ax = 0, ay = 0, asn = 0, acs = 1;
    Vf O, P, Pb, A, I, FP, FPc, FPr, browA, browS, browSpr, hairA, hairS, kSh, lt, lb;
    std::vector<int> top, bot, D;
    bool hasOpen = false, hasIris = false, hasBrow = false, hasHair = false;
    Vf irisA, irisSpr;
    double cx[2] = { 0, 0 }, cy[2] = { 0, 0 };
    bool hasC[2] = { false, false };
    R4 eyeR, browR, hairR, all;

    double ax_dist(double px, double py) const { return (w.tx(px) - ax) * acs - (w.ty(py) - ay) * asn; }
    int side(double px, double py) const { return ax_dist(px, py) < 0 ? 0 : 1; }
    double lumO(size_t i) const { return ((double)O[i * 3] + O[i * 3 + 1] + O[i * 3 + 2]) / 3; }
    double lumP(size_t i) const { return ((double)P[i * 3] + P[i * 3 + 1] + P[i * 3 + 2]) / 3; }

    bool build(const FhShape& s, int levels);
    void frame(const FhEyes& p, Vf& buf, const Vb& U) const;
    void widen(int x, int y, double yc, double lbx, double wd, const FhEyes& p, double* e) const;
    void sprite(Vf& buf, const Vb& U, const Vf& Sa, const Vf& Sp, const R4& r, const FhEyes* bend) const;
};

/* how far up a brow goes at s (0 - its inner end, 1 - its outer one), texels */
inline double brow_bend(const FhEyes& p, double s) { return 1.6 * (p.bIn * (1 - s) * (1 - 2 * s) + p.bMid * 4 * s * (1 - s) + p.bOut * s * (2 * s - 1)); }

void Eyes::sprite(Vf& buf, const Vb& U, const Vf& Sa, const Vf& Sp, const R4& r, const FhEyes* bend) const {
    if (!r.ok()) return;
    const int W = w.W, H = w.H, m = w.cols(3), n = w.rows(3);
    for (int x = std::max(0, r.x0 - m); x <= std::min(W - 1, r.x1 + m); x++) {
        const double up = bend ? brow_bend(*bend, browS[x]) * w.ky : 0;
        for (int y = std::max(0, r.y0 - n); y <= std::min(H - 1, r.y1 + n); y++) {
            const size_t i = (size_t)y * W + x;
            if (!U[i]) continue;
            const Smp s = sample_spr(Sa, Sp, W, H, x + .5, y + up + .5);
            if (s.a <= 0) continue;
            buf[i * 3] = (float)(buf[i * 3] * (1 - s.a) + s.r); buf[i * 3 + 1] = (float)(buf[i * 3 + 1] * (1 - s.a) + s.g);
            buf[i * 3 + 2] = (float)(buf[i * 3 + 2] * (1 - s.a) + s.b);
        }
    }
}

bool Eyes::build(const FhShape& s, int levels) {
    const int W = w.W, H = w.H;
    const size_t N = (size_t)W * H;
    const bool fine = w.kx > 1.01 || w.ky > 1.01;
    ax = s.ax; ay = s.ay; asn = std::sin(s.aa); acs = std::cos(s.aa);
    Vf Ao, Bc;
    hasIris = coverage(s.iris, w, I);
    hasOpen = coverage(s.open, w, Ao);
    hasBrow = coverage(s.brow, w, Bc);
    hasHair = coverage(s.hair, w, hairA);
    if (!hasIris && !hasOpen && !hasBrow) return false;
    if (hasOpen) A = Ao; else A.assign(N, 1.f);
    if (hasIris) { irisA.resize(N); for (size_t i = 0; i < N; i++) irisA[i] = (float)(I[i] * std::min(1.0, A[i] * 2.0)); }
    if (hasBrow) { browA.resize(N); for (size_t i = 0; i < N; i++) browA[i] = (float)(Bc[i] * (1.0 - (hasHair ? hairA[i] : 0.f))); }
    auto region = [&](const Vf& a) { Vb r(N, 0); for (size_t i = 0; i < N; i++) r[i] = (double)a[i] > 0.02 ? 1 : 0; return r; };
    /* Pb - without the brows and the hair (the lid takes its skin of it), P - without the irises too */
    Pb = O;
    Vb src(N, 0); Plate pl;
    if (hasBrow) {
        for (size_t i = 0; i < N; i++) src[i] = !(Bc[i] > 0) && !(hasHair && hairA[i] >= 0.5f);
        if (inpaint(O, W, H, region(browA), src, 0.35, 1, 200, levels, pl)) apply_plate(Pb, O, pl, browA);
    }
    if (hasHair) {
        std::fill(src.begin(), src.end(), (uint8_t)1);
        if (inpaint(O, W, H, region(hairA), src, 1, 1, 150, levels, pl)) apply_plate(Pb, O, pl, hairA);
    }
    P = Pb;
    if (hasIris) {
        for (size_t i = 0; i < N; i++) src[i] = A[i] >= 0.5f;
        if (inpaint(O, W, H, region(irisA), src, 1, 0.12, 300, levels, pl)) apply_plate(P, O, pl, irisA);
        unmix(O, P, irisA, irisSpr);
        /* the whole iris: what is seen - by unmixing, what the lid hides - its mirror image over the middle */
        double acc[2][3] = { { 0, 0, 0 }, { 0, 0, 0 } };
        for (size_t i = 0; i < N; i++) {
            const double a = I[i];
            if (!(a > 0)) continue;
            const double x = (double)(i % W) + .5, y = (double)(i / W) + .5;
            const int sd = side(x, y);
            acc[sd][0] += x * a; acc[sd][1] += y * a; acc[sd][2] += a;
        }
        for (int k = 0; k < 2; k++) if (acc[k][2] > 0) { cx[k] = acc[k][0] / acc[k][2]; cy[k] = acc[k][1] / acc[k][2]; hasC[k] = true; }
        Vf vis(N * 3, 0.f); Vb has(N, 0);
        double avg[2][4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
        for (size_t i = 0; i < N; i++) {
            if (!(I[i] > 0) || !(A[i] > 0)) continue;
            const double a = irisA[i];
            for (int k = 0; k < 3; k++) vis[i * 3 + k] = (float)clampd((O[i * 3 + k] - (1 - a) * P[i * 3 + k]) / a, 0, 255);
            has[i] = 1;
            if (A[i] >= 0.5f && I[i] >= 0.5f) { const int sd = side((double)(i % W) + .5, (double)(i / W) + .5); for (int k = 0; k < 3; k++) avg[sd][k] += vis[i * 3 + k]; avg[sd][3]++; }
        }
        FP.assign(N * 3, 0.f);
        const int R4r = w.rows(4);
        for (size_t i = 0; i < N; i++) {
            const double a = I[i];
            if (!(a > 0)) continue;
            if (has[i]) {
                const double wn = std::min(1.0, 2.0 * A[i]);
                for (int k = 0; k < 3; k++) FP[i * 3 + k] = (float)((O[i * 3 + k] - (1.0 - irisA[i]) * P[i * 3 + k]) / wn);
                continue;
            }
            double c[3] = { 0, 0, 0 }; bool got = false;
            const int x = (int)(i % W), y = (int)(i / W), sd = side(x + .5, y + .5);
            auto ok = [&](int yy) { const size_t j = (size_t)yy * W + x; return has[j] && A[j] >= 0.5f; };
            auto take = [&](int yy) { const size_t j = (size_t)yy * W + x; for (int k = 0; k < 3; k++) c[k] = vis[j * 3 + k]; got = true; };
            if (hasC[sd]) { const int ym = ifloor(2 * cy[sd] - (y + .5)); if (ym >= 0 && ym < H && ok(ym)) take(ym); }
            for (int dd = 1; dd <= R4r && !got; dd++) {
                if (y + dd < H && ok(y + dd)) take(y + dd);
                else if (y - dd >= 0 && ok(y - dd)) take(y - dd);
            }
            if (!got) {
                if (avg[sd][3] != 0) for (int k = 0; k < 3; k++) c[k] = avg[sd][k] / avg[sd][3];
                else for (int k = 0; k < 3; k++) c[k] = O[i * 3 + k];
            }
            for (int k = 0; k < 3; k++) FP[i * 3 + k] = (float)(c[k] * a);
        }
    }
    if (hasBrow) {                                 /* the place of a column along its brow: 0 - the end at the axis, 1 - the outer one */
        browS.assign((size_t)W, 0.5f);
        Vf dc((size_t)W, (float)kNaN);
        double dmin = 1e9, dmax = -1e9;
        for (int x = 0; x < W; x++) {
            double sy = 0, n = 0;
            for (int y = 0; y < H; y++) { const double a = browA[(size_t)y * W + x]; if (a > 0.3) { sy += (y + .5) * a; n += a; } }
            if (n != 0) { const double d = std::fabs(ax_dist(x + .5, sy / n)); dc[x] = (float)d; dmin = std::min(dmin, d); dmax = std::max(dmax, d); }
        }
        for (int x = 0; x < W; x++) if (dc[x] == dc[x]) browS[x] = (float)(dmax > dmin ? (dc[x] - dmin) / (dmax - dmin) : 0.5);
        unmix(O, P, browA, browSpr);
        browR = rect_of(W, H, [&](size_t i) { return browA[i] > 0; }, w.cols(3), w.rows(4));
    }
    if (hasHair) hairR = rect_of(W, H, [&](size_t i) { return hairA[i] > 0; }, w.cols(2), w.rows(2));
    eyeR = rect_of(W, H, [&](size_t i) { return (hasOpen && Ao[i] > 0) || (hasIris && irisA[i] > 0); }, w.cols(3), w.rows(3));
    if (hasOpen) {
        top.assign((size_t)W, -1); bot.assign((size_t)W, -1);
        for (int x = 0; x < W; x++) for (int y = 0; y < H; y++) if (Ao[(size_t)y * W + x] >= 0.5f) { if (top[x] < 0) top[x] = y; bot[x] = y; }
        Vf lash((size_t)W, (float)kNaN), ly;
        for (const FhCurve& c : s.lash) {
            if (c.size() < 2) continue;
            line_y(c, w, ly);
            for (int x = 0; x < W; x++) if (ly[x] == ly[x] && !(lash[x] <= ly[x])) lash[x] = ly[x];
        }
        /* the band of the lashes: from the line up (2 texels at most) and down (1), as long as it is darker than the skin of the lid */
        lt.assign((size_t)W, (float)kNaN); lb.assign((size_t)W, (float)kNaN);
        const int r1 = w.rows(1), r2 = w.rows(2), r3 = w.rows(3), r4 = w.rows(4);
        for (int x = 0; x < W; x++) {
            if (top[x] < 0) continue;
            if (!(lash[x] == lash[x])) { lt[x] = (float)(top[x] - r1); lb[x] = (float)top[x]; }
            else {
                const int r0 = (int)clampd(std::floor((double)lash[x]), 0, H - 1);
                double skin = 0;
                for (int r = r0 - r4; r <= r0 - r3; r++) if (r >= 0) skin = std::max(skin, lumO((size_t)r * W + x));
                const double thr = (skin != 0 ? skin : 150) * 0.8;
                int a = r0; while (a - 1 >= std::max(0, r0 - r2) && lumO((size_t)(a - 1) * W + x) < thr) a--;
                int b = r0;
                for (int k = 1; k <= r1 && r0 + k < H && lumO((size_t)(r0 + k) * W + x) < thr && Ao[(size_t)(r0 + k) * W + x] < 0.5f; k++) b = r0 + k;
                lt[x] = (float)a; lb[x] = (float)(b + 1);
            }
        }
        if (fine) { calm_columns(lt, top, w.cols(1)); calm_columns(lb, top, w.cols(1)); }
        if (eyeR.ok()) for (int x = 0; x < W; x++) if (top[x] >= 0) {
            eyeR.y0 = std::max(0, std::min(eyeR.y0, ifloor(lt[x]) - r4)); eyeR.y1 = std::min(H - 1, std::max(eyeR.y1, bot[x] + w.rows(5)));
        }
        /* the shadow of the lashes on the eye: D - the first light row of the white, kSh - how dark the rows above it are; the
         * band [lb, D) goes up with the lid when the eye opens wide, the iris under it is without that shadow */
        D.assign((size_t)W, -1); kSh.assign(N, 1.f);
        for (int x = 0; x < W; x++) {
            if (top[x] < 0) continue;
            const int s0 = std::max(iceil(lb[x]), top[x]), b = bot[x];
            double mx = 0; for (int y = s0; y <= b; y++) if (A[(size_t)y * W + x] >= 0.5f) mx = std::max(mx, lumP((size_t)y * W + x));
            int d = -1, best = -1; double bl = -1;
            for (int y = s0; y <= std::min(b, s0 + r3); y++) { const double l = lumP((size_t)y * W + x); if (l >= 0.6 * mx) { d = y; break; } if (l > bl) { bl = l; best = y; } }
            if (d < 0) d = best >= 0 ? best : s0;
            D[x] = d;
        }
        if (fine) calm_columns(D, top, w.cols(1));
        for (int x = 0; x < W; x++) {
            if (top[x] < 0) continue;
            D[x] = clampi(D[x], 0, H - 1);
            const int s0 = std::max(iceil(lb[x]), top[x]);
            const double ref = lumP((size_t)D[x] * W + x);
            if (ref > 1) for (int y = std::min(s0, top[x]); y < D[x]; y++) if (A[(size_t)y * W + x] > 0) kSh[(size_t)y * W + x] = (float)clampd(lumP((size_t)y * W + x) / ref, 0.4, 1);
        }
        if (hasIris) {
            FPc = FP; for (size_t i = 0; i < N; i++) if (kSh[i] < 1) for (int k = 0; k < 3; k++) FPc[i * 3 + k] = (float)((double)FP[i * 3 + k] / kSh[i]);
            FPr = FP;
            for (int x = 0; x < W; x++) {
                if (top[x] < 0) continue;
                int rs = -1; for (int y = D[x]; y <= bot[x]; y++) if ((double)I[(size_t)y * W + x] >= 0.3) { rs = y; break; }
                if (rs < 0) continue;
                const size_t j = (size_t)rs * W + x; const double ia = I[j];
                for (int y = 0; y < D[x]; y++) { const size_t i = (size_t)y * W + x; if (I[i] > 0) for (int k = 0; k < 3; k++) FPr[i * 3 + k] = (float)(FP[j * 3 + k] / ia * I[i]); }
            }
        }
    }
    /* the hair lies over all of it: it is unmixed from what is under it at rest */
    if (hasHair) {
        Vf under = P; const Vb one(N, 1); const FhEyes rest;
        if (hasOpen) frame(rest, under, one);
        else if (hasIris) sprite(under, one, irisA, irisSpr, eyeR, nullptr);
        if (hasBrow) sprite(under, one, browA, browSpr, browR, &rest);
        unmix(O, under, hairA, hairS);
    }
    all = join(eyeR, browR);
    if (hairR.ok()) { hairR.x0 = std::max(hairR.x0, all.x0); hairR.y0 = std::max(hairR.y0, all.y0); hairR.x1 = std::min(hairR.x1, all.x1); hairR.y1 = std::min(hairR.y1, all.y1); }          /* the hair itself never moves */
    return all.ok();
}

void Eyes::widen(int x, int y, double yc, double lbx, double wd, const FhEyes& p, double* e) const {
    const int W = w.W, H = w.H, d = D[x];
    const double ya = std::max((double)y, lbx - wd), yb = y + 1;
    const int sd = side(x + .5, yc);
    const bool cc = hasIris && hasC[sd];
    auto spr = [&](const Vf& a) { return cc ? sample_spr(I, a, W, H, cx[sd] + (x + .5 - p.dx * w.kx - cx[sd]) / p.pupil, cy[sd] + (yc - p.dy * w.ky - cy[sd]) / p.pupil) : Smp(); };
    double out[3] = { 0, 0, 0 }, sw = 0;
    auto add = [&](double f, const float* base, double win, const Smp& s, double kb) {
        double c[3] = { base[0], base[1], base[2] };
        if (cc && win > 0) { const double a = s.a * win; if (a > 0) { c[0] = c[0] * (1 - a) + s.r * win * kb; c[1] = c[1] * (1 - a) + s.g * win * kb; c[2] = c[2] * (1 - a) + s.b * win * kb; } }
        for (int k = 0; k < 3; k++) out[k] += c[k] * f;
        sw += f;
    };
    auto col = [&](size_t j) { return A[j] > 0 ? &P[j * 3] : &Pb[j * 3]; };
    const double fb = std::min(yb, d - wd) - ya;
    if (fb > 0) {
        const int r = (int)std::max(std::ceil(lbx), std::min((double)(d - 1), std::floor((ya + std::min(yb, d - wd)) / 2 + wd)));
        const size_t j = (size_t)clampi(r, 0, H - 1) * W + x;
        add(fb, col(j), std::min(1.0, 2.0 * A[j]), spr(hasIris ? FPc : FP), kSh[j]);
    }
    const double fr = std::min(yb, (double)d) - std::max(ya, d - wd);
    if (fr > 0) add(fr, &P[((size_t)d * W + x) * 3], 1, spr(hasIris ? FPr : FP), 1);
    const double fu = yb - std::max(ya, (double)d);
    if (fu > 0) { const size_t i = (size_t)y * W + x; add(fu, col(i), std::min(1.0, 2.0 * A[i]), spr(FP), 1); }
    if (sw > 0) { for (int k = 0; k < 3; k++) e[k] = out[k] / sw; return; }
    const float* c = col((size_t)y * W + x);
    for (int k = 0; k < 3; k++) e[k] = c[k];
}

/* an eye by columns: the share of the upper lid (its lashes [lt, lb) go down by su as they are, the skin above them stretches),
 * of the lower lid (goes up by sl) and of the eye between them (its white and the iris) */
void Eyes::frame(const FhEyes& p, Vf& buf, const Vb& U) const {
    const int W = w.W, H = w.H;
    const double K = 2 * w.ky, KL = 2 * w.ky, one = w.ky, blink = p.lid, dx = p.dx * w.kx, dy = p.dy * w.ky;
    for (int x = 0; x < W; x++) {
        const int tp = top[x];
        if (tp < 0) continue;
        const double be = bot[x] + 1, l0 = lt[x], l1 = lb[x];
        const double travel = std::max(0.0, be + 0.25 * one - l1);
        const double cls = clampd(blink + (1 - blink) * (0.3 * p.squint + 0.45 * p.droop), 0, 1);
        const double su = cls * travel - (1 - blink) * p.widen * w.ky;
        const double sl = (1 - blink) * p.squint * std::min(1.2 * one, 0.35 * (be - tp));
        auto col_y = [&](double ys, double f, double* o) {
            const double sy = ys - .5; const int y0 = ifloor(sy); const double fr = sy - y0;
            const float* a = &Pb[((size_t)clampi(y0, 0, H - 1) * W + x) * 3]; const float* b = &Pb[((size_t)clampi(y0 + 1, 0, H - 1) * W + x) * 3];
            for (int k = 0; k < 3; k++) o[k] += (a[k] * (1 - fr) + b[k] * fr) * f;
        };
        for (int y = std::max(0, ifloor(l0 - K - one)); y <= std::min(H - 1, (int)std::ceil(be + one + KL)); y++) {
            const size_t i = (size_t)y * W + x;
            if (!U[i]) continue;
            const double yc = y + .5;
            const double cU = clampd(l1 + su - y, 0, 1), cL = std::min(clampd(y + 1 - (be - sl), 0, 1), 1 - cU), cE = std::max(0.0, 1 - cU - cL);
            double c[3] = { 0, 0, 0 };
            if (cU > 0) {
                const double ye = std::min(yc, l1 + su - 0.01);
                col_y(ye < l0 - K ? ye : ye < l0 + su ? (l0 - K) + (ye - (l0 - K)) * K / (K + su) : ye - su, cU, c);
            }
            if (cL > 0) {
                const double ye = std::max(yc, be - sl + 0.01);
                col_y(ye < be + one - sl ? ye + sl : ye < be + one + KL ? (be + one) + (ye - (be + one - sl)) * KL / (KL + sl) : ye, cL, c);
            }
            if (cE > 0) {
                double e[3]; bool wd = false;
                const float* q;
                if (su < -0.01 && y < D[x]) { widen(x, y, yc, l1, -su, p, e); wd = true; q = nullptr; }
                else if (y >= tp && y < be) q = A[i] > 0 ? &P[i * 3] : &Pb[i * 3];
                else if (y < tp && y >= l1) q = &Pb[i * 3];
                else q = &P[((size_t)(y < tp ? tp : bot[x]) * W + x) * 3];
                if (q) { e[0] = q[0]; e[1] = q[1]; e[2] = q[2]; }
                if (hasIris && !wd) {
                    const double win = (y < tp && y < l1) ? 1 : std::min(1.0, 2.0 * A[i]);
                    const int sd = side(x + .5, yc);
                    if (win > 0 && hasC[sd]) {
                        const Smp s = sample_spr(I, FP, W, H, cx[sd] + (x + .5 - dx - cx[sd]) / p.pupil, cy[sd] + (yc - dy - cy[sd]) / p.pupil);
                        const double a = s.a * win;
                        if (a > 0) { e[0] = e[0] * (1 - a) + s.r * win; e[1] = e[1] * (1 - a) + s.g * win; e[2] = e[2] * (1 - a) + s.b * win; }
                    }
                }
                for (int k = 0; k < 3; k++) c[k] += e[k] * cE;
            }
            buf[i * 3] = (float)c[0]; buf[i * 3 + 1] = (float)c[1]; buf[i * 3 + 2] = (float)c[2];
        }
    }
}

/* --------------------------------------------------------------------------------------------------------- the mouth */
const double TEETH[3] = { 190, 178, 158 }, TEETH_L[3] = { 160, 148, 130 }, CAVITY[3] = { 44, 14, 16 }, SHADOW[3] = { 28, 9, 9 }, TONGUE[3] = { 150, 66, 64 };
const double SM_UP = 2.4, SM_DOWN = 1.8, SM_WD = 1.3, SM_PW = 2.2, SM_OVER = 1.12, SM_EXT = 0.6, SM_TU = 4.5, SM_TD = 5.5, SM_MAX = 1.5;
inline double teeth_edge(double u, double tw) { return 1 - 0.8 * smooth(0.25, 1.0, std::fabs(u) / std::max(0.05, tw)); }
inline void mix3(const double* a, const double* b, double t, double* o) { for (int k = 0; k < 3; k++) o[k] = a[k] + (b[k] - a[k]) * t; }

struct Mouth {
    Win w;
    Vf O, PM, Mc, cl, lip, mt, mb, bT, bB;
    double xl = 0, xr = 0, ylM = 0, sxc = 0, shw = 0;
    R4 rect;
    bool build(const FhShape& s, int levels);
    void inside(double yy, double gT, double gB, double u, const FhMouth& m, double rowU, double rowL, double tw, double* o) const;
    void frame(const FhMouth& m, Vf& buf) const;
};

bool Mouth::build(const FhShape& s, int levels) {
    const int W = w.W, H = w.H;
    const size_t N = (size_t)W * H;
    std::vector<const FhCurve*> lips;
    for (const FhCurve& c : s.lipline) if (c.size() >= 2) lips.push_back(&c);
    if (lips.empty() || !coverage(s.mouth, w, Mc)) return false;
    Vf lip0((size_t)W, (float)kNaN), ly;
    xl = 1e9; xr = -1e9;
    for (const FhCurve* c : lips) {
        line_y(*c, w, ly);
        for (int x = 0; x < W; x++) if (ly[x] == ly[x] && !(lip0[x] <= ly[x])) lip0[x] = ly[x];
        for (const V2& q : curve_pts(*c, false, w)) { xl = std::min(xl, q.x); xr = std::max(xr, q.x); }
    }
    int first = -1, last = -1;
    for (int x = 0; x < W; x++) if (lip0[x] == lip0[x]) { if (first < 0) first = x; last = x; }
    if (first < 0) return false;
    lip.resize((size_t)W);
    for (int x = 0; x < W; x++) lip[x] = x < first ? lip0[first] : x > last ? lip0[last] : (lip0[x] == lip0[x] ? lip0[x] : lip0[first]);
    Vb reg(N, 0), src(N, 1);
    for (size_t i = 0; i < N; i++) reg[i] = (double)Mc[i] > 0.02 ? 1 : 0;
    PM = O;
    Plate pl;
    if (inpaint(O, W, H, reg, src, 1, 1, 250, levels, pl)) apply_plate(PM, O, pl, Mc);
    unmix(O, PM, Mc, cl);
    mt.assign((size_t)W, (float)kNaN); mb.assign((size_t)W, (float)kNaN);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (Mc[(size_t)y * W + x] >= 0.5f) { if (!(mt[x] <= y)) mt[x] = (float)y; mb[x] = (float)(y + 1); }
    for (int x = 0; x < W; x++) { if (!(mt[x] == mt[x])) mt[x] = (float)(lip[x] - 2 * w.ky); if (!(mb[x] == mb[x])) mb[x] = (float)(lip[x] + 2 * w.ky); }
    const double xc0 = (xl + xr) / 2, hw0 = std::max(w.kx, (xr - xl) / 2);
    int nM = 0; ylM = 0;
    for (int x = iceil(xc0 - 0.6 * hw0 - .5); x <= ifloor(xc0 + 0.6 * hw0 - .5); x++) if (x >= 0 && x < W) { ylM += lip[x]; nM++; }
    ylM = nM ? ylM / nM : lip[(size_t)clampi((int)jround(xc0 - .5), 0, W - 1)];
    int my0 = H, my1 = -1;
    for (int x = std::max(0, ifloor(xl) - w.cols(4)); x <= std::min(W - 1, iceil(xr) + w.cols(3)); x++) { my0 = std::min(my0, ifloor(mt[x]) - w.rows(3)); my1 = std::max(my1, iceil(mb[x]) + w.rows(6)); }
    my0 = std::max(0, my0); my1 = std::min(H - 1, my1);
    /* the band of the lips by columns, smoothed: a smile bends the lips as a whole, the skin above and below stretches */
    Vf bT0((size_t)W), bB0((size_t)W);
    bT.resize((size_t)W); bB.resize((size_t)W);
    for (int x = 0; x < W; x++) { bT0[x] = (float)std::min((double)lip[x] - w.ky, (double)mt[x]); bB0[x] = (float)std::max((double)lip[x] + w.ky, (double)mb[x]); }
    const int r2 = w.cols(2);
    for (int x = 0; x < W; x++) {
        double a = 0, b = 0, n = 0;
        for (int k = -r2; k <= r2; k++) { const int j = clampi(x + k, 0, W - 1); const double wt = r2 + 1 - std::abs(k); a += bT0[j] * wt; b += bB0[j] * wt; n += wt; }
        bT[x] = (float)(a / n); bB[x] = (float)(b / n);
    }
    /* the width of the mouth as it is seen - where its outline is at the line of the lips */
    int vx0 = ifloor(xl), vx1 = iceil(xr) - 1;
    for (int y = std::max(0, ifloor(ylM) - w.rows(1)); y <= std::min(H - 1, iceil(ylM) + w.rows(1)); y++)
        for (int x = 0; x < W; x++) if ((double)Mc[(size_t)y * W + x] >= 0.3) { vx0 = std::min(vx0, x); vx1 = std::max(vx1, x); }
    sxc = (vx0 + vx1 + 1) / 2.0; shw = std::max(hw0, (vx1 + 1 - vx0) / 2.0);
    const double pvM = std::pow(SM_OVER, SM_PW), liftM = SM_MAX * std::max(SM_UP, SM_DOWN) * w.ky * pvM, tM = std::max(std::max(SM_TU, SM_TD) * w.ky, 2 * liftM);
    const double ext = SM_OVER * (shw + SM_WD * w.kx * SM_MAX) + SM_EXT * shw + w.kx;
    int by0 = my0, by1 = my1;
    for (int x = std::max(0, ifloor(sxc - ext)); x <= std::min(W - 1, iceil(sxc + ext)); x++) { by0 = std::min(by0, ifloor(bT[x] - liftM - tM)); by1 = std::max(by1, iceil(bB[x] + liftM + tM)); }
    rect.x0 = std::max(0, ifloor(sxc - ext)); rect.x1 = std::min(W - 1, iceil(sxc + ext)); rect.y0 = std::max(0, by0); rect.y1 = std::min(H - 1, by1);
    return rect.ok();
}

/* what is seen in the open mouth at the height yy of the gap [gT, gB]: the upper teeth under the raised lip, the lower ones over
 * the other lip (a row each), the shadow under the lip, the dark, the tongue at the bottom */
void Mouth::inside(double yy, double gT, double gB, double u, const FhMouth& m, double rowU, double rowL, double tw, double* o) const {
    const double gap = gB - gT, au = std::fabs(u), one = w.ky, TH = w.rows(1);
    if (m.tu > 0.5 && m.tl > 0.5 && gap < 1.8 * one && au < tw) { mix3(CAVITY, yy < (gT + gB) / 2 ? TEETH : TEETH_L, std::min(m.tu, m.tl) * teeth_edge(u, tw), o); return; }
    if (m.tu > 0 && au < tw && yy >= rowU && yy < rowU + TH) { mix3(CAVITY, TEETH, m.tu * teeth_edge(u, tw), o); return; }
    if (m.tl > 0 && rowL >= rowU + TH && au < tw - 0.08 && yy >= rowL && yy < rowL + TH) { mix3(CAVITY, TEETH_L, m.tl * teeth_edge(u, tw - 0.08), o); return; }
    if (yy < gT + 0.2 * one) { for (int k = 0; k < 3; k++) o[k] = SHADOW[k]; return; }
    const double tq = m.tq * smooth(1.2 * one, 2.2 * one, gap);
    if (tq > 0 && yy > gB - std::min(1.3 * one, 0.35 * gap)) { mix3(CAVITY, TONGUE, tq, o); return; }
    for (int k = 0; k < 3; k++) o[k] = CAVITY[k];
}

void Mouth::frame(const FhMouth& m, Vf& buf) const {
    const int W = w.W, H = w.H, TH = w.rows(1);
    const double one = w.ky, AR = w.ky / w.kx;
    const double xc = (xl + xr) / 2, hw = std::max(w.kx, (xr - xl) / 2), Wm = xr - xl;
    const double smile = m.smile, wide = clampd(m.wide + 0.35 * std::max(0.0, smile), -1, 1);
    double Up = m.lift * 0.06 * Wm * AR; const double Lo = m.jaw * 0.19 * Wm * AR;     /* the lip and the jaw go by the width of the mouth */
    const double sx = 1 + 0.12 * wide, sy = 1 + 0.35 * m.pucker - 0.15 * m.press;
    const double hwE = hw * sx * (1 - 0.5 * m.pucker), pL = 2 + 4 * m.flat, pU = 4 + 4 * m.flat;
    const double tw = clampd(0.62 + 0.15 * wide, 0.4, 0.8);
    const double rowU = jround(ylM - Up), rowL = jround(ylM + Lo) - TH;
    if (m.tu > 0.3) Up = std::max(Up, ylM - rowU);
    auto lin = [&](const Vf& a, double xf) { const int k = (int)clampd(std::floor(xf - .5), 0, W - 2); const double f = clampd(xf - .5 - k, 0, 1); return a[k] + ((double)a[k + 1] - a[k]) * f; };
    auto col = [&](const Vf& a, double xf) { return (double)a[(size_t)clampd(jround(xf - .5), 0, W - 1)]; };
    /* a smile / sadness: a smooth field of shifts around the mouth, from where a pixel takes its color */
    const double lift0 = smile * (smile >= 0 ? SM_UP : SM_DOWN) * w.ky, Wd = SM_WD * w.kx * std::max(0.0, smile), hwO = shw + Wd, EXT = SM_EXT * shw;
    const double pvEnd = std::pow(SM_OVER, SM_PW), liftMax = std::fabs(lift0) * pvEnd;
    const double TU = std::max(SM_TU * w.ky, 2 * liftMax), TD = std::max(SM_TD * w.ky, 2 * liftMax);
    auto fall = [](double t) { return t < 1 ? (1 - t * t) * (1 - t * t) : 0.0; };
    auto sgn = [](double v) { return v > 0 ? 1.0 : v < 0 ? -1.0 : 0.0; };
    auto smile_src = [&](double& px, double& py) {
        const double d = px - sxc, ad = std::fabs(d), uo = ad / hwO;
        double pv, ox;
        if (uo <= SM_OVER) { pv = std::pow(uo, SM_PW); ox = uo <= 1 ? -d / hwO * Wd : -sgn(d) * Wd; }
        else { const double f = fall((ad - SM_OVER * hwO) / EXT); pv = pvEnd * f; ox = -sgn(d) * Wd * f; }
        const double lift = lift0 * pv;
        if (lift == 0 && ox == 0) return false;
        const double bt = lin(bT, px) - lift, bb = lin(bB, px) - lift;
        const double g = py < bt ? fall((bt - py) / TU) : py > bb ? fall((py - bb) / TD) : 1;
        if (!(g > 0)) return false;
        px += ox * g; py += lift * g;
        return true;
    };
    const double ring = smooth(0.35, 0.65, m.pucker);
    /* O, U: the lips as a ring around an oval opening */
    const double oh = std::max(0.6 * one, 0.5 * (Up + Lo)) * (1 + 0.25 * m.pucker), ow = std::max(0.8 * w.kx, hw * (0.55 - 0.35 * m.pucker)) * (0.6 + 0.4 * m.jaw);
    const double yo = ylM - Up + oh; const int kc = (int)clampd(jround(xc - .5), 0, W - 1); const double rowUr = jround(yo - oh);
    const double Tu = clampd(ylM - mt[kc], one, 2.5 * one) * (1 + 0.3 * m.pucker), Tl = clampd(mb[kc] - ylM, one, 3 * one) * (1 + 0.2 * m.pucker), Ts = 0.45 * (Tu + Tl) / AR;
    auto std_at = [&](double x, double y, const double* base, double* o) {
        const double xcn = x + .5, y0s = y, xs = xc + (xcn - xc) / sx, yl = lin(lip, xs);
        const double u = (xs - xc) / hwE, au = std::fabs(u);
        const double shU = au < 1 ? 1 - std::pow(au, pU) : 0, shL = au < 1 ? 1 - std::pow(au, pL) : 0;
        const double dL = Lo * shL, dU = Up * shU + clampd(yl - ylM, 0, 0.9 * one) * smooth(0.3 * one, 1.0 * one, Up * shU + dL);
        double c[3] = { base[0], base[1], base[2] };
        const double gT = yl - dU, gB = yl + dL, ya = std::max(y0s, gT), yb = std::min(y0s + 1, gB), cov = yb - ya;
        if (cov > 0) {
            double ic[3] = { 0, 0, 0 }, q[3];
            for (int k = 0; k < 8; k++) { inside(ya + (k + .5) / 8 * cov, gT, gB, u, m, rowU, rowL, tw, q); for (int e = 0; e < 3; e++) ic[e] += q[e] / 8; }
            mix3(c, ic, cov, c);
            const double yr = jround(y0s);
            if (cov >= 0.6 && au < tw) {
                if (yr >= rowU && yr < rowU + TH && m.tu > 0.3) mix3(CAVITY, TEETH, m.tu * teeth_edge(u, tw), c);
                else if (yr >= rowL && yr < rowL + TH && rowL >= rowU + TH && m.tl > 0.3 && au < tw - 0.08) mix3(CAVITY, TEETH_L, m.tl * teeth_edge(u, tw - 0.08), c);
            }
        }
        /* which part of the pixel is the upper and the lower lip - by the line of the lips in the picture */
        const double tU0 = yl + (y0s + dU - yl) / sy, tU1 = yl + (y0s + 1 + dU - yl) / sy, fU = clampd((yl - tU0) / (tU1 - tU0), 0, 1);
        const double tL0 = yl + (y0s - dL - yl) / sy, tL1 = yl + (y0s + 1 - dL - yl) / sy, fL = clampd((tL1 - yl) / (tL1 - tL0), 0, 1);
        const Smp sU = fU > 0 ? sample_spr(Mc, cl, W, H, xs, (tU0 + tU1) / 2) : Smp(), sL = fL > 0 ? sample_spr(Mc, cl, W, H, xs, (tL0 + tL1) / 2) : Smp();
        double aU = sU.a * fU, aL = sL.a * fL, kL = fL;
        if (aU + aL > 1) { const double n = std::max(0.0, 1 - aU); kL = aL > 0 ? fL * n / aL : 0; aL = n; }
        const double f = std::max(0.0, 1 - aU - aL);
        o[0] = c[0] * f + sU.r * fU + sL.r * kL; o[1] = c[1] * f + sU.g * fU + sL.g * kL; o[2] = c[2] * f + sU.b * fU + sL.b * kL;
    };
    auto ring_at = [&](double x, double y, const double* base, double* o) {
        static const double SS[4][2] = { { .25, .25 }, { .75, .25 }, { .25, .75 }, { .75, .75 } };
        o[0] = o[1] = o[2] = 0;
        for (const auto& ss : SS) {
            const double dx = x + ss[0] - xc, dy = y + ss[1] - yo;
            double c[3];
            if ((dx / ow) * (dx / ow) + (dy / oh) * (dy / oh) <= 1) {
                const double q = std::sqrt(std::max(0.0, 1 - (dx / ow) * (dx / ow)));
                inside(yo + dy, yo - oh * q, yo + oh * q, dx / ow, m, rowUr, 1e9, 0.75, c);
            } else {
                const double lw = ow + Ts, lh = oh + (dy < 0 ? Tu : Tl);
                if ((dx / lw) * (dx / lw) + (dy / lh) * (dy / lh) > 1) { c[0] = base[0]; c[1] = base[1]; c[2] = base[2]; }
                else {
                    double lo = 0, hi = 1;         /* on which ring between the opening (0) and the edge of the lips (1) */
                    for (int k = 0; k < 12; k++) { const double t = (lo + hi) / 2, a = ow + t * (lw - ow), b = oh + t * (lh - oh); if ((dx / a) * (dx / a) + (dy / b) * (dy / b) > 1) lo = t; else hi = t; }
                    const double t = (lo + hi) / 2, a = ow + t * (lw - ow);
                    const double xsrc = xc + clampd(dx / a, -1, 1) * hw * 0.8, yl = lin(lip, xsrc);
                    const double ysrc = dy < 0 ? yl - t * std::max(0.5 * one, yl - col(mt, xsrc)) : yl + t * std::max(0.5 * one, col(mb, xsrc) - yl);
                    const Smp s = sample_spr(Mc, cl, W, H, xsrc, ysrc);
                    if (s.a > 0) { c[0] = base[0] * (1 - s.a) + s.r; c[1] = base[1] * (1 - s.a) + s.g; c[2] = base[2] * (1 - s.a) + s.b; }
                    else { c[0] = base[0]; c[1] = base[1]; c[2] = base[2]; }
                }
            }
            for (int k = 0; k < 3; k++) o[k] += c[k] / 4;
        }
    };
    for (int y = rect.y0; y <= rect.y1; y++)
        for (int x = rect.x0; x <= rect.x1; x++) {
            const size_t i = (size_t)y * W + x;
            double xq = x + .5, yq = y + .5; bool moved = false;
            if (smile != 0) moved = smile_src(xq, yq);
            /* the skin; the chin goes down with the jaw, less and less towards its bottom */
            const double uc = std::fabs((xq - xc) / hwE), dLc = Lo * (uc < 1 ? 1 - std::pow(uc, pL) : 0), ylx = lin(lip, xq);
            double base[3], c[3];
            if (yq > ylx && dLc > 0) { const double botF = col(mb, xq) + 4 * one, k = clampd((botF - yq) / std::max(0.5 * one, botF - ylx), 0, 1); sample_col(PM, W, H, xq, yq - dLc * k, base); }
            else if (moved) sample_col(PM, W, H, xq, yq, base);
            else for (int k = 0; k < 3; k++) base[k] = PM[i * 3 + k];
            const double xa = xq - .5, ya = yq - .5;
            if (ring <= 0) std_at(xa, ya, base, c);
            else if (ring >= 1) ring_at(xa, ya, base, c);
            else { double a[3], b[3]; std_at(xa, ya, base, a); ring_at(xa, ya, base, b); mix3(a, b, ring, c); }
            if (std::fabs(c[0] - O[i * 3]) <= 1.5 && std::fabs(c[1] - O[i * 3 + 1]) <= 1.5 && std::fabs(c[2] - O[i * 3 + 2]) <= 1.5) continue;
            for (int k = 0; k < 3; k++) buf[i * 3 + k] = (float)c[k];
        }
}

/* ===================================================================================== a picture larger than the game's texture
 * The same motions by the same numbers, but the face is taken apart into layers that know nothing of texels: the lid with its lashes,
 * the white of the eye without the shadow of the lid, the whole iris, the shadow itself; the lips and the skin around them. A part is
 * cut out with a soft edge half a texel outside of its curve: the curves are drawn over texels, and the edge in a large picture is
 * never exactly there; where an iris ends the picture says. At rest the layers together give the picture itself. */

/* the average over so many texels around every pixel */
void soften(Vf& a, const Win& w, double texels) {
    const double kx = w.kx * texels, ky = w.ky * texels;
    const int W = w.W, H = w.H;
    auto pass = [](const float* in, float* out, int n, int step, double k) {
        const int r = (int)std::floor((k - 1) / 2 + 1e-9); const double e = (k - 1) / 2 - r;       /* r whole pixels to each side and a part of the next one */
        double s = 0;
        for (int j = -r; j <= r; j++) if (j >= 0 && j < n) s += in[(size_t)j * step];
        for (int i = 0; i < n; i++) {
            const double l = i - r - 1 >= 0 ? in[(size_t)(i - r - 1) * step] : 0, h = i + r + 1 < n ? in[(size_t)(i + r + 1) * step] : 0;
            out[(size_t)i * step] = (float)std::max(0.0, std::min(1.0, (s + e * (l + h)) / k));
            s += h; if (i - r >= 0) s -= in[(size_t)(i - r) * step];
        }
    };
    Vf t(a.size());
    if (kx > 1.01) { for (int y = 0; y < H; y++) pass(&a[(size_t)y * W], &t[(size_t)y * W], W, 1, kx); a.swap(t); }
    if (ky > 1.01) { for (int x = 0; x < W; x++) pass(&a[x], &t[x], H, W, ky); a.swap(t); }
}
/* the alpha of a part that moves: whole up to half a texel outside of its curve, nothing a texel and a quarter away */
void part_alpha(Vf& a, const Win& w) { soften(a, w, 2.5); for (float& v : a) v = (float)smooth(0, 0.3, v); }

/* the upper and the lower edge of a closed curve in the middle of every column (NaN - it is not there), its ends */
bool span_y(const FhCurve& c, const Win& w, Vf& top, Vf& bot, double& x0, double& x1) {
    top.assign((size_t)w.W, (float)kNaN); bot = top; x0 = 1e9; x1 = -1e9;
    if (c.size() < 3) return false;
    const std::vector<V2> q = curve_pts(c, true, w);
    for (size_t i = 0, j = q.size() - 1; i < q.size(); j = i++) {
        const V2 a = q[j], b = q[i];
        x0 = std::min(x0, b.x); x1 = std::max(x1, b.x);
        const double xa = std::min(a.x, b.x), xb = std::max(a.x, b.x);
        if (!(xb > xa)) continue;
        for (int x = std::max(0, iceil(xa - .5)); x <= std::min(w.W - 1, ifloor(xb - .5)); x++) {
            const double y = a.y + (b.y - a.y) * (x + .5 - a.x) / (b.x - a.x);
            if (!((double)top[x] <= y)) top[x] = (float)y;
            if (!((double)bot[x] >= y)) bot[x] = (float)y;
        }
    }
    return true;
}
/* a value of every column of [a, b] without the unevenness between neighbours: the middle one of r columns to each side, then the average */
void calm(std::vector<double>& v, int a, int b, int r) {
    if (r < 1 || b <= a) return;
    std::vector<double> t(v.begin() + a, v.begin() + b + 1), u(t.size()), q;
    const int n = (int)t.size();
    for (int i = 0; i < n; i++) {
        q.assign(t.begin() + std::max(0, i - r), t.begin() + std::min(n, i + r + 1));
        std::nth_element(q.begin(), q.begin() + (long)(q.size() / 2), q.end()); u[i] = q[q.size() / 2];
    }
    for (int i = 0; i < n; i++) { double s = 0; int k = 0; for (int j = std::max(0, i - r); j <= std::min(n - 1, i + r); j++) { s += u[j]; k++; } v[(size_t)a + i] = s / k; }
}
inline double lum3(const float* c) { return ((double)c[0] + c[1] + c[2]) / 3; }
/* a column at the height y (the middle of a row is y + .5) */
struct RowMix { size_t a, b; double f; };
inline RowMix row_at(int W, int H, int x, double y) { const double v = y - .5; const int k = ifloor(v); return { (size_t)clampi(k, 0, H - 1) * W + x, (size_t)clampi(k + 1, 0, H - 1) * W + x, v - k }; }
inline double get1(const Vf& S, const RowMix& r) { return S[r.a] * (1 - r.f) + S[r.b] * r.f; }
inline void get3(const Vf& S, const RowMix& r, double* o) { const float *a = &S[r.a * 3], *b = &S[r.b * 3]; for (int k = 0; k < 3; k++) o[k] = a[k] * (1 - r.f) + b[k] * r.f; }

struct EyesHd {
    struct Slit { int a = 0, b = -1, side = 0; double x0 = 0, x1 = 0; std::vector<float> s; };      /* its columns and ends; the shadow under the lid by eighths of a texel */
    Win w;
    double ax = 0, ay = 0, asn = 0, acs = 1;
    bool hasOpen = false, hasIris = false, hasBrow = false, hasHair = false;
    Vf O, Pb, P;                                   /* the picture; without the hair and the brows; without the irises too */
    Vf I, Fx, Fc;                                  /* the irises: alpha; color x alpha without the shadow - as in the picture; whole, with what the lids hide */
    Vf Wx, W0;                                     /* the white without the shadow: as in the picture; clean and going on under the upper lid */
    Vf C1, C2, La, Ls, lashRGB;                    /* the closed lid with the fold above the eye and without it; the lashes */
    Vf browS, browM, hairA, hairS;                  /* the place of a column along its brow; the brow: the picture as a share of the skin under it; the hair */
    std::vector<int> h0, h1;                       /* by columns: the rows of the brow with its soft edge */
    std::vector<double> tp, be, l0, l1, cor, endF; /* by columns: the slit; the band of the lashes; how freely the lid goes up (0 at the corners); the ends of the lashes */
    std::vector<Slit> slits;
    double cx[2] = { 0, 0 }, cy[2] = { 0, 0 }, area[2] = { 0, 0 };             /* the irises: the middles (pixels), the areas (texels) */
    bool hasC[2] = { false, false };
    R4 eyeR, browR, hairR, all;

    int side(double px, double py) const { return (w.tx(px) - ax) * acs - (w.ty(py) - ay) * asn < 0 ? 0 : 1; }
    double shade(const Slit& s, double t) const {
        const double u = t / w.ky * 8; const int n = (int)s.s.size();
        if (n == 0 || u >= n - 1) return 1;
        if (u <= 0) return s.s[0];
        const int k = (int)u; return s.s[k] + ((double)s.s[k + 1] - s.s[k]) * (u - k);
    }
    bool build(const FhShape& s, int levels);
    void brows(const FhShape& s, int levels);
    void brow(const FhEyes& p, Vf& buf, const Vb& U) const;
    void columns(const FhShape& s);
    void back(const Vf& A, double full, int levels);
    bool edge(const Slit& s, const Vf& cov);
    void white(const Vf& cov, int levels);
    void iris();
    void lids(int levels);
    void frame(const FhEyes& p, Vf& buf, const Vb& U) const;
    void hair(Vf& buf, const Vb& U) const;
};

/* THE BROWS, as on the game's own texture: a brow is a layer of its own and moves as a whole, the skin stays where it is. In a large picture a brow is
 * softer than its outline and never exactly in it, so where it ends the picture says: outwards from the outline up to the light skin next to it,
 * and no further - there is the fold of the lid already. The skin under it is filled from around it and meets it without a seam; the layer is the
 * picture as a share of that skin: about 1 at its edge, so no trace of a cut is seen, and a brow that comes into a shadow is in the shadow */
const double kBrowReach = 2.2, kBrowLift = 8;      /* texels past the outline at most; what is added to both colors of a share, for skins next to black */
void EyesHd::brows(const FhShape& s, int levels) {
    const int W = w.W, H = w.H; const size_t N = (size_t)W * H;
    browS.assign((size_t)W, 0.5f); h0.assign((size_t)W, H); h1.assign((size_t)W, -1);
    /* past its outline a brow does not come into the lashes */
    std::vector<double> lim((size_t)W, H); Vf a, z; double x0, x1;
    for (const std::vector<FhCurve>* q : { &s.lash, &s.open }) for (const FhCurve& c : *q) {
        if (c.size() < 2) continue;
        if (q == &s.lash) line_y(c, w, a); else if (!span_y(c, w, a, z, x0, x1)) continue;
        int l = 0, r = W - 1; while (l < W && !(a[l] == a[l])) l++; while (r >= l && !(a[r] == a[r])) r--;
        if (l <= r) for (int x = 0; x < W; x++) { const int k = clampi(x, l, r); if (a[k] == a[k]) lim[x] = std::min(lim[x], a[k] - 1.2 * w.ky + 1.5 * std::abs(x - k) / w.kx * w.ky); }
    }
    Vf lum(N); for (size_t i = 0; i < N; i++) lum[i] = (float)(lum3(&Pb[i * 3]) / 255);
    soften(lum, w, 0.6);
    struct End { int from, to; };                  /* the columns of a brow from past its outer end to its middle */
    std::vector<End> ends; std::vector<int> off((size_t)W, W); Vb reg(N, 0), src(N, 1); bool light = false;
    for (const FhCurve& c : s.brow) {
        if (!span_y(c, w, a, z, x0, x1)) continue;
        int l = std::max(0, iceil(x0 - .5)), r = std::min(W - 1, ifloor(x1 - .5));
        while (l <= r && !(a[l] == a[l])) l++;
        while (r >= l && !(a[r] == a[r])) r--;
        if (r - l < 2) continue;
        std::vector<double> d((size_t)W), tp((size_t)W), bt((size_t)W), up((size_t)W), dn((size_t)W); double d0 = 1e9, d1 = -1e9, in = 0, out = 0;
        auto at = [&](int x, double y) { return (double)lum[(size_t)clampi(ifloor(y), 0, H - 1) * W + x]; };
        for (int x = l; x <= r; x++) {             /* along the brow: 0 - the end at the axis, 1 - the outer one */
            tp[x] = a[x] == a[x] ? a[x] : tp[x - 1]; bt[x] = z[x] == z[x] ? z[x] : bt[x - 1];
            d[x] = std::fabs((w.tx(x + .5) - ax) * acs - (w.ty((tp[x] + bt[x]) / 2) - ay) * asn); d0 = std::min(d0, d[x]); d1 = std::max(d1, d[x]);
            in += at(x, (tp[x] + bt[x]) / 2); out += (at(x, tp[x] - 2 * w.ky) + at(x, std::min(bt[x] + 1.5 * w.ky, std::max(bt[x], lim[x])))) / 2;
        }
        const double sign = in <= out ? 1 : -1; light = light || sign < 0;          /* a brow is darker than the skin, in some picture - lighter */
        for (int x = l; x <= r; x++) for (int k = 0; k < 2; k++) {
            const double e = k ? bt[x] : tp[x], step = k ? 1 : -1, end = k ? std::max(bt[x], std::min(bt[x] + kBrowReach * w.ky, lim[x])) : std::max(0.5, tp[x] - kBrowReach * w.ky);
            double core = 1e9; for (double y = tp[x] + .5; y < bt[x]; y += 1) core = std::min(core, sign * at(x, y));
            double top = sign * at(x, e); if (core > top) core = top;
            for (double y = e; step * (end - y) >= 0; y += step) { const double v = sign * at(x, y); if (v > top) top = v; else if (top - v > std::max(0.012, 0.15 * (top - core))) break; }
            double y = e; while (step * (end - y) > 0 && sign * at(x, y) < core + 0.92 * (top - core)) y += step;
            (k ? dn : up)[x] = std::min(std::fabs(y - e) + 0.6 * w.ky, std::max(0.3 * w.ky, std::fabs(end - e)));
        }
        calm(up, l, r, w.cols(1)); calm(dn, l, r, w.cols(1));
        const int past = w.cols(1.6); ends.push_back(d[r] > d[l] ? End{ std::min(W - 1, r + past), (l + r) / 2 } : End{ std::max(0, l - past), (l + r) / 2 });
        for (int x = 0; x < W; x++) {              /* past an end - as at that end, less and less; between the brows - of the nearer one */
            const int k = clampi(x, l, r), o = std::abs(x - k); const double q = o / (1.6 * w.kx);
            if (o < off[x]) { off[x] = o; browS[x] = (float)(d1 > d0 ? (d[k] - d0) / (d1 - d0) : 0.5); }
            if (q >= 1) continue;
            const double f = std::sqrt(1 - q * q), m = (tp[k] + bt[k]) / 2, y0 = m - (m - tp[k] + up[k]) * f, y1 = m + (bt[k] - m + dn[k]) * f;
            for (int y = std::max(0, iceil(y0 - .5)); y <= std::min(H - 1, ifloor(y1 - .5)); y++) reg[(size_t)y * W + x] = 1;
        }
    }
    for (size_t i = 0; i < N; i++) src[i] = !reg[i];
    Plate pl;
    if (!inpaint(Pb, W, H, reg, src, 1, 1, 200, levels, pl)) { hasBrow = false; return; }
    browM.assign(N * 3, 1.f);
    /* a light lock over the outer end of a brow, when no outline tells of the hair: it stays, the brow comes out from under it */
    auto share = [&](size_t i) { const double q = (lum3(&Pb[i * 3]) + kBrowLift) / (lum3(&pl.c[i * 3]) + kBrowLift); return light ? 1 / q : q; };
    std::vector<int> all_((size_t)W, 0), lit((size_t)W, 0); std::vector<double> take_((size_t)W, 1.0);
    for (int i : pl.list) { all_[i % W]++; if (share((size_t)i) > 1.2) lit[i % W]++; }
    if (!hasHair) for (const End& e : ends) {
        const int step = e.to > e.from ? 1 : -1; int last = -1, seen = e.from;
        for (int x = e.from; x != e.to && std::abs(x - seen) <= 2 * w.kx; x += step) if (all_[x] && lit[x] > 0.12 * all_[x]) last = seen = x;
        if (last >= 0) for (int x = e.from; x != e.to + step; x += step) take_[x] = smooth(0, 1.5, (x - last) * step / w.kx);
    }
    for (int i : pl.list) {                        /* the light rim of a brow goes with it; at its outer end, next to the hair, its light only: the color there is that of the skin */
        const int x = i % W, y = i / W; h0[x] = std::min(h0[x], y); h1[x] = std::max(h1[x], y);
        const double q = share((size_t)i), f = (1 - smooth(1.15, 1.45, q)) * take_[x], g = smooth(1, 1.06, q) * smooth(0.7, 0.9, browS[x]); double m[3], c = 1e9;
        for (int k = 0; k < 3; k++) { m[k] = (Pb[(size_t)i * 3 + k] + kBrowLift) / (pl.c[(size_t)i * 3 + k] + kBrowLift); c = std::min(c, light ? 1 / m[k] : m[k]); }
        c = std::max(1.0, c); if (light) c = 1 / c;
        for (int k = 0; k < 3; k++) {
            const size_t j = (size_t)i * 3 + k; const double v = 1 + (m[k] + (c - m[k]) * g - 1) * f;
            browM[j] = (float)v; Pb[j] = (float)((Pb[j] + kBrowLift) / v - kBrowLift);
        }
    }
    browR = rect_of(W, H, [&](size_t i) { return reg[i] != 0; }, 0, w.rows(4.5));
}

/* the brows of a frame over the skin and the lids: every column goes up as much as on the game's own texture */
void EyesHd::brow(const FhEyes& p, Vf& buf, const Vb& U) const {
    const int W = w.W, H = w.H;
    for (int x = browR.x0; x <= browR.x1; x++) {
        const double up = brow_bend(p, browS[x]) * w.ky;
        for (int y = std::max(browR.y0, ifloor(h0[x] - 1 - up)); y <= std::min(browR.y1, iceil(h1[x] + 1 - up)); y++) {
            const size_t i = (size_t)y * W + x;
            if (!U[i]) continue;
            double m[3]; get3(browM, row_at(W, H, x, y + .5 + up), m);
            for (int k = 0; k < 3; k++) buf[i * 3 + k] = (float)((buf[i * 3 + k] + kBrowLift) * m[k] - kBrowLift);
        }
    }
}

void EyesHd::columns(const FhShape& s) {
    const int W = w.W, H = w.H; const double one = w.ky;
    for (auto* v : { &tp, &be, &l0, &l1, &cor, &endF }) v->assign((size_t)W, 0.0);
    std::vector<float> lash((size_t)W, (float)kNaN); Vf ly, a, b;
    for (const FhCurve& c : s.lash) {
        if (c.size() < 2) continue;
        line_y(c, w, ly);
        for (int x = 0; x < W; x++) if (ly[x] == ly[x] && !(lash[x] <= ly[x])) lash[x] = ly[x];
    }
    std::vector<double> up((size_t)W, 0.0), dn((size_t)W, 0.0), ln((size_t)W, 0.0);
    for (const FhCurve& c : s.open) {
        Slit t;
        if (!span_y(c, w, a, b, t.x0, t.x1)) continue;
        t.a = std::max(0, iceil(t.x0 - .5)); t.b = std::min(W - 1, ifloor(t.x1 - .5));
        while (t.a <= t.b && !(a[t.a] == a[t.a])) t.a++;
        while (t.b >= t.a && !(a[t.b] == a[t.b])) t.b--;
        if (t.b - t.a < 3) continue;
        for (int x = t.a; x <= t.b; x++) {
            tp[x] = a[x] == a[x] ? a[x] : tp[x - 1]; be[x] = b[x] == b[x] ? b[x] : be[x - 1];
            ln[x] = lash[x] == lash[x] ? (double)lash[x] : tp[x];
            /* the band of the lashes: the dark rows around the line - 2 texels up, a texel down but not into the eye */
            double skin = 0;
            for (int y = ifloor(ln[x] - 4 * one); y <= ifloor(ln[x] - 1.6 * one); y++) if (y >= 0 && y < H) skin = std::max(skin, lum3(&Pb[((size_t)y * W + x) * 3]));
            const double thr = (skin != 0 ? skin : 150) * 0.8;
            auto dark = [&](int y) { return y >= 0 && y < H && lum3(&Pb[((size_t)y * W + x) * 3]) < thr; };
            int r0 = clampi(ifloor(ln[x]), 0, H - 1); double best = 1e9;
            for (int y = std::max(0, ifloor(ln[x] - one)); y <= std::min(H - 1, ifloor(ln[x] + 0.4 * one)); y++) { const double l = lum3(&Pb[((size_t)y * W + x) * 3]); if (l < best) { best = l; r0 = y; } }
            int y0 = r0; while (y0 - 1 >= ln[x] - 2.2 * one && dark(y0 - 1)) y0--;
            int y1 = r0; while (y1 + 1 <= ln[x] + one && y1 + 1.5 < tp[x] && dark(y1 + 1)) y1++;
            up[x] = std::max(0.5 * one, ln[x] - y0); dn[x] = std::max(0.0, y1 + 1 - ln[x]);
        }
        calm(up, t.a, t.b, w.cols(3)); calm(dn, t.a, t.b, w.cols(3)); calm(ln, t.a, t.b, w.cols(0.5));
        for (int x = t.a; x <= t.b; x++) {
            l0[x] = ln[x] - up[x]; l1[x] = ln[x] + dn[x];
            const double u = 2 * (x + .5 - t.x0) / (t.x1 - t.x0) - 1;
            cor[x] = 1 - u * u * u * u; endF[x] = clampd(std::min(x + .5 - t.x0, t.x1 - x - .5) / w.kx, 0, 1);
        }
        t.side = side((t.x0 + t.x1) / 2, (tp[(size_t)(t.a + t.b) / 2] + be[(size_t)(t.a + t.b) / 2]) / 2);
        slits.push_back(t);
    }
}

/* P: the white under A (the irises) - from the white at the same height between the lids; what the picture differs by from that right outside of A
 * goes on inside and fades, so the white meets the picture all around. full - the alpha from which on nothing of the picture is left */
void EyesHd::back(const Vf& A, double full, int levels) {
    const int W = w.W, H = w.H;
    P = Pb;
    for (const Slit& t : slits) {
        const int nx = t.b - t.a + 1; double hm = 0;
        for (int x = t.a; x <= t.b; x++) hm = std::max(hm, be[x] - l1[x]);
        const int nv = std::max(4, (int)std::lround(hm));
        Vf G((size_t)nx * nv * 3); Vb reg((size_t)nx * nv, 0), src((size_t)nx * nv, 1); std::vector<double> ch, dv;
        for (int j = 0; j < nv; j++) for (int i = 0; i < nx; i++) {
            const int x = t.a + i; const RowMix r = row_at(W, H, x, l1[x] + (j + .5) / nv * std::max(0.0, be[x] - l1[x]));
            double c[3]; get3(Pb, r, c); const size_t g = (size_t)j * nx + i;
            for (int k = 0; k < 3; k++) G[g * 3 + k] = (float)c[k];
            if (get1(A, r) > 0.02) { reg[g] = 1; src[g] = 0; } else ch.push_back(c[0] - c[2]);
        }
        if (ch.empty()) continue;
        /* a corner of the eye, a drop of blood: what is much redder than the white does not spread under the iris */
        std::nth_element(ch.begin(), ch.begin() + (long)(ch.size() / 2), ch.end()); const double med = ch[ch.size() / 2];
        for (double v : ch) dv.push_back(std::fabs(v - med));
        std::nth_element(dv.begin(), dv.begin() + (long)(dv.size() / 2), dv.end()); const double lim = std::max(24.0, 3 * dv[dv.size() / 2]);
        for (size_t g = 0; g < src.size(); g++) if (src[g] && (double)G[g * 3] - G[g * 3 + 2] - med > lim) src[g] = 0;
        Vb more = reg, far = src, rim(src.size(), 0); Vf D(G.size(), 0.f); Plate pl, e; bool any = false;
        for (int j = 0; j < nv; j++) for (int i = 0; i < nx; i++) if (reg[(size_t)j * nx + i]) for (int n = 0; n < 9; n++) {
            const int a = i + n % 3 - 1, b = j + n / 3 - 1;
            if (a >= 0 && b >= 0 && a < nx && b < nv) { const size_t g = (size_t)b * nx + a; more[g] = 1; far[g] = 0; }
        }
        if (!inpaint(G, nx, nv, more, far, 1, 0.12, 300, levels, pl)) continue;
        for (size_t g = 0; g < rim.size(); g++) if (more[g] && !reg[g] && src[g]) { rim[g] = 1; any = true; for (int k = 0; k < 3; k++) D[g * 3 + k] = G[g * 3 + k] - pl.c[g * 3 + k]; }
        any = any && inpaint(D, nx, nv, reg, rim, 1, 1, 200, levels, e);
        for (size_t g = 0; g < reg.size(); g++) if (reg[g]) for (int k = 0; k < 3; k++) G[g * 3 + k] = (float)clampd(pl.c[g * 3 + k] + (any ? (double)e.c[g * 3 + k] : 0.0), 0, 255);
        for (int x = t.a; x <= t.b; x++) for (int y = std::max(0, ifloor(l1[x])); y < std::min((double)H, be[x]); y++) {
            const size_t i = (size_t)y * W + x; const double m = std::min(1.0, A[i] / full);
            if (!(m > 0)) continue;
            double c[3]; get3(G, row_at(nx, nv, x - t.a, clampd((y + .5 - l1[x]) / std::max(1e-3, be[x] - l1[x]), 0, 1) * nv), c);
            for (int k = 0; k < 3; k++) P[i * 3 + k] = (float)(Pb[i * 3 + k] + (c[k] - Pb[i * 3 + k]) * m);
        }
    }
}

/* the edge of an iris. The contour only says where to look for it: in the picture of a mod the iris is often smaller, and a ring of the white would go
 * with it. Along each ray from the middle the edge is the last place that is rather of the color of the iris than of the white (P); all
 * that is inside is the iris, with its lights. What the lids hide is the rest of the circle those places lie on; its middle is the middle of the iris.
 * false - it cannot be told from the white: it stays as drawn */
bool EyesHd::edge(const Slit& s, const Vf& cov) {
    const int W = w.W, H = w.H, K = 120, sd = s.side; const size_t N = (size_t)W * H; const double one = w.ky;
    if (!hasC[sd]) return false;
    const double x0 = cx[sd], y0 = cy[sd];
    auto seen = [&](int x, int y) { return x >= s.a && x <= s.b ? std::min((y + .5 - l1[x]) / one - 0.4, (be[x] - y - .5) / one - 0.25) : -1.0; };          /* how far from the lids, texels; not above 0 - at their edge */
    /* the iris against that white: how much darker it is (or lighter), and how far its hue is from the white's - by the strongest two fifths of its pixels */
    struct Dif { double l, c[3]; };
    auto dif = [&](size_t i) { Dif d; for (int k = 0; k < 3; k++) d.c[k] = (double)Pb[i * 3 + k] - P[i * 3 + k]; d.l = (d.c[0] + d.c[1] + d.c[2]) / 3; for (double& v : d.c) v -= d.l; return d; };
    std::vector<double> ql, qh; std::vector<size_t> in; double way = 0, hue[3] = { 0, 0, 0 }, far = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const size_t i = (size_t)y * W + x;
        if (!(cov[i] > 0.5f) || side(x + .5, y + .5) != sd) continue;
        far = std::max(far, std::hypot((x + .5 - x0) / w.kx, (y + .5 - y0) / w.ky));
        if (seen(x, y) > 0) { const Dif d = dif(i); way += d.l; for (int k = 0; k < 3; k++) hue[k] += d.c[k]; in.push_back(i); }
    }
    if (in.size() < 8) return false;
    const double sgn = way < 0 ? -1 : 1, hn = std::sqrt(hue[0] * hue[0] + hue[1] * hue[1] + hue[2] * hue[2]);
    for (double& v : hue) v /= std::max(1e-6, hn);
    for (size_t i : in) { const Dif d = dif(i); ql.push_back(sgn * d.l); qh.push_back(d.c[0] * hue[0] + d.c[1] * hue[1] + d.c[2] * hue[2]); }
    auto top = [](std::vector<double>& v) { std::sort(v.begin(), v.end(), std::greater<double>()); const size_t m = std::max<size_t>(1, v.size() * 2 / 5); double s = 0; for (size_t j = 0; j < m; j++) s += v[j]; return s / (double)m; };
    const double cl = top(ql), ch = top(qh);
    if (cl < 8 && ch < 16) return false;
    Vf T(N, 0.f), n(N, 0.f);                       /* the share of the iris in what is seen */
    for (int x = s.a; x <= s.b; x++) for (int y = std::max(0, ifloor(l1[x])); y < std::min((double)H, be[x]); y++) {
        if (!(seen(x, y) > -0.2)) continue;
        const size_t i = (size_t)y * W + x; const Dif d = dif(i); const double l = sgn * d.l / std::max(8.0, cl);
        /* the hue says it too - but a pixel lighter than the white is the white itself */
        T[i] = (float)clampd(std::max(l, ch < 16 ? 0 : (d.c[0] * hue[0] + d.c[1] * hue[1] + d.c[2] * hue[2]) / ch * smooth(-0.25, -0.05, l)), 0, 1); n[i] = 1;
    }
    soften(T, w, 0.5); soften(n, w, 0.5);
    for (size_t i = 0; i < N; i++) if (n[i] > 0) T[i] = std::min(1.f, T[i] / n[i]);
    /* the radius of the contour and the part of it the iris takes, by angles */
    std::vector<double> Rc((size_t)K, 0.0), f((size_t)K, -1.0), g; int known = 0;
    for (int a = 0; a < K; a++) {
        const double c = std::cos(6.283185307 * a / K), sn = std::sin(6.283185307 * a / K);
        auto at = [&](double r) { const int X = ifloor(x0 + r * c * w.kx), Y = ifloor(y0 + r * sn * w.ky); return X < 0 || Y < 0 || X >= W || Y >= H ? -1 : Y * W + X; };
        for (double r = far + 0.5; r > 0.2; r -= 0.1) { const int i = at(r); if (i >= 0 && cov[(size_t)i] >= 0.5f) { Rc[a] = r; break; } }
        if (!(Rc[a] > 0)) { Rc[a] = 0.2; continue; }
        int white = 0;
        for (double r = Rc[a] + 1.2; r > 0.35 * Rc[a]; r -= 0.1) {
            const int i = at(r);
            if (i < 0 || !(seen(i % W, i / W) > 0)) { if (white) break; continue; }
            if (T[(size_t)i] < 0.5f) { white++; continue; }
            const int i2 = at(r - 0.3); if (i2 >= 0 && T[(size_t)i2] < 0.5f) { white++; continue; }          /* a speck */
            if (white >= 3) { f[a] = r / Rc[a]; known++; }
            break;
        }
    }
    if (known < K / 10) return false;
    std::vector<double> f1((size_t)K, -1.0);
    for (int a = 0; a < K; a++) if (f[a] >= 0) {
        g.clear(); for (int d = -7; d <= 7; d++) { const double v = f[(size_t)((a + d + K) % K)]; if (v >= 0) g.push_back(v); }
        std::nth_element(g.begin(), g.begin() + (long)(g.size() / 2), g.end()); f1[a] = clampd(g[g.size() / 2], 0.5, 1 + 1.2 / Rc[a]);
    }
    /* the circle: least squares, a place that is off counts less; held a little at the contour - a short arc says little of the middle */
    double ox = 0, oy = 0, Rm = 0; for (int a = 0; a < K; a++) if (f1[a] >= 0) Rm += f1[a] * Rc[a] / known;
    const double R0 = Rm;
    for (int it = 0; it < 30; it++) {
        double A[3][4] = { { 0.02 * known, 0, 0, -0.02 * known * ox }, { 0, 0.02 * known, 0, -0.02 * known * oy }, { 0, 0, 0.02 * known, -0.02 * known * (Rm - R0) } };
        for (int a = 0; a < K; a++) if (f1[a] >= 0) {
            const double t = 6.283185307 * a / K, u = f1[a] * Rc[a] * std::cos(t) - ox, v = f1[a] * Rc[a] * std::sin(t) - oy, d = std::max(1e-6, std::hypot(u, v)), e = d - Rm, wt = 1 / (1 + e * e / 0.16), J[3] = { -u / d, -v / d, -1 };
            for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) A[i][j] += wt * J[i] * J[j]; A[i][3] -= wt * J[i] * e; }
        }
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) if (j != i) { const double m = A[j][i] / A[i][i]; for (int k = i; k < 4; k++) A[j][k] -= m * A[i][k]; }
        const double lim = 2; ox = clampd(ox + A[0][3] / A[0][0], -lim, lim); oy = clampd(oy + A[1][3] / A[1][1], -lim, lim); Rm = clampd(Rm + A[2][3] / A[2][2], 0.6 * R0, 1.8 * R0);
    }
    /* the edge by angles around that middle: as it is seen, elsewhere the circle */
    std::vector<double> E((size_t)K, 0.0), M((size_t)K, 0.0);
    for (int a = 0; a < K; a++) if (f1[a] >= 0) {
        const double t = 6.283185307 * a / K, u = f1[a] * Rc[a] * std::cos(t) - ox, v = f1[a] * Rc[a] * std::sin(t) - oy, an = (std::atan2(v, u) / 6.283185307 + 1) * K, d = std::hypot(u, v) - Rm;
        for (int k = -6; k <= 6; k++) { const int b = (int)std::lround(an) + k; const double g1 = std::exp(-(b - an) * (b - an) / 8.0); E[(size_t)((b + K) % K)] += g1 * d; M[(size_t)((b + K) % K)] += g1; }
    }
    for (int a = 0; a < K; a++) f[a] = Rm + clampd(E[a] / std::max(M[a], 1e-9), -1, 0.5) * smooth(0.3, 1.5, M[a]);          /* what is dark far outside of the circle is a shadow or a lash */
    const double nx = x0 + ox * w.kx, ny = y0 + oy * w.ky;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        if (side(x + .5, y + .5) != sd) continue;
        const size_t i = (size_t)y * W + x; const double u = (x + .5 - nx) / w.kx, v = (y + .5 - ny) / w.ky, r = std::sqrt(u * u + v * v);
        if (r > Rm + 5) { I[i] = 0; continue; }
        const double an = (std::atan2(v, u) / 6.283185307 + 1) * K; const int a = (int)an, a0 = a % K, b = (a0 + 1) % K;
        const double R = f[a0] + (f[b] - f[a0]) * (an - a), hid = 1 - smooth(R - 0.6, R + 0.35, r), open = smooth(0.2, 1, seen(x, y));
        double z = hid;
        if (open > 0) z += (std::max(1 - smooth(R - 0.8, R - 0.1, r), smooth(0.05, 0.6, T[i]) * (1 - smooth(R + 0.3, R + 0.9, r))) - hid) * open;
        I[i] = (float)z;
    }
    cx[sd] = nx; cy[sd] = ny; area[sd] = 3.14159265 * Rm * Rm;
    return true;
}

/* the white of the eyes without the irises; the shadow of the upper lid on it - by the distance from the lid, one for the whole eye; the white
 * without that shadow */
void EyesHd::white(const Vf& cov, int levels) {
    const int W = w.W, H = w.H; const double one = w.ky;
    if (hasIris) {
        back(I, 0.35, levels); bool any = false;
        for (const Slit& t : slits) any |= edge(t, cov);
        if (any) {                                 /* the shade right around an iris goes with it as well */
            Vf A(I.size()); for (size_t i = 0; i < A.size(); i++) A[i] = I[i] > 0.02f ? 1.f : 0.f;
            soften(A, w, 1.2);
            for (size_t i = 0; i < A.size(); i++) { A[i] = (float)smooth(0.08, 0.36, A[i]); I[i] = std::max(I[i], 0.004f * A[i]); }
            back(A, 1, levels);
        }
    }
    else P = Pb;
    Wx = P; W0 = P;
    for (Slit& t : slits) {
        const int K = (int)(3.5 * 8); std::vector<std::vector<double>> q;
        for (int pass = 0; pass < 2; pass++) {     /* the columns of the white alone; there are none - all of them */
            q.assign((size_t)K, {}); int cols = 0;
            for (int x = t.a; x <= t.b; x++) {
                const double h = be[x] - l1[x];
                if (h < 1.5 * one) continue;
                if (pass == 0 && hasIris && get1(I, row_at(W, H, x, l1[x] + h / 2)) > 0.1) continue;
                const int n = std::min(K, (int)(std::min(3.5, 0.75 * h / one) * 8)); std::vector<double> v((size_t)n);
                double ref = 0;
                for (int k = 0; k < n; k++) { double c[3]; get3(P, row_at(W, H, x, l1[x] + (k + .5) / 8 * one), c); v[k] = (c[0] + c[1] + c[2]) / 3; }
                for (int k = 1; k + 1 < n; k++) ref = std::max(ref, (v[k - 1] + v[k] + v[k + 1]) / 3);
                if (ref < 12) continue;
                for (int k = 0; k < n; k++) q[k].push_back(v[k] / ref);
                cols++;
            }
            if (cols >= std::max(3, w.cols(1.5))) break;
        }
        const size_t n0 = q[0].size();
        for (int k = 0; k < K && n0 >= 2 && q[k].size() * 3 >= n0; k++) {
            std::nth_element(q[k].begin(), q[k].begin() + (long)(q[k].size() / 2), q[k].end());
            const float m = (float)q[k][q[k].size() / 2]; t.s.push_back(t.s.empty() ? m : std::max(m, t.s.back()));
        }
        if (!t.s.empty()) { const float e = t.s.back(); for (float& v : t.s) v = (float)clampd(v / std::max(1e-3f, e), 0.35, 1); }
        while (t.s.size() > 1 && t.s[t.s.size() - 2] > 0.985f) t.s.pop_back();
        if (!t.s.empty()) t.s.back() = 1;
        /* the clean white: right under the lid and above its edge it is the white half a texel lower */
        const int nx = t.b - t.a + 1, r = w.cols(0.5); Vf ref((size_t)nx * 3), av = ref;
        for (int x = t.a; x <= t.b; x++) {
            const double t0 = std::min(0.5 * one, 0.4 * std::max(0.0, be[x] - l1[x])), sh = shade(t, t0); double c[3];
            get3(P, row_at(W, H, x, l1[x] + t0), c); for (int k = 0; k < 3; k++) ref[(size_t)(x - t.a) * 3 + k] = (float)(c[k] / sh);
        }
        for (int i = 0; i < nx; i++) for (int k = 0; k < 3; k++) { double s = 0; int n = 0; for (int j = std::max(0, i - r); j <= std::min(nx - 1, i + r); j++) { s += ref[(size_t)j * 3 + k]; n++; } av[(size_t)i * 3 + k] = (float)(s / n); }
        for (int x = t.a; x <= t.b; x++) {
            const double t0 = std::min(0.5 * one, 0.4 * std::max(0.0, be[x] - l1[x]));
            for (int y = std::max(0, ifloor(l1[x] - 2.6 * one)); y < std::min((double)H, be[x]); y++) {
                const size_t i = (size_t)y * W + x; const double d = y + .5 - l1[x], sh = shade(t, d), m = smooth(t0 - 0.25 * one, t0 + 0.25 * one, d); const bool in = y + 1 > l1[x];
                for (int k = 0; k < 3; k++) {
                    const double a = av[(size_t)(x - t.a) * 3 + k], v = P[i * 3 + k] / sh;
                    W0[i * 3 + k] = (float)(in ? a + (v - a) * m : a); Wx[i * 3 + k] = in ? (float)v : W0[i * 3 + k];
                }
            }
        }
    }
}

/* the whole irises without the shadow: what the lids hide is a mirror image of what is seen, or the color its ring has elsewhere */
void EyesHd::iris() {
    const int W = w.W, H = w.H; const size_t N = (size_t)W * H; const double one = w.ky;
    Fx.assign(N * 3, 0.f); Vf q(N, 0.f);           /* q - how well a pixel of the iris is seen: 1 - away from the lids, 0 - hidden or at their very edge */
    for (const Slit& t : slits) for (int x = t.a; x <= t.b; x++) for (int y = std::max(0, ifloor(l1[x])); y < std::min((double)H, be[x]); y++) {
        const size_t i = (size_t)y * W + x; const double a = I[i], sh = shade(t, y + .5 - l1[x]);
        if (!(a > 0)) continue;
        for (int k = 0; k < 3; k++) Fx[i * 3 + k] = (float)((Pb[i * 3 + k] - (1 - a) * P[i * 3 + k]) / sh);
        q[i] = (float)(smooth(0.35 * one, 0.85 * one, y + .5 - l1[x]) * smooth(0.2 * one, 0.6 * one, be[x] - y - .5));
    }
    Fc = Fx;
    for (int sd = 0; sd < 2; sd++) {
        if (!hasC[sd]) continue;
        /* the colors by rings a quarter of a texel wide */
        auto ring = [&](double px, double py) { const double dx = (px - cx[sd]) / w.kx, dy = (py - cy[sd]) / w.ky; return std::sqrt(dx * dx + dy * dy) * 4; };
        const double rad = std::max(1.0, std::sqrt(area[sd] / 3.14159265));          /* its radius, texels */
        std::vector<std::vector<float>> c[3], c2[3]; std::vector<int> mine; int last = 0;
        for (auto& v : c) v.resize(64);
        for (auto& v : c2) v.resize(64);
        for (size_t i = 0; i < N; i++) {
            if (!(I[i] > 0)) continue;
            const double x = (double)(i % W) + .5, y = (double)(i / W) + .5;
            if (side(x, y) != sd) continue;
            mine.push_back((int)i);
            const int r = std::min(63, (int)ring(x, y)); last = std::max(last, r);
            if (q[i] > 0.25f && I[i] > 0.3f) for (int k = 0; k < 3; k++) (q[i] > 0.9f ? c : c2)[k][r].push_back(Fx[i * 3 + k] / I[i]);
        }
        for (int r = 0; r <= last; r++) if (c[0][r].size() < 3) for (int k = 0; k < 3; k++) c[k][r].insert(c[k][r].end(), c2[k][r].begin(), c2[k][r].end());          /* a pupil right under the lid */
        std::vector<double> m((size_t)(last + 1) * 3, 0.0), n((size_t)last + 1, 0.0);
        for (int r = 0; r <= last; r++) {
            if (c[0][r].size() < 3) continue;
            for (int k = 0; k < 3; k++) { auto& v = c[k][r]; std::nth_element(v.begin(), v.begin() + (long)(v.size() / 2), v.end()); m[(size_t)r * 3 + k] = v[v.size() / 2]; }
            n[r] = 1;
        }
        bool any = false; for (double v : n) any |= v > 0;
        if (!any) continue;
        for (int r = 0; r <= last; r++) if (!(n[r] > 0)) for (int d = 1; d <= last; d++) { const int s = r - d >= 0 && n[(size_t)(r - d)] == 1 ? r - d : r + d <= last && n[(size_t)(r + d)] == 1 ? r + d : -1; if (s >= 0) { for (int k = 0; k < 3; k++) m[(size_t)r * 3 + k] = m[(size_t)s * 3 + k]; n[r] = 0.5; break; } }
        auto by_ring = [&](double x, double y, double* o) { const double r = clampd(ring(x, y) - .5, 0, last); const int a = (int)r, b = std::min(last, a + 1); for (int k = 0; k < 3; k++) o[k] = m[(size_t)a * 3 + k] + (m[(size_t)b * 3 + k] - m[(size_t)a * 3 + k]) * (r - a); };
        /* a lash or the shadow at a corner that lies lower than the curve says: near the lid and much darker than its ring - it is not the iris */
        for (int i : mine) {
            if (!(q[i] > 0)) continue;
            const int x = i % W, y = i / W; double g[3]; by_ring(x + .5, y + .5, g);
            const double d = (y + .5 - l1[x]) / one, o = smooth(0.6, 0.85, ring(x + .5, y + .5) / (4 * rad)), near = 1 - smooth(1.5 + 1.5 * o, 2.5 + 2 * o, d), part = lum3(&Fx[(size_t)i * 3]) / std::max(0.05f, I[i]);
            if (near > 0) q[i] *= (float)(1 - near * (1 - smooth(0.45, 0.75, (part + 12) / ((g[0] + g[1] + g[2]) / 3 + 12))));
        }
        Vf less(N, 0.f);                           /* with the soft edge of that lash */
        for (int i : mine) less[i] = 1 - q[i];
        soften(less, w, 1);
        for (int i : mine) q[i] = std::min(q[i], (float)(1 - smooth(0, 0.5, less[i])));
        for (int i : mine) {
            const double a = I[i];
            if (q[i] >= 1.f) continue;
            const int x = i % W, y = i / W; double f[3] = { 0, 0, 0 }, z = 0, g[3];
            auto take = [&](double fx, double fy) {        /* the color x alpha there, brought to the alpha here; not of its edge and not a light on it - that is one */
                const int X = ifloor(fx), Y = ifloor(fy);
                if (X < 0 || Y < 0 || X >= W || Y >= H) return;
                const size_t j = (size_t)Y * W + X; double u = smooth(0.5, 1, q[j]) * smooth(0.8, 1, I[j]) * (1 - z), t[3];
                if (!(u > 0)) return;
                by_ring(fx, fy, t); u *= 1 - smooth(15, 45, lum3(&Fx[j * 3]) / I[j] - (t[0] + t[1] + t[2]) / 3);
                const double e = a / I[j] * u;
                for (int k = 0; k < 3; k++) f[k] += Fx[j * 3 + k] * e;
                z += u;
            };
            take(x + .5, 2 * cy[sd] - y - .5); take(2 * cx[sd] - x - .5, y + .5); take(2 * cx[sd] - x - .5, 2 * cy[sd] - y - .5);
            by_ring(x + .5, y + .5, g);
            for (int k = 0; k < 3; k++) { const double v = f[k] + g[k] * a * (1 - z); Fc[(size_t)i * 3 + k] = (float)(v + (Fx[(size_t)i * 3 + k] - v) * q[i]); }
        }
        for (int i : mine) for (int k = 0; k < 3; k++) Fc[(size_t)i * 3 + k] = (float)clampd(Fc[(size_t)i * 3 + k], 0, 255.0 * I[i]);          /* what is darker than the white at the edge stays where it is */
    }
    for (size_t i = 0; i < N; i++) if (I[i] > 0) { const int x = (int)(i % W); const double y = (double)(i / W); bool in = false; for (const Slit& t : slits) if (x >= t.a && x <= t.b && y + 1 > l1[x] && y < be[x]) in = true; if (!in) for (int k = 0; k < 3; k++) Fx[i * 3 + k] = Fc[i * 3 + k]; }
}

/* the closed lid: the skin over the eye filled from all around it, so it meets the face at every side; the lashes are a part of their own
 * with a soft upper edge. The fold above the eye goes flat as the lid closes */
void EyesHd::lids(int levels) {
    const int W = w.W, H = w.H; const size_t N = (size_t)W * H; const double one = w.ky, r = 0.75 * one, fold = 2.4 * one;
    Vb reg(N, 0), reg2(N, 0), src(N, 1); Vf ramp(N, 0.f);
    La.assign(N, 0.f);
    for (const Slit& t : slits) for (int x = t.a; x <= t.b; x++) {
        const double e = smooth(0, 1, endF[x]);
        for (int y = std::max(0, ifloor(l0[x] - r - fold)); y <= std::min(H - 1, ifloor(be[x])); y++) {
            const size_t i = (size_t)y * W + x; const double d = y + .5 - (l0[x] - r);
            reg2[i] = 1; ramp[i] = (float)(d >= 0 ? 1 : smooth(-fold, -0.8 * one, d) * e);
            if (d < 0) continue;
            reg[i] = 1;
            if (y + .5 < l1[x]) La[i] = (float)(e * smooth(0, 1, d / r));
        }
    }
    C1 = Pb;
    Plate pl;
    if (inpaint(Pb, W, H, reg, src, 1, 1, 200, levels, pl)) for (int i : pl.list) for (int k = 0; k < 3; k++) C1[(size_t)i * 3 + k] = pl.c[(size_t)i * 3 + k];
    C2 = C1;
    if (inpaint(Pb, W, H, reg2, src, 1, 1, 200, levels, pl)) for (int i : pl.list) for (int k = 0; k < 3; k++) { const size_t j = (size_t)i * 3 + k; C2[j] = (float)(C1[j] + ((double)pl.c[j] - C1[j]) * ramp[i]); }
    for (size_t i = 0; i < N; i++) if (La[i] > 0) { const double c = lum3(&C1[i * 3]); La[i] = (float)(La[i] * smooth(0.04, 0.18, (c - lum3(&Pb[i * 3])) / std::max(1.0, c))); }
    Ls.assign(N * 3, 0.f);                         /* where the lashes are not, but the lid is: what the picture differs by there */
    for (size_t i = 0; i < N; i++) if (reg[i]) for (int k = 0; k < 3; k++) Ls[i * 3 + k] = (float)(Pb[i * 3 + k] - (1.0 - La[i]) * C1[i * 3 + k]);
    /* the color of the lashes: the darkest quarter of the band of each eye, and not lighter than a dark skin */
    lashRGB.assign((size_t)W * 3, 0.f);
    for (const Slit& t : slits) {
        std::vector<std::pair<double, size_t>> q; double sk[3] = { 0, 0, 0 }, c[3] = { 0, 0, 0 };
        for (int x = t.a; x <= t.b; x++) {
            for (int y = std::max(0, ifloor(l0[x])); y < std::min((double)H, l1[x]); y++) { const size_t i = (size_t)y * W + x; q.push_back({ lum3(&Pb[i * 3]), i }); }
            const size_t j = (size_t)clampi(ifloor((tp[x] + be[x]) / 2), 0, H - 1) * W + x; for (int k = 0; k < 3; k++) sk[k] += C1[j * 3 + k] / (double)(t.b - t.a + 1);
        }
        std::sort(q.begin(), q.end());
        const size_t m = std::max<size_t>(1, q.size() / 4);
        for (size_t i = 0; i < m && i < q.size(); i++) for (int k = 0; k < 3; k++) c[k] += Pb[q[i].second * 3 + k] / (double)m;
        for (int k = 0; k < 3; k++) { const float v = (float)(q.empty() ? 0.35 * sk[k] : std::min(c[k], 0.4 * sk[k])); for (int x = t.a; x <= t.b; x++) lashRGB[(size_t)x * 3 + k] = v; }
    }
}

bool EyesHd::build(const FhShape& s, int levels) {
    const int W = w.W, H = w.H; const size_t N = (size_t)W * H;
    ax = s.ax; ay = s.ay; asn = std::sin(s.aa); acs = std::cos(s.aa);
    Vf cO, cB;
    hasIris = coverage(s.iris, w, I); hasOpen = coverage(s.open, w, cO); hasBrow = coverage(s.brow, w, cB); hasHair = coverage(s.hair, w, hairA);
    if (!hasIris && !hasOpen && !hasBrow) return false;
    Vf cI;
    if (hasIris) {                                 /* the middle of each iris - of its outline */
        cI = I;
        double acc[2][3] = { { 0, 0, 0 }, { 0, 0, 0 } };
        for (size_t i = 0; i < N; i++) if (I[i] > 0) { const double a = I[i], x = (double)(i % W) + .5, y = (double)(i / W) + .5; const int k = side(x, y); acc[k][0] += x * a; acc[k][1] += y * a; acc[k][2] += a; }
        for (int k = 0; k < 2; k++) if (acc[k][2] > 0) { cx[k] = acc[k][0] / acc[k][2]; cy[k] = acc[k][1] / acc[k][2]; area[k] = acc[k][2] / (w.kx * w.ky); hasC[k] = true; }
        part_alpha(I, w);
    }
    if (hasHair) soften(hairA, w, 1);
    auto region = [&](const Vf& a) { Vb r(N, 0); for (size_t i = 0; i < N; i++) r[i] = a[i] > 0.02f ? 1 : 0; return r; };
    Pb = O;
    Vb src(N, 1); Plate pl;
    if (hasHair) {                                 /* the hair lies over all of it: first the face without it, the brows go on under it */
        if (inpaint(O, W, H, region(hairA), src, 1, 1, 150, levels, pl)) apply_plate(Pb, O, pl, hairA);
        unmix(O, Pb, hairA, hairS);
        hairR = rect_of(W, H, [&](size_t i) { return hairA[i] > 0; }, w.cols(1), w.rows(1));
    }
    if (hasBrow) brows(s, levels);
    if (hasOpen) { columns(s); hasOpen = !slits.empty(); }
    if (hasOpen) { white(cI, levels); if (hasIris) iris(); lids(levels); Vf().swap(P); }          /* P is in the layers now */
    else {
        P = Pb;
        if (hasIris) {                             /* no slit of the eye: the iris simply moves over what is around it */
            std::fill(src.begin(), src.end(), (uint8_t)1);
            if (inpaint(Pb, W, H, region(I), src, 1, 1, 300, levels, pl)) apply_plate(P, Pb, pl, I);
            unmix(Pb, P, I, Fx);
        }
    }
    if (hasOpen) for (const Slit& t : slits) {
        R4 r; r.x0 = t.a; r.x1 = t.b; r.y0 = H; r.y1 = -1;
        for (int x = t.a; x <= t.b; x++) { r.y0 = std::min(r.y0, ifloor(l0[x] - 3.5 * w.ky)); r.y1 = std::max(r.y1, iceil(be[x] + 3 * w.ky) + 1); }
        r.y0 = std::max(0, r.y0); r.y1 = std::min(H - 1, r.y1); eyeR = join(eyeR, r);
    }
    else if (hasIris) eyeR = rect_of(W, H, [&](size_t i) { return I[i] > 0; }, w.cols(3), w.rows(3));
    all = join(eyeR, browR);
    if (hairR.ok()) { hairR.x0 = std::max(hairR.x0, all.x0); hairR.y0 = std::max(hairR.y0, all.y0); hairR.x1 = std::min(hairR.x1, all.x1); hairR.y1 = std::min(hairR.y1, all.y1); }          /* the hair itself never moves */
    return all.ok();
}

void EyesHd::hair(Vf& buf, const Vb& U) const {
    if (hairR.ok()) for (int y = hairR.y0; y <= hairR.y1; y++) for (int x = hairR.x0; x <= hairR.x1; x++) {
        const size_t i = (size_t)y * w.W + x;
        if (U[i] && hairA[i] > 0) for (int k = 0; k < 3; k++) buf[i * 3 + k] = (float)(buf[i * 3 + k] * (1.0 - hairA[i]) + hairS[i * 3 + k]);
    }
}

/* the eyes by columns: the share of the upper lid in a pixel (its lashes go down over the skin of the closed eye), of the lower lid and of the
 * eye between them: the white, the iris over it, the shadow of the upper lid over both - it goes with the lid */
void EyesHd::frame(const FhEyes& p, Vf& buf, const Vb& U) const {
    const int W = w.W, H = w.H;
    if (!hasOpen) {
        if (!hasIris) return;
        for (int y = eyeR.y0; y <= eyeR.y1; y++) for (int x = eyeR.x0; x <= eyeR.x1; x++) {
            const size_t i = (size_t)y * W + x;
            if (!U[i]) continue;
            const Smp s = sample_spr(I, Fx, W, H, x + .5 - p.dx * w.kx, y + .5 - p.dy * w.ky);
            buf[i * 3] = (float)(P[i * 3] * (1 - s.a) + s.r); buf[i * 3 + 1] = (float)(P[i * 3 + 1] * (1 - s.a) + s.g); buf[i * 3 + 2] = (float)(P[i * 3 + 2] * (1 - s.a) + s.b);
        }
        return;
    }
    const double one = w.ky, KL = 2 * one, KF = 1.6 * one, r = 0.75 * one, blink = p.lid, dx = p.dx * w.kx, dy = p.dy * w.ky;
    const double cls = clampd(blink + (1 - blink) * (0.3 * p.squint + 0.45 * p.droop), 0, 1), flat = smooth(0.05, 0.5, cls), closed = 0.85 * smooth(0.45, 1, cls);
    const double whole = smooth(0, 0.35, std::fabs(p.dx) + std::fabs(p.dy) + 2 * std::fabs(p.pupil - 1) + p.widen * (1 - blink));     /* the iris moved: it is the whole one */
    for (const Slit& t : slits) {
        const bool ir = hasIris && hasC[t.side]; const double ix = cx[t.side], iy = cy[t.side];
        for (int x = t.a; x <= t.b; x++) {
            const double bx = be[x], a0 = l0[x], a1 = l1[x];
            const double su = cls * std::max(0.0, bx + 0.25 * one - a1) - (1 - blink) * p.widen * one * cor[x], wd = std::max(0.0, -su), edge = a1 + su;
            const double sl = (1 - blink) * p.squint * std::min(1.2 * one, 0.35 * std::max(0.0, bx - tp[x])), line = closed * endF[x], clean = smooth(0, 0.4 * one, wd);
            const double u = ix + (x + .5 - dx - ix) / p.pupil - .5; const int u0 = ifloor(u); const double fu = u - u0;
            const int y0 = std::max(0, ifloor(a0 - r - std::max(wd > 0 ? wd + KF : 0.0, flat > 0 ? 2.4 * one : 0.0)) - 1), y1 = std::min(H - 1, iceil(bx + one + KL));
            for (int y = y0; y <= y1; y++) {
                const size_t i = (size_t)y * W + x;
                if (!U[i]) continue;
                const double yc = y + .5, cU = clampd(edge - y, 0, 1), cL = std::min(clampd(y + 1 - (bx - sl), 0, 1), 1 - cU), cE = std::max(0.0, 1 - cU - cL);
                double c[3] = { 0, 0, 0 };
                if (cU > 0) {
                    const double ye = std::min(yc, edge - 0.01), q = std::min(ye - su, a1 - 0.5);
                    const RowMix m = row_at(W, H, x, q); const double la = get1(La, m), ln = line * (1 - smooth(0.3 * one, 0.95 * one, a1 - (ye - su)));
                    double ls[3], up[3]; get3(Ls, m, ls);
                    /* the lid goes up as it is in the picture, and the skin above it gathers */
                    if (su < 0) get3(Pb, ye + wd >= a0 - r ? m : row_at(W, H, x, ye > a0 - r - wd - KF ? a0 - r - (a0 - r - wd - ye) * (KF + wd) / KF : ye), up);
                    const size_t j = ((size_t)clampi(ifloor(ye), 0, H - 1) * W + x) * 3;
                    for (int k = 0; k < 3; k++) {
                        double v = su < 0 ? up[k] + ((double)C2[j + k] - C1[j + k]) * flat * (1 - la) : (C1[j + k] + ((double)C2[j + k] - C1[j + k]) * flat) * (1 - la) + ls[k];
                        v += (std::min(v, (double)lashRGB[(size_t)x * 3 + k]) - v) * ln;
                        c[k] += v * cU;
                    }
                }
                if (cL > 0) {
                    const double ye = std::max(yc, bx - sl + 0.01); double v[3];
                    get3(Pb, row_at(W, H, x, ye < bx + one - sl ? ye + sl : ye < bx + one + KL ? (bx + one) + (ye - (bx + one - sl)) * KL / (KL + sl) : ye), v);
                    for (int k = 0; k < 3; k++) c[k] += v[k] * cL;
                }
                if (cE > 0) {
                    double e[3], a = 0;
                    for (int k = 0; k < 3; k++) e[k] = Wx[i * 3 + k] + ((double)W0[i * 3 + k] - Wx[i * 3 + k]) * clean;
                    if (ir) {
                        const double v = iy + (yc - dy - iy) / p.pupil - .5; const int v0 = ifloor(v); const double fv = v - v0; double f[3] = { 0, 0, 0 };
                        for (int n = 0; n < 4; n++) {
                            const int X = u0 + (n & 1), Y = v0 + (n >> 1); const double wt = ((n & 1) ? fu : 1 - fu) * ((n >> 1) ? fv : 1 - fv);
                            if (!(wt > 0) || X < 0 || Y < 0 || X >= W || Y >= H) continue;
                            const size_t j = (size_t)Y * W + X;
                            if (I[j] == 0) continue;
                            a += wt * I[j]; for (int k = 0; k < 3; k++) f[k] += wt * (Fx[j * 3 + k] + ((double)Fc[j * 3 + k] - Fx[j * 3 + k]) * whole);
                        }
                        if (a > 0) for (int k = 0; k < 3; k++) e[k] = e[k] * (1 - a) + f[k];
                    }
                    const double sh = shade(t, yc - edge) * cE;
                    for (int k = 0; k < 3; k++) c[k] += e[k] * sh;
                }
                buf[i * 3] = (float)c[0]; buf[i * 3 + 1] = (float)c[1]; buf[i * 3 + 2] = (float)c[2];
            }
        }
    }
}

/* the mouth of a large picture. The lips part, stretch, bend by the numbers of Mouth::frame; for O and U the lips themselves are drawn together over the
 * skin and round the opening evenly (the game's texture builds a ring of a few texels there); in the open mouth - teeth, a tongue, a light that falls off */
struct MouthHd {
    Win w;
    Vf O, PM, Mc, cl, lip, even, bT, bB;           /* the picture; without the lips; the lips: alpha, color x alpha; by columns: the line between them, the same evened, the edges of their band */
    std::vector<double> aT, aB;                    /* where the lips begin and end in a column, with their soft edge */
    double xl = 0, xr = 0, ylM = 0, sxc = 0, shw = 0;
    R4 rect;
    bool build(const FhShape& s, int levels);
    void inside(double xq, double y, double gT, double gB, double au, double yT, double yB, const FhMouth& m, double tw, double* o) const;
    void frame(const FhMouth& m, Vf& buf) const;
};

bool MouthHd::build(const FhShape& s, int levels) {
    const int W = w.W, H = w.H; const size_t N = (size_t)W * H;
    std::vector<const FhCurve*> lips;
    for (const FhCurve& c : s.lipline) if (c.size() >= 2) lips.push_back(&c);
    if (lips.empty() || !coverage(s.mouth, w, Mc)) return false;
    const Vf hard = Mc;
    part_alpha(Mc, w);
    Vf lip0((size_t)W, (float)kNaN), ly;
    xl = 1e9; xr = -1e9;
    for (const FhCurve* c : lips) {
        line_y(*c, w, ly);
        for (int x = 0; x < W; x++) if (ly[x] == ly[x] && !(lip0[x] <= ly[x])) lip0[x] = ly[x];
        for (const V2& q : curve_pts(*c, false, w)) { xl = std::min(xl, q.x); xr = std::max(xr, q.x); }
    }
    int first = -1, last = -1;
    for (int x = 0; x < W; x++) if (lip0[x] == lip0[x]) { if (first < 0) first = x; last = x; }
    if (first < 0) return false;
    lip.resize((size_t)W);
    for (int x = 0; x < W; x++) lip[x] = x < first ? lip0[first] : x > last ? lip0[last] : (lip0[x] == lip0[x] ? lip0[x] : lip[(size_t)x - 1]);
    even.resize((size_t)W);
    { const int r = w.cols(2.5); for (int x = 0; x < W; x++) { double s = 0, n = 0; for (int k = -r; k <= r; k++) { const double wt = r + 1 - std::abs(k); s += lip[(size_t)clampi(x + k, 0, W - 1)] * wt; n += wt; } even[x] = (float)(s / n); } }
    Vb reg(N, 0), src(N, 1);
    for (size_t i = 0; i < N; i++) reg[i] = Mc[i] > 0.02f ? 1 : 0;
    PM = O;
    Plate pl;
    if (inpaint(O, W, H, reg, src, 1, 1, 250, levels, pl)) apply_plate(PM, O, pl, Mc);
    unmix(O, PM, Mc, cl);
    aT.assign((size_t)W, 1e9); aB.assign((size_t)W, -1e9);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) if (Mc[(size_t)y * W + x] > 0) for (int k = std::max(0, x - 1); k <= std::min(W - 1, x + 1); k++) { aT[k] = std::min(aT[k], (double)y); aB[k] = std::max(aB[k], y + 1.0); }
    Vf mt((size_t)W, (float)kNaN), mb = mt, a, b; double x0, x1;
    for (const FhCurve& c : s.mouth) if (span_y(c, w, a, b, x0, x1)) for (int x = 0; x < W; x++) if (a[x] == a[x]) { if (!(mt[x] <= a[x])) mt[x] = a[x]; if (!(mb[x] >= b[x])) mb[x] = b[x]; }
    const double xc = (xl + xr) / 2, hw = std::max(w.kx, (xr - xl) / 2);
    int nM = 0; ylM = 0;
    for (int x = iceil(xc - 0.6 * hw - .5); x <= ifloor(xc + 0.6 * hw - .5); x++) if (x >= 0 && x < W) { ylM += lip[x]; nM++; }
    ylM = nM ? ylM / nM : lip[(size_t)clampi((int)jround(xc - .5), 0, W - 1)];
    /* the band of the lips by columns, smoothed: a smile bends the lips as a whole, the skin above and below stretches */
    Vf t0((size_t)W), b0((size_t)W); bT.resize((size_t)W); bB.resize((size_t)W);
    for (int x = 0; x < W; x++) {
        const double t = mt[x] == mt[x] ? mt[x] : lip[x] - 2 * w.ky, d = mb[x] == mb[x] ? mb[x] : lip[x] + 2 * w.ky;
        t0[x] = (float)std::min((double)lip[x] - w.ky, t); b0[x] = (float)std::max((double)lip[x] + w.ky, d);
    }
    const int r2 = w.cols(2);
    for (int x = 0; x < W; x++) {
        double p = 0, q = 0, n = 0;
        for (int k = -r2; k <= r2; k++) { const int j = clampi(x + k, 0, W - 1); const double wt = r2 + 1 - std::abs(k); p += t0[j] * wt; q += b0[j] * wt; n += wt; }
        bT[x] = (float)(p / n); bB[x] = (float)(q / n);
    }
    /* the width of the mouth as it is seen - where its outline is at the line of the lips */
    int vx0 = ifloor(xl), vx1 = iceil(xr) - 1;
    for (int y = std::max(0, ifloor(ylM) - w.rows(1)); y <= std::min(H - 1, iceil(ylM) + w.rows(1)); y++)
        for (int x = 0; x < W; x++) if (hard[(size_t)y * W + x] >= 0.3f) { vx0 = std::min(vx0, x); vx1 = std::max(vx1, x); }
    sxc = (vx0 + vx1 + 1) / 2.0; shw = std::max(hw, (vx1 + 1 - vx0) / 2.0);
    const double pv = std::pow(SM_OVER, SM_PW), lift = SM_MAX * std::max(SM_UP, SM_DOWN) * w.ky * pv, tM = std::max(std::max(SM_TU, SM_TD) * w.ky, 2 * lift);
    const double ext = SM_OVER * (shw + SM_WD * w.kx * SM_MAX) + SM_EXT * shw + w.kx;
    int y0 = H, y1 = -1;
    for (int x = std::max(0, ifloor(sxc - ext)); x <= std::min(W - 1, iceil(sxc + ext)); x++) { y0 = std::min(y0, ifloor(bT[x] - lift - tM)); y1 = std::max(y1, iceil(bB[x] + std::max(lift + tM, 6 * w.ky))); }
    rect.x0 = std::max(0, ifloor(sxc - ext)); rect.x1 = std::min(W - 1, iceil(sxc + ext)); rect.y0 = std::max(0, y0); rect.y1 = std::min(H - 1, y1);
    return rect.ok();
}

/* what is seen in the open mouth. The teeth do not follow the lips: the upper row hangs from yT, the lower one stands on yB */
void MouthHd::inside(double xq, double y, double gT, double gB, double au, double yT, double yB, const FhMouth& m, double tw, double* o) const {
    static const double UP[6] = { 0, 0.30, 0.54, 0.77, 0.97, 1.2 }, DOWN[7] = { 0, 0.19, 0.38, 0.58, 0.78, 0.97, 1.2 };          /* the sides of the teeth, half widths of the mouth from the middle */
    const double one = w.ky, hw = std::max(w.kx, (xr - xl) / 2), Wm = (xr - xl) * w.ky / w.kx, ut = std::fabs(xq - (xl + xr) / 2) / hw, gap = gB - gT;
    auto tooth = [&](const double* q, int n, double& v, double& sep) {
        int k = 0; while (k + 2 < n && ut > q[k + 1]) k++;
        const double hd = (q[k + 1] - q[k]) / 2; v = clampd((ut - q[k] - hd) / hd, -1, 1); const double e = (1 - std::fabs(v)) * hd / 0.022; sep = std::exp(-e * e);
    };
    double c[3], q[3];
    mix3(SHADOW, CAVITY, smooth(0, 0.9 * one, y - gT), c);
    const double tq = m.tq * smooth(1.2 * one, 2.2 * one, gap);
    if (tq > 0 && au < 0.9) {
        const double h = std::min(1.6 * one, 0.45 * gap) * (1 - (au / 0.9) * (au / 0.9)), d = y - (gB - h), tone = 0.7 + 0.35 * smooth(0, 1, d / std::max(0.3 * one, h)) - 0.12 * std::exp(-(ut / 0.05) * (ut / 0.05));
        for (int k = 0; k < 3; k++) q[k] = TONGUE[k] * tone;
        mix3(c, q, tq * smooth(-0.3 * one, 0.3 * one, d), c);
    }
    const double fade = 1 - smooth(0.25, 1.1, au / std::max(0.05, tw)); double v, sep;
    const double hU = clampd(0.08 * Wm, one, 2 * one), hL = clampd(0.065 * Wm, 0.8 * one, 1.6 * one);
    tooth(UP, 6, v, sep);
    const double eU = yT + hU * (1 - 0.22 * ut * ut) - 0.14 * hU * v * v * v * v, kU = m.tu * fade * clampd((eU - y) / 1.2 + .5, 0, 1), sepU = sep;
    if (m.tl > 0) {
        tooth(DOWN, 7, v, sep);
        const double e = yB - hL * (1 - 0.25 * ut * ut) + 0.12 * hL * v * v * v * v, tone = (1 - 0.3 * sep) * (0.72 + 0.28 * (1 - smooth(0.2 * hL, hL, y - e))) * (m.tu > 0 ? 0.35 + 0.65 * smooth(-0.1 * one, 0.45 * one, y - eU) : 1);
        for (int k = 0; k < 3; k++) q[k] = TEETH_L[k] * tone;
        mix3(c, q, m.tl * fade * clampd((y - e) / 1.2 + .5, 0, 1), c);
    }
    if (kU > 0) {
        const double tone = (1 - 0.3 * sepU) * (0.62 + 0.38 * smooth(0, 0.55 * hU, y - std::max(yT, gT)));
        for (int k = 0; k < 3; k++) q[k] = TEETH[k] * tone;
        mix3(c, q, kU, c);
    }
    mix3(c, SHADOW, 0.6 * smooth(0.75, 1, au), o);
}

void MouthHd::frame(const FhMouth& m, Vf& buf) const {
    const int W = w.W, H = w.H; const double one = w.ky, AR = w.ky / w.kx;
    const double xc = (xl + xr) / 2, hw = std::max(w.kx, (xr - xl) / 2), Wm = xr - xl;
    const double smile = m.smile, wide = clampd(m.wide + 0.35 * std::max(0.0, smile), -1, 1), pk = clampd(m.pucker, 0, 1);
    /* O, U: the opening becomes an oval, the lips are drawn together (narrow - how much of their width is left) and are as thick as a ring around it */
    const double oval = smooth(0.25, 0.65, pk), narrow = 1 - 0.5 * smooth(0.05, 0.9, pk), wx = (1 + 0.12 * wide) * narrow, sy = 1 + 0.35 * m.pucker - 0.15 * m.press;
    const double pL = 2 + 4 * m.flat, pU = 4 + 4 * m.flat, tw = clampd(0.62 + 0.15 * wide, 0.4, 0.8);
    const double Up = m.lift * 0.06 * Wm * AR, Lo0 = m.jaw * 0.19 * Wm * AR;                         /* the lip and the jaw go by the width of the mouth */
    const double oh = std::max(0.6 * one, 0.5 * (Up + Lo0)) * (1 + 0.25 * pk), Lo = Lo0 + std::max(0.0, 2 * oh - Up - Lo0) * oval;
    const double hStd = std::min(hw * (1 + 0.12 * wide) * (1 + 0.12 * wide) * (1 - 0.5 * pk), 0.97 * hw * wx), hOval = std::max(0.8 * w.kx, hw * narrow * (0.38 + 0.2 * std::min(1.0, m.jaw)));
    const double hO = hStd + (hOval - hStd) * oval, hC = std::max(hw * (1 + 0.12 * wide) * (1 - 0.25 * pk), hO);              /* half the width of the opening, of the chin that goes down */
    const int kc = clampi((int)jround(xc - .5), 0, W - 1);
    const double syU = sy + (clampd(2.9 * one / std::max(one, ylM - bT[kc]), 0.6, 1.2) - sy) * oval, syL = sy + (clampd(3.3 * one / std::max(one, bB[kc] - ylM), 0.5, 1.1) - sy) * oval;
    auto lin = [&](const Vf& a, double xf) { const int k = (int)clampd(std::floor(xf - .5), 0, W - 2); const double f = clampd(xf - .5 - k, 0, 1); return a[k] + ((double)a[k + 1] - a[k]) * f; };
    auto fall = [](double t) { return t <= 0 ? 1.0 : t < 1 ? (1 - t * t) * (1 - t * t) : 0.0; };
    /* the profiles of the opening: how far the lips part at the distance u from the middle */
    double tU[258], tL[258];
    for (int k = 0; k < 258; k++) { const double u = std::min(1.0, k / 256.0), e = std::sqrt(1 - u * u); tU[k] = (1 - std::pow(u, pU)) * (1 - oval) + e * oval; tL[k] = (1 - std::pow(u, pL)) * (1 - oval) + e * oval; }
    auto prof = [](const double* t, double u) { u *= 256; const int k = (int)u; return t[k] + (t[k + 1] - t[k]) * (u - k); };
    /* everything of a column: how far it is from the middle, where it lies in the picture, the line of the lips there, how far they part, the chin; the rows that change */
    struct Col { double d, au, xs, yl, dU, dL, dc, bf, top, bot; };
    auto column = [&](double xq) {
        Col c; c.d = xq - xc; c.au = std::fabs(c.d) / hO; c.xs = xc + c.d / wx; c.yl = lin(lip, c.xs);
        const double shU = c.au < 1 ? prof(tU, c.au) : 0, shL = c.au < 1 ? prof(tL, c.au) : 0, uc = std::fabs(c.d) / hC;
        c.dL = Lo * shL; c.dU = Up * shU + clampd(c.yl - ylM, 0, 0.9 * one) * smooth(0.3 * one, 1.0 * one, Up * shU + c.dL);
        const double e = (lin(even, c.xs) - c.yl) * smooth(0.3 * one, 1.5 * one, c.dU + c.dL); c.dL += e; c.dU -= e;          /* a corner in the line of the lips evens out as they part */
        c.dc = uc < 1 ? Lo0 * (1 - std::pow(uc, pL)) : 0; c.bf = lin(bB, xq) + 4 * one;
        const int k = clampi(ifloor(c.xs), 0, W - 1); const bool any = aB[k] > aT[k] && c.xs > -1 && c.xs < W + 1;
        c.top = any ? c.yl - (c.yl - aT[k]) * syU - c.dU - 1.5 : 1e9; c.bot = any ? c.yl + (aB[k] - c.yl) * syL + c.dL + 1.5 : -1e9;
        return c;
    };
    /* a smile / sadness: a smooth field of shifts around the mouth, from where a pixel takes its color */
    const bool bend = smile != 0;
    const double lift0 = smile * (smile >= 0 ? SM_UP : SM_DOWN) * w.ky, Wd = SM_WD * w.kx * std::max(0.0, smile), hwO = shw + Wd, EXT = SM_EXT * shw;
    const double pvEnd = std::pow(SM_OVER, SM_PW), liftMax = std::fabs(lift0) * pvEnd, TU = std::max(SM_TU * w.ky, 2 * liftMax), TD = std::max(SM_TD * w.ky, 2 * liftMax);
    const double yT = ylM - Up - 0.1 * one, yB = ylM + Lo + 0.05 * one;
    struct Shift { double ox = 0, lift = 0, bt = 0, bb = 0; };
    std::vector<Shift> sh((size_t)W); std::vector<Col> still((size_t)W), moved;
    for (int x = rect.x0; x <= rect.x1; x++) still[x] = column(x + .5);
    if (bend) {
        moved.resize((size_t)W);
        for (int x = rect.x0; x <= rect.x1; x++) {
            Shift& s = sh[x]; const double d = x + .5 - sxc, ad = std::fabs(d), uo = ad / hwO, sg = d > 0 ? 1 : d < 0 ? -1 : 0; double pv;
            if (uo <= SM_OVER) { pv = std::pow(uo, SM_PW); s.ox = uo <= 1 ? -d / hwO * Wd : -sg * Wd; }
            else { const double f = fall((ad - SM_OVER * hwO) / EXT); pv = pvEnd * f; s.ox = -sg * Wd * f; }
            s.lift = lift0 * pv; s.bt = lin(bT, x + .5) - s.lift; s.bb = lin(bB, x + .5) - s.lift; moved[x] = column(x + .5 + s.ox);
        }
    }
    /* bilinear samples: the lips - alpha and color x alpha, the skin - color */
    auto spr = [&](double xf, double yf, float* o) {
        const float u = (float)xf - .5f, v = (float)yf - .5f; const int x0 = (int)std::floor(u), y0 = (int)std::floor(v); const float fx = u - x0, fy = v - y0;
        o[0] = o[1] = o[2] = o[3] = 0;
        for (int k = 0; k < 4; k++) {
            const int X = x0 + (k & 1), Y = y0 + (k >> 1); if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
            const size_t j = (size_t)Y * W + X; const float a = Mc[j]; if (a == 0) continue;
            const float t = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy); const float* c = &cl[j * 3];
            o[0] += t * a; o[1] += t * c[0]; o[2] += t * c[1]; o[3] += t * c[2];
        }
    };
    auto skin = [&](double xf, double yf, double* o) {
        const float u = (float)xf - .5f, v = (float)yf - .5f; const int x0 = (int)std::floor(u), y0 = (int)std::floor(v); const float fx = u - x0, fy = v - y0;
        const size_t xa = (size_t)clampi(x0, 0, W - 1), xb = (size_t)clampi(x0 + 1, 0, W - 1), ya = (size_t)clampi(y0, 0, H - 1) * W, yb = (size_t)clampi(y0 + 1, 0, H - 1) * W;
        const float *a = &PM[(ya + xa) * 3], *b = &PM[(ya + xb) * 3], *c = &PM[(yb + xa) * 3], *d = &PM[(yb + xb) * 3]; const float wa = (1 - fx) * (1 - fy), wb = fx * (1 - fy), wc = (1 - fx) * fy, wd = fx * fy;
        for (int k = 0; k < 3; k++) o[k] = a[k] * wa + b[k] * wb + c[k] * wc + d[k] * wd;
    };
    for (int y = rect.y0; y <= rect.y1; y++)
        for (int x = rect.x0; x <= rect.x1; x++) {
            const size_t i = (size_t)y * W + x; double xq = x + .5, yq = y + .5; Col C;
            if (bend) {
                const Shift& s = sh[x]; const double g = yq < s.bt ? fall((s.bt - yq) / TU) : yq > s.bb ? fall((yq - s.bb) / TD) : 1;
                if (g == 0) C = still[x]; else { xq += s.ox * g; yq += s.lift * g; C = g == 1 ? moved[x] : column(xq); }
            } else C = still[x];
            const bool chin = C.dc > 0 && yq > C.yl && yq < C.bf, lips = yq > C.top && yq < C.bot, here = xq == x + .5 && yq == y + .5;
            if (here && !chin && !lips && Mc[i] == 0) continue;          /* as in the picture: the lips are not here and were not */
            double c[3];
            if (here && !chin) for (int k = 0; k < 3; k++) c[k] = PM[i * 3 + k];
            else skin(xq, chin ? yq - C.dc * clampd((C.bf - yq) / std::max(0.5 * one, C.bf - C.yl), 0, 1) : yq, c);          /* the skin; the chin goes down with the jaw, less and less towards its bottom */
            if (!lips) { for (int k = 0; k < 3; k++) buf[i * 3 + k] = (float)c[k]; continue; }
            const double y0s = yq - .5, yl = C.yl, dU = C.dU, dL = C.dL, gT = yl - dU, gB = yl + dL;
            double cov = std::min(y0s + 1, gB) - std::max(y0s, gT);
            if (cov > 0) {
                if (oval > 0 && C.au > 0.6) {      /* the round ends of the opening: by thirds of a column */
                    const double e2 = C.au < 1 ? std::sqrt(1 - C.au * C.au) : 0; double s = 0;
                    for (int k = -1; k <= 1; k++) { const double v = std::fabs(C.d + k / 3.0) / hO, e = v < 1 ? std::sqrt(1 - v * v) : 0, z = C.au < 1 && e2 > 0.05 ? e / e2 : v < 1 ? 1 : 0; s += std::max(0.0, std::min(y0s + 1, yl + dL * z) - std::max(y0s, yl - dU * z)); }
                    cov += (std::min(1.0, s / 3) - cov) * oval;
                }
                double q[3]; inside(xq, (std::max(y0s, gT) + std::min(y0s + 1, gB)) / 2, gT, gB, C.au, yT, yB, m, tw, q);
                mix3(c, q, cov, c);
            }
            /* which part of the pixel is the upper and the lower lip - by the line of the lips in the picture */
            const double tU0 = yl + (y0s + dU - yl) / syU, tU1 = yl + (y0s + 1 + dU - yl) / syU, fU = clampd((yl - tU0) / (tU1 - tU0), 0, 1);
            const double tL0 = yl + (y0s - dL - yl) / syL, tL1 = yl + (y0s + 1 - dL - yl) / syL, fL = clampd((tL1 - yl) / (tL1 - tL0), 0, 1);
            float sU[4] = { 0, 0, 0, 0 }, sL[4] = { 0, 0, 0, 0 };
            if (fU > 0) spr(C.xs, (tU0 + tU1) / 2, sU);
            if (fL > 0) spr(C.xs, (tL0 + tL1) / 2, sL);
            double aU = sU[0] * fU, aL = sL[0] * fL, kL = fL;
            if (aU + aL > 1) { const double n = std::max(0.0, 1 - aU); kL = aL > 0 ? fL * n / aL : 0; aL = n; }
            const double f = std::max(0.0, 1 - aU - aL);
            for (int k = 0; k < 3; k++) buf[i * 3 + k] = (float)(c[k] * f + sU[k + 1] * fU + sL[k + 1] * kL);
        }
}

}   // namespace

/* ================================================================================================================== */
struct FaceHd::Impl {
    bool hd = false;                               /* a picture larger than the game's texture: the layers (eh, mh); no - the very calculation of the face app (e, m) */
    Eyes e; Mouth m; EyesHd eh; MouthHd mh;
    bool eyesOk = false, mouthOk = false;
    int red = 1;                                   /* a huge picture is calculated so many times smaller, its own detail stays where nothing moves */
    std::vector<uint8_t> ebytes, mbytes;           /* the picture under the two rectangles */
    Vb eU;
    mutable Vf buf;
};

FaceHd::FaceHd() {}
FaceHd::~FaceHd() {}
FaceHd::FaceHd(FaceHd&&) noexcept = default;
FaceHd& FaceHd::operator=(FaceHd&&) noexcept = default;

/* the part of the picture the curves touch, with a margin (texels); false - it is outside of the picture */
static bool window_of(const FhShape& s, const FhPicture& pic, int red, std::initializer_list<const std::vector<FhCurve>*> ls, double mx, double my, Win& w) {
    double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (const auto* l : ls) for (const FhCurve& c : *l) for (const FhPt& p : c) { x0 = std::min(x0, p.x); y0 = std::min(y0, p.y); x1 = std::max(x1, p.x); y1 = std::max(y1, p.y); }
    if (x1 < x0) return false;
    if (pic.sx <= 1.01 && pic.sy <= 1.01) { x0 = 0; y0 = 0; x1 = s.w; y1 = s.h; mx = my = 0; }          /* the game's own size: the whole face, as the face app */
    x0 = std::max(0.0, x0 - mx); y0 = std::max(0.0, y0 - my); x1 = std::min((double)s.w, x1 + mx); y1 = std::min((double)s.h, y1 + my);
    w.kx = pic.sx / red; w.ky = pic.sy / red; w.ox = pic.ox; w.oy = pic.oy;
    const int gx0 = std::max(0, ifloor((x0 + pic.ox) * w.kx + 1e-6)), gy0 = std::max(0, ifloor((y0 + pic.oy) * w.ky + 1e-6));
    const int gx1 = std::min(pic.w / red, iceil((x1 + pic.ox) * w.kx - 1e-6)), gy1 = std::min(pic.h / red, iceil((y1 + pic.oy) * w.ky - 1e-6));
    if (gx1 - gx0 < 4 || gy1 - gy0 < 4) return false;
    w.gx = gx0; w.gy = gy0; w.W = gx1 - gx0; w.H = gy1 - gy0;
    return true;
}
static void take(const FhPicture& pic, const Win& w, int red, Vf& O) {
    O.assign((size_t)w.W * w.H * 3, 0.f);
    const float n = 1.f / (red * red);
    for (int y = 0; y < w.H * red; y++) {
        const uint8_t* p = pic.rgba + ((size_t)(w.gy * red + y) * pic.w + (size_t)w.gx * red) * 4;
        float* o = &O[(size_t)(y / red) * w.W * 3];
        for (int x = 0; x < w.W; x++, o += 3) for (int k = 0; k < red; k++, p += 4) { o[0] += p[0]; o[1] += p[1]; o[2] += p[2]; }
    }
    if (red > 1) for (float& v : O) v *= n;
}
static FhRect rect_out(const Win& w, const R4& r, int red) { FhRect o; o.x = (w.gx + r.x0) * red; o.y = (w.gy + r.y0) * red; o.w = (r.x1 - r.x0 + 1) * red; o.h = (r.y1 - r.y0 + 1) * red; return o; }
static void cut(const FhPicture& pic, const FhRect& r, std::vector<uint8_t>& b) {
    b.resize((size_t)r.w * r.h * 4);
    for (int y = 0; y < r.h; y++) memcpy(&b[(size_t)y * r.w * 4], pic.rgba + ((size_t)(r.y + y) * pic.w + r.x) * 4, (size_t)r.w * 4);
}

bool FaceHd::build(const FhShape& s, const FhPicture& pic) {
    d_.reset();
    if (!pic.rgba || pic.w < 8 || pic.h < 8 || !(pic.sx > 0.05) || !(pic.sy > 0.05) || s.w < 8 || s.h < 8) return false;
    std::unique_ptr<Impl> d(new Impl);
    const double k = std::max(pic.sx, pic.sy);
    d->hd = k > 1.01; d->red = k > 8.5 ? iceil(k / 8.5) : 1;
    int levels = 0;
    for (double q = k / d->red; q >= 1.9; q /= 2) levels++;
    const std::initializer_list<const std::vector<FhCurve>*> E = { &s.iris, &s.open, &s.lash, &s.brow }, M = { &s.mouth, &s.lipline };          /* the hair does not move: it matters only over the eyes and the brows */
    if (d->hd) {
        if (window_of(s, pic, d->red, E, 8, 9, d->eh.w)) { take(pic, d->eh.w, d->red, d->eh.O); d->eyesOk = d->eh.build(s, levels); }
        if (window_of(s, pic, d->red, M, 14, 12, d->mh.w)) { take(pic, d->mh.w, d->red, d->mh.O); d->mouthOk = d->mh.build(s, levels); }
    } else {
        if (window_of(s, pic, 1, E, 8, 9, d->e.w)) { take(pic, d->e.w, 1, d->e.O); d->eyesOk = d->e.build(s, levels); }
        if (window_of(s, pic, 1, M, 14, 12, d->m.w)) { take(pic, d->m.w, 1, d->m.O); d->mouthOk = d->m.build(s, levels); }
    }
    if (!d->eyesOk && !d->mouthOk) return false;
    d_ = std::move(d);
    if (d_->eyesOk) {
        const Win& w = d_->hd ? d_->eh.w : d_->e.w;
        cut(pic, eyes_rect(), d_->ebytes);
        d_->eU.assign((size_t)w.W * w.H, 0);
        const R4 q[3] = { d_->hd ? d_->eh.eyeR : d_->e.eyeR, d_->hd ? d_->eh.browR : d_->e.browR, d_->hd ? d_->eh.hairR : d_->e.hairR };
        for (const R4& r : q) if (r.ok()) for (int y = r.y0; y <= r.y1; y++) memset(&d_->eU[(size_t)y * w.W + r.x0], 1, (size_t)(r.x1 - r.x0 + 1));
    }
    if (d_->mouthOk) cut(pic, mouth_rect(), d_->mbytes);
    return true;
}

FhRect FaceHd::eyes_rect() const { return !d_ || !d_->eyesOk ? FhRect() : d_->hd ? rect_out(d_->eh.w, d_->eh.all, d_->red) : rect_out(d_->e.w, d_->e.all, 1); }
FhRect FaceHd::mouth_rect() const { return !d_ || !d_->mouthOk ? FhRect() : d_->hd ? rect_out(d_->mh.w, d_->mh.rect, d_->red) : rect_out(d_->m.w, d_->m.rect, 1); }

/* the frame over the picture: only what it really changed (more than 1.5 of 255 in a channel), the rest keeps its bytes */
static void put(const Win& w, const R4& r, int red, const Vf& O, const Vf& buf, const Vb* U, const std::vector<uint8_t>& bytes, uint8_t* out) {
    const int rw = r.x1 - r.x0 + 1, rh = r.y1 - r.y0 + 1;
    memcpy(out, bytes.data(), bytes.size());
    if (red > 1) {                                 /* the calculated change, enlarged; where it is great the frame alone is seen, elsewhere - the picture's own detail */
        std::vector<float> D((size_t)rw * rh * 3, 0.f); Vb on((size_t)rw * rh, 0);
        for (int y = 0; y < rh; y++) for (int x = 0; x < rw; x++) {
            const size_t i = (size_t)(r.y0 + y) * w.W + r.x0 + x, j = (size_t)y * rw + x;
            if (U && !(*U)[i]) continue;
            for (int k = 0; k < 3; k++) D[j * 3 + k] = (float)clampd(buf[i * 3 + k], 0, 255) - O[i * 3 + k];
            on[j] = std::fabs(D[j * 3]) > 1.5f || std::fabs(D[j * 3 + 1]) > 1.5f || std::fabs(D[j * 3 + 2]) > 1.5f;
            if (!on[j]) D[j * 3] = D[j * 3 + 1] = D[j * 3 + 2] = 0;
        }
        const int fw = rw * red; const size_t o0 = (size_t)r.y0 * w.W + r.x0;
        std::vector<int> xa((size_t)fw), xb((size_t)fw); std::vector<float> fx((size_t)fw), rowD((size_t)rw * 3), rowO((size_t)rw * 3);
        for (int X = 0; X < fw; X++) { const float u = (X + .5f) / red - .5f; const int k = ifloor(u); xa[X] = clampi(k, 0, rw - 1) * 3; xb[X] = clampi(k + 1, 0, rw - 1) * 3; fx[X] = u - k; }
        for (int Y = 0; Y < rh * red; Y++) {
            const float v = (Y + .5f) / red - .5f; const int v0 = ifloor(v), ya = clampi(v0, 0, rh - 1), yb = clampi(v0 + 1, 0, rh - 1); const float fy = v - v0;
            int first = rw, last = -1;             /* the part of the row that changes at all */
            for (int x = 0; x < rw; x++) if (on[(size_t)ya * rw + x] | on[(size_t)yb * rw + x]) { if (first == rw) first = x; last = x; }
            if (last < 0) continue;
            first = std::max(0, first - 1); last = std::min(rw - 1, last + 1);
            const float *da = &D[(size_t)ya * rw * 3], *db = &D[(size_t)yb * rw * 3], *oa = &O[(o0 + (size_t)ya * w.W) * 3], *ob = &O[(o0 + (size_t)yb * w.W) * 3];
            for (int x = first * 3; x < (last + 1) * 3; x++) { rowD[x] = da[x] + (db[x] - da[x]) * fy; rowO[x] = oa[x] + (ob[x] - oa[x]) * fy; }
            uint8_t* q = out + ((size_t)Y * fw + (size_t)first * red) * 4;
            for (int X = first * red; X < (last + 1) * red; X++, q += 4) {
                const float *a = &rowD[std::max(first * 3, xa[X])], *b = &rowD[std::min(last * 3, xb[X])]; const float f = fx[X];
                const float d0 = a[0] + (b[0] - a[0]) * f, d1 = a[1] + (b[1] - a[1]) * f, d2 = a[2] + (b[2] - a[2]) * f, n = std::max(std::fabs(d0), std::max(std::fabs(d1), std::fabs(d2)));
                if (n < 0.5f) continue;
                const float t = std::min(1.f, std::max(0.f, (n - 3) / 17)), g = t * t * (3 - 2 * t), d[3] = { d0, d1, d2 }; const float *p = &rowO[std::max(first * 3, xa[X])], *z = &rowO[std::min(last * 3, xb[X])];
                for (int k = 0; k < 3; k++) { const float low = p[k] + (z[k] - p[k]) * f, e = q[k] + d[k] - g * (q[k] - low); q[k] = (uint8_t)(e <= 0 ? 0 : e >= 255 ? 255 : e + .5f); }
            }
        }
        return;
    }
    for (int y = 0; y < rh; y++)
        for (int x = 0; x < rw; x++) {
            const size_t i = (size_t)(r.y0 + y) * w.W + r.x0 + x;
            if (U && !(*U)[i]) continue;
            const float* b = &buf[i * 3]; const float* o = &O[i * 3];
            if (std::fabs((double)b[0] - o[0]) <= 1.5 && std::fabs((double)b[1] - o[1]) <= 1.5 && std::fabs((double)b[2] - o[2]) <= 1.5) continue;
            uint8_t* q = out + ((size_t)y * rw + x) * 4;
            for (int k = 0; k < 3; k++) q[k] = (uint8_t)(b[k] <= 0 ? 0 : b[k] >= 255 ? 255 : (int)(b[k] + .5f));
        }
}

void FaceHd::eyes(const FhEyes& p, uint8_t* rgba) const {
    if (!d_ || !d_->eyesOk) return;
    const Impl& d = *d_; const Eyes& e = d.e; const EyesHd& h = d.eh;
    const bool eyeOn = (d.hd ? h.hasOpen || h.hasIris : e.hasOpen || e.hasIris) && (p.dx != 0 || p.dy != 0 || p.lid > 0 || p.widen > 0 || p.squint > 0 || p.droop > 0 || p.pupil != 1);
    const bool browOn = (d.hd ? h.hasBrow : e.hasBrow) && (p.bIn != 0 || p.bMid != 0 || p.bOut != 0);
    if (!eyeOn && !browOn) { memcpy(rgba, d.ebytes.data(), d.ebytes.size()); return; }
    Vf& buf = d.buf;
    const size_t N = d.eU.size();
    if (d.hd) {
        buf = h.O;
        for (size_t i = 0; i < N; i++) if (d.eU[i]) for (int k = 0; k < 3; k++) buf[i * 3 + k] = h.Pb[i * 3 + k];
        if (eyeOn) h.frame(p, buf, d.eU);
        if (h.hasBrow) h.brow(p, buf, d.eU);
        if (h.hasHair) h.hair(buf, d.eU);
        put(h.w, h.all, d.red, h.O, buf, &d.eU, d.ebytes, rgba);
        return;
    }
    buf = e.O;
    for (size_t i = 0; i < N; i++) if (d.eU[i]) for (int k = 0; k < 3; k++) buf[i * 3 + k] = e.P[i * 3 + k];
    if (e.hasOpen) e.frame(p, buf, d.eU);
    else if (e.hasIris) {                          /* no slit of the eye: the iris simply moves over the white */
        const Win& w = e.w;
        for (int y = std::max(0, e.eyeR.y0 - w.rows(3)); y <= std::min(w.H - 1, e.eyeR.y1 + w.rows(3)); y++)
            for (int x = std::max(0, e.eyeR.x0 - w.cols(3)); x <= std::min(w.W - 1, e.eyeR.x1 + w.cols(3)); x++) {
                const size_t i = (size_t)y * w.W + x;
                if (!d.eU[i]) continue;
                const Smp s = sample_spr(e.irisA, e.irisSpr, w.W, w.H, x - p.dx * w.kx + .5, y - p.dy * w.ky + .5);
                if (s.a <= 0) continue;
                buf[i * 3] = (float)(buf[i * 3] * (1 - s.a) + s.r); buf[i * 3 + 1] = (float)(buf[i * 3 + 1] * (1 - s.a) + s.g); buf[i * 3 + 2] = (float)(buf[i * 3 + 2] * (1 - s.a) + s.b);
            }
    }
    if (e.hasBrow) e.sprite(buf, d.eU, e.browA, e.browSpr, e.browR, &p);
    if (e.hasHair) e.sprite(buf, d.eU, e.hairA, e.hairS, e.hairR, nullptr);
    put(e.w, e.all, 1, e.O, buf, &d.eU, d.ebytes, rgba);
}

void FaceHd::mouth(const FhMouth& m, uint8_t* rgba) const {
    if (!d_ || !d_->mouthOk) return;
    const Impl& d = *d_;
    if (m.jaw == 0 && m.lift == 0 && m.wide == 0 && m.pucker == 0 && m.press == 0 && m.smile == 0) { memcpy(rgba, d.mbytes.data(), d.mbytes.size()); return; }
    Vf& buf = d.buf;
    if (d.hd) { buf = d.mh.O; d.mh.frame(m, buf); put(d.mh.w, d.mh.rect, d.red, d.mh.O, buf, nullptr, d.mbytes, rgba); }
    else { buf = d.m.O; d.m.frame(m, buf); put(d.m.w, d.m.rect, 1, d.m.O, buf, nullptr, d.mbytes, rgba); }
}
