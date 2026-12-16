# rlcd-terminal-slim · Vikunja 待办显示器

ESP32-S3-RLCD-4.2（微雪 4.2" 全反射屏，400x300 单色）固件：定时从自建
[Vikunja](https://vikunja.example.com/) 拉取任务，按 due date 升序显示在屏幕上。

## 硬件

| 项目 | 值 |
| --- | --- |
| 模组 | ESP32-S3-WROOM-1-N16R8（16MB Flash / 8MB Octal PSRAM） |
| 屏幕 | ST7305，300x400 物理，横屏使用 400x300，1bpp 单色 |
| 屏幕接口 | SPI3：MOSI=12 SCK=11 DC=5 CS=40 RST=41（TE=6 未使用） |
| 按键 | BOOT(GPIO0)：短按翻页、长按刷新；KEY(GPIO18)：短按切换项目、长按回默认项目；PWR：开关机/复位（非 GPIO）。详见 [docs/ref/buttons.md](docs/ref/buttons.md) |
| 其他 | I2C SDA=13 SCL=14（RTC PCF85063 / SHTC3，本固件未使用） |
| 烧录口 | Type-C 直连芯片 USB-Serial/JTAG（`/dev/ttyACM0`），无外置 UART 桥 |

## 功能

- WiFi STA 连接 + SNTP 校时（aliyun / cn.pool / pool 三个服务器；无效时每小时重试）
- 通过 Vikunja REST API **一次拉取所有项目的任务**（默认 `vk_filter` 下为所有设置了
  due date 的未完成任务），服务端 `sort_by=due_date&order_by=asc`，客户端再按 epoch 排序兜底；
  页面切换只做本地过滤，不再重新发起请求
- 界面：表头（项目名/序号、日期/星期）、9 行任务、底栏（页码、共 due/项目未完成、今日、逾期）；
  右侧可选天气信息位（如 `多云 23°/15°`）
- 行标记：实心小方块 = 未完成、`!` = 已逾期、`✓` = 已完成（标题加中划线）
- 表头电池图标：GPIO4 / ADC1_CH3 采样 18650 电压，30 s 更新一次，
  4 格电量 + 低电叹号；`battery_always` 控制是否始终显示
- 默认每 **600 秒**刷新；失败自动快重试（15s → 30s → 回到 600s）；
  WiFi 重新拿到 IP 时立刻补刷一次
- **BOOT 键短按翻页，长按（≥0.8s）立即刷新**
- 配网 JSON 配置了多个 `projects` 时：表头显示 `项目名 n/N`，**KEY 短按切换下一个项目，
  长按（≥0.8s）回到默认（第一项）**；切换直接使用最近一次刷新缓存并立即显示，重启回第一项。
  单页可用 `id` 写一个项目 ID，或用数组合并最多 8 个项目；
  `id: 0` 的条目表示“所有项目”页，都可与具体项目页按配置顺序混排。
  多页时底栏“未完成”来自一次全量未完成任务统计；全量未完成超过 200 条（缓存上限）时
  自动退回逐页 count 查询，USB 模式下则显示为未知
- 页面显示的是上次刷新快照；需要立即更新时用 BOOT 长按刷新
- 刷新后任务变少导致当前页越界时，停在新的最后一页（不会跳回第一页）
- 隐藏已完成时，filter 会追加 `&& done = false`，响应体从 62KB 降到 12KB
- HTTP 失败时保留旧画面并在底部显示错误
- 可选 ntfy 横幅：最近 24h 内按 priority/时间选一条，显示在列表与底栏之间（不做弹窗）
- 配置存 NVS：首次开机进 SoftAP（`RLCD-xxxx`），手机打开 `192.168.4.1` 粘贴 JSON；
  开机按住 KEY 3 秒可清除配置重新配网
- **USB PC agent 模式**（配网 JSON 里设 `"link": "usb"`）：板子通过 Type-C 的 USB CDC
  接收任务/通知/天气，跳过 WiFi 和 SNTP；电脑端运行 `agent/` 里的 Go 程序，每 10 s 心跳，
  30 s 无心跳底栏右侧显示 `PC 离线`（保留旧任务列表）
- WiFi 连续失败会进入 AP；失败标记会让下次启动先重试一次 STA，
  避免路由器短暂故障导致屏幕永久停在配网模式
- 配置来源与 IP 改走串口日志，不再占用底栏
- 单色点阵字体：ASCII + GB2312（7500 字形，16px em / 字格 22px，由 `tools/genfont.py` 生成）

## 构建

```bash
cp main/secrets.h.example main/secrets.h   # 填 WiFi 与 Vikunja token
. ~/esp/esp-idf/export.sh
idf.py set-target esp32s3                  # 首次
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

主机侧单元测试（不需要板子）：`./tools/build.sh test`

服务器地址的 Kconfig 默认值是占位符 `https://vikunja.example.com`，
首次编译必须改：`idf.py menuconfig` → *Vikunja Todo Display* → *Vikunja server base URL*，
或直接改 `sdkconfig.defaults` 里的 `CONFIG_APP_VIKUNJA_URL`。

同一个菜单里还能调 filter 表达式和刷新间隔；ntfy 的地址/主题也可在这里填，
作为没有配网时的编译期兜底（NVS 里的配置优先）。

如果没有在 `secrets.h` 里填 WiFi/token，首次开机会进入配网 AP；也可以开机按住
KEY(GPIO18) 3 秒清除已保存的配置。配网提交的 JSON 形如：

```json
{
  "version": 1,
  "wifi_ssid": "your-ssid",
  "wifi_pass": "your-password",
  "vk_url": "https://vikunja.example.com",
  "vk_token": "tk_xxx",
  "vk_filter": "due_date > 1970-01-02",
  "refresh_s": 600,
  "projects": [{"id": 42, "name": "工作"}],
  "ntfy_url": "https://ntfy.example.com",
  "ntfy_topic": "my-topic",
  "ntfy_token": "tk_ntfy",
  "info_box": 1,
  "weather_lat": 39.90,
  "weather_lon": 116.40,
  "battery_always": 1
}
```

必填：`version`、`wifi_ssid`、`wifi_pass`、`vk_url`、`vk_token`；其余可省略。
`projects` 最多 8 项，每项为 Vikunja 项目 ID（或 ID 数组）与显示名。`id` 写数组可让
一个页面合并抓取多个指定项目（最多 8 个、不能重复），例如
`{"id": [3, 10, 11], "name": "游戏"}`；`id` 写 `0` 表示不过滤项目的“所有”页
（例如 `{"id": 0, "name": "所有"}`），可与具体项目混排。省略或为空数组时不做项目过滤，
KEY 切换也不生效。`info_box=1` 时显示底栏右侧天气，必须同时提供 `weather_lat` /
`weather_lon`（经纬度来自 Open-Meteo，无需 key，30 分钟更新一次）；`info_box=0`
或省略则不拉天气。`battery_always=1`（默认）时表头始终显示电池图标；
`battery_always=0` 时仅在 1 格、空电或低电警告时显示，2–4 格隐藏。

### PC agent（USB 模式）

1. 配网 JSON 加 `"link": "usb"` 并写入板子 NVS（其余字段与 WiFi 模式相同；agent 会忽略 WiFi 字段）
2. 编译并运行 `agent/`：

```bash
cd agent
go build -o dist/rlcd-agent ./cmd/rlcd-agent
./dist/rlcd-agent -config ../render/provision.json          # 自动枚举 USB 串口
./dist/rlcd-agent -config ../render/provision.json -port COM3   # Windows / 手动指定

# 在 Linux 上交叉编译 Windows 版
GOOS=windows GOARCH=amd64 go build -o dist/rlcd-agent.exe ./cmd/rlcd-agent
```

3. agent 会转发板子日志（前缀 `[LOG]`）。agent 占用串口时不能同时 `idf.py monitor/flash`，烧录前先停 agent。
4. 天气仍由 agent 按 `info_box/weather_*` 拉取 Open-Meteo；ntfy 使用长连接，延迟约 1 s。

### 按键测试模式

怀疑 BOOT 键接触不好时，可以在 *App mode* 里切到 **按键测试**：

```bash
idf.py menuconfig     # Vikunja Todo Display → App mode → 按键测试
idf.py -p /dev/ttyACM0 flash monitor
```

屏幕上会实时显示两个键的状态、按住时长、抖动次数和最近 1.8 s 的波形
（实心=低电平，短线=出现过边沿毛刺）；每次按下/松手也会打一条 UART 日志。
不联网、不读配置，统计只在上电时清零。测完切回 *Vikunja 待办显示* 重新烧录。

## 说明

- **日期型任务的时间由 Vikunja 的 Default due time 决定**
  Vikunja 的 `due_date` 是完整时间戳，没有单独的“只有日期”字段：只选日期、不填时间时，
  服务端会套用账户设置里的 *Default due time*。该设置**默认是 `00:00`**，需要到
  *Settings → General → Projects & Tasks → Default due time* 手动修改，本项目用的是 `20:30`。
  固件无法区分这种“只定日期”的任务和真正定在同一时刻的任务，会照实显示该时间点并按它判定逾期；
  修改默认时间之前创建的任务会保留当时存下的时间（例如会显示 `00:00`）。
  这是 Vikunja 自身的行为，不是本固件的问题，这里只作说明。

## 文档

- `docs/PLAN_Roadmap.md`：**开发路线图**（M0.5 → T2 的已定决策、里程碑、验收标准；当前事实来源）
- `docs/PLAN_T1Scope.md`：T1 通知方案的决策对照表（已定：横幅，不做弹窗）
- `docs/PROGRESS.md`：开发进度、踩坑、验证记录
- `docs/PLAN_FieldChecklist.md`：**需要到设备旁完成的现场验收清单**（屏幕视觉、按键、拔插、电池实测等）
- `agent/README.md`：PC agent 构建与运行说明
- `docs/ntfy-evaluation.md`：ntfy 通知接入的实测数据与取舍依据（结论已归档）
- `docs/sd-config-plan.md`：SD 卡配置方案（已归档，改用 NVS + SoftAP）
- `docs/SETTINGS.INI.example`：旧 INI 示例（已归档）
- `docs/ui-preview.png`：界面预览
- `docs/ref/`：硬件参考资料（引脚表、按键方向、V2 外形尺寸、电源/烧录、官方链接）

## 目录

```
main/
  main.c            启动流程 / 100 ms 主循环 / 状态与渲染调度
  batt.c            电池 ADC 采样与校准（GPIO4 / ADC1_CH3）
  batt_logic.c      电压分档与 EMA 平滑（主机可测）
  key.c             非阻塞按键事件（短按/长按，两个键独立计时）
  fetch.c           网络任务：HTTPS 拉取后把结果投递给主循环
  app_config.c      配置抽象（M0.5 只有 Kconfig + secrets.h 来源）
  config_store.c    NVS 配置读写（魔数/版本/CRC）
  config_json.c     配网 JSON 校验（主机可测）
  provision.c       SoftAP + HTTP 配置页
  debug_serial.c    调试串口入口（默认关闭）
  ini.c / settings.c / sdcard.c   SD 方案归档，不参与编译
  keytest.c         按键测试模式（Kconfig 切换，屏幕实时显示电平/抖动）
  rlcd.c            ST7305 驱动（SPI + 1bpp 竖排块格式转换）
  canvas.c          1bpp 画布、点线矩形、UTF-8 文本绘制
  font.c            字形查找、UTF-8 解码
  font_cjk16.h      生成的点阵字体（勿手改）
  vikunja.c         HTTP 拉取、分页与排序
  vikunja_parse.c   响应解析（ISO8601 / URL 编码 / v1+v2 信封）
  ntfy.c            ntfy 轮询（HTTP）
  ntfy_parse.c      ntfy NDJSON 解析（取最后一条消息）
  net.c             WiFi / SNTP
  ui.c              界面布局
tools/
  genfont.py        从 TTF 生成 1bpp 字体头文件（.h 声明 + .c 数据）
  preview.py        把字体渲染成 PNG 预览
  preview_ui.py     用样例数据渲染整套界面，见 docs/ui-preview.png
  sample_tasks.json 预览用虚构任务
  build.sh          一键 build / flash / monitor / test
  hosttest/         主机侧单元测试（配置/解析/协议/电池分档等，见 run.sh）
```

生成字体（换字号或换字体时）：

```bash
uv venv .venv && . .venv/bin/activate && uv pip install freetype-py pillow
python tools/genfont.py main/font_cjk16.h 16 \
    /usr/share/fonts/truetype/dejavu/DejaVuSans.ttf \
    /usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf
python tools/preview_ui.py main/font_cjk16.h tools/sample_tasks.json docs/ui-preview.png \
    --project 工作 --project-count 3 --weather '多云 23°/15°' --battery 3 \
    --banner '服务器将于今晚 23:00 维护' --total-undone 12 \
    --now '2026-10-29T09:00:00+08:00'
```
