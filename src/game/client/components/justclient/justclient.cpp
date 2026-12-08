#include "justclient.h"

#include <base/io.h>
#include <base/log.h>
#include <base/math.h>
#include <base/os.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/demo.h>
#include <engine/font_icons.h>
#include <engine/friends.h>
#include <engine/graphics.h>
#include <engine/map.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/client_data.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/bestclient/inputs.h>
#include <game/client/components/bestclient/settings_search.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/components/camera.h>
#include <game/client/components/chat.h>
#include <game/client/components/menus.h>
#include <game/client/components/sounds.h>
#include <game/client/gameclient.h>
#include <game/client/laser_data.h>
#include <game/client/pickup_data.h>
#include <game/client/prediction/entities/character.h>
#include <game/client/projectile_data.h>
#include <game/client/render.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/collision.h>
#include <game/localization.h>
#include <game/mapitems.h>

#include <algorithm>
#include <cmath>
#include <cstring>

void CJustClient::OnInit()
{
	InitFxTextures();
	LoadPlayerNotes();
	LoadServerHistory();
	LoadServerTags();
	CheckCrashLockOnStartup();
	m_LastSessionUpdate = time_get();
}

void CJustClient::OnConsoleInit()
{
	Console()->Register("jc_clip_save", "", CFGFLAG_CLIENT, ConSaveClip, this, "Save last jc_clip_duration seconds as a JustClient instant clip");
	Console()->Register("jc_clip_gif", "", CFGFLAG_CLIENT, ConSaveClipGif, this, "Save instant clip and export short GIF/clip to videos/justclient_clips");
	Console()->Register("jc_clips_open", "", CFGFLAG_CLIENT, ConOpenClips, this, "Open the JustClient clips folder");
	Console()->Register("jc_autojoin", "s[address] ?r[name]", CFGFLAG_CLIENT, ConAutoJoin, this, "Auto-join a full server as soon as a slot opens");
	Console()->Register("jc_autojoin_cancel", "", CFGFLAG_CLIENT, ConAutoJoinCancel, this, "Cancel active Auto-Join queue");
	Console()->Register("jc_heatmap_clear", "", CFGFLAG_CLIENT, ConHeatmapClear, this, "Clear freeze heatmap points for current map");
	Console()->Register("jc_note", "s[player] ?r[note]", CFGFLAG_CLIENT, ConNote, this, "Set or clear a personal note for a player (omit note to clear)");
	Console()->Register("jc_palette", "", CFGFLAG_CLIENT, ConPalette, this, "Toggle the JustClient Command Palette (Ctrl+K)");
	Console()->Register("jc_pip_toggle", "", CFGFLAG_CLIENT, [](IConsole::IResult *, void *pUserData) {
		static_cast<CJustClient *>(pUserData)->TogglePipCam();
	}, this, "Toggle Picture-in-Picture second camera");
	Console()->Register("jc_pip_cycle", "", CFGFLAG_CLIENT, [](IConsole::IResult *, void *pUserData) {
		static_cast<CJustClient *>(pUserData)->CyclePipTarget();
	}, this, "Cycle Picture-in-Picture camera target");
	Console()->Register("jc_pip_target", "?r[name]", CFGFLAG_CLIENT, [](IConsole::IResult *pResult, void *pUserData) {
		static_cast<CJustClient *>(pUserData)->SetPipTargetName(pResult->NumArguments() > 0 ? pResult->GetString(0) : "");
	}, this, "Lock PiP camera onto a specific player by name (empty = auto)");
	Console()->Register("jc_fail_replay", "", CFGFLAG_CLIENT, [](IConsole::IResult *, void *pUserData) {
		static_cast<CJustClient *>(pUserData)->TriggerFailReplay(false);
	}, this, "Play last few seconds in slow-motion inside the in-game Fail Replay PiP");
	Console()->Register("jc_fail_replay_stop", "", CFGFLAG_CLIENT, [](IConsole::IResult *, void *pUserData) {
		static_cast<CJustClient *>(pUserData)->StopFailReplay();
	}, this, "Dismiss active in-game Fail Replay PiP");
	Console()->Register("+jc_switch_xray", "", CFGFLAG_CLIENT, [](IConsole::IResult *pResult, void *pUserData) {
		static_cast<CJustClient *>(pUserData)->SetSwitchXrayHold(pResult->GetInteger(0) != 0);
	}, this, "Hold to reveal all switch-to-door X-Ray connections on screen");
	Console()->Register("jc_pip_editor", "", CFGFLAG_CLIENT, [](IConsole::IResult *, void *pUserData) {
		auto *pSelf = static_cast<CJustClient *>(pUserData);
		if(pSelf->Client()->State() == IClient::STATE_ONLINE || pSelf->Client()->State() == IClient::STATE_DEMOPLAYBACK)
		{
			pSelf->GameClient()->m_Menus.SetActive(false);
			pSelf->GameClient()->m_HudEditor.Activate();
		}
		else
		{
			pSelf->ShowToast("HUD Editor", "Join a server or demo first to drag PiP positions", nullptr, false, 3.0f);
		}
	}, this, "Open HUD Editor to drag and resize all PiP windows");
	Console()->Register("jc_tab", "i[tab]", CFGFLAG_CLIENT, [](IConsole::IResult *pResult, void *pUserData) {
		auto *pSelf = static_cast<CJustClient *>(pUserData);
		BestClientSettingsSearch::CloseSearchTab();
		g_Config.m_UiSettingsPage = CMenus::SETTINGS_JUSTCLIENT;
		pSelf->GameClient()->m_Menus.SetJustClientSettingsTab(pResult->GetInteger(0));
		pSelf->GameClient()->m_Menus.SetShowStart(false);
		pSelf->GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_SETTINGS);
		pSelf->GameClient()->m_Menus.SetActive(true);
	}, this, "Open JustClient settings sub-tab (0..3)");
	Console()->Register("jc_settings_search", "?r[query]", CFGFLAG_CLIENT, [](IConsole::IResult *pResult, void *pUserData) {
		auto *pSelf = static_cast<CJustClient *>(pUserData);
		const char *pQuery = pResult->NumArguments() > 0 ? pResult->GetString(0) : "";
		BestClientSettingsSearch::OpenSearchTab(pQuery);
		pSelf->GameClient()->m_Menus.SetShowStart(false);
		pSelf->GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_SETTINGS);
		pSelf->GameClient()->m_Menus.SetActive(true);
	}, this, "Open Settings Search tab with optional query");
}

