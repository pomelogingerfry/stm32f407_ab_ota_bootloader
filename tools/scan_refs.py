import argparse
import struct
import sys


APP_A_BASE = 0x08040000
APP_B_BASE = 0x08080000
SLOT_SIZE = 0x00040000
SRAM_LO = 0x20000000
SRAM_HI = 0x20020000


def read_bin(path):
    with open(path, "rb") as f:
        return f.read()


def scan_words(data, lo, hi):
    hits = []
    last = len(data) - 4
    for off in range(0, last + 1, 4):
        v = struct.unpack_from("<I", data, off)[0]
        if lo <= v < hi:
            hits.append((off, v))
    return hits


def relocate(data, src_base, dst_base):
    buf = bytearray(data)
    delta = dst_base - src_base
    fixed = 0
    for off, v in scan_words(data, src_base, src_base + SLOT_SIZE):
        struct.pack_into("<I", buf, off, (v + delta) & 0xFFFFFFFF)
        fixed += 1
    return bytes(buf), fixed


def vector_info(data):
    sp, pc = struct.unpack_from("<II", data, 0)
    return sp, pc


def slot_of_pc(pc):
    entry = pc & 0xFFFFFFFE
    if APP_A_BASE <= entry < APP_A_BASE + SLOT_SIZE:
        return "A"
    if APP_B_BASE <= entry < APP_B_BASE + SLOT_SIZE:
        return "B"
    return "?"


def cmd_info(args):
    data = read_bin(args.file)
    sp, pc = vector_info(data)

    refs_a = scan_words(data, APP_A_BASE, APP_A_BASE + SLOT_SIZE)
    refs_b = scan_words(data, APP_B_BASE, APP_B_BASE + SLOT_SIZE)

    print(f"文件      : {args.file}")
    print(f"大小      : {len(data)} bytes")
    print(f"初始 SP   : 0x{sp:08X}  {'OK' if SRAM_LO <= sp <= SRAM_HI else 'INVALID'}")
    print(f"初始 PC   : 0x{pc:08X}  链接到 Slot {slot_of_pc(pc)}")
    print()

    total = len(refs_a) + len(refs_b)
    if refs_a:
        print(f"指向 Slot A (0x{APP_A_BASE:08X}) 的引用: {len(refs_a)} 处")
    if refs_b:
        print(f"指向 Slot B (0x{APP_B_BASE:08X}) 的引用: {len(refs_b)} 处")
    if total:
        ratio = total * 4 / len(data) * 100
        print(f"合计 {total} 处，占文件 {ratio:.2f}%")
    else:
        print("未发现指向任一槽的引用")


def cmd_list(args):
    data = read_bin(args.file)
    if args.slot == "A":
        lo, hi = APP_A_BASE, APP_A_BASE + SLOT_SIZE
    else:
        lo, hi = APP_B_BASE, APP_B_BASE + SLOT_SIZE

    hits = scan_words(data, lo, hi)
    print(f"扫描范围: 0x{lo:08X} ~ 0x{hi:08X}")
    print(f"找到 {len(hits)} 处")
    print()

    for i, (off, v) in enumerate(hits):
        if args.max and i >= args.max:
            print(f"  ... 还有 {len(hits) - args.max} 处")
            break
        tag = ""
        if 4 <= off < 0x188:
            tag = "  (向量表)"
        print(f"  offset 0x{off:05X} -> 0x{v:08X}{tag}")


def cmd_relocate(args):
    data = read_bin(args.file)
    out, fixed = relocate(data, APP_A_BASE, APP_B_BASE)

    with open(args.output, "wb") as f:
        f.write(out)

    left_a = scan_words(out, APP_A_BASE, APP_A_BASE + SLOT_SIZE)
    left_b = scan_words(out, APP_B_BASE, APP_B_BASE + SLOT_SIZE)
    sp, pc = vector_info(out)

    print(f"输入      : {args.file} ({len(data)} bytes)")
    print(f"输出      : {args.output} ({len(out)} bytes)")
    print(f"修补      : {fixed} 处  0x{APP_A_BASE:08X} -> 0x{APP_B_BASE:08X}")
    print(f"残留 A    : {len(left_a)} 处")
    print(f"到达 B    : {len(left_b)} 处")
    print(f"新 PC     : 0x{pc:08X}  链接到 Slot {slot_of_pc(pc)}")
    print()

    ok = len(left_a) == 0 and fixed == len(left_b)
    print("结果: PASS" if ok else "结果: FAIL")
    return 0 if ok else 1


def main():
    parser = argparse.ArgumentParser(description="扫描/重定位 STM32 固件中的绝对地址")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_info = sub.add_parser("info", help="查看固件链接信息与引用统计")
    p_info.add_argument("file")
    p_info.set_defaults(func=cmd_info)

    p_list = sub.add_parser("list", help="列出所有绝对地址引用")
    p_list.add_argument("file")
    p_list.add_argument("--slot", choices=("A", "B"), default="A")
    p_list.add_argument("--max", type=int, default=30)
    p_list.set_defaults(func=cmd_list)

    p_rel = sub.add_parser("relocate", help="把固件从 Slot A 重定位到 Slot B")
    p_rel.add_argument("file")
    p_rel.add_argument("-o", "--output", required=True)
    p_rel.set_defaults(func=cmd_relocate)

    args = parser.parse_args()
    return args.func(args) or 0


if __name__ == "__main__":
    sys.exit(main())