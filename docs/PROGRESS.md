# 进度记录 · Vikunja 待办 & 消息终端

> 在 ESP32-S3-RLCD-4.2 上用原生 ESP-IDF 实现：按 due date 升序显示 Vikunja 任务，
> 支持项目切换、ntfy 横幅、底栏统计与天气、表头电池图标；可通过 WiFi 直连或 USB PC agent 取数。
> 原 2026-10-29 的交付截止已过，项目转入持续迭代；当前处于 **代码与纯远程验证完成、待现场验收** 阶段。

最后更新：**2026-12-17（Windows PC agent 实机验收：自动枚举/断连离线/中文日志/拔插；修复串口关闭复位与控制台 UTF-8）**

![界面预览](ui-preview.png)

> 预览图由 `tools/preview_ui.py` 用同一份点阵字体和同一套布局参数在 PC 上渲染，
> 与固件 `main/ui.c` 一一对应（数据为虚构样例，非真实任务）。
> 2026-12-16 已同步 M1b 项目表头、M2 底栏/天气和电池图标；实际屏幕效果仍需现场确认。

> 下面第 0.x 节按时间顺序记录开发过程与当时的实测，术语/布局可能已被后续里程碑取代；
> **当前实现与待验收状态以第 1 节为准**。

## 0. 08:30 之后的三处修正

| 问题 | 原因 | 处理 |
| --- | --- | --- |
| 已完成的还显示 | 默认 `CONFIG_APP_HIDE_DONE=n` | 默认改为 `y`（`sdkconfig.defaults` + 现有 `sdkconfig` 都改了） |
| **英文残缺（字母下半截没了）** | `genfont.py` 里基线公式符号写反：`gy = baseline - bitmap_top + y`，导致字形整体上移 `baseline-bitmap_top` 行后被字格底边裁掉；`16px em` 的 ascender+descender 实际有 22px，字格只给了 16px，西文下伸部（g/p/y）必丢 | ① 公式改为 `gy = y - baseline + bitmap_top`；② 字格高度改为按字体度量自动计算（`asc+desc`=22，基线 17）；③ 行高 22→24、每页 10→9 行 |
| 底栏数量不对 | 隐藏已完成时仍显示全部 49 | 底栏改成分页可见数量（当前 9 项） |

**08:45 后的实测**（串口日志）：

```
I (1088) app: wifi ssid=<你的SSID>
I (2368) net: got ip <设备局域网IP>
I (2389) net: time ok: 1793234353
I (6091) vikunja: page 1: 49 tasks, kept 49
I (6091) app: refreshed: 49 tasks
```

WiFi、SNTP、HTTPS（含 Let's Encrypt 证书链校验）、Vikunja 拉取全部跑通；
49 条有 due date 的任务中 **9 条未完成**，正好一屏。


## 0.1 09:40 这一轮（刷新策略）

按讨论落实了三点 + 周期调整：

| 改动 | 做法 | 效果（实测） |
| --- | --- | --- |
| filter 与 HIDE_DONE 对齐 | `refresh()` 里拼 `"<filter> && done = false"` | 响应体 **62KB → 12.4KB**，拉取耗时 9.3s → 5.6s |
| 失败快重试 | 主循环 `retries` 计数：15s → 30s → 回正常周期 | 日志实测 `15s (retries=1)` → `30s (retries=2)` → `600s (retries=3)` |
| WiFi 重连补刷 | `IP_EVENT_STA_GOT_IP` 置标志，`net_take_reconnect_event()` 在等待循环里被消费 | 重连后立刻刷新，不用等满一个周期 |
| 刷新周期 | Kconfig 默认 300 → **600s** | 日志 `next refresh in 600s (retries=0)` |

失败路径是用「把 filter 改成非法的 `due_date > 0`，故意 400」验证的，验证完已还原。

## 0.2 后续改动（2026-12-14 整理）

| 改动 | 内容 |
| --- | --- |
| 项目更名 | `rlcd-board` → `rlcd-terminal-slim`（CMake 工程名、README、本文） |
| Vikunja 接口 | 任务接口 v1 → v2：`/api/v2/tasks`，解析 `{items,total_pages}` 分页信封，仍兼容 v1 裸数组；编译通过 |
| 路线图 | `roadmap.md` 并入 [`PLAN_Roadmap.md`](PLAN_Roadmap.md)，作为唯一事实来源 |

## 0.3 M0.5 基础重构（2026-12-14）

按路线图 M0.5 拆开主循环：按键采样、HTTPS 拉取、配置来源各自独立，
`main.c` 只剩 100 ms tick 的状态更新与渲染调度。

| 模块 | 内容 |
| --- | --- |
| `main/key.c/h` | 5 ms 采样任务 + 事件队列；两个键各自去抖计时，短按 20 ms 起判、长按 800 ms 立即上报 |
| `main/fetch.c/h` | 独立网络任务跑 HTTPS；主循环投递请求、取结果；列表双缓冲交接，运行期不再反复分配 |
| `main/app_config.c/h` | `app_config_t` 统一入口，当前来源是 Kconfig + `secrets.h` |
| `main/ui.c/h` | `ui_mode_t { UI_LIST, UI_MESSAGE }` + `ui_render()` 分发；弹窗推迟到 M1c |
| `main/main.c` | 单任务同步循环 → 100 ms tick，翻页/刷新/整分表头重绘都用时间戳表达 |

配套改动：

- `vk_filter` 上限 96 → 128 字节；`url_encode()` 与 URL 缓冲同步加大，超长时打 WARN（原先是静默截断后发 400）
- 刷新后任务变少导致页码越界时，夹到新的最后一页（原行为是回第 1 页）
- 编译通过：`build/rlcd-terminal-slim.bin` 0x160BB0（8 MB 分区用 17%），无 warning
- 只做了编译验证，**实机验证待补**（见下）

### 验证清单（待实机）

**A. 不接板**

- [x] `idf.py build` 干净通过、无 warning
- [x] 全仓无 `wait_seconds` / `key_poll` 残留引用
- [x] `tools/preview_ui.py` 重新生成 `docs/ui-preview.png`，同步当前布局（2026-12-16）

**B. 实机**

> 2026-12-14 第一次实机：板子接在开发机上，通过 SSH 远程烧录 + 抓串口。
> 屏幕看不到、按键没人按，所以只勾「日志 / 网络」类，其余留到现场。

- [x] 开机顺序（串口）：`ST7305 ready` → `got ip` → `sntp synced` → `fetch start/done` → `next refresh in 600s`
- [x] 首次拉取成功：4 条（`done = false` + 有 due date）
- [x] 600 s 周期按时触发：实测间隔 600.05 s（见 0.6）
- [ ] 屏幕视觉：列表 / 表头 / 底栏是否与重构前一致（远程看不到屏）
- [ ] 长按 BOOT：出现「正在刷新 ...」，约 6 s 后回列表且数据已更新
- [ ] **长按刷新期间短按 BOOT：立即翻页，刷新完成后仍停在翻页后的页**
- [ ] 连按 BOOT 20 次：无丢键、无卡顿，最后一页后回到第 1 页
- [x] 断网重试时序：15 s → 30 s → 600 s（画面保留无法远程确认）
- [ ] 恢复网络：重新拿 IP 后立刻补刷，错误提示消失
- [ ] 刷新后任务变少：停在新的最后一页，不跳回第 1 页
- [ ] 连续运行 ≥ 30 min：只跑到 10 分钟（服务器重启中断），暂记为部分验证
- [ ] `menuconfig` 切到**按键测试模式**：两个键的电平 / 抖动 / 波形正常

