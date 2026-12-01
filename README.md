# Volumetric Display

A 3D LED display: 400 WS2812 LEDs arranged as an **8 × 10 × 5 grid of voxels** inside a
frame, driven by an **ESP32-S3**. It runs seven animated 3D simulations and is controlled
from **Google Home over Matter** or from a small web page on the local network.

More of my projects are on [larstokkie.com](https://larstokkie.com).

<!-- video: the display in the dark -->
https://github.com/user-attachments/assets/66984ec4-a24d-407f-8a52-7550b973e7b9

<!-- video: the same run with the lights on -->
https://github.com/user-attachments/assets/44a23936-78e0-4c2f-84ec-19a55c69c799

Both clips run the same sequence: off, then Fire, then Aurora, then off.

## Animations

| Mode | What it does |
|---|---|
| Aurora | two rippling curtains of light drifting from green through cyan to purple |
| Rain | drops falling through the grid, in a colour you pick |
| Fire | flames rising from every cell of the base |
| Lava | slow blobs rising and sinking, like a lava lamp |
| Plane | a plane of light sweeping through the volume, colour of your choice |
| Columns | columns lighting up one at a time, colour of your choice |
| Flame | one wandering light source that throws moving shadows |

Each simulation only works in `(x, y, z)`. `main/display.cpp` maps that onto the strip,
which runs as a spiral in x-y and alternates direction up each column. The mode, power
and brightness are saved to flash and restored on boot.

## Control

### Google Home (Matter)

The display joins Google Home as one Matter device with eight endpoints:

| Endpoint | Type | What it does |
|---|---|---|
| 1 | Dimmable Light | the display: on / off and brightness |
| 2–8 | one per animation | Aurora, Rain, Fire, Lava, Plane, Columns, Flame |

Google Home has no UI for Matter's mode-select clusters, so every animation is its own
switch. Turning one on makes it the active animation and turns the others off, and turning
the active one off turns the display off. Rain, Plane and Columns are colour lights, so
"set Rain to blue" works by voice. Rename the endpoints in the Google Home app to taste.

Matter runs on the local network, with no cloud account. Google Home and the web page stay
in sync.

### Web page and API

On the same network the display serves a control page at `/` and a small JSON API:

| Endpoint | Method | Body | Does |
|---|---|---|---|
| `/api/mode` | GET | | `{"mode":N,"on":0\|1}` |
| `/api/mode` | POST | `{"mode":N}` | switch animation, 0–6 in the table order above |
| `/api/power` | POST | `{"on":true\|false}` | on / off |
| `/api/brightness` | POST | `{"value":0-255}` | brightness |
| `/api/color` | POST | `{"mode":N,"rgb":"#rrggbb"}` | colour of a recolourable animation |

It also announces itself over mDNS as `volumetric.local`.

## Hardware

| | |
|---|---|
| MCU | ESP32-S3, 16 MB flash, 8 MB PSRAM |
| LEDs | 400 × WS2812 in an 8 × 10 × 5 grid |
| LED data | GPIO 1, driven by the RMT peripheral through `espressif/led_strip` |

## Build and flash

Matter needs [esp-matter](https://github.com/espressif/esp-matter) and **ESP-IDF 5.5.4**
specifically, since newer IDF versions aren't supported by esp-matter yet.

One-time setup:

```sh
git clone -b v5.5.4 --depth 1 --recursive \
    https://github.com/espressif/esp-idf.git ~/esp-idf-v5.5.4
~/esp-idf-v5.5.4/install.sh esp32s3

git clone --recursive https://github.com/espressif/esp-matter.git ~/esp-matter
cd ~/esp-matter && ./install.sh
```

Wi-Fi credentials are compiled in: `idf.py menuconfig` → **Volumetric Display** → *WiFi
SSID* and *WiFi Password*. The ESP32-S3 is 2.4 GHz only, so a 5 GHz network will not
connect.

Build and flash, with both `export.sh` scripts sourced in every new shell:

```sh
source ~/esp-idf-v5.5.4/export.sh
source ~/esp-matter/export.sh
idf.py set-target esp32s3     # once
idf.py -p /dev/ttyACM0 flash monitor
```

### Pairing

The build uses esp-matter's test setup parameters, so the pairing code is fixed:
`34970112332` (QR string `MT:Y.K9042C00KA0648G00`).

In the Google Home app: **+ → Set up device → New device**, pick your home, then choose
**Set up without QR code** and enter the code. Google Home warns that the device is
uncertified, which is expected for a test certificate. The pairing window is open for
about 15 minutes after each boot, so power-cycle the board to reopen it.

## Layout

```
main/
  main.cpp            entry point, LED setup, render loop
  display.cpp/.h      voxel grid to LED strip mapping
  modes.h             the animation list, shared by Matter and the web page
  matter_handler.*    Matter endpoints and Google Home sync
  web_server.cpp/.h   HTTP API, mDNS, state saved to flash
  wifi_manager.cpp/.h Wi-Fi station connection
  simulations/        the seven animations
partitions.csv        partition table with room for Matter
sdkconfig.defaults    project and Matter configuration
```
