#!/usr/bin/env python3
"""Graph a bench.py results file: host time per case, hexagon-sim and QEMU.

Writes <results>.png and <results>.svg beside the JSON file, or the file named
by -o.  Needs matplotlib.
"""

import argparse
import glob
import json
import os
import re
import sys

import matplotlib

matplotlib.use("Agg")

import matplotlib.pyplot as plt
from matplotlib.lines import Line2D
from matplotlib.ticker import FixedLocator, FuncFormatter, NullLocator
from matplotlib.transforms import blended_transform_factory

RESULTS = os.path.join(os.path.dirname(__file__), os.pardir, "results")

SIM_COLOR = "#257de0"
QEMU_COLOR = "#f47230"
BAD_COLOR = "#c62828"
INK = "#191919"
MUTED = "#666666"
GRID = "#e6e6e6"
LINK = "#b8b8b8"

PLATFORMS = [
    ("standalone", "Standalone OS"),
    ("hlx", "Standalone OS, HLX (v85)"),
    ("qurt", "QuRT"),
    ("h2", "h2"),
    ("linux", "Linux"),
]

ROW_IN = 0.23
TOP_IN = 1.42
BOTTOM_IN = 0.6
WIDTH_IN = 9.0


def latest_results():
    files = sorted(glob.glob(os.path.join(RESULTS, "bench-*.json")))
    if not files:
        sys.exit("no results files; run the benchmarks first")
    return os.path.normpath(files[-1])


def passed(run):
    return bool(run) and run.get("status") == "pass"


def ratio(case):
    sim, qemu = case.get("sim"), case.get("qemu")
    if passed(sim) and passed(qemu):
        return sim["wall_s_min"] / qemu["wall_s_min"]
    return None


def qemu_label(data, cases):
    """Versions of the QEMU binaries that ran these cases."""
    versions = []
    for case in cases:
        command = (case.get("qemu") or {}).get("command")
        if not command:
            continue
        program = command.split()[0] if isinstance(command, str) else command[0]
        found = re.search(r"\d+\.\d+\.\d+", data["qemu"].get(program) or "")
        if found and found.group() not in versions:
            versions.append(found.group())
    return "QEMU " + ", ".join(versions) if versions else ""


def case_name(case):
    name = case["name"].removeprefix("bench_")
    return name.replace("_", " ") if case["platform"] == "linux" else name


def host_label(data):
    """One line naming the host CPU, or "" if the results do not say."""
    host = data.get("host") or {}
    cpu = host.get("cpu") or {}
    if not cpu.get("model"):
        return ""
    uarch = f" ({cpu['uarch']})" if cpu.get("uarch") else ""
    cpus = f", {host['cpus']} CPUs" if host.get("cpus") else ""
    return f"Host: {cpu['model']}{uarch}{cpus}."


def layout(data):
    """Rows from top to bottom: a heading per platform, then its cases."""
    rows = []
    for key, title in PLATFORMS:
        cases = [c for c in data["results"] if c["platform"] == key]
        if not cases:
            continue
        # Largest speed-up first; cases without a ratio last.
        cases.sort(key=lambda c: -(ratio(c) or 0))
        rows.append(("heading", title, qemu_label(data, cases)))
        rows.extend(("case", case_name(c), c) for c in cases)
    return rows


