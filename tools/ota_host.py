import argparse
import os
import random
import struct
import sys
import time
import zlib

from host_can import (
    BOOT_ST_DONE, BOOT_ST_ERROR, BOOT_ST_PROGRESS, BOOT_ST_READY,
    BOOT_ST_UPGRADE_REQ, CAN_ADDR_BOARD_A, CAN_ADDR_BOARD_B,
    CAN_BITRATE, CAN_CHANNEL, CAN_INTERFACE, OtaBoard,
    boot_status_name, slot_name,
)

OTA_HEAD_0=0xAA
OTA_HEAD_1=0xBB
OTA_MAX_DATA_LEN=256

APP_A_BASE=0x08040000
APP_B_BASE=0x08080000
SLOT_SIZE=0x00040000

OTA_CMD_START=0x01
OTA_CMD_DATA=0x02
OTA_CMD_END=0x03
OTA_CMD_ACK=0x04

ACK_TIMEOUT=3.0
MAX_RETRY=3
ACK_LEN=6



def clac_zlib_crc32(body_bytes:bytes)->int:
    return zlib.crc32(body_bytes)&0xFFFFFFFF


def clac_whole_firmware_crc32(fw_bytes:bytes)->int:
    return zlib.crc32(fw_bytes)&0xFFFFFFFF


def build_frame(cmd:int,seq:int,payload:bytes)->bytes:
    body=struct.pack(">BHH",cmd,seq,len(payload))+payload
    crc_body=clac_zlib_crc32(body)
    return bytes([OTA_HEAD_0,OTA_HEAD_1])+body+struct.pack(">I",crc_body)


def drain_input(ser,duration:float):
    t0=time.time()
    dumped=bytearray()
    while time.time()-t0<duration:
        n=getattr(ser,"in_waiting",0)
        if n<=0:
            time.sleep(0.01)
            continue
        chunk=ser.read(n)
        if chunk:
            dumped+=chunk
    return bytes(dumped)


def send_frame_wait_ack(ser,cmd:int,seq:int,payload:bytes)->bool:
    tx_frame=build_frame(cmd,seq,payload)
    for retry in range(MAX_RETRY):
        ser.reset_input_buffer()
        ser.write(tx_frame)
        ser.flush()
        print(f"发送帧: cmd=0x{cmd:02X} seq={seq} len={len(payload)} 共{len(tx_frame)}字节")
        buf=bytearray()
        t0=time.time()
        got_ack=False
        while time.time()-t0<ACK_TIMEOUT:
            n=ser.in_waiting
            if n>0:
                buf+=ser.read(n)
            while True:
                idx=buf.find(bytes([OTA_HEAD_0,OTA_HEAD_1]))
                if idx<0:
                    if len(buf)>1:
                        buf=buf[-1:]
                    break
                if idx>0:
                    buf=buf[idx:]
                if len(buf)<ACK_LEN:
                    break
                ack_cmd=buf[2]
                ack_status=buf[3]
                ack_seq=(buf[4]<<8)|buf[5]
                if ack_cmd==OTA_CMD_ACK:
                    del buf[0:ACK_LEN]
                    if ack_status==0 and ack_seq==seq:
                        got_ack=True
                        break
                    if ack_status!=0:
                        print(f"[WARN] seq={seq} NACK status={ack_status}")
                    continue
                del buf[0:1]
            if got_ack:
                break
            time.sleep(0.005)
        if got_ack:
            return True
        print(f"[WARN] seq={seq} 第{retry+1}次等待ACK超时({ACK_TIMEOUT}s)")
    return False


