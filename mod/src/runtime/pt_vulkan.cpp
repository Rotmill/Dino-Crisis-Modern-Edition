// pt_vulkan.cpp - the shared Vulkan core of the GPU raster (gpu_vk_raster.cpp): device bring-up, command and
// buffer helpers, the 1x VRAM image and its upload, the GPU lock. Ported from KF2_PT; until 18.10.2026 the file
// also held the hardware path tracer (F5), removed together with it. API is extern "C" (ptvk_core.h).
#define _CRT_SECURE_NO_WARNINGS
#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
/* 13.12.2026 (Linux, PR 27 by ariusxi): the few Win32 calls of this file over POSIX and the C++ library - the GPU lock
 * (SRWLOCK) as a std::mutex, the lost flag through InterlockedExchange of dc_win32_posix.h. Windows keeps its own. */
#include "dc_platform.h"
#include <mutex>
typedef std::mutex SRWLOCK;
#define SRWLOCK_INIT {}
static inline void AcquireSRWLockExclusive(SRWLOCK* l) { l->lock(); }
static inline void ReleaseSRWLockExclusive(SRWLOCK* l) { l->unlock(); }
#endif
#include <vulkan/vulkan.h>
#include "dc_dlss.h"
#include "dc_fsr.h"

#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cstdlib>
#include <vector>
#include <atomic>
/* 10.10.2026: math.h явно - для Clang (libc++ не тянет его сам, как заголовки MSVC) */
#include <math.h>

// ---------------- Module state ----------------
static bool             s_vkReady = false;
static bool             s_vkTried = false;
static VkInstance       s_instance = VK_NULL_HANDLE;
extern "C" { int g_vk_conservative = 0; }
extern "C" { int g_vk_nonuniform_tex = 0; }   /* 05.10: массив текстур с номером из вершины (подмена текстур из mods) */
extern "C" { int g_vk_layer_out = 0; }        /* 20.12: VK_EXT_shader_viewport_index_layer - слой массива из вершинного шейдера */
extern "C" { int g_vk_d3d11_share = 0; }      /* 09.10: общая с Direct3D 11 текстура (VK_KHR_external_memory_win32 + keyed mutex) */
static VkPhysicalDevice s_phys     = VK_NULL_HANDLE;
static VkDevice         s_device   = VK_NULL_HANDLE;
static VkQueue          s_queue    = VK_NULL_HANDLE;
static uint32_t         s_queueFamily = 0;

struct VkBuf { VkBuffer buf = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; void* map = nullptr; };

/* 10.10: почему устройство не поднялось и на какой видеокарте - для окна игроку (main.cpp dc_renderer_fail_notice): в
 * релизе журнала нет, и у друга игрока игра молча показала родную картинку PS1 */
static char s_vkErr[200] = "";
static char s_vkDev[128] = "";
extern "C" const char* ptvk_last_error(void) { return s_vkErr; }
extern "C" const char* ptvk_device_name(void) { return s_vkDev; }
/* 24.10.2026: выбранная видеокарта - встроенная (main.cpp gfx_autolow_tick: настройки ниже для слабой видеокарты) */
static int s_vkIntegrated = 0;
extern "C" int ptvk_device_integrated(void) { return s_vkIntegrated; }
/* 24.10.2026: производитель выбранной видеокарты (PCI: 0x8086 Intel, 0x10DE NVIDIA, 0x1002 AMD) - main.cpp dsh_prepare */
static uint32_t s_vkVendor = 0;
extern "C" unsigned ptvk_device_vendor(void) { return s_vkVendor; }
/* 30.10.2026 (GitHub #16, Steam Deck): драйвер выбранной видеокарты (VkDriverId: 3 - Mesa RADV; 0 - неизвестен, Vulkan ниже
 * 1.2) - gpu_vk_raster.cpp ms_radv_fix */
static uint32_t s_vkDriverId = 0;
extern "C" unsigned ptvk_device_driver_id(void) { return s_vkDriverId; }
/* 24.10.2026: видеопамять (VK_EXT_memory_budget, если есть): сколько занято игрой и сколько ей даёт система в кучах своей памяти
 * видеокарты (DEVICE_LOCAL), и их размер. У встроенной своей памяти бывает 512 МБ: сверх неё система гоняет образы туда-обратно,
 * и всё встаёт (игрок: со сглаживанием на встроенной Radeon игра на 20 % скорости). 1 - занято и бюджет известны, 0 - только размер. */
