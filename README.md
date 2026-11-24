# Simon

Native **Apple HomeKit** firmware for **Mitsubishi Electric** split aircons, running on an
**M5Stack NanoC6** (ESP32-C6) plugged into the indoor unit's **CN105** port.

No cloud, no Home Assistant, no bridge: the NanoC6 pairs directly with the Home app.

- Two-way control: changes made with the IR remote show up in Apple Home within seconds
- Real room temperature and compressor state (Heating / Cooling / Idle) from the unit
- Built-in setup Wi-Fi, a per-device random HomeKit code and QR code
- Local web page at `http://simon-xxxx.local` with controls, status and the pairing QR
- Firmware updates over Wi-Fi (web page or `curl`), plus a browser-based USB installer
- JSON API for scripts and automations

## What shows up in Apple Home

One **Air Conditioner** accessory, made of:

| Home app control | Mitsubishi setting |
|---|---|
| On / Off | Power (in Heat / Cool / Auto) |
| Auto · Heat · Cool | Mode |
| Target temperature (16–31 °C, 0.5° steps if the unit supports it) | Setpoint |
| Fan speed 1–5 | Quiet, 1, 2, 3, 4 |
| Oscillate | Vane swing (off = vane Auto) |
| Switch **Dry Mode** | Mode Dry |
| Switch **Fan Only** | Mode Fan |
| Switch **Auto Fan** | Fan Auto |

## Hardware

| Part | Notes |
|---|---|
| M5Stack NanoC6 | ESP32-C6, Wi-Fi 6 2.4 GHz |
| JST **PAP-05V-S** housing + SPHD-002T-P0.5 crimps | Fits CN105. Or reuse the crimped ends of a Grove cable |
| Grove cable (4-pin) | One end into the NanoC6 |
| *Recommended:* bidirectional 3.3 V ⇄ 5 V level shifter (BSS138 type) | CN105 data is 5 V; ESP32 pins are 3.3 V |

First check that your indoor unit has a CN105 header. Most Mitsubishi units with a
Wi-Fi adapter option (MAC-567IF, MAC-577IF, Kumo/MELCloud) do. CN105 can only take one device,
so this replaces the official Wi-Fi adapter.

### Wiring

```
 CN105 (indoor unit)                     NanoC6 Grove port
 ───────────────────                     ─────────────────
 1  12V  ─── leave unconnected ───
 2  GND  ─────────────────────────────── Black  GND
 3  5V   ─────────────────────────────── Red    5V
 4  TX   ──[HV1  level  LV1]──────────── Yellow GPIO2  (ESP RX)
 5  RX   ──[HV2 shifter LV2]──────────── White  GPIO1  (ESP TX)
             HV = 5V, LV = 3V3 (NanoC6 3V3 pad), GND common
```

Many people wire the NanoC6 directly to CN105 without a shifter and it works, but that runs the
ESP32 above its rated input voltage. The shifter is the safe option. The firmware turns on the
internal pull-up on RX, which fixes the common "no reply / NOT CONNECTED" problem.

> ⚠️ **Turn the aircon off at the breaker** before opening the indoor unit. Never connect
> USB and CN105 at the same time. Use at your own risk: this is an unofficial,
> reverse-engineered protocol and may affect your warranty.

## Build & flash

