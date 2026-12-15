# 资料来源与核对记录

> 最后核对：2026-12-15
> 原则：**引脚/电路以原理图为准**；官方文档用于确认功能；社区资料只作交叉验证。

## 1. 官方资料

| 资料 | 链接 | 用途 |
| --- | --- | --- |
| 产品文档首页 | <https://docs.waveshare.com/ESP32-S3-RLCD-4.2> | 板卡特性、板载资源、尺寸、注意事项 |
| 资源页 | <https://docs.waveshare.com/ESP32-S3-RLCD-4.2/Resources-And-Documents> | 示例、原理图、3D 文件、数据手册入口 |
| **原理图 PDF** | <https://files.waveshare.com/wiki/ESP32-S3-RLCD-4.2/ESP32-S3-RLCD-4.2-schematic.pdf> | **引脚和按键电路的权威来源** |
| 官方示例仓库 | <https://github.com/waveshareteam/ESP32-S3-RLCD-4.2> | ESP-IDF/Arduino/ESPHome/LVGL/U8g2 示例、出厂固件 |
| ESP-IDF 开发页 | <https://docs.waveshare.com/ESP32-S3-RLCD-4.2/ESP-IDF> | 环境、烧录、示例说明 |
| Arduino 开发页 | <https://docs.waveshare.com/ESP32-S3-RLCD-4.2/Arduino> | Arduino 示例、按键例程 |
| FAQ | <https://docs.waveshare.com/ESP32-S3-RLCD-4.2/FAQ> | 开关机、电池、下载模式等常见问题 |
| 产品页 | <https://www.waveshare.com/esp32-s3-rlcd-4.2.htm> | 实物图、板载资源编号图 |

### 结构/3D 文件

- V1 结构尺寸（rar，含 STEP/DXF/PDF）：<https://files.waveshare.com/wiki/ESP32-S3-RLCD-4.2/ESP32-S3-RLCD-4.2-3dFile.rar>
- V2 结构尺寸（zip，2026-10-10 起发货）：<https://files.waveshare.com/wiki/ESP32-S3-RLCD-4.2/ESP32-S3-RLCD-4.2_20261010.zip>

> 这两个文件较大，本仓库不复制；需要时用上面的链接下载。

## 2. 芯片/器件数据手册

| 器件 | 链接 |
| --- | --- |
| ESP32-S3 Datasheet | <https://documentation.espressif.com/esp32-s3_datasheet_en.pdf> |
| ESP32-S3 Technical Reference Manual | <https://documentation.espressif.com/esp32-s3_technical_reference_manual_en.pdf> |
| ST7305 | <https://files.waveshare.com/wiki/common/ST_7305_V0_2.pdf> |
| ES8311 | <https://files.waveshare.com/wiki/common/ES8311.DS.pdf> |
| PCF85063 | <https://files.waveshare.com/wiki/common/Pcf85063atl1118-NdPQpTGE-loeW7GbZ7.pdf> |
| SHTC3 | <https://files.waveshare.com/wiki/common/SHTC3_Datasheet.pdf> |

## 3. 第三方/社区资料

这些资料用于交叉验证，**不是引脚权威**；有冲突时以原理图为准。

| 资料 | 链接 | 说明 |
| --- | --- | --- |
| ESPHome Devices | <https://devices.esphome.io/devices/waveshare-esp32-s3-rlcd-42/> | GPIO 表、BOOT/KEY 的 ESPHome 配置 |
| ESPHome 教程（RLCD Voice） | <https://docs.waveshare.com/ESP32-ESPHome-Tutorials/Example-RLCD-Voice> | 板载外设表、I²C 地址、按钮配置 |
| Zephyr 板级文档 | <https://docs.zephyrproject.org/latest/boards/waveshare/esp32s3_rlcd_4_2/doc/index.html> | 注意：它写 ST7306，本板是 ST7305 |
| 第三方板卡笔记（Skills Directory） | <https://www.skillsdirectory.com/skills/alexex1993-esp32s3-rlcd42> | 引脚、SDMMC、音频方向、PWR 不是 GPIO 等，整理得较全；仍建议对照原理图 |
| Draeger-IT 开箱/评测 | <https://draeger-it.blog/esp32-s3-4-2-display-epaper-killer-unboxing/> | 实物正反面照片，可用于确认按键方向 |

