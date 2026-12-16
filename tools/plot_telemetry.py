#!/usr/bin/env python3
"""Render plots from the Zazu/Renode telemetry CSVs.

The CSVs are produced by ``zazu/run_zazu.py`` and contain integer milli-units
(see ``zazu/README.md``). This script turns them into the figures referenced
by the README, so the evidence is readable without opening the raw logs.

Usage:
    python tools/plot_telemetry.py
    python tools/plot_telemetry.py --results zazu/results --out docs/images --dpi 150

Only matplotlib is required (``pip install -r tools/requirements.txt``).
"""

from __future__ import annotations

import argparse
import csv
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import MaxNLocator

PROJECT_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_RESULTS = PROJECT_ROOT / "zazu" / "results"
DEFAULT_OUT = PROJECT_ROOT / "docs" / "images"

# Matplotlib is configured with English labels on purpose: the figures must
# render identically on machines without Chinese fonts (including CI).
COLOR_PRIMARY = "#1F3864"
COLOR_SECONDARY = "#2E74B5"
COLOR_ALERT = "#C00000"
COLOR_GRID = "#D9D9D9"

FAULT_BITS = {
    0: "range",
    1: "mismatch",
    2: "overcurrent",
    3: "overtemp",
    4: "control timeout",
    5: "injected",
    6: "invalid data",
    7: "comm timeout",
}


def load(result_dir: Path, scenario: str) -> list[dict[str, int]]:
    path = result_dir / f"{scenario}_telemetry.csv"
    if not path.is_file():
        raise SystemExit(f"missing telemetry file: {path}")
    with path.open(encoding="utf-8-sig", newline="") as handle:
        return [
            {key: int(value) for key, value in row.items()}
            for row in csv.DictReader(handle)
        ]


def seconds(rows: list[dict[str, int]]) -> list[float]:
    base = rows[0]["tick"] if rows else 0
    return [(row["tick"] - base) / 1000.0 for row in rows]


def style(axis: plt.Axes) -> None:
    axis.grid(True, color=COLOR_GRID, linewidth=0.8)
    axis.set_axisbelow(True)
    for side in ("top", "right"):
        axis.spines[side].set_visible(False)
    axis.tick_params(colors="#404040", labelsize=8)
    axis.xaxis.label.set_color("#404040")
    axis.yaxis.label.set_color("#404040")


