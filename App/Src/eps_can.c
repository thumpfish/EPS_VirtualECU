#include "eps_can.h"

#include "main.h"

#include "FreeRTOS.h"
#include "task.h"

#include <string.h>

/* 42 MHz APB1 / (1 + 11 + 2) tq / 6 = 500 kbit/s, sample point 85.7 %. */
#define EPS_CAN_PRESCALER    6U
#define EPS_CAN_BS1          CAN_BS1_11TQ
#define EPS_CAN_BS2          CAN_BS2_2TQ
#define EPS_CAN_SJW          CAN_SJW_1TQ

/* A host that stops sending command frames is reported, not latched:
 * the UART SIM watchdog already covers a lost command source. */
#define EPS_CAN_RX_TIMEOUT_MS 500U

static CAN_HandleTypeDef can_handle;
static EpsCanStats stats;
static uint8_t busoff_seen;

void HAL_CAN_MspInit(CAN_HandleTypeDef *can)
{
  GPIO_InitTypeDef gpio = {0};

  if (can->Instance != CAN1)
  {
    return;
  }

  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_CAN1_CLK_ENABLE();

  gpio.Pin = GPIO_PIN_0 | GPIO_PIN_1;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  gpio.Alternate = GPIO_AF9_CAN1;
  HAL_GPIO_Init(GPIOD, &gpio);
}

static uint8_t ConfigureFilter(void)
{
  CAN_FilterTypeDef filter = {0};

  filter.FilterBank = 0U;
  filter.FilterMode = CAN_FILTERMODE_IDMASK;
  filter.FilterScale = CAN_FILTERSCALE_32BIT;
  filter.FilterIdHigh = 0U;
  filter.FilterIdLow = 0U;
  filter.FilterMaskIdHigh = 0U;
  filter.FilterMaskIdLow = 0U;
  filter.FilterFIFOAssignment = CAN_RX_FIFO0;
  filter.FilterActivation = ENABLE;
  filter.SlaveStartFilterBank = 14U;

  return (HAL_CAN_ConfigFilter(&can_handle, &filter) == HAL_OK) ? 1U : 0U;
}

void EpsCan_Init(void)
{
  (void)memset(&stats, 0, sizeof(stats));
  busoff_seen = 0U;

  can_handle.Instance = CAN1;
  can_handle.Init.Prescaler = EPS_CAN_PRESCALER;
  can_handle.Init.Mode = CAN_MODE_NORMAL;
  can_handle.Init.SyncJumpWidth = EPS_CAN_SJW;
  can_handle.Init.TimeSeg1 = EPS_CAN_BS1;
  can_handle.Init.TimeSeg2 = EPS_CAN_BS2;
  can_handle.Init.TimeTriggeredMode = DISABLE;
  can_handle.Init.AutoBusOff = ENABLE;
  can_handle.Init.AutoWakeUp = DISABLE;
  can_handle.Init.AutoRetransmission = ENABLE;
  can_handle.Init.ReceiveFifoLocked = DISABLE;
  can_handle.Init.TransmitFifoPriority = DISABLE;

  /* A missing transceiver or an unmodelled CAN peripheral must never stop
   * the ECU from booting: a failure here only disables the CAN interface. */
  if (HAL_CAN_Init(&can_handle) != HAL_OK)
  {
    stats.ready = 0U;
    return;
  }
  if (ConfigureFilter() == 0U)
  {
    stats.ready = 0U;
    return;
  }
  if (HAL_CAN_Start(&can_handle) != HAL_OK)
  {
    stats.ready = 0U;
    return;
  }

  stats.ready = 1U;
}

static void SendFrame(uint32_t identifier, const uint8_t data[EPS_CAN_DLC])
{
  CAN_TxHeaderTypeDef header = {0};
  uint32_t mailbox = 0U;

  header.StdId = identifier;
  header.ExtId = 0U;
  header.IDE = CAN_ID_STD;
  header.RTR = CAN_RTR_DATA;
  header.DLC = EPS_CAN_DLC;
  header.TransmitGlobalTime = DISABLE;

  if (HAL_CAN_AddTxMessage(&can_handle, &header, (uint8_t *)data, &mailbox) == HAL_OK)
  {
    ++stats.status_tx;
  }
  else
  {
    ++stats.status_tx_error;
  }
}

static void ApplyCommand(const EpsCanCommand *frame, EpsCommand *command)
{
  /* The control task reads these fields at 1 kHz; keep the update short and
   * atomic with respect to a task switch. */
  taskENTER_CRITICAL();
  command->enable_request = frame->enable;
  command->sim_mode = frame->sim_mode;
  command->speed_kmh = (float)frame->speed_kmh;
  command->sim_torque_nm = frame->torque_nm;
  command->command_seen = 1U;
  command->last_command_ms = HAL_GetTick();
  taskEXIT_CRITICAL();
}

static void PollCommands(EpsCommand *command)
{
  CAN_RxHeaderTypeDef header = {0};
  uint8_t data[EPS_CAN_DLC] = {0};
  EpsCanCommand frame;

  while (HAL_CAN_GetRxMessage(&can_handle, CAN_RX_FIFO0, &header, data) == HAL_OK)
  {
    if ((header.IDE != CAN_ID_STD) || (header.StdId != EPS_CAN_COMMAND_ID)
        || (header.RTR != CAN_RTR_DATA))
    {
      continue;
    }

    if (EpsCan_UnpackCommand(data, (uint8_t)header.DLC, &frame) == 0U)
    {
      ++stats.command_rx_bad;
      continue;
    }

    ++stats.command_rx;
    stats.last_rx_ms = HAL_GetTick();
    ApplyCommand(&frame, command);
  }
}

static void CheckBusState(void)
{
  uint8_t busoff = ((can_handle.Instance->ESR & CAN_ESR_BOFF) != 0U) ? 1U : 0U;

  if ((busoff != 0U) && (busoff_seen == 0U))
  {
    ++stats.busoff_events;
  }
  busoff_seen = busoff;
}

static void CheckRxTimeout(void)
{
  static uint8_t was_online;

  if (stats.command_rx == 0U)
  {
    return;
  }

  if ((HAL_GetTick() - stats.last_rx_ms) > EPS_CAN_RX_TIMEOUT_MS)
  {
    if (was_online != 0U)
    {
      ++stats.command_timeouts;
      was_online = 0U;
    }
  }
  else
  {
    was_online = 1U;
  }
}

void EpsCan_Service(const EpsState *state, EpsCommand *command)
{
  uint8_t payload[EPS_CAN_DLC];

  if ((stats.ready == 0U) || (state == NULL) || (command == NULL))
  {
    return;
  }

  EpsCan_PackStatus1(state, payload);
  SendFrame(EPS_CAN_STATUS1_ID, payload);

  EpsCan_PackStatus2(state, payload);
  SendFrame(EPS_CAN_STATUS2_ID, payload);

  PollCommands(command);
  CheckBusState();
  CheckRxTimeout();
}

const EpsCanStats *EpsCan_GetStats(void)
{
  return &stats;
}
