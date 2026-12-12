// The texture pack import inside the game - dcme_texpacks.h (07.12.2026, S109; 08.12.2026, S110: dcme_texpacks2 - the progress)
#include "dcme_texpacks.h"

#include <cstdio>
#include <exception>
#include <memory>
#include <new>
#include <string>

#include "texpacks.h"
#include "workers.h"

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
        }, nullptr, pr.get());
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
