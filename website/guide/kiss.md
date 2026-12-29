# KISS mode

AXLoRaTNC implements standard KISS framing over USB serial (`0xC0` FEND delimiters).

## Switch to KISS

```text
mode kiss
```

KISS hosts do not need to type a command first:

- The first KISS `0xC0` FEND from the host switches the port fully into KISS mode. This works from the console, from WA8DED terminal mode, and between WA8DED hostmode frames.
- TAPR/Kenwood-style init text `KISS ON` (followed by an ignored `RESTART`) also enters KISS. KISSINIT-style `KISS.INI` sections such as GPNG's work unchanged.
- The standard KISS Return frame `C0 FF C0` leaves KISS and returns to the console. From there, `ESC JHOST1 CR` enters WA8DED hostmode again.

The mode change is not persisted; after a reset the TNC starts in the console.

## Heltec V3 with GPNG over USB

Use the [GPNG serial example](https://github.com/MichTronics/AXLoRaTNC/tree/main/examples/gpng-heltec-v3)
with [MichTronics/GPNG](https://github.com/MichTronics/GPNG). Keep its `Config.toml`
and `KISS.INI` together in a separate working directory and start GPNG from that
directory. Set your callsign and actual USB serial device in the example config.
For serial KISS, GPNG uses one baud rate for both startup commands and binary
frames. Match it to the Heltec's console speed:

1. Open the Heltec console at 115200 baud and enter `baud`. If KISS differs from its default of 115200, enter `baud kiss 115200`.
2. Close the serial monitor so that GPNG can open the same port.
3. In GPNG Radio setup, select KISS, Serial, your Heltec's port, and 115200 baud.
	Use KISS port 0 and the `AXLoRaTNC` open profile from the example.
4. Click **Use this**. The Heltec OLED should switch to `KISS`. Use **Connect**
	in GPNG with the remote station's callsign and SSID. The station must use
	matching LoRa settings. Look for an outgoing `SABM` and an incoming `UA` in
	the GPNG monitor; `SABM` alone is not a successful link.

**AX.25 is the radio link protocol, not a fourth serial mode.** In `CONSOLE`,
the Heltec runs AX.25: `connect <CALL-SSID>` starts a link and `ax25` is a
separate command that shows active channels and their link states. In `KISS`,
GPNG runs AX.25 and the Heltec transports the frames. Do not type `ax25` or
`connect` into a serial monitor while in `KISS`.

::: tip Native USB reset
The Station G2's ESP USB Serial/JTAG interface (`303A:1001`) uses DTR/RTS
transitions for chip reset/download control. Older KISS clients that pulse
these lines can leave the modem unresponsive instead of simply reconnecting.
Updated GPNG detects this interface and avoids manual DTR/RTS changes during
open, KISS reset and close; ordinary serial adapters keep their existing behavior.
If a previous client left the G2 unresponsive, press RESET (not BOOT).
An actual reboot can transmit the boot beacon if beacons are enabled.
:::

## Protocol details

- KISS data frames (type 0) are treated as complete AX.25 frames from the host; AXLoRaTNC appends the FCS before LoRa transmit.
- Received AX.25 frames are FCS-checked and emitted as KISS data frames without FCS — exactly as a standard KISS TNC.
- KISS parameter frames (TxDelay=1, Persistence=2, SlotTime=3, FullDuplex=5) are accepted and drive the CSMA algorithm.
- AXLoRaTNC-specific control frames use port 0/type `0E`, with a signature and
  version. They return configuration/console replies over the originating
  serial, TCP or BLE connection and are never forwarded as radio data. Hosts
  must discover support before showing the configuration panel; no proprietary
  probe is guaranteed safe on every other modem. See the
  [GPNG integration specification](https://github.com/JaraLowell/AXLoRaTNC/blob/main/docs/kiss-control-gpng.md).

### LoRa packet size

LoRa carries at most 255 bytes per packet, including the AX.25 addresses,
control, PID and FCS. With no digipeaters, an ordinary I or UI frame can
carry at most 237 information bytes; each digipeater reduces that by 7.
An escaped PID uses one more byte.

If an outgoing I or UI frame exceeds that limit, the TNC replaces its entire
information field with a text warning reporting the maximum information length,
the original information length and the original packet length. The original
addresses, control and PID are retained. The warning is sent instead of the
original data, **not in addition to it**. In connected mode the warning can be
acknowledged as if the original data were delivered; binary protocols may not
display it as text. Oversized other frames are rejected. KISS has no standard
error reply, so configure the host's PACLEN to prevent data loss.

The KISS input buffer accepts at most 330 unescaped frame bytes, excluding the
KISS command byte. Frames larger than that cannot be replaced with a warning.

## Bluetooth Low Energy KISS

The non-relay firmware builds include BLE KISS on Heltec V3/V4,
HTIT-WB32LAF, T-Beam SUPREME, Station G2, RAK3112 and LilyGo T3 V1.6.1.
The backend now uses
NimBLE-Arduino 2.5.1 with the same GPNG Android service, indications and credits.
The unchanged GPNG Android build has paired and connected on Heltec V4 and the
standard LilyGo T3 firmware with NimBLE. Firmware confirmed authenticated bonding,
KISS ownership and radio TX; T3 radio RX was also confirmed.
Sustained bidirectional traffic and other boards still need
testing. BLE is disabled by default.
From the USB console:

```text
ble passkey <six digits>
ble on
ble status
```

Choose a different six-digit passkey for each device. BLE requires a configured
passkey and rejects the old shared factory code. In GPNG Android, scan for the
`AXLoRaTNC-` device and enter the new passkey when pairing.
To change the passkey, run `ble off`, disconnect the client, set the passkey on
the USB console, then run `ble on`. The first enable after upgrading from the
shared-code firmware or saving a passkey clears the modem's old bonds before
advertising. Forget the device in Android and pair again. For stale bonds,
use `ble bonds clear` on the USB console and forget the device in Android.
Relay firmware does not include BLE KISS. ESP32 DevKit V1 and T-Beam builds
remain non-BLE. The standard `lilygo_t3_v161` build includes BLE and fits by
allocating the full TNC from heap at
startup. Real T3 startup, pairing, connection and radio RX/TX have been tested,
with about 46 KiB free heap while connected. Long-duration traffic testing
remains outstanding.

On Station G2, use `wifi off` before `ble on`. To switch back to Wi-Fi, use
`ble off`, restart the board, then enable Wi-Fi; the BLE controller remains
initialized until reboot.

## Station G2: Wi-Fi KISS TCP

Station G2 builds include a raw KISS TCP server on **port 8100**, for use with
GPNG and other KISS TCP clients. Wi-Fi is off by default. Configure it from the
USB console; no Wi-Fi credentials belong in the firmware source.

### Join an existing network (2.4 GHz)

```text
wifi off
wifi ssid Your network name
wifi password Your network password
wifi sta
wifi status
```

SSID and password values include everything after the command's space, without
quotes. Passwords are not echoed or shown in status. Disable local echo in your
terminal as well. `wifi password clear` permits joining an open network.

Connection is asynchronous: run `wifi status` again after a few seconds to see
`ready=1` and the DHCP address. Station mode retries after losing Wi-Fi.
A DHCP reservation on your router keeps the TNC's address stable.

### Standalone access point

```text
wifi off
wifi ssid AXLoRa-G2
wifi password <choose an 8-63 byte password>
wifi ap
wifi status
```

Replace the password placeholder before sending the command. Join that Wi-Fi
network from the PC; there is no Internet service on the G2 access point. Its
default address is **192.168.4.1**. SSIDs must be 1-32 bytes; AP passwords must
be 8-63 bytes. AP and station modes share the configured SSID/password;
use `wifi off` before changing credentials.

The selected mode and credentials are stored locally in NVS and restored after
reset. `wifi off` disables Wi-Fi and the TCP listener, also after reset.
`wifi status` reports free internal heap and PSRAM for runtime memory checks.

### GPNG

Select a **KISS / TCP** connection with:

- Host: the address from `wifi status` (or `192.168.4.1` in AP mode).
- Port: **8100**.
- KISS radio port: **0** (the G2 has one radio).

For a single-link GPNG configuration, the equivalent `[tnc]` fields are
`protocol = "kiss"`, `kiss_transport = "tcp"`, `kiss_tcp_host = "<TNC IP>"`,
and `kiss_tcp_port = 8100`. If using GPNG's `links` list, configure that link's
TCP host and port instead. No KISS.INI console entry or DTR pulse is needed.

Only one TCP client is accepted. USB remains a configuration console while TCP
owns received AX.25 frames; the internal link layer does not answer them.
USB KISS/WA8DED sessions and active internal connections prevent TCP acceptance.
Starting a USB host session while TCP is connected closes the TCP client and
gives USB priority. KISS Return (`C0 FF C0`) over TCP closes only that client;
it does not change USB mode or Wi-Fi settings. Received frames and parameter
handling use the same KISS framing as USB, with no text or TX echo on TCP.
Slow clients are disconnected if the output queue fills or sending stalls for
three seconds, rather than blocking radio service.

### Long idle connections

Each accepted TCP client has TCP-level keepalive enabled: probes start after
120 seconds idle, repeat every 30 seconds, and five unanswered probes cause
the socket to fail. The firmware detects EOF/socket errors even when there
is no queued radio traffic, closes the dead client and frees the single-client
slot. Buffered incoming bytes are drained before an orderly close is handled.

Keepalive uses TCP control packets only: no KISS payload, RF transmission,
console handshake or application-level ping. A healthy TCP connection can
remain idle for hours or days. Detection of a silently unreachable peer takes
approximately 4.5 minutes; normal disconnects and detected Wi-Fi loss are handled
sooner. Clients must reconnect after a loss; updated GPNG enables the same
keepalive settings and retries once a minute, with its existing ten-failure limit.
An idle TCP connection does not by itself mean that an AX.25 radio session is idle.

::: warning Trusted local networks only
KISS TCP has no authentication or encryption. Anyone who can reach port 8100
can transmit using the TNC. Use a protected Wi-Fi network and do not forward
this port to the Internet. Wi-Fi does not enable a web interface.
:::

## Compatible software

| Application | Notes |
|---|---|
| kissattach (AX.25 for Linux) | Standard usage |
| Dire Wolf | Set `ADEVICE` to the ESP32 serial port |
| LinBPQ / BPQ32 | See [BPQ setup guide](/guide/bpq) |
| F6FBB / LinFBB | Recommended via Linux AX.25; see [FBB KISS guide](/guide/fbb-kiss) |
| APRS clients | Any client supporting KISS TNCs |

## kissattach example (Linux)

```sh
sudo kissattach /dev/ttyUSB0 radio 44.137.x.x
sudo kissparms -c 1 -t 0 -s 10 -r 255 -p radio
```

Replace `/dev/ttyUSB0` with the actual device path. Prefer `/dev/serial/by-id/...` for a stable name across reboots.

For connected-mode BBS traffic over LoRa, use `PACLEN` around 40-64 and
`MAXFRAME`/window 1 on the host. If `stats` shows `qdrops`, the host is sending
faster than the radio queue can drain.

## Baud rate

Always 115 200 baud. The ESP32 USB CDC port auto-negotiates; the baud rate set on the host is ignored.
