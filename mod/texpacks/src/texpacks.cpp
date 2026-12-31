// The HD texture packs of <mods>\Third-Party Texture Packs (S111; Texture Packs till S110) - texpacks.h. 07.12.2026 (S109): out
// of the CLI's texpacks (S108, cli_main.cpp) - the same steps, the same .packs and skip.txt; inside the game (dcme_texpacks.h)
// folders only: an archive is left with a line, its player unpacks it (the player: "Zip - let the user unpack it: it must be a
// folder with pictures")
#include "texpacks.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <cwchar>
#include <map>
#include <sstream>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN   // the game defines it on its command line
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "convert_tex.h"
#include "packs.h"
#include "workers.h"   // 08.12.2026 (S110): the progress

namespace dc {

namespace {

std::string lower_ext(const fs::path& p) {
    std::string e = path_u8(p.extension());
    for (auto& c : e) c = (char)tolower((unsigned char)c);
    return e;
}

long long ft_ticks(const FILETIME& t) { return (long long)(((unsigned long long)t.dwHighDateTime << 32) | t.dwLowDateTime); }

// the files of a folder at any depth: their bytes and the newest time, as the folder lists them (100 ns since 1601 - what the
// CLI of S108 wrote into skip.txt, whatever compiler builds this); folders behind links are not gone into
void folder_stamp(const std::wstring& dir, unsigned long long& bytes, long long& newest) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) folder_stamp(dir + L"\\" + fd.cFileName, bytes, newest);
            continue;
        }
        bytes += ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        newest = std::max(newest, ft_ticks(fd.ftLastWriteTime));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

}  // namespace

bool is_archive(const fs::path& p) {
    const std::string e = lower_ext(p);
    if (e == ".zip" || e == ".rar" || e == ".7z" || e == ".tar" || e == ".tgz") return true;
    return (e == ".gz" || e == ".xz" || e == ".bz2") && lower_ext(p.stem()) == ".tar";
}

