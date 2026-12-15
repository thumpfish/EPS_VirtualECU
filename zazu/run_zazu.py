#!/usr/bin/env python3
"""Run the EPS Virtual ECU in Zazu's bundled Renode, headless.

This script generates a small Renode .resc file, loads the ELF on the
STM32F4-Discovery platform, captures USART2 telemetry to a file, and writes
CSV/summary files under zazu/results/.

The results are model-in-the-loop simulation data. They are not real-board
measurements.

Usage:
    python zazu/run_zazu.py --scenario normal
    python zazu/run_zazu.py --scenario all
    python zazu/run_zazu.py --scenario fault
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import subprocess
import sys
import time
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_RENODE = Path.home() / ".ac6-zazu" / "renode" / "bin" / "Renode.exe"
DEFAULT_PLATFORM = (
    Path.home()
    / ".ac6-zazu"
    / "templates"
    / "STM32F4_Discovery"
    / "platform"
    / "STM32F4_Discovery.repl"
)
DEFAULT_ELF = PROJECT_ROOT / "build" / "EPS_VirtualECU.elf"
DEFAULT_OUT = PROJECT_ROOT / "zazu" / "results"

FIELD_NAMES = [
    "tick",
    "enabled",
    "faults",
    "torque1_mNm",
    "torque2_mNm",
    "torque_mNm",
    "angle_mdeg",
    "speed_mkmh",
    "target_mA",
    "actual_mA",
    "duty_m",
    "temp_mC",
    "sim",
    "adc1",
    "adc2",
    "sim_trq_mNm",
]

# Each step is (command-or-None, seconds-to-run-after-sending).
SCENARIOS = {
    "normal": [
        (None, 1),
        ("EN 1", 1),
        ("SPD 40", 1),
        ("TRQ 5.0", 2),
    ],
    "map": [
        (None, 1),
        ("EN 1", 1),
        ("SPD 0", 1),
        *[(f"TRQ {trq}", 1) for trq in (0, 1, 3, 8, 15, -1, -3, -8, -15)],
    ],
    "speed": [
        (None, 1),
        ("EN 1", 1),
        ("TRQ 5.0", 1),
        *[(f"SPD {speed}", 1) for speed in (0, 40, 80, 120)],
    ],
    "fault": [
        (None, 1),
        ("EN 1", 1),
        ("SPD 40", 1),
        ("TRQ 5.0", 1),
        ("FAULT 1", 1),
        ("CLR", 1),
        ("EN 1", 1),
        ("FAULT 2", 1),
        ("CLR", 1),
        ("EN 1", 1),
        ("FAULT 3", 1),
        ("CLR", 1),
        ("EN 1", 1),
    ],
    # FAULT 1..6 inject a bit directly (state-machine path).
    # FAULT 7..10 force a physical condition so EpsDiag_Step must detect it.
    "detect": [
        (None, 1),
        ("EN 1", 1),
        ("SPD 40", 1),
        ("TRQ 5.0", 1),
        ("FAULT 7", 1),
        ("CLR", 1),
        ("EN 1", 1),
        ("FAULT 8", 1),
        ("CLR", 1),
        ("EN 1", 1),
        ("FAULT 9", 1),
        ("CLR", 1),
        ("EN 1", 1),
        ("FAULT 10", 1),
        ("CLR", 1),
        ("EN 1", 1),
    ],
}


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def renode_version(renode: Path) -> str:
    try:
        result = subprocess.run(
            [str(renode), "--version"],
            capture_output=True,
            text=True,
            timeout=20,
            check=False,
        )
        text = (result.stdout + result.stderr).strip()
        return text.splitlines()[0] if text else "unknown"
    except Exception:
        return "unknown"


def build_resc(
    scenario: str,
    steps: list[tuple[str | None, int]],
    platform: Path,
    elf: Path,
    uart_log: Path,
) -> str:
    lines = [
        "using sysbus",
        f'mach create "EPS_VirtualECU_{scenario}"',
        f"machine LoadPlatformDescription @{platform.as_posix()}",
        f"sysbus LoadELF @{elf.as_posix()}",
        # The Zazu platform defaults timers to 10 MHz. Our TIM3/TIM7 are on
        # the 84 MHz APB1 timer clock, so override for a ~1 kHz control loop.
        "sysbus.timer3 Frequency 84000000",
        "sysbus.timer7 Frequency 84000000",
        f"sysbus.usart2 CreateFileBackend @{uart_log.as_posix()} true",
        'emulation SetGlobalQuantum "0.00003"',
    ]
    for command, seconds in steps:
        if command:
            lines.append(f'sysbus.usart2 WriteLine "{command}"')
        lines.append(f'emulation RunFor "00:00:{seconds:02d}"')
    lines.append("quit")
    return "\n".join(lines) + "\n"


def parse_telemetry(path: Path) -> list[dict[str, int]]:
    rows: list[dict[str, int]] = []
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = raw.strip()
        if not line.startswith("$EPS,"):
            continue
        parts = line.split(",")
        if len(parts) != len(FIELD_NAMES) + 1:
            continue
        try:
            rows.append({name: int(value) for name, value in zip(FIELD_NAMES, parts[1:])})
        except ValueError:
            continue
    return rows


def write_csv(path: Path, rows: list[dict[str, int]]) -> None:
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=FIELD_NAMES)
        writer.writeheader()
        writer.writerows(rows)


def transitions(rows: list[dict[str, int]], keys: tuple[str, ...]) -> list[dict]:
    groups: list[dict] = []
    for row in rows:
        key = tuple(row[name] for name in keys)
        if not groups or groups[-1]["key"] != key:
            groups.append({"key": key, "first_tick": row["tick"], "last": row})
        else:
            groups[-1]["last"] = row
    return groups


def make_summary(
    scenario: str,
    rows: list[dict[str, int]],
    steps: list[tuple[str | None, int]],
    renode: Path,
    platform: Path,
    elf: Path,
    resc_path: Path,
    uart_log: Path,
) -> str:
    lines = [
        f"EPS Virtual ECU - Zazu/Renode scenario: {scenario}",
        "=" * 72,
        f"Renode: {renode_version(renode)}",
        f"Platform: {platform}",
        f"ELF: {elf}",
        f"ELF SHA256: {sha256(elf)}",
        f"Renode script: {resc_path}",
        f"UART log: {uart_log}",
        "",
        "Command sequence:",
    ]
    for command, seconds in steps:
        lines.append(f"  {command if command else '<boot>'}: run {seconds}s")
    lines.append("")

    if not rows:
        lines.append("RESULT: FAIL - no $EPS telemetry captured.")
        return "\n".join(lines) + "\n"

    first, last = rows[0], rows[-1]
    faults = sorted({row["faults"] for row in rows if row["faults"] != 0})
    lines.extend(
        [
            "Telemetry:",
            f"  samples: {len(rows)}",
            f"  tick: {first['tick']} -> {last['tick']} "
            f"(~{last['tick'] / 1000.0:.2f}s of control ticks)",
            f"  nonzero fault bits: {faults if faults else 'none'}",
            f"  max |actual_mA|: {max(abs(row['actual_mA']) for row in rows)}",
            f"  max |target_mA|: {max(abs(row['target_mA']) for row in rows)}",
            f"  max temp_mC: {max(row['temp_mC'] for row in rows)}",
            "",
            "Final sample:",
            "  " + ", ".join(f"{name}={last[name]}" for name in FIELD_NAMES),
            "",
        ]
    )

    if scenario == "map":
        keys = ("sim_trq_mNm",)
    elif scenario == "speed":
        keys = ("speed_mkmh",)
    elif scenario in ("fault", "detect"):
        keys = ("faults", "enabled")
    else:
        keys = ("enabled", "sim_trq_mNm", "speed_mkmh")

    lines.append("Transitions:")
    for group in transitions(rows, keys):
        last_row = group["last"]
        key_text = ", ".join(f"{k}={v}" for k, v in zip(keys, group["key"]))
        lines.append(
            f"  ticks {group['first_tick']}..{last_row['tick']} | {key_text} | "
            f"target={last_row['target_mA']}mA actual={last_row['actual_mA']}mA "
            f"angle={last_row['angle_mdeg']}mdeg temp={last_row['temp_mC']}mC"
        )
    lines.append("")

    if scenario == "detect":
        lines.append("Detection evidence (first sample of each fault):")
        previous_faults = 0
        for row in rows:
            if row["faults"] != 0 and row["faults"] != previous_faults:
                lines.append(
                    f"  tick {row['tick']}: faults={row['faults']} "
                    f"torque1={row['torque1_mNm']}mNm torque2={row['torque2_mNm']}mNm "
                    f"actual={row['actual_mA']}mA temp={row['temp_mC']}mC "
                    f"enabled={row['enabled']}"
                )
            previous_faults = row["faults"]
        lines.append("")

    lines.append("Boundary: Zazu/Renode model-in-the-loop data, not real-board measurement.")
    return "\n".join(lines) + "\n"


def run_one(
    scenario: str,
    renode: Path,
    platform: Path,
    elf: Path,
    out_dir: Path,
    timeout: int,
) -> bool:
    if not renode.exists():
        print(f"ERROR: Renode not found: {renode}", file=sys.stderr)
        return False
    if not platform.exists():
        print(f"ERROR: Zazu platform not found: {platform}", file=sys.stderr)
        return False
    if not elf.exists():
        print(f"ERROR: ELF not found: {elf}", file=sys.stderr)
        return False

    steps = SCENARIOS[scenario]
    out_dir.mkdir(parents=True, exist_ok=True)
    uart_log = out_dir / f"{scenario}_uart.log"
    telemetry_csv = out_dir / f"{scenario}_telemetry.csv"
    summary_path = out_dir / f"{scenario}_summary.txt"
    resc_path = out_dir / f"{scenario}.resc"
    console_path = out_dir / f"{scenario}_renode_console.log"

    uart_log.unlink(missing_ok=True)
    console_path.unlink(missing_ok=True)
    resc_path.write_text(
        build_resc(scenario, steps, platform, elf, uart_log), encoding="utf-8"
    )

    command = [
        str(renode),
        "--console",
        "--disable-gui",
        "--hide-log",
        "--hide-analyzers",
        str(resc_path),
    ]
    print(f"[{scenario}] running Renode...")
    started = time.time()
    try:
        result = subprocess.run(
            command,
            cwd=str(PROJECT_ROOT),
            capture_output=True,
            text=True,
            timeout=timeout,
            check=False,
        )
    except subprocess.TimeoutExpired:
        print(f"[{scenario}] ERROR: Renode timed out after {timeout}s", file=sys.stderr)
        return False

    console_path.write_text(result.stdout + result.stderr, encoding="utf-8", errors="replace")
    elapsed = time.time() - started
    rows = parse_telemetry(uart_log)
    write_csv(telemetry_csv, rows)
    summary = make_summary(
        scenario, rows, steps, renode, platform, elf, resc_path, uart_log
    )
    summary_path.write_text(summary, encoding="utf-8")

    meta = {
        "scenario": scenario,
        "timestamp": time.strftime("%Y-%m-%d %H:%M:%S"),
        "renode": str(renode),
        "platform": str(platform),
        "elf": str(elf),
        "elf_sha256": sha256(elf),
        "steps": [{"command": c, "seconds": s} for c, s in steps],
        "wall_time_s": round(elapsed, 2),
        "telemetry_samples": len(rows),
        "uart_log": str(uart_log),
        "telemetry_csv": str(telemetry_csv),
        "summary": str(summary_path),
    }
    (out_dir / f"{scenario}_meta.json").write_text(
        json.dumps(meta, indent=2, ensure_ascii=False), encoding="utf-8"
    )

    print(summary)
    if not rows:
        print(f"[{scenario}] FAIL: no telemetry", file=sys.stderr)
        return False
    print(f"[{scenario}] OK: {len(rows)} samples, {elapsed:.1f}s wall time")
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--scenario",
        choices=[*SCENARIOS.keys(), "all"],
        default="normal",
        help="scenario to run (default: normal)",
    )
    parser.add_argument("--renode", type=Path, default=DEFAULT_RENODE)
    parser.add_argument("--platform", type=Path, default=DEFAULT_PLATFORM)
    parser.add_argument("--elf", type=Path, default=DEFAULT_ELF)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--timeout", type=int, default=300)
    args = parser.parse_args()

    scenarios = list(SCENARIOS) if args.scenario == "all" else [args.scenario]
    ok = True
    for scenario in scenarios:
        ok = run_one(
            scenario,
            args.renode,
            args.platform,
            args.elf,
            args.out,
            args.timeout,
        ) and ok
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
