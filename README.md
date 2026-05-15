# Volumetric Display

A 3D volumetric LED display driven by an **ESP32-S3**. 400 WS2812 (NeoPixel)
LEDs are arranged as an **8 × 10 × 5 voxel grid** and run a set of animated 3D
simulations. The display is controlled over WiFi — from a built-in web page,
and (on the `feat/matter-google-home` branch) from **Google Home** via Matter.

## Hardware

| | |
|---|---|
| MCU | ESP32-S3 (16 MB flash, 8 MB PSRAM) |
| LEDs | 400 × WS2812, wired as a clockwise spiral, 8×10×5 grid |
| LED data pin | GPIO 1 |
| LED driver | RMT peripheral via `espressif/led_strip` |

The strip routing (spiral in X-Y, alternating Z per column) is handled in
`main/display.cpp` — simulations only ever work in `(x, y, z)` coordinates.

## Animations

Six simulations, selectable at runtime: **Aurora, Rain, Fire, Lava, Plane,
Columns** (`main/simulations/`). The current mode, on/off state and brightness
are persisted to NVS and restored on boot.

## Control

### Web UI
When connected to WiFi the device serves a small control page and a JSON API,
and announces itself over mDNS as **`volumetric.local`**:

| Endpoint | Method | Body | Purpose |
|---|---|---|---|
| `/` | GET | – | Control page |
| `/api/mode` | GET | – | `{"mode":N,"on":0\|1}` |
| `/api/mode` | POST | `{"mode":N}` | Set animation (0–5) |
| `/api/power` | POST | `{"on":true\|false}` | On / off |

### Google Home (Matter) — `feat/matter-google-home` branch
The device exposes itself as **seven Matter endpoints** so each animation gets
its own voice-addressable target (Google Home has no UI for the Mode Select /
Scenes clusters, so a single endpoint can't expose named modes cleanly):

- **Main light** (Dimmable Light) — power + brightness
- **Aurora / Rain / Fire / Lava / Plane / Columns** (OnOff plugs) — one per
  animation. Turning one on switches the active animation and turns the others
  off; turning the active one off turns the lamp off. Rename them in the
  Google Home app to taste.

Matter runs locally — no cloud account. Changes from Google Home and the web UI
stay in sync.

#### Commissioning (no QR code)

The build uses esp-matter's **test setup parameters**
(`CONFIG_ENABLE_TEST_SETUP_PARAMS=y`), so the pairing code is fixed:

- **Manual pairing code:** `34970112332`
- **QR string (if you want to generate one):** `MT:Y.K9042C00KA0648G00`

In the Google Home app: **`+` → Set up device → New device →** pick your home,
then tap **"Setup without QR code"** (or the `⋯` menu → *Set up device
manually*) and enter the code above. Google Home will show an "uncertified
device" warning — that's the test device certificate, accept it. The
commissioning window is open for ~15 min after each boot; power-cycle the
board to reopen it.

## Building & flashing

### Configure WiFi

WiFi credentials are compiled in. Set them with `idf.py menuconfig` →
**Volumetric Display** → *WiFi SSID* / *WiFi Password*, or edit `sdkconfig`
directly (`CONFIG_WIFI_SSID`, `CONFIG_WIFI_PASSWORD`). The ESP32-S3 is
**2.4 GHz only** — a 5 GHz SSID will not connect.

### `master` branch (web control only)

Standard ESP-IDF project:

```sh
source <esp-idf>/export.sh
idf.py set-target esp32s3
idf.py -p /dev/ttyACM0 flash monitor
```

### `feat/matter-google-home` branch (adds Matter / Google Home)

Matter needs the **esp-matter** SDK and **ESP-IDF v5.5.4** specifically
(newer IDF major versions are not supported by the current esp-matter).

One-time SDK setup:

```sh
git clone -b v5.5.4 --depth 1 --recursive \
    https://github.com/espressif/esp-idf.git ~/esp-idf-v5.5.4
~/esp-idf-v5.5.4/install.sh esp32s3

git clone --recursive https://github.com/espressif/esp-matter.git ~/esp-matter
cd ~/esp-matter && ./install.sh
```

Build & flash (both `export.sh` scripts must be sourced every shell):

```sh
source ~/esp-idf-v5.5.4/export.sh
source ~/esp-matter/export.sh
cd VolumetricDisplay
idf.py set-target esp32s3
idf.py -p /dev/ttyACM0 flash monitor
```

For pairing instructions and the fixed test pairing code, see
[Commissioning (no QR code)](#commissioning-no-qr-code) above.

## Project layout

```
main/
  main.cpp            app entry point, LED setup, render loop
  display.cpp/.h      voxel grid -> LED strip mapping
  wifi_manager.cpp/.h WiFi station connection
  web_server.cpp/.h   HTTP API + mDNS, shared state, NVS persistence
  matter_handler.*    Matter endpoint + Google Home integration (Matter branch)
  simulations/        the six animations
CMakeLists.txt        top-level build (wires in esp-matter on the Matter branch)
partitions.csv        custom partition table (Matter branch)
sdkconfig.defaults    project + Matter build configuration
```
34970112332