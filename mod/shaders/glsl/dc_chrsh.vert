#version 450
// ⭐ 16.12.2026 ночь: ТЕНИ СТАТИКИ НА ПЕРСОНАЖАХ - глубина грани куба лампы (gpu_vk_raster.cpp cs_record). Вершины - заслоняющие
// комнаты (то же правило, что у запекания lm_bake), в координатах комнаты; матрица грани «комната -> отсечённое» - в константах со
// смещения 64 (как wq.. у dc_shadow.vert; 0..63 - вид и параметры растра, их проход ставит заново)
layout(location = 0) in vec3 pos;
layout(push_constant) uniform PC { layout(offset = 64) mat4 m; } pc;
void main() { gl_Position = pc.m * vec4(pos, 1.0); }
