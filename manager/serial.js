// Console mode also mirrors received AX.25 packets as binary KISS frames.
// Split bytes before decoding any text, including when a read ends mid-frame.
export class Decoder {
  line = ''
  frame = null
  constructor(onLine, onPacket) {
    this.onLine = onLine
    this.onPacket = onPacket
  }
  feed(bytes) {
    for (const byte of bytes) {
      if (byte === 0xc0) {
        if (this.frame) this.packet()
        this.frame = this.frame ? null : []
        this.escape = false
      } else if (this.frame) {
        if (this.frame.length > 332) continue
        if (this.escape) {
          this.frame.push(byte === 0xdc ? 0xc0 : 0xdb)
          this.escape = false
        } else if (byte === 0xdb) this.escape = true
        else this.frame.push(byte)
      } else if (byte === 10 || byte === 13) {
        if (this.line) this.onLine(this.line)
        this.line = ''
      } else if (byte >= 32 && byte < 127 && this.line.length < 8192) {
        this.line += String.fromCharCode(byte)
      }
    }
  }
  packet() {
    const f = this.frame
    if (f[0] !== 0 || f.length < 16 || f.length > 332) return
    const calls = []
    let i = 1
    do {
      if (i + 7 >= f.length || calls.length >= 8) return
      const call = String.fromCharCode(...f.slice(i, i + 6).map((b) => b >> 1)).trim()
      const ssid = (f[i + 6] >> 1) & 15
      calls.push(call + (ssid ? '-' + ssid : ''))
      i += 7
    } while (!(f[i - 1] & 1))
    if (calls.length < 2) return
    const [dest, source, ...path] = calls
    const body =
      (f[i] & 0xef) === 3 && f[i + 1] === 0xf0
        ? String.fromCharCode(...f.slice(i + 2)).replace(/[^\x20-\x7e]/g, '·')
        : 'AX.25 · ' + (f.length - 1) + ' bytes'
    this.onPacket(source + ' > ' + [dest, ...path].join(',') + '  ' + body)
  }
}

const commands = {
  callsign: 'callsign',
  frequency: 'radio freq',
  correction: 'radio corr',
  bandwidth: 'radio bw',
  power: 'radio power',
  sf: 'radio sf',
  cr: 'radio cr',
  duty: 'duty',
  guard: 'duty',
  beacon: 'beacon',
  text: 'beacon text',
  path: 'beacon path',
  interval: 'beacon interval',
  destination: 'beacon dest',
  digi: 'digi',
  mode: 'digi mode',
  wide: 'digi wide',
  digiAlias: 'digialias',
  node: 'node',
  ident: 'node ident',
  alias: 'node alias',
  broadcast: 'node interval',
}

export function legacyConfig(lines) {
  function match(pattern) {
    const result = lines.match(pattern)
    if (!result)
      throw new Error(
        'Incomplete console reply. Close other serial tools and try again with current firmware.',
      )
    return result.slice(1)
  }
  const [callsign, board, chip] = match(/^AXLoRaTNC local=(\S+) variant=(\S+) radio=(SX12[67]\d)$/m)
  const [frequency, correction, bandwidth, sf, cr, power] = match(
    /^freq=([\d.]+) corr=([+\d.-]+) kHz bw=([\d.]+) sf=(\d+) cr=4\/(\d+) pwr=(-?\d+)/m,
  )
  const [guard, duty] = match(/^duty=(on|off) ([\d.]+)%/m)
  const [beacon, destination, interval, text] = match(
    /^beacon=(on|off) dest=(\S+) interval_s=(\d+) .*text="(.*)"$/m,
  )
  const [path] = match(/^beacon path=(.*)$/m)
  const [digi, mode, digiAlias, wide] = match(/^digipeat=(on|off) mode=(ui|all) alias=(\S+) wide=(\d+)/m)
  const [node, alias, ident, broadcast] = match(/^netrom=(on|off) alias=(\S+) ident="(.*)" interval_s=(\d+)/m)
  const maxPower = board === 'station_g2' ? 19 : chip === 'SX1276' || board === 'HTIT-WB32LAF' ? 14 : 22
  const settings = {
    callsign,
    frequency: +frequency,
    bandwidth: +bandwidth,
    sf: +sf,
    cr: +cr,
    power: +power,
    guard: guard === 'on',
    duty: +duty,
    beacon: beacon === 'on',
    destination,
    interval: +interval,
    text,
    path: path === 'off' ? '' : path,
    digi: digi === 'on',
    mode,
    digiAlias: digiAlias === 'off' ? '' : digiAlias,
    wide: +wide,
    node: node === 'on',
    alias,
    ident,
    broadcast: +broadcast,
  }
  if (chip === 'SX1276') settings.correction = +correction
  return { schema: 1, board, chip, maxPower, build: 'Legacy console', settings }
}

