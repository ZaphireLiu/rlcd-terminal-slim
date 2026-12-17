# 现场验收清单 · 屏幕 / 按键 / USB / 电池

> 记录必须在设备旁“看屏幕 + 动手操作/接仪器”才能验证的项目；纯远程（主机测试、编译、串口日志、PC 预览图）已完成，不在此重复。
> 2026-12-16 现场验收：WiFi 模式与按键相关的屏幕/交互/失败路径已完成一轮，修复 1 个截断省略号 bug；
> 2026-12-17 完成 Linux PC Agent 本机评估：USB 启动、渲染一致、KEY 切换、ntfy 长连接、强杀离线/重启恢复、手动复位、1 次物理拔插。
> 2026-12-17 完成 Windows PC Agent 实机验收：自动枚举/手动端口、强杀离线与恢复（修复关闭串口复位板子）、中文日志与横幅（修复控制台 UTF-8）、物理拔插 5 次；睡眠 5 分钟与剩余 5 次拔插待补。
> 剩余未测：电池仪器项与外壳、部分断网/天气失败/任务越界/30 分钟稳定性、USB 拔插补满 10 次、Windows 睡眠恢复。
> 最后修改：2026-12-17

## 0. 验收前准备

建议准备三份配置，按需切换并重启设备：

1. **WiFi 多项目配置**：`link` 省略或 `"wifi"`；`projects` 配 3 个（其中一个无任务）；
   `info_box=1` + `weather_lat/weather_lon`；`ntfy_*` 配真实主题；`battery_always=1`
2. **WiFi 精简配置**：`projects` 为空、`info_box=0`、`battery_always=0`，用于回归旧行为
3. **USB 配置**：`"link": "usb"`，其余字段与 WiFi 多项目配置相同；PC 上能运行 `agent/`

工具/环境：

- 可正常亮屏的板子 + 可充电 18650 电池 + Type-C 线
- 万用表（测电池电压/分压点）
- 手机/另一台设备（发 ntfy 消息、看配网页面）
- Windows 电脑（USB 串口枚举与睡眠恢复）
- 网络可以断开/恢复（路由器断电或停用 AP）

> 检查时记录“日期、配置版本、现象、串口日志片段”，失败项直接标 `[ ]` 并附日志。

### 当前剩余待检查项（2026-12-17 收口）

- **屏幕/视觉**：电池图标 2/1/空/低电档与 `battery_always` 低电显示（需电池电压条件）；时钟无效时底栏；超长天气文案截断；失败后保留旧列表（需真实断网）。
- **交互/失败路径**：切换后断网失败显示；`切换过程中旧结果被丢弃` 设计与清单文案确认；按键测试 BOOT 原始抖动；真实断网/恢复、路由器恢复后断电重启成功分支、天气接口失败、ntfy 失败保留上一条、任务变少页码越界、连续运行 ≥30 分钟。
- **USB / PC Agent**：USB 拔插 10 次（Linux 1 次 + Windows 5 次，还差 5 次）；底栏 `刷新中` 状态；Windows 睡眠 5 分钟唤醒；agent 在 30s 离线超时内快速重启不立即补刷 `sub` 的行为已确认（Linux/Windows 一致）。Windows 自动枚举 COM、强杀/重启、中文日志/横幅已完成。
- **电池与电源**：万用表对比、4.2/3.9/3.75/3.6/3.4 V 分档核对、阈值调整、低电放电行为、30s 采样观感、静态电流。
- **外壳与结构**：打壳阶段全部项。

### 2026-12-16 现场验收记录

- **设备/固件**：当前板子，正式固件（`CONFIG_APP_DEBUG_SERIAL` 关闭，`CONFIG_APP_MODE_TODO=y`）；
  测试中临时刷过 debug_serial 与按键测试模式，结束后均已刷回正式固件并恢复原 NVS 配置。
