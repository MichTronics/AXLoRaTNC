import '../manager/art.js'
import './boards.js'
import { downloadRakImages, flashRak3112, rakFlashPlan } from './rak3112.js'

const $ = (id) => document.getElementById(id)
const installBtn = $('install-btn')
const profile = $('profile')
const rakFlash = $('rak-flash')
const rakProgress = $('rak-progress')
const rakStatus = $('rak-flash-status')
const esptoolModuleUrl = 'https://cdn.jsdelivr.net/npm/@espressif/esptool-js@0.8.2/bundle.js'
const sensecapDownload = $('sensecap-download')
const sensecapFlash = $('sensecap-flash')
const sensecapProgress = $('sensecap-progress')
const sensecapFlashStatus = $('sensecap-flash-status')
const dfuModuleUrl =
  'https://cdn.jsdelivr.net/gh/meshcore-dev/flasher.meshcore.io@45a5257bf792b11a83f4c51c18d4f312addfb677/lib/dfu.js'
const availability = $('availability')
const selected = (name) => document.querySelector(`input[name="${name}"]:checked`)

let channels = {}
let request = 0
let flashing = false
let rakPlan = []

function setFlashing(active) {
  flashing = active
  profile.disabled = active
  for (const input of document.querySelectorAll('input[name="channel"], input[name="board"]')) {
    input.disabled = active
  }
}

// Keep the picker and the DFU path usable even if the ESP installer cannot load.
const espReady = import('https://unpkg.com/esp-web-tools@10/dist/web/install-button.js').then(
  () => true,
  () => false,
)

async function loadIndex() {
  try {
    const response = await fetch('../firmware/index.json', { cache: 'no-cache' })
    if (response.ok) channels = (await response.json()).channels ?? {}
  } catch {
    // The per-board manifests can still be available.
  }
  for (const name of ['stable', 'dev']) $('ver-' + name).textContent = channels[name]?.version ?? 'Unknown'
  if (!flashing) updateManifest()
}

function showVersion(release, version) {
  const link = $('channel-link')
  const url = release?.release_url ?? release?.commit_url
  link.removeAttribute('href')
  link.textContent = version ?? '—'
  $('date').textContent = '—'
  if (release && release.version === version) {
    $('date').textContent = release.date ?? '—'
    if (url?.startsWith('https://github.com/')) {
      link.href = url
      link.textContent += ' ↗'
    }
  }
}

async function updateManifest() {
  if (flashing) return
  const id = ++request
  const channel = selected('channel').value
  const board = selected('board').value
  const isSensecap = board === 'sensecap_solar'
  const isRak = board === 'rak3112'
  // The RAK3112 ROM flasher and SenseCAP DFU use Web Serial.
  const supported = !!(navigator.serial || (!isSensecap && !isRak && navigator.usb))
  const relay = isSensecap || profile.value === 'relay'
  const release = channels[channel]
  const template =
    release?.manifest_path ??
    (channel === 'stable' ? 'firmware/{board}/manifest.json' : 'firmware/dev/{board}/manifest.json')
  const manifest = '../' + template.replace('{board}', relay && !isSensecap ? board + '_relay' : board)
  const url = isSensecap ? manifest.replace(/manifest\.json$/, 'AXLoRaTNC-sensecap_solar-dfu.zip') : manifest

  $('target').textContent = selected('board').closest('label').querySelector('strong').textContent
  $('profile-picker').hidden = isSensecap
  $('esp-hint').hidden = isSensecap || isRak
  $('sensecap-steps').hidden = $('sensecap-install').hidden = !isSensecap
  $('rak-steps').hidden = !isRak
  $('profile-hint').textContent = relay
    ? 'Standalone relay for forwarding packets.'
    : 'Packet modem for a host or standalone node.'
  $('esp-first-use').hidden = relay
  $('relay-first-use').hidden = !relay
  $('board-note').hidden = board !== 'heltec_v4'
  $('board-note').textContent =
    'For the 868/915 MHz S3R2 OLED model only. TFT and R8 require different firmware.'
  $('esp-install').hidden = $('rak-install').hidden = $('retry').hidden = true
  rakPlan = []
  rakFlash.disabled = rakProgress.hidden = true
  rakStatus.textContent = ''
  installBtn.removeAttribute('manifest')
  sensecapDownload.hidden = sensecapFlash.disabled = sensecapProgress.hidden = true
  sensecapFlashStatus.textContent = ''
  availability.className = ''
  availability.textContent = 'Checking firmware…'
  showVersion(release, release?.version)

  try {
    const response = await fetch(url, { method: isSensecap ? 'HEAD' : 'GET', cache: 'no-cache' })
    if (id !== request) return
    if (response.status === 404) {
      availability.className = 'warning'
      availability.textContent = 'No build for this selection. Try another channel or profile.'
      return
    }
    if (!response.ok) throw new Error('Could not check the firmware download.')
    if (isSensecap) {
      sensecapDownload.href = url
      sensecapDownload.hidden = false
      sensecapFlash.disabled = !navigator.serial
    } else {
      const data = await response.json()
      if (id !== request) return
      const firmware = data.builds?.find((build) =>
        build.parts?.some((part) => part.path === 'firmware.bin'),
      )
      if (!firmware) throw new Error('Firmware is missing from this build.')
      showVersion(release, data.version)
      if (isRak) {
        rakPlan = rakFlashPlan(firmware, manifest, location.href)
        const hasOtaImage = rakPlan.some((file) => file.path === 'boot_app0.bin')
        for (const file of rakPlan) $('rak-' + file.path.slice(0, -4)).href = file.url
        $('rak-ota-download').hidden = !hasOtaImage
        $('rak-install').hidden = false
        rakFlash.disabled = !supported || !hasOtaImage
        availability.className = rakFlash.disabled ? 'warning' : 'available'
        availability.textContent = !hasOtaImage
          ? 'This older build is download-only. Select the dev channel for browser installation.'
          : supported
            ? 'Firmware available'
            : 'RAK3112 flashing needs Web Serial. Use desktop Chrome or Edge.'
        return
      }
      if (supported) {
        const ready = await espReady
        if (id !== request) return
        if (!ready) {
          availability.className = 'warning'
          availability.textContent = 'The USB installer failed to load. Reload this page to retry.'
          return
        }
        installBtn.setAttribute('manifest', manifest)
        $('esp-install').hidden = false
      }
    }
    availability.className = supported ? 'available' : 'warning'
    availability.textContent = supported
      ? 'Firmware available'
      : 'USB flashing needs Web Serial. Open this page in Chrome or Edge on desktop.'
  } catch (error) {
    if (id !== request) return
    availability.className = 'warning'
    availability.textContent = error.message
    $('retry').hidden = false
  }
}

