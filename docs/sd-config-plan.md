# SD 卡读配置 · 实施方案

> 状态：**已归档（2026-12-14）**。配置改为 **NVS + SoftAP 配网**（见路线图 M1a），
> `sdcard.c` / `ini.c` / `settings.c` 保留但不再编译；本文仅作历史参考。
> 当前固件仍是编译期配置：`Kconfig` + `main/secrets.h`。
> 目标：把**配置与代码分离**——改 WiFi / token / 项目列表 / 刷新间隔不用重新编译，
> 拔卡插电脑改文本即可。`SETTINGS.INI` 的完整示例见 [`SETTINGS.INI.example`](SETTINGS.INI.example)。
> 明确不做：热重载（改完重新上电生效）、写卡（全程只读）。

## 1. 已确认的前提

| 项 | 决定 |
| --- | --- |
| 目的 | 配置与代码分离（不是为主存储、不做图片/字体/缓存） |
| 卡格式 | 不敏感，可按需格式化为 **FAT32** |
| 改配置后 | **重新上电生效**，不做热插拔/热重载 |
| 文件名 | **`SETTINGS.INI`**（8 字符 + 3 字符扩展名，符合 8.3） |
| 长文件名 | 因此**不开** `CONFIG_FATFS_LFN_*`，省约 20KB flash |
| `link` 字段 | `wifi`（板子直连）/ `usb`（PC agent 供数）。本期只解析落库，`usb` 的实际行为在 T1.5 实现 |
| `hide_done` 字段 | **已删除**：需求确定为"只看未完成"，不再提供开关 |

## 2. 硬件事实（已核对官方示例与原理图）

| 项 | 值 |
| --- | --- |
| 接口 | **SDMMC 1-bit**（`slot_config.width = 1`） |
| 引脚 | **CLK=GPIO38, CMD=GPIO21, D0=GPIO39** |
| 与现有外设冲突 | **无**：LCD 用 5/11/12/40/41，I2C 13/14，KEY=18，BOOT=0，BAT_ADC=4 |
| 插卡检测（CD） | **没有** → 不做热插拔，只开机挂载一次 |
| JTAG 复用 | GPIO39 与 JTAG 共用；板上 LCD 已占 40/41，外部 JTAG 本就不可用，无新增损失 |

## 3. 配置文件格式

**INI**（不是 JSON）。理由：这份文件由人手工编辑，JSON 少一个逗号会整份失效，而 INI 可以**逐字段回退**。

```ini
# /SETTINGS.INI  —— 放在 SD 卡根目录
# 支持 # 和 ; 注释，key = value，key 大小写不敏感
# 编码 UTF-8（带 BOM 也能读），换行 CRLF / LF 都行

link        = wifi              ; wifi | usb（usb 见 PLAN_Roadmap.md 的 T1.5）
wifi_ssid   = your-ssid
wifi_pass   = your-password
vk_url      = https://vikunja.example.com
vk_token    = tk_xxxxxxxx
vk_filter   = due_date > 1970-01-02
refresh_s   = 600               ; 30 ~ 3600，默认 600

# 项目白名单，按顺序循环；第一项是默认（KEY 长按回到这里）
# 格式 <项目ID>:<显示名>，逗号分隔，显示名建议 ≤ 6 个汉字
projects    = 42:工作, 87:生活, 103:学习

# ntfy 横幅（M1c）
ntfy_url    = https://ntfy.example.com
ntfy_topic  = my-topic
ntfy_token  = tk_xxxxxxxx

# 信息框（M2，暂时只解析不生效）
info_box    = 0                 ; 0 关闭 / 1 表头轮换 / 2 独立页
weather_lat = 39.90
weather_lon = 116.40
```

### 解析规则

- 逐行扫描，最大 256 字符/行；文件总长上限 **4KB**；
- 去掉 UTF-8 BOM、行尾 `\r`；`#` / `;` 位于行首或**前面是空白**时当注释
  （这样 `wifi_pass = a;b` 里的分号不会被当成注释吃掉）；
- `key` 与 `value` 两端空白裁掉；空行跳过；
- **未知 key 打 WARN**（拼错 `wifi_pwd` 时不至于静默失效）；
- 每行独立成败：某一行非法只丢该字段，其余照用。

### 字段与校验

