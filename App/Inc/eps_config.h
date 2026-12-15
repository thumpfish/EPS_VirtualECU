#ifndef EPS_CONFIG_H
#define EPS_CONFIG_H

/* Control and telemetry rates. */
#define EPS_CONTROL_HZ                1000U
#define EPS_CONTROL_DT_S              (1.0f / (float)EPS_CONTROL_HZ)
#define EPS_TELEMETRY_HZ              50U

/* Dual torque sensor acquisition.
 *
 * The README sensor window is 0.5 V .. 1.65 V .. 2.8 V for
 * -15 Nm .. 0 Nm .. +15 Nm, i.e. (2.8 - 0.5) / 30 = 0.0767 V/Nm.
 * The previous 0.02 V/Nm constant made the firmware read the documented
 * sensor about 3.8x high and latch a range fault at roughly 4 Nm.
 * Verify the real sensor transfer function before board bring-up and
 * adjust this single constant; the Nm-based thresholds below stay valid.
 */
#define EPS_ADC_VREF_V                3.3f
#define EPS_ADC_FULL_SCALE            4095.0f
#define EPS_TORQUE_ZERO_V             1.65f
#define EPS_TORQUE_RANGE_NM           15.0f
#define EPS_TORQUE_SENS_V_PER_NM      ((2.8f - 0.5f) / (2.0f * EPS_TORQUE_RANGE_NM))
#define EPS_TORQUE_MISMATCH_NM        2.0f

/* Motor and power stage. */
#define EPS_ASSIST_MAX_A              20.0f
#define EPS_CURRENT_LIMIT_A           30.0f
#define EPS_MOTOR_R_OHM               0.15f
#define EPS_MOTOR_L_H                 0.0005f
#define EPS_MOTOR_KT_NM_PER_A         0.08f
#define EPS_MOTOR_KE_V_PER_RAD_S      0.08f
#define EPS_SUPPLY_V                  12.0f

/* Reduced-order steering plant used by the virtual ECU. */
#define EPS_PLANT_INERTIA             0.05f
#define EPS_PLANT_DAMPING             0.8f
#define EPS_PLANT_STIFFNESS           6.0f
#define EPS_PLANT_ANGLE_LIMIT_RAD     9.42f
#define EPS_PLANT_TEMP_AMBIENT_C      25.0f
#define EPS_PLANT_TEMP_RISE           0.002f
#define EPS_PLANT_TEMP_COOL           0.02f

/* Diagnostics. */
#define EPS_OVERTEMP_C                100.0f
#define EPS_SPEED_MAX_KMH             200.0f

/* Debounce counts at 1 kHz: range 5 ms, mismatch 10 ms,
 * overcurrent 5 ms, overtemperature 100 ms. */
#define EPS_DEBOUNCE_RANGE            5U
#define EPS_DEBOUNCE_MISMATCH         10U
#define EPS_DEBOUNCE_OVERCURRENT      5U
#define EPS_DEBOUNCE_OVERTEMP         100U

/* Control-loop health: accumulated missed 1 kHz ticks latch a fault. */
#define EPS_CONTROL_OVERRUN_LIMIT     10U

/* Host-command watchdog, only applied while SIM=1. A lost host must not
 * leave the last simulated torque applied forever. */
#define EPS_COMMAND_TIMEOUT_MS        3000U

/* In SIM=0 the first control tick can run before the first ADC DMA
 * completion; hold torque at zero for this grace period instead of
 * diagnosing a false range fault from an all-zero buffer. */
#define EPS_ADC_STARTUP_TIMEOUT_MS    10U

/* Test-only physical stimuli used by FAULT 7..10. They drive the
 * diagnostic inputs through the normal detector instead of setting bits. */
#define EPS_TEST_FORCE_TEMP_C         120.0f
#define EPS_TEST_FORCE_CURRENT_A      35.0f
#define EPS_TEST_FORCE_MISMATCH_NM    5.0f
#define EPS_TEST_FORCE_RANGE_NM       20.0f

/* Current loop. */
#define EPS_PID_KP                    0.02f
#define EPS_PID_KI                    0.6f
#define EPS_PID_KD                    0.0f
#define EPS_PID_FF                    0.0125f

#define EPS_RAD_TO_DEG                57.2957795f

#endif /* EPS_CONFIG_H */
