/* dc_fsr.cpp - AMD FSR for the Vulkan raster (28.12.2026), see dc_fsr.h.
 *
 * AMD's loader takes five calls (make, destroy, ask, set, record) and structures that begin with a number of their kind; those used here are declared below, so the game builds without AMD's SDK.
 * Which FSR works is the loader's choice for the card: the newest one it runs (FSR 4 on Radeon RX 6000 and newer, FSR 3.1 on the rest); the log names it. */
#include "dc_fsr.h"

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <float.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace ffx {      /* the arguments of amd_fidelityfx_loader_vk.dll, FSR SDK 2.4.0 */
struct Head { uint64_t type; Head* next; };
struct Size { uint32_t w, h; };
struct Xy { float x, y; };
struct Device { VkDevice dev; VkPhysicalDevice pd; PFN_vkGetDeviceProcAddr proc; };
struct Backend { Head head; Device d; };                                           /* 0x01000003 */
typedef void (*Say)(uint32_t kind, const wchar_t* text);
struct Create { Head head; uint32_t flags; Size render, output; Say say; };        /* 0x00010000 */
struct Built { Head head; uint32_t version; };                                     /* 0x0001000b */
struct Resource { void* image; uint32_t type, format, w, h, depth, mips, flags, usage, state; };
struct Frame {                                                                     /* 0x00010001 */
    Head head; void* cb; Resource color, depth, motion, exposure, reactive, transparent, out; Xy jitter, motionScale; Size render, output;
    bool sharpen; float sharpness, ms, preExposure; bool reset; float zNear, zFar, fovY, toMetres; uint32_t flags;
};
struct Versions { Head head; uint64_t of; void* device; uint64_t* n; uint64_t* ids; const char** names; };      /* 4 */
struct Version { Head head; uint64_t id; const char* name; };                      /* 6 */
struct Override { Head head; uint64_t id; };                                       /* 5 */
static_assert(sizeof(Create) == 48 && sizeof(Resource) == 48 && sizeof(Frame) == 432 && sizeof(Versions) == 56, "as the 64-bit library has them");
struct Memory { uint64_t all, shared; };
struct HowMuch { Head head; Memory* m; };                                          /* 0x00010008 */
enum : uint64_t { HOW_MUCH = 0x00010008u, BACKEND_VK = 0x01000003u, CREATE = 0x00010000u, BUILT = 0x0001000bu, FRAME = 0x00010001u, VERSIONS = 4u, OVERRIDE = 5u, VERSION = 6u };
enum : uint32_t { BUILT_FOR = (4u << 22) | (1u << 12) | 2u };                      /* the SDK these arguments are of: 4.1.2 */
enum : uint32_t { F_DEPTH_INVERTED = 1u << 3, F_DEPTH_INFINITE = 1u << 4, F_AUTO_EXPOSURE = 1u << 5, F_NON_LINEAR = 1u << 8, FRAME_SRGB = 1u << 1 };
enum : uint32_t { TEXTURE_2D = 2, RGBA8 = 10, RG16F = 18, R32F = 28, READ = 1u << 2, WRITE = 1u << 1, FOR_STORAGE = 1u << 1, FOR_DEPTH = 1u << 2 };
typedef uint32_t (*FnCreate)(void** ctx, Head* desc, const void* mem);
typedef uint32_t (*FnDestroy)(void** ctx, const void* mem);
typedef uint32_t (*FnQuery)(void** ctx, Head* desc);
typedef uint32_t (*FnRecord)(void** ctx, const Head* desc);
}

static HMODULE s_lib = nullptr;
static ffx::FnCreate s_create = nullptr; static ffx::FnDestroy s_destroy = nullptr; static ffx::FnQuery s_query = nullptr; static ffx::FnRecord s_record = nullptr;
static ffx::Device s_dev = { VK_NULL_HANDLE, VK_NULL_HANDLE, nullptr };
enum { FSR_KEPT = 2 };
struct Net { void* ctx; int key[5]; unsigned used; char name[32]; double ms; unsigned long long bytes; };
static Net s_net[FSR_KEPT], s_new;                              /* s_new - the one the thread makes */
static int s_at = -1; static unsigned s_clock = 0;              /* the one in work */
static HANDLE s_thread = nullptr;
static int s_ready = 0, s_tried = 0, s_state = 0;
static float s_sharp = -1.f;
static char s_why[256] = "not asked for yet";
static wchar_t s_dir[MAX_PATH] = L"";

