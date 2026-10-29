# 开发路线图 · 待办 & 消息终端

> 状态：**已定稿，待实施，==未审阅==**
> 本文是后续开发的**事实来源**。与 `sd-config-plan.md`、`ntfy-evaluation.md` 冲突时以本文为准：
> 那两份是评估材料（含实测数据），本文是决定。
> 定稿：2026-10-29

## 0. 目标

分两阶段：

- **T1（本期）**：把现有 Vikunja 待办屏做成「待办 + ntfy 消息」终端。不改硬件，做完能装壳直接用。
- **T2（可选）**：扩展为多应用终端（时钟天气 / 电脑信息 / 游戏上下文），届时再评估要不要加输入硬件。

T1 的核心判断：**瓶颈不是功能，是架构**。现在所有逻辑挤在 `app_main` 一个任务里，
按键轮询阻塞最长 3 s、HTTPS 阻塞约 6 s。叠三个功能之前必须先拆。

## 1. 起点

| 项 | 现状 |
| --- | --- |
| 固件 | 约 1100 行 C，原生 ESP-IDF v5.5.5，不用 LVGL |
| 体积 | app 1.4 MB / 8 MB 分区（余量充足） |
| 屏幕 | ST7305，400×300，1bpp 单色，整屏刷新，无背光 |
| 字体 | 16px em 点阵（**字格高 22 px，基线 17**），ASCII + GB2312，7500 字形，位图 315 KB |
| 布局 | 表头 26 px + 9 行 × 24 px + 底栏 22 px |
| 刷新 | 600 s；失败 15 → 30 s 快重试 |
| 按键 | 只用了 BOOT：短按翻页、长按刷新；KEY(GPIO18) 空闲 |
| 配置 | 编译期（Kconfig + `main/secrets.h`） |
| 主循环 | 单任务：`wait_seconds()` 轮询按键，`refresh()` 同步 HTTPS |

## 2. 已定决策

| # | 决策 | 结论 | 理由 |
| --- | --- | --- | --- |
| 1 | T1 是否改硬件 | **不改** | 两个 GPIO 键够用；先收口功能，T2 再谈编码器 |
| 2 | 项目从哪来 | **`SETTINGS.INI` 固定白名单** | 免去 `/api/v1/projects` 的权限风险与父子项目树；显示名由人填、可控 |
| 3 | 已完成任务 | **一律不显示**，删掉 `hide_done` 开关 | 需求明确；少一个字段、少一批 `#ifdef` |
| 4 | 刷新周期 | **统一 5 min**，Vikunja 与 ntfy 同一周期内串行拉 | 两个请求共用一个 WiFi 唤醒窗口，比两个独立定时器省电 |
| 5 | ntfy 传输 | **轮询，不做 WebSocket** | 接受 ≤5 min 延迟；WS 常连 15–30 mA，性价比差 |
| 6 | 通知形态 | **弹窗 + 未读徽标（两者都要）** | 弹窗 8–10 s 就消失，徽标负责兜底防漏 |
| 7 | 项目选择持久化 | **不落 NVS**，重启回默认项 | 固定列表下"可预期"比"记住"更重要，少一层状态 |
| 8 | 双击手势 | **不做**，BOOT 长按保留为"立即刷新" | 双击要求单击等 350 ms 确认，会给最高频的翻页引入延迟 |
| 9 | 有线链路 | **USB CDC**，不用排针 UART | 一根线搞定供电 + 数据；不像 USB-UART 桥那样靠 DTR 自动复位 |
| 10 | T2 渲染层 | **先自写 `app_t` 框架**，LVGL 按需 | 现有渲染层仅 300 行；LVGL 在 1bpp 下要重做字体/主题/控件，5–8 天且回归风险高 |
| 11 | T2 输入 | **优先手机网页（SoftAP）**，编码器备选 | 加 0 硬件；低频操作搬到手机上最符合"看一眼"的定位 |

## 3. 里程碑

### M0.5 基础重构（2–3 天）

动机：后面每个功能都会踩同样的坑，先做一次省五次。

