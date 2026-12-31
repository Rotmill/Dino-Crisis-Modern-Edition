/* dc_binds — назначения кнопок: шаблоны Original / Modern и своя раскладка. См. dc_binds.h. */
#include "dc_binds.h"
#include "dc_splash.h"            /* DCS_* — значки кнопок схемы геймпада */

#include <SDL.h>

#include <stdlib.h>
#include <string.h>

extern int g_dc_orig_mode;        /* memory.c */

/* ⭐ 10.10.2026 (игрок: «сделай нормальное современное управление на клавиатуре с мышью в оригинальном режиме - как в
 * современных играх с танковым управлением и фиксированными камерами… настроить раскладку клавиатуры с мышью
 * оригинального режима отдельно, современного - отдельно, и то же самое для геймпада»): шаблон теперь у КАЖДОЙ пары
 * «тип игры + устройство» свой, своя раскладка - тоже. По умолчанию: наш режим - Modern на обоих устройствах;
 * оригинальный - клавиатура и мышь Modern (танковая, см. tpl_get), геймпад Original (PS1 один в один).
 * DC_ORIG_KB_MODERN=0 - клавиатура оригинального режима по умолчанию Original (PC-версия 2000 года), как было. */
/* ⭐ 15.10.2026 (игрок: «приведи в порядок раскладки для клавиатуры с мышью: то, что мы расписали в типе игры Original при
 * Button Layout Modern, нужно считать правильной раскладкой»): у клавиатуры в ОБОИХ типах игры Original - эта классическая
 * раскладка (WASD и стрелки, Shift, Caps Lock, Q/X, мышь; см. tpl_get), Modern - современная (WASD, Shift/пробел, X, мышь,
 * Q - предметы; в оригинальном типе ещё и смена цели колесом, его кнопкой и B). Клавиши PC-версии 2000 года убраны.
 * По умолчанию: наш тип - Modern, оригинальный - Original (строка хранения клавиатуры оригинального типа переименована:
 * у всех игроков там стоял прежний Modern = эта же раскладка, main.cpp inp.layout.o.kb2). Геймпад - как был.
 * DC_KB_LAYOUT_1015=0 - шаблоны клавиатуры и умолчание как до 15.10. */
static int      s_layout[2][2];                                   /* [тип игры][устройство] — DCB_TPL_* */
static int      s_have[2][2];                                     /* своя раскладка [тип игры][устройство] заведена */
static int      s_cust[2][2][DCB_COUNT][DCB_MAX];                 /* [тип игры][устройство][действие][вход] */
static unsigned char s_file_act[2][2][DCB_COUNT];                 /* 21.11: строка bind.* действия была в dc_user.cfg */
static int      s_file_pend[2][2];                                /* 21.11: своя раскладка прочитана - сверить новые действия */
static int      s_match_pend[2][2];                               /* 21.12.2026: сверить свою раскладку с шаблонами (cust_match) */
static unsigned s_serial = 1;