int texpacks_run(const fs::path& image, const fs::path& mods, const std::function<void(const std::string&)>& line,
                 const TexPackArchive& archive, Progress* progress, const std::vector<fs::path>* folders) {
    const auto t0 = std::chrono::steady_clock::now();
    auto say = [&](const std::string& s) { if (line) line(s); };
    // 08.12.2026 (S111): mods\Texture Packs (its name till S110) moved to mods\Third-Party Texture Packs first (packs.h); it
    // cannot be (in use) - that line the last one, nothing imported
    {
        std::string msg;
        const int mv = tex_packs_move_old(mods, msg);
        if (!msg.empty()) say("texture packs: " + msg);
        if (mv < 0) return 1;
    }
    const fs::path tp = mods / kTexPacks, done = tp / ".packs", skipf = done / "skip.txt";
    // the package's own folders (its textures, models, rooms...): not packs
    static const char* const own_dirs[] = {"textures", "screens", "rooms", "doors", "characters", "items", "weapons", "movie",
                                           "videos", "sound", "sounds", "other", "collision", "source"};
    struct Pack {
        fs::path p;
        std::wstring wname;
        std::string name, key;   // key: "bytes|time" - a pack changed is new again
        bool dir = false;
        bool stays = false;       // 28.12.2026: outside the packs' folder - not moved, listed in skip.txt as taken
    };
    std::vector<Pack> packs;
    if (folders)                  // 28.12.2026 (the game, dcme_texpacks4): its list of folders
        for (const fs::path& f : *folders) {
            Pack k;
            k.p = f;
            k.name = path_u8(f.lexically_relative(tp));
            if (k.name.empty() || k.name == ".") continue;
            k.wname = u8path(k.name).wstring();
            k.stays = k.name.rfind("..", 0) == 0;
            k.dir = true;
            unsigned long long bytes = 0;
            long long newest = 0;
            folder_stamp(k.p.wstring(), bytes, newest);
            k.key = strfmt("%llu|%lld", bytes, newest);
            packs.push_back(k);
        }
    {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((tp.wstring() + L"\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                Pack k;
                k.wname = fd.cFileName;
                k.p = tp / fs::path(k.wname);
                k.name = path_u8(fs::path(k.wname));
                if (k.name.empty() || k.name[0] == '.') continue;
                k.dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                if (k.dir && folders) continue;   // 28.12.2026: named by the game
                if (k.dir) {
                    bool own = false;
                    for (const char* o : own_dirs) own = own || !_stricmp(k.name.c_str(), o);
                    if (own) continue;
                    unsigned long long bytes = 0;   // its files' bytes and the newest time (its own too)
                    long long newest = ft_ticks(fd.ftLastWriteTime);
                    folder_stamp(k.p.wstring(), bytes, newest);
                    k.key = strfmt("%llu|%lld", bytes, newest);
                } else {
                    if (!is_archive(k.p)) continue;
                    k.key = strfmt("%llu|%lld", ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow, ft_ticks(fd.ftLastWriteTime));
                }
                packs.push_back(k);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
    }
    // .packs\skip.txt: "name|bytes|time|why" of the packs left where they are
    std::map<std::string, std::string> skip;
    {
        Bytes b;
        if (read_file(skipf, b)) {
            std::istringstream is(std::string(b.begin(), b.end()));
            std::string l;
            while (std::getline(is, l)) {
                if (!l.empty() && l.back() == '\r') l.pop_back();
                if (l.empty() || l[0] == '#') continue;
                size_t a = l.find('|');
                if (a != std::string::npos) a = l.find('|', a + 1);
                if (a != std::string::npos) a = l.find('|', a + 1);
                if (a != std::string::npos) skip[l.substr(0, a)] = l;
            }
        }
    }
    std::vector<const Pack*> fresh;
    std::string kept_lines;   // the lines of skip.txt of the packs still there as they were
    for (const Pack& k : packs) {
        auto s = skip.find(k.name + "|" + k.key);
        if (s == skip.end()) fresh.push_back(&k);
        else kept_lines += s->second + "\n";
    }
    if (fresh.empty()) {
        say("texture packs: nothing new" + (packs.empty() ? std::string() : strfmt(" (%d left as they were, .packs\\skip.txt)", (int)packs.size())));
        return 0;
    }
    std::sort(fresh.begin(), fresh.end(), [](const Pack* x, const Pack* y) { return _wcsicmp(x->wname.c_str(), y->wname.c_str()) < 0; });
    int written = 0, screens = 0, failed = 0, errors = 0;
    std::vector<const Pack*> took;
    std::vector<std::pair<const Pack*, std::string>> left;   // not taken: why
    std::vector<const Pack*> todo;
    for (const Pack* k : fresh) {
        if (!k->dir && !archive) {   // the game: an archive is the player's to unpack (nothing opened for it)
            left.push_back({k, std::string("an archive: unpack it into a folder in ") + kTexPacks});
            failed++;
        } else
            todo.push_back(k);
    }
    ConvertReport crep;
    if (!todo.empty()) {
        if (progress) {   // 08.12.2026 (S110): the window's stages (texpacks.h)
            progress->base = tp;
            progress->at(0, 0, 0, std::string());
        }
        Disc d;
        std::string err;
        if (!d.open(image, err)) { say("texture packs: cannot open the image " + path_u8(image) + ": " + err); return 1; }
        if (!d.dino_crisis) { say("texture packs: the image is not Dino Crisis: " + path_u8(image)); return 1; }
        if (disc_known_on())   // 16.12.2026: the game's own disc - any version it was installed from
            say("texture packs: the game's disc, boot exe " + (d.exe_name.empty() ? std::string("unknown") : d.exe_name) +
                (disc_known_added() ? strfmt(", %d of its files from the game's list (its directory does not show them)", disc_known_added())
                                    : std::string()));
        // 08.12.2026 (S112): stage 0 - done of total files of the disc read: the textures' catalog (the library), then the index
        // the pictures are placed by - one for all the packs of the run (built by the first with pictures), both on every core;
        // name - the first pack, then each pack's own
        const int n_index = hd_index_files(d);
        int n_lib = 0, at0 = 0;
        std::string cur = todo[0]->name;
        Library lib;
        lib.build_textures(d, [&](int done_n, int total_n) {
            n_lib = total_n;
            at0 = done_n;
            if (progress) progress->at(0, at0, n_lib + n_index, cur);
        });
        HdIndexShare share([&](int done_n, int total_n) {
            at0 = n_lib + done_n;
            if (progress) progress->at(0, at0, n_lib + total_n, cur);
        });
        int was = 0;
        if (!tex_packs_ready(mods, was, err)) { say("texture packs: " + err); return 1; }
        for (const Pack* k : todo) {
            say("texture pack " + k->name + ": importing");
            cur = k->name;
            if (progress) progress->at(0, at0, n_lib + n_index, k->name);
            HdReport rep;
            if (k->dir) hd_import_dir(d, lib, k->p, path_u8(k->p), tp, true, rep, nullptr, mods, progress, &share);
            else archive(d, lib, k->p, tp, mods, rep, &share);
            for (auto& l : rep.lines) say("  " + l);
            written += rep.written;
            screens += rep.screens;
            errors += rep.errors;
            if (rep.written || rep.screens || rep.same || rep.kept) took.push_back(k);
            else {
                // why: its error (cannot unpack it, write its pictures, read any of them - that line), else no texture of the game in it
                std::string why = rep.images ? "no picture of it is a texture of the game" : "no pictures in it";
                if (rep.errors || (rep.images && rep.unsupported >= rep.images))
                    for (auto& l : rep.lines)
                        if (l.find("cannot") != std::string::npos || l.find("not enough memory") != std::string::npos) { why = l; break; }
                left.push_back({k, why});
                failed++;
            }
        }
        share.release();   // 08.12.2026 (S112): the index given back - no more packs (till S111 each import's own was gone here)
        if (written || screens) {
            say("texture packs: building");
            if (progress) progress->at(3, 0, 0, std::string());
            convert_tex_pack(d, lib, tp, crep);
            if (crep.errors) {
                for (auto& l : crep.lines) say("  " + l);
                // the build stopped: the packs of this run stay where they are, listed in skip.txt with its error - tried again
                // when they change (or skip.txt away), as any pack not taken; nothing is looked at again at the next start
                std::string why = strfmt("the build stopped (errors %d)", crep.errors);
                if (!crep.failed.empty() && crep.failed[0].first < crep.lines.size()) why += ": " + crep.lines[crep.failed[0].first];
                for (const Pack* k : took) left.push_back({k, why});
                failed += (int)took.size();
                took.clear();
            }
        } else
            tex_packs_undo(mods, was);
    }
    // the packs taken out of the way (after the build: one stopped before it is taken again)
    std::error_code ec;
    if (!took.empty() || !left.empty()) fs::create_directories(done, ec);
    for (const Pack* k : took) {
        if (k->stays) {   // 28.12.2026
            say("texture pack " + k->name + ": taken, its folder stays where it is");
            kept_lines += k->name + "|" + k->key + "|taken, it stays where it is\n";
            continue;
        }
        fs::path to = done / k->p.filename();
        for (int n = 2; fs::exists(to, ec) && n < 1000; n++)
            to = done / u8path(k->dir ? k->name + strfmt(" (%d)", n)
                                      : path_u8(k->p.stem()) + strfmt(" (%d)", n) + path_u8(k->p.extension()));
        std::error_code e2;
        fs::rename(k->p, to, e2);
        if (e2) left.push_back({k, "taken; it could not be moved into .packs (open in another program?)"});
        else say("texture pack " + k->name + ": taken, now in .packs\\" + path_u8(to.filename()));
    }
    for (auto& l : left) {
        say("texture pack " + l.first->name + ": " + (l.second.rfind("taken", 0) == 0 ? "" : "not taken - ") + l.second);
        std::string why = l.second;
        for (char& c : why) if (c == '\n' || c == '\r') c = ' ';
        kept_lines += l.first->name + "|" + l.first->key + "|" + why + "\n";
    }
    if (!kept_lines.empty() || fs::exists(skipf, ec))
        write_text(skipf, std::string("# DC ME Studio (texpacks): packs left in ") + kTexPacks +
                              " - not tried again till they change; this file away: all of them again\n# name|bytes|time|why\n" + kept_lines);
    say(strfmt("texture packs: %d taken (textures written %d, screens %d, built %d%s), %d not taken; %.1f s", (int)took.size(), written,
               screens, crep.built, errors ? strfmt(", errors %d", errors).c_str() : "", failed,
               std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()));
    return failed || crep.errors || errors ? 1 : 0;
}

}  // namespace dc
