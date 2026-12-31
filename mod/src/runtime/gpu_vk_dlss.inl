/* gpu_vk_dlss.inl - NVIDIA DLSS in the frame of the raster (24.12.2026; the player: "integrate it, add it to the modern options, make sure DLSS really gives more frames and the picture
 * loses nothing").
 *
 * The world of a frame is drawn smaller (dc_dlss_render_size), with its rays, occlusion, glow and haze at that size and every frame shifted by a part of a point; DLSS (dc_dlss.cpp) makes the
 * full size picture out of it, the depth, the way every point has gone since the frame before and the pictures before. What belongs to the screen - text, health, fades - is drawn over it at
 * the full size, as sharp as without it. Frames without a world (menus, the map, films) do not go through it at all.
 *
 * The way of a point: what stands goes with the camera (one pass over the screen by the depth), what moves by itself - her bones, the nodes of the enemies, the moving pieces of a room, the
 * pairs of a scene - by the same rows the vertex shader moves it with (gpu_vk_dlss_way.inl keeps those of the frame before; dc_raster.vert with DC_MV).
 *
 * Off, no nvngx_dlss.dll, another card - dl_frame() is 0 and every line here is skipped: the frame is drawn as it was, bit for bit.
 *   DC_DLSS=0 - off for good; DC_DLSS_ON=<0..5> - from the start (tests); DC_DLSS_JIT=0 - without the shift of a frame; DC_DLSS_VIEW=1 - the way in colours, 2 - the small picture as it is. */
#include "dc_dlss.h"
#include "dc_fsr.h"

extern "C" { int g_dc_gfx_dlss = 0; }                  /* the menu: 0 Off, else a mode of dc_dlss.h (1 DLAA, 2 Quality, 3 Balanced, 4 Performance, 5 Ultra Performance) */
/* 28.12.2026: WHO MAKES THE FULL SIZE PICTURE. The frame is drawn small, shifted and given the way of its points the same for both makers; a mode with UP_FSR in it is AMD's (dc_fsr.cpp), without it
 * NVIDIA's (dc_dlss.cpp). The menu keeps one of the two on. DC_FSR=0 - AMD's off for good; DC_FSR_ON=<0..5> - from the start (tests) */
extern "C" { int g_dc_gfx_fsr = 0; }                   /* the menu: the same numbers, 1 is the full size with smoothed edges */
enum { UP_FSR = 8 };
static int up_ready(int m) { return (m & UP_FSR) ? dc_fsr_ready() : dc_dlss_ready(); }
static int up_size(int m, int W, int H, int* w, int* h) { return (m & UP_FSR) ? dc_fsr_render_size(m & 7, W, H, w, h) : dc_dlss_render_size(m, W, H, w, h); }
static int up_need(int m, int w, int h, int W, int H) { return (m & UP_FSR) ? dc_fsr_need(m & 7, w, h, W, H) : dc_dlss_need(m, w, h, W, H); }
static void up_free(int m) { dc_dlss_free(); if (!(m & UP_FSR)) dc_fsr_free(); }      /* before a new one of this maker's; AMD's keeps its own by itself (dc_fsr_soon), the other maker's go: only one works at a time */

#define DL_ROWS (18 + 276)                             /* 0 - what stands, 1 - her without a bone, 2..17 - her bones, 18.. - the rows of the enemies and pieces, or the pairs of a scene */
struct DlPose { int kind, pass, stat; uint8_t on[DL_ROWS]; double m[DL_ROWS][12]; };   /* kind 0 - nothing moves, 1 - the camera and the rows, 2 - pairs; m: the snapshot's view -> the shown view */
struct DlBlock { float view[4], shift[4], wp[4], wq[4], info[4], fill[12], row[DL_ROWS * 12]; };
static_assert(sizeof(DlBlock) <= 65536 && sizeof(DlBlock) % 4 == 0, "the block goes by vkCmdUpdateBuffer");
static void dl_end(void);                              /* the snapshot of a tick is taken: where it will be at the next one */
static int dl_way(int frameA, const float* wpc, int pairs, const float* wp4, int dispX, int dispY, int dispW, int dispH, int w, int h, DlBlock& B, int* objects);   /* 1 - the frame before is another picture */

static struct {
    int ok = 0;                                         /* 1 - the objects are made, -1 - they could not be */
    int on = 0, mode = 0, w = 0, h = 0, W = 0, H = 0;   /* of the frame being recorded */
    float jx = 0.f, jy = 0.f; unsigned phase = 0;
    int iw = 0, ih = 0, iW = 0, iH = 0; unsigned gen = 0; int fresh = 0, first = 0;
    VkImage mImg = VK_NULL_HANDLE, oImg = VK_NULL_HANDLE; VkDeviceMemory mMem = VK_NULL_HANDLE, oMem = VK_NULL_HANDLE; VkImageView mView = VK_NULL_HANDLE, oView = VK_NULL_HANDLE;
    VkImage cImg = VK_NULL_HANDLE, zImg = VK_NULL_HANDLE; VkDeviceMemory cMem = VK_NULL_HANDLE, zMem = VK_NULL_HANDLE; VkImageView cView = VK_NULL_HANDLE, zView = VK_NULL_HANDLE; int fsr = 0;      /* AMD's: the colour and the depth cut to the drawn size */
    VkBuffer blk = VK_NULL_HANDLE; VkDeviceMemory blkM = VK_NULL_HANDLE;
    VkSampler samp = VK_NULL_HANDLE; VkDescriptorPool pool = VK_NULL_HANDLE; VkDescriptorSetLayout dsl = VK_NULL_HANDLE, dslFor = VK_NULL_HANDLE; VkDescriptorSet ds = VK_NULL_HANDLE;
    VkPipelineLayout pl = VK_NULL_HANDLE; VkRenderPass rpM = VK_NULL_HANDLE, rpU = VK_NULL_HANDLE; VkFramebuffer fbM = VK_NULL_HANDLE;
    VkPipeline pFill = VK_NULL_HANDLE, pObj = VK_NULL_HANDLE, pShow = VK_NULL_HANDLE;
    int nk[5] = { 0, 0, 0, 0, 0 }, nc = 0;              /* the size and mode asked for now, how many frames in a row */
    long still = 0;                                     /* frames since something moved: the picture gathers while nothing does */
    LONGLONG t = 0; long n = 0, resets = 0;
    char said[200] = "";
} DL;

