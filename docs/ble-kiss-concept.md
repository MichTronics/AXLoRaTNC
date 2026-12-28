# BLE KISS concept: AXLoRaTNC, GPNG Android, and GPNG desktop

Status: **v1 firmware and Android client implemented; hardware validation in
progress**. A Heltec V4 test confirmed scanning, pairing and connecting from
GPNG Android. A firmware fix for an observed outgoing KISS echo is in place;
the fix, full bidirectional traffic, and the remaining hardware cases still
need validation on hardware.

This document is the shared starting point for three independent projects:

1. **AXLoRaTNC:** BLE peripheral and KISS modem.
2. **GPNG Android:** the Rust/egui port at `D:\MyPython\GPNG-DROID\rust-port`,
   plus its Android package at `D:\MyPython\GPNG-DROID\android-egui`.
3. **GPNG desktop:** the Rust application at `D:\MyPython\GPNG`.

Android is the first client priority; desktop follows. Keep this document as
the authoritative cross-project concept rather than maintaining divergent
copies. Agree on and freeze the wire contract here before implementing it in
multiple projects.

## Goal and scope

Allow GPNG to discover, pair with, and select an AXLoRaTNC and exchange
standard KISS data over Bluetooth Low Energy (BLE). Customers must not need a
separate diagnostic app or depend on the operating system's general Bluetooth
settings showing the station. No virtual COM port, Bluetooth Classic SPP,
Meshtastic compatibility, or new AX.25 protocol is required. BLE connects the
local client to the modem; LoRa still carries the over-the-air frames.

Existing USB serial, KISS TCP, WA8DED, console, and radio behavior must remain
unchanged when BLE is disabled. Start with Heltec V3 and V4, which currently
declare `HAS_BLE = true`. That flag is only metadata: it does not implement a
service or prove another board has a compatible BLE stack. Other boards,
particularly the nRF52-based SenseCAP, need separate platform and resource
validation before being advertised as supported.

## Shared design

```text
GPNG Android / desktop                        AXLoRaTNC
----------------------                        ---------
existing AX.25 sessions                       existing radio / AX.25 paths
        |                                               |
existing KISS framing  <-- BLE byte stream -->  existing KISS codec
        |                                               |
platform BLE central  <--- BLE GATT service --->  BLE peripheral
```

KISS remains the application framing: GATT operation boundaries are **not**
KISS frame boundaries. Split and join bytes as needed; preserve their order.
The existing firmware codec is in `src/ax25/ax25_kiss.h`; both GPNG copies
have a KISS driver in `src/tnc/drivers/kiss.rs`. KISS data contains AX.25
frames without the radio FCS, as for the existing KISS transports.

### v1 wire contract

These UUIDs match the deployed Heltec firmware. Clients must use this
contract. Hardware tests may still identify issues that require a versioned
revision.

| Attribute | UUID |
| --- | --- |
| Service | `32f23e89-7035-4f7d-997d-749cb23a3991` |
| KISS input | `37906c37-0a3e-480e-9088-71d1a9ec5ccf` |
| KISS output | `dd318e5b-9c5b-4703-9f8e-05b8a26d1d0c` |
| Control/status | `c38a09ec-596b-4f6b-9ce6-ff985a0b25c0` |

An earlier revision of this document incorrectly listed input
`37906c37-0a3e-480e-9088-71d1a92ec5cf`, output
`dd318e5b-9c5b-4703-9f8e-05b82a6d1d0c`, and control
`c38a09ec-5907-4f6b-9ce6-ff985a0b25c0`. Those are historical
documentation values, not the characteristic UUIDs in the current
firmware. GPNG Android also accepts that complete older set for compatibility;
new clients should use the table above.

Control values are exactly 8 bytes. Multi-byte integers are unsigned
little-endian; reserved bytes must be zero.

| Message | Direction | Bytes |
| --- | --- | --- |
| `HELLO` | client write | `[1, 0x01, initial_credit_lo, initial_credit_hi, 0, 0, 0, 0]` |
| `CREDIT` | client write | `[1, 0x02, added_credit_lo, added_credit_hi, 0, 0, 0, 0]` |
| `STATUS` | TNC indicate/read | `[1, 0x81, rx_free_lo, rx_free_hi, state, reason, 0, 0]` |
| `ERROR` | TNC indicate/read | `[1, 0x82, code, 0, 0, 0, 0, 0]` |

