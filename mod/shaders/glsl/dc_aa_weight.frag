#version 460
// 25.10.2026: СГЛАЖИВАНИЕ SMAA и CMAA2, проход 2 из 3 - веса смешения вдоль длинных рёбер (gpu_vk_raster.cpp aa_run).
// Для каждого ребра пикселя (сверху и слева) ищутся концы его линии (до MAXD пикселей в каждую сторону) и поперечные рёбра на
// концах - по ним форма ступени (L, Z, U); вес смешения пары пикселей по обе стороны ребра - доля площади пикселя под
// восстановленной наклонной линией. Площадь считается прямо (у SMAA она в заранее рассчитанной текстуре). Поиска диагоналей нет.
// SMAA (без -D): формы как у SMAA 1x, малые U скругляются сильнее, у углов фигур смешение слабее.
// CMAA2 (-DDC_CMAA=1): только настоящие ступени линии (за поперечным ребром линия идёт дальше на соседнем ряду); углы фигур и
// одиночные выступы - простые формы прохода 3.
// Выход RGBA8: rg - ребро сверху (r - пиксель берёт у верхнего, g - верхний у пикселя), ba - ребро слева (b - пиксель у левого,
// a - левый у пикселя). 25.10.2026 вечер: цель залита нулём (aa_run), пишутся только пиксели с весами (discard).
layout(binding = 1) uniform sampler2D edg;
layout(push_constant) uniform PC {
    vec4 rt;     // активная область w, h; 1 / ширина и 1 / высота текстуры
    vec4 par;    // не используется
} pc;
layout(location = 0) out vec4 o;

const int MAXD = 48;                // дальность поиска конца линии, пикселей в каждую сторону

ivec2 g_lim;
bool g_hz;                          // линия горизонтальная (ребро сверху); иначе - вертикальная (ребро слева)
// рёбра в осях линии: u - вдоль, v - поперёк. .x - поперечное ребро в начале клетки u (у горизонтальной линии - левое ребро
// пикселя), .y - ребро самой линии (у горизонтальной - верхнее). Вне активной области рёбер нет.
vec2 L2(int u, int v) {
    ivec2 q = g_hz ? ivec2(u, v) : ivec2(v, u);
    if (any(lessThan(q, ivec2(0))) || any(greaterThan(q, g_lim))) return vec2(0.0);
    vec2 e = texelFetch(edg, q, 0).rg;
    return g_hz ? e : e.yx;
}
#ifdef DC_AA_PAIR
// 20.12.2026 (скорость): ДВА столбца вдоль ребра и две строки (v и v - 1) ОДНИМ билинейным чтением - поиск идёт по два шага
// на чтение, итераций вдвое меньше. Рёбра в текстуре - ровно 0 или 1; точка чтения сдвинута от центра текселя (a1, v) на 1/8
// к столбцу a2 = a1 + dir и на 1/4 к строке v - 1, веса четырёх текселей выходят 21/32, 7/32, 3/32 и 1/32: каждый больше суммы
// меньших, так что 16 сочетаний разбираются по одному без ошибки (к координате добавлена четверть шага 8-битного веса фильтра,
// чтобы усечение и округление веса давали одно и то же). Столбец за краем кадра не читается (точка - в центре a1), его значения -
// нули, как у L2; строка -1 - нули. n1, n2: (.x и .y текселя в строке v, .x текселя в строке v - 1) столбцов a1 и a2.
// Шаги поиска и место остановки - те же, что по одному столбцу: картинка та же.
void P4(int a1, int dir, int v, out vec3 n1, out vec3 n2) {
    int limA = g_hz ? g_lim.x : g_lim.y;
    n1 = vec3(0.0); n2 = vec3(0.0);
    if (a1 < 0 || a1 > limA) return;
    int a2 = a1 + dir;
    bool in2 = a2 >= 0 && a2 <= limA;
    float ca = float(a1) + 0.5 + (in2 ? 0.125 * float(dir) : 0.0) + 0.0009765625;
    float cv = float(v) + 0.25 + 0.0009765625;
    vec2 t = g_hz ? vec2(ca, cv) : vec2(cv, ca);
    vec2 s = textureLod(edg, t * pc.rt.zw, 0.0).rg;
    if (!g_hz) s = s.yx;
    vec2 q = floor(s * 32.0 + 0.5);
    vec2 b21 = step(vec2(21.0), q); q -= 21.0 * b21;
    vec2 b7 = step(vec2(7.0), q); q -= 7.0 * b7;
    vec2 b3 = step(vec2(3.0), q); q -= 3.0 * b3;
    vec2 b1 = step(vec2(1.0), q);
    bool up = v > 0;
    n1 = vec3(b21.x, b21.y, up ? b7.x : 0.0);
    if (in2) n2 = vec3(b3.x, b3.y, up ? b1.x : 0.0);
}
#endif