| 改动 | 文件 | 内容 |
| --- | --- | --- |
| 按键事件 | 新增 `main/key.c/h` | 非阻塞状态机，输出 `KEY_EV_SHORT` / `KEY_EV_LONG`；每个键独立计时；删掉阻塞式 `key_poll()` |
| 统一 tick | `main/main.c` | 主循环 100 ms 一步，用计数器表达超时（`popup_left_ms` / `next_fetch_ms` / `header_min`）；UI 层禁止 `vTaskDelay` |
| 网络任务 | 新增 `main/fetch.c/h` | FreeRTOS 任务跑 HTTPS，结果投递到 `app_state`；UI 只读快照，按键不再被 HTTP 卡住 |
| 页面状态 | `main/ui.c/h` | `ui_mode_t { UI_LIST, UI_POPUP, UI_MESSAGE }`，`ui_render()` 按模式分发 |
| 配置抽象 | 新增 `main/app_config.c/h` | `app_config_t` + 来源枚举；M0.5 只有 Kconfig 来源，M1a 加 SD 来源 |

验收：

- [ ] 长按刷新期间按键仍有响应；刷新途中翻页，刷新完成后停在正确页
- [ ] 连按 20 次翻页，无丢键、无卡顿
- [ ] 串口日志能看出 refresh 跑在独立任务里
- [ ] 现有功能零回归（翻页 / 刷新 / 失败提示 / 重连补刷）

### M1a SD 配置（1.5 天）

见 [`sd-config-plan.md`](sd-config-plan.md)（已按本文更新）。
要点：新增 `projects` / `ntfy_*` / `link` 字段，删除 `hide_done`。

验收：采用 `sd-config-plan.md` 第 8 节的测试矩阵（按新字段调整后）。

### M1b 项目切换（1–1.5 天）

| 改动 | 内容 |
| --- | --- |
| `main.c` | `build_filter()` 追加 `project_id = N`；维护当前项目索引 |
| `main/ui.c` | 表头左半显示 `项目名 n/N`；底栏计数只算当前项目 |
| `main/key.c` | KEY 短按 = 下一个项目，长按 ≥1 s = 回默认（列表第 1 项） |
| 切换动作 | 清空列表、显示"切换到 X…"、立刻触发一次拉取、`page = 0` |

**关键取舍**：切换时先清空旧列表。保留旧数据会让人误以为任务变了。

开工前必须先实测：

- [ ] 只读 token 能否用 `filter=project_id = 42`。不行就退回 `/api/v1/projects/{id}/tasks` + 客户端过滤
- [ ] 项目 ID 的获取方式（Vikunja 网页 URL 里直接可见）

验收：

- [ ] 3 个项目间循环切换，表头序号正确
- [ ] 长按回默认项
- [ ] 无任务的项目显示"该项目暂无待办"，而非通用空态
- [ ] 重启后回到第一项

### M1c ntfy 弹窗（3.5–4.5 天）

分数据侧和呈现侧两半。

**数据侧**

- 5 min 周期内，Vikunja 之后拉 `GET {ntfy_url}/{topic}/json?poll=1&since=<上次 message 的 time>`
- 响应是 NDJSON：**只处理 `event == "message"`**，`open` / `keepalive` 一律丢弃
- 用消息 `id` 去重；请求失败时 `since` 不前移，保证不丢消息
- 首次启动用 `since=60s`
- 内存队列最多 3 条，溢出合并为"还有 N 条"

**呈现侧**（现有 canvas 缺的能力）

| 能力 | 位置 | 规模 |
| --- | --- | --- |
| `cv_text_wrap()` 按像素宽度折行 | `canvas.c` | ~40 行 |
| `cv_text_2x()` 2 倍缩放绘制标题 | `canvas.c` | ~20 行 |
| 缺字画方框（现在直接跳过，视觉上像排版错乱） | `canvas.c` | ~5 行 |
| 弹窗渲染 + 队列 + 超时 | `ui.c` | ~120 行 |

版面与行为规格见第 5 节。

验收：

- [ ] `curl` 发一条中文消息，5 min 内弹窗
- [ ] 连发 5 条：5 s 限流生效，队列 3 条，其余合并
- [ ] priority 1 / 3 / 5 三种行为正确
- [ ] 弹窗期间按键只做导航；8–10 s 自动回列表并 +1 未读
- [ ] 中英混排正常：emoji → `?`，GB2312 外的生僻字 → 方框
- [ ] 断网 10 min 后恢复，补齐期间消息且不重复

### M2 信息框（1–1.5 天）

- 版式**二选一，都不占任务行**：表头右侧轮换字符串，或独立页（按键进入）
- 明确不做"常驻 3 行"——9 行列表砍到 6 行会让分页变得很频繁
- 天气用 Open-Meteo（无需 key），30 min 一次足够
- 若改动 `UI_ROWS`，必须同步 `ui_page_count()`

