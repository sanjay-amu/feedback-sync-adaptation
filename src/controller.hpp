#pragma once
#include <algorithm>
#include <array>
#include <cstdint>

enum class Mode : uint8_t { SPIN = 0, HYBRID = 1, BLOCK = 2 };

struct Telemetry {
    double avg_wait_us;   // average wait in microseconds (window)
    double try_fail_ratio;// try_lock failures ratio (window)
};

struct ControllerConfig {
    // These defaults are intentionally “adaptive-friendly”
    double alpha = 0.35;        // EWMA smoothing
    double tau_low = 0.12;
    double tau_high = 0.30;

    uint64_t cooldown_acq = 20000;  // cooldown in LOCK ACQUISITIONS
    uint64_t window_acq   = 200000; // budget window in LOCK ACQUISITIONS
    double budget = 30.0;           // max switches per window
};

struct FeedbackController {
    ControllerConfig cfg{};
    double smoothed = 0.0;

    uint64_t last_switch_acq = 0;

    // rolling window budget via ring buffer over time slots
    std::array<uint32_t, 256> ring{};
    size_t ring_i = 0;
    double ring_sum = 0.0;

    double threat(const Telemetry& x) const {
        // Simplified and robust: wait dominates, try-fail assists
        // Map 0..5us => 0..1 (cap at 1)
        double wait_norm = std::min(1.0, x.avg_wait_us / 5.0);
        double t = 0.75 * wait_norm + 0.25 * std::clamp(x.try_fail_ratio, 0.0, 1.0);
        return std::clamp(t, 0.0, 1.0);
    }

    void rotate_budget_slots(uint64_t acq_now) {
        uint64_t slot = cfg.window_acq / ring.size();
        if (slot == 0) slot = 1;

        // advance as many slots as needed
        static uint64_t last_slot_id = 0;
        uint64_t slot_id = acq_now / slot;
        while (last_slot_id < slot_id) {
            last_slot_id++;
            ring_sum -= ring[ring_i];
            ring[ring_i] = 0;
            ring_i = (ring_i + 1) % ring.size();
        }
    }

    bool budget_allows(uint64_t acq_now) {
        rotate_budget_slots(acq_now);
        return (ring_sum + 1.0) <= cfg.budget;
    }

    void budget_charge(uint64_t acq_now) {
        rotate_budget_slots(acq_now);
        ring[ring_i] += 1;
        ring_sum += 1.0;
    }

    Mode decide(Mode current, const Telemetry& x, uint64_t acq_now) {
        double theta = threat(x);
        smoothed = cfg.alpha * theta + (1.0 - cfg.alpha) * smoothed;

        Mode desired;
        if (smoothed < cfg.tau_low) desired = Mode::SPIN;
        else if (smoothed < cfg.tau_high) desired = Mode::HYBRID;
        else desired = Mode::BLOCK;

        // Cooldown (in acquisitions)
        if (acq_now - last_switch_acq < cfg.cooldown_acq) {
            desired = current;
        }

        if (desired != current) {
            if (!budget_allows(acq_now)) return current;
            budget_charge(acq_now);
            last_switch_acq = acq_now;
        }

        return desired;
    }
};
