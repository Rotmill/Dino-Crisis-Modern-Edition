/* dc_threads.h - мягкое размещение потоков (02.11.2026, dc_threads.c). По умолчанию вкл., DC_THREAD_PLACE=0 - выкл. */
#ifndef DC_THREADS_H
#define DC_THREADS_H

#ifdef __cplusplus
extern "C" {
#endif

void        dc_threads_main_init(void);              /* главный поток, один раз, до остальных потоков */
void        dc_threads_place_hot(void);              /* в начале потоков показа, задания показа и растра 1x */
const char *dc_threads_desc(void);                   /* что сделано - строкой (журнал, отчёт записи скорости) */

#ifdef __cplusplus
}
#endif

#endif
