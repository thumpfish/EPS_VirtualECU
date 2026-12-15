#ifndef EPS_PLANT_H
#define EPS_PLANT_H

typedef struct
{
  float angle_rad;
  float omega_rad_s;
  float current_a;
  float temperature_c;
  float supply_v;
} EpsPlant;

void EpsPlant_Init(EpsPlant *plant);
void EpsPlant_Step(EpsPlant *plant, float driver_torque_nm, float duty, float dt_s);

#endif /* EPS_PLANT_H */
