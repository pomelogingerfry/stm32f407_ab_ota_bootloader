import time
import can

# 通信与硬件配置
CAN_INTERFACE = "pcan"
CAN_CHANNEL = "PCAN_USBBUS1"
CAN_BITRATE= "500000"

#协议常量
CAN_ADDR_HOST = 0x00
CAN_ADDR_BOARD_A = 0x01
CAN_ADDR_BOARD_B = 0x02
CAN_ADDR_BCAST = 0xFF

CAN_TYPE_DATA = 0x00
CAN_TYPE_HEARTBEAT = 0x01
CAN_TYPE_ACK = 0x02

CAN_FRAG_HDR_LEN = 3
CAN_FRAG_SIZE = 5
CAN_FRAG_MAX = 15
CAN_PACKET_MAX_LEN = CAN_FRAG_SIZE * CAN_FRAG_MAX

CAN_ACK_OK = 0x00

#位运算辅助函数
def can_id_pack(src,dst,msg_type):
    return ((src&0xFF)<<16)|((dst&0xFF)<<8)|(msg_type&0xFF)

def can_id_get_src(ext_id):
    return (ext_id>>16)&0xFF

def can_id_get_dst(ext_id):
    return (ext_id>>8)&0xFF

def can_id_get_type(ext_id):
    return ext_id&0xFF

def frag_hdr(seq,total):
    return ((seq&0xFF)<<4)|(total&0xFF)

def frag_get_seq(b0):
    return (b0>>4)&0x0F

def frag_get_total(b0):
    return b0&0x0F

#发送逻辑
def send_packet(bus,dst,msg_type,payload,pkt_seq):
    
    ext_id = can_id_pack(CAN_ADDR_HOST,dst,msg_type)
    
    if len(payload)==0:
        data = bytes([frag_hdr(0,1),pkt_seq,0])
        msg=can.Message(arbitration_id=ext_id,is_extended_id=True,data=data)
        bus.send(msg)
        print(f"[TX]ID:0x{ext_id:08X} DLC:{len(data)} DATA:{data.hex('')}")
        return 
    
    total = (len(payload)+CAN_FRAG_SIZE-1) // CAN_FRAG_SIZE
    if total>CAN_FRAG_MAX:
        print("ERROR:数据过长,超过单包最大限制75字节")
        return
    
    for i in range(total):
        offset = i * CAN_FRAG_SIZE
        chunk = payload[offset:offset+CAN_FRAG_SIZE]
        
        hdr = bytes([frag_hdr(i,total),pkt_seq,len(chunk)])
        data=hdr+chunk
        
        msg=can.Message(arbitration_id=ext_id,is_extended_id=True,data=data)
        bus.send(msg)
        print(f"[TX]ID:0x{ext_id:08X} DLC{len(data)} DATA:{data.hex('')}")

#接收与重组 
reasm_buffer={0}
        
def send_ack(bus,dst,pkt_seq):
    ext_id=can_id_pack(CAN_ADDR_HOST,dst,CAN_TYPE_ACK)
    data=bytes([pkt_seq,CAN_ACK_OK])
    msg=can.Message(arbitration_id=ext_id,is_extended_id=True,data=data)
    bus.sen(msg)
    print(f"[TX-ACK]->目标:0x{dst:02X} 包序号:{pkt_seq}")
    
def handle_rx(bus,msg):
    if not msg.is_extended_id:
        return
    ext_id = msg.arbitration_id
    data=bytes(msg.data)
    
    src=can_id_get_src(ext_id)
    dst=can_id_get_dst(ext_id)
    mtype=can_id_get_type(ext_id)
    
    if dst!=CAN_ADDR_HOST and dst!=CAN_ADDR_BCAST:
        return
    
    if mtype==CAN_TYPE_HEARTBEAT:
        print(f"[RX-HB] FROM:0x{src:02X} DATA:{data.hex('')}")
        
    elif mtype==CAN_TYPE_DATA:
        if len(data)<CAN_FRAG_HDR_LEN:
            return 
        seq=frag_get_seq(data[0])
        total=frag_get_total(data[0])
        pkt_seq=data[1]
        clen=data[2]
        
        if clen>CAN_FRAG_SIZE or CAN_FRAG_HDR_LEN+clen>len(data):
            return 
        
        key=(src,pkt_seq)
        
        if seq==0:
            reasm_buffer[key]=bytearray()
        
        if key not in reasm_buffer:
            return 
        
        reasm_buffer[key].extend(data[CAN_FRAG_HDR_LEN:CAN_FRAG_HDR_LEN+clen])
        
        if seq==total-1:
            payload=bytes(reasm_buffer.pop(key))
            print(f"[RX-PKT] FROM:0x{src:02X} LEN{len(payload)} DATA:{payload.hex('')}")
            if dst!=CAN_ADDR_BCAST:
                send_ack(bus,src,pkt_seq)
                
    elif mtype==CAN_TYPE_ACK:
        if len(data)>=2:
            print(f"[RX-ACK] FROM:0x{src:02X} PKT-SEQ:{data[0]} STATUS:{data[1]}")
            
def main():
    print(f"正在打开CAN设备(接口:{CAN_INTERFACE},通道:{CAN_CHANNEL})...")
    try:
        bus=can.Bus(interface=CAN_INTERFACE,channel=CAN_CHANNEL,bitrate=CAN_BITRATE)
        print("CAN初始化完成,开始通信...")
        
    except Exception as e:
        print(f"打开CAN失败:{e},请检查")
        return 
    
    pkt_seq=0
    last_send_time=0
    
    try:
        while True:
            msg=bus.recv(timeout=0.02)
            if msg is not None:
                handle_rx(bus,msg)
                
            now=time.time()
            if now-last_send_time>=1.0:
                last_send_time=now
                
                test_payload=bytes([0xAA,0xBB,0xCC,0xDD])
                print("\n发送测试数据包...")
                send_packet(bus=bus,
                            dst=CAN_ADDR_BOARD_A,
                            msg_type=CAN_TYPE_DATA,
                            payload=test_payload,
                            pkt_seq=pkt_seq
                            )        
                pkt_seq=(pkt_seq+1)&0xFF
    
    except KeyboardInterrupt:
        print("\n收到退出指令,关闭总线")
        
    finally:
        bus.shutdown()
        
if __name__=="__main__":
    main()

        