static int dl_mode(void) {
    static int env = -2;
    if (env == -2) { const char* e = getenv("DC_DLSS_ON"); env = (e && *e >= '0' && *e <= '5') ? *e - '0' : -1; if (env >= 0) g_dc_gfx_dlss = env;
                     const char* f = getenv("DC_FSR_ON"); if (f && *f >= '0' && *f <= '5') g_dc_gfx_fsr = *f - '0'; }
    if (g_dc_gfx_dlss > 0 && g_dc_gfx_dlss < DLSS_MODES && dc_dlss_ready()) return g_dc_gfx_dlss;
    return g_dc_gfx_fsr > 0 && g_dc_gfx_fsr < DLSS_MODES && dc_fsr_ready() ? g_dc_gfx_fsr | UP_FSR : 0;
}
extern "C" int dcvk_fsr_possible(void) { return dc_fsr_ready() && DL.ok >= 0 && !s_rasterSafe; }
extern "C" int dcvk_fsr_state(void) { return DL.ok < 0 || s_rasterSafe ? -3 : dc_fsr_state(); }        /* the menu: dc_fsr.h */
extern "C" const char* dcvk_fsr_why(void) { return DL.ok < 0 ? "its passes could not be made" : dc_fsr_why(); }
extern "C" int dcvk_dlss_possible(void) { return dc_dlss_ready() && DL.ok >= 0 && !s_rasterSafe; }
extern "C" int dcvk_dlss_state(void) { return DL.ok < 0 || s_rasterSafe ? -3 : dc_dlss_state(); }      /* the menu: dc_dlss.h */
extern "C" const char* dcvk_dlss_why(void) { return DL.ok < 0 ? "its passes could not be made" : dc_dlss_why(); }
static int dl_view(void) { static int v = -1; if (v < 0) { const char* e = getenv("DC_DLSS_VIEW"); v = e ? atoi(e) : 0; } return v; }

