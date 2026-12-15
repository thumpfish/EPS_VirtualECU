#include "eps_plant.h"
#include "eps_config.h"

#include <math.h>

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

void EpsPlant_Init(EpsPlant *plant)
{
  plant->angle_rad = 0.0f;
  plant->omega_rad_s = 0.0f;
  plant->current_a = 0.0f;
  plant->temperature_c = EPS_PLANT_TEMP_AMBIENT_C;
  plant->supply_v = EPS_SUPPLY_V;
}

void EpsPlant_Step(EpsPlant *plant, float driver_torque_nm, float duty, float dt_s)
{
  float duty_clamped;
  float voltage;
  float back_emf;
  float current_slope;

  if ((isfinite(driver_torque_nm) == 0) || (isfinite(duty) == 0)
      || (isfinite(dt_s) == 0) || (dt_s <= 0.0f))
  {
    return;
  }

  duty_clamped = ClampFloat(duty, -1.0f, 1.0f);
  voltage = duty_clamped * plant->supply_v;
  back_emf = EPS_MOTOR_KE_V_PER_RAD_S * plant->omega_rad_s;
  current_slope = (voltage - (EPS_MOTOR_R_OHM * plant->current_a) - back_emf)
                  / EPS_MOTOR_L_H;

  plant->current_a += current_slope * dt_s;
  plant->current_a = ClampFloat(plant->current_a,
                                -(EPS_CURRENT_LIMIT_A + 2.0f),
                                (EPS_CURRENT_LIMIT_A + 2.0f));

  {
    float motor_torque = EPS_MOTOR_KT_NM_PER_A * plant->current_a;
    float acceleration = (driver_torque_nm + motor_torque
                          - (EPS_PLANT_DAMPING * plant->omega_rad_s)
                          - (EPS_PLANT_STIFFNESS * plant->angle_rad))
                         / EPS_PLANT_INERTIA;

    plant->omega_rad_s += acceleration * dt_s;
    plant->angle_rad += plant->omega_rad_s * dt_s;
  }

  if (plant->angle_rad > EPS_PLANT_ANGLE_LIMIT_RAD)
  {
    plant->angle_rad = EPS_PLANT_ANGLE_LIMIT_RAD;
    if (plant->omega_rad_s > 0.0f)
    {
      plant->omega_rad_s = 0.0f;
    }
  }
  else if (plant->angle_rad < -EPS_PLANT_ANGLE_LIMIT_RAD)
  {
    plant->angle_rad = -EPS_PLANT_ANGLE_LIMIT_RAD;
    if (plant->omega_rad_s < 0.0f)
    {
      plant->omega_rad_s = 0.0f;
    }
  }

  {
    float heating = plant->current_a * plant->current_a * EPS_PLANT_TEMP_RISE;
    float cooling = (plant->temperature_c - EPS_PLANT_TEMP_AMBIENT_C)
                    * EPS_PLANT_TEMP_COOL;
    plant->temperature_c += (heating - cooling) * dt_s;
    if (plant->temperature_c < EPS_PLANT_TEMP_AMBIENT_C)
    {
      plant->temperature_c = EPS_PLANT_TEMP_AMBIENT_C;
    }
  }
}