## 0.4 M1b 前置实测：项目过滤（2026-12-14）

用只读 token 直连实测 `/api/v2/tasks`，结论决定 M1b 的取数方式（只记录状态码与条数，不含任务内容）。

| # | 实测项 | 结果 |
| --- | --- | --- |
| 1 | `filter=project_id = 2` | 200，返回项全部属于该项目 |
| 2 | `filter=due_date > 1970-01-02 && project_id = 2` | 200，50 条 |
| 3 | `filter=... && project_id in (2,4)` | **400**：`in (...)` 不是合法语法 |
| 4 | `filter=... && (project_id = 2 \|\| project_id = 4)` | 200，64 条 |
| 5 | 去掉括号的 `a && b \|\| c` | 200，76 条 → 与 #4 不等价，**必须带括号** |
| 6 | `GET /api/v2/projects/2/tasks` | 200，可用（备选路径） |
| 7 | `per_page=200` | 仍只返回 50 条 → 服务端上限 50，分页逻辑不能省 |
| 8 | 8 个项目 OR 的 filter（189 字符，编码后 268） | 200 → 服务端不限制 filter 长度 |

结论：

- M1b 用 `filter=... && project_id = N`，按键切换时按项目重新取数；payload 最小，
  也不需要 `in (...)`。
- 若以后要「一次取所有白名单项目」，必须写成带括号的 `||`；8 个项目约 189 字符，
  会超过当前 `vk_filter[128]` 上限，届时要再加宽。
- 只读 token 有 `project_id` 过滤权限，**不需要**退回 `/api/v2/projects/{id}/tasks`。

## 0.5 M1a 准备：INI 解析器（2026-12-14）

把 `SETTINGS.INI` 的解析做成纯 C 模块，先在没有板子的情况下验证：

| 项 | 内容 |
| --- | --- |
| `main/ini.c/h` | 逐行扫描、无动态内存；BOM / CRLF / 空白 / 大小写 / 行尾注释都处理 |
| `main/settings.c/h` | 字段映射与校验：`link`、字符串截断（UTF-8 边界）、`refresh_s` 范围、`projects` 列表、ntfy 三个字段、M2 字段 |
| `tools/hosttest/ini_test.c` | 15 组用例：基础、BOM+CRLF、注释边界、`;` 在密码里、超长行、空值、重复键、无结尾换行、UTF-8、回调中止、参数校验 |
| `tools/hosttest/settings_test.c` | 覆盖未知键、越界回退、重复键、`projects` 非法项/超 8 项/名称截断、大小写 key |
| `tools/build.sh test` | 新增子命令，gcc 直接编译运行，不需要 ESP-IDF |

与 `sd-config-plan.md` 的一处规则修订：`#` / `;` 只有位于行首或**前面是空白**时才算注释，
否则 `wifi_pass = p@ss;word` 会被截成 `p@ss`。文档与示例已同步。

同时完成 `hide_done` 清理：`app_config_t`、Kconfig、`sdkconfig.defaults` 都删掉该开关，
`fetch.c` 无条件追加 `&& done = false`，`ui.c` 去掉 3 处 `#ifdef`。

### 实机：无卡回退（2026-12-14）

板子未插卡，烧录后启动日志：

```
W (1098) sd: mount failed (ESP_ERR_TIMEOUT): 卡未插入，或不是 FAT32
I (1098) cfg: source=KCONFIG link=wifi ssid=...
I (1098) cfg: url=... token=tk_**** refresh=600s filter='due_date > 1970-01-02'
I (1099) cfg: projects=0 ntfy_topic=(off)
...
I (5712) app: refreshed: 4 tasks
```

- 无卡时 ~10 ms 内返回，不阻塞启动，回退到 Kconfig 配置（测试矩阵 #1 通过）
- 配置摘要日志已脱敏（token 只留前 5 字符）
- 底栏显示 `CFG:CFG`（屏幕内容无法远程确认，仅确认代码路径）

仍待插卡验证：`SETTINGS.INI` 生效、坏字段逐项回退、`CFG:SD`。

## 0.6 M0.5 实机验证记录（2026-12-14）

烧录 `c49b43d` 的固件后复位抓串口（只摘关键行）：

```
I (24)    boot: ESP-IDF v5.5.5-dirty 2nd stage bootloader
I (716)   app_init: Project name: rlcd-terminal-slim
I (1065)  rlcd: ST7305 ready, 400x300, fb=15000 bytes
I (1088)  app: wifi ssid=...
I (2384)  net: got ip 192.0.2.129
I (2426)  fetch: fetch start
I (3347)  net: sntp synced
I (11027) fetch: fetch done: ESP_OK, 4 tasks
I (11053) app: refreshed: 4 tasks
I (11079) app: next refresh in 600s (retries=0)
```

第二轮抓取跑到约 609 s，抓到第二次刷新：

```
I (5585)   app: next refresh in 600s (retries=0)
I (605639) fetch: fetch start
I (608841) fetch: fetch done: ESP_OK, 4 tasks
I (608967) app: next refresh in 600s (retries=0)
```

观察：

- 周期实测 **600.05 s**（5.585 s 排程 → 605.639 s 发起），偏差来自 100 ms tick，
  符合设计；第二次之后仍排 600 s。
- 稳态拉取 **3.2 s**（605.6 → 608.8）；这一轮首次拉取是 3.1 s，
  上一轮同固件首次是 8.6 s → 耗时波动在网络/服务端，不是这次重构引入的。
- `sntp synced` 出现在 `fetch start` 之后（晚 0.9–1.9 s）：首次拉取的 `updated_at`
  可能早于校时完成，底栏时间靠 `time_ok` 兜底。
- 连续运行 10 分钟：无 assert / 重启 / 重复 `fetch start`。

堆样本（长跑被服务器重启打断，只取到两个点）：

| 时刻 | 内部堆 | PSRAM |
| --- | --- | --- |
| 5.6 s | 8,512,587 | 8,304,652 |
| 608.8 s | 8,512,611 | 8,304,652 |

PSRAM 完全不变，内部堆 +24 B（日志缓冲量级），没有随刷新阶梯下降的迹象。
原计划的 30 分钟长跑被打断，补跑前先记为「部分验证」。

失败路径（临时把地址改成 `https://invalid.invalid`，验证后已恢复）：

