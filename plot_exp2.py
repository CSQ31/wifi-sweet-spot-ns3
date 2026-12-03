#!/usr/bin/env python3
"""Plot Phase 1 (Experiment B: Fig. 2 & Table 1) from exp2 *_average.txt files.

Usage (from ns-3 root or wifi-sweet-spot repo):
  uv run --project scratch/lab python scratch/wifi-sweet-spot/plot_exp2.py \
      --input-dir out/wifi-sweet-spot/exp2 \
      --output-dir out/wifi-sweet-spot/figures
"""

from __future__ import annotations

import argparse
import math
import re
from collections import defaultdict
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

# Two-sided 95% Student-t critical values by degrees of freedom (df = n - 1)
T_CRIT_95 = {
    1: 12.706,
    2: 4.303,
    3: 3.182,
    4: 2.776,
    5: 2.571,
    6: 2.447,
    7: 2.365,
    8: 2.306,
    9: 2.262,
    14: 2.145,
}

PRESET_LABELS = {
    "test411": ("No-Agg (noagg)", "#1f77b4", "o"),
    "test412": ("Always-Agg (always)", "#d62728", "s"),
    "test431": ("Paper Method #1 (m1)", "#2ca02c", "^"),
    "test521": ("Paper Method #2 (m2)", "#ff7f0e", "D"),
    "test_ours": ("Proposed (ours)", "#9467bd", "*"),
}


def ci95_halfwidth(vals: list[float]) -> float:
    n = len(vals)
    if n < 2:
        return 0.0
    sd = float(np.std(vals, ddof=1))
    t = T_CRIT_95.get(n - 1, 1.96)
    return t * sd / math.sqrt(n)


def parse_average_file(path: Path) -> dict[int, list[tuple[float, float]]]:
    """Return {N: [(voip_delay_ms, tcp_down_mbps), ...]}."""
    data: dict[int, list[tuple[float, float]]] = defaultdict(list)
    seen_seed: set[tuple[int, int]] = set()
    for line in path.read_text().splitlines():
        if not line.strip():
            continue
        parts = line.split("\t")
        surname = parts[0]
        m = re.search(r"TcpDownUsers-(\d+)_seed-(\d+)", surname)
        if not m:
            continue
        n_users = int(m.group(1))
        seed = int(m.group(2))
        if (n_users, seed) in seen_seed:
            continue
        seen_seed.add((n_users, seed))

        kv: dict[str, str] = {}
        for i in range(1, len(parts) - 1, 2):
            kv[parts[i].strip()] = parts[i + 1].strip()
        try:
            voip_ms = float(kv["Average VoIP upload latency [s]"]) * 1000.0
            tcp_mbps = float(kv["Total TCP download throughput [bps]"]) / 1e6
        except (KeyError, ValueError):
            continue
        data[n_users].append((voip_ms, tcp_mbps))
    return data


def main() -> None:
    parser = argparse.ArgumentParser(description="Plot Experiment B (Fig. 2 & Table 1)")
    parser.add_argument("--input-dir", type=Path, default=Path("out/wifi-sweet-spot/exp2"))
    parser.add_argument("--output-dir", type=Path, default=Path("out/wifi-sweet-spot/figures"))
    args = parser.parse_args()

    args.output_dir.mkdir(parents=True, exist_ok=True)
    loaded: dict[str, dict[int, list[tuple[float, float]]]] = {}
    for preset in PRESET_LABELS:
        fpath = args.input_dir / f"{preset}_average.txt"
        if fpath.exists():
            parsed = parse_average_file(fpath)
            if parsed:
                loaded[preset] = parsed

    if not loaded:
        print(f"[plot_exp2] No *_average.txt files found in {args.input_dir}")
        return

    # Fig. 2: 1x2 side-by-side scaling plots
    fig, (ax_lat, ax_thr) = plt.subplots(1, 2, figsize=(12, 4.8))
    for preset, by_n in loaded.items():
        label, color, marker = PRESET_LABELS[preset]
        ns = sorted(by_n.keys())
        lat_mean = [float(np.mean([v[0] for v in by_n[n]])) for n in ns]
        lat_ci = [ci95_halfwidth([v[0] for v in by_n[n]]) for n in ns]
        thr_mean = [float(np.mean([v[1] for v in by_n[n]])) for n in ns]
        thr_ci = [ci95_halfwidth([v[1] for v in by_n[n]]) for n in ns]

        ax_lat.errorbar(ns, lat_mean, yerr=lat_ci, label=label, color=color, marker=marker, capsize=3)
        ax_thr.errorbar(ns, thr_mean, yerr=thr_ci, label=label, color=color, marker=marker, capsize=3)

    ax_lat.axhline(4.0, color="gray", linestyle="--", linewidth=1.2, label="Latency budget (4 ms)")
    ax_lat.set_title("VoIP Average Delay vs. Users (N)")
    ax_lat.set_xlabel("Number of TCP / VoIP users (N)")
    ax_lat.set_ylabel("VoIP Average Delay (ms)")
    ax_lat.grid(True, linestyle=":", alpha=0.6)
    ax_lat.legend(fontsize=8)

    ax_thr.set_title("Total TCP Download Throughput vs. Users (N)")
    ax_thr.set_xlabel("Number of TCP / VoIP users (N)")
    ax_thr.set_ylabel("TCP Throughput (Mbps)")
    ax_thr.grid(True, linestyle=":", alpha=0.6)
    ax_thr.legend(fontsize=8)

    fig.suptitle("Phase 1 (Experiment B): Scaling Comparison (mean ± 95% CI, Student-t)")
    fig.tight_layout()
    fig_path = args.output_dir / "fig2_exp2_scaling.png"
    fig.savefig(fig_path, dpi=200)
    plt.close(fig)
    print(f"[plot_exp2] Saved {fig_path}")

    # Table 1: Markdown summary across all N
    always_thr = None
    always_lat = None
    if "test412" in loaded:
        always_thr = float(np.mean([v[1] for vs in loaded["test412"].values() for v in vs]))
        always_lat = float(np.mean([v[0] for vs in loaded["test412"].values() for v in vs]))

    lines = [
        "# Table 1: Experiment B Summary (Averaged Across All N and Seeds)",
        "",
        "| Algorithm | Preset | VoIP Delay (ms) | TCP Throughput (Mbps) | Throughput Retained vs. Always (%) | Delay Reduction vs. Always (%) |",
        "| --- | --- | --- | --- | --- | --- |",
    ]
    for preset, by_n in loaded.items():
        label = PRESET_LABELS[preset][0]
        lats = [v[0] for vs in by_n.values() for v in vs]
        thrs = [v[1] for vs in by_n.values() for v in vs]
        m_lat, s_lat = float(np.mean(lats)), float(np.std(lats, ddof=1)) if len(lats) > 1 else 0.0
        m_thr, s_thr = float(np.mean(thrs)), float(np.std(thrs, ddof=1)) if len(thrs) > 1 else 0.0
        ret = f"{100.0 * m_thr / always_thr:.1f}%" if always_thr else "N/A"
        red = f"{100.0 * (always_lat - m_lat) / always_lat:.1f}%" if always_lat else "N/A"
        lines.append(
            f"| {label} | `{preset}` | {m_lat:.2f} ± {s_lat:.2f} | {m_thr:.2f} ± {s_thr:.2f} | {ret} | {red} |"
        )

    table_path = args.output_dir / "table1_exp2.md"
    table_path.write_text("\n".join(lines) + "\n")
    print(f"[plot_exp2] Saved {table_path}")


if __name__ == "__main__":
    main()
