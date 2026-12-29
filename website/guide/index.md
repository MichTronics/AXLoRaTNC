# Getting started

## Supported hardware

| Board | MCU | Radio | Build env | Status | BLE support |
|---|---|---|---|---|---|
| ESP32 DevKit V1 + EBYTE E22 | ESP32 | SX1262 | `devkitv1_e22` | ✅ tested | Excluded: RAM limit |
| Heltec WiFi LoRa 32 V3 | ESP32-S3 | SX1262 | `heltec_v3` | ✅ tested | Included; BLE untested |
| Heltec WiFi LoRa 32 V4 OLED (868/915 MHz) | ESP32-S3R2 | SX1262 + PA | `heltec_v4` | ✅ tested | Included; BLE tested |
| Heltec WiFi LoRa 32 V3.2 | ESP32-S3 | SX1262 | `HTIT-WB32LAF` | ✅ tested | Included; BLE untested |
| TTGO T-Beam | ESP32 | SX1276 | `tbeam` | ⚠ not tested | Excluded: RAM limit |
| LilyGo T3 LoRa32 V1.6.1 | ESP32 | SX1276 | `lilygo_t3_v161` | ✅ tested | Excluded: RAM limit |
| LILYGO T-Beam SUPREME 433MHz | ESP32-S3 | SX1262 | `tbeam_supreme_433` | ⚠ not tested | Included; BLE untested |
| BQ Station G2 | ESP32-S3 | SX1262 | `station_g2` | ✅ tested | Included; BLE untested |
| RAK3112 WisBlock | ESP32-S3 | SX1262 | `rak3112` | ⚠ experimental; dummy-load TX tested | Included; BLE untested |
| [Seeed SenseCAP Solar](#install-on-sensecap-solar) | nRF52840 | SX1262 | `sensecap_solar` | ⚠ experimental digipeater | Excluded: relay only |

BLE KISS is off by default and excluded from all relay builds. The RAM limit
refers to the current BLE stack's static memory use, not hardware capability.
See [Bluetooth Low Energy KISS](/guide/kiss#bluetooth-low-energy-kiss).

For the **Heltec V4 OLED**, select the 868/915 MHz ESP32-S3R2 board. The TFT and R8 models require different firmware.
Build with `pio run -e heltec_v4` or `pio run -e heltec_v4_relay` and add `-t upload` to flash.
Open the USB console at 115200 baud and use `radio` to check the settings.
The default frequency is 869.4625 MHz. The displayed power is the SX1262 drive level (default 10 dBm) before amplification.

For Station G2, `radio power` is the SX1262 drive level, **not** the amplified output. The 7 dBm default produces approximately 27 dBm at 915 MHz or 28 dBm at 868 MHz; output can reach several watts. Check the [manufacturer's measurements](https://wiki.bqvoy.com/en/meshtastic/station-g2), use a suitable load and comply with local frequency, power and duty-cycle limits. The radio defaults are 869.4625 MHz, 62.5 kHz bandwidth, SF7 and coding rate 4/5. Saved settings take precedence; `radio reset` restores all radio defaults. This firmware uses AXLoRaTNC AX.25-over-LoRa framing, not MeshCore's radio protocol.

RAK3112 builds are `rak3112` and `rak3112_relay`. The experimental variant
uses native USB serial at 115200 baud and defaults to 869.4625 MHz and 10 dBm.
Confirm the module band and local radio limits before transmitting. GPIO46
drives the TX indicator (the green LED on compatible WisBlock baseboards);
it was visually verified on a RAK19007.
In console mode, `environment` reads a RAK1906 BME680 on demand, while
`rtc` reads a RAK12002 clock and `rtc set YYYY-MM-DD HH:MM:SS` sets it in UTC.
At startup the RAK19007's switched 3.3 V rail on GPIO14 is enabled, powering
other modules on that rail too. The RTC is configured to charge its
supercapacitor and switch to backup power; allow time for charging. After
at least 15 minutes of charging, the tested RAK12002 retained its time
through a 30-second complete power loss. Longer backup duration has not been
verified. Gas resistance is a raw measurement, not an air-quality index.
Display, RX LED, GPS, battery monitoring, battery protection and low-power
sleep are not implemented for this variant. The TNC reported a successful dummy-load
transmission; RF reception, transmitted power and relay operation have not
been verified.

### Flash a RAK3112 via USB

Open the [web flasher](/flash/) in desktop Chrome or Edge. Select **RAK3112**
and choose the TNC or digipeater profile. Choose the dev channel if the stable
build only offers downloads. Click **Flash RAK3112 via USB** and select the board.
The uploader writes and verifies the images through the ESP32-S3 ROM bootloader
at 115200 baud. It leaves the settings partition in place.

If the board fails to connect, close other serial programs. To enter ROM
download mode manually, hold **BOOT** (GPIO0) low while pressing **RESET**,
then release BOOT and retry. On bases without a BOOT button, use the BOOT0
pin identified in the board's pinout. If the board stays in download mode
after the upload, release BOOT and press **RESET** again.

PlatformIO also uses the ROM bootloader. Run
`pio run -e rak3112 -t upload --upload-port <port>` for the TNC, or use
`rak3112_relay` for the digipeater.

---

## Option 1 — Flash via browser (easiest)

No software installation needed. Works in **Chrome** and **Edge** (Web Serial API required).

👉 **[Open the web installer](/flash/)**

1. Choose **Stable** or **Dev**, then select your ESP32 board.
2. Leave **Firmware profile** on **TNC** for a host modem, or choose **Digipeater** on **Dev** for a [standalone relay](./digipeater.md#standalone-relay).
3. Click **Install AXLoRaTNC** and select your board's serial port.
4. Wait for flashing to complete.

### Install on SenseCAP Solar

The SenseCAP uses USB serial DFU. In Chrome or Edge, open the [web installer](/flash/) and select **Seeed SenseCAP Solar**. Choose **Dev** if Stable does not yet have a package. Connect the node with a USB data cable, close any serial monitor, and double-press **RST** to enter DFU mode. Click **Flash via USB**, select the new DFU serial port, and keep the cable connected until flashing completes. No UF2 copy or separate flash erase is required for this route.

Browser flashing uses the [MeshCore serial DFU module](https://github.com/meshcore-dev/flasher.meshcore.io/blob/45a5257bf792b11a83f4c51c18d4f312addfb677/lib/dfu.js) and has been verified on hardware. Radio operation and automatic battery shutdown and recovery are still experimental.

#### Command-line alternative

1. Select **Seeed SenseCAP Solar** in the [web installer](/flash/) and download the DFU ZIP for your channel. Choose **Dev** if Stable does not yet have a download. Do not extract the ZIP.
2. Install `adafruit-nrfutil` (for example, `pipx install adafruit-nrfutil`). Connect the node with a USB data cable and close any serial monitor.
3. Double-press **RST** to enter DFU mode. Identify the new bootloader serial port (`ls /dev/ttyACM*` on Linux, Device Manager on Windows, or `ls /dev/cu.*` on macOS).
4. Run this command from the download directory, replacing `/dev/ttyACM0` with the bootloader port:

	```sh
	adafruit-nrfutil dfu serial --package AXLoRaTNC-sensecap_solar-dfu.zip --port /dev/ttyACM0 --baudrate 115200 --singlebank
	```

5. Wait for `Device programmed` before disconnecting. Then follow the [standalone relay guide](./digipeater.md#standalone-relay).

To build the package yourself, run `pio run -e sensecap_solar` and use `.pio/build/sensecap_solar/firmware.zip` in the same DFU command. When you enter DFU manually, use its current port and omit `--touch 1200`. If the serial port is missing or inaccessible, see [Seeed's USB and DFU troubleshooting](https://wiki.seeedstudio.com/get_started_with_meshtastic_solar_node/#flash-firmware). Use the AXLoRaTNC application ZIP, not the bootloader recovery ZIP from Seeed. Battery shutdown and recovery still require hardware testing before unattended use.

---

## Option 2 — Build from source

### Prerequisites

- Python 3.8+
- Git

### Setup

```sh
git clone https://github.com/MichTronics/AXLoRaTNC.git
cd AXLoRaTNC
python3 -m venv venv
./venv/bin/pip install platformio
```

### Build & flash

Replace `devkitv1_e22` with your board's build env from the table above.

```sh
# Build only
./venv/bin/pio run -e devkitv1_e22

# Build and flash over USB
./venv/bin/pio run -e devkitv1_e22 --target upload

# Open serial monitor (115 200 baud)
./venv/bin/pio device monitor -b 115200
```

::: tip Windows
Use `venv\Scripts\pio` instead of `./venv/bin/pio`.
:::

---

## First boot

After flashing, open a serial monitor at **115 200 baud** and configure the TNC:

```text
callsign N0CALL-0     ← set your callsign (required)
radio                 ← verify LoRa settings
```

Switch to KISS mode when connecting a host application:

```text
mode kiss
```

Serial mode changes are not persisted. Reboot to return to the console from KISS mode, and issue `mode kiss` again before reconnecting the KISS host.

---

## Default LoRa settings (`devkitv1_e22`)

| Parameter | Default |
|---|---|
| Frequency | 869.480 MHz |
| Bandwidth | 125 kHz |
| Spreading factor | SF7 |
| Coding rate | 4/5 |
| Sync word | 0x12 |
| TX power | 22 dBm |

All settings persist across reboots (ESP32 NVS). Use `radio reset` to restore variant defaults.

---

## Compatible host software

AXLoRaTNC works with any standard KISS or WA8DED host application:

| Software | Mode | Notes |
|---|---|---|
| kissattach (Linux) | KISS | Standard AX.25 stack |
| Dire Wolf | KISS | Set device to the ESP32 serial port |
| LinBPQ / BPQ32 | KISS | See [BPQ setup guide](/guide/bpq) |
| F6FBB / LinFBB | KISS | Recommended: Linux AX.25 + [FBB KISS guide](/guide/fbb-kiss) |
| TFPCX + TSTHOST | WA8DED | See [WA8DED guide](/guide/wa8ded) |
| WinPack | WA8DED | TNC type WA8DED |
| JNOS | WA8DED | Interface type `asy`, tnc `ded` |
| Graphic Packet | WA8DED | |
| PaxTerm | WA8DED | |
| APRS clients | KISS | Any client supporting KISS TNCs |

---

## What's next

- [Radio config](/guide/radio-config) — change frequency, bandwidth, SF, TX power
- [KISS mode](/guide/kiss) — kissattach, Dire Wolf, port settings
- [LinFBB / F6FBB KISS](/guide/fbb-kiss) — recommended BBS setup
- [APRS](/guide/aprs) — position beacons and mheard table
- [Digipeater](/guide/digipeater) — relay firmware, AX.25 VIA paths and remote commands
- [WA8DED hostmode](/guide/wa8ded) — legacy hostmode compatibility
- [NET/ROM & BBS](/guide/netrom-bbs) — node shell, mailbox
- [BPQ / LinBPQ setup](/guide/bpq) — complete working config
