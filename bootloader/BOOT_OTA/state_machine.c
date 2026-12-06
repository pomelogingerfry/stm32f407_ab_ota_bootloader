#include "state_machine.h"
#include "boot_flag.h"
#include "ota_protocol.h"
#include "flash_driver.h"
#include "flash_partition.h"
#include "task_monitor_boot.h"
#include "can_protocol.h"
#include <stdio.h>
#include <string.h>

extern FLASH_STATUS_TYPE Flash_EraseSector(uint32_t sector_addr);
extern FLASH_STATUS_TYPE Flash_Write(uint32_t dest_addr,uint8_t *data,
    uint32_t len_byte,uint32_t *next_wr_addr);

typedef enum{
        SM_STATE_BOOT,
        SM_STATE_IDLE,
        SM_STATE_RECEIVING,
        SM_STATE_VERIFY,
        SM_STATE_SWITCH,
        SM_STATE_REJECT
    }Sm_State_te;

typedef struct
    {
        Sm_State_te state;
        uint32_t timeout_tick;
        uint32_t write_addr;
        uint32_t total_received;
        uint32_t expected_size;
        uint32_t expected_crc;
        uint8_t target_slot;
        uint16_t expect_seq;
        uint8_t err_code;
        uint32_t hb_tick;
    }Sm_Context_ts;

 static Sm_Context_ts sm_ctx;
 static boot_flag_ts sys_flag;

 static void Sm_ChangeState(Sm_State_te new_state)
 {
    sm_ctx.state=new_state;
    sm_ctx.timeout_tick=HAL_GetTick();
 }

static uint32_t Calc_FlashCRC32(uint32_t start_addr,uint32_t size)
{
    uint32_t crc=0xFFFFFFFF;
    uint8_t buffer[256];
    uint32_t offset=0;

    while(offset<size){
        uint32_t read_size=(size-offset>256)?256:(size-offset);
        if(Flash_Read(start_addr+offset,buffer,read_size)!=FLASH_OK)
        {
            return 0xFFFFFFFFU;
        }
        for(uint32_t i=0;i<read_size;i++){
            crc^=buffer[i];
            for(int a=0;a<8;a++){
                if(crc&1)crc=(crc>>1)^0xEDB88320;
                else crc>>=1;
            }
        }
        offset+=read_size;
    }
    return ~crc;
}

static void FeedAllTasks(void)
{
    TaskMonitor_Feed(TASK_ID_SM_RUN);
    TaskMonitor_Feed(TASK_ID_PROTOCOL_PARSE);
    TaskMonitor_Feed(TASK_ID_SM_RECEIVE);
#ifdef BOOT_OTA_TRANSPORT_CAN
    TaskMonitor_Feed(TASK_ID_CAN_POLL);
    TaskMonitor_Feed(TASK_ID_CAN_RX_CORE);
#else
    TaskMonitor_Feed(TASK_ID_RINGBUF);
#endif
}

static void EraseSlot(uint32_t base)
{
#ifdef BOOT_OTA_TRANSPORT_CAN
    Flash_EraseSectors(base,2);
#else
    Flash_EraseSector(base);
    Flash_EraseSector(base+128*1024);
#endif
}

static void AppInvalidLoop(void)
{
#ifdef BOOT_OTA_TRANSPORT_CAN
    can_core_tx_poll(&g_can_node);
    can_port_health_monitor();
    OTA_CanPoll();
    if(ota_rx_flag)
    {
        ota_rx_flag=0;
        StateMachine_OneFrameReceived();
    }
    StateMachine_Run();
    StateMachine_BootCtlPoll();
#endif
}

