#pragma once
#include <cstdint>

// Matter integration for the Volumetric Display.
//
// Topology (Google Home only renders OnOff/Level/Color clusters reliably):
//   ep 1   Dimmable Light       on/off + brightness  <-> g_lights_on, g_brightness
//   ep 2-7 OnOff Plug-In Unit   one per animation    <-> g_current_mode
//
// Exactly one mode endpoint is "on" — flipping a different one switches
// animations and turns the previous one off.
//
// WiFi is owned by wifi_manager; Matter runs on the already-connected STA
// interface and only performs BLE commissioning.

// Initialise and start the Matter stack, creating the light endpoint.
// Call AFTER wifi_init() + state_load() + WiFi is connected, so the endpoint
// boots reflecting the persisted on/off, brightness and mode values.
void matter_start(void);

// Push the current g_lights_on / g_brightness / g_current_mode values into
// the Matter attribute store so controllers (Google Home) reflect changes
// made through the local web UI. Safe to call from the HTTP server task.
void matter_report_state(void);

// Endpoint id of the light (0 until matter_start() has run).
uint16_t matter_endpoint_id(void);
