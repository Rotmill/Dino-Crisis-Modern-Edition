/* dc_miniui.h - 28.12.2026: THE FEW SHAPES OF DEAR IMGUI THE PICTURE OF THE GAME IS DRAWN WITH, over SDL.
 *
 * The prompt and the icon of the stun kick (main.cpp dc_kick_*) are drawn in the dev with Dear ImGui, which a release does not carry; till v1.08 the kick worked there without them. Here are the same names with the
 * same meaning for what that code uses, so it is compiled as it is - no second copy of it. A list of triangles a tick; every edge has a rim one point wide that fades out; a line of text is one point of the list
 * (its letters are laid out when it is drawn, dc_reticle.c), so the whole of the icon moves with its points. The list is made by the thread of the game and drawn by whoever shows the picture. */
#ifndef DC_MINIUI_H
#define DC_MINIUI_H
#include <SDL.h>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <vector>
#include "dc_reticle.h"

struct ImVec2 { float x, y; ImVec2() : x(0.f), y(0.f) {} ImVec2(float a, float b) : x(a), y(b) {} };
typedef unsigned int ImU32;
#define IM_COL32(R, G, B, A) (((ImU32)(A) << 24) | ((ImU32)(B) << 16) | ((ImU32)(G) << 8) | (ImU32)(R))
struct ImFont { ImVec2 CalcTextSizeA(float size, float, float, const char* s) const { return ImVec2(dc_osd_text_w(size, s), size); } };
struct ImDrawVert { ImVec2 pos; ImU32 col; int txt; };                 /* txt: 0 - a corner of a triangle, n - the text n-1 of the list from here */
struct ImDrawList {
    struct Vtx { std::vector<ImDrawVert> v; int Size = 0; ImDrawVert& operator[](int i) { return v[(size_t)i]; } void put(const ImDrawVert& q) { v.push_back(q); Size = (int)v.size(); } void clear() { v.clear(); Size = 0; } } VtxBuffer;
    struct Txt { char s[40]; float size; };
    std::vector<Txt> txt;
    void clear() { VtxBuffer.clear(); txt.clear(); }
    void PushClipRect(const ImVec2&, const ImVec2&, bool = false) {}
    void PopClipRect() {}
    void tri(const ImVec2& a, ImU32 ca, const ImVec2& b, ImU32 cb, const ImVec2& c, ImU32 cc) { VtxBuffer.put({ a, ca, 0 }); VtxBuffer.put({ b, cb, 0 }); VtxBuffer.put({ c, cc, 0 }); }
    void quad(const ImVec2& a, const ImVec2& b, ImU32 c0, const ImVec2& c, const ImVec2& d, ImU32 c1) { tri(a, c0, b, c0, c, c1); tri(a, c0, c, c1, d, c1); }      /* a b - the one edge, d c - the other */
    static void norms(const ImVec2* p, int n, std::vector<ImVec2>& o) {   /* outwards, the length that keeps an offset of 1 along both edges */
        float ar = 0.f; for (int i = 0; i < n; i++) { const ImVec2 &a = p[i], &b = p[(i + 1) % n]; ar += a.x * b.y - b.x * a.y; }
        const float s = ar < 0.f ? -1.f : 1.f; std::vector<ImVec2> e((size_t)n); o.resize((size_t)n);
        for (int i = 0; i < n; i++) { const ImVec2 &a = p[i], &b = p[(i + 1) % n]; const float dx = b.x - a.x, dy = b.y - a.y, l = std::sqrt(dx * dx + dy * dy); e[(size_t)i] = l > 1e-6f ? ImVec2(dy / l * s, -dx / l * s) : ImVec2(); }
        for (int i = 0; i < n; i++) {
            const ImVec2 &a = e[(size_t)((i + n - 1) % n)], &b = e[(size_t)i]; float x = (a.x + b.x) * 0.5f, y = (a.y + b.y) * 0.5f; const float d = x * x + y * y; const float k = d > 0.01f ? (1.f / d < 100.f ? 1.f / d : 100.f) : 1.f;
            o[(size_t)i] = ImVec2(x * k, y * k);
        }
    }
    void fill(const ImVec2* p, int n, ImU32 c) {
        if (n < 3 || !(c >> 24)) return;
        std::vector<ImVec2> N, in((size_t)n), out((size_t)n); norms(p, n, N); const ImU32 c0 = c & 0x00FFFFFFu;
        for (int i = 0; i < n; i++) { const ImVec2 &q = p[i], &m = N[(size_t)i]; in[(size_t)i] = ImVec2(q.x - m.x * 0.5f, q.y - m.y * 0.5f); out[(size_t)i] = ImVec2(q.x + m.x * 0.5f, q.y + m.y * 0.5f); }
        for (int i = 2; i < n; i++) tri(in[0], c, in[(size_t)i - 1u], c, in[(size_t)i], c);
        for (int i = 0; i < n; i++) { const size_t a = (size_t)i, b = (size_t)((i + 1) % n); quad(in[a], in[b], c, out[b], out[a], c0); }
    }
    void line(const ImVec2* p, int n, ImU32 c, float th) {             /* closed */
        if (n < 3 || !(c >> 24)) return;
        std::vector<ImVec2> N; norms(p, n, N); const ImU32 c0 = c & 0x00FFFFFFu; const float h = th > 1.f ? (th - 1.f) * 0.5f : 0.f, f = h + 1.f;
        auto at = [&](int i, float d) { return ImVec2(p[i].x + N[(size_t)i].x * d, p[i].y + N[(size_t)i].y * d); };
        for (int i = 0; i < n; i++) { const int j = (i + 1) % n; if (h > 0.f) quad(at(i, -h), at(j, -h), c, at(j, h), at(i, h), c); quad(at(i, h), at(j, h), c, at(j, f), at(i, f), c0); quad(at(i, -h), at(j, -h), c, at(j, -f), at(i, -f), c0); }
    }
    static void ring(const ImVec2& c, float r, int n, std::vector<ImVec2>& o) { o.clear(); for (int i = 0; i < n; i++) { const float a = 6.28318531f * (float)i / (float)n; o.push_back(ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r)); } }
    static void rect(const ImVec2& a, const ImVec2& b, float r, std::vector<ImVec2>& o) {
        o.clear(); const float w = b.x - a.x, h = b.y - a.y; r = std::fmin(r, std::fmin(w, h) * 0.5f - 1.f);
        if (r < 0.5f) { o.push_back(a); o.push_back(ImVec2(b.x, a.y)); o.push_back(b); o.push_back(ImVec2(a.x, b.y)); return; }
        const ImVec2 c[4] = { ImVec2(a.x + r, a.y + r), ImVec2(b.x - r, a.y + r), ImVec2(b.x - r, b.y - r), ImVec2(a.x + r, b.y - r) };
        for (int k = 0; k < 4; k++) for (int i = 0; i <= 5; i++) { const float t = 3.14159265f * (1.f + 0.5f * (float)k + 0.1f * (float)i); o.push_back(ImVec2(c[k].x + std::cos(t) * r, c[k].y + std::sin(t) * r)); }
    }
    void AddTriangleFilled(const ImVec2& a, const ImVec2& b, const ImVec2& c, ImU32 col) { const ImVec2 p[3] = { a, b, c }; fill(p, 3, col); }
    void AddCircleFilled(const ImVec2& c, float r, ImU32 col, int n = 24) { std::vector<ImVec2> p; ring(c, r, n, p); fill(p.data(), (int)p.size(), col); }
    void AddCircle(const ImVec2& c, float r, ImU32 col, int n = 24, float th = 1.f) { std::vector<ImVec2> p; ring(c, r - 0.5f, n, p); line(p.data(), (int)p.size(), col, th); }
    void AddRectFilled(const ImVec2& a, const ImVec2& b, ImU32 col, float r = 0.f) { std::vector<ImVec2> p; rect(a, b, r, p); fill(p.data(), (int)p.size(), col); }
    void AddRect(const ImVec2& a, const ImVec2& b, ImU32 col, float r = 0.f, int = 0, float th = 1.f) { std::vector<ImVec2> p; rect(ImVec2(a.x + 0.5f, a.y + 0.5f), ImVec2(b.x - 0.5f, b.y - 0.5f), r, p); line(p.data(), (int)p.size(), col, th); }
    void AddText(const ImFont*, float size, const ImVec2& at, ImU32 col, const char* s) { Txt t; std::snprintf(t.s, sizeof t.s, "%s", s ? s : ""); t.size = size; txt.push_back(t); VtxBuffer.put({ at, col, (int)txt.size() }); }
};
struct ImGuiIO { ImVec2 DisplaySize = ImVec2(640.f, 480.f); };
namespace ImGui {
    inline ImDrawList& mini_list() { static ImDrawList l; return l; }
    inline int& mini_count() { static int n = 0; return n; }
    inline ImDrawList* GetForegroundDrawList() { return &mini_list(); }
    inline ImFont* GetFont() { static ImFont f; return &f; }
    inline ImGuiIO& GetIO() { static ImGuiIO io; return io; }
    inline int GetFrameCount() { return mini_count(); }
}
static void dc_mini_new(void) { ImGui::mini_list().clear(); ImGui::mini_count()++; }      /* the frame of a tick begins */
static void dc_mini_draw(SDL_Renderer* r) {
    ImDrawList& L = ImGui::mini_list(); if (!r || !L.VtxBuffer.Size) return;
    SDL_BlendMode was = SDL_BLENDMODE_NONE; SDL_GetRenderDrawBlendMode(r, &was); SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    static std::vector<SDL_Vertex> v; v.clear();
    auto put = [&] { if (!v.empty()) SDL_RenderGeometry(r, nullptr, v.data(), (int)v.size(), nullptr, 0); v.clear(); };
    for (int i = 0; i < L.VtxBuffer.Size; i++) {
        const ImDrawVert& q = L.VtxBuffer[i]; const int R = (int)(q.col & 255u), G = (int)((q.col >> 8) & 255u), B = (int)((q.col >> 16) & 255u), A = (int)(q.col >> 24);
        if (q.txt > 0) { put(); if (q.txt <= (int)L.txt.size()) { const ImDrawList::Txt& t = L.txt[(size_t)q.txt - 1u]; dc_osd_text_sized(r, q.pos.x, q.pos.y, t.size, t.s, R, G, B, A); } continue; }
        SDL_Vertex s; s.position.x = q.pos.x; s.position.y = q.pos.y; s.color.r = (Uint8)R; s.color.g = (Uint8)G; s.color.b = (Uint8)B; s.color.a = (Uint8)A; s.tex_coord.x = s.tex_coord.y = 0.f; v.push_back(s);
    }
    put(); SDL_SetRenderDrawBlendMode(r, was);
}
#endif
