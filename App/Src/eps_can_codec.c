#include "eps_can_codec.h"

#include <math.h>
#include <stddef.h>

/* CRC-8/SAE-J1850: poly 0x1D, init 0xFF, xorout 0xFF, no reflection.
 * Check value for "123456789" is 0x4B (covered by the host unit test). */
uint8_t EpsCan_Crc8(const uint8_t *data, uint8_t length)
{
  uint8_t crc = 0xFFU;

  if (data == NULL)
  {
    return 0U;
  }

  for (uint8_t index = 0U; index < length; ++index)
  {
    crc ^= data[index];
    for (uint8_t bit = 0U; bit < 8U; ++bit)
    {
      crc = ((crc & 0x80U) != 0U) ? (uint8_t)((crc << 1U) ^ 0x1DU)
                                  : (uint8_t)(crc << 1U);
    }
  }

  return (uint8_t)(crc ^ 0xFFU);
}

static float SafeValue(float value)
{
  return (isfinite(value) != 0) ? value : 0.0f;
}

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

static int32_t RoundToInt32(float value)
{
  return (value >= 0.0f) ? (int32_t)(value + 0.5f) : (int32_t)(value - 0.5f);
}

static int16_t ToInt16(float value, float minimum, float maximum)
{
  return (int16_t)RoundToInt32(ClampFloat(SafeValue(value), minimum, maximum));
}

static void PutUint16(uint8_t *data, uint16_t value)
{
  data[0] = (uint8_t)(value & 0xFFU);
  data[1] = (uint8_t)((value >> 8U) & 0xFFU);
}

static uint16_t GetUint16(const uint8_t *data)
{
  return (uint16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8U));
}

void EpsCan_PackStatus1(const EpsState *state, uint8_t data[EPS_CAN_DLC])
{
  if ((state == NULL) || (data == NULL))
  {
    return;
  }

  PutUint16(&data[0], (uint16_t)ToInt16(state->torque_nm / EPS_CAN_TORQUE_LSB_NM,
                                        -32000.0f, 32000.0f));
  PutUint16(&data[2], (uint16_t)ToInt16(state->angle_deg / EPS_CAN_ANGLE_LSB_DEG,
                                        -32000.0f, 32000.0f));
  PutUint16(&data[4], (uint16_t)ToInt16(state->actual_current_a / EPS_CAN_CURRENT_LSB_A,
                                        -32000.0f, 32000.0f));
  data[6] = (uint8_t)(int8_t)RoundToInt32(ClampFloat(SafeValue(state->temperature_c),
                                                     -40.0f, 125.0f));
  data[7] = EpsCan_Crc8(data, 7U);
}

void EpsCan_PackStatus2(const EpsState *state, uint8_t data[EPS_CAN_DLC])
{
  if ((state == NULL) || (data == NULL))
  {
    return;
  }

  PutUint16(&data[0], (uint16_t)(state->faults & 0xFFFFU));

  data[2] = 0U;
  if (state->enabled != 0U)
  {
    data[2] |= 0x01U;
  }
  if (state->sim_mode != 0U)
  {
    data[2] |= 0x02U;
  }

  PutUint16(&data[3], (uint16_t)ToInt16(state->duty / (EPS_CAN_DUTY_LSB_PERCENT / 100.0f),
                                        -1000.0f, 1000.0f));
  data[5] = (uint8_t)((state->speed_kmh < 0.0f)
                        ? 0U
                        : (uint8_t)ClampFloat(state->speed_kmh, 0.0f, 255.0f));
  data[6] = (uint8_t)(state->control_ticks & 0xFFU);
  data[7] = EpsCan_Crc8(data, 7U);
}

uint8_t EpsCan_UnpackCommand(const uint8_t *data, uint8_t dlc,
                             EpsCanCommand *command)
{
  int16_t torque_raw;

  if ((data == NULL) || (command == NULL) || (dlc != EPS_CAN_DLC))
  {
    return 0U;
  }
  if (EpsCan_Crc8(data, 7U) != data[7])
  {
    return 0U;
  }
  if ((data[0] > 1U) || (data[1] > 1U)
      || (data[2] > EPS_CAN_CMD_SPEED_LIMIT_KMH) || (data[6] != 0U))
  {
    return 0U;
  }

  torque_raw = (int16_t)GetUint16(&data[3]);
  if ((float)torque_raw
      > (EPS_CAN_CMD_TORQUE_LIMIT_NM / EPS_CAN_CMD_TORQUE_LSB_NM)
      || (float)torque_raw
         < (-EPS_CAN_CMD_TORQUE_LIMIT_NM / EPS_CAN_CMD_TORQUE_LSB_NM))
  {
    return 0U;
  }

  command->enable = data[0];
  command->sim_mode = data[1];
  command->speed_kmh = data[2];
  command->torque_nm = (float)torque_raw * EPS_CAN_CMD_TORQUE_LSB_NM;
  command->counter = data[5];
  return 1U;
}