## 4. 本仓库内相关文件

| 文件 | 内容 |
| --- | --- |
| `docs/ref/mechanical.md` | V2 外形尺寸、安装孔、V1/V2 厚度差异与打壳注意事项 |
| `docs/ref/diagrams/board-dimensions-v2.svg` | V2 外形尺寸与安装孔示意图 |
| `main/main.c` | BOOT=GPIO0、按键轮询、翻页/刷新逻辑 |
| `main/rlcd.c` | ST7305 初始化、SPI 引脚、1 bpp 映射 |
| `main/net.c` | WiFi/SNTP |
| `docs/sd-config-plan.md` | TF 卡 SDMMC 接线与配置方案 |
| `README.md` | 项目功能、构建、烧录 |

## 5. 已核对项

| 结论 | 核对方法 |
| --- | --- |
| BOOT=GPIO0，KEY=GPIO18，PWR 非 GPIO（兼 CHIP_PU 复位） | 原理图 KEYS/POWER SUPPLY 区 + 官方 FAQ + 官方示例按键代码 |
| 正面按键顺序 KEY/PWR/BOOT | 官方背面实物图丝印 BOOT/PWR/KEY + 正面照片橙色 FPC 在右侧，确认左右镜像 |
| LCD 引脚 5/11/12/40/41，TE=6 | 原理图 + 官方示例 + 本仓库 `rlcd.c` |
| TF 卡是 SDMMC 1-bit（38/21/39），无 CS | 原理图 + 官方示例 |
| 音频 MCLK/BCLK/LRCK/DOUT/DIN=16/9/45/8/10，PA=46 | 原理图 + 官方示例 + 第三方笔记 |
| 电池 ADC=GPIO4，1/3 分压 | 原理图 |
| 板上无独立 RESET 键，PWR 同时接 CHIP_PU 和电源锁存 | 原理图（KEYS 区中间开关无独立位号，与 POWER 区 Key3 对应）+ 官方资源图/实物图（顶部只有 3 个键） |
| V2 外形 92.50×69.10（PCB OD）/ 背面外沿 92.50×70.10，显示区 84.80×63.60，安装孔 4×M2.50（孔距 85.50×62.10） | 官方文档 Dimensions 图 + V2 结构包 `ESP32-S3-RLCD-4.2_20261010.zip` 的 PDF/DXF |
| V1→V2 厚度 13.50→14.10，LCD 到亚克力 3.75→4.35 | 官方文档版本说明 + Dimensions 图 + V2 结构包图纸 |

## 6. 已知资料矛盾

1. **官方 Interface Introduction 表**包含 `TP_INT`/`TP_RESET`/`TP_SDA`/`TP_SCL` 和 `QMI8658C` 列，但本板没有触摸和 IMU；原理图中这些 FPC 引脚为 NC。不要按这张表使用 GPIO7/42。
2. **ST7305 vs ST7306**：官方产品、驱动、U8g2 都写 ST7305；Zephyr 板级文档写 ST7306。以 ST7305 为准。
3. **RTC 备份电池座**：官方产品页写 PH1.0，原理图符号写 SH1.0；下单前实测。
4. **电池曲线**：ESPHome 教程用 2.5–4.2 V；官方固件用 3.0–4.12 V。按自己的固件标定。
5. **U8g2 版本**：官方文档说 2.36.19+，PlatformIO registry 最新是 2.36.18；2.36.18 已带 ST7305 构造器。
6. **第三方笔记说 `CHIP_PU` 只有 RC、没有按键**：但原理图 KEYS 区有一个无独立位号的开关接到 `CHIP_PU`，POWER 区又有 `Key3` 接到 U3；更合理的解读是 **PWR 是 Key3 的两组触点，同时拉低 `CHIP_PU` 和 U3 的 KEY**。这也解释了为什么手动下载模式是“按住 BOOT → 点一下 PWR”。

## 7. 重新下载原理图

需要离线看时：

```bash
curl -L -o ESP32-S3-RLCD-4.2-schematic.pdf \
  https://files.waveshare.com/wiki/ESP32-S3-RLCD-4.2/ESP32-S3-RLCD-4.2-schematic.pdf
```

本仓库不提交该 PDF（版权归 Waveshare，且文件较大）。