```
I (2465)  fetch: fetch start
I (2516)  fetch: fetch done: ESP_ERR_HTTP_CONNECT, 0 tasks
W (2568)  app: refresh failed: HTTP 0 / request failed
I (2589)  app: next refresh in 15s (retries=1)
I (17589) ... next refresh in 30s (retries=2)
I (47713) ... next refresh in 600s (retries=3)
```

- 重试节奏 15 s → 30 s → 600 s 与设计一致（测试矩阵「断网」的时序部分）
- 失败时保留旧列表、底栏显示错误：代码路径正确，但屏幕内容无法远程确认

## 0.7 主机测试覆盖 Vikunja 解析（2026-12-14）

把纯解析逻辑从 `vikunja.c` 抽到 `main/vikunja_parse.c/h`，与 HTTP 解耦，新增
`tools/hosttest/vikunja_parse_test.c`：

| 覆盖点 | 内容 |
| --- | --- |
| v2 分页信封 | `{items,total_pages}` 解析、`total_pages` 透出 |
| v1 兼容 | 裸数组不修改 `total_pages` |
| 日期过滤 | 无 due_date / `0001-01-01` / 非法日期都不入列表 |
| 容量上限 | 满容量时 `truncated=true`，`parsed` 仍计全量 |
| 标题截断 | ASCII 95 字符、中文按 UTF-8 边界截断 |
| 类型异常 | `title` 非字符串、`done` 非布尔、`priority` 非数字都有兜底 |
| ISO8601 | `Z` / `+08:00` / `-05:30` 等价；非法月日、平年 2-29 返回 0 |
| URL 编码 | 空格、`>`、UTF-8 字节，小缓冲仍以 NUL 结尾 |

顺带修了一个真实缺陷：`2026-13-01T00:00:00Z` 这种「数字合法但日期不存在」的值
以前会被当成有效任务（月 13 也能算出 epoch），现在 `vk_parse_iso8601()` 返回 0，
该任务被跳过。

## 0.8 M1c ntfy 横幅（2026-12-14）

方案 B 的落地：ntfy 只作为横幅消息源，不做订阅、不做弹窗。

![横幅布局](ui-banner.png)

| 模块 | 内容 |
| --- | --- |
| `main/ntfy.c` | poll 请求、可选 Bearer、32 KB 上限；失败只影响横幅 |
| `main/ntfy_parse.c` | NDJSON 取最后一条 `message`；title 优先，否则正文首行；UTF-8 截断 |
| `main/fetch.c` | Vikunja 成功后顺带 poll；结果带 `has_banner` / `banner`，失败时保留上一条 |
| `main/ui.c` | y=248 画一行 `> 文案`，384 px 截断；无消息留空，不改 `UI_ROWS` |
| 配置 | Kconfig `APP_NTFY_URL/TOPIC` + `secrets.h` 的 `APP_NTFY_TOKEN` 兜底，SD 优先 |

主机测试 `tools/hosttest/ntfy_test.c`：过滤 open/keepalive、取最后一条、正文首行、
CRLF 与无结尾换行、坏行跳过、空频道、UTF-8 截断、参数校验。

实机（公共 ntfy.sh 主题，测试后本地配置已清空）：

```
I (5594) fetch: fetch done: ESP_OK, 4 tasks
I (9783) ntfy: poll: 1 message(s)
I (9815) app: banner: 测试标题
```

再发一条后复位，日志变为 `poll: 2 message(s)`、横幅更新为第二条，确认取的是最后一条，
且 ntfy 耗时（约 4 s）不影响 Vikunja 结果。

## 0.9 配置路线调整：NVS + SoftAP（2026-12-14）

放弃 SD 卡配置路线，改为设备自带持久化 + 手机配网。

| 模块 | 内容 |
| --- | --- |
| `main/config_store.c/h` | NVS 单 blob（魔数/版本/CRC）；保存成功后清 `provisioning` 标志；重置只删本 namespace |
| `main/config_json.c/h` | 整份 JSON 校验：`version==1`、必填字段、范围/长度、未知字段报错；主机测试覆盖 |
| `main/provision.c/h` | SoftAP `RLCD-<MAC 后 4 位>` + 随机 8 位数字密码；HTTP 页面粘贴 JSON；保存后重启 |
| `main/app_config.c` | 加载顺序：Kconfig/secrets 默认值 → NVS 覆盖；来源标记 `CFG:NVS / CFG:CFG` |
| `main/main.c` | 开机 KEY 3 秒重置；配网判定；WiFi 连续 3 次失败进 AP；SNTP 无效时每小时重试 |
| `main/debug_serial.c` | 调试串口：`reset` / `ap` / `sta` / `json`（逐行粘贴），默认关闭 |
| SNTP | 服务器数改为 3；`esp_sntp_restart()` 做小时级重试 |

保留但不再编译：`sdcard.c`、`ini.c`、`settings.c`。

实机验证（开发机无无线网卡，手机页面未测）：

```
I (1082) cfg: config loaded from NVS
I (1082) cfg: source=NVS ... refresh=60s
I (2800) cfgstore: config saved (996 bytes)
W (1087) prov: AP ssid=RLCD-C879 pass=**** url=http://192.168.4.1
I (1232) prov: http server ready on 192.168.4.1
```

- 串口 JSON 导入 → NVS → 重启后 `source=NVS`：通过
- `reset` → AP 启动、HTTP server ready：通过；`sta` → 回退编译期配置：通过
- ntfy 新格式实测（自建服务 + 临时 token）：`scanned=7 expired=3`，
  `chosen: priority=5`，横幅为最新的高优先级消息：通过；测试时 `refresh_s=60`，
  最终已改回 600
- 屏幕四检查点（新→旧→普通文本→低优先级常驻）与 TTL 失效节奏一致：通过
- **手机连 AP → 打开 192.168.4.1 → 错误 JSON 红字不重启 → 提交完整 JSON →
  保存重启 → `source=NVS` → 回连 WiFi → 任务刷新**：2026-12-14 现场验证通过
- **KEY 按住 1 秒松开的「已取消」**：现场验证通过
- **WiFi 连续失败 3 次自动进 AP**：现场 + 串口验证通过

  ```
  attempt 1/3  → 1.1 s
  attempt 2/3  → 31.2 s
  attempt 3/3  → 61.2 s
  wifi failed 3 times → 91.2 s
  重启 → AP ssid=... / http server ready
  ```

  修复前的重试路径会在 `esp_wifi_set_config()` 报 “sta is connecting,
  cannot set config” 后立即返回，导致 3 次只等了 1 次；现在只在首次设置配置，
  重试只调用 `esp_wifi_connect()` 并各等满 30 s。

- 失败标志按原因区分（B 方案，2026-12-14 已实现）：
  - `1` = 强制配网（KEY 重置 / 无可用配置），直接进 AP；
  - `2` = WiFi 失败，**下次启动先重试一次 STA（30 s）**，成功清除标志，
    仍失败才进 AP；AP 期间断电重启也会再给 STA 一次机会。
