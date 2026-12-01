#ifndef __CAN_PROTOCOL_H
#define __CAN_PROTOCOL_H

#include <stdint.h>

#define CAN_ADDR_HOST 0x00
#define CAN_ADDR_BOARD_A 0x01
#define CAN_ADDR_BOARD_B 0x02
#define CAN_ADDR_BCAST 0xFF

#define CAN_TYPE_DATA 0x00
#define CAN_TYPE_ACK 0x02

#define CAN_ID_GET_SRC(id) (((id)>>16)&0xFF)
#define CAN_ID_GET_DST(id) (((id)>>8)&0xFF)
#define CAN_ID_GET_TYPE(id) ((id)&0xFF)

#endif