# 板卡硬件资料

> 板卡：Waveshare **ESP32-S3-RLCD-4.2**（SKU 33298 / 33507，含 -EN 变体）
> 核对依据：官方文档、官方原理图、官方示例、实物照片；引脚最后核对 2026-10-29；外形尺寸补充于 2026-12-15（见 [mechanical.md](mechanical.md)）。
> 引脚以**原理图**为准。官方 Interface Introduction 表里有几处已知错误，见文末“已知坑”。

## 1. 板卡概览

| 项目 | 参数 |
| --- | --- |
| 模组 | ESP32-S3-WROOM-1-N16R8 |
| MCU | ESP32-S3，Xtensa LX7 双核，最高 240 MHz |
| Flash | 16 MB（Quad SPI） |
| PSRAM | 8 MB（Octal SPI） |
| 屏幕 | 4.2" RLCD，ST7305 控制器，300×400 原生，横屏 400×300，1 bpp，无背光 |
| 音频 | ES8311 DAC + ES7210 ADC + 双麦克风 + 扬声器接口 + 功放 |
| 传感器 | SHTC3 温湿度（I²C 0x70） |
| RTC | PCF85063A（I²C 0x51），带 RTC 备份电池座 |
| 存储 | TF 卡槽，SDMMC 1-bit |
| 电池 | 18650 电池座 + 充电/放电管理 + 电池电压检测 |
| 按键 | BOOT、PWR、KEY 三个顶部按键 |
| 扩展 | 2×8 排针，2.54 mm |
| 外形尺寸 | V2：PCB 92.50×69.10 mm（背面外沿高 70.10），整体厚 14.10 mm，详见 [mechanical.md](mechanical.md) |
| USB | 一个 Type-C，原生 USB-Serial/JTAG，无 UART 桥 |
| 指示灯 | CHG（充电）、WRN（电池反接警告），都不接 GPIO |

## 2. GPIO 表

### 2.1 已使用/有明确用途的引脚

| GPIO | 功能 | 备注 |
| --- | --- | --- |
| 0 | **BOOT 按键** | 低有效，外部 10 kΩ 上拉；也是 ROM 下载模式 strapping 脚 |
| 1 | 排针 GP1 | ADC1_CH0，可用于低功耗唤醒 |
| 2 | 排针 GP2 | ADC1_CH1，可用于低功耗唤醒 |
| 3 | 排针 GP3 | JTAG 源 strapping 脚，默认浮空；外接时给明确电平 |
| 4 | **电池电压检测** | ADC1_CH3，1/3 分压（200 kΩ/100 kΩ，1%），需 12 dB 衰减，读数 ×3 |
| 5 | LCD DC/RS | ST7305 命令/数据选择 |
| 6 | LCD TE | 已接到屏幕，但本仓库/官方示例都不使用 |
| 7 | 未连接 | 官方表误标为 TP_INT；本板无触摸，原理图中为 NC |
| 8 | I²S DOUT | 主机 → ES8311（扬声器方向） |
| 9 | I²S BCLK | 音频位时钟 |
| 10 | I²S DIN | ES7210 → 主机（麦克风方向） |
| 11 | LCD SCLK | SPI 时钟 |
| 12 | LCD MOSI | SPI 数据，屏幕只写，无 MISO |
| 13 | **I²C SDA** | 与 ES8311/ES7210/PCF85063A/SHTC3 共用 |
| 14 | **I²C SCL** | 同上 |
| 15 | RTC INT | PCF85063A 中断输出 |
| 16 | I²S MCLK | 音频主时钟 |
| 17 | 排针 GP17 | ADC2_CH6（Wi-Fi 工作时不可用）；经未贴装的 R7 连到 TF 卡 CD/D3 |
| 18 | **KEY 按键** | 低有效，外部 10 kΩ 上拉；排针也引出 GP18 |
| 19 | USB D− | 原生 USB，不要占用 |
| 20 | USB D+ | 原生 USB，不要占用 |
| 21 | TF 卡 CMD | SDMMC 1-bit |
| 38 | TF 卡 CLK | SDMMC 1-bit |
| 39 | TF 卡 D0 | SDMMC 1-bit；与 JTAG 复用 |
| 40 | LCD CS | SPI 片选 |
| 41 | LCD RST | 屏幕复位 |
| 42 | 未连接 | 官方表误标为 TP_RESET；本板无触摸，原理图中为 NC |
| 43 | UART0 TX | 排针 TXD |
| 44 | UART0 RX | 排针 RXD |
| 45 | I²S LRCK | 音频左右声道时钟；也是 VDD_SPI strapping 脚 |
| 46 | 功放使能 | 高有效，外部 10 kΩ 下拉；也是 ROM log strapping 脚 |
| 47 | 未连接 | 只在模组焊盘，不在排针 |
| 48 | 未连接 | 只在模组焊盘，不在排针 |

### 2.2 不可用/慎用

