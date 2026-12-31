/* gpu_vk_rt.inl - included by gpu_vk_raster.cpp before dcvk_render.
 *
 * ⭐ 23.12.2026 - RAYS FOR WHAT IS ALIVE (the player: "is it possible now to add path tracing as an option? ... I need a clean path tracing, without the noise as
 * before. There was noise before. ... first make the first step, then I will look"). The room keeps its baked light: it stands still, its light is known before
 * the game starts. What moves - the characters - is lit and shadowed by rays, in every shown frame.
 *  - No noise by design: nothing is random and nothing is kept from frame to frame. Every pixel sends a few rays to fixed places on the lamp, its neighbours - to
 *    the other places of the same spread, and a small filter gives each of them all the places (dc_rt_shadow.comp, dc_rt_filter.comp). No denoiser - no trail behind
 *    the one who walks, no crawling in a still picture.
 *  - Two structures: the room as its model draws it now (dc_rt_room, built again when a piece of it moves or goes) and the bodies, from the very vertices of the
 *    frame (dc_rt_live.comp - the same way of a point as in the shadow maps), built for every shown frame.
 *  - A card without ray queries, DC_RT=0 or the option off: none of this runs and the shaders of the raster have no code of it (DC_F_RT). */
extern "C" int g_vk_rt;                             /* pt_vulkan.cpp: the device came up with ray queries */
struct DcRtTri { float p[9]; uint32_t a[8]; };      /* pt_rt_room.inl */
extern "C" unsigned dc_rt_room(const DcRtTri** solid, int* nsolid, const DcRtTri** holed, int* nholed);
#include <array>
struct DcRtRun { uint32_t tag, key; int k, first, n, g, row; };      /* 27.12.2026: the triangles of a piece drawn beside the model (pt_rt_room.inl) */
extern "C" int dc_rt_room_runs(const DcRtRun** out);
extern "C" void dc_rt_room_thru(const uint32_t* k, int n);      /* the pieces that let the light through */
extern "C" void dc_rt_room_view(const float* v2r12);      /* the camera of this picture (view -> room), before dc_rt_room: what is drawn beside the room model stands by it */
extern "C" int dc_rt_room_sky(float* rgb);          /* a dome of the sky stands over the room (it is not among the triangles): its mean tone */
extern "C" unsigned dc_rt_room_soft(void);          /* the signature for the light of the room (Full): the model and the big pieces, not their every tremble */
extern "C" float dc_rt_room_albedo(void);           /* the mean brightness of its textures, by area */

#define RT_LIVE_MAX 60000                           /* triangles of the bodies in a frame */
#define RT_ROOM_MAX 60000                           /* triangles of a room */
struct RtBuf { VkBuffer b = VK_NULL_HANDLE; VkDeviceMemory m = VK_NULL_HANDLE; VkDeviceAddress a = 0; VkDeviceSize n = 0; };
struct RtAs  { VkAccelerationStructureKHR as = VK_NULL_HANDLE; RtBuf buf; VkDeviceAddress a = 0; VkDeviceSize scr = 0; };
struct RtFrame { float f2r[12], view[4], wp[4], size[4], eye[4], info[4], chr[4], lc[8][4], la[8][4], lb[8][4], mv[16][4]; };   /* dc_rt_common.glsl */
struct RtChrLamp { float c[4], col[4], sd[4], su[4], sv[4], ar[4], ax[4], lo[4], hi[4]; };                              /* ... CLamp */
struct RtChr { float dc[2][4], dl[2][4], da[6][4], fill[4], more[4], kc[4], sky[4]; RtChrLamp l[64]; };                                /* ... CLB */
static struct {
    int ok = 0;                                     /* 0 - not tried, 1 - ready, -1 - no */
    PFN_vkCreateAccelerationStructureKHR Create = nullptr; PFN_vkDestroyAccelerationStructureKHR Destroy = nullptr;
    PFN_vkGetAccelerationStructureBuildSizesKHR Sizes = nullptr; PFN_vkCmdBuildAccelerationStructuresKHR Build = nullptr;
    PFN_vkGetAccelerationStructureDeviceAddressKHR AsAddr = nullptr; PFN_vkGetBufferDeviceAddress BufAddr = nullptr;
    uint32_t scrAlign = 256;
    RtBuf roomPos, roomAttr, livePos, liveTri, inst, scrRoom, scrLive, fr, tile, lamps, fill;
    RtAs  room, live, top;
    unsigned roomSig = 0, markGen = 0; int roomN[2] = { 0, 0 }; int roomReady = 0;
    float mv[16][4] = {}, mvAt[16][3] = {}; uint32_t mvTag[16] = {}; int mvRow[16] = {}, mvN = 0;      /* 29.12.2026: the moves of the tick in the picture (s_lmMv) */
    VkDescriptorSetLayout dslL = VK_NULL_HANDLE, dslS = VK_NULL_HANDLE, dslF = VK_NULL_HANDLE, dslW = VK_NULL_HANDLE, dslG = VK_NULL_HANDLE, dslFor = VK_NULL_HANDLE, dslR = VK_NULL_HANDLE, dslB = VK_NULL_HANDLE;
    VkPipelineLayout plL = VK_NULL_HANDLE, plS = VK_NULL_HANDLE, plF = VK_NULL_HANDLE, plW = VK_NULL_HANDLE, plG = VK_NULL_HANDLE, plR = VK_NULL_HANDLE, plB = VK_NULL_HANDLE;
    VkPipeline pL = VK_NULL_HANDLE, pS = VK_NULL_HANDLE, pF = VK_NULL_HANDLE, pW = VK_NULL_HANDLE, pG = VK_NULL_HANDLE, pR = VK_NULL_HANDLE, pB = VK_NULL_HANDLE, pU = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet  dsS = VK_NULL_HANDLE, dsF = VK_NULL_HANDLE, dsG = VK_NULL_HANDLE, dsW[8] = {}, dsR = VK_NULL_HANDLE, dsB[3] = {};
    VkImage mImg[4] = {}; VkDeviceMemory mMem[4] = {}; VkImageView mView[4] = {}, vramV = VK_NULL_HANDLE;   /* what the shiny surfaces show: the picture, the same between the two passes of its blur, how far the thing is */
    unsigned wKey[2] = { 0, 0 }; int wAt[2] = { 0, 0 }, wNext = 0, lmReal = 0;      /* the light map the walls' light is read from: his, that of the rays (24.12.2026: Partial needs both at once); a new one - the next of the eight sets */
    int nChr = 0, nDir = 0, lampsOk = 0; uint64_t lampKey = 0, lampRoom = 0;   /* the lamps the characters take from the rays (set with the frame of a tick) */
    struct { VkBuffer vb, rv, pv; VkDescriptorSet s; } live_ds[8] = {}; int nLive = 0;
    VkRenderPass rpG = VK_NULL_HANDLE; VkFramebuffer fbG = VK_NULL_HANDLE;
    VkSampler samp = VK_NULL_HANDLE;
    int w = 0, h = 0;
    VkImage gImg = VK_NULL_HANDLE, zImg = VK_NULL_HANDLE, rImg[2] = {}, oImg = VK_NULL_HANDLE, fImg = VK_NULL_HANDLE;
    VkDeviceMemory gMem = VK_NULL_HANDLE, zMem = VK_NULL_HANDLE, rMem[2] = {}, oMem = VK_NULL_HANDLE, fMem = VK_NULL_HANDLE;
    VkImageView gView = VK_NULL_HANDLE, zView = VK_NULL_HANDLE, rView[2] = {}, oView = VK_NULL_HANDLE, fView = VK_NULL_HANDLE;
    int fresh = 0;
    /* the stand-ins of the raster's places 16..18 while there are no pictures of the rays */
    VkImage sImg[3] = {}; VkDeviceMemory sMem[3] = {}; VkImageView sView[3] = {};
    long frames = 0;
} R;
static struct RtLamps { int n; float c[8][4], a[8][4], b[8][4]; } s_rtLamps = {};
/* pt_renderer.c dc_shadow_draw: the lamp of shadow layer L as the shadow maps have it - the middle of its source in the room, kind 1 a ball of the radius r, 2 a
 * capsule (A - half of its axis), 3 a patch of a big lamp (A, B - its half axes); reach - how far its shadow goes. L < 0 - no lamps */
extern "C" void dcvk_rt_lamp(int L, int kind, const float* c, const float* A, const float* B, float r, float reach) {
    if (L < 0) { memset(&s_rtLamps, 0, sizeof s_rtLamps); return; }
    if (L >= 8) return;
    if (L + 1 > s_rtLamps.n) s_rtLamps.n = L + 1;
    for (int q = 0; q < 3; q++) { s_rtLamps.c[L][q] = c[q]; s_rtLamps.a[L][q] = A ? A[q] : 0.f; s_rtLamps.b[L][q] = B ? B[q] : 0.f; }
    s_rtLamps.c[L][3] = (float)kind; s_rtLamps.a[L][3] = reach; s_rtLamps.b[L][3] = r;
}
extern "C" int dcvk_rt_possible(void) { return g_vk_rt && R.ok >= 0 && !s_rasterSafe; }

