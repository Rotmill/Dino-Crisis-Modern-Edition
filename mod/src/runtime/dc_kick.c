/* ===== УДАР НОГОЙ ПОСЛЕ КРИТИЧЕСКОГО ОГЛУШЕНИЯ (14-15.11.2026, сборка Dev_Kick; 14.12.2026 - в деве пунктом меню) =====================================
 * Игрок 14.11: «Я хочу добавить механику из Resident Evil 4... крит удара после того, как ты критически оглушил противника...
 * сделай отдельной версией это, то есть скопируй билд игры»; «оглушение врага тоже нужно добавить... возьми анимацию от слабого
 * дротика... Надо анимацию, начало самое, когда они немного шатаются, взять. И вот это будет как раз-таки момент, окно для
 * удара... А само падение не нужно. То есть они немножечко шатаются, окно проходит, и они возвращаются в свой стандартный
 * режим»; «криты надо будет ввести, там по голове, допустим, и там от урона... количество за определенное время урона»; «окно
 * для удара после того, как Регину раптор там схватит... и она отобьется от него... пара секунд». Заметка-идея 12.11: удар -
 * вертуха, бьёт конусом по всем рядом; движение Регины - из сцены у вертолёта, где она бьёт ногой Кирка.
 * Игрок 15.11: «анимацию ты неправильно немного обрезал и неправильно интерполейтишь... она на него наводится, выстреливает
 * ногой, проигрывает анимацию с начала до конца. Она все это время неуязвима, и все в небольшом радиусе и в более большом
 * радиусе конусе динозавры вокруг отлетают от нее... Урон как от одного хорошего выстрела от дробовика в упор... в катсцене у
 * нее есть вскрик во время удара, его также нужно добавить»; «пробуем 0-39. Переход в анимацию за 0,1 секунды, с конца в
 * обычное состояние за 0,5 секунды. Когда анимация начинает проигрывать, даешь Регине импульс вперед к цели, на расстояние 2-3
 * шагов. Если упирается в динозавра - останавливается перед ним. Управление не действует, камерой можно поворачивать».
 *
 * ОГЛУШЕНИЕ. У раптора (вид 0x15, ход func_8002FAAC) есть счётчик дротика +0x194: игра сама уменьшает его и на нуле, когда
 * состояние позволяет (не реакция и не укус), входит в режим 5: движение 21 (шатается ~72 такта, потом падает и спит). Мы
 * ставим +0x194 = 1 - вход делает игра, со своим смешиванием поз; на такте DC_KICK_STUN_TICKS шатания (66: корень снова на
 * высоте стойки, до падения с 74-го) пишем слово состояния +0x3C = 0x201 (обычный режим, действие после реакции - им кончает
 * вздрог от пули), +0x12C = 0 и снимаем флаг «спит» банка 5, как пробуждение игры (func_8003F9E0). Падения и сна нет. Настоящий
 * дротик не трогаем: попадание дротиком отдаёт шатание игре.
 * ПОВОДЫ (криты): попадание в голову (точка луча перекрестия g_aim_hit_pt у узлов 3 и 4 - голова и челюсть) и урон за время
 * (сумма попаданий за DC_KICK_BURST_SEC не меньше DC_KICK_BURST_PCT % его полного здоровья); Регина вырвалась из захвата
 * (её режим 5 кончился, держал этот раптор - её +0x1DC). После оглушения - пауза DC_KICK_COOLDOWN секунд на этого раптора.
 * ОКНО. Открыто с самого крита (раптор ещё вздрагивает от пули) и до такта шатания, с которого удар успевает попасть (попадание
 * ждут до такта 72). Над головой оглушённого - значок (main.cpp): издали маленькая стрелка, ближе DC_KICK_RANGE (3600 от
 * середины его тела) - кнопка действия. Нажатие ждёт начала удара до 8 тактов (её действие в такт нажатия может не дать).
 * УДАР (15.11). Поза - кадры движения из ST60D.DAT (40 ключей по такту, на диске игрока: каталог ISO, блок вида 7, поиск по
 * заголовку), pt_anim.c кладёт их поверх позы игры (углы на входе func_80066260, высота корня на отрисовке). Такты удара:
 * DC_KICK_IN (3 = 0.1 с) - из её позы в первый кадр; кадры DC_KICK_FROM..DC_KICK_TO (0..39) по такту на кадр, паузы
 * DC_KICK_HOLDS («кадр:такты, ...») и скорость участков DC_KICK_RATES («от-до:множитель, ...», 2 - вдвое быстрее, 0.5 - вдвое
 * медленнее; дробные места - поза между кадрами); DC_KICK_OUT (15 = 0.5 с) - из последнего кадра в позу игры. DC_KICK_IN_PLAY=1
 * - кадры идут уже на входе, как в самой сцене (она входит в это движение за 4 такта, не останавливая его). Игра всё это время
 * видит её стоящей: пад отпущен замком (main.cpp; DC_KICK_OUT_FREE тактов до конца замок снят - его хвост их покрывает),
 * камера - игрока. ЦЕЛЬ - голова раптора (узел 3) на начало удара (DC_KICK_AIM_HEAD=0 - середина тела): курс за такты входа
 * довёрнут ровно на неё. РЫВОК: путь по полу отдан игре - на входе её func_80062F94 (сдвиг существа на вектор +0x40,
 * повёрнутый его матрицей; столкновения со стенами и телами игра считает после) вектор Регины = рывок (до DC_KICK_LUNGE = 1700
 * вперёд, к такту попадания, не ближе DC_KICK_IDEAL = 950 к голове - нога достаёт на 850 - и не сквозь чужого динозавра на
 * пути) + путь корня самих кадров (в сцене она проходит 236 вперёд). Ближе ~1700-1850 к середине тела её не пускает сама игра:
 * спереди удар приходит в голову, сзади в круп. НЕУЯЗВИМОСТЬ: атаки раптора сами не идут, пока у цели стоит бит 0x80 флагов
 * +0x11E (в реакции), и не ранят при бите 0x01; пока идёт код раптора (0x8002FAAC..0x80040D90 и всё, что он зовёт), эти биты у
 * Регины стоят; код раптора вернулся (уровень стека) - биты как были: её ход, камера и ввод мода (они читают 0xB93AA как
 * «сбита») их не видят. ПОПАДАНИЕ на кадре DC_KICK_HIT (5 - на нём сцена включает звук удара): все рапторы ближе DC_KICK_NEAR
 * (2100) вокруг неё и все в конусе DC_KICK_CONE (70°) ближе DC_KICK_REACH (3000) получают урон выстрела дробовика в упор
 * (таблица урона игры 0x8009B2D0 / 0x8009B330, строка дроби, x1.45, ~398; DC_KICK_DMG - своё число), реакцию «сбит с ног»
 * самой игры (режим 2 с +0x1C3 = 1) и ОТЛЁТ от неё: реакция игры сама несёт сбитого на ~1250 ед. по линии от Регины
 * (func_8003C5A8: курс +0x1EC, расстояния по тактам из таблицы 0x8009B4D4, прямо в место), к нему наша прибавка через сдвиг
 * игры (DC_KICK_KNOCK = 600 ед. за DC_KICK_KNOCK_TICKS = 10 тактов, быстро с удара и гаснет; вектор хода раптора игра пишет не
 * каждый такт - после сдвига он возвращён): всего ~1.85 м, если сзади свободно (тела и стены останавливают). ЗВУКИ
 * (DC_KICK_SND=0 - нет) - из той же сцены, с диска игрока, поверх
 * звука игры (spu.c): звук удара - образец звука комнаты сцены (ST60D.DAT, 0.27 с; сцена включает его на кадре 5:
 * DC_KICK_SE_FRAME, громкость DC_KICK_SE_VOL % от сцены) и вскрик - кусок речи сцены (/PSX/DATA_XA/STAGE06.XAS, канал 17,
 * с DC_KICK_SHOUT_FROM по DC_KICK_SHOUT_TO мс канала; громкость DC_KICK_SHOUT_VOL), с такта начала удара
 * (DC_KICK_SHOUT_TICK; DC_KICK_SHOUT_FRAME >= 0 - по кадру движения, как в сцене: там канал звучит с кадра 13-14).
 * 15.11 ДНЁМ (замечания игрока по второй версии). ВСКРИК: «Fool!» в начале канала - Кирк; по умолчанию короткий высокий
 * выкрик 840-1200 мс - игрок, получив файлы канала (E:\2DGAME\dc_kick_anim\shout), оставил его. ИМПУЛЬС: из стойки
 * прицела рывок пропадал целиком - func_80065A80 («опорная нога») тем же тактом возвращала её место; на время удара её байт
 * +0x18C подменён (dc_kick_foot_hook, DC_KICK_FOOT_FREE), доводка мода после прицела на время удара стоит. Короткий рывок
 * идёт быстрее (DC_KICK_BURST ед. за такт), а когда идти некуда (после захвата голова ближе 950), её подаёт вперёд за
 * отлетающим раптором - до DC_KICK_CARRY от начала удара за DC_KICK_CARRY_TICKS тактов после попадания. Путь переводится в
 * её систему по матрице такта, а не по курсу +0x2A (DC_KICK_MOVE_BY_MATRIX): под ударом игра может вести свой разворот
 * (R2 дошла до неё раньше замка пада) и каждый такт ставит свой курс - по курсу подача шла назад. УПРАВЛЕНИЕ ПОСЛЕ УДАРА:
 * возвращается с началом выхода из позы (DC_KICK_CONTROL_BACK тактов до конца, 15), DC_KICK_EASE тактов её ход плавный
 * (main.cpp: без разворота игры, шаг сразу при повороте меньше DC_KICK_EASE_GATE = 110°, курс быстрее); разворот, начатый
 * перед ударом, забыт (DC_KICK_QT_DROP), курс удара пишется как запись рулевого слоя (DC_KICK_YAW_OURS) - иначе фильтр
 * курса камеры после чужого разворота отдавал управлению её курс на полоборота не туда. КНОПКА: «удар не предлагается»
 * при живых рапторах - байт сцены 0xB8F30 лежит в записи существа слота 8, читать через dc_scene_bit. ЗНАЧОК (main.cpp):
 * красный, как перекрестие на цели; ставится камерой показанной картинки и на кадрах между тактами едет вместе с ней.
 * Сверка кода игры не сошлась - удара нет; только рапторы вида 0x15. DC_KICK=0 - механики нет. DC_KICK_LOG=1 - каждое попадание в
 * журнал; DC_KICK_SYNCLOG=1 - в журнал звуки игры и секторы речи с кадром движения удара (так снята привязка в сцене:
 * WORK_2026-11-14_KICK\kick2\t_scene.py). Порт: {"cmd":"kick","op":1 кнопка | 2 оглушить слот | 3 состояние | 4 удар без окна
 * | 5 держать кадр slot (-1 - отпустить) | 6 неуязвимость на slot тактов | 7 вскрик | 8 звук удара | 9 значок у её ног (1
 * кнопка, 2 стрелка) | 10 дальность кнопки = slot | 11 пункт меню Stun Kick = slot (1 вкл, 0 выкл),"slot":N}.
 * ⭐ 14.12.2026 - В ДЕВЕ ПУНКТОМ МЕНЮ. Игрок: «Нужно эту механику перенести, да, но опять же сделать опцией. И по дефолту
 * отключенной». GAME > Stun Kick (g_dc_kick_opt, ключ game.kick, по умолчанию выкл.; main.cpp). Выключен - такт удара
 * пропущен целиком (dc_kick_frame): ни оглушений, ни окна, ни значка, ни чтения диска, память игры не трогаем; начатое
 * (удар, рывок, отлёт, шатание, звук) доигрывает. Включили - всё с чистого листа, как после загрузки сейва. Сверка кода игры
 * (s_k_sig) - по полным адресам: make_version.py переносит их на другие диски вместе с кодом (адрес из пяти цифр он счёл бы
 * данными); код раптора - диапазон 0x8002FAAC..0x80040D90. Строки меню нет при DC_KICK=0 и при несошедшейся сверке
 * (dc_kick_row). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "cpu_state.h"

extern uint8_t *memory_get_ram_ptr(void);
extern int dc_menu_is_open(void);
extern int dc_orig_pure(void);                  /* main.cpp: оригинальный тип игры без наших новшеств */
extern void dc_kick_yaw_write(int nraw);        /* main.cpp: её курс в RAM с отметками «наша запись» рулевого слоя */
extern int dc_scene_bit(const uint8_t *r);      /* memory.c: идёт сцена. Байт 0xB8F30 лежит в записи существа слота 8 (+0x164):
                                                 * динозавр в этом слоте - бит 0x04 его состояние, а не сцена (15.11: из-за него
                                                 * удар временами не предлагался - причина 2 в журнале) */
extern int cdrom_image_read_sector(uint32_t lba, uint8_t *buf);
extern int cdrom_image_read_raw(uint32_t lba, uint8_t *buf);   /* cdrom.c: сырой сектор, 2352 байта */
extern volatile int g_dc_xa_last_lba;           /* cdrom.c: сектор речи, отданный в очередь последним */
extern volatile uint64_t g_dc_xa_last_pos;      /* и место очереди звука CD, с которого он звучит */
extern uint64_t spu_cd_audio_played(void);      /* spu.c: сколько звука CD уже прозвучало */
extern uint64_t s_frame_count;                  /* debug_server.c: развёртки */
extern int g_savestate_loads;                   /* savestate.c */
extern float g_aim_hit_pt[3];                   /* pt_renderer.c: где луч перекрестия встретил существо */
extern uint32_t g_aim_hit_actor;
extern uint64_t g_aim_hit_vb;

#define K_SCREEN 0xB7878u                       /* экран: 3 - мир */
#define K_SCENE  0xB8F30u                       /* бит 0x04 - сцена; читать только через dc_scene_bit (см. выше) */
#define K_HOLD   0xB7890u                       /* GS+64: бит 0x04 - скрипт держит Регину */
#define K_ROOM   0xC12F0u                       /* номер комнаты */
#define K_ACT    0xB7ACCu                       /* существа: слоты 0..9 по 608 байт */
#define K_REG    0xB928Cu                       /* Регина */
#define K_FLAGS  0x9CB48u                       /* банки флагов: u32 - адрес битов банка, через 8 байт */
#define K_DIFF   0xC1B22u                       /* G+0xA2D2: не 0 - второй набор таблицы урона (в нём идёт игра игрока) */
#define K_DMG_A  0x9B2D0u                       /* таблица урона оружия: строки по 16 байт - четыре пары (урон, разброс) */
#define K_DMG_B  0x9B330u
#define K_NKEYS  40                             /* ключей в движении удара */
#define K_NENEMY 10
#define K_SEQ_MAX 600
#define K_REQ_TICKS 8                           /* нажатие кнопки ждёт начала удара столько тактов */

static const struct { uint32_t a, w; } s_k_sig[] = {
    { 0x8003F6CCu, 0x27BDFFE8u }, { 0x8003F6DCu, 0x24050015u },   /* func_8003F6CC - вход в шатание: движение 21 */
    { 0x8003FA0Cu, 0x24040005u }, { 0x8003FA10u, 0x24021B01u },   /* func_8003F9E0 - пробуждение */
    { 0x8002F844u, 0x27BDFFE0u }, { 0x8002F850u, 0x3C021F80u },   /* func_8002F844 - отпустить Регину */
    { 0x8002FAACu, 0x27BDFFE0u }, { 0x8002FAB8u, 0x26240028u },   /* func_8002FAAC - ход раптора */
    { 0x80020784u, 0x27BDFFE8u }, { 0x80047940u, 0x24040001u },   /* func_80020784 - конец такта главной задачи */
    { 0x80037330u, 0x9202011Eu }, { 0x80037338u, 0x30420080u },   /* func_800372C8 - захват: флаги цели +0x11E, бит 0x80 - не идёт */
    { 0x80038558u, 0x9202011Eu }, { 0x80038560u, 0x30420001u },   /* func_800384E0 - укус в захвате: бит 0x01 - не ранит */
};