static void why(int state, const char* fmt, ...) { s_state = state; va_list a; va_start(a, fmt); vsnprintf(s_why, sizeof s_why, fmt, a); va_end(a); }
static void say(uint32_t kind, const wchar_t* text) { static int n = 0; if (n < 40) { n++; fprintf(stderr, "fsr: %s: %ls\n", kind ? "a warning" : "an error", text ? text : L"?"); } }

static bool have_files(const wchar_t* dir) {
    for (const wchar_t* f : { L"amd_fidelityfx_loader_vk.dll", L"amd_fidelityfx_upscaler_vk.dll" }) {
        wchar_t p[MAX_PATH + 48]; _snwprintf_s(p, _TRUNCATE, L"%ls\\%ls", dir, f);
        const DWORD a = GetFileAttributesW(p);
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) return false;
    }
    return true;
}
static bool find_files(void) {
    static int found = -1; if (found >= 0) return found == 1;
    found = 0;
    if (const char* e = getenv("DC_FSR")) if (*e == '0') { why(-1, "off (DC_FSR=0)"); return false; }
    wchar_t e[MAX_PATH]; const DWORD n = GetModuleFileNameW(nullptr, e, MAX_PATH);
    if (!n || n >= MAX_PATH) { why(-1, "the folder of the game is not known"); return false; }
    if (wchar_t* s = wcsrchr(e, L'\\')) *s = 0;
    wcscpy_s(s_dir, e);
    if (!have_files(s_dir)) { _snwprintf_s(s_dir, _TRUNCATE, L"%ls\\data\\fsr", e); if (!have_files(s_dir)) { why(-1, "its files are not beside the game"); return false; } }
    found = 1;
    return true;
}

int dc_fsr_device(VkPhysicalDevice pd, const char** exts, int cap, int* n, VkPhysicalDeviceFeatures* want, void** first, VkBaseOutStructure** last) {
    *n = 0;
    if (!find_files()) return 0;
    VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(pd, &pr);
    if (pr.apiVersion < VK_API_VERSION_1_2) { why(-2, "the card or its driver has no Vulkan 1.2"); return 0; }
    uint32_t h = 0; vkEnumerateDeviceExtensionProperties(pd, nullptr, &h, nullptr);
    std::vector<VkExtensionProperties> have(h); vkEnumerateDeviceExtensionProperties(pd, nullptr, &h, have.data());
    auto has = [&](const char* name) { for (const auto& e : have) if (!strcmp(e.extensionName, name)) return true; return false; };
    static VkPhysicalDeviceVulkan11Features v11; static VkPhysicalDeviceVulkan12Features v12;
    v11 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES }; v12 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES };
    VkPhysicalDeviceFeatures2 f2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
    f2.pNext = &v11; v11.pNext = &v12;
    VkBaseOutStructure* tail = (VkBaseOutStructure*)&v12;
    /* the structures of the extensions, asked together with the rest: what the card says is what is switched on */
    auto add = [&](const char* name, void* st) { if (*n >= cap || !has(name)) return; exts[(*n)++] = name; tail->pNext = (VkBaseOutStructure*)st; tail = tail->pNext; tail->pNext = nullptr; };
    static VkPhysicalDeviceSubgroupSizeControlFeaturesEXT sg; sg = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES_EXT }; add(VK_EXT_SUBGROUP_SIZE_CONTROL_EXTENSION_NAME, &sg);
#ifdef VK_KHR_shader_integer_dot_product
    static VkPhysicalDeviceShaderIntegerDotProductFeaturesKHR dp; dp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES_KHR }; add(VK_KHR_SHADER_INTEGER_DOT_PRODUCT_EXTENSION_NAME, &dp);
#endif
#ifdef VK_KHR_maintenance4
    static VkPhysicalDeviceMaintenance4FeaturesKHR m4; m4 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_FEATURES_KHR }; add(VK_KHR_MAINTENANCE_4_EXTENSION_NAME, &m4);
#endif
#ifdef VK_KHR_cooperative_matrix
    static VkPhysicalDeviceCooperativeMatrixFeaturesKHR cm; cm = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR }; add(VK_KHR_COOPERATIVE_MATRIX_EXTENSION_NAME, &cm);
#endif
#ifdef VK_KHR_compute_shader_derivatives
    static VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR cd; cd = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR }; add(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME, &cd);      /* FSR 3.1 names it */
