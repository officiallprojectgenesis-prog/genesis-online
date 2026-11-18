const BACKGROUNDS = [
  './backgrounds/genesis_bg1.jpg',
  './backgrounds/genesis_bg2.jpg',
  './backgrounds/genesis_bg3.jpg',
  './backgrounds/genesis_bg4.jpg',
] as const

const LOADSCREEN_SESSION_KEY = 'genesis-main-menu-bg'

export function chooseLaunchLoadscreen(): string {
  const override = Number(new URLSearchParams(window.location.search).get('loadscreen'))
  if (Number.isInteger(override) && override >= 1 && override <= BACKGROUNDS.length) {
    return BACKGROUNDS[override - 1]!
  }

  const stored = window.sessionStorage.getItem(LOADSCREEN_SESSION_KEY)
  if (stored && BACKGROUNDS.includes(stored as typeof BACKGROUNDS[number])) return stored

  const randomValue = new Uint32Array(1)
  window.crypto.getRandomValues(randomValue)
  const selected = BACKGROUNDS[randomValue[0]! % BACKGROUNDS.length]!
  window.sessionStorage.setItem(LOADSCREEN_SESSION_KEY, selected)
  return selected
}
