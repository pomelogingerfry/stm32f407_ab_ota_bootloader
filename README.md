# STM32F407 双区 OTA 远程升级系统

基于 STM32F407 的 Bootloader + 双 Bank OTA 升级方案，支持通过 CAN 总线或 UART 远程更新固件，具备试运行验证、失败自动回滚、标志位双备份与镜像重定位能力。应用侧移植 FreeRTOS，实现多任务实时采集与通信。

---

## 功能特性

### OTA 升级

- **双 Bank 轮换**：Bootloader 始终存在于 0x08000000，A/B 两个固件槽位轮流作为运行区与下载区
- **双通道升级**：应用层协议与传输层解耦，同一套升级流程通过编译宏切换 UART / CAN
- **可靠性机制**：逐包 ACK 确认、超时重传、CRC32 整片校验
- **试运行与回滚**：新固件写入后标记为 TRIAL，连续 3 次启动失败自动回滚至旧版本
- **标志位双备份**：升级状态结构体交替写入两个独立元数据扇区，按序列号取最新副本，防止掉电丢失
- **镜像重定位**：单份固件可在上位机侧重定位后写入任意槽位，无需维护两套构建产物
- **固件合法性四级防护**：向量表范围检查 → 整片 CRC32 校验 → 槽位归属校验 → 启动前自动回退

### 应用侧 RTOS

- **多任务架构**：CAN 接收、ADC 采集、Flash 操作、系统监控按实时性分级
- **任务解耦**：消息队列解耦 CAN 接收与 Flash 操作，低优先级任务阻塞不影响高优先级任务
- **精确周期采样**：TIM 硬件触发的 ADC + DMA 链路，1kHz 采样，乒乓缓冲
- **运行时可靠性**：栈溢出检测、堆分配失败钩子、FreeRTOS 断言定位
- **可观测性**：任务栈水位、堆余量、ADC 采样率在线监控与告警

---

## 硬件平台

| 项目 | 说明 |
|---|---|
| MCU | STM32F407ZGT6（Cortex-M4F，168MHz，1MB Flash / 192KB RAM） |
| 通信 | CAN1 @ 500kbps（PCAN-USB 适配器）／ USART3 @ 115200 |
| 调试 | ST-Link |

---

## Flash 分区布局

```
0x08000000 ┌────────────────────────┐
           │  Bootloader   128 KB   │  不可被升级覆盖
0x08020000 ├────────────────────────┤
           │  升级标志     128 KB   │  主副本
0x08040000 ├────────────────────────┤
           │  Slot A       256 KB   │  固件槽位
0x08080000 ├────────────────────────┤
           │  Slot B       256 KB   │  固件槽位
0x080C0000 ├────────────────────────┤
           │  故障记录     128 KB   │  HardFault 现场快照
0x080E0000 ├────────────────────────┤
           │  升级标志     128 KB   │  镜像副本
0x08100000 └────────────────────────┘
```

---

## OTA 协议

### 应用层数据包

```
┌──────┬──────┬─────┬──────┬──────────┬───────┐
│ AA BB│ cmd  │ seq │ len  │   data   │ CRC32 │
│  2B  │  1B  │ 2B  │  2B  │ len 字节 │  4B   │
└──────┴──────┴─────┴──────┴──────────┴───────┘
                    CRC 覆盖 cmd ~ data 末尾
```

| 命令 | 值 | 说明 |
|---|---|---|
| `OTA_CMD_START` | 0x01 | 开始传输，携带固件总长度与总 CRC |
| `OTA_CMD_DATA` | 0x02 | 数据传输 |
| `OTA_CMD_END` | 0x03 | 传输结束，触发整片校验 |
| `OTA_CMD_ACK` | 0x04 | 接收方确认 |

### 传输层差异

| | UART | CAN |
|---|---|---|
| 发送方式 | 整包连续发送 | 每帧 6 字节数据 + 2 字节序号 |
| 末帧标记 | 无 | 序号 `0xFFFF` |
| 寻址 | 无（点对点） | 29 位扩展 ID（源 + 目标 + 类型） |
| 分片开销 | 0% | 33% |

CAN 扩展 ID 格式：

```c
ext_id = (0x1A << 24) | (src << 16) | (dst << 8) | type
```

| type | 含义 |
|---|---|
| 0x03 | 数据传输 |
| 0x04 | 控制命令 |
| 0x05 | Bootloader 状态上报 |

---

## 目录结构

```
f4-ota-bootloader/
├── bootloader/              Bootloader 工程
│   ├── BOOT_OTA/            OTA 协议、状态机、升级标志管理
│   ├── FLASH_DRIVER/        Flash 读写擦除驱动
│   ├── JUMP/                跳转到应用的汇编实现
│   └── TASK_MONITOR/        看门狗任务监控
├── app_a/                   应用工程（Slot A 链接地址）
│   ├── App/                 应用模块（手写代码）
│   │   ├── Inc/             app_log.h / app_adc.h / app_cmd.h
│   │   └── Src/             app_log.c / app_adc.c / app_cmd.c
│   ├── Core/                CubeMX 生成代码
│   └── Middlewares/         FreeRTOS 内核
├── can/                     CAN 驱动与协议栈
│   ├── can_port.c           HAL 层封装、硬件复位与恢复
│   ├── can_core.c           环形缓冲、分片重组、ACK 重传
│   └── can_handler.c        业务回调
├── falsh_parttion/          Flash 分区定义
├── hardfault_capture/       HardFault 现场捕获（寄存器快照写入 Flash）
├── tools/                   Python 上位机工具
│   ├── host_can.py          CAN 收发封装与分片重组
│   ├── ota_host.py          升级主程序（支持 CAN / UART）
│   └── scan_refs.py         固件绝对地址扫描与重定位
└── notes/                   开发笔记与问题复盘
```

