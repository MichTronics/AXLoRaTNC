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
relaying connected-mode AX.25 traffic. With `digi on`, the default
[WIDE setting](./digipeater.md#wide-paths) handles `WIDE1-1`, including
the first hop of `WIDE1-1,WIDE2-1`. Use `digi wide 2` to also handle WIDE2.

## Mheard

```text
mheard          # list stations heard: time ago, RSSI, SNR, frame count, via flag
mheard clear    # reset the table
```

The table stores up to 20 entries with elapsed time since first and last heard,
RSSI, SNR, frame count, and whether the station was heard via a digipeater.
Times under a minute appear as `<1 min ago`; longer times are rounded down to
whole minutes, hours, or days.
