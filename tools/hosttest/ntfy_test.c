/*
 * ntfy 24h 窗口 + 候选选择的主机测试。
 * 运行：tools/hosttest/run.sh
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ntfy_parse.h"

static int g_fail;
static ntfy_scan_t S;

static void expect(int cond, const char *what, const char *detail)
{
    if (!cond) {
        printf("FAIL: %s%s%s\n", what, detail ? " — " : "", detail ? detail : "");
        g_fail++;
    }
}

static int utf8_valid(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int n;
        if (*p < 0x80)           n = 1;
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

static void feed(const char *text)
{
    ntfy_scan_feed(&S, text, strlen(text));
}

static void finish(void)
{
    ntfy_scan_flush(&S);
}

static void test_metadata_basic(void)
{
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"priority\":4,\"title\":\"T\","
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":300,\\\"msg\\\":\\\"构建完成\\\"}\"}\n");
    finish();
    expect(S.best.has, "元数据消息应入选", NULL);
    expect(S.best.priority == 4, "priority 取顶层字段", NULL);
    expect(strcmp(S.best.text, "构建完成") == 0, "取 msg", S.best.text);
}

static void test_ranking(void)
{
    ntfy_scan_init(&S, 2000);
    feed("{\"event\":\"message\",\"time\":1900,\"message\":\"late-low\"}\n");
    feed("{\"event\":\"message\",\"time\":1500,\"priority\":5,"
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":600,\\\"msg\\\":\\\"high-old\\\"}\"}\n");
    feed("{\"event\":\"message\",\"time\":1800,\"priority\":5,"
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":600,\\\"msg\\\":\\\"high-new\\\"}\"}\n");
    finish();
    expect(strcmp(S.best.text, "high-new") == 0, "priority 优先、其次最新", S.best.text);

    /* 同 priority、同 time：先读到者优先 */
    ntfy_scan_init(&S, 2000);
    feed("{\"event\":\"message\",\"time\":1990,\"priority\":4,\"message\":\"first\"}\n");
    feed("{\"event\":\"message\",\"time\":1990,\"priority\":4,\"message\":\"second\"}\n");
    finish();
    expect(strcmp(S.best.text, "first") == 0, "同分同秒取先读到", S.best.text);
}

static void test_ttl_rules(void)
{
    /* 缺 ttl → 不显示 */
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"title\":\"t\","
         "\"message\":\"{\\\"version\\\":1,\\\"msg\\\":\\\"x\\\"}\"}\n");
    finish();
    expect(!S.best.has && S.rejected == 1, "缺 ttl 不显示", NULL);

    /* ttl 为 0 / 越界 → 不显示 */
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"title\":\"t\","
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":0,\\\"msg\\\":\\\"x\\\"}\"}\n");
    finish();
    expect(!S.best.has, "ttl=0 不显示", NULL);

    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"title\":\"t\","
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":86401,\\\"msg\\\":\\\"x\\\"}\"}\n");
    finish();
    expect(!S.best.has, "ttl>24h 不显示", NULL);

    /* ttl 类型错 → fallback 到 title */
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"title\":\"标题\",\"priority\":4,"
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":\\\"300\\\",\\\"msg\\\":\\\"x\\\"}\"}\n");
    finish();
    expect(S.best.has && strcmp(S.best.text, "标题") == 0, "ttl 类型错走 fallback", NULL);
    expect(S.best.priority == 3, "fallback 强制 priority=3", NULL);
}

static void test_version_and_msg(void)
{
    /* 版本不对 → fallback title */
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"title\":\"旧版\","
         "\"message\":\"{\\\"version\\\":2,\\\"ttl\\\":300,\\\"msg\\\":\\\"x\\\"}\"}\n");
    finish();
    expect(S.best.has && strcmp(S.best.text, "旧版") == 0, "版本不支持走 fallback", NULL);

    /* 版本不对且无 title → 跳过（不要把 JSON 原文上屏） */
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,"
         "\"message\":\"{\\\"version\\\":2,\\\"ttl\\\":300,\\\"msg\\\":\\\"x\\\"}\"}\n");
    finish();
    expect(!S.best.has, "元数据不可用且无 title 时跳过", NULL);

    /* msg 缺失但 title 有值 → fallback */
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"title\":\"只有标题\","
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":300}\"}\n");
    finish();
    expect(S.best.has && strcmp(S.best.text, "只有标题") == 0, "msg 缺失走 fallback", NULL);

    /* msg 为空且无 title → 跳过 */
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,"
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":300,\\\"msg\\\":\\\"\\\"}\"}\n");
    finish();
    expect(!S.best.has, "msg 空且无 title 跳过", NULL);
}