def save(figure: plt.Figure, path: Path, dpi: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    figure.tight_layout()
    figure.savefig(path, dpi=dpi, bbox_inches="tight", facecolor="white")
    plt.close(figure)
    try:
        shown = path.resolve().relative_to(PROJECT_ROOT)
    except ValueError:
        shown = path
    print(f"wrote {shown}")


def plot_assist_map(rows: list[dict[str, int]], out: Path, dpi: int) -> None:
    """Torque request -> target current, the calibrated assist map."""
    pairs: dict[float, float] = {}
    for row in rows:
        if row["enabled"] == 0:
            continue
        torque = row["torque_mNm"] / 1000.0
        current = row["target_mA"] / 1000.0
        pairs[round(torque, 2)] = current

    points = sorted(pairs.items())
    torque = [point[0] for point in points]
    target = [point[1] for point in points]

    figure, axis = plt.subplots(figsize=(6.4, 3.2))
    axis.plot(torque, target, color=COLOR_PRIMARY, linewidth=1.8, label="target current")
    axis.scatter(torque, target, s=10, color=COLOR_SECONDARY, zorder=3)
    axis.axhline(0.0, color="#808080", linewidth=0.8)
    axis.axvline(0.0, color="#808080", linewidth=0.8)
    for torque_point, current_point in ((1, 2), (3, 6), (8, 14), (15, 20)):
        axis.annotate(
            f"{current_point} A",
            xy=(torque_point, current_point),
            xytext=(0, 7),
            textcoords="offset points",
            fontsize=7,
            color="#595959",
            ha="center",
        )
    axis.set_xlabel("driver torque [Nm]")
    axis.set_ylabel("target current [A]")
    axis.set_title("Assist map: torque to target current (Zazu MIL)", fontsize=10, color=COLOR_PRIMARY)
    axis.set_xlim(-16, 16)
    axis.set_ylim(-22, 22)
    style(axis)
    save(figure, out / "assist_map.png", dpi)


def plot_current_step(rows: list[dict[str, int]], out: Path, dpi: int) -> None:
    """Target vs measured current for the normal 5 Nm / 40 km/h run."""
    time = seconds(rows)
    target = [row["target_mA"] / 1000.0 for row in rows]
    actual = [row["actual_mA"] / 1000.0 for row in rows]

    figure, axis = plt.subplots(figsize=(6.4, 3.2))
    axis.plot(time, target, color=COLOR_PRIMARY, linewidth=1.4, label="target current")
    axis.plot(time, actual, color=COLOR_ALERT, linewidth=1.2, label="measured current")
    axis.set_xlabel("time [s]")
    axis.set_ylabel("current [A]")
    axis.set_title("Current loop response, 5 Nm @ 40 km/h (Zazu MIL)", fontsize=10, color=COLOR_PRIMARY)
    axis.legend(frameon=False, fontsize=8, loc="lower right")
    peak = max(actual) if actual else 0.0
    axis.annotate(
        f"peak {peak:.2f} A",
        xy=(time[actual.index(max(actual))] if actual else 0.0, peak),
        xytext=(0, 8),
        textcoords="offset points",
        fontsize=7,
        color="#595959",
    )
    style(axis)
    save(figure, out / "current_loop_step.png", dpi)


def plot_speed_derating(rows: list[dict[str, int]], out: Path, dpi: int) -> None:
    """Speed sweep at 5 Nm: assist current shrinks as speed rises."""
    time = seconds(rows)
    speed = [row["speed_mkmh"] / 1000.0 for row in rows]
    target = [row["target_mA"] / 1000.0 for row in rows]

    figure, axis = plt.subplots(figsize=(6.4, 3.2))
    axis.plot(time, target, color=COLOR_PRIMARY, linewidth=1.5, label="target current")
    axis.set_xlabel("time [s]")
    axis.set_ylabel("target current [A]")
    axis.yaxis.set_major_locator(MaxNLocator(nbins=5))

    speed_axis = axis.twinx()
    speed_axis.plot(time, speed, color=COLOR_SECONDARY, linewidth=1.0, linestyle="--", label="speed")
    speed_axis.set_ylabel("vehicle speed [km/h]")
    speed_axis.tick_params(colors="#404040", labelsize=8)
    speed_axis.spines["top"].set_visible(False)

    axis.set_title("Speed derating at 5 Nm (Zazu MIL)", fontsize=10, color=COLOR_PRIMARY)
    style(axis)
    save(figure, out / "speed_derating.png", dpi)


def plot_fault_timing(rows: list[dict[str, int]], out: Path, dpi: int) -> None:
    """Fault latch / assist cut-off sequence for the four detection thresholds."""
    time = seconds(rows)
    actual = [row["actual_mA"] / 1000.0 for row in rows]
    fault_mask = [row["faults"] for row in rows]

    figure, axis = plt.subplots(figsize=(6.4, 3.2))
    axis.plot(time, actual, color=COLOR_PRIMARY, linewidth=1.2, label="measured current")
    axis.set_xlabel("time [s]")
    axis.set_ylabel("current [A]")

    fault_axis = axis.twinx()
    fault_axis.step(time, fault_mask, where="post", color=COLOR_ALERT, linewidth=1.2, label="fault bitmask")
    fault_axis.set_ylabel("fault bitmask")
    fault_axis.set_ylim(-0.5, 16)
    fault_axis.tick_params(colors="#404040", labelsize=8)
    fault_axis.spines["top"].set_visible(False)

    annotated: set[tuple[int, int]] = set()
    for index in range(1, len(fault_mask)):
        previous, current = fault_mask[index - 1], fault_mask[index]
        if current == previous or current == 0:
            continue
        bits = [name for bit, name in FAULT_BITS.items() if current & (1 << bit)]
        key = (index, current)
        if key in annotated or not bits:
            continue
        annotated.add(key)
        fault_axis.annotate(
            " + ".join(bits),
            xy=(time[index], current),
            xytext=(4, 6),
            textcoords="offset points",
            fontsize=7,
            color=COLOR_ALERT,
        )

    axis.set_title("Fault detection and assist cut-off (Zazu MIL detect scenario)", fontsize=10, color=COLOR_PRIMARY)
    style(axis)
    save(figure, out / "fault_timing.png", dpi)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--results", type=Path, default=DEFAULT_RESULTS)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--dpi", type=int, default=150)
    args = parser.parse_args()

    plot_assist_map(load(args.results, "map"), args.out, args.dpi)
    plot_current_step(load(args.results, "normal"), args.out, args.dpi)
    plot_speed_derating(load(args.results, "speed"), args.out, args.dpi)
    plot_fault_timing(load(args.results, "detect"), args.out, args.dpi)


if __name__ == "__main__":
    main()