- 实测（错误 WiFi 配置）：

  ```
  attempt 1/3 → 1.1 s
  attempt 2/3 → 31.2 s
  attempt 3/3 → 61.2 s
  wifi failed → 91.2 s，reason=2 重启
  attempt 1/1 → 1.1 s
  wifi retry after failure failed → 31.2 s，原地切 AP
  AP ssid=... / http server ready → 32.7 s
  ```

  说明失败后的单次重试和 STA→AP 原地切换都正常；断电后「路由器恢复→自动
  回到列表」这条成功分支尚未现场验证（代码路径与失败分支相反）。

## 0.10 M1b 项目切换（2026-12-15）

配置里的 `projects`（最多 8 项）开始生效；`project_count == 0` 时行为与之前完全一致。

| 模块 | 内容 |
| --- | --- |
| `main/fetch.h/c` | 请求携带 `project_id` 与代际 `gen`，结果原样回传；filter 追加 `&& project_id = N`；filter/编码/URL 缓冲分别加宽到 192/640/896 并带截断 WARN |
| `main/main.c` | KEY 短按切下一个项目（循环）、长按 ≥0.8 s 回第一项；切换时清空旧列表、`page=0`、`gen++`、显示「正在切换项目」并立即拉取 |
| 旧请求处理 | `gen` 不匹配时丢弃任务列表/错误状态，但 `has_banner` 照常更新（横幅是全局信息）；若请求在途，等它返回后立刻拉当前项目 |
| `main/ui.c` | 表头左侧 `项目名 n/N`（名称限宽、保留序号与日期）；无任务显示「该项目暂无待办」；空列表 + 失败显示「加载失败」，底栏仍显示具体错误 |
| 保持 MESSAGE 模式 | 等旧请求期间整分重绘不会把空列表画出来；结果返回后恢复列表模式 |
| 重启行为 | 项目索引不持久化，重启回第一项 |

验证（不接板）：

- [x] `./tools/build.sh test` 全部通过（ini/settings/vikunja_parse/ntfy/config_json）
- [x] `./tools/build.sh build` 通过，无 warning；`build/rlcd-terminal-slim.bin` 0x1688E0
- [ ] 实机验收（见下）

实机验收清单：

- [ ] 配 3 个项目，KEY 短按循环切换，表头序号与列表内容正确
- [ ] KEY 长按回第一项；已在第一项时不重复拉取
- [ ] 无任务项目显示「该项目暂无待办」
- [ ] 重启后回到第一项
- [ ] 刷新进行中切项目：旧结果被丢弃，最终停在最后选中的项目；横幅仍可更新
- [ ] 切换后拉取失败（断网/非法地址）：中间显示「加载失败」，底栏显示具体错误
- [ ] `projects` 为空时行为零回归
- [ ] 最长项目名不挤掉序号/日期

**saved filter 评估（2026-12-15）**：只读探测 Vikunja v2.7.0：
`GET /api/v2/filters` 与 `GET /api/v1/filters` 均 405；`GET /api/v2/filters/{id}` 可读单条
（`filters.filter` / `sort_by` / `order_by` / `filter_include_nulls`）；saved filter 以负 ID
伪项目出现在 `GET /api/v2/projects`，`/api/v2/projects/-N/tasks` 可拉任务。
结论：技术上能读，但发现入口、token 身份差异和 filter 语法兼容不稳，本期不做。

## 0.11 M2 底栏信息位与天气（2026-12-15）

| 模块 | 内容 |
| --- | --- |
| `main/ui.c` | 底栏左侧 `1/2 共5/12 今日3 逾期1`（去空格紧凑格式）；去掉 `CFG:*` 与 IP；右侧天气；左侧优先、右侧按剩余宽度截断 `…` |
| 统计 | `今日` = 本地今日到期且 `due_epoch >= now`；`逾期` = `due_epoch < now`；时钟无效时隐藏两项 |
| `main/vikunja.c/h` | v2 信封 `total` 写入 `vk_list_t.total`（v1 回退为 count）；新增 `vk_count()`：`per_page=1` 只读 `total` |
| `main/fetch.c/h` | 请求带 `want_weather`；Vikunja 成功后额外发项目未完成计数请求（失败只影响 `num2`）；返回 `undone_total`、天气状态/文案 |
| `main/weather.c/h` + `weather_parse.c/h` | Open-Meteo 当日 `weather_code` + 最高/最低温 → `阴 23°/15°`；WMO 代码中文化；主机可测解析 |
| 配置 | `info_box` 复用为开关：`0` 关闭 / `1` 底栏天气（旧 `2` 废弃）；`info_box=1` 必须同时提供 `weather_lat`/`weather_lon`；`weather_coords_set` 写入 NVS wire 的 `reserved` 位（不升版本） |
| 天气节奏 | 首次拉取即尝试；成功后 30 min 再拉，失败 5 min 后重试（保留上一条）；切换项目产生的旧结果里天气也照常更新 |
| 测试 | 新增 `tools/hosttest/weather_test.c`；`config_json_test` 补 info_box/坐标组合；`vikunja_parse_test` 补 `total` |

验证（不接板）：

- [x] `./tools/build.sh test` 通过（ini/settings/vikunja_parse/ntfy/config_json/weather）
- [x] `./tools/build.sh build` 通过，无 warning；`build/rlcd-terminal-slim.bin` 0x1698D0
- [x] Linux 侧 `curl` 验证 Open-Meteo URL/字段与 `weather_parse` 期望一致
- [ ] 实机验收（见下）

实机确认（2026-12-15，远程串口日志，屏幕肉眼未看）：

用临时开启的 `debug_serial` 把配网 JSON 写入 NVS（正式固件仍关闭该开关），刷回正式固件后日志：

```
I cfg: source=NVS ... projects=1
I app: weather: enabled
I fetch: fetch start (project_id=3 gen=0)
I vikunja: page 1: 1 tasks, kept 1
I fetch: undone total: 1
I ntfy: poll: 2668 bytes, scanned=12 expired=11 rejected=0
I fetch: weather: 阴 -1°/-6°
I app: refreshed: 1 tasks
I app: weather updated: 阴 -1°/-6°
I app: next refresh in 600s (retries=0)
```

- [x] 配置从 NVS 加载，`projects=1` 且请求带 `project_id=3`
- [x] 天气开关启用，Open-Meteo 真实请求成功（`阴 -1°/-6°`）
- [x] 轻量计数请求成功（`undone total: 1`）
- [x] 临时 ntfy token 生效（401 消失，扫描到 12 条消息）
- [ ] 屏幕最终画面肉眼确认（远程看不到）

实机验收清单：

- [ ] 底栏显示 `页码 共due/未完成 今日 逾期`，右侧天气格式正确
- [ ] `info_box=0`/旧 NVS 配置：右侧留空、不发天气请求、底栏与升级前统计语义正确
- [ ] 时钟无效时只显示 `页码 共due/未完成`
- [ ] 断网/天气接口失败：任务列表与刷新周期不受影响，保留上一条天气
- [ ] 超大数字/长天气文案：左侧页码不被截断，右侧出现 `…`
- [ ] 项目切换后未完成数与今日/逾期随当前项目更新

## 0.12 T1.5 PC agent（2026-12-15）

