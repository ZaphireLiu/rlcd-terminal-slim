# rlcd-board · Vikunja 待办显示器

ESP32-S3-RLCD-4.2（微雪 4.2" 全反射屏，400x300 单色）固件：定时从自建
[Vikunja](https://vikunja.example.com/) 拉取任务，按 due date 升序显示在屏幕上。

## 硬件

| 项目 | 值 |
| --- | --- |
| 模组 | ESP32-S3-WROOM-1-N16R8（16MB Flash / 8MB Octal PSRAM） |
| 屏幕 | ST7305，300x400 物理，横屏使用 400x300，1bpp 单色 |
| 屏幕接口 | SPI3：MOSI=12 SCK=11 DC=5 CS=40 RST=41（TE=6 未使用） |
| 按键 | BOOT(GPIO0)：短按翻页、长按刷新；KEY(GPIO18)：未使用；PWR：开关机/复位（非 GPIO）。详见 [docs/ref/buttons.md](docs/ref/buttons.md) |
| 其他 | I2C SDA=13 SCL=14（RTC PCF85063 / SHTC3，本固件未使用） |
| 烧录口 | Type-C 直连芯片 USB-Serial/JTAG（`/dev/ttyACM0`），无外置 UART 桥 |

## 功能

- WiFi STA 连接 + SNTP 校时（ntp.aliyun.com / cn.pool.ntp.org）
- 通过 Vikunja REST API 拉取 **所有设置了 due date 的任务**（含逾期），
  服务端 `sort_by=due_date&order_by=asc`，客户端再按 epoch 排序兜底
- 界面：表头（今日日期/星期）、9 行任务、底部（任务总数、页码、更新时间、IP）
- 行标记：实心小方块 = 未完成、`!` = 已逾期、`✓` = 已完成（标题加中划线）
- 默认每 **600 秒**刷新；失败自动快重试（15s → 30s → 回到 600s）；
  WiFi 重新拿到 IP 时立刻补刷一次
- **BOOT 键短按翻页，长按（≥0.8s）立即刷新**
- 隐藏已完成时，filter 会追加 `&& done = false`，响应体从 62KB 降到 12KB
- HTTP 失败时保留旧画面并在底部显示错误
- 单色点阵字体：ASCII + GB2312（7500 字形，16px em / 字格 22px，由 `tools/genfont.py` 生成）

## 构建

```bash
cp main/secrets.h.example main/secrets.h   # 填 WiFi 与 Vikunja token
. ~/esp/esp-idf/export.sh
idf.py set-target esp32s3                  # 首次
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

服务器地址的 Kconfig 默认值是占位符 `https://vikunja.example.com`，
首次编译必须改：`idf.py menuconfig` → *Vikunja Todo Display* → *Vikunja server base URL*，
或直接改 `sdkconfig.defaults` 里的 `CONFIG_APP_VIKUNJA_URL`。

同一个菜单里还能调 filter 表达式、刷新间隔、是否隐藏已完成任务。

### 按键测试模式

怀疑 BOOT 键接触不好时，可以在 *App mode* 里切到 **按键测试**：

```bash
idf.py menuconfig     # Vikunja Todo Display → App mode → 按键测试
idf.py -p /dev/ttyACM0 flash monitor
```

屏幕上会实时显示两个键的状态、按住时长、抖动次数和最近 1.8 s 的波形
（实心=低电平，短线=出现过边沿毛刺）；每次按下/松手也会打一条 UART 日志。
不联网、不读配置，统计只在上电时清零。测完切回 *Vikunja 待办显示* 重新烧录。

## 已知问题

- **没有“全天”语义，日期型任务按 Vikunja 的默认到期时间显示**
  Vikunja 的 `due_date` 是完整时间戳，没有单独的“只有日期”字段：只选日期、不填时间时，
  服务端会套用账户设置里的 *Default due time*（当前为 **20:30**），返回
  `...T20:30:00+08:00`。固件无法区分它和真正定在 20:30 的任务，因此**照实显示 20:30**，
  并按 20:30 判定逾期。
  这是已接受的行为：全天任务等价于“当天 20:30 截止”。想换口径，改 Vikunja 的
  *Settings → General → Projects & Tasks → Default due time* 即可，固件不用动。
  另外，默认时间改成 20:30 之前创建的日期型任务存的是 `00:00`，会显示 `00:00`。

## 文档

- `docs/roadmap.md`：**开发路线图**（M0.5 → T2 的已定决策、里程碑、验收标准）
- `docs/PROGRESS.md`：开发进度、踩坑、验证记录
- `docs/ntfy-evaluation.md`：ntfy 通知接入的实测数据与取舍依据（结论已归档）
- `docs/sd-config-plan.md`：SD 卡读配置（`SETTINGS.INI`）的实施方案
- `docs/SETTINGS.INI.example`：配置文件示例
- `docs/ui-preview.png`：界面预览
- `docs/ref/`：硬件参考资料（引脚表、按键方向、电源/烧录、官方链接）

## 目录

```
main/
  main.c            启动流程 / 刷新循环 / 按键
  keytest.c         按键测试模式（Kconfig 切换，屏幕实时显示电平/抖动）
  rlcd.c            ST7305 驱动（SPI + 1bpp 竖排块格式转换）
  canvas.c          1bpp 画布、点线矩形、UTF-8 文本绘制
  font.c            字形查找、UTF-8 解码
  font_cjk16.h      生成的点阵字体（勿手改）
  vikunja.c         HTTP + cJSON 拉取与排序
  net.c             WiFi / SNTP
  ui.c              界面布局
tools/
  genfont.py        从 TTF 生成 1bpp 字体头文件（.h 声明 + .c 数据）
  preview.py        把字体渲染成 PNG 预览
  preview_ui.py     用样例数据渲染整套界面，见 docs/ui-preview.png
  sample_tasks.json 预览用虚构任务
  build.sh          一键 build / flash / monitor
```

生成字体（换字号或换字体时）：

```bash
uv venv .venv && . .venv/bin/activate && uv pip install freetype-py pillow
python tools/genfont.py main/font_cjk16.h 16 \
    /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf \
    /usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf
python tools/preview_ui.py main/font_cjk16.h tools/sample_tasks.json docs/ui-preview.png
```
