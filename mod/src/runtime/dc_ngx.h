/* dc_ngx.h - 28.12.2026: what the game says to NVIDIA's part of the driver (_nvngx.dll) to run DLSS, written down by us.
 *
 * Only what dc_dlss.cpp calls: the shapes of the arguments, the names of the numbers a frame is described by, and the table of the functions of the driver's list of parameters. No file of NVIDIA is read when the
 * game is built, so a release has DLSS whoever builds it, and the player only needs nvngx_dlss.dll.
 *
 * The table: the driver is built with Microsoft's compiler, which lays functions of one name down in the order opposite to the one they are declared in; another compiler (the release is built with Clang) would
 * call the wrong ones, so they are called by their place in the table. Checked against the SDK 310.9.16 with a class of our own (WORKS\WORK_2026-12-28_REL109: vt.cpp, abi.cpp). */
#ifndef DC_NGX_H
#define DC_NGX_H
#include <vulkan/vulkan.h>
#include <string.h>

namespace ngx {
typedef unsigned int Res;
inline bool bad(Res r) { return (r & 0xFFF00000u) == 0xBAD00000u; }
enum : unsigned int { R_OLD = 0xBAD0000Cu };                                  /* the file of the network is too old to answer */
enum { VERSION = 0x15, SUPER_SAMPLING = 1, BY_PROJECT = 1, ENGINE_CUSTOM = 0, LOG_OFF = 0 };
enum { Q_PERFORMANCE = 0, Q_BALANCED = 1, Q_QUALITY = 2, Q_ULTRA_PERFORMANCE = 3, Q_DLAA = 5 };
enum { F_MOTION_LOW_RES = 1 << 1, F_DEPTH_INVERTED = 1 << 3 };

struct Paths { const wchar_t* const* path; unsigned int n; };
struct Log { void* fn; int level; bool alone; };
struct Common { Paths paths; void* inner; Log log; };
struct Project { const char* id; int engine; const char* version; };
struct Who { int kind; union { Project project; unsigned long long app; } v; };
struct Asks { int version, feature; Who who; const wchar_t* dir; const Common* common; };
struct Image { VkImageView view; VkImage image; VkImageSubresourceRange range; VkFormat format; unsigned int w, h; };
struct Buffer { VkBuffer buffer; unsigned int bytes; };
struct Resource { union { Image image; Buffer buffer; } r; int kind; bool rw; };      /* kind 0 - a picture */
struct Net;                                                            /* a network made */
struct Par {                                                           /* the driver's list of parameters */
    void* const* t;
    void put(const char* n, void* v)               { ((void (*)(Par*, const char*, void*))t[0])(this, n, v); }
    void put(const char* n, int v)                 { ((void (*)(Par*, const char*, int))t[3])(this, n, v); }
    void put(const char* n, unsigned int v)        { ((void (*)(Par*, const char*, unsigned int))t[4])(this, n, v); }
    void put(const char* n, float v)               { ((void (*)(Par*, const char*, float))t[6])(this, n, v); }
    Res  get(const char* n, void** v)              { return ((Res (*)(const Par*, const char*, void**))t[8])(this, n, v); }
    Res  get(const char* n, int* v)                { return ((Res (*)(const Par*, const char*, int*))t[11])(this, n, v); }
    Res  get(const char* n, unsigned int* v)       { return ((Res (*)(const Par*, const char*, unsigned int*))t[12])(this, n, v); }
    Res  get(const char* n, unsigned long long* v) { return ((Res (*)(const Par*, const char*, unsigned long long*))t[15])(this, n, v); }
};
typedef Res (*FnInit)(const char* project, int engine, const char* engineVersion, const wchar_t* dir, VkInstance, VkPhysicalDevice, VkDevice, PFN_vkGetInstanceProcAddr, PFN_vkGetDeviceProcAddr, int version, const Common*);
typedef Res (*FnShut)(VkDevice);
typedef Res (*FnCaps)(Par**);
typedef Res (*FnDestroy)(Par*);
typedef Res (*FnCreate)(VkDevice, VkCommandBuffer, int feature, Par*, Net**);
typedef Res (*FnEval)(VkCommandBuffer, const Net*, const Par*, void* progress);
typedef Res (*FnRelease)(Net*);
typedef Res (*FnExts)(VkInstance, VkPhysicalDevice, const Asks*, unsigned int* n, VkExtensionProperties**);
typedef Res (*FnAsk)(Par*);                                            /* the network's own answers: the size to draw in, the memory */

/* the size to draw in for a mode of quality */
inline Res render_size(Par* p, unsigned int outW, unsigned int outH, int quality, unsigned int* w, unsigned int* h) {
    void* f = nullptr; p->get("DLSSOptimalSettingsCallback", &f); if (!f) return R_OLD;
    p->put("Width", outW); p->put("Height", outH); p->put("PerfQualityValue", quality); p->put("RTXValue", 0);
    const Res r = ((FnAsk)f)(p); if (bad(r)) return r;
    p->get("OutWidth", w); p->get("OutHeight", h); return r;
}
inline Res memory(Par* p, unsigned long long* bytes) {
    void* f = nullptr; p->get("DLSSGetStatsCallback", &f); if (!f) return R_OLD;
    const Res r = ((FnAsk)f)(p); if (!bad(r)) p->get("SizeInBytes", bytes);
    return r;
}
inline void describe_net(Par* p, unsigned int w, unsigned int h, unsigned int outW, unsigned int outH, int quality, int flags) {
    p->put("CreationNodeMask", 1u); p->put("VisibilityNodeMask", 1u); p->put("Width", w); p->put("Height", h); p->put("OutWidth", outW); p->put("OutHeight", outH);
    p->put("PerfQualityValue", quality); p->put("DLSS.Feature.Create.Flags", flags); p->put("DLSS.Enable.Output.Subrects", 0);
}
struct Frame { Resource *color, *depth, *motion, *bias, *out; float jx, jy, ms; int reset; unsigned int w, h; };
inline void describe_frame(Par* p, const Frame& f) {
    static const char* const none[] = { "TransparencyMask", "ExposureTexture" };
    static const char* const zero[] = { "DLSS.Input.Color.Subrect.Base.X", "DLSS.Input.Color.Subrect.Base.Y", "DLSS.Input.Depth.Subrect.Base.X", "DLSS.Input.Depth.Subrect.Base.Y", "DLSS.Input.MV.Subrect.Base.X",
        "DLSS.Input.MV.Subrect.Base.Y", "DLSS.Input.Translucency.Subrect.Base.X", "DLSS.Input.Translucency.Subrect.Base.Y", "DLSS.Input.Bias.Current.Color.Subrect.Base.X", "DLSS.Input.Bias.Current.Color.Subrect.Base.Y",
        "DLSS.Output.Subrect.Base.X", "DLSS.Output.Subrect.Base.Y", "TonemapperType" };
    p->put("Color", (void*)f.color); p->put("Output", (void*)f.out); p->put("Depth", (void*)f.depth); p->put("MotionVectors", (void*)f.motion); p->put("DLSS.Input.Bias.Current.Color.Mask", (void*)f.bias);
    for (const char* n : none) p->put(n, (void*)nullptr);
    p->put("Jitter.Offset.X", f.jx); p->put("Jitter.Offset.Y", f.jy); p->put("Sharpness", 0.f); p->put("Reset", f.reset ? 1 : 0); p->put("MV.Scale.X", 1.f); p->put("MV.Scale.Y", 1.f);
    p->put("FrameTimeDeltaInMsec", f.ms); for (const char* n : zero) p->put(n, 0u);
    p->put("DLSS.Render.Subrect.Dimensions.Width", f.w); p->put("DLSS.Render.Subrect.Dimensions.Height", f.h); p->put("DLSS.Pre.Exposure", 1.f); p->put("DLSS.Exposure.Scale", 1.f);
    p->put("DLSS.Indicator.Invert.X.Axis", 0); p->put("DLSS.Indicator.Invert.Y.Axis", 0);
}
}      /* namespace ngx */
#endif
