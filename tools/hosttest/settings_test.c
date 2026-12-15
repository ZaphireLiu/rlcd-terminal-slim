/*
 * SETTINGS.INI 字段映射的主机测试。运行：tools/hosttest/run.sh
 */
#include <stdio.h>
#include <string.h>

#include "settings.h"

static int g_fail;

static void expect(int cond, const char *what, const char *detail)
{
    if (!cond) {
        printf("FAIL: %s%s%s\n", what, detail ? " — " : "", detail ? detail : "");
        g_fail++;
    }
}

static void base_config(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->refresh_s = 600;
    cfg->link      = CFG_LINK_WIFI;
}

/* 粗略校验 UTF-8：不能以半个字符结尾 */
static int utf8_valid(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int n;
        if (*p < 0x80)        n = 1;
        else if ((*p >> 5) == 6) n = 2;
        else if ((*p >> 4) == 14) n = 3;
        else if ((*p >> 3) == 30) n = 4;
        else return 0;
        for (int i = 1; i < n; i++) {
            if (!p[i] || (p[i] & 0xC0) != 0x80) {
                return 0;
            }
        }
        p += n;
    }
    return 1;
}

static void test_link(void)
{
    app_config_t cfg;

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "link", "usb") == SETTINGS_OK, "link=usb", NULL);
    expect(cfg.link == CFG_LINK_USB, "link 变成 USB", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "link", "wifi") == SETTINGS_OK, "link=wifi", NULL);
    expect(cfg.link == CFG_LINK_WIFI, "link 是 WIFI", NULL);

    base_config(&cfg);
    cfg.link = CFG_LINK_USB;
    expect(settings_apply_kv(&cfg, "link", "bogus") == SETTINGS_INVALID, "link 非法", NULL);
    expect(cfg.link == CFG_LINK_WIFI, "非法 link 回退 wifi", NULL);
}

static void test_strings(void)
{
    app_config_t cfg;
    char big[300];

    base_config(&cfg);
    memset(big, 'a', sizeof(big));
    big[sizeof(big) - 1] = '\0';
    expect(settings_apply_kv(&cfg, "wifi_ssid", big) == SETTINGS_OK, "ssid 超长", NULL);
    expect(strlen(cfg.wifi_ssid) == sizeof(cfg.wifi_ssid) - 1, "ssid 截断到 32", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "vk_filter", big) == SETTINGS_OK, "filter 超长", NULL);
    expect(strlen(cfg.vk_filter) == sizeof(cfg.vk_filter) - 1, "filter 截断到 127", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "vk_filter", "") == SETTINGS_OK, "filter 空值", NULL);
    expect(cfg.vk_filter[0] == '\0', "filter 空值生效", NULL);
}

static void test_refresh(void)
{
    app_config_t cfg;

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "refresh_s", "300") == SETTINGS_OK, "refresh=300", NULL);
    expect(cfg.refresh_s == 300, "refresh 300 生效", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "refresh_s", "29") == SETTINGS_INVALID, "refresh=29", NULL);
    expect(cfg.refresh_s == 600, "越界回退 600", NULL);

    base_config(&cfg);
    cfg.refresh_s = 120;
    expect(settings_apply_kv(&cfg, "refresh_s", "3601") == SETTINGS_INVALID, "refresh=3601", NULL);
    expect(cfg.refresh_s == 600, "越界回退 600（不是保留旧值）", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "refresh_s", "abc") == SETTINGS_INVALID, "refresh=abc", NULL);
    expect(cfg.refresh_s == 600, "非数字回退 600", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "refresh_s", "3600") == SETTINGS_OK, "refresh=3600", NULL);
}