`ERROR.code` is `1=unsupported protocol version` or
`3=outgoing queue overflow`.

Examples (hex bytes): `HELLO` with 4096 bytes of initial credit is
`01 01 00 10 00 00 00 00`; `CREDIT` with 32 bytes is
`01 02 20 00 00 00 00 00`.

The initial and added credits describe free space in the client's
TNC-to-client byte queue. The client grants credit only after consuming bytes
from its KISS stream. The TNC decrements credit by each output indication's
payload length; an indication confirmation does not replenish application
capacity. Outstanding credit is capped at 4096 bytes.

`STATUS.state` is `0=idle`, `1=ready/owned`, or `2=busy`.
`STATUS.reason` is `0=none`, `1=another host owns the modem`,
`2=local AX.25 session active`, `3=Wi-Fi active`, or
`4=unsupported protocol version`. After service discovery, security, and
output and control indication subscriptions, the client writes `HELLO`.
Each new BLE connection starts at `STATUS=idle`; this only means KISS
ownership has not been granted and must not be presented as ready.
The TNC validates version 1 and the initial credit, then atomically reserves
modem ownership only if no serial/TCP KISS host or disallowed local session
is active. `STATUS=ready` allows KISS input; `STATUS=busy` does not reserve
ownership. An unsupported version returns `ERROR.code=1`, then
`STATUS=busy, reason=4`, and disconnects.

Each KISS input write is accepted only if its entire value can be queued. If
the bounded RX queue has no room, the server rejects the ATT write with
`Insufficient Resources`; it must not acknowledge bytes it cannot retain.
Writes and indications are arbitrary stream chunks, not KISS-frame
boundaries. Chunk to the negotiated ATT MTU minus 3 bytes (20 bytes at the
default MTU of 23). The TNC sends at most one indication at a time.

TNC RX and TX byte queues are each capped at 4096 bytes. If the TX
queue overflows despite client credits, the TNC reports an error when possible
and closes the BLE link rather than silently dropping bytes. Disconnect
resets both queues and the per-link KISS decoder, releases ownership, and
does not replay ambiguous writes. The TNC allows up to 120 seconds after
connecting for authentication and bonding, including a passkey prompt. After
authentication, the client must complete `HELLO` within 5 seconds; BLE link
supervision handles peer loss afterward.
The firmware accepts one BLE connection at a time. An additional central is
disconnected; it is not given the identity of the connected client. If a
connected client sends `HELLO` while another transport or local AX.25 session
blocks ownership, the TNC indicates `STATUS=busy` and then disconnects.

KISS Return (`C0 FF C0`) closes and releases only the BLE transport. It must
not switch the USB console mode.

### Firmware availability and radio exclusivity

The first supported boards are Heltec V3 and V4. `HAS_BLE` is metadata, not
proof that a board's BLE stack, security, and resource budget are compatible.
Other flagged variants, especially nRF52, need separate validation before
they are advertised as supported. The BLE feature is compiled into only the
V3/V4 firmware targets; its stack is not initialized unless BLE is enabled at
runtime. Relay builds never initialize the BLE service.

Wi-Fi and BLE must not be active together on a radio that cannot support
coexistence. BLE startup fails while Wi-Fi is active; neither transport
silently shuts down the other. The supported V3/V4 images currently have no
Wi-Fi runtime transport. `ble off` disconnects the client and stops advertising
but retains the initialized BLE controller/host until reboot, so switching to
Wi-Fi requires a reboot and a Wi-Fi-enabled image. Any future image that
exposes both controls must also reject Wi-Fi startup while BLE is enabled.

