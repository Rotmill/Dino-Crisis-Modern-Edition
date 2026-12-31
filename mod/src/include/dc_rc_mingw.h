/* dc_rc_mingw.h - 13.12.2026: the release's free compiler (llvm-mingw). Its <time.h> brings CLOCK_MONOTONIC from
 * winpthreads, so rcheevos' rc_client.c takes clock_gettime - a winpthreads function the game does not link
 * ("undefined symbol: clock_gettime64"). With CLOCK_MONOTONIC undefined rc_client.c takes its Windows clock
 * (QueryPerformanceCounter): the code the MSVC dev build runs. runtime.cmake force-includes this file into rc_client.c
 * for MinGW only; rcheevos itself stays as released. */
#ifndef DC_RC_MINGW_H
#define DC_RC_MINGW_H
#include <time.h>
#undef CLOCK_MONOTONIC
#endif
