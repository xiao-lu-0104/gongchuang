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

## 5. 关键参数（`Core/Src/main.c` 的 `USER CODE BEGIN PD`）

| 宏 | 默认值 | 说明 |
|---|---|---|
| `CARD_MFC_FIRST_BLOCK` / `CARD_MFC_LAST_BLOCK` | `1u` / `15u` | Classic 卡扫描的块范围（尾块 3/7/11/15 自动跳过） |
| `CARD_KEY_A_DEFAULT` | `FF×6` | 出厂密钥；现场换过密钥要改这里 |
| `CARD_UL_FIRST_PAGE` / `CARD_UL_READ_COUNT` | `4u` / `6u` | Ultralight/NTAG 起始页与读取次数（每次读 4 页） |
| `CARD_TEXT_MAX` | `40u` | 播报文本缓冲区 |
| `CARD_POLL_TIMEOUT_MS` | `300u` | 单次寻卡超时 |
| `CARD_MISS_LIMIT` | `3u` | 连续几次无卡判定卡已离开 |

## 6. 已知限制

- 只支持 ISO14443A（MIFARE Classic / Ultralight / NTAG），不支持 14443B、Felica、银行卡
- 一次只寻一张卡（`InListPassiveTarget` 的 `MaxTg = 1`）
- 不做 NDEF 解析，直接把数据块里「最长的一段可读字符」当结果
- 驱动为**轮询**实现（HAL 阻塞收发），寻卡期间主循环被占用约 100~300 ms

## 7. 版本

- **2026-11-06** 首次提交：PN532 HSU 驱动 + 读卡/文本提取流程，驱动放在 `HW/` 避免被 CubeMX 覆盖
