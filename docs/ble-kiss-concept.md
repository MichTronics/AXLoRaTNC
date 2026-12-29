# BLE KISS concept: AXLoRaTNC, GPNG Android, and GPNG desktop

Status: **v1 firmware and Android client implemented; hardware validation in
progress**. A successful BLE session between GPNG Android and AXLoRaTNC on a
Heltec V4 has been reported. Other hardware cases still need validation.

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
unchanged when BLE is disabled. `HAS_BLE` is hardware metadata: it does not
implement a service or prove that a board's firmware has sufficient resources.
SenseCAP Solar is currently a relay-only profile and does not provide BLE KISS.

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

BLE KISS is compiled into the non-relay builds for Heltec V3 and V4,
HTIT-WB32LAF, T-Beam SUPREME, Station G2, RAK3112 and LilyGo T3 V1.6.1.
The previous Bluedroid
backend was confirmed in a Heltec V4 GPNG Android session. The NimBLE backend
preserves the v1 contract; the unchanged Android client has since paired and
connected on V4, with authenticated bonding, KISS ownership and RF TX confirmed.
Sustained bidirectional traffic and other boards still need hardware testing.
Original ESP32 DevKit V1 and T-Beam profiles remain non-BLE.
The standard `lilygo_t3_v161` firmware includes BLE and links successfully by
allocating the full TNC from heap at startup, with explicit radio shutdown
on allocation failure; no radio features or queue sizes are reduced.
Real T3 startup, GPNG Android pairing/connection, and RF RX/TX have been
confirmed; long-duration traffic testing remains outstanding.
SenseCAP Solar is a relay-only profile and is
excluded. `HAS_BLE` describes hardware capability, not implemented support.
Relay builds exclude the BLE service. The stack is not initialized unless BLE
is enabled at runtime.

Wi-Fi and BLE must not be active together on a radio that cannot support
coexistence. BLE startup fails while Wi-Fi is active; neither transport
silently shuts down the other. Station G2 has both BLE and Wi-Fi controls:
turn Wi-Fi off before enabling BLE; after `ble off`, reboot before enabling
Wi-Fi because the BLE controller/host remains initialized until reboot.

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
  The firmware uses NimBLE-Arduino 2.5.1 initialization/security and raw
  NimBLE GATT access callbacks, rather than an after-acknowledgment
  characteristic callback. ATT errors reject a complete value before success.
  Hardware client validation remains required.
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
`src/tnc/wifi_kiss.cpp`, `src/ax25/ax25_kiss.*`, and the ESP32-S3 variant
configuration files. KISS transport identity distinguishes serial, TCP and
BLE so each can route output and release ownership correctly.

1. Implemented using NimBLE-Arduino 2.5.1 and raw NimBLE GATT callbacks.
   BLE is off by default and the stack is not initialized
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
   BLE off, advertising, and connected. Test every newly enabled board under
   radio traffic, including Station G2 Wi-Fi/BLE switching.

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
- NimBLE replaces Bluedroid without changing UUIDs, characteristic properties,
  eight-byte control messages, credits, queues or six-digit passkeys.
  Security requires authenticated bonding with 16-byte keys; Secure Connections
  is mandatory and legacy pairing is compiled out. Authenticated CCCD access
  uses NimBLE 2.5.1's internal `ble_gatts_set_clt_cfg_perm_flags` API, so keep
  the dependency pinned and retest this when upgrading it.
  For fresh pairing, forget the device in Android and explicitly run
  `ble bonds clear` on the modem. A remaining modem-side bond rejects
  replacement pairing before Android shows a passkey dialog. Bond clearing
  pauses advertising because NimBLE cannot remove identity keys while
  advertising, then resumes it. Firmware does not silently clear bonds.
  Validate bidirectional traffic, ATT queue-full rejection, indication and
  credit behavior on actual boards and client operating systems.
- The standard T3 firmware includes BLE and passes basic hardware checks,
  including
  startup heap allocation, GPNG Android and RF RX/TX. Preserve the existing
  non-BLE profiles for other classic ESP32 boards while extended traffic
  testing remains outstanding.
  Its static RAM report excludes the heap-allocated TNC.
- Hardware-retest the BLE TX echo fix: successful radio transmission no longer
  sends the console KISS echo to BLE. The client's own TX monitor is separate.
- Measure flash, heap, queue high-water marks, and power with BLE off,
  advertising, and connected. The console reports current queue use and free
  heap; high-water and power measurements remain to be collected.
- Station G2 enforces Wi-Fi/BLE mutual exclusion in both directions.
  `ble off` retains the initialized stack until reboot.
- Console enable/disable takes effect immediately, while freeing the BLE
  controller/host resources requires reboot. Passkey changes while enabled
  clear existing bonds; after a reboot with BLE disabled, temporarily enable
  BLE before clearing bonds.
- Android scan/pair is implemented in GPNG; the first supported desktop OS
  remains a client-project decision. A separate diagnostic app must not be needed.
- Keep reconnect policy explicit; do not automatically replay ambiguous
  writes or promise recovery of an interrupted AX.25 session.

