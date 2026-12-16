/*
 * 配置的 NVS 持久化：单 blob + 魔数/版本/CRC，整份原子替换。
 * 保存成功后清除 provisioning 标志；重置时只删本 namespace 的配置。
 */
#include <string.h>

#include "esp_crc.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

#include "config_store.h"

static const char *TAG = "cfgstore";

#define NVS_NS        "rlcd"
#define KEY_BLOB      "cfg"
#define KEY_PROV      "prov"
#define CFG_MAGIC     0x524C4346u   /* "RLCF" */
#define CFG_VERSION   2
#define CFG_FLAG_WEATHER_COORDS 0x01u   /* reserved 位：经纬度已配置 */
#define CFG_FLAG_BATT_LOW_ONLY  0x02u   /* reserved 位：电池仅在 1 格/空/低电时显示 */

/* v1 旧布局：每个项目只有一个 id，仅用于读取迁移 */
typedef struct {
    uint16_t version;
    uint16_t refresh_s;
    uint8_t  link;
    uint8_t  project_count;
    uint8_t  info_box;
    uint8_t  reserved;
    float    weather_lat;
    float    weather_lon;
    char     wifi_ssid[33];
    char     wifi_pass[65];
    char     vk_url[128];
    char     vk_token[96];
    char     vk_filter[128];
    char     ntfy_url[128];
    char     ntfy_topic[64];
    char     ntfy_token[96];
    struct {
        uint32_t id;
        char     name[24];
    } projects[8];
} cfg_wire_v1_t;

typedef struct {
    uint16_t version;
    uint16_t refresh_s;
    uint8_t  link;
    uint8_t  project_count;
    uint8_t  info_box;
    uint8_t  reserved;
    float    weather_lat;
    float    weather_lon;
    char     wifi_ssid[33];
    char     wifi_pass[65];
    char     vk_url[128];
    char     vk_token[96];
    char     vk_filter[128];
    char     ntfy_url[128];
    char     ntfy_topic[64];
    char     ntfy_token[96];
    struct {
        uint32_t ids[CFG_PROJECT_MAX_IDS];
        uint8_t  id_count;
        uint8_t  pad[3];
        char     name[24];
    } projects[8];
} cfg_wire_t;

typedef struct {
    uint32_t  magic;
    uint32_t  version;
    uint32_t  size;
    uint32_t  crc;
} cfg_hdr_t;

typedef struct {
    cfg_hdr_t  hdr;
    cfg_wire_t body;
} cfg_blob_t;

static void to_wire(const app_config_t *cfg, cfg_wire_t *w)
{
    memset(w, 0, sizeof(*w));
    w->version       = (uint16_t)CFG_VERSION;
    w->refresh_s     = (uint16_t)cfg->refresh_s;
    w->link          = (uint8_t)cfg->link;
    w->project_count = (uint8_t)cfg->project_count;
    w->info_box      = (uint8_t)cfg->info_box;
    w->reserved      = (cfg->weather_coords_set ? CFG_FLAG_WEATHER_COORDS : 0)
                     | (cfg->battery_always ? 0 : CFG_FLAG_BATT_LOW_ONLY);
    w->weather_lat   = cfg->weather_lat;
    w->weather_lon   = cfg->weather_lon;
    memcpy(w->wifi_ssid, cfg->wifi_ssid, sizeof(w->wifi_ssid));
    memcpy(w->wifi_pass, cfg->wifi_pass, sizeof(w->wifi_pass));
    memcpy(w->vk_url, cfg->vk_url, sizeof(w->vk_url));
    memcpy(w->vk_token, cfg->vk_token, sizeof(w->vk_token));
    memcpy(w->vk_filter, cfg->vk_filter, sizeof(w->vk_filter));
    memcpy(w->ntfy_url, cfg->ntfy_url, sizeof(w->ntfy_url));
    memcpy(w->ntfy_topic, cfg->ntfy_topic, sizeof(w->ntfy_topic));
    memcpy(w->ntfy_token, cfg->ntfy_token, sizeof(w->ntfy_token));
    for (int i = 0; i < 8 && i < cfg->project_count; i++) {
        int n = cfg->projects[i].id_count;
        if (n < 0) {
            n = 0;
        } else if (n > CFG_PROJECT_MAX_IDS) {
            n = CFG_PROJECT_MAX_IDS;
        }
        w->projects[i].id_count = (uint8_t)n;
        memcpy(w->projects[i].ids, cfg->projects[i].ids,
               sizeof(w->projects[i].ids));
        memcpy(w->projects[i].name, cfg->projects[i].name,
               sizeof(w->projects[i].name));
    }
}

