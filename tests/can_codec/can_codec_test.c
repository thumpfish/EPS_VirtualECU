/* Host-side regression test for App/Src/eps_can_codec.c.
 *
 * This file deliberately has no HAL dependency: it compiles with a native
 * compiler (cc/gcc) and runs in CI, so the frame layout and the CRC are
 * verified on every push without an STM32 board.
 */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "eps_can_codec.h"

static int failures;

#define CHECK(condition)                                              \
  do                                                                  \
  {                                                                   \
    if (!(condition))                                                 \
    {                                                                 \
      printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);     \
      ++failures;                                                     \
    }                                                                 \
  } while (0)

#define CHECK_BYTE(frame, index, expected)                            \
  do                                                                  \
  {                                                                   \
    unsigned int actual = (unsigned int)(frame)[index];               \
    unsigned int want = (unsigned int)(expected);                     \
    if (actual != want)                                               \
    {                                                                 \
      printf("FAIL %s:%d: byte[%u] = 0x%02X, expected 0x%02X\n",      \
             __FILE__, __LINE__, (unsigned int)(index), actual, want);\
      ++failures;                                                     \
    }                                                                 \
  } while (0)

static void TestCrcKnownVector(void)
{
  static const uint8_t text[] = "123456789";
  CHECK(EpsCan_Crc8(text, (uint8_t)(sizeof(text) - 1U)) == 0x4BU);
  CHECK(EpsCan_Crc8(NULL, 0U) == 0U);
}

static void TestStatus1Layout(void)
{
  EpsState state;
  uint8_t frame[EPS_CAN_DLC];

  memset(&state, 0, sizeof(state));
  state.torque_nm = 5.0f;
  state.angle_deg = 53.49f;   /* -> 535 x 0.1 deg */
  state.actual_current_a = 7.513f;
  state.temperature_c = 25.2f;

  EpsCan_PackStatus1(&state, frame);
  CHECK_BYTE(frame, 0, 0x88); /* 5000 mNm, little endian */
  CHECK_BYTE(frame, 1, 0x13);
  CHECK_BYTE(frame, 2, 0x17); /* 534.9 -> 535 x 0.1 deg */
  CHECK_BYTE(frame, 3, 0x02);
  CHECK_BYTE(frame, 4, 0x59); /* 7513 mA */
  CHECK_BYTE(frame, 5, 0x1D);
  CHECK_BYTE(frame, 6, 25);
  CHECK(frame[7] == EpsCan_Crc8(frame, 7U));
}

static void TestStatus1NegativeAndClamp(void)
{
  EpsState state;
  uint8_t frame[EPS_CAN_DLC];

  memset(&state, 0, sizeof(state));
  state.torque_nm = -5.0f;
  EpsCan_PackStatus1(&state, frame);
  CHECK_BYTE(frame, 0, 0x78); /* -5000 = 0xEC78 */
  CHECK_BYTE(frame, 1, 0xEC);

  state.torque_nm = 100.0f; /* clamps to 32.0 Nm = 32000 */
  EpsCan_PackStatus1(&state, frame);
  CHECK_BYTE(frame, 0, 0x00);
  CHECK_BYTE(frame, 1, 0x7D);

  state.torque_nm = NAN;
  state.actual_current_a = INFINITY;
  EpsCan_PackStatus1(&state, frame);
  CHECK_BYTE(frame, 0, 0x00);
  CHECK_BYTE(frame, 1, 0x00);
  CHECK_BYTE(frame, 4, 0x00);
  CHECK_BYTE(frame, 5, 0x00);
  CHECK(frame[7] == EpsCan_Crc8(frame, 7U));
}

static void TestStatus2Layout(void)
{
  EpsState state;
  uint8_t frame[EPS_CAN_DLC];

  memset(&state, 0, sizeof(state));
  state.faults = 0x0008U;
  state.enabled = 1U;
  state.sim_mode = 0U;
  state.duty = 0.094f;      /* 94 x 0.1 % */
  state.speed_kmh = 40.0f;
  state.control_ticks = 0x1234U;

  EpsCan_PackStatus2(&state, frame);
  CHECK_BYTE(frame, 0, 0x08); /* fault bit 3, overtemp */
  CHECK_BYTE(frame, 1, 0x00);
  CHECK_BYTE(frame, 2, 0x01); /* enabled, no SIM */
  CHECK_BYTE(frame, 3, 0x5E); /* 94 */
  CHECK_BYTE(frame, 4, 0x00);
  CHECK_BYTE(frame, 5, 40);
  CHECK_BYTE(frame, 6, 0x34);
  CHECK(frame[7] == EpsCan_Crc8(frame, 7U));

  state.enabled = 0U;
  state.sim_mode = 1U;
  EpsCan_PackStatus2(&state, frame);
  CHECK_BYTE(frame, 2, 0x02);
}