### NimBLE migration measurements

Same Heltec V4 settings, BLE enabled and advertising, disconnected with empty
4 KiB queues:

| Measurement | Bluedroid | NimBLE |
| --- | ---: | ---: |
| Firmware flash bytes | 1,119,328 | 771,545 |
| PlatformIO static RAM bytes | 151,400 | 136,488 |
| `ble status` free heap bytes | 155,232 | 187,096 |

NimBLE frees 31,864 additional heap bytes in that state. These are not
connected-traffic, high-water or power measurements.
Flash/static RAM values are from the current build; V4 heap samples precede
the final disconnect-diagnostic adjustment.

Before BLE was included, the non-BLE T3 build used 548,049 flash bytes and 118,616
static RAM bytes. The standard BLE-enabled T3 build uses 752,245 flash bytes
and 39,684 static
RAM bytes **plus its full heap-allocated TNC**. With a static TNC, NimBLE still
overflowed the classic ESP32 link region by 18,016 bytes, so the host-library
change alone was insufficient.

Backend regression tests can be run on a Heltec V4 with
`pio test -c test/ble-platformio.ini -e heltec_v4_ble_test --upload-port COM5 --test-port COM5`.
This replaces the running firmware; restore it with
`pio run -e heltec_v4 -t upload --upload-port COM5`.
These callback/queue tests are not a substitute for a real GPNG BLE session.
The initial ten backend tests passed on the V4, covering authentication/ownership
guards, queue-full rejection without partial acceptance, credits, control
status shape, busy/version responses, indication confirmation, link cleanup,
bond deletion while advertising, and registration of the standard Generic
Access (`0x1800`), Generic Attribute (`0x1801`) and custom KISS services.
Production firmware was restored on COM5; advertising, BLE off/on and escaped
KISS control discovery/configuration replies were also verified over USB.
The test computer has no Bluetooth adapter. The first Android retry exposed
a stale modem-side bond and NimBLE's advertising restriction on bond deletion;
the regression verifies explicit bond clearing while advertising. After clearing
both sides, the unchanged GPNG Android build displayed the passkey prompt and
connected. Firmware logs confirmed authenticated bonding and a successful
23-byte RF transmission; `ble status` confirmed `connected=1 owner=1` with empty
queues. Sustained bidirectional traffic and reconnect endurance remain outstanding.

### LilyGo T3 V1.6.1 hardware validation

The BLE-enabled firmware, now included in `lilygo_t3_v161`, was flashed and
tested on an actual
T3 over COM4. The full TNC successfully allocates from heap, and the SX1276
initializes normally. Three hardware resets retained enabled BLE and resumed
advertising without allocation failures or crashes.

Observed free heap with empty transport queues:

| State | Free heap bytes |
| --- | ---: |
| BLE not yet initialized | 64,920 |
| Advertising after reset, before pairing | 47,140 |
| Advertising after console configuration reads, before pairing | 46,956 |
| Final bonded GPNG session, connected with KISS ownership | 46,728 |
| After the final manual disconnect | 46,728 |

The unchanged GPNG Android build paired and connected. Firmware confirmed
authenticated bonding and `connected=1 owner=1`; sampled heap stayed at
46,728 bytes during the final session. Real radio RX (91 bytes) and TX
(23 and 36 bytes) succeeded. The first RX/TX check reported no queue drops,
CRC failures or RX restart failures.

Serial KISS discovery with an escaped request ID and 64 consecutive complete
configuration snapshots passed, with unchanged free heap and zero RF
transmissions. These checks do not certify long-duration or saturated traffic.

The ten original backend regressions passed twice on a clean T3. Its empty
bond store exposed a fixture dependency on an existing bond: the test now
creates both local and peer security records and resets only its own fixture
peer before reuse. The final suite passed ten checks, including a new
disconnect regression; bond deletion was explicitly skipped to preserve the
existing Android pairing. Clear client bonds explicitly to exercise that
destructive case.

Manual disconnect testing exposed NimBLE's `BLE_HS_EALREADY` result being
misreported as a failure. The firmware now treats an already-pending
disconnect as normal rather than scheduling a failed-request retry.
The final GPNG session disconnected normally and returned to advertising.

Run T3 backend tests with
`pio test -c test/ble-platformio.ini -e lilygo_t3_v161_ble_test --upload-port COM4 --test-port COM4`.
Restore normal firmware with
`pio run -e lilygo_t3_v161 -t upload --upload-port COM4`.
There is a single standard T3 firmware with BLE included, disabled at runtime
by default. All radio features remain unchanged; relay firmware excludes BLE.

References: [Meshtastic client API](https://meshtastic.org/docs/development/device/client-api/)
illustrates a different BLE-specific application protocol; it is not the
agreed wire protocol. See also the existing [KISS description](../README.md)
and [Wi-Fi KISS implementation](../src/tnc/wifi_kiss.cpp), Android's
[BLE scanning guide](https://developer.android.com/develop/connectivity/bluetooth/ble/find-ble-devices)
and [Bluetooth permissions guide](https://developer.android.com/develop/connectivity/bluetooth/bt-permissions).