#endif
#ifdef VK_EXT_shader_float8
    static VkPhysicalDeviceShaderFloat8FeaturesEXT f8; f8 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT8_FEATURES_EXT }; add(VK_EXT_SHADER_FLOAT8_EXTENSION_NAME, &f8);
#endif
    vkGetPhysicalDeviceFeatures2(pd, &f2);
    const VkPhysicalDeviceFeatures& f = f2.features;
#define TAKE(x) want->x = f.x
    TAKE(shaderInt16); TAKE(shaderInt64); TAKE(shaderFloat64); TAKE(shaderImageGatherExtended); TAKE(shaderStorageImageExtendedFormats);
    TAKE(shaderStorageImageReadWithoutFormat); TAKE(shaderStorageImageWriteWithoutFormat);
    TAKE(shaderUniformBufferArrayDynamicIndexing); TAKE(shaderSampledImageArrayDynamicIndexing); TAKE(shaderStorageBufferArrayDynamicIndexing); TAKE(shaderStorageImageArrayDynamicIndexing);
#undef TAKE
    if (!f.shaderStorageImageWriteWithoutFormat) { *n = 0; why(-2, "the card cannot write pictures of any kind from a shader"); return 0; }
    *first = &v11; *last = tail;
    return 1;
}

int dc_fsr_init(VkPhysicalDevice pd, VkDevice dev) {
    if (s_tried) return s_ready;
    s_tried = 1;
    if (s_state < 0 || !s_dir[0]) return 0;                      /* dc_fsr_device said why */
    wchar_t p[MAX_PATH + 48]; _snwprintf_s(p, _TRUNCATE, L"%ls\\amd_fidelityfx_loader_vk.dll", s_dir);
    s_lib = LoadLibraryExW(p, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!s_lib) { why(-3, "AMD's file does not load (error %lu)", GetLastError()); return 0; }
    s_create = (ffx::FnCreate)GetProcAddress(s_lib, "ffxCreateContext"); s_destroy = (ffx::FnDestroy)GetProcAddress(s_lib, "ffxDestroyContext");
    s_query = (ffx::FnQuery)GetProcAddress(s_lib, "ffxQuery"); s_record = (ffx::FnRecord)GetProcAddress(s_lib, "ffxDispatch");
    if (!s_create || !s_destroy || !s_query || !s_record) { why(-3, "AMD's file is of another kind"); return 0; }
    s_dev = { dev, pd, vkGetDeviceProcAddr };
    uint64_t n = 8, ids[8] = {}; const char* names[8] = {};
    ffx::Versions v{}; v.head.type = ffx::VERSIONS; v.of = ffx::CREATE; v.device = &s_dev; v.n = &n; v.ids = ids; v.names = names;
    const uint32_t r = s_query(nullptr, &v.head);
    if (r || !n) { why(-2, "AMD's library has no FSR for this card (%u)", r); return 0; }
    for (uint64_t i = 0; i < n && i < 8; i++) fprintf(stderr, "fsr: for this card: %s\n", names[i] ? names[i] : "?");
    s_ready = 1; why(1, "ready");
    return 1;
}
int dc_fsr_ready(void) { return s_ready; }
const char* dc_fsr_why(void) { return s_why; }
int dc_fsr_state(void) { return s_state; }