// доля площади пикселя [x, x+1] между ребром (y = 0) и прямой p1-p2 (только над отрезком p1.x..p2.x):
// .x - по сторону пикселя (y < 0: пиксель берёт у соседа через ребро), .y - по сторону соседа (сосед берёт у пикселя)
vec2 areaLine(vec2 p1, vec2 p2, float x) {
    float x1 = x, x2 = x + 1.0;
    if (!((x1 >= p1.x && x1 < p2.x) || (x2 > p1.x && x2 <= p2.x))) return vec2(0.0);
    vec2 dd = p2 - p1;
    float y1 = p1.y + dd.y * (x1 - p1.x) / dd.x, y2 = p1.y + dd.y * (x2 - p1.x) / dd.x;
    if (sign(y1) == sign(y2) || abs(y1) < 1e-4 || abs(y2) < 1e-4) {      // трапеция по одну сторону ребра
        float a = (y1 + y2) * 0.5;
        return a < 0.0 ? vec2(-a, 0.0) : vec2(0.0, a);
    }
    float xc = p1.x - p1.y * dd.x / dd.y;                                // прямая пересекает ребро внутри пикселя
    float a1 = xc > p1.x ? abs(y1) * (xc - x1) * 0.5 : 0.0;
    float a2 = xc < p2.x ? abs(y2) * (x2 - xc) * 0.5 : 0.0;
    return y1 < 0.0 ? vec2(a1, a2) : vec2(a2, a1);
}