static void from_wire(const cfg_wire_t *w, app_config_t *cfg)
{
    cfg->refresh_s = w->refresh_s;
    cfg->link      = (cfg_link_t)w->link;
    cfg->info_box  = w->info_box;
    cfg->weather_lat = w->weather_lat;
    cfg->weather_lon = w->weather_lon;
    cfg->weather_coords_set = (w->reserved & CFG_FLAG_WEATHER_COORDS) != 0;
    cfg->battery_always = (w->reserved & CFG_FLAG_BATT_LOW_ONLY) == 0;
    memcpy(cfg->wifi_ssid, w->wifi_ssid, sizeof(cfg->wifi_ssid));
    memcpy(cfg->wifi_pass, w->wifi_pass, sizeof(cfg->wifi_pass));
    memcpy(cfg->vk_url, w->vk_url, sizeof(cfg->vk_url));
    memcpy(cfg->vk_token, w->vk_token, sizeof(cfg->vk_token));
    memcpy(cfg->vk_filter, w->vk_filter, sizeof(cfg->vk_filter));
    memcpy(cfg->ntfy_url, w->ntfy_url, sizeof(cfg->ntfy_url));
    memcpy(cfg->ntfy_topic, w->ntfy_topic, sizeof(cfg->ntfy_topic));
    memcpy(cfg->ntfy_token, w->ntfy_token, sizeof(cfg->ntfy_token));

    const int count = w->project_count > 8 ? 8 : w->project_count;
    cfg->project_count = count;
    for (int i = 0; i < count; i++) {
        int n = w->projects[i].id_count;
        if (n > CFG_PROJECT_MAX_IDS) {
            n = CFG_PROJECT_MAX_IDS;
        }
        cfg->projects[i].id_count = n;
        memcpy(cfg->projects[i].ids, w->projects[i].ids,
               sizeof(cfg->projects[i].ids));
        memcpy(cfg->projects[i].name, w->projects[i].name,
               sizeof(cfg->projects[i].name));
    }
}

static void from_wire_v1(const cfg_wire_v1_t *w, app_config_t *cfg)
{
    cfg->refresh_s = w->refresh_s;
    cfg->link      = (cfg_link_t)w->link;
    cfg->info_box  = w->info_box;
    cfg->weather_lat = w->weather_lat;
    cfg->weather_lon = w->weather_lon;
    cfg->weather_coords_set = (w->reserved & CFG_FLAG_WEATHER_COORDS) != 0;
    cfg->battery_always = (w->reserved & CFG_FLAG_BATT_LOW_ONLY) == 0;
    memcpy(cfg->wifi_ssid, w->wifi_ssid, sizeof(cfg->wifi_ssid));
    memcpy(cfg->wifi_pass, w->wifi_pass, sizeof(cfg->wifi_pass));
    memcpy(cfg->vk_url, w->vk_url, sizeof(cfg->vk_url));
    memcpy(cfg->vk_token, w->vk_token, sizeof(cfg->vk_token));
    memcpy(cfg->vk_filter, w->vk_filter, sizeof(cfg->vk_filter));
    memcpy(cfg->ntfy_url, w->ntfy_url, sizeof(cfg->ntfy_url));
    memcpy(cfg->ntfy_topic, w->ntfy_topic, sizeof(cfg->ntfy_topic));
    memcpy(cfg->ntfy_token, w->ntfy_token, sizeof(cfg->ntfy_token));

    const int count = w->project_count > 8 ? 8 : w->project_count;
    cfg->project_count = count;
    for (int i = 0; i < count; i++) {
        cfg_project_t *p = &cfg->projects[i];
        memset(p, 0, sizeof(*p));
        if (w->projects[i].id == 0) {
            p->id_count = 0;
        } else {
            p->ids[0] = w->projects[i].id;
            p->id_count = 1;
        }
        memcpy(p->name, w->projects[i].name, sizeof(p->name));
    }
}

