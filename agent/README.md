# rlcd-agent

板子 USB 模式（`"link": "usb"`）的 PC 端代理。负责：

- 读取配网 JSON（忽略 WiFi 字段）中的 Vikunja / ntfy / 天气配置
- 响应板子的 `sub` 请求，拉取全项目任务、带 `project_id` 回传，并附带全量未完成任务的
  project_id 列表供板子本地统计各页面未完成数
- 维持 ntfy 长连接，按固件同一套元数据/TTL/优先级规则更新横幅
- 每 30 分钟拉取 Open-Meteo 天气
- 每 10 秒发送心跳，转发板子原始日志到 stdout（前缀 `[LOG]`）

## 构建

```bash
# Linux
go build -o dist/rlcd-agent ./cmd/rlcd-agent

# Windows（在 Linux 上交叉编译）
GOOS=windows GOARCH=amd64 go build -o dist/rlcd-agent.exe ./cmd/rlcd-agent
```

## 运行

```bash
./dist/rlcd-agent -config ../render/provision.json
./dist/rlcd-agent -config ../render/provision.json -port COM3
```

- 不指定 `-port` 时自动枚举 Espressif USB 串口（VID `303A`）
- Windows 下启动时自动将控制台代码页切到 UTF-8；串口以 `DTR=false / RTS=false` 打开，避免关闭端口时触发板子复位
- `config.example.json` 是脱敏格式示例；真实配置不要提交进仓库
- agent 占用串口时不能同时使用 `idf.py monitor/flash`，烧录前先停止 agent

## 测试

```bash
go test ./...
```
