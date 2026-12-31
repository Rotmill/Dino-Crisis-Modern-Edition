/* dcme_av.cpp - dcme_av.dll (28.12.2026): the movies of the mods that Windows itself cannot decode. The HD pack made for Dino Crisis Classic REbirth is H.264 High 4:4:4, which Media Foundation refuses.
 *
 * A library of its own beside the game: FFmpeg (LGPL 2.1 or later, https://ffmpeg.org) with only what such a file needs - MP4 / MOV, H.264, AAC and the change of the picture and the sound to what the game
 * takes - and these few calls. The game asks for it when a movie of a mod does not open the usual way (dc_movie.cpp) and works without it. Its source is this file, dc_movie_av.inl and FFmpeg as released;
 * how it is put together - tools/av/README.txt of the mod's package. Not a part of the game's own build. */
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <new>
#include <string>
#include <vector>

namespace {
struct Frame { std::vector<uint32_t> px; int w = 0, h = 0; double t = -1; };
std::string utf8_path(const std::wstring& w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, NULL, 0, NULL, NULL);
    std::string s(n > 0 ? (size_t)(n - 1) : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, NULL, NULL);
    return s;
}
#include "dc_movie_av.inl"
struct Movie { AvReader r; Frame f; };
}

#define OUT_ extern "C" __declspec(dllexport)
OUT_ int   dcme_av_version(void) { return 1; }                                      /* of these calls */
OUT_ const char* dcme_av_ffmpeg(void) { return av_version_info(); }
OUT_ void* dcme_av_open(const wchar_t* path, int* w, int* h, double* seconds) {
    av_log_set_level(AV_LOG_QUIET);
    Movie* m = new (std::nothrow) Movie; if (!m) return nullptr;
    if (!path || !m->r.open(path)) { delete m; return nullptr; }
    *w = m->r.w; *h = m->r.h; *seconds = m->r.dur;
    return m;
}
OUT_ int   dcme_av_seek(void* p, double t) { return p && ((Movie*)p)->r.seek(t) ? 1 : 0; }
/* the next picture, BGRA from the top; it lives till the next call. nullptr - the end */
OUT_ const uint32_t* dcme_av_next(void* p, int* w, int* h, double* t) {
    Movie* m = (Movie*)p; if (!m || !m->r.next(m->f)) return nullptr;
    *w = m->f.w; *h = m->f.h; *t = m->f.t;
    return m->f.px.data();
}
OUT_ void  dcme_av_close(void* p) { if (p) { ((Movie*)p)->r.close(); delete (Movie*)p; } }
/* the whole sound, 16 bits, one or two channels at its own rate; let go by dcme_av_free */
OUT_ int   dcme_av_audio(const wchar_t* path, int16_t** pcm, uint32_t* frames, int* ch, int* rate) {
    *pcm = nullptr; *frames = 0; *ch = 0; *rate = 0;
    av_log_set_level(AV_LOG_QUIET);
    std::vector<int16_t> all; int oc = 0, sr = 0;
    if (!path || !decode_audio(path, all, oc, sr) || oc < 1) return 0;
    int16_t* o = (int16_t*)malloc(all.size() * 2); if (!o) return 0;
    memcpy(o, all.data(), all.size() * 2);
    *pcm = o; *frames = (uint32_t)(all.size() / (size_t)oc); *ch = oc; *rate = sr;
    return 1;
}
OUT_ void  dcme_av_free(void* p) { free(p); }
