// dc_dl_common.glsl - the way of a point since the frame before, for NVIDIA DLSS (24.12.2026, gpu_vk_dlss.inl)
layout(set = 1, binding = 0, std140) uniform DlB {
    vec4 view;           // the game's screen: left, top, width, height, without the shift of the frame
    vec4 shift;          // xy: what this frame's view is shifted by, zw: its size in points
    vec4 wp;             // the projection of this frame: ofx, ofy, H, H across
    vec4 wq;             // ... of the frame before
    vec4 info;           // x: K of the depth (K / w), y: the rows are pairs of a scene - their pass + 1, z: how many
    vec4 fill[3];        // what stands: the view that is shown -> the view of the frame before
    vec4 row[882];       // what moves by itself: the snapshot's view -> the view of the frame before, 3 a row; zeros - the row goes with what stands
} dl;
#ifndef DL_VERT
layout(set = 1, binding = 1) uniform sampler2D dlZ;
// now, was - a point in the view of this frame and of the one before; how far it was then, in points of this frame
vec2 dlWay(vec3 now, vec3 was) {
    if (was.z < 1.0) return 4.0 * dl.shift.zw;                       // it was behind the eye: off the screen
    const vec2 a = dl.wp.xy + dl.wp.wz * now.xy / now.z, b = dl.wq.xy + dl.wq.wz * was.xy / was.z;
    return (b - a) / dl.view.zw * dl.shift.zw;
}
#endif