When compiled in, BLE is runtime-disabled by default and can be enabled or
disabled through the local console using `ble on`, `ble off`, and `ble status`.
The fixed 4 KiB input and output queues remain allocated even when BLE is
disabled; only the Bluetooth stack initialization is skipped. The factory
passkey is `004750`, a six-digit passkey and weak shared default. Change it with
`ble passkey <six digits>`; `ble bonds clear` removes existing bonds. Changing
the passkey while BLE is running clears old bonds and requires pairing again.
Do not print the passkey in normal status or logs.

### BLE service

Use an AXLoRaTNC-specific 128-bit service UUID and three characteristics:

| Endpoint | Direction | Operation | Purpose |
| --- | --- | --- | --- |
| KISS input | client to TNC | write with response | Ordered chunks accepted into the bounded TNC RX byte queue |
| KISS output | TNC to client | indicate | Ordered chunks gated by client-granted byte credits |
| Control/status | both | read, write with response, indicate | Version, ownership state, and output-capacity grants |

These are a **custom** service, not Nordic UART Service or Meshtastic's
service. These UUIDs and message formats are the approved v1 contract; all
projects must use the same values. Clients must reject an incompatible
service or protocol version explicitly.

The client discovers the service, verifies its contract and security, enables
output and control indications, and only then writes `HELLO`. Serialize GATT
operations as required by the client stack. Chunk based on the actual
negotiated MTU and each platform's operation limits, not a hardcoded large
size. Support the default small MTU; a larger MTU is an optimization.

Write-with-response and indications provide transport-level confirmation,
but **do not prove a KISS frame was transmitted over LoRa or acknowledged by
an AX.25 peer**. An indication confirmation alone also does not prove that
the application has consumed the bytes. Do not equate any BLE acknowledgement
with radio delivery.

### Backpressure, ownership, and failure

- One external KISS host owns the modem at a time. BLE, serial KISS, and
  Station G2's existing TCP KISS must not simultaneously control the radio.
  Preserve the existing restrictions on active local AX.25 sessions.
- A BLE connection is not necessarily ownership: reserve ownership atomically
  only when the transport is ready. The agreed ready/busy status and
  post-authentication 5-second handshake timeout govern this transition.
- Never silently drop, duplicate, or reorder accepted KISS bytes. Bound both
  directions' queues and process BLE callbacks without blocking the radio loop.
  The contract requires rejecting a write before acknowledgment when the RX
  queue is full, and uses client-granted credits for TNC-to-client traffic.
  The firmware uses ESP-IDF Bluedroid GATTS directly to implement those
  semantics; hardware validation remains required.
- If the bounded capacity contract cannot be maintained, close the
  connection and report an explicit overflow/error rather than silently
  dropping data. Do not claim losslessness across a disconnect.
- A successful KISS input acceptance is not permission to discard it later:
  integrate with the TNC's existing held-frame and radio queue behavior.
  Handle oversized and malformed frames consistently with existing KISS.
- On loss, fail outstanding writes, reset partial KISS frames and per-link
  queues, release ownership, report the transport loss, and let the existing
  session layer handle recovery. Do not replay ambiguous writes automatically:
  the last one may already have reached the TNC.
- The agreed KISS Return behavior closes **only the BLE transport**, not
  the USB console mode. TCP already has separate handling for this.

## Pairing and security

- User workflow: enable BLE on the TNC, choose **Add/scan BLE station** in
  GPNG, select the station, and complete the operating system's pairing prompt.
  GPNG then validates the service and completes the KISS handshake. Also let
  users select an already bonded station. Some operating systems initiate or
  complete pairing only when the application accesses a protected GATT
  endpoint; handle that prompt and report failures. Pairing alone does not mean
  the KISS service is connected or ready.
- The initial default is `004750`: BLE passkeys are six decimal
  digits. Treat it as a passkey, not a four-byte string or hexadecimal
  integer. It is intentionally easy to provision on boards without a screen,
  but anyone who knows it may be able to pair and transmit through the modem;
  users should change it where practical.
- Require the intended authenticated, encrypted, bonded connection for KISS
  access. Check the stack's I/O capabilities and actual pairing method on
  each board and OS: a displayed or configured PIN alone does not guarantee
  authenticated pairing. Never silently fall back to unauthenticated access.