def run_uart(args):
    global ACK_TIMEOUT
    import serial
    ACK_TIMEOUT=args.ack_timeout

    with open(args.file,"rb") as f:
        fw_data=f.read()
    fw_total_len=len(fw_data)
    fw_total_crc=clac_whole_firmware_crc32(fw_data)
    if fw_total_len==0:
        print("[ERROR] 固件为空")
        return 1
    print(f"固件总大小:{fw_total_len} bytes")
    print(f"固件整体CRC32:0x{fw_total_crc:08X}")

    ser=serial.Serial(port=args.port,baudrate=args.baud,timeout=0.01)
    if not ser.is_open:
        print("[ERROR] 串口打开失败,请检测串口是否被占用")
        return 1

    try:
        ser.dtr=False
        ser.rts=False
        time.sleep(args.start_delay)
        tail=drain_input(ser,0.2)
        if tail:
            print(f"[INFO] 丢弃启动前的残留字节 {len(tail)} 个")

        seq_num=0
        start_payload=struct.pack(">II",fw_total_len,fw_total_crc)
        print("\n=====发送OTA_CMD_START启动包=====")
        print(f"OTA_CMD_START payload: fw_total_len={fw_total_len}, fw_total_crc=0x{fw_total_crc:08X}")
        print("[INFO] bootloader擦除Flash需要数秒,START的ACK可能明显变慢,请耐心等待")
        if not send_frame_wait_ack(ser,OTA_CMD_START,seq_num,start_payload):
            print("[ERROR] START包应答失败,升级中止")
            return 1
        print(f"[OK] seq={seq_num} START已应答")
        seq_num+=1

        print("\n=====开始发送OTA_CMD_DATA固件数据包=====")
        offset=0
        total_chunks=(fw_total_len+OTA_MAX_DATA_LEN-1)//OTA_MAX_DATA_LEN
        done_chunks=0
        last_print=0.0
        while offset<fw_total_len:
            chunk=fw_data[offset:offset+OTA_MAX_DATA_LEN]
            if not send_frame_wait_ack(ser,OTA_CMD_DATA,seq_num,chunk):
                print(f"[ERROR] seq={seq_num} DATA包应答失败,升级中止")
                return 1
            offset+=len(chunk)
            done_chunks+=1
            now=time.time()
            if done_chunks==total_chunks or now-last_print>1.0:
                last_print=now
                print(f"[OK] seq={seq_num:4d} offset={offset:6d}/{fw_total_len} chunk={done_chunks}/{total_chunks}")
            seq_num+=1

        print("\n=====发送OTA_CMD_END结束包=====")
        print("[INFO] bootloader校验整体CRC并写标志,END的应答可能很慢")
        if not send_frame_wait_ack(ser,OTA_CMD_END,seq_num,b""):
            print("[ERROR] END包应答失败,升级中止")
            return 1
        print("\n[INFO] 全部帧发送完成!")
        print("[INFO] Bootloader:校验整体CRC,写boot_flag,Trial试运行标记")
        return 0
    finally:
        ser.close()


def wait_ready(board,req_id,timeout):
    deadline=time.time()+timeout
    while True:
        if req_id is None:
            for ev in board.status_history:
                if ev["status"]==BOOT_ST_READY:
                    return ev
        else:
            ready=board.find_status(req_id,BOOT_ST_READY)
            if ready is not None:
                return ready
        if time.time()>=deadline:
            return None
        board.poll()
        time.sleep(0.002)


def relocate_image(data,src_base,dst_base):
    if src_base==dst_base:
        return data

    buf=bytearray(data)
    delta=dst_base-src_base
    fixed=0
    for off in range(0,len(buf)-3,4):
        v=struct.unpack_from("<I",buf,off)[0]
        if src_base<=v<src_base+SLOT_SIZE:
            struct.pack_into("<I",buf,off,(v+delta)&0xFFFFFFFF)
            fixed+=1
    if fixed:
        print(f"[INFO]重定位 {fixed}处指针:0x{src_base:08X} -> 0x{dst_base:08X}")
    return bytes(buf)


