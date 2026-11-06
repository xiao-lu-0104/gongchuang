# gongchuang — 电动车 NFC 读卡器（STM32F401 + PN532）

比赛用读卡节点：读卡器装在电动车外壳内，读取场地上粘贴的 **13.56 MHz / ISO14443A** UID 标签，
把标签里存储的 **GB2312** 信息取出来，交给语音播报模块播报。

读卡部分（寻卡、认证、读块、文本提取）已全部实现；语音播报由 `App_OnCard()` 回调接入。

---

## 1. 硬件

| 器件 | 说明 |
|---|---|
| STM32F401CCU6 | 主控，HSI 16 MHz → PLL 84 MHz，APB1 42 MHz，APB2 84 MHz |
| PN532 | 13.56 MHz 读卡芯片，**HSU（UART）模式**，115200 8N1 |
| PWLink | SWD 调试/下载器 |
| 语音模块 | 已有模块，由 `App_OnCard()` 触发 |

## 2. 接线

| PN532 红板 | STM32F401CCU6 | 备注 |
|---|---|---|
| TXD | **PA10** | USART1_RX |
| RXD | **PA9** | USART1_TX |
| VCC | 5V | 红板自带 3.3 V LDO，直接喂 3.3 V 可能低于 PN532 最低工作电压 |
| GND | GND | 必须共地 |

PA9/PA10 是 5 V 容忍（FT）引脚，模块 TXD 即使 5 V 电平也安全。

**拨码开关**必须切到 HSU：`SW1 = OFF`、`SW2 = ON`（以板子丝印为准）。
I2C 是 `ON/OFF`，SPI 是 `OFF/OFF`。

## 3. 目录结构

```text
gongchuang/
├── gongchuang.ioc          CubeMX 工程文件（引脚/时钟配置的唯一来源）
├── Core/                   CubeMX 生成：main.c / gpio.c / usart.c / 中断等
├── HW/                     ★ 手写代码，CubeMX 重新生成时不会被覆盖
│   ├── pn532.c / pn532.h   PN532 HSU 驱动
│   └── dbg.c / dbg.h       串口调试打印（USART2）
├── MDK-ARM/                Keil MDK 工程（gongchuang.uvprojx）
├── EWARM/                  IAR 工程（未使用）
└── 资料/                   PN532 数据手册、PC 端测试软件、CH340 驱动
```

> `Drivers/`（HAL 库）不在仓库里，Keil 工程直接引用本机的
> `C:/Users/Laurence/STM32Cube/Repository/STM32Cube_FW_F4_V1.28.3`。
> 换电脑编译时需要改 `Options for Target → C/C++ → Include Paths`。

## 4. 编译与烧录

1. Keil MDK 5.32 打开 `MDK-ARM/gongchuang.uvprojx`
2. `Options for Target → Debug` 选择 **CMSIS-DAP Debugger**（PWLink）
3. F7 编译，F8 下载

新增 `HW/*.c` 时，需要手动把它加到工程里（`Application/User/Core` 组）；
`../HW` 已经在 Include Paths 中。

## 5. 工作流程

```mermaid
flowchart TD
    A[上电] --> B[GetFirmwareVersion + SAMConfiguration]
    B -->|失败| B2[每 500 ms 重试]
    B2 --> B
    B -->|成功| C[InListPassiveTarget 每 300 ms 寻卡]
    C -->|无卡| C
    C -->|有卡| D{UID 长度}
    D -->|4 字节 Classic| E[逐扇区 KeyA 认证 → 读 block 1~15]
    D -->|7 字节 Ultralight/NTAG| F[读 page 4~27]
    E --> G[每块提取最长可读串<br/>ASCII + GB2312，取最长]
    F --> G
    G --> H{找到文本?}
    H -->|否| I[退化为 UID 十六进制串]
    H -->|是| J[g_cardText]
    I --> J
    J --> K[App_OnCard 播报]
    K --> C
```

同一张卡只在**进入**时触发一次；卡离开需要连续 3 次无卡才复位，避免来回抖动。

## 6. 关键参数（`Core/Src/main.c` 的 `USER CODE BEGIN PD`）

