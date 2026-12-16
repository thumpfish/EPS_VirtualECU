#include "eps_app.h"
#include "eps_can.h"
#include "eps_config.h"
#include "eps_control.h"
#include "eps_diag.h"
#include "eps_plant.h"
#include "eps_transport.h"
#include "eps_types.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "cmsis_os.h"

#include <math.h>
#include <string.h>

extern ADC_HandleTypeDef hadc1;
extern DMA_HandleTypeDef hdma_adc1;
extern IWDG_HandleTypeDef hiwdg;
extern TIM_HandleTypeDef htim3;

/* DMA writes this buffer; the ADC completion callback copies it to a
 * snapshot so the control task never observes a mixed pair. */
static uint16_t adc_dma[2];
static volatile uint16_t adc_snapshot[2];
static volatile uint8_t adc_valid;

static EpsPlant plant;
static EpsControl control;
static EpsDiag diag;
static EpsState state;
static EpsCommand command;

static SemaphoreHandle_t control_semaphore;
static osThreadId_t telemetry_thread;

/* Every TIM3 tick increments this counter. The control task compares it
 * with its own step count to detect coalesced/missed 1 kHz ticks. */
static volatile uint32_t control_tick_total;
static uint32_t control_missed_total;

static const osThreadAttr_t telemetry_attributes = {
  .name = "EpsTelemetry",
  .priority = (osPriority_t)osPriorityBelowNormal,
  .stack_size = 512U * 4U
};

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

static float AdcToTorque(uint16_t raw)
{
  float voltage = ((float)raw * EPS_ADC_VREF_V) / EPS_ADC_FULL_SCALE;
  return (voltage - EPS_TORQUE_ZERO_V) / EPS_TORQUE_SENS_V_PER_NM;
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
  if (hadc->Instance == ADC1)
  {
    const volatile uint16_t *samples = adc_dma;
    adc_snapshot[0] = samples[0];
    adc_snapshot[1] = samples[1];
    adc_valid = 1U;
  }
}

static void TelemetryTask(void *argument)
{
  TickType_t last_wake = xTaskGetTickCount();
  EpsState snapshot;
  uint32_t can_log_divider = 0U;

  (void)argument;

  for (;;)
  {
    taskENTER_CRITICAL();
    (void)memcpy(&snapshot, &state, sizeof(snapshot));
    taskEXIT_CRITICAL();

    EpsTransport_Send(&snapshot);

    /* CAN runs at the telemetry rate: two status frames per 20 ms cycle. */
    EpsCan_Service(&snapshot, &command);
    if (++can_log_divider >= EPS_TELEMETRY_HZ)
    {
      can_log_divider = 0U;
      EpsTransport_SendCan(EpsCan_GetStats());
    }

    vTaskDelayUntil(&last_wake, pdMS_TO_TICKS(1000U / EPS_TELEMETRY_HZ));
  }
}