static void JumpToApp(uint32_t app_addr)
 {
    uint32_t app_sp=*(volatile uint32_t*)app_addr;
    uint32_t app_pc=*(volatile uint32_t*)(app_addr+4);
    uint32_t entry=app_pc&0xFFFFFFFEUL;

    if(app_sp<0x20000000UL||app_sp>0x20020000UL)
    {
        printf("[SM]Error:Invalid SP 0x%08X!Stay in Bootloader...\r\n",app_sp);
        while(1)
        {
            AppInvalidLoop();
        }
    }

    if(entry<app_addr||entry>=(app_addr+SLOT_SIZE))
    {
        printf("[SM]Error:Vector In Wrong Slot!SP=0x%08X PC=0x%08X Slot=0x%08X\r\n",
            app_sp,app_pc,app_addr);
        printf("[SM]Firmware Not Built For This Slot, Stay in Bootloader\r\n");
        while(1)
        {
            AppInvalidLoop();
        }
    }

    printf("[SM]Jumping to 0x%08X...\r\n",app_addr);
    HAL_Delay(100);

#ifdef BOOT_OTA_TRANSPORT_CAN
    can_port_deinit();
#endif

    __disable_irq();
    for(uint32_t i=0;i<8;i++)
        {
            NVIC->ICER[i]=0xFFFFFFFF;
            NVIC->ICPR[i]=0xFFFFFFFF;
        }
    HAL_DeInit();

    SysTick->CTRL=0;
    SysTick->LOAD=0;
    SysTick->VAL=0;

    SCB->VTOR=app_addr;
    __DSB();
    __ISB();

    __asm volatile (
        "msr msp, %0 \n"
        "bx %1        \n"
        : : "r" (app_sp), "r" (app_pc) : "memory"
    );
 }


 void StateMachine_Init(void)
 {
    memset(&sm_ctx,0,sizeof(sm_ctx));
    BootFlag_Read(&sys_flag);
    sm_ctx.err_code=0;
    sm_ctx.hb_tick=HAL_GetTick();

    if(sys_flag.active_slot!=SLOT_A&&sys_flag.active_slot!=SLOT_B)
    {
        sys_flag.active_slot=SLOT_A;
    }

    if(sys_flag.state==FLAG_STATE_OTA_PENDING)
    {
        uint8_t want=sys_flag.pending_slot;
        if(want!=SLOT_A&&want!=SLOT_B)
        {
            want=(sys_flag.active_slot==SLOT_A)?SLOT_B:SLOT_A;
        }
        if(want==sys_flag.active_slot)
        {
            want=(sys_flag.active_slot==SLOT_A)?SLOT_B:SLOT_A;
        }
        sys_flag.pending_slot=want;
        printf("[SM]OTA Pending Req:0x%08X,Wait For Host Data\r\n",sys_flag.ota_req_id);
    }

    if(sys_flag.state==FLAG_STATE_TRIAL)
    {
        printf("[SM]Found Trial flag,Checking Slot %c...\r\n",
        sys_flag.pending_slot==SLOT_A?'A':'B');

        uint32_t trial_addr=(sys_flag.pending_slot==SLOT_A)?APP_A_BASE:APP_B_BASE;

        uint32_t sp=*(volatile uint32_t*)trial_addr;
        uint32_t pc=*(volatile uint32_t*)(trial_addr+4);
        uint32_t entry=pc&0xFFFFFFFEUL;

        if(sp>=0x20000000&&sp<=0x20020000&&
            entry>=trial_addr&&entry<(trial_addr+SLOT_SIZE))
        {
            if(sys_flag.try_count>=3){
                printf("[SM]Trial Failed 3 times,Rolling Back!\r\n");
                sys_flag.pending_slot=SLOT_NONE;
                sys_flag.state=FLAG_STATE_IDLE;
                BootFlag_Write(&sys_flag);
            }else{
                sys_flag.try_count++;
                BootFlag_Write(&sys_flag);
                printf("[SM]Jumping to Trial App(Try:%d)...\r\n",sys_flag.try_count);
                JumpToApp(trial_addr);
            }
        }else{
            printf("[SM]Invalid Trial App,Rollback!\r\n");
            sys_flag.pending_slot=SLOT_NONE;
            sys_flag.state=FLAG_STATE_IDLE;
            BootFlag_Write(&sys_flag);
        }
    }

    Sm_ChangeState(SM_STATE_IDLE);
    printf("[SM]Bootloader Enter IDLE mode(5s timeout)...\r\n");
 }

 uint8_t StateMachine_IsIdle(void)
 {
    return (sm_ctx.state==SM_STATE_IDLE)?1:0;
 }

 void StateMachine_Run(void)
 {
    uint32_t now=HAL_GetTick();

    switch(sm_ctx.state){
        case SM_STATE_IDLE:
        if(sys_flag.state==FLAG_STATE_OTA_PENDING)
        {
            if(now-sm_ctx.timeout_tick>30000){
                uint32_t jump_addr=(sys_flag.active_slot==SLOT_A)?APP_A_BASE:APP_B_BASE;
                printf("[SM]OTA Wait Timeout,Jump to Active Slot %c\r\n",
                sys_flag.active_slot==SLOT_A?'A':'B');
                sys_flag.state=FLAG_STATE_IDLE;
                sys_flag.pending_slot=SLOT_NONE;
                sys_flag.ota_req_id=0;
                BootFlag_Write(&sys_flag);
                printf("[SM]OTA Request Expired\r\n");
                JumpToApp(jump_addr);
            }
            break;
        }
        if(now-sm_ctx.timeout_tick>5000){
            uint32_t jump_addr=(sys_flag.active_slot==SLOT_A)?APP_A_BASE:APP_B_BASE;
            uint32_t other_addr=(sys_flag.active_slot==SLOT_A)?APP_B_BASE:APP_A_BASE;
            uint32_t sp=*(volatile uint32_t*)jump_addr;
            uint32_t pc=*(volatile uint32_t*)(jump_addr+4);
            uint32_t entry=pc&0xFFFFFFFEUL;

            if(sp<0x20000000UL||sp>0x20020000UL||
                entry<jump_addr||entry>=(jump_addr+SLOT_SIZE))
            {
                uint32_t sp2=*(volatile uint32_t*)other_addr;
                uint32_t pc2=*(volatile uint32_t*)(other_addr+4);
                uint32_t entry2=pc2&0xFFFFFFFEUL;

                printf("[SM]Active Slot %c Invalid,Check Fallback\r\n",
                sys_flag.active_slot==SLOT_A?'A':'B');

                if(sp2>=0x20000000UL&&sp2<=0x20020000UL&&
                    entry2>=other_addr&&entry2<(other_addr+SLOT_SIZE))
                {
                    printf("[SM]Fallback To Slot %c\r\n",
                    sys_flag.active_slot==SLOT_A?'B':'A');
                    sys_flag.active_slot=(sys_flag.active_slot==SLOT_A)?SLOT_B:SLOT_A;
                    sys_flag.pending_slot=SLOT_NONE;
                    sys_flag.state=FLAG_STATE_CONFIRMED;
                    BootFlag_Write(&sys_flag);
                    JumpToApp(other_addr);
                }

                printf("[SM]Both Slots Invalid!Stay In Bootloader\r\n");
                printf("[SM]Send Firmware Via OTA To Recover\r\n");
                while(1)
                {
                    AppInvalidLoop();
                }
            }

            printf("[SM]IDLE Timeout,Jump to Active Slot %c\r\n",
            sys_flag.active_slot==SLOT_A?'A':'B');
            JumpToApp(jump_addr);
        }
        break;

        case SM_STATE_RECEIVING:
        if(now-sm_ctx.timeout_tick>5000){
            printf("[SM]Timeout Waiting for Data,Abort!\r\n");
            Sm_ChangeState(SM_STATE_REJECT);
        }
        break;

        case SM_STATE_VERIFY:
        printf("[SM]Verify Firmware...\r\n");

        if(sm_ctx.total_received!=sm_ctx.expected_size)
        {
            printf("[SM]Verify Failed:Size Mismatch(Expected:%u,Got:%u)\r\n",
            sm_ctx.expected_size,sm_ctx.total_received);
            sm_ctx.err_code=BOOT_ST_ERROR;
            Sm_ChangeState(SM_STATE_REJECT);
            break;
        }
        uint32_t calc_crc=Calc_FlashCRC32(sm_ctx.write_addr,sm_ctx.total_received);
        if(calc_crc!=sm_ctx.expected_crc){
            printf("[SM]Verify Failed:CRC Mismatch(Expected:0x%08X,Got:0x%08X)\r\n",
            sm_ctx.expected_crc,calc_crc);
            EraseSlot(sm_ctx.write_addr);
            sm_ctx.total_received=0;
            Sm_ChangeState(SM_STATE_REJECT);
            break;
        }
        uint32_t fw_sp=*(volatile uint32_t*)sm_ctx.write_addr;
        uint32_t fw_pc=*(volatile uint32_t*)(sm_ctx.write_addr+4);
        uint8_t slot_owner;

        if(fw_sp<0x20000000UL||fw_sp>0x20020000UL||(fw_pc&0x1UL)==0UL)
        {
            printf("[SM]Verify Failed:Bad Vector(SP=0x%08X,PC=0x%08X)\r\n",
                fw_sp,fw_pc);
            sm_ctx.err_code=BOOT_ST_ERROR;
            Sm_ChangeState(SM_STATE_REJECT);
            break;
        }

        if((fw_pc&0xFFFFFFFEUL)>=APP_B_BASE)
        {
            slot_owner=SLOT_B;
        }
        else
        {
            slot_owner=SLOT_A;
        }

        if(slot_owner!=sm_ctx.target_slot)
        {
            printf("[SM]Verify Failed:Firmware Built For Slot %c,Target Slot %c\r\n",
                slot_owner==SLOT_A?'A':'B',sm_ctx.target_slot==SLOT_A?'A':'B');
            sm_ctx.err_code=BOOT_ST_ERROR;
            Sm_ChangeState(SM_STATE_REJECT);
            break;
        }

        printf("[SM]Verify Success!Updating Flag to Trial\r\n");
        sys_flag.active_slot=sm_ctx.target_slot;
        sys_flag.pending_slot=sm_ctx.target_slot;
        sys_flag.fw_size=sm_ctx.total_received;
        sys_flag.fw_crc32=sm_ctx.expected_crc;
        sys_flag.try_count=0;
        sys_flag.ota_req_id=0;
        sys_flag.ota_req_tick=0;
        sys_flag.state=FLAG_STATE_TRIAL;
        BootFlag_Write(&sys_flag);
        sm_ctx.err_code=BOOT_ST_DONE;
        Sm_ChangeState(SM_STATE_SWITCH);
        break;

        case SM_STATE_SWITCH:
        printf("[SM]Rebooting to Run New Firmware...\r\n");
        HAL_Delay(100);
        NVIC_SystemReset();
        break;

        case SM_STATE_REJECT:
        printf("[SM]Update Rejected,System Rebooting...\r\n");
        sys_flag.pending_slot=SLOT_NONE;
        sys_flag.ota_req_id=0;
        if(sys_flag.state!=FLAG_STATE_TRIAL)
        {
            sys_flag.state=FLAG_STATE_IDLE;
        }
        BootFlag_Write(&sys_flag);
        HAL_Delay(1000);
        NVIC_SystemReset();
        break;

        default:
        break;
    }
 }

 void StateMachine_AbortWithStatus(uint8_t status)
 {
    sm_ctx.err_code=status;
    Sm_ChangeState(SM_STATE_REJECT);
 }


 void StateMachine_OneFrameReceived(void)
 {
    extern OTA_Packet_ts ota_packet;

    if(ota_packet.cmd==OTA_CMD_START&&sm_ctx.state==SM_STATE_IDLE)
    {
        if(ota_packet.len<8){
            printf("[SM]Invalid Start Payload\r\n");
            return;
        }
        sm_ctx.expected_size=((uint32_t)ota_packet.data[0]<<24)|((uint32_t)ota_packet.data[1]<<16)|
        ((uint32_t)ota_packet.data[2]<<8)|((uint32_t)ota_packet.data[3]);

        sm_ctx.expected_crc=((uint32_t)ota_packet.data[4]<<24)|((uint32_t)ota_packet.data[5]<<16)|
        ((uint32_t)ota_packet.data[6]<<8)|((uint32_t)ota_packet.data[7]);

        if(sm_ctx.expected_size==0||sm_ctx.expected_size>SLOT_SIZE){
            printf("[SM]Firmware Size Over Limit!\r\n");
            return;
        }
        uint8_t target_slot=(sys_flag.active_slot==SLOT_A)?SLOT_B:SLOT_A;
        sm_ctx.write_addr=(target_slot==SLOT_A)?APP_A_BASE:APP_B_BASE;
        sm_ctx.target_slot=target_slot;

        printf("[SM]START cmd received,Size:%u,Target Slot:%c\r\n",
        sm_ctx.expected_size,target_slot==SLOT_A?'A':'B');
        printf("[SM]Erasing Target Slot(Blocking ~ 2-4s)...\r\n");

        FeedAllTasks();
        EraseSlot(sm_ctx.write_addr);
        FeedAllTasks();

        sm_ctx.total_received=0;
        sm_ctx.expect_seq=ota_packet.seq+1;
        sm_ctx.err_code=0;

        Sm_ChangeState(SM_STATE_RECEIVING);

        printf("[SM]Erase done,Enter Receiving\r\n");
        return;
    }
    if(sm_ctx.state==SM_STATE_RECEIVING){
        if(ota_packet.cmd==OTA_CMD_DATA){
            if(ota_packet.seq<sm_ctx.expect_seq){
                OTA_Protocol_SendAck(ota_packet.seq,0);
                return;
            }
            if(ota_packet.seq!=sm_ctx.expect_seq){
                return;
            }
            if(sm_ctx.total_received+ota_packet.len>SLOT_SIZE){
                printf("[SM]Data Overflow!Abort\r\n");
                sm_ctx.err_code=BOOT_ST_ERROR;
                Sm_ChangeState(SM_STATE_REJECT);
                return;
            }
            FeedAllTasks();
            uint32_t next_wr;
            if(Flash_Write(sm_ctx.write_addr+sm_ctx.total_received,ota_packet.data,
            ota_packet.len,&next_wr)!=FLASH_OK){
                printf("[SM]Flash Write Error at Offset %u!\r\n",sm_ctx.total_received);
                sm_ctx.err_code=BOOT_ST_ERROR;
                Sm_ChangeState(SM_STATE_REJECT);
                return;
            }
            sm_ctx.total_received+=ota_packet.len;
            sm_ctx.expect_seq++;
            sm_ctx.timeout_tick=HAL_GetTick();

            OTA_Protocol_SendAck(ota_packet.seq,0);

            if(ota_packet.seq%20==0){
                printf("[SM]Progress:%u/%u bytes\r\n",
                sm_ctx.total_received,sm_ctx.expected_size);
            }
        }
        else if(ota_packet.cmd==OTA_CMD_END){
            printf("[SM]END cmd received\r\n");
            Sm_ChangeState(SM_STATE_VERIFY);
        }
    }
 }

