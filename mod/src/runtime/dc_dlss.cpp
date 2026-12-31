/* dc_dlss.cpp - NVIDIA DLSS super resolution for the Vulkan raster (24.12.2026), see dc_dlss.h.
 *
 * The SDK's own static library is not used: it only finds _nvngx.dll of the driver (the registry names its folder) and passes the calls on. That is done here, so the game
 * builds with any compiler and carries no NVIDIA code. 28.12.2026: nor are their headers read - what is said to the driver is written down in dc_ngx.h. */
#include "dc_dlss.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>
#include "dc_ngx.h"

/* the id DLSS knows this game by (a custom engine names itself with its own GUID) */
static const char* const PROJECT = "6d1f0a2c-5b0e-4f7b-9c57-dc0e1d1a0510";

static HMODULE s_core = nullptr;
static ngx::FnInit s_initExt = nullptr; static ngx::FnShut s_shut = nullptr; static ngx::FnCaps s_caps = nullptr; static ngx::FnDestroy s_destroy = nullptr;
static ngx::FnCreate s_create = nullptr; static ngx::FnEval s_eval = nullptr; static ngx::FnRelease s_release = nullptr; static ngx::FnExts s_devExt = nullptr;
static ngx::Par* s_par = nullptr;
static ngx::Net* s_net = nullptr;
static VkDevice s_dev = VK_NULL_HANDLE;
static int s_ready = 0, s_tried = 0;
static int s_key[5] = { -1, 0, 0, 0, 0 };
static char s_why[256] = "not asked for yet";
static int s_state = 0;                                         /* dc_dlss_state */
static wchar_t s_dir[MAX_PATH] = L"", s_dir2[MAX_PATH] = L"";
static const wchar_t* s_paths[2] = { s_dir, s_dir2 };

static void why(int state, const char* fmt, ...) { s_state = state; va_list a; va_start(a, fmt); vsnprintf(s_why, sizeof s_why, fmt, a); va_end(a); }

