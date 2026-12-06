#ifndef __CAN_PORT_H
#define __CAN_PORT_H

#include "can_core.h"

extern CanNode_ts g_can_node;

void can_port_init(uint8_t local_addr);

void can_port_deinit(void);

void can_port_health_monitor(void);

uint32_t can_port_error_state(void);

#endif