| key | 类型 | 上限/范围 | 越界处理 |
| --- | --- | --- | --- |
| `link` | 枚举 | `wifi` / `usb` | 非法 → `wifi`，WARN |
| `wifi_ssid` | string | 33 字节 | 截断 + WARN |
| `wifi_pass` | string | 65 字节 | 截断 + WARN |
| `vk_url` | string | 128 字节 | 截断 + WARN |
| `vk_token` | string | 96 字节 | 截断 + WARN |
| `vk_filter` | string | 128 字节 | 截断 + WARN |
| `refresh_s` | int | 30–3600 | 越界 → 默认 600，WARN |
| `projects` | 列表 | ≤ 8 项，每项 `ID:名称` | 非法项跳过 + WARN；全空 → 不做项目过滤 |
| `ntfy_url` | string | 128 字节 | 截断 + WARN |
| `ntfy_topic` | string | 64 字节 | 截断 + WARN；为空 → 不显示横幅 |
| `ntfy_token` | string | 96 字节 | 截断 + WARN |
| `info_box` | int | 0 / 1 / 2 | 其他 → 0，WARN |
| `weather_lat` | float | -90 ~ 90 | 越界 → 不启用天气 |
| `weather_lon` | float | -180 ~ 180 | 同上 |

`projects` 的解析细节：

- 按 `,` 切分，每项再按**第一个** `:` 切成 `id` 和 `name`；
- `id` 必须是正整数，`name` 去掉首尾空白后不能为空，否则跳过该项；
- 名称里不要出现 `,` 和 `:`（没有转义机制，保持简单）。


## 4. 优先级与回退

```
SD 卡 /SETTINGS.INI   >   编译期默认（Kconfig + main/secrets.h）
```

ntfy 的三个字段同样遵守这条：`APP_NTFY_URL` / `APP_NTFY_TOPIC` 在 Kconfig，
`APP_NTFY_TOKEN` 在 `secrets.h`（可选），没有 SD 卡时作为兜底。

- 无卡 / 挂载失败 / 文件不存在 / 字段非法 → **逐字段**回退，不整体放弃；
- `projects` 全为空或全部非法 → **不做项目过滤**（等价于"所有项目"），不会导致开机失败；
- 底栏短暂显示配置来源：`CFG:SD` / `CFG:CFG`（编译期），避免"改了没生效又不知道为什么"；
- 启动日志打印生效配置摘要，**所有 token 必须脱敏**（`tk_1f3a****`）；
- 启动日志明确区分失败原因：`SD not inserted` / `mount failed (need FAT32?)` / `SETTINGS.INI not found` / `N field(s) invalid`。

## 5. 启动流程

```
NVS init
  → rlcd / canvas init
  → sdcard_mount()          # 1-bit, 38/21/39, 挂载到 /sdcard
  → sd_read_file("/sdcard/SETTINGS.INI", buf, 4096)
  → app_config_parse()      # 逐字段校验，落到 g_cfg
  → sdcard_unmount()        # 读完立刻卸载，不持有 FATFS
  → WiFi 连接（用 g_cfg）
  → SNTP → 首刷 → 主循环
```

读完即 `esp_vfs_fat_sdcard_unmount()`：不占 FATFS 工作区，且全程只读，**不可能因掉电写坏卡**。

## 6. 代码改动清单

| 文件 | 改动 | 规模 |
| --- | --- | --- |
| `main/sdcard.c/h` | **新增**：1-bit SDMMC 挂载、读文本文件、卸载 | ~80 行 |
| `main/app_config.c/h` | `app_config_t`、默认值、来源枚举、加载顺序 | ~100 行 |
| `main/ini.c/h` | **新增**：纯 INI 解析（无动态内存；已主机测试） | ~120 行 |
| `main/settings.c/h` | **新增**：字段映射与校验、`projects` 列表解析（已主机测试） | ~230 行 |
| `main/main.c` | 启动流程插入配置加载；`refresh()` / `build_filter()` 改用 `g_cfg` | 改 ~40 行 |
| `main/ui.c/h` | 删除 `#ifdef CONFIG_APP_HIDE_DONE`（已完成）；底栏显示配置来源 | 改 ~20 行 |
| `main/key.c/h`（M0.5 新增） | 无改动，仅确认按键行为不受配置影响 | 0 |
| `main/CMakeLists.txt` | 加 `fatfs`、`sdmmc` 依赖与新源文件 | 2 行 |
| `main/secrets.h.example` | 注明"这里只是没插卡时的兜底" | 数行 |
| `vikunja.c` | **不用改**（本来就是参数化传 filter/token） | 0 |
| `docs/SETTINGS.INI.example` | 已就位，随实现同步 | — |
| `README.md` | 使用说明 | 半页 |

