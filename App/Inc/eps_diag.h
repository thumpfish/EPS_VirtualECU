#ifndef EPS_DIAG_H
#define EPS_DIAG_H

#include <stdint.h>

#define EPS_FAULT_SENSOR_RANGE      (1UL << 0)
#define EPS_FAULT_SENSOR_MISMATCH   (1UL << 1)
#define EPS_FAULT_OVERCURRENT       (1UL << 2)
#define EPS_FAULT_OVERTEMP          (1UL << 3)
#define EPS_FAULT_CONTROL_TIMEOUT   (1UL << 4)
#define EPS_FAULT_INJECTED          (1UL << 5)
#define EPS_FAULT_INVALID_DATA      (1UL << 6)
#define EPS_FAULT_COMM_TIMEOUT      (1UL << 7)

typedef struct
{
  uint32_t faults;
  uint16_t range_count;
  uint16_t mismatch_count;
  uint16_t overcurrent_count;
  uint16_t overtemp_count;
  uint8_t enabled;
} EpsDiag;

void EpsDiag_Init(EpsDiag *diag);
void EpsDiag_Clear(EpsDiag *diag);
void EpsDiag_Inject(EpsDiag *diag, uint8_t code);
void EpsDiag_Step(EpsDiag *diag, float torque1_nm, float torque2_nm,
                  float current_a, float temperature_c, uint8_t enable_request);
uint8_t EpsDiag_CanAssist(const EpsDiag *diag);

#endif /* EPS_DIAG_H */
