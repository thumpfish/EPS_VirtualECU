#ifndef EPS_TRANSPORT_H
#define EPS_TRANSPORT_H

#include "eps_types.h"

void EpsTransport_Init(void);
void EpsTransport_Poll(EpsCommand *command);
void EpsTransport_Send(const EpsState *state);

#endif /* EPS_TRANSPORT_H */
