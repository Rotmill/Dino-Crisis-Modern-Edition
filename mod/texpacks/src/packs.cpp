// Mod packages (10.10.2026) - see packs.h. The order rules are the game's (dc_mods.c vpack_order).
#include "packs.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <set>
#include <string>
#include <vector>

#include "dcme_texpacks.h"   // 08.12.2026 (S111): DCME_TEXPACKS_DIR - the packs' folder, the game's name for it too
#include "json_inc.h"   // json

namespace dc {

static std::wstring lower_w(std::wstring s) {
    CharLowerBuffW(&s[0], (DWORD)s.size());
    return s;
}

// files of a package that are about it, not for the game; 02.11.2026 (b2 fixes, finding 8): flags.json too - the Studio's names
// of flags (ui_flags.cpp), which the game never reads (modcheck.cpp leaves it out as well)
static bool is_meta(const std::string& rel_top) {
    const std::string u = upper(rel_top);
    return u == "MOD.JSON" || u == "PREVIEW.PNG" || u == "README.TXT" || u == "FLAGS.JSON";
}

// a file the game merges instead of taking whole (not a conflict)
static bool merged_file(const std::string& rel) {
    const std::string u = upper(rel);
    if (u == "NAMES.TXT" || u == "OTHER\\SLUS_009.22") return true;
    return u.size() >= 9 && u.compare(u.size() - 9, 9, "INDEX.TXT") == 0;
}

static void files_of(const fs::path& dir, bool root, const std::set<std::wstring>& packs_lower,
                     std::vector<std::string>& out) {
    std::error_code ec;
    auto it = fs::recursive_directory_iterator(dir, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        const fs::path rel = fs::relative(it->path(), dir, ec);
        const std::wstring top = rel.begin() != rel.end() ? (*rel.begin()).wstring() : std::wstring();
        if (it->is_directory(ec)) {
            if (root && it.depth() == 0 && packs_lower.count(lower_w(top))) it.disable_recursion_pending();
            if (!top.empty() && top[0] == L'.') it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        const std::string r = path_u8(rel);
        if (it.depth() == 0) {
            if (root && (upper(r) == "LOAD_ORDER.TXT" || upper(r) == "NAMES.TXT" || upper(r) == "FLAGS.JSON")) continue;
            if (!root && is_meta(r)) continue;
        }
        if (!r.empty() && r[0] == '.') continue;
        out.push_back(r);
    }
}

// 02.11.2026 (b2 fixes, finding 5): the packages in the game's order (dc_mods.c vpack_order) - the one rule of the Mods manager
// and the mods views (mods_scan.cpp): the folders with mod.json, the ones load_order.txt lists first ("-" in front - off; names
// case aside, a BOM and blanks skipped), the rest on, by name case aside
const char* const kMergedPack = "_merged";
bool is_merged_pack(const std::string& dir) { return _stricmp(dir.c_str(), kMergedPack) == 0; }

std::vector<std::pair<std::string, bool>> pack_order(const fs::path& mods) {
    std::vector<std::pair<std::string, bool>> out;
    std::vector<std::string> found;
    std::error_code ec;
    for (auto it = fs::directory_iterator(mods, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code e2;
        if (!it->is_directory(e2)) continue;
        const std::string d = path_u8(it->path().filename());
        if (d.empty() || d[0] == '.') continue;
        if (!fs::is_regular_file(it->path() / "mod.json", e2)) continue;
        found.push_back(d);
    }
    std::vector<bool> used(found.size(), false);
    Bytes lo;
    if (read_file(mods / "load_order.txt", lo)) {
        std::string t(lo.begin(), lo.end());
        size_t a = 0;
        while (a < t.size()) {
            size_t b2 = t.find('\n', a);
            if (b2 == std::string::npos) b2 = t.size();
            std::string l = t.substr(a, b2 - a);
            a = b2 + 1;
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
            size_t s = 0;
            while (s < l.size() && (l[s] == ' ' || l[s] == '\t' || (unsigned char)l[s] == 0xEF || (unsigned char)l[s] == 0xBB ||
                                    (unsigned char)l[s] == 0xBF)) s++;
            l = l.substr(s);
            if (l.empty() || l[0] == '#') continue;
            const bool off = l[0] == '-';
            if (off) l = l.substr(1);
            std::wstring lw;
            try {
                lw = lower_w(u8path(l).wstring());
            } catch (...) {
                continue;   // not UTF-8: the game's MultiByteToWideChar does not take it either
            }
            for (size_t i = 0; i < found.size(); i++)
                if (!used[i] && lower_w(u8path(found[i]).wstring()) == lw) {
                    used[i] = true;
                    out.push_back({found[i], !off});
                    break;
                }
        }
    }
    std::vector<size_t> rest;
    for (size_t i = 0; i < found.size(); i++) if (!used[i]) rest.push_back(i);
    std::sort(rest.begin(), rest.end(), [&](size_t x, size_t y) {
        return lower_w(u8path(found[x]).wstring()) < lower_w(u8path(found[y]).wstring());
    });
    for (size_t i : rest) out.push_back({found[i], true});
    // 08.11.2026 (review item 24): the merged rooms go over every package (the studio writes it last too)
    std::stable_partition(out.begin(), out.end(), [](const std::pair<std::string, bool>& p) { return !is_merged_pack(p.first); });
    return out;
}

int PackSet::find(const std::string& dir) const {
    for (size_t i = 0; i < packs.size(); i++)
        if (lower_w(u8path(packs[i].dir).wstring()) == lower_w(u8path(dir).wstring())) return (int)i;
    return -1;
}

bool PackSet::scan(const fs::path& mods_dir) {
    mods = mods_dir;
    packs.clear();
    own_files = 0;
    std::error_code ec;
    if (!fs::is_directory(mods, ec)) return false;
    // load_order.txt: listed first ("-" - off), the rest on, by name (as the game); 02.11.2026 (b2 fixes): pack_order, the one
    // rule of this manager and the mods views
    for (auto& po : pack_order(mods)) {
        const std::string& d = po.first;
        ModPack p;
        p.dir = d;
        p.name = d;
        p.on = po.second;
        p.merged = is_merged_pack(d);
        Bytes b;
        if (read_file(mods / u8path(d) / "mod.json", b)) {
            try {
                const json j = json::parse(b.begin(), b.end());
                p.name = j.value("name", d);
                p.author = j.value("author", "");
                p.version = j.value("version", "");
                p.description = j.value("description", "");
            } catch (...) {
            }
        }
        packs.push_back(p);
    }
    // files and conflicts (the packages that are on, in order; the own files of mods first)
    std::set<std::wstring> pl;
    for (auto& p : packs) pl.insert(lower_w(u8path(p.dir).wstring()));
    std::vector<std::string> own;
    files_of(mods, true, pl, own);
    own_files = (int)own.size();
    std::map<std::wstring, std::vector<int>> who;   // file -> layers that have it (-1 - mods itself)
    for (auto& r : own) if (!merged_file(r)) who[lower_w(u8path(r).wstring())].push_back(-1);
    std::map<std::wstring, std::string> shown;
    for (size_t i = 0; i < packs.size(); i++) {
        std::vector<std::string> fl;
        files_of(mods / u8path(packs[i].dir), false, pl, fl);
        packs[i].files = (int)fl.size();
        if (!packs[i].on || packs[i].merged) continue;   // 08.11.2026: the merged rooms are told apart (the window)
        for (auto& r : fl) {
            if (merged_file(r)) continue;
            const std::wstring k = lower_w(u8path(r).wstring());
            who[k].push_back((int)i);
            shown[k] = r;
        }
    }
    for (auto& kv : who) {
        if (kv.second.size() < 2) continue;
        const std::string& r = shown.count(kv.first) ? shown[kv.first] : path_u8(fs::path(kv.first));
        const int last = kv.second.back();
        for (size_t k = 0; k + 1 < kv.second.size(); k++) {
            const int l = kv.second[k];
            if (l >= 0) packs[(size_t)l].loses.push_back(r + "  <  " + packs[(size_t)last].name);
        }
        if (last >= 0) {
            const int prev = kv.second[kv.second.size() - 2];
            packs[(size_t)last].wins.push_back(r + "  >  " + (prev < 0 ? std::string("mods") : packs[(size_t)prev].name));
        }
    }
    return true;
}

bool PackSet::save_order(std::string& err) const {
    std::string t = "# Dino Crisis ME: mod packages in load order (the studio writes it). A later one wins. \"-\" in front: off.\n";
    for (auto& p : packs) t += (p.on ? "" : "-") + p.dir + "\n";
    if (!write_text(mods / "load_order.txt", t)) { err = "cannot write " + path_u8(mods / "load_order.txt"); return false; }
    return true;
}

std::string pack_dir_name(const fs::path& mods, const std::string& name) {
    std::wstring w = u8path(name).wstring(), o;
    for (wchar_t c : w) o += (c < 32 || wcschr(L"<>:\"/\\|?*", c)) ? L'_' : c;
    while (!o.empty() && (o.back() == L' ' || o.back() == L'.')) o.pop_back();
    while (!o.empty() && o[0] == L' ') o.erase(0, 1);
    if (o.empty()) o = L"My mod";
    static const wchar_t* reserved[] = {L"textures", L"screens", L"rooms", L"doors", L"characters", L"items", L"weapons", L"movie",
                                        L"videos", L"sound", L"sounds", L"other", L"collision", L"source", L"con", L"prn", L"aux",
                                        L"nul", L"com1", L"lpt1"};
    for (const wchar_t* r : reserved) if (!_wcsicmp(o.c_str(), r)) { o += L" mod"; break; }
    std::error_code ec;
    std::wstring t = o;
    for (int k = 2; fs::exists(mods / t, ec); k++) t = o + L" " + std::to_wstring(k);
    return path_u8(fs::path(t));
}

bool pack_save_info(const fs::path& mods, const ModPack& p, std::string& err) {
    json j = {{"name", p.name}, {"author", p.author}, {"version", p.version}, {"description", p.description},
              {"game", "Dino Crisis ME"}};
    if (!write_text(mods / u8path(p.dir) / "mod.json", j.dump(2) + "\n")) {
        err = "cannot write " + path_u8(mods / u8path(p.dir) / "mod.json");
        return false;
    }
    return true;
}

bool pack_create(const fs::path& mods, const std::string& name, std::string& dir_out, std::string& err) {
    std::error_code ec;
    fs::create_directories(mods, ec);
    ModPack p;
    p.dir = pack_dir_name(mods, name);
    p.name = name.empty() ? p.dir : name;
    p.version = "1.0";
    fs::create_directories(mods / u8path(p.dir), ec);
    if (ec) { err = "cannot make " + path_u8(mods / u8path(p.dir)); return false; }
    if (!pack_save_info(mods, p, err)) return false;
    dir_out = p.dir;
    return true;
}

// 07.12.2026 (S108) - see packs.h. The order as load_order.txt and the folders give it (pack_order), no files counted
static PackSet order_only(const fs::path& mods) {
    PackSet s;
    s.mods = mods;
    for (auto& po : pack_order(mods)) {
        ModPack m;
        m.dir = po.first;
        m.on = po.second;
        m.merged = is_merged_pack(po.first);
        s.packs.push_back(m);
    }
    return s;
}

const char* const kTexPacks = DCME_TEXPACKS_DIR;           // 08.12.2026 (S111): "Third-Party Texture Packs"
const char* const kTexPacksOld = DCME_TEXPACKS_OLD_DIR;    // "Texture Packs" till S110

namespace {

// a line of load_order.txt as pack_order reads it: its name ("-" in front taken off: off), empty for a comment or a blank
std::string order_line_name(std::string l, bool& off) {
    off = false;
    while (!l.empty() && (l.back() == '\n' || l.back() == '\r' || l.back() == ' ' || l.back() == '\t')) l.pop_back();
    size_t s = 0;
    while (s < l.size() && (l[s] == ' ' || l[s] == '\t' || (unsigned char)l[s] == 0xEF || (unsigned char)l[s] == 0xBB ||
                            (unsigned char)l[s] == 0xBF)) s++;
    l = l.substr(s);
    if (l.empty() || l[0] == '#') return std::string();
    off = l[0] == '-';
    return off ? l.substr(1) : l;
}

// load_order.txt: the line of kTexPacksOld gets kTexPacks in its place - what is before the name (blanks, a BOM, "-") and after
// it (blanks, the line's end) kept, every other line as it was. Nothing done when kTexPacks is listed already or the old one is not
void order_rename(const fs::path& mods) {
    Bytes b;
    if (!read_file(mods / "load_order.txt", b)) return;
    const std::string t(b.begin(), b.end());
    std::vector<std::string> ls;   // the lines, each with its '\n' (the last one may have none)
    for (size_t a = 0; a < t.size();) {
        size_t e = t.find('\n', a);
        e = e == std::string::npos ? t.size() : e + 1;
        ls.push_back(t.substr(a, e - a));
        a = e;
    }
    int at = -1;
    for (size_t i = 0; i < ls.size(); i++) {
        bool off = false;
        const std::string n = order_line_name(ls[i], off);
        if (!_stricmp(n.c_str(), kTexPacks)) return;
        if (at < 0 && !_stricmp(n.c_str(), kTexPacksOld)) at = (int)i;
    }
    if (at < 0) return;
    std::string& l = ls[(size_t)at];
    size_t s = 0;
    while (s < l.size() && (l[s] == ' ' || l[s] == '\t' || (unsigned char)l[s] == 0xEF || (unsigned char)l[s] == 0xBB ||
                            (unsigned char)l[s] == 0xBF)) s++;
    if (s < l.size() && l[s] == '-') s++;
    l = l.substr(0, s) + kTexPacks + l.substr(s + strlen(kTexPacksOld));
    std::string out;
    for (auto& x : ls) out += x;
    write_text(mods / "load_order.txt", out);
}

// the package's mod.json: the name kTexPacksOld (as tex_packs_ready wrote it) -> kTexPacks; a name of the player's own stays
void info_rename(const fs::path& dir) {
    Bytes b;
    if (!read_file(dir / "mod.json", b)) return;
    try {
        json j = json::parse(b.begin(), b.end());
        if (!j.is_object() || !j.contains("name") || !j["name"].is_string()) return;
        if (_stricmp(j["name"].get<std::string>().c_str(), kTexPacksOld)) return;
        j["name"] = kTexPacks;
        write_text(dir / "mod.json", j.dump(2) + "\n");
    } catch (...) {
    }
}

// no file in the folder at any depth (folders in it, empty, are nothing; a link in it is something): FindFirstFileW, as the
// keys of skip.txt. What cannot be read counts as a file
bool no_file_in(const std::wstring& dir, int depth = 0) {
    if (depth > 32) return false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
    bool none = true;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        none = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
               no_file_in(dir + L"\\" + fd.cFileName, depth + 1);
    } while (none && FindNextFileW(h, &fd));
    FindClose(h);
    return none;
}

// a folder with no file in it away, its empty folders first (RemoveDirectoryW takes only an empty one: a file come in meanwhile
// stays, and so does its folder - false)
bool remove_empty(const std::wstring& dir, int depth = 0) {
    if (depth > 32) return false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
                remove_empty(dir + L"\\" + fd.cFileName, depth + 1);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return RemoveDirectoryW(dir.c_str()) != 0;
}

}  // namespace

int tex_packs_move_old(const fs::path& mods, std::string& msg) {
    msg.clear();
    std::error_code ec;
    const fs::path from = mods / kTexPacksOld, to = mods / kTexPacks;
    const bool old_there = fs::is_directory(from, ec);
    bool new_there = fs::exists(to, ec);
    const std::string cannot = strfmt("mods\\%s could not be renamed to %s (open in another program?) - nothing imported, tried "
                                      "again next time", kTexPacksOld, kTexPacks);
    // 08.12.2026 (S111, the game's session: "if the new folder is empty (no file inside), take it as missing - the empty one away
    // and the old one moved"): a new folder made by hand over the old one (by the README, in Explorer) leaves no two packages
    bool emptied = false;
    if (old_there && new_there && fs::is_directory(to, ec) && no_file_in(to.wstring())) {
        if (!remove_empty(to.wstring())) {
            msg = cannot;
            return -1;
        }
        new_there = false;
        emptied = true;
    }
    if (old_there && new_there) {
        msg = strfmt("mods\\%s is left as it is - the packs are in mods\\%s (nothing merged)", kTexPacksOld, kTexPacks);
        return 2;
    }
    if (old_there) {
        bool moved = MoveFileExW(from.wstring().c_str(), to.wstring().c_str(), 0) != 0;
        // the empty one just taken away may keep its name a moment (a program looking into it, Explorer): a second at most
        for (int i = 0; !moved && emptied && i < 20; i++) {
            Sleep(50);
            moved = MoveFileExW(from.wstring().c_str(), to.wstring().c_str(), 0) != 0;
        }
        if (!moved) {
            msg = cannot;
            return -1;
        }
        order_rename(mods);
        info_rename(to);
        msg = strfmt("mods\\%s is now mods\\%s", kTexPacksOld, kTexPacks);
        return 1;
    }
    if (new_there) {   // moved before: its line and its name put right if a program stopped between
        order_rename(mods);
        info_rename(to);
    }
    return 0;
}

static int tex_packs_at(const PackSet& s) {
    for (size_t i = 0; i < s.packs.size(); i++)
        if (!_stricmp(s.packs[i].dir.c_str(), kTexPacks)) return (int)i;
    return -1;
}

bool tex_packs_ready(const fs::path& mods, int& was, std::string& err) {
    was = 0;
    std::error_code ec;
    const fs::path p = mods / kTexPacks;
    if (!fs::is_regular_file(p / "mod.json", ec)) {
        fs::create_directories(p, ec);
        if (ec) { err = "cannot make " + path_u8(p); return false; }
        ModPack m;
        m.dir = m.name = kTexPacks;
        m.version = "1.0";
        m.description = "HD texture packs dropped on DC ME Studio";
        if (!pack_save_info(mods, m, err)) return false;
        was = 2;
    }
    PackSet s = order_only(mods);
    const int at = tex_packs_at(s);
    if (at < 0) { err = "not a package: " + path_u8(p); return false; }
    if (s.packs[(size_t)at].on && was != 2) return true;   // on as it is: the order is not written
    if (was != 2) was = 1;
    s.packs[(size_t)at].on = true;
    if (was == 2) std::rotate(s.packs.begin(), s.packs.begin() + at, s.packs.begin() + at + 1);
    return s.save_order(err);
}

void tex_packs_undo(const fs::path& mods, int was, bool cancelled) {
    std::error_code ec;
    std::string err;
    if (was == 2) {
        const fs::path p = mods / kTexPacks;
        bool other = false;   // something besides its mod.json: a folder of that name was there
        for (auto it = fs::recursive_directory_iterator(p, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
            std::error_code e2;
            if (it->is_directory(e2)) continue;
            if (it.depth() == 0 && !_wcsicmp(it->path().filename().c_str(), L"mod.json")) continue;
            other = true;
            break;
        }
        if (ec) return;
        if (other && cancelled) return;   // the pictures written before Cancel stay a package
        if (other) fs::remove(p / "mod.json", ec);
        else fs::remove_all(p, ec);
        if (!ec) order_only(mods).save_order(err);
    } else if (was == 1) {
        PackSet s = order_only(mods);
        const int at = tex_packs_at(s);
        if (at < 0 || !s.packs[(size_t)at].on) return;
        s.packs[(size_t)at].on = false;
        s.save_order(err);
    }
}

}  // namespace dc
