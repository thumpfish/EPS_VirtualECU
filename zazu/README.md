# Zazu / Renode headless simulation

This directory runs the same `build/EPS_VirtualECU.elf` in Zazu's bundled
Renode, captures USART2 telemetry to a file, and writes CSV/summary evidence.

The results are **model-in-the-loop simulation data**, not real-board
measurements. See [../docs/Zazu仿真结果.md](../docs/Zazu仿真结果.md) for the
latest recorded run.

## Requirements

- Zazu VS Code extension installed, with its Renode bundle at
  `%USERPROFILE%\.ac6-zazu\renode\bin\Renode.exe`.
- The `STM32F4_Discovery` platform template at
  `%USERPROFILE%\.ac6-zazu\templates\STM32F4_Discovery\platform\STM32F4_Discovery.repl`.
- Python 3.10+ (standard library only; the runner uses modern type hints).
- A built ELF at `build/EPS_VirtualECU.elf`.

If Zazu is installed elsewhere, pass `--renode`, `--platform`, and `--elf`.

## Usage

From the project root:

```powershell
python zazu/run_zazu.py --scenario normal
python zazu/run_zazu.py --scenario map
python zazu/run_zazu.py --scenario speed
python zazu/run_zazu.py --scenario fault
python zazu/run_zazu.py --scenario detect
python zazu/run_zazu.py --scenario all
```

Example with explicit paths:

```powershell
python zazu/run_zazu.py --scenario normal `
  --renode "C:\Users\Administrator\.ac6-zazu\renode\bin\Renode.exe" `
  --platform "C:\Users\Administrator\.ac6-zazu\templates\STM32F4_Discovery\platform\STM32F4_Discovery.repl" `
  --elf "build\EPS_VirtualECU.elf"
```

## Scenarios

| Scenario | Sequence | Purpose |
|---|---|---|
| `normal` | boot, `EN 1`, `SPD 40`, `TRQ 5.0` | End-to-end assist and telemetry |
| `map` | `SPD 0`, torque sweep `0, 1, 3, 8, 15, -1, -3, -8, -15` | Assist-map symmetry and target current |
| `speed` | `TRQ 5.0`, speed sweep `0, 40, 80, 120` | Speed derating |
| `fault` | normal, then `FAULT 1`, `CLR`, `EN 1`, `FAULT 2`, `CLR`, `EN 1`, `FAULT 3`, `CLR`, `EN 1` | Fault-bit injection: latch, shutdown, clear, re-enable |
| `detect` | normal, then `FAULT 7`, `CLR`, `EN 1` … `FAULT 10` | Physical stimuli exercise the four detection thresholds |

`FAULT 1..6` set a fault bit directly; `FAULT 7..10` force a physical
condition (120 °C, 35 A, +5 Nm mismatch, 20 Nm range) so `EpsDiag_Step`
must detect it through the normal threshold/debounce path. `CLR` removes the
test stimulus as well as the latch; recovery still requires `EN 1`.

## Outputs

For each scenario, `zazu/results/` contains:

| File | Contents |
|---|---|
| `<scenario>.resc` | Generated Renode script, reproducible evidence |
| `<scenario>_uart.log` | Raw USART2 telemetry plus `ACK`/`ERR` reply lines and 1 Hz `$CAN` statistics |
| `<scenario>_telemetry.csv` | Parsed `$EPS` fields (17 columns) |
| `<scenario>_summary.txt` | Tick range, faults, transitions, final sample; `detect` also lists the first sample of each fault |
| `<scenario>_meta.json` | Timestamp, paths, ELF SHA256, wall time |
| `<scenario>_renode_console.log` | Renode console output |

The parser ignores `ACK`/`ERR` and `$CAN` lines, so the CSV stays compatible
with the previous 17-field telemetry format.

## Timer frequency note

The Zazu `STM32F4_Discovery` platform defaults its timer models to 10 MHz.
This project runs TIM3/TIM7 from the 84 MHz APB1 timer clock, so the runner
sets:

```text
sysbus.timer3 Frequency 84000000
sysbus.timer7 Frequency 84000000
```

Without that override the simulated control tick is roughly 119 Hz, not the
intended 1 kHz. The recorded runs use the 84 MHz override and reach about
983-984 control ticks per simulated second. The remaining ~1.6% shortfall is
consistent with the 30 µs `emulation SetGlobalQuantum "0.00003"` setting, not
with the firmware's TIM3 divider. Do not use the Zazu tick count as a
real-time performance measurement.

## Limitations

- The Zazu platform does not model the STM32F4 ADC. The runner uses the
  firmware's default `SIM=1` path, so `adc1`/`adc2` are 0 in telemetry.
  The `detect` scenario uses firmware test stimuli, not real ADC samples.
- Real ADC range/mismatch checks, GPIO/MOTOR_EN timing, current waveforms,
  and IWDG reset behavior still require the STM32F4-DISCOVERY board.
- The steering/motor plant is a reduced-order model in C; it is not a vehicle
  or hardware-in-the-loop test. The controller and plant share one MCU, so
  CPU overload slows both and does not prove real-time behavior.
- The 2.6% current peak in `normal` is a system-level slow transient, not a
  current-loop step overshoot; use a locked-rotor, high-rate step test for
  that metric.
- Keep Zazu results and real-board results separate in the resume.