static int s_vkBudget = 0;
extern "C" int ptvk_vram_usage(double* used_mb, double* budget_mb, double* heap_mb) {
    *used_mb = *budget_mb = *heap_mb = 0.0;
    if (!s_phys) return 0;
    VkPhysicalDeviceMemoryBudgetPropertiesEXT b{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT };
    VkPhysicalDeviceMemoryProperties2 mp{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2 };
    if (s_vkBudget) mp.pNext = &b;
    vkGetPhysicalDeviceMemoryProperties2(s_phys, &mp);
    for (uint32_t i = 0; i < mp.memoryProperties.memoryHeapCount && i < VK_MAX_MEMORY_HEAPS; i++) {
        if (!(mp.memoryProperties.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) continue;
        *heap_mb += (double)mp.memoryProperties.memoryHeaps[i].size / 1048576.0;
        if (s_vkBudget) { *used_mb += (double)b.heapUsage[i] / 1048576.0; *budget_mb += (double)b.heapBudget[i] / 1048576.0; }
    }
    return s_vkBudget;
}
/* 10.10: LUID видеокарты Vulkan - main.cpp сверяет его с видеокартой Direct3D 11 перед общей текстурой кадра: на ноутбуке
 * с двумя видеокартами Vulkan берёт дискретную, а вывод мог встать на встроенную */
static unsigned char s_vkLuid[8];
static bool s_vkLuidValid = false;
extern "C" int ptvk_device_luid(unsigned char* out8) {
    if (!s_vkLuidValid) return 0;
    memcpy(out8, s_vkLuid, 8);
    return 1;
}

extern "C" int dc_diag_log(void);   /* dc_boot.c: DC_DIAG_LOG, off in a release */
static FILE* s_log = nullptr;
static void vlog(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    if (s_log) { vfprintf(s_log, fmt, ap); fflush(s_log); }
    va_end(ap);
}

static VkDebugUtilsMessengerEXT s_dbgMsgr = VK_NULL_HANDLE;
static VKAPI_ATTR VkBool32 VKAPI_CALL dbgCb(
    VkDebugUtilsMessageSeverityFlagBitsEXT sev, VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT* d, void*) {
    if (sev >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) vlog("[VK-DBG] %s\n", d->pMessage);
    return VK_FALSE;
}

/* 22.12.2026 (fork, speed; a player's log, i3-7100U + HD 620): the depth test, the depth write and its comparison are set by the command buffer,
 * not baked into the pipeline (gpu_vk_raster.cpp rp_few_on): the raster's pipelines that differ only in them are one. Core in Vulkan 1.3,
 * VK_EXT_extended_dynamic_state on 1.2 and older. Without it the pipelines stay as they were. */
int g_vk_dyndepth = 0;
PFN_vkCmdSetDepthTestEnable  g_vkSetDepthTest  = nullptr;
PFN_vkCmdSetDepthWriteEnable g_vkSetDepthWrite = nullptr;
PFN_vkCmdSetDepthCompareOp   g_vkSetDepthOp    = nullptr;

/* 23.12.2026 (the player: "is it possible now to add path tracing as an option? ... clean, without the noise"): rays for what is alive (gpu_vk_rt.inl).
 * 1 - the device came up with acceleration structures and ray queries. A card without them, or DC_RT=0 - the device as before */
extern "C" { int g_vk_rt = 0; }
#ifndef DCME_RELEASE
/* 28.12.2026: WHAT THE CARD WAS LOST ON (dev only). The bot lost it once in about 450 windows of an item, and nothing told on what. The driver keeps the address a shader faulted at (VK_EXT_device_fault) and tells the
 * address of every picture and buffer when it gets memory and when it gives it back (VK_EXT_device_address_binding_report): the journal names whose memory it is - a picture of now, or one that is gone and how long ago.
 * And the last passes the card began and ended (VK_AMD_buffer_marker: the card writes the number of a pass into a small buffer when it comes to it and when all before it is done). Measured: no difference in speed (ST503, Full + DLSS: 444..453
 * pictures a second with it and without). DC_VK_FAULT=1 - without the passes, 0 - none of it */
static int s_ftWant = -1, s_ftInst = 0, s_ftHave = 0;
static PFN_vkGetDeviceFaultInfoEXT s_ftInfo = nullptr;
static PFN_vkSetDebugUtilsObjectNameEXT s_ftName = nullptr;
static PFN_vkCmdWriteBufferMarkerAMD s_ftMark = nullptr;
static VkBuf s_ftMb; static const char* s_ftMk[4096]; static std::atomic<uint32_t> s_ftMn{ 1 };
static bool createBuf(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, VkBuf& out);
struct FtAt { uint64_t at, size; unsigned long long t; int gone; char name[92]; };
static FtAt s_ft[16384];
static std::atomic<uint32_t> s_ftN{ 0 };
static int ft_want(void) { if (s_ftWant < 0) { const char* e = getenv("DC_VK_FAULT"); s_ftWant = e && *e ? atoi(e) : 2; } return s_ftWant; }
static VKAPI_ATTR VkBool32 VKAPI_CALL ft_cb(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* d, void*) {
    for (const VkBaseInStructure* p = (const VkBaseInStructure*)d->pNext; p; p = p->pNext) {
        if (p->sType != VK_STRUCTURE_TYPE_DEVICE_ADDRESS_BINDING_CALLBACK_DATA_EXT) continue;
        const VkDeviceAddressBindingCallbackDataEXT* b = (const VkDeviceAddressBindingCallbackDataEXT*)p;
        const VkDebugUtilsObjectNameInfoEXT* o = d->objectCount ? d->pObjects : nullptr;
        if (o && o->objectType == VK_OBJECT_TYPE_DEVICE_MEMORY) continue;      /* the memory under them: told twice more */
        FtAt& r = s_ft[s_ftN.fetch_add(1) & 16383u];
        r.at = b->baseAddress; r.size = b->size; r.t = GetTickCount64(); r.gone = b->bindingType == VK_DEVICE_ADDRESS_BINDING_TYPE_UNBIND_EXT;
        if (o && o->pObjectName) snprintf(r.name, sizeof r.name, "%s", o->pObjectName);
        else snprintf(r.name, sizeof r.name, "%s without a name, number %llX (of DLSS or of the driver)", !o ? "something" : o->objectType == VK_OBJECT_TYPE_IMAGE ? "a picture" : o->objectType == VK_OBJECT_TYPE_BUFFER ? "a buffer" : "something", o ? (unsigned long long)o->objectHandle : 0ull);
    }
    return VK_FALSE;
}
static VkDebugUtilsMessengerEXT s_ftMsgr = VK_NULL_HANDLE;
static void ft_instance(void) {
    if (!s_ftInst) return;
    PFN_vkCreateDebugUtilsMessengerEXT mk = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(s_instance, "vkCreateDebugUtilsMessengerEXT");
    VkDebugUtilsMessengerCreateInfoEXT ci{ VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
    ci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT; ci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_DEVICE_ADDRESS_BINDING_BIT_EXT; ci.pfnUserCallback = ft_cb;
    if (!mk || mk(s_instance, &ci, nullptr, &s_ftMsgr) != VK_SUCCESS) s_ftMsgr = VK_NULL_HANDLE;
}
/* the extensions of the device and their features; 1 - the address of a fault, 2 - the addresses of what is in memory, 4 - the marks between the passes */
static int ft_device(std::vector<const char*>& X, VkPhysicalDeviceFaultFeaturesEXT* f, VkPhysicalDeviceAddressBindingReportFeaturesEXT* a) {
    if (ft_want() <= 0) return 0;
    uint32_t n = 0; vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> P(n); vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &n, P.data());
    int have = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (!strcmp(P[i].extensionName, VK_EXT_DEVICE_FAULT_EXTENSION_NAME)) have |= 1;
        if (s_ftMsgr && !strcmp(P[i].extensionName, VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME)) have |= 2;
        if (ft_want() >= 2 && !strcmp(P[i].extensionName, VK_AMD_BUFFER_MARKER_EXTENSION_NAME)) have |= 4;
    }
    if (!(have & 1)) return s_ftHave = 0;
    VkPhysicalDeviceFeatures2 q{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 }; q.pNext = f; if (have & 2) f->pNext = a;
    vkGetPhysicalDeviceFeatures2(s_phys, &q); f->pNext = nullptr; a->pNext = nullptr; f->deviceFaultVendorBinary = VK_FALSE;
    if (!f->deviceFault) return s_ftHave = 0;
    if (!a->reportAddressBinding) have &= ~2;
    const char* nm[3] = { VK_EXT_DEVICE_FAULT_EXTENSION_NAME, VK_EXT_DEVICE_ADDRESS_BINDING_REPORT_EXTENSION_NAME, VK_AMD_BUFFER_MARKER_EXTENSION_NAME };
    for (int i = 0; i < 3; i++) { bool in = !(have >> i & 1); for (const char* d : X) in = in || !strcmp(d, nm[i]); if (!in) X.push_back(nm[i]); }
    return s_ftHave = have;
}
static void ft_ready(void) {
    if (s_ftHave & 1) s_ftInfo = (PFN_vkGetDeviceFaultInfoEXT)vkGetDeviceProcAddr(s_device, "vkGetDeviceFaultInfoEXT");
    if (s_ftHave & 2) s_ftName = (PFN_vkSetDebugUtilsObjectNameEXT)vkGetInstanceProcAddr(s_instance, "vkSetDebugUtilsObjectNameEXT");
    if ((s_ftHave & 4) && createBuf(64, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, s_ftMb) && s_ftMb.map) { memset(s_ftMb.map, 0, 64); s_ftMark = (PFN_vkCmdWriteBufferMarkerAMD)vkGetDeviceProcAddr(s_device, "vkCmdWriteBufferMarkerAMD"); }
    fprintf(stderr, "render: if the card is lost, the journal names the address %s, whose memory it is %s, the last passes %s (DC_VK_FAULT=%d)\n",
            s_ftInfo ? "yes" : "no", s_ftName ? "yes" : "no", s_ftMark ? "yes" : "no", ft_want());
}
static void ft_name(VkObjectType t, uint64_t h, const char* s) {
    if (!s_ftName) return;
    VkDebugUtilsObjectNameInfoEXT n{ VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT }; n.objectType = t; n.objectHandle = h; n.pObjectName = s;
    s_ftName(s_device, &n);
}
extern "C" VkResult ptvk_named_image(VkResult r, const VkImageCreateInfo* ci, const VkImage* o, int line) {
    if (r != VK_SUCCESS || !s_ftName) return r;
    char s[92]; snprintf(s, sizeof s, "picture %ux%u x%u, format %d, %dx, use %X, line %d", ci->extent.width, ci->extent.height, ci->arrayLayers, (int)ci->format, (int)ci->samples, (unsigned)ci->usage, line);
    ft_name(VK_OBJECT_TYPE_IMAGE, (uint64_t)*o, s); return r;
}
extern "C" VkResult ptvk_named_buffer(VkResult r, const VkBufferCreateInfo* ci, const VkBuffer* o, int line) {
    if (r != VK_SUCCESS || !s_ftName) return r;
    char s[92]; snprintf(s, sizeof s, "buffer of %llu bytes, use %X, line %d", (unsigned long long)ci->size, (unsigned)ci->usage, line);
    ft_name(VK_OBJECT_TYPE_BUFFER, (uint64_t)*o, s); return r;
}
extern "C" void ptvk_mark(VkCommandBuffer cb, const char* what) {
    if (!s_ftMark) return;
    uint32_t n = s_ftMn.fetch_add(1); if (!n) n = s_ftMn.fetch_add(1); s_ftMk[n & 4095u] = what;
    s_ftMark(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, s_ftMb.buf, 0, n); s_ftMark(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, s_ftMb.buf, 4, n);
}
static void ft_report(void) {
    if (!s_ftInfo || !s_device) return;
    if (s_ftMark) {                                      /* the number stands at the beginning of a pass: written at the top - the card has come to it, at the bottom - all before it is done */
        const uint32_t* m = (const uint32_t*)s_ftMb.map, up = m[0], lo = m[1], last = s_ftMn.load() - 1u;
        fprintf(stderr, "lost: done is all before \"%s\", the card has come as far as \"%s\"; %u passes were written after that\n", lo && s_ftMk[lo & 4095u] ? s_ftMk[lo & 4095u] : "?", up && s_ftMk[up & 4095u] ? s_ftMk[up & 4095u] : "?", last - up);
        for (uint32_t k = lo, i = 0; lo && k != up + 1u && i < 16u; k++, i++) fprintf(stderr, "lost:    not done: %s\n", s_ftMk[k & 4095u] ? s_ftMk[k & 4095u] : "?");
    }
    VkDeviceFaultCountsEXT c{ VK_STRUCTURE_TYPE_DEVICE_FAULT_COUNTS_EXT };
    const VkResult r0 = s_ftInfo(s_device, &c, nullptr);
    if (r0 != VK_SUCCESS && r0 != VK_INCOMPLETE) { fprintf(stderr, "lost: the driver tells nothing of the fault (%d)\n", (int)r0); fflush(stderr); return; }
    std::vector<VkDeviceFaultAddressInfoEXT> A(c.addressInfoCount + 1u); std::vector<VkDeviceFaultVendorInfoEXT> V(c.vendorInfoCount + 1u);
    VkDeviceFaultInfoEXT f{ VK_STRUCTURE_TYPE_DEVICE_FAULT_INFO_EXT }; f.pAddressInfos = A.data(); f.pVendorInfos = V.data(); c.vendorBinarySize = 0;
    const VkResult r1 = s_ftInfo(s_device, &c, &f);
    const uint32_t n = s_ftN.load(), from = n > 16384u ? n - 16384u : 0u; const unsigned long long now = GetTickCount64();
    fprintf(stderr, "lost: the driver's own words: \"%s\" (%d); addresses %u, notes %u; %u gifts and returns of memory are known\n", f.description, (int)r1, c.addressInfoCount, c.vendorInfoCount, n);
    static const char* const K[7] = { "no address", "a READ of memory that is not there", "a WRITE to memory that is not there", "code run where it must not", "the shader stood at (unknown)", "the shader stood at (wrong place)", "the shader stood at" };
    for (uint32_t i = 0; i < c.addressInfoCount && i < 24u; i++) {
        const VkDeviceFaultAddressInfoEXT& a = A[i]; const uint64_t p = a.addressPrecision ? a.addressPrecision : 1u, lo = a.reportedAddress & ~(p - 1u), hi = lo + p;
        fprintf(stderr, "lost: %s: 0x%llX, to within %llu bytes\n", (unsigned)a.addressType < 7u ? K[(int)a.addressType] : "?", (unsigned long long)a.reportedAddress, (unsigned long long)p);
        int said = 0;
        for (uint32_t k = n; k > from && said < 8; k--) {
            const FtAt& e = s_ft[(k - 1u) & 16383u];
            if (e.at >= hi || e.at + e.size <= lo) continue;
            said++; fprintf(stderr, "lost:    %s %llu ms before: %s; %lld bytes from its beginning, of %llu\n", e.gone ? "GONE" : "came", now - e.t, e.name, (long long)(a.reportedAddress - e.at), (unsigned long long)e.size);
        }
        if (!said) fprintf(stderr, "lost:    nobody's memory that is known here\n");
    }
    for (uint32_t i = 0; i < c.vendorInfoCount && i < 24u; i++) fprintf(stderr, "lost: a note of the driver: %s, code %llX, data %llX\n", V[i].description, (unsigned long long)V[i].vendorFaultCode, (unsigned long long)V[i].vendorFaultData);
    for (uint32_t k = n, said = 0; k > from && said < 14u; k--, said++) { const FtAt& e = s_ft[(k - 1u) & 16383u]; fprintf(stderr, "lost: the last in memory: %llu ms before, %s, 0x%llX, %llu bytes, %s\n", now - e.t, e.gone ? "gone" : "came", (unsigned long long)e.at, (unsigned long long)e.size, e.name); }
    fflush(stderr);
}
#endif
extern "C" int ptvk_init(void)
{
    if (s_vkTried) return s_vkReady ? 1 : 0;
    s_vkTried = true;
    s_log = dc_diag_log() ? fopen("pt_vk.txt", "w") : nullptr;
    vlog("[VK] DC PT: device bring-up\n");

    VkApplicationInfo app{ VK_STRUCTURE_TYPE_APPLICATION_INFO };
    app.pApplicationName = "DinoCrisis PT";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ici{ VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    ici.pApplicationInfo = &app;
    const char* wantLayer = "VK_LAYER_KHRONOS_validation";
    const char* dbgExt = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    bool haveValidation = false;
    if (getenv("PSX_VK_VALIDATION")) {
        uint32_t lc = 0; vkEnumerateInstanceLayerProperties(&lc, nullptr);
        std::vector<VkLayerProperties> layers(lc); vkEnumerateInstanceLayerProperties(&lc, layers.data());
        for (auto& l : layers) if (!strcmp(l.layerName, wantLayer)) haveValidation = true;
    }
    if (haveValidation) {
        ici.enabledLayerCount = 1; ici.ppEnabledLayerNames = &wantLayer;
        ici.enabledExtensionCount = 1; ici.ppEnabledExtensionNames = &dbgExt;
        vlog("[VK] validation ON (PSX_VK_VALIDATION)\n");
    }
#ifndef DCME_RELEASE
    if (ft_want() > 0) {                                 /* 28.12.2026: the addresses of what is in memory come by its messages */
        uint32_t n = 0; vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
        std::vector<VkExtensionProperties> P(n); vkEnumerateInstanceExtensionProperties(nullptr, &n, P.data());
        for (uint32_t i = 0; i < n; i++) if (!strcmp(P[i].extensionName, dbgExt)) s_ftInst = 1;
        if (s_ftInst) { ici.enabledExtensionCount = 1; ici.ppEnabledExtensionNames = &dbgExt; }
    }
#endif
    if (vkCreateInstance(&ici, nullptr, &s_instance) != VK_SUCCESS) {
        snprintf(s_vkErr, sizeof s_vkErr, "no Vulkan driver (vkCreateInstance failed)");
        vlog("[VK] vkCreateInstance FAILED\n"); return 0;
    }
#ifndef DCME_RELEASE
    ft_instance();
#endif
    if (haveValidation) {
        auto fp = (PFN_vkCreateDebugUtilsMessengerEXT)vkGetInstanceProcAddr(s_instance, "vkCreateDebugUtilsMessengerEXT");
        if (fp) {
            VkDebugUtilsMessengerCreateInfoEXT ci{ VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
            ci.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
            ci.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
            ci.pfnUserCallback = dbgCb;
            fp(s_instance, &ci, nullptr, &s_dbgMsgr);
        }
    }

    uint32_t pdCount = 0;
    vkEnumeratePhysicalDevices(s_instance, &pdCount, nullptr);
    std::vector<VkPhysicalDevice> pds(pdCount);
    vkEnumeratePhysicalDevices(s_instance, &pdCount, pds.data());

    std::vector<const char*> devExts;
    int bestScore = -1;
    for (VkPhysicalDevice pd : pds) {
        VkPhysicalDeviceProperties props; vkGetPhysicalDeviceProperties(pd, &props);
        uint32_t qn = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qp(qn);
        vkGetPhysicalDeviceQueueFamilyProperties(pd, &qn, qp.data());
        bool gq = false;
        for (uint32_t i = 0; i < qn; i++)
            if ((qp[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && (qp[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) gq = true;
        const int type = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 :
                         props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 :
                         props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU ? 1 : 0;
        const int score = gq ? type : -1;              /* 18.10.2026: discrete > integrated > virtual */
        vlog("[VK]  - %s  Vulkan %u.%u  graphics+compute=%s  score %d\n", props.deviceName,
             VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion), gq ? "yes" : "no", score);
        uint32_t drvId = 0;
        {   /* 23.10.2026 (GitHub #2: a crash after the shader preparation on Intel UHD 630 with nothing to go by): every
             * device and its driver into the game's log - pt_vk.txt is off in a release (dc_boot.c) */
            VkPhysicalDeviceDriverProperties drv{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
            VkPhysicalDeviceProperties2 p2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
            if (props.apiVersion >= VK_API_VERSION_1_2) p2.pNext = &drv;
            vkGetPhysicalDeviceProperties2(pd, &p2);
            static const char* const kType[5] = { "other", "integrated", "discrete", "virtual", "CPU" };
            fprintf(stderr, "render: Vulkan device %s (%s), Vulkan %u.%u.%u, driver %s %s (0x%08X), id %04X:%04X, graphics+compute %s\n",
                    props.deviceName, props.deviceType <= VK_PHYSICAL_DEVICE_TYPE_CPU ? kType[props.deviceType] : "other",
                    VK_API_VERSION_MAJOR(props.apiVersion), VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion),
                    drv.driverName[0] ? drv.driverName : "?", drv.driverInfo, props.driverVersion, props.vendorID, props.deviceID,
                    gq ? "yes" : "no");
            drvId = (uint32_t)drv.driverID;
        }
        if (score > bestScore) { bestScore = score; s_phys = pd; s_vkIntegrated = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
                                 s_vkVendor = props.vendorID; s_vkDriverId = drvId;
                                 snprintf(s_vkDev, sizeof s_vkDev, "%s", props.deviceName); }
        else if (!s_vkDev[0]) snprintf(s_vkDev, sizeof s_vkDev, "%s", props.deviceName);
    }
    if (s_phys == VK_NULL_HANDLE) {
        snprintf(s_vkErr, sizeof s_vkErr, pdCount ? "the graphics card has no Vulkan graphics queue" : "no Vulkan graphics card found");
        vlog("[VK] no Vulkan device with a graphics+compute queue\n"); return 0;
    }
    {   /* 10.10: LUID выбранной видеокарты (ptvk_device_luid) */
        VkPhysicalDeviceIDProperties idp{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES };
        VkPhysicalDeviceProperties2 p2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 };
        p2.pNext = &idp;
        vkGetPhysicalDeviceProperties2(s_phys, &p2);
        s_vkLuidValid = idp.deviceLUIDValid == VK_TRUE;
        if (s_vkLuidValid) memcpy(s_vkLuid, idp.deviceLUID, 8);
        vlog("[VK] device LUID: %s%02X%02X%02X%02X-%02X%02X%02X%02X\n", s_vkLuidValid ? "" : "(not valid) ",
             idp.deviceLUID[7], idp.deviceLUID[6], idp.deviceLUID[5], idp.deviceLUID[4],
             idp.deviceLUID[3], idp.deviceLUID[2], idp.deviceLUID[1], idp.deviceLUID[0]);
    }

    /* Conservative rasterization (DC_CONSERVATIVE, default on if the GPU has
     * it): a triangle smaller than a pixel covers no sample point and is not
     * drawn at all — on the console it was sub-pixel anyway, but we render the
     * same polygon at 5x, so the body gets see-through gaps that grow with
     * distance. Overestimated rasterization fills any pixel the polygon
     * TOUCHES, which removes those gaps without moving a single vertex. */
    g_vk_conservative = 0;
    {
        uint32_t nx = 0;
        vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &nx, nullptr);
        std::vector<VkExtensionProperties> xprops(nx);
        vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &nx, xprops.data());
        for (uint32_t i = 0; i < nx; i++) {
            if (!strcmp(xprops[i].extensionName, VK_EXT_CONSERVATIVE_RASTERIZATION_EXTENSION_NAME)) {
                /* DEFAULT OFF: overestimated coverage paints a bright hairline
                 * along every polygon seam (walls, door frames) — worse than
                 * the gaps it was meant to close. DC_CONSERVATIVE=1 to try. */
                const char* ce = getenv("DC_CONSERVATIVE");
                if (ce && *ce == '1') {
                    devExts.push_back(VK_EXT_CONSERVATIVE_RASTERIZATION_EXTENSION_NAME);
                    g_vk_conservative = 1;
                    vlog("[VK] conservative rasterization: ENABLED%c", 10);
                }
                break;
            }
        }
        if (!g_vk_conservative) vlog("[VK] conservative rasterization: not available/off%c", 10);
    }
    /* 09.10.2026: кадр растра в Direct3D 11 без чтения в память процессора (gpu_vk_raster.cpp, DC_VK_SHARED): общая
     * текстура D3D11 (NT-дескриптор) и её мьютекс. Оба расширения - только если есть; нет - прежнее чтение кадра. */
    g_vk_d3d11_share = 0;
    {
        uint32_t nx = 0;
        vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &nx, nullptr);
        std::vector<VkExtensionProperties> xprops(nx);
        vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &nx, xprops.data());
        bool hm = false, hk = false;
#ifdef _WIN32   /* 13.12.2026 (Linux): no D3D11 to share a texture with - the frame is read back */
        for (uint32_t i = 0; i < nx; i++) {
            if (!strcmp(xprops[i].extensionName, "VK_KHR_external_memory_win32")) hm = true;
            if (!strcmp(xprops[i].extensionName, "VK_KHR_win32_keyed_mutex")) hk = true;
        }
        if (hm && hk) {
            devExts.push_back("VK_KHR_external_memory_win32");
            devExts.push_back("VK_KHR_win32_keyed_mutex");
            g_vk_d3d11_share = 1;
        }
#endif
        vlog("[VK] D3D11 shared texture (external memory win32 %d, keyed mutex %d): %s%c", hm ? 1 : 0, hk ? 1 : 0,
             g_vk_d3d11_share ? "available" : "no", 10);
        /* 24.10.2026: сколько видеопамяти занято и сколько её даёт система (ptvk_vram_usage, строки vram: журнала) */
        s_vkBudget = 0;
        for (uint32_t i = 0; i < nx; i++)
            if (!strcmp(xprops[i].extensionName, VK_EXT_MEMORY_BUDGET_EXTENSION_NAME)) {
                devExts.push_back(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
                s_vkBudget = 1;
                break;
            }
        /* 20.12.2026: пирамида теней всех ламп одним проходом на уровень (gpu_vk_raster.cpp spf_run_all) - слой массива
         * пишет вершинный шейдер. Есть у всех карт с Vulkan 1.2; нет - пирамида строится прежним путём. */
        g_vk_layer_out = 0;
        for (uint32_t i = 0; i < nx; i++)
            if (!strcmp(xprops[i].extensionName, "VK_EXT_shader_viewport_index_layer")) {
                devExts.push_back("VK_EXT_shader_viewport_index_layer");
                g_vk_layer_out = 1;
                break;
            }
        vlog("[VK] layer from the vertex shader (VK_EXT_shader_viewport_index_layer): %s%c", g_vk_layer_out ? "yes" : "no", 10);
    }

    /* 22.12.2026: dynamic depth state (g_vk_dyndepth above) */
    bool edsCore = false, edsExt = false;
    VkPhysicalDeviceExtendedDynamicStateFeaturesEXT edsf{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT };
    {
        VkPhysicalDeviceProperties pr0; vkGetPhysicalDeviceProperties(s_phys, &pr0);
        edsCore = pr0.apiVersion >= VK_API_VERSION_1_3;
        if (!edsCore) {
            uint32_t nx = 0;
            vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &nx, nullptr);
            std::vector<VkExtensionProperties> xprops(nx);
            vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &nx, xprops.data());
            for (uint32_t i = 0; i < nx && !edsExt; i++) edsExt = !strcmp(xprops[i].extensionName, VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME);
            if (edsExt) {
                VkPhysicalDeviceFeatures2 f2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
                f2.pNext = &edsf;
                vkGetPhysicalDeviceFeatures2(s_phys, &f2);
                edsExt = edsf.extendedDynamicState == VK_TRUE;
                edsf.pNext = nullptr;
            }
            if (edsExt) devExts.push_back(VK_EXT_EXTENDED_DYNAMIC_STATE_EXTENSION_NAME);
        }
    }

    VkPhysicalDeviceAccelerationStructureFeaturesKHR rtAs{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
    VkPhysicalDeviceRayQueryFeaturesKHR rtRq{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
    VkPhysicalDeviceBufferDeviceAddressFeatures rtBda{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES };
    g_vk_rt = 0;
    {
        const char* e = getenv("DC_RT");
        VkPhysicalDeviceProperties pr0; vkGetPhysicalDeviceProperties(s_phys, &pr0);
        uint32_t nx = 0;
        vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &nx, nullptr);
        std::vector<VkExtensionProperties> xprops(nx);
        vkEnumerateDeviceExtensionProperties(s_phys, nullptr, &nx, xprops.data());
        int have = 0;
        for (uint32_t i = 0; i < nx; i++) {
            if (!strcmp(xprops[i].extensionName, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)) have |= 1;
            if (!strcmp(xprops[i].extensionName, VK_KHR_RAY_QUERY_EXTENSION_NAME)) have |= 2;
            if (!strcmp(xprops[i].extensionName, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME)) have |= 4;
        }
        if (!(e && *e == '0') && have == 7 && pr0.apiVersion >= VK_API_VERSION_1_2) {
            VkPhysicalDeviceFeatures2 f2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
            f2.pNext = &rtAs; rtAs.pNext = &rtRq; rtRq.pNext = &rtBda;
            vkGetPhysicalDeviceFeatures2(s_phys, &f2);
            g_vk_rt = rtAs.accelerationStructure && rtRq.rayQuery && rtBda.bufferDeviceAddress ? 1 : 0;
        }
        if (g_vk_rt) {
            devExts.push_back(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
            devExts.push_back(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
            devExts.push_back(VK_KHR_RAY_QUERY_EXTENSION_NAME);
            rtAs = VkPhysicalDeviceAccelerationStructureFeaturesKHR{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR };
            rtRq = VkPhysicalDeviceRayQueryFeaturesKHR{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR };
            rtBda = VkPhysicalDeviceBufferDeviceAddressFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES };
            rtAs.accelerationStructure = VK_TRUE; rtRq.rayQuery = VK_TRUE; rtBda.bufferDeviceAddress = VK_TRUE;
            rtAs.pNext = &rtRq; rtRq.pNext = &rtBda;
        }
        fprintf(stderr, "render: ray tracing %s\n", g_vk_rt ? "possible (acceleration structures, ray queries)" : (e && *e == '0') ? "off (DC_RT=0)" : "not on this card - its option stays hidden");
    }

    /* 24.12.2026: NVIDIA DLSS (dc_dlss.cpp) - the extensions it asks for; none without its file, on another card or an old driver */
    int dlssExts = 0;
    {
        const char* x[24]; const int n = dc_dlss_device_exts(s_instance, s_phys, x, 24);
        for (int i = 0; i < n; i++) {
            bool in = false;
            for (const char* d : devExts) in = in || !strcmp(d, x[i]);
            if (!in) devExts.push_back(x[i]);
        }
        dlssExts = n;
        if (n && !g_vk_rt) {                                          /* the rays bring this one with them */
            rtBda = VkPhysicalDeviceBufferDeviceAddressFeatures{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES };
            rtBda.bufferDeviceAddress = VK_TRUE;
        }
    }

    uint32_t qCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(s_phys, &qCount, nullptr);
    std::vector<VkQueueFamilyProperties> qprops(qCount);
    vkGetPhysicalDeviceQueueFamilyProperties(s_phys, &qCount, qprops.data());
    bool found = false;
    for (uint32_t i = 0; i < qCount; i++) {
        if ((qprops[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
            (qprops[i].queueFlags & VK_QUEUE_COMPUTE_BIT)) { s_queueFamily = i; found = true; break; }
    }
    if (!found) {
        snprintf(s_vkErr, sizeof s_vkErr, "the graphics card has no Vulkan graphics queue");   /* 26.10.2026: the window names it */
        vlog("[VK] no graphics+compute queue\n"); return 0;
    }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci{ VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    qci.queueFamilyIndex = s_queueFamily; qci.queueCount = 1; qci.pQueuePriorities = &prio;


    /* fillModeNonSolid: the wireframe overlay (DC_WIREFRAME) draws polygons as
     * lines. Asked for only when the device has it, so a device without it
     * still comes up - the overlay is a diagnostic, not a requirement. */
    VkPhysicalDeviceFeatures avail{};
    vkGetPhysicalDeviceFeatures(s_phys, &avail);
    VkPhysicalDeviceFeatures want{};
    want.fillModeNonSolid = avail.fillModeNonSolid;
    want.wideLines        = avail.wideLines;
    /* 25.09: MSAA «по выборкам» (dc_raster_ss.frag.spv, квалификатор sample) — только если устройство умеет */
    want.sampleRateShading = avail.sampleRateShading;
    /* 23.12.2026 (r83): pictures of two numbers of 32 bits written by the shaders of the rays (dc_rt_full.comp oG); every card with ray queries has it */
    want.shaderStorageImageExtendedFormats = avail.shaderStorageImageExtendedFormats;

    /* 05.10.2026: текстуры PNG из mods (gpu_vk_raster.cpp TEXREP) — массив картинок в шейдере растра с номером из вершины
     * (nonuniformEXT). Есть у всех устройств с трассировкой лучей; если вдруг нет — устройство поднимается как раньше,
     * а подмена текстур выключается (g_vk_nonuniform_tex). */
    VkPhysicalDeviceDescriptorIndexingFeatures dif{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES };
    {
        VkPhysicalDeviceDescriptorIndexingFeatures q{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES };
        VkPhysicalDeviceFeatures2 f2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 };
        f2.pNext = &q;
        vkGetPhysicalDeviceFeatures2(s_phys, &f2);
        dif.shaderSampledImageArrayNonUniformIndexing = q.shaderSampledImageArrayNonUniformIndexing;
        g_vk_nonuniform_tex = q.shaderSampledImageArrayNonUniformIndexing ? 1 : 0;
        vlog("[VK] sampled image array non-uniform indexing: %s%c", g_vk_nonuniform_tex ? "yes" : "NO", 10);
    }

    VkDeviceCreateInfo dci{ VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    dci.pNext = &dif;
    if (edsExt) dif.pNext = &edsf;
    if (g_vk_rt) { rtBda.pNext = dif.pNext; dif.pNext = &rtAs; }
    else if (dlssExts) { rtBda.pNext = dif.pNext; dif.pNext = &rtBda; }
    /* 28.12.2026: AMD FSR (dc_fsr.cpp). With its files beside the game the device is made with all the card has of Vulkan 1.1 and 1.2, as AMD's own sample makes it: which of it FSR 4 takes is not written
     * down anywhere. Those two structures hold the single features above. Without the files - not a line of this */
    const VkPhysicalDeviceFeatures want0 = want; const size_t exts0 = devExts.size(); const void* const next0 = dci.pNext; void* const rq0 = rtRq.pNext; int fsr = 0;
    {   const char* x[16]; int n = 0; void* first = nullptr; VkBaseOutStructure* last = nullptr;
        fsr = dc_fsr_device(s_phys, x, 16, &n, &want, &first, &last);
        if (fsr) {
            for (int i = 0; i < n; i++) { bool in = false; for (const char* d : devExts) in = in || !strcmp(d, x[i]); if (!in) devExts.push_back(x[i]); }
            void* rest = edsExt ? (void*)&edsf : nullptr;
            if (g_vk_rt) { rtRq.pNext = rest; rest = &rtAs; }
            last->pNext = (VkBaseOutStructure*)rest; dci.pNext = first;
        } }
    const void* const own = dci.pNext;
#ifndef DCME_RELEASE
    VkPhysicalDeviceFaultFeaturesEXT ftF{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FAULT_FEATURES_EXT };
    VkPhysicalDeviceAddressBindingReportFeaturesEXT ftA{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ADDRESS_BINDING_REPORT_FEATURES_EXT };
    {   const int ft = ft_device(devExts, &ftF, &ftA);
        if (ft & 1) { ftF.pNext = (void*)dci.pNext; dci.pNext = &ftF; }
        if (ft & 2) { ftA.pNext = (void*)dci.pNext; dci.pNext = &ftA; } }
#endif
    dci.pEnabledFeatures = &want;
    dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = (uint32_t)devExts.size();
    dci.ppEnabledExtensionNames = devExts.data();
    VkResult made = vkCreateDevice(s_phys, &dci, nullptr, &s_device);
    if (made != VK_SUCCESS && fsr) {                      /* the driver does not give together what it has named: the device without AMD's part, as it always was */
        fprintf(stderr, "render: no device with what FSR takes (%d) - made without it\n", (int)made);
        fsr = -1; want = want0; devExts.resize(exts0); rtRq.pNext = rq0;
        if (dci.pNext == own) dci.pNext = next0; else for (VkBaseOutStructure* s = (VkBaseOutStructure*)dci.pNext; s; s = s->pNext) if (s->pNext == (const VkBaseOutStructure*)own) { s->pNext = (VkBaseOutStructure*)next0; break; }
        dci.enabledExtensionCount = (uint32_t)devExts.size(); dci.ppEnabledExtensionNames = devExts.data();
        made = vkCreateDevice(s_phys, &dci, nullptr, &s_device);
    }
    if (made != VK_SUCCESS) {
        snprintf(s_vkErr, sizeof s_vkErr, "the Vulkan device could not be created (vkCreateDevice failed)");
        vlog("[VK] vkCreateDevice FAILED\n"); return 0;
    }
    vkGetDeviceQueue(s_device, s_queueFamily, 0, &s_queue);
#ifndef DCME_RELEASE
    ft_ready();
#endif
    dc_dlss_init(s_instance, s_phys, s_device);
    fprintf(stderr, "render: DLSS - %s\n", dc_dlss_why());
    if (fsr >= 0) dc_fsr_init(s_phys, s_device);
    fprintf(stderr, "render: FSR - %s\n", fsr >= 0 ? dc_fsr_why() : "the driver gives no device for it");
    if (edsCore || edsExt) {
        g_vkSetDepthTest  = (PFN_vkCmdSetDepthTestEnable)vkGetDeviceProcAddr(s_device, edsCore ? "vkCmdSetDepthTestEnable" : "vkCmdSetDepthTestEnableEXT");
        g_vkSetDepthWrite = (PFN_vkCmdSetDepthWriteEnable)vkGetDeviceProcAddr(s_device, edsCore ? "vkCmdSetDepthWriteEnable" : "vkCmdSetDepthWriteEnableEXT");
        g_vkSetDepthOp    = (PFN_vkCmdSetDepthCompareOp)vkGetDeviceProcAddr(s_device, edsCore ? "vkCmdSetDepthCompareOp" : "vkCmdSetDepthCompareOpEXT");
        g_vk_dyndepth = g_vkSetDepthTest && g_vkSetDepthWrite && g_vkSetDepthOp;
    }
    vlog("[VK] depth state set by commands: %s%c", g_vk_dyndepth ? (edsCore ? "yes (Vulkan 1.3)" : "yes (VK_EXT_extended_dynamic_state)") : "no", 10);

    VkPhysicalDeviceProperties props; vkGetPhysicalDeviceProperties(s_phys, &props);
    vlog("[VK] device ready: %s\n", props.deviceName);
    fprintf(stderr, "render: Vulkan ready on %s; textures from mods %s, frame to Direct3D 11 without a copy %s\n",
            props.deviceName, g_vk_nonuniform_tex ? "yes" : "no (no non-uniform indexing)",
            g_vk_d3d11_share ? "possible" : "no (no external memory / keyed mutex)");
    s_vkReady = true;
    return 1;
}

// ---------------- Command / buffer helpers (KF2 verbatim) ----------------
static VkCommandPool   s_cmdPool = VK_NULL_HANDLE;
static VkCommandBuffer s_cmd     = VK_NULL_HANDLE;
static VkFence         s_fence   = VK_NULL_HANDLE;

static uint32_t findMemType(uint32_t typeBits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(s_phys, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((typeBits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return ~0u;
}
static bool createBuf(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, VkBuf& out) {
    VkBufferCreateInfo bci{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bci.size = size; bci.usage = usage; bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(s_device, &bci, nullptr, &out.buf) != VK_SUCCESS) return false;
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(s_device, out.buf, &mr);
    VkMemoryAllocateInfo mai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    mai.allocationSize = mr.size;
    mai.memoryTypeIndex = findMemType(mr.memoryTypeBits, props);
    if (mai.memoryTypeIndex == ~0u || vkAllocateMemory(s_device, &mai, nullptr, &out.mem) != VK_SUCCESS) return false;
    vkBindBufferMemory(s_device, out.buf, out.mem, 0);
    if (props & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) vkMapMemory(s_device, out.mem, 0, mr.size, 0, &out.map);
    return true;
}
static bool ensureCmd() {
    if (s_cmdPool != VK_NULL_HANDLE) return true;
    VkCommandPoolCreateInfo pci{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = s_queueFamily;
    if (vkCreateCommandPool(s_device, &pci, nullptr, &s_cmdPool) != VK_SUCCESS) return false;
    VkCommandBufferAllocateInfo ai{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    ai.commandPool = s_cmdPool; ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ai.commandBufferCount = 1;
    if (vkAllocateCommandBuffers(s_device, &ai, &s_cmd) != VK_SUCCESS) return false;
    VkFenceCreateInfo fci{ VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    vkCreateFence(s_device, &fci, nullptr, &s_fence);
    return true;
}
/* 18.10.2026 (разбор кода): КОНЕЦ РАБОТЫ ВИДЕОКАРТЫ (ptvk_core.h). Прежде ожидание сдавалось через 4 с, и следующий кадр
 * сбрасывал и переписывал буфер команд, который видеокарта ещё исполняла, а разовая заливка удаляла его забор - Vulkan
 * это запрещает, итог - зависание или вылет в драйвере. Теперь занятую видеокарту ждём дальше: зависшую Windows
 * сбрасывает сама (TDR, около 2 с), и ожидание кончается VK_ERROR_DEVICE_LOST. Потеря (или минута без ответа) выключает
 * путь Vulkan до перезапуска: растр отдаёт пустой кадр, игра идёт с родной картинкой, main.cpp говорит игроку. */
static volatile LONG s_vkLost = 0;
extern "C" int ptvk_lost(void) { return s_vkLost ? 1 : 0; }
extern "C" void ptvk_mark_lost(int vkresult) {
    if (InterlockedExchange(&s_vkLost, 1) == 0)
    {   fprintf(stderr, "render: Vulkan device lost (VkResult %d) - Vulkan graphics are off until the game restarts\n", vkresult);
#ifndef DCME_RELEASE
        if (vkresult == (int)VK_ERROR_DEVICE_LOST) ft_report();      /* 28.12.2026 */
#endif
    }
}
/* 29.10.2026: долгое ожидание забора - кто ждёт и чего (gpu_vk_raster.cpp: номера отправок, поток задания показа, замки) */
static void (*s_waitNote)(VkFence) = nullptr;
extern "C" void ptvk_set_wait_note(void (*fn)(VkFence)) { s_waitNote = fn; }
/* 29.10.2026 (async, разбор 3): проба DC_TEST_SWAP_LOST_VK=1 (main.cpp test_lost) - с «потерей» устройства вывода теряется и
 * Vulkan, как при настоящем сбросе драйвера: следующее ожидание забора дожидается его (видеокарта и правда закончила) и
 * кончается потерей */
static volatile LONG s_testLoseNext = 0;
extern "C" void ptvk_test_lose_next(void) { InterlockedExchange(&s_testLoseNext, 1); }
extern "C" int ptvk_wait_fence(VkFence f) {
    if (s_vkLost) return 0;
    for (int sec = 0; ; sec++) {
        const VkResult r = vkWaitForFences(s_device, 1, &f, VK_TRUE, 1000000000ULL);
        if (r == VK_SUCCESS && s_testLoseNext && InterlockedExchange(&s_testLoseNext, 0)) {
            fprintf(stderr, "render: test - the Vulkan device is lost too (DC_TEST_SWAP_LOST_VK)\n");
            ptvk_mark_lost((int)VK_ERROR_DEVICE_LOST);
            return 0;
        }
        if (r == VK_SUCCESS) return 1;
        if (r != VK_TIMEOUT || sec >= 60) { ptvk_mark_lost((int)r); return 0; }
        if (sec == 3) { fprintf(stderr, "render: the graphics card has been busy for 4 s - still waiting\n"); fflush(stderr); }   /* 29.10.2026: журнал в буфере - сразу */
        if ((sec == 3 || sec == 12) && s_waitNote) s_waitNote(f);
    }
}
static void beginCmd() {
    vkResetCommandBuffer(s_cmd, 0);
    VkCommandBufferBeginInfo bi{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(s_cmd, &bi);
}
// Returns false if the device was lost (ptvk_wait_fence) - the caller then bails out.
static bool endSubmitWait() {
    vkEndCommandBuffer(s_cmd);
    vkResetFences(s_device, 1, &s_fence);
    VkSubmitInfo si{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1; si.pCommandBuffers = &s_cmd;
    const VkResult sr = vkQueueSubmit(s_queue, 1, &si, s_fence);
    if (sr != VK_SUCCESS) { if (sr == VK_ERROR_DEVICE_LOST) ptvk_mark_lost((int)sr); return false; }
    return ptvk_wait_fence(s_fence) != 0;
}
static void imgBarrier(VkImage img, VkImageLayout from, VkImageLayout to,
                       VkAccessFlags srcA, VkAccessFlags dstA, VkPipelineStageFlags srcS, VkPipelineStageFlags dstS) {
    VkImageMemoryBarrier bar{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    bar.oldLayout = from; bar.newLayout = to; bar.image = img;
    bar.srcAccessMask = srcA; bar.dstAccessMask = dstA;
    bar.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    bar.srcQueueFamilyIndex = bar.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    vkCmdPipelineBarrier(s_cmd, srcS, dstS, 0, 0, nullptr, 0, nullptr, 1, &bar);
}

// ---------------- PS1 VRAM image (R16_UINT 1024x512) ----------------
static const int      VRAM_W = 1024, VRAM_H = 512;
/* 31.10.2026: строки 512..1023 текстуры и буфера - карта решётки (pt_renderer.c dc_dithc_stage, dc_raster.frag dithcFetch);
 * VRAM как была - строки 0..511, её читают по маске y & 511. DC_DITHC=0 - текстура 1024x512, как было. */
extern "C" int dc_dithc_enabled(void);
extern "C" int dc_facehd_enabled(void);   /* gpu.c: 31.10.2026 маска лиц при HD-текстурах из mods - строки 1024..1535 */
static int vramImgH() { return dc_facehd_enabled() ? 1536 : dc_dithc_enabled() ? 1024 : VRAM_H; }
static VkImage        s_vramImg = VK_NULL_HANDLE;
static VkDeviceMemory s_vramMem = VK_NULL_HANDLE;
static VkImageView    s_vramView = VK_NULL_HANDLE;
static VkSampler      s_vramSamp = VK_NULL_HANDLE;
static bool           s_vramImgReady = false;
static bool           s_vramImgFailed = false;
static VkBuf          s_vramStaging;

/* 26.10.2026 (GitHub #9: Intel Iris Xe, the window said only «the renderer could not start»): a step of the VRAM image
 * that fails names itself in the player's window (ptvk_last_error) and in the game's log, and the image is not tried
 * again. Before, the results were not looked at: the steps after a failed one went on, and the raster got a set with
 * an empty view or no upload buffer. */
static bool vramFail(const char* what, VkResult r) {
    snprintf(s_vkErr, sizeof s_vkErr, "the PlayStation video memory could not be set up on the graphics card (%s)", what);
    fprintf(stderr, "render: the PlayStation video memory image - %s failed (VkResult %d)\n", what, (int)r);
    s_vramImgFailed = true;
    return false;
}
static bool ensureVramImage() {
    if (s_vramImgReady) return true;
    if (!s_vkReady || s_vramImgFailed) return false;
    VkImageCreateInfo ici{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    ici.imageType = VK_IMAGE_TYPE_2D; ici.format = VK_FORMAT_R16_UINT;
    ici.extent = { (uint32_t)VRAM_W, (uint32_t)vramImgH(), 1 }; ici.mipLevels = 1; ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT; ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult r = vkCreateImage(s_device, &ici, nullptr, &s_vramImg);
    if (r != VK_SUCCESS) return vramFail("the image", r);
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(s_device, s_vramImg, &mr);
    VkMemoryAllocateInfo mai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    mai.allocationSize = mr.size; mai.memoryTypeIndex = findMemType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mai.memoryTypeIndex == ~0u) mai.memoryTypeIndex = findMemType(mr.memoryTypeBits, 0);   /* any type the image takes */
    if (mai.memoryTypeIndex == ~0u) return vramFail("no memory type for the image", VK_ERROR_FEATURE_NOT_PRESENT);
    r = vkAllocateMemory(s_device, &mai, nullptr, &s_vramMem);
    if (r != VK_SUCCESS) return vramFail("the memory of the image", r);
    r = vkBindImageMemory(s_device, s_vramImg, s_vramMem, 0);
    if (r != VK_SUCCESS) return vramFail("binding the memory of the image", r);
    if (!ensureCmd()) return vramFail("the command buffer", VK_ERROR_INITIALIZATION_FAILED);
    if (!s_vkLost) {
        beginCmd();
        imgBarrier(s_vramImg, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   0, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);   /* 24.10.2026: RT stage without RT on the device was invalid */
        endSubmitWait();
    }
    VkImageViewCreateInfo vci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    vci.image = s_vramImg; vci.viewType = VK_IMAGE_VIEW_TYPE_2D; vci.format = VK_FORMAT_R16_UINT;
    vci.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    r = vkCreateImageView(s_device, &vci, nullptr, &s_vramView);
    if (r != VK_SUCCESS) return vramFail("the view of the image", r);
    VkSamplerCreateInfo sci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    sci.magFilter = sci.minFilter = VK_FILTER_NEAREST;
    sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    r = vkCreateSampler(s_device, &sci, nullptr, &s_vramSamp);
    if (r != VK_SUCCESS) return vramFail("the sampler", r);
    // Persistent staging buffer (uploads happen every traced frame).
    if (!createBuf((VkDeviceSize)VRAM_W * vramImgH() * 2, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                   VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, s_vramStaging) || !s_vramStaging.map)
        return vramFail("the upload buffer", VK_ERROR_OUT_OF_DEVICE_MEMORY);
    s_vramImgReady = true;
    return true;
}

// Stage VRAM content; the copy is recorded into the next render submit.
static bool s_vramDirty = false;
extern "C" void ptvk_upload_vram(const unsigned short* vram) {
    if (!s_vkReady || !vram) return;
    if (!ensureVramImage() || !s_vramStaging.map) return;
    memcpy(s_vramStaging.map, vram, (size_t)VRAM_W * VRAM_H * 2);
    s_vramDirty = true;
}

// ---------------- Shared core for the raster backend (ptvk_core.h) --------
#include "ptvk_core.h"
static PtvkCore s_core;
extern "C" const PtvkCore* ptvk_core_acquire(void) {
    if (!ptvk_init()) return nullptr;
    if (!ensureVramImage()) return nullptr;
    s_core.device = s_device; s_core.phys = s_phys;
    s_core.queue = s_queue;   s_core.qfam = s_queueFamily;
    s_core.vramImg = s_vramImg; s_core.vramView = s_vramView;
    s_core.vramSamp = s_vramSamp;
    s_core.vramStaging = s_vramStaging.buf;
    s_core.vramStagingMap = s_vramStaging.map;
    return &s_core;
}
extern "C" int  ptvk_vram_dirty(void)       { return s_vramDirty ? 1 : 0; }
extern "C" void ptvk_vram_clear_dirty(void) { s_vramDirty = false; }

// Global GPU section lock (see ptvk_core.h): serializes the PT render thread
// against the game-thread raster backend on the shared queue / VRAM image.
static SRWLOCK s_gpuLock = SRWLOCK_INIT;
extern "C" void ptvk_gpu_lock(void)   { AcquireSRWLockExclusive(&s_gpuLock); }
extern "C" void ptvk_gpu_unlock(void) { ReleaseSRWLockExclusive(&s_gpuLock); }

