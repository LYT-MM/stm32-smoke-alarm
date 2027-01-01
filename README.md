# STM32 烟雾监测报警系统

基于 **STM32F103C8T6 + MQ-2 烟雾传感器 + ESP8266** 的烟雾监测报警系统，支持本地声光报警、继电器风扇联动、OLED 显示、OneNET/EMQX 双平台 MQTT 上报与远程控制。

## 功能特性

- **烟雾采集**：MQ-2 模拟输出经 10kΩ + 10kΩ 电阻分压后接入 PA1（ADC1_IN1），按 Rs/R0 曲线换算 ppm
- **自动标定**：上电预热 60s 后，在洁净空气中 20 次采样标定 R0
- **滤波**：一阶低通（`ppm = 0.8*旧值 + 0.2*新值`）抑制读数跳动
- **报警逻辑**：默认阈值 100ppm，回落到 80ppm 才解除（20ppm 迟滞，防止临界抖动）
- **本地报警**：无源蜂鸣器（TIM2 中断翻转输出 2.5kHz 方波）+ 5V 继电器驱动风扇
- **本地显示**：0.96 寸 OLED 显示浓度、阈值、报警状态、云端连接状态
- **数据上报**：每约 2.5s 通过 ESP8266（AT 指令）向 OneNET 与 EMQX 各上报一次 JSON
- **远程控制**（MQTT 下发 `lihaibo/cmd`）：
  - `{"cmd":"th","value":150}` 修改报警阈值（范围 1–9999）
  - `{"cmd":"fan","value":"on"}` / `"off"` / `"auto"` 强制开关风扇或恢复自动
  - `{"cmd":"cal"}` 远程重新标定
- **断线恢复**：连续 3 次发送失败判定掉线，约 10s 自动重连；掉线期间本地报警不受影响

## 硬件连接

| 模块 | 引脚 | 说明 |
|---|---|---|
| MQ-2 AO | PA1 (ADC1_IN1) | 5V 供电，AO 经 10k+10k 分压（满量程 2.5V） |
| 无源蜂鸣器 | PB12 | TIM2 更新中断 5kHz 翻转 → 2.5kHz 方波 |
| 继电器/风扇 | PB13 | 高电平吸合，风扇串在 5V 与 COM/NO 之间 |
| OLED (SSD1306) | PB8 / PB9 | 软件 I2C |
| ESP8266 (ATK-MW8266D) | PA9 / PA10 | USART1，AT 指令连 WiFi/MQTT |

## 软件结构

```
User/main.c              主循环：采集、滤波、报警、显示、上报、命令处理
Hardware/SmokeSensor.c   ADC 采样、分压还原、Rs/R0→ppm 换算、标定
Hardware/Buzzer.c        TIM2 中断输出 2.5kHz 方波
Hardware/Fan.c           继电器控制
Hardware/OLED.c          OLED 驱动与字库
Hardware/ESP8266.c       AT 指令连 WiFi、MQTT 连接/发布/订阅、命令轮询
delay/                   微秒/毫秒延时
Start/                   Cortex-M3 内核、系统时钟与 STM32F10x 中容量启动文件
Library/                 标准外设库（ADC、GPIO、RCC、TIM、USART、misc）
```

## 编译与运行

1. 使用 Keil MDK5（工程配置为 ARM Compiler 5.06 update 5、Keil.STM32F1xx_DFP 2.2.0）打开 `Project.uvprojx`
2. 在 `Hardware/ESP8266.h` 中填入自己的 WiFi 和 OneNET 参数：
   ```c
   #define WIFI_SSID          "你的WiFi名称"
   #define WIFI_PASSWORD      "你的WiFi密码"
   #define ONENET_PRODUCT_ID  "你的产品ID"
   #define ONENET_CLIENT_ID   "设备名称"
   #define ONENET_USERNAME    "你的产品ID"
   #define ONENET_PASSWORD    "OneNET 鉴权 token"
   #define ONENET_MQTT_HOST   "你的产品ID.mqtts.acc.cmcconenet.cn"
   ```
3. 选择 Rebuild 编译，生成 `Objects/Project.hex`。首次烧录前，在 Options for Target → Debug 中选择实际使用的调试器，确认下载设置后烧录到 STM32F103C8T6。
4. 上电后需在洁净空气中预热约 60 秒完成标定

> 公共 EMQX（`broker.emqx.io`）的主题为 `lihaibo/sensor`（上报）与 `lihaibo/cmd`（命令），可自行修改。

## 测试

项目附带核心测试用例（16 条），覆盖上电显示、供电与 ADC 输入、预热标定、阈值触发与迟滞边界、蜂鸣器波形、继电器联动、上报周期、远程控制、掉线重连、稳定性等，见 [docs/测试用例.txt](docs/测试用例.txt)。

## 说明

- 本项目为课程实践项目，基于 STM32F10x 标准外设库开发，仅用于学习交流。
- `ESP8266.h` 中的账号信息已做脱敏处理，请使用自己的 WiFi 与 OneNET 参数。
