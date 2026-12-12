// 07.12.2026 (S109): out of convert.cpp - convert_out.h
#include "convert_out.h"

#include <cstring>

namespace dc {

uint32_t align2k(uint32_t v) { return (v + 2047u) & ~2047u; }

// Блок с новым содержимым (plain - распакованный вид) на место записи entry. ⭐ Каждый блок занимает СТОЛЬКО ЖЕ секторов,
// сколько на диске: загрузчик игры другую раскладку не принимает (05.10.2026, титул: блок на 2 сектора короче - в RAM нули,
// экран чёрный; в прежних секторах - цел). LZSS короче - добиваем литералами (lzss_encode_min), длиннее - «не влезает».
bool rebuild_container(const Bytes& orig, const std::vector<DatEntry>& ents, int entry, const Bytes& plain, uint32_t limit,
                       Bytes& out, std::string& err, bool grow_last) {
    const bool may_grow = grow_last && entry == (int)ents.size() - 1;
    std::vector<Bytes> data(ents.size());
    for (size_t i = 0; i < ents.size(); i++) {
        if ((int)i != entry) data[i].assign(orig.begin() + ents[i].offset, orig.begin() + ents[i].offset + ents[i].size);
    }
    const uint32_t sectors = (ents[entry].size + 2047u) / 2048u;
    if (ents[entry].type == 7 || ents[entry].type == 8) {
        Bytes enc = lzss_encode(plain.data(), plain.size());
        const bool grown = enc.size() > sectors * 2048u;
        if (grown && !may_grow) {
            err = strfmt("the packed block is %u bytes, the game has room for %u (%u sectors)", (unsigned)enc.size(), sectors * 2048u, sectors);
            return false;
        }
        if (!grown && (enc.size() + 2047u) / 2048u < sectors) enc = lzss_encode_min(plain.data(), plain.size(), (sectors - 1) * 2048u + 1);
        Bytes check;
        if (!lzss_decode(enc.data(), enc.size(), check) || check != plain || (!grown && (enc.size() + 2047u) / 2048u != sectors)) {
            err = "internal error: packing check failed";
            return false;
        }
        data[entry] = std::move(enc);
    } else {
        // 15.11.2026 (S64, the player's ST50B: its room block is plain - type 0, the file's last block; a piece put into the room
        // moved the room's script to the block's end, 102 -> 107 sectors): the last block may grow as a packed one does (Dino
        // Crisis ME reads the file from mods; the caller checks the room's RAM); shorter, or not the last one - as before
        const uint32_t need = (uint32_t)((plain.size() + 2047u) / 2048u);
        if (need != sectors && !(may_grow && need > sectors)) {
            err = strfmt("the block is %u bytes, it must stay within %u sectors", (unsigned)plain.size(), sectors);
            return false;
        }
        data[entry] = plain;
    }
    uint32_t t = 0x800;
    for (auto& d : data) t = align2k(t + (uint32_t)d.size());
    if (t > limit && !may_grow) {
        err = strfmt("the file would be %u bytes, the game has room for %u", t, limit);
        return false;
    }
    out.assign(orig.begin(), orig.begin() + std::min<size_t>(0x800, orig.size()));
    out.resize(0x800, 0);
    for (size_t i = 0; i < ents.size(); i++) put32(&out[i * 16 + 4], (uint32_t)data[i].size());
    for (auto& d : data) {
        out.insert(out.end(), d.begin(), d.end());
        out.resize(align2k((uint32_t)out.size()), 0);
    }
    return true;
}

bool load_json(const fs::path& p, json& j, std::string& err) {
    Bytes b;
    if (!read_file(p, b)) { err = "cannot read"; return false; }
    try {
        j = json::parse(b.begin(), b.end());
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
    return true;
}

// путь от папки base через «/» (так его пишут списки index.txt)
std::string rel_to(const fs::path& p, const fs::path& base) {
    std::error_code ec;
    std::string r = path_u8(fs::relative(p, base, ec));
    if (ec || r.empty()) r = path_u8(p);
    for (auto& ch : r) if (ch == '\\') ch = '/';
    return r;
}

// ---------------------------------------------------------------- свой прежний вывод
// Метка собранного файла - mods\<папка>\.dcme\<ИМЯ>.json (sha1 вывода): родной файл игрока в mods (без метки или с чужим
// sha1) - основа сборки, наш прежний - пересобирается с диска. Прежнее место метки (до 06.10) - <папка правок>\.dcme_built.json.
fs::path built_marker(const fs::path& out) { return out.parent_path() / ".dcme" / u8path(path_u8(out.filename()) + ".json"); }

bool marker_ours(const fs::path& out, const fs::path& old_marker) {
    if (!fs::exists(out)) return false;
    Bytes cur;
    read_file(out, cur);
    const std::string h = sha1_hex(cur.data(), cur.size());
    json mk;
    std::string e;
    const fs::path m = built_marker(out);
    if (fs::exists(m) && load_json(m, mk, e) && mk.value("output_sha1", "") == h) return true;
    return !old_marker.empty() && fs::exists(old_marker) && load_json(old_marker, mk, e) && mk.value("output_sha1", "") == h;
}

void write_marker(const fs::path& out, const json& mk, const fs::path& old_marker) {
    std::error_code ec;
    const fs::path m = built_marker(out);
    fs::create_directories(m.parent_path(), ec);
    write_text(m, mk.dump(1));
    if (!old_marker.empty()) fs::remove(old_marker, ec);
}

// 02.11.2026: родной файл игрока, поверх которого лёг наш вывод, - копией в mods\<папка>\.dcme\<ИМЯ>.base: основа следующих
// сборок (иначе со второй сборки основой стал бы диск и правки игрока пропали), вернётся на место, когда правок не останется
fs::path player_base(const fs::path& out) { return out.parent_path() / ".dcme" / u8path(path_u8(out.filename()) + ".base"); }

void drop_output(const fs::path& out, const fs::path& old_marker) {
    std::error_code ec;
    const fs::path pb = player_base(out);
    if (fs::exists(pb, ec)) {   // под выводом лежал родной файл игрока - вернуть его
        fs::rename(pb, out, ec);
        if (ec) return;   // не вышло - вывод, метка и копия как были, следующая сборка попробует снова
    } else {
        fs::remove(out, ec);
    }
    fs::remove(built_marker(out), ec);
    if (!old_marker.empty()) fs::remove(old_marker, ec);
}

// правки ничего не меняют: наш прежний вывод убрать (под ним - родной файл игрока: вернуть), родной файл игрока не трогать
void drop_unchanged(const fs::path& out, const fs::path& old_marker, bool base_mods) {
    if (fs::exists(out) && (!base_mods || fs::exists(player_base(out)))) drop_output(out, old_marker);
}

// перед записью вывода: родной файл игрока на его месте - в копию (наш прежний вывод не копируется)
bool keep_player_file(const DiscFile& f, const fs::path& out, const fs::path& old_marker, ConvertReport& rep) {
    if (!fs::exists(out) || marker_ours(out, old_marker)) return true;
    std::error_code ec;
    const fs::path pb = player_base(out);
    fs::create_directories(pb.parent_path(), ec);
    fs::copy_file(out, pb, fs::copy_options::overwrite_existing, ec);
    if (!ec) return true;
    rep.errors++;
    rep.lines.push_back(f.name + ": cannot keep a copy of the file in mods, so it is not built over: " + path_u8(pb));
    return false;
}

// основа сборки: свой родной файл игрока в mods (если он не наш прежний вывод; наш лёг поверх родного - копия родного),
// иначе файл с диска
bool load_base(Disc& d, const DiscFile& f, const fs::path& out, const fs::path& old_marker, Bytes& orig, bool& base_mods,
               ConvertReport& rep) {
    orig.clear();
    base_mods = false;
    std::error_code ec;
    const fs::path pb = player_base(out);
    if (fs::exists(out) && !marker_ours(out, old_marker)) {
        read_file(out, orig);
        base_mods = true;
        fs::remove(pb, ec);   // копия прежнего родного файла: игрок положил новый
    } else if (fs::exists(pb)) {
        if (!fs::exists(out)) {
            fs::remove(pb, ec);   // вывод игрок убрал сам - копия больше не основа
        } else if (!read_file(pb, orig)) {
            rep.errors++;
            rep.lines.push_back(f.name + ": cannot read the kept copy of the file in mods: " + path_u8(pb));
            return false;
        } else {
            base_mods = true;
        }
    }
    if (orig.empty() && !d.read_file(f, orig)) { rep.errors++; rep.lines.push_back(f.name + ": cannot read the disc file"); return false; }
    return true;
}

}  // namespace dc
