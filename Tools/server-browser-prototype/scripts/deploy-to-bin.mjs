/**
 * Copie le bundle construit (dist/) vers le dossier que le client Neon sert
 * via le scheme local CEF : <repo>/Bin/mta/cef/serverbrowser/
 * ainsi que <repo>/Shared/data/MTA San Andreas/MTA/cef/serverbrowser/
 * pour éviter que MSBuild / install_data n'écrase le bundle.
 */
import { cpSync, existsSync, mkdirSync, rmSync } from 'node:fs'
import { dirname, join, resolve } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = dirname(dirname(fileURLToPath(import.meta.url)))
const dist = join(root, 'dist')
const targets = [
  resolve(root, '..', '..', 'Bin', 'mta', 'cef', 'serverbrowser'),
  resolve(root, '..', '..', 'Shared', 'data', 'MTA San Andreas', 'MTA', 'cef', 'serverbrowser'),
]

if (!existsSync(dist)) {
  console.error('dist/ introuvable — lancer "npm run build" d\'abord.')
  process.exit(1)
}

for (const target of targets) {
  rmSync(target, { recursive: true, force: true })
  mkdirSync(target, { recursive: true })
  cpSync(dist, target, { recursive: true })
  console.log(`Bundle copié vers ${target}`)
}
