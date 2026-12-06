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

OTA_CMD_START=0x01
OTA_CMD_DATA=0x02
OTA_CMD_END=0x03
OTA_CMD_ACK=0x04

ACK_TIMEOUT=3.0
MAX_RETRY=3
ACK_LEN=6

CAN_ACK_TIMEOUT=1.5
CAN_FRAG_GAP=0.0005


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
        ready=board.find_status(req_id,BOOT_ST_READY)
        if ready is not None:
            return ready
        if time.time()>=deadline:
            return None
        board.poll()
        time.sleep(0.002)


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
        if args.resume:
            print("\n=====跳过请求阶段,直接进入数据阶段=====")
        else:
            print("\n=====阶段1: 发送升级请求(APP或Bootloader均可处理)=====")
            answered=False
            for attempt in range(args.req_retries):
                board.send_ctrl(req_id,fw_total_len,fw_total_crc)
                print(f"[TX] CTRL REQ 0x{req_id:08X} (第{attempt+1}次)")
                ev=board.wait_status([BOOT_ST_UPGRADE_REQ,BOOT_ST_READY],args.req_timeout,req_id)
                if ev is not None:
                    print(f"[OK] 板子已响应:{boot_status_name(ev['status'])}")
                    answered=True
                    break
            if not answered:
                print("[ERROR] 板子没有响应升级请求,检查CAN连接/波特率/地址")
                return 1

            if args.status_only:
                print("\n=====--status-only: 只查看板子状态,不发送固件=====")
                deadline=time.time()+args.status_watch
                while time.time()<deadline:
                    board.poll()
                    time.sleep(0.01)
                board.print_history()
                return 0

        print("\n=====阶段2: 等待Bootloader就绪(收到READY)=====")
        ready=wait_ready(board,req_id,args.ready_timeout)
        if ready is None:
            if args.resume:
                print("[INFO] 没有等到READY,仍然尝试直接发送数据")
            else:
                print("[ERROR] Bootloader没有进入就绪状态,升级中止")
                board.print_history()
                return 1
        else:
            print(f"[OK] Bootloader就绪,目标槽位:{slot_name(ready['slot'])}")

        fw_sp,fw_pc=struct.unpack("<II",fw_data[:8])
        if (fw_pc&0xFFFFFFFE)>=0x08080000:
            bin_slot=1
        else:
            bin_slot=0
        print(f"[INFO] 固件镜像链接槽位:{slot_name(bin_slot)} (PC=0x{fw_pc:08X})")

        if bin_slot!=ready["slot"]:
            print(f"[ERROR] 固件槽位不匹配")
            print(f"        固件是为 Slot {slot_name(bin_slot)} 构建的")
            print(f"        Bootloader 要写入 Slot {slot_name(ready['slot'])}")
            print(f"        请换用 {'app_a.bin' if ready['slot']==0 else 'app_b.bin'}")
            return 1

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

        ev=board.wait_status([BOOT_ST_DONE,BOOT_ST_ERROR],args.verify_timeout,req_id)
        if ev is not None:
            print(f"[RESULT] {boot_status_name(ev['status'])}")
        else:
            board.print_history()
        print("\n[INFO] 已发送完毕,Bootloader会写入Trial标志并重启运行新固件")
        print("[INFO] 新固件需要在APP里确认一次,否则连续3次试运行失败会自动回滚")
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