static bool rt_buf(VkDeviceSize n, VkBufferUsageFlags use, RtBuf* o) {
    VkBufferCreateInfo bci{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bci.size = n; bci.usage = use | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT; bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(C->device, &bci, nullptr, &o->b) != VK_SUCCESS) { o->b = VK_NULL_HANDLE; return false; }
    VkMemoryRequirements mr; vkGetBufferMemoryRequirements(C->device, o->b, &mr);
    VkMemoryAllocateFlagsInfo fl{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO }; fl.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
    VkMemoryAllocateInfo mai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; mai.pNext = &fl;
    mai.allocationSize = mr.size; mai.memoryTypeIndex = memType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mai.memoryTypeIndex == ~0u || vkAllocateMemory(C->device, &mai, nullptr, &o->m) != VK_SUCCESS) { o->m = VK_NULL_HANDLE; return false; }
    vkBindBufferMemory(C->device, o->b, o->m, 0);
    VkBufferDeviceAddressInfo ai{ VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO }; ai.buffer = o->b;
    o->a = R.BufAddr(C->device, &ai); o->n = n;
    return true;
}
static void rt_unbuf(RtBuf* o) {
    if (o->b) vkDestroyBuffer(C->device, o->b, nullptr);
    if (o->m) vkFreeMemory(C->device, o->m, nullptr);
    *o = RtBuf{};
}
static void rt_geo_tri(VkAccelerationStructureGeometryKHR* g, VkDeviceAddress a, uint32_t maxVert, VkGeometryFlagsKHR fl) {
    *g = VkAccelerationStructureGeometryKHR{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
    g->geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR; g->flags = fl;
    g->geometry.triangles = VkAccelerationStructureGeometryTrianglesDataKHR{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR };
    g->geometry.triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT; g->geometry.triangles.vertexStride = 12;
    g->geometry.triangles.vertexData.deviceAddress = a; g->geometry.triangles.maxVertex = maxVert;
    g->geometry.triangles.indexType = VK_INDEX_TYPE_NONE_KHR;
}
static void rt_geo_inst(VkAccelerationStructureGeometryKHR* g, VkDeviceAddress a) {
    *g = VkAccelerationStructureGeometryKHR{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
    g->geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    g->geometry.instances = VkAccelerationStructureGeometryInstancesDataKHR{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR };
    g->geometry.instances.data.deviceAddress = a;
}
static VkAccelerationStructureBuildGeometryInfoKHR rt_info(VkAccelerationStructureTypeKHR ty, const VkAccelerationStructureGeometryKHR* g, uint32_t ng) {
    VkAccelerationStructureBuildGeometryInfoKHR bi{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
    bi.type = ty; bi.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR; bi.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    bi.geometryCount = ng; bi.pGeometries = g;
    return bi;
}
/* a structure with room for maxPrim[] triangles (instances) in each of its geometries */
static bool rt_as(VkAccelerationStructureTypeKHR ty, const VkAccelerationStructureGeometryKHR* g, uint32_t ng, const uint32_t* maxPrim, RtAs* o) {
    VkAccelerationStructureBuildGeometryInfoKHR bi = rt_info(ty, g, ng);
    VkAccelerationStructureBuildSizesInfoKHR sz{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
    R.Sizes(C->device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &bi, maxPrim, &sz);
    if (!rt_buf(sz.accelerationStructureSize, VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR, &o->buf)) return false;
    VkAccelerationStructureCreateInfoKHR ci{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
    ci.buffer = o->buf.b; ci.size = sz.accelerationStructureSize; ci.type = ty;
    if (R.Create(C->device, &ci, nullptr, &o->as) != VK_SUCCESS) { o->as = VK_NULL_HANDLE; return false; }
    VkAccelerationStructureDeviceAddressInfoKHR ai{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR }; ai.accelerationStructure = o->as;
    o->a = R.AsAddr(C->device, &ai); o->scr = sz.buildScratchSize;
    return true;
}
static VkPipeline rt_comp(const char* spv, VkPipelineLayout pl) {
    VkShaderModule m = loadSpv(spv);
    if (!m) return VK_NULL_HANDLE;
    VkComputePipelineCreateInfo ci{ VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
    ci.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO };
    ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT; ci.stage.module = m; ci.stage.pName = "main"; ci.layout = pl;
    VkPipeline p = VK_NULL_HANDLE; const int own = shf_on() && !s_shfNoDisk.load(); const uint64_t mk = own ? spv_mark(spv) : 0;      /* 30.12.2026 (shf_make): each in a file of its own */
    LARGE_INTEGER fq, t0, t1; QueryPerformanceFrequency(&fq); QueryPerformanceCounter(&t0);
    auto make = [&](VkPipelineCache pc, VkPipeline* o) { const VkResult r = vkCreateComputePipelines(C->device, pc, 1, &ci, nullptr, o); if (r != VK_SUCCESS) *o = VK_NULL_HANDLE; return r; };
    if (own) shf_make(shf_mix(mk, 3u), (uint32_t)mk, &p, make); else make(s_pcache, &p);
    QueryPerformanceCounter(&t1);
    vkDestroyShaderModule(C->device, m, nullptr);
    const double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)fq.QuadPart;
    dcpr_pipeline_note(ms);
    if (ms >= 60.0) s_vkpSlowN++;
    std::lock_guard<std::mutex> lk(s_vkpMtx);        /* 24.12.2026: counted as the others are (vkp_create), or the cache file is not written after them */
    s_vkpN++; s_vkpMs += ms; if (!own) { s_pcNew++; s_pcLastNew = GetTickCount64(); }
    if (ms >= 5.0) std::fprintf(stderr, "vkpipe: %s %.1f ms (pipeline %d, %.0f ms in all)%c", spv, ms, s_vkpN, s_vkpMs, 10);
    return p;
}
static bool rt_pl(const VkDescriptorSetLayout* sl, uint32_t n, uint32_t pcs, VkPipelineLayout* pl) {      /* a layout of several sets */
    VkPushConstantRange pc{ VK_SHADER_STAGE_COMPUTE_BIT, 0, pcs }; VkPipelineLayoutCreateInfo p{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    p.setLayoutCount = n; p.pSetLayouts = sl; p.pushConstantRangeCount = 1; p.pPushConstantRanges = &pc;
    return vkCreatePipelineLayout(C->device, &p, nullptr, pl) == VK_SUCCESS;
}
static bool rt_layout(const VkDescriptorSetLayoutBinding* b, uint32_t n, uint32_t pcs, VkDescriptorSetLayout* dsl, VkPipelineLayout* pl) {
    VkDescriptorSetLayoutCreateInfo d{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; d.bindingCount = n; d.pBindings = b;
    if (vkCreateDescriptorSetLayout(C->device, &d, nullptr, dsl) != VK_SUCCESS) return false;
    VkPushConstantRange pc{ VK_SHADER_STAGE_COMPUTE_BIT, 0, pcs };
    VkPipelineLayoutCreateInfo p{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO }; p.setLayoutCount = 1; p.pSetLayouts = dsl;
    if (pcs) { p.pushConstantRangeCount = 1; p.pPushConstantRanges = &pc; }
    return vkCreatePipelineLayout(C->device, &p, nullptr, pl) == VK_SUCCESS;
}
static VkDescriptorSet rt_set(VkDescriptorSetLayout l) {
    VkDescriptorSetAllocateInfo a{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO }; a.descriptorPool = R.pool; a.descriptorSetCount = 1; a.pSetLayouts = &l;
    VkDescriptorSet s = VK_NULL_HANDLE;
    return vkAllocateDescriptorSets(C->device, &a, &s) == VK_SUCCESS ? s : VK_NULL_HANDLE;
}
static void rt_wr_buf(VkDescriptorSet s, uint32_t bind, VkDescriptorType t, VkBuffer b, VkDeviceSize n = VK_WHOLE_SIZE) {
    VkDescriptorBufferInfo i{ b, 0, n }; VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    w.dstSet = s; w.dstBinding = bind; w.descriptorCount = 1; w.descriptorType = t; w.pBufferInfo = &i;
    vkUpdateDescriptorSets(C->device, 1, &w, 0, nullptr);
}
static void rt_wr_img(VkDescriptorSet s, uint32_t bind, VkDescriptorType t, VkImageView v, VkImageLayout lay) {
    VkDescriptorImageInfo i{ t == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ? R.samp : VK_NULL_HANDLE, v, lay }; VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    w.dstSet = s; w.dstBinding = bind; w.descriptorCount = 1; w.descriptorType = t; w.pImageInfo = &i;
    vkUpdateDescriptorSets(C->device, 1, &w, 0, nullptr);
}
static bool rt_img(VkFormat f, VkImageUsageFlags use, VkImageAspectFlags asp, int w, int h, int layers, VkImage* img, VkDeviceMemory* mem, VkImageView* view) {
    VkImageCreateInfo ici{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    ici.imageType = VK_IMAGE_TYPE_2D; ici.format = f; ici.extent = { (uint32_t)w, (uint32_t)h, 1 }; ici.mipLevels = 1; ici.arrayLayers = (uint32_t)(layers > 0 ? layers : 1);
    ici.samples = VK_SAMPLE_COUNT_1_BIT; ici.tiling = VK_IMAGE_TILING_OPTIMAL; ici.usage = use; ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(C->device, &ici, nullptr, img) != VK_SUCCESS) { *img = VK_NULL_HANDLE; return false; }
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(C->device, *img, &mr);
    VkMemoryAllocateInfo mai{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; mai.allocationSize = mr.size; mai.memoryTypeIndex = memType(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (mai.memoryTypeIndex == ~0u || vkAllocateMemory(C->device, &mai, nullptr, mem) != VK_SUCCESS) return false;
    vkBindImageMemory(C->device, *img, *mem, 0);
    VkImageViewCreateInfo vci{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    vci.image = *img; vci.viewType = layers > 0 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D; vci.format = f; vci.subresourceRange = { asp, 0, 1, 0, ici.arrayLayers };
    return vkCreateImageView(C->device, &vci, nullptr, view) == VK_SUCCESS;
}
static void rt_barrier_img(VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags sa, VkAccessFlags da, VkPipelineStageFlags ss, VkPipelineStageFlags ds, int layers) {
    VkImageMemoryBarrier b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.oldLayout = from; b.newLayout = to; b.srcAccessMask = sa; b.dstAccessMask = da; b.image = img;
    b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, (uint32_t)layers }; b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    vkCmdPipelineBarrier(s_cmd, ss, ds, 0, 0, nullptr, 0, nullptr, 1, &b);
}
static void rt_barrier(VkPipelineStageFlags ss, VkAccessFlags sa, VkPipelineStageFlags ds, VkAccessFlags da) {
    VkMemoryBarrier m{ VK_STRUCTURE_TYPE_MEMORY_BARRIER }; m.srcAccessMask = sa; m.dstAccessMask = da;
    vkCmdPipelineBarrier(s_cmd, ss, ds, 0, 1, &m, 0, nullptr, 0, nullptr);
}
static VkImageView rtf_view(void);                   /* gpu_vk_rt_full.inl */
static void rtf_placed(VkImageView v);
static void rtf_points(void);
/* the raster's places 16 and 17 always hold something: called once, with the descriptor set of the raster (raster_sets) */
static bool rt_stand_ins(void) {
    if (!g_vk_rt) return true;                       /* the raster has no such places on this card */
    if (!R.samp) {
        VkSamplerCreateInfo sci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
        sci.magFilter = sci.minFilter = VK_FILTER_NEAREST; sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(C->device, &sci, nullptr, &R.samp) != VK_SUCCESS) { R.samp = VK_NULL_HANDLE; return false; }
    }
    if (!R.sImg[0]) {
        if (!rt_img(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, 3, &R.sImg[0], &R.sMem[0], &R.sView[0]) ||
            !rt_img(VK_FORMAT_R32G32_UINT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, 0, &R.sImg[1], &R.sMem[1], &R.sView[1]) ||
            !rt_img(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, 0, &R.sImg[2], &R.sMem[2], &R.sView[2])) return false;
        cmdBegin();
        for (int i = 0; i < 3; i++) {
            const int nl = i ? 1 : 3; VkClearColorValue cc{}; VkImageSubresourceRange sr{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, (uint32_t)nl };
            rt_barrier_img(R.sImg[i], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, nl);
            vkCmdClearColorImage(s_cmd, R.sImg[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cc, 1, &sr);
            rt_barrier_img(R.sImg[i], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, nl);
        }
        if (!cmdSubmitWait()) return false;
    }
    rt_wr_img(s_dset, 19, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.mView[3] ? R.mView[3] : R.sView[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    { const VkImageView v = rtf_view(); rt_wr_img(s_dset, 20, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, v ? v : R.sView[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); rtf_placed(v); }
    rt_wr_img(s_dset, 16, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.oView ? R.oView : R.sView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rt_wr_img(s_dset, 17, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.gView ? R.gView : R.sView[1], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    rt_wr_img(s_dset, 18, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.fView ? R.fView : R.sView[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return true;
}
/* the pipeline of the points buffer: the raster's own vertices and its own depth pass (the same texels left out), one sample a pixel */
static bool rt_gpipe(void) {
    if (R.pG) { vkDestroyPipeline(C->device, R.pG, nullptr); R.pG = VK_NULL_HANDLE; }
    if (R.plG) { vkDestroyPipelineLayout(C->device, R.plG, nullptr); R.plG = VK_NULL_HANDLE; }
    {   const VkDescriptorSetLayout sl[2] = { s_dsl, R.dslG };           /* the set and the constants of the raster (s_plLay) + the light of the walls */
        VkPushConstantRange pc{ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128 };
        VkPipelineLayoutCreateInfo p{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO }; p.setLayoutCount = 2; p.pSetLayouts = sl; p.pushConstantRangeCount = 1; p.pPushConstantRanges = &pc;
        if (vkCreatePipelineLayout(C->device, &p, nullptr, &R.plG) != VK_SUCCESS) { R.plG = VK_NULL_HANDLE; return false; }
        R.dslFor = s_dsl; }
    VkAttachmentDescription at[3]{};
    at[0].format = VK_FORMAT_R32G32_UINT; at[0].samples = VK_SAMPLE_COUNT_1_BIT; at[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; at[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; at[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; at[0].finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    at[1] = at[0]; at[1].format = VK_FORMAT_R16G16B16A16_SFLOAT;
    at[2] = at[0]; at[2].format = VK_FORMAT_D32_SFLOAT; at[2].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; at[2].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkAttachmentReference cr[2]{ { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL }, { 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL } }, dr{ 2, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sp{}; sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; sp.colorAttachmentCount = 2; sp.pColorAttachments = cr; sp.pDepthStencilAttachment = &dr;
    VkSubpassDependency dep[2]{};
    dep[0].srcSubpass = VK_SUBPASS_EXTERNAL; dep[0].dstSubpass = 0;
    dep[0].srcStageMask = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dep[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    dep[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dep[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dep[1].srcSubpass = 0; dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; dep[1].dstStageMask = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT; dep[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    VkRenderPassCreateInfo rci{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    rci.attachmentCount = 3; rci.pAttachments = at; rci.subpassCount = 1; rci.pSubpasses = &sp; rci.dependencyCount = 2; rci.pDependencies = dep;
    if (!R.rpG && vkCreateRenderPass(C->device, &rci, nullptr, &R.rpG) != VK_SUCCESS) return false;
    VkShaderModule vs = loadSpv("shaders\\dc_rt_gbuf.vert.spv"), fs = loadSpv("shaders\\dc_rt_gbuf.frag.spv");
    if (!vs || !fs) return false;
    RasterSpec rs{}; rs.repN = s_trepCap; rs.lights = VK_TRUE; rs.relit = VK_TRUE; rs.chr = VK_TRUE; rs.lines = 2; rs.tmat = VK_TRUE;
    const VkSpecializationInfo si = { sizeof s_rspecMap / sizeof s_rspecMap[0], s_rspecMap, sizeof(RasterSpec), &rs };
    VkPipelineShaderStageCreateInfo st[2]{};
    st[0] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }; st[0].stage = VK_SHADER_STAGE_VERTEX_BIT; st[0].module = vs; st[0].pName = "main"; st[0].pSpecializationInfo = dcvk_depth_spec();
    st[1] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }; st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs; st[1].pName = "main"; st[1].pSpecializationInfo = &si;
    VkVertexInputBindingDescription vb[3]{ { 0, VERT_FLOATS * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX }, { 1, 4 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX }, { 2, sizeof(uint32_t), VK_VERTEX_INPUT_RATE_VERTEX } };
    VkVertexInputAttributeDescription va[7]{ { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 }, { 1, 0, VK_FORMAT_R32G32_SFLOAT, 8 }, { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16 }, { 3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32 },
                                             { 4, 0, VK_FORMAT_R32_SFLOAT, 48 }, { 5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0 }, { 6, 2, VK_FORMAT_R32_UINT, 0 } };
    VkPipelineVertexInputStateCreateInfo vin{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    vin.vertexBindingDescriptionCount = 3; vin.pVertexBindingDescriptions = vb; vin.vertexAttributeDescriptionCount = 7; vin.pVertexAttributeDescriptions = va;
    VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO }; ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO }; vp.viewportCount = 1; vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rst{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rst.polygonMode = VK_POLYGON_MODE_FILL; rst.cullMode = VK_CULL_MODE_NONE; rst.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rst.lineWidth = 1.f;
    VkPipelineMultisampleStateCreateInfo ms{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO }; ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO }; ds.depthTestEnable = ds.depthWriteEnable = VK_TRUE; ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    VkPipelineColorBlendAttachmentState ba[2]{}; ba[0].colorWriteMask = ba[1].colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO }; cb.attachmentCount = 2; cb.pAttachments = ba;
    const VkDynamicState dy[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dst{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO }; dst.dynamicStateCount = 2; dst.pDynamicStates = dy;
    VkGraphicsPipelineCreateInfo gp{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    gp.stageCount = 2; gp.pStages = st; gp.pVertexInputState = &vin; gp.pInputAssemblyState = &ia; gp.pViewportState = &vp; gp.pRasterizationState = &rst; gp.pMultisampleState = &ms;
    gp.pDepthStencilState = &ds; gp.pColorBlendState = &cb; gp.pDynamicState = &dst; gp.layout = R.plG; gp.renderPass = R.rpG;
    const bool ok = vkp_create(&gp, &R.pG, "the points of the rays") == VK_SUCCESS && R.pG;
    vkDestroyShaderModule(C->device, vs, nullptr); vkDestroyShaderModule(C->device, fs, nullptr);
    return ok;
}
/* 24.12.2026: the layouts and the shaders apart from the rest: the layouts are quick, the shaders take seconds and are made in the background (rt_shaders) */
static bool rt_layouts(void) {
    if (R.dslG) return true;
    const VkShaderStageFlags cs = VK_SHADER_STAGE_COMPUTE_BIT;
    const VkDescriptorType SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, UB = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, IS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SI = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, TA = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    const VkDescriptorSetLayoutBinding bL[6] = { { 0, SB, 1, cs, nullptr }, { 1, SB, 1, cs, nullptr }, { 2, SB, 1, cs, nullptr }, { 3, SB, 1, cs, nullptr }, { 4, UB, 1, cs, nullptr }, { 5, SB, 1, cs, nullptr } };
    const VkDescriptorSetLayoutBinding bS[10] = { { 0, TA, 1, cs, nullptr }, { 4, UB, 1, cs, nullptr }, { 6, UB, 1, cs, nullptr }, { 7, IS, 1, cs, nullptr }, { 8, SI, 1, cs, nullptr }, { 9, SI, 1, cs, nullptr }, { 10, SB, 1, cs, nullptr },
                                                 { 11, SB, 1, cs, nullptr }, { 12, SB, 1, cs, nullptr }, { 13, IS, 1, cs, nullptr } };
    const VkDescriptorSetLayoutBinding bW[10] = { { 0, TA, 1, cs, nullptr }, { 1, SB, 1, cs, nullptr }, { 2, SB, 1, cs, nullptr }, { 3, SB, 1, cs, nullptr }, { 4, UB, 1, cs, nullptr }, { 5, SB, 1, cs, nullptr }, { 9, IS, 1, cs, nullptr },
                                                 { 11, IS, 1, cs, nullptr }, { 12, SB, 1, cs, nullptr }, { 14, SB, 1, cs, nullptr } };
    const VkDescriptorSetLayoutBinding bR[7] = { { 4, UB, 1, cs, nullptr }, { 6, UB, 1, cs, nullptr }, { 7, IS, 1, cs, nullptr }, { 8, IS, 1, cs, nullptr }, { 9, SI, 1, cs, nullptr }, { 10, SI, 1, cs, nullptr }, { 11, SB, 1, cs, nullptr } };
    const VkDescriptorSetLayoutBinding bB[7] = { { 4, UB, 1, cs, nullptr }, { 6, UB, 1, cs, nullptr }, { 7, IS, 1, cs, nullptr }, { 8, IS, 1, cs, nullptr }, { 9, SI, 1, cs, nullptr }, { 10, IS, 1, cs, nullptr }, { 11, IS, 1, cs, nullptr } };
    const VkDescriptorSetLayoutBinding bG = { 0, SB, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr };
    const VkDescriptorSetLayoutBinding bF[7] = { { 4, UB, 1, cs, nullptr }, { 6, UB, 1, cs, nullptr }, { 7, IS, 1, cs, nullptr }, { 8, IS, 1, cs, nullptr }, { 9, IS, 1, cs, nullptr }, { 10, SB, 1, cs, nullptr }, { 11, SI, 1, cs, nullptr } };
    if (!rt_layout(bL, 6, 80, &R.dslL, &R.plL) || !rt_layout(bS, 10, 0, &R.dslS, &R.plS) || !rt_layout(bF, 7, 0, &R.dslF, &R.plF) || !rt_layout(bW, 10, 16, &R.dslW, &R.plW) || !rt_layout(bB, 7, 32, &R.dslB, &R.plB)) return false;
    {   VkDescriptorSetLayoutCreateInfo d{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; d.bindingCount = 7; d.pBindings = bR;
        if (vkCreateDescriptorSetLayout(C->device, &d, nullptr, &R.dslR) != VK_SUCCESS) return false;
        const VkDescriptorSetLayout sl[3] = { R.dslR, R.dslW, R.dslL };      /* its own, the room and the bodies (as the walls' light), the vertices of the frame */
        if (!rt_pl(sl, 3, 32, &R.plR)) return false; }
    {   VkDescriptorSetLayoutCreateInfo d{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; d.bindingCount = 1; d.pBindings = &bG;
        if (vkCreateDescriptorSetLayout(C->device, &d, nullptr, &R.dslG) != VK_SUCCESS) return false; }
    return true;
}
static bool rt_pipes(void) {                         /* the shaders of Partial that are not there yet, side by side */
    const struct { const char* f; VkPipeline* p; VkPipelineLayout l; } q[7] = {
        { "shaders\\dc_rt_refl.comp.spv", &R.pR, R.plR }, { "shaders\\dc_rt_shadow.comp.spv", &R.pS, R.plS }, { "shaders\\dc_rt_fill.comp.spv", &R.pW, R.plW }, { "shaders\\dc_rt_live.comp.spv", &R.pL, R.plL },
        { "shaders\\dc_rt_filter.comp.spv", &R.pF, R.plF }, { "shaders\\dc_rt_blur.comp.spv", &R.pB, R.plB }, { "shaders\\dc_rt_up.comp.spv", &R.pU, R.plB } };
    int need = 0; for (const auto& e : q) need += !*e.p;
    shp_begin(1); for (int i = 0; i < 7; i++) if (!*q[i].p) shp_job(1, i, i ? 700.f : 1900.f);
    if (need) vkp_par(7, [&](int i) { if (!*q[i].p) { shp_go(1, i, 0); *q[i].p = rt_comp(q[i].f, q[i].l); shp_go(1, i, 1); } });
    for (const auto& e : q) if (!*e.p) return false;
    return true;
}
static bool rt_objects(void) {
#define RTF(n, t, s) R.n = (t)vkGetDeviceProcAddr(C->device, s); if (!R.n) return false
    RTF(Create, PFN_vkCreateAccelerationStructureKHR, "vkCreateAccelerationStructureKHR"); RTF(Destroy, PFN_vkDestroyAccelerationStructureKHR, "vkDestroyAccelerationStructureKHR");
    RTF(Sizes, PFN_vkGetAccelerationStructureBuildSizesKHR, "vkGetAccelerationStructureBuildSizesKHR"); RTF(Build, PFN_vkCmdBuildAccelerationStructuresKHR, "vkCmdBuildAccelerationStructuresKHR");
    RTF(AsAddr, PFN_vkGetAccelerationStructureDeviceAddressKHR, "vkGetAccelerationStructureDeviceAddressKHR"); RTF(BufAddr, PFN_vkGetBufferDeviceAddress, "vkGetBufferDeviceAddress");
#undef RTF
    VkPhysicalDeviceAccelerationStructurePropertiesKHR ap{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR };
    VkPhysicalDeviceProperties2 p2{ VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2 }; p2.pNext = &ap; vkGetPhysicalDeviceProperties2(C->phys, &p2);
    R.scrAlign = ap.minAccelerationStructureScratchOffsetAlignment ? ap.minAccelerationStructureScratchOffsetAlignment : 256;
    const VkBufferUsageFlags in = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
    if (!rt_buf((VkDeviceSize)RT_ROOM_MAX * 36, in, &R.roomPos) || !rt_buf((VkDeviceSize)RT_ROOM_MAX * 32, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, &R.roomAttr) ||
        !rt_buf((VkDeviceSize)RT_LIVE_MAX * 36, in, &R.livePos) || !rt_buf((VkDeviceSize)RT_LIVE_MAX * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &R.liveTri) ||
        !rt_buf(sizeof(RtChr), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, &R.lamps) || !rt_buf((VkDeviceSize)MAX_VERTS * 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &R.fill) ||
        !rt_buf(4 * sizeof(VkAccelerationStructureInstanceKHR), in, &R.inst) || !rt_buf(4096, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, &R.fr)) return false;
    VkAccelerationStructureGeometryKHR g[2]; const uint32_t mr[2] = { RT_ROOM_MAX, RT_ROOM_MAX }, ml[1] = { RT_LIVE_MAX }, mt[1] = { 2 };
    rt_geo_tri(&g[0], R.roomPos.a, RT_ROOM_MAX * 3 - 1, VK_GEOMETRY_OPAQUE_BIT_KHR); rt_geo_tri(&g[1], R.roomPos.a, RT_ROOM_MAX * 3 - 1, VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR);
    if (!rt_as(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, g, 2, mr, &R.room)) return false;
    rt_geo_tri(&g[0], R.livePos.a, RT_LIVE_MAX * 3 - 1, VK_GEOMETRY_OPAQUE_BIT_KHR);
    if (!rt_as(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, g, 1, ml, &R.live)) return false;
    rt_geo_inst(&g[0], R.inst.a);
    if (!rt_as(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, g, 1, mt, &R.top)) return false;
    const VkDeviceSize al = R.scrAlign;
    if (!rt_buf(R.room.scr + al, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &R.scrRoom) || !rt_buf(R.live.scr + R.top.scr + 2 * al, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &R.scrLive)) return false;
    if (!rt_layouts()) return false;
    const VkDescriptorType SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, UB = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, IS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SI = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, TA = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    const VkDescriptorPoolSize ps[5] = { { SB, 128 }, { UB, 56 }, { IS, 64 }, { SI, 24 }, { TA, 16 } };
    VkDescriptorPoolCreateInfo dp{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; dp.maxSets = 32; dp.poolSizeCount = 5; dp.pPoolSizes = ps;
    if (vkCreateDescriptorPool(C->device, &dp, nullptr, &R.pool) != VK_SUCCESS) return false;
    R.dsS = rt_set(R.dslS); R.dsF = rt_set(R.dslF); R.dsG = rt_set(R.dslG);
    R.dsR = rt_set(R.dslR); for (VkDescriptorSet& s : R.dsB) s = rt_set(R.dslB);
    if (!R.dsS || !R.dsF || !R.dsG || !R.dsR || !R.dsB[0] || !R.dsB[1] || !R.dsB[2]) return false;
    for (VkDescriptorSet& s : R.dsW) if (!(s = rt_set(R.dslW))) return false;
    for (int k = -1; k < 8; k++) { const VkDescriptorSet s = k < 0 ? R.dsS : R.dsW[k];
        VkWriteDescriptorSetAccelerationStructureKHR wa{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR }; wa.accelerationStructureCount = 1; wa.pAccelerationStructures = &R.top.as;
        VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }; w.pNext = &wa; w.dstSet = s; w.dstBinding = 0; w.descriptorCount = 1; w.descriptorType = TA;
        vkUpdateDescriptorSets(C->device, 1, &w, 0, nullptr); }
    rt_wr_buf(R.dsG, 0, SB, R.fill.b); rt_wr_buf(R.dsS, 12, SB, R.lamps.b); rt_wr_buf(R.dsS, 11, SB, R.roomAttr.b);
    for (VkDescriptorSet s : R.dsW) { rt_wr_buf(s, 1, SB, R.livePos.b); rt_wr_buf(s, 2, SB, R.liveTri.b); rt_wr_buf(s, 3, SB, R.roomAttr.b); rt_wr_buf(s, 4, UB, s_shUbo, s_shUboRange); rt_wr_buf(s, 5, SB, R.fill.b); rt_wr_buf(s, 12, SB, R.lamps.b); rt_wr_buf(s, 14, SB, R.fill.b); }      /* 14 - Full's polygons once they are there */
    rt_wr_buf(R.dsR, 11, SB, R.roomPos.b);
    for (VkDescriptorSet s : { R.dsS, R.dsF, R.dsR, R.dsB[0], R.dsB[1], R.dsB[2] }) { rt_wr_buf(s, 4, UB, s_shUbo, s_shUboRange); rt_wr_buf(s, 6, UB, R.fr.b, sizeof(RtFrame)); }
    return rt_pipes() && rt_gpipe();
}
static void rt_free_targets(void) {
    if (R.fbG) { vkDestroyFramebuffer(C->device, R.fbG, nullptr); R.fbG = VK_NULL_HANDLE; }
    pp_freeImage(&R.gImg, &R.gMem, &R.gView); pp_freeImage(&R.zImg, &R.zMem, &R.zView); pp_freeImage(&R.oImg, &R.oMem, &R.oView); pp_freeImage(&R.fImg, &R.fMem, &R.fView);
    for (int i = 0; i < 2; i++) pp_freeImage(&R.rImg[i], &R.rMem[i], &R.rView[i]);
    for (int i = 0; i < 4; i++) pp_freeImage(&R.mImg[i], &R.mMem[i], &R.mView[i]);
    rt_unbuf(&R.tile); R.w = R.h = 0;
}
static bool rt_targets(int w, int h) {
    if (R.w == w && R.h == h) return true;
    pre_mut();                                       /* a picture recorded ahead or still at the card may use what changes here */
    if (vk_pending() || s_pendKind) async_guard("rt");
    vkDeviceWaitIdle(C->device);
    rt_free_targets();
    const VkImageUsageFlags sm = VK_IMAGE_USAGE_SAMPLED_BIT, st = VK_IMAGE_USAGE_STORAGE_BIT;
    bool ok = rt_img(VK_FORMAT_R32G32_UINT, sm | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT, w, h, 0, &R.gImg, &R.gMem, &R.gView) &&
              rt_img(VK_FORMAT_R16G16B16A16_SFLOAT, sm | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT, w, h, 0, &R.fImg, &R.fMem, &R.fView) &&
              rt_img(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, w, h, 0, &R.zImg, &R.zMem, &R.zView) &&
              rt_img(VK_FORMAT_R8G8B8A8_UNORM, sm | st, VK_IMAGE_ASPECT_COLOR_BIT, w, h, 3, &R.oImg, &R.oMem, &R.oView);
    for (int i = 0; i < 4 && ok; i++) ok = rt_img(VK_FORMAT_R16G16B16A16_SFLOAT, sm | st, VK_IMAGE_ASPECT_COLOR_BIT, i < 3 ? (w + 1) / 2 : w, i < 3 ? (h + 1) / 2 : h, 0, &R.mImg[i], &R.mMem[i], &R.mView[i]);
    for (int i = 0; i < 2 && ok; i++) ok = rt_img(VK_FORMAT_R8G8B8A8_UNORM, sm | st, VK_IMAGE_ASPECT_COLOR_BIT, w, h, 0, &R.rImg[i], &R.rMem[i], &R.rView[i]);
    ok = ok && rt_buf((VkDeviceSize)((w + 7) / 8) * (VkDeviceSize)((h + 7) / 8) * 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &R.tile);
    if (ok) {
        const VkImageView av[3] = { R.gView, R.fView, R.zView };
        VkFramebufferCreateInfo f{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO }; f.renderPass = R.rpG; f.attachmentCount = 3; f.pAttachments = av; f.width = (uint32_t)w; f.height = (uint32_t)h; f.layers = 1;
        ok = vkCreateFramebuffer(C->device, &f, nullptr, &R.fbG) == VK_SUCCESS;
    }
    if (!ok) { rt_free_targets(); return false; }
    const VkDescriptorType IS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SI = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    const VkImageLayout RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, GE = VK_IMAGE_LAYOUT_GENERAL;
    rt_wr_img(R.dsS, 7, IS, R.gView, RO); rt_wr_img(R.dsS, 8, SI, R.rView[0], GE); rt_wr_img(R.dsS, 9, SI, R.rView[1], GE); rt_wr_buf(R.dsS, 10, SB, R.tile.b); rt_wr_img(R.dsS, 13, IS, R.fView, RO);
    rt_wr_img(R.dsF, 7, IS, R.gView, RO); rt_wr_img(R.dsF, 8, IS, R.rView[0], GE); rt_wr_img(R.dsF, 9, IS, R.rView[1], GE); rt_wr_buf(R.dsF, 10, SB, R.tile.b); rt_wr_img(R.dsF, 11, SI, R.oView, GE);
    rt_wr_img(s_dset, 16, IS, R.oView, RO); rt_wr_img(s_dset, 17, IS, R.gView, RO); rt_wr_img(s_dset, 18, IS, R.fView, RO); rt_wr_img(s_dset, 19, IS, R.mView[3], RO);
    rt_wr_img(R.dsR, 7, IS, R.gView, RO); rt_wr_img(R.dsR, 9, SI, R.mView[0], GE); rt_wr_img(R.dsR, 10, SI, R.mView[2], GE);
    for (int i = 0; i < 2; i++) { rt_wr_img(R.dsB[i], 7, IS, R.gView, RO); rt_wr_img(R.dsB[i], 8, IS, R.mView[i], GE); rt_wr_img(R.dsB[i], 9, SI, R.mView[1 - i], GE); rt_wr_img(R.dsB[i], 10, IS, R.mView[2], GE); }
    rt_wr_img(R.dsB[2], 7, IS, R.gView, RO); rt_wr_img(R.dsB[2], 8, IS, R.mView[0], GE); rt_wr_img(R.dsB[2], 9, SI, R.mView[3], GE); rt_wr_img(R.dsB[2], 10, IS, R.mView[2], GE); for (VkDescriptorSet s : R.dsB) rt_wr_img(s, 11, IS, R.fView, RO);      /* the whole picture */
    rtf_points();
    R.w = w; R.h = h; R.fresh = 1;
    std::fprintf(stderr, "rt: pictures of the rays %dx%d%c", w, h, 10);
    return true;
}
/* ---- the option --------------------------------------------------------------------------------------------------------------------------------------------- */
static int s_rtMode = 0;                            /* ... as this tick has it (rt_prepare): the frames between the ticks are of another thread, and the option may be turned at any moment */
extern "C" { int g_dc_gfx_rt = 0; }                  /* GRAPHICS -> Path Tracing (main.cpp): 0 off, 1 - Partial: what is alive and the reflections, 2 - Full: all the light of the room; DC_RT_ON - from the start */
static int rt_wanted(void) {
    static int env = -2;
    if (env == -2) { const char* e = getenv("DC_RT_ON"); env = (e && *e >= '0' && *e <= '2') ? *e - '0' : -1; if (env >= 0) g_dc_gfx_rt = env; }
    return g_vk_rt && R.ok >= 0 && g_dc_gfx_rt > 0 && !s_rasterSafe && s_shUboMap && s_shOk;
}
static int rt_feat(void) { return rt_wanted() && dc_light_shadows(); }     /* raster_feat_want: the raster's shaders with DC_F_RT */
extern "C" float g_dc_rt_try[8]; float g_dc_rt_try[8] = { -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f, -1.f };      /* the port of the tests (debug_server.c gfx_rt) */
static float rt_envf(const char* n, float d, float lo, float hi) { const char* e = getenv(n); const float v = (e && *e) ? (float)atof(e) : d; return v < lo ? lo : v > hi ? hi : v; }
/* the room's lamps as they light the characters (the row rl_chr_row writes for dc_raster.frag rlChrLit) with the size and the own box of each (rl_fix_from): in the
 * commands of a frame of a tick, when they change. R.nChr = 0 - the characters are not lit by the room's lamps here */
static int rtf_lin(void); static uint32_t rtf_scale_bits(void); static float rtf_glow(void);
static int rt_chars_on(void) { static int on = -1; if (on < 0) { const char* e = getenv("DC_RT_CHARS"); on = (e && *e == '0') ? 0 : 1; } return on; }      /* DC_RT_CHARS=0 - the characters keep the rules they have without the rays (24.12.2026: and Full stays Full) */
/* 27.12.2026. His words: "I play with RTX now ... in the very first scene, at the very beginning, the light is a little different, and then it switches to another light. That must not be: it must be from the start the way it switched to". The table was
 * filled only in a frame with a character in the picture (lmdp[1].x is set when there is somebody to light). A picture without them - the first scene till the first soldier comes in, 5.4 s; the puzzle with the batteries; any shot of a thing - had no lamps for
 * the rays: Full showed the map of the studio there and changed over to the rays with the first character, and back. Now the lamps are there with the map of the room. DC_RT_LAMPS_ALONE=0 - only with a character, as before */
static int rt_lamps_alone(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_LAMPS_ALONE"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt: the lamps of the room are there for the rays with nobody in the picture too: %s (DC_RT_LAMPS_ALONE=0 - only with a character, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static void rt_lamps_put(void) {
    R.nChr = R.nDir = R.lampsOk = 0;
    const LmMap* J = chr_map();                       /* 24.12.2026: whose lamps light the characters - the room's map (Full) or chl_frame's (Characters) */
    if (!J || !J->relight || (s_shUboMap[s_chlOn ? SH_UBO_CHP + 4 : SH_UBO_LM + 12] < 0.5f && !(s_rlLampsHere && rt_lamps_alone()))) return;
    static RtChr K; memset(&K, 0, sizeof K);
    const int nb = std::min(std::min(J->nb, (int)LM_FIXMAX), 64), nd = std::min(J->ndir, 2);
    static float pr = -1.f; if (pr < 0.f) pr = rt_envf("DC_RT_POINT", 40.f, 0.f, 500.f);                          /* the radius of a lamp that has no size of its own, mm */
    K.sky[3] = dc_rt_room_sky(K.sky) ? 1.f : 0.f;
    for (int d = 0; d < nd; d++) {
        for (int q = 0; q < 3; q++) { K.dc[d][q] = J->dir[d][q] * s_rlChrK[q]; K.dl[d][q] = J->dir[d][3 + q]; }
        memcpy(K.da[d * 3], J->dpa[d], 12 * sizeof(float));
        if (!(K.da[d * 3][0] > 0.5f) && K.sky[3] > 0.5f) for (int q = 0; q < 3; q++) K.dc[d][q] = 0.f;      /* the light the game gives to its bodies, from nowhere: it is no moon - under the sky he sets the moon himself (From its place), without it his map has none either */
    }
    const float ind = rl_chr_cfg().ind;
    for (int q = 0; q < 3; q++) K.fill[q] = s_rlChrInd[q];
    K.fill[3] = ind; K.more[0] = 1.f / dc_rt_room_albedo();
    for (int q = 0; q < 3; q++) K.more[1 + q] = J->amb[q] * s_rlChrK[q];
    for (int q = 0; q < 3; q++) K.kc[q] = 1.f / std::max(s_rlChrK[q], 1e-3f);
    K.dc[1][3] = rtf_glow();                         /* 24.12.2026: Full - how strong the glowing textures light a character (dc_rt_fill.comp); dc[0][3] - the share of the ambient, from the light of the room (rtf_light) */
    K.kc[3] = rtf_lin() ? -1.f : 0.f;                /* Full without his map (and the characters of Partial): the light is summed linear; its exposure comes with the light of the room (rtf_light) */
    for (int b = 0; b < nb; b++) {
        const LmFix& F = J->fx[b]; RtChrLamp& L = K.l[b];
        for (int q = 0; q < 3; q++) {
            L.c[q] = F.c[q]; L.col[q] = F.N[q] * s_rlChrK[q]; L.sd[q] = F.sd[q]; L.su[q] = F.su[q]; L.sv[q] = F.sv[q]; L.ax[q] = F.ax[q];
            L.lo[q] = F.b[q] - 24.f; L.hi[q] = F.b[3 + q] + 24.f;
        }
        L.c[3] = F.R; L.col[3] = (float)F.kind; L.sd[3] = F.ang[0]; L.su[3] = F.ang[1]; L.sv[3] = F.soft;
        L.ar[0] = F.area[0]; L.ar[1] = F.area[1]; L.ar[2] = F.rect ? 1.f : 0.f;
        L.ax[3] = (rl_chr_cfg().cap && F.hl > 0.5f) ? F.hl : 0.f;
        float r = F.capR;
        if (F.hl <= 0.5f && F.kind != 2 && F.ns > 1) { const float d0 = F.sp[0][0] - F.c[0], d1 = F.sp[0][1] - F.c[1], d2 = F.sp[0][2] - F.c[2]; r = sqrtf(d0 * d0 + d1 * d1 + d2 * d2); }
        L.ar[3] = std::max(r, pr);
    }
    uint64_t key = 1469598103934665603ull; const uint32_t* w = (const uint32_t*)&K;
    const size_t nw = (sizeof K - sizeof K.l + sizeof(RtChrLamp) * (size_t)nb) / 4;
    uint64_t kr = key; const size_t im = offsetof(RtChr, more) / 4;
    for (size_t i = 0; i < nw; i++) { key ^= w[i]; key *= 1099511628211ull; if (i != im) { kr ^= w[i]; kr *= 1099511628211ull; } }
    R.lampRoom = kr;                                  /* without the mean brightness of the textures drawn now (only the bodies ask for it): it trembles with what is drawn, and the light of the room would never come to rest */
    if (key != R.lampKey) { R.lampKey = key; vkCmdUpdateBuffer(s_cmd, R.lamps.b, 0, nw * 4, &K); rt_barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT); }
    R.nChr = nb; R.nDir = nd; R.lampsOk = 1;
}
#include "gpu_vk_rt_full.inl"
static VkImageView rtf_view(void) { return rtf_part() && RF.xView ? RF.xView : RF.eView[2]; }
static void rtf_placed(VkImageView v) { RF.at20 = v; }
/* ⭐ 24.12.2026: THE SHADERS OF THE RAYS - IN THE BACKGROUND FIRST. Compiled in the frame that first wanted them they stood the game still: Partial 1.9 s, Full 6.3 s on
 * an i9 (the first switch-on after an update; then they lie in dc_pipelines.bin). Now a thread below everything of the game makes them, the picture and the materials
 * stay as they were until they are there - and until the raster's own set with the code of the rays is (raster_feat_sync makes it in the background as well) - and a
 * line on the screen says what is going on (main.cpp dc_osd_draw). DC_RT_PREWARM=0 - in the frame, as before */
static std::atomic<int> s_rtSh[2];                   /* Partial's, Full's: 0 - not asked for yet, 1 - being made, 2 - there, 3 - to be made in the frame (no thread, a failure, DC_RT_PREWARM=0) */
static std::atomic<int> s_rtUse{ 0 };                /* the rays are in the picture */
static std::atomic<unsigned long long> s_rtWaitAt{ 0 };      /* since when the option waits for its shaders; 0 - it does not */
static int rt_shaders(int k) {
    int st = s_rtSh[k].load(std::memory_order_acquire);
    if (!st) {
        static int on = -1; if (on < 0) { const char* e = getenv("DC_RT_PREWARM"); on = (e && *e == '0') ? 0 : 1; }
        st = 3;
        if (on && (k ? rtf_layouts() : rt_layouts())) {
            s_rtSh[k] = st = 1;
            try { if (dc_thread_test_fail()) throw 1;
                  std::thread([k] { dcpr_thread_name(L"dc_shader_prewarm"); VkpBg bg(nullptr, 0u); const bool ok = k ? rtf_pipes() : rt_pipes(); s_rtSh[k].store(ok ? 2 : 3, std::memory_order_release); }).detach(); }
            catch (...) { dc_thread_fail("the shaders of the rays"); st = 3; }
        }
        if (st == 3) s_rtSh[k] = 3;
    }
    return st >= 2;
}
extern "C" int dcvk_rt_in_use(void) { return !s_rtUse.load(std::memory_order_relaxed) ? 0 : g_dc_gfx_rt >= 2 && RF.ok > 0 ? 2 : 1; }      /* gpu.c rt_mats: the materials of the rays come and go with the rays; 1 - Partial, 2 - Full */
extern "C" int dcvk_rt_waits(void) {                 /* main.cpp dc_osd_draw: ms the option has been waiting for its shaders, 0 - it is not */
    const unsigned long long t = s_rtWaitAt.load(std::memory_order_relaxed), n = GetTickCount64();
    return t && n > t ? (int)(n - t) : 0;
}
extern "C" int dcvk_rt_pct(void) {                   /* 29.12.2026: ... how much of them is ready, 0..99; it never goes back while one wait lasts */
    static std::atomic<unsigned long long> of{ 0 }; static std::atomic<int> top{ 0 }; const unsigned long long t = s_rtWaitAt.load(std::memory_order_relaxed);
    if (!t) return 100;
    if (of.exchange(t) != t) top = 0;
    int p = (s_featPipes & 512) ? 100 : s_featPrep.load() == 2 ? 99 : s_featPrepFor >= 0 && (s_featPrepFor & 512) ? shp_pct(0) : 0;
    if (s_rtSh[0].load() < 2) p = std::min(p, shp_pct(1));
    if (g_dc_gfx_rt >= 2 && s_rtSh[1].load() < 2) p = std::min(p, shp_pct(2));
    p = std::max(0, std::min(99, p)); if (p < top.load()) p = top.load(); else top = p;
    return p;
}
/* before the commands of a frame A: everything that may have to be made anew, the room of this tick. 1 - the rays can go in this frame */
static int s_rtNow = 0;
static int rt_prepare(int w, int h) {                /* w = 0 - no world in this frame (a menu, a flat picture) */
    s_rtNow = 0; s_rtMode = g_dc_gfx_rt;
    if (s_shUboMap) s_shUboMap[SH_UBO_RTC] = 0.f;
    const int fw = raster_feat_want();
    if (!(fw & 512) || s_featBad == fw) { s_rtUse = 0; s_rtWaitAt = 0; return 0; }      /* not asked for; the raster's set with the code of the rays could not be made */
    {   const int full = rtf_wanted(), own = rt_shaders(0), all = (!full || rt_shaders(1)) && own;      /* Full: both at once, in a menu too */
        const int set = (s_featPipes & 512) != 0;          /* the raster's shaders with the code of the rays */
        if (own && set && all) s_rtWaitAt = 0; else if (!s_rtWaitAt.load()) s_rtWaitAt = GetTickCount64();
        if (!own || !set) { s_rtUse = 0; return 0; }
        s_rtUse = 1;
        if (!full && !s_rtSh[1].load(std::memory_order_relaxed)) rt_shaders(1); }      /* Partial is in the picture: Full's are made too, in free time - the next step of F5 finds them there */
    if (w <= 0) return 0;
    if (!R.ok) {
        R.ok = rt_objects() ? 1 : -1;
        std::fprintf(stderr, "rt: rays for what is alive - %s%c", R.ok > 0 ? "ready (DC_RT=0 - the device without them, as before)" : "could not be set up, the shadow maps stay", 10);
        if (R.ok < 0) return 0;
    }
    if (!rt_targets(w, h)) { R.ok = -1; return 0; }
    if (R.dslFor != s_dsl && !rt_gpipe()) { R.ok = -1; return 0; }        /* the raster's set was made anew (more textures of the mods) */
    if (C->vramView != R.vramV) { R.vramV = C->vramView; rt_wr_img(R.dsR, 8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.vramV, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); }
    rtf_prepare(w, h);
    s_rtNow = 1;
    return 1;
}
/* the light map of the room as it is NOW: on entering a room it is taken anew after rt_prepare, in the same frame (gpu_vk_raster.cpp dcvk_render) */
static VkDescriptorSet rt_lm_sync(int full) {        /* full - the map of the rays (gpu_vk_rt_full.inl) instead of his; the set that holds it */
    const unsigned key = s_lmGen + 1u; const int f = full ? 1 : 0;
    if (R.wKey[f] == key) return R.dsW[R.wAt[f]];
    const bool real = s_lmImg[0] && s_lmImg[2] && s_lmView[0] && s_lmView[2] && s_lmSampL && s_lmSampN;
    R.wKey[f] = key; R.lmReal = real; R.wNext = (R.wNext + 1) & 7; R.wAt[f] = R.wNext; const VkDescriptorSet to = R.dsW[R.wNext];
    for (int i = 0; i < 2; i++) {
        VkDescriptorImageInfo ii{ real ? (i ? s_lmSampN : s_lmSampL) : R.samp, real ? s_lmView[i * 2] : R.sView[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
        if (full && !i) ii = { RF.lin, RF.aView[3], VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet wr{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        wr.dstSet = to; wr.dstBinding = i ? 11 : 9; wr.descriptorCount = 1; wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; wr.pImageInfo = &ii;
        vkUpdateDescriptorSets(C->device, 1, &wr, 0, nullptr);
    }
    return to;
}
static void rt_upload(VkBuffer b, VkDeviceSize at, const void* p, size_t n) {      /* through the command buffer: the picture before may still read the old ones */
    const uint8_t* s = (const uint8_t*)p;
    while (n) { const size_t k = n > 65536 ? 65536 : n; vkCmdUpdateBuffer(s_cmd, b, at, k, s); s += k; at += k; n -= k; }
}
static int rt_split_at(void) { static int v = -1; if (v < 0) { const char* e = getenv("DC_RT_SPLIT"); v = e ? atoi(e) : 0; } return v; }
static VkDescriptorSet rt_live_set(VkBuffer vb, VkBuffer rv, VkBuffer pv) {
    for (int i = 0; i < R.nLive; i++) if (R.live_ds[i].vb == vb && R.live_ds[i].rv == rv && R.live_ds[i].pv == pv) return R.live_ds[i].s;
    if (R.nLive >= 8) return VK_NULL_HANDLE;
    VkDescriptorSet s = rt_set(R.dslL);
    if (!s) return s;
    const VkDescriptorType SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    rt_wr_buf(s, 0, SB, vb); rt_wr_buf(s, 1, SB, rv); rt_wr_buf(s, 2, SB, pv); rt_wr_buf(s, 3, SB, R.livePos.b); rt_wr_buf(s, 4, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s_shUbo, s_shUboRange); rt_wr_buf(s, 5, SB, R.liveTri.b);
    R.live_ds[R.nLive++] = { vb, rv, pv, s };
    return s;
}
/* the rays of one shown frame, before its main pass. vb/rv/pv, nv, runs - its vertices and the runs of the ones that throw shadows; wpc - its camera (nullptr - the
 * tick's), pairs - the pieces go by their pairs (then roomPair - the pair of the room's body, -1 - none); view - the display rectangle; draws - its draws */
/* 24.12.2026: the raster's settings for the points of the rays in the picture of a tick (between the ticks they come with the constants of the raster): without the rounding of the texel coordinate what lies on the
 * border of two texels - rails, posts, lamps - stood in the points full of holes and took the light of what is behind it. DC_RT_POINTS_UV=0 - as before */
static float rt_pc7(void) { static int v = -1; if (v < 0) { const char* e = getenv("DC_RT_POINTS_UV"); v = (e && *e == '0') ? 0 : 1; } return v ? fx_pc7() : 1.f; }
/* 27.12.2026. His words (slot 11, ST309): "the leaves that burst open when the dinosaur appears flicker. The light and shade". In a scene with the camera of the game the pictures between two ticks lead every piece its share of the way (its pair, dc_raster.vert);
 * the rays had the room as it stands at the tick alone. The leaves of the hatch turn by 22 degrees a tick: in the pictures between, a part of a leaf was drawn behind the place it still had for the rays, and stood in the shadow of itself - dark bands, a different one
 * in every picture. Now the triangles of a piece go the same share of the same way, in every picture that leads its pieces so. DC_RT_BETWEEN=0 - as at the tick, as before */
struct RtRunC { uint32_t tag, key; int first, n, thru; float lo[3], hi[3]; int row; };
struct RtBent { int first, n, kind; bool operator==(const RtBent& o) const { return first == o.first && n == o.n && kind == o.kind; } };      /* kind: 1 - led by its pair, 2 - out of the way of the light */
static std::vector<RtRunC> s_rtRun; static std::vector<float> s_rtBase; static std::vector<RtBent> s_rtBent;      /* the pieces; the triangles as they stand at the tick; those of them that are uploaded elsewhere now */
/* 27.12.2026, the same scene: the lamp of that lift hangs 26 cm under the hatch, and a leaf swings right through it, there and back: every time the shadow of the leaf went over the whole cabin from one side to the other within a tick, and the room flashed. What can go
 * through the place of a lamp cannot stand in its light: a piece that MOVES and comes within 200 mm of a lamp (a point or a tube; not a big face) hides no light from then on, till the room changes. DC_RT_SWEPT=0 - it does, as before */
static std::vector<uint32_t> s_rtThru; static std::unordered_map<uint32_t, std::array<float, 6>> s_rtWas; static int s_rtThruRoom = -1;
static int rt_swept(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_SWEPT"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt: a piece that goes through the place of a lamp hides no light: %s (DC_RT_SWEPT=0 - it does, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static float rt_tri_d2(const float* P, const float* t) {  /* how far a point is from a triangle, squared (Ericson 5.1.5) */
    float ab[3], ac[3], ap[3]; for (int c = 0; c < 3; c++) { ab[c] = t[3 + c] - t[c]; ac[c] = t[6 + c] - t[c]; ap[c] = P[c] - t[c]; }
    auto D = [](const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    auto at = [&](float v, float w) { float s = 0.f; for (int c = 0; c < 3; c++) { const float x = ap[c] - ab[c] * v - ac[c] * w; s += x * x; } return s; };
    const float d1 = D(ab, ap), d2 = D(ac, ap); if (d1 <= 0.f && d2 <= 0.f) return at(0.f, 0.f);
    const float bb = D(ab, ab), cc = D(ac, ac), bc = D(ab, ac), d3 = d1 - bb, d4 = d2 - bc; if (d3 >= 0.f && d4 <= d3) return at(1.f, 0.f);
    const float vc = d1 * d4 - d3 * d2; if (vc <= 0.f && d1 >= 0.f && d3 <= 0.f) return at(d1 / std::max(d1 - d3, 1e-6f), 0.f);
    const float d5 = d1 - bc, d6 = d2 - cc; if (d6 >= 0.f && d5 <= d6) return at(0.f, 1.f);
    const float vb = d5 * d2 - d1 * d6; if (vb <= 0.f && d2 >= 0.f && d6 <= 0.f) return at(0.f, d2 / std::max(d2 - d6, 1e-6f));
    const float va = d3 * d6 - d5 * d4; if (va <= 0.f && d4 - d3 >= 0.f && d5 - d6 >= 0.f) { const float w = (d4 - d3) / std::max((d4 - d3) + (d5 - d6), 1e-6f); return at(1.f - w, w); }
    const float n = 1.f / std::max(va + vb + vc, 1e-9f); return at(vb * n, vc * n);
}
static void rt_swept_ask(RtRunC& r, const float* p) {    /* p - its triangles where they are now: has it come to a lamp */
    const LmMap* J = s_lmCur; if (r.thru || !J || !J->relight || !rt_swept()) return;
    for (int b = 0; b < J->nb && b < LM_FIXMAX; b++) {
        const LmFix& F = J->fx[b]; if (F.kind == 2 && std::max(F.area[0], F.area[1]) >= 1000.f) continue;
        const float* mv = b < 32 && s_shUboMap ? s_shUboMap + SH_UBO_LMLM + b * 4 : nullptr; if (mv && !(mv[3] > 0.f)) continue;
        for (int k = 0; k < (F.hl > 0.5f ? 5 : 1); k++) {
            const float t = F.hl > 0.5f ? ((float)k * 0.5f - 1.f) * F.hl : 0.f; float C[3]; for (int c = 0; c < 3; c++) C[c] = F.c[c] + (mv ? mv[c] : 0.f) + F.ax[c] * t;
            for (int i = 0; i < r.n; i++) if (rt_tri_d2(C, p + i * 9) < 200.f * 200.f) {
                r.thru = 1; for (RtRunC& o : s_rtRun) if (o.key == r.key) o.thru = 1;
                s_rtThru.push_back(r.key); dc_rt_room_thru(s_rtThru.data(), (int)s_rtThru.size()); static int said = 0; if (said < 60) { said++; std::fprintf(stderr, "rt: ST%03X - a piece of the room goes through the place of lamp %d: it hides no light from now on%c", (unsigned)J->room, b, 10); }
                return;
            }
        }
    }
}
static int rt_between(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_BETWEEN"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt: in a picture between two ticks a piece that moves stands for the rays where it is drawn: %s (DC_RT_BETWEEN=0 - where it stands at the tick, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static void rt_runs_take(int ns) {                       /* the pieces of this tick, over the triangles of the last upload */
    const DcRtRun* q = nullptr; const int n = dc_rt_room_runs(&q), room = s_lmCur ? s_lmCur->room : -1; s_rtRun.clear();
    if (room != s_rtThruRoom) { s_rtThruRoom = room; s_rtThru.clear(); s_rtWas.clear(); dc_rt_room_thru(nullptr, 0); }
    for (int i = 0; i < n; i++) {
        RtRunC r{ q[i].tag, q[i].key, q[i].first + (q[i].k ? ns : 0), q[i].n, std::find(s_rtThru.begin(), s_rtThru.end(), q[i].key) != s_rtThru.end() ? 1 : 0, { 1e9f, 1e9f, 1e9f }, { -1e9f, -1e9f, -1e9f }, q[i].row }; if (r.n <= 0 || (size_t)(r.first + r.n) * 9u > s_rtBase.size()) continue;
        const float* p = &s_rtBase[(size_t)r.first * 9u]; for (int k = 0; k < r.n * 3; k++) for (int c = 0; c < 3; c++) { r.lo[c] = std::min(r.lo[c], p[k * 3 + c]); r.hi[c] = std::max(r.hi[c], p[k * 3 + c]); }
        s_rtRun.push_back(r);
    }
    if (rt_swept()) for (RtRunC& r : s_rtRun) {          /* a piece that has moved since the tick before (under our camera too) */
        const uint32_t k = r.key ^ ((uint32_t)r.n * 40503u); auto it = s_rtWas.find(k); const std::array<float, 6> b = { r.lo[0], r.lo[1], r.lo[2], r.hi[0], r.hi[1], r.hi[2] };
        if (it == s_rtWas.end()) { if (s_rtWas.size() < 4096) s_rtWas.emplace(k, b); continue; }
        float d = 0.f; for (int c = 0; c < 6; c++) d = std::max(d, fabsf(b[(size_t)c] - it->second[(size_t)c]));
        if (d > 2.f) { it->second = b; rt_swept_ask(r, &s_rtBase[(size_t)r.first * 9u]); }
    }
}
static void rt_runs_log(const char* what) {              /* DC_RT_RUNS_LOG=1 - the tests: the pieces out of the way of the light, tick by tick */
    static int on = -1; static long n = 0; if (on < 0) { const char* e = getenv("DC_RT_RUNS_LOG"); on = (e && *e == '1') ? 1 : 0; }
    if (!on || n++ > 4000) return;
    char t[600]; int k = 0; t[0] = 0; for (const RtRunC& r : s_rtRun) if (r.thru && k < 500) k += snprintf(t + k, sizeof t - (size_t)k, " %06X:%d+%d%s [%.0f..%.0f %.0f..%.0f %.0f..%.0f]", r.key & 0xFFFFFFu, r.first, r.n, r.tag > 0xFFFFu ? "m" : "", r.lo[0], r.hi[0], r.lo[1], r.hi[1], r.lo[2], r.hi[2]);
    std::fprintf(stderr, "rt runs: %s frame %ld - %d pieces, out of the way:%s | bent %d%c", what, R.frames, (int)s_rtRun.size(), t, (int)s_rtBent.size(), 10);
}
/* 29.12.2026, evening. His words (slot 50, the lift comes to the big door): "noise right before the camera, noise on the walls and on the big door". The wall with the door came nearer by 100 to 40 mm a tick. A point of a piece that rides asks for its polygon at its
 * place less the move of the piece, and the move was that of the tick: between two ticks the point lay up to a whole step off its polygon. Up to 30 mm one rule of the shader put it right, from 40 mm on another one (the polygon was not taken, a ray looked for it);
 * between 30 and 40 mm none did, the point went behind the wall and stood in its own shadow - once in every tick, at another share of it each time. Now the moves go the same share of the way as the pieces do (RtFrame.mv), for the light on the points as well.
 * And under OUR camera too, where a piece goes by its row (piece_warp_make: a door, a lift, the scenery that runs past): there the rays had it where it stood at the tick, in every picture. DC_RT_LEAD=0 - as before (DC_RT_BETWEEN=0 - nothing is led at all) */
static int rt_lead(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_LEAD"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt: between two ticks the light of a piece that rides goes its way with it, and under our camera the piece stands for the rays where it is drawn: %s (DC_RT_LEAD=0 - as at the tick, as before)%c", on ? "on" : "off", 10); }
    return on;
}
/* the rows (3 x 4) that lead a piece in the view of the tick: pairs - by its tag, as dc_raster.vert reads it; else by its row out of PR (rows 240..275), written to o; NULL - it is not led */
static const float* rt_lead_rows(uint32_t tag, int row, int pairs, const float* PR, float* o) {
    static const float one[12] = { 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f };
    if (pairs) {
        if (tag > 0xFFFFu) return nullptr;
        const int pas = (int)(s_shUboMap[665] + 0.5f), cnt = (int)(s_shUboMap[666] + 0.5f), ix = (int)(tag & 0x1FFFu) - 1;
        return ix >= 0 && ix < cnt && (int)(tag >> 13) == pas ? s_shUboMap + 668 + (size_t)ix * 12 : one;
    }
    if (row < ACTW_ROWS || row >= ACTW_ROWS + PIECEW_ROWS) return nullptr;
    const float* w = PR + (row - ACTW_ROWS) * 8; if (!(w[7] > 0.5f)) return nullptr;
    const float x = w[0], y = w[1], z = w[2], u = w[3];
    o[0] = 1.f - 2.f * (y * y + z * z); o[1] = 2.f * (x * y - z * u); o[2] = 2.f * (x * z + y * u); o[3] = w[4];
    o[4] = 2.f * (x * y + z * u); o[5] = 1.f - 2.f * (x * x + z * z); o[6] = 2.f * (y * z - x * u); o[7] = w[5];
    o[8] = 2.f * (x * z - y * u); o[9] = 2.f * (y * z + x * u); o[10] = 1.f - 2.f * (x * x + y * y); o[11] = w[6];
    return o;
}
static int rt_inv3(const float* V, double* I) {          /* of the turn in the rows V (3 x 4) */
    const double v[9] = { V[0], V[1], V[2], V[4], V[5], V[6], V[8], V[9], V[10] }, dt = v[0] * (v[4] * v[8] - v[5] * v[7]) - v[1] * (v[3] * v[8] - v[5] * v[6]) + v[2] * (v[3] * v[7] - v[4] * v[6]);
    if (!(fabs(dt) > 1e-9)) return 0;
    const double q[9] = { v[4] * v[8] - v[5] * v[7], v[2] * v[7] - v[1] * v[8], v[1] * v[5] - v[2] * v[4], v[5] * v[6] - v[3] * v[8], v[0] * v[8] - v[2] * v[6], v[2] * v[3] - v[0] * v[5], v[3] * v[7] - v[4] * v[6], v[1] * v[6] - v[0] * v[7], v[0] * v[4] - v[1] * v[3] };
    for (int i = 0; i < 9; i++) I[i] = q[i] / dt;
    return 1;
}
/* the moves of the pieces in this picture; own - our camera, with the rows of the pieces */
static void rt_moves_lead(float (*out)[4], const float* V, const float* f2r, int pairs, int own) {
    memcpy(out, R.mv, sizeof R.mv); double I[9]; float PR[PIECEW_ROWS * 8];
    if (R.mvN <= 0 || (!pairs && !own) || !rt_lead() || !rt_between() || !rt_inv3(V, I)) return;
    if (!pairs) memcpy(PR, s_shUboMap + 668 + (size_t)ACTW_ROWS * 8, sizeof PR);
    const float* B = pairs ? f2r : V;                      /* a row leads the piece before the camera goes its way */
    for (int i = 1; i <= R.mvN && i < 16; i++) {
        float mo[12]; const float* m = rt_lead_rows(R.mvTag[i], R.mvRow[i], pairs, PR, mo); if (!m) continue;
        const double a[3] = { (double)R.mvAt[i][0] - V[3], (double)R.mvAt[i][1] - V[7], (double)R.mvAt[i][2] - V[11] }; double p[3], q[3], s[3], l = 0.0;
        for (int r = 0; r < 3; r++) p[r] = I[r * 3] * a[0] + I[r * 3 + 1] * a[1] + I[r * 3 + 2] * a[2];
        for (int r = 0; r < 3; r++) q[r] = m[r * 4] * p[0] + m[r * 4 + 1] * p[1] + m[r * 4 + 2] * p[2] + m[r * 4 + 3];
        for (int r = 0; r < 3; r++) { s[r] = B[r * 4] * q[0] + B[r * 4 + 1] * q[1] + B[r * 4 + 2] * q[2] + B[r * 4 + 3] - R.mvAt[i][r]; l = std::max(l, fabs(s[r])); }
        if (l < 4000.0) for (int r = 0; r < 3; r++) out[i][r] += (float)s[r];
    }
}
/* where the pieces are drawn in this picture: V - the view of the tick -> the room, f2r - the view of this picture -> the room; 1 - some triangles have changed */
static int rt_runs_lead(const float* V, const float* f2r0, int pairs, int own) {
    if (own && !rt_lead()) own = 0;
    const float* f2r = pairs ? f2r0 : V; float PR[PIECEW_ROWS * 8]; if (own) memcpy(PR, s_shUboMap + 668 + (size_t)ACTW_ROWS * 8, sizeof PR);
    static std::vector<RtBent> now; static std::vector<float> W; now.clear(); W.clear(); int ch = 0; const int ns = R.roomN[0];
    if ((pairs || own) && rt_between() && !s_rtRun.empty()) {
        const double v[9] = { V[0], V[1], V[2], V[4], V[5], V[6], V[8], V[9], V[10] }, dt = v[0] * (v[4] * v[8] - v[5] * v[7]) - v[1] * (v[3] * v[8] - v[5] * v[6]) + v[2] * (v[3] * v[7] - v[4] * v[6]);
        if (fabs(dt) > 1e-9) {
            const double I[9] = { (v[4] * v[8] - v[5] * v[7]) / dt, (v[2] * v[7] - v[1] * v[8]) / dt, (v[1] * v[5] - v[2] * v[4]) / dt, (v[5] * v[6] - v[3] * v[8]) / dt, (v[0] * v[8] - v[2] * v[6]) / dt, (v[2] * v[3] - v[0] * v[5]) / dt,
                                  (v[3] * v[7] - v[4] * v[6]) / dt, (v[1] * v[6] - v[0] * v[7]) / dt, (v[0] * v[4] - v[1] * v[3]) / dt };
            for (RtRunC& r : s_rtRun) {
                if (r.thru && r.first < ns) continue;
                float mo[12]; const float* m = rt_lead_rows(r.tag, r.row, pairs, PR, mo); if (!m) continue;      /* as dc_raster.vert reads the tag of a vertex */
                double A[12], Q[12];                     /* the view of the tick -> the room by the pair and the camera of this picture; the room of the tick -> the room now */
                for (int a = 0; a < 3; a++) { for (int c = 0; c < 4; c++) A[a * 4 + c] = (double)f2r[a * 4] * m[c] + (double)f2r[a * 4 + 1] * m[4 + c] + (double)f2r[a * 4 + 2] * m[8 + c]; A[a * 4 + 3] += f2r[a * 4 + 3]; }
                for (int a = 0; a < 3; a++) { for (int c = 0; c < 3; c++) Q[a * 4 + c] = A[a * 4] * I[c] + A[a * 4 + 1] * I[3 + c] + A[a * 4 + 2] * I[6 + c]; Q[a * 4 + 3] = A[a * 4 + 3] - (Q[a * 4] * V[3] + Q[a * 4 + 1] * V[7] + Q[a * 4 + 2] * V[11]); }
                double dmx = 0.0;
                for (int k = 0; k < 8; k++) { const double x[3] = { k & 1 ? r.hi[0] : r.lo[0], k & 2 ? r.hi[1] : r.lo[1], k & 4 ? r.hi[2] : r.lo[2] }; for (int a = 0; a < 3; a++) dmx = std::max(dmx, fabs(Q[a * 4] * x[0] + Q[a * 4 + 1] * x[1] + Q[a * 4 + 2] * x[2] + Q[a * 4 + 3] - x[a])); }
                if (!(dmx > 2.0) || !(dmx < 1e6)) continue;
                const float* p = &s_rtBase[(size_t)r.first * 9u]; const size_t at = W.size(); W.resize(at + (size_t)r.n * 9u);
                for (int k = 0; k < r.n * 3; k++) for (int a = 0; a < 3; a++) W[at + (size_t)k * 3u + (size_t)a] = (float)(Q[a * 4] * p[k * 3] + Q[a * 4 + 1] * p[k * 3 + 1] + Q[a * 4 + 2] * p[k * 3 + 2] + Q[a * 4 + 3]);
                rt_swept_ask(r, &W[at]); if (r.thru && r.first < ns) { W.resize(at); continue; }
                now.push_back({ r.first, r.n, 1 });
            }
        }
    }
    for (const RtRunC& r : s_rtRun) if (r.thru && r.first < ns) {      /* told in this very tick, or without a texture: its triangles - of no size, no way of the light meets them. From the next tick on they stand with the ones that have empty texels (pt_rt_room.inl) */
        const size_t at = W.size(); W.resize(at + (size_t)r.n * 9u); const float* p = &s_rtBase[(size_t)r.first * 9u];
        for (int k = 0; k < r.n; k++) for (int c = 0; c < 9; c++) W[at + (size_t)(k * 9 + c)] = p[k * 9 + c % 3];
        now.push_back({ r.first, r.n, 2 });
    }
    if (now == s_rtBent && std::all_of(now.begin(), now.end(), [](const RtBent& b) { return b.kind == 2; })) return 0;      /* nothing led, the same ones out of the way */
    for (const auto& b : s_rtBent) if (std::find_if(now.begin(), now.end(), [&](const RtBent& q) { return q.first == b.first && q.n == b.n; }) == now.end()) { rt_upload(R.roomPos.b, (VkDeviceSize)b.first * 36u, &s_rtBase[(size_t)b.first * 9u], (size_t)b.n * 36u); ch = 1; }
    if (!now.empty()) { rt_barrier(VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT); size_t at = 0; for (const auto& b : now) { if (b.kind == 1 && std::find_if(now.begin(), now.end(), [&](const RtBent& q) { return q.kind == 2 && q.first == b.first; }) != now.end()) { at += (size_t)b.n * 9u; continue; } rt_upload(R.roomPos.b, (VkDeviceSize)b.first * 36u, &W[at], (size_t)b.n * 36u); at += (size_t)b.n * 9u; } ch = 1; }
    s_rtBent = now; return ch;
}
static void rt_room_build(void) {                        /* the structure of the room over its triangles, as they are uploaded */
    ptvk_mark(s_cmd, "rays: the structure of the room");
    const int ns = R.roomN[0], nh = R.roomN[1]; VkAccelerationStructureGeometryKHR g[2];
    rt_geo_tri(&g[0], R.roomPos.a, (uint32_t)(ns + nh) * 3 - 1, VK_GEOMETRY_OPAQUE_BIT_KHR); rt_geo_tri(&g[1], R.roomPos.a, (uint32_t)(ns + nh) * 3 - 1, VK_GEOMETRY_NO_DUPLICATE_ANY_HIT_INVOCATION_BIT_KHR);
    VkAccelerationStructureBuildGeometryInfoKHR bi = rt_info(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, g, 2);
    bi.dstAccelerationStructure = R.room.as; bi.scratchData.deviceAddress = (R.scrRoom.a + R.scrAlign - 1) / R.scrAlign * R.scrAlign;
    const VkAccelerationStructureBuildRangeInfoKHR rg[2] = { { (uint32_t)ns, 0, 0, 0 }, { (uint32_t)nh, (uint32_t)ns * 36, 0, 0 } }; const VkAccelerationStructureBuildRangeInfoKHR* pr = rg;
    R.Build(s_cmd, 1, &bi, &pr);
}
static void rt_record(VkBuffer vb, VkBuffer rv, VkBuffer pv, uint32_t nv, const std::vector<uint32_t>& runs, const float* wp4, const float* wpc, int pairs, int roomPair,
                      const std::vector<Draw>& draws, const std::vector<size_t>* order, size_t from, int w, int h, int dispX, int dispY, int dispW, int dispH, int frameA, int feat) {      /* feat - what the raster's shaders of this frame have (raster_feat_want) */
    if (s_shUboMap) for (int q = 0; q < 4; q++) s_shUboMap[SH_UBO_RTC + q] = 0.f;
    if (R.fresh && s_rtNow && R.ok > 0) {              /* new pictures: the raster's set holds them at once, whether this frame has rays or not */
        const VkImageLayout U = VK_IMAGE_LAYOUT_UNDEFINED, O = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        rt_barrier_img(R.oImg, U, O, 0, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 3);
        for (VkImage im : { R.gImg, R.fImg, R.mImg[3] }) rt_barrier_img(im, U, O, 0, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 1);
        R.fresh = 0;
    }
    if (RF.xFresh && s_rtNow && RF.ok > 0) { rt_barrier_img(RF.xImg, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 1); RF.xFresh = 0; }
    if (RF.eFresh && s_rtNow && RF.ok > 0) { rt_barrier_img(RF.eImg[2], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 1); RF.eFresh = 0; }
    if (!s_rtNow || R.ok <= 0 || R.w != w || R.h != h || !s_shUboMap || s_shUboMap[259] < 0.5f || dispW <= 0 || dispH <= 0) {
        static long nn = 0; if (s_rtNow && s_rtUse && rtf_wanted() && RF.ready && s_lmCur && nn++ < 200) std::fprintf(stderr, "rt full: ST%03X, picture %ld (%s) - no rays in it: the world %d, %d x %d for %d x %d, the view of the room %.0f, shown %d x %d, the map %.0f%c", (unsigned)s_lmCur->room, R.frames, frameA ? "a tick" : "between ticks", s_rtNow, R.w, R.h, w, h, s_shUboMap ? s_shUboMap[259] : -1.f, dispW, dispH, s_shUboMap ? s_shUboMap[SH_UBO_LM] : -1.f, 10);
        return; }
    /* the runs of the bodies */
    static std::vector<uint32_t> job; job.clear(); uint32_t nt = 0;
    for (size_t r = 0; r + 1 < runs.size(); r += 2) {
        const uint32_t f = runs[r]; if (f >= nv) continue;
        uint32_t c = runs[r + 1]; if (c > nv - f) c = nv - f; c /= 3;
        if (nt + c > RT_LIVE_MAX) c = RT_LIVE_MAX - nt;
        if (!c) continue;
        job.push_back(f); job.push_back(c); job.push_back(nt); nt += c;
    }
    static int reflOn = -1; if (reflOn < 0) { const char* e = getenv("DC_RT_REFL"); reflOn = (e && *e == '0') ? 0 : 1; }      /* DC_RT_REFL=0 - the reflections as before */
    const int refl = reflOn && (feat & 512) && mat_eff() && s_pp[PP_RF_ON] > 0.5f;
    const int fullW = rtf_wanted() && RF.ok > 0 && s_lmCur && s_lmCur->relight;
    if (!nt && !refl && !fullW) return;
    const VkDescriptorSet dl = rt_live_set(vb, rv, pv);
    if (!dl) return;
    if (frameA) rt_lm_sync(0);                       /* is there a map at all (R.lmReal) */
    const VkPipelineStageFlags CS = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, AB = VK_PIPELINE_STAGE_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, TR = VK_PIPELINE_STAGE_TRANSFER_BIT, FS = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VS = VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
    const VkAccessFlags AW = VK_ACCESS_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, AR = VK_ACCESS_ACCELERATION_STRUCTURE_READ_BIT_KHR, SR = VK_ACCESS_SHADER_READ_BIT, SW = VK_ACCESS_SHADER_WRITE_BIT, TW = VK_ACCESS_TRANSFER_WRITE_BIT;
    pp_ts(26);
    rt_barrier(CS | AB | VS | FS | TR, AR | AW | SR | SW | TW, CS | AB | TR, AR | AW | SR | SW | TW);      /* what the picture before (and the copies of this one) did with all of this */
    /* the room, before the numbers of the frame: they name its triangles */
    int build = 0;
    if (frameA) {
        const DcRtTri *so = nullptr, *ho = nullptr; int ns = 0, nh = 0;
        dc_rt_room_view(s_shUboMap && s_shUboMap[259] > 0.5f ? s_shUboMap + 260 : nullptr);
        const unsigned sig = dc_rt_room(&so, &ns, &ho, &nh);
        if (sig && (sig != R.roomSig || R.markGen != s_lmGen) && ns + nh > 0 && ns + nh <= RT_ROOM_MAX) {
            static std::vector<float> P; static std::vector<uint32_t> At; P.resize((size_t)(ns + nh) * 9); At.resize((size_t)(ns + nh) * 8);
            for (int i = 0; i < ns + nh; i++) { const DcRtTri& T = i < ns ? so[i] : ho[i - ns]; memcpy(&P[(size_t)i * 9], T.p, 36); memcpy(&At[(size_t)i * 8], T.a, 32); }
            rtf_marks(At, P, ns + nh); R.markGen = s_lmGen;
            rt_upload(R.roomPos.b, 0, P.data(), P.size() * 4); rt_upload(R.roomAttr.b, 0, At.data(), At.size() * 4);
            R.roomSig = sig; R.roomN[0] = ns; R.roomN[1] = nh; R.roomReady = 1; build = 1; s_rtBase.swap(P); s_rtBent.clear();
        } else if (!sig) R.roomReady = 0, R.roomSig = 0;
        if (sig && R.roomReady) { rt_runs_take(R.roomN[0]); rt_runs_log(build ? "new" : "same"); }
    }
    if (frameA) rt_lamps_put();                      /* after the room of this tick: whether a sky of polygons stands over it */
    const int lightR = rtf_ready(frameA), full = lightR && rtf_show() && RF.w == w && RF.h == h;      /* the light of the room by the rays is there; Full: the room is shown in it (Partial - the characters alone, 24.12.2026) */
    {   static int was = -1; static long n = 0;       /* 27.12.2026: the journal - where the picture changes over between the light of the rays and the map of the studio */
        if (rtf_wanted() && rtf_show() && full != was) { was = full; if (n++ < 300) std::fprintf(stderr, "rt full: ST%03X, picture %ld - the room is lit by %s%c", s_lmCur ? (unsigned)s_lmCur->room : 0u, R.frames, full ? "the rays" : "the map of the studio", 10); } }
    /* the numbers of the frame */
    RtFrame F; memset(&F, 0, sizeof F);
    {   const float* V = s_shUboMap + 260;                                   /* the view of frame A -> the room, 3 rows */
        double A[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 }, t[3] = { 0, 0, 0 };     /* the view of this frame -> the view of frame A: A p + t */
        if (pairs && roomPair >= 0) {
            const float* P = s_shUboMap + 668 + roomPair * 12;               /* rows of the pair: p' = M p + m */
            const double m[9] = { P[0], P[1], P[2], P[4], P[5], P[6], P[8], P[9], P[10] }, o[3] = { P[3], P[7], P[11] };
            const double d = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
            if (fabs(d) > 1e-9) {
                const double q = 1.0 / d;
                A[0] = (m[4] * m[8] - m[5] * m[7]) * q; A[1] = (m[2] * m[7] - m[1] * m[8]) * q; A[2] = (m[1] * m[5] - m[2] * m[4]) * q;
                A[3] = (m[5] * m[6] - m[3] * m[8]) * q; A[4] = (m[0] * m[8] - m[2] * m[6]) * q; A[5] = (m[2] * m[3] - m[0] * m[5]) * q;
                A[6] = (m[3] * m[7] - m[4] * m[6]) * q; A[7] = (m[1] * m[6] - m[0] * m[7]) * q; A[8] = (m[0] * m[4] - m[1] * m[3]) * q;
                for (int i = 0; i < 3; i++) t[i] = -(A[i * 3] * o[0] + A[i * 3 + 1] * o[1] + A[i * 3 + 2] * o[2]);
            }
        } else if (!pairs && wpc) {                                          /* p' = q p + t: back by the turned quaternion */
            const double x = -wpc[0], y = -wpc[1], z = -wpc[2], u = wpc[3];
            A[0] = 1 - 2 * (y * y + z * z); A[1] = 2 * (x * y - z * u); A[2] = 2 * (x * z + y * u);
            A[3] = 2 * (x * y + z * u); A[4] = 1 - 2 * (x * x + z * z); A[5] = 2 * (y * z - x * u);
            A[6] = 2 * (x * z - y * u); A[7] = 2 * (y * z + x * u); A[8] = 1 - 2 * (x * x + y * y);
            for (int i = 0; i < 3; i++) t[i] = -(A[i * 3] * wpc[4] + A[i * 3 + 1] * wpc[5] + A[i * 3 + 2] * wpc[6]);
        }
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 3; c++) F.f2r[r * 4 + c] = (float)(V[r * 4] * A[c] + V[r * 4 + 1] * A[3 + c] + V[r * 4 + 2] * A[6 + c]);
            F.f2r[r * 4 + 3] = (float)(V[r * 4] * t[0] + V[r * 4 + 1] * t[1] + V[r * 4 + 2] * t[2] + V[r * 4 + 3]);
            F.eye[r] = F.f2r[r * 4 + 3];
        }
        const int own = !pairs && wpc && s_shUboMap[667] > 0.5f; if (frameA) { memcpy(R.mv, s_lmMv, sizeof R.mv); memcpy(R.mvAt, s_lmMvAt, sizeof R.mvAt); memcpy(R.mvTag, s_lmMvTag, sizeof R.mvTag); memcpy(R.mvRow, s_lmMvRow, sizeof R.mvRow); R.mvN = s_lmMvN; }
        rt_moves_lead(F.mv, V, F.f2r, pairs, own);
        if (R.roomReady && (build | rt_runs_lead(V, F.f2r, pairs, own))) { rt_barrier(TR, TW, AB | CS, SR | AR); rt_room_build(); } }      /* 27.12.2026: the pieces where this picture draws them */
    F.view[0] = (float)dispX + s_jit[0]; F.view[1] = (float)dispY + s_jit[1]; F.view[2] = (float)dispW; F.view[3] = (float)dispH;
    memcpy(F.wp, wp4, sizeof F.wp);
    F.size[0] = (float)w; F.size[1] = (float)h; F.size[2] = 1.f / (float)w; F.size[3] = 1.f / (float)h;
    static int rays = 0, raysC = 0, ways = -1; static float soft = 1.f;
    if (!rays) {
        rays = (int)rt_envf("DC_RT_RAYS", 4.f, 1.f, 64.f);               /* rays of a point of the room to a lamp */
        raysC = (int)rt_envf("DC_RT_RAYS_CHAR", 4.f, 1.f, 64.f);         /* ... of a point of a character to a strong lamp */
        ways = (int)rt_envf("DC_RT_FILL_WAYS", 512.f, 0.f, 4096.f);      /* the ways a corner of a body looks around; 0 - the walls' light as one colour, as before */
        soft = rt_envf("DC_RT_SOFT", 1.f, 0.f, 4.f);                     /* the size of the sources for the shadows on the room */
    }
    const int flash = s_shUboMap[107] > 0.f && s_rtLamps.n < 8;          /* flp.w: a shot, a blast - in channel 7 */
    const int moon = s_shUboMap[115] > -0.5f ? (int)(s_shUboMap[115] + 0.5f) : -1;
    const int nl = s_rtLamps.n < s_shN ? s_rtLamps.n : s_shN;
    F.info[0] = (float)nl; F.info[1] = (float)rays; F.info[2] = (float)R.roomN[0]; F.info[3] = (flash ? 1.f : 0.f) + (full ? 2.f : 0.f);
    F.chr[0] = (float)R.nChr; F.chr[1] = (float)R.nDir; F.chr[2] = (float)raysC; F.chr[3] = s_chlOn ? 1.f : 0.f;
    int lit = 0;
    for (int i = 0; i < nl; i++) {
        memcpy(F.lc[i], s_rtLamps.c[i], 16); memcpy(F.la[i], s_rtLamps.a[i], 16); memcpy(F.lb[i], s_rtLamps.b[i], 16);
        F.lb[i][3] *= soft; if (F.lc[i][3] > 2.5f) for (int q = 0; q < 3; q++) { F.la[i][q] *= soft; F.lb[i][q] *= soft; }
        if (i == moon || s_shUboMap[sh_off_par(i)] <= 0.f) F.lc[i][3] = 0.f; else if (F.lc[i][3] > 0.5f) lit++;
    }
    if (!lit && !R.nChr && !flash && !refl && !lightR) return;
    vkCmdUpdateBuffer(s_cmd, R.fr.b, 0, sizeof F, &F);
    ptvk_mark(s_cmd, "rays: the bodies and the structures over them");
    /* the bodies */
    int nInst = 0; VkAccelerationStructureInstanceKHR in[2]; memset(in, 0, sizeof in);
    float wb[16] = { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, wp4[0], wp4[1], wp4[2], wp4[3] };       /* as sh_layers_record */
    if (wpc && !pairs) { for (int i = 0; i < 11; i++) wb[i] = wpc[i]; wb[7] = wpc[11] > 0.5f ? 2.f : 1.f; }
    if (pairs && roomPair >= 0) wb[7] = 3.f;
    /* 29.12.2026. His words (the good ending, the helicopter, Kirk and Regina): "the light lags, light and shade lag". In a scene with the camera of the game the pictures between two ticks lead every body by its pair, and the rays bring it back into the
     * room by the pair of the room's body, whose number stands in pq.w. It was written with the maps of the shadows alone; in ST60D no lamp throws one, the number stayed 0, and the bodies of the rays stood off the drawn ones by the way of the camera:
     * the rays met their own body, the backs went black with a bright rim in every picture between the ticks. DC_RT_PAIR_BACK=0 - as before */
    {   static int on = -1;
        if (on < 0) { const char* e = getenv("DC_RT_PAIR_BACK"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt: between two ticks of a scene the bodies come back into the room by the pair of the room, with or without maps of shadows: %s (DC_RT_PAIR_BACK=0 - with them alone, as before)%c", on ? "on" : "off", 10); }
        if (on && pairs && roomPair >= 0) s_shUboMap[667] = -(float)(roomPair + 1); }
    vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.pL);
    vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.plL, 0, 1, &dl, 0, nullptr);
    vkCmdPushConstants(s_cmd, R.plL, VK_SHADER_STAGE_COMPUTE_BIT, 0, 64, wb);
    for (size_t i = 0; i < job.size(); i += 3) {
        const uint32_t ru[4] = { job[i], job[i + 1], job[i + 2], 0 };
        vkCmdPushConstants(s_cmd, R.plL, VK_SHADER_STAGE_COMPUTE_BIT, 64, 16, ru);
        vkCmdDispatch(s_cmd, (job[i + 1] + 63) / 64, 1, 1);
    }
    rt_barrier(CS, SW, AB | CS, SR | AR);
    if (nt) {
        VkAccelerationStructureGeometryKHR g; rt_geo_tri(&g, R.livePos.a, nt * 3 - 1, VK_GEOMETRY_OPAQUE_BIT_KHR);
        VkAccelerationStructureBuildGeometryInfoKHR bi = rt_info(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, &g, 1);
        bi.dstAccelerationStructure = R.live.as; bi.scratchData.deviceAddress = (R.scrLive.a + R.scrAlign - 1) / R.scrAlign * R.scrAlign;
        const VkAccelerationStructureBuildRangeInfoKHR rg = { nt, 0, 0, 0 }; const VkAccelerationStructureBuildRangeInfoKHR* pr = &rg;
        R.Build(s_cmd, 1, &bi, &pr); }
    for (int k = 0; k < 2; k++) {
        if (k ? !nt : !R.roomReady) continue;
        VkAccelerationStructureInstanceKHR& I = in[nInst++];
        I.transform.matrix[0][0] = I.transform.matrix[1][1] = I.transform.matrix[2][2] = 1.f;
        I.instanceCustomIndex = (uint32_t)k; I.mask = k ? 2 : 1; I.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR; I.accelerationStructureReference = k ? R.live.a : R.room.a;
    }
    if (nInst) vkCmdUpdateBuffer(s_cmd, R.inst.b, 0, sizeof(VkAccelerationStructureInstanceKHR) * (size_t)nInst, in);
    rt_barrier(AB | TR, AW | TW, AB, AR | AW | SR);
    {   VkAccelerationStructureGeometryKHR g; rt_geo_inst(&g, R.inst.a);
        VkAccelerationStructureBuildGeometryInfoKHR bi = rt_info(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, &g, 1);
        bi.dstAccelerationStructure = R.top.as; bi.scratchData.deviceAddress = (R.scrLive.a + R.live.scr + 2 * R.scrAlign - 1) / R.scrAlign * R.scrAlign;
        const VkAccelerationStructureBuildRangeInfoKHR rg = { (uint32_t)nInst, 0, 0, 0 }; const VkAccelerationStructureBuildRangeInfoKHR* pr = &rg;
        R.Build(s_cmd, 1, &bi, &pr); }
    rt_barrier(AB | TR, AW | TW, CS, AR | SR | VK_ACCESS_UNIFORM_READ_BIT);
    if (lightR && frameA) rtf_light(); else if (lightR) rtf_more();      /* 29.12.2026 */
    const VkDescriptorSet dsRoom = rt_lm_sync(full), dsFill = lightR == full ? dsRoom : rt_lm_sync(lightR);      /* the map the picture shows - for the reflections; the light of the walls on the bodies */
    /* the light of the walls at every corner of the bodies: with the frame of a tick, the pictures between take the same (the vertices keep their numbers) */
    if (frameA && R.nChr > 0 && nt) {
        const uint32_t run[4] = { nt, (uint32_t)(R.roomReady && R.lmReal ? ways : 0), (uint32_t)R.roomN[0], lightR ? (rtf_lin() ? rtf_scale_bits() : 1u) : 0u };
        vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.pW);
        vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.plW, 0, 1, &dsFill, 0, nullptr);
        vkCmdPushConstants(s_cmd, R.plW, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16, run);
        vkCmdDispatch(s_cmd, (nt * 3 + 63) / 64, 1, 1);
        rt_barrier(CS, SW, VS | CS, SR);
    }
    pp_ts(27);
    /* the points of the picture */
    {   VkClearValue cv[3]{}; cv[1].color.float32[3] = -1.f; cv[2].depthStencil = { 0.f, 0 };
        VkRenderPassBeginInfo rb{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO }; rb.renderPass = R.rpG; rb.framebuffer = R.fbG; rb.renderArea = { { 0, 0 }, { (uint32_t)w, (uint32_t)h } }; rb.clearValueCount = 3; rb.pClearValues = cv;
        vkCmdBeginRenderPass(s_cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
        const VkViewport vp{ 0.f, 0.f, (float)w, (float)h, 0.f, 1.f }; const VkRect2D full{ { 0, 0 }, { (uint32_t)w, (uint32_t)h } }; VkRect2D cur = full;
        vkCmdSetViewport(s_cmd, 0, 1, &vp); vkCmdSetScissor(s_cmd, 0, 1, &full);
        const VkBuffer vbs[3] = { vb, rv, pv }; const VkDeviceSize vo[3] = { 0, 0, 0 };
        vkCmdBindVertexBuffers(s_cmd, 0, 3, vbs, vo);
        { const VkDescriptorSet gs[2] = { s_dset, R.dsG }; vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, R.plG, 0, 2, gs, 0, nullptr); }
        vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, R.pG);
        const VkShaderStageFlags VF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        float w16[16] = { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, wp4[0], wp4[1], wp4[2], wp4[3] };
        if (wpc) memcpy(w16, wpc, sizeof w16);
        static const float prev8[8] = {};                                      /* the copy of the picture before (screens out of the world) - not here */
        vkCmdPushConstants(s_cmd, R.plG, VF, 32, 32, prev8); vkCmdPushConstants(s_cmd, R.plG, VF, 64, 64, w16);
        float pc[8] = { (float)dispX, (float)dispY, (float)dispW, (float)dispH, 0.f, s_fade_level_pub, 2.f, rt_pc7() };
        if (order) memcpy(pc, s_wsnap.pc, sizeof pc);                         /* a frame between the ticks: the constants of its frame A */
        else { static int hk = -1; if (hk < 0) { const char* e = getenv("DC_FP_HEAD"); hk = (e && *e == '1') ? 1 : 0; } if (!hk && dc_fp_head_hide()) pc[7] += 65536.f; }
        pc[0] += s_jit[0]; pc[1] += s_jit[1];
        const float p7 = pc[7]; int pass = -1; const int clipEn = dc_drawarea_clip_on();
        const size_t n = order ? order->size() : draws.size();
        for (size_t i = order ? 0 : from; i < n; i++) {
            const size_t di = order ? (*order)[i] : i;
            if (di >= draws.size()) continue;
            const Draw& d = draws[di];
            if (!zfirst_draw(d, 1)) continue;
            VkRect2D want;
            if (!zfirst_scissor(d, clipEn, w, h, dispX, dispY, dispW, dispH, full, &want)) continue;
            if (memcmp(&want, &cur, sizeof want) != 0) { vkCmdSetScissor(s_cmd, 0, 1, &want); cur = want; }
            if (d.pass != pass) { pass = d.pass; pc[4] = (float)pass; pc[7] = p7; vkCmdPushConstants(s_cmd, R.plG, VF, 0, 32, pc); }
            vkCmdDraw(s_cmd, (uint32_t)d.count, 1, (uint32_t)d.first, 0);
        }
        vkCmdEndRenderPass(s_cmd); }
    pp_ts(28);
    /* the rays, then the filter */
    const VkImageLayout GE = VK_IMAGE_LAYOUT_GENERAL, RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, UN = VK_IMAGE_LAYOUT_UNDEFINED;
    for (int i = 0; i < 2; i++) rt_barrier_img(R.rImg[i], UN, GE, 0, SW, CS, CS, 1);
    rt_barrier_img(R.oImg, UN, GE, 0, SW, FS | CS, CS, 3);
    vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.pS);
    vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.plS, 0, 1, &R.dsS, 0, nullptr);
    vkCmdDispatch(s_cmd, (uint32_t)(w + 7) / 8, (uint32_t)(h + 7) / 8, 1);
    rt_barrier(CS, SW, CS, SR);
    pp_ts(29);
    vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.pF);
    vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.plF, 0, 1, &R.dsF, 0, nullptr);
    vkCmdDispatch(s_cmd, (uint32_t)(w + 7) / 8, (uint32_t)(h + 7) / 8, 1);
    rt_barrier_img(R.oImg, GE, RO, SW, SR, CS, FS, 3);
    if (full) rtf_screen(w, h);
    if (!full || rt_split_at() < 2) pp_ts(30);       /* 2 - before every pixel takes its light, 3..6 - after the quarter of the points, the means, the list, the rays of the list */
    /* what the shiny surfaces show, then its softness: along the rows, along the columns */
    if (refl) {
        static float par[8] = { -1.f };
        if (par[0] < 0.f) {
            par[0] = rt_envf("DC_RT_REFL_SATIN", 0.28f, 0.f, 1.f);       /* how much light clean metal gives back looked at straight: a painted or a satin one ... */
            par[1] = rt_envf("DC_RT_REFL_STEEL", 0.6f, 0.f, 1.f);       /* ... bare polished steel */
            par[2] = rt_envf("DC_RT_REFL_CONE", 0.9f, 0.f, 4.f);        /* how wide a rough surface spreads what it shows: x its roughness squared, radians */
            par[3] = rt_envf("DC_RT_REFL_RAY", 1.f, 0.f, 1.f);           /* 0 - no rays to the lamps for what is met */
            par[4] = rt_envf("DC_RT_REFL_TILE", 0.045f, 0.f, 1.f); par[5] = rt_envf("DC_RT_REFL_WET", 0.04f, 0.f, 1.f);
            par[6] = rt_envf("DC_RT_REFL_SHOW", 0.f, 0.f, 9.f); par[7] = 0.f;
        }
        float pq[8]; for (int i = 0; i < 8; i++) pq[i] = g_dc_rt_try[i] >= 0.f ? g_dc_rt_try[i] : par[i];
        if (full) pq[7] = 1.f; else pq[7] = 0.f;
        for (int i = 0; i < 4; i++) rt_barrier_img(R.mImg[i], UN, GE, 0, SW, FS | CS, CS, 1);
        const uint32_t hx = (uint32_t)((w + 1) / 2 + 7) / 8, hy = (uint32_t)((h + 1) / 2 + 7) / 8;      /* every second point of every second row, then the whole picture from them */
        const VkDescriptorSet rs[3] = { R.dsR, dsRoom, dl };
        vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.pR);
        vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.plR, 0, 3, rs, 0, nullptr);
        vkCmdPushConstants(s_cmd, R.plR, VK_SHADER_STAGE_COMPUTE_BIT, 0, 32, pq);
        vkCmdDispatch(s_cmd, hx, hy, 1);
        vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.pB);
        for (int i = 0; i < 4; i++) {                     /* a narrow round along the rows and the columns, then a wide one: its steps are no longer than what the first has smoothed */
            static int step = 0; if (!step) step = (int)rt_envf("DC_RT_BLUR_STEP", 2.f, 1.f, 40.f);      /* 27.12.2026: the longest step of the wide round (dc_rt_blur.comp) */
            const int32_t pb[4] = { (i & 1) ? 0 : 1, (i & 1) ? 1 : 0, i >> 1, step };
            rt_barrier(CS, SW, CS, SR | SW);
            vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.plB, 0, 1, &R.dsB[i & 1], 0, nullptr);
            vkCmdPushConstants(s_cmd, R.plB, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16, pb);
            vkCmdDispatch(s_cmd, hx, hy, 1);
        }
        rt_barrier(CS, SW, CS, SR | SW);
        vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.pU);
        vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, R.plB, 0, 1, &R.dsB[2], 0, nullptr);
        vkCmdDispatch(s_cmd, (uint32_t)(w + 7) / 8, (uint32_t)(h + 7) / 8, 1);
        rt_barrier_img(R.mImg[3], GE, RO, SW, SR, CS, FS, 1);
        s_shUboMap[SH_UBO_RTC + 3] = 1.f;
    }
    pp_ts(31);
    s_shUboMap[SH_UBO_RTC + 4] = s_rtfCfg.aoD; s_shUboMap[SH_UBO_RTC + 5] = s_rtfCfg.aoR;
    s_shUboMap[SH_UBO_RTC + 6] = s_rtfCfg.knee; s_shUboMap[SH_UBO_RTC + 7] = lightR && !full && rtf_lin() && RF.at20 == RF.xView ? 1.f : 0.f; s_shUboMap[SH_UBO_RTC] = full ? (s_rtfCfg.free ? 3.f : 2.f) : 1.f; s_shUboMap[SH_UBO_RTC + 1] = R.nChr > 0 && rt_chars_on() ? 1.f : 0.f; s_shUboMap[SH_UBO_RTC + 2] = flash ? 1.f : 0.f;
    if ((++R.frames % 1800) == 1) std::fprintf(stderr, "rt: frame %ld - %u triangles of bodies in %d runs, the room %d + %d, %d lamps throw shadows, %d + %d light the characters, %d rays a lamp%c", R.frames, nt, (int)(job.size() / 3), R.roomN[0], R.roomN[1], lit, R.nChr, R.nDir, rays, 10);
}
/* DC_RT_SPLIT=1: the time of the rays on the card, the mean of the pictures of a kind over some of them (1 - the frame of a tick, 2 - between the ticks) */
static void rt_ts_read(int kind) {
    static int on = -1; static long n[3] = {}; static double sum[3][6] = {};
    if (on < 0) on = rt_split_at() ? 1 : 0;
    if (!on || kind < 1 || kind > 2 || !s_tqOk || !s_rtNow) return;
    uint64_t q[6] = {};
    if (vkGetQueryPoolResults(C->device, s_tq, 26, 6, sizeof q, q, sizeof(uint64_t), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return;
    const uint64_t m = (s_tsBits >= 64) ? ~0ull : ((1ull << s_tsBits) - 1ull); const double k = (double)s_tsPeriod * 1e-6;
    for (int i = 0; i < 5; i++) sum[kind][i] += (double)((q[i + 1] - q[i]) & m) * k;
    { const double st = (double)((q[1] - q[0]) & m) * k; if (st > 5.0) std::fprintf(stderr, "rt split: one %s frame - structures and the light of the room %.1f ms (ST%03X)%c", kind == 1 ? "tick" : "between", st, s_lmCur ? (unsigned)s_lmCur->room : 0u, 10); }
    sum[kind][5] += (double)((q[5] - q[0]) & m) * k;
    static float al[3][128]; al[kind][n[kind] & 127] = (float)((double)((q[5] - q[0]) & m) * k); static float pic[3][128]; pic[kind][n[kind] & 127] = (float)((double)((q[4] - q[3]) & m) * k);
    if (++n[kind] < (kind == 1 ? 60 : 120)) return;
    const int nn = (int)n[kind]; std::sort(al[kind], al[kind] + nn); std::sort(pic[kind], pic[kind] + nn);      /* the tenth part of them that was the quickest: another program on the card does not touch it */
    double v[6]; for (int i = 0; i < 6; i++) { v[i] = sum[kind][i] / (double)n[kind]; sum[kind][i] = 0.0; } n[kind] = 0;
    std::fprintf(stderr, "rt split low %s: the light of the picture %.3f, all %.3f ms%c", kind == 1 ? "tick" : "between", pic[kind][nn / 10], al[kind][nn / 10], 10);
    std::fprintf(stderr, "rt split %s: structures (and the light of the room) %.3f, points %.3f, rays %.3f, filter (and the light of the picture) %.3f, reflections %.3f, all %.3f ms%c", kind == 1 ? "tick" : "between", v[0], v[1], v[2], v[3], v[4], v[5], 10);
}