/* the folder of _nvngx.dll: the registry of the driver, three places by its age */
static bool core_dir(wchar_t* out) {
    static const wchar_t* const K[3][2] = { { L"System\\CurrentControlSet\\Services\\nvlddmkm\\Parameters\\NGXCore", L"NGXPath" },
                                            { L"System\\CurrentControlSet\\Services\\nvlddmkm\\NGXCore", L"NGXPath" }, { L"SOFTWARE\\NVIDIA Corporation\\Global\\NGXCore", L"FullPath" } };
    for (const auto& k : K) {
        DWORD n = MAX_PATH * sizeof(wchar_t);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, k[0], k[1], RRF_RT_REG_SZ, nullptr, out, &n) != ERROR_SUCCESS || !out[0]) continue;
        const DWORD a = GetFileAttributesW(out);
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) return true;
    }
    return false;
}
static bool have_file(const wchar_t* dir) {
    wchar_t p[MAX_PATH + 32]; _snwprintf_s(p, _TRUNCATE, L"%ls\\nvngx_dlss.dll", dir);
    const DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
static void dirs(void) {
    if (s_dir[0]) return;
    wchar_t e[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, e, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    if (wchar_t* s = wcsrchr(e, L'\\')) *s = 0;
    wcscpy_s(s_dir, e); _snwprintf_s(s_dir2, _TRUNCATE, L"%ls\\data\\dlss", e);
}
static bool core_load(void) {
    if (s_core) return true;
    static int tried = 0; if (tried) return false; tried = 1;
    if (const char* e = getenv("DC_DLSS")) if (*e == '0') { why(-1, "off (DC_DLSS=0)"); return false; }
    dirs();
    if (!have_file(s_dir) && !have_file(s_dir2)) { why(-1, "nvngx_dlss.dll is not beside the game"); return false; }
    wchar_t d[MAX_PATH] = L"", p[MAX_PATH + 32];
    if (!core_dir(d)) { why(-3, "the driver has no DLSS part (NGXCore)"); return false; }
    for (const wchar_t* f : { L"_nvngx.dll", L"nvngx.dll" }) {
        _snwprintf_s(p, _TRUNCATE, L"%ls\\%ls", d, f);
        if ((s_core = LoadLibraryExW(p, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH)) != nullptr) break;
    }
    if (!s_core) { why(-3, "the driver's DLSS part does not load (error %lu)", GetLastError()); return false; }
    s_initExt = (ngx::FnInit)GetProcAddress(s_core, "NVSDK_NGX_VULKAN_Init_ProjectID_Ext");
    s_shut    = (ngx::FnShut)GetProcAddress(s_core, "NVSDK_NGX_VULKAN_Shutdown1");
    s_caps    = (ngx::FnCaps)GetProcAddress(s_core, "NVSDK_NGX_VULKAN_GetCapabilityParameters");
    s_destroy = (ngx::FnDestroy)GetProcAddress(s_core, "NVSDK_NGX_VULKAN_DestroyParameters");
    s_create  = (ngx::FnCreate)GetProcAddress(s_core, "NVSDK_NGX_VULKAN_CreateFeature1");
    s_eval    = (ngx::FnEval)GetProcAddress(s_core, "NVSDK_NGX_VULKAN_EvaluateFeature");
    s_release = (ngx::FnRelease)GetProcAddress(s_core, "NVSDK_NGX_VULKAN_ReleaseFeature");
    s_devExt  = (ngx::FnExts)GetProcAddress(s_core, "NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements");
    if (!s_initExt || !s_caps || !s_create || !s_eval || !s_release || !s_devExt) { why(-3, "the driver is too old for DLSS through Vulkan - update it"); FreeLibrary(s_core); s_core = nullptr; return false; }
    return true;
}
static void common(ngx::Common& ci) {
    memset(&ci, 0, sizeof ci);
    ci.paths.path = s_paths; ci.paths.n = 2;
    ci.log.level = ngx::LOG_OFF;
}
static const wchar_t* work_dir(void) {                        /* where the driver's part may write its own notes: the temporary folder, not the game's */
    static wchar_t t[MAX_PATH] = L"";
    if (!t[0] && !GetTempPathW(MAX_PATH, t)) wcscpy_s(t, s_dir);
    return t;
}

int dc_dlss_device_exts(VkInstance inst, VkPhysicalDevice pd, const char** out, int cap) {
    VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(pd, &pr);
    if (pr.vendorID != 0x10DE) { why(-2, "the card is not NVIDIA"); return 0; }
    if (!core_load()) { if (s_state == -1 && !strstr(pr.deviceName, "RTX")) s_state = -2; return 0; }      /* no file, and the card would not run it: say the card */
    ngx::Common ci; common(ci);
    ngx::Asks di; memset(&di, 0, sizeof di);
    di.version = ngx::VERSION; di.feature = ngx::SUPER_SAMPLING;
    di.who.kind = ngx::BY_PROJECT;
    di.who.v.project.id = PROJECT; di.who.v.project.engine = ngx::ENGINE_CUSTOM; di.who.v.project.version = "1.0";
    di.dir = work_dir(); di.common = &ci;
    unsigned int n = 0; VkExtensionProperties* x = nullptr;
    const ngx::Res r = s_devExt(inst, pd, &di, &n, &x);
    if (ngx::bad(r)) { why(-3, "the driver refused the list of extensions (0x%08X)", (unsigned)r); return 0; }
    uint32_t h = 0; vkEnumerateDeviceExtensionProperties(pd, nullptr, &h, nullptr);
    std::vector<VkExtensionProperties> have(h); vkEnumerateDeviceExtensionProperties(pd, nullptr, &h, have.data());
    static char names[32][VK_MAX_EXTENSION_NAME_SIZE]; int k = 0;
    for (uint32_t i = 0; i < n && k < cap && k < 32; i++)
        for (const auto& e : have) if (!strcmp(e.extensionName, x[i].extensionName)) { strcpy_s(names[k], x[i].extensionName); out[k] = names[k]; k++; break; }
    return k;
}

int dc_dlss_init(VkInstance inst, VkPhysicalDevice pd, VkDevice dev) {
    if (s_tried) return s_ready;
    s_tried = 1;
    if (!s_core) return 0;                                       /* dc_dlss_device_exts said why */
    ngx::Common ci; common(ci);
    ngx::Res r = s_initExt(PROJECT, ngx::ENGINE_CUSTOM, "1.0", work_dir(), inst, pd, dev, vkGetInstanceProcAddr, vkGetDeviceProcAddr, ngx::VERSION, &ci);
    if (ngx::bad(r)) { why(-3, "the driver's DLSS part did not start (0x%08X)", (unsigned)r); return 0; }
    s_dev = dev;
    r = s_caps(&s_par);
    if (ngx::bad(r) || !s_par) { why(-3, "no answer about DLSS from the driver (0x%08X)", (unsigned)r); return 0; }
    int ok = 0, upd = 0, res = 0; unsigned mj = 0, mn = 0;
    s_par->get("SuperSampling.NeedsUpdatedDriver", &upd); s_par->get("SuperSampling.MinDriverVersionMajor", &mj); s_par->get("SuperSampling.MinDriverVersionMinor", &mn);
    s_par->get("SuperSampling.FeatureInitResult", &res); s_par->get("SuperSampling.Available", &ok);
    if (upd) { why(-3, "DLSS needs a newer driver (%u.%u)", mj, mn); return 0; }
    if (!ok) { why(-2, "the card or the driver has no DLSS (0x%08X)", (unsigned)res); return 0; }
    /* the network by the mode: what NVIDIA gives each mode by itself; DC_DLSS_PRESET=K (or another letter) - one for all, to compare */
    if (const char* e = getenv("DC_DLSS_PRESET")) if (*e >= 'A' && *e <= 'Z') {
        const unsigned p = (unsigned)(*e - 'A' + 1);
        for (const char* n : { "DLSS.Hint.Render.Preset.DLAA", "DLSS.Hint.Render.Preset.Quality", "DLSS.Hint.Render.Preset.Balanced", "DLSS.Hint.Render.Preset.Performance", "DLSS.Hint.Render.Preset.UltraPerformance" }) s_par->put(n, p);
    }
    s_ready = 1; why(1, "ready");
    return 1;
}
int dc_dlss_ready(void) { return s_ready; }
const char* dc_dlss_why(void) { return s_why; }
int dc_dlss_state(void) { return s_state; }

static int quality(int mode) {
    return mode == DLSS_DLAA ? ngx::Q_DLAA : mode == DLSS_QUALITY ? ngx::Q_QUALITY : mode == DLSS_BALANCED ? ngx::Q_BALANCED : mode == DLSS_PERFORMANCE ? ngx::Q_PERFORMANCE : ngx::Q_ULTRA_PERFORMANCE;
}
int dc_dlss_render_size(int mode, int outW, int outH, int* w, int* h) {
    if (!s_ready || mode <= DLSS_OFF || mode >= DLSS_MODES || outW < 64 || outH < 64) return 0;
    if (mode == DLSS_DLAA) { *w = outW; *h = outH; return 1; }
    static int k[3] = { 0, 0, 0 }, v[2] = { 0, 0 };
    if (k[0] == mode && k[1] == outW && k[2] == outH) { *w = v[0]; *h = v[1]; return v[0] > 0; }
    unsigned ow = 0, oh = 0;
    const ngx::Res r = ngx::render_size(s_par, (unsigned)outW, (unsigned)outH, quality(mode), &ow, &oh);
    k[0] = mode; k[1] = outW; k[2] = outH; v[0] = v[1] = 0;
    if (ngx::bad(r) || !ow || !oh) return 0;
    v[0] = *w = (int)ow; v[1] = *h = (int)oh;
    return 1;
}
int dc_dlss_need(int mode, int w, int h, int outW, int outH) {
    return s_ready && !(s_net && s_key[0] == mode && s_key[1] == w && s_key[2] == h && s_key[3] == outW && s_key[4] == outH);
}
void dc_dlss_free(void) { if (s_net) { s_release(s_net); s_net = nullptr; } s_key[0] = -1; }
int dc_dlss_make(VkCommandBuffer cb, int mode, int w, int h, int outW, int outH) {
    if (!s_ready) return 0;
    if (!dc_dlss_need(mode, w, h, outW, outH)) return 1;
    dc_dlss_free();
    ngx::describe_net(s_par, (unsigned)w, (unsigned)h, (unsigned)outW, (unsigned)outH, quality(mode), ngx::F_MOTION_LOW_RES | ngx::F_DEPTH_INVERTED);      /* the depth of the raster is K / w: nearer is greater */
    const ngx::Res r = s_create(s_dev, cb, ngx::SUPER_SAMPLING, s_par, &s_net);
    if (ngx::bad(r) || !s_net) { s_net = nullptr; why(-3, "the network %dx%d -> %dx%d was not made (0x%08X)", w, h, outW, outH, (unsigned)r); return 0; }
    s_key[0] = mode; s_key[1] = w; s_key[2] = h; s_key[3] = outW; s_key[4] = outH;
    return 1;
}
static ngx::Resource res(const DlssImg* i, VkImageAspectFlags a, bool rw) {
    ngx::Resource o; memset(&o, 0, sizeof o); o.r.image.view = i->view; o.r.image.image = i->img; o.r.image.range = { a, 0, 1, 0, 1 }; o.r.image.format = i->fmt; o.r.image.w = (unsigned)i->w; o.r.image.h = (unsigned)i->h; o.rw = rw;
    return o;
}
int dc_dlss_run(VkCommandBuffer cb, const DlssImg* color, const DlssImg* depth, const DlssImg* motion, const DlssImg* bias, const DlssImg* out, float jx, float jy, int reset, float ms) {
    if (!s_ready || !s_net) return 0;
    ngx::Resource rc = res(color, VK_IMAGE_ASPECT_COLOR_BIT, false), rd = res(depth, VK_IMAGE_ASPECT_DEPTH_BIT, false), rm = res(motion, VK_IMAGE_ASPECT_COLOR_BIT, false),
                  ro = res(out, VK_IMAGE_ASPECT_COLOR_BIT, true), rb; if (bias) rb = res(bias, VK_IMAGE_ASPECT_COLOR_BIT, false);
    ngx::Frame f; f.color = &rc; f.depth = &rd; f.motion = &rm; f.bias = bias ? &rb : nullptr; f.out = &ro; f.jx = jx; f.jy = jy; f.ms = ms; f.reset = reset; f.w = (unsigned)s_key[1]; f.h = (unsigned)s_key[2];
    ngx::describe_frame(s_par, f);
    const ngx::Res r = s_eval(cb, s_net, s_par, nullptr);
    if (ngx::bad(r)) { why(-3, "a frame was refused (0x%08X)", (unsigned)r); return 0; }
    return 1;
}
unsigned long long dc_dlss_vram(void) { unsigned long long b = 0; return s_ready && !ngx::bad(ngx::memory(s_par, &b)) ? b : 0; }
void dc_dlss_shutdown(void) {
    dc_dlss_free();
    if (s_par) { s_destroy(s_par); s_par = nullptr; }
    if (s_dev && s_shut) s_shut(s_dev);
    s_ready = 0; s_dev = VK_NULL_HANDLE;
}

#else   /* not Windows */

int dc_dlss_device_exts(VkInstance, VkPhysicalDevice, const char**, int) { return 0; }
int dc_dlss_init(VkInstance, VkPhysicalDevice, VkDevice) { return 0; }
int dc_dlss_ready(void) { return 0; }
const char* dc_dlss_why(void) { return "built without it"; }
int dc_dlss_state(void) { return -1; }
int dc_dlss_render_size(int, int, int, int*, int*) { return 0; }
int dc_dlss_need(int, int, int, int, int) { return 0; }
int dc_dlss_make(VkCommandBuffer, int, int, int, int, int) { return 0; }
int dc_dlss_run(VkCommandBuffer, const DlssImg*, const DlssImg*, const DlssImg*, const DlssImg*, const DlssImg*, float, float, int, float) { return 0; }
void dc_dlss_free(void) {}
void dc_dlss_shutdown(void) {}
unsigned long long dc_dlss_vram(void) { return 0; }

#endif
