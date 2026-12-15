/*
 * Vikunja 响应解析的主机测试（需要 ESP-IDF 自带的 cJSON 源文件）。
 * 运行：tools/hosttest/run.sh
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "vikunja.h"
#include "vikunja_parse.h"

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

static void test_iso8601(void)
{
    const time_t want = (time_t)1767323045;   /* 2026-01-02T03:04:05Z */

    expect(vk_parse_iso8601("2026-01-02T03:04:05Z") == want, "Z 时间", NULL);
    expect(vk_parse_iso8601("2026-01-02T11:04:05+08:00") == want, "+08:00", NULL);
    expect(vk_parse_iso8601("2026-01-01T21:34:05-05:30") == want, "-05:30", NULL);
    expect(vk_parse_iso8601("2026-01-02") == 0, "缺时间部分返回 0", NULL);
    expect(vk_parse_iso8601("2026-13-01T00:00:00Z") == 0, "月份 13 返回 0", NULL);
    expect(vk_parse_iso8601("2026-02-29T00:00:00Z") == 0, "平年 2-29 返回 0", NULL);
    expect(vk_parse_iso8601("2024-02-29T00:00:00Z") != 0, "闰年 2-29 有效", NULL);
    expect(vk_parse_iso8601("not-a-date") == 0, "非法字符串返回 0", NULL);
    expect(vk_parse_iso8601(NULL) == 0, "NULL 返回 0", NULL);
}

static void test_url_encode(void)
{
    char buf[128];

    vk_url_encode("due_date > 1970-01-02", buf, sizeof(buf));
    expect(strcmp(buf, "due_date%20%3E%201970-01-02") == 0, "空格和 > 编码", buf);

    vk_url_encode("a-b_c.d~e", buf, sizeof(buf));
    expect(strcmp(buf, "a-b_c.d~e") == 0, "unreserved 不编码", buf);

    vk_url_encode("工作", buf, sizeof(buf));
    expect(strcmp(buf, "%E5%B7%A5%E4%BD%9C") == 0, "UTF-8 逐字节编码", buf);

    char small[8];
    vk_url_encode("abcdefghij", small, sizeof(small));
    expect(strlen(small) < sizeof(small), "小缓冲仍有结尾 NUL", small);
}

static void test_v2_envelope(void)
{
    static vk_task_t items[8];
    vk_list_t list = { .items = items, .count = 0, .capacity = 8 };

    const char *json =
        "{\"items\":["
        "{\"title\":\"A\",\"due_date\":\"2026-01-02T03:04:05Z\",\"done\":false,\"priority\":3,\"project_id\":3},"
        "{\"title\":\"B\",\"due_date\":\"2025-12-31T23:59:59+08:00\",\"done\":true,\"priority\":5,\"project_id\":10}"
        "],\"total\":2,\"total_pages\":4}";

    int pages = 0;
    const int parsed = vk_parse_page(&list, json, &pages);
    expect(parsed == 2, "v2 parsed=2", NULL);
    expect(pages == 4, "v2 total_pages=4", NULL);
    expect(list.total == 2, "v2 total=2", NULL);
    expect(list.count == 2, "v2 写入 2 条", NULL);

    expect(strcmp(list.items[0].title, "A") == 0, "标题 A", NULL);
    expect(list.items[0].due_epoch == (time_t)1767323045, "A due_epoch", NULL);
    expect(strcmp(list.items[0].due_md, "01-02") == 0, "A due_md", NULL);
    expect(strcmp(list.items[0].due_hm, "03:04") == 0, "A due_hm", NULL);
    expect(list.items[0].done == false, "A done", NULL);
    expect(list.items[0].priority == 3, "A priority", NULL);
    expect(list.items[0].project_id == 3, "A project_id", NULL);

    expect(list.items[1].done == true, "B done", NULL);
    expect(list.items[1].priority == 5, "B priority", NULL);
    expect(list.items[1].project_id == 10, "B project_id", NULL);
}

static void test_v1_array(void)
{
    static vk_task_t items[4];
    vk_list_t list = { .items = items, .count = 0, .total = -1, .capacity = 4 };

    int pages = 7;   /* v1 不应修改它 */
    const int parsed = vk_parse_page(
        &list, "[{\"title\":\"C\",\"due_date\":\"2026-01-02T03:04:05Z\"}]", &pages);
    expect(parsed == 1, "v1 parsed=1", NULL);
    expect(list.count == 1, "v1 写入 1 条", NULL);
    expect(pages == 7, "v1 不改 total_pages", NULL);
    expect(list.total == -1, "v1 不改 total", NULL);
}