| GPIO | 原因 |
| --- | --- |
| 26–32 | Flash 总线，绝对不要驱动 |
| 35–37 | Octal PSRAM 总线，绝对不要驱动（否则可能 Cache 崩溃） |
| 22–25 | ESP32-S3 上不存在 |
| 19/20 | 原生 USB D−/D+；占用后没有控制台和烧录口 |
| 0 | BOOT strapping；运行中作输入可以，但上电时被拉低会进下载模式 |
| 45 | VDD_SPI strapping；不要加外部上拉，否则可能选错 Flash 电压 |
| 46 | ROM log strapping；板上有 10 kΩ 下拉，不要加外部上拉 |

### 2.3 排针（2×8，2.54 mm）

排针在**元件面（背面）**，下面按**从背面看、从左到右**列出丝印：

| 排 | 引脚 |
| --- | --- |
| 上排 | VBUS · GND · GP19 · GP20 · TXD · RXD · SDA · SCL |
| 下排 | 3V3 · GND · GP0 · GP1 · GP2 · GP3 · GP17 · GP18 |

说明：

- `VBUS` 是 USB 5 V；`3V3` 是板载 3.3 V。
- `GP19/GP20` 是原生 USB，接外设前想清楚是否还需要控制台。
- `TXD/RXD` 是 UART0（GPIO43/44）。
- `SDA/SCL` 是共享 I²C 总线，已有四个从设备。
- `GP0` 是 BOOT，`GP18` 是 KEY，按键仍并在上面。
- `GP17` 是 ADC2，Wi-Fi 工作时不能当 ADC 用。
- `GP3` 是 strapping 脚，外接时不要悬空。

**面向屏幕时，排针左右顺序会镜像**；接线时以板子背面的丝印为准。

### 2.4 扩展时选引脚

| 场景 | 可用引脚 |
| --- | --- |
| 排针上可直接用 | **GPIO1、GPIO2**；**GPIO17**（仅 Wi-Fi 关闭时作 ADC）；**GPIO3**（注意 JTAG strapping，别悬空） |
| 放弃 UART0 后可用 | **GPIO43、GPIO44** |
| 不在排针、只能焊模组焊盘 | **GPIO7、GPIO42、GPIO47、GPIO48** |
| 绝对不要用 | **GPIO26–32**（Flash）、**GPIO35–37**（Octal PSRAM） |
| 需要保留控制台就别用 | **GPIO19/20**（原生 USB） |

## 3. 屏幕（ST7305）

| 项目 | 值 |
| --- | --- |
| 控制器 | ST7305 |
| 原生分辨率 | 300×400 |
| 横屏使用 | 400×300 |
| 色深 | 1 bpp 单色 |
| 背光 | 无，靠环境光反射 |
| 整屏缓冲 | 400×300/8 = **15,000 字节** |
| 接口 | SPI，只写，无 MISO |

| 信号 | GPIO |
| --- | --- |
| SCLK | 11 |
| MOSI | 12 |
| CS | 40 |
| DC/RS | 5 |
| RST | 41 |
| TE | 6（未使用） |

补充：

- 官方示例常用 **24 MHz** SPI；本仓库 `main/rlcd.c` 用 SPI3 **10 MHz**。
- ST7305 支持 HPM/LPM：HPM 命令 `0x38`，LPM 命令 `0x39`；HPM 约 32 Hz 自刷新，LPM 约 1 Hz。
- 屏幕在暗处看不清是正常现象，不是背光坏了。
- 插拔 Type-C 或 18650 时不要压屏幕，屏幕裂纹不在保修范围。

## 4. I²C 总线

| 设备 | 地址 | 说明 |
| --- | --- | --- |
| ES8311 | 0x18 | 音频 DAC |
| ES7210 | 0x40 或 0x42 | 双麦克风 ADC，批次不同地址可能不同 |
| PCF85063A | 0x51 | RTC |
| SHTC3 | 0x70 | 温湿度 |

- SDA=GPIO13，SCL=GPIO14；板上已有上拉，外部设备不要再加大上拉。
- 外接 I²C 设备时避开以上地址。
- SHTC3 装在屏幕后面、还被亚克力盖住，测到的更接近板内温度，不是严格的环境温度。
- RTC 中断是 GPIO15（`RTC_INT`），本仓库未使用。

## 5. 音频

| 信号 | GPIO | 方向/说明 |
| --- | --- | --- |
| MCLK | 16 | 主机 → 编解码器 |
| BCLK | 9 | 位时钟 |
| LRCK | 45 | 左右声道时钟 |
| DOUT | 8 | 主机 → ES8311（播放） |
| DIN | 10 | ES7210 → 主机（录音） |
| PA 使能 | 46 | 高有效，10 kΩ 下拉；不拉高功放静音 |