验收：

- [ ] 天气获取失败不影响任务列表
- [ ] 独立页进出后回到原页码

### 收口 → `rlcd-notify-terminal-slim`

M0.5–M2 全部通过后打壳。此时仍是两键 + 电源键，硬件零改动。

### T1.5 PC agent（3–4 天）

前提：工位电脑有网，但公司规定不能开热点 → 板子只能用有线。

| 项 | 决定 |
| --- | --- |
| 链路 | USB CDC（复用 Type-C 口） |
| 帧格式 | `\x02 <len> \x03 <payload> \n`，与日志共存 |
| 日志 | 固件日志仍走同一通道，加 `[LOG]` 前缀；agent 转发到自己的 stdout |
| 协议 | JSON Lines，`type` 区分 `tasks` / `notify` / `sys` / `ping` |
| 心跳 | agent 每 10 s 发 `ping`；板子 30 s 收不到 → 底栏 `PC 离线`，保留最后数据 |
| 固件改动 | 把 `vikunja.c` 里"cJSON → `vk_task_t`"抽成 `vk_parse_tasks()`，HTTP 与串口共用 |
| 模式开关 | `SETTINGS.INI` 的 `link = wifi / usb` |

**副作用（正面）**：agent 模式下 TLS 和 ntfy 订阅都在 PC 上跑，
通知延迟从 5 min 变成 <1 s，流量与功耗问题一并消失。

**副作用（负面）**：板子退化成哑终端，PC 睡眠或服务挂掉就没数据。
这是产品形态的选择，不是缺陷——但屏幕必须自己说清楚"我现在离线了"。

风险：

- 电脑睡眠 / 锁屏 → USB 掉线重枚举，两端都要能自愈
- agent 持有串口时 `idf.py monitor` 不可用（烧录前停一下 agent）
- 固件读 USB 出错后要能重新初始化，不能卡死

验收：

- [ ] 拔插 USB 线 10 次，两端都能恢复
- [ ] 强杀 agent 再重启，板子 30 s 内显示离线，恢复后自动重连
- [ ] PC 睡眠 5 min 后唤醒，板子恢复数据
- [ ] 同一份 Vikunja 数据，WiFi 模式与 USB 模式渲染结果一致

### T2 app 框架（3–5 天）

```c
typedef struct {
    const char *name;
    void (*on_enter)(void);
    void (*on_leave)(void);
    void (*on_key)(key_event_t ev);
    void (*on_tick)(void);
    void (*render)(void);
    int  (*period_ms)(void);   /* 0 = 不主动刷新 */
} app_t;
```

- `app_stack` + `overlay` 两层。**弹窗是 overlay，不是 app**——它要能盖在任何 app 上
- 首批 app：待办 + 消息（现有功能搬入）、时钟天气、系统信息
- 输入先做 SoftAP 配置页（手机操作），编码器留作备选
- **LVGL 引入判据**：出现"可滚动长列表 / 设置表单 / 中文输入"再引入；
  因为 `app_t` 接口已在，届时只替换 render 层，不动业务和数据层

## 4. 横切设计

### 4.1 按键事件

```c
typedef enum { KEY_EV_NONE, KEY_EV_SHORT, KEY_EV_LONG } key_event_t;
/* 每 20–30 ms 采样；按下 ≥1000 ms 判长按；松开且 <1000 ms 判短按 */
key_event_t key_poll_event(key_id_t id);
```

不用 GPIO 中断：机械触点仍需软件去抖，中断没有收益。

### 4.2 统一 tick

主循环 100 ms 一步，所有超时用计数表达。禁止在 UI 层嵌套 `vTaskDelay`——
否则"弹窗超时"和"每分钟刷表头"会互相干扰，根源就在这里。

### 4.3 网络任务

- 单网络任务，串行处理"拉 Vikunja"和"拉 ntfy"。两者是**不同主机**，TLS 握手无法共用，
  省下的是 WiFi 射频唤醒和连接维持的固定开销
- 结果写入 `app_state`，UI 在 tick 里读快照
- Vikunja 与 ntfy 各自独立计数重试，互不拖累

### 4.4 状态机

```
UI_LIST  --收到新消息-->  UI_POPUP  --超时/按键-->  UI_LIST
UI_LIST  --按键(M2)-->    UI_MESSAGE / UI_INFO
```