板子新增 `link=usb` 数据源；PC 端同仓库 `agent/` 是 Go 单 exe（Linux/Windows 交叉编译均通过）。

| 模块 | 内容 |
| --- | --- |
| `main/usb_proto.c/h` | 帧编解码 `\x02<ASCII len>\x03<payload>\n`；主机测试覆盖分片、日志/垃圾流、坏帧恢复 |
| `main/usb_link.c/h` | USB 协议任务：字节流 `read()` 分帧（不用 `fgets`）、ping/hello 校时、tasks 复用 `vk_parse_page`、sys 天气、notify（含过期）、30 s 心跳超时 |
| `main/fetch.c/h` | 按 `cfg->link` 分发 WiFi/USB；新增 `fetch_cancel_pending/link_online/poll_weather/poll_notify` |
| `main/main.c` | `link=usb` 跳过 WiFi/SNTP；在线状态切换触发重发 sub；底栏右侧离线覆盖 `PC 离线`；通知过期按 tick 清理 |
| `agent/` | Go module：`proto`（帧编解码+日志解析）、`config`（宽松读配网 JSON，忽略 WiFi）、`vikunja`（任务+未完成计数）、`ntfy`（长连接+元数据/TTL/优先级选择）、`weather`（Open-Meteo）、`seriallink`（自动枚举/重连 USB Serial-JTAG）、`agent` 编排 |
| 协议 | agent→板：`hello` / `ping` / `tasks` / `notify` / `sys`；板→agent：`ready` / `sub` / `pong` |

验证（不接板 / 远程串口）：

- [x] 固件 `./tools/build.sh test`（含 `usb_proto_test`）全部通过；`idf.py build` 无 warning
- [x] agent `go test ./...` 全部通过；`GOOS=windows GOARCH=amd64 go build` 通过
- [x] 实机 USB 模式（临时用 debug_serial 写入 `link=usb` 配置后刷回正式固件）：
  - 日志出现 `usblink: agent online` → `app: pc agent online, request tasks now` → `sub project_id=3 gen=0`
  - agent 拉取任务/计数成功：`tasks project=3 gen=0: 1 items, total=1 undone=1 (238ms)`
  - 板子日志：`tasks result: gen=0 err=ESP_OK tasks=1 total=1 undone=1` → `refreshed: 1 tasks`
  - 天气经 agent 下发：agent `weather: 阴 -1°/-6°` → 板子 `app: weather updated: 阴 -1°/-6°`
  - ntfy 长连接 `ntfy stream connected`
  - 停 agent 30 s 后板子 `W app: pc agent offline`；重启 agent 后自动恢复 `pc agent online` + 重新拉取任务
  - 通过串口注入 `ping` + `notify` 帧：`app: banner: 测试横幅` → 到期 `app: banner expired`
- 验证完成后已将 NVS 配置恢复为原 WiFi 配置并刷回正式固件（debug serial 关闭）；
  `debug_serial` 打开时会跳过 USB 协议任务避免两个任务同时读 stdin
- [ ] Windows 实机串口枚举/重连、物理拔插 10 次、PC 睡眠 5 min 后恢复（待现场）
- [ ] 屏幕视觉：底栏 `PC 离线` 覆盖、回车后天气恢复、USB 模式任务渲染与 WiFi 一致（远程看不到）
- [ ] USB 模式下 KEY 切项目（板子已发 `sub` 逻辑已复用，但只有 1 个项目，未现场按键验证）

## 0.13 电池电压检测（2026-12-16）

| 模块 | 内容 |
| --- | --- |
| `main/batt.c/h` | GPIO4 / ADC1_CH3，板上 200 kΩ/100 kΩ 1/3 分压；12 dB 衰减 + curve fitting 校准（失败回退线性）；每次 16 次采样平均，再 EMA 平滑 |
| `main/batt_logic.c/h` | 纯逻辑：电压分档与 EMA，抽离后可在主机侧测试 |
| 分档 | ≥4.10 V 4 格；≥3.90 V 3 格；≥3.75 V 2 格；≥3.60 V 1 格；其余空电；<3.40 V 低电叹号 |
| `main/ui.c` | 表头电池图标（日期左侧）；`battery_always=0` 时仅 1 格/空电/低电显示，2–4 格隐藏 |
| 配置 | `battery_always`（默认 1）写入配网 JSON / NVS `reserved` 位 `0x02`，不升 NVS 版本，旧配置兼容 |
| 刷新 | 启动时采样一次，主循环每 30 s 采样一次；显示等级或警告变化才重绘 |
| 主机测试 | 新增 `tools/hosttest/batt_logic_test.c`（分档边界、警告阈值、EMA 初值/舍入/收敛）；`config_json_test` 补 `battery_always` 默认值/0/越界用例 |
| 预览 | `tools/preview_ui.py` 同步 M1b/M2/电池布局并重新生成 `docs/ui-preview.png` |

验证（不接板，2026-12-16 全部通过）：

- [x] `./tools/build.sh test`：ini / settings / usb_proto / batt_logic / vikunja_parse / ntfy / config_json / weather 全部通过
- [x] `./tools/build.sh build`：无 warning；`build/rlcd-terminal-slim.bin` 0x16eb60
- [x] agent：`go test ./...`、`go vet ./...`、Windows amd64 交叉编译通过
- [x] `docs/ui-preview.png` 已按当前布局重新生成
- [ ] 实机 ADC 读数对比万用表、电量阈值标定、表头视觉与低电行为（见 `PLAN_FieldChecklist.md`）

## 0.14 现场验收（2026-12-16）

按 [`PLAN_FieldChecklist.md`](PLAN_FieldChecklist.md) 做 WiFi/屏幕/按键/失败路径现场验收；
PC Agent/USB、电池仪器项、打壳与需要改真实任务数量/断路由器项按要求暂缓。

| 发现/完成 | 说明 |
| --- | --- |
| 修复截断省略号 | `main/canvas.c` 与 `tools/preview_ui.py`：截断时原先没有给末尾 `…` 预留宽度且返回值停在省略号起点，导致长任务标题/长横幅末尾没有 `…`，表头长项目名还可能被 `n/N` 覆盖；改为预留 `ell_w` 并返回省略号后的 x 坐标，现场复测长横幅/长标题/长项目名均正常 |
| 已验证 | 10/9 行列表、表头/底栏/天气、`info_box=0` 留空、空态两种文案、ntfy 真实消息/超长截断/TTL 清空、BOOT 翻页/刷新中翻页/长按/连按、KEY 4 项循环/长按/空项目/重启回第 1 项、精简配置 KEY 无效、KEY 重置取消与按满 3 秒进 AP、不可达 Vikunja/ntfy 地址下重试与天气独立；错误 WiFi 3 次→重启→1 次→AP 及断电重启再试 1 次 |
| 待确认 | 按键测试模式 BOOT 原始边沿抖动偏高（`bounce=12~58`，KEY `0~2`），正式固件去抖后功能正常；`s_gen` 在全量缓存设计下未递增（旧结果不丢弃，日志无 `discard stale result`），与清单文案不一致 |
| 未测/待条件 | 真实断网恢复与天气失败保留、任务变少页越界、时钟无效底栏、超长天气文案、30 分钟连续运行、万用表/多档电池电压/低电行为/静态电流、外壳结构、USB 拔插 10 次/底栏刷新中/Windows 实机 |

