import { icon } from './art.js'
import { Link } from './serial.js'
import { groups, fields, spec, valid, normalize, importSettings, plan, aprs } from './settings.js'

const $ = (id) => document.getElementById(id)
const delay = (ms) => new Promise((resolve) => setTimeout(resolve, ms))
function el(tag, text, parent, className = '') {
  const item = document.createElement(tag)
  item.className = className
  if (text != null) item.textContent = text
  parent.append(item)
  return item
}
function button(parent, text, action, name) {
  const b = el('button', text, parent)
  b.type = 'button'
  if (name) b.insertAdjacentHTML('afterbegin', icon(name))
  b.onclick = action
  return b
}
function notice(text = '', error = false) {
  $('notice').textContent = text
  $('notice').classList.toggle('error', error)
  $('notice').hidden = !text
  if (text) window.scrollTo(0, 0)
}
function metric(parent, title, value) {
  const div = el('div', null, parent, 'metric')
  el('small', title, div)
  el('strong', value ?? '—', div)
}

let link,
  device,
  draft,
  busy = false,
  demo = false,
  group = 0,
  monitoring = false
let view = 'Packets',
  sample,
  paused = false,
  polling = false,
  consoleUsed = false
const logs = [],
  packets = [],
  samples = []
const dirty = () => (device ? Object.keys(fields).filter((key) => draft[key] !== device.settings[key]) : [])
const canDiscard = () => !dirty().length || confirm('Discard your unsaved changes?')
const demoDevice = {
  schema: 1,
  board: 'heltec_v3',
  chip: 'SX1262',
  maxPower: 22,
  build: 'Demo · simulated data',
  settings: {
    callsign: 'N0CALL-1',
    frequency: 869.4625,
    bandwidth: 62.5,
    sf: 7,
    cr: 5,
    power: 14,
    guard: true,
    duty: 9.5,
    beacon: false,
    destination: 'CQ',
    interval: 600,
    text: 'AXLoRaTNC LoRa AX.25',
    path: '',
    digi: false,
    mode: 'ui',
    wide: 1,
    digiAlias: '',
    node: false,
    broadcast: 1800,
    alias: 'AXLORA',
    ident: 'AXLoRaTNC NET/ROM node',
  },
}

async function task(fn) {
  if (busy) return
  busy = true
  $('landing').inert = $('workspace').inert = true
  notice()
  try {
    while (polling) await delay(25)
    await fn()
  } catch (e) {
    if (e.name !== 'NotFoundError') notice(e.message, true)
  } finally {
    busy = false
    $('landing').inert = $('workspace').inert = false
  }
}
function load(data) {
  if (data?.schema !== 1 || typeof data.settings?.callsign !== 'string' || !Number.isFinite(data.maxPower))
    throw new Error('Unsupported device or firmware schema.')
  device = data
  draft = { ...data.settings }
  consoleUsed = false
  $('landing').hidden = true
  $('workspace').hidden = false
  $('disconnect').lastChild.textContent = demo ? 'Exit demo' : 'Disconnect'
  $('call').textContent = draft.callsign
  $('board').textContent = device.board.replaceAll('_', ' ') + ' · ' + device.chip
  $('status').textContent = demo ? 'Demo · simulated' : link.legacy ? 'USB · legacy console' : 'USB connected'
  $('metrics').replaceChildren()
  metric($('metrics'), 'Frequency · MHz', draft.frequency)
  metric($('metrics'), 'Modulation', 'SF' + draft.sf + ' / ' + draft.bandwidth)
  metric($('metrics'), 'Power · dBm', draft.power)
  $('warning').hidden = draft.guard
  render()
}
async function disconnect(message = '') {
  const old = link
  link = device = draft = sample = null
  logs.length = packets.length = samples.length = 0
  for (const id of ['output', 'stats', 'plot', 'sample']) $(id).replaceChildren()
  $('review').close()
  $('diff').replaceChildren()
  $('form').replaceChildren()
  $('command').value = ''
  $('workspace').hidden = true
  $('landing').hidden = false
  demo = paused = false
  group = 0
  view = 'Packets'
  show(false)
  notice(message, !!message)
  await old?.close()
}
$('disconnect').onclick = () => canDiscard() && task(() => disconnect())
$('connect').onclick = () =>
  task(async () => {
    const port = await navigator.serial.requestPort()
    notice('Opening USB at 115200 baud…')
    const session = new Link(
      port,
      (line) => log(logs, line),
      (line) => log(packets, line),
      () => {
        if (link === session) disconnect('USB disconnected. Reconnect to read the node again.')
      },
    )
    link = session
    try {
      await session.open()
      // USB-to-UART bridges can reset an ESP32 when the port opens.
      await delay(1100)
      let data
      try {
        data = await session.config()
      } catch (e) {
        if (link !== session) return
        await delay(700)
        data = await session.config()
      }
      if (link !== session) return
      notice()
      load(data)
      show(monitoring)
    } catch (e) {
      await disconnect()
      throw e
    }
  })