- **配置**：原 WiFi 多项目配置（4 页：所有/游戏/空/合并；`info_box=1`；`battery_always=1`；ntfy）；
  另临时使用过精简空列表、错误 Vikunja 地址、错误 ntfy 地址、错误 WiFi、23 个 `W` 长项目名、`battery_always=0`、`refresh_s=30` 等配置，验证后已还原。
- **启动/刷新日志**：
  - `batt: raw=1611 pin=1369mV bat=4107 mV (filtered 4107 mV) level=4 warn=0`（另多次在 4095~4107 mV / level 3~4 间）
  - `fetch: page 1 undone: 27` / `page 2: 1` / `page 3: 0` / `page 4: 11`，`app: refreshed: 14 tasks, view=14`
  - `fetch: weather: 阴 1°/-5°`，`app: next refresh in 600s (retries=0)`
- **失败/重试**：不可达 Vikunja 地址下 `next refresh in 15s (retries=1)` → `30s (retries=2)` → `600s (retries=3)`；
  期间 `weather: 阴 1°/-5°` 仍成功、`weather updated`。错误 ntfy 地址下 `ntfy: poll failed: HTTP 0 (ESP_ERR_HTTP_CONNECT)`，
  任务 `refreshed: 14 tasks`、`next refresh in 600s (retries=0)` 不受影响。
- **错误 WiFi**：首次启动 3 次 30 s 超时后 `wifi failed, provisioning after reboot` 重启；第二次启动仅 1 次 30 s 重试，
  失败后 `wifi retry after failure failed, entering AP` → `softap started: RLCD-C879`；再次断电重启仍只重试 1 次后进 AP。
- **ntfy 真实消息**：发布 `验收测试横幅` → `app: banner: 验收测试横幅`；超长文案 → 截断为 `…`（修复后复测）；TTL 到期 → `banner cleared (expired/empty)`。
- **KEY/BOOT**：`switch project: 2/4 name=游戏 ids=[3] cached=1` → `3/4 ... cached=0` → `4/4 ... cached=6` → `1/4 ... cached=14`；
  `manual refresh` + 刷新中短按翻页后仍保留翻页结果。
- **验收发现**：
  1. 修复 `main/canvas.c` / `tools/preview_ui.py`：截断文本时原先没给末尾 `…` 预留宽度，导致长标题/长横幅末尾不显示省略号
     （修复后同时让 `cv_text()` 返回省略号后的 x 坐标，避免表头长项目名覆盖 `n/N`）。
  2. 按键测试模式中 BOOT 原始边沿抖动偏高（`held=125~972ms edges=14~60 bounce=12~58`），
     KEY 为 `edges=2~4 bounce=0~2`；正式固件按键去抖后功能正常，硬件/按键本身待确认。
  3. 缓存全量任务后 `switch_project()` 不再递增 `s_gen`，日志不会出现 `discard stale result`；
     页面表现（刷新中切项目，完成后仍停最后选中项、横幅更新）通过，但与清单“旧请求结果被丢弃”的描述不一致，需确认设计/文案。
  4. `battery_always=0` 4 格隐藏、长项目名、ntfy 长文案、空态等均已现场确认；其余未勾选项为未测/需条件项。

### 2026-12-17 Linux PC Agent 评估记录

