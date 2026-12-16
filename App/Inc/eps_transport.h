#ifndef EPS_TRANSPORT_H
#define EPS_TRANSPORT_H

#include "eps_can.h"
#include "eps_types.h"

void EpsTransport_Init(void);
void EpsTransport_Poll(EpsCommand *command);
void EpsTransport_Send(const EpsState *state);
void EpsTransport_SendCan(const EpsCanStats *stats);

#endif /* EPS_TRANSPORT_H */
