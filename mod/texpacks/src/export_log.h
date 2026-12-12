// 07.12.2026 (S109): the log of a long job (Export, Convert all, the HD import) and the PNG writer - apart from export.h, so
// that the texture pack import (texpacks.h) builds without the exporter
#pragma once
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"

namespace dc {

struct ExportLog {
    std::mutex mu;
    std::vector<std::string> lines;
    std::atomic<int> done{0}, total{0}, errors{0};
    std::atomic<bool> cancel{false}, running{false};
    std::string current;
    void add(const std::string& s) {
        std::lock_guard<std::mutex> lk(mu);
        lines.push_back(s);
    }
};

bool write_png(const fs::path& p, int w, int h, const uint32_t* rgba);   // png.cpp
bool encode_png(int w, int h, const uint32_t* rgba, Bytes& out);         // png.cpp: the same bytes, in memory (08.12.2026)

}  // namespace dc
