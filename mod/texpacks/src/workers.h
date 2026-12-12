// 08.12.2026 (S110): the texture pack import on every core of the machine, and safe on a weak one (the main session's request
// from the player's word: "if on weak PCs these improvements of yours, lifting the limits and all cores, won't be harmful... then
// yes, do it"): how many threads work (the logical processors this process may run on - fewer on a weak PC, never more than the
// machine has), how much memory the pictures in work hold at once (half the free physical memory: no swapping, the game runs in
// the same process), how many files are read or written at once (3: a hard disk reads one file faster than several), the
// import's own threads below normal priority (the game's go first); and the progress for a window
#pragma once
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

#include "core.h"

namespace dc {

int work_threads();       // threads for the work: the logical processors this process may run on, 1 at least
int64_t work_memory();    // bytes the pictures in work may hold at once: half the free physical memory, 256 MB at least
void work_thread_low();   // the calling thread - one of the import's own - below normal priority
// for the checks (the studio's CLI, the probes): threads and memory as on another machine; 0 - this machine's
void work_limits(int threads, int64_t memory);

// 08.12.2026 (S112, the main session's request: "the index on every core, the result in the files' order, the files byte for
// byte as now; the library the same way"): n pieces of work on the work threads (as many as work_threads(), below normal),
// taken back in their order - work(i) on any of them, done(i) on the calling thread for i = 0, 1, 2...: what one piece after
// another gives. At most ahead pieces worked and not yet taken back (their results wait in memory; 0 - twice the threads);
// done returns false - the rest left. An exception of work(i) is thrown here at its turn, the threads stopped first. One
// thread (or none could be made): work(i) and done(i) in turn on the calling thread, as before
void work_in_order(int n, int ahead, const std::function<void(int)>& work, const std::function<bool(int)>& done);

// bytes held at once: take() waits till they fit, or till nothing else is held (a picture bigger than all of it goes alone)
class MemGate {
public:
    explicit MemGate(int64_t cap) : cap_(cap) {}
    void take(int64_t n);
    void give(int64_t n);

private:
    std::mutex mu_;
    std::condition_variable cv_;
    int64_t cap_, used_ = 0;
};

// bytes of a MemGate held by one piece of work: take() only while it holds none (it waits); keep() gives back all above m; the
// rest is given back on the way out
class MemHold {
public:
    explicit MemHold(MemGate& g) : g_(g) {}
    ~MemHold() {
        if (n_) g_.give(n_);
    }
    void take(int64_t n) {
        g_.take(n);
        n_ += n;
    }
    void keep(int64_t m) {
        if (m < n_) {
            g_.give(n_ - m);
            n_ = m;
        }
    }
    MemHold(const MemHold&) = delete;
    MemHold& operator=(const MemHold&) = delete;

private:
    MemGate& g_;
    int64_t n_ = 0;
};

// files read or written at once
class IoGate {
public:
    explicit IoGate(int n) : free_(n) {}
    void enter();
    void leave();

private:
    std::mutex mu_;
    std::condition_variable cv_;
    int free_;
};
struct IoSlot {   // one file read or written
    IoGate& g;
    explicit IoSlot(IoGate& gate) : g(gate) { g.enter(); }
    ~IoSlot() { g.leave(); }
    IoSlot(const IoSlot&) = delete;
    IoSlot& operator=(const IoSlot&) = delete;
};

// the progress for a window: stage (0 - the image and the packs, 1 - placing the pack's pictures, 2 - writing the textures, 3 -
// the lists), done of total, a picture's name (relative to base: HD\ST105\p21.png). Each call under its lock - never two at once
// - from any of the import's threads; once in 30 ms at most, but a new stage and done = total always; done never goes back in a
// stage (threads finish out of turn). 08.12.2026 (S111): the 30 ms from the end of the call before - as the window sees them (a
// thread put aside between the check and the call made two calls 20 ms apart)
class Progress {
public:
    using Fn = std::function<void(int stage, int done, int total, const std::string& name)>;
    explicit Progress(Fn fn) : fn_(std::move(fn)) {}
    fs::path base;
    void at(int stage, int done, int total, const std::string& name);
    void at(int stage, int done, int total, const fs::path& pic);   // the name: pic relative to base

private:
    bool due(int stage, int done, int total);   // under mu_
    Fn fn_;
    std::mutex mu_;
    int stage_ = -1, done_ = 0;
    std::chrono::steady_clock::time_point last_{};
};

}  // namespace dc