static int kb_1015(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_KB_LAYOUT_1015"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
int dcb_kb_layout_1015(void) { return kb_1015(); }

/* ⭐ 01.11.2026 (игрок: «почему не назначена кнопка Cancel? сделай Cancel на Q, убери его из открытия инвентаря, пусть
 * останется Tab»): у современной раскладки клавиатуры Q - «назад» (△ игры: на экранах игры и в окнах текста - назад, в мире
 * игра его не берёт - проверено на сейве у сетки), инвентарь - Tab / I / M. DC_KB_CANCEL_Q=0 - Q снова инвентарь, как было. */
static int kb_cancel_q(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_KB_CANCEL_Q"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
/* ⭐ 19.11.2026 вечер (игрок: «В настройках раскладки Switch Ammo должно быть на F. Сейчас F используется для Action Confirm.
 * Просто убери это из Action Confirm. На F должно быть Switch Ammo»): во всех шаблонах клавиатуры смена патронов - F (было T),
 * действие - E / Enter (было E / F / Enter). Своя раскладка игрока (bind.* в dc_user.cfg) не меняется. DC_KB_AMMO_F=0 - как было */
static int kb_ammo_f(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_KB_AMMO_F"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
int dcb_kb_ammo_f(void) { return kb_ammo_f(); }
/* ⭐ 21.11.2026 (игрок: «Сделай, чтобы отдельной кнопкой, допустим, на геймпаде это верхняя кнопка, а, Y или треугольник, если это
 * PlayStation-овский геймпад, чтобы открывалась карта сразу... одним переходом... Без прокликиваний через меню... Назначь кнопку M
 * на клавиатуре для карты»): действие Map во всех шаблонах - клавиатура M (снята с инвентаря), геймпад - верхняя кнопка (Y Xbox,
 * △ PlayStation): у шаблонов Modern она снята с инвентаря (он остаётся на B), у Original (PS1 один в один) △ - и «назад»: в живом
 * мире игра его не берёт, там он карта, на экранах и в окнах - назад, как был (main.cpp dc_map_button). DC_MAP_BUTTON=0 - как было:
 * у карты нет кнопок, M и Y снова инвентарь, нажатие ничего не делает */
static int map_btn(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_MAP_BUTTON"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
int dcb_map_button(void) { return map_btn(); }
/* ⭐ 07.12.2026 (игрок: «на F1 у нас вроде как есть запись... производительности. Так что перенеси кнопку быстрой загрузки
 * QuickSave с F1 на F7»; до этого в тот же день - «F9 поменяй на F1»; отзыв на YouTube: F9 рядом с F10 - нажал загрузку
 * вместо сохранения и потерял прогресс): быстрая загрузка - F7 и Del во всех шаблонах клавиатуры. Запись скорости
 * (dc_perfrec, main.cpp) - F1, как с 02.11 (не назначается), F9 свободна и назначается. Своя раскладка (строки bind.* в dc_user.cfg)
 * переходит на F7 один раз: Quick Load с F9 (шаблон до 07.12) или F1 (сборка 07.12 днём) читается как F7, пока в файле
 * нет строки bind.qload_f7 (её пишет dcb_cfg_write перед раскладками): F9, назначенная потом заново, остаётся F9.
 * DC_QLOAD_F7=0 - как было (загрузка F9 и Del, без перехода). Правка дня 07.12 на F1 - dc_binds.c.bak_1207b. */
static int qload_f7(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_QLOAD_F7"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int s_qload_mark = 0;                    /* 07.12: в dc_user.cfg есть строка bind.qload_f7 - переход уже сделан */
static int qs_pad_orig(void) {                  /* 20.11 вечер: слоты на крестовине и у шаблона Modern оригинального типа */
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_QS_PAD_ORIG"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}

int dcb_default_tpl(int mode, int dev) {
    if (mode != DCB_ORIG) return DCB_TPL_MODERN;
    if (dev == DCB_PAD) return DCB_TPL_ORIG;
    if (kb_1015()) return DCB_TPL_ORIG;                           /* 15.10: Original клавиатуры = классическая раскладка */
    static int okb = -1;
    if (okb < 0) { const char *e = SDL_getenv("DC_ORIG_KB_MODERN"); okb = (e && *e == '0') ? 0 : 1; }
    return okb ? DCB_TPL_MODERN : DCB_TPL_ORIG;
}
static void lay_init(void) {
    static int done = 0;
    if (done) return;
    done = 1;
    for (int m = 0; m < 2; m++)
        for (int d = 0; d < 2; d++) s_layout[m][d] = dcb_default_tpl(m ? DCB_ORIG : DCB_MODERN, d);
}

int dcb_mode(void) { return g_dc_orig_mode ? DCB_ORIG : DCB_MODERN; }
static int s_edit_mode = -1;
int  dcb_edit_mode(void) { return s_edit_mode < 0 ? dcb_mode() : s_edit_mode; }
void dcb_set_edit_mode(int mode) { s_edit_mode = (mode < 0) ? -1 : (mode == DCB_ORIG ? DCB_ORIG : DCB_MODERN); }
unsigned dcb_serial(void) { return s_serial; }

/* бамперы повторяют курки (15.09 ночь, игрок; DC_SHOULDER_DUP=0 — бампер L1 = смена цели, как было до того) */
static int shoulder_dup(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_SHOULDER_DUP"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}

#define K(sc)   SDL_SCANCODE_##sc
#define PB(b)   DCB_PADB(SDL_CONTROLLER_BUTTON_##b)
#define ML      DCB_MOUSE(SDL_BUTTON_LEFT)
#define MR      DCB_MOUSE(SDL_BUTTON_RIGHT)

int dc_qslot_heal_off(void);
static int pad_reload_left(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_QS_PAD_RELOAD_LEFT"); v = (e && *e == '0') ? 0 : 1; }
    return v && dc_qslot_heal_off();
}
/* Шаблон типа игры mode: tpl — DCB_TPL_ORIG / DCB_TPL_MODERN, dev — устройство, act — действие. */
static int tpl_get(int mode, int tpl, int dev, int act, int *o) {
    int n = 0;
#define ADD(c) do { if (n < DCB_MAX) o[n++] = (c); } while (0)
    if (act == DCB_MAP) {                       /* 21.11: карта - M / верхняя кнопка геймпада во всех шаблонах (см. map_btn) */
        if (map_btn()) ADD(dev == DCB_KB ? K(M) : PB(Y));
        return n;
    }
    if (DCB_IS_PROG(act)) {
        /* ⭐ 25.10.2026 вечер: быстрые сохранения - одни во всех шаблонах клавиатуры: F10, PgUp / PgDn, как было, загрузка -
         * Del и F9 (отзыв Lemenus: «there's no way to load it»); у геймпада своих кнопок нет - назначает игрок.
         * 25.10 ночь: смена типа игры - O, как было. 07.12.2026: загрузка - F7 и Del (qload_f7) */
        if (dev == DCB_KB) switch (act) {
            case DCB_QSAVE: ADD(K(F10)); break;
            case DCB_QLOAD: ADD(qload_f7() ? K(F7) : K(F9)); ADD(K(DELETE)); break;
            case DCB_QSLOT_NEXT: ADD(K(PAGEUP)); break;
            case DCB_QSLOT_PREV: ADD(K(PAGEDOWN)); break;
            case DCB_GAMETYPE: ADD(K(O)); break;
            /* 04.11.2026 (GitHub #19): быстрые слоты - колесо (в нашем типе; в оригинальном им выбирают цель), 1-4, T патроны,
             * R перезарядка, H лечение */
            case DCB_QW_NEXT: if (mode == DCB_MODERN) ADD(DCB_WHEEL_DOWN); break;
            case DCB_QW_PREV: if (mode == DCB_MODERN) ADD(DCB_WHEEL_UP); break;
            case DCB_QW_1: ADD(K(1)); break;    case DCB_QW_2: ADD(K(2)); break;
            case DCB_QW_3: ADD(K(3)); break;    case DCB_QW_4: ADD(K(4)); break;
            case DCB_QW_AMMO: ADD(kb_ammo_f() ? K(F) : K(T)); break; case DCB_QW_RELOAD: ADD(K(R)); break;
            /* 04.11.2026 утро (игрок: «лечение... чтобы оно было назначено на Q. В игре, чтобы на Q персонаж лечился»):
             * в современной раскладке Q - и лечение, и «назад» (△): в живом мире игра △ не берёт, а лечение там только и
             * работает (dc_quickslots.c qs_can), на экранах и в окнах текста Q - назад, как было. В классической Q -
             * разворот, там лечение - H. DC_KB_HEAL_Q=0 - H везде, как было */
            case DCB_QW_HEAL: {
                static int hq = -1;
                if (hq < 0) { const char *e = SDL_getenv("DC_KB_HEAL_Q"); hq = (e && *e == '0') ? 0 : 1; }
                if (hq && tpl == DCB_TPL_MODERN && kb_1015() && kb_cancel_q()) ADD(K(Q)); else ADD(K(H));
                break; }
            default: break;
        }
        /* 04.11.2026: геймпад Modern нашего типа - крестовина у слотов, как в ремейках RE (в живом мире она уже не ходьба -
         * main.cpp bc_pad; в меню и окнах текста листает, как была), X в прицеле - перезарядка.
         * 04.11 вечер (игрок: полоса слотов вертикальная, «нажимаешь там вверх-вниз, это переключаешь»): оружие - вверх / вниз
         * (вверх - слот выше), лечение - влево, патроны - вправо. DC_QS_PAD_UPDOWN=0 - как было (оружие влево / вправо) */
        /* ⭐ 20.11.2026 вечер (игрок: «С современной раскладкой в оригинальном режиме ты добавь переключение оружия, это тоже на те
         * же стрелки на депаде, так же, как и в модерн режиме. А в классической, да, пусть игрок сам настраивает»): шаблон Modern
         * геймпада оригинального типа - та же крестовина у слотов и X в прицеле, что у нашего типа. В живом мире крестовина
         * уходит слотам (main.cpp bc_pad), Регину ведёт левый стик (merge_controller_pad_b: «левый стик - движение всегда»); в
         * меню, на экранах игры и в окнах текста крестовина листает, как была. Классический шаблон - без кнопок слотов.
         * DC_QS_PAD_ORIG=0 - как было (у оригинального типа слотов на геймпаде нет). */
        else if (tpl == DCB_TPL_MODERN && (mode == DCB_MODERN || qs_pad_orig())) {
            static int ud = -1;
            if (ud < 0) { const char *e = SDL_getenv("DC_QS_PAD_UPDOWN"); ud = (e && *e == '0') ? 0 : 1; }
            switch (act) {
            case DCB_QW_PREV: ADD(ud ? PB(DPAD_UP) : PB(DPAD_LEFT)); break;
            case DCB_QW_NEXT: ADD(ud ? PB(DPAD_DOWN) : PB(DPAD_RIGHT)); break;
            case DCB_QW_AMMO: ADD(ud ? PB(DPAD_RIGHT) : PB(DPAD_DOWN)); break;
            /* 27.12.2026. His words: "add the reload on the D-pad left too when pressed. The button is free there in this layout. In addition". Free it is since the quick heal is off (02.12, dc_qslot_heal_off): with the heal on it stays with the heal.
             * DC_QS_PAD_RELOAD_LEFT=0 - X alone, as before */
            case DCB_QW_HEAL: if (!(ud && pad_reload_left())) ADD(ud ? PB(DPAD_LEFT) : PB(DPAD_UP)); break;
            case DCB_QW_RELOAD: ADD(PB(X)); if (ud && pad_reload_left()) ADD(PB(DPAD_LEFT)); break;
            default: break;
            }
        }
        return n;
    }
    if (dev == DCB_KB && kb_1015()) {
        /* ⭐ 15.10.2026: клавиатура - два шаблона на оба типа игры (см. выше). Смена цели (L1 игры) - только в оригинальном
         * типе: в нашем цель - под перекрестием, а колесо там двигает камеру (dc_nots_zoom) */
        const int orig = (mode == DCB_ORIG);
        if (tpl == DCB_TPL_ORIG) {                             /* классическая: прежний Modern оригинального типа */
            switch (act) {
            case DCB_FWD: ADD(K(W)); ADD(K(UP)); break;          case DCB_BACK: ADD(K(S)); ADD(K(DOWN)); break;
            case DCB_LEFT: ADD(K(A)); ADD(K(LEFT)); break;       case DCB_RIGHT: ADD(K(D)); ADD(K(RIGHT)); break;
            case DCB_RUN: ADD(DCB_SHIFT); break;                  case DCB_RUN_TOGGLE: ADD(K(CAPSLOCK)); break;
            case DCB_QUICKTURN: ADD(K(Q)); ADD(K(X)); break;
            case DCB_AIM: ADD(MR); break;                         case DCB_FIRE: ADD(ML); break;
            case DCB_TARGET: if (orig) { ADD(DCB_WHEEL_UP); ADD(DCB_WHEEL_DOWN); ADD(DCB_MOUSE(SDL_BUTTON_MIDDLE)); ADD(K(B)); } break;
            case DCB_ACTION: ADD(K(E)); if (!kb_ammo_f()) ADD(K(F)); ADD(K(RETURN)); break;
            case DCB_INVENTORY: ADD(K(TAB)); ADD(K(I)); if (!map_btn()) ADD(K(M)); break;
            case DCB_PAUSE: ADD(K(P)); break;                     case DCB_OPTIONS: ADD(K(BACKSPACE)); break;
            default: break;                                       /* отмена (Esc - всегда) */
            }
        } else {                                               /* современная: ремейки RE (как у нашего типа до 15.10) */
            switch (act) {
            case DCB_FWD: ADD(K(W)); break;        case DCB_BACK: ADD(K(S)); break;
            case DCB_LEFT: ADD(K(A)); break;       case DCB_RIGHT: ADD(K(D)); break;
            case DCB_RUN: ADD(DCB_SHIFT); ADD(K(SPACE)); break;
            case DCB_QUICKTURN: ADD(K(X)); break;
            case DCB_AIM: ADD(MR); break;          case DCB_FIRE: ADD(ML); break;
            case DCB_TARGET: if (orig) { ADD(DCB_WHEEL_UP); ADD(DCB_WHEEL_DOWN); ADD(DCB_MOUSE(SDL_BUTTON_MIDDLE)); ADD(K(B)); } break;
            case DCB_ACTION: ADD(K(E)); if (!kb_ammo_f()) ADD(K(F)); ADD(K(RETURN)); break;
            case DCB_INVENTORY: ADD(K(TAB)); ADD(K(I)); if (!map_btn()) ADD(K(M)); if (!kb_cancel_q()) ADD(K(Q)); break;
            case DCB_CANCEL: if (kb_cancel_q()) ADD(K(Q)); break;   /* 01.11: Q - назад (и Esc - всегда) */
            case DCB_PAUSE: ADD(K(P)); break;      case DCB_OPTIONS: ADD(K(BACKSPACE)); break;
            default: break;                         /* бег переключением */
            }
        }
        return n;
    }
    if (tpl == DCB_TPL_MODERN && dev == DCB_KB && mode == DCB_ORIG) {
        /* ⭐ 10.10.2026: ОРИГИНАЛЬНЫЙ ТИП, КЛАВИАТУРА И МЫШЬ - современная танковая раскладка, как в нынешних играх с
         * танковым управлением и неподвижными камерами (RE HD Remaster, Tormented Souls, Crow Country; разбор - в
         * памяти dc_controls_orig_modern): WASD и стрелки - вперёд/назад и повороты, Shift - бег, Caps Lock - бег
         * переключением, ПКМ держать - прицел, ЛКМ - выстрел (без прицела - действие, как ✕ у PS1), смена цели - колесо
         * мыши (Crow Country), его кнопка и B (PC-версия 2000), разворот - Q (ремейки Capcom) и X (как в нашем режиме),
         * действие - E/F/Enter, инвентарь - Tab/I/M, пауза - P, меню OPTION - Backspace (и Esc - всегда) */
        switch (act) {
        case DCB_FWD: ADD(K(W)); ADD(K(UP)); break;          case DCB_BACK: ADD(K(S)); ADD(K(DOWN)); break;
        case DCB_LEFT: ADD(K(A)); ADD(K(LEFT)); break;       case DCB_RIGHT: ADD(K(D)); ADD(K(RIGHT)); break;
        case DCB_RUN: ADD(DCB_SHIFT); break;                  case DCB_RUN_TOGGLE: ADD(K(CAPSLOCK)); break;
        case DCB_QUICKTURN: ADD(K(Q)); ADD(K(X)); break;
        case DCB_AIM: ADD(MR); break;                         case DCB_FIRE: ADD(ML); break;
        case DCB_TARGET: ADD(DCB_WHEEL_UP); ADD(DCB_WHEEL_DOWN); ADD(DCB_MOUSE(SDL_BUTTON_MIDDLE)); ADD(K(B)); break;
        case DCB_ACTION: ADD(K(E)); if (!kb_ammo_f()) ADD(K(F)); ADD(K(RETURN)); break;
        case DCB_INVENTORY: ADD(K(TAB)); ADD(K(I)); if (!map_btn()) ADD(K(M)); break;
        case DCB_PAUSE: ADD(K(P)); break;                     case DCB_OPTIONS: ADD(K(BACKSPACE)); break;
        default: break;                                       /* бег переключением, отмена (Esc - всегда) */
        }
    } else if (tpl == DCB_TPL_MODERN && dev == DCB_PAD && mode == DCB_ORIG) {
        /* 10.10: оригинальный тип, геймпад Modern - как наш Modern, но камеры правого стика нет, а смена цели нужна:
         * левый курок и бампер - прицел, правый курок - выстрел, правый бампер - смена цели */
        switch (act) {
        case DCB_FWD: ADD(PB(DPAD_UP)); break;     case DCB_BACK: ADD(PB(DPAD_DOWN)); break;
        case DCB_LEFT: ADD(PB(DPAD_LEFT)); break;  case DCB_RIGHT: ADD(PB(DPAD_RIGHT)); break;
        case DCB_RUN: ADD(PB(X)); break;           case DCB_RUN_TOGGLE: ADD(PB(LEFTSTICK)); break;
        case DCB_QUICKTURN: ADD(PB(RIGHTSTICK)); break;
        case DCB_AIM: ADD(DCB_PADT(0)); ADD(PB(LEFTSHOULDER)); break;
        case DCB_FIRE: ADD(DCB_PADT(1)); break;
        case DCB_TARGET: ADD(PB(RIGHTSHOULDER)); break;
        case DCB_ACTION: ADD(PB(A)); break;
        case DCB_INVENTORY: if (!map_btn()) ADD(PB(Y)); ADD(PB(B)); break;
        case DCB_CANCEL: ADD(PB(B)); break;
        case DCB_PAUSE: ADD(PB(START)); break;     case DCB_OPTIONS: ADD(PB(BACK)); break;
        default: break;
        }
    } else if (tpl == DCB_TPL_MODERN && dev == DCB_KB) {      /* раскладка до 04.10: ремейки RE */
        switch (act) {
        case DCB_FWD: ADD(K(W)); break;        case DCB_BACK: ADD(K(S)); break;
        case DCB_LEFT: ADD(K(A)); break;       case DCB_RIGHT: ADD(K(D)); break;
        case DCB_RUN: ADD(DCB_SHIFT); ADD(K(SPACE)); break;
        case DCB_QUICKTURN: ADD(K(X)); break;
        case DCB_AIM: ADD(MR); break;          case DCB_FIRE: ADD(ML); break;
        case DCB_ACTION: ADD(K(E)); if (!kb_ammo_f()) ADD(K(F)); ADD(K(RETURN)); break;
        case DCB_INVENTORY: ADD(K(TAB)); ADD(K(I)); if (!map_btn()) ADD(K(M)); ADD(K(Q)); break;
        case DCB_PAUSE: ADD(K(P)); break;      case DCB_OPTIONS: ADD(K(BACKSPACE)); break;
        default: break;                         /* бег переключением, смена цели, отмена (Esc — всегда) */
        }
    } else if (tpl == DCB_TPL_MODERN) {                        /* геймпад до 04.10 */
        switch (act) {
        case DCB_FWD: ADD(PB(DPAD_UP)); break;     case DCB_BACK: ADD(PB(DPAD_DOWN)); break;
        case DCB_LEFT: ADD(PB(DPAD_LEFT)); break;  case DCB_RIGHT: ADD(PB(DPAD_RIGHT)); break;
        case DCB_RUN: ADD(PB(X)); break;           case DCB_RUN_TOGGLE: ADD(PB(LEFTSTICK)); break;
        case DCB_QUICKTURN: ADD(PB(RIGHTSTICK)); break;
        case DCB_AIM: ADD(DCB_PADT(0)); if (shoulder_dup()) ADD(PB(LEFTSHOULDER)); break;
        case DCB_FIRE: ADD(DCB_PADT(1)); if (shoulder_dup()) ADD(PB(RIGHTSHOULDER)); break;
        case DCB_TARGET: if (!shoulder_dup()) ADD(PB(LEFTSHOULDER)); break;
        case DCB_ACTION: ADD(PB(A)); break;
        case DCB_INVENTORY: if (!map_btn()) ADD(PB(Y)); ADD(PB(B)); break;   /* B: в мире — инвентарь, на экранах игры — назад */
        case DCB_CANCEL: ADD(PB(B)); break;
        case DCB_PAUSE: ADD(PB(START)); break;     case DCB_OPTIONS: ADD(PB(BACK)); break;
        default: break;
        }
    } else if (dev == DCB_KB) {                                /* PC-версия 2000 года */
        switch (act) {
        case DCB_FWD: ADD(K(UP)); ADD(K(KP_8)); break;       case DCB_BACK: ADD(K(DOWN)); ADD(K(KP_2)); break;
        case DCB_LEFT: ADD(K(LEFT)); ADD(K(KP_4)); break;    case DCB_RIGHT: ADD(K(RIGHT)); ADD(K(KP_6)); break;
        case DCB_RUN: ADD(K(V)); break;
        case DCB_QUICKTURN: ADD(K(D)); break;
        case DCB_AIM: ADD(K(X)); if (mode == DCB_MODERN) ADD(MR); break;     /* в нашем режиме — и мышью */
        case DCB_FIRE: ADD(K(C)); if (mode == DCB_MODERN) ADD(ML); break;
        case DCB_TARGET: if (mode == DCB_ORIG) ADD(K(B)); break;            /* в нашем режиме цель — под перекрестием */
        case DCB_ACTION: ADD(K(C)); ADD(K(RETURN)); break;
        case DCB_INVENTORY: ADD(K(Z)); break;
        case DCB_PAUSE: ADD(K(A)); break;          case DCB_OPTIONS: ADD(DCB_CTRL); break;
        default: break;
        }
    } else {                                                   /* геймпад PS1 один в один */
        switch (act) {
        case DCB_FWD: ADD(PB(DPAD_UP)); break;     case DCB_BACK: ADD(PB(DPAD_DOWN)); break;
        case DCB_LEFT: ADD(PB(DPAD_LEFT)); break;  case DCB_RIGHT: ADD(PB(DPAD_RIGHT)); break;
        case DCB_RUN: ADD(PB(X)); break;                       /* □ */
        case DCB_QUICKTURN: ADD(DCB_PADT(1)); break;           /* R2 */
        case DCB_AIM: ADD(PB(RIGHTSHOULDER)); break;           /* R1 */
        case DCB_FIRE: ADD(PB(A)); break;                      /* ✕ при прицеле */
        case DCB_TARGET: if (mode == DCB_ORIG) ADD(PB(LEFTSHOULDER)); break;   /* L1 */
        case DCB_ACTION: ADD(PB(A)); break;                    /* ✕ */
        case DCB_INVENTORY: ADD(PB(B)); break;                 /* ○ */
        case DCB_CANCEL: ADD(PB(Y)); break;                    /* △ */
        case DCB_PAUSE: ADD(PB(START)); break;     case DCB_OPTIONS: ADD(PB(BACK)); break;
        default: break;
        }
    }
#undef ADD
    return n;
}

static void cust_match(int m, int d);
int dcb_layout_dev(int mode, int dev) {
    lay_init();
    const int m = mode == DCB_ORIG ? 1 : 0, d = dev == DCB_PAD ? 1 : 0;
    cust_match(m, d);                                     /* 21.12.2026: своя, равная шаблону, - шаблон */
    return s_layout[m][d];
}
int dcb_layout(int mode) { return dcb_layout_dev(mode, DCB_KB); }

static const char *tpl_name(int t) { return t == DCB_TPL_ORIG ? "Original" : t == DCB_TPL_MODERN ? "Modern" : "Custom"; }

/* своя раскладка типа игры и устройства — копией шаблона, с которого начинали (если её ещё нет) */
static void cust_init(int m, int d, int from_tpl) {
    if (s_have[m][d]) return;
    for (int a = 0; a < DCB_COUNT; a++) {
        int c[DCB_MAX] = { 0 };
        tpl_get(m, from_tpl, d, a, c);
        memcpy(s_cust[m][d][a], c, sizeof c);
    }
    s_have[m][d] = 1;
}

void dcb_set_layout_dev(int mode, int dev, int tpl) {
    lay_init();
    const int m = (mode == DCB_ORIG) ? 1 : 0, d = (dev == DCB_PAD) ? 1 : 0;
    if (tpl < DCB_TPL_ORIG || tpl > DCB_TPL_CUSTOM) tpl = dcb_default_tpl(mode, dev);
    if (tpl == DCB_TPL_CUSTOM) cust_init(m, d, s_layout[m][d] == DCB_TPL_CUSTOM ? dcb_default_tpl(mode, dev) : s_layout[m][d]);
    if (s_layout[m][d] != tpl) {
        s_layout[m][d] = tpl; s_serial++;
        fprintf(stderr, "binds: %s mode %s layout -> %s\n", m ? "original" : "modern", d ? "gamepad" : "keyboard", tpl_name(tpl));
    }
}
void dcb_set_layout(int mode, int tpl) { dcb_set_layout_dev(mode, DCB_KB, tpl); dcb_set_layout_dev(mode, DCB_PAD, tpl); }

static void cust_new_acts(int m, int d);
int dcb_get(int mode, int dev, int act, int *out) {
    lay_init();
    const int m = (mode == DCB_ORIG) ? 1 : 0;
    if (act < 0 || act >= DCB_COUNT || dev < 0 || dev > 1) return 0;
    cust_match(m, dev);                                   /* 21.12.2026 */
    if (s_layout[m][dev] == DCB_TPL_CUSTOM && s_have[m][dev]) {
        cust_new_acts(m, dev);
        int n = 0;
        for (int k = 0; k < DCB_MAX; k++) if (s_cust[m][dev][act][k]) out[n++] = s_cust[m][dev][act][k];
        return n;
    }
    return tpl_get(m, s_layout[m][dev] == DCB_TPL_CUSTOM ? dcb_default_tpl(mode, dev) : s_layout[m][dev], dev, act, out);
}

int dcb_norm(int code) {
    switch (code) {
    case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return DCB_SHIFT;
    case SDL_SCANCODE_LCTRL:  case SDL_SCANCODE_RCTRL:  return DCB_CTRL;
    case SDL_SCANCODE_LALT:   case SDL_SCANCODE_RALT:   return DCB_ALT;
    default: return code;
    }
}

/* пары, которые шаблоны делят намеренно: ✕ — действие и выстрел, B — инвентарь в мире и «назад» на экранах */
/* 01.11.2026 (сверка Controls с игрой): «инвентарь в мире и назад на экранах» - правило кнопки геймпада; у клавиатуры его нет,
 * клавиша обоих действий жала ○ и △ игры сразу, а строки молча показывали её в обоих. Теперь на клавиатуре клавиша, отданная
 * Inventory или Cancel, снимается со второго («taken from another action»). DC_KB_PAIR_PAD_ONLY=0 - как было. */
static int kb_pair_pad_only(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_KB_PAIR_PAD_ONLY"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int shared_pair(int a, int b, int dev) {
    if ((a == DCB_ACTION && b == DCB_FIRE) || (a == DCB_FIRE && b == DCB_ACTION)) return 1;
    /* 21.11: △ шаблона Original - карта в живом мире и «назад» на экранах (main.cpp dc_map_button), только у геймпада */
    if (dev == DCB_PAD && ((a == DCB_MAP && b == DCB_CANCEL) || (a == DCB_CANCEL && b == DCB_MAP))) return 1;
    if (dev == DCB_KB && kb_pair_pad_only()) return 0;
    return (a == DCB_INVENTORY && b == DCB_CANCEL) || (a == DCB_CANCEL && b == DCB_INVENTORY);
}

/* ⭐ 21.11.2026: своя раскладка из dc_user.cfg, записанная до появления действия (карта): у действия без строки в файле - входы
 * шаблона по умолчанию (dcb_cfg_read), а в файле тот же вход мог остаться у действия, которому его давал шаблон прежде (M и Y -
 * у инвентаря: у игрока своя раскладка клавиатуры нашего типа - копия шаблона с Tab / I / M). Такой вход переходит новому
 * действию, как при смене шаблона; вход, который игрок сам отдал другому действию, остаётся у него, а новое действие его не
 * получает. Раз на прочтение файла. DC_BIND_NEW_TAKE=0 - как было (вход и у прежнего действия, и у нового) */
static int new_take(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_BIND_NEW_TAKE"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int act_prev_owner(int a) { return a == DCB_MAP ? DCB_INVENTORY : -1; }   /* кому шаблон давал вход до появления a */
static void cust_new_acts(int m, int d) {
    if (!s_file_pend[m][d]) return;
    s_file_pend[m][d] = 0;
    if (!new_take() || !s_have[m][d]) return;
    for (int a = 0; a < DCB_COUNT; a++) {
        if (s_file_act[m][d][a]) continue;                      /* строка действия была в файле - его не трогаем */
        int *na = s_cust[m][d][a];
        for (int k = 0; k < DCB_MAX; k++) {
            const int code = na[k];
            if (!code) continue;
            int drop_new = 0;
            for (int b = 0; b < DCB_COUNT; b++) {
                if (b == a || !s_file_act[m][d][b] || shared_pair(a, b, d)) continue;
                int *c = s_cust[m][d][b];
                for (int j = 0; j < DCB_MAX; j++) {
                    if (c[j] != code) continue;
                    if (b == act_prev_owner(a)) {               /* вход шаблона прежде - переходит новому действию */
                        for (int i = j; i < DCB_MAX - 1; i++) c[i] = c[i + 1];
                        c[DCB_MAX - 1] = 0; j--;
                        fprintf(stderr, "binds: %s %s your layout predates '%s' - its input 0x%03X moved from '%s'\n",
                                m ? "original" : "modern", d ? "pad" : "kb", dcb_act_title(a), code, dcb_act_title(b));
                    } else {                                    /* вход игрока у другого действия - остаётся у него */
                        drop_new = 1;
                        fprintf(stderr, "binds: %s %s your layout predates '%s' - input 0x%03X stays on '%s' (your choice)\n",
                                m ? "original" : "modern", d ? "pad" : "kb", dcb_act_title(a), code, dcb_act_title(b));
                    }
                }
            }
            if (drop_new) { for (int i = k; i < DCB_MAX - 1; i++) na[i] = na[i + 1]; na[DCB_MAX - 1] = 0; k--; }
        }
    }
    s_serial++;
}

/* ⭐ 21.12.2026 (игрок: «почему-то у меня по дефолту в моем Play_Dev стоит button layout для клавиатуры с мышью Custom. Там
 * какая-то разница есть между Custom и Modern»): у него своя раскладка клавиатуры нашего типа с теми же клавишами, что у
 * шаблона Modern, - когда-то правили и вернули, а своя остаётся своей и правок шаблона больше не получает. Своя раскладка, где у
 * каждого действия ровно входы шаблона (порядок не важен), и есть этот шаблон: строка показывает его, в файл пишется он.
 * Сверка - после чтения dc_user.cfg и после каждой правки (назначили и вернули - снова шаблон); первым - шаблон по умолчанию.
 * DC_BIND_CUSTOM_MATCH=0 - как было */
static int cust_match_on(void) {
    static int v = -1;
    if (v < 0) { const char *e = SDL_getenv("DC_BIND_CUSTOM_MATCH"); v = (e && *e == '0') ? 0 : 1; }
    return v;
}
static int same_inputs(const int *a, const int *b) {
    for (int k = 0; k < DCB_MAX; k++) {
        if (!a[k]) continue;
        int in = 0;
        for (int j = 0; j < DCB_MAX; j++) if (b[j] == a[k]) in = 1;
        if (!in) return 0;
    }
    for (int k = 0; k < DCB_MAX; k++) {
        if (!b[k]) continue;
        int in = 0;
        for (int j = 0; j < DCB_MAX; j++) if (a[j] == b[k]) in = 1;
        if (!in) return 0;
    }
    return 1;
}
static void cust_match(int m, int d) {
    if (!s_match_pend[m][d]) return;
    s_match_pend[m][d] = 0;
    if (!cust_match_on() || s_layout[m][d] != DCB_TPL_CUSTOM || !s_have[m][d]) return;
    cust_new_acts(m, d);
    const int mode = m ? DCB_ORIG : DCB_MODERN, t0 = dcb_default_tpl(mode, d);
    for (int i = 0; i < 2; i++) {
        const int t = i == 0 ? t0 : (t0 == DCB_TPL_MODERN ? DCB_TPL_ORIG : DCB_TPL_MODERN);
        int ok = 1;
        for (int a = 0; a < DCB_COUNT && ok; a++) {
            int c[DCB_MAX] = { 0 };
            tpl_get(mode, t, d, a, c);
            ok = same_inputs(c, s_cust[m][d][a]);
        }
        if (!ok) continue;
        s_layout[m][d] = t; s_serial++;
        fprintf(stderr, "binds: %s mode %s - your own layout has exactly the keys of the %s layout, so it is %s now "
                        "(DC_BIND_CUSTOM_MATCH=0 - stays Custom)\n", m ? "original" : "modern", d ? "gamepad" : "keyboard",
                tpl_name(t), tpl_name(t));
        return;
    }
}

/* правка: тип игры и устройство уходят в свою раскладку (копия шаблона, с которого начинали) */
static int cust_begin(int m, int d) {
    lay_init();
    cust_new_acts(m, d);                                  /* 21.11: своя раскладка до новых действий - сначала сверить */
    if (s_layout[m][d] != DCB_TPL_CUSTOM) {
        s_have[m][d] = 0;
        cust_init(m, d, s_layout[m][d]);
        s_layout[m][d] = DCB_TPL_CUSTOM;
        fprintf(stderr, "binds: %s mode %s layout -> Custom (copied from the template)\n", m ? "original" : "modern",
                d ? "gamepad" : "keyboard");
    } else cust_init(m, d, dcb_default_tpl(m ? DCB_ORIG : DCB_MODERN, d));
    return m;
}

int dcb_assign(int mode, int dev, int act, int code, int add) {
    if (act < 0 || act >= DCB_COUNT || dev < 0 || dev > 1 || !dcb_code_ok(dev, code)) return -1;
    const int m = cust_begin(mode == DCB_ORIG ? 1 : 0, dev);
    code = dcb_norm(code);
    int moved = -1;
    for (int a = 0; a < DCB_COUNT; a++) {                 /* тот же вход у другого действия — снять */
        if (a == act || shared_pair(a, act, dev)) continue;
        int *c = s_cust[m][dev][a];
        for (int k = 0; k < DCB_MAX; k++) if (c[k] == code) {
            for (int j = k; j < DCB_MAX - 1; j++) c[j] = c[j + 1];
            c[DCB_MAX - 1] = 0; moved = a; k--;
        }
    }
    int *c = s_cust[m][dev][act];
    if (!add) {
        memset(c, 0, sizeof(int) * DCB_MAX); c[0] = code;
    } else {
        int have = 0, n = 0;
        for (int k = 0; k < DCB_MAX; k++) { if (c[k] == code) have = 1; if (c[k]) n++; }
        if (!have) {
            if (n >= DCB_MAX) { for (int j = 0; j < DCB_MAX - 1; j++) c[j] = c[j + 1]; n = DCB_MAX - 1; }
            c[n] = code;
        }
    }
    s_serial++;
    s_match_pend[m][dev] = 1;                             /* 21.12.2026: правка - сверить с шаблонами (cust_match) */
    fprintf(stderr, "binds: %s %s %s %s 0x%03X%s\n", m ? "original" : "modern", dev ? "pad" : "kb", dcb_act_key(act),
            add ? "+" : "=", code, moved >= 0 ? " (taken from another action)" : "");
    return moved;
}

void dcb_clear(int mode, int dev, int act) {
    if (act < 0 || act >= DCB_COUNT || dev < 0 || dev > 1) return;
    const int m = cust_begin(mode == DCB_ORIG ? 1 : 0, dev);
    memset(s_cust[m][dev][act], 0, sizeof(int) * DCB_MAX);
    s_serial++;
    s_match_pend[m][dev] = 1;                             /* 21.12.2026 */
}

/* 10.10: «Restore Defaults» — назад к шаблону этого типа игры и устройства по умолчанию (а не в копию шаблона) */
void dcb_restore(int mode, int dev) {
    if (dev < 0 || dev > 1) return;
    dcb_set_layout_dev(mode, dev, dcb_default_tpl(mode, dev));
    s_serial++;
    fprintf(stderr, "binds: %s mode %s back to the default layout (%s)\n", mode == DCB_ORIG ? "original" : "modern",
            dev ? "gamepad" : "keyboard", tpl_name(dcb_default_tpl(mode, dev)));
}

/* ---- входы: что можно назначить, подписи -------------------------------------------------------- */

typedef struct { int code; const char *label; } CodeLbl;
static const CodeLbl k_lbl[] = {
    { K(A), "A" }, { K(B), "B" }, { K(C), "C" }, { K(D), "D" }, { K(E), "E" }, { K(F), "F" }, { K(G), "G" },
    { K(H), "H" }, { K(I), "I" }, { K(J), "J" }, { K(K), "K" }, { K(L), "L" }, { K(M), "M" }, { K(N), "N" },
    { K(O), "O" }, { K(P), "P" }, { K(Q), "Q" }, { K(R), "R" }, { K(S), "S" }, { K(T), "T" }, { K(U), "U" },
    { K(V), "V" }, { K(W), "W" }, { K(X), "X" }, { K(Y), "Y" }, { K(Z), "Z" },
    { K(1), "1" }, { K(2), "2" }, { K(3), "3" }, { K(4), "4" }, { K(5), "5" }, { K(6), "6" }, { K(7), "7" },
    { K(8), "8" }, { K(9), "9" }, { K(0), "0" },
    { K(SPACE), "Space" }, { K(RETURN), "Enter" }, { K(TAB), "Tab" }, { K(BACKSPACE), "Backspace" },
    { K(ESCAPE), "Esc" },                     /* 01.11: только подпись неизменной клавиши (dcb_fixed), назначить нельзя */
    { DCB_SHIFT, "Shift" }, { DCB_CTRL, "Ctrl" }, { DCB_ALT, "Alt" }, { K(CAPSLOCK), "Caps Lock" },
    { K(UP), "\xE2\x86\x91" }, { K(DOWN), "\xE2\x86\x93" }, { K(LEFT), "\xE2\x86\x90" }, { K(RIGHT), "\xE2\x86\x92" },
    { K(HOME), "Home" }, { K(END), "End" },
    /* 25.10.2026 вечер: клавиши быстрых сохранений и F-ряд (кроме F11 - полный экран; F1 с 02.11 - запись скорости, main.cpp) */
    { K(DELETE), "Delete" }, { K(PAGEUP), "Page Up" }, { K(PAGEDOWN), "Page Down" },
    { K(F2), "F2" }, { K(F3), "F3" }, { K(F4), "F4" }, { K(F5), "F5" }, { K(F6), "F6" },
    { K(F7), "F7" }, { K(F8), "F8" }, { K(F9), "F9" }, { K(F10), "F10" }, { K(F12), "F12" },
    { K(KP_0), "Num 0" }, { K(KP_1), "Num 1" }, { K(KP_2), "Num 2" }, { K(KP_3), "Num 3" }, { K(KP_4), "Num 4" },
    { K(KP_5), "Num 5" }, { K(KP_6), "Num 6" }, { K(KP_7), "Num 7" }, { K(KP_8), "Num 8" }, { K(KP_9), "Num 9" },
    { K(KP_PLUS), "Num +" }, { K(KP_MINUS), "Num -" }, { K(KP_MULTIPLY), "Num *" }, { K(KP_DIVIDE), "Num /" },
    { K(KP_PERIOD), "Num ." }, { K(KP_ENTER), "Num Enter" },
    { K(MINUS), "-" }, { K(EQUALS), "=" }, { K(LEFTBRACKET), "[" }, { K(RIGHTBRACKET), "]" }, { K(SEMICOLON), ";" },
    { K(APOSTROPHE), "'" }, { K(COMMA), "," }, { K(PERIOD), "." }, { K(SLASH), "/" }, { K(BACKSLASH), "\\" },
    { K(GRAVE), "`" },
    { ML, "LMB" }, { MR, "RMB" }, { DCB_MOUSE(SDL_BUTTON_MIDDLE), "MMB" },
    { DCB_MOUSE(SDL_BUTTON_X1), "Mouse 4" }, { DCB_MOUSE(SDL_BUTTON_X2), "Mouse 5" },
    { DCB_WHEEL_UP, "Wheel Up" }, { DCB_WHEEL_DOWN, "Wheel Down" },          /* 10.10 */
    /* геймпад: значки схемы, где они есть (dcb_code_pad_icon); подпись — для крестовины рядом со значком и для Select */
    { PB(A), "A" }, { PB(B), "B" }, { PB(X), "X" }, { PB(Y), "Y" },
    { PB(LEFTSHOULDER), "L1" }, { PB(RIGHTSHOULDER), "R1" }, { DCB_PADT(0), "L2" }, { DCB_PADT(1), "R2" },
    { PB(LEFTSTICK), "L3" }, { PB(RIGHTSTICK), "R3" }, { PB(START), "Start" }, { PB(BACK), "Select" },
    { PB(DPAD_UP), "\xE2\x86\x91" }, { PB(DPAD_DOWN), "\xE2\x86\x93" }, { PB(DPAD_LEFT), "\xE2\x86\x90" },
    { PB(DPAD_RIGHT), "\xE2\x86\x92" }, { PB(TOUCHPAD), "Touchpad" },
};

const char *dcb_code_label(int code) {
    for (size_t i = 0; i < sizeof k_lbl / sizeof k_lbl[0]; i++) if (k_lbl[i].code == code) return k_lbl[i].label;
    return NULL;
}

int dcb_code_ok(int dev, int code) {
    code = dcb_norm(code);
    if (dev == DCB_PAD ? !DCB_IS_PAD(code) : DCB_IS_PAD(code)) return 0;
    if (code == K(ESCAPE)) return 0;                /* 01.11: Esc - неизменная клавиша (отмена ожидания, «назад») */
    return dcb_code_label(code) != NULL;            /* только входы из списка: у них есть подпись */
}

/* ⭐ 01.11.2026 (игрок: «а где Escape? на который открывается OPTION меню»): входы, которые не переназначаются, - для
 * строк назначений и списка своей раскладки (приглушённо, после назначенных). Клавиатура (main.cpp pad_from_keyboard_b):
 * Esc - в мире меню OPTION, на экранах игры и в окнах текста - назад; Backspace на экранах меню игры - назад
 * (dc_bs_menu_screen, DC_BS_BACK). DC_BIND_FIXED_SHOW=0 - не показывать, как было. */
int dcb_fixed(int dev, int act, int *out) {
    static int show = -1, bs = -1;
    if (show < 0) { const char *e = SDL_getenv("DC_BIND_FIXED_SHOW"); show = (e && *e == '0') ? 0 : 1; }
    if (bs < 0) { const char *e = SDL_getenv("DC_BS_BACK"); bs = (e && *e == '0') ? 0 : 1; }
    int n = 0;
    if (!show || dev != DCB_KB) return 0;
    if (act == DCB_OPTIONS) out[n++] = K(ESCAPE);
    if (act == DCB_CANCEL) { out[n++] = K(ESCAPE); if (bs) out[n++] = K(BACKSPACE); }
    return n;
}

int dcb_code_pad_icon(int code) {
    switch (code) {
    case PB(A): return DCS_CRS;       case PB(B): return DCS_CIR;
    case PB(X): return DCS_SQR;       case PB(Y): return DCS_TRI;
    case PB(LEFTSHOULDER): return DCS_L1;   case PB(RIGHTSHOULDER): return DCS_R1;
    case DCB_PADT(0): return DCS_L2;  case DCB_PADT(1): return DCS_R2;
    case PB(LEFTSTICK): return DCS_L3;      case PB(RIGHTSTICK): return DCS_R3;
    case PB(START): return DCS_OPTIONS;     case PB(TOUCHPAD): return DCS_TOUCH;
    case PB(DPAD_UP): case PB(DPAD_DOWN): case PB(DPAD_LEFT): case PB(DPAD_RIGHT): return DCS_DPAD;
    default: return -1;
    }
}

static const char *const k_act_title[DCB_COUNT] = {
    "Move Forward", "Move Backward", "Move Left", "Move Right",
    "Run (Hold)", "Run (Toggle)", "Quick Turn",
    "Aim", "Fire", "Switch Target",
    "Action / Confirm", "Inventory", "Cancel", "Pause", "OPTION Menu",   /* = подписи строк подстраниц (атлас меню) */
    "Quick Save", "Quick Load", "Next Slot", "Previous Slot",            /* 25.10 */
    "Switch Game Type",                                                  /* 25.10 ночь */
    "Next Weapon", "Previous Weapon", "Weapon 1", "Weapon 2", "Weapon 3", "Weapon 4",   /* 04.11: быстрые слоты */
    "Switch Ammo", "Reload", "Quick Heal",
    "Map",                                                               /* 21.11 */
};
static const char *const k_act_key[DCB_COUNT] = {
    "fwd", "back", "left", "right", "run", "runtoggle", "quickturn",
    "aim", "fire", "target", "action", "inventory", "cancel", "pause", "options",
    "qsave", "qload", "qslotnext", "qslotprev",
    "gametype",
    "qwnext", "qwprev", "qw1", "qw2", "qw3", "qw4", "qwammo", "qwreload", "qwheal",
    "map",
};
const char *dcb_act_title(int act) { return (act >= 0 && act < DCB_COUNT) ? k_act_title[act] : ""; }
const char *dcb_act_key(int act)   { return (act >= 0 && act < DCB_COUNT) ? k_act_key[act] : "?"; }

/* ---- dc_user.cfg: bind.<m|o>.<kb|pad>.<действие>=0x1A,0x2C (коды через запятую) ------------------- */

int dcb_cfg_read(const char *key, const char *val) {
    if (strncmp(key, "bind.", 5) != 0) return 0;
    const char *p = key + 5;
    if (strcmp(p, "qload_f7") == 0) { s_qload_mark = 1; return 1; }   /* 07.12: переход на F7 уже сделан (qload_f7) */
    int m;
    if (p[0] == 'm' && p[1] == '.') m = 0; else if (p[0] == 'o' && p[1] == '.') m = 1; else return 1;
    p += 2;
    int dev;
    if (strncmp(p, "kb.", 3) == 0) { dev = DCB_KB; p += 3; }
    else if (strncmp(p, "pad.", 4) == 0) { dev = DCB_PAD; p += 4; }
    else return 1;
    int act = -1;
    for (int a = 0; a < DCB_COUNT; a++) if (strcmp(p, k_act_key[a]) == 0) act = a;
    if (act < 0) return 1;
    /* своя раскладка — из файла; 25.10.2026 вечер: действия, которых в файле нет (быстрые сохранения у раскладок до 25.10), -
     * из шаблона по умолчанию (раньше - пустые: F10 и Del у своей раскладки молчали бы) */
    if (!s_have[m][dev]) {
        for (int a = 0; a < DCB_COUNT; a++) {
            int c0[DCB_MAX] = { 0 };
            tpl_get(m ? DCB_ORIG : DCB_MODERN, dcb_default_tpl(m ? DCB_ORIG : DCB_MODERN, dev), dev, a, c0);
            memcpy(s_cust[m][dev][a], c0, sizeof c0);
        }
        s_have[m][dev] = 1;
    }
    s_file_act[m][dev][act] = 1; s_file_pend[m][dev] = 1;    /* 21.11: строка была - новые действия сверит cust_new_acts */
    s_match_pend[m][dev] = 1;                                /* 21.12.2026: и с шаблонами сверит cust_match */
    int *c = s_cust[m][dev][act], n = 0;
    memset(c, 0, sizeof(int) * DCB_MAX);
    const char *q = val;
    while (*q && n < DCB_MAX) {
        char *e = NULL;
        const long v = strtol(q, &e, 0);
        if (e == q) break;
        int cv = (int)v;
        /* 07.12.2026 (qload_f7): Quick Load своей раскладки с F9 или F1 - один раз F7 (пока в файле нет строки bind.qload_f7) */
        if (qload_f7() && !s_qload_mark && act == DCB_QLOAD && dev == DCB_KB && (cv == K(F9) || cv == K(F1))) {
            fprintf(stderr, "binds: bind.%c.kb.qload - %s of the saved layout is F7 now (once; DC_QLOAD_F7=0 - as before)\n",
                    m ? 'o' : 'm', cv == K(F1) ? "F1" : "F9");
            cv = K(F7);
        }
        int dup = 0;
        for (int k = 0; k < n; k++) if (c[k] == cv) dup = 1;      /* 07.12: один код - один раз (F9 и F7 рядом) */
        if (!dup && cv > 0 && dcb_code_ok(dev, cv)) c[n++] = cv;
        q = e;
        while (*q == ',' || *q == ' ') q++;
    }
    s_serial++;
    return 1;
}

void dcb_cfg_write(FILE *f) {
    /* 07.12.2026 (qload_f7): метка первой - раскладки ниже уже с F7, при чтении перехода больше нет */
    if (qload_f7() || s_qload_mark) fprintf(f, "bind.qload_f7=1\n");
    for (int m = 0; m < 2; m++) {
        for (int d = 0; d < 2; d++) {
            if (!s_have[m][d]) continue;
            cust_new_acts(m, d);                          /* 21.11: в файл - уже сверенная */
            for (int a = 0; a < DCB_COUNT; a++) {
                fprintf(f, "bind.%c.%s.%s=", m ? 'o' : 'm', d ? "pad" : "kb", k_act_key[a]);
                int first = 1;
                for (int k = 0; k < DCB_MAX; k++) if (s_cust[m][d][a][k]) {
                    fprintf(f, "%s0x%03X", first ? "" : ",", s_cust[m][d][a][k]); first = 0;
                }
                fprintf(f, "\n");
            }
        }
    }
}
