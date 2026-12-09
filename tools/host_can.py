import struct
import time

import can

CAN_INTERFACE="pcan"
CAN_CHANNEL="PCAN_USBBUS1"
CAN_BITRATE="500000"

CAN_ADDR_HOST=0x00
CAN_ADDR_BOARD_A=0x01
CAN_ADDR_BOARD_B=0x02
CAN_ADDR_BCAST=0xFF

OTA_CAN_PREFIX=0x1A
OTA_CAN_TYPE_DATA=0x03
CAN_TYPE_CTRL=0x04
CAN_TYPE_BOOT_CTL=0x05

CAN_FRAME_DLC=8
BYTES_PER_FRAME=6
FRAG_LAST_SEQ=0xFFFF
PACKET_BUF_LEN=1036
FRAME_GAP_S=0.002

OTA_CTRL_START=0x01

BOOT_ST_UPGRADE_REQ=0x01
BOOT_ST_READY=0x10
BOOT_ST_PROGRESS=0x11
BOOT_ST_DONE=0x12
BOOT_ST_ERROR=0x13

BOOT_ST_NAME={
    BOOT_ST_UPGRADE_REQ:"UPGRADE_REQ",
    BOOT_ST_READY:"READY",
    BOOT_ST_PROGRESS:"PROGRESS",
    BOOT_ST_DONE:"DONE",
    BOOT_ST_ERROR:"ERROR",
}


def crc32(data):
    crc=0xFFFFFFFF
    for b in data:
        crc^=b
        for _ in range(8):
            if crc&1:
                crc=(crc>>1)^0xEDB88320
            else:
                crc>>=1
    return crc^0xFFFFFFFF


def can_id_pack(src,dst,msg_type,int_prefix=0):
    return ((int_prefix&0xFF)<<24)|((src&0xFF)<<16)|((dst&0xFF)<<8)|(msg_type&0xFF)


def ota_build_packet(cmd,seq,payload):
    body=struct.pack(">BHH",cmd,seq,len(payload))+payload
    return bytes([0xAA,0xBB])+body+struct.pack(">I",crc32(body))


def ota_parse_buffer(buf):
    out=[]
    idx=0
    n=len(buf)
    while idx+7<=n:
        if buf[idx]!=0xAA or buf[idx+1]!=0xBB:
            idx+=1
            continue
        cmd=buf[idx+2]
        seq=(buf[idx+3]<<8)|buf[idx+4]
        length=(buf[idx+5]<<8)|buf[idx+6]
        end=idx+7+length
        if end+4>n:
            break
        payload=buf[idx+7:end]
        recv_crc=struct.unpack(">I",buf[end:end+4])[0]
        if recv_crc==crc32(buf[idx+2:end]):
            out.append((cmd,seq,payload))
            idx=end+4
        else:
            idx+=1
    return out


def boot_status_name(status):
    if status in BOOT_ST_NAME:
        return BOOT_ST_NAME[status]
    return "0x%02X"%status


def slot_name(slot):
    if slot==0:
        return "A"
    if slot==1:
        return "B"
    return "?"


