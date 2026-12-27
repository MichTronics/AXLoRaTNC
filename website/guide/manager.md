# Node Manager

<a href="../manager/" target="_self">Open Node Manager</a> to configure a flashed node or monitor packet traffic. **Try demo** works without hardware and stores changes only until you exit.

## Connect over USB

1. Close the installer, serial monitor and any KISS or WA8DED host. Keep the USB data cable attached. Opening a port may restart some boards.
2. Open the manager in desktop Chrome or Edge over HTTPS or localhost. Click **Connect node** and choose the normal USB serial port. On SenseCAP, wait for the application port after DFU.
3. Check the callsign and board. If you have several nodes, disconnect before switching ports. The manager works with one node at a time.
4. Export the current settings before editing. Set a unique callsign, match the network radio settings and observe local limits. TX power is the radio setting before any external amplifier.
5. Select **Review changes**, check the target and save. Changes apply one by one. Keep USB connected until readback completes. If interrupted, read the node again to check what was saved.

If there is no reply, reset into console mode at 115200 baud. Recent older firmware with the standard console responses works in **legacy console** mode. Install current firmware for JSON, restart, board defaults, relay manager and Station G2 Wi-Fi support.

## Backups and monitoring

Export saves the last settings read from the node. Import stages a backup for review. Passwords and BBS messages are excluded. Wi-Fi SSIDs, callsigns and position beacons may identify a station. Keep backups private. Board defaults preserve credentials and mail.

Monitor shows packet activity, RSSI and SNR, MHeard, routes and BBS headers. Reception on relay profiles and when a TCP client owns KISS may not appear in the USB packet stream. Opening Console suspends polling. Console commands act immediately. Read settings again after using it.

## Serial protocol

In console mode send one ASCII line at a time. Responses begin with `@AXL <id> ` followed by a JSON object. Use a unique hexadecimal ID of 1–16 characters. Requests without an ID default to 0 for reads.

```text
config get a1
config set a2 callsign "N0CALL-1"
config set a3 sf 7
config export a4
config import a5 beacon false
config defaults a6
config monitor a7
config reboot a8
```

Get and export return the same schema-1 snapshot. Set and import accept one field and one printable ASCII JSON string, decimal number or boolean per line. This keeps requests within the 255-byte console limit. A write returns an ok flag or an error. Read back the snapshot to verify. Defaults only reads the board defaults. Reboot immediately restarts the board.