- Provide a local way to remove bonds and recover from a lost passkey or
  stale bond. Explain that both sides may need their bond removed when a key
  changes. Do not expose passkeys in logs or normal status output.
- Do not assume the BLE name or MAC address is globally unique or permanent:
  privacy addresses, duplicate names, and OS-specific identifiers matter.
  Store a platform-supported device identity, show enough detail to resolve
  duplicates, and require reselection if identity is ambiguous.

### Paired, connected, and active station states

Treat these as separate states in the GPNG picker and connection UI:

1. **Paired/bonded:** the operating system has stored BLE keys. This says
   nothing about whether the station is powered, nearby, advertising, or
   connected. Keep it in the paired-station list as offline when it cannot be
   reached; do not remove its selection just because a connection dropped.
2. **Connecting/pairing:** the app is opening a GATT link and may trigger the
   OS pairing prompt. Show pairing/authentication errors distinctly from
   unavailable devices and permission failures.
3. **Connected, not ready:** GATT is connected and the agreed service/security
   checks succeeded, but ownership has not been granted. Subscribe to both
   indication characteristics, send `HELLO`, and wait. `STATUS=idle` is not
   ready.
4. **Ready/active:** only `STATUS.state=1` means this GPNG connection owns the
   KISS transport and may exchange KISS bytes. Show this as the active station.
5. **Busy:** `STATUS.state=2` is a failed ownership attempt, not an active
   session. Show the reason, then expect the firmware to disconnect. The
   firmware reports a reason, not the identity of the competing host.
6. **Disconnected:** clear active/ready state, fail outstanding operations,
   discard partial KISS framing, and preserve the OS bond and selected station.
   Never replay writes whose delivery became ambiguous.

Use the platform's stable device identity for saved selection, not the
advertised name or BLE address alone. The firmware advertises
`AXLoRaTNC-XXXX` in its initial advertisement, where `XXXX` is the final two
bytes of the Bluetooth MAC in uppercase hexadecimal; `ble status` shows the
name. It advertises the agreed service UUID in the scan response. The suffix
makes nearby boards easier to distinguish but can collide and is not a
guaranteed unique identity. A passive scan may not see the service UUID, so
validate the service after connecting. Distinguish the saved paired station
from the app's one live GATT connection in the UI. A busy response does not
reveal which other host owns the modem. If a bond is stale, offer recovery guidance to
remove the OS bond and clear the TNC bond locally (`ble bonds clear`); GPNG
must not store or transmit a passkey outside the OS pairing flow.

On the initial Heltec V4 test, a Samsung tablet and phone did not show the
station in their general Bluetooth settings scans, but the tablet discovered
and bonded with it using nRF Connect. This confirms BLE discovery and bonding
on that combination; it does not establish why the settings scans omitted the
station. nRF Connect was a diagnostic tool, not a customer prerequisite.

## AXLoRaTNC responsibilities

**Starting points:** `src/tnc/tnc.cpp`, `src/tnc/tnc.h`,
`src/tnc/wifi_kiss.cpp`, `src/ax25/ax25_kiss.*`, and the two Heltec variant
configuration files. The existing TCP path and its exclusive ownership logic
are useful prior art, not a drop-in BLE implementation. In particular,
`handleKiss(..., bool fromTcp)` and output routing currently distinguish TCP
from serial; extend transport identity and routing deliberately.

1. Implemented for the Heltec V3/V4 ESP32-S3 builds using ESP-IDF Bluedroid
   GATTS directly. BLE is off by default and the stack is not initialized
   while disabled; relay and unsupported builds exclude the BLE code.
2. Provide serial-console configuration/status for enabling, disabling,
   provisioning and clearing bonds. Persist settings using the existing
   settings patterns. Report failures and avoid echoing passkeys. Define
   whether changes require restart and how a headless device is provisioned.
3. Advertise a recognizable name and the agreed service. Implement security,
   service discovery, the agreed readiness/busy handshake, and BLE lifecycle.
4. Feed incoming bytes to a **per-connection** KISS decoder. Route decoded
   frames into the existing KISS handling and held-frame backpressure path.
   Route outgoing KISS frames back to the owner, not to serial or TCP as well.
   BLE callbacks must hand off safely to the TNC service context.