- **环境**：本机 Linux（Go 1.27.4，`/dev/ttyACM0`）；临时使用带 `debug_serial` 的固件导入 `"link":"usb"` 配置后刷回正式固件，板子配置为原 4 项目（所有/游戏/空/合并、`info_box=1`、ntfy），评估结束后保留 USB 配置以便后续 Windows 实机测试。
- **构建/测试**：agent `go test ./...`、`go vet ./...` 全部通过；Linux `dist/rlcd-agent` 与 Windows amd64 交叉编译均通过。
- **启动**：板子日志 `cfg: source=NVS link=usb`、`app: link=usb, waiting for PC agent`、`fetch: data source: usb agent`、`usblink: usb link task ready`、`app: weather: via agent`，无 WiFi/SNTP 日志；屏显 `正在等待 PC ...`；启动 agent 后自动枚举 `/dev/ttyACM0`，`hello sent` → 板子 `agent online` / `pc agent online, request tasks now` → `sub gen=0` → `tasks all gen=0: 14 items, total=14 undone=27 (336ms)` → `refreshed: 14 tasks, view=14`、`weather updated: 阴 1°/-5°`。
- **数据一致性**：USB 模式日志统计与 WiFi 模式一致（14 tasks / undone 27 / 分项目 undone），天气 `阴 1°/-5°` 一致；现场确认列表、统计、天气、时间、电池画面与 WiFi 模式相同。
- **ntfy 长连接**：发布带 TTL=30s 的真实 ntfy 消息后，agent 0.10s 内收到 `notify: "USB 长连接横幅测试"` 并转发板子 `app: banner: USB 长连接横幅测试`；约 29.5s 后板子 `app: banner expired`，随后 `notify cleared` / `app: banner: (empty)`；现场确认横幅约 1s 内出现、30s 后消失并恢复 10 行列表。
- **强杀/重启**：`kill -9` 后 27.88s 板子 `app: pc agent offline`，现场确认底部 `PC 离线` 且旧列表保留；重启 agent 后 0.05s 自动连接（`hello sent`、板子 `agent online`），0.76s 完成 `refreshed: 14 tasks`，现场确认 `PC 离线` 消失、列表/天气恢复。
- **KEY 多项目**：USB 模式下现场循环切换 `游戏/空/合并/所有`，日志 `switch project: 2/4 ... cached=1` / `3/4 ... cached=0` / `4/4 ... cached=6` / `1/4 ... cached=14`，每次切换板子发 `sub gen=0`，agent 返回全量 14 条（当前全量缓存设计，板子本地按 `project_id` 过滤），`refreshed: 14 tasks, view=1/0/6/14`，屏显与空态正常。
- **手动指定端口**：agent 加 `-port /dev/ttyACM0` 启动正常；停用期间日志可见 `serial open /dev/ttyACM0 failed: no such file or directory` 与自动重试，重连后正常同步任务/天气。
- **手动复位**：PWR 实际操作是长按关机 + 短按重启；板子重启时 agent 经历 `serial read error: Port has been closed` → `serial disconnected` → 约 5s 后 `serial connected: /dev/ttyACM0`，板子 `time synced from agent`、`agent online`、`weather updated`、`sub gen=0`、`refreshed: 14 tasks, view=14`，屏显自动恢复列表。
- **物理拔插（1 次）**：拔掉 Type-C 后日志 `serial read error: Port has been closed` → `serial disconnected` → 连续 `serial open /dev/ttyACM0 failed: no such file or directory`；插回后 `serial connected`，板子重启并 `time synced from agent`、`pc agent online`、`weather updated`、`sub gen=0`、`refreshed: 14 tasks, view=14`，屏显恢复。**反复 10 次尚未做。**
- **观察**：若 agent 在板子尚未达到 30s 离线超时前快速重启，板子仍保持 online 状态，不会触发 `pc agent online` 的立即补刷 `sub`，旧列表继续保留，需等下次周期/按键刷新；离线超时后再恢复则会立即补刷。另 board 在 PWR 关机瞬间日志出现一次 `E BOD: Brownout detector was triggered`，属于断电过程，不作为 agent 失败。

### 2026-12-17 Windows PC Agent 验收记录

