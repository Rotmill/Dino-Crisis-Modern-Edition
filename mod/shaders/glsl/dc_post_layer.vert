#version 460
#extension GL_ARB_shader_viewport_layer_array : require
/* 20.12.2026: dc_post.vert + sloy massiva iz nomera ekzemplyara (vkCmdDraw firstInstance = sloy).
 * Piramida teney vseh lamp odnim prohodom na uroven (gpu_vk_raster.cpp spf_run_all). */
void main() {
    vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
    gl_Layer = gl_InstanceIndex;
}
