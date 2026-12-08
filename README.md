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

## What's Included

- **Input & Latency** — Just Input prediction with ping/jitter auto-tune, instant hook/shot visual sync, instant sounds/effects, input debounce, and audio/swapchain latency controls.
- **Visuals & FX** — Better Hook Physics, Speed Stretch, Bloom, live GPU Color Vibrance & Sharpness, HDR mode, hit/explosion/teleporter effects, freeze path trail, and Freeze Heatmap.
- **Cameras & Map** — Rounded Picture-in-Picture camera (dummy, team, or player), in-game slow-motion Fail Replay PiP, Teleporter Exit Peek, and Switch X-Ray.
- **Clips & Audio** — Instant Clips with replay buffer, keybinds, thumbnails, Video (MP4) and GIF export with selectable quality, and a per-event Audio Mixer.
- **Social & QoL** — Interactive main menu lobby, Direct UDP Auto-Join (including an Auto Join button on full-server popups), Recent Servers tab, Quick Command Menu (`Ctrl+K`), lag detector, session summary, player notes, pinned chat mentions, clipboard join banner, crash reconnect prompt, and native Discord Rich Presence.
- **Configuration** — Dedicated `jc_*` config domain (`settings_JustClient.cfg`), searchable config browser, and hideable settings tabs from the Info page.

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