def run_can(args):
    if isinstance(args.addr,int):
        board_addr=args.addr
    elif args.addr in (None,"A","a","1"):
        board_addr=CAN_ADDR_BOARD_A
    else:
        board_addr=CAN_ADDR_BOARD_B

    with open(args.file,"rb") as f:
        fw_data=f.read()
    fw_total_len=len(fw_data)
    fw_total_crc=clac_whole_firmware_crc32(fw_data)
    if fw_total_len==0:
        print("[ERROR] 固件为空")
        return 1
    print(f"固件总大小:{fw_total_len} bytes")
    print(f"固件整体CRC32:0x{fw_total_crc:08X}")

    try:
        board=OtaBoard(board_addr=board_addr,
                       interface=args.interface,
                       channel=args.channel,
                       bitrate=args.bitrate)
    except Exception as e:
        print(f"[ERROR] 打开CAN失败:{e}")
        return 1

    req_id=args.req_id if args.req_id is not None else random.randint(1,0x7FFFFFFF)
    print(f"[INFO] 升级请求号 req_id=0x{req_id:08X} 目标板地址=0x{board_addr:02X}")

    try:
        if args.status_only:
            print("\n=====--status-only: 只监听板子状态=====")
            deadline=time.time()+args.status_watch
            while time.time()<deadline:
                board.poll()
                time.sleep(0.01)
            board.print_history()
            return 0

        print("\n=====阶段1: 等待Bootloader就绪(收到READY)=====")
        print("[INFO] 请先让板子进入Bootloader(断电重启时bootloader会等待5秒)")
        ready=wait_ready(board,None,args.ready_timeout)
        if ready is None:
            print("[ERROR] 没有等到Bootloader,请确认:")
            print("        1. 板子已进入Bootloader(上电后5秒内)")
            print("        2. CAN接线和波特率正确")
            board.print_history()
            return 1
        print(f"[OK] Bootloader就绪,目标槽位:{slot_name(ready['slot'])}")

        target_base=APP_A_BASE if ready["slot"]==0 else APP_B_BASE
        other_base=APP_B_BASE if ready["slot"]==0 else APP_A_BASE
        fw_data=relocate_image(fw_data,other_base,target_base)
        fw_total_crc=clac_whole_firmware_crc32(fw_data)
        print(f"[INFO] 已重定位到 0x{target_base:08X},CRC32:0x{fw_total_crc:08X}")

        print("\n=====阶段3: 发送固件数据=====")
        seq_num=0
        start_payload=struct.pack(">II",fw_total_len,fw_total_crc)
        if not board.send_and_wait_ack(OTA_CMD_START,seq_num,start_payload,
                                       timeout=args.start_ack_timeout):
            print("[ERROR] START包没有应答,升级中止")
            return 1
        seq_num+=1
        print("[OK] START已应答(Flash擦除完成)")

        offset=0
        total_chunks=(fw_total_len+OTA_MAX_DATA_LEN-1)//OTA_MAX_DATA_LEN
        done_chunks=0
        last_print=0.0
        while offset<fw_total_len:
            chunk=fw_data[offset:offset+OTA_MAX_DATA_LEN]
            if not board.send_and_wait_ack(OTA_CMD_DATA,seq_num,chunk):
                print(f"[ERROR] seq={seq_num} DATA包应答失败,升级中止")
                board.print_history()
                return 1
            offset+=len(chunk)
            done_chunks+=1
            now=time.time()
            if done_chunks==total_chunks or now-last_print>1.0:
                last_print=now
                print(f"[OK] seq={seq_num:4d} offset={offset:6d}/{fw_total_len} "
                      f"chunk={done_chunks}/{total_chunks}")
            seq_num+=1

        print("\n=====阶段4: 结束并校验=====")
        if not board.send_and_wait_ack(OTA_CMD_END,seq_num,b"",
                                       timeout=args.start_ack_timeout):
            print("[WARN] END包没有应答,Bootloader可能已经在校验并重启")
        else:
            print("[OK] END已应答")

        ev=board.wait_status([BOOT_ST_DONE,BOOT_ST_ERROR],args.verify_timeout,None)
        if ev is not None:
            print(f"[RESULT] {boot_status_name(ev['status'])}")
        else:
            board.print_history()
        print("\n[INFO] 已发送完毕,Bootloader会写入Trial标志并重启运行新固件")
        print("[INFO] APP启动时会自动把Trial确认为正式版本")
        return 0
    finally:
        board.close()


def main():
    parser=argparse.ArgumentParser(description="OTA上位机(UART或CAN,带START/END包)")
    parser.add_argument("--file",required=True,help="BIN FILE")
    parser.add_argument("--transport",choices=("can","uart"),default="uart",help="通信方式,默认uart")
    parser.add_argument("--port",help="UART COM NUM (--transport uart时必填)")
    parser.add_argument("--baud",type=int,default=115200,help="UART BAUD,默认115200")
    parser.add_argument("--ack-timeout",type=float,default=ACK_TIMEOUT,help="UART等待ACK超时秒数,默认3.0")
    parser.add_argument("--start-delay",type=float,default=0.3,help="UART复位后等待bootloader就绪的秒数")

    parser.add_argument("--interface",default=CAN_INTERFACE,help="python-can接口,默认pcan")
    parser.add_argument("--channel",default=CAN_CHANNEL,help="CAN通道,默认PCAN_USBBUS1")
    parser.add_argument("--bitrate",default=CAN_BITRATE,help="CAN波特率,默认500000")
    parser.add_argument("--addr",default="A",help="目标板地址 A/B 或 1/2,默认A")
    parser.add_argument("--req-id",type=lambda x:int(x,0),default=None,help="指定升级请求号")
    parser.add_argument("--req-timeout",type=float,default=0.5,help="等待板子响应升级请求的秒数")
    parser.add_argument("--req-retries",type=int,default=8,help="升级请求重发次数")
    parser.add_argument("--ready-timeout",type=float,default=10.0,help="等待Bootloader就绪的秒数")
    parser.add_argument("--start-ack-timeout",type=float,default=8.0,help="START/END等ACK的秒数")
    parser.add_argument("--verify-timeout",type=float,default=15.0,help="等待最终结果的秒数")
    parser.add_argument("--resume",action="store_true",help="跳过请求阶段,直接给已在Bootloader的板子发数据")
    parser.add_argument("--status-only",action="store_true",help="只发请求并打印板子状态,不升级")
    parser.add_argument("--status-watch",type=float,default=8.0,help="--status-only 时观察板子状态的秒数")

    args=parser.parse_args()

    if not os.path.exists(args.file):
        print(f"[ERROR] FILE NOT EXISTS:{args.file}")
        return 1

    if args.transport=="uart":
        if not args.port:
            print("[ERROR] --transport uart 需要 --port")
            return 1
        return run_uart(args)
    return run_can(args)


if __name__=="__main__":
    sys.exit(main())