import { useEffect, useMemo, useRef, useState } from 'react'
import { useI18n } from './i18n'
import { chooseLaunchLoadscreen } from './loadscreen'
import { notifyMenuVisualReady } from './menuBridge'
import { playUiSound } from './uiSound'
import './MainMenu.css'

interface MainMenuProps {
  buildNumber: number
  inGame: boolean
  connectionLost?: boolean
  connectionError?: string
  onResume: () => void
  onDisconnect: () => void
  onQuickConnect: () => void
  onSettings: () => void
  onQuit: () => void
}

interface MenuItem {
  id: string
  label: string
  description: string
  badge?: string
  variant?: 'default' | 'quit'
  icon: 'play' | 'settings' | 'quit' | 'resume' | 'disconnect'
  action?: () => void
}

function MenuIcon({ kind }: { kind: MenuItem['icon'] }) {
  switch (kind) {
    case 'play':
    case 'resume':
      return (
        <svg viewBox="0 0 24 24" aria-hidden="true">
          <path d="M8 5.5v13l10-6.5-10-6.5Z" fill="currentColor" />
        </svg>
      )
    case 'settings':
      return (
        <svg viewBox="0 0 24 24" aria-hidden="true">
          <path d="M12 8.75a3.25 3.25 0 1 0 0 6.5 3.25 3.25 0 0 0 0-6.5Zm8.2 2.25-1.7-.3a6.9 6.9 0 0 0-.6-1.45l1-1.4a.75.75 0 0 0-.08-.95l-1.4-1.4a.75.75 0 0 0-.95-.08l-1.4 1a6.9 6.9 0 0 0-1.45-.6l-.3-1.7a.75.75 0 0 0-.74-.62h-2a.75.75 0 0 0-.74.62l-.3 1.7a6.9 6.9 0 0 0-1.45.6l-1.4-1a.75.75 0 0 0-.95.08l-1.4 1.4a.75.75 0 0 0-.08.95l1 1.4a6.9 6.9 0 0 0-.6 1.45l-1.7.3a.75.75 0 0 0-.62.74v2c0 .36.26.67.62.74l1.7.3c.14.5.34.99.6 1.45l-1 1.4a.75.75 0 0 0 .08.95l1.4 1.4c.26.26.67.29.95.08l1.4-1c.46.26.95.46 1.45.6l.3 1.7c.07.36.38.62.74.62h2c.36 0 .67-.26.74-.62l.3-1.7c.5-.14.99-.34 1.45-.6l1.4 1c.28.21.69.18.95-.08l1.4-1.4a.75.75 0 0 0 .08-.95l-1-1.4c.26-.46.46-.95.6-1.45l1.7-.3a.75.75 0 0 0 .62-.74v-2a.75.75 0 0 0-.62-.74Z" fill="currentColor" />
        </svg>
      )
    case 'disconnect':
      return (
        <svg viewBox="0 0 24 24" aria-hidden="true">
          <path d="M10 17v-2H4V5h6V3H4a2 2 0 0 0-2 2v10a2 2 0 0 0 2 2h6Zm5.5-9.5-1.4 1.4 2.1 2.1H8v2h8.2l-2.1 2.1 1.4 1.4L20 12l-4.5-4.5Z" fill="currentColor" />
        </svg>
      )
    case 'quit':
      return (
        <svg viewBox="0 0 24 24" aria-hidden="true">
          <path d="M11 3h2v10h-2V3Zm5.66 2.34-1.42 1.42A6.98 6.98 0 0 1 19 13a7 7 0 1 1-10.24-6.24L7.34 5.34A9 9 0 1 0 21 13a8.96 8.96 0 0 0-4.34-7.66Z" fill="currentColor" />
        </svg>
      )
  }
}