void CJustClient::OnReset()
{
	m_LastSnapTime = 0;
	m_LastSnapGameTick = -1;
	m_AvgPing = 0.0f;
	m_PingJitter = 0.0f;
	m_SnapJitterMs = 0.0f;
	m_LastInstantUnfreezeTick = -1;
	BcInputs::ResetJustAdaptive();
	m_LagBadgeExpire = 0;
	m_WasFrozenNormal = false;
	m_WasFrozenPractice = false;
	m_PrevRaceFinished = false;
	m_vTrajRing.clear();
	m_vFrozenTraj.clear();
	m_FrozenTrajTimer = 0.0f;
	m_TrajLastTick = -1;
	m_PrevJumpedBits = 0;
	for(auto &Sp : m_aSpeedPull)
		Sp = SSpeedPullState{};
	m_vShockwaves.clear();
	m_vSparks.clear();
	m_FxHasPrevLocal = false;
	m_ShakeTrauma = 0.0f;
	m_ShakePhase = 0.0f;
	ResetPipState();
	ResetFailReplayBuffer();
	ResetRopeHooks();
}

void CJustClient::OnMapLoad()
{
	RebuildSwitchXrayCache();
	RebuildEmissiveMapTiles();
	ResetFailReplayBuffer();
	ResetRopeHooks();
	m_LastTeleCheckpoint = 0;
	const char *pMap = GameClient()->Map()->BaseName();
	if(pMap && pMap[0] != '\0')
	{
		if(m_HeatmapMapName != pMap)
		{
			m_HeatmapMapName = pMap;
			m_vHeatPoints.clear();
		}

		if(std::find(m_vVisitedMaps.begin(), m_vVisitedMaps.end(), std::string(pMap)) == m_vVisitedMaps.end())
		{
			m_vVisitedMaps.emplace_back(pMap);
			m_Session.m_MapsPlayed = (int)m_vVisitedMaps.size();
		}

		if(Client()->State() == IClient::STATE_ONLINE)
		{
			const CServerInfo &Info = Client()->ServerInfo();
			WriteSessionLock(Client()->ConnectAddressString(), Info.m_aName, pMap);
			RecordServerHistory(Client()->ConnectAddressString(), Info.m_aName, pMap);
		}
	}
}

