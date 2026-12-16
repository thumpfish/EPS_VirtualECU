#ifndef EPS_CAN_CODEC_H
#define EPS_CAN_CODEC_H

#include <stdint.h>

#include "eps_types.h"

/* Classic-CAN payload layout, all values little endian.
 *
 * 0x180 EPS_Status1 (period 20 ms)
 *   [0..1] torque       int16, 0.001 Nm
 *   [2..3] angle        int16, 0.1 deg
 *   [4..5] current      int16, 0.001 A
 *   [6]    temperature  int8,  1 degC
 *   [7]    CRC-8/SAE-J1850 over [0..6]
 *
 * 0x181 EPS_Status2 (period 20 ms)
 *   [0..1] fault bits   uint16
 *   [2]    flags        bit0 enabled, bit1 sim mode
 *   [3..4] duty         int16, 0.1 %
 *   [5]    speed        uint8, 1 km/h
 *   [6]    live counter low byte of control_ticks
 *   [7]    CRC-8/SAE-J1850 over [0..6]
 *
 * 0x200 EPS_Command (from the bench host / HIL)
 *   [0]    enable       0/1
 *   [1]    sim mode     0/1
 *   [2]    speed        uint8, 1 km/h (0..200)
 *   [3..4] torque       int16, 0.01 Nm (-15.00..+15.00 Nm)
 *   [5]    counter      byte, echoed by the sender
 *   [6]    reserved     must be 0
 *   [7]    CRC-8/SAE-J1850 over [0..6]
 */

#define EPS_CAN_DLC                8U
#define EPS_CAN_STATUS1_ID         0x180U
#define EPS_CAN_STATUS2_ID         0x181U
#define EPS_CAN_COMMAND_ID         0x200U

#define EPS_CAN_TORQUE_LSB_NM      0.001f
#define EPS_CAN_ANGLE_LSB_DEG      0.1f
#define EPS_CAN_CURRENT_LSB_A      0.001f
#define EPS_CAN_DUTY_LSB_PERCENT   0.1f
#define EPS_CAN_CMD_TORQUE_LSB_NM  0.01f
#define EPS_CAN_CMD_TORQUE_LIMIT_NM 15.0f
#define EPS_CAN_CMD_SPEED_LIMIT_KMH 200U

typedef struct
{
  uint8_t enable;
  uint8_t sim_mode;
  uint8_t speed_kmh;
  float torque_nm;
  uint8_t counter;
} EpsCanCommand;

uint8_t EpsCan_Crc8(const uint8_t *data, uint8_t length);
void EpsCan_PackStatus1(const EpsState *state, uint8_t data[EPS_CAN_DLC]);
void EpsCan_PackStatus2(const EpsState *state, uint8_t data[EPS_CAN_DLC]);
uint8_t EpsCan_UnpackCommand(const uint8_t *data, uint8_t dlc,
                             EpsCanCommand *command);

#endif /* EPS_CAN_CODEC_H */