static struct {
    int on;                                     /* -1 не смотрели, 0 нет, 1 да */
    int head, escape, log;
    int head_r;                                 /* радиус головы вокруг узлов 3 и 4, ед. */
    int burst_pct, burst_dmg, burst_ticks;      /* урон за время: % полного здоровья (или единиц, если полное неизвестно) */
    int stun_ticks;                             /* такт шатания, на котором оно кончается */
    int cool_ticks;                             /* пауза на раптора после оглушения */
    int range;                                  /* ближе - кнопка удара; дальше - только стрелка над головой */
    int mark_far, mark_up;                      /* стрелка видна до такой дали; значок выше узла головы на столько */
    int near_r, cone_r;                         /* удар получают все ближе near_r вокруг неё и все в конусе ближе cone_r */
    float cone_cos;
    int dmg;                                    /* урон удара; 0 - как выстрел дробовика в упор, по таблице урона игры */
    int face;                                   /* сбитые повёрнуты к ней: отлетают от неё */
    int f_from, f_to, f_hit;                    /* кадры движения: первый, последний, кадр попадания */
    int t_in, t_out, out_free;                  /* такты входа и выхода; за сколько тактов до конца замок пада снят */
    int ideal, lunge, lunge_ticks, step_max;    /* рывок: встать на таком расстоянии от цели; не дальше; за столько тактов; за такт не больше */
    int stand;                                  /* 1 - в миг начала её действие ставится в «стоит» (проба; по умолчанию нет) */
    int foot_free;                              /* на время удара игра не возвращает её место опорной ногой (func_80065A80) */
    int by_matrix;                              /* путь удара переводится в её систему по матрице такта, а не по курсу */
    int yaw_ours;                               /* курс удара пишется как запись рулевого слоя (фильтр курса камеры его принимает) */
    int burst;                                  /* единиц рывка на его такт: короткий рывок идёт быстрее, а не растянут до попадания */
    int carry, carry_ticks;                     /* подача вперёд вслед за ударом: до стольких единиц от начала удара, за столько тактов */
    int back, ease;                             /* управление возвращается за столько тактов до конца; после - столько тактов плавного хода */
    int aim_head;                               /* цель рывка и курса - голова раптора (иначе середина тела) */
    int body_r;                                 /* чужой динозавр на пути: остановиться за столько до него */
    int invuln;                                 /* неуязвимость на время удара */
    int in_play;                                /* 0 - вход в первый кадр, потом кадры; 1 - кадры идут уже на входе (так в сцене) */
    int knock, knock_ticks;                     /* отлёт сбитого от неё: сколько единиц и за сколько тактов */
    int snd, shout_vol, se_vol;                 /* звуки удара: есть; громкость вскрика и звука удара, % от громкости в сцене */
    int shout_f, se_f;                          /* на каком кадре движения вскрик (-1 - по такту shout_tick) и звук удара */
    int shout_from, shout_to, shout_tick;       /* вскрик: от и до какой миллисекунды канала речи сцены; на каком такте удара (0 - с началом) */
    int icon_test;                              /* проверка значка: он у ног Регины (1 - кнопка, 2 - стрелка) */
    int synclog;                                /* DC_KICK_SYNCLOG=1: журнал привязки звуков к кадрам в самой сцене */
} s_o = { .on = -1 };

typedef struct {
    int alive, hp;
    int stun;                                   /* 0 нет, 1 попросили (ждём режим 5), 2 шатается по нашей просьбе */
    uint64_t stun_t, cool;                      /* такт просьбы; до какого такта не оглушать снова */
    struct { uint64_t t; int d; } ring[8];
    int rn;
    int why_said;                               /* причина «удар не предложен», уже записанная в журнал на это оглушение */
} KEnemy;
static KEnemy s_e[K_NENEMY];
static uint64_t s_tick = 0;                     /* такты игры в мире */
static int s_loads = -1, s_room = -1;
static int s_prev_rm = 0, s_grab = -1;          /* режим Регины тактом раньше; кто её держит */
static volatile int s_ready = -1;               /* слот, по которому сейчас можно ударить; -1 - окна нет */
static volatile int s_mark = -1;                /* оглушённый раптор, над которым значок (в любой дали); -1 - нет */
static volatile int s_req = 0;                  /* кнопка нажата */
static volatile int s_port_stun = 0, s_port_kick = 0;   /* порт: слот + 1; удар без окна */
static volatile int s_port_guard = 0;           /* порт (op 6): столько тактов неуязвимости без удара - для проверки */
static volatile int s_view = -1;                /* порт (op 5): кадр движения, который держим на ней для просмотра; -1 - нет */
static struct {
    volatile int on;
    int tick, total, hit, target, yaw0, yaw1, n;
    int moved;                                  /* такт удара, за который вектор хода уже отдан игре */
    int have_t;                                 /* есть точка цели */
    float tx, tz;                               /* точка цели на полу: голова раптора на начало удара */
    float lunge;                                /* сколько вперёд даёт рывок, ед. */
    float ax, az, skip;                         /* отдано игре вбок и вперёд; сколько пути вперёд решено не идти (цель близко) */
    int dash_n;                                 /* за сколько тактов идёт рывок */
    float x0, z0, ux, uz;                       /* её место на начало удара и направление удара в мире */
    float carry;                                /* подача вперёд после попадания, ед. */
    int carry_t;                                /* такт попадания */
    int eased;                                  /* замок пада снят, срок плавного хода поставлен */
    int off_n;                                  /* сколько раз журнал отметил: курс разошёлся с матрицей (игра крутит её под ударом) */
} s_k;
static uint64_t s_ease_until = 0;               /* до какого такта мира после возврата управления её ход плавный (main.cpp) */

/* кадры удара с диска */
static int s_kf = 0;                            /* 0 не пробовали, 1 есть, -1 нет */
static int s_kf_tries = 0;
static int16_t s_kf_root[K_NKEYS][3];
static uint16_t s_kf_ang[K_NKEYS][45];
static float s_seq[K_SEQ_MAX];                  /* кадр движения (дробный) на каждый такт самого удара */
static int s_nseq = 1, s_hit_i = 0;             /* тактов в самом ударе; на каком из них попадание */
static uint32_t s_kf_hdr = 0;                   /* где заголовок движения лежит в RAM, когда загружена его комната (ST60D) */
volatile int g_dc_kick_synclog = 0;             /* spu.c: не 0 - звать dc_kick_keyon_note на каждом KEYON */

/* неуязвимость: биты 0x81 её флагов +0x11E стоят только на время кода раптора */
volatile int g_dc_kick_guard = 0;               /* debug_server.c: не 0 - звать dc_kick_guard_fn на входе каждой функции игры */
static int s_guard_set = 0;
static uint8_t s_guard_keep = 0;
static uint32_t s_guard_sp = 0;                 /* указатель стека на входе в код раптора: вернулись на этот уровень - его код кончился */

/* звуки удара: 0 - вскрик (реплика из дорожки речи сцены), 1 - звук удара (образец звука комнаты сцены); моно, 44.1 кГц */
typedef struct { int16_t *pcm; int n, state; volatile int pos; int vol; } KSnd;   /* state: 0 не пробовали, 1 есть, -1 нет; vol - в 1/4096 */
static KSnd s_sound[2];
static uint32_t s_snd_lba = 0;                  /* первый сектор вскрика на диске */
static int s_c0 = 3, s_shout_t = 0, s_se_t = 0; /* такт удара, на котором идёт первый кадр движения; такты вскрика и звука удара */
volatile int g_dc_kick_snd_on = 0;              /* spu.c: не 0 - звать dc_kick_snd_mix на каждом отсчёте */
volatile int g_dc_kick_move = 0;                /* debug_server.c: не 0 - звать dc_kick_move_hook на входе func_80062F94 */
/* ⭐ 14.12.2026: пункт меню GAME > Stun Kick (main.cpp, ключ game.kick); по умолчанию выключен - слово игрока */
int g_dc_kick_opt = 0;
typedef struct { float total, done, ux, uz; int n; uint64_t stamp; int wrote, ox, oz, wx, wz; } KKnock;
static KKnock s_kb[K_NENEMY];                   /* наша прибавка к отлёту сбитого: сколько всего, сколько отдано, куда (от неё),
                                                 * такт; вектор хода раптора игра пишет не каждый такт - после сдвига он возвращён */

