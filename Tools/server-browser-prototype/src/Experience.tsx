import { lazy, Suspense, useEffect, useState } from 'react'
import { I18nProvider } from './i18n'
import { MainMenu } from './MainMenu'
import { ConnectModals, NativeMessageModal } from './components/Modals'
import { useMenuBridge } from './menuBridge'

const loadSettings = () => import('./Settings').then(({ Settings }) => ({ default: Settings }))
const Settings = lazy(loadSettings)

type View = 'main-menu' | 'settings'

function viewFromLocation(): View {
  if (window.location.hash === '#/settings') return 'settings'
  return 'main-menu'
}

/**
 * Keeps the prototype's screens behind a deliberately tiny router. The native
 * client can replace this boundary with its CEF navigation without coupling
 * the main menu to the server browser store.
 */
export function Experience() {
  const [view, setView] = useState<View>(viewFromLocation)
  const menu = useMenuBridge()

  useEffect(() => {
    const syncView = () => setView(viewFromLocation())
    window.addEventListener('hashchange', syncView)
    return () => window.removeEventListener('hashchange', syncView)
  }, [])

  useEffect(() => {
    // Keep Settings out of the first paint, then warm its small JS/CSS chunk
    // immediately afterwards. Waiting for an idle callback was observable on
    // busy game frames and made the first visit feel slower than later visits.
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
            identity={menu.state.identity}
            featuredServer={null}
            locale={menu.state.locale}
            languages={menu.state.languages}
            onBrowseServers={() => menu.command('menu:quickConnect')}
            onResume={() => menu.command('menu:resume')}
            onDisconnect={() => menu.command('menu:disconnect')}
            onQuickConnect={() => menu.command('menu:quickConnect')}
            onMapEditor={() => menu.command('menu:mapEditor')}
            onSettings={() => menu.command('menu:settings', () => { window.location.hash = '/settings' })}
            onAbout={() => menu.command('menu:about')}
            onUpdates={() => {}}
            onIdentity={() => {}}
            onPlayFeatured={() => menu.command('menu:quickConnect')}
            onLanguage={menu.setLanguage}
            onQuit={() => menu.command('menu:quit', () => window.close())}
          />
        )}
      <ConnectModals
        connect={menu.state.connect}
        onSubmitPassword={menu.submitConnectionPassword}
        onRetry={menu.retryConnection}
        onDismiss={menu.dismissConnection}
        onLinkIdentity={() => menu.dismissConnection()}
      />
      <NativeMessageModal dialog={menu.state.dialog} onRespond={menu.respondToDialog} />
    </I18nProvider>
  )
}