- **环境**：从 WSL 交叉编译 `agent/dist/rlcd-agent.exe`，通过 WSL→Windows PowerShell 隐藏窗口启动；板子接 Windows 宿主机 `COM5`（`USB\VID_303A&PID_1001&MI_00`）。
- **构建/测试**：`go test ./...`、`go vet ./...` 通过；Linux/Windows 构建通过。
- **自动枚举/手动端口**：无 `-port` 自动连上 `COM5`；`-port COM5` 正常；`-port COM99` 报 `Serial port not found` 并持续重试。
- **数据链路**：`serial connected: COM5` → `hello sent` → 板子 `usblink: agent online` / `pc agent online, request tasks now` → `sub gen=0` → `tasks all gen=0: 12 items, total=12 undone=27` → `refreshed: 12 tasks, view=12`；天气 `阴 6°/-2°` 经 agent 下发；`ntfy stream connected`。
- **ntfy/中文横幅**：真实消息到达并显示；TTL=30s 消息约 30s 后板子 `banner expired` → agent `notify cleared` → 板子 `banner: (empty)`；中文消息 `中文日志与横幅验收` 屏显与日志均无乱码。
- **发现并修复 1（板子被复位）**：Windows `usbser.sys` 关闭串口句柄时拉低 DTR/RTS，导致 ESP32-S3 USB Serial/JTAG 复位，原 `Stop-Process` 后板子重启到等待页而非 `PC 离线`。已在 `agent/internal/seriallink/seriallink.go` 对 Windows 打开端口时设置 `InitialStatusBits{DTR:false, RTS:false}`；临时串口工具对照验证关闭不再复位。
- **修复后断连/恢复**：停止 agent 35s，板子 uptime 连续未重启，30s 时日志 `W app: pc agent offline`，现场确认底栏 `PC 离线` + 旧列表保留；重启 agent 自动连接、`pc agent online` → `sub` → `refreshed: 12 tasks`，屏显恢复。
- **快速重启观察**：停止 agent 约 5s 后重启，板子未到 30s 超时仍保持 online，日志无 `pc agent offline` 且未触发 `sub` 补刷，旧列表保留到下次周期/按键/BOOT 刷新；与 Linux 评估一致。
- **发现并修复 2（控制台中文乱码）**：系统默认代码页 936，Go 输出 UTF-8 中文会乱码。新增 `agent/cmd/rlcd-agent/console_windows.go` 启动时设置 `SetConsoleOutputCP/SetConsoleCP(65001)`（非 Windows 空实现）；默认 cmd 窗口验证日志中文正常。
- **物理拔插**：现场完成 5 次（每次拔出约 2–3s 再插回），日志 5 次 `Port has been closed` → `serial disconnected` → `未找到 Espressif USB 串口` → 约 7–13s 自动 `serial connected: COM5`；板子电池供电未重启、uptime 连续，屏幕列表/天气正常。**距 10 次还差 5 次**。
- **睡眠 5 分钟**：用户要求稍后主动触发，未测。

## 1. 屏幕视觉（需要看屏/拍照）

- [x] 正常列表：9 行任务（有横幅时）/ 10 行任务（无横幅时），行距、虚线分隔、标记列正确
  - 2026-12-16：无横幅第 1 页 10 行、第 2 页 4 条；有横幅第 1 页 9 行、第 2 页 5 条；行距/虚线/标记正常。
- [x] 表头：项目名 + `n/N`，右侧日期/星期，最左 `待办`；长项目名不挤掉序号和日期
  - 2026-12-16：23 个 `W` 项目名截断为 `…` 后 `1/4` 与日期/星期完整；无项目配置时显示 `待办`。
- [ ] 表头电池图标：与日期不重叠，4 格/3 格/2 格/1 格/空电图形正确；低电时显示感叹号
  - 部分通过：4 格显示与日期不重叠已确认；2/1/空/低电档未用仪器逐一实测（见第 5 节，暂缓）。
- [ ] 表头电池图标 `battery_always=1`：任意电量都显示电池图标
  - 当前 4/3 格可见；1 格/空电/低电档未实测（暂缓）。
- [ ] `battery_always=0`：2–4 格隐藏，1 格/空电/低电时出现
  - 4 格隐藏已确认；1 格/空电/低电出现未实测（暂缓）。
- [x] 底栏左侧：`页码 共due/未完成 今日N 逾期N` 格式正确，数字与列表实际一致
  - 2026-12-16：`1/2 共14/27 今日2 逾期0`（与 Vikunja 当前数据核对一致），第 2 页 `2/2 ...`。
- [ ] 时钟无效（未校时/断网启动）时仅显示 `页码 共due/未完成`
  - 未测：当前网络正常启动 SNTP 成功，未构造无时间启动条件。
