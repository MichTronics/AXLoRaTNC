import assert from 'node:assert/strict'
import test from 'node:test'
import { downloadRakImages, flashRak3112, rakFlashPlan } from '../website/public/flash/rak3112.js'

const page = 'https://example.test/AXLoRaTNC/flash/'
const manifest = '../firmware/dev/rak3112_relay/manifest.json'
const files = [
  { path: 'bootloader.bin', offset: 0 },
  { path: 'partitions.bin', offset: 0x8000 },
  { path: 'boot_app0.bin', offset: 0xe000 },
  { path: 'firmware.bin', offset: 0x10000 },
]
const build = { chipFamily: 'ESP32-S3', parts: files }

function fakeImages(url) {
  const part = new URL(url).pathname.split('/').pop()
  let data
  if (part === 'boot_app0.bin') {
    data = new Uint8Array(0x2000)
  } else if (part === 'partitions.bin') {
    data = Uint8Array.of(0xaa, 0x50)
  } else {
    data = new Uint8Array(24)
    data[0] = 0xe9
    data[12] = 9
  }
  return new Response(data)
}

test('RAK3112 relay uses its four images and validates offsets before writing', async () => {
  const plan = rakFlashPlan(build, manifest, page)
  const images = await downloadRakImages(plan, fakeImages)
  assert.deepEqual(images.map(({ address }) => address), files.map(({ offset }) => offset))
  assert.ok(plan.every(({ url }) => url.startsWith('https://example.test/AXLoRaTNC/firmware/dev/rak3112_relay/')))
  const invalid = { ...build, parts: files.map((file) => ({ ...file, offset: 0x9000 })) }
  assert.throws(() => rakFlashPlan(invalid, manifest, page), /manifest/)
  await assert.rejects(downloadRakImages(plan, () => new Response(Uint8Array.of(0xea))), /image|partition/)
})

test('old RAK3112 manifests keep downloads available and require the OTA image to flash', async () => {
  const old = { ...build, parts: files.filter(({ path }) => path !== 'boot_app0.bin') }
  const plan = rakFlashPlan(old, manifest, page)
  assert.equal(plan.length, 3)
  await assert.rejects(downloadRakImages(plan, fakeImages), /OTA selection/)
})

function fakeTool({ chip = 'ESP32-S3', secure = false, writeError, resetError } = {}) {
  const calls = []
  class Transport {
    async disconnect() { calls.push(['disconnect']) }
  }
  class ESPLoader {
    constructor({ baudrate }) {
      calls.push(['baudrate', baudrate])
      this.chip = { CHIP_NAME: chip, FLASH_WRITE_SIZE: 0x400 }
    }
    async detectChip() { calls.push(['detect']) }
    detectedRunningStub() { return false }
    async getSecurityInfo() { return { parsedFlags: { SECURE_BOOT_EN: secure }, flashCryptCnt: 0 } }
    usesUsbJtagSerial() { return true }
    async writeReg(address, value, mask) { calls.push(['register', address, value, mask]) }
    async checkCommand(_message, op, payload) { calls.push(['command', op, payload]) }
    async detectFlashSize() { return '16MB' }
    async writeFlash(options) {
      calls.push(['write', options, this.FLASH_WRITE_SIZE])
      if (writeError) throw writeError
    }
    async after(mode) {
      calls.push(['reset', mode])
      if (resetError) throw resetError
    }
  }
  return { Transport, ESPLoader, calls }
}

test('ROM upload uses 115200 baud and uncompressed 1 KiB blocks without a full erase', async () => {
  const tool = fakeTool()
  const images = await downloadRakImages(rakFlashPlan(build, manifest, page), fakeImages)
  assert.equal(await flashRak3112(tool, {}, images), true)
  assert.deepEqual(tool.calls[0], ['baudrate', 115200])
  assert.deepEqual(tool.calls.filter(([name]) => name === 'command').map(([, op, payload]) => [op, payload.length]), [
    [0x0d, 8], [0x0b, 24],
  ])
  const [, options, blockSize] = tool.calls.find(([name]) => name === 'write')
  assert.equal(blockSize, 1024)
  assert.equal(options.compress, false)
  assert.equal(options.eraseAll, false)
  assert.equal(options.flashSize, 'keep')
  assert.equal(options.fileArray, images)
  assert.deepEqual(tool.calls.slice(-2), [['reset', 'hard_reset'], ['disconnect']])
})

test('wrong and protected chips close the serial port before writing', async () => {
  for (const [options, error] of [[{ chip: 'ESP32' }, /ESP32-S3/], [{ secure: true }, /secure boot/]]) {
    const tool = fakeTool(options)
    await assert.rejects(flashRak3112(tool, {}, []), error)
    assert.ok(!tool.calls.some(([name]) => name === 'write' || name === 'register'))
    assert.deepEqual(tool.calls.at(-1), ['disconnect'])
  }
})

test('write failure keeps the board in ROM mode, and reset failure allows manual restart', async () => {
  const failedWrite = fakeTool({ writeError: new Error('Verification failed') })
  await assert.rejects(flashRak3112(failedWrite, {}, []), /Verification failed/)
  assert.ok(!failedWrite.calls.some(([name]) => name === 'reset'))
  assert.deepEqual(failedWrite.calls.at(-1), ['disconnect'])
  const failedReset = fakeTool({ resetError: new Error('USB port disappeared') })
  assert.equal(await flashRak3112(failedReset, {}, []), false)
  assert.deepEqual(failedReset.calls.at(-1), ['disconnect'])
})