结构性改动：`ui_state_t` 增加 `const app_config_t *cfg`；`build_filter()` 里的
`&& done = false` 变成无条件拼接，并追加当前项目的 `project_id = N`；
`ui_page_count()` 去掉 `hide_done` 分支。

## 7. 已知坑（实现时要一并处理）

1. **不支持 exFAT**：IDF 5.5.5 中 `components/fatfs/src/ffconf.h` 写死 `#define FF_FS_EXFAT 0`，Kconfig 无开关。
   → 挂载失败时必须能提示"请格式化为 FAT32"，而不是只吐 `ESP_FAIL`。
2. **长文件名默认关闭**：`CONFIG_FATFS_LFN_NONE=y`，`config.json`（扩展名 4 字符）会被截断成 `CONFIG.JSO`。
   → 这正是选 `SETTINGS.INI` 的原因，别随手改成 `.json`。
3. **Windows 记事本的 BOM/CRLF** → 解析前剥 BOM、去 `\r`。
4. **未知键静默失效** → 必须 WARN。
5. **明文 token 落在可拆卸卡上** → 丢卡即泄密；文档写明，加密需 flash encryption，超出本期范围。
6. **卡本身耗电**：即使 unmount，卡仍带电；18650 板的续航影响需实测。
7. **只读**：不做写卡，避免掉电损坏 FAT。
8. **`projects` 没有转义机制**：名称里不能出现 `,` 和 `:`；名字超过 6 个汉字会挤掉表头的日期显示，解析时应截断并 WARN。

## 8. 测试矩阵（验收标准）

| # | 场景 | 期望 |
| --- | --- | --- |
| 1 | 无卡 | 回退编译期配置，日志 `SD not inserted`，底栏 `CFG:CFG` |
| 2 | 卡为 exFAT | 挂载失败，日志提示需要 FAT32，仍能正常启动 |
| 3 | FAT32 但无 `SETTINGS.INI` | 回退，日志 `SETTINGS.INI not found` |
| 4 | 正常配置 | 生效，日志脱敏打印，底栏 `CFG:SD` |
| 5 | 某行语法错误 / 未知键 | 仅该字段回退 + WARN，其余生效 |
| 6 | 字段超长 / `refresh_s` 越界 | 截断或回退 + WARN，不崩溃 |
| 7 | `projects` 写 3 项 | 表头显示第 1 项，序号 `1/3` |
| 8 | `projects` 含非法项（`abc:工作`、空名） | 跳过该项 + WARN，其余正常 |
| 9 | `projects` 为空 / 整行删除 | 不做项目过滤，拉全部项目 |
| 10 | `ntfy_topic` 为空 | 不显示横幅，其余功能不受影响 |
| 11 | `link = usb` | 本期仅日志体现（实际行为在 T1.5） |
| 12 | 配好后重启 | 稳定复现，无内存泄漏、无挂载残留 |

## 9. 工时估算

| 步骤 | 估算 |
| --- | --- |
| 挂载 + 读文件 + 卸载 | 2–3 h |
| INI 解析 + 校验 + 逐字段回退（含 `projects` 列表） | 4–5 h |
| 调用点改造（main / ui） | 2–3 h |
| 错误提示 + `CFG:` 来源显示 | 1–2 h |
| 编译、烧录、跑完上表 12 项测试并记录 | 2–3 h |
| **合计** | **≈ 1.5 天** |

## 10. 不在本期范围

- 热重载 / 运行中换卡
- 把通知历史、图片、字体放到 SD
- 写卡（配置回写、日志落盘）
- 用 SD 存 token 的加密方案
- `link = usb` 的实际行为（缓冲到 T1.5，见 [`PLAN_Roadmap.md`](PLAN_Roadmap.md)）
- `info_box` / `weather_*` 的实际效果（缓冲到 M2）
