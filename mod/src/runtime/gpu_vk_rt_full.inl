/* gpu_vk_rt_full.inl - included by gpu_vk_rt.inl before rt_record.
 *
 * ⭐ 23.12.2026 - PATH TRACING, FULL (the player: "do the full path tracing, the full variant ... a switch: off, on characters or part, and full"). All the light of the room
 * by rays: dc_rt_full.glsl says what is counted where. Here:
 *  - the polygons of the room's light map with their corners, smooth normals (his "smooth"), the points laid over them about every 100 mm (his map has them every 48 - too
 *    many to look around from in a running game, and the thrown light is soft anyway), their groups of the tone - made when the room's map or its polygons change;
 *  - on entering a room everything is counted at once, in the first frame: the lamps, three bounces, the tone. Then every tick adds a few ways more until the light is exact, and
 *    nothing is counted any more. A lamp, a door, a lift that changes - the light follows it within a few ticks (what the lamps give at a point of the picture - in that very frame);
 *  - no map of the room's own light here (a room without his lamps) - the picture stays as in Partial.
 * 24.12.2026 night (the player: "Partial does not look like Full ... the character is lit differently"): PARTIAL counts the same light of the room, on the same points, for the characters alone (rtf_part): the picture of
 * the room stays his map, the points of the picture have no rays more. DC_RT_PART_FULL=0 - the characters by the numbers of the game, as before. */
