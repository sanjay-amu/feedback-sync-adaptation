#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>
#include "controller.hpp"

struct TicketLock {
    std::atomic<uint32_t> next{0};
    std::atomic<uint32_t> owner{0};

    inline void lock() noexcept {
        uint32_t t = next.fetch_add(1, std::memory_order_acq_rel);
        while (owner.load(std::memory_order_acquire) != t) {
            std::this_thread::yield();
        }
    }
    inline void unlock() noexcept {
        owner.fetch_add(1, std::memory_order_release);
    }
};

struct SpinLockFlag {
    std::atomic_flag f = ATOMIC_FLAG_INIT;
    inline void lock() noexcept {
        while (f.test_and_set(std::memory_order_acquire)) std::this_thread::yield();
    }
    inline void unlock() noexcept { f.clear(std::memory_order_release); }
};

struct AdaptiveMutex {
    TicketLock spin_lock;
    std::mutex block_lock;

    FeedbackController ctrl;

    // time base: lock acquisitions
    std::atomic<uint64_t> acq_counter{0};

    // windowed telemetry counters (reset by maybe_adapt via exchange)
    std::atomic<uint64_t> wait_ns_sum{0};
    std::atomic<uint64_t> wait_count{0};
    std::atomic<uint64_t> try_fails{0};
    std::atomic<uint64_t> try_attempts{0};

    std::atomic<Mode> mode{Mode::SPIN};
    std::atomic<uint64_t> mode_switches{0};

    // for correctness across mode changes between lock and unlock
    static thread_local Mode tl_mode_used;

    uint64_t adapt_every = 4096;
    bool debug = false;

    AdaptiveMutex(uint64_t adaptEvery = 4096, bool dbg = false)
        : adapt_every(adaptEvery), debug(dbg) {}

    inline Telemetry consume_telemetry() {
        uint64_t s = wait_ns_sum.exchange(0, std::memory_order_relaxed);
        uint64_t c = wait_count.exchange(0, std::memory_order_relaxed);
        uint64_t f = try_fails.exchange(0, std::memory_order_relaxed);
        uint64_t a = try_attempts.exchange(0, std::memory_order_relaxed);

        double avg_wait_us = (c == 0) ? 0.0 : ((double)s / (double)c) / 1000.0;
        double fail_ratio  = (a == 0) ? 0.0 : (double)f / (double)a;
        return {avg_wait_us, fail_ratio};
    }

    inline void maybe_adapt(uint64_t acq_now) {
        Telemetry x = consume_telemetry();
        Mode cur = mode.load(std::memory_order_relaxed);
        Mode nxt = ctrl.decide(cur, x, acq_now);

        if (debug) {
            // print occasionally (not every call)
            static uint64_t dbg_i = 0;
            if ((++dbg_i % 20) == 0) {
                fprintf(stderr,
                        "[ACO] acq=%llu avg_wait_us=%.3f fail_ratio=%.3f smoothed=%.3f mode=%d -> %d switches=%llu\n",
                        (unsigned long long)acq_now, x.avg_wait_us, x.try_fail_ratio,
                        ctrl.smoothed, (int)cur, (int)nxt,
                        (unsigned long long)mode_switches.load(std::memory_order_relaxed));
            }
        }

        if (nxt != cur) {
            mode.store(nxt, std::memory_order_relaxed);
            mode_switches.fetch_add(1, std::memory_order_relaxed);
        }
    }

    inline void lock() {
        auto t0 = std::chrono::steady_clock::now();
        Mode cur = mode.load(std::memory_order_relaxed);

        if (cur == Mode::SPIN) {
            spin_lock.lock();
            tl_mode_used = Mode::SPIN;
        } else if (cur == Mode::BLOCK) {
            block_lock.lock();
            tl_mode_used = Mode::BLOCK;
        } else {
            // HYBRID = spin-then-park on std::mutex
            constexpr int SPINS = 200;
            bool got = false;
            for (int i = 0; i < SPINS; i++) {
                try_attempts.fetch_add(1, std::memory_order_relaxed);
                if (block_lock.try_lock()) { got = true; break; }
                try_fails.fetch_add(1, std::memory_order_relaxed);
                std::this_thread::yield();
            }
            if (!got) block_lock.lock();
            tl_mode_used = Mode::HYBRID;
        }

        auto t1 = std::chrono::steady_clock::now();
        uint64_t wait_ns = (uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
        wait_ns_sum.fetch_add(wait_ns, std::memory_order_relaxed);
        wait_count.fetch_add(1, std::memory_order_relaxed);

        uint64_t acq_now = acq_counter.fetch_add(1, std::memory_order_relaxed) + 1;
        if (adapt_every && (acq_now % adapt_every == 0)) {
            maybe_adapt(acq_now);
        }
    }

    inline void unlock() {
        Mode used = tl_mode_used;
        if (used == Mode::SPIN) spin_lock.unlock();
        else block_lock.unlock(); // BLOCK and HYBRID both use std::mutex
    }
};

thread_local Mode AdaptiveMutex::tl_mode_used = Mode::SPIN;
