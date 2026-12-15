"""Host-side regression checks for the EPS control/plant model.

This mirrors the fixed-point-free C model in App/Src. It is intentionally
dependency-free so it can run on a fresh Windows/Python install.
"""

import math
import unittest

DT = 0.001
J = 0.05
B = 0.8
K = 6.0
R = 0.15
L = 0.0005
KT = 0.08
KE = 0.08
V = 12.0
KP = 0.02
KI = 0.6
FF = 0.0125
MAX_CURRENT = 30.0

VREF = 3.3
ADC_FULL_SCALE = 4095.0
TORQUE_ZERO_V = 1.65
TORQUE_RANGE_NM = 15.0
# Must match EPS_TORQUE_SENS_V_PER_NM in App/Inc/eps_config.h.
TORQUE_SENS_V_PER_NM = (2.8 - 0.5) / (2.0 * TORQUE_RANGE_NM)


def clamp(value, minimum, maximum):
    return max(minimum, min(maximum, value))


def voltage_to_torque(voltage):
    return (voltage - TORQUE_ZERO_V) / TORQUE_SENS_V_PER_NM


def adc_to_torque(raw):
    return voltage_to_torque(raw * VREF / ADC_FULL_SCALE)


def assist_map(torque_nm, speed_kmh):
    points = [(0.0, 0.0), (1.0, 2.0), (3.0, 6.0), (8.0, 14.0), (15.0, 20.0)]
    torque = clamp(torque_nm, -15.0, 15.0)
    speed = clamp(speed_kmh, 0.0, 120.0)
    magnitude = abs(torque)
    base = points[-1][1]
    for index in range(1, len(points)):
        if magnitude <= points[index][0]:
            t0, c0 = points[index - 1]
            t1, c1 = points[index]
            base = c0 + ((magnitude - t0) / (t1 - t0)) * (c1 - c0)
            break
    sign = -1.0 if torque < 0.0 else 1.0
    return clamp(sign * base * (1.0 - 0.55 * speed / 120.0), -20.0, 20.0)


def simulate(torque_nm, speed_kmh, seconds=2.0, enabled=True):
    angle = 0.0
    omega = 0.0
    current = 0.0
    integral = 0.0
    previous_measurement = 0.0
    peak_current = 0.0
    target = assist_map(torque_nm, speed_kmh) if enabled else 0.0

    for _ in range(int(seconds / DT)):
        error = target - current
        feed_forward = target * FF
        proportional = KP * error
        unsaturated = feed_forward + proportional + integral

        if ((unsaturated < 1.0 and unsaturated > -1.0)
                or (unsaturated >= 1.0 and error < 0.0)
                or (unsaturated <= -1.0 and error > 0.0)):
            integral = clamp(integral + KI * error * DT, -1.0, 1.0)

        duty = clamp(feed_forward + proportional + integral, -1.0, 1.0)
        voltage = duty * V
        slope = (voltage - R * current - KE * omega) / L
        current = clamp(current + slope * DT, -32.0, 32.0)
        peak_current = max(peak_current, abs(current))

        motor_torque = KT * current
        acceleration = (torque_nm + motor_torque - B * omega - K * angle) / J
        omega += acceleration * DT
        angle += omega * DT

    return {
        "angle_deg": math.degrees(angle),
        "current_a": current,
        "peak_current_a": peak_current,
        "target_current_a": target,
    }


class EpsModelTests(unittest.TestCase):
    def test_assist_map_is_zero_at_zero_torque(self):
        self.assertAlmostEqual(assist_map(0.0, 0.0), 0.0)
        self.assertAlmostEqual(assist_map(0.0, 120.0), 0.0)

    def test_assist_map_is_symmetric_and_monotonic(self):
        positive = [assist_map(t, 0.0) for t in (1.0, 3.0, 8.0, 15.0)]
        negative = [assist_map(-t, 0.0) for t in (1.0, 3.0, 8.0, 15.0)]
        self.assertEqual(positive, [abs(v) for v in negative])
        self.assertEqual(positive, sorted(positive))

    def test_speed_derates_assist(self):
        self.assertGreater(assist_map(5.0, 0.0), assist_map(5.0, 120.0))

    def test_current_loop_tracks_target_without_overcurrent(self):
        result = simulate(5.0, 40.0, seconds=2.0)
        self.assertLess(abs(result["current_a"] - result["target_current_a"]), 0.5)
        self.assertLess(result["peak_current_a"], MAX_CURRENT)
        self.assertGreater(result["angle_deg"], 30.0)

    def test_disable_ramps_current_to_zero(self):
        result = simulate(5.0, 40.0, seconds=1.0, enabled=False)
        self.assertLess(abs(result["current_a"]), 0.01)
        self.assertAlmostEqual(result["target_current_a"], 0.0)

    def test_torque_sensor_mapping_matches_documented_window(self):
        # README: 0.5 V = -15 Nm, 1.65 V = 0 Nm, 2.8 V = +15 Nm.
        self.assertAlmostEqual(voltage_to_torque(0.5), -TORQUE_RANGE_NM, places=6)
        self.assertAlmostEqual(voltage_to_torque(1.65), 0.0, places=6)
        self.assertAlmostEqual(voltage_to_torque(2.8), TORQUE_RANGE_NM, places=6)
        # A disconnected input (0 V) must read outside the range.
        self.assertLess(voltage_to_torque(0.0), -TORQUE_RANGE_NM - 0.5)

    def test_torque_sensor_resolution_is_sub_0_02_nm(self):
        one_lsb_nm = (VREF / ADC_FULL_SCALE) / TORQUE_SENS_V_PER_NM
        self.assertLess(one_lsb_nm, 0.02)
        self.assertGreater(adc_to_torque(2048), 0.0)
        self.assertLess(adc_to_torque(2048), 0.02)


if __name__ == "__main__":
    unittest.main(verbosity=2)
