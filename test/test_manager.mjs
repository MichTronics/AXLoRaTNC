// Run with node --test test/test_manager.mjs
import test from 'node:test'
import assert from 'node:assert/strict'
import { Decoder, Link, legacyConfig } from '../website/public/manager/serial.js'
import { aprs, importSettings, plan, valid } from '../website/public/manager/settings.js'

const consoleDump = [
  'AXLoRaTNC local=N0CALL-1 variant=lilygo_t3_v161 radio=SX1276',
  'freq=869.4625 corr=+0.0 kHz bw=62.5 sf=7 cr=4/5 pwr=14 RSSI=-90.0 SNR=5.0',
  'beacon=on dest=CQ interval_s=600 tx=1 drops=0 text="AXLoRaTNC LoRa AX.25"',
  'beacon path=off',
  'digipeat=off mode=ui alias=off wide=1 tx=0 ui_tx=0 conn_tx=0 dupes=0 drops=0',
  'netrom=off alias=AXLORA ident="AXLoRaTNC NET/ROM node" interval_s=1800 broadcasts=0 routes_heard=0',
  'duty=off 1.0000% window=60min actual=0.0046%',
].join('\n')
const device = legacyConfig(consoleDump)

test('legacy console recognises board, guard, path and correction', () => {
  assert.equal(device.settings.correction, 0)
  assert.equal(device.settings.frequency, 869.4625)
  assert.equal(device.settings.digiAlias, '')
  assert.equal(device.settings.guard, false)
  assert.equal(device.settings.path, '')
  assert.equal(device.settings.beacon, true)
  assert.throws(() => legacyConfig(consoleDump.split('netrom')[0]))
})

test('cross-board imports are checked against the target, without changing its state', () => {
  const restore = (settings) => importSettings({ schema: 1, settings }, device)
  assert.throws(() => restore({ power: 22 }))
  assert.throws(() => restore({ password: 'secret' }))
  assert.throws(() => restore({ text: 'x\rmode kiss' }))
  assert.throws(() => restore({ sf: '7' }))
  assert.throws(() => restore({ path: 'A,B,C,D,E,F,G' }))
  assert.throws(() => restore({ callsign: 'BAD-16' }))
  assert.equal(restore({ callsign: 'test-0' }).callsign, 'TEST')
  assert.equal(device.settings.callsign, 'N0CALL-1')
  assert.deepEqual(restore(device.settings), device.settings)
  assert.equal(valid('duty', 0, device), false)
})

test('only changed values are sent, with guard restored and Wi-Fi off for credentials', () => {
  const before = device.settings
  assert.deepEqual(plan(before, { ...before }, true), [])
  assert.deepEqual(plan(before, { ...before, duty: 5 }, true), [
    ['duty', 5],
    ['guard', false],
  ])
  assert.deepEqual(plan(before, { ...before, duty: 5 }, false), [['duty', 5]])
  const wifi = { ...before, wifi: 'ap', ssid: 'one' }
  assert.deepEqual(plan(wifi, { ...wifi, ssid: 'two' }, false), [
    ['wifi', 'off'],
    ['ssid', 'two'],
    ['wifi', 'ap'],
  ])
})

test('APRS coordinate rounding carries into degrees', () => {
  assert.equal(aprs(51.999999, -4.5, '/>', 'Test'), '!5200.00N/00430.00W>Test')
  assert.throws(() => aprs(NaN, 1, '/>', ''))
})

test('KISS payloads stay separate from serial replies across chunk boundaries', () => {
  const lines = [],
    packets = []
  const decoder = new Decoder(
    (line) => lines.push(line),
    (packet) => packets.push(packet),
  )
  const addr = (call) => [...call.padEnd(6)].map((c) => c.charCodeAt(0) << 1)
  const frame = [192, 0, ...addr('CQ'), 96, ...addr('TEST'), 97, 3, 240, 65, 219, 220, 10, 66, 192]
  const text = new TextEncoder()
  for (const byte of [...text.encode('part'), ...frame, ...text.encode('ial\r\n')]) decoder.feed([byte])
  assert.deepEqual(lines, ['partial'])
  assert.deepEqual(packets, ['TEST > CQ  A··B'])
})

test('only matching JSON replies resolve the request, write errors propagate', async () => {
  const link = new Link(
    null,
    () => {},
    () => {},
    () => {},
  )
  link.writer = {
    async write(data) {
      const [, op, id] = new TextDecoder().decode(data).trim().split(' ')
      const reply = op === 'get' ? device : { error: 'Radio busy' }
      link.decoder.feed(
        new TextEncoder().encode(
          'config\r\n@AXL deadbeef {}\r\n@AXL ' + id + ' ' + JSON.stringify(reply) + '\n',
        ),
      )
    },
  }
  assert.deepEqual(await link.config(), device)
  await assert.rejects(link.set('sf', 8), /Radio busy/)
})