static VkRenderPass dl_pass(const VkAttachmentDescription* at, uint32_t n, VkImageLayout depth, int main) {
    VkAttachmentReference cr{ 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL }, dr{ 1, depth };
    VkSubpassDescription sp{}; sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS; sp.colorAttachmentCount = 1; sp.pColorAttachments = &cr; sp.pDepthStencilAttachment = &dr;
    VkRenderPassCreateInfo rci{ VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO }; rci.attachmentCount = n; rci.pAttachments = at; rci.subpassCount = 1; rci.pSubpasses = &sp;
    if (main) rci.dependencyCount = main_pass_dep(&rci.pDependencies);      /* goes with the raster's own pipelines and framebuffer: the same but for the layouts */
    VkRenderPass rp = VK_NULL_HANDLE;
    return vkCreateRenderPass(C->device, &rci, nullptr, &rp) == VK_SUCCESS ? rp : VK_NULL_HANDLE;
}
/* one of the three pipelines: the full screen by the depth (what stands), the moving things, the picture of DLSS under the texts */
static VkPipeline dl_pipe(const char* vsp, const char* fsp, VkRenderPass rp, int verts, int depth, const char* what) {
    VkShaderModule vs = loadSpv(vsp), fs = loadSpv(fsp); VkPipeline p = VK_NULL_HANDLE;
    if (vs && fs) {
        VkPipelineShaderStageCreateInfo st[2]{};
        st[0] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }; st[0].stage = VK_SHADER_STAGE_VERTEX_BIT; st[0].module = vs; st[0].pName = "main"; if (verts) st[0].pSpecializationInfo = dcvk_depth_spec();
        st[1] = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }; st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs; st[1].pName = "main";
        const VkVertexInputBindingDescription vb[3]{ { 0, VERT_FLOATS * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX }, { 1, 4 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX }, { 2, sizeof(uint32_t), VK_VERTEX_INPUT_RATE_VERTEX } };
        const VkVertexInputAttributeDescription va[7]{ { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 }, { 1, 0, VK_FORMAT_R32G32_SFLOAT, 8 }, { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16 }, { 3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32 },
                                                       { 4, 0, VK_FORMAT_R32_SFLOAT, 48 }, { 5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0 }, { 6, 2, VK_FORMAT_R32_UINT, 0 } };
        VkPipelineVertexInputStateCreateInfo vin{ VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
        if (verts) { vin.vertexBindingDescriptionCount = 3; vin.pVertexBindingDescriptions = vb; vin.vertexAttributeDescriptionCount = 7; vin.pVertexAttributeDescriptions = va; }
        VkPipelineInputAssemblyStateCreateInfo ia{ VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO }; ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{ VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO }; vp.viewportCount = 1; vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rst{ VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
        rst.polygonMode = VK_POLYGON_MODE_FILL; rst.cullMode = VK_CULL_MODE_NONE; rst.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE; rst.lineWidth = 1.f;
        VkPipelineMultisampleStateCreateInfo ms{ VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO }; ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{ VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO }; ds.depthTestEnable = depth ? VK_TRUE : VK_FALSE; ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
        VkPipelineColorBlendAttachmentState ba{}; ba.colorWriteMask = 0xF;
        VkPipelineColorBlendStateCreateInfo cb{ VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO }; cb.attachmentCount = 1; cb.pAttachments = &ba;
        const VkDynamicState dy[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
        VkPipelineDynamicStateCreateInfo dst{ VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO }; dst.dynamicStateCount = 2; dst.pDynamicStates = dy;
        VkGraphicsPipelineCreateInfo gp{ VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
        gp.stageCount = 2; gp.pStages = st; gp.pVertexInputState = &vin; gp.pInputAssemblyState = &ia; gp.pViewportState = &vp; gp.pRasterizationState = &rst; gp.pMultisampleState = &ms;
        gp.pDepthStencilState = &ds; gp.pColorBlendState = &cb; gp.pDynamicState = &dst; gp.layout = DL.pl; gp.renderPass = rp;
        if (vkp_create(&gp, &p, what) != VK_SUCCESS) p = VK_NULL_HANDLE;
    }
    if (vs) vkDestroyShaderModule(C->device, vs, nullptr);
    if (fs) vkDestroyShaderModule(C->device, fs, nullptr);
    return p;
}
static bool dl_objects(void) {                          /* what does not hang on the sizes; again when the raster has made its descriptor layout anew */
    for (VkPipeline* p : { &DL.pFill, &DL.pObj, &DL.pShow }) if (*p) { vkDestroyPipeline(C->device, *p, nullptr); *p = VK_NULL_HANDLE; }
    if (DL.pl) { vkDestroyPipelineLayout(C->device, DL.pl, nullptr); DL.pl = VK_NULL_HANDLE; }
    if (!DL.dsl) {
        VkSamplerCreateInfo sci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO }; sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(C->device, &sci, nullptr, &DL.samp) != VK_SUCCESS) return false;
        const VkShaderStageFlags VF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT; const VkDescriptorType IS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        const VkDescriptorSetLayoutBinding b[4] = { { 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VF, nullptr }, { 1, IS, 1, VF, nullptr }, { 2, IS, 1, VF, nullptr }, { 3, IS, 1, VF, nullptr } };
        VkDescriptorSetLayoutCreateInfo d{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; d.bindingCount = 4; d.pBindings = b;
        if (vkCreateDescriptorSetLayout(C->device, &d, nullptr, &DL.dsl) != VK_SUCCESS) return false;
        const VkDescriptorPoolSize ps[2] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1 }, { IS, 3 } };
        VkDescriptorPoolCreateInfo pi{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; pi.maxSets = 1; pi.poolSizeCount = 2; pi.pPoolSizes = ps;
        if (vkCreateDescriptorPool(C->device, &pi, nullptr, &DL.pool) != VK_SUCCESS) return false;
        VkDescriptorSetAllocateInfo a{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO }; a.descriptorPool = DL.pool; a.descriptorSetCount = 1; a.pSetLayouts = &DL.dsl;
        if (vkAllocateDescriptorSets(C->device, &a, &DL.ds) != VK_SUCCESS) return false;
        if (!makeBuf(sizeof(DlBlock), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &DL.blk, &DL.blkM, nullptr)) return false;
        VkDescriptorBufferInfo bi{ DL.blk, 0, sizeof(DlBlock) }; VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        w.dstSet = DL.ds; w.dstBinding = 0; w.descriptorCount = 1; w.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; w.pBufferInfo = &bi;
        vkUpdateDescriptorSets(C->device, 1, &w, 0, nullptr);
        VkAttachmentDescription at[2]{};
        at[0].format = VK_FORMAT_R16G16_SFLOAT; at[0].samples = VK_SAMPLE_COUNT_1_BIT; at[0].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; at[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        at[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; at[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        at[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; at[0].finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        at[1] = at[0]; at[1].format = VK_FORMAT_D32_SFLOAT; at[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD; at[1].initialLayout = at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
        DL.rpM = dl_pass(at, 2, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, 0);
        at[0].format = VK_FORMAT_R8G8B8A8_UNORM; at[0].initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL; at[0].finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        at[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; at[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; at[1].initialLayout = at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        DL.rpU = dl_pass(at, 2, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, 1);      /* goes with the raster's own pipelines: the formats are those of s_rp */
        if (!DL.rpM || !DL.rpU) return false;
    }
    const VkDescriptorSetLayout sl[2] = { s_dsl, DL.dsl }; const VkPushConstantRange pc{ VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128 };
    VkPipelineLayoutCreateInfo p{ VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO }; p.setLayoutCount = 2; p.pSetLayouts = sl; p.pushConstantRangeCount = 1; p.pPushConstantRanges = &pc;
    if (vkCreatePipelineLayout(C->device, &p, nullptr, &DL.pl) != VK_SUCCESS) { DL.pl = VK_NULL_HANDLE; return false; }
    DL.dslFor = s_dsl;
    DL.pFill = dl_pipe("shaders\\dc_post.vert.spv", "shaders\\dc_dl_way.frag.spv", DL.rpM, 0, 0, "DLSS: the way of what stands");
    DL.pObj  = dl_pipe("shaders\\dc_dl_obj.vert.spv", "shaders\\dc_dl_obj.frag.spv", DL.rpM, 1, 1, "DLSS: the way of what moves");
    DL.pShow = dl_pipe("shaders\\dc_post.vert.spv", "shaders\\dc_dl_show.frag.spv", DL.rpU, 0, 0, "DLSS: its picture");
    return DL.pFill && DL.pObj && DL.pShow;
}
static void dl_free_images(void) {
    if (DL.fbM) { vkDestroyFramebuffer(C->device, DL.fbM, nullptr); DL.fbM = VK_NULL_HANDLE; }
    pp_freeImage(&DL.mImg, &DL.mMem, &DL.mView); pp_freeImage(&DL.oImg, &DL.oMem, &DL.oView);
    pp_freeImage(&DL.cImg, &DL.cMem, &DL.cView); pp_freeImage(&DL.zImg, &DL.zMem, &DL.zView);
    DL.iw = DL.ih = DL.iW = DL.iH = 0;
}
static bool dl_ensure(int mode, int w, int h, int W, int H) {
    const int fsr = (mode & UP_FSR) != 0;
    const bool sizes = DL.iw != w || DL.ih != h || DL.iW != W || DL.iH != H || DL.gen != s_colGen || DL.fsr != fsr, net = up_need(mode, w, h, W, H) != 0, objs = !DL.ok || DL.dslFor != s_dsl;
    if (!sizes && !net && !objs) return true;
    pre_mut();
    if (vk_pending() || s_pendKind) async_guard("dlss");
    vkDeviceWaitIdle(C->device);
    if (net || DL.fsr != fsr) up_free(mode);            /* the new one is made by the commands of this frame (dl_run) */
    if (objs) { DL.ok = dl_objects() ? 1 : -1; if (DL.ok < 0) { std::fprintf(stderr, "dlss: its passes could not be made - the frame goes the usual way%c", 10); return false; } }
    if (sizes) {
        dl_free_images();
        bool ok = rt_img(VK_FORMAT_R16G16_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT, w, h, 0, &DL.mImg, &DL.mMem, &DL.mView) &&
                  rt_img(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, W, H, 0, &DL.oImg, &DL.oMem, &DL.oView);
        if (ok && fsr && (w != s_fbW || h != s_fbH))      /* AMD's shaders count the place in a picture by its size: the drawn corner is cut out for them */
            ok = rt_img(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, w, h, 0, &DL.cImg, &DL.cMem, &DL.cView) &&
                 rt_img(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, w, h, 0, &DL.zImg, &DL.zMem, &DL.zView);
        if (ok) {
            const VkImageView av[2] = { DL.mView, s_depView };
            VkFramebufferCreateInfo f{ VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO }; f.renderPass = DL.rpM; f.attachmentCount = 2; f.pAttachments = av; f.width = (uint32_t)w; f.height = (uint32_t)h; f.layers = 1;
            ok = vkCreateFramebuffer(C->device, &f, nullptr, &DL.fbM) == VK_SUCCESS;
        }
        if (!ok) { dl_free_images(); DL.ok = -1; std::fprintf(stderr, "dlss: no video memory for its pictures - the frame goes the usual way%c", 10); return false; }
        const VkDescriptorImageInfo ii[3] = { { DL.samp, s_depView, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL }, { DL.samp, DL.oView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }, { DL.samp, DL.mView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL } };
        for (uint32_t i = 0; i < 3; i++) {
            VkWriteDescriptorSet wr{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }; wr.dstSet = DL.ds; wr.dstBinding = 1 + i; wr.descriptorCount = 1; wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; wr.pImageInfo = &ii[i];
            vkUpdateDescriptorSets(C->device, 1, &wr, 0, nullptr);
        }
        DL.iw = w; DL.ih = h; DL.iW = W; DL.iH = H; DL.gen = s_colGen; DL.phase = 0; DL.fsr = fsr;
    }
    DL.first = 1;
    return true;
}
static float dl_halton(unsigned i, unsigned b) { float f = 1.f, r = 0.f; while (i) { f /= (float)b; r += f * (float)(i % b); i /= b; } return r; }

/* 28.12.2026 (the bot, ST202 and ST206: the world in another light for one picture right after a quick load): A FRAME BETWEEN TICKS GOES THE WAY OF ITS TICK. DLSS begins some frames after the size of the picture has settled, and it used to begin
 * in whatever frame came: in a frame between ticks the pictures of the rays were still those of the size before (rt_prepare makes them, in the tick's frame), and that one frame was drawn without the rays - in the light of the raster. The same at every
 * turn of the option. Now DLSS begins and ends with a tick, the frames after it follow with the mode of that tick. DC_DLSS_BY_TICK=0 - as before */
static int dl_by_tick(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_DLSS_BY_TICK"); on = (e && *e == '0') ? 0 : 1; }
    return on;
}
static int s_dlAs = 0;                              /* the mode of the tick whose frame between ticks is drawn now; 0 - as the option stands */
/* the size of this frame's world: 1 - DLSS makes the full picture, w and h are smaller from here on and the view is shifted; 0 - the usual frame */
static int dl_frame(int world, int dispW, int dispH, int* w, int* h) {
    s_jit[0] = s_jit[1] = 0.f; DL.on = 0; if (s_shUboMap) s_shUboMap[SH_UBO_SCNC + 2] = s_shUboMap[SH_UBO_SCNC + 3] = 0.f;
    const int mode = s_dlAs ? s_dlAs : dl_mode(); int rw = 0, rh = 0;
    if ((mode & UP_FSR) && !world && dc_fsr_none() && dispW > 0 && up_ready(mode) && DL.ok >= 0 && !s_rasterSafe) {      /* the first one is begun while the logos and the title are on the screen */
        static int was[2] = { 0, 0 }, n = 0; if (was[0] != *w || was[1] != *h) { was[0] = *w; was[1] = *h; n = 0; }
        if (++n >= 30 && up_size(mode, *w, *h, &rw, &rh)) dc_fsr_soon(mode & 7, rw, rh, *w, *h);
    }
    if (!mode || !world || !up_ready(mode) || DL.ok < 0 || s_rasterSafe || !s_rpFirst || dispW <= 0 || dispH <= 0) return 0;
    if (!up_size(mode, *w, *h, &rw, &rh) || rw <= 0 || rh <= 0 || rw > *w || rh > *h) return 0;
    if (DL.iw != rw || DL.ih != rh || DL.iW != *w || DL.iH != *h || up_need(mode, rw, rh, *w, *h)) {      /* a new size: when it has stayed for a while (an item's window, a window being dragged) */
        const int k[5] = { mode, rw, rh, *w, *h };
        if (memcmp(k, DL.nk, sizeof k)) { memcpy(DL.nk, k, sizeof k); DL.nc = 0; }
        if (++DL.nc < (dl_by_tick() ? 3 : 6)) return 0;      /* 28.12.2026: ticks are counted now, not all the frames */
    }
    if (mode & UP_FSR) {                                 /* AMD's network is made beside the game: the frames go the usual way till it is there */
        const int s = dc_fsr_soon(mode & 7, rw, rh, *w, *h);
        if (s < 0) { if (vk_pending() || s_pendKind) async_guard("fsr"); vkDeviceWaitIdle(C->device); dc_fsr_room(); }
        if (s <= 0) return 0;
    }
    LARGE_INTEGER ta, tb, tf; QueryPerformanceCounter(&ta); const int made = up_need(mode, rw, rh, *w, *h);
    if (!dl_ensure(mode, rw, rh, *w, *h)) return 0;
    if (made) { QueryPerformanceCounter(&tb); QueryPerformanceFrequency(&tf); std::fprintf(stderr, "dlss: made ready for %dx%d in %.1f ms%c", *w, *h, (double)(tb.QuadPart - ta.QuadPart) * 1000.0 / (double)tf.QuadPart, 10); }
    const float k = (float)*w / (float)rw; const unsigned n = (unsigned)ceilf(8.f * k * k);
    DL.phase = (DL.phase + 1) % n;
    static int jit = -1; if (jit < 0) { const char* e = getenv("DC_DLSS_JIT"); jit = (e && *e == '0') ? 0 : 1; }
    DL.jx = jit ? dl_halton(DL.phase + 1, 2) - 0.5f : 0.f; DL.jy = jit ? dl_halton(DL.phase + 1, 3) - 0.5f : 0.f;
    s_jit[0] = -DL.jx * (float)dispW / (float)rw; s_jit[1] = -DL.jy * (float)dispH / (float)rh;      /* the picture goes by (jx, jy) of its points to the right and down */
    DL.on = 1; DL.mode = mode; DL.w = rw; DL.h = rh; DL.W = *w; DL.H = *h;
    char s[200]; std::snprintf(s, sizeof s, "%s: mode %d, the world is drawn %dx%d for %dx%d, %u shifts", (mode & UP_FSR) ? "fsr" : "dlss", mode & 7, rw, rh, *w, *h, n);
    if (strcmp(s, DL.said)) { strcpy(DL.said, s); std::fprintf(stderr, "%s%c", s, 10); }
    if (s_shUboMap) s_shUboMap[SH_UBO_SCNC + 2] = (float)(DL.phase + 1);            /* her dissolve at the camera: other holes every frame */
    if (s_shUboMap) s_shUboMap[SH_UBO_SCNC + 3] = -log2f(k);                      /* the packs' pictures as sharp as in the full size (dc_raster.frag TEX_D) */
    *w = rw; *h = rh;
    return 1;
}
/* a frame between ticks: as its tick was drawn */
static int dl_frame_as(int mode, int world, int dispW, int dispH, int* w, int* h) {
    if (!mode) return dl_frame(0, dispW, dispH, w, h);
    s_dlAs = mode; const int r = dl_frame(world, dispW, dispH, w, h); s_dlAs = 0;
    return r;
}
/* where the screen's own things begin in the order of a frame: past the last thing of the world */
static size_t dl_ui_at(const std::vector<Draw>& draws, const std::vector<size_t>& order) {
    size_t at = 0;
    for (size_t oi = 0; oi < order.size(); oi++) {
        if (order[oi] >= draws.size()) continue;
        const Draw& d = draws[order[oi]]; const int k = d.kind;
        if (d.room || d.late || k == 0 || (k >= 2 && k <= 5) || k == 11 || d.mesh >= 0 || d.scap > 0) at = oi + 1;
    }
    return at;
}

/* a check (DC_DLSS_SAVE=<folder>, the port's gfx_dlss "save"): what DLSS was given and what it gave, some frames in a row, to files */
static struct { int left = 0, n = 0, take = 0; VkBuffer b[16] = {}; VkDeviceMemory m[16] = {}; void* p[16] = {}; float jx[16], jy[16], b8[16][32]; int reset[16]; int w = 0, h = 0, W = 0, H = 0; } s_dlS;
extern "C" int g_dc_dlss_save; int g_dc_dlss_save = 0;
extern "C" int g_dc_dlss_js; int g_dc_dlss_js = 0;
static void dl_save_copy(int reset, const DlBlock& B) {
    if (g_dc_dlss_save > 0 && !s_dlS.left && !s_dlS.n) { s_dlS.left = g_dc_dlss_save > 16 ? 16 : g_dc_dlss_save; g_dc_dlss_save = 0; s_dlS.w = DL.w; s_dlS.h = DL.h; s_dlS.W = DL.W; s_dlS.H = DL.H; }
    if (!s_dlS.left || s_dlS.w != DL.w || s_dlS.h != DL.h || s_dlS.W != DL.W || s_dlS.H != DL.H) return;
    const VkDeviceSize a = (VkDeviceSize)DL.w * DL.h * 4, o = (VkDeviceSize)DL.W * DL.H * 4; const int i = s_dlS.n;
    if (!makeBuf(a * 3 + o, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &s_dlS.b[i], &s_dlS.m[i], &s_dlS.p[i])) { s_dlS.left = 0; return; }
    const VkPipelineStageFlags T = VK_PIPELINE_STAGE_TRANSFER_BIT, AL = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT; const VkAccessFlags TR = VK_ACCESS_TRANSFER_READ_BIT, MW = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;
    const VkImageLayout GE = VK_IMAGE_LAYOUT_GENERAL, RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, TS = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    struct { VkImage im; VkImageLayout l; VkImageAspectFlags as; int w, h; VkDeviceSize at; } q[4] = { { s_colImg, RO, VK_IMAGE_ASPECT_COLOR_BIT, DL.w, DL.h, 0 }, { DL.mImg, RO, VK_IMAGE_ASPECT_COLOR_BIT, DL.w, DL.h, a },
        { s_depImg, RO, VK_IMAGE_ASPECT_DEPTH_BIT, DL.w, DL.h, a * 2 }, { DL.oImg, GE, VK_IMAGE_ASPECT_COLOR_BIT, DL.W, DL.H, a * 3 } };
    for (auto& e : q) {
        VkImageMemoryBarrier b{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER }; b.oldLayout = e.l; b.newLayout = TS; b.srcAccessMask = MW; b.dstAccessMask = TR; b.image = e.im; b.subresourceRange = { e.as, 0, 1, 0, 1 };
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; vkCmdPipelineBarrier(s_cmd, AL, T, 0, 0, nullptr, 0, nullptr, 1, &b);
        VkBufferImageCopy c{}; c.bufferOffset = e.at; c.imageSubresource = { e.as, 0, 0, 1 }; c.imageExtent = { (uint32_t)e.w, (uint32_t)e.h, 1 };
        vkCmdCopyImageToBuffer(s_cmd, e.im, TS, s_dlS.b[i], 1, &c);
        b.oldLayout = TS; b.newLayout = e.l; b.srcAccessMask = TR; b.dstAccessMask = MW; vkCmdPipelineBarrier(s_cmd, T, AL, 0, 0, nullptr, 0, nullptr, 1, &b);
    }
    s_dlS.jx[i] = DL.jx; s_dlS.jy[i] = DL.jy; s_dlS.reset[i] = reset; memcpy(s_dlS.b8[i], &B, sizeof s_dlS.b8[i]); s_dlS.n++; s_dlS.left--;
}
static void dl_save_write(void) {                       /* at the start of a later frame: everything recorded has been drawn */
    if (!s_dlS.n || s_dlS.left) return;
    const char* e = getenv("DC_DLSS_SAVE"); vkDeviceWaitIdle(C->device);
    for (int i = 0; i < s_dlS.n; i++) {
        if (e && *e) {
            char p[600]; std::snprintf(p, sizeof p, "%s/dl_%02d.bin", e, i);
            if (FILE* f = std::fopen(p, "wb")) {
                const int hd[8] = { s_dlS.w, s_dlS.h, s_dlS.W, s_dlS.H, s_dlS.reset[i], s_dlS.n, 0, 0 }; const float j[2] = { s_dlS.jx[i], s_dlS.jy[i] };
                std::fwrite(hd, 4, 8, f); std::fwrite(j, 4, 2, f); std::fwrite(s_dlS.p[i], 1, (size_t)s_dlS.w * s_dlS.h * 12 + (size_t)s_dlS.W * s_dlS.H * 4, f); std::fwrite(s_dlS.b8[i], 4, 32, f); std::fclose(f);
            }
        }
        vkUnmapMemory(C->device, s_dlS.m[i]); vkDestroyBuffer(C->device, s_dlS.b[i], nullptr); vkFreeMemory(C->device, s_dlS.m[i], nullptr); s_dlS.b[i] = VK_NULL_HANDLE; s_dlS.m[i] = VK_NULL_HANDLE; s_dlS.p[i] = nullptr;
    }
    std::fprintf(stderr, "dlss: %d frames saved%c", s_dlS.n, 10); s_dlS.n = 0;
}

/* after everything of the world (the frame's colour in TRANSFER_SRC, the depth read only when depRO): the way of every point, DLSS; its picture waits in oImg for the pass of the texts */
static void dl_run(VkBuffer vb, VkBuffer rv, VkBuffer pv, const float* wpc, int pairs, const float* wp4, const std::vector<Draw>& draws, const std::vector<size_t>& order, size_t uiAt, const float* pcA,
                   int dispX, int dispY, int dispW, int dispH, int depRO, int frameA) {
    const int w = DL.w, h = DL.h;
    static DlBlock B; int objects = 0;
    int reset = dl_way(frameA, wpc, pairs, wp4, dispX, dispY, dispW, dispH, w, h, B, &objects);
    LARGE_INTEGER t, f; QueryPerformanceCounter(&t); QueryPerformanceFrequency(&f);
    const double ms = DL.t ? (double)(t.QuadPart - DL.t) * 1000.0 / (double)f.QuadPart : 1000.0; DL.t = t.QuadPart;
    if (DL.first || ms > 500.0) reset = 1;              /* a new size or mode, or the world was not on the screen */
    DL.first = 0; DL.n++; if (reset) DL.resets++;
    const VkImageLayout RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, DR = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, DA = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, CA = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    const VkPipelineStageFlags FS = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, CS = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, CO = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, TR = VK_PIPELINE_STAGE_TRANSFER_BIT,
                               ZT = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    auto depth = [&](VkImageLayout a, VkImageLayout b, VkAccessFlags sa, VkAccessFlags da, VkPipelineStageFlags ss, VkPipelineStageFlags ds) {
        VkImageMemoryBarrier q{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER }; q.oldLayout = a; q.newLayout = b; q.srcAccessMask = sa; q.dstAccessMask = da; q.image = s_depImg;
        q.subresourceRange = { VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1 }; q.srcQueueFamilyIndex = q.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        vkCmdPipelineBarrier(s_cmd, ss, ds, 0, 0, nullptr, 0, nullptr, 1, &q);
    };
    rt_barrier(FS | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_ACCESS_UNIFORM_READ_BIT, TR, VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdUpdateBuffer(s_cmd, DL.blk, 0, sizeof B, &B);
    rt_barrier(TR, VK_ACCESS_TRANSFER_WRITE_BIT, FS | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_ACCESS_UNIFORM_READ_BIT);
    depth(depRO ? DR : DA, DR, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT, ZT | FS, ZT | FS);
    const VkShaderStageFlags VF = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    {   VkRenderPassBeginInfo rb{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO }; rb.renderPass = DL.rpM; rb.framebuffer = DL.fbM; rb.renderArea = { { 0, 0 }, { (uint32_t)w, (uint32_t)h } };
        vkCmdBeginRenderPass(s_cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
        const VkViewport vp{ 0.f, 0.f, (float)w, (float)h, 0.f, 1.f }; const VkRect2D full{ { 0, 0 }, { (uint32_t)w, (uint32_t)h } }; VkRect2D cur = full;
        vkCmdSetViewport(s_cmd, 0, 1, &vp); vkCmdSetScissor(s_cmd, 0, 1, &full);
        const VkDescriptorSet sets[2] = { s_dset, DL.ds }; vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, DL.pl, 0, 2, sets, 0, nullptr);
        vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, DL.pFill); vkCmdDraw(s_cmd, 3, 1, 0, 0);
        if (objects) {
            const VkBuffer vbs[3] = { vb, rv, pv }; const VkDeviceSize vo[3] = { 0, 0, 0 }; vkCmdBindVertexBuffers(s_cmd, 0, 3, vbs, vo);
            vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, DL.pObj);
            float w16[16] = { 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, wp4[0], wp4[1], wp4[2], wp4[3] }; if (wpc) { memcpy(w16, wpc, sizeof w16); for (int i = 0; i < 4; i++) w16[12 + i] = wp4[i]; }
            static const float prev8[8] = {}; float pc[8]; memcpy(pc, pcA, sizeof pc); const int clipEn = dc_drawarea_clip_on(); int pass = -1;
            vkCmdPushConstants(s_cmd, DL.pl, VF, 32, 32, prev8); vkCmdPushConstants(s_cmd, DL.pl, VF, 64, 64, w16);
            for (size_t i = 0; i < uiAt && i < order.size(); i++) {
                if (order[i] >= draws.size()) continue;
                const Draw& d = draws[order[i]];
                if (!zfirst_draw(d, 1)) continue;
                VkRect2D want;
                if (!zfirst_scissor(d, clipEn, w, h, dispX, dispY, dispW, dispH, full, &want)) continue;
                if (memcmp(&want, &cur, sizeof want) != 0) { vkCmdSetScissor(s_cmd, 0, 1, &want); cur = want; }
                if (d.pass != pass) { pass = d.pass; pc[4] = (float)pass; vkCmdPushConstants(s_cmd, DL.pl, VF, 0, 32, pc); }
                vkCmdDraw(s_cmd, (uint32_t)d.count, 1, (uint32_t)d.first, 0);
            }
        }
        vkCmdEndRenderPass(s_cmd); }
    rt_barrier_img(DL.mImg, CA, RO, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, CO, CS | FS, 1);
    const int fsr = (DL.mode & UP_FSR) != 0, cut = fsr && DL.cImg;
    if (cut) {                                          /* AMD's: the drawn corner of the colour and of the depth in pictures of that size */
        const VkImageLayout TS = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, TD = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; const VkImageAspectFlags Z = VK_IMAGE_ASPECT_DEPTH_BIT, K = VK_IMAGE_ASPECT_COLOR_BIT;
        auto turn = [&](VkImage im, VkImageAspectFlags as, VkImageLayout a, VkImageLayout b, VkAccessFlags sa, VkAccessFlags da, VkPipelineStageFlags ss, VkPipelineStageFlags ds) {
            VkImageMemoryBarrier q{ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER }; q.oldLayout = a; q.newLayout = b; q.srcAccessMask = sa; q.dstAccessMask = da; q.image = im; q.subresourceRange = { as, 0, 1, 0, 1 };
            q.srcQueueFamilyIndex = q.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED; vkCmdPipelineBarrier(s_cmd, ss, ds, 0, 0, nullptr, 0, nullptr, 1, &q);
        };
        turn(s_colImg, K, TS, TS, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, CO | TR, TR); turn(s_depImg, Z, DR, TS, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT, ZT | FS, TR);
        turn(DL.cImg, K, VK_IMAGE_LAYOUT_UNDEFINED, TD, 0, VK_ACCESS_TRANSFER_WRITE_BIT, CS, TR); turn(DL.zImg, Z, VK_IMAGE_LAYOUT_UNDEFINED, TD, 0, VK_ACCESS_TRANSFER_WRITE_BIT, CS, TR);
        VkImageCopy c{}; c.extent = { (uint32_t)w, (uint32_t)h, 1 };
        c.srcSubresource = c.dstSubresource = { K, 0, 0, 1 }; vkCmdCopyImage(s_cmd, s_colImg, TS, DL.cImg, TD, 1, &c);
        c.srcSubresource = c.dstSubresource = { Z, 0, 0, 1 }; vkCmdCopyImage(s_cmd, s_depImg, TS, DL.zImg, TD, 1, &c);
        turn(DL.cImg, K, TD, RO, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, TR, CS); turn(DL.zImg, Z, TD, RO, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, TR, CS);
        turn(s_depImg, Z, TS, DR, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT, TR, CS | FS);
    }
    rt_barrier_img(s_colImg, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, RO, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, CO | TR, CS, 1);
    depth(DR, RO, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, ZT | FS, CS);      /* 28.12.2026: the end of a pass stores the depth - a write */
    rt_barrier_img(DL.oImg, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, CS | FS, CS | TR, 1);      /* 28.12.2026: DLSS clears it as a copy does */
    LARGE_INTEGER m0, m1; QueryPerformanceCounter(&m0); const int net = up_need(DL.mode, w, h, DL.W, DL.H);
    ptvk_mark(s_cmd, fsr ? "FSR" : "DLSS"); int ok = fsr ? !net : dc_dlss_make(s_cmd, DL.mode, w, h, DL.W, DL.H);
    if (net) { QueryPerformanceCounter(&m1); std::fprintf(stderr, "%s: the network %dx%d -> %dx%d made in %.1f ms%c", fsr ? "fsr" : "dlss", w, h, DL.W, DL.H, (double)(m1.QuadPart - m0.QuadPart) * 1000.0 / (double)f.QuadPart, 10); }
    if (ok) {
        const DlssImg c = { s_colImg, s_colView, VK_FORMAT_R8G8B8A8_UNORM, s_fbW, s_fbH }, z = { s_depImg, s_depView, VK_FORMAT_D32_SFLOAT, s_fbW, s_fbH }, m = { DL.mImg, DL.mView, VK_FORMAT_R16G16_SFLOAT, w, h },
                      o = { DL.oImg, DL.oView, VK_FORMAT_R8G8B8A8_UNORM, DL.W, DL.H };
        const DlssImg cc = { DL.cImg, DL.cView, VK_FORMAT_R8G8B8A8_UNORM, w, h }, zc = { DL.zImg, DL.zView, VK_FORMAT_D32_SFLOAT, w, h };
        const float jx = (g_dc_dlss_js & 1) ? -DL.jx : DL.jx, jy = (g_dc_dlss_js & 2) ? -DL.jy : DL.jy, dt = (float)(ms > 100.0 ? 100.0 : ms);
        ok = fsr ? dc_fsr_run(s_cmd, cut ? &cc : &c, cut ? &zc : &z, &m, &o, jx, jy, reset, dt, *(const float*)dcvk_depth_spec()->pData, 2.f * atanf(0.5f * (float)dispH / (wp4[2] > 1.f ? wp4[2] : 1.f)))
                 : dc_dlss_run(s_cmd, &c, &z, &m, nullptr, &o, jx, jy, reset, dt);
    }
    if (!ok) { if (!fsr) DL.ok = -1; std::fprintf(stderr, "%s: %s - the frame goes the usual way from here on%c", fsr ? "fsr" : "dlss", fsr ? dc_fsr_why() : dc_dlss_why(), 10); }      /* AMD's module has put itself out */
    dl_save_copy(reset, B);
    rt_barrier_img(DL.oImg, VK_IMAGE_LAYOUT_GENERAL, RO, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, CS | TR, FS, 1);
    rt_barrier_img(s_colImg, RO, CA, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT, CS, CO, 1);
    depth(RO, DA, 0, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT, CS, ZT);
    if (rp_keep_on()) s_layDep = DA;
}
/* the pass of the texts over the full size: opened here with the picture of DLSS in it; the raster's own set, buffers and pushes are bound again by the caller */
static void dl_ui_begin(void) {
    VkRenderPassBeginInfo rb{ VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO }; rb.renderPass = DL.rpU; rb.framebuffer = s_fb; rb.renderArea = { { 0, 0 }, { (uint32_t)DL.W, (uint32_t)DL.H } };
    vkCmdBeginRenderPass(s_cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    const VkViewport vp{ 0.f, 0.f, (float)DL.W, (float)DL.H, 0.f, 1.f }; const VkRect2D full{ { 0, 0 }, { (uint32_t)DL.W, (uint32_t)DL.H } };
    vkCmdSetViewport(s_cmd, 0, 1, &vp); vkCmdSetScissor(s_cmd, 0, 1, &full);
    const VkDescriptorSet sets[2] = { s_dset, DL.ds }; vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, DL.pl, 0, 2, sets, 0, nullptr);
    vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, DL.pShow);
    const float v[4] = { (float)dl_view(), (float)DL.w / (float)DL.W, (float)DL.h / (float)DL.H, 0.f };
    vkCmdPushConstants(s_cmd, DL.pl, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof v, v);
    vkCmdDraw(s_cmd, 3, 1, 0, 0);
}
/* frames between ticks when nothing moves: they are drawn while the picture still gathers (a whole round of shifts and a half), then the screen keeps the last one */
static int dl_gathers(void) {
    const int m = dl_mode(); if (!m || !up_ready(m) || DL.ok < 0 || s_rasterSafe || !DL.W || !DL.w) return 0;
    const float k = (float)DL.W / (float)DL.w;
    return DL.still < (long)(12.f * k * k) + 8;
}