document.querySelector('.selection').addEventListener('change', updateManifest)
profile.addEventListener('change', updateManifest)
$('retry').addEventListener('click', loadIndex)
loadIndex()

rakFlash.addEventListener('click', async () => {
  if (flashing || rakFlash.disabled) return
  const plan = rakPlan
  setFlashing(true)
  rakFlash.disabled = true
  rakProgress.hidden = true
  rakProgress.value = 0
  rakStatus.textContent = 'Select the RAK3112 USB serial port.'
  let port
  try {
    port = await navigator.serial.requestPort()
    rakStatus.textContent = 'Preparing firmware…'
    const [tool, images] = await Promise.all([import(esptoolModuleUrl), downloadRakImages(plan)])
    const total = images.reduce((sum, image) => sum + image.data.length, 0)
    rakStatus.textContent = 'Connecting to the ROM bootloader. Keep the USB cable connected.'
    const restarted = await flashRak3112(tool, port, images, (index, written) => {
      if (rakProgress.hidden) {
        rakProgress.hidden = false
        rakStatus.textContent = 'Writing and verifying firmware. Keep the USB cable connected.'
      }
      const completed = images.slice(0, index).reduce((sum, image) => sum + image.data.length, 0)
      rakProgress.value = Math.min(99, 100 * (completed + Math.min(written, images[index].data.length)) / total)
    })
    rakProgress.value = 100
    rakStatus.textContent = restarted
      ? 'Firmware verified. Wait for the RAK3112 to restart.'
      : 'Firmware verified. Release BOOT and press RESET to start the RAK3112.'
  } catch (error) {
    rakProgress.hidden = true
    rakStatus.textContent = error.name === 'NotFoundError' && !port
      ? 'No serial port selected.'
      : `Flashing failed: ${error.message}`
  } finally {
    setFlashing(false)
    rakFlash.disabled = false
  }
})

sensecapFlash.addEventListener('click', async () => {
  if (flashing || sensecapFlash.disabled) return
  setFlashing(true)
  const firmwareUrl = sensecapDownload.href
  sensecapFlash.disabled = true
  sensecapProgress.hidden = true
  sensecapProgress.value = 0
  sensecapFlashStatus.textContent = 'Select the SenseCAP DFU serial port.'
  let port
  try {
    port = await navigator.serial.requestPort()
    sensecapFlashStatus.textContent = 'Preparing DFU package...'
    const [response, { Dfu }] = await Promise.all([fetch(firmwareUrl), import(dfuModuleUrl)])
    if (!response.ok) throw new Error(`Firmware download failed (${response.status}).`)
    const firmware = await response.blob()
    sensecapProgress.hidden = false
    sensecapFlashStatus.textContent = 'Flashing. Keep the USB cable connected.'
    await new Dfu(port, false).dfuUpdate(firmware, (percent) => {
      sensecapProgress.value = Math.min(99, percent)
    })
    sensecapProgress.value = 100
    sensecapFlashStatus.textContent = 'Flashing complete. Wait for the SenseCAP to reboot.'
  } catch (error) {
    sensecapProgress.hidden = true
    sensecapFlashStatus.textContent =
      error.name === 'NotFoundError' && !port
        ? 'No serial port selected.'
        : `Flashing failed: ${error.message}. Enter DFU mode again and retry, or use the ZIP download.`
  } finally {
    if (port?.readable || port?.writable) await port.close().catch(() => {})
    setFlashing(false)
    sensecapFlash.disabled = false
  }
})
