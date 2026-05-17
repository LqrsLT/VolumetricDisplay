#include "matter_handler.h"
#include "modes.h"
#include "web_server.h"

#include <cmath>

#include <esp_log.h>
#include <esp_matter.h>
#include <esp_matter_console.h>

using namespace esp_matter;
using namespace esp_matter::attribute;
using namespace esp_matter::endpoint;
using namespace chip::app::Clusters;

static const char *TAG = "matter";

// Endpoint topology: one Dimmable Light (main on/off + brightness) plus one
// light per animation. Recolourable animations (Rain/Plane/Columns) are
// Extended Color Lights so Google Home exposes a color picker and accepts
// "set Rain to blue"; the rest are Dimmable Lights so "set Fire to 50%" still
// works. Exactly one mode endpoint is "on" at any time — flipping a
// different one switches the active animation.

static uint16_t s_main_ep = 0;
static uint16_t s_mode_ep[NUM_MODES] = {0};

// Set while we mirror state into the attribute store, so the resulting
// callbacks don't bounce back into our atomics. Safe as a plain bool: report
// and callback both run on the CHIP thread under the stack lock.
static bool s_suppress_cb = false;

// Google Home writes ColorControl attributes one at a time. A colour change
// over CurrentX / CurrentY needs both writes to land before we can compute
// RGB; HueSaturation works the same. Cache the partial values per endpoint.
struct PendingXY { uint16_t x, y; bool x_set, y_set; };
struct PendingHS { uint8_t  hue, sat; bool hue_set, sat_set; };
static PendingXY s_pending_xy[NUM_MODES] = {};
static PendingHS s_pending_hs[NUM_MODES] = {};

// ColorControl::ColorMode value for "CurrentX / CurrentY" (Matter spec 0x01).
static constexpr uint8_t kColorModeXY = 1;

// ---- Brightness <-> Matter LevelControl --------------------------------------------------------
// CurrentLevel is 1..254; g_brightness is 0..255.

static uint8_t level_to_brightness(uint8_t level) {
    return (uint8_t)((uint16_t)level * 255 / 254);
}
static uint8_t brightness_to_level(uint8_t brightness) {
    uint16_t level = (uint16_t)brightness * 254 / 255;
    if (level < 1)   level = 1;
    if (level > 254) level = 254;
    return (uint8_t)level;
}

// ---- CIE 1931 xyY  <->  sRGB -------------------------------------------------------------------
// Matter's CurrentX/CurrentY are uint16 = chromaticity in 0..1 mapped to 0..65535.
// We pick Y=1 (full brightness) and let the LevelControl cluster carry intensity separately.

static uint8_t srgb_gamma(float c) {
    if (c <= 0.0f) return 0;
    if (c >= 1.0f) return 255;
    float v = (c <= 0.0031308f) ? (12.92f * c) : (1.055f * powf(c, 1.0f / 2.4f) - 0.055f);
    int i = (int)(v * 255.0f + 0.5f);
    return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i));
}

static float srgb_inv_gamma(uint8_t v) {
    float c = v / 255.0f;
    return (c <= 0.04045f) ? (c / 12.92f) : powf((c + 0.055f) / 1.055f, 2.4f);
}

static uint32_t xy16_to_rgb(uint16_t x16, uint16_t y16) {
    float x = x16 / 65535.0f;
    float y = y16 / 65535.0f;
    if (y < 1e-4f) y = 1e-4f;

    // xyY (Y=1) -> XYZ
    float X = x / y;
    float Y = 1.0f;
    float Z = (1.0f - x - y) / y;

    // XYZ -> linear sRGB (D65)
    float r =  3.2404542f * X - 1.5371385f * Y - 0.4985314f * Z;
    float g = -0.9692660f * X + 1.8760108f * Y + 0.0415560f * Z;
    float b =  0.0556434f * X - 0.2040259f * Y + 1.0572252f * Z;

    // Clip negatives, normalize so the brightest channel is 1.
    if (r < 0) r = 0;
    if (g < 0) g = 0;
    if (b < 0) b = 0;
    float m = fmaxf(r, fmaxf(g, b));
    if (m > 1.0f) { r /= m; g /= m; b /= m; }

    return ((uint32_t)srgb_gamma(r) << 16) |
           ((uint32_t)srgb_gamma(g) <<  8) |
           ((uint32_t)srgb_gamma(b)      );
}

