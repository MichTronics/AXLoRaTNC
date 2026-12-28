// Small, schematic board icons for the picker. The model label identifies the target.
const pcb = {
  devkit: ['#28465a', 69],
  heltec: ['#546680', 72],
  heltec4: ['#753953', 72],
  heltec32: ['#326477', 72],
  lily: ['#285238', 80],
  beam: ['#263d5e', 106],
  supreme: ['#26555e', 106],
}

function illustration(model) {
  if (model === 'solar')
    return `
    <rect x="4" y="6" width="72" height="42" rx="7" fill="#afbec8" />
    <rect x="4" y="3" width="72" height="42" rx="7" fill="#eefaff" />
    <rect x="9" y="7" width="62" height="34" rx="3" fill="#1e3c66" />
    <path d="M24 7v34M40 7v34M56 7v34M9 18h62M9 30h62" stroke="#61a0cf"/>
    <path d="M19 7h30L30 41H9V25Z" fill="#90dbff" opacity=".14"/>
    <path d="M76 22h7v4h-7z" fill="#a0a9b5"/><path d="M82 21h23v6H82z" fill="#475976"/> `
  if (model === 'station')
    return `
    <rect x="9" y="7" width="77" height="40" rx="4" fill="#122134" stroke="#5d7185" />
    <rect x="9" y="4" width="77" height="38" rx="4" fill="#354a62" stroke="#728aa0" />
    <path d="M12 9h70M12 37h70M12 12h70M12 34h70" stroke="#142438" stroke-width="2"/>
    <rect x="1" y="18" width="10" height="10" rx="1" fill="#e1ae61" />
    <rect x="14" y="15" width="34" height="16" rx="2" fill="#0c1a2e"/>
    <path d="M18 25h5l4-7 4 9 3-5h10" stroke="#5be0fa" fill="none"/>
    <text x="54" y="28" fill="#f3f5ff" font-family="monospace" font-size="13">G2</text>`
  if (model === 'rak3112')
    return `
    <rect x="14" y="5" width="78" height="40" rx="4" fill="#42634f" stroke="#a2c2a3" />
    <rect x="25" y="11" width="54" height="27" rx="3" fill="#273b35" stroke="#859a8c" />
    <path d="M29 15h46M29 19h46M29 23h46M29 27h46M29 31h46M29 35h46" stroke="#c6a66a" stroke-width="1.5" />
    <path d="M18 9v32M86 9v32" stroke="#d8c28c" stroke-width="2" />`

  const [color, w] = pcb[model]
  let parts = `<rect x="5" y="6" width="${w}" height="41" rx="5" fill="#050e18"/>
    <rect x="5" y="3" width="${w}" height="41" rx="5" fill="${color}" stroke="#8293a8"/>
    <rect x="1" y="16" width="12" height="15" rx="2" fill="#b9cddd" stroke="#dae7f8"/>
    <path d="M3 19v9" stroke="#677181" stroke-width="2"/>
    <circle cx="18" cy="12" r="2" fill="#61ffd3"/>
    <rect x="15" y="30" width="6" height="6" rx="1" fill="#101620" stroke="#98abbc"/>`
  for (let x = 10; x < w + 4; x += 5) {
    for (const y of [7, 40]) {
      parts += `<circle cx="${x}" cy="${y}" r="1.5" stroke="#d8b27b" stroke-width=".8" fill="#091223"/>`
    }
  }
  if (model === 'devkit')
    return (
      parts +
      `
    <rect x="25" y="12" width="34" height="23" rx="1" fill="#c6ced1"/>
    <path d="M29 16h23m-23 4h15m-15 3h7" stroke="#839195"/>
    <rect x="58" y="11" width="15" height="25" fill="#0e1b28"/>
    <path d="M61 35V14h3v17h3V14h3v20" stroke="#deae65" stroke-width="1.2" fill="none"/>
    <rect x="80" y="6" width="29" height="36" rx="2" fill="#227456" stroke="#6fae8a"/>
    <rect x="84" y="10" width="21" height="23" fill="#adb9c6"/>
    <text x="85" y="24" font-size="10" font-family="monospace" fill="#202c39">E22</text>
    <circle cx="95" cy="37" r="3" fill="#f6bc65"/>`
    )
  if (w > 100)
    parts += `
    <rect x="71" y="11" width="31" height="25" rx="2" fill="#212b3a"/>
    <rect x="74" y="12" width="24" height="23" rx="3" fill="#e4cda0"/>
    <circle cx="86" cy="23" r="2" fill="#ac7135"/>`
  if (model === 'beam')
    return (
      parts +
      `
    <rect x="25" y="11" width="23" height="24" fill="#adbfcc"/>
    <rect x="51" y="11" width="17" height="24" fill="#172337"/>
    <path d="M29 15h15m-15 4h8m-8 3h11" stroke="#7d8992"/>`
    )
  return (
    parts +
    `
    <rect x="23" y="10" width="43" height="27" rx="2" fill="#030d17" stroke="#1b2532"/>
    <rect x="27" y="13" width="35" height="20" rx="1" fill="#0c263d"/>
    <path d="M31 17h15m-15 3h10m-10 3h5m-5 5h27" stroke="#95e5fb" stroke-width="1.5"/>
    <path d="M50 24v-2m3 2v-5m3 5v-8" stroke="#5bf3ce" stroke-width="1.8"/>
    <circle cx="${w}" cy="14" r="3" fill="#f8c770"/>
    <path d="M${w} 21v12" stroke="#bacada" stroke-width="3"/>`
  )
}

for (const el of document.querySelectorAll('.board-art')) {
  el.innerHTML = `<svg viewBox="0 0 114 50" width="96" height="42" aria-hidden="true">${illustration(el.dataset.model)}</svg>`
}