if (!navigator.serial) {
  $('connect').disabled = true
  $('support').textContent =
    'USB requires Chrome or Edge on desktop over HTTPS or localhost. Demo is available here.'
}
$('demo').onclick = () => {
  demo = true
  notice()
  load(structuredClone(demoDevice))
  show(monitoring)
}
function show(live) {
  if (busy && !device) live = false
  monitoring = live
  $('monitor').classList.toggle('selected', live)
  $('configure').classList.toggle('selected', !live)
  $('editor').hidden = live
  $('live').hidden = !live
  if (!device) {
    notice(live ? 'Connect a node or open the demo to start monitoring.' : '')
    return
  }
  if (!live && consoleUsed && !busy) $('refresh').click()
  if (live) {
    $('pause').textContent = paused ? 'Resume' : 'Pause'
    showView()
    poll()
  }
}
$('monitor').onclick = () => !busy && show(true)
$('configure').onclick = () => !busy && show(false)

function render() {
  $('form').replaceChildren()
  $('tabs').replaceChildren()
  groups.forEach(([name, glyph], i) => {
    if (i === 4 && !('wifi' in draft)) return
    const tab = button(
      $('tabs'),
      name,
      () => {
        group = i
        render()
      },
      glyph,
    )
    tab.classList.toggle('selected', group === i)
  })
  el('h3', groups[group][0], $('form'))
  el('p', groups[group][2], $('form'))
  const grid = el('div', null, $('form'), 'fields')
  for (const [key, [index, title]] of Object.entries(fields)) {
    if (group !== index || (!(key in draft) && key !== 'password')) continue
    const f = spec(key, device)
    const label = el('label', title, grid, f.toggle ? 'toggle' : f.full ? 'full' : '')
    const input = el(f.options ? 'select' : 'input', null, label)
    input.name = key
    input.autocomplete = 'off'
    if (f.options) {
      f.options.forEach((v, i) => input.add(new Option(f.labels?.[i] ?? (f.prefix ?? '') + v, v)))
      input.value = draft[key]
    } else if (f.toggle) {
      input.type = 'checkbox'
      input.checked = draft[key]
    } else {
      if (f.step) Object.assign(input, { type: 'number', min: f.min, max: f.max, step: f.step })
      else input.maxLength = f.limit
      if (key === 'password') input.type = 'password'
      input.required = !f.optional
      input.value = draft[key] ?? ''
    }
    if (f.hint) el('small', f.hint, label)
    input.oninput = () => {
      let value = f.toggle
        ? input.checked
        : f.step
          ? input.valueAsNumber
          : f.options && typeof f.options[0] === 'number'
            ? Number(input.value)
            : normalize(key, input.value)
      if (key === 'password' && !value) delete draft.password
      else draft[key] = value
      input.setCustomValidity(
        valid(key, value, device)
          ? ''
          : 'Invalid ' + title + '. Use printable ASCII and check the allowed range.',
      )
      changes()
    }
  }
  if (group === 1) aprsForm(grid)
  if (group === 5) {
    metric(grid, 'Board', device.board)
    metric(grid, 'Firmware build', device.build)
    if (link?.legacy) el('p', 'Flash current firmware to enable restart and board defaults.', grid, 'full')
    else {
      button(
        grid,
        'Load board defaults',
        () =>
          canDiscard() &&
          task(async () => {
            const defaults = demo ? demoDevice : await link.json('defaults')
            draft = importSettings(defaults, device)
            render()
            notice('Defaults staged for review. Wi-Fi credentials and mail are preserved.')
          }),
        'refresh',
      )
      if (!demo)
        button(
          grid,
          'Restart node',
          () => {
            if (canDiscard() && confirm('Restart this node and end the USB session?'))
              task(async () => {
                await link.json('reboot')
                await disconnect()
                notice('Restart requested. Reconnect when the node is ready.')
              })
          },
          'exit',
        )
    }
  }
  changes()
}
function aprsForm(grid) {
  const details = el('details', null, grid)
  el('summary', 'Build an APRS position beacon', details)
  const inputs = el('div', null, details, 'fields')
  const values = ['Latitude', 'Longitude', 'Symbol', 'Comment'].map((title, i) => {
    const input = el('input', null, el('label', title, inputs))
    if (i < 2) Object.assign(input, { type: 'number', step: 'any' })
    if (i === 2) input.value = '/>'
    return input
  })
  button(inputs, 'Use position', () => {
    try {
      draft.text = aprs(values[0].valueAsNumber, values[1].valueAsNumber, values[2].value, values[3].value)
      draft.destination = 'APRS'
      render()
      notice('Position added. Check the periodic beacon switch before saving.')
    } catch (e) {
      notice(e.message, true)
    }
  })
}
function changes() {
  const n = dirty().length
  $('changes').textContent = n
    ? n + (n === 1 ? ' unsaved change' : ' unsaved changes')
    : consoleUsed
      ? 'Read node to refresh after console use'
      : demo
        ? 'Demo · session only'
        : 'Settings read from node'
  $('undo').disabled = $('save').disabled = !n
}
$('form').onsubmit = (e) => {
  e.preventDefault()
  $('save').click()
}
$('undo').onclick = () => {
  draft = { ...device.settings }
  render()
  notice()
}
$('refresh').onclick = () =>
  canDiscard() &&
  task(async () => {
    load(demo ? device : await link.config())
    notice(demo ? 'Demo settings restored.' : 'Configuration read from node.')
  })
