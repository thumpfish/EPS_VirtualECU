#include "eps_transport.h"
#include "eps_config.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern UART_HandleTypeDef huart2;

#define EPS_RX_RING_SIZE 128U
#define EPS_LINE_SIZE    64U
#define EPS_REPLY_SIZE   32U

static volatile uint8_t rx_ring[EPS_RX_RING_SIZE];
static volatile uint16_t rx_head;
static volatile uint16_t rx_tail;
static uint8_t rx_byte;

static char line_buffer[EPS_LINE_SIZE];
static uint16_t line_length;

/* All UART TX happens in the telemetry task. The command parser runs in
 * the control task and only queues a short reply, so it never blocks on
 * the UART or races the telemetry frame. */
static char reply_buffer[EPS_REPLY_SIZE];
static volatile uint8_t reply_pending;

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

static long ToMilli(float value)
{
  if (isfinite(value) == 0)
  {
    return 0L;
  }
  if (value >= 2147483.0f)
  {
    return LONG_MAX;
  }
  if (value <= -2147483.0f)
  {
    return LONG_MIN;
  }
  return (long)(value * 1000.0f);
}

static uint8_t ParseFloat(const char *text, float minimum, float maximum,
                          float *value)
{
  char *end = NULL;
  float parsed;

  if ((text == NULL) || (*text == '\0'))
  {
    return 0U;
  }

  parsed = strtof(text, &end);
  if ((end == text) || (*end != '\0') || (isfinite(parsed) == 0))
  {
    return 0U;
  }

  *value = ClampFloat(parsed, minimum, maximum);
  return 1U;
}

static uint8_t ParseSmallUint(const char *text, uint8_t minimum, uint8_t maximum,
                              uint8_t *value)
{
  char *end = NULL;
  long parsed;

  if ((text == NULL) || (*text == '\0'))
  {
    return 0U;
  }

  parsed = strtol(text, &end, 10);
  if ((end == text) || (*end != '\0') || (parsed < (long)minimum)
      || (parsed > (long)maximum))
  {
    return 0U;
  }

  *value = (uint8_t)parsed;
  return 1U;
}

static const char *AcceptCommand(EpsCommand *command, const char *reply)
{
  command->command_seen = 1U;
  command->last_command_ms = HAL_GetTick();
  return reply;
}

static const char *ParseCommand(char *line, EpsCommand *command)
{
  size_t length;
  uint8_t value;

  while ((*line == ' ') || (*line == '\t'))
  {
    ++line;
  }

  length = strlen(line);
  while ((length > 0U)
         && ((line[length - 1U] == ' ') || (line[length - 1U] == '\t')))
  {
    line[length - 1U] = '\0';
    --length;
  }

  if (length == 0U)
  {
    return NULL;
  }

  if (strncmp(line, "SPD ", 4) == 0)
  {
    if (ParseFloat(line + 4, 0.0f, EPS_SPEED_MAX_KMH, &command->speed_kmh) == 0U)
    {
      return "ERR SPD";
    }
    return AcceptCommand(command, "ACK SPD");
  }

  if (strncmp(line, "TRQ ", 4) == 0)
  {
    if (ParseFloat(line + 4, -EPS_TORQUE_RANGE_NM, EPS_TORQUE_RANGE_NM,
                   &command->sim_torque_nm) == 0U)
    {
      return "ERR TRQ";
    }
    return AcceptCommand(command, "ACK TRQ");
  }

  if (strncmp(line, "SIM ", 4) == 0)
  {
    if (ParseSmallUint(line + 4, 0U, 1U, &value) == 0U)
    {
      return "ERR SIM";
    }
    command->sim_mode = value;
    return AcceptCommand(command, "ACK SIM");
  }

  if (strncmp(line, "EN ", 3) == 0)
  {
    if (ParseSmallUint(line + 3, 0U, 1U, &value) == 0U)
    {
      return "ERR EN";
    }
    command->enable_request = value;
    return AcceptCommand(command, "ACK EN");
  }

  if (strncmp(line, "FAULT ", 6) == 0)
  {
    if (ParseSmallUint(line + 6, 1U, 10U, &value) == 0U)
    {
      return "ERR FAULT";
    }

    if (value <= 6U)
    {
      command->inject_fault = value;
      command->force_condition = 0U;
    }
    else
    {
      command->force_condition = value;
      command->inject_fault = 0U;
    }
    return AcceptCommand(command, "ACK FAULT");
  }

  if (strcmp(line, "CLR") == 0)
  {
    command->clear_faults = 1U;
    command->inject_fault = 0U;
    return AcceptCommand(command, "ACK CLR");
  }

  if (strcmp(line, "PING") == 0)
  {
    return AcceptCommand(command, "ACK PING");
  }

  return "ERR CMD";
}