5. Bound memory, handle disconnects and partial frames, and expose actionable
   status/errors. A slow or disconnected client must not block LoRa service,
   transmit timing, or other existing TNC modes.
6. Measure firmware size, free heap, queue high-water marks, and power with
   BLE off, advertising, and connected. Test real Heltec V3 and V4 hardware
   under radio traffic. Assess Wi-Fi/BLE coexistence on Station G2 separately;
   do not assume coexistence or port the Wi-Fi-only code unchanged.

## GPNG Android responsibilities: first client

**Target:** the Rust port, not the older Java prototype. The port's
`src/tnc/drivers/kiss.rs` already selects TCP or Android USB, and
`src/tnc/android_usb.rs` talks through JNI to
`android-egui/app/src/main/java/org/gpng/rust/UsbSerialBridge.java`.
`android-egui/app/src/main/AndroidManifest.xml` is the package manifest.

1. Add `BLE` alongside the existing KISS TCP and USB choices in the Radio
   setup. Provide an in-app, user-initiated BLE scan for unpaired stations and
   show OS-bonded stations separately. Stop scanning after a bounded period or
   when the user selects a device; allow retry. Support explicit selection and
   reselection, retain a suitable platform identity, and show the paired/offline,
   connecting, connected but not ready, ready/active, busy,
   pairing/permission failure, and disconnected states.
2. Implement an Android BLE GATT bridge, likely Java/JNI following the USB
   bridge's lifecycle, with a Rust transport adapter. Java handles asynchronous
   Android BLE callbacks, bonding, and GATT operations; Rust's existing KISS
   driver continues to own framing and the AX.25 session layer. Do not access
   `/dev` serial devices or require a virtual COM port.
3. Support the port's Android API 23 minimum and target configuration. Declare
   and request the appropriate permissions by Android version. For direct BLE
   scanning on Android 12+ with a current target SDK, request the applicable
   Nearby Devices scan and connect permissions; older Android versions may
   require location permission/services for scanning. Request only permissions
   needed for the action, explain them, and handle denial and Bluetooth being
   disabled without repeated prompts. Consider Companion Device Manager on
   API 26+ as an alternative discovery UI, with an API 23-25 path; association
   alone does not connect or prove a Bluetooth bond.
4. Connect to the selected discovered or bonded device, let Android handle any
   passkey prompt, discover and validate the service, establish security,
   subscribe to both indication characteristics, and complete the `HELLO`
   handshake. Do not rely solely on a service-UUID scan filter: the current
   firmware puts that UUID in the scan response. Validate the UUID after
   connecting, and handle duplicate names. Treat only `STATUS.state=1` as
   ready; handle idle and busy (including its reason and subsequent disconnect)
   explicitly. Serialize Android GATT operations, respect negotiated MTU,
   bridge bounded queues to Rust, and surface asynchronous failures and
   timeouts.
5. Integrate with existing reconnect and application lifecycle behavior.
   Cleanly close on Exit; handle Bluetooth toggles, out-of-range and stale
   bonds. Android may suspend or terminate background work: do not promise
   persistent background connections without a separately designed and
   permission-compliant foreground-service lifecycle.
6. Keep TCP/USB behavior and settings intact. Do not apply serial-only DTR,
   baud, console-entry scripts, or USB startup-drain logic to BLE. Adapt any
   code that currently treats every non-TCP transport as serial, including
   selection, close, refresh, labels, and configuration persistence.

## GPNG desktop responsibilities: second client

**Starting points:** `src/tnc/drivers/kiss.rs`, `src/tnc/serial.rs`,
`src/tnc/tcp.rs`, `src/config.rs`, and `src/ui/gui.rs`.

1. Add a BLE transport selection, discovery/pairing workflow, and
   OS-bonded-device picker without changing existing serial/TCP defaults.
   Distinguish paired/offline, connected but not ready, ready/active, busy,
   and disconnected; show a clear unsupported/unavailable state on computers
   without a working BLE adapter.
