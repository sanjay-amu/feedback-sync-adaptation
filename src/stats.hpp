#pragma once
#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

struct LatencySampler {
    std::vector<uint64_t> sample;
    size_t cap;
    uint64_t seen = 0;
    std::mt19937_64 rng;

    explicit LatencySampler(size_t capacity = 200000, uint64_t seed = 42)
        : cap(capacity), rng(seed) {
        sample.reserve(cap);
    }

    void add(uint64_t ns) {
        ++seen;
        if (sample.size() < cap) { sample.push_back(ns); return; }
        std::uniform_int_distribution<uint64_t> dist(0, seen - 1);
        uint64_t j = dist(rng);
        if (j < cap) sample[(size_t)j] = ns;
    }

    static uint64_t percentile(std::vector<uint64_t> v, double p) {
        if (v.empty()) return 0;
        std::sort(v.begin(), v.end());
        double idx = p * (v.size() - 1);
        size_t i = (size_t)idx;
        size_t j = std::min(i + 1, v.size() - 1);
        double frac = idx - (double)i;
        return (uint64_t)((1.0 - frac) * (double)v[i] + frac * (double)v[j]);
    }
};
