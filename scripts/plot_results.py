import sys, os
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt

def ensure_out():
    os.makedirs("results", exist_ok=True)

def fig2_throughput(df):
    g = df.groupby(["lock","threads"])["throughput_ops_per_s"].mean().reset_index()
    plt.figure()
    for lock in sorted(g["lock"].unique()):
        s = g[g["lock"]==lock].sort_values("threads")
        plt.plot(s["threads"], s["throughput_ops_per_s"], label=lock)
    plt.xlabel("Threads")
    plt.ylabel("Throughput (ops/sec)")
    plt.title("Fig. 2 — Throughput Under Phase-Changing Contention")
    plt.legend()
    plt.tight_layout()
    plt.savefig("results/fig2_throughput.png", dpi=300)
    plt.close()

def fig3_p99(df):
    g = df.groupby(["lock","threads"])["p99_wait_ns"].mean().reset_index()
    plt.figure()
    for lock in sorted(g["lock"].unique()):
        s = g[g["lock"]==lock].sort_values("threads")
        plt.plot(s["threads"], s["p99_wait_ns"]/1000.0, label=lock) # us
    plt.xlabel("Threads")
    plt.ylabel("p99 Wait Time (µs)")
    plt.title("Fig. 3 — Tail Lock Wait Time (p99)")
    plt.legend()
    plt.tight_layout()
    plt.savefig("results/fig3_p99_wait.png", dpi=300)
    plt.close()

def fig4_switches(df):
    a = df[df["lock"]=="adaptive"].groupby(["threads"])["mode_switches"].sum().reset_index()
    plt.figure()
    plt.plot(a["threads"], a["mode_switches"])
    plt.xlabel("Threads")
    plt.ylabel("Mode Switches (count, summed over phases)")
    plt.title("Fig. 4 — Adaptation Overhead (Mode Switches)")
    plt.tight_layout()
    plt.savefig("results/fig4_mode_switches.png", dpi=300)
    plt.close()

def main():
    if len(sys.argv) < 2:
        print("Usage: python3 scripts/plot_results.py results/results.csv")
        sys.exit(1)

    ensure_out()
    df = pd.read_csv(sys.argv[1])

    fig2_throughput(df)
    fig3_p99(df)
    fig4_switches(df)

    print("Saved figures in results/")

if __name__ == "__main__":
    main()
