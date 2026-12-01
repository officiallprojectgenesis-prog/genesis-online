# Project : Genesis — Custom Branding Assets Guide

Replace the placeholder assets at the paths below with your final artwork before building your release.

| Asset | Path(s) | Exact Format | Recommended Dimensions | Notes |
| --- | --- | --- | --- | --- |
| **Executable Icon** | `Client/launch/resource/genesis.ico`<br>`branding/genesis.ico` | `.ico` (multi-size) | `16x16`, `32x32`, `48x48`, `256x256` (32-bit RGBA) | Used by `Client/launch/launch.rc` and `Client/core/core.rc` (`IDI_ICON1`). |
| **Main Menu & UI Logo** | `Tools/server-browser-prototype/public/genesis_logo.png` | `.png` (transparent RGBA) | `512x512` (square) or `800x240` (wordmark) | Automatically copied into `Bin/MTA/cef/serverbrowser/` by `npm run build:client`. |
| **Menu / Loadscreen Backgrounds** | `Tools/server-browser-prototype/public/backgrounds/genesis_bg1.jpg` (through `genesis_bg4.jpg`) | `.jpg` or `.webp` | `1920x1080` (16:9, `< 1 MB` each) | Used as rotating/layered backdrop in Main Menu and Loading Screen. |
| **Splash Screen** | Procedural GDI in `Client/loader/SplashWindow.cpp` | Borderless Dark & Emerald GDI | `500x250` logical px (DPI-scaled) | Legacy `Client/loader/resource/splash.bmp` (`1000x500` 24-bit BMP) is preserved for resource compatibility. |
| **Discord Rich Presence Image** | Discord Developer Portal -> Rich Presence -> Art Assets | `.png` or `.jpg` | `1024x1024` (min `512x512`) | Upload under the asset key **`genesis_logo`** for your `GENESIS_DISCORD_APP_ID`. |
