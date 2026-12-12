// The texture pack import's threads, memory, disk and progress - workers.h (08.12.2026, S110; S112: work_in_order)
#include "workers.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <system_error>
#include <thread>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN   // the game defines it on its command line
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX              // std::min and std::max below
#define NOMINMAX
#endif
#include <windows.h>

namespace dc {

namespace {
std::atomic<int> g_threads{0};
std::atomic<int64_t> g_memory{0};
}  // namespace

void work_limits(int threads, int64_t memory) {
    g_threads = std::max(0, threads);
    g_memory = std::max<int64_t>(0, memory);
}

int work_threads() {
    if (g_threads > 0) return g_threads;
    // the processors this process may run on (start /affinity, a weak PC: fewer), no more than the machine has
    int n = 0;
    DWORD_PTR mine = 0, sys = 0;
    if (GetProcessAffinityMask(GetCurrentProcess(), &mine, &sys))
        for (; mine; mine &= mine - 1) n++;
    const int hw = (int)std::thread::hardware_concurrency();
    if (n <= 0) n = hw;
    else if (hw > 0) n = std::min(n, hw);
    return std::max(1, n);
}

int64_t work_memory() {
    if (g_memory > 0) return g_memory;
    MEMORYSTATUSEX m;
    m.dwLength = sizeof m;
    int64_t avail = 0;
    if (GlobalMemoryStatusEx(&m)) avail = (int64_t)std::min(m.ullAvailPhys, m.ullAvailVirtual);   // virtual: a 32-bit build
    return std::max<int64_t>(avail / 2, (int64_t)256 << 20);
}

void work_thread_low() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }

void work_in_order(int n, int ahead, const std::function<void(int)>& work, const std::function<bool(int)>& done) {
    const int nt = std::min(work_threads(), n);
    if (ahead <= 0) ahead = 2 * nt;
    ahead = std::max(ahead, nt);
    std::mutex mu;
    std::condition_variable ready_cv, room_cv;
    std::vector<char> ready((size_t)std::max(n, 0), 0);
    std::vector<std::exception_ptr> err((size_t)std::max(n, 0));
    int next = 0, taken = 0;   // the next piece to work on; the pieces taken back
    bool stop = false;
    std::vector<std::thread> th;
    struct Join {   // on the way out (the end, done's false, an exception): the threads stop and are joined
        std::mutex& mu;
        std::condition_variable& cv;
        bool& stop;
        std::vector<std::thread>& th;
        ~Join() {
            {
                std::lock_guard<std::mutex> lk(mu);
                stop = true;
            }
            cv.notify_all();
            for (auto& t : th) t.join();
        }
    } join{mu, room_cv, stop, th};
    if (nt > 1) {
        th.reserve((size_t)nt);
        for (int t = 0; t < nt; t++) {
            try {
                th.emplace_back([&] {
                    work_thread_low();
                    for (;;) {
                        int i;
                        {
                            std::unique_lock<std::mutex> lk(mu);
                            room_cv.wait(lk, [&] { return stop || next >= n || next < taken + ahead; });
                            if (stop || next >= n) return;
                            i = next++;
                        }
                        std::exception_ptr e;
                        try {
                            work(i);
                        } catch (...) {
                            e = std::current_exception();
                        }
                        {
                            std::lock_guard<std::mutex> lk(mu);
                            err[(size_t)i] = e;
                            ready[(size_t)i] = 1;
                        }
                        ready_cv.notify_all();
                    }
                });
            } catch (const std::system_error&) {   // no more threads: those made do it all
                break;
            }
        }
    }
    if (th.empty()) {
        for (int i = 0; i < n; i++) {
            work(i);
            if (!done(i)) return;
        }
        return;
    }
    for (int i = 0; i < n; i++) {
        {
            std::unique_lock<std::mutex> lk(mu);
            ready_cv.wait(lk, [&] { return ready[(size_t)i] != 0; });
        }
        if (err[(size_t)i]) std::rethrow_exception(err[(size_t)i]);
        const bool go = done(i);
        {
            std::lock_guard<std::mutex> lk(mu);
            taken = i + 1;
        }
        room_cv.notify_all();
        if (!go) return;
    }
}

void MemGate::take(int64_t n) {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [&] { return used_ == 0 || used_ + n <= cap_; });
    used_ += n;
}

void MemGate::give(int64_t n) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        used_ -= n;
    }
    cv_.notify_all();
}

void IoGate::enter() {
    std::unique_lock<std::mutex> lk(mu_);
    cv_.wait(lk, [&] { return free_ > 0; });
    free_--;
}

void IoGate::leave() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        free_++;
    }
    cv_.notify_one();
}

bool Progress::due(int stage, int done, int total) {
    if (stage == stage_ && done < done_) return false;   // a thread that finished before the last one shown
    const auto now = std::chrono::steady_clock::now();
    if (stage != stage_ || (total > 0 && done >= total) || now - last_ >= std::chrono::milliseconds(30)) {
        stage_ = stage;
        done_ = done;
        return true;
    }
    return false;
}

void Progress::at(int stage, int done, int total, const std::string& name) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!fn_ || !due(stage, done, total)) return;
    fn_(stage, done, total, name);
    last_ = std::chrono::steady_clock::now();   // 08.12.2026 (S111): the next one 30 ms after this one returned
}

void Progress::at(int stage, int done, int total, const fs::path& pic) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!fn_ || !due(stage, done, total)) return;
    std::string name = path_u8(pic.lexically_relative(base));
    if (name.empty() || name.rfind("..", 0) == 0) name = path_u8(pic.filename());
    fn_(stage, done, total, name);
    last_ = std::chrono::steady_clock::now();   // 08.12.2026 (S111): the next one 30 ms after this one returned
}

}  // namespace dc