static void test_projects(void)
{
    app_config_t cfg;

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "projects", "42:工作, 87:生活") == SETTINGS_OK,
           "projects 正常", NULL);
    expect(cfg.project_count == 2, "projects 2 项", NULL);
    expect(cfg.projects[0].id_count == 1 && cfg.projects[0].ids[0] == 42 &&
               strcmp(cfg.projects[0].name, "工作") == 0,
           "projects 第 1 项", NULL);
    expect(cfg.projects[1].id_count == 1 && cfg.projects[1].ids[0] == 87 &&
               strcmp(cfg.projects[1].name, "生活") == 0,
           "projects 第 2 项", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "projects", "3+10+11:游戏") == SETTINGS_OK,
           "projects 多 ID", NULL);
    expect(cfg.project_count == 1 && cfg.projects[0].id_count == 3 &&
               cfg.projects[0].ids[0] == 3 && cfg.projects[0].ids[1] == 10 &&
               cfg.projects[0].ids[2] == 11,
           "多 ID 列表", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "projects", "0:所有, 42:工作") == SETTINGS_OK,
           "projects 含所有项目页", NULL);
    expect(cfg.project_count == 2 && cfg.projects[0].id_count == 0 &&
               strcmp(cfg.projects[0].name, "所有") == 0,
           "id=0 表示所有项目", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "projects", "abc:工作, 87:, :学习, 5:生活") ==
               SETTINGS_INVALID,
           "projects 含非法项", NULL);
    expect(cfg.project_count == 1, "非法项跳过，只留 1 项", NULL);
    expect(cfg.projects[0].id_count == 1 && cfg.projects[0].ids[0] == 5,
           "留下的是合法项 id=5", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "projects", "") == SETTINGS_OK, "projects 空", NULL);
    expect(cfg.project_count == 0, "空 projects 不做过滤", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "projects",
                             "1:a,2:b,3:c,4:d,5:e,6:f,7:g,8:h,9:i") == SETTINGS_INVALID,
           "projects 超过 8 项", NULL);
    expect(cfg.project_count == 8, "只保留前 8 项", NULL);

    /* 名称过长：按 UTF-8 边界截断，不能出现半个汉字 */
    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "projects",
                             "1:一二三四五六七八九十一二三四五六七八九十") == SETTINGS_OK,
           "projects 名称超长", NULL);
    expect(strlen(cfg.projects[0].name) <= sizeof(cfg.projects[0].name) - 1,
           "名称长度受限", NULL);
    expect(utf8_valid(cfg.projects[0].name), "名称没有半个汉字", cfg.projects[0].name);
}

static void test_ntfy_and_m2(void)
{
    app_config_t cfg;

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "ntfy_topic", "my-topic") == SETTINGS_OK, "ntfy_topic", NULL);
    expect(strcmp(cfg.ntfy_topic, "my-topic") == 0, "ntfy_topic 生效", NULL);
    expect(settings_apply_kv(&cfg, "ntfy_url", "https://ntfy.example.com") == SETTINGS_OK,
           "ntfy_url", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "info_box", "2") == SETTINGS_OK, "info_box=2", NULL);
    expect(cfg.info_box == 2, "info_box 生效", NULL);
    expect(settings_apply_kv(&cfg, "info_box", "5") == SETTINGS_INVALID, "info_box=5", NULL);
    expect(cfg.info_box == 0, "越界回退 0", NULL);

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "weather_lat", "39.90") == SETTINGS_OK, "lat", NULL);
    expect(cfg.weather_lat > 39.8f && cfg.weather_lat < 40.0f, "lat 生效", NULL);
    expect(settings_apply_kv(&cfg, "weather_lat", "91") == SETTINGS_INVALID, "lat=91", NULL);
    expect(cfg.weather_lat == 0, "越界 lat 清零", NULL);
}

static void test_unknown_and_text(void)
{
    app_config_t cfg;
    settings_stats_t st;

    base_config(&cfg);
    expect(settings_apply_kv(&cfg, "wifi_pwd", "x") == SETTINGS_UNKNOWN, "未知 key", NULL);

    base_config(&cfg);
    const char *text =
        "# 注释\n"
        "LINK = usb\n"
        "refresh_s = 120\n"
        "refresh_s = 240\n"
        "wifi_pwd = typo\n"
        "projects = 42:工作\n";
    settings_apply_text(&cfg, text, strlen(text), &st);
    expect(st.applied == 4, "整份解析 applied=4", NULL);
    expect(st.unknown == 1, "整份解析 unknown=1", NULL);
    expect(cfg.link == CFG_LINK_USB, "大写 LINK 生效", NULL);
    expect(cfg.refresh_s == 240, "重复键后者生效", NULL);
    expect(cfg.project_count == 1, "projects 生效", NULL);
}

int main(void)
{
    test_link();
    test_strings();
    test_refresh();
    test_projects();
    test_ntfy_and_m2();
    test_unknown_and_text();

    if (g_fail) {
        printf("settings_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("settings_test: 全部通过\n");
    return 0;
}
