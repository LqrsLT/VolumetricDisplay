#include "web_server.h"
#include "matter_handler.h"
#include "modes.h"

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "mdns.h"
#include "nvs.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static const char *TAG = "web";

// ---- Runtime state ------------------------------------------------------------------------------

std::atomic<int>      g_current_mode{0};
std::atomic<bool>     g_lights_on{true};
std::atomic<uint8_t>  g_brightness{255};
std::atomic<uint32_t> g_color_rain{0x0000FF};
std::atomic<uint32_t> g_color_plane{0x0000FF};
std::atomic<uint32_t> g_color_columns{0x00FF00};

ModeInfo MODES[NUM_MODES] = {
    { "Aurora",  nullptr           },
    { "Rain",    &g_color_rain     },
    { "Fire",    nullptr           },
    { "Lava",    nullptr           },
    { "Plane",   &g_color_plane    },
    { "Columns", &g_color_columns  },
    { "Flame",   nullptr           },
};

// ---- Persistence --------------------------------------------------------------------------------

void state_save(void) {
    nvs_handle_t h;
    if (nvs_open("vdisp", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_i8 (h, "mode", (int8_t)g_current_mode.load());
    nvs_set_u8 (h, "on",   g_lights_on.load() ? 1u : 0u);
    nvs_set_u8 (h, "bri",  g_brightness.load());
    nvs_set_u32(h, "cr",   g_color_rain.load());
    nvs_set_u32(h, "cp",   g_color_plane.load());
    nvs_set_u32(h, "cc",   g_color_columns.load());
    nvs_commit(h);
    nvs_close(h);
}

void state_load(void) {
    nvs_handle_t h;
    if (nvs_open("vdisp", NVS_READONLY, &h) != ESP_OK) return;
    int8_t   mode = (int8_t)g_current_mode.load();
    uint8_t  on   = g_lights_on.load() ? 1u : 0u;
    uint8_t  bri  = g_brightness.load();
    uint32_t cr   = g_color_rain.load();
    uint32_t cp   = g_color_plane.load();
    uint32_t cc   = g_color_columns.load();
    nvs_get_i8 (h, "mode", &mode);
    nvs_get_u8 (h, "on",   &on);
    nvs_get_u8 (h, "bri",  &bri);
    nvs_get_u32(h, "cr",   &cr);
    nvs_get_u32(h, "cp",   &cp);
    nvs_get_u32(h, "cc",   &cc);
    nvs_close(h);
    if (mode >= 0 && mode < NUM_MODES) g_current_mode.store(mode);
    g_lights_on.store(on != 0);
    g_brightness.store(bri);
    g_color_rain.store(cr & 0xFFFFFFu);
    g_color_plane.store(cp & 0xFFFFFFu);
    g_color_columns.store(cc & 0xFFFFFFu);
    ESP_LOGI(TAG, "Loaded: mode=%d on=%d bri=%d", (int)mode, (int)on, (int)bri);
}

// ---- Tiny JSON helpers --------------------------------------------------------------------------
//
// Just enough for the few flat-object payloads we accept: {"k":v}. Quote
// handling is naive — fine for fields we generate ourselves, not a general
// parser.

// Returns a pointer just past the `"key":` part, or nullptr if not found.
static const char *json_value_of(const char *body, const char *key) {
    char needle[24];
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    const char *p = strstr(body, needle);
    if (!p) return nullptr;
    p += strlen(needle);
    while (*p == ':' || *p == ' ') p++;
    return p;
}

static bool json_int(const char *body, const char *key, int *out) {
    const char *p = json_value_of(body, key);
    if (!p) return false;
    *out = atoi(p);
    return true;
}

static bool json_bool(const char *body, const char *key, bool *out) {
    const char *p = json_value_of(body, key);
    if (!p) return false;
    *out = (*p == 't' || *p == '1');
    return true;
}

// Parse a value of the form "#rrggbb" into 0xRRGGBB.
static bool json_hex24(const char *body, const char *key, uint32_t *out) {
    const char *p = json_value_of(body, key);
    if (!p) return false;
    p = strchr(p, '#');
    if (!p) return false;
    *out = (uint32_t)strtoul(p + 1, nullptr, 16) & 0xFFFFFFu;
    return true;
}

// ---- Request helpers ----------------------------------------------------------------------------

static int read_body(httpd_req_t *req, char *buf, size_t buf_size) {
    int remaining = req->content_len < (int)buf_size - 1 ? req->content_len : (int)buf_size - 1;
    int received = 0;
    while (received < remaining) {
        int ret = httpd_req_recv(req, buf + received, remaining - received);
        if (ret <= 0) break;
        received += ret;
    }
    buf[received] = '\0';
    return received;
}

static esp_err_t send_json(httpd_req_t *req, const char *body) {
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

// ---- HTML template ------------------------------------------------------------------------------
//
// `index.html` is embedded into flash by CMakeLists.txt (EMBED_TXTFILES). At
// request time we render it by replacing a handful of __PLACEHOLDER__ tokens
// with the current state.

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[]   asm("_binary_index_html_end");

static void replace_token(char *out, size_t out_size, const char *token, const char *value) {
    char *hit = strstr(out, token);
    if (!hit) return;
    size_t tlen = strlen(token);
    size_t vlen = strlen(value);
    size_t tail = strlen(hit + tlen);
    if (vlen != tlen) {
        if ((hit - out) + vlen + tail + 1 > out_size) return;  // would overflow
        memmove(hit + vlen, hit + tlen, tail + 1);
    }
    memcpy(hit, value, vlen);
}

static esp_err_t handle_root(httpd_req_t *req) {
    constexpr size_t BUF_SZ = 8192;
    char *buf = (char *)malloc(BUF_SZ);
    if (!buf) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    size_t html_len = index_html_end - index_html_start;
    if (html_len >= BUF_SZ) {
        free(buf);
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    memcpy(buf, index_html_start, html_len);
    buf[html_len] = '\0';

    char bri_s[8], mode_s[4], on_s[2], rain_s[8], plane_s[8], col_s[8];
    snprintf(bri_s,   sizeof(bri_s),   "%d",     (int)g_brightness.load());
    snprintf(mode_s,  sizeof(mode_s),  "%d",     g_current_mode.load());
    snprintf(on_s,    sizeof(on_s),    "%d",     g_lights_on.load() ? 1 : 0);
    snprintf(rain_s,  sizeof(rain_s),  "%06x",   (unsigned)g_color_rain.load());
    snprintf(plane_s, sizeof(plane_s), "%06x",   (unsigned)g_color_plane.load());
    snprintf(col_s,   sizeof(col_s),   "%06x",   (unsigned)g_color_columns.load());

    // __BRI__ appears twice — replace both.
    replace_token(buf, BUF_SZ, "__BRI__", bri_s);
    replace_token(buf, BUF_SZ, "__BRI__", bri_s);
    replace_token(buf, BUF_SZ, "__MODE__", mode_s);
    replace_token(buf, BUF_SZ, "__ON__", on_s);
    replace_token(buf, BUF_SZ, "__C_RAIN__", rain_s);
    replace_token(buf, BUF_SZ, "__C_PLANE__", plane_s);
    replace_token(buf, BUF_SZ, "__C_COLUMNS__", col_s);

    httpd_resp_set_type(req, "text/html");
    esp_err_t err = httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    free(buf);
    return err;
}

// ---- API handlers -------------------------------------------------------------------------------

static esp_err_t handle_get_mode(httpd_req_t *req) {
    char resp[48];
    snprintf(resp, sizeof(resp), "{\"mode\":%d,\"on\":%d}",
             g_current_mode.load(), g_lights_on.load() ? 1 : 0);
    return send_json(req, resp);
}

static esp_err_t handle_set_mode(httpd_req_t *req) {
    char body[64];
    read_body(req, body, sizeof(body));

    int mode;
    if (json_int(body, "mode", &mode) && mode >= 0 && mode < NUM_MODES) {
        g_current_mode.store(mode);
        state_save();
        matter_report_state();
    }

    char resp[48];
    snprintf(resp, sizeof(resp), "{\"mode\":%d,\"on\":%d}",
             g_current_mode.load(), g_lights_on.load() ? 1 : 0);
    return send_json(req, resp);
}

static esp_err_t handle_set_power(httpd_req_t *req) {
    char body[32];
    read_body(req, body, sizeof(body));

    bool on;
    if (json_bool(body, "on", &on)) {
        g_lights_on.store(on);
        state_save();
        matter_report_state();
    }

    char resp[32];
    snprintf(resp, sizeof(resp), "{\"on\":%d}", g_lights_on.load() ? 1 : 0);
    return send_json(req, resp);
}

static esp_err_t handle_set_brightness(httpd_req_t *req) {
    char body[48];
    read_body(req, body, sizeof(body));

    int v;
    if (json_int(body, "value", &v)) {
        if (v < 0)   v = 0;
        if (v > 255) v = 255;
        g_brightness.store((uint8_t)v);
        state_save();
        matter_report_state();
    }

    char resp[32];
    snprintf(resp, sizeof(resp), "{\"value\":%d}", (int)g_brightness.load());
    return send_json(req, resp);
}

static esp_err_t handle_set_color(httpd_req_t *req) {
    char body[80];
    read_body(req, body, sizeof(body));

    int mode;
    uint32_t rgb;
    if (json_int(body, "mode", &mode) &&
        json_hex24(body, "rgb", &rgb) &&
        mode >= 0 && mode < NUM_MODES &&
        MODES[mode].color != nullptr)
    {
        MODES[mode].color->store(rgb);
        state_save();
    }

    char resp[48];
    uint32_t cur = (mode >= 0 && mode < NUM_MODES && MODES[mode].color)
                       ? MODES[mode].color->load()
                       : 0u;
    snprintf(resp, sizeof(resp), "{\"mode\":%d,\"rgb\":\"#%06lx\"}", mode, (unsigned long)cur);
    return send_json(req, resp);
}

// ---- Server setup -------------------------------------------------------------------------------

namespace {

struct Route {
    const char     *uri;
    httpd_method_t  method;
    esp_err_t (*handler)(httpd_req_t *);
};

constexpr Route ROUTES[] = {
    { "/",               HTTP_GET,  handle_root            },
    { "/api/mode",       HTTP_GET,  handle_get_mode        },
    { "/api/mode",       HTTP_POST, handle_set_mode        },
    { "/api/power",      HTTP_POST, handle_set_power       },
    { "/api/brightness", HTTP_POST, handle_set_brightness  },
    { "/api/color",      HTTP_POST, handle_set_color       },
};

void log_url_banner(void) {
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    if (sta && esp_netif_get_ip_info(sta, &ip) == ESP_OK) {
        ESP_LOGI(TAG, "================================================");
        ESP_LOGI(TAG, "  Web UI:  http://" IPSTR, IP2STR(&ip.ip));
        ESP_LOGI(TAG, "================================================");
    } else {
        ESP_LOGW(TAG, "HTTP server started (could not read STA IP)");
    }
}

}  // anonymous namespace

void web_server_start(void) {
    // Matter's Chip Minimal mDNS is a separate UDP listener, so we run our
    // own mdns advertiser for volumetric.local + the _http._tcp service.
    esp_err_t mdns_err = mdns_init();
    if (mdns_err != ESP_OK && mdns_err != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "mdns_init failed: %s", esp_err_to_name(mdns_err));
        return;
    }
    ESP_ERROR_CHECK(mdns_hostname_set("volumetric"));
    ESP_ERROR_CHECK(mdns_instance_name_set("Volumetric Display"));
    mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
    ESP_LOGI(TAG, "mDNS hostname: http://volumetric.local");

    // Default stack (4 KB) overflows once Matter is also linked.
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size       = 8192;
    config.max_uri_handlers = sizeof(ROUTES) / sizeof(ROUTES[0]);

    httpd_handle_t server = nullptr;
    ESP_ERROR_CHECK(httpd_start(&server, &config));

    for (const Route &r : ROUTES) {
        httpd_uri_t u = { .uri = r.uri, .method = r.method, .handler = r.handler };
        httpd_register_uri_handler(server, &u);
    }

    log_url_banner();
}