// Color temperature (mireds) -> sRGB, via Tanner Helland's approximation of
// black-body radiation. mireds = 1e6 / Kelvin; lower mireds = cooler/bluer.
static uint32_t mireds_to_rgb(uint16_t mireds) {
    if (mireds < 1) mireds = 1;
    float K = 1000000.0f / (float)mireds;
    if (K < 1000.0f)  K = 1000.0f;
    if (K > 40000.0f) K = 40000.0f;
    float T = K / 100.0f;
    float r, g, b;

    if (T <= 66.0f) {
        r = 255.0f;
    } else {
        r = 329.698727446f * powf(T - 60.0f, -0.1332047592f);
    }
    if (T <= 66.0f) {
        g = 99.4708025861f * logf(T) - 161.1195681778f;
    } else {
        g = 288.1221695283f * powf(T - 60.0f, -0.0755148492f);
    }
    if (T >= 66.0f) {
        b = 255.0f;
    } else if (T <= 19.0f) {
        b = 0.0f;
    } else {
        b = 138.5177312231f * logf(T - 10.0f) - 305.0447927307f;
    }

    auto clamp = [](float c) -> uint8_t {
        if (c < 0.0f)   return 0;
        if (c > 255.0f) return 255;
        return (uint8_t)(c + 0.5f);
    };
    return ((uint32_t)clamp(r) << 16) | ((uint32_t)clamp(g) << 8) | (uint32_t)clamp(b);
}

// HSV (Matter encoding: hue 0..254 = 0..360°, sat 0..254 = 0..1) -> sRGB.
static uint32_t hue_sat_to_rgb(uint8_t hue8, uint8_t sat8) {
    float h = (hue8 / 254.0f) * 360.0f;
    float s = sat8 / 254.0f;
    float v = 1.0f;
    float c = v * s;
    float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    float m = v - c;
    float r, g, b;
    if      (h <  60) { r = c; g = x; b = 0; }
    else if (h < 120) { r = x; g = c; b = 0; }
    else if (h < 180) { r = 0; g = c; b = x; }
    else if (h < 240) { r = 0; g = x; b = c; }
    else if (h < 300) { r = x; g = 0; b = c; }
    else              { r = c; g = 0; b = x; }
    auto to8 = [](float c) -> uint8_t { int v = (int)((c) * 255.0f + 0.5f); return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v)); };
    return ((uint32_t)to8(r + m) << 16) | ((uint32_t)to8(g + m) << 8) | (uint32_t)to8(b + m);
}

static void rgb_to_xy16(uint32_t rgb, uint16_t *x16, uint16_t *y16) {
    float r = srgb_inv_gamma((rgb >> 16) & 0xFF);
    float g = srgb_inv_gamma((rgb >>  8) & 0xFF);
    float b = srgb_inv_gamma( rgb        & 0xFF);

    float X = 0.4124564f * r + 0.3575761f * g + 0.1804375f * b;
    float Y = 0.2126729f * r + 0.7151522f * g + 0.0721750f * b;
    float Z = 0.0193339f * r + 0.1191920f * g + 0.9503041f * b;
    float sum = X + Y + Z;
    if (sum < 1e-6f) { *x16 = 0; *y16 = 0; return; }

    float x = X / sum;
    float y = Y / sum;
    int xi = (int)(x * 65535.0f + 0.5f);
    int yi = (int)(y * 65535.0f + 0.5f);
    *x16 = (uint16_t)(xi < 0 ? 0 : (xi > 65535 ? 65535 : xi));
    *y16 = (uint16_t)(yi < 0 ? 0 : (yi > 65535 ? 65535 : yi));
}

