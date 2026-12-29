const FLASH_SIZE = 16 * 1024 * 1024
const ESP32_S3_IMAGE_ID = 9
const FLASH_LAYOUT = [
  { path: 'bootloader.bin', address: 0x0000, maxBytes: 0x8000 },
  { path: 'partitions.bin', address: 0x8000, maxBytes: 0x1000 },
  { path: 'boot_app0.bin', address: 0xe000, maxBytes: 0x2000 },
  { path: 'firmware.bin', address: 0x10000, maxBytes: 0x640000 },
]

export function rakFlashPlan(build, manifest, pageUrl) {
  if (build.chipFamily !== 'ESP32-S3') throw new Error('Expected an ESP32-S3 firmware build.')
  const base = new URL(manifest, pageUrl)
  return FLASH_LAYOUT.flatMap((file) => {
    const matches = build.parts.filter((part) => part.path === file.path)
    // Older builds omit the OTA selection image and still provide the original downloads.
    if (!matches.length && file.path === 'boot_app0.bin') return []
    if (matches.length !== 1 || matches[0].offset !== file.address) {
      throw new Error('The RAK3112 firmware manifest is incomplete or invalid.')
    }
    return [{ ...file, url: new URL(file.path, base).href }]
  })
}

export async function downloadRakImages(plan, fetchImage = fetch) {
  if (plan.length !== FLASH_LAYOUT.length) throw new Error('This build lacks the OTA selection image.')
  return Promise.all(plan.map(async ({ path, url, address, maxBytes }) => {
    const response = await fetchImage(url, { cache: 'no-cache' })
    if (!response.ok) throw new Error(`Could not download ${path} (${response.status}).`)
    const data = new Uint8Array(await response.arrayBuffer())
    if (!data.length || data.length > maxBytes) throw new Error(`Invalid image size for ${path}.`)
    if (path === 'bootloader.bin' || path === 'firmware.bin') {
      const chipId = data[12] | (data[13] << 8)
      if (data.length < 24 || data[0] !== 0xe9 || chipId !== ESP32_S3_IMAGE_ID) {
        throw new Error(`${path} is not an ESP32-S3 image.`)
      }
    } else if (path === 'partitions.bin' && (data[0] !== 0xaa || data[1] !== 0x50)) {
      throw new Error('Invalid ESP32-S3 partition table.')
    } else if (path === 'boot_app0.bin' && data.length !== maxBytes) {
      throw new Error('Incomplete OTA selection image.')
    }
    return { data, address }
  }))
}

// Match esptool.py's S3 post-connect sequence. USB Serial/JTAG reset can leave
// both watchdogs running, and a ROM upload takes longer than a stub upload.
async function keepUsbRomAlive(loader) {
  await loader.writeReg(0x600080b0, 0x50d83aa1)
  await loader.writeReg(0x60008098, 0)
  await loader.writeReg(0x600080b0, 0)
  await loader.writeReg(0x600080b8, 0x8f1d312a)
  await loader.writeReg(0x600080b4, 0x80000000, 0x80000000)
  await loader.writeReg(0x600080b8, 0)
}

export async function flashRak3112({ ESPLoader, Transport }, port, images, reportProgress) {
  const transport = new Transport(port)
  const loader = new ESPLoader({ transport, baudrate: 115200 })

  try {
    // main() uploads a stub; detectChip() leaves the chip in its ROM bootloader.
    try {
      await loader.detectChip()
    } catch (error) {
      throw new Error('Could not connect. Close other serial tools or enter ROM download mode and try again.', {
        cause: error,
      })
    }
    if (loader.chip?.CHIP_NAME !== 'ESP32-S3') throw new Error('Select the RAK3112’s ESP32-S3 serial port.')
    if (loader.detectedRunningStub()) throw new Error('Reset the board into ROM download mode and try again.')
    const { parsedFlags, flashCryptCnt } = await loader.getSecurityInfo()
    if (loader.secureDownloadMode || parsedFlags.SECURE_BOOT_EN || [1, 2, 4, 7].includes(flashCryptCnt)) {
      throw new Error('This board uses secure boot, secure download mode or flash encryption.')
    }

    // The ROM reports 4 for native USB Serial/JTAG even if the host omits the VID/PID.
    if (loader.usesUsbJtagSerial() || ((await loader.readReg(0x3fcef14c)) & 0xff) === 4) {
      await keepUsbRomAlive(loader)
    }
    loader.FLASH_WRITE_SIZE = loader.chip.FLASH_WRITE_SIZE
    // SPI_ATTACH's ROM form includes four additional bytes for the legacy mode option.
    await loader.checkCommand('attach SPI flash', 0x0d, new Uint8Array(8))
    if (await loader.detectFlashSize() !== '16MB') throw new Error('The RAK3112 requires 16 MB of flash.')
    const params = new DataView(new ArrayBuffer(24))
    const geometry = [0, FLASH_SIZE, 65536, 4096, 256, 0xffff]
    geometry.forEach((value, i) => params.setUint32(i * 4, value, true))
    await loader.checkCommand('configure SPI flash parameters', 0x0b, new Uint8Array(params.buffer))

    await loader.writeFlash({
      fileArray: images,
      flashSize: 'keep',
      flashMode: 'keep',
      flashFreq: 'keep',
      eraseAll: false,
      compress: false,
      reportProgress,
    })
    try {
      // Clear forced download mode before resetting, as esptool.py does on S3.
      await loader.writeReg(0x6000812c, 0, 1)
      await loader.after('hard_reset')
      return true
    } catch {
      // All images were verified. A USB disconnect during reset is harmless.
      return false
    }
  } finally {
    await transport.disconnect().catch(() => {})
  }
}