static void test_priority_clamp_and_type(void)
{
    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"priority\":0,"
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":300,\\\"msg\\\":\\\"p0\\\"}\"}\n");
    finish();
    expect(S.best.has && S.best.priority == 1, "priority 0 夹到 1", NULL);

    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"priority\":99,"
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":300,\\\"msg\\\":\\\"p99\\\"}\"}\n");
    finish();
    expect(S.best.has && S.best.priority == 5, "priority 99 夹到 5", NULL);

    ntfy_scan_init(&S, 1200);
    feed("{\"event\":\"message\",\"time\":1000,\"priority\":\"high\",\"title\":\"fb\","
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":300,\\\"msg\\\":\\\"x\\\"}\"}\n");
    finish();
    expect(S.best.has && S.best.priority == 3 && strcmp(S.best.text, "fb") == 0,
           "priority 类型错走 fallback", NULL);
}

static void test_expiry(void)
{
    /* msg time+ttl 已经早于 now → 剔除 */
    ntfy_scan_init(&S, 2000);
    feed("{\"event\":\"message\",\"time\":1000,"
         "\"message\":\"{\\\"version\\\":1,\\\"ttl\\\":300,\\\"msg\\\":\\\"old\\\"}\"}\n");
    finish();
    expect(!S.best.has && S.expired == 1, "过期消息剔除", NULL);

    /* fallback 的 450s 窗口 */
    ntfy_scan_init(&S, 2000);
    feed("{\"event\":\"message\",\"time\":1600,\"message\":\"fb-ok\"}\n");  /* 2050 */
    finish();
    expect(S.best.has, "fallback 450s 内有效", NULL);

    ntfy_scan_init(&S, 2000);
    feed("{\"event\":\"message\",\"time\":1500,\"message\":\"fb-old\"}\n"); /* 1950 */
    finish();
    expect(!S.best.has && S.expired == 1, "fallback 超过 450s 剔除", NULL);
}

static void test_text_cleanup(void)
{
    /* 换行压成空格 */
    ntfy_scan_init(&S, 2000);
    feed("{\"event\":\"message\",\"time\":1990,\"message\":\"line1\\nline2\"}\n");
    finish();
    expect(S.best.has && strcmp(S.best.text, "line1 line2") == 0, "换行压成空格", S.best.text);

    /* UTF-8 截断不出半个汉字 */
    char line[4096];
    char cjk[400];
    for (int i = 0; i < 100; i++) {
        memcpy(cjk + i * 3, "汉", 3);
    }
    cjk[300] = '\0';
    snprintf(line, sizeof(line),
             "{\"event\":\"message\",\"time\":1990,\"message\":\"%s\"}\n", cjk);
    ntfy_scan_init(&S, 2000);
    feed(line);
    finish();
    expect(S.best.has && strlen(S.best.text) <= 127, "文本长度受限", NULL);
    expect(utf8_valid(S.best.text), "没有半个汉字", S.best.text);
}

static void test_events_and_chunks(void)
{
    ntfy_scan_init(&S, 2000);
    feed("{\"event\":\"open\",\"time\":1000}\n");
    feed("{\"event\":\"keepalive\",\"time\":1001}\n");
    feed("{\"event\":\"message\",\"time\":1990,\"mess");
    feed("age\":\"chunked\"}\n");
    finish();
    expect(S.best.has && strcmp(S.best.text, "chunked") == 0, "过滤事件、跨块解析", NULL);

    /* 无结尾换行也能处理 */
    ntfy_scan_init(&S, 2000);
    feed("{\"event\":\"message\",\"time\":1990,\"message\":\"no-newline\"}");
    finish();
    expect(S.best.has && strcmp(S.best.text, "no-newline") == 0, "flush 末尾行", NULL);
}

int main(void)
{
    test_metadata_basic();
    test_ranking();
    test_ttl_rules();
    test_version_and_msg();
    test_priority_clamp_and_type();
    test_expiry();
    test_text_cleanup();
    test_events_and_chunks();

    if (g_fail) {
        printf("ntfy_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("ntfy_test: 全部通过\n");
    return 0;
}
