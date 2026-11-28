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

<span id="standalone-relay"></span><span id="sensecap-solar-relay"></span>

APRS uses AX.25 UI frames. Use `digi mode ui` to relay UI frames without
relaying connected-mode AX.25 traffic. See the [Digipeater guide](./digipeater.md)
for firmware, relay setup and connected-mode operation.

## Mheard

```text
mheard          # list stations heard: uptime timestamp, RSSI, SNR, frame count, via flag
mheard clear    # reset the table
```

The table stores up to 20 entries with first-heard and last-heard times, RSSI, SNR, frame count, and whether the station was heard via a digipeater.