esp_err_t config_store_load(app_config_t *cfg, bool *found)
{
    if (found) {
        *found = false;
    }

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (err != ESP_OK) {
        return err;   /* 还没写过任何配置 */
    }

    static cfg_blob_t blob;
    size_t len = sizeof(blob);
    err = nvs_get_blob(h, KEY_BLOB, &blob, &len);
    nvs_close(h);
    if (err != ESP_OK) {
        return err;
    }

    if (len < sizeof(cfg_hdr_t) || len > sizeof(blob) ||
        blob.hdr.magic != CFG_MAGIC) {
        ESP_LOGW(TAG, "saved config header invalid");
        return ESP_ERR_INVALID_STATE;
    }
    if (blob.hdr.version == 1 && blob.hdr.size == sizeof(cfg_wire_v1_t) &&
        len == sizeof(cfg_hdr_t) + sizeof(cfg_wire_v1_t)) {
        const cfg_wire_v1_t *v1 = (const cfg_wire_v1_t *)&blob.body;
        const uint32_t crc = esp_crc32_le(0, (const uint8_t *)v1,
                                          sizeof(*v1));
        if (crc != blob.hdr.crc) {
            ESP_LOGW(TAG, "saved config CRC mismatch");
            return ESP_ERR_INVALID_CRC;
        }
        if (v1->version != 1) {
            ESP_LOGW(TAG, "saved config body version %u unsupported",
                     v1->version);
            return ESP_ERR_NOT_SUPPORTED;
        }
        from_wire_v1(v1, cfg);
        ESP_LOGI(TAG, "migrated config from v1");
        if (found) {
            *found = true;
        }
        return ESP_OK;
    }
    if (blob.hdr.version != CFG_VERSION ||
        blob.hdr.size != sizeof(cfg_wire_t) || len != sizeof(blob)) {
        ESP_LOGW(TAG, "saved config header invalid");
        return ESP_ERR_INVALID_STATE;
    }
    const uint32_t crc = esp_crc32_le(0, (const uint8_t *)&blob.body,
                                      sizeof(blob.body));
    if (crc != blob.hdr.crc) {
        ESP_LOGW(TAG, "saved config CRC mismatch");
        return ESP_ERR_INVALID_CRC;
    }
    if (blob.body.version != CFG_VERSION) {
        ESP_LOGW(TAG, "saved config version %u unsupported", blob.body.version);
        return ESP_ERR_NOT_SUPPORTED;
    }

    from_wire(&blob.body, cfg);
    if (found) {
        *found = true;
    }
    return ESP_OK;
}

esp_err_t config_store_save(const app_config_t *cfg)
{
    static cfg_blob_t blob;
    blob.hdr.magic   = CFG_MAGIC;
    blob.hdr.version = CFG_VERSION;
    blob.hdr.size    = sizeof(cfg_wire_t);
    to_wire(cfg, &blob.body);
    blob.hdr.crc = esp_crc32_le(0, (const uint8_t *)&blob.body, sizeof(blob.body));

    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(h, KEY_BLOB, &blob, sizeof(blob));
    if (err == ESP_OK) {
        err = nvs_set_u8(h, KEY_PROV, 0);
    }
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "config saved (%u bytes)", (unsigned)sizeof(blob));
    } else {
        ESP_LOGE(TAG, "save failed: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t config_store_reset(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    nvs_erase_key(h, KEY_BLOB);
    err = nvs_set_u8(h, KEY_PROV, 1);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    ESP_LOGW(TAG, "config cleared, provisioning required");
    return err;
}

uint8_t config_store_provisioning_reason(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) {
        return CFG_PROV_NONE;
    }
    uint8_t v = 0;
    const esp_err_t err = nvs_get_u8(h, KEY_PROV, &v);
    nvs_close(h);
    return err == ESP_OK ? v : CFG_PROV_NONE;
}

esp_err_t config_store_set_provisioning_reason(uint8_t reason)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(h, KEY_PROV, reason);
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    return err;
}

bool config_store_provisioning(void)
{
    return config_store_provisioning_reason() != CFG_PROV_NONE;
}

esp_err_t config_store_set_provisioning(bool on)
{
    return config_store_set_provisioning_reason(on ? CFG_PROV_FORCED : CFG_PROV_NONE);
}