$('export').onclick = () => {
  const a = document.createElement('a')
  const { schema, board, chip, settings } = device
  const backup = { schema, board, chip, settings: { ...settings } }
  delete backup.settings.password
  a.href = URL.createObjectURL(new Blob([JSON.stringify(backup, null, 2)], { type: 'application/json' }))
  a.download = device.settings.callsign + '-' + device.board + '.json'
  a.click()
  setTimeout(() => URL.revokeObjectURL(a.href), 1000)
  notice('Exported the last configuration read from the node. Pending edits and passwords are excluded.')
}
$('import').onclick = () => canDiscard() && $('file').click()
$('file').onchange = () =>
  task(async () => {
    const file = $('file').files[0]
    $('file').value = ''
    if (!file) return
    if (file.size > 16384) throw new Error('Backup exceeds 16 KB.')
    const data = JSON.parse(await file.text())
    draft = importSettings(data, device)
    render()
    notice('Backup staged. Check the callsign and radio settings before saving to this node.')
  })
$('save').onclick = () => {
  if (consoleUsed) return notice('Read the node after console use before making changes.', true)
  for (const key of dirty()) {
    if (valid(key, draft[key], device)) continue
    group = fields[key][0]
    render()
    $('form').elements[key].focus()
    return notice('Check ' + fields[key][1] + '. Use printable ASCII and check the allowed range.', true)
  }
  if (
    'wifi' in draft &&
    ((!draft.ssid && (draft.wifi !== 'off' || device.settings.ssid)) ||
      (draft.wifi === 'ap' && !device.hasPassword && !draft.password))
  )
    return notice('Enter an SSID and an access point password of at least eight characters.', true)
  $('diff').replaceChildren()
  for (const key of dirty()) {
    const row = el('div', fields[key][1], $('diff'))
    el(
      'small',
      key === 'password'
        ? 'New password · hidden'
        : (device.settings[key] === '' ? 'Empty' : device.settings[key]) +
            ' → ' +
            (draft[key] === '' ? 'Empty' : draft[key]),
      row,
    )
  }
  $('reviewText').textContent = demo
    ? 'This changes the demo only.'
    : 'Changes apply one at a time to ' +
      device.settings.callsign +
      '. Keep USB connected.' +
      (!draft.guard ? ' Duty-cycle guard will be off.' : '')
  $('apply').lastChild.textContent = demo ? 'Apply to demo' : 'Save to node'
  $('review').showModal()
}
$('cancel').onclick = () => $('review').close()
$('apply').onclick = () =>
  task(async () => {
    $('review').close()
    if (demo) {
      load({ ...device, settings: { ...draft } })
      return notice('Demo updated. No device was changed.')
    }
    const session = link
    const desired = draft
    const current = await session.config()
    if (
      current.board !== device.board ||
      Object.keys(device.settings).some((k) => current.settings[k] !== device.settings[k])
    )
      throw new Error('Node settings changed. Read the node before saving.')
    const steps = plan(device.settings, desired, session.legacy)
    let failure
    for (const [key, value] of steps) {
      notice('Saving ' + fields[key][1] + '…')
      try {
        await session.set(key, value)
      } catch (e) {
        failure = fields[key][1] + ' · ' + e.message
        break
      }
    }
    if (session !== link) return
    let result
    try {
      result = await session.config()
    } catch {
      throw new Error('Save incomplete or unverified. Read the node before retrying.')
    }
    const missed = Object.keys(result.settings).filter((k) => desired[k] !== result.settings[k])
    load(result)
    if (failure || missed.length) {
      for (const key of missed) draft[key] = desired[key]
      render()
      throw new Error(
        'Partial save. ' +
          (failure || 'Values differ after readback.') +
          ' Review the node and remaining edits.',
      )
    }
    notice(
      'Saved to ' +
        result.settings.callsign +
        ' and checked against the node.' +
        (desired.password ? ' The password was acknowledged separately and cannot be read back.' : ''),
    )
  })
