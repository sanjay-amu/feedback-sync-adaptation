#include <atomic>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "locks.hpp"
#include "stats.hpp"
#include "workload.hpp"

using Clock = std::chrono::steady_clock;

static inline void burn(int iters) {
    volatile uint64_t x = 0;
    for (int i = 0; i < iters; i++) x = x * 1315423911u + (uint64_t)i;
}

struct Row {
    std::string lock;
    int threads;
    int phase_idx;
    double lock_fraction;
    int phase_ms;
    double throughput_ops_s;
    uint64_t p99_wait_ns;
    uint64_t mode_switches;
};

template <typename LockT>
Row run_phase(const std::string& name, LockT& lock, int nthreads, int phase_idx, const Phase& ph, uint64_t seed, uint64_t* out_switches=nullptr) {
    std::atomic<bool> start{false};
    std::atomic<bool> stop{false};
    std::atomic<uint64_t> ops{0};

    LatencySampler sampler(150000, seed + (uint64_t)phase_idx * 17);

    auto worker = [&](int tid) {
        std::mt19937_64 rng(seed + (uint64_t)tid * 1337);
        std::uniform_real_distribution<double> uni(0.0, 1.0);

        while (!start.load(std::memory_order_acquire)) {}

        while (!stop.load(std::memory_order_relaxed)) {
            if (uni(rng) < ph.lock_fraction) {
                auto t0 = Clock::now();
                lock.lock();
                auto t1 = Clock::now();
                sampler.add((uint64_t)std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count());

                burn(ph.critical_iters);
                lock.unlock();
            } else {
                burn(ph.outside_iters);
            }
            ops.fetch_add(1, std::memory_order_relaxed);
        }
    };

    std::vector<std::thread> threads;
    threads.reserve(nthreads);
    for (int i = 0; i < nthreads; i++) threads.emplace_back(worker, i);

    auto t_start = Clock::now();
    start.store(true, std::memory_order_release);

    std::this_thread::sleep_for(std::chrono::milliseconds(ph.ms));
    stop.store(true, std::memory_order_release);

    for (auto& th : threads) th.join();
    auto t_end = Clock::now();

    double secs = std::chrono::duration<double>(t_end - t_start).count();
    double thr = (double)ops.load(std::memory_order_relaxed) / secs;
    uint64_t p99 = LatencySampler::percentile(sampler.sample, 0.99);

    uint64_t switches = 0;
    if (out_switches) switches = *out_switches;

    return {name, nthreads, phase_idx, ph.lock_fraction, ph.ms, thr, p99, switches};
}

static void write_csv(const std::string& path, const std::vector<Row>& rows) {
    std::system("mkdir -p results");
    std::ofstream out(path);
    out << "lock,threads,phase_idx,phase_lock_fraction,phase_ms,throughput_ops_per_s,p99_wait_ns,mode_switches\n";
    for (const auto& r : rows) {
        out << r.lock << "," << r.threads << "," << r.phase_idx << ","
            << r.lock_fraction << "," << r.phase_ms << ","
            << r.throughput_ops_s << "," << r.p99_wait_ns << "," << r.mode_switches << "\n";
    }
}

int main(int argc, char** argv) {
    int max_threads = 8;
    uint64_t seed = 42;
    uint64_t adapt_every = 4096;
    int debug = 0;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--max_threads") && i + 1 < argc) max_threads = std::atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc) seed = std::strtoull(argv[++i], nullptr, 10);
        else if (!strcmp(argv[i], "--adapt_every") && i + 1 < argc) adapt_every = std::strtoull(argv[++i], nullptr, 10);
        else if (!strcmp(argv[i], "--debug") && i + 1 < argc) debug = std::atoi(argv[++i]);
    }

    auto phases = default_phases();
    std::vector<Row> rows;

    for (int t = 1; t <= max_threads; t *= 2) {
        TicketLock ticket;
        std::mutex mtx;
        AdaptiveMutex adaptive(adapt_every, debug != 0);

        for (int pi = 0; pi < (int)phases.size(); pi++) {
            // ticket baseline (spin/fair)
            {
                auto r = run_phase("ticketlock", ticket, t, pi, phases[pi], seed);
                rows.push_back(r);
            }
            // std::mutex baseline
            {
                auto r = run_phase("std_mutex", mtx, t, pi, phases[pi], seed + 999);
                rows.push_back(r);
            }
            // adaptive
            {
                uint64_t before = adaptive.mode_switches.load(std::memory_order_relaxed);
                auto r = run_phase("adaptive", adaptive, t, pi, phases[pi], seed + 2026);
                uint64_t after  = adaptive.mode_switches.load(std::memory_order_relaxed);
                r.mode_switches = after - before; // per-phase switches
                rows.push_back(r);
            }
        }
    }

    write_csv("results/results.csv", rows);
    std::cout << "Wrote results/results.csv\n";
    std::cout << "Plot with: python3 scripts/plot_results.py results/results.csv\n";
    return 0;
}
