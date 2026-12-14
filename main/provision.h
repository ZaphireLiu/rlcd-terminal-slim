#pragma once

#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 进入配网模式：启动 SoftAP + HTTP 配置页，保存成功后自动重启。
 * 本函数不会返回（除非启动失败，失败时也会重启）。
 */
void provision_run(const app_config_t *cfg);

#ifdef __cplusplus
}
#endif
