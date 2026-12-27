export const groups = [
  ['Radio', 'radio', 'Set your AX.25 callsign and match the radio settings of nearby nodes.'],
  ['Beacon & APRS', 'map', 'Broadcast a text or position beacon. Enabling this sends packets over the air.'],
  ['Digipeater', 'repeat', 'Control which packets your node repeats. Leave the alias empty to disable it.'],
  ['NET/ROM', 'network', 'Configure node announcements. The BBS message list is available under Monitor.'],
  [
    'Wi-Fi',
    'wifi',
    'KISS TCP listens on port 8100. Use a trusted network. Changing credentials disconnects clients.',
  ],
  ['System', 'chip', 'Device information and maintenance.'],
]
const call = /^[a-z0-9]{1,6}(?:-(?:[0-9]|1[0-5]))?$/i
const numeric = (min, max, step = 1) => ({ min, max, step })
const addr = { pattern: call, limit: 9, upper: true }
export const fields = {
  callsign: [
    0,
    'Callsign & SSID',
    {
      ...addr,
      full: true,
      hint: '1–6 letters or digits, optional SSID 0–15. Changing this resets active links.',
    },
  ],
  frequency: [0, 'Frequency · MHz', numeric(137, 1020, 0.0001)],
  bandwidth: [0, 'Bandwidth · kHz', { options: [7.8, 10.4, 15.6, 20.8, 31.25, 62.5, 125, 250, 500] }],
  sf: [0, 'Spreading factor', { options: [6, 7, 8, 9, 10, 11, 12], prefix: 'SF' }],
  cr: [0, 'Coding rate', { options: [5, 6, 7, 8], prefix: '4/' }],
  power: [0, 'TX power · dBm', numeric(-9, 22)],
  correction: [0, 'Frequency correction · kHz', numeric(-250, 250, 0.1)],
  duty: [0, 'Duty cycle · %', numeric(0.0001, 100, 0.0001)],
  guard: [0, 'Duty-cycle guard', { toggle: true }],
  beacon: [1, 'Periodic beacon', { toggle: true }],
  destination: [1, 'Destination', addr],
  interval: [1, 'Interval · seconds', numeric(10, 86400)],
  path: [
    1,
    'Path',
    {
      optional: true,
      full: true,
      limit: 59,
      upper: true,
      hint: 'Up to six comma-separated callsigns, e.g. WIDE1-1,WIDE2-1. Empty sends direct.',
    },
  ],
  text: [1, 'Beacon text', { full: true, limit: 95 }],
  digi: [2, 'Repeat packets', { toggle: true }],
  mode: [2, 'Frame type', { options: ['ui', 'all'], labels: ['UI only', 'All frames'] }],
  wide: [2, 'Maximum WIDE family', { options: [0, 1, 2, 3], labels: ['Off', 'WIDE1', 'WIDE2', 'WIDE3'] }],
  digiAlias: [2, 'Alias', { ...addr, optional: true }],
  manager: [2, 'Relay manager', { limit: 63 }],
  node: [3, 'NET/ROM broadcasts', { toggle: true }],
  alias: [3, 'Node alias', { limit: 6, upper: true, pattern: /^[A-Z0-9]+$/i }],
  broadcast: [3, 'Broadcast interval · seconds', numeric(60, 86400)],
  ident: [3, 'Identification', { full: true, limit: 47 }],
  wifi: [4, 'Network mode', { options: ['off', 'sta', 'ap'], labels: ['Off', 'Station', 'Access point'] }],
  ssid: [4, 'SSID', { limit: 32, optional: true }],
  password: [
    4,
    'New password',
    {
      full: true,
      limit: 63,
      optional: true,
      hint: '8–63 ASCII characters. Leave blank to keep the current password. Excluded from backups.',
    },
  ],
}

