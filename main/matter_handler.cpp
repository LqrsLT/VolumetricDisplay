#include "matter_handler.h"
#include "modes.h"
#include "web_server.h"

#include <esp_log.h>
#include <esp_matter.h>
#include <esp_matter_console.h>

using namespace esp_matter;
using namespace esp_matter::attribute;
using namespace esp_matter::endpoint;
using namespace chip::app::Clusters;

static const char *TAG = "matter";

// Endpoint topology: one Dimmable Light (main on/off + brightness) plus one
// OnOff Plug per animation mode. Exactly one mode plug is on at any time;
// flipping a different plug switches the active animation. Google Home only
// surfaces OnOff / LevelControl / ColorControl reliably, so multiple
// endpoints is how we get named voice control per animation.

static uint16_t s_main_ep = 0;
static uint16_t s_mode_ep[NUM_MODES] = {0};

// Set while we mirror state into the attribute store, so the resulting
// callbacks don't bounce back into our atomics. Safe as a plain bool: report
// and callback both run on the CHIP thread under the stack lock.
static bool s_suppress_cb = false;

// Matter LevelControl::CurrentLevel is 1..254; g_brightness is 0..255.
static uint8_t level_to_brightness(uint8_t level) {
    return (uint8_t)((uint16_t)level * 255 / 254);
}
static uint8_t brightness_to_level(uint8_t brightness) {
    uint16_t level = (uint16_t)brightness * 254 / 255;
    if (level < 1)   level = 1;
    if (level > 254) level = 254;
    return (uint8_t)level;
}

static int mode_for_endpoint(uint16_t endpoint_id) {
    for (int i = 0; i < NUM_MODES; ++i) {
        if (s_mode_ep[i] == endpoint_id) return i;
    }
    return -1;
}

// Caller must already hold the CHIP stack lock.
static void push_onoff(uint16_t endpoint_id, bool on) {
    esp_matter_attr_val_t val = esp_matter_bool(on);
    attribute::update(endpoint_id, OnOff::Id, OnOff::Attributes::OnOff::Id, &val);
}

static void mirror_mode_endpoints(bool all_off = false) {
    int active = g_current_mode.load();
    for (int i = 0; i < NUM_MODES; ++i) {
        if (s_mode_ep[i] == 0) continue;
        push_onoff(s_mode_ep[i], !all_off && i == active);
    }
}

// ---- Matter callbacks ---------------------------------------------------------------------------

static esp_err_t app_attribute_update_cb(callback_type_t type, uint16_t endpoint_id,
                                         uint32_t cluster_id, uint32_t attribute_id,
                                         esp_matter_attr_val_t *val, void */*priv_data*/) {
    if (type != PRE_UPDATE || s_suppress_cb) return ESP_OK;

    if (endpoint_id == s_main_ep) {
        if (cluster_id == OnOff::Id && attribute_id == OnOff::Attributes::OnOff::Id) {
            g_lights_on.store(val->val.b);
            ESP_LOGI(TAG, "Main On/Off -> %d", (int)val->val.b);
            s_suppress_cb = true;
            mirror_mode_endpoints(/*all_off=*/!val->val.b);
            s_suppress_cb = false;
            state_save();
        } else if (cluster_id == LevelControl::Id &&
                   attribute_id == LevelControl::Attributes::CurrentLevel::Id) {
            g_brightness.store(level_to_brightness(val->val.u8));
            ESP_LOGI(TAG, "Level %d -> brightness %d", (int)val->val.u8, (int)g_brightness.load());
            state_save();
        }
        return ESP_OK;
    }

    int mode = mode_for_endpoint(endpoint_id);
    if (mode < 0 || cluster_id != OnOff::Id ||
        attribute_id != OnOff::Attributes::OnOff::Id) {
        return ESP_OK;
    }

    bool now_on = val->val.b;
    s_suppress_cb = true;
    if (now_on) {
        g_current_mode.store(mode);
        g_lights_on.store(true);
        push_onoff(s_main_ep, true);
        for (int i = 0; i < NUM_MODES; ++i) {
            if (i != mode && s_mode_ep[i] != 0) push_onoff(s_mode_ep[i], false);
        }
        ESP_LOGI(TAG, "Mode -> %s", MODES[mode].name);
    } else if (mode == g_current_mode.load()) {
        // Turning off the active mode is treated as lamp off — intuitive
        // "Fire is the lamp" mental model.
        g_lights_on.store(false);
        push_onoff(s_main_ep, false);
        ESP_LOGI(TAG, "Active mode %s turned off -> lamp off", MODES[mode].name);
    }
    s_suppress_cb = false;
    state_save();
    return ESP_OK;
}

