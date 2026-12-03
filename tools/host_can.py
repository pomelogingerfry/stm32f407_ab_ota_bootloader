import time
import can

CAN_INTERFACE="pcan"
CAN_CHANNEL="PCAN_USBBUS1"    #通信与硬件配置
CAN_BITRATE="500000"


#协议宏定义
CAN_ADDR_HOST=0x00
CAN_ADDR_BOARD_A=0x01
CAN_ADDR_BOARD_B=0x02
CAN_ADDR_BCAST=0xFF

CAN_TYPE_DATA=0x00
CAN_TYPE_HEARTBEAT=0x01
CAN_TYPE_ACK=0x02

CAN_FRAG_HDR_LEN=3
CAN_FRAG_SIZE=5
CAN_FRAG_MAX=15
CAN_PACKET_MAX_LEN=CAN_FRAG_SIZE*CAN_FRAG_MAX

CAN_ACK_OK=0x00
CAN_ACK_RETRY=0x01

REASM_TIMEOUT_MS=0.100
TX_ACK_TIMEOUT_MS=0.050
TX_MAX_RETRY=3


#位运算函数
def can_id_pack(src,dst,msg_type):
    return ((src&0xFF)<<16)|((dst&0xFF)<<8)|(msg_type&0xFF)
def can_id_get_src(ext_id):
    return (ext_id>>16)&0xFF
def can_id_get_dst(ext_id):
    return (ext_id>>8)&0xFF
def can_id_get_type(ext_id):
    return ext_id&0xFF
def frag_hdr(seq,total):
    return ((seq&0x0F)<<4)|(total&0x0F)
def frag_get_seq(b0):
    return (b0>>4)&0x0F
def frag_get_total(b0):
    return b0&0x0F

#核心全局变量
tx_pending=dict()
reasm_pool=dict()             # dict() 等同于 {} : 字典
pkt_seq_counter=0

def send_frames(bus,dst,msg_type,pkt_seq,payload):
    ext_id=can_id_pack(CAN_ADDR_HOST,dst,msg_type)
    if len(payload)==0:
        data=bytes([frag_hdr(0,1),pkt_seq,0])
        bus.send(can.Message(arbitration_id=ext_id,is_extended_id=True,data=data))
        return
    total=(len(payload)+CAN_FRAG_SIZE-1)//CAN_FRAG_SIZE
    for i in range(total):
        offset=i*CAN_FRAG_SIZE
        chunk=payload[offset:offset+CAN_FRAG_SIZE]
        hdr=bytes([frag_hdr(i,total),pkt_seq,len(chunk)])
        data=hdr+chunk
        bus.send(can.Message(arbitration_id=ext_id,is_extended_id=True,data=data))

def send_packet(bus,dst,msg_type,payload):
    global pkt_seq_counter
    seq=pkt_seq_counter
    pkt_seq_counter=(pkt_seq_counter+1)&0xFF
    if dst==CAN_ADDR_BCAST or msg_type==CAN_TYPE_HEARTBEAT:  
        #如果是广播,心跳,空包:直接发,不进pending队列
        send_frames(bus,dst,msg_type,seq,payload)
        return
        #单播数据:加入pending队列
    tx_pending[seq]={"dst":dst,
                     "type":msg_type,
                     "payload":payload,
                     "retry":0,
                     "last_tick":time.time()
                     }
    print(f"[TX-PKT] SEQ:{seq} DST:0x{dst:02X} LEN:{len(payload)}")
    send_frames(bus,dst,msg_type,seq,payload)

def send_ack(bus,dst,pkt_seq,status):
    ext_id=can_id_pack(CAN_ADDR_HOST,dst,CAN_TYPE_ACK)
    data=bytes([pkt_seq,status])
    bus.send(can.Message(arbitration_id=ext_id,is_extended_id=True,data=data))