static uint32_t k_u32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint32_t rd32(const uint8_t *r, uint32_t a) { return k_u32(r + a); }
static int rd16(const uint8_t *r, uint32_t a) { return (int16_t)(r[a] | (r[a + 1] << 8)); }
static void wr16(uint8_t *r, uint32_t a, int v) { r[a] = (uint8_t)v; r[a + 1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *r, uint32_t a, uint32_t v) { r[a] = (uint8_t)v; r[a + 1] = (uint8_t)(v >> 8); r[a + 2] = (uint8_t)(v >> 16); r[a + 3] = (uint8_t)(v >> 24); }

static int k_env_i(const char *name, int def, int lo, int hi) {
    const char *e = getenv(name);
    int v = (e && *e) ? atoi(e) : def;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return v;
}
static float k_env_f(const char *name, float def, float lo, float hi) {
    const char *e = getenv(name);
    float v = (e && *e) ? (float)atof(e) : def;
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return v;
}

/* такты самого удара: «6:4, 9:2» - кадр : лишние такты (пауза); «10-39:2» - кадры от-до : множитель скорости (2 - вдвое быстрее,
 * 0.5 - вдвое медленнее; дробное место - поза между кадрами) */
static void k_seq_build(void) {
    int hold[K_NKEYS], held[K_NKEYS];
    float rate[K_NKEYS];
    for (int i = 0; i < K_NKEYS; i++) { hold[i] = 0; held[i] = 0; rate[i] = 1.f; }
    const char *e = getenv("DC_KICK_HOLDS");
    while (e && *e) {
        char *q;
        const long f = strtol(e, &q, 10);
        if (q == e || *q != ':') break;
        const long n = strtol(q + 1, &q, 10);
        if (f >= 0 && f < K_NKEYS && n > 0 && n < 300) hold[f] += (int)n;
        e = q;
        while (*e == ',' || *e == ' ') e++;
    }
    e = getenv("DC_KICK_RATES");
    while (e && *e) {
        char *q;
        const long a = strtol(e, &q, 10);
        if (q == e || *q != '-') break;
        const long b = strtol(q + 1, &q, 10);
        if (*q != ':') break;
        q++;
        if (*q == 'x') q++;
        const char *q0 = q;
        const double k = strtod(q0, &q);
        if (q == q0) break;
        if (k >= 0.05 && k <= 20.0)
            for (long f = a < 0 ? 0 : a; f <= b && f < K_NKEYS; f++) rate[f] = (float)k;
        e = q;
        while (*e == ',' || *e == ' ') e++;
    }
    int n = 0;
    float pos = (float)s_o.f_from;
    s_hit_i = -1;
    while (pos <= (float)s_o.f_to + 1e-3f && n < K_SEQ_MAX) {
        int f = (int)floorf(pos + 1e-3f);
        if (f > s_o.f_to) f = s_o.f_to;
        if (s_hit_i < 0 && pos + 1e-3f >= (float)s_o.f_hit) s_hit_i = n;
        s_seq[n++] = pos;
        if (hold[f] && !held[f] && pos - (float)f < 1e-3f) {
            held[f] = 1;
            for (int k = 0; k < hold[f] && n < K_SEQ_MAX; k++) s_seq[n++] = pos;
        }
        float np = pos + rate[f];
        for (int g = f + 1; g <= s_o.f_to && (float)g < np - 1e-3f; g++)
            if (hold[g] && !held[g]) { np = (float)g; break; }      /* кадр с паузой не проскочить */
        pos = np;
    }
    if (n && s_seq[n - 1] < (float)s_o.f_to - 1e-3f && n < K_SEQ_MAX) s_seq[n++] = (float)s_o.f_to;   /* конец - ровно последний кадр */
    if (n < 1) { s_seq[0] = (float)s_o.f_from; n = 1; }
    s_nseq = n;
    if (s_hit_i < 0) s_hit_i = n - 1;
}
/* на каком такте самого удара идёт кадр frame движения */
static int k_seq_index(int frame) {
    for (int i = 0; i < s_nseq; i++) if (s_seq[i] + 1e-3f >= (float)frame) return i;
    return s_nseq - 1;
}

static int k_ready(const uint8_t *r) {
    if (s_o.on < 0) {
        const char *e = getenv("DC_KICK");
        if (e && *e == '0') { s_o.on = 0; fprintf(stderr, "kick: off (DC_KICK=0)\n"); return 0; }
        if (!rd32(r, s_k_sig[0].a & 0x1FFFFFu)) return 0;       /* exe ещё не в RAM */
        s_o.on = 1;
        for (unsigned k = 0; k < sizeof s_k_sig / sizeof s_k_sig[0]; k++)
            if (rd32(r, s_k_sig[k].a & 0x1FFFFFu) != s_k_sig[k].w) {
                if (s_o.on) fprintf(stderr, "kick: off - the game code at %08X is %08X, the kick was made for %08X: no Stun Kick "
                                            "with this disc\n", s_k_sig[k].a, rd32(r, s_k_sig[k].a & 0x1FFFFFu), s_k_sig[k].w);
                s_o.on = 0;
            }
        if (!s_o.on) return 0;
        s_o.head = k_env_i("DC_KICK_HEAD", 1, 0, 1);
        s_o.escape = k_env_i("DC_KICK_ESCAPE", 1, 0, 1);
        s_o.log = k_env_i("DC_KICK_LOG", 0, 0, 1);
        s_o.head_r = k_env_i("DC_KICK_HEAD_R", 400, 50, 2000);
        /* замер 14.11 (kp4.py, копия слота 49): 9mm - попадание раз в ~1.1 с по 80-180 ед. при полном здоровье раптора 1000 (в
         * других комнатах 335-850); три попадания подряд укладываются в 2.2 с и дают ~300: 28 % за 2.5 с */
        s_o.burst_pct = k_env_i("DC_KICK_BURST_PCT", 28, 0, 100);
        s_o.burst_dmg = k_env_i("DC_KICK_BURST_DMG", 200, 0, 30000);
        s_o.burst_ticks = (int)lroundf(k_env_f("DC_KICK_BURST_SEC", 2.5f, 0.1f, 30.f) * 30.f);
        s_o.stun_ticks = k_env_i("DC_KICK_STUN_TICKS", 66, 20, 72);
        s_o.cool_ticks = (int)lroundf(k_env_f("DC_KICK_COOLDOWN", 6.f, 0.f, 600.f) * 30.f);
        /* 15.11: рывок до 1700 (2-3 её шага). Целится она в голову раптора (узел 3; DC_KICK_AIM_HEAD=0 - в середину тела) и встаёт в
         * 950 от неё: нога в кадрах достаёт на 850 вперёд. Замер t1.py: голова шатающегося - в ~1700 перед серединой тела, а ближе
         * ~1700-1850 к середине её не пускает само тело (игра считает его кругом) - спереди удар приходит в голову, сзади в круп.
         * Кнопка - с 3600 от середины тела */
        s_o.aim_head = k_env_i("DC_KICK_AIM_HEAD", 1, 0, 1);
        s_o.ideal = k_env_i("DC_KICK_IDEAL", s_o.aim_head ? 950 : 1900, 0, 10000);
        s_o.lunge = k_env_i("DC_KICK_LUNGE", 1700, 0, 6000);
        s_o.range = k_env_i("DC_KICK_RANGE", 3600, 300, 12000);
        s_o.mark_far = k_env_i("DC_KICK_MARK_FAR", 14000, 0, 30000);
        s_o.mark_up = k_env_i("DC_KICK_MARK_UP", 300, -2000, 4000);
        s_o.icon_test = k_env_i("DC_KICK_ICON_TEST", 0, 0, 2);
        /* вплотную к ней раптор стоит в ~1700-1850 (круги тел): «небольшой радиус» вокруг - 2100, конус перед ней - 3000 */
        s_o.near_r = k_env_i("DC_KICK_NEAR", 2100, 0, 10000);
        s_o.cone_r = k_env_i("DC_KICK_REACH", 3000, 300, 10000);
        s_o.cone_cos = cosf(k_env_f("DC_KICK_CONE", 70.f, 5.f, 180.f) * 3.14159265f / 180.f);
        s_o.dmg = k_env_i("DC_KICK_DMG", 0, 0, 30000);
        s_o.face = k_env_i("DC_KICK_FACE", 0, 0, 1);              /* 1 - сбитый в миг удара повёрнут к ней (отлёт от неё - и без того) */
        s_o.f_from = k_env_i("DC_KICK_FROM", 0, 0, K_NKEYS - 1);
        s_o.f_to = k_env_i("DC_KICK_TO", K_NKEYS - 1, s_o.f_from, K_NKEYS - 1);
        /* 15.11, сама сцена (t_scene.py, DC_KICK_SYNCLOG): звук удара игра включает на кадре 5 движения, реплика Регины звучит с
         * кадра 13-14; в движение сцена входит за 4 такта, не останавливая его */
        s_o.f_hit = k_env_i("DC_KICK_HIT", 5, s_o.f_from, s_o.f_to);
        s_o.t_in = k_env_i("DC_KICK_IN", 3, 1, 60);
        s_o.t_out = k_env_i("DC_KICK_OUT", 15, 1, 120);
        /* 15.11 днём, игрок: «После проигрывания анимации Регина может не сразу сообразить, куда идти... может повернуться,
         * быстрый разворот сделать. Надо плавно включать перемещение после удара». Управление возвращается с началом выхода
         * (DC_KICK_CONTROL_BACK тактов до конца, по умолчанию весь выход): шаг и поворот идут под уходящей позой удара. Замок
         * пада main.cpp держит ещё хвост DC_CUT_LOCK_TAIL (20 развёрток = 10 тактов) после нас - поэтому наш замок короче на
         * него. DC_KICK_EASE тактов после возврата main.cpp ведёт её плавно: без разворота игры, шаг сразу, курс быстрее */
        s_o.back = k_env_i("DC_KICK_CONTROL_BACK", s_o.t_out, 0, 240);
        s_o.ease = k_env_i("DC_KICK_EASE", 24, 0, 300);
        { const char *te = getenv("DC_CUT_LOCK_TAIL");
          const int tail = te ? atoi(te) : 20;
          s_o.out_free = k_env_i("DC_KICK_OUT_FREE", s_o.back + (tail > 0 ? (tail + 1) / 2 : 0), 0, 300); }
        s_o.step_max = k_env_i("DC_KICK_STEP", 400, 20, 2000);
        /* 15.11 днём, игрок: «её вперёд не подаёт, нету импульса». Его журнал: из шести ударов три - после захвата, голова
         * раптора в 580-760 (ближе 950 - рывок 0), два - из прицела (действие 6): там игра после сдвига возвращает её место
         * опорной ногой (func_80065A80, кадры движения с меткой 0x80) - рывок 1700 и 537 пропал целиком, удар прошёл мимо.
         * Теперь на время удара опорная нога её место не держит (DC_KICK_FOOT_FREE=0 - как было; см. dc_kick_foot_hook),
         * короткий рывок идёт за меньшее число тактов (DC_KICK_BURST единиц на такт рывка, не меньше 3 тактов), а когда
         * рывку некуда идти, её подаёт вперёд вслед за отлетающим раптором - до DC_KICK_CARRY единиц от начала удара за
         * DC_KICK_CARRY_TICKS тактов после попадания. DC_KICK_STAND=1 - проба: её действие в миг начала ставится в «стоит»
         * (из прицела игра тактом позже вскидывает оружие снова - зажатый прицел она видит ещё такт) */
        s_o.foot_free = k_env_i("DC_KICK_FOOT_FREE", 1, 0, 1);
        s_o.stand = k_env_i("DC_KICK_STAND", 0, 0, 1);
        s_o.burst = k_env_i("DC_KICK_BURST", 220, 40, 4000);
        s_o.carry = k_env_i("DC_KICK_CARRY", 500, 0, 3000);
        s_o.carry_ticks = k_env_i("DC_KICK_CARRY_TICKS", 7, 1, 60);
        s_o.by_matrix = k_env_i("DC_KICK_MOVE_BY_MATRIX", 1, 0, 1);   /* 0 - по курсу, как было (см. dc_kick_move_hook) */
        s_o.yaw_ours = k_env_i("DC_KICK_YAW_OURS", 1, 0, 1);          /* 0 - курс удара мимо отметок рулевого слоя, как было */
        s_o.body_r = k_env_i("DC_KICK_BODY", 1100, 0, 5000);
        s_o.invuln = k_env_i("DC_KICK_INVULN", 1, 0, 1);
        s_o.in_play = k_env_i("DC_KICK_IN_PLAY", 0, 0, 1);
        /* отлёт: реакция игры сама несёт сбитого на ~1250 по линии от Регины (func_8003C5A8: курс +0x1EC, таблица 0x8009B4D4 по
         * тактам, прямо в место; замер 15.11 в свободном коридоре) - наша прибавка к нему 600: всего ~1.85 м */
        s_o.knock = k_env_i("DC_KICK_KNOCK", 600, 0, 8000);
        s_o.knock_ticks = k_env_i("DC_KICK_KNOCK_TICKS", 10, 1, 120);
        s_o.snd = k_env_i("DC_KICK_SND", 1, 0, 1);
        s_o.shout_vol = k_env_i("DC_KICK_SHOUT_VOL", 100, 0, 400);
        s_o.se_vol = k_env_i("DC_KICK_SE_VOL", 100, 0, 400);
        /* 15.11 днём, игрок: «Это не Регина вообще... Full - это Кирк говорит. А после него Регина должна говорить хия»; «выкрик
         * происходит уже после того, как Регина ударила. А надо в момент удара, с самого начала анимации». Канал 17 сцены
         * (расшифровка мода tools\face_eyes\voice\script.json и замер высоты голоса kick3\voice_who.py): 0.02-0.60 с «Fool!»
         * Кирка, 0.86-1.14 с короткий выкрик (540 Гц), 1.52-2.08 с двусложный (450 Гц, хвост до 2.5 с).
         * Позже в тот же день, игрок: «первую секунду - это Регина, вторая секунда - это реакция Кирка. Убери реакцию Кирка»
         * (и попросил файл, чтобы указать, где резать: E:\2DGAME\dc_kick_anim\shout). По умолчанию - короткий высокий выкрик
         * первой секунды, 840-1200 мс: без «Fool!» и без второй секунды; получив файлы, игрок выбрал «Оставить 0.84-1.20».
         * Вскрик - с такта начала удара */
        s_o.shout_from = k_env_i("DC_KICK_SHOUT_FROM", 840, 0, 17000);
        s_o.shout_to = k_env_i("DC_KICK_SHOUT_TO", 1200, s_o.shout_from + 50, s_o.shout_from + 3000);
        s_o.shout_tick = k_env_i("DC_KICK_SHOUT_TICK", 0, 0, 600);
        s_o.synclog = k_env_i("DC_KICK_SYNCLOG", 0, 0, 1);
        g_dc_kick_synclog = s_o.synclog;
        k_seq_build();
        s_o.shout_f = k_env_i("DC_KICK_SHOUT_FRAME", -1, -1, K_NKEYS - 1);              /* -1 - по такту удара DC_KICK_SHOUT_TICK */
        s_o.se_f = k_env_i("DC_KICK_SE_FRAME", s_o.f_hit, 0, K_NKEYS - 1);              /* по умолчанию - с попаданием */
        s_c0 = s_o.in_play ? 1 : s_o.t_in;
        s_shout_t = s_o.shout_f >= 0 ? s_c0 + k_seq_index(s_o.shout_f) : s_o.shout_tick;   /* 0 - в такт начала удара (k_start) */
        s_se_t = s_c0 + k_seq_index(s_o.se_f);
        s_o.lunge_ticks = k_env_i("DC_KICK_LUNGE_TICKS", s_c0 + s_hit_i, 1, 600);       /* по умолчанию - к такту попадания */
        fprintf(stderr, "kick: ready - the game code matches (the menu item GAME > Stun Kick turns it on; DC_KICK=0 - no kick and no row). Stun: head hit %d (radius %d), %d%% of full health in %.1f s, after a grab "
                        "escape %d; the stagger ends at its tick %d, then %.1f s of rest. Button within %d, the arrow up to %d. Kick: %d "
                        "ticks in (frames run from tick %d), frames %d..%d in %d ticks (hit on frame %d = tick %d), %d ticks out; dash up "
                        "to %d in %d ticks, stops %d from the target; hits everyone within %d around her and within %d in the cone; damage "
                        "%d (0 - a shotgun shot at point-blank from the game's table); the hit ones fly %d away in %d ticks; invulnerable "
                        "%d; sounds %d: the hit sound at tick %d, her shout at tick %d\n",
                s_o.head, s_o.head_r, s_o.burst_pct, (double)s_o.burst_ticks / 30.0, s_o.escape, s_o.stun_ticks,
                (double)s_o.cool_ticks / 30.0, s_o.range, s_o.mark_far, s_o.t_in, s_c0, s_o.f_from, s_o.f_to, s_nseq, s_o.f_hit,
                s_c0 + s_hit_i, s_o.t_out, s_o.lunge, s_o.lunge_ticks, s_o.ideal, s_o.near_r, s_o.cone_r, s_o.dmg, s_o.knock,
                s_o.knock_ticks, s_o.invuln, s_o.snd, s_se_t, s_shout_t);
    }
    return s_o.on == 1;
}

/* ===== диск игрока: кадры удара (ST60D.DAT) и вскрик (STAGE06.XAS) ============================================================ */
/* LZSS загрузчика игры (вид 7): бит 1 - байт как есть, 0 - пара (смещение 12 бит, длина - старшие 4 бита + 2) */
static uint32_t k_lzss(const uint8_t *in, uint32_t nin, uint8_t *out, uint32_t cap) {
    uint32_t p = 0, n = 0;
    unsigned ctrl = 0, bits = 0;
    while (n < cap && p < nin) {
        if (!bits) { ctrl = in[p++]; bits = 8; continue; }
        const unsigned bit = ctrl & 1u;
        ctrl >>= 1; bits--;
        if (bit) { out[n++] = in[p++]; continue; }
        if (p + 1u >= nin) break;
        const uint32_t off = ((uint32_t)(in[p + 1u] & 0x0Fu) << 8) | in[p], ln = (uint32_t)(in[p + 1u] >> 4) + 2u;
        p += 2u;
        if (!off || off > n) return 0;
        for (uint32_t k = 0; k < ln && n < cap; k++, n++) out[n] = out[n - off];
    }
    return n;
}
/* запись name каталога ISO9660 (файл - с «;1» на диске) */
static int k_iso_find(uint32_t dlba, uint32_t dlen, const char *name, uint32_t *lba, uint32_t *len, int *isdir) {
    uint8_t sec[2048];
    const uint32_t nl = (uint32_t)strlen(name);
    for (uint32_t s = 0; s < (dlen + 2047u) / 2048u && s < 64u; s++) {
        if (!cdrom_image_read_sector(dlba + s, sec)) return 0;
        for (uint32_t o = 0; o + 34u <= 2048u; ) {
            const uint32_t rl = sec[o];
            if (rl < 34u || o + rl > 2048u) break;
            const uint32_t nlen = sec[o + 32u];
            const uint8_t *nm = sec + o + 33u;
            if (nlen >= nl && o + 33u + nlen <= 2048u && !memcmp(nm, name, nl) && (nlen == nl || nm[nl] == ';')) {
                *lba = k_u32(sec + o + 2u); *len = k_u32(sec + o + 10u); *isdir = (sec[o + 25u] & 2) != 0;
                return 1;
            }
            o += rl;
        }
    }
    return 0;
}
/* файл по пути от корня диска: 1 - найден (lba, len), 0 - этой части пути нет (*miss), -1 - диск не читается */
static int k_iso_path(const char *const *path, int n, uint32_t *lba, uint32_t *len, const char **miss) {
    uint8_t pvd[2048];
    if (!cdrom_image_read_sector(16u, pvd) || memcmp(pvd + 1, "CD001", 5)) return -1;
    *lba = k_u32(pvd + 158u); *len = k_u32(pvd + 166u);
    int dir = 1;
    for (int i = 0; i < n; i++)
        if (!dir || !k_iso_find(*lba, *len, path[i], lba, len, &dir)) { *miss = path[i]; return 0; }
    if (dir) { *miss = path[n - 1]; return 0; }
    return 1;
}
/* заголовок движения в распакованном блоке: {адрес кадров, ключей - 1}, 40 ключей по такту подряд, кадры сразу за ключами,
 * корень первого кадра 98, -1305, -236 (удар ногой у вертолёта) */
static int k_frames_find(const uint8_t *b, uint32_t n, uint32_t dest) {
    const uint32_t need = 8u + 4u * K_NKEYS + 80u * K_NKEYS;
    for (uint32_t p = 0; p + need <= n; p += 4u) {
        if (k_u32(b + p + 4u) != (uint32_t)(K_NKEYS - 1) || k_u32(b + p) != dest + p + 8u + 4u * K_NKEYS) continue;
        int ok = 1;
        for (int k = 0; k < K_NKEYS && ok; k++) ok = b[p + 8u + 4u * (uint32_t)k] == 1 && b[p + 9u + 4u * (uint32_t)k] == k;
        const uint8_t *fr = b + p + 8u + 4u * K_NKEYS;
        if (!ok || (int16_t)(fr[0] | fr[1] << 8) != 98 || (int16_t)(fr[2] | fr[3] << 8) != -1305 || (int16_t)(fr[4] | fr[5] << 8) != -236) continue;
        for (int k = 0; k < K_NKEYS; k++, fr += 80) {
            for (int c = 0; c < 3; c++) s_kf_root[k][c] = (int16_t)(fr[2 * c] | fr[2 * c + 1] << 8);
            for (int i = 0; i < 45; i++) {                      /* 45 углов по 12 бит подряд, младшие биты первыми */
                const int bo = 12 * i, by = 12 + (bo >> 3), sh = bo & 7;
                const uint32_t w = (uint32_t)fr[by] | ((uint32_t)fr[by + 1] << 8) | (by + 2 < 80 ? (uint32_t)fr[by + 2] << 16 : 0u);
                s_kf_ang[k][i] = (uint16_t)((w >> sh) & 0xFFFu);
            }
        }
        s_kf_hdr = (dest + p) & 0x1FFFFFu;
        fprintf(stderr, "kick: the motion is read from the disc - ST60D.DAT, block %08X, header at +%06X, %d frames\n", dest, p, K_NKEYS);
        return 1;
    }
    return 0;
}
/* отсчёты (моно, частота rate) -> 44.1 кГц, линейно; последние fade отсчётов входа - в ноль; память - malloc */
static int16_t *k_pcm_441(const int16_t *in, int n, double rate, int fade, int *out_n) {
    const int on = (int)((double)n * 44100.0 / rate);
    int16_t *o = (int16_t *)malloc((size_t)(on > 0 ? on : 1) * sizeof(int16_t));
    if (!o) return NULL;
    for (int i = 0; i < on; i++) {
        const double p = (double)i * rate / 44100.0;
        const int k = (int)p, k1 = k + 1 < n ? k + 1 : k;
        double v = (double)in[k] + ((double)in[k1] - (double)in[k]) * (p - (double)k);
        if (fade > 0 && k >= n - fade) v *= (double)(n - k) / (double)fade;
        o[i] = (int16_t)lround(v);
    }
    *out_n = on > 0 ? on : 0;
    return o;
}
/* ----- звук удара: образец звука комнаты сцены (в сцене игра включает его на кадре 5 движения: высота 0x400 = 11 кГц, громкость
 * 0x18A4 слева и 0x1B6C справа из 0x4000). В файле комнаты образцы лежат как есть, блоками по 16 байт: {сдвиг и фильтр, метки, 28
 * отсчётов по 4 бита}; перед образцом - блок тишины; находим по двум блокам после него */
#define K_SE_PITCH 0x400
#define K_SE_VOL   0x1A08
static void k_se_load(const uint8_t *f, uint32_t n) {
    static const uint8_t sig[32] = { 0x37, 0x04, 0xD0, 0x30, 0x20, 0x0E, 0x4F, 0x0E, 0xC5, 0xCD, 0x13, 0xCD, 0x44, 0x69, 0xCE, 0x23,
                                     0x16, 0x00, 0x14, 0xBD, 0x42, 0x2F, 0x21, 0xF1, 0xD2, 0xEC, 0x32, 0xDC, 0xF0, 0xF1, 0x51, 0x04 };
    static const int f0[5] = { 0, 60, 115, 98, 122 }, f1[5] = { 0, 0, -52, -55, -60 };
    static int16_t pcm[28 * 512];
    KSnd *sd = &s_sound[1];
    if (sd->state) return;
    sd->state = -1;
    for (uint32_t o = 16u; o + 32u <= n; o += 16u) {
        if (f[o] != sig[0] || memcmp(f + o, sig, 32)) continue;
        const uint8_t *b = f + o - 16u;
        int s1 = 0, s2 = 0, np = 0;
        uint32_t nb = 0;
        while (nb < 512u && (o - 16u) + 16u * (nb + 1u) <= n) {
            const uint8_t *q = b + 16u * nb++;
            int sh = q[0] & 15, fl = (q[0] >> 4) & 7;
            if (sh > 12) sh = 9;
            if (fl > 4) fl = 4;
            for (int i = 0; i < 28; i++) {
                int v = (int16_t)(((q[2 + (i >> 1)] >> ((i & 1) * 4)) & 15) << 12) >> sh;
                v += (s1 * f0[fl] + s2 * f1[fl] + 32) >> 6;
                v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
                s2 = s1; s1 = v;
                pcm[np++] = (int16_t)v;
            }
            if (q[1] & 1) break;                                /* блок с меткой конца - последний */
        }
        sd->pcm = k_pcm_441(pcm, np, 44100.0 * K_SE_PITCH / 4096.0, 0, &sd->n);
        if (!sd->pcm) return;
        sd->pos = sd->n; sd->vol = K_SE_VOL * s_o.se_vol / 100 / 4; sd->state = 1;   /* 0x4000 - полная: в 1/4096 */
        fprintf(stderr, "kick: the hit sound is read from the disc - ST60D.DAT at +%06X, %u bytes, %.2f s, volume %d%%\n", o - 16u,
                nb * 16u, (double)sd->n / 44100.0, s_o.se_vol);
        return;
    }
    fprintf(stderr, "kick: no hit sound - its sample is not in ST60D.DAT of this disc\n");
}
static void k_frames_load(void) {
    if (s_kf || (s_kf_tries && (s_tick % 300u))) return;
    static const char *const path[3] = { "PSX", "DATA", "ST60D.DAT" };
    uint32_t lba = 0, len = 0;
    const char *miss = "";
    const int got = k_iso_path(path, 3, &lba, &len, &miss);
    if (got < 0) {
        if (++s_kf_tries >= 5) { s_kf = -1; fprintf(stderr, "kick: the disc image is not readable - no kick motion, the kick is off\n"); }
        return;
    }
    s_kf = -1;
    if (!got) { fprintf(stderr, "kick: %s is not on the disc - no kick motion, the kick is off\n", miss); return; }
    if (len < 0x1000u || len > 0x400000u) { fprintf(stderr, "kick: ST60D.DAT is not a room file (%u bytes) - the kick is off\n", len); return; }
    const uint32_t nsec = (len + 2047u) / 2048u;
    uint8_t *f = (uint8_t *)malloc((size_t)nsec * 2048u), *blk = (uint8_t *)malloc(0x100000u);
    uint32_t s = 0;
    if (f && blk)
        while (s < nsec && cdrom_image_read_sector(lba + s, f + 2048u * s)) s++;
    int found = 0;
    if (f && blk && s == nsec) {
        uint32_t pos = 0x800u;
        for (uint32_t o = 0; o < 0x800u && !found; o += 16u) {              /* записи по 16 байт {вид, размер, куда, параметр} */
            const uint32_t t = k_u32(f + o), sz = k_u32(f + o + 4u), dest = k_u32(f + o + 8u);
            if (t > 20u || !sz || sz > len || pos + sz > nsec * 2048u) break;
            if (t == 7u && (dest & 0xFFE00000u) == 0x80000000u) {
                const uint32_t n = k_lzss(f + pos, sz, blk, 0x100000u);
                if (n) found = k_frames_find(blk, n, dest);
            }
            pos = (pos + sz + 2047u) & ~2047u;
        }
        if (s_o.snd) k_se_load(f, nsec * 2048u);                /* в том же файле - звук удара */
    }
    free(f);
    free(blk);
    if (found) s_kf = 1;
    else fprintf(stderr, "kick: the kick motion is not in ST60D.DAT of this disc (sector %u, %u bytes) - the kick is off\n", lba, len);
}

/* ----- вскрик: выкрик Регины из сцены у вертолёта - /PSX/DATA_XA/STAGE06.XAS, канал 17, с DC_KICK_SHOUT_FROM по
 * DC_KICK_SHOUT_TO миллисекунду канала (840-1200: короткий высокий выкрик, по умолчанию; 1500-2500 - двусложный за ним, по
 * словам игрока это уже реакция Кирка; 0-600 - «Fool!», он был вскриком до 15.11 днём; 840-1200 игрок оставил 15.11).
 * Замер 15.11 в самой сцене (t_scene.py): канал начинает звучать на кадре 13-14 движения
 * удара - после звука удара (кадр 5); её выкрики идут уже со следующим её движением. Сектор XA (моно 18.9 кГц, 4 бита) - 4032
 * отсчёта; h0, h1 - два прошлых отсчёта фильтра: читаем на сектор раньше, чтобы фильтр вошёл в дорожку */
#define K_SND_CH   17                           /* канал реплик сцены у вертолёта в STAGE06.XAS */
#define K_SND_MAXSEC 18                         /* секторов канала на вскрик, не больше (3 с и сектор разгона) */
static int k_xa_mono(const uint8_t *raw, int16_t *out, int *h0, int *h1) {
    static const int k0[4] = { 0, 60, 115, 98 }, k1[4] = { 0, 0, -52, -55 };
    int n = 0;
    for (int g = 0; g < 18; g++) {
        const uint8_t *grp = raw + 24 + g * 128;
        for (int blk = 0; blk < 4; blk++)
            for (int nib = 0; nib < 2; nib++) {
                const uint8_t hdr = grp[4 + blk * 2 + nib];
                int shift = 12 - (hdr & 0x0F);
                if (shift < 0) shift = 0;
                const int f = (hdr >> 4) & 3;
                for (int i = 0; i < 28; i++) {
                    const uint8_t b = grp[16 + blk + i * 4];
                    int s = nib ? (b >> 4) & 0x0F : b & 0x0F;
                    if (s >= 8) s -= 16;
                    int v = s * (1 << shift) + ((k0[f] * *h0 + k1[f] * *h1 + 32) >> 6);
                    v = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
                    *h1 = *h0; *h0 = v;
                    out[n++] = (int16_t)v;
                }
            }
    }
    return n;
}
static void k_snd_load(void) {
    KSnd *sd = &s_sound[0];
    if (sd->state || s_kf != 1) return;         /* после кадров: диск читается */
    sd->state = -1;
    static const char *const path[3] = { "PSX", "DATA_XA", "STAGE06.XAS" };
    uint32_t lba = 0, len = 0;
    const char *miss = "";
    if (k_iso_path(path, 3, &lba, &len, &miss) <= 0) { fprintf(stderr, "kick: no shout - %s is not on the disc\n", miss); return; }
    const int a_smp = s_o.shout_from * 189 / 10, b_smp = s_o.shout_to * 189 / 10;   /* 18.9 отсчёта на миллисекунду */
    const int sec0 = a_smp / 4032, warm = sec0 > 0 ? 1 : 0;
    int sec1 = (b_smp - 1) / 4032;
    if (sec1 - sec0 + 1 + warm > K_SND_MAXSEC) sec1 = sec0 + K_SND_MAXSEC - warm - 1;
    s_snd_lba = lba + K_SND_CH + 32u * (uint32_t)sec0;
    if (!s_o.snd) return;
    static int16_t pcm[K_SND_MAXSEC * 4032];
    uint8_t raw[2352];
    int h0 = 0, h1 = 0, n = 0;
    for (int i = sec0 - warm; i <= sec1; i++) {
        const uint32_t sl = lba + K_SND_CH + 32u * (uint32_t)i;
        if (!cdrom_image_read_raw(sl, raw) || raw[17] != K_SND_CH || !(raw[18] & 4) || (raw[19] & 0x3D) != 0x04) {
            fprintf(stderr, "kick: no shout - sector %u of the disc is not speech of channel %d (file %u channel %u submode %02X coding "
                            "%02X)\n", sl, K_SND_CH, raw[16], raw[17], raw[18], raw[19]);
            return;
        }
        n += k_xa_mono(raw, pcm + n, &h0, &h1);
    }
    const int off = a_smp - (sec0 - warm) * 4032;
    int take = b_smp - a_smp;
    if (off + take > n) take = n - off;
    if (take < 100) { fprintf(stderr, "kick: no shout - nothing to take between %d and %d ms of the channel\n", s_o.shout_from, s_o.shout_to); return; }
    const int fin = 18900 * 4 / 1000;           /* начало - 4 мс из нуля: место реза может прийтись не на тишину дорожки */
    int peak = 0;
    for (int i = 0; i < take; i++) {
        if (i < fin) pcm[off + i] = (int16_t)(pcm[off + i] * i / fin);
        const int a = pcm[off + i] < 0 ? -pcm[off + i] : pcm[off + i];
        if (a > peak) peak = a;
    }
    sd->pcm = k_pcm_441(pcm + off, take, 18900.0, 18900 * 40 / 1000, &sd->n);   /* конец - 40 мс в ноль */
    if (!sd->pcm) return;
    sd->pos = sd->n; sd->vol = 4096 * s_o.shout_vol / 100; sd->state = 1;
    fprintf(stderr, "kick: the shout is read from the disc - STAGE06.XAS at sector %u, channel %d, %d-%d ms of it (its sectors %d-%d, "
                    "disc sector %u), %.2f s, peak %d, volume %d%%\n", lba, K_SND_CH, s_o.shout_from, s_o.shout_to, sec0, sec1, s_snd_lba,
            (double)take / 18900.0, peak, s_o.shout_vol);
}
static void k_snd_play(int k) {
    KSnd *sd = &s_sound[k];
    if (sd->state != 1 || !s_o.snd || sd->vol <= 0) return;
    sd->pos = 0;
    g_dc_kick_snd_on = 1;
}
/* spu.c: на каждом отсчёте, пока g_dc_kick_snd_on - звуки удара поверх звука игры (до общей громкости) */
void dc_kick_snd_mix(int32_t *l, int32_t *r) {
    int live = 0;
    for (int k = 0; k < 2; k++) {
        KSnd *sd = &s_sound[k];
        const int p = sd->pos;
        if (!sd->pcm || p >= sd->n) continue;
        const int32_t v = ((int32_t)sd->pcm[p] * sd->vol) >> 12;
        *l += v; *r += v;
        sd->pos = p + 1;
        live = 1;
    }
    if (!live) g_dc_kick_snd_on = 0;
}

/* ===== враги ================================================================================================================= */
static void k_flag5_off(uint8_t *r, int bit) {                 /* как func_8004A840(5, bit, 0): флаг «спит» */
    const uint32_t tab = rd32(r, K_FLAGS + 5u * 8u) & 0x1FFFFFu;
    const uint32_t wa = tab + 4u * ((uint32_t)bit >> 5);
    if (tab < 0x10000u || wa + 4u > 0x200000u) return;
    wr32(r, wa, rd32(r, wa) & ~(1u << (bit & 31)));
}
static float k_dist(const uint8_t *r, uint32_t a, float *dx, float *dz) {
    const float x = (float)(rd16(r, a + 0x20u) - rd16(r, K_REG + 0x20u)), z = (float)(rd16(r, a + 0x24u) - rd16(r, K_REG + 0x24u));
    if (dx) *dx = x;
    if (dz) *dz = z;
    return sqrtf(x * x + z * z);
}
/* попадание в голову: свежая точка луча перекрестия на этом существе - у узла головы (3) или челюсти (4) */
static int k_head_hit(const uint8_t *r, uint32_t a, int s) {
    if ((g_aim_hit_actor & 0x1FFFFFu) != a || s_frame_count - g_aim_hit_vb > 45u) return 0;
    const uint32_t nodes = rd32(r, a + 0x4Cu) & 0x1FFFFFu, nb = rd32(r, a + 0x50u);
    if (nodes < 0x10000u || nb < 5u || nb > 64u || nodes + 172u * 5u > 0x200000u) return 0;
    float best = 1e9f;
    for (uint32_t n = 3; n <= 4; n++) {
        const uint32_t p = nodes + 172u * n + 20u;
        const float dx = (float)(int32_t)rd32(r, p) - g_aim_hit_pt[0], dy = (float)(int32_t)rd32(r, p + 4u) - g_aim_hit_pt[1],
                    dz = (float)(int32_t)rd32(r, p + 8u) - g_aim_hit_pt[2];
        const float d = sqrtf(dx * dx + dy * dy + dz * dz);
        if (d < best) best = d;
    }
    if (s_o.log) fprintf(stderr, "kick: slot %d - the crosshair point is %.0f from its head (a head hit within %d)\n", s, (double)best, s_o.head_r);
    return best <= (float)s_o.head_r;
}
static int k_stun_ask(uint8_t *r, int s, const char *why) {
    KEnemy *e = &s_e[s];
    const uint32_t a = K_ACT + 608u * (uint32_t)s;
    const int mode = r[a + 0x3Cu];
    const char *no = NULL;
    if (!e->alive) no = "no raptor in the slot";
    else if (dc_orig_pure()) no = "the original game type without additions";
    else if (!g_dc_kick_opt) no = "the menu item Stun Kick is off";
    else if (e->stun) no = "already stunned";
    else if (s_tick < e->cool) no = "it rests after the last stun";
    else if (mode != 1 && mode != 2) no = "its stage does not allow";
    else if (mode == 2 && r[a + 0x1C3u]) no = "it is knocked down";
    else if (rd16(r, a + 0x118u) <= 0) no = "it is dying";
    else if (rd16(r, a + 0x194u) > 0) no = "a dart of the game is already counting";
    if (no) {
        if (s_o.log) fprintf(stderr, "kick: slot %d - no stun (%s): %s\n", s, why, no);
        return 0;
    }
    wr16(r, a + 0x194u, 1);
    e->stun = 1; e->stun_t = s_tick; e->why_said = 0;
    fprintf(stderr, "kick: slot %d critically stunned (%s) - the game takes it into the stagger (state %d %02X %02X, hp %d) tick=%llu\n",
            s, why, mode, r[a + 0x3Du], r[a + 0x3Eu], rd16(r, a + 0x118u), (unsigned long long)s_tick);
    return 1;
}
static void k_stun_end(uint8_t *r, int s, int t) {
    KEnemy *e = &s_e[s];
    const uint32_t a = K_ACT + 608u * (uint32_t)s;
    wr32(r, a + 0x3Cu, 0x00000201u);                           /* обычный режим, действие после реакции */
    wr16(r, a + 0x12Cu, 0);
    k_flag5_off(r, r[a + 0x163u]);
    e->stun = 0; e->cool = s_tick + (uint64_t)s_o.cool_ticks;
    fprintf(stderr, "kick: slot %d - the kick window is over at tick %d of the stagger, it is back in its usual stage (no fall) tick=%llu\n",
            s, t, (unsigned long long)s_tick);
}
#define K_STUN_HARD 72                          /* движение 21: с 74-го такта раптор уже падает */
static void k_enemy(uint8_t *r, int s, int scene) {
    KEnemy *e = &s_e[s];
    const uint32_t a = K_ACT + 608u * (uint32_t)s;
    if (!((r[a + 48u] & 1) && r[a + 80u] == 0x15)) {            /* нет существа или не раптор */
        if (e->alive) memset(e, 0, sizeof *e);
        return;
    }
    const int hp = rd16(r, a + 0x118u), mode = r[a + 0x3Cu], act = r[a + 0x3Du], sub = r[a + 0x3Eu];
    if (!e->alive) { memset(e, 0, sizeof *e); e->alive = 1; e->hp = hp; }
    if (hp < e->hp && !scene) {
        const int d = e->hp - hp, cls = r[a + 0x1A0u] >> 4, kind = r[a + 0x1A1u] & 0x0F;
        if (cls == 1 && kind >= 2 && kind <= 5) {               /* дротик: шатание и сон - как в игре */
            if (e->stun) { e->stun = 0; fprintf(stderr, "kick: slot %d is hit by a dart - its stagger is the game's own now (it will sleep)\n", s); }
        } else if (hp > 0) {
            e->ring[e->rn & 7].t = s_tick; e->ring[e->rn & 7].d = d; e->rn++;
            int sum = 0;
            for (int i = 0; i < 8; i++) if (e->ring[i].d && s_tick - e->ring[i].t <= (uint64_t)s_o.burst_ticks) sum += e->ring[i].d;
            const int mx = rd16(r, a + 0x11Au);
            const int need = (mx > 0 && s_o.burst_pct > 0) ? (mx * s_o.burst_pct + 99) / 100 : s_o.burst_dmg;
            const int head = s_o.head && k_head_hit(r, a, s);
            if (s_o.log)
                fprintf(stderr, "kick: slot %d takes %d (weapon class %d, ammo %d), hp %d of %d; %d in the last %.1f s, stun from %d%s\n",
                        s, d, cls, kind, hp, mx, sum, (double)s_o.burst_ticks / 30.0, need, head ? "; a head hit" : "");
            if (head) k_stun_ask(r, s, "a head hit");
            else if (need > 0 && sum >= need) k_stun_ask(r, s, "damage over time");
        }
    }
    e->hp = hp;
    if (e->stun == 1) {
        if (mode == 5 && act == 0) {
            e->stun = 2;
            k_flag5_off(r, r[a + 0x163u]);                      /* флаг «спит» ставит вход в шатание; сна не будет */
            fprintf(stderr, "kick: slot %d staggers - the button is taken until tick %d of the stagger, it ends at tick %d tick=%llu\n", s,
                    K_STUN_HARD - s_c0 - s_hit_i - 1, s_o.stun_ticks, (unsigned long long)s_tick);
        } else if (mode == 3 || hp <= 0 || (mode == 2 && r[a + 0x1C3u]) || s_tick - e->stun_t > 150u) {
            if (rd16(r, a + 0x194u) == 1) wr16(r, a + 0x194u, 0);
            e->stun = 0;
            fprintf(stderr, "kick: slot %d - the stun is dropped (state %d %02X %02X, hp %d: knocked down, dying or busy too long)\n", s, mode,
                    act, sub, hp);
        }
    } else if (e->stun == 2) {
        const int t = rd16(r, a + 0x60u);
        if (!(mode == 5 && act == 0)) {                         /* сбит попаданием, убит */
            e->stun = 0; e->cool = s_tick + (uint64_t)s_o.cool_ticks;
            fprintf(stderr, "kick: slot %d - its stagger is ended by the game (state %d %02X %02X, hp %d) tick=%llu\n", s, mode, act, sub, hp,
                    (unsigned long long)s_tick);
        } else if (sub == 1 && t >= s_o.stun_ticks && (t >= K_STUN_HARD || !(s_k.on && !s_k.hit))) {
            k_stun_end(r, s, t);                                /* пока удар ещё не дошёл - ждём его (не дольше такта 72) */
        }
    }
}

/* ===== неуязвимость на время удара =========================================================================================== */
/* debug_server.c, вход каждой функции игры, пока g_dc_kick_guard: в коде раптора (его ход и действия, с функциями, которые он
 * зовёт) у Регины стоят биты «в реакции» и «не ранить» - его атаки не начинаются и не ранят; как только код раптора вернулся
 * (вход функции вне его кода на уровне стека его вызова или выше) - биты как были: её ход, камера и ввод мода их не видят */
/* ОПОРНАЯ НОГА (15.11 днём). Ход Регины (func_8004D034) после сдвига на вектор зовёт func_80065A80, когда стоит бит 0 её флагов
 * +0x1C0: у кадра движения с меткой 0x80 она вычитает из её места то, на что сдвинулась опорная ступня (узел +0x184 / +0x188) -
 * нога «стоит» на полу, а тело идёт от неё. В стойке прицела (действие 6), на опускании оружия и на остановке с бега такие
 * кадры идут подряд: сдвиг рывка двигал и ступню, и функция тем же тактом возвращала её место (журнал игрока: рывок 1700 и 537
 * пропал, удар прошёл мимо; замер kick3\t2.py с трассировкой места). На время удара у функции для Регины подменён байт +0x18C
 * (не ноль - он вместо меток кадра) на 0x10: меток 0xE0 в нём нет, функция выходит, ничего не тронув; на входе следующей функции
 * байт возвращён. Позу в это время всё равно кладём мы. DC_KICK_FOOT_FREE=0 - как было */
static int s_foot_set = 0;
static uint8_t s_foot_old = 0;
void dc_kick_foot_hook(CPUState *cpu) {
    uint8_t *r = memory_get_ram_ptr();
    if (!r || !s_k.on || !s_o.foot_free || s_foot_set || (cpu->gpr[4] & 0x1FFFFFu) != K_REG) return;
    s_foot_old = r[K_REG + 0x18Cu];
    r[K_REG + 0x18Cu] = 0x10u;
    s_foot_set = 1;
}
void dc_kick_guard_fn(uint32_t fn, uint32_t sp) {
    uint8_t *r = memory_get_ram_ptr();
    if (!r) return;
    if (s_o.log && s_k.on) {                                    /* DC_KICK_LOG=1: кто двигает её во время удара - место на входе каждой функции */
        static int lx = 0x7FFFFFFF, lz = 0, ln = -1;
        static uint32_t lf = 0;
        const int x = rd16(r, K_REG + 0x20u), z = rd16(r, K_REG + 0x24u);
        if (ln != s_k.n) { ln = s_k.n; lx = x; lz = z; }
        if (x != lx || z != lz) {
            if (s_k.tick <= 16)
                fprintf(stderr, "kick: #%d her place %d %d -> %d %d, seen at the entry of %08X (the function entered before it: %08X), "
                                "kick tick %d, her state %d %02X %02X, body %d %d\n", s_k.n, lx, lz, x, z, fn, lf, s_k.tick,
                        r[K_REG + 0x3Cu], r[K_REG + 0x3Du], r[K_REG + 0x3Eu], rd16(r, K_REG + 0x13Cu), rd16(r, K_REG + 0x13Eu));
            lx = x; lz = z;
        }
        lf = fn;
    }
    if (s_foot_set && fn != 0x80065A80u) {                      /* func_80065A80 вернулась: её байт меток шага - как был */
        r[K_REG + 0x18Cu] = s_foot_old;
        s_foot_set = 0;
    }
    if (!s_o.invuln && s_port_guard <= 0) return;               /* неуязвимость выключена: дальше - только её биты */
    if (fn >= 0x8002FAACu && fn < 0x80040D90u) {               /* код раптора (14.12: границы - полные адреса, их переносит make_version.py) */
        if (!s_guard_set) { s_guard_keep = (uint8_t)(r[K_REG + 0x11Eu] & 0x81u); s_guard_set = 1; s_guard_sp = sp; }
        else if (sp > s_guard_sp) s_guard_sp = sp;              /* вход выше по стеку: уровень вызова кода раптора - этот */
        r[K_REG + 0x11Eu] |= 0x81u;
    } else if (s_guard_set && sp >= s_guard_sp) {               /* функция вне его кода на том же уровне стека: код раптора вернулся */
        r[K_REG + 0x11Eu] = (uint8_t)((r[K_REG + 0x11Eu] & ~0x81u) | s_guard_keep);
        s_guard_set = 0;
    }
}
static int s_guard_late = 0;                    /* сколько раз биты дожили до конца такта (журнал: должно быть 0) */
static void k_guard_back(uint8_t *r) {                          /* биты - как были (конец такта, конец удара) */
    if (!s_guard_set) return;
    s_guard_late++;
    r[K_REG + 0x11Eu] = (uint8_t)((r[K_REG + 0x11Eu] & ~0x81u) | s_guard_keep);
    s_guard_set = 0;
}
static void k_guard_off(uint8_t *r) { g_dc_kick_guard = 0; k_guard_back(r); }

static void k_forget(void) {
    memset(s_e, 0, sizeof s_e);
    s_prev_rm = 0; s_grab = -1; s_ready = -1; s_mark = -1; s_req = 0; s_port_stun = 0; s_port_kick = 0; s_port_guard = 0;
    s_k.on = 0;
    g_dc_kick_guard = 0; s_guard_set = 0; s_foot_set = 0;       /* RAM после загрузки - из сейва: биты не возвращаем */
    memset(s_kb, 0, sizeof s_kb);
    g_dc_kick_move = 0;
}

/* Регина вырвалась: её режим 5 (держит динозавр) кончился, она жива - тот, кто держал, оглушён */
static void k_escape_watch(uint8_t *r) {
    const int rm = r[K_REG + 0x3Cu];
    if (rm == 5) {
        const uint32_t h = rd32(r, K_REG + 0x1DCu) & 0x1FFFFFu;
        if (h >= K_ACT && h < K_ACT + 608u * K_NENEMY && (h - K_ACT) % 608u == 0u) s_grab = (int)((h - K_ACT) / 608u);
    } else if (s_prev_rm == 5) {
        if (s_grab >= 0 && s_o.escape && rd16(r, K_REG + 0x118u) > 0) {
            const float d = k_dist(r, K_ACT + 608u * (uint32_t)s_grab, NULL, NULL);
            fprintf(stderr, "kick: Regina is free of the grab of slot %d (her stage %d, it is %.0f away) tick=%llu\n", s_grab, rm, (double)d,
                    (unsigned long long)s_tick);
            if (d <= 3000.f) k_stun_ask(r, s_grab, "she broke free of its grab");
        }
        s_grab = -1;
    }
    s_prev_rm = rm;
}

/* ===== удар ================================================================================================================== */
/* можно ли сейчас: мир, управление (режим 1), действия управления - стоит (0), идёт (1), бежит (5), целится и стреляет (6),
 * разворот (9; замер kp5.py 14.11: подход к врагу после выстрела часто начинается с него, окно не должно моргать), и повороты и
 * шаг назад танкового управления (2-4) */
/* почему удар сейчас нельзя (0 - можно): 1 не мир, 2 сцена, 4 скрипт держит её, 8 меню, 16 оригинальный тип без новшеств, 32 её
 * режим не управление, 64 мертва, 128 действие не из списка, 256 пункт меню Stun Kick выключен (14.12) */
static int k_why(const uint8_t *r) {
    const uint8_t *s = r + K_REG + 0x3Cu;
    return (r[K_SCREEN] != 3 ? 1 : 0) | (dc_scene_bit(r) ? 2 : 0) | ((r[K_HOLD] & 4) ? 4 : 0) | (dc_menu_is_open() ? 8 : 0) |
           (dc_orig_pure() ? 16 : 0) | (s[0] != 1 ? 32 : 0) | (rd16(r, K_REG + 0x118u) <= 0 ? 64 : 0) | ((s[1] <= 6 || s[1] == 9) ? 0 : 128) |
           (g_dc_kick_opt ? 0 : 256);
}
static int k_can(const uint8_t *r) { return k_why(r) == 0; }
/* ближайший оглушённый нами раптор ближе range, до которого удар ещё успеет; -1 - нет. Окно открыто с самого крита: пока он
 * вздрагивает от попадания (режим 2, просьба уже стоит) и пока шатается; удар, начатый под конец шатания, оно ждёт до такта 72 */
static int k_target(const uint8_t *r, int range) {
    int best = -1;
    float bd = (float)range;
    for (int s = 0; s < K_NENEMY; s++) {
        const uint32_t a = K_ACT + 608u * (uint32_t)s;
        if (s_e[s].stun == 1) {
            if (r[a + 0x3Cu] != 2 || r[a + 0x1C3u]) continue;
        } else if (s_e[s].stun == 2) {
            if (r[a + 0x3Cu] != 5 || r[a + 0x3Du] != 0) continue;
            const int t = r[a + 0x3Eu] == 1 ? rd16(r, a + 0x60u) : 0;
            if (t + s_c0 + s_hit_i + 1 > (s_o.stun_ticks > K_STUN_HARD ? s_o.stun_ticks : K_STUN_HARD)) continue;
        } else continue;
        const float d = k_dist(r, a, NULL, NULL);
        if (d <= bd) { bd = d; best = s; }
    }
    return best;
}
static float k_smooth(float u) { u = u < 0.f ? 0.f : u > 1.f ? 1.f : u; return u * u * (3.f - 2.f * u); }
/* такт t удара (1..total): какой кадр движения (дробный) и с каким весом он лежит поверх позы игры */
static float k_clip_pos(int t, float *w) {
    const int last = s_nseq - 1, i = t - s_c0;                  /* s_c0: первый кадр - с концом входа или (DC_KICK_IN_PLAY) с первого такта */
    if (i > last) { *w = 1.f - k_smooth((float)(i - last) / (float)s_o.t_out); return s_seq[last]; }
    *w = t < s_o.t_in ? k_smooth((float)t / (float)s_o.t_in) : 1.f;
    return s_seq[i < 0 ? 0 : i];
}
static void k_frame_pair(float pos, int *f0, int *f1, float *u) {
    int a = (int)floorf(pos);
    if (a < 0) a = 0;
    if (a > K_NKEYS - 1) a = K_NKEYS - 1;
    *f0 = a; *f1 = a + 1 < K_NKEYS ? a + 1 : a;
    *u = pos - (float)a;
    if (*u < 0.f) *u = 0.f;
    if (*u > 1.f) *u = 1.f;
}
/* путь корня по полу от первого кадра удара: вбок (x) и вперёд (z), в системе Регины */
static void k_travel(float pos, float *x, float *z) {
    int f0, f1;
    float u;
    k_frame_pair(pos, &f0, &f1, &u);
    *x = (float)s_kf_root[f0][0] + (float)(s_kf_root[f1][0] - s_kf_root[f0][0]) * u - (float)s_kf_root[s_o.f_from][0];
    *z = (float)s_kf_root[f0][2] + (float)(s_kf_root[f1][2] - s_kf_root[f0][2]) * u - (float)s_kf_root[s_o.f_from][2];
}
static float k_lunge_at(int t) {                                /* рывок к такту t: быстро с места, к концу гаснет */
    float u = (float)t / (float)(s_k.dash_n > 0 ? s_k.dash_n : 1);
    if (u > 1.f) u = 1.f;
    return s_k.lunge * (1.f - (1.f - u) * (1.f - u));
}
static float k_carry_at(int t) {                                /* подача вперёд после попадания к такту t: так же */
    if (!s_k.hit || s_k.carry <= 0.f) return 0.f;
    float u = (float)(t - s_k.carry_t + 1) / (float)s_o.carry_ticks;
    if (u < 0.f) u = 0.f;
    if (u > 1.f) u = 1.f;
    return s_k.carry * (1.f - (1.f - u) * (1.f - u));
}
static int dc_kick_hold_pad_now(void) { return s_k.on && s_k.tick < s_k.total - s_o.out_free; }

static void k_start(uint8_t *r, int target) {
    memset(&s_k, 0, sizeof s_k);
    s_k.target = target;
    s_k.moved = -1;
    s_k.yaw0 = s_k.yaw1 = rd16(r, K_REG + 0x2Au) & 0xFFF;
    const float h0 = (float)s_k.yaw0 * 6.2831853f / 4096.f;
    float d = 0.f, ux = sinf(h0), uz = cosf(h0), L = (float)s_o.lunge;   /* без цели (порт) - рывок целиком, куда смотрит */
    if (target >= 0) {
        const uint32_t a = K_ACT + 608u * (uint32_t)target, nodes = rd32(r, a + 0x4Cu) & 0x1FFFFFu, nb = rd32(r, a + 0x50u);
        s_k.tx = (float)rd16(r, a + 0x20u); s_k.tz = (float)rd16(r, a + 0x24u);
        if (s_o.aim_head && nodes >= 0x10000u && nb >= 5u && nb <= 64u && nodes + 172u * 5u <= 0x200000u) {
            s_k.tx = (float)(int32_t)rd32(r, nodes + 172u * 3u + 20u);      /* узел головы */
            s_k.tz = (float)(int32_t)rd32(r, nodes + 172u * 3u + 28u);
        }
        s_k.have_t = 1;
        const float dx = s_k.tx - (float)rd16(r, K_REG + 0x20u), dz = s_k.tz - (float)rd16(r, K_REG + 0x24u);
        d = sqrtf(dx * dx + dz * dz);
        if (d > 1.f) {
            s_k.yaw1 = (int)lroundf(atan2f(dx, dz) * 4096.f / 6.2831853f) & 0xFFF;   /* курс: вперёд = (sin, cos) */
            ux = dx / d; uz = dz / d;
        }
        L = d - (float)s_o.ideal;
    }
    if (L > (float)s_o.lunge) L = (float)s_o.lunge;
    for (int s = 0; s < K_NENEMY; s++) {                        /* чужой динозавр на пути: не сквозь него */
        if (s == target || !s_e[s].alive) continue;
        float ex, ez;
        k_dist(r, K_ACT + 608u * (uint32_t)s, &ex, &ez);
        const float along = ex * ux + ez * uz, side = fabsf(ex * uz - ez * ux);
        if (along > 0.f && side < (float)s_o.body_r && along - (float)s_o.body_r < L) L = along - (float)s_o.body_r;
    }
    if (L < 0.f) L = 0.f;
    s_k.lunge = L;
    s_k.dash_n = (int)ceilf(L / (float)s_o.burst);
    if (s_k.dash_n < 3) s_k.dash_n = 3;
    if (s_k.dash_n > s_o.lunge_ticks) s_k.dash_n = s_o.lunge_ticks;
    s_k.x0 = (float)rd16(r, K_REG + 0x20u); s_k.z0 = (float)rd16(r, K_REG + 0x24u);
    s_k.ux = ux; s_k.uz = uz;
    if (s_o.stand && r[K_REG + 0x3Du] != 0) {                   /* из прицела, с хода, из поворота - в стойку: сдвиг игры там держит */
        if (s_o.log) fprintf(stderr, "kick: her action %02X %02X is set to standing for the kick\n", r[K_REG + 0x3Du], r[K_REG + 0x3Eu]);
        wr32(r, K_REG + 0x3Cu, 1u);                             /* режим 1, действие 0, подшаг 0: стойку игра заводит сама */
    }
    s_k.total = s_c0 + s_nseq - 1 + s_o.t_out;
    g_dc_kick_guard = 1;                                        /* вход каждой функции игры: неуязвимость (если включена) и опорная нога */
    g_dc_kick_move = 1;
    static int n = 0;
    s_k.n = ++n;
    s_k.on = 1;
    fprintf(stderr, "kick: #%d starts - target slot %d: its %s is %.0f away (its body %.0f), her heading %d -> %d, dash %.0f, %d ticks in "
                    "all (her state %d %02X %02X) tick=%llu f=%llu\n", n, target, s_o.aim_head ? "head" : "body", (double)d,
            target >= 0 ? (double)k_dist(r, K_ACT + 608u * (uint32_t)target, NULL, NULL) : -1.0, s_k.yaw0, s_k.yaw1, (double)L, s_k.total,
            r[K_REG + 0x3Cu], r[K_REG + 0x3Du], r[K_REG + 0x3Eu], (unsigned long long)s_tick, (unsigned long long)s_frame_count);
    if (s_shout_t <= 0) k_snd_play(0);                          /* вскрик - с самого начала удара */
}
/* урон удара: как выстрел дробовика в упор - строка дроби таблицы урона игры (её набор по K_DIFF), четвёртая пара, середина
 * разброса, x1.45 (замер 15.11, probe2.py: дробь с 1.5 м - урон 261-297, здоровья уходит 373-397); DC_KICK_DMG - своё число */
static int k_dmg_now(const uint8_t *r, int *cell) {
    const uint32_t t = (r[K_DIFF] ? K_DMG_B : K_DMG_A) + 16u;
    const int base = rd16(r, t + 12u) & 0xFFFF, rnd = rd16(r, t + 14u) & 0xFFFF;
    int c = base + rnd / 2;
    if (c < 50 || c > 5000) c = 275;
    int d = c * 145 / 100;
    if (s_o.dmg > 0) { d = s_o.dmg; c = d * 100 / 145; }
    *cell = c;
    return d;
}
/* попадание удара по раптору s: урон и реакция «сбит с ног» самой игры (хвост обработчиков попадания 0x800433CC) */
static int k_hit(uint8_t *r, int s, int dmg, int cell, float dx, float dz, float d) {
    KEnemy *e = &s_e[s];
    const uint32_t a = K_ACT + 608u * (uint32_t)s;
    const int mode = r[a + 0x3Cu], act = r[a + 0x3Du], hp0 = rd16(r, a + 0x118u);
    if (!e->alive || mode == 0 || mode == 3 || (mode == 4 && act != 6) || (r[a + 0x11Eu] & 0x41) || hp0 <= 0) return 0;
    const int hp = hp0 - dmg < -30000 ? -30000 : hp0 - dmg;
    wr16(r, a + 0x118u, hp);
    wr16(r, a + 0x11Cu, cell);
    if (s_o.face && d > 1.f)                                    /* лицом к ней: реакция несёт его назад - от неё */
        wr16(r, a + 0x2Au, (int)lroundf(atan2f(-dx, -dz) * 4096.f / 6.2831853f) & 0xFFF);
    r[a + 0x1C3u] = 1;                                          /* реакция - падение */
    r[a + 0x208u] |= 1;                                         /* насторожен */
    r[a + 0x164u] = 0; r[a + 0x165u] = 0; r[a + 0x166u] = 0; r[a + 0x167u] = 30;   /* как func_80065D50(actor, 0, 0, 30) */
    r[a + 0x11Eu] |= 4;                                         /* реакция уже поставлена */
    wr16(r, a + 0x194u, 0);
    wr32(r, a + 0x3Cu, 2u);                                     /* режим 2, действие 0, подшаг 0 */
    k_flag5_off(r, r[a + 0x163u]);
    e->hp = hp; e->stun = 0; e->cool = s_tick + (uint64_t)s_o.cool_ticks;
    /* отлёт от неё: реакция игры сама несёт сбитого по линии от Регины (func_8003C5A8, таблица 0x8009B4D4, ~1250 ед.); наша
     * прибавка - тем же направлением, через сдвиг игры (dc_kick_move_hook) */
    memset(&s_kb[s], 0, sizeof s_kb[s]);
    if (s_o.knock > 0) {
        const float h = (float)(rd16(r, K_REG + 0x2Au) & 0xFFF) * 6.2831853f / 4096.f;
        s_kb[s].total = (float)s_o.knock;
        s_kb[s].ux = d > 1.f ? dx / d : sinf(h);
        s_kb[s].uz = d > 1.f ? dz / d : cosf(h);
        s_kb[s].stamp = ~(uint64_t)0;
        g_dc_kick_move = 1;
    }
    fprintf(stderr, "kick: #%d hits slot %d at %.0f - hp %d -> %d, state %d %02X -> knocked down tick=%llu\n", s_k.n, s, (double)d, hp0, hp,
            mode, act, (unsigned long long)s_tick);
    return 1;
}
static void k_hit_all(uint8_t *r) {
    const float h = (float)(rd16(r, K_REG + 0x2Au) & 0xFFF) * 6.2831853f / 4096.f, fx = sinf(h), fz = cosf(h);
    int cell = 0;
    const int dmg = k_dmg_now(r, &cell);
    int n = 0;
    for (int s = 0; s < K_NENEMY; s++) {
        if (!s_e[s].alive) continue;
        float dx, dz;
        const float d = k_dist(r, K_ACT + 608u * (uint32_t)s, &dx, &dz);
        const int in = d <= (float)s_o.near_r || (d <= (float)s_o.cone_r && (d < 1.f || (dx * fx + dz * fz) / d >= s_o.cone_cos));
        if (in) n += k_hit(r, s, dmg, cell, dx, dz, d);
    }
    if (!n) fprintf(stderr, "kick: #%d hits nobody (the target slot %d is %.0f away) tick=%llu\n", s_k.n, s_k.target,
                    s_k.target >= 0 ? (double)k_dist(r, K_ACT + 608u * (uint32_t)s_k.target, NULL, NULL) : -1.0, (unsigned long long)s_tick);
}
static void k_kick_tick(uint8_t *r) {
    if (!s_k.on) return;
    if (r[K_REG + 0x3Cu] != 1 || rd16(r, K_REG + 0x118u) <= 0 || dc_scene_bit(r)) {    /* сцена, гибель, чужая реакция - удар оборван */
        fprintf(stderr, "kick: #%d is cut short at its tick %d - her stage is %d tick=%llu\n", s_k.n, s_k.tick, r[K_REG + 0x3Cu],
                (unsigned long long)s_tick);
        s_k.on = 0;
        k_guard_off(r);
        return;
    }
    const int t = ++s_k.tick;
    if (s_o.log)
        fprintf(stderr, "kick: #%d tick %d begins - her place %d %d, state %d %02X %02X, given so far %.0f forward\n", s_k.n, t,
                rd16(r, K_REG + 0x20u), rd16(r, K_REG + 0x24u), r[K_REG + 0x3Cu], r[K_REG + 0x3Du], r[K_REG + 0x3Eu], (double)s_k.az);
    /* курс удара пишется с отметками «наша запись» рулевого слоя (main.cpp, dc_kick_yaw_write). Без них (прогон 15.11, t2.py
     * q: стик назад за миг до удара - игра взяла R2 до замка пада и под ударом вела свой разворот, каждый такт ставя курс
     * «начало + 200 * такт») фильтр курса камеры (memory.c, notsgate) шёл за курсом игры до полоборота, а наш после него
     * считал чужим скачком: на первой свободной развёртке управление видело её развёрнутой, ввод «назад» читался как
     * «вперёд», плавный ход снимался, и следом шёл разворот игры. DC_KICK_YAW_OURS=0 - как было */
    if (t <= s_o.t_in) {                                        /* доворот ровно на цель за такты входа */
        const int d = ((s_k.yaw1 - s_k.yaw0 + 2048) & 0xFFF) - 2048;
        const int q = (s_k.yaw0 + (int)lroundf((float)d * k_smooth((float)t / (float)s_o.t_in))) & 0xFFF;
        if (s_o.yaw_ours) dc_kick_yaw_write(q); else wr16(r, K_REG + 0x2Au, q);
    } else if (dc_kick_hold_pad_now()) {                        /* и дальше курс удара: разворот игры под ударом её не крутит */
        if (s_o.yaw_ours) dc_kick_yaw_write(s_k.yaw1); else wr16(r, K_REG + 0x2Au, s_k.yaw1);
    }
    if (t == s_se_t) k_snd_play(1);
    if (t == s_shout_t) k_snd_play(0);
    const float px = (float)rd16(r, K_REG + 0x20u) - s_k.x0, pz = (float)rd16(r, K_REG + 0x24u) - s_k.z0;
    if (!s_k.hit && t >= s_c0 + s_hit_i) {
        s_k.hit = 1; k_hit_all(r);
        /* подача вперёд вслед за ударом: сколько не хватило до DC_KICK_CARRY от начала удара (рывку было некуда идти) */
        s_k.carry = (float)s_o.carry - (px * s_k.ux + pz * s_k.uz);
        if (s_k.carry < 0.f) s_k.carry = 0.f;
        s_k.carry_t = t;
        if (s_o.log) fprintf(stderr, "kick: #%d at the hit she is %.0f along the kick from its start - %.0f more after it, in %d ticks\n",
                             s_k.n, (double)(px * s_k.ux + pz * s_k.uz), (double)s_k.carry, s_o.carry_ticks);
    }
    /* плавный ход (main.cpp) - с такта, когда наш замок пада снят: хвост замка main.cpp считает в развёртках и отпускает на
     * полтакта раньше такта total - back. Срок прежде ставился ровно на том такте: первая свободная развёртка шла без него, и
     * стик назад включал разворот игры (прогон 15.11, t2.py k) */
    if (!s_k.eased && !dc_kick_hold_pad_now()) {
        s_k.eased = 1;
        s_ease_until = s_o.ease > 0 ? s_tick + (uint64_t)((s_o.out_free > s_o.back ? s_o.out_free - s_o.back : 0) + s_o.ease) : 0;
    }
    if (t >= s_k.total) {
        s_k.on = 0;
        k_guard_off(r);
        fprintf(stderr, "kick: #%d is over - she was sent %.0f forward (dash %.0f in %d ticks, %.0f after the hit), %.0f sideways, and "
                        "moved %.0f along the kick, %.0f across; guard bits outlived raptor code %d times tick=%llu f=%llu\n", s_k.n,
                (double)s_k.az, (double)s_k.lunge, s_k.dash_n, (double)s_k.carry, (double)s_k.ax, (double)(px * s_k.ux + pz * s_k.uz),
                (double)(px * s_k.uz - pz * s_k.ux), s_guard_late, (unsigned long long)s_tick, (unsigned long long)s_frame_count);
    }
}
/* debug_server.c: вход func_80062F94 (a0 - существо, a1 - его вектор хода +0x40; сдвиг на вектор, повёрнутый матрицей существа,
 * столкновения игра считает после). Идёт удар - вектор Регины наш: рывок к цели и путь корня кадров; раз за такт удара */
void dc_kick_move_hook(CPUState *cpu) {
    const uint32_t a0 = cpu->gpr[4] & 0x1FFFFFu, a1 = cpu->gpr[5] & 0x1FFFFFu;
    uint8_t *r = memory_get_ram_ptr();
    if (!r || a1 != a0 + 0x40u) return;
    if (a0 >= K_ACT && a0 < K_ACT + 608u * K_NENEMY && (a0 - K_ACT) % 608u == 0u) {   /* сбитый ударом раптор: отлёт от неё */
        KKnock *k = &s_kb[(a0 - K_ACT) / 608u];
        if (k->wrote) {                                         /* ещё один сдвиг того же такта: прибавка только в первом */
            k->wrote = 0;
            if (rd16(r, a0 + 0x40u) == (int16_t)k->wx && rd16(r, a0 + 0x44u) == (int16_t)k->wz) {
                wr16(r, a0 + 0x40u, k->ox);
                wr16(r, a0 + 0x44u, k->oz);
            }
        }
        if (k->total <= 0.f || k->stamp == s_tick) return;      /* раз за такт */
        k->stamp = s_tick;
        const int mode = r[a0 + 0x3Cu];
        if (mode != 2 && mode != 3) { k->total = 0.f; return; } /* реакция кончилась раньше - прибавка тоже */
        float u = (float)++k->n / (float)s_o.knock_ticks;
        if (u > 1.f) u = 1.f;
        const float step = k->total * (1.f - (1.f - u) * (1.f - u)) - k->done;   /* быстро с удара, к концу гаснет */
        k->done += step;
        /* вектор хода - в системе существа: вперёд (+z) = (sin, cos) его курса, вправо (+x) = (cos, -sin); наша прибавка - к тому,
         * что в нём уже лежит (движение кадров его падения) */
        const float h = (float)(rd16(r, a0 + 0x2Au) & 0xFFF) * 6.2831853f / 4096.f, sh = sinf(h), ch = cosf(h);
        k->ox = rd16(r, a0 + 0x40u); k->oz = rd16(r, a0 + 0x44u);
        k->wx = k->ox + (int)lroundf(step * (k->ux * ch - k->uz * sh));
        k->wz = k->oz + (int)lroundf(step * (k->ux * sh + k->uz * ch));
        wr16(r, a0 + 0x40u, k->wx);
        wr16(r, a0 + 0x44u, k->wz);
        k->wrote = 1;                                           /* конец такта вернёт вектор (dc_kick_frame) */
        if (k->n >= s_o.knock_ticks) {
            fprintf(stderr, "kick: slot %d - our share of the knock-back is given: %.0f in %d ticks tick=%llu\n",
                    (int)((a0 - K_ACT) / 608u), (double)k->done, k->n, (unsigned long long)s_tick);
            k->total = 0.f;
        }
        return;
    }
    if (a0 == K_REG && s_k.on && s_o.log)
        fprintf(stderr, "kick: #%d move call for her from %08X at kick tick %d (given this tick %d) - her state %d %02X %02X, the game's "
                        "vector %d %d, place %d %d\n", s_k.n, (unsigned)cpu->gpr[31], s_k.tick, s_k.moved == s_k.tick, r[K_REG + 0x3Cu],
                r[K_REG + 0x3Du], r[K_REG + 0x3Eu], rd16(r, K_REG + 0x40u), rd16(r, K_REG + 0x44u), rd16(r, K_REG + 0x20u),
                rd16(r, K_REG + 0x24u));
    if (a0 != K_REG || !s_k.on || s_kf != 1 || s_k.moved == s_k.tick) return;
    s_k.moved = s_k.tick;
    float w, cx, cz;
    k_travel(k_clip_pos(s_k.tick, &w), &cx, &cz);
    float dz = k_lunge_at(s_k.tick) + k_carry_at(s_k.tick) + cz - s_k.skip - s_k.az, dx = cx - s_k.ax;
    if (dz > (float)s_o.step_max) dz = (float)s_o.step_max;
    if (dz < -(float)s_o.step_max) dz = -(float)s_o.step_max;
    if (s_k.have_t && !s_k.hit && dz > 0.f) {                   /* цель ближе, чем думали: дальше места удара не идём */
        const float qx = s_k.tx - (float)rd16(r, K_REG + 0x20u), qz = s_k.tz - (float)rd16(r, K_REG + 0x24u);
        const float room = sqrtf(qx * qx + qz * qz) - (float)s_o.ideal;
        if (dz > room) { const float keep = room > 0.f ? room : 0.f; s_k.skip += dz - keep; dz = keep; }
    }
    const int iz = (int)lroundf(dz), ix = (int)lroundf(dx);
    /* путь - по направлению удара в мире (вперёд (ux, uz), вправо (uz, -ux)); вектор хода - в её системе на этот такт: пока
     * курс ещё доворачивается на цель (такты входа), рывок всё равно идёт прямо к ней.
     * 15.11 днём: её система - матрица, на которую игра сейчас умножит вектор (a0 + 0x00; начало такта строит её из углов
     * +0x28), а не курс +0x2A: обработчик действия успевает сменить курс внутри такта. Стик назад перед ударом - игра под
     * ударом ведёт свой разворот (действие 9), курс уходит до полоборота от матрицы, и подача шла назад (прогон t2.py c:
     * отдано 667 вперёд, сдвиг -433). Перевод - обратной (транспонированной) матрицей; не похожа на поворот - по курсу */
    const float wxd = (float)iz * s_k.ux + (float)ix * s_k.uz, wzd = (float)iz * s_k.uz - (float)ix * s_k.ux;
    const float m00 = (float)rd16(r, K_REG), m02 = (float)rd16(r, K_REG + 4u), m20 = (float)rd16(r, K_REG + 0xCu),
                m22 = (float)rd16(r, K_REG + 0x10u), n0 = m00 * m00 + m20 * m20, n2 = m02 * m02 + m22 * m22;
    const float hh = (float)(rd16(r, K_REG + 0x2Au) & 0xFFF) * 6.2831853f / 4096.f, shh = sinf(hh), chh = cosf(hh);
    int lx = (int)lroundf(wxd * chh - wzd * shh), lz = (int)lroundf(wxd * shh + wzd * chh);
    if (s_o.by_matrix && n0 > 9.0e6f && n0 < 2.7e7f && n2 > 9.0e6f && n2 < 2.7e7f) {
        const int mx = (int)lroundf((m00 * wxd + m20 * wzd) / 4096.f), mz = (int)lroundf((m02 * wxd + m22 * wzd) / 4096.f);
        if ((abs(mx - lx) > 40 || abs(mz - lz) > 40) && s_k.off_n++ < 3)
            fprintf(stderr, "kick: #%d tick %d - her heading %d is off her matrix (the game turns her under the kick, her state %d %02X "
                            "%02X): the step %d %d goes by the matrix as %d %d, by the heading it would be %d %d\n", s_k.n, s_k.tick,
                    rd16(r, K_REG + 0x2Au) & 0xFFF, r[K_REG + 0x3Cu], r[K_REG + 0x3Du], r[K_REG + 0x3Eu], ix, iz, mx, mz, lx, lz);
        lx = mx; lz = mz;
    }
    wr16(r, K_REG + 0x40u, lx);
    wr16(r, K_REG + 0x44u, lz);
    s_k.ax += (float)ix; s_k.az += (float)iz;
}

/* ===== DC_KICK_SYNCLOG=1: сама сцена у вертолёта - на каком кадре движения удара звучат вскрик и звуки игры =================== */
static int s_sync_fi = -1;                      /* кадр движения удара, на котором она сейчас в сцене; -1 - не в нём */
/* spu.c, KEYON: какой звук включила игра (образец в памяти звука, высота, громкость); образец - в файл в папке запуска */
void dc_kick_keyon_note(int voice, uint32_t addr, int pitch, int vl, int vr, int adsr1, int adsr2, const uint8_t *ram, uint32_t size) {
    uint32_t a = addr, n = 0;
    while (n < size) { n += 16u; if (ram[(a + 1u) & (size - 1u)] & 1u) break; a = (a + 16u) & (size - 1u); }
    fprintf(stderr, "ksync: tick %llu f=%llu - KEYON voice %d sample %05X (%u bytes) pitch %04X vol %04X %04X adsr %04X %04X; kick frame %d\n",
            (unsigned long long)s_tick, (unsigned long long)s_frame_count, voice, addr, n, pitch & 0xFFFF, vl & 0xFFFF, vr & 0xFFFF,
            adsr1 & 0xFFFF, adsr2 & 0xFFFF, s_sync_fi);
    static uint32_t seen[96];
    static int ns = 0;
    const uint32_t key = (addr << 8) ^ n;
    for (int i = 0; i < ns; i++) if (seen[i] == key) return;
    if (ns >= 96) return;
    seen[ns++] = key;
    char nm[64];
    snprintf(nm, sizeof nm, "ksync_se_%05X_%u.bin", addr, n);
    FILE *f = fopen(nm, "wb");
    if (!f) return;
    for (uint32_t k = 0; k < n; k++) fputc(ram[(addr + k) & (size - 1u)], f);
    fclose(f);
}
static void k_sync_log(const uint8_t *r) {
    static int last_lba = -2, shout = 0, was_in = 0;
    static uint64_t shout_pos = 0;
    int fi = -1, in = 0, n = 0;
    char hits[160];
    hits[0] = 0;
    if (s_kf_hdr) {                             /* какое поле записи существа смотрит в движение удара (Регина и слоты 0..9) */
        const uint32_t fr0 = s_kf_hdr + 8u + 4u * K_NKEYS, fr1 = fr0 + 80u * K_NKEYS;
        for (int who = -1; who < K_NENEMY; who++) {
            const uint32_t rec = who < 0 ? K_REG : K_ACT + 608u * (uint32_t)who;
            for (uint32_t off = 0x40u; off < 0x240u; off += 4u) {
                const uint32_t v = rd32(r, rec + off), p = v & 0x1FFFFFu;
                if ((v >> 24) != 0x80u || p < s_kf_hdr || p >= fr1) continue;
                in = 1;
                const int f = p >= fr0 ? (int)((p - fr0) / 80u) : -1;
                if (f >= 0 && fi < 0) fi = f;
                if (n < (int)sizeof hits - 24) n += snprintf(hits + n, sizeof hits - (size_t)n, " %d:+%03X=%d", who, off, f);
            }
        }
    }
    s_sync_fi = fi;
    if (in || was_in)
        fprintf(stderr, "ksync: tick %llu f=%llu - kick motion fields (who:+field=frame)%s; her ticks %d %d %d %d, stage %d %02X %02X, pos %d %d "
                        "heading %d\n", (unsigned long long)s_tick, (unsigned long long)s_frame_count, in ? hits : " none",
                rd16(r, K_REG + 0x5Cu), rd16(r, K_REG + 0x5Eu), rd16(r, K_REG + 0x60u), rd16(r, K_REG + 0x62u), r[K_REG + 0x3Cu],
                r[K_REG + 0x3Du], r[K_REG + 0x3Eu], rd16(r, K_REG + 0x20u), rd16(r, K_REG + 0x24u), rd16(r, K_REG + 0x2Au) & 0xFFF);
    was_in = in;
    const int lba = g_dc_xa_last_lba;
    if (lba != last_lba) {
        last_lba = lba;
        if (s_snd_lba && lba >= (int)s_snd_lba - 32 * 8 && lba <= (int)s_snd_lba + 32 * 8)
            fprintf(stderr, "ksync: tick %llu f=%llu - speech sector %d (the shout is sector %u), sounds from %llu, played %llu; kick frame %d\n",
                    (unsigned long long)s_tick, (unsigned long long)s_frame_count, lba, s_snd_lba, (unsigned long long)g_dc_xa_last_pos,
                    (unsigned long long)spu_cd_audio_played(), fi);
        if (s_snd_lba && (uint32_t)lba == s_snd_lba) { shout = 1; shout_pos = g_dc_xa_last_pos; }
    }
    if (shout == 1 && spu_cd_audio_played() >= shout_pos) {
        shout = 2;
        fprintf(stderr, "ksync: tick %llu f=%llu - THE SHOUT SOUNDS NOW (played %llu, it starts at %llu); kick frame %d\n",
                (unsigned long long)s_tick, (unsigned long long)s_frame_count, (unsigned long long)spu_cd_audio_played(),
                (unsigned long long)shout_pos, fi);
    }
    if (shout == 2 && lba >= 0 && (uint32_t)lba != s_snd_lba && (uint32_t)lba != s_snd_lba + 32u) shout = 0;   /* ещё раз - снова в журнал */
}

/* 14.12.2026: ничего нашего не идёт - ни удара, ни оглушения, ни отлёта, ни неуязвимости, ни звука (пункт меню выключен:
 * такт можно пропустить целиком) */
static int k_idle(void) {
    if (s_k.on || g_dc_kick_guard || g_dc_kick_move || g_dc_kick_snd_on || s_foot_set || s_guard_set || s_port_guard > 0) return 0;
    for (int s = 0; s < K_NENEMY; s++) if (s_e[s].stun || s_kb[s].total > 0.f || s_kb[s].wrote) return 0;
    return 1;
}
/* debug_server.c: конец такта главной задачи игры (вход func_80020784 из 0x80047944), каждый такт */
void dc_kick_frame(CPUState *cpu) {
    (void)cpu;
    uint8_t *r = memory_get_ram_ptr();
    if (!r || !k_ready(r)) return;
    if (s_loads != g_savestate_loads) {
        s_loads = g_savestate_loads;
        k_forget();
        if (r[K_REG + 0x3Cu] == 1 && (r[K_REG + 0x11Eu] & 0x81u) == 0x81u) {   /* сейв снят посреди удара, в коде раптора */
            r[K_REG + 0x11Eu] &= (uint8_t)~0x81u;
            fprintf(stderr, "kick: a save taken in the middle of a kick - her reaction flags are cleared\n");
        }
    }
    {   /* ⭐ 14.12.2026: пункт меню GAME > Stun Kick выключен и ничего нашего не идёт - такт пропущен: ни оглушений, ни окна, ни
         * значка, ни чтения диска, память игры не трогаем. Начатое (удар, отлёт, шатание, звук) доигрывает. Включили - с
         * чистого листа, как после загрузки */
        static int was = -1;
        if (!g_dc_kick_opt) {
            if (k_idle()) {
                if (was != 0) { was = 0; fprintf(stderr, "kick: the menu item GAME > Stun Kick is off - no stun and no kick\n"); }
                s_ready = -1; s_mark = -1; s_req = 0; s_ease_until = 0; s_port_kick = 0; s_port_stun = 0;
                return;
            }
        } else if (was != 1) {
            if (was == 0) k_forget();
            was = 1;
            fprintf(stderr, "kick: the menu item GAME > Stun Kick is on\n");
        }
    }
    k_guard_back(r);                                            /* её ход в этом такте не шёл - биты всё равно как были */
    if (s_foot_set) { r[K_REG + 0x18Cu] = s_foot_old; s_foot_set = 0; }   /* и байт меток шага */
    for (int s = 0; s < K_NENEMY; s++) {                        /* отлёт: вектор хода с нашей добавкой игра не тронула - как был до неё */
        const uint32_t a = K_ACT + 608u * (uint32_t)s;
        if (!s_kb[s].wrote) continue;
        s_kb[s].wrote = 0;
        if (rd16(r, a + 0x40u) == (int16_t)s_kb[s].wx && rd16(r, a + 0x44u) == (int16_t)s_kb[s].wz) {
            wr16(r, a + 0x40u, s_kb[s].ox);
            wr16(r, a + 0x44u, s_kb[s].oz);
        }
    }
    if (r[K_SCREEN] != 3) { s_ready = -1; s_mark = -1; return; }   /* не мир: враги стоят, счёт тактов тоже */
    const int room = r[K_ROOM] | r[K_ROOM + 1] << 8;
    if (room != s_room) { s_room = room; k_forget(); }
    s_tick++;
    k_frames_load();
    k_snd_load();
    if (s_o.synclog) k_sync_log(r);
    const int scene = dc_scene_bit(r) != 0;
    if (!scene) k_escape_watch(r);
    if (s_port_stun) { const int s = s_port_stun - 1; s_port_stun = 0; if (s >= 0 && s < K_NENEMY) k_stun_ask(r, s, "asked through the port"); }
    for (int s = 0; s < K_NENEMY; s++) k_enemy(r, s, scene);
    if (s_req > 0) {                                            /* кнопка: окно ещё открыто - удар. Нажатие уже наше (игре не ушло): если
                                                                 * в этот такт её действие не даёт начать, ждём до K_REQ_TICKS тактов */
        const int tg = k_target(r, s_o.range), can = k_can(r);
        if (!s_k.on && s_kf == 1 && can && tg >= 0) { s_req = 0; k_start(r, tg); }
        else if (--s_req == 0)
            fprintf(stderr, "kick: the button was taken but the kick did not start in %d ticks (target %d, she can %d: her state %d %02X "
                            "%02X, script hold %02X, scene %d, menu %d) tick=%llu\n", K_REQ_TICKS, tg, can, r[K_REG + 0x3Cu],
                    r[K_REG + 0x3Du], r[K_REG + 0x3Eu], r[K_HOLD], dc_scene_bit(r), dc_menu_is_open(), (unsigned long long)s_tick);
    }
    if (s_port_kick) {
        s_port_kick = 0;
        if (!s_k.on && s_kf == 1 && k_can(r)) k_start(r, k_target(r, s_o.range));
        else fprintf(stderr, "kick: port kick refused (kick on %d, motion %d, she can %d: screen %d, scene %d, script hold %d, menu %d, "
                             "pure original %d, her state %d %02X %02X, hp %d)\n", s_k.on, s_kf, k_can(r), r[K_SCREEN], dc_scene_bit(r),
                     r[K_HOLD] & 4, dc_menu_is_open(), dc_orig_pure(), r[K_REG + 0x3Cu], r[K_REG + 0x3Du], r[K_REG + 0x3Eu],
                     rd16(r, K_REG + 0x118u));
    }
    if (s_port_guard > 0) {                                     /* порт: неуязвимость без удара, для проверки */
        g_dc_kick_guard = 1;
        if (--s_port_guard == 0 && !s_k.on) {
            k_guard_off(r);
            fprintf(stderr, "kick: port guard is over; guard bits outlived raptor code %d times tick=%llu\n", s_guard_late, (unsigned long long)s_tick);
        }
    }
    k_kick_tick(r);
    {   /* хуки хода и звука нужны, пока идёт удар, летит сбитый или звучит звук */
        int mv = s_k.on;
        for (int s = 0; s < K_NENEMY; s++) {
            if (s_kb[s].total <= 0.f) continue;
            const int m = r[K_ACT + 608u * (uint32_t)s + 0x3Cu];
            if (!s_e[s].alive || (m != 2 && m != 3)) s_kb[s].total = 0.f;
            else mv = 1;
        }
        for (int s = 0; s < K_NENEMY && !mv; s++) mv = s_kb[s].wrote;   /* вектор ещё с добавкой: хук вернёт его на втором сдвиге */
        g_dc_kick_move = mv;
        if (!g_dc_kick_snd_on && ((s_sound[0].pcm && s_sound[0].pos < s_sound[0].n) || (s_sound[1].pcm && s_sound[1].pos < s_sound[1].n)))
            g_dc_kick_snd_on = 1;
    }
    const int why = k_why(r), can = !s_k.on && s_kf == 1 && why == 0;
    s_ready = can ? k_target(r, s_o.range) : -1;
    s_mark = (can && s_o.mark_far > 0) ? k_target(r, s_o.mark_far) : -1;
    if (why && !s_k.on && s_kf == 1) {                          /* оглушённый рядом, а удар не предложен: причина - в журнал, раз на оглушение */
        const int tg = k_target(r, s_o.range);
        if (tg >= 0 && s_e[tg].why_said != why) {
            s_e[tg].why_said = why;
            fprintf(stderr, "kick: slot %d is stunned in reach but the kick is not offered - reason bits %d (1 not the world, 2 scene, 4 "
                            "script holds her, 8 menu, 16 pure original, 32 her stage %d, 64 dead, 128 her action %02X, 256 the menu item is off) "
                            "tick=%llu\n", tg, why,
                    r[K_REG + 0x3Cu], r[K_REG + 0x3Du], (unsigned long long)s_tick);
        }
    }
}

/* ===== что видят main.cpp, pt_anim.c и порт ================================================================================= */
/* main.cpp: кнопка действия - окно удара открыто и цель рядом */
int dc_kick_ready(void) { return s_o.on == 1 && s_ready >= 0; }
/* 14.12.2026 main.cpp: строка меню GAME > Stun Kick; 0 - её нет (DC_KICK=0 или код игры не тот, для которого сделан удар) */
int dc_kick_row(void) {
    static int env = -1;
    if (env < 0) { const char *e = getenv("DC_KICK"); env = (e && *e == '0') ? 0 : 1; }
    return env && s_o.on != 0;
}
/* main.cpp: значок над головой оглушённого раптора: 0 - нет, 1 - стрелка (далеко для удара), 2 - кнопка действия; xyz - место
 * значка в мире (над узлом головы) */
int dc_kick_marker(float *xyz) {
    if (s_o.on == 1 && s_o.icon_test) {                         /* проверка проекции: значок у ног Регины */
        const uint8_t *rr = memory_get_ram_ptr();
        if (!rr) return 0;
        xyz[0] = (float)rd16(rr, K_REG + 0x20u); xyz[1] = (float)rd16(rr, K_REG + 0x22u); xyz[2] = (float)rd16(rr, K_REG + 0x24u);
        return s_o.icon_test == 2 ? 1 : 2;
    }
    if (s_o.on != 1 || s_k.on) return 0;
    const int rdy = s_ready, mk = s_mark, s = rdy >= 0 ? rdy : mk;
    if (s < 0 || s >= K_NENEMY) return 0;
    const uint8_t *r = memory_get_ram_ptr();
    if (!r) return 0;
    const uint32_t a = K_ACT + 608u * (uint32_t)s;
    const uint32_t nodes = rd32(r, a + 0x4Cu) & 0x1FFFFFu, nb = rd32(r, a + 0x50u);
    if (nodes >= 0x10000u && nb >= 5u && nb <= 64u && nodes + 172u * 5u <= 0x200000u) {
        const uint32_t p = nodes + 172u * 3u + 20u;
        xyz[0] = (float)(int32_t)rd32(r, p); xyz[1] = (float)(int32_t)rd32(r, p + 4u); xyz[2] = (float)(int32_t)rd32(r, p + 8u);
    } else {
        xyz[0] = (float)rd16(r, a + 0x20u); xyz[1] = (float)rd16(r, a + 0x22u) - 1500.f; xyz[2] = (float)rd16(r, a + 0x24u);
    }
    xyz[1] -= (float)s_o.mark_up;                               /* y вниз: выше головы */
    return rdy >= 0 ? 2 : 1;
}
/* main.cpp: кнопка действия нажата при открытом окне; 1 - нажатие наше (игре его не отдавать) */
int dc_kick_press(void) {
    if (s_o.on != 1 || s_ready < 0) return 0;
    s_req = K_REQ_TICKS;
    return 1;
}
/* main.cpp: идёт удар - пад отпущен (замок nOTS, как при смене оружия); последние такты выхода - уже нет, хвост замка их покроет */
int dc_kick_hold_pad(void) { return dc_kick_hold_pad_now(); }
int dc_kick_active(void) { return s_k.on; }
/* main.cpp: управление только что вернулось после удара - её ход ведётся плавно (без разворота игры, шаг сразу); done - она
 * уже идёт по направлению ввода, дальше как обычно */
int dc_kick_ease(void) { return s_o.on == 1 && s_tick < s_ease_until; }
void dc_kick_ease_done(void) { s_ease_until = 0; }
/* pt_anim.c: вес позы удара (0 - удара нет), 45 углов по 12 бит и корень скелета в системе Регины (высота - кадра; по полу её
 * несёт игра, см. dc_kick_move_hook) */
float dc_kick_pose(int *ang, int *root) {
    if (s_view >= 0 && s_kf == 1) {                             /* просмотр: кадр как в сцене, от места первого кадра */
        const int vf = s_view >= K_NKEYS ? K_NKEYS - 1 : s_view;
        for (int i = 0; i < 45; i++) ang[i] = s_kf_ang[vf][i];
        root[0] = s_kf_root[vf][0] - s_kf_root[0][0];
        root[1] = s_kf_root[vf][1];
        root[2] = s_kf_root[vf][2] - s_kf_root[0][2];
        return 1.f;
    }
    if (!s_k.on || s_kf != 1) return 0.f;
    float w, u;
    int f0, f1;
    k_frame_pair(k_clip_pos(s_k.tick, &w), &f0, &f1, &u);
    for (int i = 0; i < 45; i++) {                              /* между кадрами - кратчайшей дугой */
        const int a = s_kf_ang[f0][i], d = ((s_kf_ang[f1][i] - a + 2048) & 0xFFF) - 2048;
        ang[i] = (a + (int)lroundf((float)d * u)) & 0xFFF;
    }
    root[0] = 0;
    root[1] = (int)lroundf((float)s_kf_root[f0][1] + (float)(s_kf_root[f1][1] - s_kf_root[f0][1]) * u);
    root[2] = 0;
    return w;
}
/* 14.12.2026 pt_anim.c (шаг из удара, DC_KICK_FEET): доля выхода из позы удара (0..1 по тактам выхода), -1 - не выход (нет удара,
 * сам удар или просмотр кадра) */
float dc_kick_exit_u(void) {
    if (!s_k.on || s_kf != 1 || s_view >= 0) return -1.f;
    const int last = s_nseq - 1, i = s_k.tick - s_c0;
    if (i <= last) return -1.f;
    return (float)(i - last) / (float)s_o.t_out;
}
/* debug_server.c, порт: 1 - кнопка; 2 - оглушить слот; 3 - состояние; 4 - удар без окна (ближайший шатающийся или в пустоту);
 * 5 - держать кадр slot движения на ней (-1 - отпустить); 6 - неуязвимость на slot тактов; 7 - вскрик; 8 - звук удара;
 * 9 - проверка значка (он у её ног: 1 кнопка, 2 стрелка, 0 - нет); 10 - дальность кнопки = slot на этот запуск;
 * 11 - пункт меню Stun Kick = slot (14.12: 1 вкл, 0 выкл; оглушение и удар портом - только при включённом) */
int dc_kick_port(int op, int slot, char *out, int cap) {
    int ok = 0;
    if (op == 1) ok = dc_kick_press();
    else if (op == 2 && slot >= 0 && slot < K_NENEMY && g_dc_kick_opt) { s_port_stun = slot + 1; ok = 1; }
    else if (op == 4 && g_dc_kick_opt) { s_port_kick = 1; ok = 1; }
    else if (op == 5) { s_view = (slot >= 0 && slot < K_NKEYS) ? slot : -1; ok = 1; }
    else if (op == 6) { s_port_guard = slot > 0 ? slot : 0; ok = 1; }
    else if (op == 7) { k_snd_play(0); ok = s_sound[0].state == 1; }
    else if (op == 8) { k_snd_play(1); ok = s_sound[1].state == 1; }
    else if (op == 9) { s_o.icon_test = (slot == 1 || slot == 2) ? slot : 0; ok = 1; }   /* проверка значка: 1 кнопка, 2 стрелка у её ног */
    else if (op == 10 && slot >= 300 && slot <= 12000) { s_o.range = slot; ok = 1; }     /* дальность кнопки на этот запуск */
    else if (op == 11) { g_dc_kick_opt = slot > 0 ? 1 : 0; ok = 1; }   /* 14.12: пункт меню Stun Kick */
    else if (op == 3) ok = 1;
    if (out && cap > 0) {
        const uint8_t *r = memory_get_ram_ptr();
        int n = snprintf(out, (size_t)cap, "\"on\":%d,\"opt\":%d,\"motion\":%d,\"shout\":%d,\"se\":%d,\"ready\":%d,\"mark\":%d,\"kick\":%d,\"ktick\":%d,"
                                           "\"ktotal\":%d,\"target\":%d,\"tick\":%llu,\"can\":%d,\"her\":\"%d %02X %02X\",\"hold\":%d,"
                                           "\"guard\":%d,\"flags\":%d,\"went\":%.0f,\"stun\":[",
                         s_o.on, g_dc_kick_opt, s_kf, s_sound[0].state, s_sound[1].state, (int)s_ready, (int)s_mark, (int)s_k.on, s_k.tick, s_k.total, s_k.target,
                         (unsigned long long)s_tick, (r && s_o.on == 1) ? k_can(r) : -1, r ? r[K_REG + 0x3Cu] : 0,
                         r ? r[K_REG + 0x3Du] : 0, r ? r[K_REG + 0x3Eu] : 0, r ? r[K_HOLD] : 0, (int)g_dc_kick_guard,
                         r ? r[K_REG + 0x11Eu] : 0, (double)s_k.az);
        for (int s = 0; s < K_NENEMY && n < cap - 8; s++) n += snprintf(out + n, (size_t)(cap - n), "%s%d", s ? "," : "", s_e[s].stun);
        if (n < cap - 16) snprintf(out + n, (size_t)(cap - n), "],\"why\":%d", r ? k_why(r) : -1);   /* почему удар сейчас нельзя (k_why) */
        else if (n < cap - 2) snprintf(out + n, (size_t)(cap - n), "]");
    }
    return ok;
}
