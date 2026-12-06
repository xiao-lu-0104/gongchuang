# 生物质能电动车

| 内容 | 入口 |
|---|---|
| STM32F401 Keil 工程 | [jsmcv520_uart.uvprojx](JSMCV520_UART/MDK-ARM/jsmcv520_uart.uvprojx) |
| 可烧录固件 | [jsmcv520_uart.hex](JSMCV520_UART/jsmcv520_uart.hex) |
| NFC 接线与串口抓包 | [操作说明](JSMCV520_UART/README.md) |
| 赛题和模块手册 | [资料](资料/) |
| JQ8900 播报音频 | [31 段 MP3](音频/JQ8900_丝路31地名/MP3/) · [编号对照](音频/JQ8900_丝路31地名/编号对照.txt) |

## 编译与 NFC 测试

1. 用 Keil MDK 打开上面的工程。工程使用 STM32F401CCU6、Arm Compiler 5 和 STM32CubeF4 V1.28.3。换电脑时，把工程引用的 HAL/CMSIS 头文件和驱动源文件路径指向本机的 STM32CubeF4 安装目录。
2. 按 F7 编译，配置好 SWD 下载器后按 F8 下载。也可以直接烧录仓库里的 HEX。上电后 PC13 的 LED 每 250 ms 翻转一次。
3. 四针读卡模块的 TXD 接到 STM32 的 PA3（USART2_RX），按 **9600、8N1** 接收。电脑的 USB 转 TTL 则接 PA9（USART1_TX），串口助手设为 **115200、8N1**，刷卡后查看 `[RX ...]` 报文。两路接线和波特率切换按键见 [抓包说明](JSMCV520_UART/README.md)。

## JQ8900 播报测试

- 音频按赛题表 4 编为 `00001.mp3` 到 `00031.mp3`，从西安到罗马，每个文件只读地名。把 MP3 放在 JQ8900 内置 Flash 的根目录，保留五位数字文件名。
- USB 转 TTL 直连 JQ8900 时，使用 **3.3 V 串口电平、9600、8N1**，TXD 与 RXD 交叉并共地。在串口助手用十六进制发送 `AA 01 00 AB` 查询播放状态，发送 `AA 07 02 00 01 B4` 播放当前盘符的第一首。
- 31 段音频已在 JQ8900 上逐段播放确认。当前 STM32 工程已能记录刷卡报文，读取卡内 GB2312 文本和触发语音播报有待联调。