static void QueueReply(const char *text)
{
  if (reply_pending != 0U)
  {
    return;
  }

  (void)snprintf(reply_buffer, sizeof(reply_buffer), "%s\r\n", text);
  reply_pending = 1U;
}

static void SendPendingReply(void)
{
  char local[EPS_REPLY_SIZE];

  if (reply_pending == 0U)
  {
    return;
  }

  taskENTER_CRITICAL();
  (void)memcpy(local, reply_buffer, sizeof(local));
  reply_pending = 0U;
  taskEXIT_CRITICAL();

  (void)HAL_UART_Transmit(&huart2, (uint8_t *)local,
                          (uint16_t)strlen(local), 20U);
}

void EpsTransport_Init(void)
{
  rx_head = 0U;
  rx_tail = 0U;
  line_length = 0U;
  reply_pending = 0U;
  reply_buffer[0] = '\0';
  (void)HAL_UART_Receive_IT(&huart2, &rx_byte, 1U);
}

void EpsTransport_Poll(EpsCommand *command)
{
  while (rx_tail != rx_head)
  {
    char character = (char)rx_ring[rx_tail];
    rx_tail = (uint16_t)((rx_tail + 1U) % EPS_RX_RING_SIZE);

    if ((character == '\r') || (character == '\n'))
    {
      if (line_length > 0U)
      {
        const char *reply;

        line_buffer[line_length] = '\0';
        reply = ParseCommand(line_buffer, command);
        if (reply != NULL)
        {
          QueueReply(reply);
        }
        line_length = 0U;
      }
    }
    else if (line_length < (EPS_LINE_SIZE - 1U))
    {
      line_buffer[line_length] = character;
      ++line_length;
    }
    else
    {
      /* Overlong line: drop the excess bytes until the next terminator. */
    }
  }
}

void EpsTransport_SendCan(const EpsCanStats *stats)
{
  char buffer[96];
  unsigned long age_ms;
  int length;

  if (stats == NULL)
  {
    return;
  }

  age_ms = (stats->command_rx != 0U)
             ? (unsigned long)(HAL_GetTick() - stats->last_rx_ms)
             : 0UL;

  length = snprintf(buffer, sizeof(buffer),
                    "$CAN,%u,%lu,%lu,%lu,%lu,%lu,%lu,%lu\r\n",
                    (unsigned int)stats->ready,
                    (unsigned long)stats->status_tx,
                    (unsigned long)stats->status_tx_error,
                    (unsigned long)stats->command_rx,
                    (unsigned long)stats->command_rx_bad,
                    (unsigned long)stats->command_timeouts,
                    (unsigned long)stats->busoff_events,
                    age_ms);

  if (length > 0)
  {
    if (length > (int)(sizeof(buffer) - 1U))
    {
      length = (int)(sizeof(buffer) - 1U);
    }
    (void)HAL_UART_Transmit(&huart2, (uint8_t *)buffer, (uint16_t)length, 20U);
  }
}

void EpsTransport_Send(const EpsState *state)
{
  char buffer[192];
  int length;

  SendPendingReply();

  length = snprintf(buffer, sizeof(buffer),
                    "$EPS,%lu,%u,%lu,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld,%u,%u,%u,%ld\r\n",
                    (unsigned long)state->control_ticks,
                    (unsigned int)state->enabled,
                    (unsigned long)state->faults,
                    ToMilli(state->torque1_nm),
                    ToMilli(state->torque2_nm),
                    ToMilli(state->torque_nm),
                    ToMilli(state->angle_deg),
                    ToMilli(state->speed_kmh),
                    ToMilli(state->target_current_a),
                    ToMilli(state->actual_current_a),
                    ToMilli(state->duty),
                    ToMilli(state->temperature_c),
                    (unsigned int)state->sim_mode,
                    (unsigned int)state->adc_raw1,
                    (unsigned int)state->adc_raw2,
                    ToMilli(state->sim_torque_nm));

  if (length > 0)
  {
    if (length > (int)(sizeof(buffer) - 1U))
    {
      length = (int)(sizeof(buffer) - 1U);
    }
    (void)HAL_UART_Transmit(&huart2, (uint8_t *)buffer, (uint16_t)length, 20U);
  }
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART2)
  {
    uint16_t next_head = (uint16_t)((rx_head + 1U) % EPS_RX_RING_SIZE);
    if (next_head != rx_tail)
    {
      rx_ring[rx_head] = rx_byte;
      rx_head = next_head;
    }

    if (HAL_UART_Receive_IT(&huart2, &rx_byte, 1U) != HAL_OK)
    {
      (void)HAL_UART_AbortReceive(&huart2);
      (void)HAL_UART_Receive_IT(&huart2, &rx_byte, 1U);
    }
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART2)
  {
    (void)HAL_UART_AbortReceive(huart);
    (void)HAL_UART_Receive_IT(huart, &rx_byte, 1U);
  }
}
