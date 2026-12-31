/* dc_texpacks_posix.h - the studio's HD texture pack import (runtime/texpacks, built as the studio gives it) on Linux.
 *
 * 13.12.2026 (Linux, with the port of PR 27 by ariusxi): the module calls a few Win32 functions. On Linux the build forces
 * this header into each of its sources and gives them a stand-in <windows.h> that includes it (mod/project/CMakeLists.txt,
 * the Linux branch) - the module's files stay as the studio wrote them. Most calls (FindFirstFileW, MultiByteToWideChar,
 * Sleep, SetThreadPriority, _wfopen, _stricmp) come from dc_win32_posix.h; the rest is here. wic.cpp (the decoders of
 * Windows for WEBP, DDS, JPEG XL, TIFF, AVIF) has no Linux twin: its wic_decode answers "cannot" (dc_png.cpp), so such
 * pictures of a pack are skipped; PNG, JPEG, TGA and BMP go through the module's stb_image as on Windows.
 * The Windows build never includes this header.
 */
#ifndef DC_TEXPACKS_POSIX_H
#define DC_TEXPACKS_POSIX_H
#ifndef _WIN32

#include "dc_platform.h"
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include <wctype.h>

/* 64-bit file positions */
#define _fseeki64 fseeko
#define _ftelli64 ftello

#define FILE_ATTRIBUTE_REPARSE_POINT 0x400u   /* never set: dc_win32_posix.c follows links */
#define ERROR_FILE_NOT_FOUND 2u
#define ERROR_PATH_NOT_FOUND 3u
/* after a failed FindFirstFileW: a missing folder is ERROR_PATH_NOT_FOUND, as on Windows */
static inline DWORD GetLastError(void)
{
    return (errno == ENOENT || errno == ENOTDIR) ? ERROR_PATH_NOT_FOUND : errno ? 0x20000000u | (DWORD)errno : 0u;
}

static inline DWORD CharLowerBuffW(wchar_t *s, DWORD n)
{
    for (DWORD i = 0; i < n; i++) s[i] = (wchar_t)towlower((wint_t)s[i]);
    return n;
}

typedef struct {
    DWORD    dwLength, dwMemoryLoad;
    uint64_t ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual,
             ullAvailExtendedVirtual;
} MEMORYSTATUSEX;
/* the memory the system can give now (MemAvailable of /proc/meminfo, else the free pages) */
static inline BOOL GlobalMemoryStatusEx(MEMORYSTATUSEX *m)
{
    const long pg = sysconf(_SC_PAGESIZE), tot = sysconf(_SC_PHYS_PAGES);
    if (!m || pg <= 0 || tot <= 0) return FALSE;
    uint64_t avail = 0;
    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char line[128];
        unsigned long long kb = 0;
        while (fgets(line, sizeof line, f))
            if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) { avail = (uint64_t)kb * 1024u; break; }
        fclose(f);
    }
    if (!avail) {
        const long av = sysconf(_SC_AVPHYS_PAGES);
        avail = av > 0 ? (uint64_t)av * (uint64_t)pg : 0;
    }
    m->ullTotalPhys = (uint64_t)tot * (uint64_t)pg;
    m->ullAvailPhys = avail;
    m->ullTotalPageFile = m->ullAvailPageFile = 0;
    m->ullTotalVirtual = m->ullAvailVirtual = (uint64_t)1 << 47;   /* 64-bit: the address space is no limit here */
    m->ullAvailExtendedVirtual = 0;
    m->dwMemoryLoad = m->ullTotalPhys ? (DWORD)(100u - avail * 100u / m->ullTotalPhys) : 0u;
    return TRUE;
}

#ifdef __cplusplus
/* std::filesystem paths are narrow (UTF-8) on Linux; the module compares their names with wide ones, as on Windows */
static inline int dc_wcsicmp(const char *a, const wchar_t *b)
{
    wchar_t w[1024];
    const int n = MultiByteToWideChar(CP_UTF8, 0, a, -1, w, 1024);
    return n > 0 ? dc_wcsicmp(w, b) : 1;
}
#endif

#endif /* !_WIN32 */
#endif
