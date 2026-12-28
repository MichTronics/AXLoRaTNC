# BLE KISS concept: AXLoRaTNC, GPNG Android, and GPNG desktop

Status: **proposal, not implemented or a finalized wire specification**.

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

Allow GPNG to select a previously paired AXLoRaTNC and exchange standard KISS
data over Bluetooth Low Energy (BLE). No virtual COM port, Bluetooth Classic
SPP, Meshtastic compatibility, or new AX.25 protocol is required. BLE connects
the local client to the modem; LoRa still carries the over-the-air frames.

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

### Proposed BLE service

Use an AXLoRaTNC-specific 128-bit service UUID and two characteristics:

| Endpoint | Direction | Proposed operation | Purpose |
| --- | --- | --- | --- |
| KISS input | client to TNC | write with response | Ordered chunks of KISS bytes |
| KISS output | TNC to client | indicate | Ordered chunks of KISS bytes |

These are a **custom** service, not Nordic UART Service or Meshtastic's
service. Generate and publish stable UUIDs and the precise characteristic
permissions in this document when the v1 contract is approved; do not have
the projects choose them independently. A version/capability or status
characteristic may be needed for ownership and flow control; define its exact
format and behavior before implementation rather than assuming it exists.
Clients must reject an incompatible service or protocol version explicitly.

The client discovers the service, verifies its contract and security, enables
output indications, and only then considers KISS ready. Serialize GATT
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
  only when the transport is ready. Refuse a busy request explicitly, and
  release ownership on disconnect, failure, or timeout. Define a concrete
  ready/busy handshake and its timeout before freezing v1.
- Never silently drop, duplicate, or reorder accepted KISS bytes. Bound both
  directions' queues and process BLE callbacks without blocking the radio loop.
  Define how the peripheral rejects or delays a write **before** its bytes
  are acknowledged when its RX queue is full. Verify that the chosen BLE
  stack can actually implement the chosen response semantics.
- For TNC-to-client traffic, define receiver-capacity signaling or another
  bounded end-to-end backpressure mechanism; indication confirmation by
  itself is not sufficient. If the agreed capacity contract cannot be
  maintained, close the connection and report an explicit overflow/error
  rather than silently dropping data. Do not claim losslessness across a
  disconnect.
- A successful KISS input acceptance is not permission to discard it later:
  integrate with the TNC's existing held-frame and radio queue behavior.
  Handle oversized and malformed frames consistently with existing KISS.
- On loss, fail outstanding writes, reset partial KISS frames and per-link
  queues, release ownership, report the transport loss, and let the existing
  session layer handle recovery. Do not replay ambiguous writes automatically:
  the last one may already have reached the TNC.
- Decide and document the BLE interpretation of KISS Return (`C0 FF C0`):
  it must close or release **only the BLE transport**, not accidentally switch
  the USB console mode. TCP already has separate handling for this.

The exact handshake, capacity units, initial credits, acknowledgements,
maximum queue sizes, and timeout/error behavior remain **design decisions to
resolve and test before implementation**. If the selected stack cannot expose
the necessary rejection or flow-control behavior, revise the contract for all
three projects rather than introducing a success-shaped fallback.

## Pairing and security

- User workflow: enable BLE on the TNC, pair using the operating system where
  supported, then select that bonded device in GPNG. Some operating systems
  initiate or complete pairing only when the application accesses a protected
  GATT endpoint; handle that prompt and report failures. Pairing alone does
  not mean the KISS service is connected or ready.
- The requested initial default is `004750`: BLE passkeys are six decimal
  digits, and `47 50` are the ASCII hex values for `G` and `P`. Treat it as
  a passkey, not a four-byte string or hexadecimal integer.
- A known, shared default is **weak**: anyone who knows it may be able to
  pair and transmit through the modem. Make the passkey changeable; prefer a
  unique, randomly generated passkey where the board's display or another
  secure provisioning path permits. Avoid hardcoding an unchangeable secret.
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

## AXLoRaTNC responsibilities

**Starting points:** `src/tnc/tnc.cpp`, `src/tnc/tnc.h`,
`src/tnc/wifi_kiss.cpp`, `src/ax25/ax25_kiss.*`, and the two Heltec variant
configuration files. The existing TCP path and its exclusive ownership logic
are useful prior art, not a drop-in BLE implementation. In particular,
`handleKiss(..., bool fromTcp)` and output routing currently distinguish TCP
from serial; extend transport identity and routing deliberately.

1. Add an optional BLE peripheral for the supported ESP32-S3 builds using a
   suitable supported BLE stack. Keep it off by default and avoid BLE stack
   initialization when disabled; use a build option if needed to avoid code
   and memory cost on unsupported builds.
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
   setup. List bonded devices, support explicit selection and reselection,
   retain a suitable platform identity, and show connecting, ready, busy,
   pairing/permission failures, and disconnected states.
2. Implement an Android BLE GATT bridge, likely Java/JNI following the USB
   bridge's lifecycle, with a Rust transport adapter. Java handles asynchronous
   Android BLE callbacks, bonding, and GATT operations; Rust's existing KISS
   driver continues to own framing and the AX.25 session layer. Do not access
   `/dev` serial devices or require a virtual COM port.
3. Support the port's Android API 23 minimum and target configuration. Declare
   and request the appropriate permissions by Android version. Android 12+
   requires runtime Nearby Devices permissions as applicable; older Android
   versions may require location permission/services for **scanning**.
   Listing bonded devices and scanning have different requirements. Do not
   request scanning or location permissions unless the chosen workflow needs
   them; handle denial and Bluetooth being disabled without repeated prompts.
4. Connect, discover and validate the service, establish security, subscribe
   to indications, and complete the agreed ownership/flow-control handshake.
   Serialize Android GATT operations, respect negotiated MTU, bridge bounded
   queues to Rust, and surface asynchronous failures and timeouts.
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

1. Add a BLE transport selection and bonded-device picker without changing
   existing serial/TCP defaults. Show a clear unsupported/unavailable state
   on computers without a working BLE adapter.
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

1. **Contract first:** agree on UUIDs, versioning, security, handshake, queue
   capacities, flow control, timeout/error semantics, Return, and bond recovery.
   Document byte-level formats and representative test vectors here before
   merging implementations. All three projects use the same contract.
2. **Firmware + Android:** build with BLE off and on; compare resource use.
   Pair a real Android device with Heltec V3 and V4, select the bonded device
   in the Rust port, connect, exchange UI and connected AX.25 traffic, and
   test close/reconnect. Validate on a real phone or tablet, not only an
   emulator. Use a legal RF setup or appropriate dummy loads.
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

## Open decisions before implementation

- Exact v1 UUIDs, protocol version representation, ownership handshake and
  bounded bidirectional flow-control protocol.
- Concrete stack/library and build flags for ESP32-S3, plus RAM/flash/power
  budgets based on measurements. Other platforms require separate decisions.
- Whether BLE enablement and passkey changes take effect immediately or after
  restart, and whether a shared default is acceptable for the first release.
- Android paired-device picker behavior across supported versions, and which
  desktop OS is the first supported target.
- User-facing reconnect policy and what to show for an interrupted AX.25
  session; no promise of automatic recovery from an ambiguous write.

References: [Meshtastic client API](https://meshtastic.org/docs/development/device/client-api/)
illustrates a different BLE-specific application protocol; it is not the
proposed wire protocol. See also the existing [KISS description](../README.md)
and [Wi-Fi KISS implementation](../src/tnc/wifi_kiss.cpp).
