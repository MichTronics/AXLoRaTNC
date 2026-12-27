const icons = {
  usb: 'M12 22V2m-3 3 3-3 3 3M5 10v4l7 4m7-11v4l-7 4M4 8h2v2H4zM18 5h2v2h-2zM11 21h2',
  flash: 'M14 2 4 14h7l-1 8 10-12h-7z',
  sliders: 'M3 5h4m4 0h10M3 12h10m4 0h4M3 19h4m4 0h10M7 3v4m10 3v4M7 17v4',
  pulse: 'M2 12h5l3-9 4 18 3-9h5',
  play: 'M6 4v16l13-8z',
  lock: 'M5 10h14v11H5zM8 10V7a4 4 0 1 1 8 0v3M12 14v3',
  exit: 'M10 4H4v16h6m-1-8h12m-5-5 5 5-5 5',
  check: 'M4 12l5 5L20 6',
  refresh: 'M20 5v6h-6M4 19v-6h6M20 11a8 8 0 0 0-15-3m-1 5a8 8 0 0 0 15 3',
  download: 'M4 16v4h16v-4M12 3v12m-5-5 5 5 5-5',
  upload: 'M4 16v4h16v-4M12 16V4M7 9l5-5 5 5',
  radio:
    'M9 21l3-10 3 10m-5-3h4M5 3a10 10 0 0 0 0 14M19 3a10 10 0 0 1 0 14M8 6a6 6 0 0 0 0 8m8-8a6 6 0 0 1 0 8M11 10h2',
  map: 'M12 22s8-8 8-13a8 8 0 1 0-16 0c0 5 8 13 8 13M15 9a3 3 0 1 1-6 0 3 3 0 1 1 6 0',
  repeat: 'M3 11V7h17l-4-4M21 13v4H4l4 4',
  network: 'M9 3h6v5H9zM3 16h6v5H3zM15 16h6v5h-6zM6 16v-4h12v4M12 8v4',
  wifi: 'M2 8q10-10 20 0M5 12q7-7 14 0m-11 4q4-4 8 0m-4 4h.1',
  chip: 'M5 5h14v14H5zM9 9h6v6H9zM9 2v3m6-3v3M9 19v3m6-3v3M2 9h3m-3 6h3M19 9h3m-3 6h3',
}
export function icon(name) {
  return (
    '<svg aria-hidden="true" width="19" height="19" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="' +
    icons[name] +
    '"/></svg>'
  )
}
for (const el of document.querySelectorAll('[data-icon]'))
  el.insertAdjacentHTML('afterbegin', icon(el.dataset.icon))

// Deterministic layered landscape. Keep the mast aligned to the ridge at x=720.
function landscape(id) {
  let seed = 921
  const rand = () => (seed = (seed * 16807) % 2147483647) / 2147483647
  let art = ''
  for (let i = 0; i < 250; i++)
    art += `<circle cx="${rand() * 1000}" cy="${rand() * 260}" r="${rand() * 1.25}" opacity="${rand()}" fill="white"/>`
  for (let r = 28; r <= 245; r += 32)
    art += `<circle cx="720" cy="112" r="${r}" fill="none" stroke="#7cfaff" opacity="${0.62 - r / 440}" stroke-dasharray="${r > 180 ? '3 6' : 'none'}"/>`
  const ridge = (color, points, trees) => {
    let path = 'M0 450'
    for (let x = 0; x <= 1000; x += 2) {
      const i = Math.floor(x / 50)
      const y = Math.round(
        points[i] +
          (((points[i + 1] || points[i]) - points[i]) * (x % 50)) / 50 +
          Math.sin(x * 0.13) * 3 +
          rand() * 7,
      )
      path += 'L' + x + ' ' + y
      if (trees && rand() < 0.36 && Math.abs(x - 720) > 12) {
        const h = Math.round(rand() * trees + 5)
        path += `l-4 2 2-${h * 0.4} -1 1 3-${h * 0.6} 3 ${h * 0.6} -1 -1 2 ${h * 0.4}`
      }
    }
    art += '<path fill="' + color + '" d="' + path + 'L1000 450Z"/>'
  }
  ridge(
    '#315e83',
    [300, 280, 290, 300, 280, 290, 275, 260, 245, 210, 233, 193, 240, 182, 219, 182, 208, 175, 207, 147, 180],
  )
  ridge(
    '#214362',
    [300, 300, 310, 310, 280, 290, 300, 310, 260, 244, 269, 253, 278, 242, 230, 267, 238, 225, 199, 217, 198],
  )
  ridge(
    '#162f4b',
    [290, 310, 320, 350, 330, 310, 319, 284, 275, 315, 324, 332, 305, 295, 280, 308, 277, 286, 258, 245, 224],
    12,
  )
  for (let i = 0; i < 110; i++)
    art += `<circle cx="${410 + rand() * 600}" cy="${285 + rand() * 62}" r="${rand() * 1.7}" fill="#ffce91"/>`
  ridge(
    '#0d2037',
    [320, 350, 330, 310, 300, 350, 370, 350, 322, 315, 354, 350, 331, 281, 246, 254, 293, 336, 318, 300, 285],
    19,
  )
  art +=
    '<g stroke="#07162a" stroke-width="4" fill="none"><path d="M699 262L720 112L741 262M720 112V88M706 215h28M710 174h20M710 155h20M699 260l35-45-24-41 20-19m11 105-35-45 24-41-20-19M718 137l-30 118m34-118 38 124"/><path stroke-width="7" d="M711 131v18m18-18v18"/></g>'
  art += `<circle cx="720" cy="112" r="44" fill="url(#glow${id})"/><circle cx="720" cy="112" r="6" fill="#ecffff"/><circle cx="720" cy="112" class="wave" r="12" stroke="#8affee" fill="none"/>`
  ridge(
    '#091424',
    [390, 380, 370, 390, 350, 384, 394, 380, 365, 376, 392, 398, 405, 385, 370, 348, 341, 357, 355, 310, 299],
    48,
  )
  return `<svg viewBox="0 0 1000 440" preserveAspectRatio="xMaxYMid slice" width="100%" height="100%">
    <defs><radialGradient id="sky${id}" cx=".76" cy=".65" r=".73">
    <stop stop-color="#ffc38e"/><stop offset=".2" stop-color="#4daabb"/><stop offset=".51" stop-color="#215081"/><stop offset="1" stop-color="#0e1e35"/></radialGradient>
    <radialGradient id="glow${id}"><stop stop-color="#47ffe0"/><stop offset="1" stop-color="#31ffdf" stop-opacity="0"/></radialGradient></defs>
    <rect width="1000" height="440" fill="url(#sky${id})"/>${art}</svg>`
}
document.querySelectorAll('.sky').forEach((el, i) => (el.innerHTML = landscape(i)))