static void UpdateOutputs(void)
{
  HAL_GPIO_WritePin(MOTOR_EN_GPIO_Port, MOTOR_EN_Pin,
                    (diag.enabled != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);

  HAL_GPIO_WritePin(LED_RED_GPIO_Port, LED_RED_Pin,
                    (state.faults != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);

  HAL_GPIO_WritePin(LED_ORANGE_GPIO_Port, LED_ORANGE_Pin,
                    (fabsf(state.actual_current_a) > 0.5f) ? GPIO_PIN_SET : GPIO_PIN_RESET);

  HAL_GPIO_WritePin(LED_GREEN_GPIO_Port, LED_GREEN_Pin,
                    (((state.control_ticks / 250U) % 2U) == 0U)
                      ? GPIO_PIN_SET : GPIO_PIN_RESET);

  HAL_GPIO_WritePin(LED_BLUE_GPIO_Port, LED_BLUE_Pin,
                    (state.sim_mode != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static void ControlStep(void)
{
  static uint32_t watchdog_divider;
  static uint32_t control_missed_seen;
  static uint32_t adc_wait_ms;
  static uint32_t last_tick_total;
  uint16_t raw1;
  uint16_t raw2;
  float torque1;
  float torque2;
  float driver_torque;
  float target_current;
  float duty;
  uint8_t can_assist;
  uint32_t tick_now;
  uint32_t tick_delta;
  uint32_t missed_now;
  uint32_t missed_delta;

  tick_now = control_tick_total;
  if (state.control_ticks == 0U)
  {
    /* Ignore ticks coalesced while the application was still initialising. */
    last_tick_total = tick_now;
  }
  tick_delta = tick_now - last_tick_total;
  last_tick_total = tick_now;
  if (tick_delta > 1U)
  {
    control_missed_total += tick_delta - 1U;
  }

  EpsTransport_Poll(&command);

  if (command.clear_faults != 0U)
  {
    /* A test stimulus must be removed together with the latch, otherwise
     * the still-hot/over-current plant immediately re-latches the fault.
     * Normal faults (no force_condition) do not reset the plant. */
    if (command.force_condition != 0U)
    {
      plant.temperature_c = EPS_PLANT_TEMP_AMBIENT_C;
      plant.current_a = 0.0f;
    }
    EpsDiag_Clear(&diag);
    command.clear_faults = 0U;
    command.force_condition = 0U;
  }

  if (command.inject_fault != 0U)
  {
    EpsDiag_Inject(&diag, command.inject_fault);
    command.inject_fault = 0U;
  }

  if (HAL_GPIO_ReadPin(BTN_FAULT_GPIO_Port, BTN_FAULT_Pin) == GPIO_PIN_SET)
  {
    EpsDiag_Inject(&diag, 1U);
  }

  taskENTER_CRITICAL();
  raw1 = adc_snapshot[0];
  raw2 = adc_snapshot[1];
  taskEXIT_CRITICAL();

  torque1 = AdcToTorque(raw1);
  torque2 = AdcToTorque(raw2);

  if (command.sim_mode != 0U)
  {
    torque1 = command.sim_torque_nm;
    torque2 = command.sim_torque_nm;
    driver_torque = command.sim_torque_nm;
  }
  else
  {
    driver_torque = 0.5f * (torque1 + torque2);
  }

  /* The first control tick can precede the first ADC DMA completion. Use a
   * safe zero instead of diagnosing the all-zero buffer as a range fault;
   * if no sample ever arrives, latch invalid data so the watchdog resets. */
  if ((command.sim_mode == 0U) && (adc_valid == 0U))
  {
    torque1 = 0.0f;
    torque2 = 0.0f;
    driver_torque = 0.0f;
    if (adc_wait_ms < EPS_ADC_STARTUP_TIMEOUT_MS)
    {
      ++adc_wait_ms;
    }
    else
    {
      diag.faults |= EPS_FAULT_INVALID_DATA;
    }
  }
  else
  {
    adc_wait_ms = 0U;
  }

  driver_torque = ClampFloat(driver_torque, -EPS_TORQUE_RANGE_NM, EPS_TORQUE_RANGE_NM);

  /* A host that stops sending commands must not leave the last simulated
   * torque applied forever. The watchdog only applies in SIM mode. */
  if ((command.sim_mode != 0U) && (command.command_seen != 0U)
      && ((HAL_GetTick() - command.last_command_ms) > EPS_COMMAND_TIMEOUT_MS))
  {
    command.sim_torque_nm = 0.0f;
    driver_torque = 0.0f;
    diag.faults |= EPS_FAULT_COMM_TIMEOUT;
  }

  /* Accumulated missed ticks mean the control task is not keeping up; the
   * controller must not silently run on a stale 1 ms time base. */
  missed_now = control_missed_total;
  missed_delta = missed_now - control_missed_seen;
  control_missed_seen = missed_now;
  if (missed_delta >= EPS_CONTROL_OVERRUN_LIMIT)
  {
    diag.faults |= EPS_FAULT_CONTROL_TIMEOUT;
  }

  /* Test-only physical stimuli: FAULT 7..10 drive the diagnostic inputs
   * so the threshold detector, not a pre-set fault bit, is exercised. */
  if (command.force_condition == 7U)
  {
    plant.temperature_c = EPS_TEST_FORCE_TEMP_C;
  }
  else if (command.force_condition == 8U)
  {
    plant.current_a = EPS_TEST_FORCE_CURRENT_A;
  }
  else if (command.force_condition == 9U)
  {
    torque2 = torque1 + EPS_TEST_FORCE_MISMATCH_NM;
  }
  else if (command.force_condition == 10U)
  {
    torque1 = EPS_TEST_FORCE_RANGE_NM;
    torque2 = EPS_TEST_FORCE_RANGE_NM;
  }
  else
  {
    /* no forced condition */
  }

  if ((isfinite(driver_torque) == 0) || (isfinite(command.speed_kmh) == 0)
      || (isfinite(plant.current_a) == 0) || (isfinite(plant.temperature_c) == 0)
      || (isfinite(plant.angle_rad) == 0) || (isfinite(plant.omega_rad_s) == 0)
      || (isfinite(torque1) == 0) || (isfinite(torque2) == 0))
  {
    diag.faults |= EPS_FAULT_INVALID_DATA;
    driver_torque = 0.0f;
    torque1 = 0.0f;
    torque2 = 0.0f;
  }

  EpsDiag_Step(&diag, torque1, torque2, plant.current_a,
               plant.temperature_c, command.enable_request);

  /* A fault disables assist and consumes the current enable request.
   * Recovery therefore needs an explicit CLR followed by EN 1. */
  if (diag.faults != 0U)
  {
    command.enable_request = 0U;
  }

  can_assist = EpsDiag_CanAssist(&diag);
  target_current = (can_assist != 0U)
                     ? EpsControl_AssistMap(driver_torque, command.speed_kmh)
                     : 0.0f;

  duty = EpsControl_Step(&control, target_current, plant.current_a,
                         EPS_CONTROL_DT_S, can_assist);

  EpsPlant_Step(&plant, driver_torque, duty, EPS_CONTROL_DT_S);

  /* Keep the forced value visible in telemetry and in the next diag step;
   * a real plant would hold the fault condition for the test duration. */
  if (command.force_condition == 7U)
  {
    plant.temperature_c = EPS_TEST_FORCE_TEMP_C;
  }
  else if (command.force_condition == 8U)
  {
    plant.current_a = EPS_TEST_FORCE_CURRENT_A;
  }
  else
  {
    /* no held force */
  }

  ++state.control_ticks;
  state.torque1_nm = torque1;
  state.torque2_nm = torque2;
  state.torque_nm = driver_torque;
  state.angle_deg = plant.angle_rad * EPS_RAD_TO_DEG;
  state.speed_kmh = command.speed_kmh;
  state.target_current_a = target_current;
  state.actual_current_a = plant.current_a;
  state.duty = duty;
  state.temperature_c = plant.temperature_c;
  state.sim_torque_nm = command.sim_torque_nm;
  state.adc_raw1 = raw1;
  state.adc_raw2 = raw2;
  state.faults = diag.faults;
  state.enabled = diag.enabled;
  state.sim_mode = command.sim_mode;

  UpdateOutputs();

  ++watchdog_divider;
  if (watchdog_divider >= 100U)
  {
    watchdog_divider = 0U;
    /* Invalid numerical data means the controller state is not trustworthy;
     * stop petting the watchdog so the MCU restarts instead of running on
     * NaN/Inf forever. Normal faults keep the ECU in a safe, observable
     * state and continue to refresh the watchdog. */
    if ((diag.faults & EPS_FAULT_INVALID_DATA) == 0U)
    {
      (void)HAL_IWDG_Refresh(&hiwdg);
    }
  }
}

void EpsApp_Init(void)
{
  EpsPlant_Init(&plant);
  EpsControl_Init(&control);
  EpsDiag_Init(&diag);

  (void)memset(&state, 0, sizeof(state));
  (void)memset(&command, 0, sizeof(command));

  command.speed_kmh = 0.0f;
  command.sim_torque_nm = 0.0f;
  command.sim_mode = 1U;
  command.enable_request = 1U;

  state.temperature_c = EPS_PLANT_TEMP_AMBIENT_C;
  state.sim_mode = 1U;

  EpsTransport_Init();
  EpsCan_Init();

  if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_dma, 2U) != HAL_OK)
  {
    Error_Handler();
  }

  control_semaphore = xSemaphoreCreateBinary();
  if (control_semaphore == NULL)
  {
    Error_Handler();
  }

  if (HAL_TIM_Base_Start_IT(&htim3) != HAL_OK)
  {
    Error_Handler();
  }

  telemetry_thread = osThreadNew(TelemetryTask, NULL, &telemetry_attributes);
  if (telemetry_thread == NULL)
  {
    Error_Handler();
  }

  (void)HAL_IWDG_Refresh(&hiwdg);
}

void EpsApp_Run(void)
{
  for (;;)
  {
    if (xSemaphoreTake(control_semaphore, portMAX_DELAY) == pdTRUE)
    {
      ControlStep();
    }
  }
}

void EpsApp_ControlTickFromISR(void)
{
  if (control_semaphore != NULL)
  {
    BaseType_t higher_priority_task_woken = pdFALSE;
    ++control_tick_total;
    (void)xSemaphoreGiveFromISR(control_semaphore, &higher_priority_task_woken);
    portYIELD_FROM_ISR(higher_priority_task_woken);
  }
}