### 4.5 配置结构

```c
typedef enum { CFG_SRC_KCONFIG, CFG_SRC_SD } cfg_src_t;

typedef struct {
    uint32_t id;
    char     name[24];       /* UTF-8，建议 ≤6 汉字 */
} cfg_project_t;

typedef struct {
    cfg_src_t     src;
    char          wifi_ssid[33];
    char          wifi_pass[65];
    char          vk_url[128];
    char          vk_token[96];
    char          vk_filter[96];
    int           refresh_s;
    cfg_project_t projects[8];
    int           project_count;
    char          ntfy_url[128];
    char          ntfy_topic[64];
    char          ntfy_token[96];
    int           ntfy_prio;
} app_config_t;
```

### 4.6 数据源（T1.5 才做，M1 不要提前抽）

```
wifi 模式:  HTTP_VKUNJA + HTTP_NTFY
usb 模式:   USB_AGENT
```

两条路径产出同一个 `app_state`，UI 层不感知来源。
**先别抽**——等 M1c 数据结构稳定后再抽，抽象早了返工更贵。

## 5. 弹窗规格

### 版面（400×300，左右边距 16 px → 可用 368 px）

| 区域 | 字号 | 容量 |
| --- | --- | --- |
| 顶栏 | 1×（字格 22 px） | 来源 · 时间 · 优先级 |
| 标题 | 2×（32×44 px） | ≈11 个汉字 |
| 正文 | 1×（字格 22 px，行距 24） | **7 行 × ≈23 汉字 ≈ 160 字**，超出截断并加 `…` |
| 底栏 | 1×（字格 22 px） | `2/3 · 任意键继续` |

纵向预算：8（上边距）+ 24（顶栏）+ 44（标题）+ 6（分隔）+ 168（7 行）+ 24（底栏）+ 8 = 282 px。

不做滚动。超过 160 字的内容本来也该去手机上看。

### 行为

| priority | 行为 |
| --- | --- |
| `< ntfy_prio`（默认 1–2） | 不弹窗，只累加底栏未读徽标 `●N` |
| `≥ ntfy_prio`（默认 3） | 弹窗，8–10 s 自动关闭，并计入未读（人可能不在桌前） |
| `≥ 4` | 弹窗且**不自动消失**，按键才关 |

- 弹窗期间任意键：队列有下一条 → 显示下一条；没有 → 关闭
- 弹窗期间长按与短按同义，避免"想关弹窗结果触发了刷新"
- 关闭弹窗不改变当前页码
- 未读徽标在任意键操作后清零

### 限流

- 5 s 内最多刷屏一次
- 队列深度 3，溢出合并为"还有 N 条"
- 同一 `id` 只弹一次

## 6. 风险与待实测

| 项 | 影响 | 何时解决 |
| --- | --- | --- |
| 只读 token 对 `filter=project_id` 的支持 | 决定 M1b 走 filter 还是 `/projects/{id}/tasks` | M1b 开工前 |
| ntfy 消息里的 emoji / 生僻字 | 目前 emoji → `?`，生僻字变空白 | M1c 顺手改成方框 |
| 整屏反白在高频通知下的观感 | 弹窗是否"太重" | M1c 实测后调限流 |
| 公司电脑睡眠 | agent 断线 | T1.5 |
| 板子静态电流未实测 | 所有续航估算不可信 | 打壳阶段用 USB 电流表 |
| 5 min 周期下 ntfy 的实时感 | 能否达到"回头看一眼"的预期 | M1c 实测 |

## 7. 工期

| 阶段 | 估算 |
| --- | --- |
| M0.5 基础重构 | 2–3 天 |
| M1a SD 配置 | 1.5 天 |
| M1b 项目切换 | 1–1.5 天 |
| M1c ntfy 弹窗 | 3.5–4.5 天 |
| M2 信息框 | 1–1.5 天 |
| **T1 合计** | **≈ 9–12 天**（业余约 2.5–3 周） |
| T1.5 PC agent | 3–4 天 |
| T2 app 框架 | 3–5 天 |

## 8. 明确不做

- WebSocket 长连（T1）
- 弹窗滚动 / 通知历史页
- 项目选择持久化到 NVS
- 双板差异化固件（先单板）
- T1 阶段任何硬件改动
- 在固件里做游戏识别（由 PC agent 推 `context` 字段）
- 把 LVGL 当作 T2 的起点
