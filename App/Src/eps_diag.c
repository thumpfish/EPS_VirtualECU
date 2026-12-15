#include "eps_diag.h"
#include "eps_config.h"

#include <math.h>

static void LatchCondition(uint32_t *faults, uint16_t *count,
                           uint16_t threshold, uint8_t condition,
                           uint32_t fault_bit)
{
  if (condition != 0U)
  {
    if (*count < threshold)
    {
      ++(*count);
    }
    if (*count >= threshold)
    {
      *faults |= fault_bit;
    }
  }
  else
  {
    *count = 0U;
  }
}

void EpsDiag_Init(EpsDiag *diag)
{
  EpsDiag_Clear(diag);
}

void EpsDiag_Clear(EpsDiag *diag)
{
  diag->faults = 0U;
  diag->range_count = 0U;
  diag->mismatch_count = 0U;
  diag->overcurrent_count = 0U;
  diag->overtemp_count = 0U;
  diag->enabled = 0U;
}

void EpsDiag_Inject(EpsDiag *diag, uint8_t code)
{
  switch (code)
  {
    case 1U:
      diag->faults |= EPS_FAULT_OVERTEMP;
      break;
    case 2U:
      diag->faults |= EPS_FAULT_OVERCURRENT;
      break;
    case 3U:
      diag->faults |= EPS_FAULT_SENSOR_MISMATCH;
      break;
    case 4U:
      diag->faults |= EPS_FAULT_CONTROL_TIMEOUT;
      break;
    case 5U:
      diag->faults |= EPS_FAULT_COMM_TIMEOUT;
      break;
    case 6U:
      diag->faults |= EPS_FAULT_INVALID_DATA;
      break;
    default:
      diag->faults |= EPS_FAULT_INJECTED;
      break;
  }
}

void EpsDiag_Step(EpsDiag *diag, float torque1_nm, float torque2_nm,
                  float current_a, float temperature_c, uint8_t enable_request)
{
  uint8_t range_condition;
  uint8_t mismatch_condition;
  uint8_t overcurrent_condition;
  uint8_t overtemp_condition;

  if ((isfinite(torque1_nm) == 0) || (isfinite(torque2_nm) == 0)
      || (isfinite(current_a) == 0) || (isfinite(temperature_c) == 0))
  {
    diag->faults |= EPS_FAULT_INVALID_DATA;
    diag->enabled = 0U;
    return;
  }

  range_condition = ((fabsf(torque1_nm) > (EPS_TORQUE_RANGE_NM + 0.5f))
                     || (fabsf(torque2_nm) > (EPS_TORQUE_RANGE_NM + 0.5f)))
                      ? 1U : 0U;
  mismatch_condition = (fabsf(torque1_nm - torque2_nm) > EPS_TORQUE_MISMATCH_NM)
                         ? 1U : 0U;
  overcurrent_condition = (fabsf(current_a) > EPS_CURRENT_LIMIT_A) ? 1U : 0U;
  overtemp_condition = (temperature_c > EPS_OVERTEMP_C) ? 1U : 0U;

  LatchCondition(&diag->faults, &diag->range_count, EPS_DEBOUNCE_RANGE,
                 range_condition, EPS_FAULT_SENSOR_RANGE);
  LatchCondition(&diag->faults, &diag->mismatch_count, EPS_DEBOUNCE_MISMATCH,
                 mismatch_condition, EPS_FAULT_SENSOR_MISMATCH);
  LatchCondition(&diag->faults, &diag->overcurrent_count, EPS_DEBOUNCE_OVERCURRENT,
                 overcurrent_condition, EPS_FAULT_OVERCURRENT);
  LatchCondition(&diag->faults, &diag->overtemp_count, EPS_DEBOUNCE_OVERTEMP,
                 overtemp_condition, EPS_FAULT_OVERTEMP);

  if (diag->faults != 0U)
  {
    diag->enabled = 0U;
  }
  else
  {
    diag->enabled = (enable_request != 0U) ? 1U : 0U;
  }
}

uint8_t EpsDiag_CanAssist(const EpsDiag *diag)
{
  return ((diag->enabled != 0U) && (diag->faults == 0U)) ? 1U : 0U;
}