function legacyMonitor(lines) {
  const counts = lines.match(/radio_tx_done=(\d+) radio_rx_frames=(\d+) radio_crc_fail=(\d+)/)
  const signal = lines.match(/RSSI=([-\d.]+) SNR=([-\d.]+)/)
  const heard = [],
    routes = [],
    mail = []
  for (const line of lines.split('\n')) {
    if (/ (direct|via)\/\d+$/.test(line)) {
      heard.push([
        line.slice(0, 10).trim(),
        line.slice(11, 21).trim(),
        ...line.slice(56).trim().split(/\s+/).slice(0, 3),
        line.slice(39, 55).trim(),
      ])
    }
    const route = line.match(/^(\S+) (\S+) (\S+) (\d+) (\d+) \d+$/)
    if (route) routes.push(route.slice(1))
    const msg = line.match(/^\s*(\d+) \S+ (\S+?)\s*->(\S+)\s+\((read|new)\)$/)
    if (msg) mail.push(msg.slice(1))
  }
  return {
    rx: counts && +counts[2],
    tx: counts && +counts[1],
    bad: counts && +counts[3],
    rssi: signal && +signal[1],
    snr: signal && +signal[2],
    heard,
    routes,
    mail,
  }
}

export class Link {
  constructor(port, log, packet, lost) {
    this.port = port
    this.log = log
    this.lost = lost
    this.decoder = new Decoder((line) => {
      if (this.pending) this.pending.accept(line)
      else if (!line.startsWith('@AXL ')) log(line)
    }, packet)
  }
  async open() {
    await this.port.open({ baudRate: 115200, bufferSize: 16384 })
    this.writer = this.port.writable.getWriter()
    this.reader = this.port.readable.getReader()
    this.pump = this.read()
    await this.port.setSignals({ dataTerminalReady: true, requestToSend: false })
  }
  async read() {
    try {
      while (true) {
        const { value, done } = await this.reader.read()
        if (done) break
        this.decoder.feed(value)
      }
    } catch (e) {
      if (!this.closed) this.log(e.message)
    } finally {
      this.reader.releaseLock()
      this.pending?.fail(new Error('USB disconnected'))
      if (!this.closed) this.lost()
    }
  }
  async close() {
    this.closed = true
    this.pending?.fail(new Error('Disconnected'))
    await this.reader?.cancel().catch(() => {})
    await this.pump
    this.writer?.releaseLock()
    await this.port.close().catch(() => {})
  }
  exchange(command, parse, timeout = 3500) {
    if (this.pending || this.closed) throw new Error('Serial port busy or closed')
    return new Promise((resolve, reject) => {
      const finish = (callback, result) => {
        if (this.pending !== request) return
        clearTimeout(timer)
        this.pending = null
        callback(result)
      }
      const request = {
        accept: (line) => {
          try {
            const result = parse(line)
            if (result !== undefined) finish(resolve, result)
          } catch (e) {
            finish(reject, e)
          }
        },
        fail: (error) => finish(reject, error),
      }
      const timer = setTimeout(
        () => request.fail(new Error('No reply. Check console mode, reset the node and reconnect.')),
        timeout,
      )
      this.pending = request
      this.writer.write(new TextEncoder().encode('\x18' + command + '\r')).catch(request.fail)
    })
  }
  json(op, args = '', timeout) {
    const id = crypto.getRandomValues(new Uint32Array(2)).join('').slice(0, 16)
    const prefix = '@AXL ' + id + ' '
    return this.exchange(
      'config ' + op + ' ' + id + args,
      (line) => {
        if (op === 'get' && line === 'unknown command') return null
        if (!line.startsWith(prefix)) return
        const reply = JSON.parse(line.slice(prefix.length))
        if (reply.error) throw new Error(reply.error)
        return reply
      },
      timeout,
    )
  }
  console(command) {
    const lines = []
    return this.exchange(command + '\rcallsign', (line) => {
      if (/^callsign=\S+$/.test(line) && lines.at(-1) === 'callsign') return lines.join('\n')
      if (lines.length < 256) lines.push(line)
    })
  }
  async config() {
    if (!this.legacy) {
      const reply = await this.json('get', '', 1800)
      if (reply) return reply
      this.legacy = true
    }
    return legacyConfig(await this.console('info\rradio\rbeacon\rdigi\rnode\rduty'))
  }
  async monitor() {
    if (!this.legacy) return this.json('monitor')
    return legacyMonitor(await this.console('radio\rstats\rmheard\rroutes\rbbs'))
  }
  async set(key, value) {
    if (!this.legacy) {
      const reply = await this.json('set', ' ' + key + ' ' + JSON.stringify(value), 8000)
      if (reply.ok !== true) throw new Error('Write not acknowledged')
      return
    }
    if (!Object.hasOwn(commands, key) || /[^\x20-\x7e]/.test(value))
      throw new Error('Unsupported console field')
    const arg = typeof value === 'boolean' ? (value ? 'on' : 'off') : value === '' ? 'off' : value
    const result = await this.console(commands[key] + ' ' + arg)
    if (/^(usage:|invalid |unknown command|Radio TX active|radio power failed)/m.test(result))
      throw new Error('Console rejected ' + key)
  }
  async terminal(command) {
    if (this.pending || this.closed) throw new Error('Serial port busy or closed')
    await this.writer.write(new TextEncoder().encode('\x18' + command + '\r'))
  }
}