// ---- Mode endpoint helpers ---------------------------------------------------------------------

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

static void push_level(uint16_t endpoint_id, uint8_t level) {
    // CurrentLevel is a nullable uint8 in the spec; pushing plain uint8 here
    // is a type mismatch that the chip stack rejects with ESP_ERR_INVALID_ARG.
    esp_matter_attr_val_t val = esp_matter_nullable_uint8(nullable<uint8_t>(level));
    attribute::update(endpoint_id, LevelControl::Id,
                      LevelControl::Attributes::CurrentLevel::Id, &val);
}

static void push_color_xy(uint16_t endpoint_id, uint16_t x16, uint16_t y16) {
    esp_matter_attr_val_t cx = esp_matter_uint16(x16);
    esp_matter_attr_val_t cy = esp_matter_uint16(y16);
    attribute::update(endpoint_id, ColorControl::Id,
                      ColorControl::Attributes::CurrentX::Id, &cx);
    attribute::update(endpoint_id, ColorControl::Id,
                      ColorControl::Attributes::CurrentY::Id, &cy);
}

// OnOff-only mirror — safe to call from inside a PRE_UPDATE callback.
static void mirror_mode_onoff(bool all_off) {
    int active = g_current_mode.load();
    for (int i = 0; i < NUM_MODES; ++i) {
        if (s_mode_ep[i] == 0) continue;
        push_onoff(s_mode_ep[i], !all_off && i == active);
    }
}

// Full mirror (level + color too) — only safe outside attribute callbacks.
// Used by matter_report_state() and the deferred level/color sync.
static void mirror_mode_full(bool all_off) {
    int active = g_current_mode.load();
    uint8_t level = brightness_to_level(g_brightness.load());
    for (int i = 0; i < NUM_MODES; ++i) {
        if (s_mode_ep[i] == 0) continue;
        push_onoff(s_mode_ep[i], !all_off && i == active);
        push_level(s_mode_ep[i], level);
        if (MODES[i].color) {
            uint16_t x, y;
            rgb_to_xy16(MODES[i].color->load(), &x, &y);
            push_color_xy(s_mode_ep[i], x, y);
        }
    }
}

// Cross-endpoint level sync, deferred out of the PRE_UPDATE callback to
// avoid the chip stack's nested-write rejection (err 258). Runs on the CHIP
// thread under the stack lock, but outside the original write's call chain.
static void deferred_sync_level(intptr_t /*arg*/) {
    s_suppress_cb = true;
    uint8_t level = brightness_to_level(g_brightness.load());
    push_level(s_main_ep, level);
    for (int i = 0; i < NUM_MODES; ++i) {
        if (s_mode_ep[i] != 0) push_level(s_mode_ep[i], level);
    }
    s_suppress_cb = false;
}

static void schedule_level_sync() {
    chip::DeviceLayer::PlatformMgr().ScheduleWork(deferred_sync_level, 0);
}

// Same idea for colour after a CurrentX/CurrentY write — mirrors the
// committed colour back to other Matter clients (web UI mostly).
static void deferred_sync_color(intptr_t arg) {
    int mode = (int)arg;
    if (mode < 0 || mode >= NUM_MODES || !MODES[mode].color || s_mode_ep[mode] == 0) return;
    uint16_t x, y;
    rgb_to_xy16(MODES[mode].color->load(), &x, &y);
    s_suppress_cb = true;
    push_color_xy(s_mode_ep[mode], x, y);
    s_suppress_cb = false;
}

static void schedule_color_sync(int mode) {
    chip::DeviceLayer::PlatformMgr().ScheduleWork(deferred_sync_color, (intptr_t)mode);
}

// ---- Matter callbacks --------------------------------------------------------------------------

