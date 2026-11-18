import { useEffect, useMemo, useRef, useState } from 'react'
import { useI18n } from './i18n'
import { chooseLaunchLoadscreen } from './loadscreen'
import { notifyMenuVisualReady, type MenuFeaturedServer, type MenuIdentity, type MenuLanguage } from './menuBridge'
import { playUiSound } from './uiSound'
import './MainMenu.css'

interface MainMenuProps {
  buildNumber: number
  inGame: boolean
  identity: MenuIdentity
  featuredServer: MenuFeaturedServer | null
  locale: string
  languages: readonly MenuLanguage[]
  onBrowseServers: () => void
  onResume: () => void
  onDisconnect: () => void
  onQuickConnect: () => void
  onMapEditor: () => void
  onSettings: () => void
  onAbout: () => void
  onUpdates: () => void
  onIdentity: () => void
  onPlayFeatured: () => void
  onLanguage: (locale: string) => void
  onQuit: () => void
}

interface MenuItem {
  id: string
  label: string
  caption?: string
  action?: () => void
}

export function MainMenu(props: MainMenuProps) {
  const { t } = useI18n()
  const [selectedIndex, setSelectedIndex] = useState(0)
  const [loadscreen] = useState(chooseLaunchLoadscreen)
  const [artReady, setArtReady] = useState(false)
  const previousSelectedIndex = useRef(selectedIndex)
  const visualReadySent = useRef(false)

  const items = useMemo<MenuItem[]>(
    () => props.inGame
      ? [
          {
            id: 'resume',
            label: t('main.resumeGame'),
            action: props.onResume,
          },
          {
            id: 'settings',
            label: t('common.settings'),
            action: props.onSettings,
          },
          {
            id: 'disconnect',
            label: t('common.disconnect'),
            action: props.onDisconnect,
          },
          {
            id: 'quit',
            label: t('main.quitGame'),
            action: props.onQuit,
          },
        ]
      : [
          {
            id: 'quick-connect',
            label: 'Play Project Genesis',
            caption: 'Connect directly to Project Genesis (projectgenesis.duckdns.org:33333)',
            action: props.onQuickConnect,
          },
          {
            id: 'settings',
            label: t('common.settings'),
            action: props.onSettings,
          },
          {
            id: 'quit',
            label: t('main.quitGame'),
            action: props.onQuit,
          },
        ],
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
          animationTimer = window.setTimeout(resolve, 190)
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

  const selected = items[selectedIndex] ?? items[0]!

  return (
    <main className={`main-menu${props.inGame ? ' main-menu--ingame' : ''}`}>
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
      <div className="main-menu__wash" aria-hidden="true" />

      <section className="main-menu__content" aria-label={t('aria.mainMenu')}>
        <header className="main-menu__brand">
          <img className="main-menu__logo-mark" src="./genesis_logo.png" alt="Project Genesis" draggable={false} />
          <h1>
            <span>Project</span>
            <strong>Genesis</strong>
          </h1>
        </header>

        <nav className="main-menu__nav" aria-label={t('aria.mainNavigation')}>
          {items.map((item, index) => {
            const isSelected = index === selectedIndex
            return (
              <button
                key={item.id}
                type="button"
                className={`main-menu__item${isSelected ? ' main-menu__item--selected' : ''}`}
                aria-current={isSelected ? 'page' : undefined}
                onMouseEnter={() => setSelectedIndex(index)}
                onFocus={() => setSelectedIndex(index)}
                onClick={() => activate(item)}
              >
                <span className="main-menu__marker" aria-hidden="true">
                  &#9656;
                </span>
                <span>{item.label}</span>
              </button>
            )
          })}
        </nav>

        {selected.caption && (
          <p className="main-menu__caption" aria-live="polite">
            {selected.caption}
          </p>
        )}
      </section>

      <footer className="main-menu__footer">
        <span>{props.inGame ? t('main.inGame') : 'Project Genesis // Dedicated Client'}</span>
        <span className="main-menu__controls">
          {props.inGame && <><kbd>Esc</kbd> {t('common.resume')}&nbsp;&nbsp; </>}
          <kbd>↑</kbd><kbd>↓</kbd> {t('common.select')}&nbsp;&nbsp; <kbd>Enter</kbd> {t('common.confirm')}
        </span>
      </footer>
    </main>
  )
}