- [x] 底栏右侧天气：正常显示如 `多云 23°/15°`；`info_box=0` 时右侧留空
  - 2026-12-16：正常 `阴 1°/-5°`；`info_box=0` 时右侧空白。
- [ ] 底栏超宽/长天气文案：右侧截断为 `…`，左侧页码不被截掉
  - 未构造超长天气文案实测（真实天气文案未超宽；布局逻辑已同步到预览脚本）。
- [x] ntfy 横幅：`> 文案` 位于列表与底栏之间；超宽截断为 `…`；无消息时整行留空
  - 2026-12-16：真实 ntfy 消息 `> 验收测试横幅` 显示正常；超长文案修复后显示 `…`；
    TTL 到期日志 `banner cleared (expired/empty)`，无横幅时恢复 10 行且留空。
- [x] 空态：普通空列表显示 `暂无待办`；指定项目无任务显示 `该项目暂无待办`
  - 2026-12-16：临时空 filter 显示 `暂无待办`；项目“空”显示 `该项目暂无待办`。
- [x] 切换项目/刷新中的整屏提示（`正在刷新 ...` 等）不残留、不闪烁
  - 2026-12-16：长按 BOOT 出现 `正在刷新 ...`，完成后自动回列表；KEY 切换无残留/明显闪烁。
- [ ] 失败态：刷新失败保留旧列表 + 底栏错误提示；空列表失败显示 `加载失败`
  - 部分通过：空列表 + 不可达地址显示 `加载失败`、底栏 `HTTP 0 / request failed`、右侧留空；
    成功刷新后再失败保留旧列表需真实断网现场验证（未做，见第 3 节）。
- [x] USB 模式：agent 断开 30 s 后底栏右侧显示 `PC 离线`，旧列表保留；恢复后消失并恢复天气
  - 2026-12-17：`kill -9` 后 27.88s 出现 `pc agent offline`，现场确认 `PC 离线` + 旧列表保留；重启 agent 后 0.05s 连线、0.76s 刷新，现场确认消失并恢复。
- [ ] USB 模式：刷新中显示 `刷新中`，完成后恢复
  - Linux USB 评估未单独观察底栏 `刷新中`（BOOT 长按显示整屏“正在刷新 ...”，翻页/切换时状态路径与 WiFi 共用）；待现场补验。
- [x] 屏幕在正常环境光下可读（反色表头/细小图标/虚线不糊）
  - 2026-12-16 现场确认清晰可读。

## 2. 按键与交互（需要动手按）

### BOOT（GPIO0）
- [x] 短按翻页：逐页切换，最后一页后回到第 1 页
  - 2026-12-16：2 页间 `1/2 → 2/2 → 1/2` 正常。
- [x] 刷新中短按：立即翻页，刷新完成后停在翻页后的页
  - 2026-12-16：长按刷新后立即短按翻到第 2 页，刷新完成后仍停 `2/2`；日志见 `BOOT 短按` 在 `refreshed` 之前。
- [x] 长按 ≥0.8 s：出现 `正在刷新 ...`，完成后自动回列表且任务数据更新
  - 2026-12-16：日志 `key: BOOT 长按` → `app: manual refresh` → `fetch start` → `refreshed: 14 tasks`。
- [x] 连按 20 次：无丢键、无卡顿、最终页码正确
  - 2026-12-16 现场操作确认；偶数次后回到第 1 页。

### KEY（GPIO18）——需要配置 3 个项目
- [x] 短按循环切换项目，表头序号 `1/3 → 2/3 → 3/3 → 1/3` 与列表内容一一对应
  - 2026-12-16 用 4 项配置验证：`1/4 → 2/4 → 3/4 → 4/4 → 1/4`，列表 14/1/0/6 条对应；
    日志 `switch project: ... cached=1/0/6/14`。
- [x] 长按 ≥0.8 s 回第 1 项；已在第 1 项时不会重复无效拉取
  - 2026-12-16：2/4 长按回 1/4；在 1/4 长按无变化/无新增 switch 日志。