`./tools/build.sh test` 在修复后重新全量通过；最终已恢复原 NVS 配置并刷回正式固件
（`CONFIG_APP_DEBUG_SERIAL` 关闭，`CONFIG_APP_MODE_TODO=y`）。

## 0.15 PC Agent Linux 本机评估（2026-12-17）

用本机 Go 1.27.4 对 `agent/` 做 Linux 实机评估；板子临时导入 `"link":"usb"` 配置后刷回正式固件，评估结束保留 USB 配置供后续 Windows 实机测试。

| 项 | 结果 |
| --- | --- |
| 构建/单元测试 | `go test ./...`、`go vet ./...` 通过；`dist/rlcd-agent` 与 Windows amd64 交叉编译通过 |
| 串口连接 | 自动枚举 `/dev/ttyACM0` 成功；`-port /dev/ttyACM0` 手动指定成功；串口不存在时日志提示并自动重试 |
| USB 启动链路 | 板子 `source=NVS link=usb` / `waiting for PC agent` / `usb link task ready` / `weather: via agent`，屏显 `正在等待 PC ...`；agent 启动后 `agent online` → `sub gen=0` → 14 tasks / undone 27 → `refreshed: 14 tasks, view=14`，天气 `阴 1°/-5°` 与 WiFi 模式一致 |
| ntfy 长连接 | 真实消息发布后 0.10s 到 agent `notify`、约 0.1s 到板子 `banner`；TTL=30s 消息约 29.5s 后 `banner expired` 并 `notify cleared`，屏显出现/消失正常 |
| 多项目切换 | USB 模式下现场 4 项循环正常；`switch project: ... cached=1/0/6/14`，每次 `sub gen=0` → `refreshed: ... view=1/0/6/14`（agent 返回全量任务、板子本地过滤） |
| 强杀/重启 | `kill -9` 后 27.88s 板子 `pc agent offline`，现场确认 `PC 离线` + 旧列表保留；重启 agent 0.05s 自动连接、0.76s 刷新，恢复列表/天气并消失 |
| 手动复位 | PWR 实际为长按关机 + 短按开机；重启时 agent 检测 `Port has been closed` → 断开重试 → 约 5s 重连，板子 `time synced from agent`、`weather updated`、`sub gen=0`、`refreshed: 14 tasks, view=14` |
| 物理拔插 | 现场完成 1 次 USB 拔插：agent 断开并持续 `serial open /dev/ttyACM0 failed: no such file or directory`，插回后自动重连，板子重启并恢复时间/天气/任务；**10 次未做** |
| 观察 | agent 在板子 30s 离线超时内快速重启时板子仍 online，不会立即补刷 `sub`，旧列表保留至下次周期/按键；超时离线后再恢复会立即补刷 |

## 0.16 Windows PC Agent 实机验收（2026-12-17）

从 WSL 交叉编译 `agent/dist/rlcd-agent.exe`，通过 WSL→Windows PowerShell 以隐藏窗口启动/停止；板子接在 Windows 宿主机，串口为 `COM5`（`USB\VID_303A&PID_1001&MI_00`）。验收中发现并修复了两处 Windows 特有行为。

| 项 | 结果 |
| --- | --- |
| 构建/单元测试 | `go test ./...`、`go vet ./...` 通过；Linux 与 Windows amd64 构建通过 |
| 自动枚举/手动端口 | 无 `-port` 自动枚举 `COM5` 连接成功；`-port COM5` 正常；`-port COM99` 日志 `Serial port not found` 并持续重试 |
| 启动链路 | `serial connected: COM5` → `board serial connected` → `hello sent` → 板子 `usblink: agent online` / `pc agent online, request tasks now` → `sub gen=0` → `tasks all gen=0: 12 items, total=12 undone=27` → `refreshed: 12 tasks, view=12`；天气 `阴 6°/-2°` 由 agent 下发；`ntfy stream connected` |
| ntfy 长连接/中文横幅 | 真实消息经长连接到达 agent 并下发板子；TTL=30s 消息约 30s 后板子 `banner expired` → agent `notify cleared` → `app: banner: (empty)`；再发中文消息 `中文日志与横幅验收` 屏显正常 |
| 修复 1：关闭串口复位板子 | Windows `usbser.sys` 在进程退出/关闭句柄时拉低 DTR/RTS，导致 ESP32-S3 USB Serial/JTAG 复位：原 `Stop-Process` 后板子重启为等待页而非 `PC 离线`。`agent/internal/seriallink/seriallink.go` 在 Windows 下打开串口时设置 `InitialStatusBits{DTR:false, RTS:false}`，关闭时不再产生边沿；临时串口工具对照验证有效 |
| 修复后断连/恢复 | 停止 agent 35s 期间板子未重启（uptime 连续），30s 时日志 `W app: pc agent offline`，屏显确认 `PC 离线` + 旧列表保留；重启 agent 自动连接并 `pc agent online` → `sub` → `refreshed: 12 tasks`，屏显恢复 |
| 快速重启观察 | 停止 agent 约 5s 后重启：板子仍保持 online（未到 30s 超时），日志无 `pc agent offline`、未触发 `sub` 补刷；旧列表保留至下次周期/按键/BOOT 刷新（与 Linux 观察一致） |
| 修复 2：Windows 控制台中文 | 系统默认代码页为 936，Go 输出 UTF-8 中文会乱码。新增 `agent/cmd/rlcd-agent/console_windows.go` 启动时调用 `SetConsoleOutputCP/SetConsoleCP(65001)`（非 Windows 为空实现）；在默认 cmd 窗口验证 `weather: 阴 6°/-2°`、`notify: "中文日志与横幅验收"` 与板子横幅均无乱码 |
| 物理拔插 | 现场完成 **5 次**（每次拔出约 2–3s 再插回）：日志 5 次 `Port has been closed` → `serial disconnected` → `未找到 Espressif USB 串口` → 约 7–13s 自动 `serial connected: COM5`；板子由电池供电未重启、uptime 连续，屏幕列表/天气保持正常。**距 10 次还差 5 次** |
| PC 睡眠 5 分钟 | 用户要求稍后主动触发，本次未测 |

## 1. 当前状态

### 代码状态

