// [PROJECT: GENESIS] Custom Tbilisi Night & Overlook Artwork
const GENESIS_BG_COUNT = 2
const LOADSCREEN_SESSION_KEY = 'genesis-main-menu-bg-v2'

export function chooseLaunchLoadscreen(): string {
  const override = Number(new URLSearchParams(window.location.search).get('loadscreen'))
  if (Number.isInteger(override) && override >= 1 && override <= GENESIS_BG_COUNT) {
    return `./backgrounds/genesis_bg${override}.jpg`
  }

  const stored = window.sessionStorage.getItem(LOADSCREEN_SESSION_KEY)
  if (stored && /^\.\/backgrounds\/genesis_bg[1-2]\.jpg$/.test(stored)) return stored

  const randomValue = new Uint32Array(1)
  window.crypto.getRandomValues(randomValue)
  const selected = `./backgrounds/genesis_bg${(randomValue[0]! % GENESIS_BG_COUNT) + 1}.jpg`
  window.sessionStorage.setItem(LOADSCREEN_SESSION_KEY, selected)
  return selected
}
