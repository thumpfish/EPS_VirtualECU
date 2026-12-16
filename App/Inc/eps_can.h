#ifndef EPS_CAN_H
#define EPS_CAN_H

#include <stdint.h>

#include "eps_can_codec.h"
#include "eps_types.h"

/* bxCAN1 on PD0 (RX) / PD1 (TX), 500 kbit/s, classic CAN.
 *
 * The node is deliberately non-safety-critical: it broadcasts the control
 * state and accepts a bench/HIL command frame, but a missing or silent bus
 * never changes the assist state machine. Fault reaction over CAN (DTC,
 * UDS, limp-home) is out of scope for this project.
 */

typedef struct
{
  uint8_t ready;              /* 1 when bxCAN1 reached normal mode       */
  uint32_t status_tx;         /* frames accepted by a TX mailbox         */
  uint32_t status_tx_error;   /* frames rejected (mailboxes full/error)  */
  uint32_t command_rx;        /* valid command frames applied            */
  uint32_t command_rx_bad;    /* bad CRC / DLC / range, dropped          */
  uint32_t command_timeouts;  /* valid->silent transitions (500 ms)      */
  uint32_t busoff_events;     /* CAN_ESR.BOFF rising edges               */
  uint32_t last_rx_ms;        /* HAL tick of the last valid command      */
} EpsCanStats;

void EpsCan_Init(void);
void EpsCan_Service(const EpsState *state, EpsCommand *command);
const EpsCanStats *EpsCan_GetStats(void);

#endif /* EPS_CAN_H */