| 模块 | 状态 |
| --- | --- |
| ESP-IDF v5.5.5 工具链 | ✅ 已装 |
| 固件编译 / 烧录 | ✅ `tools/build.sh build/flash` 可用；ST7305、PSRAM、按键启动正常 |
| M0.5 基础重构 | ✅ 代码完成（key/fetch/app_config/ui 拆分） |
| M1a 配置与配网 | ✅ NVS + SoftAP，串口/手机端到端已验证 |
| M1b 项目切换 | ✅ 代码完成；`project_id=3` 实机拉取已验证，多项目按键待现场 |
| M1c ntfy 横幅 | ✅ 代码完成，公共 ntfy 与现场 TTL 流程验证过 |
| M2 底栏统计 + 天气 | ✅ 代码完成；实机日志验证了计数、天气、任务刷新；屏幕视觉待现场 |
| T1.5 PC agent | ✅ 代码完成；Linux/USB 全链路与 Windows 实机自动枚举、离线恢复、中文日志/横幅已验证；Windows 睡眠恢复与补满 10 次拔插待测 |
| 电池电压检测 | ✅ 代码与纯远程验证完成（分档/EMA 主机测试、编译、预览图）；实机标定与视觉待现场 |
| 屏幕最终视觉 | ✅ WiFi 与 Linux USB 模式已完成现场肉眼确认；电池多档/低电档待仪器条件 |
| 现场交互验收 | ✅ BOOT/KEY/重置/按键测试/Linux+Windows agent 已验证；Windows 拔插 5/10、Windows 睡眠恢复与部分断网项待现场 |

主机测试与构建：

- 固件：`./tools/build.sh test`（含 `usb_proto_test`）、`./tools/build.sh build` 均通过
- agent：`go test ./...`、`go vet ./...`、Windows 交叉编译均通过
- 板子当前保留 USB 配置（`link=usb`），Windows 侧 agent 正在运行；WiFi 模式需在配网 JSON 里改 `"link": "wifi"` 并重新写入 NVS

### 待现场验收（汇总）

完整细节与操作步骤已整理到 [`PLAN_FieldChecklist.md`](PLAN_FieldChecklist.md)；
这里只列截至 2026-12-17 仍待确认的项目：

- [x] 屏幕视觉：列表/表头/底栏/横幅/天气，以及 USB `PC 离线` 覆盖（2026-12-16/17）
- [x] BOOT 短按翻页、长按刷新；刷新中翻页；连按 20 次（2026-12-16）
- [x] KEY 循环切换、长按回第一项、无任务项目文案、重启回第一项（WiFi/USB 均已验证）
- [x] Linux PC agent：USB 启动、数据一致、KEY 切换、ntfy 长连接、强杀离线/重启、手动复位（2026-12-17）
- [ ] 失败/恢复路径：真实断网、切换后失败、恢复网络补刷、路由器恢复后断电重启、天气失败保留、任务越界
- [ ] 电池：万用表对比 ADC、阈值标定、`battery_always` 两档低电、低电警告、静态电流
- [ ] 连续运行 ≥ 30 分钟
- [ ] USB：物理拔插 10 次（Linux 1 次 + Windows 5 次）、底栏 `刷新中` 状态
- [x] Windows PC agent：自动枚举/手动端口、强杀离线与恢复、中文日志与横幅（2026-12-17）
- [ ] USB：Windows 拔插补满 10 次（差 5 次）、PC 睡眠 5 分钟后恢复
- [ ] 按键测试模式 BOOT 原始抖动确认（界面/日志功能已验证）
- [ ] 外壳与结构（打壳阶段）

## 2. 已完成的工作

### 文档与硬件准备
- 阅读官方文档并确认屏幕驱动为 **ST7305**，从官方示例提取初始化序列、引脚和 1bpp 映射算法；
- 实测芯片：ESP32-S3 QFN56 v0.2 / 16MB Flash / 8MB Octal PSRAM。

### 固件（`main/`）
| 文件 | 作用 |
| --- | --- |
| `rlcd.c/h` + `canvas.c/h` + `font*` | ST7305 驱动、1bpp 画布、16px 点阵字体（ASCII + GB2312） |
| `vikunja.c/h` + `vikunja_parse.c/h` | HTTPS 拉取、v2 分页信封、ISO8601、任务解析（可主机测试） |
| `ntfy.c/h` + `ntfy_parse.c/h` | ntfy 轮询与元数据/TTL/优先级选择（WiFi 模式） |
| `weather.c/h` + `weather_parse.c/h` | Open-Meteo 天气（WiFi 模式） |
| `key.c/h` + `ui.c/h` + `main.c` | 按键事件、列表/消息渲染、100ms tick 主循环 |
| `app_config.c/h`、`config_store.c/h`、`config_json.c/h`、`provision.c/h` | 配置加载、NVS 持久化、配网 JSON 校验、SoftAP 页面 |
| `usb_proto.c/h` + `usb_link.c/h` | USB 帧编解码与 agent 协议任务（T1.5） |
| `debug_serial.c`、`keytest.c` | 串口调试入口（默认关闭）、按键测试模式 |

### PC agent（`agent/`，Go）
- `cmd/rlcd-agent` + `internal/{proto,config,vikunja,ntfy,weather,seriallink,agent}`；
- 单 exe，支持 Windows/Linux 交叉编译；复用配网 JSON（忽略 WiFi 字段）。

### 工具（`tools/`）
- `genfont.py`、`preview_ui.py` / `preview.py`、`build.sh`、`sample_tasks.json`；
- `tools/hosttest/`：INI/settings/vikunja/ntfy/config_json/weather/usb_proto 主机测试。

## 3. 关键设计

1. **不用 LVGL**：屏幕是 1bpp 单色，LVGL 要改 `LV_COLOR_DEPTH=1` 再做中文字库转换，
   两套工具链成本高于自写 300 行画布；自写还能完全控制"方块/✓/! 标记 + 中划线"这些细节。
2. **中文字体编译进 flash**：约 315KB 位图放 flash（`const`），运行时只做二分查找，
   不占 RAM；PSRAM 用来放画布（15KB）、任务数组和 USB 帧缓冲。
3. **筛选交给服务端**：`filter=due_date > 1970-01-02` + `sort_by=due_date&order_by=asc`，
   单页 50 条 62KB；客户端再按 epoch 重排兜底。
4. **已完成任务一律不显示**：服务端 filter 固定追加 `done = false`，界面只处理未完成任务。
5. **密钥隔离**：实际 WiFi/token 在 `main/secrets.h` 或 NVS；仓库只提交示例，
   agent 使用 `.gitignore` 的配网 JSON。
6. **数据源可切换**：`link=wifi` 由板子自己跑 HTTPS/ntfy/天气；`link=usb` 由 PC agent 供数，
   板子只保留解析/显示与心跳超时逻辑。

## 4. 验证过的东西（不靠猜）

| 检查项 | 方法 | 结果 |
| --- | --- | --- |
| ST7305 初始化序列 | 用脚本逐条比对官方 `display_bsp.cpp` 与本项目 `rlcd.c` | 85 条命令 + 参数完全一致 |
| 像素映射 | C 程序对全部 120000 个 (x,y) 同时跑官方公式和本项目公式 | 0 处不一致 |
| ISO8601 解析 | 单独编译 `parse_iso8601` 与 Python `datetime.fromisoformat` 对比 4 组样例 | 秒级完全一致 |
| 字体渲染 | `tools/preview.py` 把生成的位图还原成 PNG，并逐字形打 ASCII 点阵核对 | 中英文完整（含 g/p/y 下伸部），无错位 |
| Vikunja 接口 | curl 打 `/api/v1/tasks`（切 v2 之前），验证 filter/排序/token | 200，49 条 |
| TLS 根证书 | 检查服务器证书链（YE1 ← Root YE ← ISRG Root X2 ← X1），并在 IDF `cacrt_all.pem` 中检索 | 含 ISRG Root X2，理论可通过校验 |
| 固件启动 | 串口抓日志 | PSRAM 8MB OK、ST7305 ready、无 assert/重启 |

