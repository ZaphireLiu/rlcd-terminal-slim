/*
 * 配网 JSON 解析/校验的主机测试。
 * 运行：tools/hosttest/run.sh
 */
#include <stdio.h>
#include <string.h>

#include "config_json.h"

static int g_fail;

static void expect(int cond, const char *what, const char *detail)
{
    if (!cond) {
        printf("FAIL: %s%s%s\n", what, detail ? " — " : "", detail ? detail : "");
        g_fail++;
    }
}

static const char *BASE =
    "{\"version\":1,"
    "\"wifi_ssid\":\"ssid\",\"wifi_pass\":\"pass\","
    "\"vk_url\":\"https://vikunja.example.com\",\"vk_token\":\"tk_abc\","
    "\"vk_filter\":\"due_date > 1970-01-02\",\"refresh_s\":600,"
    "\"projects\":[{\"id\":42,\"name\":\"工作\"},{\"id\":7,\"name\":\"life\"}],"
    "\"ntfy_url\":\"https://ntfy.example.com\",\"ntfy_topic\":\"topic\","
    "\"ntfy_token\":\"tk_ntfy\",\"link\":\"wifi\"}";

static void parse_ok(const char *json)
{
    app_config_t cfg;
    memset(&cfg, 0xAA, sizeof(cfg));
    config_json_result_t res = { 0 };
    const int rc = config_json_parse(json, &cfg, &res);
    expect(rc == 0, "应解析成功", res.msg);
}

static void parse_fail(const char *json, const char *what)
{
    app_config_t cfg;
    memset(&cfg, 0xAA, sizeof(cfg));
    config_json_result_t res = { 0 };
    const int rc = config_json_parse(json, &cfg, &res);
    expect(rc != 0, what, json);
    expect(res.msg[0] != '\0', "失败时应有错误信息", what);
}

static void test_valid(void)
{
    app_config_t cfg;
    config_json_result_t res = { 0 };
    expect(config_json_parse(BASE, &cfg, &res) == 0, "完整配置解析", res.msg);
    expect(strcmp(cfg.wifi_ssid, "ssid") == 0, "ssid", NULL);
    expect(cfg.refresh_s == 600, "refresh_s", NULL);
    expect(cfg.project_count == 2, "projects 数量", NULL);
    expect(cfg.projects[0].id_count == 1 && cfg.projects[0].ids[0] == 42 &&
               strcmp(cfg.projects[0].name, "工作") == 0,
           "projects 内容", NULL);
    expect(strcmp(cfg.ntfy_topic, "topic") == 0, "ntfy_topic", NULL);
    expect(cfg.src == CFG_SRC_NVS, "来源标记", NULL);
}

static void test_optional(void)
{
    const char *minimal =
        "{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
        "\"vk_url\":\"u\",\"vk_token\":\"t\"}";
    app_config_t cfg;
    config_json_result_t res = { 0 };
    expect(config_json_parse(minimal, &cfg, &res) == 0, "最小配置", res.msg);
    expect(cfg.refresh_s == 600, "refresh 默认 600", NULL);
    expect(strcmp(cfg.vk_filter, "due_date > 1970-01-02") == 0, "filter 默认值", NULL);
    expect(cfg.project_count == 0, "projects 默认空", NULL);
    expect(cfg.ntfy_topic[0] == '\0', "ntfy 默认空", NULL);
    expect(cfg.info_box == 0, "info_box 默认关闭", NULL);
    expect(cfg.battery_always == 1, "battery_always 默认开启", NULL);
    expect(!cfg.weather_coords_set, "坐标默认未配置", NULL);
}

static void test_weather_config(void)
{
    char buf[1024];
    const char *fmt =
        "{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
        "\"vk_url\":\"u\",\"vk_token\":\"t\"%s}";
    app_config_t cfg;
    config_json_result_t res = { 0 };

    snprintf(buf, sizeof(buf), fmt,
             ",\"info_box\":1,\"weather_lat\":0,\"weather_lon\":0");
    expect(config_json_parse(buf, &cfg, &res) == 0, "info_box=1 + (0,0)", res.msg);
    expect(cfg.info_box == 1, "info_box=1", NULL);
    expect(cfg.weather_coords_set, "显式 (0,0) 也算已配置", NULL);
    expect(cfg.weather_lat == 0.0f && cfg.weather_lon == 0.0f, "坐标 0,0 保留", NULL);

    snprintf(buf, sizeof(buf), fmt, ",\"info_box\":1");
    parse_fail(buf, "info_box=1 缺坐标");
    snprintf(buf, sizeof(buf), fmt, ",\"info_box\":1,\"weather_lat\":39.9");
    parse_fail(buf, "只给 lat");
    snprintf(buf, sizeof(buf), fmt,
             ",\"weather_lat\":39.9,\"weather_lon\":116.4");
    expect(config_json_parse(buf, &cfg, &res) == 0, "info_box 关闭但提供坐标", res.msg);
    expect(!app_config_weather_enabled(&cfg), "info_box=0 不启用天气", NULL);
}

static void test_required_and_unknown(void)
{
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"vk_url\":\"u\",\"vk_token\":\"t\"}",
               "缺少 wifi_pass");
    parse_fail("{\"version\":2,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\"}", "version 必须为 1");
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\",\"wifi_pwd\":\"x\"}",
               "未知字段应报错");
    parse_fail("{\"version\":1,\"wifi_ssid\":\"\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\"}", "必填不能为空");
}