static void test_skip_rules(void)
{
    static vk_task_t items[4];
    vk_list_t list = { .items = items, .count = 0, .capacity = 4 };

    const char *json =
        "{\"items\":["
        "{\"title\":\"no date\"},"
        "{\"title\":\"placeholder\",\"due_date\":\"0001-01-01T00:00:00Z\"},"
        "{\"title\":\"bad\",\"due_date\":\"2026-13-40T99:99:99Z\"}"
        "],\"total\":3,\"total_pages\":1}";
    const int parsed = vk_parse_page(&list, json, NULL);
    expect(parsed == 3, "无日期项也计入 parsed", NULL);
    expect(list.count == 0, "三类无效日期都不入列表", NULL);
}

static void test_null_and_bad(void)
{
    static vk_task_t items[2];
    vk_list_t list = { .items = items, .count = 0, .capacity = 2 };

    expect(vk_parse_page(&list, "{\"items\":null}", NULL) == 0, "items=null 解析 0 条", NULL);
    expect(list.count == 0, "items=null 不写列表", NULL);

    expect(vk_parse_page(&list, "not json", NULL) == -1, "非法 JSON 返回 -1", NULL);
    expect(vk_parse_page(&list, "{\"items\":42}", NULL) == -1, "items 不是数组返回 -1", NULL);
    expect(vk_parse_page(NULL, "[]", NULL) == -1, "list=NULL 返回 -1", NULL);
}

static void test_capacity(void)
{
    static vk_task_t items[2];
    vk_list_t list = { .items = items, .count = 0, .capacity = 2 };

    const char *json =
        "{\"items\":["
        "{\"title\":\"1\",\"due_date\":\"2026-01-01T00:00:00Z\"},"
        "{\"title\":\"2\",\"due_date\":\"2026-01-02T00:00:00Z\"},"
        "{\"title\":\"3\",\"due_date\":\"2026-01-03T00:00:00Z\"}"
        "]}";
    const int parsed = vk_parse_page(&list, json, NULL);
    expect(parsed == 3, "满容量时 parsed 仍计全量", NULL);
    expect(list.count == 2, "只写入容量上限", NULL);
    expect(list.truncated == true, "truncated 置位", NULL);
}

static void test_title_truncation(void)
{
    static vk_task_t items[2];
    vk_list_t list = { .items = items, .count = 0, .capacity = 2 };

    char json[512];
    char ascii[201];
    memset(ascii, 'a', 200);
    ascii[200] = '\0';
    snprintf(json, sizeof(json),
             "[{\"title\":\"%s\",\"due_date\":\"2026-01-02T03:04:05Z\"}]", ascii);
    vk_parse_page(&list, json, NULL);
    expect(strlen(list.items[0].title) == VK_TITLE_LEN - 1, "ASCII 标题截到 95", NULL);

    /* 100 个汉字 = 300 字节，应截断且不留半个字符 */
    char cjk[301];
    for (int i = 0; i < 100; i++) {
        memcpy(cjk + i * 3, "汉", 3);
    }
    cjk[300] = '\0';
    snprintf(json, sizeof(json),
             "[{\"title\":\"%s\",\"due_date\":\"2026-01-02T03:04:05Z\"}]", cjk);
    list.count = 0;
    vk_parse_page(&list, json, NULL);
    expect(strlen(list.items[0].title) <= VK_TITLE_LEN - 1, "中文标题长度受限", NULL);
    expect(utf8_valid(list.items[0].title), "中文标题没有半个字符", list.items[0].title);
}

static void test_field_types(void)
{
    static vk_task_t items[2];
    vk_list_t list = { .items = items, .count = 0, .capacity = 2 };

    const char *json =
        "[{\"title\":42,\"due_date\":\"2026-01-02T03:04:05Z\","
        "\"done\":\"yes\",\"priority\":\"high\"}]";
    expect(vk_parse_page(&list, json, NULL) == 1, "类型异常仍解析 1 条", NULL);
    expect(list.items[0].title[0] == '\0', "非字符串标题置空", NULL);
    expect(list.items[0].done == false, "非布尔 done 视为 false", NULL);
    expect(list.items[0].priority == 0, "非数字 priority 视为 0", NULL);
}

int main(void)
{
    test_iso8601();
    test_url_encode();
    test_v2_envelope();
    test_v1_array();
    test_skip_rules();
    test_null_and_bad();
    test_capacity();
    test_title_truncation();
    test_field_types();

    if (g_fail) {
        printf("vikunja_parse_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("vikunja_parse_test: 全部通过\n");
    return 0;
}
