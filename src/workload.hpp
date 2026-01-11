#pragma once
#include <vector>

struct Phase {
    int ms;
    double lock_fraction;   // probability an op enters the critical section
    int critical_iters;     // work while holding the lock
    int outside_iters;      // work outside lock
};

inline std::vector<Phase> default_phases() {
    // Low -> High -> Low
    return {
        {1500, 0.15, 50, 200},
        {1500, 0.90, 200, 50},
        {1500, 0.15, 50, 200},
    };
}
