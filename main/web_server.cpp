#include "web_server.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "mdns.h"
#include "nvs.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <cstdlib>

static const char *TAG = "web";

std::atomic<int>     g_current_mode{0};
std::atomic<bool>    g_lights_on{true};
std::atomic<uint8_t> g_brightness{255};

static constexpr int NUM_MODES = 6;

void state_save(void) {
    nvs_handle_t h;
    if (nvs_open("vdisp", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_i8(h, "mode", (int8_t)g_current_mode.load());
        nvs_set_u8(h, "on",   g_lights_on.load() ? 1u : 0u);
        nvs_set_u8(h, "bri",  g_brightness.load());
        nvs_commit(h);
        nvs_close(h);
    }
}

void state_load(void) {
    nvs_handle_t h;
    if (nvs_open("vdisp", NVS_READONLY, &h) == ESP_OK) {
        int8_t mode = 0;
        uint8_t on  = 1;
        uint8_t bri = 255;
        nvs_get_i8(h, "mode", &mode);
        nvs_get_u8(h, "on",   &on);
        nvs_get_u8(h, "bri",  &bri);
        nvs_close(h);
        if (mode >= 0 && mode < NUM_MODES) g_current_mode.store(mode);
        g_lights_on.store(on != 0);
        g_brightness.store(bri);
        ESP_LOGI("state", "Loaded state: mode=%d on=%d bri=%d", (int)mode, (int)on, (int)bri);
    }
}

// Embedded UI — %d is replaced with the current mode index at request time.
static const char *HTML_FMT = R"html(<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Volumetric Display</title>
<style>
body{font-family:sans-serif;max-width:360px;margin:40px auto;padding:16px;background:#111;color:#eee}
h1{font-size:1.3em;margin-bottom:20px}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:10px}
button{padding:16px;border:2px solid #444;background:#1a1a1a;color:#ddd;border-radius:8px;font-size:.95em;cursor:pointer;transition:border .15s}
button:hover{border-color:#888}
button.on{background:#1a1a4a;border-color:#55f;color:#fff}
#power{grid-column:1/-1;border-color:#633}
#power.on{background:#3a1a1a;border-color:#f55;color:#fff}
</style>
</head>
<body>
<h1>Volumetric Display</h1>
<div class="grid">
<button id="power" onclick="togglePower()">Off</button>
<button id="m0" onclick="set(0)">Aurora</button>
<button id="m1" onclick="set(1)">Rain</button>
<button id="m2" onclick="set(2)">Fire</button>
<button id="m3" onclick="set(3)">Lava</button>
<button id="m4" onclick="set(4)">Plane</button>
<button id="m5" onclick="set(5)">Columns</button>
</div>
<script>
var cur=%d, lit=%d;
function applyState(){
  document.querySelectorAll('[id^=m]').forEach(b=>b.classList.remove('on'));
  if(lit){ document.getElementById('m'+cur).classList.add('on'); }
  var pb=document.getElementById('power');
  pb.textContent=lit?'Off':'On';
  pb.classList.toggle('on',!lit);
}
applyState();
function set(n){
  fetch('/api/mode',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({mode:n})})
  .then(r=>r.json()).then(d=>{ cur=d.mode; lit=d.on; applyState(); });
}
function togglePower(){
  fetch('/api/power',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({on:!lit})})
  .then(r=>r.json()).then(d=>{ lit=d.on; applyState(); });
}
</script>
</body>
</html>)html";

static esp_err_t handle_root(httpd_req_t *req) {
    char buf[2048];
    snprintf(buf, sizeof(buf), HTML_FMT, g_current_mode.load(), g_lights_on.load() ? 1 : 0);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t handle_get_mode(httpd_req_t *req) {
    char buf[48];
    snprintf(buf, sizeof(buf), "{\"mode\":%d,\"on\":%d}", g_current_mode.load(), g_lights_on.load() ? 1 : 0);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, buf, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t handle_set_power(httpd_req_t *req) {
    char body[32] = {};
    int remaining = req->content_len < (int)sizeof(body) - 1 ? req->content_len : (int)sizeof(body) - 1;
    int received = 0;
    while (received < remaining) {
        int ret = httpd_req_recv(req, body + received, remaining - received);
        if (ret <= 0) break;
        received += ret;
    }
    body[received] = '\0';

    // Parse {"on":true} or {"on":false}
    const char *p = strstr(body, "\"on\"");
    if (p) {
        p += 4;
        while (*p == ':' || *p == ' ') p++;
        g_lights_on.store(*p == 't');
        state_save();
    }

    char resp[32];
    snprintf(resp, sizeof(resp), "{\"on\":%d}", g_lights_on.load() ? 1 : 0);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t handle_set_mode(httpd_req_t *req) {
    char body[64] = {};
    int received = 0;
    int remaining = req->content_len < (int)sizeof(body) - 1 ? req->content_len : (int)sizeof(body) - 1;
    while (received < remaining) {
        int ret = httpd_req_recv(req, body + received, remaining - received);
        if (ret <= 0) break;
        received += ret;
    }
    body[received] = '\0';

    // Parse {"mode":N} — find the value after "mode":
    const char *p = strstr(body, "\"mode\"");
    if (p) {
        p += 6;
        while (*p == ':' || *p == ' ') p++;
        int mode = atoi(p);
        if (mode >= 0 && mode < NUM_MODES) {
            g_current_mode.store(mode);
            state_save();
        }
    }

    char resp[48];
    snprintf(resp, sizeof(resp), "{\"mode\":%d,\"on\":%d}", g_current_mode.load(), g_lights_on.load() ? 1 : 0);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, resp, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

void web_server_start(void) {
    // mDNS
    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set("volumetric"));
    ESP_ERROR_CHECK(mdns_instance_name_set("Volumetric Display"));
    mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
    ESP_LOGI(TAG, "mDNS hostname: http://volumetric.local");

    // HTTP server
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    httpd_handle_t server = nullptr;
    ESP_ERROR_CHECK(httpd_start(&server, &config));

    httpd_uri_t root_uri = {
        .uri     = "/",
        .method  = HTTP_GET,
        .handler = handle_root,
    };
    httpd_uri_t get_mode_uri = {
        .uri     = "/api/mode",
        .method  = HTTP_GET,
        .handler = handle_get_mode,
    };
    httpd_uri_t set_mode_uri = {
        .uri     = "/api/mode",
        .method  = HTTP_POST,
        .handler = handle_set_mode,
    };
    httpd_uri_t set_power_uri = {
        .uri     = "/api/power",
        .method  = HTTP_POST,
        .handler = handle_set_power,
    };
    httpd_register_uri_handler(server, &root_uri);
    httpd_register_uri_handler(server, &get_mode_uri);
    httpd_register_uri_handler(server, &set_mode_uri);
    httpd_register_uri_handler(server, &set_power_uri);

    ESP_LOGI(TAG, "HTTP server started");
}