- [x] 切到无任务项目显示 `该项目暂无待办`
  - 2026-12-16：项目“空”显示正常。
- [ ] 切换过程中旧请求结果被丢弃，最终停留在最后选中的项目；横幅仍能更新
  - 行为部分通过：长按刷新后在途切到 `2/4 游戏`，等刷新完成仍停 `2/4`、日志 `refreshed: 14 tasks, view=1`，
    横幅 `banner: 切换中刷新测试2` 更新；
    但当前全量缓存设计下 `s_gen` 从未递增，未出现 `discard stale result`（旧结果实际仍被采用），与清单描述不一致。
- [ ] 切换后拉取失败（断网/错误地址）显示 `加载失败`，底栏有具体错误
  - 未做真实断网下切换；不可达地址冷启动空列表显示 `加载失败` 已通过。
- [x] 重启后回到第 1 项
  - 2026-12-16：多次配置导入/复位后表头均从 `1/4` 开始。
- [x] `projects` 为空时 KEY 切换无效果，行为与升级前一致
  - 2026-12-16：精简配置下 KEY 短按/长按屏显与日志均无 `switch project`。

### 重置与按键测试
- [x] 开机按住 KEY 3 秒出现清除配置进度；中途松开显示 `已取消` 且配置保留
  - 2026-12-16：复位时按住 KEY 约 1 s 松开，屏显 `已取消 / 继续使用现有配置`；
    随后正常启动并加载原 NVS 配置（`cfg: projects=4`，WiFi/Vikunja 正常）。
- [x] 按满 3 秒清除配置并重启进入配网 AP
  - 2026-12-16：日志 `cfgstore: config cleared, provisioning required` → 重启后
    `prov: softap started: RLCD-C879`、`prov: http server ready on 192.168.4.1`；之后已用本地配置恢复。
- [ ] 切到按键测试模式：两个键电平、长按计时、抖动次数、最近波形正常；按下/松手 UART 日志正常
  - 界面与 UART 日志功能正常（`keytest: KEY/BOOT DOWN/UP ... held=... edges=... bounce=...`），
    但 BOOT 原始边沿抖动偏高：`BOOT edges=14~60 bounce=12~58`（多次按压），
    `KEY edges=2~4 bounce=0~2`；测试界面会显示“抖动可疑”。正式固件去抖后 BOOT/KEY 功能均正常，
    需确认 BOOT 按键硬件/焊接或采样方式。

## 3. 失败与恢复路径

- [ ] 断开 WiFi：任务列表保留，底栏显示错误；重试节奏 15 s → 30 s → 600 s
  - 实际断网未测（需操作路由器/AP，按要求暂缓）；不可达 Vikunja 地址验证了
    `15s → 30s → 600s` 重试日志，成功刷新后断网保留旧列表需现场补测。
- [ ] 恢复网络：重新拿到 IP 后立即补刷一次，错误提示消失
  - 未测（同上）。
- [x] 错误 WiFi 连续失败 3 次后重启进入配网 AP；断电重启后先重试一次 STA，仍失败再进 AP
  - 2026-12-16：首次 `attempt 1/3`、`2/3`、`3/3` 各 30 s 超时后重启；
    第二次 `attempt 1/1` 失败后进 AP；断电重启再次只重试 1 次后进 AP。
- [ ] **路由器恢复后断电重启自动回到列表**（成功分支，串口/现场）
  - 未测（需路由器恢复成功分支，按要求暂缓）。
- [ ] 天气接口不可达/超时：任务列表与刷新周期不受影响，保留上一条天气
  - 未测天气失败分支；已验证 Vikunja 失败时天气仍可独立更新（`weather: 阴 1°/-5°`），
    `info_box=0` 时不请求天气（`weather: disabled`）。
- [ ] ntfy 不可达：不影响任务列表与刷新周期，保留上一条横幅；恢复后下一次刷新更新
  - 部分通过：不可达 ntfy 地址下任务/天气/`next refresh in 600s` 正常；保留上一条横幅与恢复更新未在真实断网下复测。