def handle_rx_data(bus,src,dst,data):
    if len(data)<CAN_FRAG_HDR_LEN:
        return
    b0=data[0]
    seq=frag_get_seq(b0)
    total=frag_get_total(b0)
    pkt_seq=data[1]
    clen=data[2]
    if total==0 or clen>CAN_FRAG_SIZE or (CAN_FRAG_HDR_LEN+clen)>len(data):
        return
    key=(src,pkt_seq)
    if seq==0:
        #若是首帧,或者遇到乱序的新包,重建上下文
        reasm_pool[key]={"buf":bytearray(),
                         "last_tick":time.time(),
                         "total":total,
                         "recv_frag":set()}
    if key not in reasm_pool:
        return
    ctx=reasm_pool[key]
    if seq in ctx["recv_frag"]:
        return
    ctx["recv_frag"].add(seq)
    ctx["buf"].extend(data[CAN_FRAG_HDR_LEN:CAN_FRAG_HDR_LEN+clen])
    ctx["last_tick"]=time.time()
    if seq==total-1:
        payload=bytes(ctx["buf"])
        print(f"\n[RX-OK] FROM:0x{src:02X} SEQ:{pkt_seq} LEN:{len(payload)} DATA:{payload.hex(' ')}")
        if dst!=CAN_ADDR_BCAST:
            send_ack(bus,src,pkt_seq,CAN_ACK_OK)
        del reasm_pool[key]

def handle_ack(bus,src,data):
    if len(data)<2:
        return
    pkt_seq=data[0]
    status=data[1]
    if pkt_seq not in tx_pending:
        return
    if status==CAN_ACK_OK:
        print(f"[ACK-OK] 板子已收到 SEQ:{pkt_seq}")
        del tx_pending[pkt_seq]
    elif status==CAN_ACK_RETRY:
        print(f"[ACK-RETRY] 板子要求重传 SEQ:{pkt_seq}")
        tx_pending[pkt_seq]["last_tick"]=time.time()-TX_ACK_TIMEOUT_MS

def handle_rx(bus,msg):
    if not msg.is_extended_id:
        return
    ext_id=msg.arbitration_id
    data=bytes(msg.data)
    src=can_id_get_src(ext_id)
    dst=can_id_get_dst(ext_id)
    mtype=can_id_get_type(ext_id)
    if dst!=CAN_ADDR_HOST and dst!=CAN_ADDR_BCAST:
        return
    if mtype==CAN_TYPE_DATA:
        handle_rx_data(bus,src,dst,data)
    elif mtype==CAN_TYPE_ACK:
        handle_ack(bus,src,data)
    elif mtype==CAN_TYPE_HEARTBEAT:
        print(f"[RX-HB] FROM:0x{src:02X} DATA:{data.hex(' ')}")

def tx_poll(bus):
    now=time.time()
    to_remove=[]
    for pkt_seq,p in tx_pending.items():
        if now-p["last_tick"]<TX_ACK_TIMEOUT_MS:
            continue
        if p["retry"]>=TX_MAX_RETRY:
            print(f"[TX-LOST] 重传达到上限，丢弃 SEQ:{pkt_seq}")
            to_remove.append(pkt_seq)
            continue
        p["retry"]+=1
        p["last_tick"]=now
        print(f"[TX-RETRY] 超时重传 SEQ:{pkt_seq},第{p['retry']}次")
        send_frames(bus,p["dst"],p["type"],pkt_seq,p["payload"])
    for k in to_remove:
        del tx_pending[k]

def reasm_poll(bus):
    now=time.time()
    to_remove=[]
    for key,ctx in reasm_pool.items():
        if now-ctx["last_tick"]>REASM_TIMEOUT_MS:
            src,pkt_seq=key
            print(f"[RX-TMO] 半包超时，请求板子重传 SEQ:{pkt_seq}")
            send_ack(bus,src,pkt_seq,CAN_ACK_RETRY)
            to_remove.append(key)
    for k in to_remove:
        del reasm_pool[k]

def main():
    print(f"正在打开CAN设备(接口:{CAN_INTERFACE},通道:{CAN_CHANNEL})...")
    try:
        bus=can.Bus(interface=CAN_INTERFACE,channel=CAN_CHANNEL,bitrate=CAN_BITRATE)
        print("CAN初始化完成,开始通信...\n")
    except Exception as e:
        print(f"打开CAN失败:{e}")
        return
    last_send_time=0.0
    try:
        while True:
            msg=bus.recv(timeout=0.01)
            if msg is not None:
                handle_rx(bus,msg)
            tx_poll(bus)
            reasm_poll(bus)
            now=time.time()
            if now-last_send_time>=2.0:
                last_send_time=now
                test_payload=bytes([0x10,0xAA,0xBB,0xCC,0xDD,0xEE,0x11,0x22,0x33,0x44,0x55,0x66])
                print("\n----发送测试单播数据包----")
                send_packet(bus,CAN_ADDR_BOARD_A,CAN_TYPE_DATA,test_payload)
    except KeyboardInterrupt:
        print("\n收到退出指令,关闭总线")
    finally:
        bus.shutdown()

if __name__=="__main__":
    main()