static void BuildCommand(uint8_t frame[EPS_CAN_DLC], uint8_t enable,
                         uint8_t sim, uint8_t speed, int16_t torque_raw,
                         uint8_t counter)
{
  memset(frame, 0, EPS_CAN_DLC);
  frame[0] = enable;
  frame[1] = sim;
  frame[2] = speed;
  frame[3] = (uint8_t)((uint16_t)torque_raw & 0xFFU);
  frame[4] = (uint8_t)(((uint16_t)torque_raw >> 8U) & 0xFFU);
  frame[5] = counter;
  frame[6] = 0U;
  frame[7] = EpsCan_Crc8(frame, 7U);
}

static void TestCommandRoundTrip(void)
{
  uint8_t frame[EPS_CAN_DLC];
  EpsCanCommand command;

  BuildCommand(frame, 1U, 1U, 80U, -500, 7U);
  memset(&command, 0, sizeof(command));
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 1U);
  CHECK(command.enable == 1U);
  CHECK(command.sim_mode == 1U);
  CHECK(command.speed_kmh == 80U);
  CHECK(fabsf(command.torque_nm + 5.0f) < 0.001f);
  CHECK(command.counter == 7U);

  BuildCommand(frame, 0U, 0U, 0U, 1500, 0U); /* +15.00 Nm, limit */
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 1U);
  CHECK(fabsf(command.torque_nm - 15.0f) < 0.001f);
}

static void TestCommandRejects(void)
{
  uint8_t frame[EPS_CAN_DLC];
  EpsCanCommand command;

  BuildCommand(frame, 1U, 0U, 40U, 500, 1U);
  frame[7] ^= 0x55U;
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 0U);

  BuildCommand(frame, 1U, 0U, 40U, 500, 1U);
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC - 1U, &command) == 0U);

  BuildCommand(frame, 2U, 0U, 40U, 500, 1U);
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 0U);

  BuildCommand(frame, 1U, 2U, 40U, 500, 1U);
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 0U);

  BuildCommand(frame, 1U, 0U, 40U, 500, 1U);
  frame[6] = 1U; /* reserved byte must be zero */
  frame[7] = EpsCan_Crc8(frame, 7U);
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 0U);

  BuildCommand(frame, 1U, 0U, 201U, 500, 1U);
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 0U);

  BuildCommand(frame, 1U, 0U, 40U, 1501, 1U); /* 15.01 Nm */
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 0U);

  BuildCommand(frame, 1U, 0U, 40U, -1501, 1U);
  CHECK(EpsCan_UnpackCommand(frame, EPS_CAN_DLC, &command) == 0U);
}

static void TestSingleBitFlipsRejected(void)
{
  uint8_t frame[EPS_CAN_DLC];
  EpsCanCommand command;

  BuildCommand(frame, 1U, 0U, 60U, 250, 9U);
  for (unsigned int byte = 0U; byte < (EPS_CAN_DLC - 1U); ++byte)
  {
    for (unsigned int bit = 0U; bit < 8U; ++bit)
    {
      uint8_t corrupted[EPS_CAN_DLC];
      memcpy(corrupted, frame, sizeof(corrupted));
      corrupted[byte] ^= (uint8_t)(1U << bit);
      CHECK(EpsCan_UnpackCommand(corrupted, EPS_CAN_DLC, &command) == 0U);
    }
  }
}

int main(void)
{
  TestCrcKnownVector();
  TestStatus1Layout();
  TestStatus1NegativeAndClamp();
  TestStatus2Layout();
  TestCommandRoundTrip();
  TestCommandRejects();
  TestSingleBitFlipsRejected();

  if (failures != 0)
  {
    printf("%d CAN codec check(s) failed\n", failures);
    return 1;
  }
  printf("CAN codec checks passed\n");
  return 0;
}
