# 硬件参考资料 · ESP32-S3-RLCD-4.2

本目录整理微雪 **ESP32-S3-RLCD-4.2**（4.2" 全反射屏）的硬件资料，供本仓库开发、接线和排查问题时快速查阅。

资料以 **官方文档 + 原理图 + 官方示例 + 实物照片** 为准；引脚最后核对时间：**2026-10-29**，外形尺寸补充于 **2026-12-15**。

> 本目录只保留整理后的事实、链接和自绘示意图，不复制厂商 PDF/图片；原理图按 [sources.md](sources.md) 里的链接下载。

## 先看结论

### 顶部三个按键（面向屏幕、按键朝上）

| 从左到右 | 按键 | 接到 | 说明 |
| --- | --- | --- | --- |
| 1 | **KEY** | **GPIO18** | 低电平有效，10 kΩ 上拉；可自定义，当前固件未使用 |
| 2 | **PWR** | **CHIP_PU + 电源锁存 IC U3（ECJ23001-4FCBD6）的 KEY 脚** | **不是 GPIO，软件读不到**；按下复位，短按开机、长按关机 |
| 3 | **BOOT** | **GPIO0** | 低电平有效，10 kΩ 上拉；上电时按住进下载模式 |

> 官方“板载资源”图是从**元件面（背面）**拍的，背面顺序是 **BOOT、PWR、KEY**；屏幕朝自己时左右镜像，所以正面是 **KEY、PWR、BOOT**。
> 详见 [buttons.md](buttons.md) 和 [示意图](diagrams/button-order.svg)。

### 关键引脚速查

| 功能 | 引脚 |
| --- | --- |
| LCD（ST7305，SPI） | SCK=**11**，MOSI=**12**，CS=**40**，DC/RS=**5**，RST=**41**，TE=**6**（未使用） |
| I²C | SDA=**13**，SCL=**14** |
| TF 卡（SDMMC 1-bit） | CLK=**38**，CMD=**21**，D0=**39** |
| 音频 I²S | MCLK=**16**，BCLK=**9**，LRCK=**45**，DOUT=**8**，DIN=**10**，PA 使能=**46** |
| 电池检测 | **GPIO4**（ADC1_CH3，1/3 分压） |
| 按键 | BOOT=**GPIO0**，KEY=**GPIO18**，PWR=**非 GPIO** |
| USB | D−=**GPIO19**，D+=**GPIO20**（原生 USB，无 UART 桥） |
| UART0 | TX=**GPIO43**，RX=**GPIO44**（排针 TXD/RXD） |

## 文件

- [board-hardware.md](board-hardware.md)：板卡概览、GPIO 表、排针、电源/按键、显示/I²C/音频/SD/电池等外设连接和设计限制。
- [mechanical.md](mechanical.md)：V2 外形尺寸、显示区、安装孔、V1/V2 厚度差异与打壳注意事项。
- [buttons.md](buttons.md)：三个顶部按键的物理方向、原理图网络、固件用法、下载模式操作。
- [sources.md](sources.md)：官方文档、原理图、示例、数据手册、社区参考和核对记录。
- [diagrams/button-order.svg](diagrams/button-order.svg)：正面/背面按键顺序示意图。
- [diagrams/board-dimensions-v2.svg](diagrams/board-dimensions-v2.svg)：V2 外形尺寸与安装孔示意图。

## 本仓库里直接相关的代码/文档

- `main/main.c`：当前只用 BOOT（GPIO0）做翻页/刷新。
- `main/rlcd.c`：ST7305 初始化与 SPI 引脚。
- `docs/sd-config-plan.md`：TF 卡（SDMMC）接线与配置方案。
- `README.md`：项目功能、构建和烧录入口。