#ifdef BOOT_OTA_TRANSPORT_CAN

void StateMachine_SendProgress(void)
{
    uint8_t payload[21];
    uint32_t req_id=sys_flag.ota_req_id;
    uint32_t total=sm_ctx.expected_size;
    uint32_t done=sm_ctx.total_received;
    uint8_t status=BOOT_ST_READY;
    uint8_t slot=sys_flag.pending_slot;
    uint8_t err=sm_ctx.err_code;

    payload[0]=status;
    payload[1]=slot;
    payload[2]=err;
    payload[3]=(uint8_t)(req_id>>24);
    payload[4]=(uint8_t)(req_id>>16);
    payload[5]=(uint8_t)(req_id>>8);
    payload[6]=(uint8_t)req_id;
    payload[7]=(uint8_t)(total>>24);
    payload[8]=(uint8_t)(total>>16);
    payload[9]=(uint8_t)(total>>8);
    payload[10]=(uint8_t)total;
    payload[11]=(uint8_t)(done>>24);
    payload[12]=(uint8_t)(done>>16);
    payload[13]=(uint8_t)(done>>8);
    payload[14]=(uint8_t)done;
    for(uint8_t i=15;i<21;i++)
    {
        payload[i]=0;
    }

    OTA_CanSendToHost(CAN_TYPE_BOOT_CTL,payload,sizeof(payload));
}