| 宏 | 默认值 | 说明 |
|---|---|---|
| `CARD_MFC_FIRST_BLOCK` / `CARD_MFC_LAST_BLOCK` | `1u` / `15u` | Classic 卡扫描的块范围（尾块 3/7/11/15 自动跳过） |
| `CARD_KEY_A_DEFAULT` | `FF×6` | 出厂密钥；现场换过密钥要改这里 |
| `CARD_UL_FIRST_PAGE` / `CARD_UL_READ_COUNT` | `4u` / `6u` | Ultralight/NTAG 起始页与读取次数（每次读 4 页） |
| `CARD_TEXT_MAX` | `40u` | 播报文本缓冲区 |
| `CARD_POLL_TIMEOUT_MS` | `300u` | 单次寻卡超时 |
| `CARD_MISS_LIMIT` | `3u` | 连续几次无卡判定卡已离开 |

## 7. 接入语音模块

```c
/* main.c */
static void App_OnCard(const PN532_Target *t, const char *text, uint8_t textLen)
```

结果同时放在全局变量里，播报时可以随便取：

| 变量 | 含义 |
|---|---|
| `g_cardText` | 从标签读到的 GB2312/ASCII 字符串（NUL 结尾） |
| `g_cardTextLen` | 实际字节数 |
| `g_cardUid` / `g_cardUidLen` | 卡号（4 / 7 / 10 字节） |

## 8. 调试手段

### 8.1 串口调试口（USART2：PA2 = TX，PA3 = RX，115200 8N1）

`HW/dbg.c` 提供三个接口，不依赖 `printf` 重定向，也不需要勾 MicroLIB
（Keil 默认库的 `printf` 走 semihosting，没接调试器时会直接卡死）：

```c
Dbg_Init(&huart2);
Dbg_Printf("[CARD] UID=%02X len=%u\r\n", uid[0], len);
Dbg_Hex(buf, 16);          /* B5 E7 B6 AF ... */
```

上电后的典型日志：

```text
=== gongchuang card reader ===
[BOOT] built Nov  6 2026 21:03:11
[PN532] firmware=0x32010607, SAMConfiguration OK

[CARD] UID=B9 44 3A E6  (4 byte) ATQA=0004 SAK=08
[MFC ] blk01: 00 00 00 ...  len=0
[MFC ] blk04: B5 E7 B6 AF B3 B5 41 30 33 ...  len=9
[TEXT] len=9 str=...
[CARD] removed
```

- `CARD_DUMP_BLOCKS`（`main.c`）置 0 可关闭逐块打印
- `DBG_ENABLE`（`HW/dbg.h`）置 0 可把全部调试代码编译掉
- 电脑端用 CH340G 接 **PA2→RXD、PA3→TXD、GND**，串口助手 115200；
  要看中文记得把终端编码切到 GB2312

### 8.2 先单独验证模块

用 CH340G 把 PN532 接到电脑，修改
`资料/PN532测试软件/PN532测试软件/test.bat` 里的 `COM7` 为自己的端口，
跑 `nfc-list` 能列出卡再接到 MCU 上，可排除拨码/接线/供电问题。

### 8.3 Keil 在线调试

Watch 窗口加 `g_cardText`、`g_cardUid`、`g_cardTextLen`，放卡即可看到读到的内容。

## 9. 常见问题

| 现象 | 排查方向 |
|---|---|
| `g_cardText` 一直为空、`g_cardUidLen` 为 0 | 拨码不在 HSU；TXD/RXD 未交叉；供电不足；天线贴着金属或金属壳 |
| 能读到 UID，但 `g_cardText` 是 12 位十六进制 | 数据块密钥不是出厂值，或数据不在 block 1~15 → 改 `CARD_KEY_A_DEFAULT` / 块范围 |
| 读到的中文是乱码 | 卡里写的不是 GB2312（手机 NFC 工具写的是 NDEF/UTF-8） |
| 同一张卡反复触发播报 | `CARD_MISS_LIMIT` 太小，适当加大 |
| 一直重试初始化 | 用 `nfc-list` 确认模块本身能工作，再查 PA9/PA10 是否接反 |

## 10. 已知限制

- 只支持 ISO14443A（MIFARE Classic / Ultralight / NTAG），不支持 14443B、Felica、银行卡
- 一次只寻一张卡（`InListPassiveTarget` 的 `MaxTg = 1`）
- 不做 NDEF 解析，直接把数据块里「最长的一段可读字符」当结果
- 驱动为**轮询**实现（HAL 阻塞收发），寻卡期间主循环被占用约 100~300 ms

## 11. 版本

- **2026-11-06** 首次提交：PN532 HSU 驱动 + 读卡/文本提取流程，驱动放在 `HW/` 避免被 CubeMX 覆盖