## 5. 现在怎么用

### WiFi 模式（默认）

1. 连 WiFi → 拿 IP → SNTP 校时
2. 拉当天任务 + 项目未完成计数，按 due date 升序显示
3. 每 600 秒刷新；失败快重试 15s → 30s → 600s
4. **BOOT 短按翻页，长按 ≥0.8s 立即刷新**
5. 配了多个项目时：**KEY 短按切下一个项目，长按 ≥0.8s 回第一项**
6. 底栏：`页码 共due/未完成 今日 逾期`，右侧天气（`info_box=1` 时）
7. ntfy 横幅显示在列表与底栏之间

### USB 模式（T1.5）

1. 配网 JSON 设 `"link": "usb"` 并写入 NVS
2. PC 上运行 `agent/`（详见 `agent/README.md`）：
   ```bash
   cd agent
   go build -o dist/rlcd-agent ./cmd/rlcd-agent
   ./dist/rlcd-agent -config ../render/provision.json
   ```
3. 板子跳过 WiFi/SNTP，等待 agent 的 `hello/ping`；agent 负责任务、ntfy、天气和时间同步
4. 30s 没有 agent 帧时底栏右侧显示 `PC 离线`，旧任务保留
5. agent 占用串口时先停止它再 `idf.py flash/monitor`

### 重新烧录

```bash
cd <项目目录>
./tools/build.sh all      # 需要支持 TTY 的终端
# 或者分两步：
./tools/build.sh build && ./tools/build.sh flash
```

已知说明：

- 屏幕视觉仍需现场确认；远程只能看到串口日志。
- `render/provision.json` 是本地真实配置，已被 `.gitignore` 忽略。
- `debug_serial` 打开时会跳过 USB 协议任务，避免两个任务同时读 stdin。

## 6. 踩坑记录（环境相关）

1. **github.com 直连不可达**（`curl` 8s 超时、`git ls-remote` 挂死）。
   - gitee 镜像 `gitee.com/EspressifSystems/esp-idf` 可用（v5.5.5 tag 在）；
   - 但镜像里 `.gitmodules` 是相对路径，解析成 gitee 上不存在的仓库，
     必须 `url."https://ghproxy.net/https://github.com/".insteadOf` 双重重写（github + gitee 前缀）；
   - jihulab 镜像已失效（401）；
   - `dl.espressif.com` 不可达，工具链走 `IDF_GITHUB_ASSETS=dl.espressif.cn/github_assets`。
2. **cmake/ninja 系统未装、sudo 要密码** → `uv tool install cmake` / `ninja` 装到 `~/.local/bin`。
3. **子模块被中断会留空目录**（unity/spiffs/protobuf-c），`git submodule status` 仍显示正常，
   但 CMake 报 `Include directory ... is not a directory`，需删目录重新 `submodule update`。
4. **`CONFIG_XXX` 为 n 时宏是未定义而不是 0**，`#if CONFIG_XXX` 编译不过，要用 `#ifdef`。
5. **Vikunja 细节**：无 due date 的任务是 `0001-01-01T00:00:00Z`；
   `filter=due_date > 0` 会 400（0 非法日期），要用 `1970-01-02`；
   `MAX_ITEMS_PER_PAGE=50`，所以按 page 循环拉取。
6. **`/api/v1/user` 返回 401** 但任务接口 200：只读 token 没有 user 接口权限，正常
   （任务接口现为 `/api/v2/tasks`）。
7. **点阵字体基线公式写反**（本项目最坑的一个 bug）：`gy = baseline - bitmap_top + y`
   会让字形整体上移后被字格下边裁掉，表现就是"中文还行、英文下半截没了"。
   正确写法 `gy = y - baseline + bitmap_top`。另外字格高度不能直接等于 em：
   16px em 的 `ascender+descender` 是 22px，必须按字体度量算，否则 g/p/y 的下伸部必丢。

## 6.5 相关文档

- [`PLAN_Roadmap.md`](PLAN_Roadmap.md)：**开发路线图**——T1（待办 + 消息终端）到 T2（多应用）的
  已定决策、里程碑、改动清单与验收标准。后续开发以它为准。
- [`PLAN_FieldChecklist.md`](PLAN_FieldChecklist.md)：**现场验收清单**——远程无法验证的屏幕视觉、
  按键交互、物理拔插、电池实测与 Windows 实机项目。
- [`../agent/README.md`](../agent/README.md)：PC agent 的构建、运行与串口注意事项。
- [`PLAN_T1Scope.md`](PLAN_T1Scope.md)：T1 是否保留 ntfy 通知、采用哪种通知形态的决策对照表，
  附各方案对配置字段与工期的影响。
- [`ntfy-evaluation.md`](ntfy-evaluation.md)：ntfy 通知接入的方案评估、实测单次请求字节数、
  月度流量、功耗换算、双板模式设计建议。**评估时的弹窗/未读徽标结论已被后续决策取代**：
  T1 最终采用单行横幅，T1.5 USB 模式使用长连接（见 `PLAN_T1Scope.md` 与本文 0.8/0.12）。
- [`sd-config-plan.md`](sd-config-plan.md)：SD 卡配置的历史方案（已归档，
  当前实现为 NVS + SoftAP，见本文第 0.9 节）。
- [`SETTINGS.INI.example`](SETTINGS.INI.example)：旧 INI 字段示例（已归档）。
- [`ref/`](ref/)：板卡硬件参考资料（引脚表、顶部按键方向、电源/烧录、官方链接）。

## 7. 后续待办

- [ ] 现场验收：按 [`PLAN_FieldChecklist.md`](PLAN_FieldChecklist.md) 逐项确认（第 1 节有汇总）
- [x] 重新生成 `docs/ui-preview.png`，同步 M1b 表头、M2 底栏与电池图标（2026-12-16）
- [x] 清理 `PLAN_Roadmap.md` 中已完成的远程验收 checkbox（2026-12-16）
- [ ] T2 app 框架：先定多应用切换交互，再实现 `app_t` / overlay
- [ ] 打壳：外壳、供电、静态电流实测与续航估算
- [ ] saved filter：已评估，暂缓
- [ ] （可选）按键测试模式现场波形确认
- [ ] （可选）按优先级/项目名加侧边标记（单色屏只能用图形/符号区分）

## 8. 安全说明

- 本目录中**没有** WiFi 密码，也没有 API token；`main/secrets.h` 被 `.gitignore` 排除。
- 本轮使用的 Vikunja token 是临时只读 token，可随时在服务端吊销。
