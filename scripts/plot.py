#!/usr/bin/env python3
"""Draw charts from the CSV files that `memsim bench` writes.

usage: python3 scripts/plot.py [results-dir]      (needs matplotlib)
"""
import csv
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

ORDER = ["first-fit", "best-fit", "buddy"]
INK, MUTED, GRID = "#191919", "#666666", "#e7e7e7"
COLOR = {"first-fit": "#257de0", "best-fit": "#f47230", "buddy": "#00b894"}

plt.rcParams.update({
    "font.size": 11, "axes.edgecolor": GRID, "axes.labelcolor": MUTED, "text.color": INK,
    "xtick.color": MUTED, "ytick.color": MUTED, "axes.spines.top": False,
    "axes.spines.right": False, "axes.axisbelow": True, "savefig.dpi": 160,
})


def rows(path):
    with open(path, newline="") as f:
        return list(csv.DictReader(f))


def heap_chart(data, out):
    workloads = list(dict.fromkeys(r["workload"] for r in data))
    need = {(r["workload"], r["allocator"]): float(r["heap_needed"]) for r in data}
    fig, ax = plt.subplots(figsize=(9, 4.6), layout="constrained")
    for i, name in enumerate(ORDER):
        xs = [w + (i - 1) * 0.26 for w in range(len(workloads))]
        ys = [need[w, name] for w in workloads]
        ax.bar(xs, ys, width=0.24, color=COLOR[name], label=name)
        for x, y in zip(xs, ys):  # 0 means "more than 4x"
            ax.text(x, y + 0.03, f"{y:.2f}" if y else ">4", ha="center", fontsize=9, color=INK)
    ax.axhline(1, color=MUTED, lw=1, ls=(0, (4, 3)))
    ax.set_xticks(range(len(workloads)), workloads)
    ax.tick_params(length=0)
    ax.grid(axis="y", color=GRID)
    ax.set_ylabel("smallest heap ÷ peak live bytes")
    ax.set_title("Memory each allocator needs (1.0 = no waste)", loc="left", pad=30)
    ax.legend(frameon=False, ncols=3, loc="lower left", bbox_to_anchor=(-0.01, 1.0))
    fig.savefig(out)


def scaling_chart(data, out):
    fig, ax = plt.subplots(figsize=(9, 4.6), layout="constrained")
    for name in ORDER:
        pts = [(int(r["live_kb"]), float(r["ns_per_op"])) for r in data if r["allocator"] == name]
        xs, ys = zip(*pts)
        ax.plot(xs, ys, color=COLOR[name], lw=2, marker="o", ms=6, label=name)
        ax.annotate(f"{name}  {ys[-1]:,.0f} ns", (xs[-1], ys[-1]), xytext=(10, 0),
                    textcoords="offset points", va="center", color=INK)
    ax.set_xscale("log", base=2)
    ax.set_yscale("log")
    ax.set_xticks(xs, [f"{x} KB" if x < 1024 else f"{x // 1024} MB" for x in xs])
    ax.yaxis.set_major_formatter(lambda v, _: f"{v:,.0f}")
    ax.minorticks_off()
    ax.tick_params(length=0)
    ax.grid(axis="y", color=GRID)
    ax.set_xlabel("live memory")
    ax.set_ylabel("ns per operation (log scale)")
    ax.set_title("Cost per operation as the heap grows (small workload)", loc="left", pad=12)
    fig.savefig(out)


def main():
    folder = Path(sys.argv[1] if len(sys.argv) > 1 else "results")
    heap_chart(rows(folder / "summary.csv"), folder / "heap_needed.png")
    scaling_chart(rows(folder / "scaling.csv"), folder / "scaling.png")
    print(f"wrote {folder / 'heap_needed.png'} and {folder / 'scaling.png'}")


if __name__ == "__main__":
    main()
