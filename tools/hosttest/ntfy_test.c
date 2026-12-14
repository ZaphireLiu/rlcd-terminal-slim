/*
 * ntfy NDJSON 解析的主机测试（需要 ESP-IDF 自带的 cJSON）。
 * 运行：tools/hosttest/run.sh
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "ntfy.h"

static int g_fail;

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

static void test_last_message(void)
{
    char buf[] =
        "{\"id\":\"a\",\"event\":\"open\",\"time\":100}\n"
        "{\"id\":\"b\",\"event\":\"keepalive\",\"time\":200}\n"
        "{\"id\":\"c\",\"event\":\"message\",\"time\":300,\"title\":\"第一条\",\"message\":\"正文一\"}\n"
        "{\"id\":\"d\",\"event\":\"message\",\"time\":400,\"title\":\"第二条\",\"message\":\"正文二\"}\n";
    char out[128];
    time_t t = 0;

    const int n = ntfy_parse_latest(buf, out, sizeof(out), &t);
    expect(n == 2, "只统计 message 事件", NULL);
    expect(strcmp(out, "第二条") == 0, "取最后一条", out);
    expect(t == (time_t)400, "last_time 跟随最后一条", NULL);
}

static void test_fallback_to_message(void)
{
    char buf[] =
        "{\"event\":\"message\",\"time\":10,\"message\":\"没有标题的第一行\\n第二行\"}\n";
    char out[128];
    time_t t = 0;
    expect(ntfy_parse_latest(buf, out, sizeof(out), &t) == 1, "无标题仍算一条", NULL);
    expect(strcmp(out, "没有标题的第一行") == 0, "正文只取第一行", out);

    char buf2[] =
        "{\"event\":\"message\",\"time\":11,\"title\":\"\",\"message\":\"  空标题用正文\"}\n";
    expect(ntfy_parse_latest(buf2, out, sizeof(out), &t) == 1, "空标题算一条", NULL);
    expect(strcmp(out, "  空标题用正文") == 0, "空标题回退正文", out);
}

static void test_bad_and_empty(void)
{
    char buf[] =
        "not json\n"
        "{\"event\":\"message\",\"time\":5,\"title\":\"好的一条\"}\n"
        "{broken\n"
        "\n";
    char out[128];
    time_t t = 123;
    expect(ntfy_parse_latest(buf, out, sizeof(out), &t) == 1, "坏行跳过", NULL);
    expect(strcmp(out, "好的一条") == 0, "坏行不影响结果", out);
    expect(t == (time_t)5, "last_time 更新", NULL);

    char none[] =
        "{\"event\":\"open\",\"time\":1}\n{\"event\":\"keepalive\",\"time\":2}\n";
    out[0] = 'x';
    t = 99;
    expect(ntfy_parse_latest(none, out, sizeof(out), &t) == 0, "没有消息返回 0", NULL);
    expect(out[0] == '\0', "没有消息时输出为空", out);
    expect(t == (time_t)99, "没有消息时 last_time 不变", NULL);
}

static void test_crlf_and_no_trailing_nl(void)
{
    char buf[] =
        "{\"event\":\"message\",\"time\":7,\"title\":\"A\"}\r\n"
        "{\"event\":\"message\",\"time\":8,\"title\":\"B\"}";
    char out[128];
    time_t t = 0;
    expect(ntfy_parse_latest(buf, out, sizeof(out), &t) == 2, "CRLF 与无结尾换行", NULL);
    expect(strcmp(out, "B") == 0, "CRLF 不影响取值", out);
}

static void test_truncation(void)
{
    char buf[] =
        "{\"event\":\"message\",\"time\":9,"
        "\"title\":\"一二三四五六七八九十一二三四五六七八九十\"}\n";
    char out[16];
    time_t t = 0;
    expect(ntfy_parse_latest(buf, out, sizeof(out), &t) == 1, "超长标题也能解析", NULL);
    expect(strlen(out) <= sizeof(out) - 1, "标题长度受限", NULL);
    expect(utf8_valid(out), "标题没有半个汉字", out);
}

static void test_invalid_args(void)
{
    char out[8];
    expect(ntfy_parse_latest(NULL, out, sizeof(out), NULL) == -1, "ndjson=NULL", NULL);
    char buf[] = "{}";
    expect(ntfy_parse_latest(buf, NULL, 8, NULL) == -1, "out=NULL", NULL);
    expect(ntfy_parse_latest(buf, out, 0, NULL) == -1, "out_len=0", NULL);
}

int main(void)
{
    test_last_message();
    test_fallback_to_message();
    test_bad_and_empty();
    test_crlf_and_no_trailing_nl();
    test_truncation();
    test_invalid_args();

    if (g_fail) {
        printf("ntfy_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("ntfy_test: 全部通过\n");
    return 0;
}
