# Digipeater

An AX.25 digipeater forwards frames between stations. It is not limited to
APRS: it can also relay an AX.25 connection to a remote station or BBS.

## Relay modes

```text
digi on / off
digi mode ui        # relay UI frames only, including APRS
digi mode all       # relay UI and connected-mode AX.25 frames
digialias N0DIG-2   # set a secondary exact-match alias
digialias off
```

The digipeater checks the first unrepeated address in the AX.25 VIA path. If
it matches the relay's callsign or alias, the relay marks that hop as used
(sets the H-bit), recalculates the FCS and retransmits the frame. A 30-second
duplicate cache suppresses UI-frame loops. Connected-mode retransmissions are
not cached because they can be part of normal AX.25 recovery.

For example, to reach a BBS at `N0BBS-1` through a relay at `N0DIG-1`, set
`N0BBS-1` as the destination and `N0DIG-1` as the VIA path in your AX.25
client. Use `digi mode all` on the relay. The stations and relay must use
compatible AXLoRaTNC framing and matching LoRa settings; MeshCore packets use
different framing.

## WIDE paths

Set the node's own callsign and SSID before use. If no WIDE setting is saved,
the digipeater accepts `WIDE1-1` by default. For a relay that
serves both local and wide-area paths, run `digi wide 2` and `digi on` in
the console. Use `digi` to check the saved settings.

| Console command | Accepted UI hops |
|---|---|
| `digi wide off` or `digi wide 0` | Exact callsign and alias only |
| `digi wide 1` | `WIDE1-1` only for local fill-in service (default) |
| `digi wide 2` | Also `WIDE2-1` and `WIDE2-2` |
| `digi wide 3` | Also `WIDE3-1`, `WIDE3-2` and `WIDE3-3` |

The setting selects the highest WIDE family. The SSID after the hyphen
counts remaining hops for that entry. A relay inserts its callsign and
decrements the count. On the last hop it replaces the WIDE entry with its
callsign. Each `*` below represents a set H-bit.

| Received VIA path | Sent by `N0DIG-1` with `digi wide 2` |
|---|---|
| `WIDE1-1,WIDE2-1` | `N0DIG-1*,WIDE2-1` |
| `WIDE2-2` | `N0DIG-1*,WIDE2-1` |
| `N1DIG-2*,WIDE2-1` | `N1DIG-2*,N0DIG-1*` |
| `N1DIG-2,WIDE2-1` | Wait for `N1DIG-2` to handle the first hop |

WIDE applies to every AX.25 UI PID in both `ui` and `all` modes. When
enabled, it takes precedence over an exact `WIDEn` alias for UI frames.
Remove a previously configured WIDE alias with `digialias off` if you
want to disable exact matching as well.

The relay skips UI frames that already list its callsign as used. The
30-second duplicate check ignores path changes. Inserting a callsign
requires seven additional bytes. The relay drops frames that would exceed
six VIA addresses or 255 bytes including FCS.

## Standalone relay

The `sensecap_solar` target and the ESP32 `_relay` targets use the same relay
command interface. To flash an ESP32, open the [web installer](/flash/), choose
**Dev**, select your board, and set **Firmware profile** to **Digipeater**.
For SenseCAP Solar, follow the [USB serial DFU instructions](./index.md#install-on-sensecap-solar).

To build from source for an ESP32, append `_relay` to your board's PlatformIO
environment name. For example, to build and flash a Heltec V3 over USB:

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

Leave the USB interface in console mode for standalone relaying. If USB opens
in a host mode, switch back to the console first. On Station G2 use `wifi off`
to disable KISS TCP so a connected host cannot take over received frames.

## Remote commands

Connect directly to the relay's AX.25 callsign to receive its manager welcome.
The commands below are case-insensitive:

| Command | Response |
|---|---|
| `//MH` or `//MHEARD` | List heard stations. The table is cleared on reboot. |
| `//CS` or `//CSTATUS` | List connected stations and their channel numbers. |
| `//I` | Show battery status, successful radio TX/RX packet counts and uptime. |
| `//Q` | Disconnect. |

SenseCAP Solar estimates battery percentage from voltage (3.3 V empty, 4.2 V
full); charging can affect the reading. ESP32 relay profiles, and SenseCAP
with no valid reading, report `Battery: unavailable`.

Test the relay on the intended hardware before unattended use, including
battery shutdown and recovery on SenseCAP Solar. Select a legal frequency,
power and duty cycle for your location.