void CJustClient::OnStateChange(int NewState, int OldState)
{
	OnDiscordRpcStateChange(NewState, OldState);
	if(NewState == IClient::STATE_ONLINE)
	{
		m_CrashRestoreAvailable = false;
		m_KogAutoLoginDone = false;
		m_KogOnlineSince = time_get();
		const CServerInfo &Info = Client()->ServerInfo();
		WriteSessionLock(Client()->ConnectAddressString(), Info.m_aName, GameClient()->Map()->BaseName());
		RecordServerHistory(Client()->ConnectAddressString(), Info.m_aName, GameClient()->Map()->BaseName());
	}
	else
	{
		if(OldState == IClient::STATE_ONLINE)
			FlushActiveHistoryDuration();
		m_KogAutoLoginDone = false;
		m_KogOnlineSince = 0;
		if(NewState == IClient::STATE_OFFLINE && OldState == IClient::STATE_ONLINE)
		{
			ClearSessionLock();
		}
		BcInputs::ResetJustAdaptive();
		m_LastInstantUnfreezeTick = -1;
	}
}

void CJustClient::OnShutdown()
{
	// Clean exit: remove crash lock so next launch does NOT trigger crash restore banner.
	ClearSessionLock();
	FlushActiveHistoryDuration();
	SavePlayerNotes();
	SaveServerHistory();
	SaveServerTags();
	ShutdownDiscordRpc();
	if(m_GlowTex.IsValid())
		Graphics()->UnloadTexture(&m_GlowTex);
	if(m_RingTex.IsValid())
		Graphics()->UnloadTexture(&m_RingTex);
	if(m_MenuDotTex.IsValid())
		Graphics()->UnloadTexture(&m_MenuDotTex);
	if(m_MenuRefreshTex.IsValid())
		Graphics()->UnloadTexture(&m_MenuRefreshTex);
	for(int b = 0; b < NUM_LOBBY_BIOMES; ++b)
	{
		if(m_aMenuBiomeMainTex[b].IsValid())
			Graphics()->UnloadTexture(&m_aMenuBiomeMainTex[b]);
		if(m_aMenuBiomeDoodadsTex[b].IsValid())
			Graphics()->UnloadTexture(&m_aMenuBiomeDoodadsTex[b]);
	}
	for(auto &Clip : m_vClips)
	{
		if(Clip.m_ThumbTex.IsValid())
		{
			Graphics()->UnloadTexture(&Clip.m_ThumbTex);
		}
	}
	m_vClips.clear();
}

void CJustClient::OnNewSnapshot()
{
	UpdateLagMetrics();
}

void CJustClient::OnUpdate()
{
	UpdateFreezeAndSession();
	UpdateWorldFx();
	UpdateTeleSwitchState();
	UpdateFailReplayRecorder();
	UpdateAutoJoin();
	UpdateKogAutoLogin();
	UpdateClipboardConnect();
	UpdateDiscordRpc();
	UpdateClipExport();

	if(m_PendingClipRefreshTime > 0 && time_get() >= m_PendingClipRefreshTime)
	{
		m_PendingClipRefreshTime = 0;
		RefreshClipList();
	}

	if(m_GifExportReady.exchange(false))
	{
		GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_PICKUP_ARMOR, 1.0f);
		ShowToast("GIF Exported!", m_GifExportPendingPath.c_str(), m_GifExportPendingFolder.c_str(), true, 9.0f);
	}
}


void CJustClient::RenderWorldEffects()
{
	const bool AnyWorldFx =
		g_Config.m_JcBloom ||
		g_Config.m_JcFreezeHeatmap ||
		g_Config.m_JcFreezeTrajectory ||
		g_Config.m_JcSwitchXray ||
		g_Config.m_JcTpPeek ||
		(g_Config.m_JcRopeHook && g_Config.m_JcRopeHookRecoil) ||
		!m_vShockwaves.empty() ||
		!m_vSparks.empty() ||
		m_FrozenTrajTimer > 0.0f;
	if(!AnyWorldFx)
	{
		m_vBloomPoints.clear();
		m_vBloomBeams.clear();
		return;
	}
	if(!m_GlowTex.IsValid() || !m_RingTex.IsValid())
		InitFxTextures();
	const CScreenRect PrevScreen = Graphics()->GetScreen();
	RenderFreezeHeatmap();
	RenderFreezeTrajectory();
	RenderSwitchXrayWorld();
	RenderRopeHookRecoils();
	RenderWorldFx();
	RenderBloomPass();
	Graphics()->MapScreen(PrevScreen);
}

void CJustClient::RenderHudOverlays()
{
	// Called right BEFORE CMenus::OnRender() so HUD widgets stay BEHIND menus/settings!
	Ui()->MapScreen();
	for(float &Y : m_aPipCornerUsedY)
		Y = 0.0f;
	RenderLagDetector();
	RenderSessionHud();
	RenderPipCamera();
	RenderTpPeekPip();
	RenderFailReplayPip();
}