def plot(data, output):
    rows = layout(data)
    height = TOP_IN + BOTTOM_IN + ROW_IN * len(rows)

    plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 8.5,
                         "svg.fonttype": "none"})
    fig = plt.figure(figsize=(WIDTH_IN, height), facecolor="white")
    ax = fig.add_axes([0.21, BOTTOM_IN / height, 0.66,
                       ROW_IN * len(rows) / height])
    # x in figure coordinates, y in data coordinates
    gutter = blended_transform_factory(fig.transFigure, ax.transData)

    times = []
    for y, (kind, label, info) in enumerate(rows):
        if kind == "heading":
            ax.text(0.015, y, label, transform=gutter, va="center",
                    weight="bold", color=INK)
            ax.text(0.21, y, info, transform=gutter, va="center",
                    color=MUTED, fontsize=7.5)
            continue

        ax.text(0.20, y, label, transform=gutter, va="center", ha="right",
                color=INK)
        sim, qemu = info.get("sim"), info.get("qemu")
        speedup = ratio(info)
        if speedup:
            ax.plot([sim["wall_s_min"], qemu["wall_s_min"]], [y, y], color=LINK,
                    linewidth=2, zorder=2)
        for run, color, marker in ((sim, SIM_COLOR, "o"),
                                   (qemu, QEMU_COLOR, "D")):
            if passed(run):
                times.append(run["wall_s_min"])
                ax.plot(run["wall_s_min"], y, marker, color=color,
                        markersize=7 if marker == "o" else 6.2,
                        markeredgecolor="white", markeredgewidth=0.9,
                        zorder=3)

        if speedup:
            text, color = f"{speedup:.3g}×" if speedup >= 10 else \
                f"{speedup:.2f}×", INK
        else:
            failed = [f"{who} {run['status']}"
                      for who, run in (("sim", sim), ("QEMU", qemu))
                      if run and not passed(run)]
            text, color = "✕ " + ", ".join(failed), BAD_COLOR
            if not failed:
                text, color = "not run", MUTED
        ax.text(0.985, y, text, transform=gutter, va="center", ha="right",
                color=color)

    ax.set_xscale("log")
    low, high = min(times) / 1.4, max(times) * 1.4
    ax.set_xlim(low, high)
    ticks = [t for t in (0.1, 0.3, 1, 3, 10, 30, 100, 300, 1000)
             if low <= t <= high]
    ax.xaxis.set_major_locator(FixedLocator(ticks))
    ax.xaxis.set_minor_locator(NullLocator())
    ax.xaxis.set_major_formatter(FuncFormatter(lambda v, _: f"{v:g} s"))
    ax.set_ylim(len(rows) - 0.5, -0.5)
    ax.set_yticks([])
    ax.grid(axis="x", color=GRID, linewidth=0.8, zorder=0)
    ax.tick_params(axis="x", length=0, colors=MUTED, labeltop=True)
    for spine in ax.spines.values():
        spine.set_visible(False)

    def from_top(inches):
        return 1 - inches / height

    sim_version = data["hexagon_sim"].get("version") or ""
    found = re.search(r"\d+\.\d+\.\d+", sim_version)
    sim_name = f"hexagon-sim {found.group()}" if found else "hexagon-sim"
    repeat = data.get("repeat", 1)
    runs = "single run" if repeat == 1 else f"fastest of {repeat} runs"

    fig.text(0.015, from_top(0.25), "Host time per guest program: "
             "hexagon-sim and QEMU", fontsize=12.5, weight="bold", color=INK)
    fig.text(0.015, from_top(0.48), f"Wall-clock seconds on a log scale, "
             f"including startup; {runs}, {data['started'][:10]} (UTC).",
             color=MUTED)
    fig.text(0.015, from_top(0.65), "Iteration counts differ between cases, "
             "so compare the two marks within a row.", color=MUTED)
    fig.text(0.015, from_top(0.82), host_label(data), color=MUTED)
    handles = [
        Line2D([], [], marker="o", linestyle="", color=SIM_COLOR,
               markersize=7, label=sim_name),
        Line2D([], [], marker="D", linestyle="", color=QEMU_COLOR,
               markersize=6.2, label="qemu-system-hexagon"),
    ]
    fig.legend(handles=handles, loc="center left", ncols=2, frameon=False,
               bbox_to_anchor=(0.005, from_top(1.07)), handletextpad=0.2,
               labelcolor=INK)
    fig.text(0.985, from_top(1.07), "sim time ÷ QEMU time", ha="right",
             va="center", color=MUTED)
    fig.text(0.015, 0.12 / height, "Below 1×, QEMU was slower than "
             "hexagon-sim.", color=MUTED, fontsize=7.5)

    fig.savefig(output, dpi=160)
    plt.close(fig)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("results", nargs="?",
                        help="results file (default: the newest)")
    parser.add_argument("-o", "--output",
                        help="image to write; the suffix picks the format")
    args = parser.parse_args()

    path = args.results or latest_results()
    with open(path) as stream:
        data = json.load(stream)

    stem = os.path.splitext(path)[0]
    for output in [args.output] if args.output else [stem + ".png",
                                                     stem + ".svg"]:
        plot(data, output)
        print(output)


if __name__ == "__main__":
    main()
