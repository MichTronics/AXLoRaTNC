import '../manager/art.js'
import './boards.js'

const $ = (id) => document.getElementById(id)
const installBtn = $('install-btn')
const profile = $('profile')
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
  const id = ++request
  const channel = selected('channel').value
  const board = selected('board').value
  const isSensecap = board === 'sensecap_solar'
  const isRak = board === 'rak3112'
  // ESP Web Tools also supports WebUSB. The SenseCAP DFU library needs Web Serial.
  const supported = !!(navigator.serial || (!isSensecap && navigator.usb))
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
  $('profile-hint').textContent = relay
    ? 'Standalone relay for forwarding packets.'
    : 'Packet modem for a host or standalone node.'
  $('esp-first-use').hidden = relay
  $('relay-first-use').hidden = !relay
  $('board-note').hidden = board !== 'heltec_v4'
  $('board-note').textContent =
    'For the 868/915 MHz S3R2 OLED model only. TFT and R8 require different firmware.'
  $('esp-install').hidden = $('rak-downloads').hidden = $('retry').hidden = true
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
        const files = ['bootloader', 'partitions', 'firmware']
        if (firmware.chipFamily !== 'ESP32-S3' ||
            !files.every((file) => firmware.parts.some((part) => part.path === file + '.bin')))
          throw new Error('The RAK3112 firmware download is incomplete.')
        for (const file of files) {
          $('rak-' + file).href = manifest.replace(/manifest\.json$/, file + '.bin')
        }
        $('rak-downloads').hidden = false
        availability.className = 'available'
        availability.textContent = 'Firmware available for download'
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
sensecapFlash.addEventListener('click', async () => {
  flashing = true
  const firmwareUrl = sensecapDownload.href
  const selectors = Array.from(document.querySelectorAll('input[name="channel"], input[name="board"]'))
  sensecapFlash.disabled = true
  selectors.forEach((input) => {
    input.disabled = true
  })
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
    selectors.forEach((input) => {
      input.disabled = false
    })
    flashing = false
    sensecapFlash.disabled = false
  }
})
