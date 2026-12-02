import { lazy, Suspense, useEffect, useState } from 'react'
import { I18nProvider } from './i18n'
import { MainMenu } from './MainMenu'
import { ConnectModals, NativeMessageModal } from './components/Modals'
import { useMenuBridge } from './menuBridge'

// [PROJECT: GENESIS] Server Browser route removed; only Main Menu and Settings remain.
const loadSettings = () => import('./Settings').then(({ Settings }) => ({ default: Settings }))
const Settings = lazy(loadSettings)

type View = 'main-menu' | 'settings'

function viewFromLocation(): View {
  if (window.location.hash === '#/settings') return 'settings'
  return 'main-menu'
}

export function Experience() {
  const [view, setView] = useState<View>(viewFromLocation)
  const [wasInGame, setWasInGame] = useState(false)
  const menu = useMenuBridge()

  useEffect(() => {
    if (menu.state.inGame) {
      setWasInGame(true)
    }
  }, [menu.state.inGame])

  const connectionLost = !menu.state.inGame && (wasInGame || menu.state.connect.phase === 'failed')
  const connectionError = menu.state.connect.error?.message

  useEffect(() => {
    const syncView = () => setView(viewFromLocation())
    window.addEventListener('hashchange', syncView)
    return () => window.removeEventListener('hashchange', syncView)
  }, [])

  useEffect(() => {
    let secondFrame: number | undefined
    const firstFrame = window.requestAnimationFrame(() => {
      secondFrame = window.requestAnimationFrame(() => { void loadSettings() })
    })
    return () => {
      window.cancelAnimationFrame(firstFrame)
      if (secondFrame !== undefined) window.cancelAnimationFrame(secondFrame)
    }
  }, [])

  return (
    <I18nProvider locale={menu.state.locale} translations={menu.state.translations}>
      {view === 'settings' ? (
        <Suspense fallback={<div className="route-loading" aria-label="Loading settings" />}>
          <Settings onClose={() => { window.location.hash = '' }} />
        </Suspense>
      ) : (
        <MainMenu
          buildNumber={menu.state.buildNumber}
          inGame={menu.state.inGame}
          connectionLost={connectionLost}
          connectionError={connectionError}
          onResume={() => menu.command('menu:resume')}
          onDisconnect={() => menu.command('menu:disconnect')}
          onQuickConnect={() => menu.command('menu:quickConnect')}
          onSettings={() => menu.command('menu:settings', () => { window.location.hash = '/settings' })}
          onQuit={() => menu.command('menu:quit', () => window.close())}
        />
      )}
      <ConnectModals
        connect={menu.state.connect}
        onSubmitPassword={menu.submitConnectionPassword}
        onRetry={menu.retryConnection}
        onDismiss={menu.dismissConnection}
      />
      <NativeMessageModal dialog={menu.state.dialog} onRespond={menu.respondToDialog} />
    </I18nProvider>
  )
}
