// The texture pack import inside the game - dcme_texpacks.h (07.12.2026, S109; 08.12.2026, S110: dcme_texpacks2 - the progress)
#include "dcme_texpacks.h"

#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "texpacks.h"
#include "workers.h"

static const std::vector<fs::path>* s_folders = nullptr;   // 28.12.2026: dcme_texpacks4's list, for its call only

extern "C" int dcme_texpacks2(const char* image_utf8, const char* mods_utf8, void (*line)(const char* utf8, void* ud),
                              void (*progress)(int stage, int done, int total, const char* name_utf8, void* ud), void* ud) {
    try {
        if (!image_utf8 || !*image_utf8 || !mods_utf8 || !*mods_utf8) {
            if (line) line("texture packs: no image or no mods folder given", ud);
            return 1;
        }
        std::unique_ptr<dc::Progress> pr;
        if (progress)
            pr.reset(new dc::Progress([progress, ud](int stage, int done, int total, const std::string& name) {
                progress(stage, done, total, name.c_str(), ud);
            }));
        return dc::texpacks_run(dc::u8path(image_utf8), dc::u8path(mods_utf8), [&](const std::string& s) {
            if (line) line(s.c_str(), ud);
        }, nullptr, pr.get(), s_folders);
    } catch (const std::bad_alloc&) {
        if (line) line("texture packs: not enough memory", ud);
    } catch (const std::exception& e) {
        if (line) {
            char b[600];
            std::snprintf(b, sizeof b, "texture packs: stopped: %s", e.what() ? e.what() : "an error");
            line(b, ud);
        }
    } catch (...) {
        if (line) line("texture packs: stopped by an error", ud);
    }
    return 1;
}

extern "C" int dcme_texpacks(const char* image_utf8, const char* mods_utf8, void (*line)(const char* utf8, void* ud), void* ud) {
    return dcme_texpacks2(image_utf8, mods_utf8, line, nullptr, ud);
}

/* 16.12.2026: the game's own disc (dcme_texpacks.h) - its list for this run only */
extern "C" int dcme_texpacks3(const char* image_utf8, const char* mods_utf8, const char* files_tsv,
                              void (*line)(const char* utf8, void* ud),
                              void (*progress)(int stage, int done, int total, const char* name_utf8, void* ud), void* ud) {
    try { dc::disc_known_files(files_tsv); } catch (...) { dc::disc_known_files(nullptr); }
    const int rc = dcme_texpacks2(image_utf8, mods_utf8, line, progress, ud);
    dc::disc_known_files(nullptr);
    return rc;
}

/* 28.12.2026: the packs of pictures the game has found (dcme_texpacks.h) */
extern "C" int dcme_texpacks4(const char* image_utf8, const char* mods_utf8, const char* files_tsv, const char* folders_utf8,
                              void (*line)(const char* utf8, void* ud),
                              void (*progress)(int stage, int done, int total, const char* name_utf8, void* ud), void* ud) {
    std::vector<fs::path> f;
    if (folders_utf8) {
        try {
            for (const char* s = folders_utf8; *s;) {
                const char* e = std::strchr(s, '\n');
                const std::string l = e ? std::string(s, e) : std::string(s);
                if (!l.empty()) f.push_back(dc::u8path(l));
                s = e ? e + 1 : s + l.size();
            }
        } catch (...) { f.clear(); }
        s_folders = &f;
    }
    const int rc = dcme_texpacks3(image_utf8, mods_utf8, files_tsv, line, progress, ud);
    s_folders = nullptr;
    return rc;
}