- [ ] 刷新后任务变少导致当前页越界：停在新的最后一页，不跳回第 1 页
  - 未测（需修改真实 Vikunja 任务数量，按要求暂缓）。
- [ ] 连续运行 ≥ 30 分钟：无 assert/重启，日志无重复异常，内部堆/PSRAM 无阶梯下降
  - 未完成满 30 分钟：仅启动后台串口采集约 4 分钟，期间无日志异常/重启；需后续补测并检查堆。

## 4. USB / PC agent 现场项

> 2026-12-17 已完成 **Linux 本机 PC agent** 评估与 **Windows 实机**主要验收；Windows 睡眠 5 分钟与补满 10 次拔插待补。

### 固件侧（Linux PC agent 已验证）
- [x] USB 模式启动：跳过 WiFi/SNTP，显示 `正在等待 PC ...`；启动 agent 后自动进入列表
  - 2026-12-17：日志 `source=NVS link=usb`、`waiting for PC agent`、`data source: usb agent`、`weather: via agent`，屏显等待页，agent 启动后自动进入 `所有 1/4` 列表。
- [x] USB 模式与 WiFi 模式对同一份 Vikunja 数据渲染一致（任务、统计、天气）
  - 2026-12-17：`tasks=14 total=14 undone=27`、天气 `阴 1°/-5°`、分项目统计与现场画面均与 WiFi 模式一致。
- [x] USB 模式下 KEY 切换多项目正常（板子发 `sub`，agent 返回对应项目任务）
  - 2026-12-17：现场切换 4 项均正确；日志 `switch project: ... cached=1/0/6/14`，每次 `sub gen=0` 后 `refreshed: 14 tasks, view=1/0/6/14`。
    （当前全量缓存设计下 agent 返回全量任务、板子按 `project_id` 本地过滤。）
- [x] 真实 ntfy 消息经 agent 长连接到达：横幅约 1 s 内更新；TTL 到期后消失
  - 2026-12-17：发布到 agent `notify` 0.10s、板子 `banner` 约 0.1s；TTL=30s 消息约 29.5s 后 `banner expired`，现场确认出现/消失正常。
- [x] agent 被强杀后 30 s 内显示 `PC 离线`；重启 agent 后自动重连并恢复数据
  - 2026-12-17：`kill -9` 后 27.88s `pc agent offline`，现场确认旧列表保留；重启 0.05s 自动连接、0.76s 刷新，恢复正常。
- [ ] 拔掉 USB 线再插回，反复 10 次：两端都能恢复（不掉进异常/卡死）
  - 2026-12-17 仅现场完成 **1 次** 物理拔插：agent 日志 `Port has been closed` → `serial disconnected` → 连续 `serial open /dev/ttyACM0 failed: no such file or directory` → 插回后自动重连，板子重启并 `time synced from agent` / `pc agent online` / `weather updated` / `sub gen=0` / `refreshed: 14 tasks`，屏显恢复。10 次未测。
- [x] 固件刷机/手动复位后重新连接 agent 正常
  - 2026-12-17：刷入 USB 正式固件后启动 agent 自动连接正常；运行中 PWR 长按关机 + 短按开机后 agent 约 5s 自动重连并恢复任务/天气/时间。
- [ ] 底栏 `刷新中` 状态显示（见第 1 节）
  - 未单独观察，待现场补验。

### Linux 本机 agent（2026-12-17 已验证）
- [x] `go test ./...`、`go vet ./...`、Linux 构建与 Windows amd64 交叉编译通过
- [x] 自动枚举 `/dev/ttyACM0`：无 `-port` 启动日志 `serial connected: /dev/ttyACM0`，完整跑通任务/天气/ntfy 长连接
- [x] 手动指定端口 `-port /dev/ttyACM0`：正常连接并恢复任务/天气
- [x] 串口不存在/拔插时自动重试并在设备重新出现后恢复
- 观察：agent 在板子 30s 离线超时内快速重启时，板子仍保持 online，不会立即补刷 `sub`；旧列表保留，等下次周期/按键刷新。离线超时后再恢复会立即补刷。