static esp_err_t app_attribute_update_cb(callback_type_t type, uint16_t endpoint_id,
                                         uint32_t cluster_id, uint32_t attribute_id,
                                         esp_matter_attr_val_t *val, void * /*priv_data*/) {
    if (type != PRE_UPDATE || s_suppress_cb) return ESP_OK;

    // ---- Main endpoint: on/off + brightness ----
    if (endpoint_id == s_main_ep) {
        if (cluster_id == OnOff::Id && attribute_id == OnOff::Attributes::OnOff::Id) {
            g_lights_on.store(val->val.b);
            ESP_LOGI(TAG, "Main On/Off -> %d", (int)val->val.b);
            s_suppress_cb = true;
            mirror_mode_onoff(/*all_off=*/!val->val.b);
            s_suppress_cb = false;
            state_save();
        } else if (cluster_id == LevelControl::Id &&
                   attribute_id == LevelControl::Attributes::CurrentLevel::Id) {
            g_brightness.store(level_to_brightness(val->val.u8));
            ESP_LOGI(TAG, "Level %d -> brightness %d", (int)val->val.u8, (int)g_brightness.load());
            state_save();
            schedule_level_sync();
        }
        return ESP_OK;
    }

    // ---- Mode endpoints ----
    int mode = mode_for_endpoint(endpoint_id);
    if (mode < 0) return ESP_OK;

    if (cluster_id == OnOff::Id && attribute_id == OnOff::Attributes::OnOff::Id) {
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
    } else if (cluster_id == LevelControl::Id &&
               attribute_id == LevelControl::Attributes::CurrentLevel::Id) {
        // All scenes share the global brightness. Cross-mirror is scheduled
        // outside this callback so the chip stack doesn't reject the nested
        // attribute writes (err 258).
        g_brightness.store(level_to_brightness(val->val.u8));
        ESP_LOGI(TAG, "%s level %d -> brightness %d",
                 MODES[mode].name, (int)val->val.u8, (int)g_brightness.load());
        state_save();
        schedule_level_sync();
    } else if (cluster_id == ColorControl::Id) {
        // Google Home picks one of three colour encodings depending on the
        // command and the device's advertised features:
        //   - CurrentX / CurrentY (XY feature)         — most arbitrary colours
        //   - CurrentHue / CurrentSaturation (HS feat) — voice "set X to blue"
        //   - ColorTemperatureMireds (CT feature)      — warmth slider
        // Handle all three.
        if (!MODES[mode].color) return ESP_OK;
        uint32_t rgb = MODES[mode].color->load();
        bool changed = false;
        PendingXY &pxy = s_pending_xy[mode];
        PendingHS &phs = s_pending_hs[mode];
        if (attribute_id == ColorControl::Attributes::CurrentX::Id) {
            pxy.x = val->val.u16; pxy.x_set = true;
            if (pxy.y_set) { rgb = xy16_to_rgb(pxy.x, pxy.y); pxy.x_set = pxy.y_set = false; changed = true; }
        } else if (attribute_id == ColorControl::Attributes::CurrentY::Id) {
            pxy.y = val->val.u16; pxy.y_set = true;
            if (pxy.x_set) { rgb = xy16_to_rgb(pxy.x, pxy.y); pxy.x_set = pxy.y_set = false; changed = true; }
        } else if (attribute_id == ColorControl::Attributes::CurrentHue::Id) {
            phs.hue = val->val.u8; phs.hue_set = true;
            rgb = hue_sat_to_rgb(phs.hue, phs.sat_set ? phs.sat : 254);
            changed = true;
        } else if (attribute_id == ColorControl::Attributes::CurrentSaturation::Id) {
            phs.sat = val->val.u8; phs.sat_set = true;
            rgb = hue_sat_to_rgb(phs.hue_set ? phs.hue : 0, phs.sat);
            changed = true;
        } else if (attribute_id == ColorControl::Attributes::ColorTemperatureMireds::Id) {
            rgb = mireds_to_rgb(val->val.u16);
            changed = true;
        }

        if (changed) {
            MODES[mode].color->store(rgb);
            ESP_LOGI(TAG, "%s colour -> #%06lx", MODES[mode].name, (unsigned long)rgb);
            state_save();
            schedule_color_sync(mode);
        }
    }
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

// ---- Endpoint creation -------------------------------------------------------------------------

static endpoint_t *create_color_mode_endpoint(node_t *node, int mode, bool on, uint8_t level) {
    extended_color_light::config_t cfg;
    cfg.on_off.on_off                     = on;
    cfg.level_control.current_level       = level;
    cfg.level_control.on_level            = nullable<uint8_t>();
    cfg.color_control.color_mode          = kColorModeXY;
    cfg.color_control.enhanced_color_mode = kColorModeXY;
    uint16_t x, y;
    rgb_to_xy16(MODES[mode].color->load(), &x, &y);
    cfg.color_control_xy.current_x = x;
    cfg.color_control_xy.current_y = y;

    endpoint_t *ep = extended_color_light::create(node, &cfg, ENDPOINT_FLAG_NONE, nullptr);
    if (!ep) return nullptr;

    // Default extended_color_light only advertises XY + CT. Google Home's
    // voice colour ("set X to blue") tends to need HueSaturation too, so add
    // it explicitly.
    if (cluster_t *cc = cluster::get(endpoint::get_id(ep), ColorControl::Id)) {
        cluster::color_control::feature::hue_saturation::config_t hs;
        cluster::color_control::feature::hue_saturation::add(cc, &hs);
    }
    return ep;
}

static endpoint_t *create_plain_mode_endpoint(node_t *node, bool on, uint8_t level) {
    dimmable_light::config_t cfg;
    cfg.on_off.on_off               = on;
    cfg.level_control.current_level = level;
    cfg.level_control.on_level      = nullable<uint8_t>();
    return dimmable_light::create(node, &cfg, ENDPOINT_FLAG_NONE, nullptr);
}

// ---- Public API --------------------------------------------------------------------------------

void matter_start(void) {
    node::config_t node_config;
    node_t *node = node::create(&node_config, app_attribute_update_cb, app_identification_cb);
    if (!node) {
        ESP_LOGE(TAG, "Failed to create Matter node");
        return;
    }

    uint8_t level = brightness_to_level(g_brightness.load());

    dimmable_light::config_t light_cfg;
    light_cfg.on_off.on_off               = g_lights_on.load();
    light_cfg.level_control.current_level = level;
    // Null OnLevel — otherwise CurrentLevel snaps back to this value every
    // time OnOff transitions 0->1, which makes switching scenes look like a
    // brightness reset.
    light_cfg.level_control.on_level      = nullable<uint8_t>();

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
        bool ep_on = (on && i == active_mode);
        endpoint_t *ep = MODES[i].color
            ? create_color_mode_endpoint(node, i, ep_on, level)
            : create_plain_mode_endpoint(node, ep_on, level);
        if (!ep) {
            ESP_LOGE(TAG, "Failed to create mode endpoint %s", MODES[i].name);
            continue;
        }
        s_mode_ep[i] = endpoint::get_id(ep);
        ESP_LOGI(TAG, "Mode endpoint %s id=%u (%s)",
                 MODES[i].name, s_mode_ep[i],
                 MODES[i].color ? "color" : "dimmable");

        // Brightness also rapid-fires on this endpoint — defer its persistence.
        if (attribute_t *attr = attribute::get(s_mode_ep[i], LevelControl::Id,
                                               LevelControl::Attributes::CurrentLevel::Id)) {
            attribute::set_deferred_persistence(attr);
        }
        if (MODES[i].color) {
            if (attribute_t *attr = attribute::get(s_mode_ep[i], ColorControl::Id,
                                                   ColorControl::Attributes::CurrentX::Id)) {
                attribute::set_deferred_persistence(attr);
            }
            if (attribute_t *attr = attribute::get(s_mode_ep[i], ColorControl::Id,
                                                   ColorControl::Attributes::CurrentY::Id)) {
                attribute::set_deferred_persistence(attr);
            }
        }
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
    push_level(s_main_ep, brightness_to_level(g_brightness.load()));
    mirror_mode_full(/*all_off=*/!g_lights_on.load());

    s_suppress_cb = false;
}

uint16_t matter_endpoint_id(void) {
    return s_main_ep;
}