Requires [PlatformIO](https://platformio.org/) (`pip install platformio`).

```bash
pio run                     # build
pio run -t upload           # flash over USB-C
pio device monitor          # serial log / HomeSpan CLI
```

Each build also writes:
- `web/simon-factory.bin`: the full image, flashed at offset `0x0`
- `web/simon-ota.bin`: the app only, for updates over Wi-Fi

**Browser installer:** host the `web/` folder on any HTTPS site (for example GitHub Pages), open it in
Chrome, Edge or Brave, and click **Install**. It uses ESP Web Tools and Web Serial.

If the NanoC6 doesn't show up as a serial port, hold its button while plugging in USB.

## Setup

1. Power the flashed NanoC6 over USB (or CN105). The LED blinks while it waits for Wi-Fi.
2. Join the Wi-Fi network **`Simon-XXXX`**, password **`simonhome`**. A setup page opens
   (or browse to `http://192.168.4.1`).
3. Enter your **2.4 GHz** Wi-Fi name and password. **Leave "Setup Code" blank**, because the device
   already generated its own random code.
4. Open **`http://simon-xxxx.local`** (same 4 characters as the setup Wi-Fi).
   The page shows the HomeKit code and QR code.
5. Install it on CN105 (breaker off!).
6. Home app → **+** → **Add Accessory** → scan the QR (or *More options* → enter the code) →
   accept the "Uncertified Accessory" notice.

An Apple Home hub (HomePod or Apple TV) is needed for remote access and automations.

**Button:** HomeSpan's control button is on GPIO9. Hold it to open the
HomeSpan command menu: re-enter setup Wi-Fi, unpair, or factory reset.

## HomeKit setup code

Apple requires an 8-digit setup code to pair any HomeKit accessory. There are two options:

- **Random per device** (default). Each device makes its own code on first boot. The code is shown on its web page.
- **The same code on every device.** Set it in `src/Config.h`:

  ```c
  #define FIXED_SETUP_CODE "20481937"
  ```

  Rebuild and flash. A device that already has a different code switches to the new one on its next boot.
  Trivial codes such as `12345678` or `11111111` are not allowed.

The code is only used while adding the device to Apple Home. After pairing, the device refuses new pairings until
it is removed from Home. The web page also asks for the code before firmware updates and resets.

## Web API

```bash
curl http://simon-xxxx.local/api/state
curl -X POST http://simon-xxxx.local/api/set -d power=on -d mode=cool -d temp=24 -d fan=auto
curl -X POST http://simon-xxxx.local/api/set -d vane=swing
curl -X POST http://simon-xxxx.local/api/set -d remote_temp=22.5   # external sensor; "off" to revert
curl http://simon-xxxx.local/api/log                                 # last CN105 packets (hex)
```

| Field | Values |
|---|---|
| `power` | `on`, `off` |
| `mode` | `heat`, `cool`, `auto`, `dry`, `fan` |
| `temp` | 16 – 31 |
| `fan` | `auto`, `quiet`, `1`, `2`, `3`, `4` |
| `vane` | `auto`, `1` – `5`, `swing` |

Maintenance actions need the 8-digit setup code:

```bash
# firmware update over Wi-Fi
curl -F code=12345678 -F firmware=@web/simon-ota.bin http://simon-xxxx.local/update
# restart | unpair | wifi-reset | factory-reset
curl -X POST http://simon-xxxx.local/api/system -d action=restart -d code=12345678
```

## Project layout

```
src/CN105.*      CN105 protocol driver (non-blocking, debounced, optimistic updates)
src/Accessory.h  HomeKit services <-> aircon state mapping (HomeSpan)
src/WebUI.*      JSON API, OTA upload
src/index_html.h The web page (HTML/CSS/JS)
src/main.cpp     Setup: Wi-Fi AP, setup code, HomeKit accessory
src/Config.h     Pins and constants
web/             Browser installer (ESP Web Tools) + built binaries
test/host/       PC unit tests for the CN105 driver with a simulated indoor unit
```

Run the driver tests on a PC:

```bash
g++ -std=c++17 -Itest/host -o cn105test test/host/test.cpp src/CN105.cpp && ./cn105test
```

## Troubleshooting

| Symptom | Fix |
|---|---|
| Web page shows "Not connected to the indoor unit" | Check TX/RX aren't swapped, the unit has mains power, and CN105 isn't used by another adapter. Check `/api/log` for RX lines. |
| `rx_errors` keeps rising | Noise or wrong voltage levels. Add the level shifter and keep the wires short. |
| Home app says "No Response" | Check `simon-xxxx.local` loads. Check 2.4 GHz Wi-Fi coverage at the unit. |
| Lost the setup code | It's on the web page. Or use Factory reset, which keeps the code. |
| Brown-outs or reboots on CN105 | Some units supply little 5 V current. Power from CN105 pin 1 (12 V) through a small 5 V buck converter instead. |

## Credits

The CN105 protocol was reverse-engineered by the [SwiCago/HeatPump](https://github.com/SwiCago/HeatPump)
community and refined in [echavet/MitsubishiCN105ESPHome](https://github.com/echavet/MitsubishiCN105ESPHome).
HomeKit support is provided by [HomeSpan](https://github.com/HomeSpan/HomeSpan).