static void test_ranges(void)
{
    char buf[1024];
    app_config_t cfg;
    config_json_result_t res = { 0 };
    const char *fmt =
        "{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
        "\"vk_url\":\"u\",\"vk_token\":\"t\"%s}";

    snprintf(buf, sizeof(buf), fmt, ",\"refresh_s\":29");
    parse_fail(buf, "refresh 下限");
    snprintf(buf, sizeof(buf), fmt, ",\"refresh_s\":3601");
    parse_fail(buf, "refresh 上限");
    snprintf(buf, sizeof(buf), fmt, ",\"refresh_s\":\"600\"");
    parse_fail(buf, "refresh 类型");
    snprintf(buf, sizeof(buf), fmt, ",\"info_box\":2");
    parse_fail(buf, "info_box 旧模式 2 已废弃");
    snprintf(buf, sizeof(buf), fmt, ",\"info_box\":3");
    parse_fail(buf, "info_box 越界");
    snprintf(buf, sizeof(buf), fmt, ",\"battery_always\":0");
    expect(config_json_parse(buf, &cfg, &res) == 0, "battery_always=0", res.msg);
    expect(cfg.battery_always == 0, "battery_always=0 生效", NULL);
    snprintf(buf, sizeof(buf), fmt, ",\"battery_always\":2");
    parse_fail(buf, "battery_always 越界");
    snprintf(buf, sizeof(buf), fmt, ",\"weather_lat\":91");
    parse_fail(buf, "weather_lat 越界");
    snprintf(buf, sizeof(buf), fmt, ",\"link\":\"bluetooth\"");
    parse_fail(buf, "link 非法");
    snprintf(buf, sizeof(buf), fmt, ",\"link\":\"usb\"");
    parse_ok(buf);
}

static void test_projects(void)
{
    const char *too_many =
        "{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
        "\"vk_url\":\"u\",\"vk_token\":\"t\",\"projects\":["
        "{\"id\":1,\"name\":\"a\"},{\"id\":2,\"name\":\"b\"},"
        "{\"id\":3,\"name\":\"c\"},{\"id\":4,\"name\":\"d\"},"
        "{\"id\":5,\"name\":\"e\"},{\"id\":6,\"name\":\"f\"},"
        "{\"id\":7,\"name\":\"g\"},{\"id\":8,\"name\":\"h\"},"
        "{\"id\":9,\"name\":\"i\"}]}";
    parse_fail(too_many, "projects 超过 8 项");

    {
        app_config_t cfg;
        config_json_result_t res = { 0 };
        const char *all =
            "{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
            "\"vk_url\":\"u\",\"vk_token\":\"t\","
            "\"projects\":[{\"id\":0,\"name\":\"所有\"}]}";
        expect(config_json_parse(all, &cfg, &res) == 0, "id=0 表示所有项目", res.msg);
        expect(cfg.project_count == 1 && cfg.projects[0].id_count == 0 &&
                   strcmp(cfg.projects[0].name, "所有") == 0,
               "id=0 解析结果", NULL);
    }
    {
        app_config_t cfg;
        config_json_result_t res = { 0 };
        const char *multi =
            "{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
            "\"vk_url\":\"u\",\"vk_token\":\"t\","
            "\"projects\":[{\"id\":[3,10,11],\"name\":\"游戏\"}]}";
        expect(config_json_parse(multi, &cfg, &res) == 0, "id 数组", res.msg);
        expect(cfg.project_count == 1 && cfg.projects[0].id_count == 3 &&
                   cfg.projects[0].ids[0] == 3 &&
                   cfg.projects[0].ids[1] == 10 &&
                   cfg.projects[0].ids[2] == 11,
               "id 数组解析结果", NULL);
    }
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\","
               "\"projects\":[{\"id\":[],\"name\":\"x\"}]}", "空数组");
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\","
               "\"projects\":[{\"id\":[0,3],\"name\":\"x\"}]}", "数组含 0");
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\","
               "\"projects\":[{\"id\":[3,3],\"name\":\"x\"}]}", "数组重复 ID");
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\","
               "\"projects\":[{\"id\":[1,2,3,4,5,6,7,8,9],\"name\":\"x\"}]}",
               "数组超 8 个");
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\","
               "\"projects\":[{\"id\":-1,\"name\":\"x\"}]}", "id 为负");
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\","
               "\"projects\":[{\"id\":1,\"name\":\"\"}]}", "name 不能为空");
    parse_fail("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
               "\"vk_url\":\"u\",\"vk_token\":\"t\","
               "\"projects\":[{\"id\":1,\"name\":"
               "\"一二三四五六七八九十一二三四五六七八九十\"}]}", "name 超长");

    parse_ok("{\"version\":1,\"wifi_ssid\":\"a\",\"wifi_pass\":\"b\","
             "\"vk_url\":\"u\",\"vk_token\":\"t\","
             "\"projects\":[{\"id\":1,\"name\":\"一二三四五六七\"}]}");
}

static void test_lengths(void)
{
    char buf[2048];
    char ssid[40];
    memset(ssid, 'a', sizeof(ssid));
    ssid[sizeof(ssid) - 1] = '\0';
    snprintf(buf, sizeof(buf),
             "{\"version\":1,\"wifi_ssid\":\"%s\",\"wifi_pass\":\"b\","
             "\"vk_url\":\"u\",\"vk_token\":\"t\"}", ssid);
    parse_fail(buf, "wifi_ssid 超长");
}

static void test_bad_json(void)
{
    parse_fail("not json", "非法 JSON");
    parse_fail("[]", "顶层不是对象");
    parse_fail("null", "null");
}

int main(void)
{
    test_valid();
    test_optional();
    test_weather_config();
    test_required_and_unknown();
    test_ranges();
    test_projects();
    test_lengths();
    test_bad_json();

    if (g_fail) {
        printf("config_json_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("config_json_test: 全部通过\n");
    return 0;
}