window.addEventListener('beforeunload', (e) => {
  if (dirty().length || (busy && device)) {
    e.preventDefault()
    e.returnValue = true
  }
})
window.addEventListener('pagehide', () => {
  if (link) disconnect()
})

const views = {
  Packets: null,
  MHeard: ['heard', 'Source', 'Destination', 'Frames', 'RSSI', 'SNR', 'Last heard'],
  Routes: ['routes', 'Alias', 'Node', 'Via', 'Quality', 'Age · s'],
  BBS: ['mail', 'Slot', 'From', 'To', 'Status'],
  Console: null,
}
for (const name of Object.keys(views)) {
  button($('views'), name, () => {
    view = name
    showView()
    if (name !== 'Console') poll()
  })
}
function log(list, text) {
  list.push(new Date().toLocaleTimeString() + '  ' + text)
  if (list.length > 200) list.shift()
  if (
    monitoring &&
    !paused &&
    ((list === packets && view === 'Packets') || (list === logs && view === 'Console'))
  )
    showView()
}
function showView() {
  for (const b of $('views').children) b.classList.toggle('selected', b.textContent === view)
  $('terminal').hidden = view !== 'Console'
  const out = $('output')
  out.replaceChildren()
  if (!views[view]) {
    const list = view === 'Packets' ? packets : logs
    if (!list.length)
      el(
        'small',
        view === 'Packets'
          ? 'Waiting for packets. Relay profiles only report stations in MHeard.'
          : 'Polling stopped. Console commands take effect immediately. Use Configure for passwords.',
        out,
      )
    for (const line of list) el('div', line, out)
    out.scrollTop = out.scrollHeight
    return
  }
  const [key, ...titles] = views[view]
  const table = el('table', null, out)
  const head = el('tr', null, table)
  for (const title of titles) el('th', title, head)
  const rows = sample?.[key] ?? []
  for (const row of rows) {
    const tr = el('tr', null, table)
    row.forEach((v, i) =>
      el('td', key === 'heard' && i === 5 && typeof v === 'number' ? v + ' s ago' : v, tr),
    )
  }
  if (!rows.length) el('small', 'No entries yet.', out)
}
function simulate() {
  const count = (sample?.rx ?? 31) + 1
  const rssi = Math.round(-90 + Math.sin(count) * 10)
  const snr = Math.round(7 + Math.random() * 5)
  log(packets, 'N0TEST-2 > CQ,WIDE1-1  Demo beacon ' + count)
  return {
    rx: count,
    tx: 7,
    bad: 0,
    rssi,
    snr,
    heard: [
      ['N0TEST-2', 'CQ', count, rssi, snr, 0],
      ['N0TEST-3', 'NODES', 6, -104, 5, 14],
    ],
    routes: [['TEST', 'N0TEST-3', 'N0TEST-2', 192, 14]],
    mail: [[1, 'N0TEST-2', 'N0CALL-1', 'New']],
  }
}
async function poll() {
  if (!monitoring || !device || polling || paused || busy || view === 'Console') return
  polling = true
  const session = link
  try {
    const next = demo ? simulate() : await session.monitor()
    if (session !== link || !monitoring || paused) return
    sample = next
    $('stats').replaceChildren()
    const signal = sample.rx && Number.isFinite(sample.rssi)
    for (const [label, value] of [
      ['Received', sample.rx],
      ['Transmitted', sample.tx],
      ['FCS errors', sample.bad],
      ['RSSI · dBm', signal ? sample.rssi : null],
      ['SNR · dB', signal ? sample.snr : null],
    ])
      metric($('stats'), label, value)
    if (signal) samples.push(sample.rssi)
    if (samples.length > 60) samples.shift()
    const points = samples.map(
      (v, i) => 900 - (samples.length - 1 - i) * 15 + ',' + Math.max(2, Math.min(94, -v * 0.6)),
    )
    $('plot').innerHTML =
      '<polyline fill="none" stroke="#59f0cd" stroke-width="2.5" points="' + points.join(' ') + '"/>'
    $('sample').textContent =
      'RSSI · ' +
      (signal ? 'latest signal sampled every 3 s' : 'waiting for reception') +
      ' · ' +
      new Date().toLocaleTimeString()
    if (views[view]) showView()
  } catch (e) {
    if (session === link) notice(e.message, true)
  } finally {
    polling = false
  }
}
setInterval(poll, 3000)
$('pause').onclick = () => {
  paused = !paused
  $('pause').textContent = paused ? 'Resume' : 'Pause'
  if (!paused) {
    showView()
    poll()
  }
}
$('terminal').onsubmit = (e) => {
  e.preventDefault()
  const cmd = $('command').value.trim()
  if (!cmd) return
  if (paused) return notice('Resume monitoring before sending commands.', true)
  if (polling) return notice('Wait for the current sample to finish.', true)
  if (/[^ -~]/.test(cmd) || /^(wifi +password|config|mode|kiss)( |$)/i.test(cmd))
    return notice(
      'Use printable console commands. Passwords, manager commands and mode switches are disabled here.',
      true,
    )
  if (dirty().length) return notice('Save or discard your pending edits before using the console.', true)
  $('command').value = ''
  if (demo) return log(logs, 'Demo · ' + cmd + ' (not sent)')
  consoleUsed = true
  changes()
  link.terminal(cmd).catch((e) => notice(e.message, true))
}

if (location.hash === '#monitor') show(true)
