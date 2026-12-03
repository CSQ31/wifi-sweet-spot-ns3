#!/usr/bin/env python3
"""Mean over several seeds of the Fig. 2 runs (outputs of sh/exp1.sh with SEEDS).

Every seed gives the users a different random trajectory. For each run this
computes, over the first 120 s as plot_fig2.py does, the mean TCP throughput
and the mean UDP (VoIP) delay; then for each setting the mean over the seeds
with its 95% confidence interval, next to the values given in the paper's text
for Fig. 2 (one trajectory, seed 2).

Reads out/wifi-sweet-spot/exp1/fig2{a,b,c}_seed-<S>_KPIs.txt under the ns-3 root.
Run from the ns-3 root:
  uv run --project scratch/lab python scratch/wifi-sweet-spot/summarize_fig2.py
"""
import math
import re
from pathlib import Path

import pandas as pd

DATA_DIR = Path(__file__).resolve().parents[2] / "out" / "wifi-sweet-spot" / "exp1"
X_MAX_S = 120  # as plot_fig2.py: the paper shows the first 120 s
SETTINGS = {  # name: (label, paper TCP throughput [Mbps], paper UDP delay [ms])
    "fig2a": ("(a) no aggregation", 16.6, 4.7),
    "fig2b": ("(b) always aggregating", 34.5, 10.0),
    "fig2c": ("(c) Method #1", 31.3, 6.2),
}
# two-sided 95% quantiles of Student's t, by degrees of freedom
T95 = [12.706, 4.303, 3.182, 2.776, 2.571, 2.447, 2.365, 2.306, 2.262, 2.228,
       2.201, 2.179, 2.160, 2.145, 2.131, 2.120, 2.110, 2.101, 2.093, 2.086,
       2.080, 2.074, 2.069, 2.064, 2.060, 2.056, 2.052, 2.048, 2.045, 2.042]


def run_means(path):
    df = pd.read_csv(path, sep="\t")
    df.columns = ["t", "flow", "app", "port", "delay", "jitter", "rx", "lost", "thr"]
    df["delay"] = pd.to_numeric(df["delay"], errors="coerce")  # 'nan' when no packets
    df["thr"] = pd.to_numeric(df["thr"], errors="coerce")
    df = df[df["t"] <= X_MAX_S]
    tcp = df[df["app"] == "TCP_download"].groupby("t")["thr"].sum() / 1e6
    voip = df[df["app"] == "VoIP_upload"]
    return tcp.mean(), voip["delay"].mean() * 1e3


def mean_ci(values):
    n = len(values)
    mean = sum(values) / n
    if n < 2:
        return mean, float("nan")
    std = math.sqrt(sum((v - mean) ** 2 for v in values) / (n - 1))
    t = T95[n - 2] if n - 1 <= len(T95) else 1.96
    return mean, t * std / math.sqrt(n)


def main():
    runs = {}  # name -> {seed: (tcp, delay)}
    for name in SETTINGS:
        for path in DATA_DIR.glob(f"{name}_seed-*_KPIs.txt"):
            seed = int(re.search(r"_seed-(\d+)_KPIs", path.name).group(1))
            runs.setdefault(name, {})[seed] = run_means(path)
    if not runs:
        raise SystemExit(f"no fig2*_seed-*_KPIs.txt in {DATA_DIR}: run sh/exp1.sh first")

    seeds = sorted({s for r in runs.values() for s in r})
    print(f"Per seed, first {X_MAX_S} s: mean TCP throughput [Mbps] / mean UDP delay [ms]")
    print("seed  " + "".join(f"{name:>16}" for name in SETTINGS))
    for seed in seeds:
        cells = []
        for name in SETTINGS:
            v = runs.get(name, {}).get(seed)
            cells.append(f"{v[0]:7.1f} / {v[1]:5.2f}" if v else f"{'-':>16}")
        print(f"{seed:4d}  " + "".join(f"{c:>16}" for c in cells))

    print(f"\nMean over the seeds (95% confidence interval) and the paper (seed 2)")
    print(f"{'':24}{'n':>3}  {'TCP [Mbps]':>15}  {'paper':>6}  {'UDP delay [ms]':>15}  {'paper':>6}")
    for name, (label, paper_tcp, paper_delay) in SETTINGS.items():
        values = list(runs.get(name, {}).values())
        if not values:
            continue
        tcp, tcp_ci = mean_ci([v[0] for v in values])
        delay, delay_ci = mean_ci([v[1] for v in values])
        print(f"{label:24}{len(values):3d}  {tcp:6.1f} +- {tcp_ci:5.1f}  {paper_tcp:6.1f}"
              f"  {delay:6.2f} +- {delay_ci:5.2f}  {paper_delay:6.1f}")


if __name__ == "__main__":
    main()
