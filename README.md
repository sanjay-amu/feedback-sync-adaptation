# Feedback-Driven Runtime Adaptation for Synchronization Primitives (Artifact)

This repo provides a reproducible benchmark + adaptive synchronization prototype.

## Build (macOS / M1)
```bash
mkdir -p build
clang++ -std=c++20 -O3 -pthread -Isrc src/main.cpp -o build/bench
