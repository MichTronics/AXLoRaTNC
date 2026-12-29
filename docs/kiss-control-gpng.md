# AXLoRaTNC KISS control v1: GPNG integration

This extension lets a host configure AXLoRaTNC without leaving KISS mode.
It works over USB serial KISS and the authenticated BLE KISS byte stream.
Station G2 KISS TCP supports packet traffic and ignores this extension.
The BLE GATT credit/status characteristic is **not** this protocol: send these
frames through the normal KISS input/output characteristics.

## Compatibility and discovery

Use KISS **port 0, command 0x0E** (type byte `0E`), not type 0 (radio data),
SetHardware (`06`), or Return (`FF`). SetHardware has existing modem-specific
side effects, so it is unsuitable for generic discovery.

The [original KISS specification](https://www.ax25.net/kiss.aspx) requires
unsupported commands to be ignored. Nevertheless, proprietary implementations
may already assign `0E` a meaning: **no probe is guaranteed harmless on every
modem**. Enable probing for an operator-selected AXLoRaTNC profile or a known
device, not indiscriminately for every modem. Keep an option to disable it.
Ordinary KISS clients do not send this extension and continue to work unchanged.

AXLoRaTNC ignores other signatures, nonzero ports and response opcodes.
Its control handler never queues a control frame for RF transmission.
The safe console subset can change radio settings and enable normal scheduled
beacons/digipeating; those features can subsequently transmit as configured.
It does not permit explicit transmit, reboot or transport-changing commands.

1. After opening a KISS connection, send a discovery request (operation `01`).
2. Require a matching request ID, signature, version and `81` response, with
   valid JSON identifying `product: "AXLoRaTNC"` and `protocol: 1`.
3. Only then enable the AXLoRaTNC configuration panel. Timeout or an unrelated
   reply means unavailable, not a successful discovery. Do not fall back to
   Return, unframed console text, DTR/RTS pulses or SetHardware.
4. Reset discovery and outstanding requests on disconnect/reconnect. Use the
   existing transport owner: never open a second serial handle for the panel.

## Wire format

All frames use normal KISS `C0` delimiters and escaping:
`C0` inside the payload becomes `DB DC`, and `DB` becomes `DB DD`.
Offsets below refer to the **unescaped payload after the type byte**.

| Offset | Length | Meaning |
| --- | --- | --- |
| 0 | 9 | ASCII `AXLoRaTNC` |
| 9 | 1 | Protocol version, `01` |
| 10 | 1 | Operation: discovery `01`, console command `02` |
| 11 | 2 | Host-chosen request ID, unsigned little-endian |
| 13 | 1 | Chunk sequence, zero in requests |
| 14 | 1 | Flags, zero in requests |
| 15 | variable | Command or response text |

Discovery has no body. Command requests contain 1-240 printable ASCII bytes,
without NUL, CR, LF or a leading space. Requests cannot be fragmented.
Responses use operation `81` or `82` and the same request ID.
Each response contains up to 240 text bytes; sequences start at zero.

Response flags:

| Bit | Meaning |
| --- | --- |
| 0 (`01`) | More chunks follow |
| 1 (`02`) | Output truncated: do not treat it as a complete result |
| 2 (`04`) | Extension rejected the request; body describes the error |

The firmware captures at most 2048 response bytes. Larger listings are
explicitly truncated. The error flag concerns extension-level validation;
ordinary console failures keep their original text, and `config` errors
are returned in their existing JSON envelope.

Discovery response example:

```json
{"product":"AXLoRaTNC","protocol":1,"configSchema":1,"maxCommand":240,"maxReply":2048,"safeConsole":true}
```

Discovery with ID 1, before any payload escaping:

```text
C0 0E 41 58 4C 6F 52 61 54 4E 43 01 01 01 00 00 00 C0
```

For a command request, change operation to `02` and append ASCII command text
before the final `C0`. Do not append a console line ending.

## Populating and applying the panel

Send `config get 1` inside a command request. The console's hex ID (`1` here)
is independent of the binary request ID; correlate primarily by the binary ID.
After assembling the response chunks, parse:

```text
@AXL 1 {"schema":1,"board":"heltec_v4",...,"settings":{...}}
```

The existing console output includes leading/trailing CR/LF. Parse the
`@AXL <hex-id> ` envelope and then its JSON, not individual chunks.
Use `board`, `chip`, `maxPower`, `build` and schema to tailor the panel.

Supported settings:

| Area | JSON fields |
| --- | --- |
| Station | `callsign` |
| Radio | `frequency`, `bandwidth`, `sf`, `cr`, `power`, `correction` (SX1276 only) |
| Duty guard | `guard`, `duty` |
| Beacon | `beacon`, `interval`, `destination`, `text`, `path` |
| Digipeater | `digi`, `mode`, `wide`, `digiAlias` |
| NET/ROM | `node`, `broadcast`, `alias`, `ident` |
| Relay only | `manager` |

Frequency is MHz, bandwidth kHz, duty percent, intervals seconds, and power is
the transceiver drive setting (not amplified antenna power). `cr` is 5-8 for
4/5-4/8. `mode` here is `"ui"` or `"all"` for the digipeater, not serial mode.
Empty `path` clears the beacon path; empty `digiAlias` disables that alias.
Wi-Fi settings may appear in snapshots, but cannot be changed over this safe
control extension.

Send changed fields **one at a time**, using JSON scalar values:

```text
config set 2 sf 9
config set 3 callsign "NL4MSK"
config set 4 text "My station"
config set 5 digi true
```

`config export <id>` aliases `get`; `config import <id> <field> <JSON-value>`
aliases `set`. **Import does not accept an entire JSON object and is not
transactional.** To import a saved snapshot, validate its schema and send
supported fields sequentially. Skip metadata and unsupported board fields.
Use JSON escaping for quotes/backslashes; embedded control characters are
not supported. Show `{"error":"..."}` and stop on failure; already-applied
fields remain applied. A successful write returns `{"ok":true}`.

Read back with `config get` after applying changes. This confirms the current
settings and lets the UI display firmware normalization. Radio writes can
fail while TX is active or the radio is unavailable; show that error instead
of claiming success. Do not automatically retry a timed-out mutation:
read back first, because the write may have succeeded before the reply was lost.

`config defaults <id>` returns defaults without applying them.
`config monitor <id>` returns status/listings, subject to the output limit.

## Safe console and RAK3112 sensors

Allowed commands are `config` (operations above), `help`, `info`, `callsign`,
`stats`, `radio`, `duty`, `profile`, `beacon` (except `now`), `mheard`, `digi`,
`digialias`, `node` (except `broadcast`), `nodes`, `routes`, `ax25`, `manager`,
`environment`, and `rtc`. Commands unavailable on a board return the usual
console error. Command names are lowercase/case-sensitive.

`environment` on RAK3112 returns its final reading asynchronously; wait for the
`82` reply. While that measurement is pending, other command requests return
a busy error. `rtc` reads UTC and `rtc set YYYY-MM-DD HH:MM:SS` sets it. No
sensor output is injected as unframed text into serial KISS.

## GPNG implementation checklist

- Extend the KISS driver (currently `src/tnc/drivers/kiss.rs`) with typed control
  requests/events. Demultiplex type `0E` before passing type-0 packets to
  `KissSessions` in `src/tnc/session.rs`. Never feed control replies into AX.25.
  Currently `unescape_kiss` discards every non-data type; extend its decoded
  result to retain the type, and branch in `drain_kiss_frames` before
  `note_frame`/`TncEvent::HostFrame`. Only a verified discovery reply may count
  as proof of an AXLoRaTNC; arbitrary reserved frames are not proof.
- Preserve ordinary type-0 traffic while the panel is open. Send one outstanding
  control request at a time; use new IDs, and ignore stale/unrelated responses.
- Bound accumulation to the advertised limit. Reject gaps, duplicate/out-of-order
  chunks, changed opcode/version, unexpected flags, and truncated JSON.
- Use a finite timeout (for example 5 seconds). Missing final chunks, transport
  overflow/disconnection and malformed replies are failures, not empty settings.
  Existing BLE credits and transport queues still apply.
- Connect the panel to the existing driver/session task and transport; do not
  bypass BLE flow control, switch out of KISS, or run a separate console session.
- Retain a manual refresh/readback action and display per-field errors.
- Enable the panel on USB serial or authenticated BLE. Use local USB access or
  the provisioned BLE passkey to control who can change persistent settings.
  Keep Station G2 KISS TCP on trusted networks because it permits RF traffic.

GPNG's panel is not implemented by this firmware change. This document is the
handoff specification for its implementation.

Serial discovery, chunked configuration readback, field writes and rejection
of invalid/unsafe commands were tested on Heltec V4 (COM5). LilyGo T3 V1.6.1
(COM4) also passed discovery with an escaped request ID and 64 consecutive
chunked configuration reads, with stable free heap and no RF transmissions.
Native tests cover
BLE reply routing, RAK3112 asynchronous sensor replies, escaping and truncation.
Live BLE configuration exchanges still require hardware/client testing.
