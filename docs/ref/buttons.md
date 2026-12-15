# 三个顶部按键

> 板卡：Waveshare ESP32-S3-RLCD-4.2
> 核对依据：官方原理图 KEYS/POWER SUPPLY 区、官方实物图、`main/main.c`；最后核对 2026-12-15。

## 1. 物理顺序

### 面向屏幕（屏幕朝自己，按键在顶部）

```text
左 ───────────────────────────────────── 右
KEY(GPIO18)      PWR(复位/电源)      BOOT(GPIO0)
```

### 元件面 / 背面看（官方“板载资源”图的角度）

```text
左 ───────────────────────────────────── 右
BOOT(GPIO0)      PWR(复位/电源)      KEY(GPIO18)
```

示意图：[diagrams/button-order.svg](diagrams/button-order.svg)

### 为什么左右相反

官方“Onboard Resources”图拍的是**元件面（背面）**，丝印顺序是 `BOOT / PWR / KEY`。把屏幕转向自己时，左右镜像，所以正面是 `KEY / PWR / BOOT`。

可以用屏幕右侧的**橙色 FPC 排线**辅助判断：从正面看它在右边；从背面看它在左边。不要只按背面照片记左右。

按键丝印只印在背面；正面看不到字，实际使用按上面的位置记。

## 2. 每个键接到哪里

| 按键 | 网络/引脚 | 电路 | 是否可被固件读取 |
| --- | --- | --- | --- |
| **BOOT** | **GPIO0** | 按键到 GND，10 kΩ 上拉到 VCC3V3，100 nF 去抖 | 可以，低有效 |
| **KEY** | **GPIO18** | 按键到 GND，10 kΩ 上拉到 VCC3V3 | 可以，低有效 |
| **PWR** | **CHIP_PU + U3 ECJ23001-4FCBD6 的 KEY 脚（pin 3）** | 按键同时把 CHIP_PU 和 U3 的 KEY 脚拉低；U3 的 OUT/OUTH 经 R10 1 kΩ 驱动电源锁存 MOSFET | **不可以，不是 GPIO** |

补充：

- PWR 是硬件电源锁存：**短按开机，长按关机**；固件无法读取按下状态。
- 按原理图，PWR 同时拉低 `CHIP_PU`，所以它**兼作硬件复位**：任何一次按下都会复位 SoC；长按再由 U3 执行关机。
- 板上**没有独立的 RESET 键**；复位/重新上电用 PWR，或重新插 USB。
- BOOT 同时是 ESP32-S3 的下载模式 strapping 脚：上电时被拉低会进 ROM 下载模式。
- KEY 在排针上也有 `GP18`，外接时注意按键仍然并联在电路里。

## 3. 本仓库固件的用法

`main/main.c`：

```c
#define KEY_GPIO GPIO_NUM_0      /* BOOT 键 */
```

实际行为（以代码为准）：

| 操作 | 行为 |
| --- | --- |
| BOOT 短按（< 0.8 s） | 翻到下一页；到最后一页回到第一页 |
| BOOT 长按（≥ 0.8 s） | 立即刷新 Vikunja 数据 |
| WiFi 连接失败界面按 BOOT | 重启 |
| KEY 短按（< 0.8 s） | 切换到下一个项目（配置了多个项目时；末尾循环回第一项） |
| KEY 长按（≥ 0.8 s） | 回到默认项目（第一项）；已在第一项时不动作 |
| KEY（GPIO18） | 开机按住 3 秒 = **清除配置并进入配网**；运行期的短按/长按照上表 |
| PWR | 硬件开关机/复位，固件不参与 |

`key.c` 用 5 ms 采样任务：连续 10 ms 低电平算按下、连续 10 ms 高电平算松开，
按住不足 20 ms 视为毛刺，按住达到 800 ms 判长按（立即上报，松手不再补短按）。

刷新后如果任务变少、当前页越界，页码夹到新的最后一页，不会跳回第一页。

开机检测在 WiFi/UI 初始化之前进行：KEY 连续按住 3 秒会清除 NVS 配置、置
`provisioning` 标志并重启进入配网；中途松开则取消。不能用 BOOT 做重置——
GPIO0 在复位时被按住会进入下载模式。

## 4. 如果要用 KEY（GPIO18）

KEY 是普通低有效输入，外部已有 10 kΩ 上拉；初始化示例：

```c
gpio_config_t io = {
    .pin_bit_mask = 1ULL << GPIO_NUM_18,
    .mode         = GPIO_MODE_INPUT,
    .pull_up_en   = GPIO_PULLUP_ENABLE,
    .pull_down_en = GPIO_PULLDOWN_DISABLE,
    .intr_type    = GPIO_INTR_DISABLE,
};
gpio_config(&io);

bool pressed = (gpio_get_level(GPIO_NUM_18) == 0);
```

建议自己做 30–50 ms 去抖；如果要用中断，注意 GPIO18 没有特殊 strapping 限制，但按键是机械触点，仍需软件去抖。

## 5. 下载模式 / 烧录

板上没有独立的 RESET 键，手动进下载模式：

```text
1. 按住 BOOT
2. 点一下 PWR（或重新插 USB）
3. 松开 BOOT
4. 烧录
```

正常运行时不要长期把 BOOT 拉低，否则下次上电会进下载模式，表现为“固件不跑”。

## 6. 常见误区

- **不要把 PWR 当 GPIO**：它接的是电源锁存 IC，并同时拉低 `CHIP_PU`，固件读不到。
- **不要按背面照片记正面左右**：正面是反的。
- **不要把 BOOT 当普通按钮随便接地**：它是 strapping 脚。
- **不要找独立 RESET 键**：这块板没有；PWR 兼作复位/上电。
