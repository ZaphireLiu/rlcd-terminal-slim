#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 调试入口（默认关闭，由 CONFIG_APP_DEBUG_SERIAL 打开）：
 * 上电后 5 秒内可以从 USB 串口发一条命令：
 *   reset       清除配置并进入配网
 *   ap          强制进入配网
 *   sta         清除配网标志并正常启动
 *   json {...}  直接导入一份配置（校验通过后保存并重启）
 */
void debug_serial_boot(void);

#ifdef __cplusplus
}
#endif
