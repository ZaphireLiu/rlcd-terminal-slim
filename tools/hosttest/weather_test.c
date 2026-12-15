/*
 * Open-Meteo 天气响应解析的主机测试。
 * 运行：tools/hosttest/run.sh
 */
#include <stdio.h>
#include <string.h>

#include "weather_parse.h"

static int g_fail;

static void expect(int cond, const char *what, const char *detail)
{
    if (!cond) {
        printf("FAIL: %s%s%s\n", what, detail ? " — " : "", detail ? detail : "");
        g_fail++;
    }
}

static void test_parse_ok(void)
{
    char out[WEATHER_TEXT_LEN] = "";
    const char *json =
        "{\"daily\":{\"time\":[\"2026-12-15\"],"
        "\"weather_code\":[3],\"temperature_2m_max\":[23.4],"
        "\"temperature_2m_min\":[15.2]}}";
    expect(weather_parse(json, out, sizeof(out)) == 0, "正常响应解析", out);
    expect(strcmp(out, "阴 23°/15°") == 0, "文案格式", out);

    const char *neg =
        "{\"daily\":{\"weather_code\":[71],"
        "\"temperature_2m_max\":[-3.2],\"temperature_2m_min\":[-8.4]}}";
    expect(weather_parse(neg, out, sizeof(out)) == 0, "负温度解析", out);
    expect(strcmp(out, "小雪 -3°/-8°") == 0, "负温度格式", out);
}

static void test_bad(void)
{
    char out[WEATHER_TEXT_LEN] = "old";
    expect(weather_parse("{\"daily\":{}}", out, sizeof(out)) != 0, "字段缺失失败", NULL);
    expect(out[0] == '\0', "失败时清空输出", out);
    expect(weather_parse("not json", out, sizeof(out)) != 0, "非法 JSON 失败", NULL);
    expect(weather_parse(NULL, out, sizeof(out)) != 0, "NULL 失败", NULL);
    expect(weather_parse("{\"daily\":{}}", NULL, 0) != 0, "空缓冲失败", NULL);

    char tiny[4];
    const char *json =
        "{\"daily\":{\"weather_code\":[0],"
        "\"temperature_2m_max\":[20],\"temperature_2m_min\":[10]}}";
    expect(weather_parse(json, tiny, sizeof(tiny)) != 0, "缓冲过小失败", NULL);
}

int main(void)
{
    test_parse_ok();
    test_bad();

    if (g_fail) {
        printf("weather_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("weather_test: 全部通过\n");
    return 0;
}