### Windows 实机
- [x] Windows 上 agent 自动枚举 USB 串口；失败时可 `-port COMx` 手动指定
  - 2026-12-17：自动连上 `COM5`；`-port COM5` 正常；`-port COM99` 报 `Serial port not found` 并重试。
- [x] 强杀/重启 agent 均能恢复（Windows 修复后：停止 35s 显示 `PC 离线` 且保留旧列表，重启自动重连并刷新；约 5s 快速重启不触发补刷）
- [ ] Windows 拔插 USB 10 次：2026-12-17 完成 5 次，均约 7–13s 自动重连、板子未重启、屏幕正常；还差 5 次
- [ ] PC 睡眠 5 分钟后唤醒：串口重枚举、agent 重连、板子恢复任务/天气/时间（本次暂缓，待主动触发）
- [x] Windows 下中文日志/横幅无乱码
  - 2026-12-17：默认 cmd 窗口验证 `weather: 阴 6°/-2°`、`notify: "中文日志与横幅验收"` 与板子横幅均正常。

## 5. 电池与电源（需要实物/仪器）

- [ ] 万用表测 18650 两端电压，与串口 `batt:` 日志的 `bat=... mV` 对比，误差可接受（记录实测值）
  - 未接万用表实测（按要求暂缓）；现有日志 `batt: raw=1611 pin=1369mV bat=4107 mV`（另有 4095/4098/4101 mV 波动）。
- [ ] 分别在 4.2 V / 3.9 V / 3.75 V / 3.6 V / 3.4 V 附近核对表头格数与低电警告
  - 未测多档电压；主机侧 `batt_logic_test` 通过，日志已观察到 4098 mV→level 3、4101 mV→level 4 边界。
- [ ] 根据实测调整 `main/batt_logic.c` 分档阈值（如偏差大），重新跑 `tools/build.sh test`
  - 未做（无万用表对比数据）。
- [ ] USB 供电与电池供电下图标显示正常（插 USB 时不会误报低电）
  - 未分别切换供电实测（暂缓）。
- [ ] 实际电池使用中 30 s 采样不造成明显闪烁/卡顿；电量变化只在等级变化时重绘
  - 未专项观测；日志仅在等级/警告变化时打印，符合“等级变化才重绘”的实现逻辑。
- [ ] 低电警告出现后，继续放电至设备关机前行为可接受
  - 未测（暂缓）。
- [ ] 静态电流实测（打壳阶段用 USB 电流表），据此更新续航估算
  - 未测（打壳阶段暂缓）。

## 6. 外壳与结构（打壳阶段）

> 未进入打壳阶段，按要求暂缓。

- [ ] 外壳不压屏幕正面，能托住 PCB/背面；Type-C 与电池座可正常插拔
- [ ] 按键开孔位置/手感正常（BOOT、KEY、PWR）
- [ ] 装入外壳后屏幕内容完整可见，无遮挡/裁切
- [ ] 电池装入/取出空间足够，不压屏幕；RTC 备份电池座规格确认

## 7. 已完成的纯远程验证（无需现场重复，除非改代码）

- [x] `./tools/build.sh test`：ini / settings / usb_proto / batt_logic / vikunja_parse / ntfy / config_json / weather 全部通过
  - 2026-12-16 修复截断省略号后再次全量通过。
- [x] `./tools/build.sh build`：无 warning
- [x] agent：`go test ./...`、`go vet ./...`、Windows amd64 交叉编译（2026-12-17 修复后复跑通过）
- [x] `docs/ui-preview.png` 重新生成，布局与 `main/ui.c` 对应
  - 本次修复后重新渲染与现有文件一致。
- [x] 串口级已验证（见 `PROGRESS.md` 0.3/0.6/0.9/0.10/0.11/0.12）：开机链路、NVS 配置、WiFi/SNTP、
  Vikunja/计数/天气/ntfy 请求、重试时序、USB 心跳/离线/恢复日志、通知帧过期