---

## 快速开始

### 环境要求

- Keil MDK 5.41（Arm Compiler 6）
- STM32CubeMX（如需修改外设配置）
- Python 3.8+
- `python-can` + `PCAN-Basic`（CAN 方式升级）
- `pyserial`（UART 方式升级）

### 1. 编译与烧录 Bootloader

```bash
# 用 Keil 打开 bootloader/MDK-ARM/bootloader.uvprojx
# 编译后通过 ST-Link 烧录到 0x08000000
```

**注意**：烧录时选择 `Erase Sectors`，不要用 `Erase Full Chip`，后者会清掉升级标志和两个固件槽位。

### 2. 编译应用固件

```bash
# 用 Keil 打开 app_a/MDK-ARM/app_a.uvprojx
# 编译产物位于 app_a/MDK-ARM/firmware/app/app_a.bin
```

### 3. 通过 CAN 升级

```bash
python tools/ota_host.py --file app_a.bin --transport can --addr A
```

工作流程：

```
上位机                          板子
  │                              │
  │── 升级请求 (ID 0x00000104) ──▶│  唤醒 Bootloader
  │◀── 状态 READY ───────────────│
  │── START (总长度 + 总 CRC) ──▶│  擦除目标槽
  │◀── ACK ──────────────────────│
  │── DATA × N (1024 字节/包) ──▶│  写入 Flash
  │◀── ACK × N ──────────────────│
  │── END ──────────────────────▶│  整片校验、更新标志位
  │◀── 状态 DONE ────────────────│
```

### 4. 通过 UART 升级

```bash
python tools/ota_host.py --file app_a.bin --transport uart --port COM3
```

### 5. 固件重定位（跨槽升级）

同一份固件可以写入任意槽位，需在发送前重定位：

```bash
# 查看固件链接信息与绝对地址引用统计
python tools/scan_refs.py info app_a.bin

# 从 Slot A 版本重定位到 Slot B
python tools/scan_refs.py relocate app_a.bin -o app_b.bin
```

---

## 技术要点

### Bootloader 启动流程

```
上电
  ↓
读取升级标志（主/镜像双扇区，取序号最大且 CRC 有效者）
  ↓
┌─ 标志有效 ─┐
│             │
│  state == TRIAL？── 是 ──▶ 试运行计数 +1，超限则回滚
│             │
│  校验目标槽固件（向量表 + 整片 CRC）
│             │
│  校验通过？── 否 ──▶ 切换到另一槽位
└─────────────┘
  ↓
跳转应用（重设 SP 与 VTOR）
```

### 镜像重定位原理

固件在编译时按链接地址生成，包含大量绝对地址引用（`.text` 段中的字面量、`SCB->VTOR` 赋值等）。写入另一槽位时这些地址会失效。

解决方案：上位机扫描固件中所有落在 `[0x08040000, 0x08080000)` 范围的 4 字节对齐字，改写为 `+0x40000` 后的地址，然后重新计算整片 CRC。

```python
# tools/scan_refs.py 核心逻辑
for i in range(0, len(data), 4):
    word = struct.unpack_from("<I", data, i)[0]
    if APP_A_BASE <= word < APP_A_BASE + SLOT_SIZE:
        struct.pack_into("<I", data, i, word + 0x40000)
```

实际统计：约 105 处引用，占镜像 1.5%。

### FreeRTOS 任务划分

| 任务 | 优先级 | 栈 | 职责 |
|---|---|---|---|
| `canRxTask` | 高 | 2KB | CAN 收帧、投递命令到队列 |
| `monitorTask` | 中 | 2KB | 任务表、堆统计、ADC 状态 |
| `adcTask` | 中 | 2KB | ADC 采样处理、温度换算、采样率告警 |
| `defaultTask` | 普通 | 1KB | 预留 |
| `flashTask` | 低 | 2KB | 阻塞等待队列，处理 Flash 命令 |

同步对象：

| 对象 | 类型 | 用途 |
|---|---|---|
| `cmdQueue` | 消息队列（深度 8） | CAN → Flash 命令传递 |
| `adcSem` | 计数信号量 | DMA 中断 → ADC 任务唤醒 |
| `logMutex` | 互斥量（优先级继承） | 串口输出互斥 |

---

## 开发记录

详细的调试过程与问题复盘见 `notes/` 目录：

| 文档 | 内容 |
|---|---|
| `can_record/can_bug_record.md` | CAN 通信问题排查（地址过滤、CRC、分片格式） |
| `boot_ota_record/boot_ota_protocol.md` | OTA 协议设计与流程 |
| `jump_bug_record/jump_bug_record.md` | 跨槽启动崩溃排查 |
| `freertos_record/freertos_record.md` | FreeRTOS 移植、任务解耦、ADC 采集 |
| `hardfault_capture_record/fault_capture_record.md` | HardFault 现场捕获 |
| `python_host_record/host_record.md` | 上位机工具开发 |

---

## 参考资料

- [STM32F407 参考手册 RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf)
- [FreeRTOS V11 官方文档](https://www.freertos.org/Documentation/RTOS_book.html)
- [python-can 文档](https://python-can.readthedocs.io/)