export function spec(key, device) {
  if (key === 'power')
    return {
      ...numeric(device.chip === 'SX1276' ? 2 : -9, device.maxPower),
      hint: 'Radio output, up to ' + device.maxPower + ' dBm before any external amplifier.',
    }
  return fields[key][2]
}

function canonical(value) {
  return value.toUpperCase().replace(/-0(?=,|$)/g, '')
}
export function normalize(key, value) {
  if (typeof value !== 'string') return value
  if (key === 'path') return canonical(value.replace(/ *, */g, ',').trim())
  if (fields[key][2].upper) return canonical(value.trim())
  return value
}

export function valid(key, value, device) {
  const f = spec(key, device)
  if (f.toggle) return typeof value === 'boolean'
  if (f.options) return f.options.includes(value)
  if (f.step)
    return (
      Number.isFinite(value) &&
      value >= f.min &&
      value <= f.max &&
      Math.abs(value / f.step - Math.round(value / f.step)) < 0.000001
    )
  if (typeof value !== 'string' || value.length > f.limit || /[^\x20-\x7e]/.test(value)) return false
  if (value === '') return f.optional
  if (key === 'path') return value.split(',').length <= 6 && value.split(',').every((part) => call.test(part))
  if (key === 'password') return value.length >= 8
  return !!value.trim() && (!f.pattern || f.pattern.test(value))
}

export function importSettings(data, device) {
  if (
    data?.schema !== 1 ||
    typeof data.settings !== 'object' ||
    !data.settings ||
    Array.isArray(data.settings)
  )
    throw new Error('Choose a Node Manager JSON backup.')
  const draft = { ...device.settings }
  for (const [key, raw] of Object.entries(data.settings)) {
    if (!Object.hasOwn(fields, key) || key === 'password' || !Object.hasOwn(draft, key))
      throw new Error('Unsupported backup field: ' + key)
    const value = normalize(key, raw)
    if (!valid(key, value, device)) throw new Error('Invalid backup value for ' + fields[key][1])
    draft[key] = value
  }
  return draft
}

// Apply requested switch-offs first and switch-ons last.
// Legacy "duty <percent>" also enables the guard. Restore its intended state.
export function plan(before, after, legacy) {
  const result = []
  const changed = (key) => after[key] !== before[key]
  const wifiEdit = changed('ssid') || !!after.password
  if (wifiEdit && before.wifi !== 'off') result.push(['wifi', 'off'])
  const switches = ['beacon', 'digi', 'node']
  for (const key of switches) if (changed(key) && !after[key]) result.push([key, false])
  for (const key of Object.keys(fields)) {
    if (switches.includes(key) || ['wifi', 'guard'].includes(key) || !changed(key)) continue
    if (key !== 'password' || after.password) result.push([key, after[key]])
  }
  if (changed('guard') || (legacy && changed('duty'))) result.push(['guard', after.guard])
  if (changed('wifi') || (wifiEdit && after.wifi !== 'off')) result.push(['wifi', after.wifi])
  for (const key of switches) if (changed(key) && after[key]) result.push([key, true])
  return result
}

export function aprs(lat, lon, symbol, comment) {
  if (
    !Number.isFinite(lat) ||
    Math.abs(lat) > 90 ||
    !Number.isFinite(lon) ||
    Math.abs(lon) > 180 ||
    !/^[\/\\][!-~]$/.test(symbol) ||
    !/^[ -~]{0,75}$/.test(comment)
  )
    throw new Error('Check coordinates, two-character symbol and comment.')
  function coord(degrees, width) {
    const units = Math.round(Math.abs(degrees) * 6000)
    return (
      String(Math.floor(units / 6000)).padStart(width, '0') +
      ((units % 6000) / 100).toFixed(2).padStart(5, '0')
    )
  }
  return (
    '!' +
    coord(lat, 2) +
    (lat < 0 ? 'S' : 'N') +
    symbol[0] +
    coord(lon, 3) +
    (lon < 0 ? 'W' : 'E') +
    symbol[1] +
    comment
  )
}