- 扬声器接口是 MX1.25 2PIN。
- 官方表里的 `DSDIN`/`ASDOUT` 是从 codec 侧命名的，容易和主机方向看反；以本表为准。
- GPIO46 同时是 ROM log strapping 脚，板上已有下拉，普通使用安全；不要额外加上拉。

## 6. TF 卡

| 项目 | 值 |
| --- | --- |
| 接口 | SDMMC 1-bit |
| CLK | GPIO38 |
| CMD | GPIO21 |
| D0 | GPIO39 |
| CS | 无（不是 SPI 模式） |
| 卡检测 | 无（CD 接地；R7 未贴装） |
| 文件系统 | FAT32 |

- 不要用 `SD.h` 的 SPI 模式；用 `SD_MMC` 或 `esp_vfs_fat_sdmmc_mount()`。
- 1-bit 模式下 D1/D2 不接，D3/CD 也不可用。
- GPIO39 与 JTAG 复用；本板 LCD 已占 40/41，外部 JTAG 本来就不方便用。

## 7. 电源、电池、开关机

| 项目 | 说明 |
| --- | --- |
| 输入 | USB-C 5 V 或 18650 电池 |
| 充电 | ETA6098 |
| 升降压 | TPS63020 |
| 3.3 V LDO | RT9193-33PB |
| 电源锁存 | U3 ECJ23001-4FCBD6 |
| 电池检测 | GPIO4，1/3 分压，200 kΩ/100 kΩ |
| 充电指示 | CHG LED，不接 GPIO |
| 反接警告 | WRN LED，不接 GPIO |

- **PWR 按键**按原理图同时接 `CHIP_PU` 和 U3 的 KEY 脚：按下即复位 SoC；U3 再根据按压时长控制电源锁存（短按开机、长按关机）。固件读不到这个键。
- **没有独立 RESET 键**；PWR 兼作复位/开关机。需要复位/重新上电时按 PWR，或重新插 USB。
- 只装电池、不插 USB 可能无法首次开机；官方 FAQ 建议先插 Type-C 激活，再拔掉用电池。
- 18650 必须是**可充电**锂电池；RTC 备份电池也必须用**可充电**的（ML1220 等），不要用 CR1220。
- RTC 备份电池座：官方产品页写 **PH1.0**，原理图符号写 **SH1.0**，下单前实测确认。

## 8. 烧录与控制台

- 只有一个 Type-C，走 ESP32-S3 原生 USB-Serial/JTAG：
  - Linux 常见 `/dev/ttyACM0`
  - VID `303A`
- **没有 UART 桥**，所以控制台默认在 USB CDC；UART0 只到排针 TXD/RXD。
- 手动进入下载模式（板上没有独立 RESET 键）：

  ```text
  按住 BOOT → 点一下 PWR（或重新插 USB）→ 松开 BOOT → 烧录
  ```

- 正常运行时按住 BOOT 上电也会进下载模式；不要在产品结构里让 BOOT 一直被拉低。

## 9. 与本仓库的关系

| 用途 | 使用引脚 |
| --- | --- |
| 屏幕 | 5 / 11 / 12 / 40 / 41 |
| BOOT 键 | 0（短按翻页，长按 ≥0.8 s 立即刷新） |
| KEY 键 | 18（已接入采样，暂未绑定功能） |
| PWR | 非 GPIO（电源锁存 + CHIP_PU 复位） |
| I²C | 13 / 14（当前固件未使用 RTC/SHTC3） |
| TF 卡（计划） | 38 / 21 / 39 |
| 电池 ADC | 4 |

当前固件只操作 BOOT；KEY/PWR 的详细说明见 [buttons.md](buttons.md)。

## 10. 已知坑

1. **官方 Interface Introduction 表有错**：里面有 `TP_INT`、`TP_RESET`、`TP_SDA`、`TP_SCL` 和 `QMI8658C` 列，但本板没有触摸和 IMU；触摸信号只是 LCD FPC 上的备用引脚，原理图中为 NC。不要按 TP_* 去用 GPIO7/42；GPIO13/14 仍是正常 I²C。
2. **ST7305 vs ST7306**：官方产品、驱动、U8g2 都写 ST7305；只有 Zephyr 板级文档写 ST7306。以 ST7305 为准。
3. **音频 DOUT/DIN 方向**：官方表从 codec 侧命名，容易看反；主机侧是 GPIO8 输出、GPIO10 输入。
4. **SD 不是 SPI**：没有 CS，别用 `SD.h` 的 SPI 模式。
5. **GPIO35/36/37 是 PSRAM**：驱动它们可能直接导致 Cache 崩溃。
6. **GPIO45/46 是 strapping**：不要加外部上拉；GPIO46 低电平会让功放静音。
7. **PWR 不是 GPIO**：不要写代码去 `gpio_get_level()` 读它；它同时拉低 `CHIP_PU`，按下会复位 SoC。

## 11. 来源

见 [sources.md](sources.md)。原理图是引脚权威；官方文档和示例用于交叉核对。
