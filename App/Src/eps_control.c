#include "eps_control.h"
#include "eps_config.h"

#include <math.h>
#include <stddef.h>

static float ClampFloat(float value, float minimum, float maximum)
{
  if (value < minimum)
  {
    return minimum;
  }
  if (value > maximum)
  {
    return maximum;
  }
  return value;
}

static float AssistBaseCurrent(float torque_abs_nm)
{
  static const float torque_points[] = {0.0f, 1.0f, 3.0f, 8.0f, 15.0f};
  static const float current_points[] = {0.0f, 2.0f, 6.0f, 14.0f, 20.0f};
  const uint32_t point_count = sizeof(torque_points) / sizeof(torque_points[0]);

  if (torque_abs_nm <= torque_points[0])
  {
    return 0.0f;
  }
  if (torque_abs_nm >= torque_points[point_count - 1U])
  {
    return current_points[point_count - 1U];
  }

  for (uint32_t i = 1U; i < point_count; ++i)
  {
    if (torque_abs_nm <= torque_points[i])
    {
      float span_torque = torque_points[i] - torque_points[i - 1U];
      float span_current = current_points[i] - current_points[i - 1U];
      float ratio = (torque_abs_nm - torque_points[i - 1U]) / span_torque;
      return current_points[i - 1U] + (ratio * span_current);
    }
  }

  return 0.0f;
}

void EpsControl_Init(EpsControl *control)
{
  control->integral = 0.0f;
  control->previous_measurement = 0.0f;
  control->duty = 0.0f;
}

float EpsControl_AssistMap(float torque_nm, float speed_kmh)
{
  float torque_limited;
  float speed_limited;
  float speed_factor;
  float base_current;
  float sign;

  if ((isfinite(torque_nm) == 0) || (isfinite(speed_kmh) == 0))
  {
    return 0.0f;
  }

  torque_limited = ClampFloat(torque_nm, -EPS_TORQUE_RANGE_NM, EPS_TORQUE_RANGE_NM);
  speed_limited = ClampFloat(speed_kmh, 0.0f, 120.0f);
  speed_factor = 1.0f - (0.55f * (speed_limited / 120.0f));
  base_current = AssistBaseCurrent(fabsf(torque_limited));
  sign = (torque_limited < 0.0f) ? -1.0f : 1.0f;

  return ClampFloat(sign * base_current * speed_factor,
                    -EPS_ASSIST_MAX_A,
                    EPS_ASSIST_MAX_A);
}

float EpsControl_Step(EpsControl *control, float target_current_a,
                      float measured_current_a, float dt_s, uint8_t enabled)
{
  float error;
  float feed_forward;
  float proportional;
  float derivative;
  float unsaturated;
  float output;

  if ((isfinite(target_current_a) == 0) || (isfinite(measured_current_a) == 0)
      || (isfinite(dt_s) == 0) || (dt_s <= 0.0f))
  {
    control->integral = 0.0f;
    control->duty = 0.0f;
    return 0.0f;
  }

  if (!enabled)
  {
    control->integral = 0.0f;
    control->previous_measurement = measured_current_a;
    control->duty = 0.0f;
    return 0.0f;
  }

  error = target_current_a - measured_current_a;
  feed_forward = target_current_a * EPS_PID_FF;
  proportional = EPS_PID_KP * error;
  derivative = 0.0f;

  if (EPS_PID_KD > 0.0f && dt_s > 0.0f)
  {
    derivative = -EPS_PID_KD
                 * ((measured_current_a - control->previous_measurement) / dt_s);
  }

  unsaturated = feed_forward + proportional + control->integral + derivative;

  if (((unsaturated < 1.0f) && (unsaturated > -1.0f))
      || ((unsaturated >= 1.0f) && (error < 0.0f))
      || ((unsaturated <= -1.0f) && (error > 0.0f)))
  {
    control->integral += EPS_PID_KI * error * dt_s;
    control->integral = ClampFloat(control->integral, -1.0f, 1.0f);
  }

  output = feed_forward + proportional + control->integral + derivative;
  output = ClampFloat(output, -1.0f, 1.0f);

  control->duty = output;
  control->previous_measurement = measured_current_a;
  return output;
}
