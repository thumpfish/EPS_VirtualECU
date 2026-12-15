#ifndef EPS_TYPES_H
#define EPS_TYPES_H

#include <stdint.h>

typedef struct
{
  float torque1_nm;
  float torque2_nm;
  float torque_nm;
  float angle_deg;
  float speed_kmh;
  float target_current_a;
  float actual_current_a;
  float duty;
  float temperature_c;
  float sim_torque_nm;
  uint16_t adc_raw1;
  uint16_t adc_raw2;
  uint32_t faults;
  uint32_t control_ticks;
  uint8_t enabled;
  uint8_t sim_mode;
} EpsState;

typedef struct
{
  float speed_kmh;
  float sim_torque_nm;
  uint32_t last_command_ms;
  uint8_t sim_mode;
  uint8_t enable_request;
  uint8_t clear_faults;
  uint8_t inject_fault;
  uint8_t force_condition;
  uint8_t command_seen;
} EpsCommand;

#endif /* EPS_TYPES_H */
