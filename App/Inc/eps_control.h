#ifndef EPS_CONTROL_H
#define EPS_CONTROL_H

#include <stdint.h>

typedef struct
{
  float integral;
  float previous_measurement;
  float duty;
} EpsControl;

void EpsControl_Init(EpsControl *control);
float EpsControl_AssistMap(float torque_nm, float speed_kmh);
float EpsControl_Step(EpsControl *control, float target_current_a,
                      float measured_current_a, float dt_s, uint8_t enabled);

#endif /* EPS_CONTROL_H */
