# APRS

APRS frames are AX.25 UI frames with PID `0xF0`. AXLoRaTNC decodes incoming APRS frames and logs the parsed content (position, message, status, weather) to the console.

## Position beacon

```text
beacon aprs 52.0167 4.7000 /> LoRa TNC on 869.480 MHz
```

Arguments: `lat lon [symbol-table+code] [comment]`. Default symbol is `/>` (car). This sets the destination to `APRS` and formats an uncompressed APRS position info field automatically.

Then enable the beacon:

```text
beacon interval 600    # every 10 minutes
beacon on
```

## Beacon commands

```text
beacon                         # show config
beacon on / off
beacon now                     # transmit immediately
beacon text <text>             # set info field manually
beacon dest <CALLSIGN-SSID>    # set destination (default CQ)
beacon interval <seconds>      # 10–86400 s
beacon path <CALL1,CALL2|off>  # set repeater path
```

## Digipeater

```text
digi on / off
digi mode ui        # relay only UI frames (default, for APRS/beacons)
digi mode all       # relay UI and connected-mode AX.25 frames
digialias WIDE1-1   # set secondary alias
digialias off
```

The digipeater matches the first unrepeated address against the node callsign or configured alias, sets the H-bit, recalculates FCS, and retransmits. A 30-second duplicate cache suppresses UI-frame loops.

### Standalone relay

The `sensecap_solar` target and the ESP32 `_relay` targets use the same relay
command interface. To flash an ESP32, open the [web installer](/flash/), choose
**Dev**, select your board, and set **Firmware profile** to **Digipeater**.
To build from source, append `_relay` to your board's PlatformIO environment
name. For example, to build and flash a Heltec V3 over USB:

```sh
pio run -e heltec_v3_relay -t upload
```

With no saved settings, relay profiles start with digipeating enabled for UI
and connected-mode frames. When switching an existing TNC to a relay build,
saved settings still apply. Use the USB console to configure the relay:

```text
mode console
callsign N0CALL-1
manager Your name or callsign
digi mode all
digi on
```

Peers must use the relay's callsign in their AX.25 VIA path and use compatible
AXLoRaTNC radio settings and framing; MeshCore packets are different. A
direct connection receives a manager welcome and stays connected. Send `//MH`
or `//MHEARD` to see the in-memory heard-station table, `//I` for battery status,
successful radio TX/RX packet counts and uptime, or `//Q` to disconnect.
Commands are case-insensitive. SenseCAP Solar estimates battery percentage from
voltage (3.3 V empty, 4.2 V full); charging can affect the reading. ESP32 relay
profiles, and SenseCAP with no valid reading, report `Battery: unavailable`.
The heard table is cleared on reboot.

Leave the USB interface in console mode for standalone relaying. If USB opens
in a host mode, switch back to the console first. On Station G2 use `wifi off`
to disable KISS TCP so a connected host cannot take over received frames.

Test the relay on the intended hardware before unattended use, including
battery shutdown and recovery on SenseCAP Solar. Select a legal frequency,
power and duty cycle for your location.

## Mheard

```text
mheard          # list stations heard: uptime timestamp, RSSI, SNR, frame count, via flag
mheard clear    # reset the table
```

The table stores up to 20 entries with first-heard and last-heard times, RSSI, SNR, frame count, and whether the station was heard via a digipeater.
