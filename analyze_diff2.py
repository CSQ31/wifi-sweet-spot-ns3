#!/usr/bin/env python3
"""Analysis of the experiments of sh/diff2.sh (docs/reproduce_report.md section 3.3).

Method #1 removes 10 steps above the latency budget and adds 1 step below it,
so the A-MPDU size can only grow when less than 1/11 (9.1%) of the intervals
are above the budget. For each case and seed, over the first 120 s:
  TCP      mean TCP throughput [Mbps]
  delay    mean and median UDP (VoIP) delay [ms]
  >budget  share of the intervals whose UDP delay is above the budget
  1-1.25s  share of the gaps between those intervals that last 1.0-1.25 s
           (periodic spikes, e.g. every ARP refresh with --arpAliveTimeout=1)
  A-MPDU   m1 only: mean size of the AP and share of intervals at the minimum

Reads out/wifi-sweet-spot/diff2/<e1|e2>/<case>_seed-<S>_*.txt under the ns-3 root.
Run from the ns-3 root:
  uv run --project scratch/lab python scratch/wifi-sweet-spot/analyze_diff2.py e1
"""
import re
import sys
from pathlib import Path

import numpy as np
import pandas as pd

OUT_ROOT = Path(__file__).resolve().parents[2] / "out" / "wifi-sweet-spot" / "diff2"
X_MAX_S = 120
BUDGET_S = 0.004
MIN_AMPDU = 1600


def natural_key(text):
    return [int(t) if t.isdigit() else t for t in re.split(r"(\d+)", text)]


def analyze(kpi_path):
    df = pd.read_csv(kpi_path, sep="\t")
    df.columns = ["t", "flow", "app", "port", "delay", "jitter", "rx", "lost", "thr"]
    df["delay"] = pd.to_numeric(df["delay"], errors="coerce")  # 'nan' when no packets
    df["thr"] = pd.to_numeric(df["thr"], errors="coerce")
    df = df[df["t"] <= X_MAX_S]
    tcp = df[df["app"] == "TCP_download"].groupby("t")["thr"].sum() / 1e6
    delay = df[df["app"] == "VoIP_upload"].set_index("t")["delay"].dropna()
    over = delay[delay > BUDGET_S].index.to_numpy()
    gaps = np.diff(over)
    r = {
        "tcp": tcp.mean(),
        "delay": delay.mean() * 1e3,
        "median": delay.median() * 1e3,
        "over": 100 * len(over) / len(delay),
        "periodic": 100 * np.mean((gaps > 0.9) & (gaps < 1.3)) if len(gaps) else float("nan"),
        "ampdu": float("nan"),
        "at_min": float("nan"),
    }
    ampdu_path = Path(str(kpi_path).replace("_KPIs.txt", "_AMPDUvalues.txt"))
    if ampdu_path.exists():
        a = pd.read_csv(ampdu_path, sep="\t")
        a.columns = ["t", "id", "type", "ap", "ampdu"]
        a = a[(a["type"].str.strip() == "AP") & (a["t"] <= X_MAX_S)]
        r["ampdu"] = a["ampdu"].mean()
        r["at_min"] = 100 * (a["ampdu"] <= MIN_AMPDU).mean()
    return r


def row(label, r):
    ampdu = (f"{r['ampdu']:8.0f} {r['at_min']:6.0f}%" if not np.isnan(r["ampdu"])
             else f"{'-':>8} {'-':>7}")
    return (f"{label:22}{r['tcp']:7.1f}{r['delay']:8.2f}{r['median']:8.2f}"
            f"{r['over']:8.0f}%{r['periodic']:8.0f}%  {ampdu}")


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    exp_dir = OUT_ROOT / sys.argv[1]
    runs = {}  # case -> {seed: result}
    for path in exp_dir.glob("*_seed-*_KPIs.txt"):
        m = re.fullmatch(r"(.+)_seed-(\d+)_KPIs\.txt", path.name)
        runs.setdefault(m.group(1), {})[int(m.group(2))] = analyze(path)
    if not runs:
        raise SystemExit(f"no *_seed-*_KPIs.txt in {exp_dir}: run sh/diff2.sh first")

    print(f"{sys.argv[1]}: first {X_MAX_S} s, budget {BUDGET_S * 1e3:g} ms "
          f"(m1 can only grow with >budget below 9.1%)")
    print(f"{'case / seed':22}{'TCP':>7}{'delay':>8}{'median':>8}{'>budget':>9}{'1-1.25s':>9}"
          f"  {'A-MPDU':>8} {'at min':>7}")
    print(f"{'':22}{'Mbps':>7}{'ms':>8}{'ms':>8}")
    for case in sorted(runs, key=natural_key):
        for seed in sorted(runs[case]):
            print(row(f"{case} / {seed}", runs[case][seed]))
        results = list(runs[case].values())
        mean = {k: np.nanmean([r[k] for r in results]) if not all(np.isnan(r[k]) for r in results)
                else float("nan") for k in results[0]}
        print(row(f"{case} / mean", mean))
        print()


if __name__ == "__main__":
    main()
