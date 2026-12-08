<div align="center">
  <img src="data/justclient/logo.png" alt="JustClient" width="120" />
  <h1>JustClient</h1>
  <p>A clean DDNet client built on top of DDNet, TClient, and BestClient.</p>

  <p>
    <a href="https://github.com/adalet-adam/JustClient/releases"><img src="https://img.shields.io/badge/release-v0.1.0--beta-2f81f7?style=flat-square" alt="Release v0.1.0-beta" /></a>
    <a href="https://discord.gg/NYeshFcJUM"><img src="https://img.shields.io/badge/Discord-Join-5865F2?style=flat-square&logo=discord&logoColor=white" alt="Discord" /></a>
    <a href="https://github.com/adalet-adam/JustClient"><img src="https://img.shields.io/badge/GitHub-JustClient-181717?style=flat-square&logo=github&logoColor=white" alt="GitHub" /></a>
  </p>
</div>

---

## Screenshots

<sub>All screenshots below were captured in **v0.1.0-beta**.</sub>

### Main Menu

<p align="center">
  <img src="docs/screenshots/justclient_main_menu.png" width="88%" alt="JustClient Main Menu (v0.1.0-beta)" />
</p>

### Settings

#### Input & Latency · Visuals & FX

<p align="center">
  <img src="docs/screenshots/justclient_tab_input.png" width="49%" alt="Input & Latency (v0.1.0-beta)" />
  <img src="docs/screenshots/justclient_tab_visuals.png" width="49%" alt="Visuals & FX (v0.1.0-beta)" />
</p>

#### Cameras & Map · Clips & Audio

<p align="center">
  <img src="docs/screenshots/justclient_tab_cameras.png" width="49%" alt="Cameras & Map (v0.1.0-beta)" />
  <img src="docs/screenshots/justclient_tab_clips_audio.png" width="49%" alt="Clips & Audio (v0.1.0-beta)" />
</p>

#### Social & QoL · Config

<p align="center">
  <img src="docs/screenshots/justclient_tab_social_qol.png" width="49%" alt="Social & QoL (v0.1.0-beta)" />
  <img src="docs/screenshots/justclient_tab_config.png" width="49%" alt="Config (v0.1.0-beta)" />
</p>

#### Info

<p align="center">
  <img src="docs/screenshots/justclient_tab_info.png" width="68%" alt="Info (v0.1.0-beta)" />
</p>

---

## Features

<details>
<summary>View all features</summary>

### Input & Latency
- **Just Input** — input prediction with optional ping/jitter auto-tune
- **Micro Extrapolation & Snapshot Boost** — reduces visual delay safely
- **Instant Hook, Shots & Sounds** — syncs hooks, shots, and sound feedback locally
- **Input Polling & Debounce** — polls before render/send and filters double-clicks
- **Latency Controls** — swapchain buffer, queue, HUD refresh rate, and audio buffer options

### Visuals & FX
- **Hook Physics** — smoother hook curve with optional release recoil
- **Speed Stretch** — subtle tee stretch based on velocity
- **Bloom** — glow on lasers, projectiles, pickups, and map tiles
- **Color & HDR** — Color Vibrance, Sharpness, and HDR mode
- **Effects** — hit/explosion waves, landing sparks, teleporter/finish effects, freeze trail, screen shake
- **Freeze Heatmap** — marks where you freeze on the map

### Cameras & Map
- **PiP Camera** — second corner camera for dummy, teammate, or a chosen player
- **Fail Replay** — slow-motion replay of your last few seconds without leaving the server
- **TP Exit Peek** — previews teleporter exits when aiming or standing near one
- **Switch X-Ray** — shows lines between switches and their doors

### Clips & Audio
- **Instant Clips** — save clips or GIFs with keybinds, preview thumbnails, and export to MP4/GIF
- **Audio Mixer** — separate volume sliders for hook, weapons, freeze, other players, and chat

### Social & QoL
- **Main Menu Lobby** — playable lobby with portals and online friends
- **Auto-Join** — retries full servers automatically, with a button on the full-server popup
- **Recent Servers & Favorite Folders** — server history tab and custom favorite groups
- **Quick Command Menu (`Ctrl+K`)** — quick search for commands and settings
- **Lag Warning & Session Summary** — basic lag indicator and playtime/freeze stats
- **Player Notes & Pinned Mentions** — notes on players and pinned chat mentions
- **Clipboard Join & Crash Reconnect** — join copied IPs or reconnect after a crash
- **KoG Auto-Login** — optional automatic login on KoG servers
- **Discord Rich Presence** — shows map and server status on Discord
- **Settings Management** — separate `settings_JustClient.cfg`, searchable config tab, and hideable tabs

</details>

---

## Download

Prebuilt **Linux** and **Windows** binaries are available on the [Releases](https://github.com/adalet-adam/JustClient/releases) page.

---

## Building from Source (Linux)

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc) --target DDNet
./build/DDNet
```

---

## Credits & License

- Built on [DDNet](https://github.com/ddnet/ddnet), [TClient](https://github.com/TaterClient/TClient), and [BestClient](https://github.com/BestProjectTeam/BestClient).
- Developed by [adalet adam](https://github.com/adalet-adam).
- Licensed under the DDNet / Teeworlds license (see `license.txt`).
