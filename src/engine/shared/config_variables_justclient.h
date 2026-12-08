// JustClient settings (saved separately in settings_JustClient.cfg)

// Performance & Vulkan
MACRO_CONFIG_INT(JcUltraFps, jc_ultra_fps, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Enable Maximum FPS Mode (monitor-paced render skip, uncapped game loop)")
MACRO_CONFIG_INT(JcPresentRate, jc_present_rate, 0, 0, 2000, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Target visual present rate in Hz when jc_ultra_fps is enabled (0 = auto 2x monitor Hz)")
MACRO_CONFIG_INT(JcVulkanTearFree, jc_vulkan_tear_free, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Prefer Vulkan MAILBOX (tear-free fast sync, uncapped FPS) over IMMEDIATE when vsync is off")
MACRO_CONFIG_INT(JcVulkanMinSwapImages, jc_vulkan_min_swap_images, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Use minimum Vulkan swapchain image count in immediate mode when vsync is off")
MACRO_CONFIG_INT(JcVulkanLowLatencyPacing, jc_vulkan_low_latency_pacing, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Vulkan Reflex-style frame pacing (keeps GPU present queue depth at 0)")
MACRO_CONFIG_INT(JcVulkanHdr, jc_vulkan_hdr, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Enable Vulkan HDR10 / scRGB swapchain when supported by display (requires gfx restart or toggle)")
MACRO_CONFIG_INT(JcVulkanHdrNits, jc_vulkan_hdr_nits, 250, 80, 1000, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Vulkan HDR paper-white brightness target in nits")
MACRO_CONFIG_INT(JcBloom, jc_bloom, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Enable real-time optical bloom glow on lasers, projectiles, pickups, teleporters, and effects")
MACRO_CONFIG_INT(JcBloomStrength, jc_bloom_strength, 70, 10, 150, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Optical bloom glow intensity percent")
MACRO_CONFIG_INT(JcBloomRadius, jc_bloom_radius, 100, 50, 150, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Optical bloom halo radius percent")
MACRO_CONFIG_INT(JcVulkanVibrance, jc_vulkan_vibrance, 0, 0, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Built-in color vibrance boost (0 = off, 100 = max)")
MACRO_CONFIG_INT(JcVulkanSharpness, jc_vulkan_sharpness, 0, 0, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Built-in Vulkan texture sharpness boost via negative LOD bias (0 = off, 100 = max)")

// Latency & Visual Responsiveness
MACRO_CONFIG_INT(JcLateInputPoll, jc_late_input_poll, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Poll fresh mouse/keyboard events right before visual frame rendering")
MACRO_CONFIG_INT(JcPresendInputPoll, jc_presend_input_poll, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Poll fresh mouse/keyboard events right before sending each 50 Hz input tick")
MACRO_CONFIG_INT(JcFastVisualHook, jc_fast_visual_hook, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Synchronize visual hook tip, weapon attack, and projectiles/lasers with input prediction offset")
MACRO_CONFIG_INT(JcVisualExtrapMs, jc_visual_extrap_ms, 6, 0, 15, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Collision-safe micro visual extrapolation for local tee in milliseconds (0 = off)")
MACRO_CONFIG_INT(JcWorldClockBoostMs, jc_world_clock_boost_ms, 0, 0, 18, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Low-latency world snapshot clock boost in ms (0 = smooth vanilla 20ms buffer, auto-disabled in spec)")
MACRO_CONFIG_INT(JcInstantEvents, jc_instant_events, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Trigger predicted jump, hook, hammer, weapon, and freeze/unfreeze sounds and effects immediately without waiting for tick boundary")

// Just Input Mode (bc_inputs 7)
MACRO_CONFIG_INT(JcJustInputAuto, jc_just_input_auto, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Automatically adapt Just input prediction offset and anti-teleport smoothing to live ping and jitter")
MACRO_CONFIG_INT(JcJustInputAmount, jc_just_input_amount, 100, 0, 150, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Just input prediction offset in 0.01 ticks")
MACRO_CONFIG_INT(JcJustInputErrorDecay, jc_just_input_error_decay, 45, 0, 150, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Just input anti-teleport error decay time in ms (0 = off)")
MACRO_CONFIG_INT(JcJustInputOthers, jc_just_input_others, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Apply Just input to other tees")

// QoL, Telemetry & Safety
MACRO_CONFIG_INT(JcLagDetector, jc_lag_detector, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Show automatic corner lag badge (SERVER LAG / PACKET LOSS / PING JITTER / FRAME SPIKE)")
MACRO_CONFIG_INT(JcFreezeHeatmap, jc_freeze_heatmap, 0, 0, 2, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Freeze/fail heatmap overlay (0 = off, 1 = always, 2 = Fast Practice only)")
MACRO_CONFIG_INT(JcFreezeHeatmapAlpha, jc_freeze_heatmap_alpha, 55, 10, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Freeze heatmap opacity percent")
MACRO_CONFIG_INT(JcSessionHud, jc_session_hud, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Show compact live session summary HUD widget")
MACRO_CONFIG_INT(JcCrashRestore, jc_crash_restore, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Offer 1-click reconnect to last server ONLY after an unexpected crash/kill")
MACRO_CONFIG_INT(JcPaletteHotkey, jc_palette_hotkey, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Enable Ctrl+K in-game Command Palette")
MACRO_CONFIG_INT(JcPlayerNotesScoreboard, jc_player_notes_scoreboard, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Display personal player notes next to names in scoreboard")
MACRO_CONFIG_INT(JcSeeBestClientPlayers, jc_see_bestclient_players, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "See other BestClient players (read-only, never reports your presence to BestClient servers)")
MACRO_CONFIG_INT(JcKogAutoLogin, jc_kog_auto_login, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Automatically trigger your login bind when joining a KoG server")
MACRO_CONFIG_STR(JcKogLoginBind, jc_kog_login_bind, 32, "l", CFGFLAG_CLIENT | CFGFLAG_SAVE, "Key bind triggered for KoG auto-login (default: l)")
MACRO_CONFIG_INT(JcClipboardConnect, jc_clipboard_connect, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Detect copied server addresses in clipboard and offer quick 1-click connect")
MACRO_CONFIG_INT(JcMentionsInbox, jc_mentions_inbox, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Collect chat mentions and whispers into JustClient Inbox")
MACRO_CONFIG_INT(JcMentionsPin, jc_mentions_pin, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Pin incoming mentions and whispers visibly above chat so spam cannot bury them")
MACRO_CONFIG_INT(JcMentionsPinSec, jc_mentions_pin_sec, 15, 3, 60, CFGFLAG_CLIENT | CFGFLAG_SAVE, "How many seconds pinned mentions and whispers stay visible above chat")
MACRO_CONFIG_INT(JcMenuFriendLobby, jc_menu_friend_lobby, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Show interactive DDNet map with online friends in the main menu (double-click a friend to join)")
MACRO_CONFIG_STR(JcMenuPortal1, jc_menu_portal1, 128, "", CFGFLAG_CLIENT | CFGFLAG_SAVE, "Favorite server address assigned to Main Menu Portal 1")
MACRO_CONFIG_STR(JcMenuPortal2, jc_menu_portal2, 128, "", CFGFLAG_CLIENT | CFGFLAG_SAVE, "Favorite server address assigned to Main Menu Portal 2")
MACRO_CONFIG_STR(JcMenuPortal1Name, jc_menu_portal1_name, 32, "", CFGFLAG_CLIENT | CFGFLAG_SAVE, "Custom display name for Main Menu Portal 1 (empty = default)")
MACRO_CONFIG_STR(JcMenuPortal2Name, jc_menu_portal2_name, 32, "", CFGFLAG_CLIENT | CFGFLAG_SAVE, "Custom display name for Main Menu Portal 2 (empty = default)")

// Discord Rich Presence (Native IPC — no external SDK required)
MACRO_CONFIG_INT(JcDiscordRpc, jc_discord_rpc, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Enable native JustClient Discord Rich Presence (server, players, and elapsed time)")
MACRO_CONFIG_STR(JcDiscordAppId, jc_discord_app_id, 32, "", CFGFLAG_CLIENT | CFGFLAG_SAVE, "Custom Discord Application ID override (empty = build default)")
MACRO_CONFIG_STR(JcDiscordLargeImage, jc_discord_large_image, 256, "", CFGFLAG_CLIENT | CFGFLAG_SAVE, "Custom large logo asset key or HTTPS PNG URL override (empty = build default)")

// Visual FX & Trajectory
MACRO_CONFIG_INT(JcFreezeTrajectory, jc_freeze_trajectory, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Show last 1.5s movement path, jump markers, and hook beam briefly after freezing")
MACRO_CONFIG_INT(JcSpeedPullFx, jc_speed_pull_fx, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Cinematic translucent speed-pull elastic stretch distortion when accelerating fast")
MACRO_CONFIG_INT(JcSpeedPullStrength, jc_speed_pull_strength, 80, 20, 150, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Speed-pull distortion stretch strength percent")
MACRO_CONFIG_INT(JcSpeedPullOthers, jc_speed_pull_others, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Apply speed-pull distortion effect to other players too")
MACRO_CONFIG_INT(JcShockwaveFx, jc_shockwave_fx, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Soft shockwave rings and gravity embers on explosions, hammer hits, hard wall impacts, and unfreeze")
MACRO_CONFIG_INT(JcPortalVortexFx, jc_portal_vortex_fx, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Swirling portal rings and upward motes on teleporters and map finishes")
MACRO_CONFIG_INT(JcSurfaceFx, jc_surface_fx, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Soft landing dust puffs and high-speed wall-slide sparks")
MACRO_CONFIG_INT(JcMicroShake, jc_micro_shake, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Subtle dynamic micro camera shake on explosions, hammer hits, and hard wall impacts")
MACRO_CONFIG_INT(JcMicroShakeStrength, jc_micro_shake_strength, 40, 10, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Dynamic micro camera shake strength percent")
MACRO_CONFIG_INT(JcRopeHook, jc_rope_hook, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Real Verlet rope physics on grappling hook chain (whip, slack sag, latch tension, wall drape — visual only)")
MACRO_CONFIG_INT(JcRopeHookStrength, jc_rope_hook_strength, 100, 25, 200, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Verlet rope hook physics liveliness, sag, and whip intensity percent")
MACRO_CONFIG_INT(JcRopeHookRecoil, jc_rope_hook_recoil, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Elastic snap-back recoil animation when releasing the hook")
MACRO_CONFIG_INT(JcRopeHookOthers, jc_rope_hook_others, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Apply Verlet rope hook physics to other players too")

// Instant Replay / Medal Alternative
MACRO_CONFIG_INT(JcClipDuration, jc_clip_duration, 30, 5, 120, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Instant clip replay duration in seconds")
MACRO_CONFIG_INT(JcClipThumbnails, jc_clip_thumbnails, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Capture PNG thumbnail alongside each saved clip for hover preview")
MACRO_CONFIG_INT(JcClipAutoGif, jc_clip_auto_gif, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Auto-export short GIF/MP4 to videos/justclient_clips when saving a clip")
MACRO_CONFIG_INT(JcClipGifSeconds, jc_clip_gif_seconds, 5, 3, 15, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Short GIF clip duration in seconds")
MACRO_CONFIG_INT(JcClipQuality, jc_clip_quality, 1, 0, 2, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Export quality for clip Video/GIF conversion (0 = Low, 1 = Medium, 2 = High)")

// Per-Event Audio Mixer
MACRO_CONFIG_INT(JcSndMixer, jc_snd_mixer, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Enable per-event audio volume mixer")
MACRO_CONFIG_INT(JcSndVolOwnHook, jc_snd_vol_own_hook, 100, 0, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Own hook sound volume percent")
MACRO_CONFIG_INT(JcSndVolOwnHammer, jc_snd_vol_own_hammer, 100, 0, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Own hammer/weapon sound volume percent")
MACRO_CONFIG_INT(JcSndVolFreeze, jc_snd_vol_freeze, 100, 0, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Freeze/unfreeze sound volume percent")
MACRO_CONFIG_INT(JcSndVolOthers, jc_snd_vol_others, 100, 0, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Other players' world sound volume percent")
MACRO_CONFIG_INT(JcSndVolChat, jc_snd_vol_chat, 100, 0, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Chat and highlight sound volume percent")

// Picture-in-Picture (PiP) Second Camera
MACRO_CONFIG_INT(JcPipCam, jc_pip_cam, 0, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Enable live Picture-in-Picture second camera for dummy or teammate")
MACRO_CONFIG_INT(JcPipMode, jc_pip_mode, 0, 0, 3, CFGFLAG_CLIENT | CFGFLAG_SAVE, "PiP target mode (0 = auto dummy/team, 1 = dummy only, 2 = nearest team/friend, 3 = player name)")
MACRO_CONFIG_STR(JcPipTarget, jc_pip_target, 32, "", CFGFLAG_CLIENT | CFGFLAG_SAVE, "Player name tracked by PiP camera when jc_pip_mode is 3")
MACRO_CONFIG_INT(JcPipCorner, jc_pip_corner, 0, 0, 3, CFGFLAG_CLIENT | CFGFLAG_SAVE, "PiP corner position (0 = top-right, 1 = bottom-right, 2 = bottom-left, 3 = top-left)")
MACRO_CONFIG_INT(JcPipSize, jc_pip_size, 24, 15, 45, CFGFLAG_CLIENT | CFGFLAG_SAVE, "PiP window width in percent of screen width")
MACRO_CONFIG_INT(JcPipZoom, jc_pip_zoom, 90, 50, 250, CFGFLAG_CLIENT | CFGFLAG_SAVE, "PiP camera zoom percent (higher = wider field of view)")
MACRO_CONFIG_INT(JcPipFreezeAlert, jc_pip_freeze_alert, 1, 0, 1, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Pulse a frost-red alert border on the PiP window when the tracked player freezes")

// Teleporter Live Exit Peek & Switch-to-Door X-Ray
MACRO_CONFIG_INT(JcTpPeek, jc_tp_peek, 1, 0, 2, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Live PiP preview of teleporter exit when near or aiming at a teleporter (0 = off, 1 = near or aim, 2 = aim only)")
MACRO_CONFIG_INT(JcTpPeekSize, jc_tp_peek_size, 21, 14, 36, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Teleporter Exit Peek PiP width in percent of screen width")
MACRO_CONFIG_INT(JcSwitchXray, jc_switch_xray, 1, 0, 2, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Draw glowing X-Ray connections between switches and their doors/targets (0 = off, 1 = near/aim, 2 = always in view)")

// Instant In-Game Slow-Mo Fail Replay PiP
MACRO_CONFIG_INT(JcFailReplay, jc_fail_replay, 1, 0, 2, CFGFLAG_CLIENT | CFGFLAG_SAVE, "In-game slow-motion fail replay PiP without leaving server (0 = off, 1 = manual jc_fail_replay, 2 = auto on freeze)")
MACRO_CONFIG_INT(JcFailReplaySpeed, jc_fail_replay_speed, 35, 15, 100, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Fail Replay PiP playback speed percent (35 = 0.35x slow-mo)")
MACRO_CONFIG_INT(JcFailReplaySec, jc_fail_replay_sec, 4, 2, 6, CFGFLAG_CLIENT | CFGFLAG_SAVE, "How many seconds to replay in Fail Replay PiP")
MACRO_CONFIG_INT(JcFailReplaySize, jc_fail_replay_size, 26, 18, 42, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Fail Replay PiP width in percent of screen width")

// UI Preferences
MACRO_CONFIG_INT(JcSettingsTabs, jc_settings_tabs, 0, 0, 63, CFGFLAG_CLIENT | CFGFLAG_SAVE, "Bitmask of hidden JustClient settings tabs")
