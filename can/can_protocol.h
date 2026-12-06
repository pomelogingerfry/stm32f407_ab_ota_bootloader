#ifndef __CAN_PROTOCOL_H
#define __CAN_PROTOCOL_H

#include <stdint.h>

#define CAN_ADDR_HOST 0x00
#define CAN_ADDR_BOARD_A 0x01
#define CAN_ADDR_BOARD_B 0x02
#define CAN_ADDR_BCAST 0xFF

#define CAN_TYPE_DATA 0x00
#define CAN_TYPE_HEARTBEAT 0x01
#define CAN_TYPE_ACK 0x02

#define CAN_TYPE_CTRL 0x04
#define CAN_TYPE_BOOT_CTL 0x05

#define OTA_CTRL_START 0x01

#define BOOT_ST_UPGRADE_REQ 0x01
#define BOOT_ST_READY 0x10
#define BOOT_ST_PROGRESS 0x11
#define BOOT_ST_DONE 0x12
#define BOOT_ST_ERROR 0x13

#define CAN_ID_PACK(src,dst,type)\
((((uint32_t)(src))<<16)|(((uint32_t)(dst))<<8)|((type)&0xFF))

#define CAN_ID_GET_SRC(id)   (((id)>>16)&0xFF)
#define CAN_ID_GET_DST(id)   (((id)>>8)&0xFF)
#define CAN_ID_GET_TYPE(id)   ((id)&0xFF)

#define CAN_FRAG_HDR_LEN 3
#define CAN_FRAG_SIZE 5
#define CAN_FRAG_MAX 15
#define CAN_PACKET_MAX_LEN (CAN_FRAG_SIZE * CAN_FRAG_MAX)

#define CAN_FRAG_HDR(seq,total)   ((((uint8_t)(seq))<<4)|(((uint8_t)(total))&0xFF))
#define CAN_FRAG_GET_SEQ(b0)   (((b0)>>4)&0x0F)   
#define CAN_FRAG_GET_TOTAL(b0)   ((b0)&0x0F)   

#define CAN_ACK_OK 0x00
#define CAN_ACK_RETRY 0x01

#define CAN_ID_OTA_PREFIX 0x1A

#endif