void StateMachine_RequestUpgrade(uint32_t req_id,uint32_t fw_size,uint32_t fw_crc32)
{
    uint8_t want_slot;

    if(sm_ctx.state!=SM_STATE_IDLE)
    {
        return;
    }
    if(fw_size==0||fw_size>SLOT_SIZE)
    {
        sm_ctx.err_code=BOOT_ST_ERROR;
        printf("[SM]Upgrade Size Invalid:%u\r\n",fw_size);
        return;
    }

    want_slot=(sys_flag.active_slot==SLOT_A)?SLOT_B:SLOT_A;
    sys_flag.pending_slot=want_slot;
    sys_flag.ota_req_id=req_id;
    BootFlag_SetOtaPending(req_id,fw_size,fw_crc32,want_slot);

    sm_ctx.expected_size=fw_size;
    sm_ctx.expected_crc=fw_crc32;
    sm_ctx.target_slot=want_slot;
    sm_ctx.write_addr=(want_slot==SLOT_A)?APP_A_BASE:APP_B_BASE;
    sm_ctx.total_received=0;
    sm_ctx.err_code=0;
    sm_ctx.timeout_tick=can_port_get_tick();
    printf("[SM]Host Resumed Upgrade,Target Slot:%c,Wait For START\r\n",
        want_slot==SLOT_A?'A':'B');
}

void StateMachine_BootCtlPoll(void)
{
    uint32_t now=HAL_GetTick();

    if(sm_ctx.state!=SM_STATE_IDLE&&sm_ctx.state!=SM_STATE_RECEIVING)
    {
        return;
    }

    if((uint32_t)(now-sm_ctx.hb_tick)>500U)
    {
        sm_ctx.hb_tick=now;
        StateMachine_SendProgress();
    }
}

#endif