static esp_err_t app_identification_cb(identification::callback_type_t type, uint16_t endpoint_id,
                                       uint8_t effect_id, uint8_t /*effect_variant*/,
                                       void * /*priv_data*/) {
    ESP_LOGI(TAG, "Identify ep=%u type=%u effect=%u", endpoint_id, (unsigned)type, effect_id);
    return ESP_OK;
}

static void app_event_cb(const ChipDeviceEvent *event, intptr_t /*arg*/) {
    using namespace chip::DeviceLayer;
    switch (event->Type) {
        case DeviceEventType::kCommissioningComplete:
            ESP_LOGI(TAG, "Commissioning complete"); break;
        case DeviceEventType::kCommissioningWindowOpened:
            ESP_LOGI(TAG, "Commissioning window opened — ready to pair in Google Home"); break;
        case DeviceEventType::kFabricRemoved:
            ESP_LOGI(TAG, "Fabric removed"); break;
        case DeviceEventType::kInterfaceIpAddressChanged:
            ESP_LOGI(TAG, "IP address changed"); break;
        default: break;
    }
}

// ---- Public API ---------------------------------------------------------------------------------

void matter_start(void) {
    node::config_t node_config;
    node_t *node = node::create(&node_config, app_attribute_update_cb, app_identification_cb);
    if (!node) {
        ESP_LOGE(TAG, "Failed to create Matter node");
        return;
    }

    dimmable_light::config_t light_cfg;
    light_cfg.on_off.on_off               = g_lights_on.load();
    light_cfg.level_control.current_level = brightness_to_level(g_brightness.load());
    light_cfg.level_control.on_level      = brightness_to_level(g_brightness.load());

    endpoint_t *main_ep = dimmable_light::create(node, &light_cfg, ENDPOINT_FLAG_NONE, nullptr);
    if (!main_ep) {
        ESP_LOGE(TAG, "Failed to create main light endpoint");
        return;
    }
    s_main_ep = endpoint::get_id(main_ep);
    ESP_LOGI(TAG, "Main light endpoint id=%u", s_main_ep);

    // Brightness changes on every slider tick — persist lazily.
    if (attribute_t *attr = attribute::get(s_main_ep, LevelControl::Id,
                                           LevelControl::Attributes::CurrentLevel::Id)) {
        attribute::set_deferred_persistence(attr);
    }

    int active_mode = g_current_mode.load();
    bool on = g_lights_on.load();
    for (int i = 0; i < NUM_MODES; ++i) {
        on_off_plug_in_unit::config_t cfg;
        cfg.on_off.on_off = (on && i == active_mode);

        endpoint_t *ep = on_off_plug_in_unit::create(node, &cfg, ENDPOINT_FLAG_NONE, nullptr);
        if (!ep) {
            ESP_LOGE(TAG, "Failed to create mode endpoint %s", MODES[i].name);
            continue;
        }
        s_mode_ep[i] = endpoint::get_id(ep);
        ESP_LOGI(TAG, "Mode endpoint %s id=%u", MODES[i].name, s_mode_ep[i]);
    }

    if (esp_err_t err = esp_matter::start(app_event_cb); err != ESP_OK) {
        ESP_LOGE(TAG, "esp_matter::start failed: %d", err);
        return;
    }

#if CONFIG_ENABLE_CHIP_SHELL
    esp_matter::console::diagnostics_register_commands();
    esp_matter::console::wifi_register_commands();
    esp_matter::console::factoryreset_register_commands();
    esp_matter::console::init();
#endif

    ESP_LOGI(TAG, "Matter started — commission via the Google Home app");
}

void matter_report_state(void) {
    if (s_main_ep == 0) return;  // WiFi never connected; Matter not started

    lock::ScopedChipStackLock lock_guard(portMAX_DELAY);
    s_suppress_cb = true;

    push_onoff(s_main_ep, g_lights_on.load());

    esp_matter_attr_val_t level = esp_matter_uint8(brightness_to_level(g_brightness.load()));
    attribute::update(s_main_ep, LevelControl::Id,
                      LevelControl::Attributes::CurrentLevel::Id, &level);

    mirror_mode_endpoints(/*all_off=*/!g_lights_on.load());

    s_suppress_cb = false;
}

uint16_t matter_endpoint_id(void) {
    return s_main_ep;
}