struct RtPoly { float o[4], du[4], dv[4], n[4], v[4][4], h[4], rho[4]; uint32_t m[4], vn[4]; };      /* dc_rt_full.glsl Poly */
struct RtfPc { int32_t a[4]; float b[4], c[4], d[4]; };
#define RTF_POLY 8192
#define RTF_GRP  8192
#define RTF_PTS  1048576
#define RTF_LIST (1u << 20)
#define RTF_AW   2048
#define RTF_AH   1024
#define RTF_FILL (RTF_POLY * 4 + RTF_GRP)          /* where the strength of the thrown light is kept (dc_rt_full.glsl FILL_AT) */
#define RTF_TONES (RTF_FILL + 2 + RTF_POLY * 4)    /* ... and after it the tone of the corners with the steps between them (COMB_AT) */
static struct {
    int ok = 0;                                     /* 0 - not tried, 1 - ready, -1 - no */
    VkDescriptorSetLayout dsl = VK_NULL_HANDLE; VkPipelineLayout pl = VK_NULL_HANDLE; VkPipeline pA = VK_NULL_HANDLE, pE = VK_NULL_HANDLE, pC = VK_NULL_HANDLE, pM = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE; VkDescriptorSet ds[4] = {}; int cur = 0;      /* a new map - the next of the four sets */
    VkSampler lin = VK_NULL_HANDLE; VkImageView vramV = VK_NULL_HANDLE;
    RtBuf poly, texl, tone, lists, sums;
    uint64_t fadeAt = 0; float fadeEye[12] = {};      /* 27.12.2026: when the light was counted anew for new polygons; the view then */
    VkImage aImg[8] = {}; VkDeviceMemory aMem[8] = {}; VkImageView aView[8] = {}; int aFresh = 0;      /* the maps: the lamps' light, the thrown one, ... after the filter, the whole */
    int w = 0, h = 0, eFresh = 0;
    VkImage xImg = VK_NULL_HANDLE; VkDeviceMemory xMem = VK_NULL_HANDLE; VkImageView xView = VK_NULL_HANDLE, at20 = VK_NULL_HANDLE; int xFresh = 0;      /* Partial: the exposure of the room in a picture of one point; what the raster's place 20 holds */
    VkImage eImg[3] = {}; VkDeviceMemory eMem[3] = {}; VkImageView eView[3] = {};                       /* the picture: the lamps' light, what goes with it, the whole */
    VkImage cImg[6] = {}; VkDeviceMemory cMem[6] = {}; VkImageView cView[6] = {}; RtBuf list; int eInit = 0, unset = 0;      /* r82, on the cells of 2 x 2 points: the mean light, what comes to a thing, the steps of the light; the counted point: where it is, its light, what goes with it; list - the points that need rays of their own */
    unsigned gen = 0, sig = 0; uint64_t key = 0, tx = 0, born = 0, lamps = 0; int pend = 0, relay = 0, settle = 0, unknown = 0;      /* pend - a changed picture waits; relay - new polygons came; settle - ticks after the last change */
    int nP = 0, nG = 0, nTx = 0, ways = 0, ready = 0, toneOn = 0, restAt = 0, left = 0; float scale = 1.f, step = 100.f; uint64_t lk = 0; int idle = 1000;      /* lk, idle - Partial: the lamps the light was counted for, ticks since (r111) */
    std::vector<RtPoly> P; std::vector<uint32_t> Tx, Ls; int homeIn = 0;      /* 29.12.2026: 1 - what runs past counts for the exposure of the room, as it stands at home */
    VkBuffer sv = VK_NULL_HANDLE; VkDeviceMemory svMem = VK_NULL_HANDLE; void* svMap = nullptr; long long svAt = 0; int svSt = 0;      /* DC_RT_FULL_SAVE */
    float shade = 1.f;                              /* the mean of his baked shade of the corners in this room */
    struct GInfo { uint32_t mat; int side; uint32_t paint; float area, k[3]; int has; }; std::vector<GInfo> gInfo;
    VkBuffer back = VK_NULL_HANDLE; VkDeviceMemory backMem = VK_NULL_HANDLE; void* backMap = nullptr; long backAt = 0; int backG = 0, backRoom = 0;      /* DC_RT_FULL_DUMP */
} RF;
/* 29.12.2026: the work on the light that goes on over the pictures of a tick: kind 1 - the few ways while something moves, 2 - a few ways more while all is still, 3 - what the few ways give at rest; at - the group of points it has come to; btw, was - pictures between the ticks, now and the last time */
static struct { int kind = 0, last = 0, more = 0, n = 0, first = 0, btw = 0, was = 0; float w = 1.f, how = 0.f; uint32_t at = 0; } RS;
static struct { int warm = 0, move, step, most, rays, body, thing, lrays; float shadow, glow, alb, lo, hi, reach, mm, fillLo, fillHi, seam, aoD, aoR, tonePow, amb, knee; int free, part; } s_rtfCfg;
static void rtf_cfg(void) {
    if (s_rtfCfg.warm) return;
    s_rtfCfg.free = rt_envf("DC_RT_FULL_MAP", 0.f, 0.f, 1.f) < 0.5f;             /* 1 - the light held to his map, as at first */
    s_rtfCfg.part = s_rtfCfg.free && rt_envf("DC_RT_PART_FULL", 1.f, 0.f, 1.f) > 0.5f;      /* Partial: the characters in the light of Full; 0 - as before */
    s_rtfCfg.tonePow = rt_envf("DC_RT_FULL_TONE", 0.f, 0.f, 1.f);             /* without the map: how much of the light the game painted stays in the tone of a material: 0 - none, the same picture is as bright all over the room, 1 - all */
    s_rtfCfg.amb = rt_envf("DC_RT_FULL_EXPO", 2.4f, 0.1f, 100.f);              /* ... the exposure over which the room takes of the game's ambient what its lamps lack */
    s_rtfCfg.knee = rt_envf("DC_RT_FULL_KNEE", 140.f, 0.f, 254.f);            /* ... from where the bright rolls off, of 255 */
    s_rtfCfg.warm = (int)rt_envf("DC_RT_FULL_WARM", 96.f, 8.f, 1024.f);        /* ways of a point in each of the three first bounces */
    s_rtfCfg.move = (int)rt_envf("DC_RT_FULL_MOVE", 48.f, 8.f, 1024.f);        /* ... in a tick when something in the room moves: the same ways every time, so the light does not boil */
    s_rtfCfg.step = (int)rt_envf("DC_RT_FULL_STEP", 12.f, 1.f, 256.f);         /* ... in every tick when all is still */
    s_rtfCfg.most = (int)rt_envf("DC_RT_FULL_WAYS", 1200.f, 8.f, 65536.f);     /* ... all in all */
    s_rtfCfg.lrays = (int)rt_envf("DC_RT_FULL_LRAYS", 4.f, 1.f, 16.f);         /* rays of a point of the room to a lamp while something moves (16 - at rest) */
    s_rtfCfg.rays = (int)rt_envf("DC_RT_FULL_RAYS", 4.f, 1.f, 64.f);           /* rays of a point of the picture to a lamp */
    s_rtfCfg.body = (int)rt_envf("DC_RT_FULL_BODY", 4.f, 0.f, 64.f);           /* ways round for the bodies near by */
    s_rtfCfg.thing = (int)rt_envf("DC_RT_FULL_THING", 4.f, 1.f, 64.f);         /* ways round of a point of a thing without a patch in the map */
    s_rtfCfg.reach = rt_envf("DC_RT_FULL_REACH", 700.f, 1.f, 5000.f);
    s_rtfCfg.shadow = rt_envf("DC_RT_FULL_SHADOW", 1.f, 0.f, 1.f);             /* how much of the strength of the shadows of his look stays */
    s_rtfCfg.glow = rt_envf("DC_RT_FULL_GLOW", s_rtfCfg.free ? 8.f : 1.f, 0.f, 64.f);                /* the light of the glowing textures no lamp stands for */
    s_rtfCfg.alb = rt_envf("DC_RT_FULL_ALB", s_rtfCfg.free ? 0.35f : 0.28f, 0.01f, 0.9f);              /* how much of the light the room throws back, the mean of its surfaces */
    s_rtfCfg.lo = rt_envf("DC_RT_FULL_TONE_LO", 0.4f, 0.f, 1.f); s_rtfCfg.hi = rt_envf("DC_RT_FULL_TONE_HI", 2.5f, 1.f, 100.f);      /* the tone of a group against the room's */
    s_rtfCfg.mm = rt_envf("DC_RT_FULL_MM", 100.f, 20.f, 1000.f);
    s_rtfCfg.seam = rt_envf("DC_RT_FULL_SEAM", 1.f, 0.f, 1.f);                 /* the steps of the tone between flat neighbours as in his map; 0 - by the materials alone */
    s_rtfCfg.aoD = rt_envf("DC_RT_FULL_AO_LAMP", s_rtfCfg.free ? 0.f : 0.5f, 0.f, 2.f); s_rtfCfg.aoR = rt_envf("DC_RT_FULL_AO", 1.f, 0.f, 2.f);      /* how much of the baked shade of the corners falls on the lamps' light, on the thrown one: a power */
    s_rtfCfg.fillLo = rt_envf("DC_RT_FULL_FILL_LO", s_rtfCfg.free ? 0.4f : 0.5f, 0.f, 100.f); s_rtfCfg.fillHi = rt_envf("DC_RT_FULL_FILL_HI", s_rtfCfg.free ? 3.5f : 1.5f, 0.f, 100.f);      /* how far the thrown light may be turned down or up to lie as in his map */
}
static void rt_upload(VkBuffer b, VkDeviceSize at, const void* p, size_t n);      /* gpu_vk_rt.inl */
static int rt_split_at(void);
static int rt_shaders(int k);                        /* gpu_vk_rt.inl: 1 - the shaders of Partial (0), of Full (1) are there */
static int rtf_part(void) { rtf_cfg(); return s_rtfCfg.part && s_rtMode == 1 && rt_chars_on(); }      /* the light of the room is counted for the characters, the room keeps his map */
static int rtf_show(void) { return s_rtMode >= 2; }                                  /* ... the room itself is shown in it */
static int rtf_wanted(void) { return (rtf_show() || rtf_part()) && RF.ok >= 0; }
static int rtf_lin(void) { rtf_cfg(); return s_rtfCfg.free && rtf_wanted() && RF.ok > 0 && s_lmCur && s_lmCur->relight && !(rtf_part() && RF.gen == s_lmGen && RF.nTx <= 0); }      /* (a room the rays cannot light - the numbers of the game) */
static float rtf_glow(void) { return s_rtfCfg.glow; }
static uint32_t rtf_scale_bits(void) { uint32_t u; memcpy(&u, &RF.scale, 4); return u; }      /* how much more light the surfaces throw than their pictures show (dc_rt_fill.comp) */
static void rtf_wr_lin(VkDescriptorSet s, uint32_t bind, VkImageView v) {
    VkDescriptorImageInfo i{ RF.lin, v, VK_IMAGE_LAYOUT_GENERAL }; VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    w.dstSet = s; w.dstBinding = bind; w.descriptorCount = 1; w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w.pImageInfo = &i;
    vkUpdateDescriptorSets(C->device, 1, &w, 0, nullptr);
}
static bool rtf_layouts(void) {                      /* 24.12.2026: apart from the rest, as rt_layouts */
    if (RF.pl) return true;
    const VkDescriptorType SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, UB = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, IS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SI = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, TA = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    const VkDescriptorType ty[45] = { TA, SB, SB, SB, UB, SB, UB, IS, IS, IS, SB, SI, SB, SI, SI, SI, IS, IS, SI, SI, IS, IS, SI, SB, SB, SB, SI, SI, SI, IS, SI, IS, SI, IS, SI, IS, SB, SI, IS, SI, IS, SI, IS, IS, SI };
    VkDescriptorSetLayoutBinding b[45]; for (uint32_t i = 0; i < 45; i++) b[i] = { i, ty[i], 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
    return rt_layout(b, 45, sizeof(RtfPc), &RF.dsl, &RF.pl);
}
static bool rtf_pipes(void) {                        /* the shaders of Full that are not there yet, side by side */
    const struct { const char* f; VkPipeline* p; } q[4] = { { "shaders\\dc_rt_full.comp.spv", &RF.pE }, { "shaders\\dc_rt_fullc.comp.spv", &RF.pC }, { "shaders\\dc_rt_atlas.comp.spv", &RF.pA }, { "shaders\\dc_rt_scale.comp.spv", &RF.pM } };
    int need = 0; for (const auto& e : q) need += !*e.p;
    static const float want[4] = { 6300.f, 3000.f, 4000.f, 400.f };
    shp_begin(2); for (int i = 0; i < 4; i++) if (!*q[i].p) shp_job(2, i, want[i]);
    if (need) vkp_par(4, [&](int i) { if (!*q[i].p) { shp_go(2, i, 0); *q[i].p = rt_comp(q[i].f, RF.pl); shp_go(2, i, 1); } });
    return RF.pA && RF.pE && RF.pC;
}
/* 28.12.2026: the pictures of the points - to the sets of Full, when they are made (rt_targets) or the sets are, whatever the option says at that moment. They came with the pictures of Full alone: Full, Partial, another size
 * of the picture and back (DLSS switched, the window of an item), Full again at the size it had - and its shaders read pictures that were gone: the card was lost, every time */
static void rtf_points(void) {
    if (!R.gView || !R.fView) return;
    for (VkDescriptorSet s : RF.ds) if (s) { rt_wr_img(s, 7, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.gView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); rt_wr_img(s, 29, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.fView, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); }
}
static bool rtf_objects(void) {
    rtf_cfg();
    const VkBufferUsageFlags SBU = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (!rt_buf((VkDeviceSize)RTF_POLY * sizeof(RtPoly), SBU, &RF.poly) || !rt_buf((VkDeviceSize)RTF_PTS * 8, SBU, &RF.texl) || !rt_buf((VkDeviceSize)RTF_TONES * 16, SBU | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &RF.tone) ||
        !rt_buf((VkDeviceSize)RTF_LIST * 4, SBU, &RF.lists) || !rt_buf((VkDeviceSize)RTF_GRP * 80, SBU | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &RF.sums)) return false;
    const VkImageUsageFlags u = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    for (int i = 0; i < 8; i++) if (!rt_img(VK_FORMAT_R16G16B16A16_SFLOAT, u, VK_IMAGE_ASPECT_COLOR_BIT, RTF_AW, RTF_AH, 0, &RF.aImg[i], &RF.aMem[i], &RF.aView[i])) return false;
    RF.aFresh = 1;
    if (!rt_img(VK_FORMAT_R32G32B32A32_SFLOAT, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1, 0, &RF.xImg, &RF.xMem, &RF.xView)) return false;
    RF.xFresh = 1;
    VkSamplerCreateInfo sci{ VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    sci.magFilter = sci.minFilter = VK_FILTER_LINEAR; sci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST; sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(C->device, &sci, nullptr, &RF.lin) != VK_SUCCESS) { RF.lin = VK_NULL_HANDLE; return false; }
    const VkDescriptorType SB = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, UB = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, IS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SI = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, TA = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
    if (!rtf_layouts()) return false;
    const VkDescriptorPoolSize ps[5] = { { SB, 40 }, { UB, 8 }, { IS, 60 }, { SI, 68 }, { TA, 4 } };
    VkDescriptorPoolCreateInfo dp{ VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; dp.maxSets = 4; dp.poolSizeCount = 5; dp.pPoolSizes = ps;
    if (vkCreateDescriptorPool(C->device, &dp, nullptr, &RF.pool) != VK_SUCCESS) return false;
    const VkImageLayout GE = VK_IMAGE_LAYOUT_GENERAL;
    for (VkDescriptorSet& s : RF.ds) {
        VkDescriptorSetAllocateInfo a{ VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO }; a.descriptorPool = RF.pool; a.descriptorSetCount = 1; a.pSetLayouts = &RF.dsl;
        if (vkAllocateDescriptorSets(C->device, &a, &s) != VK_SUCCESS) { s = VK_NULL_HANDLE; return false; }
        VkWriteDescriptorSetAccelerationStructureKHR wa{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR }; wa.accelerationStructureCount = 1; wa.pAccelerationStructures = &R.top.as;
        VkWriteDescriptorSet w{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }; w.pNext = &wa; w.dstSet = s; w.dstBinding = 0; w.descriptorCount = 1; w.descriptorType = TA;
        vkUpdateDescriptorSets(C->device, 1, &w, 0, nullptr);
        rt_wr_buf(s, 1, SB, R.roomPos.b); rt_wr_buf(s, 2, SB, R.roomAttr.b); rt_wr_buf(s, 3, SB, RF.poly.b); rt_wr_buf(s, 4, UB, s_shUbo, s_shUboRange); rt_wr_buf(s, 5, SB, RF.texl.b); rt_wr_buf(s, 6, UB, R.fr.b, sizeof(RtFrame));
        rt_wr_buf(s, 10, SB, RF.sums.b); rt_wr_buf(s, 12, SB, R.lamps.b); rt_wr_buf(s, 23, SB, RF.lists.b); rt_wr_buf(s, 24, SB, RF.tone.b); rt_wr_buf(s, 25, SB, RF.lists.b);
        rt_wr_img(s, 11, SI, RF.aView[0], GE); rt_wr_img(s, 13, SI, RF.aView[1], GE); rt_wr_img(s, 14, SI, RF.aView[2], GE); rt_wr_img(s, 15, SI, RF.aView[3], GE);
        for (uint32_t i = 0; i < 3; i++) rt_wr_img(s, 26 + i, SI, RF.aView[4 + i], GE);
        rtf_wr_lin(s, 16, RF.aView[0]); rtf_wr_lin(s, 17, RF.aView[2]); rtf_wr_lin(s, 43, RF.aView[7]); rt_wr_img(s, 44, SI, RF.aView[7], GE);
        rt_wr_img(s, 9, IS, R.sView[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    for (VkDescriptorSet s : R.dsW) rt_wr_buf(s, 14, SB, RF.poly.b);
    rtf_points();
    return rtf_pipes();
}
static void rtf_free_targets(void) { for (int i = 0; i < 6; i++) { if (i < 3) pp_freeImage(&RF.eImg[i], &RF.eMem[i], &RF.eView[i]); pp_freeImage(&RF.cImg[i], &RF.cMem[i], &RF.cView[i]); } rt_unbuf(&RF.list); RF.w = RF.h = 0; }
static bool rtf_targets(int w, int h) {
    if (RF.w == w && RF.h == h) return true;
    pre_mut(); if (vk_pending() || s_pendKind) async_guard("rt full"); vkDeviceWaitIdle(C->device);
    rtf_free_targets();
    const VkImageUsageFlags u = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT; const VkFormat f[3] = { VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R32G32B32A32_UINT, VK_FORMAT_R16G16B16A16_SFLOAT };
    const VkFormat fc[6] = { VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R32G32_UINT, VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R32G32B32A32_UINT };
    for (int i = 0; i < 6; i++) if ((i < 3 && !rt_img(f[i], u, VK_IMAGE_ASPECT_COLOR_BIT, w, h, 0, &RF.eImg[i], &RF.eMem[i], &RF.eView[i])) || !rt_img(fc[i], u, VK_IMAGE_ASPECT_COLOR_BIT, (w + 1) / 2, (h + 1) / 2, 0, &RF.cImg[i], &RF.cMem[i], &RF.cView[i]) ||
        (!i && !rt_buf(16u + 4u * (VkDeviceSize)w * h, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &RF.list))) { rtf_free_targets(); rt_wr_img(s_dset, 20, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, R.sView[2], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); RF.at20 = VK_NULL_HANDLE; return false; }
    const VkDescriptorType IS = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, SI = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; const VkImageLayout RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, GE = VK_IMAGE_LAYOUT_GENERAL;
    for (VkDescriptorSet s : RF.ds) { rt_wr_img(s, 18, SI, RF.eView[0], GE); rt_wr_img(s, 19, SI, RF.eView[1], GE); rt_wr_img(s, 20, IS, RF.eView[0], GE); rt_wr_img(s, 21, IS, RF.eView[1], GE); rt_wr_img(s, 22, SI, RF.eView[2], GE);
        for (uint32_t i = 0; i < 3; i++) { rt_wr_img(s, 30 + i * 2, SI, RF.cView[i], GE); rt_wr_img(s, 31 + i * 2, IS, RF.cView[i], GE); rt_wr_img(s, 37 + i * 2, SI, RF.cView[3 + i], GE); rt_wr_img(s, 38 + i * 2, IS, RF.cView[3 + i], GE); } rt_wr_buf(s, 36, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, RF.list.b); }
    rt_wr_img(s_dset, 20, IS, RF.eView[2], RO); RF.at20 = RF.eView[2];
    RF.w = w; RF.h = h; RF.eFresh = 1; RF.eInit = 0;
    return true;
}
/* the raster's place 20: Full - the light of every point of the picture, Partial - the exposure of the room (24.12.2026). Turned over where the mode changes, with the card at rest */
static void rtf_place(void) {
    const VkImageView v = rtf_view();
    if (!v || v == RF.at20) return;
    pre_mut(); if (vk_pending() || s_pendKind) async_guard("rt place"); vkDeviceWaitIdle(C->device);
    rt_wr_img(s_dset, 20, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); RF.at20 = v;
}
/* before the commands of a frame A (rt_prepare; the pictures of the rays are of this size already) */
static void rtf_prepare(int w, int h) {
    if (!rtf_wanted()) return;
    if (!RF.ok) {
        if (!rt_shaders(1)) return;                      /* 24.12.2026: still being made - Partial's picture meanwhile */
        pre_mut(); if (vk_pending() || s_pendKind) async_guard("rt full"); vkDeviceWaitIdle(C->device);
        RF.ok = rtf_objects() ? 1 : -1;
        std::fprintf(stderr, "rt full: all the light of the room by rays - %s%c", RF.ok > 0 ? "ready" : "could not be set up, only what is alive is lit by them", 10);
        if (RF.ok < 0) return;
    }
    if (rtf_show() && !rtf_targets(w, h)) { RF.ok = -1; return; }      /* Partial needs none of the pictures of the light of every point */
    rtf_place();
    if (RF.vramV != C->vramView) { RF.vramV = C->vramView; for (VkDescriptorSet s : RF.ds) rt_wr_img(s, 8, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, RF.vramV, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL); }
}
static uint32_t rtf_oct(const float* n) {            /* dc_rt_full.glsl octN */
    const float s = fabsf(n[0]) + fabsf(n[1]) + fabsf(n[2]); if (!(s > 1e-9f)) return 0u;
    float x = n[0] / s, y = n[1] / s;
    if (n[2] < 0.f) { const float a = (1.f - fabsf(y)) * (x >= 0.f ? 1.f : -1.f), b = (1.f - fabsf(x)) * (y >= 0.f ? 1.f : -1.f); x = a; y = b; }
    const uint32_t u = (uint32_t)std::min(65534.f, std::max(0.f, floorf((x + 1.f) * 32767.f + 0.5f))), v = (uint32_t)std::min(65534.f, std::max(0.f, floorf((y + 1.f) * 32767.f + 0.5f)));
    return (u | (v << 16)) + 1u;
}
/* the polygons, their points, the groups of the tone. T - the table of his map (LM_TW wide), tr - the triangles of the room as they stand now */
struct RtfSrc { uint32_t mat, col[4]; float f[3], mc[3]; int has, side, grp, sn, plain; float area; int uv[4], nt, low, rp; };      /* rp (27.12.2026) - painted round by the game (lmst_round) */      /* plain (24.12.2026) - its picture has no drawing: the window is 4 x 4 texels or less; side: 0 floor, 1 ceiling, 2 wall, 3 lying sheet of two sides, 4 a smoothed thing; sn - it has corner normals */
/* THE POLYGONS OF THE MAP ONCE SEEN IN THIS ROOM, as they were baked (without the move of a piece that rides): the layout of the points and the groups stand whatever of them is drawn in this tick. A new one - 1 is
 * returned; another picture, paint or place of a known one is taken when it lasts (a second, then two, four ...: an animated picture never is); *mvd - the number of a move changed */
/* 27.12.2026. His words (slot 10, ST309): "the light looks broken here, exactly RTX, too light. The pipes and the like are simply white all over". The pipes and two boxes of that room have the picture of its lamps' plates - one grey texel, all of
 * the look is the paint - and he had taken them out of the glowing area long ago; the studio tones such a polygon no brighter than the room (S167, relight_game.inc rl_finish), so his map shows them dark grey. The rays took the tone of the picture
 * over all its places: the white plates made the pipes white. Now the same rule here: a polygon an area of its texture lies over and glows not on (nt 1; 2 - one glows on it) keeps the tone of its own group, and a brighter one than the middle of
 * its side of the room (by area; no lamps, no things, nothing painted black) is brought down to that; it shares no tone with others. DC_RT_EM_TONE=0 - as before */
static int rtf_em_classes(const LmMap* J, std::vector<RtfSrc>& S, const std::vector<int>& gi) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_EM_TONE"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt full: what is taken out of a glowing area is toned as the room around it, as in the map of the studio: %s (DC_RT_EM_TONE=0 - by its picture over the whole room, as before)%c", on ? "on" : "off", 10); }
    const std::vector<float>& eo = J->emoff; if (!on || eo.empty() || J->em.empty()) return 0;
    uint64_t some = 0; for (size_t i = 0; i < eo.size(); i++) some |= (uint64_t)(uint32_t)(int)(eo[i] + 0.5f) << (16u * (unsigned)(i & 3u));      /* the areas with picked polygons */
    int n = 0;
    for (int id : gi) {
        RtfSrc& s = S[(size_t)id]; if (s.mat == 0xFFFFFFFFu || (size_t)id * 4u + 3u >= eo.size()) continue;
        for (size_t k = 0; k + 12 <= J->em.size() && k < 64u * 12u; k += 12) {
            const float* e = &J->em[k]; const unsigned a = (unsigned)(k / 12u);
            if ((int)(e[0] + 0.5f) != (int)(s.mat & 0x19Fu) || (e[1] >= 0.f && (uint32_t)(e[1] + 0.5f) != (s.mat >> 16))) continue;
            if (!(e[4] < (float)(s.uv[2] + 1) && e[6] > (float)s.uv[0] && e[5] < (float)(s.uv[3] + 1) && e[7] > (float)s.uv[1])) continue;
            if ((some >> a & 1u) && (((uint32_t)(int)(eo[(size_t)id * 4u + (a >> 4)] + 0.5f) >> (a & 15u)) & 1u)) { s.nt = 1; continue; }
            s.nt = 2; break;
        }
        n += s.nt == 1;
    }
    return n;
}
extern "C" int dc_rt_room_home(const DcRtTri** out);      /* 29.12.2026: pt_rt_room.inl */
extern "C" int dc_rt_room_rest(const void* stm, const DcRtTri** out);
struct RtfSeen { DcRtTri t[2]; uint32_t h[2], hn[2]; int n, mv, chg[2], times, home, off; float np[2][9]; };      /* home - known by its place in the map, not drawn yet in this visit; off - it does not count for the exposure */
static int rtf_all(void) { static int v = -1; if (v < 0) { const char* e = getenv("DC_RT_ROOM_ALL"); v = e && *e >= '0' && *e <= '2' ? *e - '0' : 1; std::fprintf(stderr, "rt full: the whole room is known when it is entered, its light is counted once: %s (DC_RT_ROOM_ALL=0 - as its polygons come into the picture, as before; 2 - all known, the exposure by what is drawn then)%c", v ? "on" : "off", 10); } return v; }
static std::vector<RtfSeen> s_rtfSeen;
/* 29.12.2026, night. His words (slot 59): "the light blinks and changes a little when the shots change; the walls around lag terribly". The light of the whole room was counted anew, 43 ms in one picture, for a thing that flies by: the rocket of the boat, a piece
 * of a row past its place - thirty ticks away from home, each time somewhere else, were taken for a new place where it stands. And a triangle that was in the picture twice (two copies of a piece in a row) was taken for a polygon that has got its second half.
 * Now a new place is one where the polygon has stood still for these ticks, and a triangle has one half. DC_RT_STILL=0 - as before */
static int rtf_still(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_STILL"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt full: what goes past, or flies, does not make the light of the room be counted anew: %s (DC_RT_STILL=0 - as before)%c", on ? "on" : "off", 10); }
    return on;
}
static const uint16_t* rtf_twins(const void* stm) {      /* 27.12.2026: whose place in the map a polygon without one lies on (gpu_vk_raster.cpp lmst_doubles) */
    static int on = -1; if (on < 0) { const char* e = getenv("DC_RT_DOUBLES"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt full: a copy of a floor or a wall without a place in the map takes the light of the one it lies on: %s (DC_RT_DOUBLES=0 - a thing of its own, as before)%c", on ? "on" : "off", 10); }
    return on ? lmst_twins(stm) : nullptr;
}
/* what makes the light of the room be counted anew while it is shown: it should be nothing */
static void rtf_say(uint32_t id, const char* why, const DcRtTri* a, const DcRtTri* b) {
    static int n = 0, room = -1; const int st = s_lmCur ? s_lmCur->room : 0; if (!RF.ready || RF.gen != s_lmGen) return; if (st != room) { room = st; n = 0; } if (n++ >= 40) return;
    char t[200]; t[0] = 0;
    if (a && b) snprintf(t, sizeof t, ": at %.0f %.0f %.0f, it was at %.0f %.0f %.0f; page %08X %08X, colours %08X %08X %08X, they were %08X %08X %08X", b->p[0], b->p[1], b->p[2], a->p[0], a->p[1], a->p[2], b->a[3], a->a[3], b->a[4], b->a[5], b->a[6], a->a[4], a->a[5], a->a[6]);
    std::fprintf(stderr, "rt full: ST%03X, picture %ld - polygon %u %s%s%c", (unsigned)st, R.frames, id, why, t, 10);
}
static int rtf_gather(int fresh, int N, const float* T, const void* stm, const DcRtTri* const tr[2], const int nt[2], int* mvd) {      /* T - the table of his map: a polygon without a patch there has no points */
    static std::vector<unsigned char> cnt; int dirty = 0; *mvd = 0; RF.pend = 0;
    if (fresh || (int)s_rtfSeen.size() != N) s_rtfSeen.assign((size_t)N, RtfSeen{});
    static std::vector<unsigned char> row; static int rowN = 0; if (fresh || (int)row.size() != N) { row.assign((size_t)N, 0); rowN = 0; }      /* 29.12.2026: the polygons of the rows that run past: their light is the one they have at home, wherever the row has stopped */
    if (rtf_still()) { const DcRtTri* ht = nullptr; const int hn = dc_rt_room_home(&ht); if (hn != rowN) { for (int i = 0; i < hn; i++) { const uint32_t id = ht[i].a[7] & 0xFFFFu; if (id < (uint32_t)N) row[id] = 1; } rowN = hn; } }
    cnt.assign((size_t)N, 0); const bool mvOn = s_lmMv[0][3] > 0.5f; const uint16_t* tw = stm ? rtf_twins(stm) : nullptr; struct Dbl { const DcRtTri* t; uint32_t id; }; static std::vector<Dbl> dbl; dbl.clear();
    for (int k = 0; k < 2; k++) for (int i = 0; i < nt[k]; i++) {
        const DcRtTri& t = tr[k][i]; uint32_t id = t.a[7] & 0xFFFFu; int mv = 0;
        const int gone = id > 61440u && id < 65535u && stm;      /* 27.12.2026: a piece of the map that is not at its place now: its polygon has a tone all the same - as if it stood at home */
        if (!id || (id >= 61440u && !gone)) continue;
        if (gone) id &= 4095u; else if (id > 4095u && mvOn) { mv = (int)(id >> 12); id &= 4095u; }
        if (id >= (uint32_t)N) continue;
        if (T && !(T[((size_t)(id >> 8) * LM_TW + (size_t)(id & 255u) * 4u) * 4u + 3u] > 0.5f)) { if (tw && !mv && !gone && tw[id] && !s_rtfSeen[tw[id]].n) dbl.push_back({ &t, id }); continue; }
        const float* hv = nullptr; uint32_t hq = 0; if (cnt[id] > 1 || (cnt[id] == 1 && stm && rtf_still() && dc_lmst_poly(stm, (int)id - 1, &hv, &hq) == 3)) continue;
        const float* home = nullptr; uint32_t hr = 0; if (gone && dc_lmst_poly(stm, (int)id - 1, &home, &hr) < 3) continue;
        const int q = cnt[id]++; RtfSeen& s = s_rtfSeen[id]; DcRtTri c = t;
        if (gone) { static const int K3[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } }; for (int j = 0; j < 9; j++) c.p[j] = home[K3[q][j / 3] * 3 + j % 3]; }
        if (mv) for (int j = 0; j < 9; j++) c.p[j] -= s_lmMv[mv][j % 3];
        c.a[7] = (c.a[7] & 0xFFFF0000u) | id;
        if (!q && s.mv != mv) { s.mv = mv; *mvd = 1; }
        uint32_t h = 2166136261u; for (int j = 0; j < 7; j++) { h ^= j == 3 ? c.a[j] : c.a[j] & (j < 3 ? 0xFFFFu : 0xFFFFFFu); h *= 16777619u; h ^= h >> 15; }
        if (q >= s.n) { s.t[q] = c; s.h[q] = h; s.n = q + 1; dirty = 1; rtf_say(id, "new in the picture", nullptr, nullptr); continue; }
        float d = 0.f; for (int j = 0; j < 9; j++) d = std::max(d, fabsf(c.p[j] - s.t[q].p[j]));
        int m = 0; for (int j = 4; j < 7; j++) m = std::max(m, abs((int)(c.a[j] >> 24) - (int)(s.t[q].a[j] >> 24)));      /* the mean colour of its picture */
        const int hm = s.home; if (hm && q + 1 >= s.n) s.home = 0;
        if (h == s.h[q] && (d <= (hm ? 45.f : 12.f) || row[id]) && m <= 10) { s.chg[q] = 0; continue; }
        float go = 0.f; if (rtf_still()) for (int j = 0; j < 9; j++) go = std::max(go, fabsf(c.p[j] - s.np[q][j]));      /* how far it is from where this change was seen first */
        if (s.chg[q] && s.hn[q] == h && go <= 12.f) s.chg[q]++; else { s.chg[q] = 1; s.hn[q] = h; memcpy(s.np[q], c.p, sizeof s.np[q]); }
        if (s.chg[q] >= (30 << std::min(s.times, 6))) { rtf_say(id, d > 12.f ? "stands at another place" : m > 10 ? "has another picture (its mean colour)" : "has another picture", &s.t[q], &c); s.t[q] = c; s.h[q] = h; s.chg[q] = 0; s.times++; dirty = 1; } else RF.pend = 1;
    }
    if (fresh && stm && rtf_all()) {                     /* 29.12.2026, evening: the rest of the room, by the studio's map */
        const DcRtTri* rt = nullptr; const int rn = dc_rt_room_rest(stm, &rt); static std::vector<unsigned char> at; at.assign((size_t)N, 0); int add = 0, off = 0, here = 0;
        for (int id = 1; id < N; id++) here += s_rtfSeen[(size_t)id].n > 0;
        for (int i = 0; i < rn; i++) {
            DcRtTri c = rt[i]; const uint32_t id = c.a[7] & 0xFFFFu, hidden = c.a[0] & 65536u; c.a[0] &= 0xFFFFu;
            if (!id || id >= (uint32_t)N || at[id] > 1 || (T && !(T[((size_t)(id >> 8) * LM_TW + (size_t)(id & 255u) * 4u) * 4u + 3u] > 0.5f))) continue;
            const int q = at[id]++; RtfSeen& s = s_rtfSeen[id]; if (q < s.n) continue;
            uint32_t h = 2166136261u; for (int j = 0; j < 7; j++) { h ^= j == 3 ? c.a[j] : c.a[j] & (j < 3 ? 0xFFFFu : 0xFFFFFFu); h *= 16777619u; h ^= h >> 15; }
            s.t[q] = c; s.h[q] = h; s.n = q + 1; s.home = 1; s.off = hidden || rtf_all() == 2; dirty = 1; if (!q) { add++; off += s.off; }
        }
        if (add) std::fprintf(stderr, "rt full: ST%03X - the whole room is known: %d polygons of the map are drawn now, %d more stand at their places there (%d of them do not count for the exposure: the story hides them)%c", (unsigned)s_lmCur->room, here, add, off, 10);
    }
    if (fresh) RF.homeIn = 0;
    if (!RF.ready || GetTickCount64() - RF.born < 700ull) {      /* 29.12.2026: the room is being entered: what runs past - as it stands at home - where next to nothing else stands (the boat of ST60C: 0.2 % of the rows; the cabin of ST612, a tenth of them, tells the exposure itself) */
        const DcRtTri* ht = nullptr; const int hn = dc_rt_room_home(&ht);
        if (hn > 0) {
            auto area = [](const DcRtTri& t) { const float *A = t.p, e1[3] = { A[3] - A[0], A[4] - A[1], A[5] - A[2] }, e2[3] = { A[6] - A[0], A[7] - A[1], A[8] - A[2] }, x = e1[1] * e2[2] - e1[2] * e2[1], y = e1[2] * e2[0] - e1[0] * e2[2], z = e1[0] * e2[1] - e1[1] * e2[0]; return (double)sqrtf(x * x + y * y + z * z); };
            auto patch = [&](uint32_t id) { return id && id < (uint32_t)N && (!T || T[((size_t)(id >> 8) * LM_TW + (size_t)(id & 255u) * 4u) * 4u + 3u] > 0.5f); };
            static std::vector<unsigned char> at; at.assign((size_t)N, 0); double run = 0.0, st = 0.0;
            for (int i = 0; i < hn; i++) { const uint32_t id = ht[i].a[7] & 0xFFFFu; if (patch(id)) { at[id] = 1; run += area(ht[i]); } }
            for (int id = 1; id < N; id++) if (!at[(size_t)id] && !s_rtfSeen[(size_t)id].home) for (int q = 0; q < s_rtfSeen[(size_t)id].n; q++) st += area(s_rtfSeen[(size_t)id].t[q]);
            const int want = st < 0.02 * run;
            if (want != RF.homeIn) {
                std::fprintf(stderr, "rt full: what stands here is %.1f %% of what runs past - the rows %s for the exposure of the room%c", run > 0.0 ? 100.0 * st / run : 0.0, want ? "count" : "do not count", 10); RF.homeIn = want;
                if (!want) for (int id = 1; id < N; id++) if (at[(size_t)id] && !cnt[(size_t)id] && s_rtfSeen[(size_t)id].n) { s_rtfSeen[(size_t)id] = RtfSeen{}; dirty = 1; }
            }
            if (want) {
                at.assign((size_t)N, 0);
                for (int i = 0; i < hn; i++) {
                    const DcRtTri& c = ht[i]; const uint32_t id = c.a[7] & 0xFFFFu; if (!patch(id) || at[id] > 1) continue;
                    const int q = at[id]++; RtfSeen& s = s_rtfSeen[id]; if (q < s.n) continue;
                    uint32_t h = 2166136261u; for (int j = 0; j < 7; j++) { h ^= j == 3 ? c.a[j] : c.a[j] & (j < 3 ? 0xFFFFu : 0xFFFFFFu); h *= 16777619u; h ^= h >> 15; }
                    s.t[q] = c; s.h[q] = h; s.n = q + 1; dirty = 1;
                }
            }
        }
    }
    for (size_t e = 0; e < dbl.size(); e++) {            /* the one it lies on has never been here in this visit: the copy stands for it, on its corners */
        const uint32_t i = dbl[e].id, id = tw[i]; const float* home = nullptr; uint32_t hr = 0; if (id >= (uint32_t)N || s_rtfSeen[id].n) continue;
        const int nv = dc_lmst_poly(stm, (int)id - 1, &home, &hr); if (nv < 3) continue;
        const DcRtTri* t2 = dbl[e].t; for (size_t k = e + 1; k < dbl.size(); k++) if (dbl[k].id == i) { t2 = dbl[k].t; break; }
        static const int K3[2][3] = { { 0, 1, 2 }, { 1, 3, 2 } }; RtfSeen& s = s_rtfSeen[id];
        for (int q = 0; q < nv - 2; q++) {
            DcRtTri c = q ? *t2 : *dbl[e].t; for (int j = 0; j < 9; j++) c.p[j] = home[K3[q][j / 3] * 3 + j % 3]; c.a[7] = (c.a[7] & 0xFFFF0000u) | id;
            uint32_t h = 2166136261u; for (int j = 0; j < 7; j++) { h ^= j == 3 ? c.a[j] : c.a[j] & (j < 3 ? 0xFFFFu : 0xFFFFFFu); h *= 16777619u; h ^= h >> 15; }
            s.t[q] = c; s.h[q] = h; s.n = q + 1; s.mv = 0; dirty = 1;
        }
    }
    return dirty;
}
static double rtf_paint(const RtfSrc& s, int v) {      /* how bright the game paints it, 1 - as the texture is: a corner, -1 - the mean */
    double m = 0.0; const int n = s.has == 4 ? 4 : 3; for (int q = 0; q < n; q++) if (v < 0 || q == std::min(v, n - 1)) m += (0.299 * (s.col[q] & 255u) + 0.587 * ((s.col[q] >> 8) & 255u) + 0.114 * ((s.col[q] >> 16) & 255u)) / 128.0;
    return v < 0 ? m / n : m;
}
/* THE TONE IS ONE ACROSS A SURFACE (the studio's rl_tone_surfaces, S163): the polygons that meet flat and whose painted colour runs on over the edge they share, with no wall between, whatever their pictures: the
 * paint running on says the light runs on. sid - the surface of a polygon, -1 - alone; the result - how many surfaces. Not the sheets of two sides, the smoothed things, what the game paints black */
static int rtf_surfaces(LmMap* J, const std::vector<RtPoly>& P, const std::vector<RtfSrc>& S, const std::vector<int>& gi, std::vector<int>& sid) {
    const int r4[4] = { 0, 1, 3, 2 }, r3[3] = { 0, 1, 2 }; const float kCs = 1024.f, kTol = 3.f, kLift = 20.f, kIn = 12.f, kMin = 8.f;
    const float cth = cosf(std::min(90.f, std::max(1.f, std::max(rl_flat_env(), J->smooth))) * 0.017453293f) - 1e-4f; const LmBvh* occ = rl_chr_occ(J);
    static std::vector<int> par, cnt; par.resize(P.size()); for (size_t i = 0; i < par.size(); i++) par[i] = (int)i; sid.assign(P.size(), -1);
    auto root = [&](int x) { while (par[(size_t)x] != x) { par[(size_t)x] = par[(size_t)par[(size_t)x]]; x = par[(size_t)x]; } return x; };
    struct Eg { float a[3], b[3], ca[3], cb[3], u[3], l; int id; }; static std::vector<Eg> G; G.clear(); struct Cl { uint64_t k; int e; }; static std::vector<Cl> C; C.clear();
    auto key = [](long long x, long long y, long long z) { return ((uint64_t)((x + 1048576) & 0x1FFFFF) << 42) | ((uint64_t)((y + 1048576) & 0x1FFFFF) << 21) | (uint64_t)((z + 1048576) & 0x1FFFFF); };
    for (int id : gi) {
        const RtPoly& p = P[(size_t)id]; const RtfSrc& q = S[(size_t)id]; if (p.n[3] > 0.5f || q.side == 4 || q.low || !RF.gInfo[(size_t)q.grp].has) continue;
        int lit = 0; for (int j = 0; j < q.has; j++) for (int c = 0; c < 3; c++) if (((q.col[j] >> (8 * c)) & 255u) >= 13u) lit = 1;
        if (!lit) continue;
        const int* rg = q.has == 4 ? r4 : r3;
        for (int e = 0; e < q.has; e++) {
            const int ja = rg[e], jb = rg[(e + 1) % q.has]; Eg g; float l = 0.f;
            for (int c = 0; c < 3; c++) { g.a[c] = p.v[ja][c]; g.b[c] = p.v[jb][c]; g.ca[c] = (float)((q.col[ja] >> (8 * c)) & 255u); g.cb[c] = (float)((q.col[jb] >> (8 * c)) & 255u); g.u[c] = g.b[c] - g.a[c]; l += g.u[c] * g.u[c]; }
            if (l < kMin * kMin) continue;
            g.l = sqrtf(l); for (int c = 0; c < 3; c++) g.u[c] /= g.l;
            g.id = id; G.push_back(g);
        }
    }
    for (size_t k = 0; k < G.size(); k++) {              /* cells of 1024: an edge in each cell of its box */
        long long lo[3], hi[3]; for (int c = 0; c < 3; c++) { lo[c] = (long long)floorf((std::min(G[k].a[c], G[k].b[c]) - kTol) / kCs); hi[c] = (long long)floorf((std::max(G[k].a[c], G[k].b[c]) + kTol) / kCs); }
        if ((hi[0] - lo[0] + 1) * (hi[1] - lo[1] + 1) * (hi[2] - lo[2] + 1) > 4096) continue;
        for (long long x = lo[0]; x <= hi[0]; x++) for (long long y = lo[1]; y <= hi[1]; y++) for (long long z = lo[2]; z <= hi[2]; z++) C.push_back({ key(x, y, z), (int)k });
    }
    std::sort(C.begin(), C.end(), [](const Cl& a, const Cl& b) { return a.k != b.k ? a.k < b.k : a.e < b.e; });
    auto inward = [&](int id, const float* e, const float* x, float* in) {
        const RtPoly& p = P[(size_t)id]; const int nv = S[(size_t)id].has; float m[3] = { 0.f, 0.f, 0.f }; for (int j = 0; j < nv; j++) for (int c = 0; c < 3; c++) m[c] += p.v[j][c] / (float)nv;
        in[0] = p.n[1] * e[2] - p.n[2] * e[1]; in[1] = p.n[2] * e[0] - p.n[0] * e[2]; in[2] = p.n[0] * e[1] - p.n[1] * e[0]; const float l = sqrtf(in[0] * in[0] + in[1] * in[1] + in[2] * in[2]);
        if (!(l > 1e-6f)) { in[0] = in[1] = in[2] = 0.f; return; }
        const float sg = (m[0] - x[0]) * in[0] + (m[1] - x[1]) * in[1] + (m[2] - x[2]) * in[2] < 0.f ? -1.f : 1.f; for (int c = 0; c < 3; c++) in[c] *= sg / l;
    };
    for (size_t i0 = 0; i0 < C.size();) {
        size_t i1 = i0; while (i1 < C.size() && C[i1].k == C[i0].k) i1++;
        for (size_t u = i0; u < i1; u++) for (size_t w = u + 1; w < i1; w++) {
            const Eg& g = G[(size_t)C[u].e]; const Eg& h = G[(size_t)C[w].e]; if (g.id == h.id) continue;
            const float du = g.u[0] * h.u[0] + g.u[1] * h.u[1] + g.u[2] * h.u[2]; if (fabsf(du) < 0.9f) continue;      /* (the ends on one line are asked below; edges this short of parallel never are) */
            const RtPoly &p = P[(size_t)g.id], &o = P[(size_t)h.id]; if (p.n[0] * o.n[0] + p.n[1] * o.n[1] + p.n[2] * o.n[2] < cth) continue;
            float th[2], off = 0.f; const float* he[2] = { h.a, h.b };
            for (int k = 0; k < 2; k++) {
                const float q[3] = { he[k][0] - g.a[0], he[k][1] - g.a[1], he[k][2] - g.a[2] }; th[k] = q[0] * g.u[0] + q[1] * g.u[1] + q[2] * g.u[2]; float d = 0.f; for (int c = 0; c < 3; c++) { const float z = q[c] - g.u[c] * th[k]; d += z * z; }
                off = std::max(off, d);
            }
            if (off > kTol * kTol) continue;
            const float s0 = std::max(0.f, std::min(th[0], th[1])), s1 = std::min(g.l, std::max(th[0], th[1])); if (s1 - s0 < kMin || root(g.id) == root(h.id)) continue;
            int same = 1;                                 /* the painted colour at both ends of the shared part */
            for (int k = 0; k < 2 && same; k++) {
                const float t = k ? s1 : s0, tg = t / g.l; float t2 = ((g.a[0] + g.u[0] * t - h.a[0]) * h.u[0] + (g.a[1] + g.u[1] * t - h.a[1]) * h.u[1] + (g.a[2] + g.u[2] * t - h.a[2]) * h.u[2]) / h.l; t2 = t2 < 0.f ? 0.f : t2 > 1.f ? 1.f : t2;
                float dm = 0.f, mx = 0.f; for (int c = 0; c < 3; c++) { const float a = g.ca[c] + (g.cb[c] - g.ca[c]) * tg, b = h.ca[c] + (h.cb[c] - h.ca[c]) * t2; dm = std::max(dm, fabsf(a - b)); mx = std::max(mx, std::max(a, b)); }
                same = mx >= 13.f && dm < 4.f + 0.06f * mx;
            }
            if (!same) continue;
            if (occ) {                                    /* a wall on the edge: a segment over both */
                const float t = 0.5f * (s0 + s1), x[3] = { g.a[0] + g.u[0] * t, g.a[1] + g.u[1] * t, g.a[2] + g.u[2] * t }; float ia[3], ib[3], pa[3], d[3]; inward(g.id, g.u, x, ia); inward(h.id, g.u, x, ib);
                for (int c = 0; c < 3; c++) { pa[c] = x[c] + ia[c] * kIn + p.n[c] * kLift; d[c] = x[c] + ib[c] * kIn + o.n[c] * kLift - pa[c]; }
                if (lm_hit(*occ, pa, d, 1.f, g.id)) continue;
            }
            par[(size_t)root(g.id)] = root(h.id);
        }
        i0 = i1;
    }
    cnt.assign(P.size(), 0); for (int id : gi) cnt[(size_t)root(id)]++;
    static std::vector<int> num; num.assign(P.size(), -1); int ns = 0;
    for (int id : gi) { const int q = root(id); if (cnt[(size_t)q] < 2) continue; if (num[(size_t)q] < 0) num[(size_t)q] = ns++; sid[(size_t)id] = num[(size_t)q]; }
    return ns;
}
extern "C" int dc_lm_sid_left(const void* map, int tot, uint8_t* out);      /* pt_renderer.c: the polygons of the map the room model does not draw */
/* 27.12.2026. His words (slot 18, ST403): "and the light glitches on these stones when you come to them from afar". The scene of the entry puts up cut-away copies of the rubble (slots 12, 14, 16: every polygon of them on the corners of one of the whole
 * pieces, with its picture), the room keeps both, and what wins a pixel is a matter of rounding. In the studio's map the two have one light; here a copy was a piece the model does not hold ("left": its colour - its paint), or was not smoothed by the bake as
 * the whole one is: the tops of the stones were half as bright from the door as from a save. Two polygons on the same corners that look one way with one picture are one surface: they take the look (the smooth normals, the paint, whose piece it is) of
 * the one the model holds, else of the first. one - whose look a polygon has. DC_RT_ONE_PLACE=0 - each its own, as before */
static int rtf_one_place(const LmMap* J, const std::vector<RtPoly>& P, std::vector<RtfSrc>& S, std::vector<float>& SN, std::vector<int>& one) {
    static int on = -1; if (on < 0) { const char* e = getenv("DC_RT_ONE_PLACE"); on = (e && *e == '0') ? 0 : 1; }
    const int N = (int)P.size(); one.resize((size_t)N); for (int i = 0; i < N; i++) one[(size_t)i] = i;
    if (!on) return 0;
    struct Pc { float c[3]; int id; }; static std::vector<Pc> K; K.clear();
    for (int id = 1; id < N; id++) {
        const RtfSrc& s = S[(size_t)id]; const RtPoly& p = P[(size_t)id]; if (!s.has || !(p.o[3] > 0.f)) continue;
        Pc k; k.id = id; for (int c = 0; c < 3; c++) { k.c[c] = 0.f; for (int q = 0; q < s.has; q++) k.c[c] += p.v[q][c] / (float)s.has; } K.push_back(k);
    }
    std::sort(K.begin(), K.end(), [](const Pc& a, const Pc& b) { return a.c[0] != b.c[0] ? a.c[0] < b.c[0] : a.id < b.id; });
    auto on_ = [&](int a, int b, int* m) {               /* the corners of b on those of a */
        for (int q = 0; q < S[(size_t)b].has; q++) {
            m[q] = -1; for (int r = 0; r < S[(size_t)a].has && m[q] < 0; r++) { float d = 0.f; for (int c = 0; c < 3; c++) { const float x = P[(size_t)a].v[r][c] - P[(size_t)b].v[q][c]; d += x * x; } if (d <= 9.f) m[q] = r; }
            if (m[q] < 0) return false;
        }
        return true;
    };
    auto root = [&](int x) { while (one[(size_t)x] != x) x = one[(size_t)x]; return x; };
    int n = 0, m[4];
    for (size_t i = 0; i < K.size(); i++) for (size_t j = i + 1; j < K.size() && K[j].c[0] - K[i].c[0] <= 3.f; j++) {
        const int a = K[i].id, b = K[j].id; const RtPoly &p = P[(size_t)a], &q = P[(size_t)b];
        if (fabsf(K[j].c[1] - K[i].c[1]) > 3.f || fabsf(K[j].c[2] - K[i].c[2]) > 3.f || S[(size_t)a].has != S[(size_t)b].has || S[(size_t)a].mat != S[(size_t)b].mat) continue;
        if (p.n[0] * q.n[0] + p.n[1] * q.n[1] + p.n[2] * q.n[2] < 0.9f || !on_(a, b, m)) continue;
        const int ra = root(a), rb = root(b); if (ra != rb) { one[(size_t)std::max(ra, rb)] = std::min(ra, rb); n++; }
    }
    if (!n) return 0;
    static std::vector<uint8_t> lf; lf.assign((size_t)N, 0); if (J->stm) dc_lm_sid_left(J->stm, J->tot, lf.data() + 1);
    static std::vector<int> best; best.assign((size_t)N, 0); for (int id = 1; id < N; id++) { const int r = root(id); if (!lf[(size_t)id] && !best[(size_t)r]) best[(size_t)r] = id; }
    static std::vector<int> to; to.resize((size_t)N); for (int id = 0; id < N; id++) { const int r = root(id); to[(size_t)id] = best[(size_t)r] ? best[(size_t)r] : r; } one = to;
    int look = 0;
    for (const Pc& k : K) {
        const int b = k.id, a = one[(size_t)b]; if (a == b || !on_(a, b, m)) continue;
        int df = lf[(size_t)a] != lf[(size_t)b];
        for (int q = 0; q < 4; q++) { const int r = m[q < S[(size_t)b].has ? q : S[(size_t)b].has - 1]; if (S[(size_t)b].col[q] != S[(size_t)a].col[r]) { S[(size_t)b].col[q] = S[(size_t)a].col[r]; df = 1; }
            if (!SN.empty()) for (int c = 0; c < 3; c++) { float& x = SN[(size_t)b * 12u + (size_t)q * 3u + (size_t)c]; const float y = SN[(size_t)a * 12u + (size_t)r * 3u + (size_t)c]; if (fabsf(x - y) > 0.02f) df = 1; x = y; } }
        for (int c = 0; c < 3; c++) S[(size_t)b].f[c] = S[(size_t)a].f[c];
        look += df;
    }
    static int sRoom = -1, sN = -1; if (sRoom != J->room || sN != n) { sRoom = J->room; sN = n; std::fprintf(stderr, "rt full: ST%03X - %d polygons stand on the place of another one with its picture (a second copy of a piece): one look for both, %d of them had one of their own (DC_RT_ONE_PLACE=0 - each its own)%c", (unsigned)J->room, n, look, 10); }
    return n;
}
static bool rtf_build(const LmMap* J, const float* T, const std::vector<DcRtTri>& U) {
    const int N = J->tot + 1; LARGE_INTEGER tq0, tq1, tqf; QueryPerformanceCounter(&tq0);
    if (N > RTF_POLY) return false;
    std::vector<RtPoly>& P = RF.P; P.resize((size_t)N); memset((void*)P.data(), 0, P.size() * sizeof(RtPoly));
    static std::vector<RtfSrc> S; S.assign((size_t)N, RtfSrc{});
    for (size_t i = 0; i < U.size();) {
        const DcRtTri& A = U[i]; const uint32_t id = A.a[7] & 0xFFFFu; const DcRtTri* B = nullptr;      /* a quad of the game: 0 1 2 and 1 3 2 */
        if (i + 1 < U.size()) { const DcRtTri& Q = U[i + 1]; if ((Q.a[7] & 0xFFFFu) == id && Q.a[3] == A.a[3] && !memcmp(A.p + 3, Q.p, 12) && !memcmp(A.p + 6, Q.p + 6, 12)) B = &Q; }
        i += B ? 2 : 1;
        if (!id || id >= (uint32_t)N || S[id].has) continue;
        const int mv = s_rtfSeen[id].mv;
        RtPoly& p = P[id]; RtfSrc& s = S[id]; s.has = B ? 4 : 3; s.mat = A.a[3]; for (int q = 0; q < 4; q++) s.col[q] = (q < 3 ? A.a[4 + q] : B ? B->a[5] : A.a[6]) & 0xFFFFFFu;
        for (int q = 0; q < 3; q++) { for (int c = 0; c < 3; c++) p.v[q][c] = A.p[q * 3 + c]; s.mc[q] = (float)(A.a[4 + q] >> 24) / 255.f; }
        {   int lo[2] = { 255, 255 }, hi[2] = { 0, 0 }; for (int q = 0; q < s.has; q++) { const uint32_t w = q < 3 ? A.a[q] : B->a[1]; for (int c = 0; c < 2; c++) { const int x = (int)((w >> (8 * c)) & 255u); lo[c] = std::min(lo[c], x); hi[c] = std::max(hi[c], x); } }
            s.plain = s.mat != 0xFFFFFFFFu && hi[0] - lo[0] <= 3 && hi[1] - lo[1] <= 3; s.uv[0] = lo[0]; s.uv[1] = lo[1]; s.uv[2] = hi[0]; s.uv[3] = hi[1]; }
        for (int c = 0; c < 3; c++) p.v[3][c] = B ? B->p[3 + c] : p.v[2][c];
        p.v[0][3] = (float)s.has; p.v[3][3] = (float)mv; p.m[3] = (A.a[7] >> 16) & 1u;      /* a sheet the game draws from both sides */
        double pc[3] = { 0, 0, 0 }, f[3];
        for (int c = 0; c < 3; c++) { double m = 0; for (int q = 0; q < 3; q++) m += (double)((A.a[4 + q] >> (8 * c)) & 255u); if (B) m += (double)((B->a[5] >> (8 * c)) & 255u); pc[c] = m / (128.0 * (B ? 4 : 3)); }
        rl_tint_feat(pc, f); for (int c = 0; c < 3; c++) s.f[c] = (float)f[c];
        for (int h = 0; h < (B ? 2 : 1); h++) {
            const float* a = p.v[h ? 1 : 0]; const float* b = p.v[h ? 3 : 1]; const float* c = p.v[2];
            const float e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e2[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
            const float x = e1[1] * e2[2] - e1[2] * e2[1], y = e1[2] * e2[0] - e1[0] * e2[2], z = e1[0] * e2[1] - e1[1] * e2[0];
            s.area += 0.5f * sqrtf(x * x + y * y + z * z);
        }
    }
    /* the corner normals of the smoothed things of the bake (corpses, pipes, round things), as his map is lit by them (rl_sn_has) */
    static std::vector<float> SN; SN.clear(); int nsn = 0;
    {   const uint16_t* ids = nullptr; unsigned sk = 0u; const int sn = dc_ao_sid(&ids, &sk), mt = rl_sn_env() ? dc_lm_model(nullptr, nullptr, 0, nullptr, nullptr, nullptr) : 0;
        if (mt > 0 && sn >= 0 && (sn == 0 || (sn == mt && ids))) {
            static std::vector<float> v; v.assign((size_t)mt * 12u, 0.f);
            if (dc_lm_model_sn(v.data(), mt, nullptr) > 0) { SN.assign((size_t)N * 12u, 0.f); for (int k = 0; k < mt; k++) { const int id = sn ? (int)ids[k] : k + 1; if (id > 0 && id < N) memcpy(&SN[(size_t)id * 12u], &v[(size_t)k * 12u], 48); } }
        }
        if (J->stm && rl_sn_env()) {                        /* 24.12.2026: ... and of the pieces the map has and the model does not draw */
            static std::vector<float> q; q.assign((size_t)J->tot * 24u, 0.f);
            if (dc_lm_sid_smooth(J->stm, J->tot, q.data()) > 0) {
                if (SN.empty()) SN.assign((size_t)N * 12u, 0.f);
                for (int id = 1; id < N; id++) { const float* a = &q[(size_t)(id - 1) * 24u + 12u]; float* o = &SN[(size_t)id * 12u]; if (o[0] == 0.f && o[1] == 0.f && o[2] == 0.f && a[0] * a[0] + a[1] * a[1] + a[2] * a[2] > 0.25f) memcpy(o, a, 48); }
            }
        } }
    /* 27.12.2026. His words (slot 2, ST103): "the corpse is not smoothed in the path tracing mode". A round thing - smoothed by the bake (1) or painted round by the game (2): its rays go from the round surface its normals tell of, not from the flat
     * faces, where the next face of the same body stood in their way and a face was black up to its edge beside a light one (dc_rt_full.glsl roundAt), and 4 x 4 points of the light on every face at least. DC_RT_FULL_ROUND=0 - as before */
    static int roundOn = -1; if (roundOn < 0) { const char* e = getenv("DC_RT_FULL_ROUND"); roundOn = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt full: round things (a corpse, a pipe, a battery) are lit as round: %s (DC_RT_FULL_ROUND=0 - by their flat faces, as before)%c", roundOn ? "on" : "off", 10); }
    static std::vector<uint8_t> rnd; rnd.assign((size_t)N, 0u); int nrp = 0;
    if (roundOn) {
        int m = 0; const uint8_t* pc = nullptr; const float* R = J->stm ? lmst_round(J->stm, &m, &pc) : nullptr; if (R && SN.empty()) SN.assign((size_t)N * 12u, 0.f);
        if (!SN.empty()) for (int id = 1; id < N; id++) {
            if (pc && pc[id - 1]) rnd[(size_t)id] |= 4u;
            float* o = &SN[(size_t)id * 12u]; if (o[0] * o[0] + o[1] * o[1] + o[2] * o[2] > 0.25f) { rnd[(size_t)id] |= 1u; continue; }
            const float* a = R ? R + (size_t)(id - 1) * 12u : nullptr; if (a && a[0] * a[0] + a[1] * a[1] + a[2] * a[2] > 0.25f) { memcpy(o, a, 48); rnd[(size_t)id] |= 2u; }
        }
    }
    /* the points: every patch of his map, about every step mm; the same map - the same layout, whatever of it is drawn now */
    static std::vector<int> ord; float step = s_rtfCfg.mm; int fits = 0;
    for (int tryN = 0; tryN < 24 && !fits; tryN++, step *= 1.15f) {
        ord.clear(); long long pts = 0;
        for (int id = 1; id < N; id++) {
            const float* t = T + ((size_t)(id >> 8) * LM_TW + (size_t)(id & 255) * 4u) * 4u; RtPoly& p = P[(size_t)id];
            p.o[3] = 0.f;
            const float c1 = t[3], r1 = fabsf(t[15]); if (!(c1 > 0.5f)) continue;
            const float lu = t[4] * t[4] + t[5] * t[5] + t[6] * t[6], lv = t[8] * t[8] + t[9] * t[9] + t[10] * t[10];
            if (!(lu > 1e-12f)) continue;
            const float wm = c1 / sqrtf(lu), hm = (lv > 1e-12f && r1 > 0.5f) ? r1 / sqrtf(lv) : 0.f;
            const float lo_ = (rnd[(size_t)id] & 3u) && !(t[15] < 0.f) ? 3.f : 1.f, c2 = std::min(255.f, std::max(lo_, ceilf(wm / step))), r2 = hm > 0.f ? std::min(255.f, std::max(lo_, ceilf(hm / step))) : 0.f;
            for (int q = 0; q < 3; q++) { p.o[q] = t[q]; p.du[q] = t[4 + q] / lu * c1 / c2; p.dv[q] = hm > 0.f ? t[8 + q] / lv * r1 / r2 : 0.f; p.n[q] = t[12 + q]; }
            p.o[3] = c2; p.v[2][3] = r2; p.n[3] = t[15] < 0.f ? 1.f : 0.f;
            p.h[0] = t[7]; p.h[1] = t[11]; p.h[2] = c1; p.h[3] = r1;
            ord.push_back(id); pts += (long long)(c2 + 1.f) * (long long)(r2 + 1.f);
        }
        if (pts > RTF_PTS) continue;
        std::sort(ord.begin(), ord.end(), [&](int a, int b) { const RtPoly &x = P[(size_t)a], &y = P[(size_t)b]; return x.v[2][3] != y.v[2][3] ? x.v[2][3] > y.v[2][3] : x.o[3] != y.o[3] ? x.o[3] > y.o[3] : a < b; });
        int x = 0, y = 0, sh = 0; fits = 1;
        for (int id : ord) {
            RtPoly& p = P[(size_t)id]; const int cw = (int)(p.o[3] + 1.5f), ch = (int)(p.v[2][3] + 1.5f);
            if (x + cw > RTF_AW) { x = 0; y += sh; sh = 0; }
            if (y + ch > RTF_AH) { fits = 0; break; }
            p.du[3] = (float)x; p.dv[3] = (float)y; x += cw; sh = std::max(sh, ch);
        }
        RF.step = step;
    }
    if (!fits || ord.empty()) return false;
    static std::vector<int> one; const int twins = rtf_one_place(J, P, S, SN, one);      /* 27.12.2026: two polygons on one place - one look */
    std::vector<uint32_t>& X = RF.Tx; X.clear(); double sa = 0.0, sr = 0.0; int seen = 0;
    for (int id : ord) {
        RtPoly& p = P[(size_t)id]; RtfSrc& s = S[(size_t)id]; const int cw = (int)(p.o[3] + 1.5f), ch = (int)(p.v[2][3] + 1.5f), x0 = (int)p.du[3], y0 = (int)p.dv[3];
        if (!s.has) {                                /* not drawn now: its rectangle stands for it, nothing is counted there */
            for (int c = 0; c < 3; c++) { const float u = p.du[c] * p.o[3], v = p.dv[c] * p.v[2][3]; p.v[0][c] = p.o[c]; p.v[1][c] = p.o[c] + u; p.v[2][c] = p.o[c] + v; p.v[3][c] = p.o[c] + u + v; }
            p.v[0][3] = 4.f; continue;
        }
        seen++;
        for (int j = 0; j < ch; j++) for (int i = 0; i < cw; i++) { X.push_back((uint32_t)(x0 + i) | ((uint32_t)(y0 + j) << 16)); X.push_back((uint32_t)id); }
        p.v[1][3] = s_rtfSeen[(size_t)id].off ? 0.f : s.area / 10000.f / (float)(cw * ch);      /* 29.12.2026: 0 - it does not count for the exposure */
        s.side = p.n[3] > 0.5f ? (fabsf(p.n[1]) > 0.7f ? 3 : 2) : p.n[1] < -0.7f ? 0 : p.n[1] > 0.7f ? 1 : 2;      /* as lm_bake */
        if ((rnd[(size_t)id] & 3u) && !(p.n[3] > 0.5f)) { p.m[3] |= 2u; if (rnd[(size_t)id] & 2u) { s.rp = 1; nrp++; } }
        if (rnd[(size_t)id] & 4u) p.m[3] |= 4u;
        if (!SN.empty() && !(rnd[(size_t)id] & 2u)) { const float* q = &SN[(size_t)id * 12u]; if (q[0] * q[0] + q[1] * q[1] + q[2] * q[2] > 0.25f) { s.sn = 1; nsn++; if (!(p.n[3] > 0.5f)) s.side = 4; } }
    }
    RF.nTx = (int)(X.size() / 2u);
    if (!seen || RF.nTx <= 0) return false;
    int onTwin = 0; if (const uint16_t* tw = J->stm ? rtf_twins(J->stm) : nullptr) for (int id = 1; id < N; id++) { const int j = tw[id]; if (j && j < N && !(P[(size_t)id].o[3] > 0.f) && P[(size_t)j].o[3] > 0.f && S[(size_t)j].has) { P[(size_t)id].o[3] = -(float)j; onTwin++; } }      /* the shaders: ofPlace */
    {   static int sRoom = -1, sN = -1; if (onTwin && (sRoom != J->room || sN != onTwin)) { sRoom = J->room; sN = onTwin; std::fprintf(stderr, "rt full: ST%03X - %d polygons without a place in the map lie on one that has it: its light and its tone (DC_RT_DOUBLES=0 - as before)%c", (unsigned)J->room, onTwin, 10); } }
    /* the groups: a picture, a side, a paint; the groups of one picture and side stand side by side */
    static std::vector<int> gi; gi.clear(); for (int id : ord) if (S[(size_t)id].has) gi.push_back(id);
    static int thingT = -1; if (thingT < 0) { const char* e_ = getenv("DC_RT_FULL_SMOOTH_TONE"); thingT = (e_ && *e_ == '0') ? 0 : 1; }      /* 24.12.2026: 0 - a smoothed thing has the mean tone of its material in the room, as before */
    static int lookT = -1; if (lookT < 0) { const char* e_ = getenv("DC_RT_FULL_THING_LOOK"); lookT = (e_ && *e_ == '0') ? 0 : 1; }      /* 24.12.2026 (r102): the colour of a thing - its own; without a drawing - corner by corner; 0 - as r100 */
    static std::vector<uint8_t> left; left.assign((size_t)N, 0); int nLeft = 0;      /* 24.12.2026 (r103): the pieces the room model does not draw: their colour is that of their paint, as in Off and Partial */
    if (thingT && lookT && J->stm) nLeft = dc_lm_sid_left(J->stm, J->tot, left.data() + 1);
    if (twins) for (int id = 1; id < N; id++) if (one[(size_t)id] != id) left[(size_t)id] = left[(size_t)one[(size_t)id]];
    static std::vector<double> thF;                         /* the colour of the thing a polygon belongs to, in its picture; [0] < 0 - no smoothed thing */
    if (thingT && lookT) {
        static std::vector<int> par; par.resize((size_t)N); for (int i = 0; i < N; i++) par[(size_t)i] = i;
        auto root = [&](int x) { while (par[(size_t)x] != x) { par[(size_t)x] = par[(size_t)par[(size_t)x]]; x = par[(size_t)x]; } return x; };
        struct Vq { int x, y, z, id; }; static std::vector<Vq> V; V.clear();
        for (int id : gi) if (S[(size_t)id].side == 4) for (int q = 0; q < S[(size_t)id].has; q++) { const float* v = P[(size_t)id].v[q]; V.push_back({ (int)floorf(v[0] + 0.5f), (int)floorf(v[1] + 0.5f), (int)floorf(v[2] + 0.5f), id }); }
        std::sort(V.begin(), V.end(), [](const Vq& a, const Vq& b) { return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z != b.z ? a.z < b.z : a.id < b.id; });
        for (size_t i = 1; i < V.size(); i++) if (V[i].x == V[i - 1].x && V[i].y == V[i - 1].y && V[i].z == V[i - 1].z) par[(size_t)root(V[i].id)] = root(V[i - 1].id);
        struct Th { double f[3], a; }; std::unordered_map<uint64_t, Th> M;
        auto key = [&](int id) { return ((uint64_t)(uint32_t)root(id) << 32) | S[(size_t)id].mat; };
        for (int id : gi) if (S[(size_t)id].side == 4) { Th& t = M[key(id)]; for (int c = 0; c < 3; c++) t.f[c] += S[(size_t)id].f[c] * S[(size_t)id].area; t.a += S[(size_t)id].area; }
        thF.assign((size_t)N * 3u, -1.0);
        for (int id : gi) if (S[(size_t)id].side == 4) { const Th& t = M[key(id)]; for (int c = 0; c < 3; c++) thF[(size_t)id * 3u + c] = t.a > 0.0 ? t.f[c] / t.a : 1.0; }
    } else thF.clear();
    auto code = [&](int id) { if (!thF.empty() && S[(size_t)id].side == 4) { const double g[3] = { S[(size_t)id].f[0], S[(size_t)id].f[1], S[(size_t)id].f[2] }; return (rl_tint_code(left[(size_t)id] ? g : &thF[(size_t)id * 3u]) << 2) | (S[(size_t)id].plain ? 3u : 1u) | (left[(size_t)id] ? 65536u : 0u); }
                              const double f[3] = { S[(size_t)id].f[0], S[(size_t)id].f[1], S[(size_t)id].f[2] }; return S[(size_t)id].side == 4 && !(thingT && S[(size_t)id].plain) ? 0u : (rl_tint_code(f) + (S[(size_t)id].side == 4 ? 1u : 0u)) | (left[(size_t)id] ? 65536u : 0u); };      /* a smoothed thing: one tone a material, its painted light is not the material; one without a drawing (24.12.2026) - by its colour */
    static std::vector<unsigned> cd; cd.assign((size_t)N, 0u); const int taken = rtf_em_classes(J, S, gi); for (int id : gi) cd[(size_t)id] = code(id) | (S[(size_t)id].nt == 1 ? 1u << 17 : 0u);
    std::sort(gi.begin(), gi.end(), [&](int a, int b) { const RtfSrc &x = S[(size_t)a], &y = S[(size_t)b]; return x.mat != y.mat ? x.mat < y.mat : x.side != y.side ? x.side < y.side : cd[(size_t)a] != cd[(size_t)b] ? cd[(size_t)a] < cd[(size_t)b] : a < b; });
    std::vector<uint32_t>& L = RF.Ls; L.assign(4u, 0u); int G = 0, set0 = 0, known = 0;
    static std::vector<RlTint> file; static int fRoom = -1, fver = 0;
    if (fRoom != J->room) { fRoom = J->room; fver = J->tint ? rl_tint_load(J->room, file, nullptr, nullptr) : 0; }
    const double tsw = (double)rl_tint_split_env();
    double ref[3] = { 0, 0, 0 }, refA = 0.0;                /* the mean light his reference of the tones was painted in */
    if (fver == 2) for (const RlTint& t : file) { for (int c = 0; c < 3; c++) ref[c] += t.se[c]; refA += t.sa; }
    struct PlP { double p[3], a; }; std::unordered_map<uint32_t, PlP> plM;      /* 27.12.2026: how the game paints the things without a drawing, by their picture: the mean over the room */
    auto paintOf = [&](const RtfSrc& x, int c) { const int nv = x.has == 4 ? 4 : 3; double s = 0.0; for (int v = 0; v < nv; v++) s += (double)((x.col[v] >> (8 * c)) & 255u) / (128.0 * nv); return s; };
    if (roundOn) for (int id : gi) { const RtfSrc& x = S[(size_t)id]; if (x.side != 4 || !x.plain) continue; PlP& m = plM[x.mat]; for (int c = 0; c < 3; c++) m.p[c] += x.area * paintOf(x, c); m.a += x.area; }
    for (size_t i = 0; i < gi.size();) {
        size_t e = i; double f[3] = { 0, 0, 0 }, ar = 0; const RtfSrc& a = S[(size_t)gi[i]];
        while (e < gi.size() && S[(size_t)gi[e]].mat == a.mat && S[(size_t)gi[e]].side == a.side && cd[(size_t)gi[e]] == cd[(size_t)gi[i]]) { const RtfSrc& q = S[(size_t)gi[e]]; for (int c = 0; c < 3; c++) f[c] += q.f[c] * q.area; ar += q.area; e++; }
        if (G >= RTF_GRP / 2) return false;
        uint32_t pf = 0u; for (int c = 0; c < 3; c++) pf |= (uint32_t)std::min(255.0, std::max(0.0, (ar > 0 ? f[c] / ar : 1.0) * 255.0 + 0.5)) << (8 * c);
        const bool fresh = !G || S[(size_t)gi[i - 1]].mat != a.mat || S[(size_t)gi[i - 1]].side != a.side; if (fresh) set0 = G;
        /* the tone of his map: the reference of the room by its material, side and paint (lm_bake, the same rule) */
        double sp[3] = { 0, 0, 0 }, se[3] = { 0, 0, 0 }, wmx = 0.0, sa2 = 0.0; float kf[3] = { 1.f, 1.f, 1.f }; int has = 0;
        const bool thing = a.side == 4; auto litT = [](const RlTint& t) { return t.sa > 0.0 && std::max(t.sp[0], std::max(t.sp[1], t.sp[2])) >= 0.03 * t.sa; }; int lit = 0;
        if (thing) for (const RlTint& t : file) if (t.mat == a.mat && litT(t)) { lit = 1; break; }
        if (fver == 2) for (const RlTint& t : file) {
            if (t.mat != a.mat || (!thing && t.cls != a.side) || (thing && lit && !litT(t))) continue;
            double d2 = 0.0; for (int c = 0; c < 3; c++) { const double d = (ar > 0 ? f[c] / ar : 1.0) - t.f[c]; d2 += d * d; }
            const double w = thing || !(tsw > 0.0) ? 1.0 : exp(-d2 / (tsw * tsw)); if (w < 1e-6) continue;
            wmx = std::max(wmx, w); for (int c = 0; c < 3; c++) { sp[c] += w * t.sp[c]; se[c] += w * t.se[c]; } sa2 += w * t.sa;
        } else if (fver == 1) for (const RlTint& t : file) if (t.mat == a.mat && t.cls == a.side) { for (int c = 0; c < 3; c++) kf[c] = t.k[c]; has = 1; break; }
        if (wmx >= 0.1) { has = 1; for (int c = 0; c < 3; c++) kf[c] = se[c] > 1e-6 * sa2 ? (float)(sp[c] / se[c]) : 1.f; }
        const int mine = left[(size_t)gi[i]];
        if ((thing || mine) && thingT && fver == 2 && refA > 0.0 && ar > 0.0) {      /* 24.12.2026: a thing's colour is its own; and its brightness, when its picture has no drawing: then all of its look is what the game paints on it */
            const double w3[3] = { 0.299, 0.587, 0.114 }; double q[3], lq = 0.0, lk = 0.0;
            if (thing && a.plain) {
                double pp[3] = { 0, 0, 0 }; for (size_t k = i; k < e; k++) { const RtfSrc& x = S[(size_t)gi[k]]; const int nv = x.has == 4 ? 4 : 3; for (int c = 0; c < 3; c++) for (int v = 0; v < nv; v++) pp[c] += x.area * (double)((x.col[v] >> (8 * c)) & 255u) / (128.0 * nv); }
                const auto pm = plM.find(a.mat);
                if (roundOn && has && pm != plM.end() && pm->second.a > 0.0) {      /* 27.12.2026: the tone of his map for its material; its own paint - only as a colour of its own: another hue, or more than twice as light or dark as such things are in the room. Less than that is the light of the lamps the game had there */
                    const double* m = pm->second.p; const double la = (w3[0] * pp[0] + w3[1] * pp[1] + w3[2] * pp[2]) / ar, lm = (w3[0] * m[0] + w3[1] * m[1] + w3[2] * m[2]) / pm->second.a, x = log(std::max(la, 1e-3) / std::max(lm, 1e-3)), r = exp(x > 0.0 ? std::max(x - 0.6931, 0.0) : std::min(x + 0.6931, 0.0));
                    for (int c = 0; c < 3; c++) { const double h = la > 0.02 && lm > 0.02 ? std::min(4.0, std::max(0.25, (pp[c] / ar / la) / std::max(m[c] / pm->second.a / lm, 1e-3))) : 1.0; kf[c] = (float)(kf[c] * r * h); }
                } else for (int c = 0; c < 3; c++) kf[c] = (float)(pp[c] / ar / std::max(ref[c] / refA, 1e-3));
                has = 1;
            } else if (has) {
                double sl[3] = { 0, 0, 0 }, wl = 0.0;
                if (lookT && !mine && tsw > 0.0) for (const RlTint& t : file) {
                    if (t.mat != a.mat || (lit && !litT(t))) continue;
                    double d2 = 0.0; for (int c = 0; c < 3; c++) { const double d = f[c] / ar - t.f[c]; d2 += d * d; }
                    const double w = exp(-d2 / (tsw * tsw)); wl = std::max(wl, w); for (int c = 0; c < 3; c++) sl[c] += w * t.se[c];
                }
                const double* l = mine ? ref : wl >= 0.1 ? sl : sa2 > 0.0 ? se : ref; const double ll = std::max(w3[0] * l[0] + w3[1] * l[1] + w3[2] * l[2], 1e-9);
                for (int c = 0; c < 3; c++) { q[c] = f[c] / ar / std::max(l[c] / ll, 1e-3); lq += w3[c] * q[c]; lk += w3[c] * kf[c]; }
                if (lq > 0.05) for (int c = 0; c < 3; c++) kf[c] = (float)(lk * q[c] / lq);
            }
        }
        known += has;
        L.push_back((uint32_t)set0); L.push_back(0u); L.push_back(pf); L.push_back(has ? 1u : 0u); for (int c = 0; c < 3; c++) { uint32_t u; memcpy(&u, &kf[c], 4); L.push_back(u); }
        {   double pm = 0.0; for (size_t k = i; k < e; k++) pm += rtf_paint(S[(size_t)gi[k]], -1) * S[(size_t)gi[k]].area; const float v = ar > 0 ? (float)(pm / ar) : 0.f; uint32_t u; memcpy(&u, &v, 4); L.push_back(u); }      /* the mean brightness of its paint */
        if ((size_t)G >= RF.gInfo.size()) RF.gInfo.resize((size_t)G + 256u); RF.gInfo[(size_t)G] = { a.mat, a.side, pf, (float)(ar * 1e-6), { kf[0], kf[1], kf[2] }, has };
        for (size_t k = i; k < e; k++) {
            RtfSrc& q = S[(size_t)gi[k]]; RtPoly& p = P[(size_t)gi[k]]; q.grp = G; p.m[0] = (uint32_t)G;
            p.m[1] = (uint32_t)lm_half((float)rtf_paint(q, 0)) | ((uint32_t)lm_half((float)rtf_paint(q, 1)) << 16); p.m[2] = (uint32_t)lm_half((float)rtf_paint(q, 2)) | ((uint32_t)lm_half((float)rtf_paint(q, 3)) << 16);
        }
        if (has && std::max(kf[0], std::max(kf[1], kf[2])) < 1e-3f) RF.gInfo[(size_t)G].has = 2;      /* black in the game */
        G++; i = e;
        const bool last = i >= gi.size() || S[(size_t)gi[i]].mat != a.mat || S[(size_t)gi[i]].side != a.side;
        if (last) for (int q = set0; q < G; q++) L[4u + (size_t)q * 8u + 1u] = (uint32_t)G;
    }
    /* 27.12.2026: what is taken out of a glowing area (rtf_em_classes) and brighter than the middle of its side of the room - of a tone of its own */
    int nLow = 0; double midNow[5]; static std::vector<std::pair<int, double>> lowG; lowG.clear();      /* the group, how bright its tone is */
    auto lumK = [&](int g) { const float* k = RF.gInfo[(size_t)g].k; return 0.299 * (double)k[0] + 0.587 * (double)k[1] + 0.114 * (double)k[2]; };
    static std::vector<uint64_t> lampK; lampK.clear();
    auto keyK = [&](int id) { return ((uint64_t)S[(size_t)id].mat << 32) | ((uint64_t)(unsigned)S[(size_t)id].side << 24) | (uint64_t)(cd[(size_t)id] & 0x1FFFFu); };
    auto middle = [&](double* md) {                      /* 0..3 - a side, 4 - all of them, below 0 - none */
        for (int sd = 0; sd < 5; sd++) {
            static std::vector<std::pair<double, double>> v; v.clear(); double tot = 0.0, run = 0.0; md[sd] = -1.0;
            for (int id : gi) {
                const RtfSrc& q = S[(size_t)id]; if (q.side == 4 || q.nt == 1 || (sd < 4 && q.side != sd) || RF.gInfo[(size_t)q.grp].has != 1 || std::binary_search(lampK.begin(), lampK.end(), keyK(id))) continue;
                v.push_back({ lumK(q.grp), (double)q.area }); tot += q.area;
            }
            std::sort(v.begin(), v.end()); for (const auto& e : v) { run += e.second; if (run >= 0.5 * tot) { md[sd] = e.first; break; } }
        }
    };
    auto midOf = [](const double* md, int sd) { const double m = sd >= 0 && sd < 4 && md[sd] >= 0.0 ? md[sd] : md[4]; return m < 0.0 ? 1.0 : m; };
    if (taken > 0) {
        for (int id : gi) if (S[(size_t)id].nt == 2) lampK.push_back(keyK(id));
        std::sort(lampK.begin(), lampK.end()); lampK.erase(std::unique(lampK.begin(), lampK.end()), lampK.end()); middle(midNow);
        static std::vector<int> is; is.assign((size_t)G, 0);
        for (int id : gi) {
            RtfSrc& q = S[(size_t)id]; if (q.nt != 1 || RF.gInfo[(size_t)q.grp].has != 1) continue;
            if (!is[(size_t)q.grp]) { const double own = lumK(q.grp); is[(size_t)q.grp] = own > midOf(midNow, q.side) ? 2 : 1; if (is[(size_t)q.grp] == 2) lowG.push_back({ q.grp, own }); }
            if (is[(size_t)q.grp] == 2) { q.low = 1; nLow++; }
        }
    }
    /* the surfaces, each a group of its own after those: its tone - what the game paints there over the light its materials stand for (rl_finish) */
    int nsf = 0; static std::vector<int> sid;
    if (s_rtfCfg.seam > 0.f && (nsf = rtf_surfaces(const_cast<LmMap*>(J), P, S, gi, sid)) > 0 && G + nsf < RTF_GRP) {
        struct Sf { double sp[3], sl[3], kw[3], sa, sg; }; static std::vector<Sf> F; F.assign((size_t)nsf, Sf{});
        for (int id : gi) {
            const int q = sid[(size_t)id]; if (q < 0) continue;
            const RtfSrc& a = S[(size_t)id]; const auto& g = RF.gInfo[(size_t)a.grp]; Sf& f = F[(size_t)q]; const int nv = a.has == 4 ? 4 : 3;
            for (int c = 0; c < 3; c++) { double pc = 0.0; for (int v = 0; v < nv; v++) pc += (double)((a.col[v] >> (8 * c)) & 255u) / (128.0 * nv); if (g.k[c] > 1e-6f && pc > 1e-6) { f.sp[c] += a.area * pc; f.sl[c] += a.area * pc / g.k[c]; } f.kw[c] += a.area * g.k[c]; }
            f.sa += a.area; f.sg += a.area * rtf_paint(a, -1);
        }
        RF.gInfo.resize((size_t)(G + nsf));
        for (int q = 0; q < nsf; q++) {
            const Sf& f = F[(size_t)q]; const double sa = std::max(f.sa, 1e-9); float k[3], gm = (float)(f.sg / sa); for (int c = 0; c < 3; c++) k[c] = f.sl[c] > 1e-12 ? (float)(f.sp[c] / f.sl[c]) : (float)(f.kw[c] / sa);
            L.push_back((uint32_t)(G + q)); L.push_back((uint32_t)(G + q + 1)); L.push_back(0xFFFFFFu); L.push_back(1u); for (int c = 0; c < 3; c++) { uint32_t u; memcpy(&u, &k[c], 4); L.push_back(u); } { uint32_t u; memcpy(&u, &gm, 4); L.push_back(u); }
            RF.gInfo[(size_t)(G + q)] = { 0xFFFFFFFFu, 5, 0xFFFFFFu, (float)(f.sa * 1e-6), { k[0], k[1], k[2] }, std::max(k[0], std::max(k[1], k[2])) < 1e-3f ? 2 : 1 };
        }
        for (int id : gi) if (sid[(size_t)id] >= 0) { S[(size_t)id].grp = G + sid[(size_t)id]; P[(size_t)id].m[0] = (uint32_t)S[(size_t)id].grp; }
        G += nsf; known += nsf;
    } else nsf = 0;
    if (s_rtfCfg.free && s_rtfCfg.tonePow < 1.f) {       /* how bright a material is - the mean over all its places in the room (what differs between them is the light the game painted there), its colour - each place's own */
        auto mk = [&](const RtfSrc& q) { return q.nt == 1 ? 0xFFFE0000u | (uint32_t)(q.grp & 0xFFFF) : thingT && q.side == 4 && q.plain ? 0xFFFF0000u | (uint32_t)(q.grp & 0xFFFF) : q.mat; };      /* 24.12.2026: a thing without a drawing is a material of its own */
        std::unordered_map<uint32_t, std::pair<double, double>> M; static std::vector<double> gl, ga; gl.assign((size_t)G, 0.0); ga.assign((size_t)G, 0.0);
        auto lnk = [&](int g) { const float* k = RF.gInfo[(size_t)g].k; return log(std::max(0.299 * k[0] + 0.587 * k[1] + 0.114 * k[2], 1e-3)); };
        for (int id : gi) { const RtfSrc& q = S[(size_t)id]; if (RF.gInfo[(size_t)q.grp].has != 1) continue; auto& m = M[mk(q)]; m.first += q.area * lnk(q.grp); m.second += q.area; }
        for (int id : gi) { const RtfSrc& q = S[(size_t)id]; if (RF.gInfo[(size_t)q.grp].has != 1) continue; const auto& m = M[mk(q)]; if (m.second > 0.0) { gl[(size_t)q.grp] += q.area * m.first / m.second; ga[(size_t)q.grp] += q.area; } }
        for (int g = 0; g < G; g++) { auto& q = RF.gInfo[(size_t)g]; if (q.has != 1 || !(ga[(size_t)g] > 0.0)) continue; const float s = (float)exp((1.0 - s_rtfCfg.tonePow) * (gl[(size_t)g] / ga[(size_t)g] - lnk(g))); for (int c = 0; c < 3; c++) { q.k[c] *= s; memcpy(&L[4u + (size_t)g * 8u + 4u + (size_t)c], &q.k[c], 4); } }
    }
    if (!lowG.empty()) {
        middle(midNow);
        for (const auto& e : lowG) { auto& q = RF.gInfo[(size_t)e.first]; const float s = (float)(midOf(midNow, q.side) / std::max(e.second, 1e-6)); for (int c = 0; c < 3; c++) { q.k[c] *= s; memcpy(&L[4u + (size_t)e.first * 8u + 4u + (size_t)c], &q.k[c], 4); } }
        std::fprintf(stderr, "rt full: ST%03X - %d polygons taken out of a glowing area, %d of them toned down to the room (floor %.2f, ceiling %.2f, walls %.2f, all %.2f)%c", (unsigned)J->room, taken, nLow, midNow[0], midNow[1], midNow[2], midNow[4], 10);
    }
    static std::vector<int> cGr; cGr.clear();        /* 24.12.2026 (r102): polygon x 4 + corner of a thing without a drawing: its own tone, -1 - none */
    if (thingT && lookT && !roundOn && fver == 2 && refA > 0.0) {      /* 27.12.2026: not with DC_RT_FULL_ROUND: the paint of a corpse is the light of the lamps the game had there, face by face - one tone for a part of a thing, as in his map */
        std::unordered_map<uint32_t, int> M; cGr.assign((size_t)N * 4u, -1);
        for (int id : gi) {
            const RtfSrc& q = S[(size_t)id]; if (q.side != 4 || !q.plain || q.low || RF.gInfo[(size_t)q.grp].has != 1) continue;
            for (int v = 0; v < 4; v++) {
                const uint32_t cl = q.col[v]; auto it = M.find(cl);
                if (it == M.end()) {
                    if (G >= RTF_GRP) break;
                    float k[3]; for (int c = 0; c < 3; c++) k[c] = (float)((double)((cl >> (8 * c)) & 255u) / 128.0 / std::max(ref[c] / refA, 1e-3));
                    const float gm = (float)((0.299 * (cl & 255u) + 0.587 * ((cl >> 8) & 255u) + 0.114 * ((cl >> 16) & 255u)) / 128.0);
                    L.push_back((uint32_t)G); L.push_back((uint32_t)G + 1u); L.push_back(0xFFFFFFu); L.push_back(1u); for (int c = 0; c < 3; c++) { uint32_t u; memcpy(&u, &k[c], 4); L.push_back(u); } { uint32_t u; memcpy(&u, &gm, 4); L.push_back(u); }
                    if ((size_t)G >= RF.gInfo.size()) RF.gInfo.resize((size_t)G + 256u);
                    RF.gInfo[(size_t)G] = { 0xFFFFFFFEu, 6, 0xFFFFFFu, 0.f, { k[0], k[1], k[2] }, 1 };
                    it = M.emplace(cl, G++).first; known++;
                }
                cGr[(size_t)id * 4u + (size_t)v] = it->second;
            }
        }
    }
    auto ownT = [&](int id) { return !cGr.empty() && cGr[(size_t)id * 4u] >= 0; };
    for (int id : gi) {                              /* what a surface throws has the colour it shows: its picture x its tone */
        RtPoly& p = P[(size_t)id]; const RtfSrc& q = S[(size_t)id]; const auto& g = RF.gInfo[(size_t)q.grp]; float l = 0.f; const float w3[3] = { 0.299f, 0.587f, 0.114f };
        for (int c = 0; c < 3; c++) { p.rho[c] = powf(std::max(0.f, q.mc[c] * (g.has ? g.k[c] : q.f[c])), 2.2f); l += p.rho[c] * w3[c]; }
        if (s_rtfSeen[(size_t)id].off) continue;
        sa += q.area; sr += (double)q.area * l;
    }
    L[0] = (uint32_t)G; L[1] = (uint32_t)L.size(); L[2] = (uint32_t)N;
    const size_t ct = L.size(); L.resize(ct + (size_t)N * 4u, 0u);
    RF.scale = sr > 0.0 ? (float)std::min(12.0, (double)s_rtfCfg.alb * sa / sr) : 1.f;
    for (int id : ord) for (int c = 0; c < 3; c++) P[(size_t)id].rho[c] = std::min(0.85f, P[(size_t)id].rho[c] * RF.scale);
    /* the corners that meet: smooth normals (his "smooth", as rl_smooth_normals), the tone - the mean of the flat neighbours painted alike,
     * or whose shared corner the game paints the same colour (rl_tone_verts); a corner the game paints black beside a black slab - black (rl_stitch) */
    struct Vk { int x, y, z, id, v; float a; }; static std::vector<Vk> K; K.clear();
    const int r4[4] = { 0, 1, 3, 2 }, r3[3] = { 0, 1, 2 };
    for (int id : gi) {
        const RtPoly& p = P[(size_t)id]; const int nv = S[(size_t)id].has; const int* rg = nv == 4 ? r4 : r3;
        for (int e = 0; e < nv; e++) {
            const int j = rg[e]; const float *a = p.v[rg[(e + nv - 1) % nv]], *b = p.v[rg[(e + 1) % nv]], *o = p.v[j]; float la = 0.f, lb = 0.f, d = 0.f;
            for (int c = 0; c < 3; c++) { const float x = a[c] - o[c], y = b[c] - o[c]; la += x * x; lb += y * y; d += x * y; }
            const float an = (la > 1e-6f && lb > 1e-6f) ? acosf(std::max(-1.f, std::min(1.f, d / sqrtf(la * lb)))) : 0.f;
            K.push_back({ (int)floorf(o[0] + 0.5f), (int)floorf(o[1] + 0.5f), (int)floorf(o[2] + 0.5f), id, j, std::max(an, 1e-4f) });
        }
    }
    std::sort(K.begin(), K.end(), [](const Vk& a, const Vk& b) { return a.x != b.x ? a.x < b.x : a.y != b.y ? a.y < b.y : a.z != b.z ? a.z < b.z : a.id < b.id; });
    const float cs = cosf(std::min(90.f, std::max(0.f, J->smooth)) * 0.017453293f), cf = cosf(std::min(90.f, std::max(rl_flat_env(), J->smooth)) * 0.017453293f) - 1e-4f, tw2 = (float)(tsw > 0.0 ? tsw * tsw : 0.09);
    for (size_t s = 0; s < K.size();) {
        size_t e = s + 1; while (e < K.size() && K[e].x == K[s].x && K[e].y == K[s].y && K[e].z == K[s].z) e++;
        for (size_t m = s; m < e; m++) {
            RtPoly& p = P[(size_t)K[m].id]; const RtfSrc& sm = S[(size_t)K[m].id]; float sum[3] = { 0.f, 0.f, 0.f }; int nn = 0;
            uint32_t gq[16]; float gw[16]; int ng = 0;
            for (size_t r = s; r < e; r++) {
                const RtPoly& q = P[(size_t)K[r].id]; const RtfSrc& sr2 = S[(size_t)K[r].id]; const float d = p.n[0] * q.n[0] + p.n[1] * q.n[1] + p.n[2] * q.n[2];
                if (J->smooth > 0.f && !(p.n[3] > 0.5f) && !(q.n[3] > 0.5f) && (r == m || d >= cs)) { for (int c = 0; c < 3; c++) sum[c] += q.n[c] * K[r].a; if (r != m) nn++; }
                float w = K[r].a;
                if (r != m && (ownT(K[m].id) || ownT(K[r].id) || sm.low || sr2.low)) continue;
                if (r != m) {
                    if (p.n[3] > 0.5f || q.n[3] > 0.5f || (d < cf && !(d >= -0.7072f && sm.side == 4 && sr2.side == 4))) continue;
                    float df = 0.f; for (int c = 0; c < 3; c++) { const float x = sm.f[c] - sr2.f[c]; df += x * x; }
                    float wf = expf(-df / tw2); const uint32_t ca = sm.col[K[m].v], cb = sr2.col[K[r].v]; int dm = 0, mx = 0, ma = 0;
                    for (int c = 0; c < 3; c++) { const int x = (int)((ca >> (8 * c)) & 255u), y = (int)((cb >> (8 * c)) & 255u); dm = std::max(dm, x > y ? x - y : y - x); mx = std::max(mx, std::max(x, y)); ma = std::max(ma, x); }
                    const float u = (float)dm / (4.f + 0.06f * (float)mx); if (mx >= 13 && u < 1.f) wf = std::max(wf, (1.f - u * u) * (1.f - u * u));
                    if (ma < 13 && sr2.grp != sm.grp && RF.gInfo[(size_t)sr2.grp].has == 2) wf = 1e6f;
                    if (wf < 1e-3f) continue;
                    w *= wf;
                }
                if (ownT(K[m].id)) { gq[0] = (uint32_t)cGr[(size_t)K[m].id * 4u + (size_t)K[m].v]; gw[0] = 1.f; ng = 1; continue; }
                int g = 0; while (g < ng && gq[g] != (uint32_t)sr2.grp) g++;
                if (g < ng) gw[g] += w; else if (ng < 16) { gq[ng] = (uint32_t)sr2.grp; gw[ng++] = w; }
            }
            if (sm.sn || sm.rp) { const float* v = &SN[(size_t)K[m].id * 12u + (size_t)K[m].v * 3u]; const float sg = v[0] * p.n[0] + v[1] * p.n[1] + v[2] * p.n[2] < 0.f && !(p.n[3] > 0.5f) ? -1.f : 1.f; for (int c = 0; c < 3; c++) sum[c] = v[c] * sg; nn = 1; }
            const float l = sqrtf(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
            if (nn && l > 1e-6f) { const float u[3] = { sum[0] / l, sum[1] / l, sum[2] / l }; p.vn[K[m].v] = rtf_oct(u); }
            if (L.size() + (size_t)ng * 2u <= RTF_LIST && ng) {
                L[ct + (size_t)K[m].id * 4u + (size_t)K[m].v] = ((uint32_t)ng << 24) | (uint32_t)L.size();
                for (int g = 0; g < ng; g++) { uint32_t fb; memcpy(&fb, &gw[g], 4); L.push_back(gq[g]); L.push_back(fb); }
            }
        }
        s = e;
    }
    for (int id : gi) {                              /* one smooth corner - all of them have a normal */
        RtPoly& p = P[(size_t)id]; const uint32_t f = rtf_oct(p.n); int any = 0;
        for (int q = 0; q < 4; q++) any |= p.vn[q] != 0u;
        if (any) for (int q = 0; q < 4; q++) if (!p.vn[q]) p.vn[q] = f;
        if (S[(size_t)id].has == 3) { p.vn[3] = p.vn[2]; L[ct + (size_t)id * 4u + 3u] = L[ct + (size_t)id * 4u + 2u]; }
    }
    /* where polygons meet flat, corner by corner: all of them there with their areas (dc_rt_atlas.comp 6) */
    if (s_rtfCfg.seam > 0.f) {
        const size_t mt = L.size(); L[3] = (uint32_t)mt; L.resize(mt + (size_t)N * 4u, 0u);
        const float kC = 1024.f, tol = 4.f; struct Cl { uint64_t k; int id; }; static std::vector<Cl> C; C.clear(); static std::vector<float> bx; bx.assign((size_t)N * 6u, 0.f);
        auto key = [](long long x, long long y, long long z) { return ((uint64_t)((x + 1048576) & 0x1FFFFF) << 42) | ((uint64_t)((y + 1048576) & 0x1FFFFF) << 21) | (uint64_t)((z + 1048576) & 0x1FFFFF); };
        auto cell = [&](float x) { return (long long)floorf(x / kC); };
        for (int id : gi) {
            const RtPoly& p = P[(size_t)id]; if (p.n[3] > 0.5f) continue;
            float* b = &bx[(size_t)id * 6u]; for (int c = 0; c < 3; c++) { b[c] = 1e9f; b[3 + c] = -1e9f; for (int q = 0; q < S[(size_t)id].has; q++) { b[c] = std::min(b[c], p.v[q][c] - tol); b[3 + c] = std::max(b[3 + c], p.v[q][c] + tol); } }
            const long long x0 = cell(b[0]), y0 = cell(b[1]), z0 = cell(b[2]), x1 = cell(b[3]), y1 = cell(b[4]), z1 = cell(b[5]);
            if ((x1 - x0 + 1) * (y1 - y0 + 1) * (z1 - z0 + 1) > 8192) continue;
            for (long long x = x0; x <= x1; x++) for (long long y = y0; y <= y1; y++) for (long long z = z0; z <= z1; z++) C.push_back({ key(x, y, z), id });
        }
        std::sort(C.begin(), C.end(), [](const Cl& a, const Cl& b) { return a.k != b.k ? a.k < b.k : a.id < b.id; });
        for (int id : gi) {
            const RtPoly& p = P[(size_t)id]; const RtfSrc& sm = S[(size_t)id]; if (p.n[3] > 0.5f || ownT(id)) continue;
            for (int q = 0; q < sm.has; q++) {
                const float* x = p.v[q]; const uint64_t k = key(cell(x[0]), cell(x[1]), cell(x[2])); int jq[15], n = 0;
                for (auto it = std::lower_bound(C.begin(), C.end(), k, [](const Cl& a, uint64_t v) { return a.k < v; }); it != C.end() && it->k == k && n < 15; ++it) {
                    const int j = it->id; if (j == id || ownT(j)) continue;
                    const float* b = &bx[(size_t)j * 6u]; if (x[0] < b[0] || x[1] < b[1] || x[2] < b[2] || x[0] > b[3] || x[1] > b[4] || x[2] > b[5]) continue;
                    const RtPoly& o = P[(size_t)j]; const float d = p.n[0] * o.n[0] + p.n[1] * o.n[1] + p.n[2] * o.n[2];
                    if (d < cf && !(d >= -0.7072f && sm.side == 4 && S[(size_t)j].side == 4)) continue;
                    float v[12], c[3]; for (int m = 0; m < 4; m++) for (int a = 0; a < 3; a++) v[m * 3 + a] = o.v[m][a];
                    lm_closest_poly(x, v, S[(size_t)j].has, c); const float e[3] = { c[0] - x[0], c[1] - x[1], c[2] - x[2] };
                    if (e[0] * e[0] + e[1] * e[1] + e[2] * e[2] > tol * tol) continue;
                    jq[n++] = j;
                }
                if (!n || L.size() + (size_t)n * 2u + 2u > RTF_LIST) continue;
                L[mt + (size_t)id * 4u + (size_t)q] = ((uint32_t)(n + 1) << 24) | (uint32_t)L.size();
                for (int m = -1; m < n; m++) { const int j = m < 0 ? id : jq[m]; const float ar = S[(size_t)j].area * 1e-6f; uint32_t u; memcpy(&u, &ar, 4); L.push_back((uint32_t)j); L.push_back(u); }
            }
            if (sm.has == 3) L[mt + (size_t)id * 4u + 3u] = L[mt + (size_t)id * 4u + 2u];
        }
    }
    if (L.size() > RTF_LIST) return false;
    RF.nP = N; RF.nG = G; RF.unknown = G - known; QueryPerformanceCounter(&tq1); QueryPerformanceFrequency(&tqf);
    std::fprintf(stderr, "rt full: ST%03X - %d polygons of the light map (%d seen here), %d points every %.0f mm, %d tones (%d from RoomBake\\tint, %d of them - surfaces the game paints as one), the surfaces throw %.2f of the light back (what they show x %.1f), %d polygons of smoothed things, %d painted round by the game, %d of pieces the room model does not draw (their colour - their paint); laid out in %.1f ms%c", (unsigned)J->room, (int)ord.size(), seen, RF.nTx, RF.step, G, known, nsf, s_rtfCfg.alb, RF.scale, nsn, nrp, nLeft, (double)(tq1.QuadPart - tq0.QuadPart) * 1000.0 / (double)tqf.QuadPart, 10);
    return true;
}
/* the marks of the triangles: a glowing one that a lamp of the room stands for already (its glass) gives no light of its own (128); an area of it glows (2048) */
/* 27.12.2026. His words (slot 6, ST101): "the sinks glow for some reason ... take the glow of the sinks away". The studio's area of that room glows on the 14 polygons of the lamp he has picked ("polys"); the raster asks for them (rl_em_off_build),
 * the rays looked at the texture alone - the sinks have theirs on the same page beside the lamp's glass: they were taken for lamps, lit each other white and threw spots on the tiles. DC_RT_EM_POLYS=0 - by the texture alone, as before */
static int rt_em_polys(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_EM_POLYS"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt: an area that glows on picked polygons glows on them alone for the rays: %s (DC_RT_EM_POLYS=0 - on everything of its texture, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static void rtf_marks(std::vector<uint32_t>& At, const std::vector<float>& V, int n) {
    const LmMap* J = s_lmCur;
    if (!J || !J->relight) return;
    const std::vector<float>& eo = J->emoff; const bool pick = rt_em_polys() && !eo.empty(); uint64_t some = 0;      /* some - the areas with picked polygons */
    if (pick) for (size_t i = 0; i < eo.size(); i++) some |= (uint64_t)(uint32_t)(int)(eo[i] + 0.5f) << (16u * (unsigned)(i & 3u));
    auto off = [&](uint32_t id, size_t k) {              /* area k does not glow on this polygon */
        if (!pick || k > 63 || !(some >> k & 1u)) return false;
        if (id > 4095u && id < 65535u && s_lmMv[0][3] > 0.5f) id &= 4095u;
        return !id || (size_t)id * 4u + 3u >= eo.size() || id >= 61440u || (((uint32_t)(int)(eo[(size_t)id * 4u + (k >> 4)] + 0.5f) >> (k & 15u)) & 1u) != 0u;
    };
    for (int i = 0; i < n; i++) {
        uint32_t* a = &At[(size_t)i * 8u]; const float* p = &V[(size_t)i * 9u]; uint32_t fl = a[7] >> 16;
        if (!(fl & 64u) && !J->em.empty() && a[3] != 0xFFFFFFFFu) {
            float u0 = 255.f, v0 = 255.f, u1 = 0.f, v1 = 0.f; for (int q = 0; q < 3; q++) { const float u = (float)(a[q] & 255u), v = (float)((a[q] >> 8) & 255u); u0 = std::min(u0, u); u1 = std::max(u1, u); v0 = std::min(v0, v); v1 = std::max(v1, v); }
            for (size_t k = 0; k + 12 <= J->em.size(); k += 12) {
                const float* e = &J->em[k]; if (off(a[7] & 0xFFFFu, k / 12u)) continue;
                if ((int)(e[0] + 0.5f) != (int)(a[3] & 0x19Fu) || (e[1] >= 0.f && (uint32_t)(e[1] + 0.5f) != (a[3] >> 16))) continue;
                const float w = std::min(u1, e[6]) - std::max(u0, e[4]), h = std::min(v1, e[7]) - std::max(v0, e[5]);
                if (w > 0.f && h > 0.f && w * h > 0.15f * std::max(1.f, (u1 - u0) * (v1 - v0))) { fl |= 2048u; break; }
            }
        }
        if (fl & (64u | 2048u)) {
            const float c[3] = { (p[0] + p[3] + p[6]) / 3.f, (p[1] + p[4] + p[7]) / 3.f, (p[2] + p[5] + p[8]) / 3.f };
            for (int b = 0; b < J->nb && b < LM_FIXMAX; b++) {
                const LmFix& F = J->fx[b]; int in = 1; for (int q = 0; q < 3; q++) if (c[q] < F.b[q] - 60.f || c[q] > F.b[3 + q] + 60.f) in = 0;
                float d[3] = { c[0] - F.c[0], c[1] - F.c[1], c[2] - F.c[2] };
                if (F.hl > 0.5f) { float t = d[0] * F.ax[0] + d[1] * F.ax[1] + d[2] * F.ax[2]; t = std::max(-F.hl, std::min(F.hl, t)); for (int q = 0; q < 3; q++) d[q] -= t * F.ax[q]; }
                if (in || d[0] * d[0] + d[1] * d[1] + d[2] * d[2] < 450.f * 450.f) { fl |= 128u; break; }
            }
        }
        a[7] = (a[7] & 0xFFFFu) | (fl << 16);
    }
}
static void rtf_pass(VkPipeline p, const RtfPc& c, uint32_t gx, uint32_t gy) {
    ptvk_mark(s_cmd, p == RF.pE ? "Full: the light of the points" : p == RF.pM ? "Full: the means, the steps, the list" : p == RF.pC ? "Full: every pixel takes its light" : "Full: the light of the room's own points");
    const VkPipelineStageFlags CS = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, p);
    vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, RF.pl, 0, 1, &RF.ds[RF.cur], 0, nullptr);
    vkCmdPushConstants(s_cmd, RF.pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof c, &c);
    vkCmdDispatch(s_cmd, gx, gy, 1);
    rt_barrier(CS, VK_ACCESS_SHADER_WRITE_BIT, CS, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
}
static RtfPc rtf_pc(const LmMap* J) {
    RtfPc c; memset(&c, 0, sizeof c);
    c.a[3] = RF.nP; c.b[0] = 1.f + (J->shadow - 1.f) * (J->shadow > 1.f ? s_rtfCfg.shadow : 1.f);
    for (int q = 0; q < 3; q++) c.c[q] = std::max(0.f, J->amb[q]);
    c.c[3] = s_rtfCfg.glow; c.d[1] = s_rtfCfg.lo; c.d[2] = s_rtfCfg.hi; c.d[3] = s_rtfCfg.free ? 1.f : 0.f; if (s_rtfCfg.free) c.b[0] = s_rtfCfg.amb;
    return c;
}
/* the mean of the baked shade of the corners over the room, as the picture shows it (the raster multiplies by it, ao_room_frame): the light of the rays has the corners in itself, so the mean it
 * has to meet is that of his map x this. By the areas of the polygons; read from the room's file of it when the room is entered; 1 - there is none or the shade is off in the options */
static float rtf_shade_mean(void) {
    static uint32_t was = 0u; static float val = 1.f;
    if (!ao_bake_avail() || !ao_room_want() || (dc_lm_model_borrowed() && !dc_ao_subst_on())) return 1.f;
    ao_pick(); const AoLit* L = s_aoLive ? s_aoP.m.get() : nullptr; if (!L) return 1.f;      /* 25.12.2026: the map the room has in the memory (gpu_vk_aomap.inl), not its file read in the frame */
    float rk = (s_pp[PP_RADIUS] - AO_R0) / (AO_R1 - AO_R0); rk = rk < 0.f ? 0.f : rk > 1.f ? 1.f : rk; const float pw = std::max(0.f, s_pp[PP_STRENGTH] * ao_bake_k());
    const uint32_t key = ((uint32_t)L->key ^ ((uint32_t)L->room * 40503u) ^ ((uint32_t)(pw * 1000.f) << 12) ^ (uint32_t)(rk * 1000.f)) | 1u; if (key == was) return val;
    was = key; val = 1.f;
    float lut[256], lk[256]; double sa = 0.0, sv = 0.0, sk = 0.0; for (int i = 0; i < 256; i++) { lut[i] = powf((float)i / 255.f, pw); lk[i] = 0.5f * (powf(lut[i], s_rtfCfg.aoD) + powf(lut[i], s_rtfCfg.aoR)); }
    for (const AoRow& r : L->row) {
        const float* t = r.t; double m = 1.0, mk = 1.0;
        if (t[3] >= 0.f) {
            const int x0 = (int)(t[7] - 0.49f), y0 = (int)(t[11] - 0.49f), cw = (int)(t[3] + 1.5f), ch = (int)(t[15] + 1.5f); double s = 0.0, s2 = 0.0; int n = 0;
            if (x0 >= 0 && y0 >= 0 && x0 + cw <= L->W && y0 + ch <= L->H) for (int y = 0; y < ch; y++) for (int x = 0; x < cw; x++) { const unsigned char* a = &L->A[((size_t)(y0 + y) * (size_t)L->W + (size_t)(x0 + x)) * 2u]; const int v8 = (int)((float)a[0] + ((float)a[1] - (float)a[0]) * rk + 0.5f); s += lut[v8]; s2 += lk[v8]; n++; }
            if (n) { m = s / n; mk = s2 / n; }
        }
        sa += r.area; sv += r.area * m; sk += r.area * mk;
    }
    if (sa > 0.0 && sk > 0.0) val = (float)(sv / sk);      /* the light of the rays before that shade is laid on it (dc_raster.frag) */
    std::fprintf(stderr, "rt full: ST%03X - the baked shade of the corners takes the light of the room down to %.2f on the mean: with the part of it the light of the rays keeps, it meets that%c", (unsigned)L->room, val, 10);
    return val;
}
static uint64_t rtf_hash(uint64_t h, const void* p, size_t n) { const uint32_t* w = (const uint32_t*)p; for (size_t i = 0; i < n / 4u; i++) { h ^= w[i]; h *= 1099511628211ull; } return h; }
/* 29.12.2026, evening. His words: "everything had to be counted at once from the start, and nothing loaded in the process". The light of the room was thrown away whenever the room was not in the picture for one tick (a black frame between two shots, a menu, a
 * hold) and counted from nothing when it came back: 75 ms of an RTX 4080 at every change between a scene and the game, and another exposure each time (ST611: 1.79, 2.29, 1.91). Now it stays with the room till another one is entered; what has moved
 * meanwhile is followed as any move is. Another table of the lamps: the light goes over to it, the exposure stays. DC_RT_KEEP=0 - as before */
static int rtf_keep(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_KEEP"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt full: the light of the room is counted when it is entered and stays for the whole visit: %s (DC_RT_KEEP=0 - from nothing after every picture without the room, as before)%c", on ? "on" : "off", 10); }
    return on;
}
/* the polygons of the room and the points on them, with the frame of a tick. 1 - the picture of this frame takes its light from the rays */
static int rtf_ready(int frameA) {
    const LmMap* J = s_lmCur;
    if (!rtf_wanted() || RF.ok <= 0 || !J || !J->relight || !R.roomReady || !R.lmReal || !R.lampsOk || s_shUboMap[SH_UBO_LM] < 0.5f) { if (frameA && !rtf_keep()) RF.ready = 0; return 0; }
    if (!frameA) return RF.ready && RF.gen == s_lmGen;
    const VkPipelineStageFlags CS = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, TR = VK_PIPELINE_STAGE_TRANSFER_BIT;
    const bool fresh = RF.gen != s_lmGen;      /* another map of the room */
    if (fresh || RF.sig != R.roomSig || RF.pend) {
        const DcRtTri* tr[2] = { nullptr, nullptr }; int nt[2] = { 0, 0 }; dc_rt_room(&tr[0], &nt[0], &tr[1], &nt[1]);
        const float* T = J->T.empty() ? (J->stm ? lmst_table(J->stm) : nullptr) : J->T.data();
        int mvd = 0; const int dirty = rtf_gather(fresh, J->tot + 1, T, J->stm, tr, nt, &mvd);
        if (fresh || dirty) {
            static std::vector<DcRtTri> U; U.clear(); for (const RtfSeen& s : s_rtfSeen) for (int q = 0; q < s.n; q++) U.push_back(s.t[q]);
            if (!T || !rtf_build(J, T, U)) {
                if (fresh) std::fprintf(stderr, "rt full: ST%03X - this room cannot be lit by rays (%d polygons) - only what is alive is%c", (unsigned)J->room, J->tot, 10);
                RF.unset |= fresh; RF.gen = s_lmGen; RF.sig = R.roomSig; RF.ready = 0; RF.nTx = 0; return 0;      /* 28.12.2026: the first tick of the room it can be lit in puts its map to the set, not only its very first tick */
            }
            rt_barrier(CS, VK_ACCESS_SHADER_READ_BIT, TR, VK_ACCESS_TRANSFER_WRITE_BIT);
            rt_upload(RF.poly.b, 0, RF.P.data(), RF.P.size() * sizeof(RtPoly)); rt_upload(RF.lists.b, 0, RF.Ls.data(), RF.Ls.size() * 4u);
            const uint64_t th = rtf_hash(1469598103934665603ull, RF.Tx.data(), RF.Tx.size() * 4u);
            if (th != RF.tx) { RF.tx = th; rt_upload(RF.texl.b, 0, RF.Tx.data(), RF.Tx.size() * 4u); }
            rt_barrier(TR, VK_ACCESS_TRANSFER_WRITE_BIT, CS, VK_ACCESS_SHADER_READ_BIT);
            RS.kind = 0;
            if (fresh || RF.unset) RF.born = GetTickCount64(); else if (GetTickCount64() - RF.born < 700ull) RF.ready = 0; else RF.relay = 1;      /* the room still comes up - its light is counted from the start */
        } else if (mvd && RF.nTx > 0) {
            for (int id = 1; id < RF.nP && id < (int)s_rtfSeen.size(); id++) if (s_rtfSeen[(size_t)id].n) RF.P[(size_t)id].v[3][3] = (float)s_rtfSeen[(size_t)id].mv;
            rt_barrier(CS, VK_ACCESS_SHADER_READ_BIT, TR, VK_ACCESS_TRANSFER_WRITE_BIT); rt_upload(RF.poly.b, 0, RF.P.data(), RF.P.size() * sizeof(RtPoly)); rt_barrier(TR, VK_ACCESS_TRANSFER_WRITE_BIT, CS, VK_ACCESS_SHADER_READ_BIT);
        }
        RF.sig = R.roomSig;
    }
    if (RF.nTx <= 0) return 0;
    if (RF.lamps != R.lampRoom) { RF.lamps = R.lampRoom; if (rtf_keep() && RF.ready && !fresh && !RF.unset && GetTickCount64() - RF.born >= 700ull) { RF.relay = 1; std::fprintf(stderr, "rt full: ST%03X, picture %ld - another table of the lamps%c", (unsigned)J->room, R.frames, 10); } else RF.ready = 0; }      /* another table of lamps (not one that moves or goes out: those are U_LMLM) */
    if (fresh || RF.unset) {
        RF.unset = 0; RF.gen = s_lmGen; RF.ready = 0; RF.cur = (RF.cur + 1) & 3; RF.shade = rtf_shade_mean();
        {   static int lg = -1; if (lg < 0) { const char* e = getenv("DC_RT_FULL_LOG"); lg = (e && *e == '1') ? 1 : 0; }      /* the tests: the lamps of the room */
            if (lg) { std::fprintf(stderr, "rt full: ST%03X - ambient %.3f %.3f %.3f, %d directional, shadow %.2f, painted %.2f%c", (unsigned)J->room, J->amb[0], J->amb[1], J->amb[2], J->ndir, J->shadow, J->painted, 10);
                for (int d = 0; d < J->ndir && d < 2; d++) { const float* q = J->dir[d]; std::fprintf(stderr, "rt full:   directional %d colour %.3f %.3f %.3f x %.3f%c", d, q[0], q[1], q[2], sqrtf(q[3] * q[3] + q[4] * q[4] + q[5] * q[5]), 10); }
                for (int b = 0; b < J->nb && b < LM_FIXMAX; b++) { const LmFix& F = J->fx[b]; std::fprintf(stderr, "rt full:   lamp %d kind %d at %.0f %.0f %.0f reach %.0f colour %.3f %.3f %.3f area %.0f x %.0f angle %.0f soft %.0f capsule %.0f box %.0f %.0f %.0f .. %.0f %.0f %.0f%c", b, F.kind, F.c[0], F.c[1], F.c[2], F.R, F.N[0], F.N[1], F.N[2], F.area[0], F.area[1], F.ang[0], F.soft, F.hl, F.b[0], F.b[1], F.b[2], F.b[3], F.b[4], F.b[5], 10); } } }
        VkDescriptorImageInfo ii{ s_lmSampL, s_lmView[0], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL }; VkWriteDescriptorSet wr{ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        wr.dstSet = RF.ds[RF.cur]; wr.dstBinding = 9; wr.descriptorCount = 1; wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; wr.pImageInfo = &ii;
        vkUpdateDescriptorSets(C->device, 1, &wr, 0, nullptr);
    }
    return 1;
}
/* a check (DC_RT_FULL_SAVE=<prefix>): the polygons, the tone and the three maps of the light to a file, 300 frames after the entry */
static void rtf_save(int room) {
    static const char* pre = nullptr; static int asked = 0; if (!asked) { asked = 1; pre = getenv("DC_RT_FULL_SAVE"); }
    if (!pre || !*pre) return;
    const VkDeviceSize tb = (VkDeviceSize)RTF_TONES * 16u, im = (VkDeviceSize)RTF_AW * RTF_AH * 8u;
    if (RF.svSt == 1 && R.frames >= RF.svAt) {
        if (!RF.sv) makeBuf(tb + im * 3u, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &RF.sv, &RF.svMem, &RF.svMap);
        if (!RF.sv || !RF.svMap) { RF.svSt = 0; return; }
        rt_barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        const VkBufferCopy c1{ 0, 0, tb }; vkCmdCopyBuffer(s_cmd, RF.tone.b, RF.sv, 1, &c1);
        const int which[3] = { 0, 2, 3 };
        for (int i = 0; i < 3; i++) { VkBufferImageCopy c{}; c.bufferOffset = tb + im * (VkDeviceSize)i; c.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; c.imageExtent = { RTF_AW, RTF_AH, 1 }; vkCmdCopyImageToBuffer(s_cmd, RF.aImg[which[i]], VK_IMAGE_LAYOUT_GENERAL, RF.sv, 1, &c); }
        RF.svSt = 2; RF.svAt = R.frames + 8;
    } else if (RF.svSt == 2 && R.frames >= RF.svAt) {
        RF.svSt = 0; char p[600]; snprintf(p, sizeof p, "%s_ST%03X.bin", pre, (unsigned)room); FILE* f = fopen(p, "wb"); if (!f) return;
        const int32_t h[8] = { room, RF.nP, RF.nTx, RTF_AW, RTF_AH, RF.nG, RTF_TONES, 0 }; fwrite(h, 4, 8, f); fwrite(RF.P.data(), sizeof(RtPoly), (size_t)RF.nP, f); fwrite(RF.Tx.data(), 4, RF.Tx.size(), f); fwrite(RF.svMap, 1, (size_t)(tb + im * 3u), f); { const int32_t m[2] = { s_lmKeep.size() >= (size_t)s_lmKeepW * s_lmKeepH * 4u ? s_lmKeepW : 0, s_lmKeepH }; fwrite(m, 4, 2, f); if (m[0] > 0) fwrite(s_lmKeep.data(), 8, (size_t)s_lmKeepW * s_lmKeepH, f); }
        fclose(f);
        std::fprintf(stderr, "rt full: ST%03X - the points saved to %s%c", (unsigned)room, p, 10);
    }
}
extern "C" float g_dc_rt_try[8];
/* DC_RT_FULL_LOG=1: what makes the light be counted anew */
static void rtf_why(const float* lm) {
    static int on = -1; static float was[128]; static unsigned soft = 0; static uint64_t room = 0; static long n = 0; if (on < 0) { const char* e = getenv("DC_RT_FULL_LOG"); on = (e && *e == '1') ? 1 : 0; }
    if (!on) return;
    char t[400]; int k = 0; t[0] = 0;
    if (soft != dc_rt_room_soft()) k += snprintf(t + k, sizeof t - k, " a piece of the room;");
    if (room != R.lampRoom) k += snprintf(t + k, sizeof t - k, " the table of the lamps;");
    for (int b = 0; b < 32 && k < 340; b++) if (memcmp(lm + b * 4, was + b * 4, 16)) k += snprintf(t + k, sizeof t - k, " lamp %d x%.2f at %.0f %.0f %.0f;", b, lm[b * 4 + 3], lm[b * 4], lm[b * 4 + 1], lm[b * 4 + 2]);
    memcpy(was, lm, sizeof was); soft = dc_rt_room_soft(); room = R.lampRoom;
    if (n++ < 400) std::fprintf(stderr, "rt full: frame %ld - counted anew after %d ways:%s%c", R.frames, RF.ways, t, 10);
}
/* 27.12.2026. New polygons come (the script puts up a piece, the next ring of a shaft): the light of all the points is counted anew in that very tick, and what the walls throw changed in one picture - in the lift with Tom (ST60F) by a tenth over the whole floor, when the
 * station came up. Now what was shown before goes over to the new light in DC_RT_FADE ms (450); at a cut of the picture - at once. 0 - at once always, as before. The part of the old light that is still in the picture: */
static float rtf_fade(void) {
    static float ms = -1.f; if (ms < 0.f) ms = rt_envf("DC_RT_FADE", 450.f, 0.f, 5000.f);
    if (!RF.fadeAt) return 0.f;
    const float x = ms > 0.f ? 1.f - (float)(GetTickCount64() - RF.fadeAt) / ms : 0.f; if (!(x > 0.f)) { RF.fadeAt = 0; return 0.f; }
    return x * x * (3.f - 2.f * x);
}
static void rtf_fade_cut(void) {                     /* the camera has gone elsewhere: nothing of the old light */
    const float* V = s_shUboMap + 260; float* W = RF.fadeEye; float d = 0.f, c = 0.f; for (int r = 0; r < 3; r++) { const float x = V[r * 4 + 3] - W[r * 4 + 3]; d += x * x; c += V[r * 4 + 2] * W[r * 4 + 2]; }
    if (d > 500.f * 500.f || c < 0.93f) RF.fadeAt = 0;
    memcpy(W, V, 48);
}
/* the pieces of the work: all of them on the points of RF.Tx, in groups of 64 */
static uint32_t rtl_groups(void) { return (uint32_t)(RF.nTx + 63) / 64u; }
static void rtl_lamps(const LmMap* J, int baked, int n) { RtfPc q = rtf_pc(J); q.a[0] = 0; q.a[1] = RF.nTx; q.a[2] = n; q.d[0] = baked ? 1.f : 0.f; q.d[1] = 0.f; rtf_pass(RF.pA, q, rtl_groups(), 1); }
static void rtl_ways(const LmMap* J, int n, float w, int first, float how, uint32_t at, uint32_t gn) {      /* the points of the groups at .. at + gn look around by n ways; how: 0 - as the mean, 1 - n more to the mean there is, 2 - the few fixed ways */
    RtfPc q = rtf_pc(J); q.a[0] = 1; q.a[1] = RF.nTx; q.a[2] = n; q.b[1] = w; q.b[2] = (float)(first & 0xFFFF); q.b[3] = RF.scale; q.d[0] = how; q.d[1] = (float)(at * 64u); rtf_pass(RF.pA, q, gn, 1);
}
static void rtl_held(const LmMap* J, int what) { RtfPc q = rtf_pc(J); q.a[0] = what; q.a[1] = RF.nTx; q.b[1] = 0.5f; rtf_pass(RF.pA, q, rtl_groups(), 1); }
static void rtl_smooth(const LmMap* J, int sums) {
    const VkPipelineStageFlags CS = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, TR = VK_PIPELINE_STAGE_TRANSFER_BIT;
    if (sums) { rt_barrier(CS, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, TR, VK_ACCESS_TRANSFER_WRITE_BIT); vkCmdFillBuffer(s_cmd, RF.sums.b, 0, (VkDeviceSize)(RF.nG + 1) * 80u, 0u); rt_barrier(TR, VK_ACCESS_TRANSFER_WRITE_BIT, CS, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT); }
    RtfPc q = rtf_pc(J); q.a[0] = 2; q.a[1] = RF.nTx; q.a[2] = sums; rtf_pass(RF.pA, q, rtl_groups(), 1);
}
static void rtl_tone(const LmMap* J, int how) {      /* 1 - by the light of the points, 2 - the strength of the thrown light stays */
    RtfPc q = rtf_pc(J); q.a[0] = 3; q.a[1] = RF.nG; q.a[2] = how;
    q.b[1] = s_rtfCfg.fillLo; q.b[2] = s_rtfCfg.fillHi; q.b[3] = RF.shade; rtf_pass(RF.pA, q, (uint32_t)(RF.nG + 63) / 64u, 1); q.a[0] = 4; q.a[1] = RF.nP; q.d[0] = s_rtfCfg.free ? 0.f : std::max(0.f, std::min(1.f, J->painted)); rtf_pass(RF.pA, q, (uint32_t)(RF.nP + 63) / 64u, 1);
    if (s_rtfCfg.seam > 0.f) { q.a[0] = 6; rtf_pass(RF.pA, q, (uint32_t)(RF.nP + 63) / 64u, 1); }      /* the steps of his map between flat neighbours: by the light as it is baked */
}
static void rtl_whole(const LmMap* J) { RtfPc q = rtf_pc(J); q.a[0] = 5; q.a[1] = RF.nTx; rtf_pass(RF.pA, q, rtl_groups(), 1); }
static void rtl_lit(const LmMap* J, int n) { rtl_lamps(J, 0, n); rtl_smooth(J, 0); }      /* the lamps as they are now; the points inside other things take the light of those near by at once - the ways look at them next */
static int rtl_lfew(const LmMap* J) { return (long long)RF.nTx * std::max(1, J->nb) < 1500000 ? 16 : s_rtfCfg.lrays; }
/* 29.12.2026, evening. His words (the chase of ST611, the boat): "in the chase everything lags somehow". While a piece of the room moves the light of all its points was counted in the frame of the tick: 5 .. 9 ms of an RTX 4080 there and 1 ms in each of the
 * pictures between two ticks - thirty times a second one picture came late. Now the ways of a tick are looked along over all the pictures of that tick, a part of the points in each, and the light is changed over when the last part is done: the pieces come to
 * the places of that tick just then. As many parts as the tick before had pictures; what is left when the next tick comes is done at once. The same light, the same ways. DC_RT_SLICE=0 - all in the frame of the tick, as before */
static int rtf_slices(void) {
    static int on = -1;
    if (on < 0) { const char* e = getenv("DC_RT_SLICE"); on = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt full: the light that comes with every tick is counted over the pictures of that tick: %s (DC_RT_SLICE=0 - in its first picture, as before)%c", on ? "on" : "off", 10); }
    return on;
}
static int rtl_end(const LmMap* J) {                 /* all the points have their ways; 1 - more work has come out of it */
    const int lf = rtl_lfew(J);
    if (RS.kind == 1) {
        rtl_held(J, 8); if (RS.last) { rtl_held(J, 9); if (lf < 16) rtl_lamps(J, 0, 16); }
        rtl_smooth(J, 0); rtl_whole(J); RS.kind = 0; return 0;
    }
    if (RS.kind == 2) {
        rtl_smooth(J, RF.toneOn); if (RF.toneOn) rtl_tone(J, 1); rtl_whole(J);
        if (RS.more) RF.left -= RS.n; else RF.ways += RS.n;
        if (RS.more ? RF.left <= 0 || RF.left == s_rtfCfg.most : RF.ways >= s_rtfCfg.most || RF.ways >= RF.restAt) {      /* it is exact, or twice as exact as the last time: what the few ways give for this very light */
            RF.restAt = 0; if (lf < 16) rtl_lit(J, lf);
            RS.kind = 3; RS.at = 0; RS.n = s_rtfCfg.move; RS.w = 1.f; RS.first = 0; RS.how = 2.f; return 1;
        }
        RS.kind = 0; return 0;
    }
    rtl_held(J, 9); if (lf < 16) rtl_lit(J, 16);
    RF.restAt = RF.ways * 2; RS.kind = 0; return 0;
}
static void rtl_go(const LmMap* J, int between, int all) {      /* a part of the work of this tick, for one picture */
    const uint32_t gt = rtl_groups(), u = 2u * (uint32_t)RS.was + 1u; const int cut = !all && RS.was > 0 && rtf_slices();
    while (RS.kind) {
        const uint32_t left = gt - RS.at, gn = cut ? std::min(left, (gt * (between ? 2u : 1u) + u - 1u) / u) : left;
        if (gn) rtl_ways(J, RS.n, RS.w, RS.first, RS.how, RS.at, gn);
        RS.at += gn; if (RS.at < gt) return;
        rtl_end(J); if (cut) return;
    }
}
/* a picture between two ticks: its part of the work */
static void rtf_more(void) { RS.btw++; if (RS.kind && s_lmCur && RF.ready && RF.nTx > 0) rtl_go(s_lmCur, 1, 0); }
/* the light on these points, after the structures of this frame */
static void rtf_light(void) {
    const LmMap* J = s_lmCur; const VkPipelineStageFlags CS = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, TR = VK_PIPELINE_STAGE_TRANSFER_BIT;
    const float* lm = s_shUboMap + SH_UBO_LMLM; int moved = 0;
    for (int b = 0; b < 32; b++) if (lm[b * 4] != 0.f || lm[b * 4 + 1] != 0.f || lm[b * 4 + 2] != 0.f || lm[b * 4 + 3] != 1.f) moved = 1;
    uint64_t key = rtf_hash(R.lampRoom ^ ((uint64_t)dc_rt_room_soft() << 17), lm, 128 * sizeof(float));
    if (g_dc_rt_try[7] >= 2000.f) key ^= (uint64_t)(int)g_dc_rt_try[7] * 0x9E3779B97F4A7C15ull;      /* a check: as if something had moved */
    RtfPc c = rtf_pc(J); const uint32_t gt = (uint32_t)(RF.nTx + 63) / 64u;
    const int lfew = (long long)RF.nTx * std::max(1, J->nb) < 1500000 ? 16 : s_rtfCfg.lrays;
    auto lamps = [&](int baked, int n = 16) { rtl_lamps(J, baked, n); };
    auto paths = [&](int n, float w, int first, int more = 0) { rtl_ways(J, n, w, first, more ? 1.f : 0.f, 0, gt); };
    auto few = [&]() { rtl_ways(J, s_rtfCfg.move, 1.f, 0, 2.f, 0, gt); };      /* the few fixed ways ... */
    auto held = [&](int what) { rtl_held(J, what); };      /* ... 9 - as they are at rest, 7 - the exact light less that, 8 - the light while something moves */
    auto smooth = [&](int sums) { rtl_smooth(J, sums); };
    auto tone = [&](int how) { rtl_tone(J, how); };
    auto lit = [&](int n) { rtl_lit(J, n); };
    auto rest = [&]() { RF.restAt = 0; if (lfew < 16) lit(lfew); few(); held(9); if (lfew < 16) lit(16); };      /* what the few ways give for the light as it is - by the lamps of as few rays as while something moves */
    auto fade = [&](int what) { RtfPc q = c; q.a[0] = what; q.a[1] = RF.nTx; q.b[2] = rtf_fade(); rtf_pass(RF.pA, q, gt, 1); };      /* 27.12.2026: 10 - what was shown is kept, 11 - less the new light */
    rtf_fade_cut();
    auto whole = [&]() { rtl_whole(J); };
    RS.was = RS.btw; RS.btw = 0;
    /* 24.12.2026: Partial takes this light for the characters alone. What always moves in a room (a fan, an engine that runs) had all of it counted in every tick: there - once in DC_RT_PART_EVERY ticks; a lamp - at once */
    static int every = 0; if (!every) every = (int)rt_envf("DC_RT_PART_EVERY", 4.f, 1.f, 60.f);
    const uint64_t lk = rtf_hash(R.lampRoom, lm, 128 * sizeof(float)); int wait = 0;
    if (rtf_part() && RF.ready && !RF.relay && lk == RF.lk && (key != RF.key || RF.settle > 0)) { if (++RF.idle < every) wait = 1; else RF.idle = 0; } else RF.idle = 1000;
    RF.lk = lk;
    if (wait) { }
    else if (!RF.ready) {
        RS.kind = 0;
        const VkImageLayout GE = VK_IMAGE_LAYOUT_GENERAL; VkClearColorValue cc{}; const VkImageSubresourceRange sr{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        RF.fadeAt = 0; for (int i = 0; i < 8; i++) rt_barrier_img(RF.aImg[i], RF.aFresh ? VK_IMAGE_LAYOUT_UNDEFINED : GE, GE, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, CS, TR, 1);
        RF.aFresh = 0;
        for (int i = 0; i < 8; i++) vkCmdClearColorImage(s_cmd, RF.aImg[i], GE, &cc, 1, &sr);
        {   const float one[8] = { 1.f, 1.f, 1.f, 1.f, c.c[0], c.c[1], c.c[2], s_rtfCfg.free ? 0.f : 1.f }; vkCmdUpdateBuffer(s_cmd, RF.tone.b, (VkDeviceSize)RTF_FILL * 16u, 32, one); }      /* the fill until it is known: the thrown light as it is, the ambient of his look */
        rt_barrier(TR, VK_ACCESS_TRANSFER_WRITE_BIT, CS, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
        /* the lamps as they are baked: the tone is taken against his map */
        const int n = s_rtfCfg.warm;
        lamps(1);
        if (s_rtfCfg.free) { for (int i = 0; i < 2; i++) { paths(n / 2, 1.f, i * n / 2); smooth(i ? 3 : 0); } tone(0); smooth(3); tone(5); }      /* first by the lamps and what glows alone: how much of the ambient the room needs */
        for (int i = 0; i < 3; i++) { paths(n, 1.f, i * n); smooth(i == 2); }
        if (!moved) rest();
        tone(0); smooth(1); tone(1); smooth(1); tone(1);                 /* first by the tones of the groups; then by the light of the points with the tone of their corners; and with the steps between them */
        if (moved) { lamps(0); for (int i = 0; i < 2; i++) { paths(n, 1.f, i * n); smooth(0); } rest(); smooth(0); }
        whole();
        RF.ready = 1; RF.ways = n; RF.left = 0; RF.toneOn = !moved; RF.key = key; RF.relay = RF.settle = 0; RF.svSt = 1; RF.svAt = R.frames + 90;
        static const char* dump = nullptr; static int asked = 0; if (!asked) { asked = 1; dump = getenv("DC_RT_FULL_DUMP"); }
        if (dump && *dump) {
            if (!RF.back) makeBuf((VkDeviceSize)RTF_GRP * 96u + 32u, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &RF.back, &RF.backMem, &RF.backMap);
            if (RF.back && RF.backMap) {
                rt_barrier(CS, VK_ACCESS_SHADER_WRITE_BIT, TR, VK_ACCESS_TRANSFER_READ_BIT);
                const VkBufferCopy c1{ 0, 0, (VkDeviceSize)RF.nG * 80u }, c2{ (VkDeviceSize)RF.nP * 64u, (VkDeviceSize)RTF_GRP * 80u, (VkDeviceSize)RF.nG * 16u }, c3{ (VkDeviceSize)RTF_FILL * 16u, (VkDeviceSize)RTF_GRP * 80u + (VkDeviceSize)RF.nG * 16u, 32u };
                vkCmdCopyBuffer(s_cmd, RF.sums.b, RF.back, 1, &c1); vkCmdCopyBuffer(s_cmd, RF.tone.b, RF.back, 1, &c2); vkCmdCopyBuffer(s_cmd, RF.tone.b, RF.back, 1, &c3); RF.backAt = R.frames + 8; RF.backG = RF.nG; RF.backRoom = J->room;
            }
        }
    } else if (RF.backAt && R.frames >= RF.backAt) {      /* a tick later: the sums have come */
        RF.backAt = 0; const char* dn = getenv("DC_RT_FULL_DUMP"); FILE* f = dn ? fopen(dn, "a") : nullptr;
        const uint32_t* su = (const uint32_t*)RF.backMap; const float* tn = (const float*)((const char*)RF.backMap + (size_t)RTF_GRP * 80u);
        if (f) { for (int g = 0; g < RF.backG && g < (int)RF.gInfo.size(); g++) { const auto& q = RF.gInfo[(size_t)g]; const uint32_t* s = su + g * 20; const double ar = (double)q.area * 100.0 * 1024.0;
                 std::fprintf(f, "ST%03X %3d %08X side %d paint %06X area %7.2f his %.3f %.3f %.3f lamps %.3f %.3f %.3f thrown %.3f %.3f %.3f file %d %.3f %.3f %.3f tone %.3f %.3f %.3f fill %.3f rest %.3f level %.3f %.3f %.3f open %.3f%c", (unsigned)RF.backRoom, g, q.mat, q.side, q.paint, q.area,
                              s[0] / ar, s[1] / ar, s[2] / ar, s[3] / ar, s[4] / ar, s[5] / ar, s[6] / ar, s[7] / ar, s[8] / ar, q.has, q.k[0], q.k[1], q.k[2], tn[g * 4], tn[g * 4 + 1], tn[g * 4 + 2], tn[RF.backG * 4], tn[RF.backG * 4 + 3], tn[RF.backG * 4 + 4], tn[RF.backG * 4 + 5], tn[RF.backG * 4 + 6], s[9] / ar, 10); } fclose(f); }
    } else if (RF.relay) {                           /* polygons came that were not here: their points have no light yet */
        const int n = s_rtfCfg.warm; RF.relay = RF.settle = 0; RS.kind = 0; fade(10);
        lamps(1); for (int i = 0; i < 3; i++) { paths(n, 1.f, i * n); smooth(i == 2 && RF.unknown); } tone(RF.unknown ? 3 : 2);      /* the tone and its steps - by the lamps as they are baked */
        if (moved) { lamps(0); for (int i = 0; i < 2; i++) { paths(n, 1.f, i * n); smooth(0); } }
        rest(); smooth(0); fade(11); RF.fadeAt = GetTickCount64(); whole(); RF.ways = n; RF.left = 0; RF.toneOn = 0; RF.key = key; RF.svSt = 1; RF.svAt = R.frames + 90;
    } else if (key != RF.key || RF.settle > 0) {     /* something moves; then a few ticks more of the same: nothing of the light before is left */
        if (RS.kind == 1) rtl_go(J, 0, 1);           /* what the tick before has left */
        RS.kind = 0; const int ch = key != RF.key; if (ch && RF.settle <= 0) held(7);
        RF.settle = ch ? 5 : RF.settle - 1;
        if (ch) rtf_why(lm);
        RF.key = key; RF.toneOn = 0; RF.ways = std::max(RF.ways, std::min(s_rtfCfg.most, 384)); RF.left = 2 * s_rtfCfg.most;      /* with what is held the light is about as exact as before; two rounds more of all the ways take what it missed */
        if (ch) lit(lfew);
        RS.kind = 1; RS.last = !RF.settle; RS.at = 0; RS.n = s_rtfCfg.move; RS.w = 1.f; RS.first = 0; RS.how = 2.f; rtl_go(J, 0, 0);
    } else if (RS.kind || RF.ways < s_rtfCfg.most || RF.left > 0) {
        if (!RS.kind) {
            const int more = RF.ways >= s_rtfCfg.most, st = s_rtfCfg.step;
            RS.kind = 2; RS.more = more; RS.n = st; RS.w = (float)st / (float)(RF.ways + st); RS.first = more ? (2 * s_rtfCfg.most - RF.left) % s_rtfCfg.most : RF.ways; RS.how = 1.f; RS.at = 0;
        }
        rtl_go(J, 0, 0);
    }
    rtf_save(J->room);
    {   static int lg = -1; if (lg < 0) { const char* e = getenv("DC_RT_FULL_LOG"); lg = (e && *e == '1') ? 1 : 0; }      /* the tests: the exposure of the room */
        static VkBuffer xb = VK_NULL_HANDLE; static VkDeviceMemory xm = VK_NULL_HANDLE; static void* xp = nullptr; static long at = 0; static int room = -1;
        if (lg && !xb) makeBuf(64, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &xb, &xm, &xp);
        if (lg && xb && at && R.frames >= at) { const float* x = (const float*)xp; at = 0; std::fprintf(stderr, "rt full: ST%03X - the exposure %.3f, the mean light %.4f %.4f %.4f, the share of the ambient %.2f%c", (unsigned)room, x[0], x[4], x[5], x[6], x[7], 10); }
        static long nx = 0; if (lg && xb && (room != J->room || (!at && R.frames >= nx))) { nx = R.frames + 90; room = J->room; at = R.frames + 8; const VkBufferCopy cp{ (VkDeviceSize)RTF_FILL * 16u, 0, 32u }; rt_barrier(CS, VK_ACCESS_SHADER_WRITE_BIT, TR, VK_ACCESS_TRANSFER_READ_BIT); vkCmdCopyBuffer(s_cmd, RF.tone.b, xb, 1, &cp); } }
    if (s_rtfCfg.free) {                             /* the exposure - to the shaders of the characters and the reflections (T.kc.w) */
        const VkBufferCopy cp[2] = { { (VkDeviceSize)RTF_FILL * 16u, offsetof(RtChr, kc) + 12u, 4u }, { (VkDeviceSize)RTF_FILL * 16u + 28u, offsetof(RtChr, dc) + 12u, 4u } };      /* 24.12.2026: and the share of the ambient (dc_rt_fill.comp) */
        rt_barrier(CS, VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_SHADER_READ_BIT, TR, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT); vkCmdCopyBuffer(s_cmd, RF.tone.b, R.lamps.b, 2, cp); rt_barrier(TR, VK_ACCESS_TRANSFER_WRITE_BIT, CS, VK_ACCESS_SHADER_READ_BIT);
        if (rtf_part()) {                            /* ... and to the raster (dc_raster.frag rlChrLit) */
            const VkPipelineStageFlags FS = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT; const VkImageLayout RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, TD = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            rt_barrier_img(RF.xImg, VK_IMAGE_LAYOUT_UNDEFINED, TD, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, FS, TR, 1);
            VkBufferImageCopy x{}; x.bufferOffset = (VkDeviceSize)RTF_FILL * 16u; x.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; x.imageExtent = { 1, 1, 1 }; vkCmdCopyBufferToImage(s_cmd, RF.tone.b, RF.xImg, TD, 1, &x);
            rt_barrier_img(RF.xImg, TD, RO, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, TR, FS, 1); RF.xFresh = 0;
        }
    }
}
/* a check: with DC_RT_FULL_SAVE and the port's gfx_rt i 7 v 1000 - what is counted for the points of one picture, to <prefix>_scr.bin */
static void rtf_scr_save(int w, int h) {
    static const char* pre = nullptr; static int asked = 0, st = 0; static long long at = 0; static VkBuffer bf = VK_NULL_HANDLE; static VkDeviceMemory bm = VK_NULL_HANDLE; static void* mp = nullptr; static VkDeviceSize cap = 0; static int sw = 0, sh_ = 0;
    if (!asked) { asked = 1; pre = getenv("DC_RT_FULL_SAVE"); }
    if (!pre || !*pre) return;
    const VkDeviceSize n = (VkDeviceSize)w * h;
    if (st == 0 && g_dc_rt_try[7] >= 1.f) {
        g_dc_rt_try[7] = -1.f; RF.svSt = 1; RF.svAt = 0;
        if (!cap) { cap = n * 32u + 256u; makeBuf(cap, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &bf, &bm, &mp); }
        if (!bf || !mp || n * 32u + 256u > cap) return;
        rt_barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        VkDeviceSize o = 256u; const VkDeviceSize sz[3] = { 8, 16, 8 };
        for (int i = 0; i < 3; i++) { VkBufferImageCopy c{}; c.bufferOffset = o; c.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; c.imageExtent = { (uint32_t)w, (uint32_t)h, 1 }; vkCmdCopyImageToBuffer(s_cmd, RF.eImg[i], VK_IMAGE_LAYOUT_GENERAL, bf, 1, &c); o += n * sz[i]; }
        const VkBufferCopy c1{ 0, 0, 256u }; (void)c1; sw = w; sh_ = h; st = 1; at = R.frames + 8;
    } else if (st == 1 && R.frames >= at) {
        st = 0; char p[600]; snprintf(p, sizeof p, "%s_scr.bin", pre); FILE* f = fopen(p, "wb"); if (!f) return;
        const int32_t hd[2] = { sw, sh_ }; fwrite(hd, 4, 2, f); fwrite((const char*)mp + 256, 1, (size_t)sw * sh_ * 32u, f); fclose(f); std::fprintf(stderr, "rt full: the points of the picture saved to %s (%d x %d)%c", p, sw, sh_, 10);
    }
}
/* r82: the light at a quarter of the points (dc_rt_scale.glsl): 1 - yes, 0 - at every one; -1 - DC_RT_SCALE. The port of the tests: gfx_rt "scale" */
extern "C" { int g_dc_rt_scale = -1; }
static int rtf_scaled(void) { static int v = -1; if (v < 0) v = rt_envf("DC_RT_SCALE", 1.f, 0.f, 1.f) > 0.5f; return (g_dc_rt_scale >= 0 ? g_dc_rt_scale : v) && RF.pM && s_rtfCfg.free; }
/* DC_RT_SPLIT: how many points of the last picture had rays of their own beside the quarter */
static void rtf_count(int w, int h) {
    static VkBuffer b = VK_NULL_HANDLE; static VkDeviceMemory m = VK_NULL_HANDLE; static void* p = nullptr; static long at = 0; static double sum = 0.0; static int n = 0;
    if (!rt_split_at()) return;
    if (!b) makeBuf(64, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &b, &m, &p);
    if (!b || !p) return;
    if (at && R.frames >= at) { at = 0; sum += (double)*(const uint32_t*)p / ((double)w * h); if (++n == 12) { std::fprintf(stderr, "rt scale: rays of their own at %.1f of 100 points beside the quarter%c", sum / n * 100.0, 10); sum = 0.0; n = 0; } }
    else if (!at) { at = R.frames + 8; const VkBufferCopy c{ 0, 0, 4u }; rt_barrier(VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_READ_BIT); vkCmdCopyBuffer(s_cmd, RF.list.b, b, 1, &c); }
}
/* the whole light of every point of the picture (the points are ready): in every shown frame */
static void rtf_screen(int w, int h) {
    const VkImageLayout GE = VK_IMAGE_LAYOUT_GENERAL, RO = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, UN = VK_IMAGE_LAYOUT_UNDEFINED;
    const VkPipelineStageFlags CS = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, FS = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    for (int i = 0; i < 3; i++) rt_barrier_img(RF.eImg[i], i < 2 && RF.eInit ? GE : UN, GE, 0, VK_ACCESS_SHADER_WRITE_BIT, i == 2 ? FS | CS : CS, CS, 1);      /* the first two keep what they hold: which points are of this picture is told by its number */
    /* 28.12.2026: nothing told a point of this picture from what the memory held before (the number of a picture between 11000 and 15360 is, bit for bit, a half between 0.1 and 1, as the pictures of DLSS hold). The driver of NVIDIA gives empty
     * memory, that is not promised by anything. So the picture is emptied when it is new, and when the numbers begin again; they start at 1 */
    if (!RF.eInit || !(R.frames & 0xFFFFF)) {
        const VkClearColorValue none{}; const VkImageSubresourceRange all{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        rt_barrier_img(RF.eImg[1], GE, GE, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, CS, VK_PIPELINE_STAGE_TRANSFER_BIT, 1);
        vkCmdClearColorImage(s_cmd, RF.eImg[1], GE, &none, 1, &all);
        rt_barrier_img(RF.eImg[1], GE, GE, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, CS, 1);
    }
    RF.eFresh = 0; RF.eInit = 1;
    static int ownT = -1; if (ownT < 0) { const char* e = getenv("DC_RT_OWN_THING"); ownT = (e && *e == '0') ? 0 : 1; std::fprintf(stderr, "rt full: a point the picture has without a number in the map is of a thing, not of the wall it lies on: %s (DC_RT_OWN_THING=0 - the nearest polygon, as before)%c", ownT ? "on" : "off", 10); }
    RtfPc c = rtf_pc(s_lmCur); c.a[0] = std::min(s_rtfCfg.rays, 255) | (ownT ? 256 : 0); c.a[1] = s_rtfCfg.body; c.a[2] = s_rtfCfg.thing; c.b[3] = s_rtfCfg.reach; c.d[1] = RF.scale;
    const uint32_t gx = (uint32_t)(w + 7) / 8u, gy = (uint32_t)(h + 7) / 8u;
    if (rtf_scaled()) {
        static float step = -1.f; if (step < 0.f) step = rt_envf("DC_RT_SCALE_STEP", 2.f, 0.f, 100.f) * 0.01f;
        static int said = 0; if (!said++) std::fprintf(stderr, "rt full: the light of the picture is counted at a quarter of its points and at the edges of the shadows (DC_RT_SCALE)%c", 10);
        const VkPipelineStageFlags TR = VK_PIPELINE_STAGE_TRANSFER_BIT, DI = VK_PIPELINE_STAGE_DRAW_INDIRECT_BIT; const uint32_t cx = (uint32_t)((w + 1) / 2 + 7) / 8u, cy = (uint32_t)((h + 1) / 2 + 7) / 8u, none[4] = { 0u, 0u, 1u, 1u };
        for (int i = 0; i < 6; i++) rt_barrier_img(RF.cImg[i], UN, GE, 0, VK_ACCESS_SHADER_WRITE_BIT, CS, CS, 1);
        rt_barrier(CS | DI, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT, TR, VK_ACCESS_TRANSFER_WRITE_BIT); vkCmdUpdateBuffer(s_cmd, RF.list.b, 0, sizeof none, none);
        rt_barrier(TR, VK_ACCESS_TRANSFER_WRITE_BIT, CS, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
        const int sp = rt_split_at(); RtfPc q = c; q.b[2] = step; q.b[1] = 1.f; q.d[2] = (float)(1 + (R.frames & 0xFFFFF)); rtf_pass(RF.pE, q, cx, cy); if (sp == 3) pp_ts(30);
        for (int i = 1; i <= 4; i++) { q.b[1] = (float)i; rtf_pass(RF.pM, q, i < 4 ? cx : 1u, i < 4 ? cy : 1u); if ((i == 1 && sp == 4) || (i == 4 && sp == 5)) pp_ts(30); }
        rt_barrier(CS, VK_ACCESS_SHADER_WRITE_BIT, CS | DI, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_INDIRECT_COMMAND_READ_BIT);
        q.b[1] = 2.f; vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_COMPUTE, RF.pE); vkCmdPushConstants(s_cmd, RF.pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof q, &q); ptvk_mark(s_cmd, "Full: the points of the list"); vkCmdDispatchIndirect(s_cmd, RF.list.b, 4u);
        rt_barrier(CS, VK_ACCESS_SHADER_WRITE_BIT, CS, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
        if (sp == 2 || sp >= 6) pp_ts(30);
        static int show = -1; if (show < 0) { const char* e = getenv("DC_RT_SCALE_SHOW"); show = (e && *e == '1') ? 1 : 0; }
        q.b[1] = 1.f; q.b[2] = rtf_fade(); if (show) q.b[3] = -1.f; rtf_pass(RF.pC, q, gx, gy); rtf_count(w, h);
    } else {
        rtf_pass(RF.pE, c, gx, gy);
        if (rt_split_at() == 2) pp_ts(30);
        c.b[2] = rtf_fade(); rtf_pass(RF.pC, c, gx, gy);
    }
    rtf_scr_save(w, h);
    rt_barrier_img(RF.eImg[2], GE, RO, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, CS, FS, 1);
}