int dc_fsr_render_size(int mode, int outW, int outH, int* w, int* h) {
    static const float K[DLSS_MODES] = { 0.f, 1.f, 1.5f, 1.7f, 2.f, 3.f };      /* AMD's own steps */
    if (!s_ready || mode <= DLSS_OFF || mode >= DLSS_MODES || outW < 64 || outH < 64) return 0;
    *w = (int)((float)outW / K[mode]); *h = (int)((float)outH / K[mode]);
    return 1;
}
static bool is(const Net& n, const int* k) { return n.ctx && !memcmp(n.key, k, sizeof n.key); }
int dc_fsr_need(int mode, int w, int h, int outW, int outH) {
    const int k[5] = { mode, w, h, outW, outH };
    return s_ready && !(s_at >= 0 && is(s_net[s_at], k));
}
static DWORD WINAPI make(void*) {
    LARGE_INTEGER t0, t1, f; QueryPerformanceCounter(&t0);
    const int w = s_new.key[1], h = s_new.key[2], outW = s_new.key[3], outH = s_new.key[4];
    ffx::Backend b{}; b.head.type = ffx::BACKEND_VK; b.d = s_dev;
    ffx::Built v{}; v.head.type = ffx::BUILT; v.head.next = &b.head; v.version = ffx::BUILT_FOR;
    ffx::Create c{}; c.head.type = ffx::CREATE; c.head.next = &v.head; c.render = { (uint32_t)w, (uint32_t)h }; c.output = { (uint32_t)outW, (uint32_t)outH }; c.say = say;
    c.flags = ffx::F_DEPTH_INVERTED | ffx::F_DEPTH_INFINITE | ffx::F_NON_LINEAR;      /* the depth is K / w: nearer is greater, 0 - endlessly far; the colours are those of a screen */
    if (const char* e = getenv("DC_FSR_AUTOEXP")) if (*e == '1') c.flags |= ffx::F_AUTO_EXPOSURE;
    ffx::Override o{};                                             /* DC_FSR_VERSION=<number in the list of the log, from 0> - another FSR than the loader's own choice, to compare */
    if (const char* e = getenv("DC_FSR_VERSION")) {
        uint64_t n = 8, ids[8] = {}; ffx::Versions q{}; q.head.type = ffx::VERSIONS; q.of = ffx::CREATE; q.device = &s_dev; q.n = &n; q.ids = ids; const int i = atoi(e);
        if (!s_query(nullptr, &q.head) && i >= 0 && (uint64_t)i < n) { o.head.type = ffx::OVERRIDE; o.id = ids[i]; b.head.next = &o.head; }
    }
    const uint32_t r = s_create(&s_new.ctx, &c.head, nullptr);
    if (r || !s_new.ctx) { s_new.ctx = nullptr; return r ? r : 1; }
    ffx::Version q{}; q.head.type = ffx::VERSION; ffx::Memory m{}; ffx::HowMuch hm{}; hm.head.type = ffx::HOW_MUCH; hm.m = &m;
    strncpy_s(s_new.name, !s_query(&s_new.ctx, &q.head) && q.name ? q.name : "?", _TRUNCATE);
    s_new.bytes = !s_query(&s_new.ctx, &hm.head) ? m.all : 0;
    QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&f); s_new.ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart;
    return 0;
}
static int s_old = -1;
int dc_fsr_soon(int mode, int w, int h, int outW, int outH) {
    if (!s_ready) return 0;
    const int k[5] = { mode, w, h, outW, outH };
    if (s_thread) {                                                /* AMD's library is not called from two threads at once: till it is done nothing of it works */
        if (WaitForSingleObject(s_thread, 0) != WAIT_OBJECT_0) return 0;
        DWORD r = 0; GetExitCodeThread(s_thread, &r); CloseHandle(s_thread); s_thread = nullptr;
        if (r) { s_ready = 0; why(-3, "it was not made for %dx%d -> %dx%d (%lu)", s_new.key[1], s_new.key[2], s_new.key[3], s_new.key[4], r); fprintf(stderr, "fsr: %s\n", s_why); return 0; }
        fprintf(stderr, "fsr: %s for %dx%d -> %dx%d is ready: %.0f ms on a thread of its own, %.0f MB of video memory\n", s_new.name, s_new.key[1], s_new.key[2], s_new.key[3], s_new.key[4], s_new.ms, (double)s_new.bytes / 1048576.0);
        for (int i = 0; i < FSR_KEPT; i++) if (!s_net[i].ctx) { s_net[i] = s_new; s_net[i].used = ++s_clock; s_new.ctx = nullptr; break; }
    }
    for (int i = 0; i < FSR_KEPT; i++) if (is(s_net[i], k)) { s_at = i; s_net[i].used = ++s_clock; return 1; }
    int room = -1; for (int i = 0; i < FSR_KEPT; i++) if (!s_net[i].ctx) room = i;
    if (room < 0) { s_old = 0; for (int i = 1; i < FSR_KEPT; i++) if (s_net[i].used < s_net[s_old].used) s_old = i; return -1; }
    memset(&s_new, 0, sizeof s_new); memcpy(s_new.key, k, sizeof k);
    s_thread = CreateThread(nullptr, 1 << 20, make, nullptr, 0, nullptr);
    if (!s_thread) { s_ready = 0; why(-3, "no thread for it"); }
    return 0;
}
static void drop(int i) { if (s_net[i].ctx) s_destroy(&s_net[i].ctx, nullptr); memset(&s_net[i], 0, sizeof s_net[i]); if (s_at == i) s_at = -1; }
void dc_fsr_room(void) { if (s_old >= 0) drop(s_old); s_old = -1; }
int dc_fsr_none(void) { if (s_thread) return 0; for (const Net& n : s_net) if (n.ctx) return 0; return 1; }
void dc_fsr_free(void) {
    if (s_thread) { WaitForSingleObject(s_thread, INFINITE); CloseHandle(s_thread); s_thread = nullptr; if (s_new.ctx) { s_destroy(&s_new.ctx, nullptr); s_new.ctx = nullptr; } }
    for (int i = 0; i < FSR_KEPT; i++) drop(i);
}
void dc_fsr_sharp(float v) { s_sharp = v; }
static ffx::Resource res(const DlssImg* i, uint32_t format, uint32_t usage, uint32_t state) {
    ffx::Resource r{}; r.image = (void*)i->img; r.type = ffx::TEXTURE_2D; r.format = format; r.w = (uint32_t)i->w; r.h = (uint32_t)i->h; r.depth = 1; r.mips = 1; r.usage = usage; r.state = state;
    return r;
}
int dc_fsr_run(VkCommandBuffer cb, const DlssImg* color, const DlssImg* depth, const DlssImg* motion, const DlssImg* out, float jx, float jy, int reset, float ms, float nearK, float fovY) {
    if (!s_ready || s_at < 0 || !s_net[s_at].ctx) return 0;
    /* the sharpening pass of the library. FSR 3.1: 0.4 - of 0, 0.2 .. 1 the nearest to the picture drawn in its full size (two rooms, what stands still: mean difference and detail); FSR 4 is given none.
     * DC_FSR_SHARP=<0..1> - this much for any */
    if (s_sharp < -0.5f) { const char* e = getenv("DC_FSR_SHARP"); s_sharp = e ? (float)atof(e) : -0.25f; }
    const float sharp = s_sharp >= 0.f ? s_sharp : s_net[s_at].name[0] == '3' ? 0.4f : 0.f;
    const int* const key = s_net[s_at].key;
    ffx::Frame f{}; f.head.type = ffx::FRAME; f.cb = (void*)cb;
    f.color = res(color, ffx::RGBA8, 0, ffx::READ); f.depth = res(depth, ffx::R32F, ffx::FOR_DEPTH, ffx::READ); f.motion = res(motion, ffx::RG16F, 0, ffx::READ); f.out = res(out, ffx::RGBA8, ffx::FOR_STORAGE, ffx::WRITE);
    f.jitter = { jx, jy }; f.motionScale = { 1.f, 1.f };           /* the motion is in points of the drawn frame already */
    f.render = { (uint32_t)key[1], (uint32_t)key[2] }; f.output = { (uint32_t)key[3], (uint32_t)key[4] };
    f.sharpen = sharp > 0.f; f.sharpness = sharp; f.ms = ms; f.preExposure = 1.f; f.reset = reset != 0;
    f.zNear = FLT_MAX; f.zFar = nearK; f.fovY = fovY; f.toMetres = 0.001f;      /* the greater depth is the nearer: AMD wants the two planes changed over; the game counts in millimetres */
    f.flags = ffx::FRAME_SRGB;
    const uint32_t r = s_record(&s_net[s_at].ctx, &f.head);
    if (r) { s_ready = 0; why(-3, "a frame was refused (%u)", r); return 0; }
    return 1;
}
void dc_fsr_shutdown(void) { dc_fsr_free(); s_ready = 0; }

#else   /* not Windows: AMD gives no library for it */

int dc_fsr_device(VkPhysicalDevice, const char**, int, int* n, VkPhysicalDeviceFeatures*, void**, VkBaseOutStructure**) { *n = 0; return 0; }
int dc_fsr_init(VkPhysicalDevice, VkDevice) { return 0; }
int dc_fsr_ready(void) { return 0; }
const char* dc_fsr_why(void) { return "built without it"; }
int dc_fsr_state(void) { return -1; }
int dc_fsr_render_size(int, int, int, int*, int*) { return 0; }
int dc_fsr_need(int, int, int, int, int) { return 0; }
int dc_fsr_soon(int, int, int, int, int) { return 0; }
void dc_fsr_room(void) {}
int dc_fsr_none(void) { return 0; }
void dc_fsr_sharp(float) {}
int dc_fsr_run(VkCommandBuffer, const DlssImg*, const DlssImg*, const DlssImg*, const DlssImg*, float, float, int, float, float, float) { return 0; }
void dc_fsr_free(void) {}
void dc_fsr_shutdown(void) {}

#endif
