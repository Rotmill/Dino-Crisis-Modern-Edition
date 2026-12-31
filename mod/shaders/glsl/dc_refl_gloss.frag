#version 460
// 21.12.2026 (7) (слот 12, ST113, игрок: «сделай это отражение достаточно достоверным, чтобы оно не глючило и не пропадало
// буквально при малом повороте камеры»): МЯГКИЙ КРАЙ ЗАСЛОНА В ОТРАЖЕНИИ ПОЛА (gpu_vk_raster.cpp fx_refl_gloss).
// R - цель прохода отражения: свет (сложение, альфа 0) за невидимыми заслонами (перевёрнутые куски комнаты пишут только глубину)
// обрезан ровной линией; RU - тот же свет без заслонов. Доля видимого света vis = размытое(R) / размытое(RU) (суммы яркостей,
// уменьшение до четверти, Гаусс в 1/8 разрешения по x, потом по y - доля гладкая сама по себе): где свет ничто не закрывает,
// числитель и знаменатель равны бит в бит, vis = 1 и свет в полу R-овский как был; у края заслона vis плавно идёт от 1 к 0, и свет
// в полу = RU * vis - край мягкий, как на настоящем глянце. Персонажи и всё со своим цветом (альфа 1) - чёткие, как были, и в долю
// не входят (их силуэт свет не размывает).
// pc.a: xy - шаг (тексели источника), z - во сколько раз источник крупнее цели (сборка: доля цели в текселях источника),
//       w - проход: 0 - размытие по a.xy (пары яркостей), 1 - уменьшение R, RU до четверти (пары яркостей), 2 - сборка
//       (RE2, R, RU -> RC), 3 - копия R (-> RC, глянец выключен)
// pc.b: xy - активная область источника (тексели; дальше в образе - чужие кадры другого размера), z - σ в шагах, w - шагов в сторону
// pc.c: xy - активная область R и RU (тексели половины). Цели пишутся целиком: за активной областью - её край.
layout(binding = 0) uniform sampler2D src;    // размытие: RQ / RE; сборка: RE2
layout(binding = 1) uniform sampler2D tR;     // R (уменьшение, сборка, копия)
layout(binding = 2) uniform sampler2D tU;     // RU - весь свет, без заслонов (уменьшение, сборка)
layout(push_constant) uniform PC { vec4 a; vec4 b; vec4 c; } pc;
layout(location = 0) out vec4 o;
float lum(vec3 v) { return v.r + v.g + v.b; }
void main() {
    int kind = int(pc.a.w + 0.5);
    if (kind >= 2) {
        ivec2 p = min(ivec2(gl_FragCoord.xy), max(ivec2(pc.c.xy) - 1, ivec2(0)));
        vec4 r = texelFetch(tR, p, 0);
        if (kind == 3) { o = r; return; }
        vec3 u = texelFetch(tU, p, 0).rgb;
        vec2 q = texture(src, clamp(gl_FragCoord.xy * pc.a.z, vec2(0.5), max(pc.b.xy - 0.5, vec2(0.5))) / vec2(textureSize(src, 0))).rg;
        float vis = q.y > 1e-5 ? clamp(q.x / q.y, 0.0, 1.0) : 1.0;
        float a = clamp(r.a, 0.0, 1.0);
        o = vec4(r.rgb * a + u * vis * (1.0 - a), r.a);
        return;
    }
    if (kind == 1) {                                   // R, RU -> четверть: билинейная выборка - среднее 2x2
        vec2 ts = vec2(textureSize(tR, 0));
        vec2 c = clamp(gl_FragCoord.xy * 2.0, vec2(1.0), max(pc.c.xy - 1.0, vec2(1.0))) / ts;
        vec4 t = texture(tR, c);
        float na = 1.0 - clamp(t.a, 0.0, 1.0);         // персонажи (альфа 1) не в доле: их силуэт свет не размывает
        o = vec4(vec2(lum(t.rgb), lum(texture(tU, c).rgb)) * na, 0.0, 1.0);
        return;
    }
    vec2 ts = vec2(textureSize(src, 0));
    vec2 c = gl_FragCoord.xy * pc.a.z;
    float m = pc.a.z > 1.5 ? 1.0 : 0.5;                // билинейная выборка 2x2 захватывает по текселю в каждую сторону
    vec2 lo = vec2(m), hi = max(pc.b.xy - m, lo);
    float sg = max(pc.b.z, 0.25);
    float k = -0.5 / (sg * sg);
    int n = clamp(int(pc.b.w + 0.5), 0, 64);
    vec2 s = vec2(0.0);
    float ws = 0.0;
    for (int i = -n; i <= n; i++) {
        float wgt = exp(float(i * i) * k);
        s += texture(src, clamp(c + pc.a.xy * float(i), lo, hi) / ts).rg * wgt;
        ws += wgt;
    }
    o = vec4(s / max(ws, 1e-6), 0.0, 1.0);
}