class OtaBoard:

    def __init__(self,board_addr=CAN_ADDR_BOARD_A,
                 interface=CAN_INTERFACE,channel=CAN_CHANNEL,bitrate=CAN_BITRATE):
        self.board_addr=board_addr
        self.bus=can.Bus(interface=interface,channel=channel,bitrate=bitrate)
        self.reset()

    def reset(self):
        self.req_id=0
        self.ota_buf=bytearray()
        self.ota_active=False
        self.frag_expect=0
        self.acks=[]
        self.status_history=[]

    def close(self):
        try:
            self.bus.shutdown()
        except Exception:
            pass

    def send_raw(self,ext_id,data):
        self.bus.send(can.Message(arbitration_id=ext_id,is_extended_id=True,
                                  data=bytes(data)))

    def send_fragmented(self,ext_id,payload,gap=FRAME_GAP_S):
        total=(len(payload)+BYTES_PER_FRAME-1)//BYTES_PER_FRAME
        for i in range(total):
            off=i*BYTES_PER_FRAME
            chunk=payload[off:off+BYTES_PER_FRAME]
            frag_seq=FRAG_LAST_SEQ if i==total-1 else i
            frame=bytes([frag_seq&0xFF,(frag_seq>>8)&0xFF])+chunk
            frame=frame+b"\x00"*(CAN_FRAME_DLC-len(frame))
            self.send_raw(ext_id,frame)
            if gap>0:
                time.sleep(gap)

    def send_ctrl(self,req_id,fw_size,fw_crc,cmd=OTA_CTRL_START):
        ext_id=can_id_pack(CAN_ADDR_HOST,self.board_addr,CAN_TYPE_CTRL)
        payload=bytes([cmd])+struct.pack(">III",req_id,fw_size,fw_crc)
        self.send_fragmented(ext_id,payload)

    def send_packet(self,cmd,seq,payload=b"",gap=FRAME_GAP_S):
        pkt=ota_build_packet(cmd,seq,payload)
        if len(pkt)>PACKET_BUF_LEN:
            raise ValueError("packet too long: %d > %d"%(len(pkt),PACKET_BUF_LEN))
        ext_id=can_id_pack(CAN_ADDR_HOST,self.board_addr,OTA_CAN_TYPE_DATA,OTA_CAN_PREFIX)
        self.send_fragmented(ext_id,pkt,gap)

    def poll(self):
        for _ in range(64):
            msg=self.bus.recv(timeout=0)
            if msg is None:
                return
            self.handle(msg)

    def handle(self,msg):
        if not msg.is_extended_id:
            return
        ext_id=msg.arbitration_id
        data=bytes(msg.data)
        prefix=(ext_id>>24)&0xFF
        dst=(ext_id>>8)&0xFF
        mtype=ext_id&0xFF

        if dst!=CAN_ADDR_HOST:
            return
        if prefix==OTA_CAN_PREFIX and (mtype==OTA_CAN_TYPE_DATA or mtype==CAN_TYPE_BOOT_CTL):
            self.on_ota_frame(data,mtype)
        elif mtype==CAN_TYPE_BOOT_CTL:
            self.on_boot_ctl(data)

    def on_boot_ctl(self,data):
        if len(data)<15:
            return
        info={
            "status":data[0],
            "slot":data[1],
            "err":data[2],
            "req_id":struct.unpack(">I",data[3:7])[0],
            "total":struct.unpack(">I",data[7:11])[0],
            "done":struct.unpack(">I",data[11:15])[0],
        }
        if not self.status_history or self.status_history[-1]["status"]!=info["status"]:
            self.status_history.append(info)

    def on_ota_frame(self,data,mtype=OTA_CAN_TYPE_DATA):
        if len(data)<2:
            return
        seq=data[0]|(data[1]<<8)
        if seq==0:
            self.ota_buf=bytearray()
            self.ota_active=True
            self.frag_expect=0
        if not self.ota_active:
            return
        if seq!=FRAG_LAST_SEQ and seq!=self.frag_expect:
            self.ota_active=False
            return
        self.ota_buf.extend(data[2:2+BYTES_PER_FRAME])
        if len(self.ota_buf)>PACKET_BUF_LEN:
            self.ota_active=False
            return
        if seq==FRAG_LAST_SEQ:
            self.ota_active=False
            buf=bytes(self.ota_buf)
            if mtype==CAN_TYPE_BOOT_CTL:
                self.on_boot_ctl(buf)
                return
            for cmd,ota_seq,payload in ota_parse_buffer(buf):
                if cmd==0x04 and len(payload)>=1:
                    self.acks.append((ota_seq,payload[0]))
        else:
            self.frag_expect+=1

    def wait_ack(self,seq,timeout):
        deadline=time.time()+timeout
        while True:
            self.poll()
            for ack_seq,status in self.acks:
                if ack_seq==seq:
                    return status==0
            if time.time()>=deadline:
                return None
            time.sleep(0.002)

    def send_and_wait_ack(self,cmd,seq,payload=b"",timeout=1.5,retries=3):
        for attempt in range(retries+1):
            self.acks=[]
            self.send_packet(cmd,seq,payload)
            res=self.wait_ack(seq,timeout)
            if res is True:
                return True
            if res is False:
                print("[WARN] seq=%d 收到NACK,重发(%d/%d)"%(seq,attempt+1,retries))
            elif attempt<retries:
                print("[WARN] seq=%d 等待ACK超时,重发(%d/%d)"%(seq,attempt+1,retries))
        return False

    def wait_status(self,statuses,timeout,req_id=None):
        deadline=time.time()+timeout
        while True:
            self.poll()
            for ev in self.status_history:
                if ev["status"] not in statuses:
                    continue
                if req_id is not None and ev["req_id"]!=req_id:
                    continue
                return ev
            if time.time()>=deadline:
                return None
            time.sleep(0.002)

    def find_status(self,req_id,status):
        for ev in self.status_history:
            if ev["status"]==status and ev["req_id"]==req_id:
                return ev
        return None

    def print_history(self):
        if not self.status_history:
            print("  (没有收到板子任何状态)")
            return
        last=self.status_history[-1]
        print("  板子最后状态: %s slot=%s"%(boot_status_name(last["status"]),slot_name(last["slot"])))
        names=[]
        for ev in self.status_history:
            name=boot_status_name(ev["status"])
            if name not in names:
                names.append(name)
        print("  状态轨迹: "+" -> ".join(names))