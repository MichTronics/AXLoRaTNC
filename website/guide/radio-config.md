# Radio config

All radio parameters are set from the serial console and persisted in NVS.

## Show current config

```text
radio
```

Displays frequency, bandwidth, SF, CR, TX power, and live RSSI/SNR.

## Set parameters

```text
radio freq 869.480    # MHz
radio bw   125        # kHz — valid: 7.8 10.4 15.6 20.8 31.25 41.7 62.5 125 250 500
radio sf   7          # spreading factor 6–12
radio cr   5          # coding rate denominator: 5=4/5  6=4/6  7=4/7  8=4/8
radio power 22        # dBm
radio reset           # restore variant defaults
```

Changes are applied immediately and written to NVS.

On the **Heltec V4 OLED**, `radio power` sets the SX1262 drive level before
amplification. It defaults to 10 dBm. The 22 dBm example above sets the
maximum drive, and the power at the antenna connector can be higher.

## Quick profiles

```text
profile fast      # txdelay=0 p=255 slot=1 fulldup=0 duty=off   (lab/bench only)
profile normal    # txdelay=30 p=63 slot=10 fulldup=0 duty=on
```

::: warning
`profile fast` disables the duty-cycle guard. Use it only on a dummy load or shielded lab setup. On 869 MHz in EU/NL the duty-cycle guard must remain enabled during normal operation.
:::

## Duty-cycle guard

```text
duty          # show the rolling window and queue status
duty on       # enable (default)
duty off      # disable (lab only)
duty 9.5      # enable and save a 9.5% limit
duty 1        # set 1 % limit
duty 0.1      # set 0.1 % limit
```

The 869 MHz profiles default to 9.5% and the 433 MHz profile to 1%. Saved
limits and the on/off setting survive a firmware update. `profile normal`
restores the board default. Check the permitted limit when changing bands.
The guard shares one budget across frequencies and all modes.

RadioLib estimates airtime from the complete AX.25 frame including FCS, the
LoRa preamble, header, CRC and active modulation settings. Short messages
use their actual length. Every RF transmission, including a retry, beacon,
digipeater transmission or acknowledgment, draws on the same budget.
Reception and local loopback use none. A radio error after a TX attempt
counts against the budget because transmission may already have started.

At 9.5% the budget is 342 seconds in the last hour. Data frames can use
324.9 seconds before the final 17.1 seconds are reserved for supervisory
and non-UI unnumbered frames such as RR and UA. All frames must fit the
remaining budget. The modem also observes the listening windows below,
even with duty-cycle accounting enforcement disabled.

- `duty` reports estimated airtime, remaining time including the reserve,
  time available for data, successful packets in the window and the last
  TX attempt's airtime. `WAITING` includes the earliest budget retry time.
- `stats` counts each frame delayed by the guard once in `duty_deferred`.
  `duty_drops` counts frames that cannot fit even an empty budget or have
  an invalid airtime estimate. Both counters run from startup.
- OLED page 7 shows usage, the limit and the remaining time. `CTRL` means
  only the control reserve is left. `FULL` means the budget is exhausted.

The TNC groups transmissions over intervals shorter than 10 seconds. Each
group expires one hour after its last transmission ends. This can delay
the release of airtime by up to 10 seconds. Changing the limit or turning
the guard off and on preserves the history, including lab transmissions.
History is held in RAM and starts empty after reboot. Allow for any airtime
used in the preceding hour before resuming transmissions.

## KISS timing parameters

The modem applies the same radio timing on the LoRa station and bridge.
The bridge can publish to iNET immediately. A KISS host can override the
saved settings when opening a connection. Check the effective values with
`stats`. TxDelay and SlotTime use units of 10 ms.

| Parameter | Initial value | `profile normal` |
|---|---:|---:|
| TxDelay | 0 | 30 |
| Persistence | 255 | 63 |
| SlotTime | 20 | 10 |
| FullDuplex | 0 | 0 |

In half duplex the modem observes all of the following deadlines, which
can overlap.

- A new frame waits at least TxDelay from entry into the queue.
- After receiving a packet, wait for the longest of 100 ms, TxDelay and
  SlotTime. This also applies to an immediate reply from an iNET server.
- After completing TX, restart RX immediately. Listen for the longest of
  200 ms, TxDelay and SlotTime, plus 50 ms. This applies to every queued
  frame. For example, T=40 and W=20 give 400 ms after RX and 450 ms after TX.
- Persistence gives a transmit probability of (P+1)/256 per clear-channel
  attempt. A failed draw adds one slot, with a 10 ms minimum.
- A detected LoRa reception postpones TX. The SX1262 checks preamble and
  header IRQs, and the SX1276 checks signal detection and synchronization
  in its modem status. The SX1276's RX-ongoing bit alone does not block TX:
  it can stay set while continuous reception is idle. Both stay in receive
  mode during the check. Concurrent starts can still collide.

FullDuplex=1 bypasses the host CSMA delays. The radio still observes a
100 ms guard after RX, a 50 ms gap after TX and ongoing reception checks.
Use half duplex for a single-radio bridge.

### Checking a busy bridge

Compare `stats` before and after a burst on both modems.

| Counter | Meaning |
|---|---|
| `tx_active`, `tx_wait_max_ms` | TX in progress and longest queue wait before launch |
| `rx_busy` | Attempts postponed by reception or receiver recovery |
| `kiss_held`, `kiss_stalls` | A decoded KISS frame is waiting for space, and how often that happened |
| `queue_full_drops` | Frames rejected because the target queue was full |
| `tx_retries` | Safe pre-launch retries after 50, 100 and 200 ms |
| `tx_timeouts` | TX completion could not be confirmed. Airtime is charged and AX.25 handles retransmission |
| `rx_restart_fail`, `rx_recovered` | Failed RX starts and subsequent recoveries |

After an RX restart failure, the modem blocks transmission and retries RX
every 50 ms. Four consecutive failures trigger radio reinitialization after
five seconds. A confirmed transmission remains successful even if RX needs
recovery. Use `duty` to distinguish a budget wait from radio turnaround.