vec2 edgeArea(bool hz, ivec2 p) {
    g_hz = hz;
    int u = hz ? p.x : p.y, v = hz ? p.y : p.x, lim = hz ? g_lim.x : g_lim.y;
    // к началу (влево / вверх): пока на границе клетки нет поперечного ребра и линия идёт дальше
#ifdef DC_AA_PAIR
    int ul = u;
    vec3 c3, r3;
    P4(u, 1, v, c3, r3);                 // сам тексель и следующий к концу
    float lD = c3.x, lU = c3.z;
    for (int i = 0; i < MAXD && ul > 0 && lD < 0.5 && lU < 0.5; i += 2) {
        vec3 n1, n2;
        P4(ul - 1, -1, v, n1, n2);
        if (n1.y < 0.5) break;
        ul--; lD = n1.x; lU = n1.z;
        if (!(i + 1 < MAXD && ul > 0 && lD < 0.5 && lU < 0.5) || n2.y < 0.5) break;
        ul--; lD = n2.x; lU = n2.z;
    }
#else
    int ul = u;
    vec2 cur = L2(u, v);
    float lU = L2(u, v - 1).x;
    for (int i = 0; i < MAXD && ul > 0 && cur.x < 0.5 && lU < 0.5; i++) {
        vec2 nx = L2(ul - 1, v);
        if (nx.y < 0.5) break;
        ul--; cur = nx; lU = L2(ul, v - 1).x;
    }
    float lD = cur.x;
#endif
    // к концу (вправо / вниз)
#ifdef DC_AA_PAIR
    int ur = u;
    for (int i = 0; i < MAXD && ur < lim && r3.x < 0.5 && r3.z < 0.5 && r3.y > 0.5; i += 2) {
        vec3 n1, n2;
        P4(ur + 2, 1, v, n1, n2);
        ur++; r3 = n1;
        if (!(i + 1 < MAXD && ur < lim && r3.x < 0.5 && r3.z < 0.5 && r3.y > 0.5)) break;
        ur++; r3 = n2;
    }
    float rD = r3.x, rU = r3.z;
#else
    int ur = u;
    vec2 nx = L2(u + 1, v);
    float rU = L2(u + 1, v - 1).x;
    for (int i = 0; i < MAXD && ur < lim && nx.x < 0.5 && rU < 0.5 && nx.y > 0.5; i++) {
        ur++; nx = L2(ur + 1, v); rU = L2(ur + 1, v - 1).x;
    }
    float rD = nx.x;
#endif
    float dl = float(u - ul), dr = float(ur - u), d = dl + dr + 1.0;
    // формы концов: 1 - поперечное ребро по сторону пикселя (прямая уходит к нему, y = -0.5), 2 - по сторону соседа (y = 0.5)
#ifdef DC_CMAA
    bool sLD = lD > 0.5 && L2(ul - 1, v + 1).y > 0.5, sLU = lU > 0.5 && L2(ul - 1, v - 1).y > 0.5;
    bool sRD = rD > 0.5 && L2(ur + 1, v + 1).y > 0.5, sRU = rU > 0.5 && L2(ur + 1, v - 1).y > 0.5;
    int L = sLD != sLU ? (sLD ? 1 : 2) : 0, R = sRD != sRU ? (sRD ? 1 : 2) : 0;
#else
    int L = int(lD > 0.5) + 2 * int(lU > 0.5), R = int(rD > 0.5) + 2 * int(rU > 0.5);
    if (L == 3) L = R == 1 ? 2 : (R == 2 ? 1 : 0);              // рёбра по обе стороны: продолжение Z от другого конца
    if (R == 3) R = L == 1 ? 2 : (L == 2 ? 1 : 0);
#endif
    if (L == 0 && R == 0) return vec2(0.0);
    float yL = L == 1 ? -0.5 : 0.5, yR = R == 1 ? -0.5 : 0.5;
    if (L != 0 && R != 0 && L != R) return areaLine(vec2(0.0, yL), vec2(d, yR), dl);          // Z: одна прямая через обе ступени
    vec2 a1 = L != 0 ? areaLine(vec2(0.0, yL), vec2(d * 0.5, 0.0), dl) : vec2(0.0);        // L и U: по половине у каждой ступени
    vec2 a2 = R != 0 ? areaLine(vec2(d * 0.5, 0.0), vec2(d, yR), dl) : vec2(0.0);
#ifdef DC_CMAA
    return a1 + a2;
#else
    if (L != 0 && R != 0) {                                     // U: короткие скругляются сильнее
        float t = clamp(d / 32.0, 0.0, 1.0);
        a1 = mix(sqrt(a1 * 2.0) * 0.5, a1, t);
        a2 = mix(sqrt(a2 * 2.0) * 0.5, a2, t);
    }
    // угол фигуры: поперечное ребро идёт дальше ступени - смешение слабее (у середины линии - вполовину от обоих концов)
    vec2 lr = step(vec2(dl, dr), vec2(dr, dl));
    vec2 rnd = 0.75 * lr / (lr.x + lr.y);
    vec2 f = vec2(1.0) - vec2(rnd.x * L2(ul, v + 1).x + rnd.y * L2(ur + 1, v + 1).x,
                              rnd.x * L2(ul, v - 2).x + rnd.y * L2(ur + 1, v - 2).x);
    return (a1 + a2) * clamp(f, 0.0, 1.0);
#endif
}

void main() {
    g_lim = ivec2(pc.rt.xy) - 1;
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec2 e = texelFetch(edg, p, 0).rg;
    if (max(e.r, e.g) < 0.5) discard;
    vec4 w = vec4(0.0);
    if (e.g > 0.5) w.rg = edgeArea(true, p);
    if (e.r > 0.5) w.ba = edgeArea(false, p);
    if (dot(w, vec4(1.0)) < 1e-5) discard;
    o = w;
}