export function MainMenu(props: MainMenuProps) {
  const { t } = useI18n()
  const [selectedIndex, setSelectedIndex] = useState(0)
  const [loadscreen] = useState(chooseLaunchLoadscreen)
  const [artReady, setArtReady] = useState(false)
  const previousSelectedIndex = useRef(selectedIndex)
  const visualReadySent = useRef(false)

  // [PROJECT: GENESIS] Only ESC pause menu (in-game or after disconnect); pre-game shows Connecting only
  const showMenu = props.inGame || Boolean(props.connectionLost)
  const items = useMemo<MenuItem[]>(
    () => props.inGame
      ? [
          { id: 'resume', label: t('main.resumeGame'), description: 'Return to game', badge: 'ESC', icon: 'resume', action: props.onResume },
          { id: 'quick-connect', label: 'Reconnect', description: 'Reconnect to Project Genesis', icon: 'play', action: props.onQuickConnect },
          { id: 'settings', label: t('common.settings'), description: 'Audio, video and controls', icon: 'settings', action: props.onSettings },
          { id: 'quit', label: t('main.quitGame'), description: 'Close the game client', variant: 'quit', icon: 'quit', action: props.onQuit },
        ]
      : props.connectionLost
        ? [
            { id: 'quick-connect', label: 'Reconnect', description: 'Reconnect to Project Genesis', badge: 'ENTER', icon: 'play', action: props.onQuickConnect },
            { id: 'settings', label: t('common.settings'), description: 'Graphics, audio and keybinds', icon: 'settings', action: props.onSettings },
            { id: 'quit', label: t('main.quitGame'), description: 'Exit to desktop', variant: 'quit', icon: 'quit', action: props.onQuit },
          ]
        : [],
    [props, t],
  )

  useEffect(() => {
    setSelectedIndex(0)
  }, [props.inGame])

  useEffect(() => {
    if (previousSelectedIndex.current !== selectedIndex) playUiSound('highlight')
    previousSelectedIndex.current = selectedIndex
  }, [selectedIndex])

  useEffect(() => {
    if (visualReadySent.current || (!props.inGame && !artReady)) return

    let cancelled = false
    let firstFrame = 0
    let secondFrame = 0
    let animationTimer = 0
    const notifyAfterPaint = () => {
      firstFrame = window.requestAnimationFrame(() => {
        secondFrame = window.requestAnimationFrame(() => {
          if (cancelled || visualReadySent.current) return
          visualReadySent.current = true
          notifyMenuVisualReady()
        })
      })
    }

    const fontsReady = document.fonts.ready.then(() => undefined, () => undefined)
    const animationReady = props.inGame
      ? Promise.resolve()
      : new Promise<void>((resolve) => {
          animationTimer = window.setTimeout(resolve, 100)
        })
    void Promise.all([fontsReady, animationReady]).then(notifyAfterPaint)
    return () => {
      cancelled = true
      window.clearTimeout(animationTimer)
      window.cancelAnimationFrame(firstFrame)
      window.cancelAnimationFrame(secondFrame)
    }
  }, [artReady, props.inGame])

  const activate = (item: MenuItem) => {
    playUiSound('select')
    item.action?.()
  }

  useEffect(() => {
    const onKeyDown = (event: KeyboardEvent) => {
      if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
        event.preventDefault()
        const direction = event.key === 'ArrowDown' ? 1 : -1
        setSelectedIndex((current) => (current + direction + items.length) % items.length)
      } else if (event.key === 'Enter') {
        const item = items[selectedIndex]
        if (item) activate(item)
      }
    }

    window.addEventListener('keydown', onKeyDown)
    return () => window.removeEventListener('keydown', onKeyDown)
  }, [items, selectedIndex])

  return (
    <main className={`main-menu genesis-menu${props.inGame ? ' main-menu--ingame' : ''}${!showMenu ? ' genesis-menu--centered' : ''}`}>
      {!props.inGame && (
        <div className="main-menu__art" aria-hidden="true">
          <img
            className="main-menu__scene"
            src={loadscreen}
            alt=""
            draggable={false}
            fetchPriority="high"
            onLoad={() => setArtReady(true)}
            onError={() => setArtReady(true)}
          />
        </div>
      )}
      <div className="genesis-menu__vignette" aria-hidden="true" />

      <div className="genesis-menu__sidebar">
        <header className="genesis-menu__brand">
          <img className="genesis-menu__logo" src="./genesis_logo.png" alt="Project : Genesis" draggable={false} />
          <div className="genesis-menu__titles">
            <h1 className="genesis-menu__name">PROJECT GENESIS</h1>
            <span className="genesis-menu__tagline">GENESIS RP</span>
          </div>
        </header>

        <nav className="genesis-menu__nav" aria-label="Main navigation">
          {props.connectionLost && !props.inGame && (
            <div className="genesis-disconnect-banner" role="alert">
              <div className="genesis-disconnect-banner__dot" aria-hidden="true" />
              <div className="genesis-disconnect-banner__copy">
                <strong>სერვერთან კავშირი გაწყდა</strong>
                <span>{props.connectionError || 'Connection to Project Genesis was lost'}</span>
              </div>
            </div>
          )}

          {showMenu ? (
            items.map((item, index) => {
              const isSelected = index === selectedIndex
              const isQuit = item.variant === 'quit'
              return (
                <button
                  key={item.id}
                  type="button"
                  className={`genesis-nav-card${isSelected ? ' genesis-nav-card--active' : ''}${isQuit ? ' genesis-nav-card--quit' : ''}`}
                  aria-current={isSelected ? 'page' : undefined}
                  onMouseEnter={() => setSelectedIndex(index)}
                  onFocus={() => setSelectedIndex(index)}
                  onClick={() => activate(item)}
                >
                  <span className="genesis-nav-card__icon" aria-hidden="true">
                    <MenuIcon kind={item.icon} />
                  </span>
                  <span className="genesis-nav-card__content">
                    <span className="genesis-nav-card__title">{item.label}</span>
                    <span className="genesis-nav-card__desc">{item.description}</span>
                  </span>
                  {item.badge && (
                    <span className="genesis-nav-card__badge">{item.badge}</span>
                  )}
                </button>
              )
            })
          ) : (
            <div className="genesis-connecting-card" role="status" aria-live="polite">
              <span className="genesis-connecting-spinner" aria-hidden="true" />
              <span className="genesis-nav-card__content">
                <span className="genesis-nav-card__title">Connecting...</span>
                <span className="genesis-nav-card__desc">სერვერთან დაკავშირება...</span>
              </span>
            </div>
          )}
        </nav>
      </div>

      <footer className="genesis-menu__footer">
        <span>Project Genesis{props.inGame ? ' — Pause' : props.connectionLost ? ' — Disconnected' : ''}</span>
        {showMenu && (
          <span className="genesis-menu__keys">
            {props.inGame && <><kbd>Esc</kbd> {t('common.resume')}&nbsp;&nbsp;</>}
            <kbd>↑</kbd><kbd>↓</kbd> Select&nbsp;&nbsp; <kbd>Enter</kbd> Confirm
          </span>
        )}
      </footer>
    </main>
  )
}
