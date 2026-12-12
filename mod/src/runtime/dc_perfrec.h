/* dc_perfrec.h - запись скорости у игроков (02.11.2026, dc_perfrec.cpp). F1 - вкл. и выкл.; DC_PERFREC=1 - с запуска, =0 - выкл. */
#ifndef DC_PERFREC_H
#define DC_PERFREC_H

#ifdef __cplusplus
extern "C" {
#endif

/* экраны, по которым идёт счёт (номера - в отчёте по порядку) */
enum {
    DCPR_WORLD = 0,     /* байт экрана 3, без нашего меню */
    DCPR_ITEMS,         /* 5 - предметы, карта, ящик */
    DCPR_OPTIONS,       /* 8 - родное OPTION */
    DCPR_DOORS,         /* 6 - двери */
    DCPR_TITLE,         /* 0 - логотипы и титул */
    DCPR_SCENES,        /* 1 - сцены с терминалом */
    DCPR_PCMENU,        /* наше меню (круг удержания) */
    DCPR_SPLASH,        /* экраны запуска */
    DCPR_OTHER,         /* прочие экраны игры */
    DCPR_START,         /* до первой развёртки: подготовка шейдеров, загрузка */
    DCPR_MODES
};

/* итог одной развёртки (главный поток, конец sdl_vblank_present_impl) */
typedef struct DcprVblank {
    int    mode;             /* DCPR_* */
    int    screen;           /* байт экрана игры, -1 - нет */
    double interval_ms;      /* от конца прошлой развёртки */
    double sleep_ms;         /* сон главного потока за это время (темп, круг меню) */
    double emu_ms;           /* эмуляция кадра игры (конец прошлой развёртки -> вход в эту) */
    double gpu_ms;           /* видеокарта: проход кадра + постобработка (сглаженное), 0 - нет */
    int    pic_new, pic_btw; /* нарисован кадр такта (A) / между тактами (B) */
    int    presents;         /* показов до DXGI за это время (любым потоком), -1 - не известно */
    int    late, skips, moved, dry;   /* опоздал показ, догон пропустил картинку, сетка сдвинулась, звук пустел */
} DcprVblank;

void dcpr_init(void);                        /* главный поток, один раз, как можно раньше */
int  dcpr_on(void);                          /* запись есть (ждёт F1 или идёт) */
int  dcpr_recording(void);                   /* запись идёт */
int  dcpr_toggle(void);                      /* главный поток, F1: 1 - пошла, 0 - остановлена (отчёт дописывает поток записи),
                                                -1 - прошлая ещё пишет отчёт, -2 - записи нет (DC_PERFREC=0), -3 - не пошла */
int  dcpr_note(void);                        /* главный поток: отчёт остановленной записи 1 - записан, 2 - не записать; 0 - нет вести */
void dcpr_vblank(const DcprVblank *v);       /* главный поток, каждая развёртка */
void dcpr_thread_name(const wchar_t *name);  /* имя текущего потока (в отчёте и в отладчике) */
void dcpr_settings(const char *text);        /* главный поток: настройки экрана и графики строкой (dc_settings_dump) */
void dcpr_present_note(double ms);           /* любой поток: вызов SDL_RenderPresent длился ms (зовётся, пока идёт запись) */
void dcpr_pipeline_note(double ms);          /* любой поток: построен конвейер Vulkan за ms (gpu_vk_raster.cpp, vkp_create) */

#ifdef __cplusplus
}
#endif

#endif