void CJustClient::RenderMenuOverlays()
{
	// Called INSIDE CMenus::OnRender() BEFORE Ui()->FinishCheck() so every button clicks 100% reliably!
	Ui()->MapScreen();
	RenderAutoJoinBanner();
	RenderCrashRestoreBanner();
	RenderClipboardBanner();
	RenderToast();
	RenderCommandPalette();

	if(m_PaletteOpen || m_AutoJoinActive || m_Toast.m_Active || m_CrashRestoreAvailable || !m_ClipboardAddr.empty())
	{
		RenderTools()->RenderCursor(vec2(Ui()->MouseX(), Ui()->MouseY()), 24.0f);
	}
}

void CJustClient::OnRender()
{
	Ui()->MapScreen();
	RenderHdrPass();

	// When menus are open, interactive overlays are already rendered inside CMenus::OnRender() (before Ui()->FinishCheck()).
	if(GameClient()->m_Menus.IsActive())
		return;

	RenderAutoJoinBanner();
	RenderToast();
	RenderCommandPalette();
}

bool CJustClient::OnCursorMove(float x, float y, IInput::ECursorType CursorType)
{
	if(!m_PaletteOpen)
		return false;

	Ui()->ConvertMouseMove(&x, &y, CursorType);
	Ui()->OnCursorMove(x, y);
	return true;
}

bool CJustClient::OnInput(const IInput::CEvent &Event)
{
	if(g_Config.m_JcPaletteHotkey &&
		(Event.m_Flags & IInput::FLAG_PRESS) &&
		Event.m_Key == KEY_K &&
		Input()->ModifierIsPressed() &&
		!GameClient()->m_Chat.IsActive())
	{
		TogglePalette();
		return true;
	}

	if(!m_PaletteOpen)
		return false;

	if(Event.m_Flags & IInput::FLAG_PRESS)
	{
		if(Event.m_Key == KEY_ESCAPE)
		{
			TogglePalette();
			return true;
		}
		if(Event.m_Key == KEY_UP)
		{
			m_PaletteScrollDelta -= 1;
			return true;
		}
		if(Event.m_Key == KEY_DOWN)
		{
			m_PaletteScrollDelta += 1;
			return true;
		}
		if(Event.m_Key == KEY_MOUSE_WHEEL_UP)
		{
			m_PaletteScrollDelta -= 3;
			return true;
		}
		if(Event.m_Key == KEY_MOUSE_WHEEL_DOWN)
		{
			m_PaletteScrollDelta += 3;
			return true;
		}
		if(Event.m_Key == KEY_PAGEUP)
		{
			m_PaletteScrollDelta -= 6;
			return true;
		}
		if(Event.m_Key == KEY_PAGEDOWN)
		{
			m_PaletteScrollDelta += 6;
			return true;
		}
	}

	m_PaletteInput.ProcessInput(Event);
	return true;
}

void CJustClient::ConSaveClip(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	static_cast<CJustClient *>(pUserData)->SaveClip(false);
}

void CJustClient::ConSaveClipGif(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	static_cast<CJustClient *>(pUserData)->SaveClip(true);
}

void CJustClient::ConOpenClips(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	static_cast<CJustClient *>(pUserData)->OpenClipsFolder();
}

void CJustClient::ConAutoJoin(IConsole::IResult *pResult, void *pUserData)
{
	auto *pSelf = static_cast<CJustClient *>(pUserData);
	const char *pAddr = pResult->GetString(0);
	const char *pName = pResult->NumArguments() > 1 ? pResult->GetString(1) : pAddr;
	pSelf->StartAutoJoin(pAddr, pName);
}

void CJustClient::ConAutoJoinCancel(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	static_cast<CJustClient *>(pUserData)->CancelAutoJoin();
}

void CJustClient::ConHeatmapClear(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	static_cast<CJustClient *>(pUserData)->ClearHeatmap();
}

void CJustClient::ConNote(IConsole::IResult *pResult, void *pUserData)
{
	auto *pSelf = static_cast<CJustClient *>(pUserData);
	const char *pName = pResult->GetString(0);
	if(pResult->NumArguments() > 1)
		pSelf->SetPlayerNote(pName, pResult->GetString(1));
	else
		pSelf->RemovePlayerNote(pName);
}

void CJustClient::ConPalette(IConsole::IResult *pResult, void *pUserData)
{
	(void)pResult;
	static_cast<CJustClient *>(pUserData)->TogglePalette();
}