2. Choose a maintained cross-platform BLE client or platform-specific
   implementation after checking OS support, pairing/discovery behavior,
   packaging, and licensing. State supported desktop OS versions explicitly;
   do not assume all platforms enumerate bonded BLE devices identically.
3. Implement a BLE link adapter for the existing KISS driver: discovery,
   encrypted connection, service validation, serialized operations,
   flow control, stream reassembly, close, and explicit error reporting.
   Do not route BLE through serial-port DTR pulses, serial refresh, baud
   handling, or KISS command-mode scripts.
4. Integrate device selection and identity into configuration and UI;
   preserve existing configurations and reconnect policy. Avoid storing a
   passkey in GPNG configuration; use OS bonding.

## Integration and validation

1. **Contract first:** document UUIDs, versioning, security, handshake, queue
   capacities, flow control, timeout/error semantics, Return, and bond recovery.
   The table above corrects the original UUID transcription to match the
   firmware. Desktop integration remains outstanding.
2. **Firmware + Android:** build with BLE off and on; compare resource use.
   On a real Android device, use only GPNG and the system pairing prompt to
   discover and bond with Heltec V3 and V4; do not rely on a separate BLE
   diagnostic app or a general Bluetooth-settings scan. Also select an
   existing bond, connect, exchange UI and connected AX.25 traffic, and test
   close/reconnect. Validate on real hardware, not only an emulator. Use a
   legal RF setup or appropriate dummy loads.
3. **Desktop:** implement and test the same service against the same firmware;
   cover at least the intended first desktop OS and document other OS status.
4. **Failure and regression tests:** default/small and larger MTUs; fragmented
   and back-to-back KISS frames including escaped bytes; full queues in both
   directions; busy ownership; wrong passkey, denied permissions and stale
   bonds; disconnect during a partial frame or write; Bluetooth toggling and
   out-of-range; duplicate device names; repeated reconnect; and cleanup on
   app exit. Confirm errors are visible and no partial frame leaks across
   sessions. Exercise radio timing under load and ensure no watchdog resets.
5. **Compatibility:** verify BLE disabled builds, existing serial/TCP and
   WA8DED behavior, USB console access, and settings migration. Verify
   simultaneous access is refused according to the agreed ownership rules.

## Remaining implementation and validation gates

- Contract approval is complete. Any wire-format changes require a versioned
  revision before client implementations depend on them.
- Builds confirm the ESP-IDF Bluedroid GATTS implementation compiles for V3/V4;
  V4 scanning, pairing and connecting were confirmed with GPNG Android.
  Validate bidirectional traffic, ATT queue-full rejection, indication and
  credit behavior on actual boards and client operating systems.
- Hardware-retest the BLE TX echo fix: successful radio transmission no longer
  sends the console KISS echo to BLE. The client's own TX monitor is separate.
- Measure flash, heap, queue high-water marks, and power with BLE off,
  advertising, and connected. The console reports current queue use and free
  heap; high-water and power measurements remain to be collected.
- Runtime Wi-Fi/BLE switching is not implemented in the supported images.
  `ble off` retains the initialized stack until reboot; any future image
  exposing both transports must enforce mutual exclusion in both directions.
- Console enable/disable takes effect immediately, while freeing the BLE
  controller/host resources requires reboot. Passkey changes while enabled
  clear existing bonds; after a reboot with BLE disabled, temporarily enable
  BLE before clearing bonds.
- Android scan/pair is implemented in GPNG; the first supported desktop OS
  remains a client-project decision. A separate diagnostic app must not be needed.
- Keep reconnect policy explicit; do not automatically replay ambiguous
  writes or promise recovery of an interrupted AX.25 session.

References: [Meshtastic client API](https://meshtastic.org/docs/development/device/client-api/)
illustrates a different BLE-specific application protocol; it is not the
agreed wire protocol. See also the existing [KISS description](../README.md)
and [Wi-Fi KISS implementation](../src/tnc/wifi_kiss.cpp), Android's
[BLE scanning guide](https://developer.android.com/develop/connectivity/bluetooth/ble/find-ble-devices)
and [Bluetooth permissions guide](https://developer.android.com/develop/connectivity/bluetooth/bt-permissions).
