#include "justclient.h"

#include <base/io.h>
#include <base/log.h>
#include <base/math.h>
#include <base/os.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/demo.h>
#include <engine/graphics.h>
#include <engine/map.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/bestclient/settings_search.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/components/camera.h>
#include <game/client/components/chat.h>
#include <game/client/components/menus.h>
#include <game/client/components/sounds.h>
#include <game/client/gameclient.h>
#include <game/client/prediction/entities/character.h>
#include <game/client/render.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/localization.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	constexpr const char *SESSION_LOCK_FILE = "justclient_session.lock";
	constexpr const char *PLAYER_NOTES_FILE = "justclient_notes.txt";
	constexpr const char *HISTORY_FILE = "justclient_history.txt";
	constexpr const char *SERVER_TAGS_FILE = "justclient_server_tags.txt";
	constexpr const char *CLIPS_SUBDIR = "demos/justclient_clips";
	constexpr const char *VIDEOS_SUBDIR = "videos/justclient_clips";

	bool ContainsCaseInsensitive(const char *pHaystack, const char *pNeedle)
	{
		if(!pNeedle || pNeedle[0] == '\0')
			return true;
		if(!pHaystack)
			return false;
		return str_find_nocase(pHaystack, pNeedle) != nullptr;
	}

	struct SPaletteItem
	{
		std::string m_Title;
		std::string m_Category;
		std::string m_Status;
		int m_ActionId = 0;
		int *m_pToggleVar = nullptr;
	};
}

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
}

void CJustClient::OnMapLoad()
{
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
	if(m_GlowTex.IsValid())
		Graphics()->UnloadTexture(&m_GlowTex);
	if(m_RingTex.IsValid())
		Graphics()->UnloadTexture(&m_RingTex);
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
	UpdateAutoJoin();
	UpdateKogAutoLogin();
	UpdateClipboardConnect();

	if(m_PendingClipRefreshTime > 0 && time_get() >= m_PendingClipRefreshTime)
	{
		m_PendingClipRefreshTime = 0;
		RefreshClipList();
	}

	if(m_GifExportReady.exchange(false))
	{
		ShowToast("Clip exported!", m_GifExportPendingPath.c_str(), m_GifExportPendingFolder.c_str(), true, 9.0f);
	}
}

void CJustClient::UpdateLagMetrics()
{
	if(!g_Config.m_JcLagDetector || Client()->State() != IClient::STATE_ONLINE)
		return;

	const int64_t Now = time_get();
	const int64_t Freq = time_freq();
	const int GameTick = Client()->GameTick(g_Config.m_ClDummy);

	float CurrentPing = 0.0f;
	const auto &Snap = GameClient()->m_Snap;
	if(Snap.m_LocalClientId >= 0 && Snap.m_apPlayerInfos[Snap.m_LocalClientId])
		CurrentPing = (float)Snap.m_apPlayerInfos[Snap.m_LocalClientId]->m_Latency;

	if(CurrentPing > 0.0f)
	{
		if(m_AvgPing <= 0.1f)
			m_AvgPing = CurrentPing;
		const float Diff = std::abs(CurrentPing - m_AvgPing);
		m_PingJitter = m_PingJitter * 0.85f + Diff * 0.15f;
		m_AvgPing = m_AvgPing * 0.92f + CurrentPing * 0.08f;

		if(m_Session.m_AvgPingMs <= 0.1f)
			m_Session.m_AvgPingMs = CurrentPing;
		else
			m_Session.m_AvgPingMs = m_Session.m_AvgPingMs * 0.98f + CurrentPing * 0.02f;
	}

	if(m_LastSnapTime > 0 && GameTick > m_LastSnapGameTick)
	{
		const float SnapGapMs = (Now - m_LastSnapTime) * 1000.0f / (float)Freq;
		const int TickStep = GameTick - m_LastSnapGameTick;

		if(TickStep >= 4 || SnapGapMs > 110.0f)
		{
			char aBuf[64];
			if(m_PingJitter < 15.0f && SnapGapMs > 90.0f && TickStep <= 2)
			{
				str_format(aBuf, sizeof(aBuf), "SERVER LAG  %.0fms", SnapGapMs);
				m_LagBadgeColor = ColorRGBA(0.95f, 0.45f, 0.18f, 0.92f);
			}
			else
			{
				str_format(aBuf, sizeof(aBuf), "PACKET LOSS  %.0fms", SnapGapMs);
				m_LagBadgeColor = ColorRGBA(0.92f, 0.22f, 0.26f, 0.92f);
			}
			m_LagBadgeText = aBuf;
			m_LagBadgeExpire = Now + Freq * 2;
		}
		else if(m_PingJitter >= 18.0f)
		{
			char aBuf[64];
			str_format(aBuf, sizeof(aBuf), "PING JITTER  +%.0fms", m_PingJitter);
			m_LagBadgeColor = ColorRGBA(0.95f, 0.72f, 0.18f, 0.92f);
			m_LagBadgeText = aBuf;
			m_LagBadgeExpire = Now + Freq * 2;
		}
	}

	m_LastSnapTime = Now;
	m_LastSnapGameTick = GameTick;
}

void CJustClient::UpdateFreezeAndSession()
{
	const int64_t Now = time_get();
	const double Dt = (m_LastSessionUpdate > 0) ? std::clamp((Now - m_LastSessionUpdate) / (double)time_freq(), 0.0, 0.25) : 0.0;
	m_LastSessionUpdate = Now;

	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	m_Session.m_PlayTimeSec += Dt;

	// Frame spike check for lag detector
	if(g_Config.m_JcLagDetector && Client()->RenderFrameTime() > 0.045f && Now > m_LagBadgeExpire)
	{
		char aBuf[64];
		str_format(aBuf, sizeof(aBuf), "FRAME SPIKE  %.0fms", Client()->RenderFrameTime() * 1000.0f);
		m_LagBadgeText = aBuf;
		m_LagBadgeColor = ColorRGBA(0.68f, 0.36f, 0.95f, 0.92f);
		m_LagBadgeExpire = Now + time_freq() * 2;
	}

	// Track freezes in BestClient Fast Practice mode
	const bool PracticeActive = GameClient()->m_FastPractice.Active();
	if(PracticeActive)
	{
		const int PracticeId = GameClient()->m_FastPractice.ControlledPracticeId();
		if(PracticeId >= 0)
		{
			const bool IsFrozen = GameClient()->m_FastPractice.ShouldShowPracticeFrozenSkin(PracticeId);
			if(IsFrozen && !m_WasFrozenPractice)
			{
				m_Session.m_Freezes++;
				if(g_Config.m_JcFreezeTrajectory && m_vTrajRing.size() >= 2)
				{
					m_vFrozenTraj = m_vTrajRing;
					m_FrozenTrajTimer = 3.2f;
				}
				if(const CCharacter *pChar = GameClient()->m_FastPractice.PracticeWorld().GetCharacterById(PracticeId))
				{
					const vec2 Pos = pChar->Core()->m_Pos;
					bool Merged = false;
					for(auto &Pt : m_vHeatPoints)
					{
						if(distance(Pt.m_Pos, Pos) < 42.0f)
						{
							Pt.m_Pos = mix(Pt.m_Pos, Pos, 1.0f / (Pt.m_Count + 1));
							Pt.m_Count++;
							Merged = true;
							break;
						}
					}
					if(!Merged && m_vHeatPoints.size() < 512)
						m_vHeatPoints.push_back({Pos, 1});
				}
			}
			else if(!IsFrozen && m_WasFrozenPractice)
			{
				m_Session.m_Unfreezes++;
				if(g_Config.m_JcShockwaveFx)
				{
					if(const CCharacter *pChar = GameClient()->m_FastPractice.PracticeWorld().GetCharacterById(PracticeId))
					{
						const vec2 Pos = pChar->Core()->m_Pos;
						SpawnShockwave(Pos, 10.0f, 56.0f, 0.34f, ColorRGBA(0.45f, 0.88f, 1.0f, 0.78f));
						SpawnSparks(Pos, 10, 70.0f, 220.0f, 7.0f, 0.42f, ColorRGBA(0.60f, 0.94f, 1.0f, 0.90f), 320.0f, true);
					}
				}
			}
			m_WasFrozenPractice = IsFrozen;
		}
		m_WasFrozenNormal = false;
		return;
	}

	m_WasFrozenPractice = false;
	const auto &Snap = GameClient()->m_Snap;
	if(Snap.m_LocalClientId >= 0 && !Snap.m_SpecInfo.m_Active)
	{
		const auto &ClientData = GameClient()->m_aClients[Snap.m_LocalClientId];
		const bool IsFrozen = ClientData.m_Predicted.m_FreezeEnd > 0 || ClientData.m_Predicted.m_LiveFrozen;
		if(IsFrozen && !m_WasFrozenNormal)
		{
			m_Session.m_Freezes++;
			if(g_Config.m_JcFreezeTrajectory && m_vTrajRing.size() >= 2)
			{
				m_vFrozenTraj = m_vTrajRing;
				m_FrozenTrajTimer = 3.2f;
			}
			const vec2 Pos = ClientData.m_Predicted.m_Pos;
			bool Merged = false;
			for(auto &Pt : m_vHeatPoints)
			{
				if(distance(Pt.m_Pos, Pos) < 42.0f)
				{
					Pt.m_Pos = mix(Pt.m_Pos, Pos, 1.0f / (Pt.m_Count + 1));
					Pt.m_Count++;
					Merged = true;
					break;
				}
			}
			if(!Merged && m_vHeatPoints.size() < 512)
				m_vHeatPoints.push_back({Pos, 1});
		}
		else if(!IsFrozen && m_WasFrozenNormal)
		{
			m_Session.m_Unfreezes++;
			if(g_Config.m_JcShockwaveFx)
			{
				const vec2 Pos = ClientData.m_Predicted.m_Pos;
				SpawnShockwave(Pos, 10.0f, 56.0f, 0.34f, ColorRGBA(0.45f, 0.88f, 1.0f, 0.78f));
				SpawnSparks(Pos, 10, 70.0f, 220.0f, 7.0f, 0.42f, ColorRGBA(0.60f, 0.94f, 1.0f, 0.90f), 320.0f, true);
			}
		}
		m_WasFrozenNormal = IsFrozen;

		// Max speed tracking (tiles/s: vel is px/tick, 50 ticks/s, 32 px/tile)
		const float SpeedTiles = length(ClientData.m_Predicted.m_Vel) * (50.0f / 32.0f);
		if(SpeedTiles > m_Session.m_MaxSpeedTilesPerSec && SpeedTiles < 250.0f)
			m_Session.m_MaxSpeedTilesPerSec = SpeedTiles;

		// Race finish tracking
		const bool RaceFinished = ClientData.m_FinishTimeSeconds > 0 || ClientData.m_FinishTimeMillis > 0;
		if(RaceFinished && !m_PrevRaceFinished)
		{
			m_Session.m_Finishes++;
			if(g_Config.m_JcPortalVortexFx)
				SpawnPortalVortex(ClientData.m_Predicted.m_Pos, ColorRGBA(0.45f, 1.0f, 0.65f, 0.90f));
		}
		m_PrevRaceFinished = RaceFinished;
	}
}

void CJustClient::UpdateAutoJoin()
{
	if(!m_AutoJoinActive)
		return;

	const int64_t Now = time_get();
	if(Now < m_AutoJoinNextPoll)
		return;
	m_AutoJoinNextPoll = Now + time_freq() * 2;

	const int NumServers = ServerBrowser()->NumServers();
	for(int i = 0; i < NumServers; i++)
	{
		const CServerInfo *pInfo = ServerBrowser()->Get(i);
		if(!pInfo)
			continue;
		const bool AddrMatch =
			str_comp(pInfo->m_aAddress, m_AutoJoinAddr.c_str()) == 0 ||
			str_find(pInfo->m_aAddress, m_AutoJoinAddr.c_str()) != nullptr ||
			str_find(m_AutoJoinAddr.c_str(), pInfo->m_aAddress) != nullptr;
		if(AddrMatch)
		{
			m_AutoJoinLastPlayers = pInfo->m_NumClients;
			m_AutoJoinLastMax = pInfo->m_MaxClients > 0 ? pInfo->m_MaxClients : pInfo->m_MaxPlayers;
			if(m_AutoJoinName.empty() && pInfo->m_aName[0] != '\0')
				m_AutoJoinName = pInfo->m_aName;

			const bool ClientsHasSlot = pInfo->m_MaxClients <= 0 || pInfo->m_NumClients < pInfo->m_MaxClients;
			const bool PlayersHasSlot = pInfo->m_MaxPlayers <= 0 || pInfo->m_NumPlayers < pInfo->m_MaxPlayers;
			if((pInfo->m_MaxClients > 0 || pInfo->m_MaxPlayers > 0) && ClientsHasSlot && PlayersHasSlot)
			{
				const std::string TargetAddr = m_AutoJoinAddr;
				const std::string TargetName = m_AutoJoinName.empty() ? TargetAddr : m_AutoJoinName;
				m_AutoJoinActive = false;
				GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_CHAT_HIGHLIGHT, 1.0f);
				ShowToast("Slot opened!", TargetName.c_str(), nullptr, false, 5.0f);
				Client()->Connect(TargetAddr.c_str());
				return;
			}
			break;
		}
	}

	// Refresh active server browser tab (supports KoG, DDNet, Favorites, and Internet)
	if(!ServerBrowser()->IsRefreshing())
	{
		ServerBrowser()->Refresh(ServerBrowser()->GetCurrentType());
	}
}

void CJustClient::SaveClip(bool ExportGif)
{
	if(Client()->State() != IClient::STATE_ONLINE)
	{
		ShowToast("Instant Clip", "Only available while online.", nullptr, false, 3.5f);
		return;
	}

	if(!g_Config.m_ClReplays)
	{
		g_Config.m_ClReplays = 1;
		ShowToast("Instant Clip", "Enabled replay buffer! Press again in a few seconds.", nullptr, false, 4.5f);
		return;
	}

	IDemoRecorder *pReplayRecorder = DemoRecorder(RECORDER_REPLAYS);
	if(!pReplayRecorder || !pReplayRecorder->IsRecording() || pReplayRecorder->Length() < 1)
	{
		ShowToast("Instant Clip", "Replay buffer warming up (wait 1-2s).", nullptr, false, 3.5f);
		return;
	}

	Storage()->CreateFolder(CLIPS_SUBDIR, IStorage::TYPE_SAVE);

	const int WantedLength = ExportGif ? std::clamp(g_Config.m_JcClipGifSeconds, 3, 15) : std::clamp(g_Config.m_JcClipDuration, 5, 120);
	const int Length = std::min(WantedLength, pReplayRecorder->Length());

	char aTimestamp[32];
	str_timestamp(aTimestamp, sizeof(aTimestamp));

	char aBaseName[128];
	str_format(aBaseName, sizeof(aBaseName), "%s_%s", GameClient()->Map()->BaseName(), aTimestamp);

	char aRelDemo[IO_MAX_PATH_LENGTH];
	str_format(aRelDemo, sizeof(aRelDemo), "justclient_clips/%s", aBaseName);

	char aCommand[IO_MAX_PATH_LENGTH + 64];
	str_format(aCommand, sizeof(aCommand), "save_replay %d \"%s\"", Length, aRelDemo);
	Console()->ExecuteLine(aCommand, IConsole::CLIENT_ID_UNSPECIFIED);

	char aCompleteClipsDir[IO_MAX_PATH_LENGTH];
	Storage()->GetCompletePath(IStorage::TYPE_SAVE, CLIPS_SUBDIR, aCompleteClipsDir, sizeof(aCompleteClipsDir));

	if(g_Config.m_JcClipThumbnails)
	{
		char aThumbPath[IO_MAX_PATH_LENGTH];
		str_format(aThumbPath, sizeof(aThumbPath), "%s/%s.png", aCompleteClipsDir, aBaseName);
		Graphics()->TakeCustomScreenshot(aThumbPath);
	}

	m_ClipsLoaded = false;
	m_PendingClipRefreshTime = time_get() + time_freq() * 2;

	char aSub[160];
	if(ExportGif || g_Config.m_JcClipAutoGif)
	{
		Storage()->CreateFolder(VIDEOS_SUBDIR, IStorage::TYPE_SAVE);
		str_format(aSub, sizeof(aSub), "%s (%ds) - Open folder?", aBaseName, Length);
		ShowToast("Clip & Short Replay Saved!", aSub, aCompleteClipsDir, true, 9.0f);
	}
	else
	{
		str_format(aSub, sizeof(aSub), "%s (%ds) - Open folder?", aBaseName, Length);
		ShowToast("Instant Clip Saved!", aSub, aCompleteClipsDir, true, 8.0f);
	}

	GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_CHAT_CLIENT, 0.7f);
}

void CJustClient::OpenClipsFolder()
{
	Storage()->CreateFolder(CLIPS_SUBDIR, IStorage::TYPE_SAVE);
	char aCompletePath[IO_MAX_PATH_LENGTH];
	Storage()->GetCompletePath(IStorage::TYPE_SAVE, CLIPS_SUBDIR, aCompletePath, sizeof(aCompletePath));
	os_open_file(aCompletePath);
}

void CJustClient::RefreshClipList()
{
	for(auto &Clip : m_vClips)
	{
		if(Clip.m_ThumbTex.IsValid())
			Graphics()->UnloadTexture(&Clip.m_ThumbTex);
	}
	m_vClips.clear();

	struct SScanCtx
	{
		std::vector<SClipEntry> *m_pClips;
		IStorage *m_pStorage;
	} Ctx{&m_vClips, Storage()};

	Storage()->ListDirectory(IStorage::TYPE_SAVE, CLIPS_SUBDIR, [](const char *pName, int IsDir, int StorageType, void *pUser) -> int {
		(void)StorageType;
		if(IsDir || !str_endswith(pName, ".demo"))
			return 0;
		auto *pCtx = static_cast<SScanCtx *>(pUser);
		SClipEntry Entry;
		const size_t Len = str_length(pName);
		Entry.m_Name = std::string(pName, Len > 5 ? Len - 5 : Len);
		Entry.m_DemoRelPath = std::string(CLIPS_SUBDIR) + "/" + pName;
		Entry.m_ThumbRelPath = std::string(CLIPS_SUBDIR) + "/" + Entry.m_Name + ".png";
		Entry.m_HasThumb = pCtx->m_pStorage->FileExists(Entry.m_ThumbRelPath.c_str(), IStorage::TYPE_SAVE);
		pCtx->m_pClips->push_back(std::move(Entry));
		return 0;
	}, &Ctx);

	std::sort(m_vClips.begin(), m_vClips.end(), [](const SClipEntry &A, const SClipEntry &B) {
		return A.m_Name > B.m_Name;
	});
	m_ClipsLoaded = true;
}

IGraphics::CTextureHandle CJustClient::GetClipThumbnail(size_t Index)
{
	if(Index >= m_vClips.size())
		return IGraphics::CTextureHandle();
	auto &Clip = m_vClips[Index];
	if(!Clip.m_HasThumb)
		return IGraphics::CTextureHandle();
	if(!Clip.m_ThumbTried)
	{
		Clip.m_ThumbTried = true;
		Clip.m_ThumbTex = Graphics()->LoadTexture(Clip.m_ThumbRelPath.c_str(), IStorage::TYPE_SAVE);
	}
	return Clip.m_ThumbTex;
}

void CJustClient::StartAutoJoin(const char *pAddr, const char *pServerName)
{
	if(!pAddr || pAddr[0] == '\0')
		return;
	m_AutoJoinActive = true;
	m_AutoJoinAddr = pAddr;
	m_AutoJoinName = (pServerName && pServerName[0] != '\0') ? pServerName : pAddr;
	m_AutoJoinLastPlayers = 0;
	m_AutoJoinLastMax = 0;
	m_AutoJoinNextPoll = 0;
}

void CJustClient::CancelAutoJoin()
{
	m_AutoJoinActive = false;
}

void CJustClient::ClearHeatmap()
{
	m_vHeatPoints.clear();
}

void CJustClient::ResetSessionStats()
{
	m_Session = SSessionStats{};
	m_vVisitedMaps.clear();
}

const char *CJustClient::GetPlayerNote(const char *pName) const
{
	if(!pName || pName[0] == '\0')
		return nullptr;
	const auto It = m_PlayerNotes.find(pName);
	if(It == m_PlayerNotes.end() || It->second.empty())
		return nullptr;
	return It->second.c_str();
}

void CJustClient::SetPlayerNote(const char *pName, const char *pNote)
{
	if(!pName || pName[0] == '\0')
		return;
	if(!pNote || pNote[0] == '\0')
	{
		RemovePlayerNote(pName);
		return;
	}
	m_PlayerNotes[pName] = pNote;
	SavePlayerNotes();
}

void CJustClient::RemovePlayerNote(const char *pName)
{
	if(!pName || pName[0] == '\0')
		return;
	if(m_PlayerNotes.erase(pName) > 0)
		SavePlayerNotes();
}

void CJustClient::LoadPlayerNotes()
{
	m_PlayerNotes.clear();
	IOHANDLE File = Storage()->OpenFile(PLAYER_NOTES_FILE, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
		return;

	char aBuf[8192];
	const unsigned ReadBytes = io_read(File, aBuf, sizeof(aBuf) - 1);
	io_close(File);
	aBuf[ReadBytes] = '\0';

	const char *pCur = aBuf;
	while(*pCur)
	{
		const char *pEnd = str_find(pCur, "\n");
		std::string Line = pEnd ? std::string(pCur, pEnd - pCur) : std::string(pCur);
		if(!Line.empty() && Line.back() == '\r')
			Line.pop_back();
		const size_t Tab = Line.find('\t');
		if(Tab != std::string::npos && Tab > 0 && Tab + 1 < Line.size())
		{
			m_PlayerNotes[Line.substr(0, Tab)] = Line.substr(Tab + 1);
		}
		if(!pEnd)
			break;
		pCur = pEnd + 1;
	}
}

void CJustClient::SavePlayerNotes()
{
	IOHANDLE File = Storage()->OpenFile(PLAYER_NOTES_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
		return;
	for(const auto &[Name, Note] : m_PlayerNotes)
	{
		if(Name.empty() || Note.empty())
			continue;
		std::string Line = Name + "\t" + Note + "\n";
		io_write(File, Line.c_str(), (unsigned)Line.size());
	}
	io_close(File);
}

void CJustClient::WriteSessionLock(const char *pAddr, const char *pServerName, const char *pMapName)
{
	if(!pAddr || pAddr[0] == '\0')
		return;
	IOHANDLE File = Storage()->OpenFile(SESSION_LOCK_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
		return;
	char aBuf[512];
	str_format(aBuf, sizeof(aBuf), "%s\n%s\n%s\n", pAddr, pServerName ? pServerName : "", pMapName ? pMapName : "");
	io_write(File, aBuf, (unsigned)str_length(aBuf));
	io_close(File);
}

void CJustClient::ClearSessionLock()
{
	Storage()->RemoveFile(SESSION_LOCK_FILE, IStorage::TYPE_SAVE);
}

void CJustClient::CheckCrashLockOnStartup()
{
	m_CrashRestoreAvailable = false;
	if(!g_Config.m_JcCrashRestore)
	{
		ClearSessionLock();
		return;
	}

	IOHANDLE File = Storage()->OpenFile(SESSION_LOCK_FILE, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
		return;

	char aBuf[512];
	const unsigned ReadBytes = io_read(File, aBuf, sizeof(aBuf) - 1);
	io_close(File);
	aBuf[ReadBytes] = '\0';

	// Consume the stale crash lock immediately so normal restarts won't repeat it
	ClearSessionLock();

	std::vector<std::string> vLines;
	const char *pCur = aBuf;
	while(*pCur)
	{
		const char *pEnd = str_find(pCur, "\n");
		std::string Line = pEnd ? std::string(pCur, pEnd - pCur) : std::string(pCur);
		if(!Line.empty() && Line.back() == '\r')
			Line.pop_back();
		vLines.push_back(std::move(Line));
		if(!pEnd)
			break;
		pCur = pEnd + 1;
	}

	if(!vLines.empty() && !vLines[0].empty())
	{
		m_CrashAddr = vLines[0];
		m_CrashServerName = (vLines.size() > 1 && !vLines[1].empty()) ? vLines[1] : m_CrashAddr;
		m_CrashMapName = (vLines.size() > 2) ? vLines[2] : "";
		m_CrashRestoreAvailable = true;
	}
}

void CJustClient::ReconnectCrashServer()
{
	if(!m_CrashRestoreAvailable || m_CrashAddr.empty())
		return;
	const std::string Addr = m_CrashAddr;
	m_CrashRestoreAvailable = false;
	Client()->Connect(Addr.c_str());
}

void CJustClient::DismissCrashRestore()
{
	m_CrashRestoreAvailable = false;
}

void CJustClient::TogglePalette()
{
	m_PaletteOpen = !m_PaletteOpen;
	if(m_PaletteOpen)
	{
		m_PaletteInput.Clear();
		m_PaletteSelected = 0;
		m_PaletteInput.Activate(EInputPriority::UI);
	}
	else
	{
		m_PaletteInput.Deactivate();
	}
}

void CJustClient::ShowToast(const char *pTitle, const char *pSubtitle, const char *pFolderPath, bool AskOpenFolder, float DurationSec)
{
	m_Toast.m_Active = true;
	m_Toast.m_Title = pTitle ? pTitle : "";
	m_Toast.m_Subtitle = pSubtitle ? pSubtitle : "";
	m_Toast.m_FolderPath = pFolderPath ? pFolderPath : "";
	m_Toast.m_AskOpenFolder = AskOpenFolder && !m_Toast.m_FolderPath.empty();
	m_Toast.m_ExpireTime = time_get() + (int64_t)(DurationSec * (float)time_freq());
}

void CJustClient::RenderFreezeHeatmap()
{
	if(Client()->State() != IClient::STATE_ONLINE || m_vHeatPoints.empty())
		return;

	const int Mode = g_Config.m_JcFreezeHeatmap;
	if(Mode <= 0)
		return;
	if(Mode == 2 && !GameClient()->m_FastPractice.Active())
		return;

	const float AlphaScale = std::clamp(g_Config.m_JcFreezeHeatmapAlpha, 10, 100) / 100.0f;
	const CScreenRect WorldScreen = Graphics()->MapScreenToWorld(GameClient()->m_Camera.m_Center.x, GameClient()->m_Camera.m_Center.y, 100.0f, 100.0f, 100.0f, 0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	Graphics()->MapScreen(WorldScreen);

	Graphics()->TextureClear();
	Graphics()->BlendNormal();

	for(const auto &Pt : m_vHeatPoints)
	{
		const float Intensity = std::clamp(0.45f + Pt.m_Count * 0.18f, 0.45f, 1.0f);
		const float OuterR = 26.0f + std::min(Pt.m_Count, 6) * 4.0f;
		const float MidR = OuterR * 0.62f;
		const float CoreR = OuterR * 0.30f;

		// Draw layered soft glow circles
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 0.42f, 0.12f, 0.18f * Intensity * AlphaScale);
		Graphics()->DrawCircle(Pt.m_Pos.x, Pt.m_Pos.y, OuterR, 20);
		Graphics()->SetColor(1.0f, 0.22f, 0.14f, 0.32f * Intensity * AlphaScale);
		Graphics()->DrawCircle(Pt.m_Pos.x, Pt.m_Pos.y, MidR, 18);
		Graphics()->SetColor(1.0f, 0.82f, 0.30f, 0.48f * Intensity * AlphaScale);
		Graphics()->DrawCircle(Pt.m_Pos.x, Pt.m_Pos.y, CoreR, 14);
		Graphics()->QuadsEnd();
	}

	Ui()->MapScreen();
}

void CJustClient::RenderHdrPass()
{
	if(g_Config.m_JcVulkanHdr == 0)
		return;

	// Real-time HDR paper-white luminance & contrast pass (instant visual feedback in-game & menus)
	const CUIRect *pScreen = Ui()->Screen();
	const float Nits = (float)std::clamp(g_Config.m_JcVulkanHdrNits, 80, 1000);
	Graphics()->TextureClear();

	if(Nits > 200.0f)
	{
		// Crisp additive luminance lift (white with small alpha — never opaque black!)
		const float Lift = std::clamp((Nits - 200.0f) / 800.0f, 0.0f, 1.0f) * 0.06f;
		Graphics()->BlendAdditive();
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 0.99f, 0.97f, Lift);
		IGraphics::CQuadItem Quad(0.0f, 0.0f, pScreen->w, pScreen->h);
		Graphics()->QuadsDrawTL(&Quad, 1);
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}
	else if(Nits < 200.0f)
	{
		// Dimmer paper-white target (< 200 nits)
		const float Dim = std::clamp((200.0f - Nits) / 120.0f, 0.0f, 1.0f) * 0.35f;
		Graphics()->BlendNormal();
		Graphics()->QuadsBegin();
		Graphics()->SetColor(0.0f, 0.0f, 0.0f, Dim);
		IGraphics::CQuadItem Quad(0.0f, 0.0f, pScreen->w, pScreen->h);
		Graphics()->QuadsDrawTL(&Quad, 1);
		Graphics()->QuadsEnd();
	}
}

void CJustClient::RenderLagDetector()
{
	if(!g_Config.m_JcLagDetector || Client()->State() != IClient::STATE_ONLINE)
		return;

	const int64_t Now = time_get();
	if(Now >= m_LagBadgeExpire || m_LagBadgeText.empty())
		return;

	const float Remaining = (m_LagBadgeExpire - Now) / (float)time_freq();
	const float Alpha = std::clamp(Remaining * 2.5f, 0.0f, 1.0f);

	const CUIRect *pScreen = Ui()->Screen();
	const float FontSize = 10.0f;
	const float TextW = TextRender()->TextWidth(FontSize, m_LagBadgeText.c_str());
	const float BoxW = TextW + 16.0f;
	const float BoxH = 20.0f;
	CUIRect Box = {pScreen->w - BoxW - 10.0f, 48.0f, BoxW, BoxH};

	Box.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f * Alpha), IGraphics::CORNER_ALL, 5.0f);
	ColorRGBA TextCol = m_LagBadgeColor;
	TextCol.a = Alpha;
	TextRender()->TextColor(TextCol);
	Ui()->DoLabel(&Box, m_LagBadgeText.c_str(), FontSize, TEXTALIGN_MC);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
}

void CJustClient::RenderAutoJoinBanner()
{
	if(!m_AutoJoinActive)
		return;

	BestClientUiTheme::CMenuThemeScope ThemeScope(true);
	const CUIRect *pScreen = Ui()->Screen();
	char aBuf[160];
	if(m_AutoJoinLastMax > 0)
		str_format(aBuf, sizeof(aBuf), "Auto-Join: %s (%d/%d)", m_AutoJoinName.c_str(), m_AutoJoinLastPlayers, m_AutoJoinLastMax);
	else
		str_format(aBuf, sizeof(aBuf), "Auto-Join: %s", m_AutoJoinName.c_str());

	const float FontSize = 11.0f;
	const float TextW = TextRender()->TextWidth(FontSize, aBuf);
	const bool CanInteract = GameClient()->m_Menus.IsActive();
	const float CancelW = CanInteract ? 54.0f : 0.0f;
	const float BoxW = std::min(TextW + CancelW + 22.0f, CanInteract ? 320.0f : (pScreen->w - 20.0f));
	const float BoxH = 20.0f;
	CUIRect Box = CanInteract
		? CUIRect{(pScreen->w - BoxW) * 0.5f, 3.0f, BoxW, BoxH}
		: CUIRect{10.0f, pScreen->h - BoxH - 10.0f, BoxW, BoxH};

	BestClientUiTheme::DrawUiMainPanel(&Box, ColorRGBA(0.0f, 0.0f, 0.0f, 0.72f), false, IGraphics::CORNER_ALL, 5.0f);
	CUIRect Inner = Box;
	Inner.Margin(3.0f, &Inner);

	if(CanInteract)
	{
		CUIRect TextRect, CancelBtn;
		Inner.VSplitRight(CancelW, &TextRect, &CancelBtn);
		TextRect.VSplitLeft(5.0f, nullptr, &TextRect);
		Ui()->DoLabel(&TextRect, aBuf, FontSize, TEXTALIGN_ML);

		static CButtonContainer s_AutoJoinCancelBtn;
		if(GameClient()->m_Menus.DoButton_Menu(&s_AutoJoinCancelBtn, Localize("Cancel"), 0, &CancelBtn))
		{
			CancelAutoJoin();
		}
	}
	else
	{
		Ui()->DoLabel(&Inner, aBuf, FontSize, TEXTALIGN_MC);
	}
}

void CJustClient::RenderSessionHud()
{
	if(!g_Config.m_JcSessionHud || Client()->State() != IClient::STATE_ONLINE)
		return;

	const CUIRect *pScreen = Ui()->Screen();
	const int TotalSec = (int)m_Session.m_PlayTimeSec;
	const int Mins = (TotalSec / 60) % 60;
	const int Hours = TotalSec / 3600;

	char aLine[160];
	if(Hours > 0)
		str_format(aLine, sizeof(aLine), "%dh %02dm | Fin %d | Frz %d | Max %.1f t/s | %.0fms", Hours, Mins, m_Session.m_Finishes, m_Session.m_Freezes, m_Session.m_MaxSpeedTilesPerSec, m_Session.m_AvgPingMs);
	else
		str_format(aLine, sizeof(aLine), "%dm %02ds | Fin %d | Frz %d | Max %.1f t/s | %.0fms", Mins, TotalSec % 60, m_Session.m_Finishes, m_Session.m_Freezes, m_Session.m_MaxSpeedTilesPerSec, m_Session.m_AvgPingMs);

	const float FontSize = 10.0f;
	const float BoxW = TextRender()->TextWidth(FontSize, aLine) + 16.0f;
	const float BoxH = 20.0f;
	const float BottomOffset = (m_AutoJoinActive && !GameClient()->m_Menus.IsActive()) ? 40.0f : 10.0f;
	CUIRect Box = {10.0f, pScreen->h - BoxH - BottomOffset, BoxW, BoxH};
	Box.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.45f), IGraphics::CORNER_ALL, 5.0f);
	Ui()->DoLabel(&Box, aLine, FontSize, TEXTALIGN_MC);
}

void CJustClient::RenderCrashRestoreBanner()
{
	if(!m_CrashRestoreAvailable || Client()->State() != IClient::STATE_OFFLINE || !GameClient()->m_Menus.IsActive())
		return;

	BestClientUiTheme::CMenuThemeScope ThemeScope(true);
	const CUIRect *pScreen = Ui()->Screen();
	const float BannerW = 420.0f;
	const float BannerH = 52.0f;
	CUIRect Banner = {(pScreen->w - BannerW) * 0.5f, 28.0f, BannerW, BannerH};

	BestClientUiTheme::DrawUiMainPanel(&Banner, ColorRGBA(0.0f, 0.0f, 0.0f, 0.72f), false, IGraphics::CORNER_ALL, 10.0f);
	CUIRect Inner = Banner;
	Inner.Margin(8.0f, &Inner);

	CUIRect InfoArea, ButtonsArea;
	Inner.VSplitRight(170.0f, &InfoArea, &ButtonsArea);
	InfoArea.VSplitRight(8.0f, &InfoArea, nullptr);

	CUIRect TitleRect, SubRect;
	InfoArea.HSplitTop(18.0f, &TitleRect, &SubRect);
	Ui()->DoLabel(&TitleRect, Localize("Unexpected shutdown detected"), 12.0f, TEXTALIGN_ML);

	char aSub[160];
	if(!m_CrashMapName.empty())
		str_format(aSub, sizeof(aSub), "%s (%s)", m_CrashServerName.c_str(), m_CrashMapName.c_str());
	else
		str_copy(aSub, m_CrashServerName.c_str());
	Ui()->DoLabel(&SubRect, aSub, 10.0f, TEXTALIGN_ML);

	CUIRect ReconnectBtn, DismissBtn;
	ButtonsArea.HMargin(4.0f, &ButtonsArea);
	ButtonsArea.VSplitRight(56.0f, &ReconnectBtn, &DismissBtn);
	ReconnectBtn.VSplitRight(5.0f, &ReconnectBtn, nullptr);

	static CButtonContainer s_ReconnectBtn, s_DismissBtn;
	if(GameClient()->m_Menus.DoButton_Menu(&s_ReconnectBtn, Localize("Reconnect"), 0, &ReconnectBtn))
		ReconnectCrashServer();
	if(GameClient()->m_Menus.DoButton_Menu(&s_DismissBtn, Localize("Close"), 0, &DismissBtn))
		DismissCrashRestore();
}

void CJustClient::RenderToast()
{
	if(!m_Toast.m_Active)
		return;

	const int64_t Now = time_get();
	if(Now >= m_Toast.m_ExpireTime)
	{
		m_Toast.m_Active = false;
		return;
	}

	BestClientUiTheme::CMenuThemeScope ThemeScope(true);
	const bool CanInteract = GameClient()->m_Menus.IsActive();
	const CUIRect *pScreen = Ui()->Screen();
	const bool ShowButtons = m_Toast.m_AskOpenFolder && CanInteract;
	const float ToastW = 280.0f;
	const float ToastH = ShowButtons ? 68.0f : 44.0f;
	CUIRect Box = CanInteract
		? CUIRect{(pScreen->w - ToastW) * 0.5f, m_AutoJoinActive ? 28.0f : 3.0f, ToastW, ToastH}
		: CUIRect{pScreen->w - ToastW - 12.0f, pScreen->h - ToastH - 12.0f, ToastW, ToastH};

	BestClientUiTheme::DrawUiMainPanel(&Box, ColorRGBA(0.0f, 0.0f, 0.0f, 0.84f), false, IGraphics::CORNER_ALL, 8.0f);
	CUIRect Inner = Box;
	Inner.Margin(8.0f, &Inner);

	CUIRect TitleRect, SubRow, BtnRow;
	Inner.HSplitTop(15.0f, &TitleRect, &SubRow);
	Ui()->DoLabel(&TitleRect, m_Toast.m_Title.c_str(), 12.0f, TEXTALIGN_ML);

	if(ShowButtons)
	{
		SubRow.HSplitBottom(22.0f, &SubRow, &BtnRow);
		SubRow.HSplitBottom(4.0f, &SubRow, nullptr);
	}

	Ui()->DoLabel(&SubRow, m_Toast.m_Subtitle.c_str(), 10.0f, TEXTALIGN_ML);

	if(ShowButtons)
	{
		CUIRect OpenBtn, CloseBtn;
		BtnRow.VSplitRight(64.0f, &OpenBtn, &CloseBtn);
		OpenBtn.VSplitRight(5.0f, &OpenBtn, nullptr);

		static CButtonContainer s_OpenFolderBtn, s_CloseToastBtn;
		if(GameClient()->m_Menus.DoButton_Menu(&s_OpenFolderBtn, Localize("Open Folder"), 0, &OpenBtn))
		{
			os_open_file(m_Toast.m_FolderPath.c_str());
			m_Toast.m_Active = false;
		}
		if(GameClient()->m_Menus.DoButton_Menu(&s_CloseToastBtn, Localize("Close"), 0, &CloseBtn))
		{
			m_Toast.m_Active = false;
		}
	}
}

void CJustClient::RenderCommandPalette()
{
	if(!m_PaletteOpen)
		return;

	BestClientUiTheme::CMenuThemeScope ThemeScope(true);
	const bool NeedOwnCursor = !GameClient()->m_Menus.IsActive();
	if(NeedOwnCursor)
	{
		Ui()->StartCheck();
		Ui()->Update();
	}

	const CUIRect *pScreen = Ui()->Screen();
	pScreen->Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.68f), IGraphics::CORNER_NONE, 0.0f);

	const float ModalW = std::min(440.0f, pScreen->w - 40.0f);
	const float ModalH = std::min(340.0f, pScreen->h - 60.0f);
	CUIRect Modal = {(pScreen->w - ModalW) * 0.5f, (pScreen->h - ModalH) * 0.42f, ModalW, ModalH};
	BestClientUiTheme::DrawUiMainPanel(&Modal, ColorRGBA(0.0f, 0.0f, 0.0f, 0.85f), false, IGraphics::CORNER_ALL, 10.0f);

	CUIRect Inner = Modal;
	Inner.Margin(12.0f, &Inner);

	CUIRect Header, SearchRow, ListArea, Footer;
	Inner.HSplitTop(22.0f, &Header, &Inner);
	{
		CUIRect TitleRect, CloseBtn;
		Header.VSplitRight(60.0f, &TitleRect, &CloseBtn);
		Ui()->DoLabel(&TitleRect, "JustClient", 16.0f, TEXTALIGN_ML);
		static CButtonContainer s_PaletteCloseBtn;
		if(GameClient()->m_Menus.DoButton_Menu(&s_PaletteCloseBtn, Localize("Close"), 0, &CloseBtn))
		{
			if(NeedOwnCursor)
				Ui()->FinishCheck();
			TogglePalette();
			return;
		}
	}

	Inner.HSplitTop(6.0f, nullptr, &Inner);
	Inner.HSplitTop(22.0f, &SearchRow, &ListArea);
	ListArea.HSplitTop(6.0f, nullptr, &ListArea);
	ListArea.HSplitBottom(16.0f, &ListArea, &Footer);
	ListArea.HSplitBottom(4.0f, &ListArea, nullptr);

	Ui()->DoEditBox_Search(&m_PaletteInput, &SearchRow, 12.0f, false);

	// Build filtered command list
	std::vector<SPaletteItem> vAll = {
		{"Save Instant Clip", "Clips", "", 1, nullptr},
		{"Save Short GIF Clip", "Clips", "", 2, nullptr},
		{"Open Clips Folder", "Clips", "", 3, nullptr},
		{"Clear Freeze Heatmap", "QoL", "", 4, nullptr},
		{"Reset Session Stats", "Stats", "", 5, nullptr},
		{"Cancel Auto-Join", "Server", m_AutoJoinActive ? "Active" : "Off", 6, nullptr},
		{"Maximum FPS Mode", "Performance", g_Config.m_JcUltraFps ? "On" : "Off", 0, &g_Config.m_JcUltraFps},
		{"Vulkan Tear-Free (MAILBOX)", "Vulkan", g_Config.m_JcVulkanTearFree ? "On" : "Off", 0, &g_Config.m_JcVulkanTearFree},
		{"Reflex-Style Frame Pacing", "Vulkan", g_Config.m_JcVulkanLowLatencyPacing ? "On" : "Off", 0, &g_Config.m_JcVulkanLowLatencyPacing},
		{"Vulkan HDR10 / scRGB", "Vulkan", g_Config.m_JcVulkanHdr ? "On" : "Off", 0, &g_Config.m_JcVulkanHdr},
		{"Auto Lag Detector", "QoL", g_Config.m_JcLagDetector ? "On" : "Off", 0, &g_Config.m_JcLagDetector},
		{"Session Summary HUD", "Stats", g_Config.m_JcSessionHud ? "On" : "Off", 0, &g_Config.m_JcSessionHud},
		{"Per-Event Audio Mixer", "Audio", g_Config.m_JcSndMixer ? "On" : "Off", 0, &g_Config.m_JcSndMixer},
		{"Player Notes in Scoreboard", "Notes", g_Config.m_JcPlayerNotesScoreboard ? "On" : "Off", 0, &g_Config.m_JcPlayerNotesScoreboard},
		{"See BestClient Players", "QoL", g_Config.m_JcSeeBestClientPlayers ? "On" : "Off", 0, &g_Config.m_JcSeeBestClientPlayers},
		{"Fast Visual Hook & Shots", "Latency", g_Config.m_JcFastVisualHook ? "On" : "Off", 0, &g_Config.m_JcFastVisualHook},
		{"Instant Audio & Effects", "Latency", g_Config.m_JcInstantEvents ? "On" : "Off", 0, &g_Config.m_JcInstantEvents},
		{"Crash-Only Reconnect", "Safety", g_Config.m_JcCrashRestore ? "On" : "Off", 0, &g_Config.m_JcCrashRestore},
		{"Freeze Heatmap Mode", "QoL", g_Config.m_JcFreezeHeatmap == 0 ? "Off" : (g_Config.m_JcFreezeHeatmap == 1 ? "Always" : "Fast Practice"), 7, nullptr},
		{"Just Input Mode", "Latency", g_Config.m_BcInputs == BC_INPUTS_JUST ? "On" : "Off", 8, nullptr},
		{"Speed-Pull Distortion", "Visuals", g_Config.m_JcSpeedPullFx ? "On" : "Off", 0, &g_Config.m_JcSpeedPullFx},
		{"Shockwave & Ember Impact", "Visuals", g_Config.m_JcShockwaveFx ? "On" : "Off", 0, &g_Config.m_JcShockwaveFx},
		{"Teleport & Finish Vortex", "Visuals", g_Config.m_JcPortalVortexFx ? "On" : "Off", 0, &g_Config.m_JcPortalVortexFx},
		{"Landing Dust & Wall Sparks", "Visuals", g_Config.m_JcSurfaceFx ? "On" : "Off", 0, &g_Config.m_JcSurfaceFx},
		{"Last Freeze Trajectory", "Visuals", g_Config.m_JcFreezeTrajectory ? "On" : "Off", 0, &g_Config.m_JcFreezeTrajectory},
		{"Micro Camera Shake", "Visuals", g_Config.m_JcMicroShake ? "On" : "Off", 0, &g_Config.m_JcMicroShake},
		{"Open JustClient Configs", "Configs", "Open", 9, nullptr},
	};

	const char *pQuery = m_PaletteInput.GetString();
	std::vector<SPaletteItem> vFiltered;
	for(const auto &Item : vAll)
	{
		if(ContainsCaseInsensitive(Item.m_Title.c_str(), pQuery) || ContainsCaseInsensitive(Item.m_Category.c_str(), pQuery))
			vFiltered.push_back(Item);
	}

	int ExecuteIdx = -1;
	static CListBox s_PaletteListBox;
	bool WantScrollToSelected = false;
	if(m_PaletteScrollDelta != 0)
	{
		m_PaletteSelected += m_PaletteScrollDelta;
		m_PaletteScrollDelta = 0;
		WantScrollToSelected = true;
	}
	if(!vFiltered.empty())
		m_PaletteSelected = std::clamp(m_PaletteSelected, 0, (int)vFiltered.size() - 1);
	else
		m_PaletteSelected = 0;

	s_PaletteListBox.SetActive(true);
	s_PaletteListBox.DoStart(22.0f, (int)vFiltered.size(), 1, 3, m_PaletteSelected, &ListArea, true);
	if(WantScrollToSelected)
		s_PaletteListBox.ScrollToSelected();
	for(size_t i = 0; i < vFiltered.size(); i++)
	{
		const CListboxItem Item = s_PaletteListBox.DoNextItem(reinterpret_cast<const void *>(static_cast<uintptr_t>(0x7C1000 + i)), (int)i == m_PaletteSelected);
		if(!Item.m_Visible)
			continue;

		CUIRect Row = Item.m_Rect;
		Row.VMargin(2.0f, &Row);
		CUIRect LeftRect, RightRect;
		Row.VSplitRight(96.0f, &LeftRect, &RightRect);
		LeftRect.VSplitLeft(6.0f, nullptr, &LeftRect);
		RightRect.VSplitRight(6.0f, &RightRect, nullptr);

		Ui()->DoLabel(&LeftRect, vFiltered[i].m_Title.c_str(), 11.5f, TEXTALIGN_ML);
		const char *pRightText = !vFiltered[i].m_Status.empty() ? vFiltered[i].m_Status.c_str() : vFiltered[i].m_Category.c_str();
		Ui()->DoLabel(&RightRect, pRightText, 10.5f, TEXTALIGN_MR);
	}
	const int NewSelected = s_PaletteListBox.DoEnd();
	if(NewSelected >= 0 && NewSelected < (int)vFiltered.size())
		m_PaletteSelected = NewSelected;

	if(s_PaletteListBox.WasItemActivated() || Input()->KeyPress(KEY_RETURN) || Input()->KeyPress(KEY_KP_ENTER))
		ExecuteIdx = m_PaletteSelected;

	if(ExecuteIdx >= 0 && ExecuteIdx < (int)vFiltered.size())
	{
		const auto &Chosen = vFiltered[ExecuteIdx];
		if(Chosen.m_pToggleVar)
		{
			*Chosen.m_pToggleVar = (*Chosen.m_pToggleVar == 0) ? 1 : 0;
		}
		else
		{
			switch(Chosen.m_ActionId)
			{
			case 1: SaveClip(false); break;
			case 2: SaveClip(true); break;
			case 3: OpenClipsFolder(); break;
			case 4: ClearHeatmap(); ShowToast("Freeze Heatmap", "Cleared for current map.", nullptr, false, 3.0f); break;
			case 5: ResetSessionStats(); ShowToast("Session Stats", "Reset.", nullptr, false, 3.0f); break;
			case 6: CancelAutoJoin(); break;
			case 7: g_Config.m_JcFreezeHeatmap = (g_Config.m_JcFreezeHeatmap + 1) % 3; break;
			case 8: g_Config.m_BcInputs = (g_Config.m_BcInputs == BC_INPUTS_JUST) ? BC_INPUTS_OFF : BC_INPUTS_JUST; break;
			case 9:
				BestClientSettingsSearch::CloseSearchTab();
				g_Config.m_UiSettingsPage = CMenus::SETTINGS_JUSTCLIENT;
				GameClient()->m_Menus.SetJustClientSettingsTab(3);
				GameClient()->m_Menus.SetShowStart(false);
				GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_SETTINGS);
				GameClient()->m_Menus.SetActive(true);
				break;
			default: break;
			}
		}
		if(NeedOwnCursor)
			Ui()->FinishCheck();
		TogglePalette();
		return;
	}

	Ui()->DoLabel(&Footer, "Enter / Double-click: Run   Esc: Close", 9.5f, TEXTALIGN_MC);

	if(NeedOwnCursor)
	{
		Ui()->FinishCheck();
		RenderTools()->RenderCursor(vec2(Ui()->MouseX(), Ui()->MouseY()), 24.0f);
	}
}

void CJustClient::RenderWorldEffects()
{
	if(!m_GlowTex.IsValid() || !m_RingTex.IsValid())
		InitFxTextures();
	RenderFreezeHeatmap();
	RenderFreezeTrajectory();
	RenderWorldFx();
}

void CJustClient::RenderHudOverlays()
{
	// Called right BEFORE CMenus::OnRender() so HUD widgets stay BEHIND menus/settings!
	Ui()->MapScreen();
	RenderLagDetector();
	RenderSessionHud();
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

CBindSlot CJustClient::ParseKogLoginBind() const
{
	const char *pBindString = g_Config.m_JcKogLoginBind;
	if(!pBindString || !pBindString[0])
		return EMPTY_BIND_SLOT;

	char aToken[32];
	int ModifierMask = KeyModifier::NONE;
	const char *pCur = pBindString;
	while(true)
	{
		const char *pPlus = str_find(pCur, "+");
		if(!pPlus)
			break;
		const size_t Len = std::min<size_t>(pPlus - pCur, sizeof(aToken) - 1);
		mem_copy(aToken, pCur, Len);
		aToken[Len] = '\0';
		if(str_comp_nocase(aToken, "shift") == 0)
			ModifierMask |= (1 << KeyModifier::SHIFT);
		else if(str_comp_nocase(aToken, "ctrl") == 0)
			ModifierMask |= (1 << KeyModifier::CTRL);
		else if(str_comp_nocase(aToken, "alt") == 0)
			ModifierMask |= (1 << KeyModifier::ALT);
		else if(str_comp_nocase(aToken, "gui") == 0)
			ModifierMask |= (1 << KeyModifier::GUI);
		else
			return EMPTY_BIND_SLOT;
		pCur = pPlus + 1;
	}

	const int Key = Input()->FindKeyByName(pCur);
	if(Key == KEY_UNKNOWN || Key == KEY_ESCAPE)
		return EMPTY_BIND_SLOT;
	return CBindSlot(Key, ModifierMask);
}

bool CJustClient::IsCurrentServerKoG() const
{
	const CServerInfo &Info = Client()->ServerInfo();
	if(str_comp_nocase(Info.m_aCommunityId, "kog") == 0)
		return true;
	if(str_find_nocase(Info.m_aName, "kog.tw") != nullptr || str_find_nocase(Info.m_aName, "king of gores") != nullptr)
		return true;
	if(str_find_nocase(Info.m_aGameType, "gores") != nullptr && str_find_nocase(Info.m_aName, "kog") != nullptr)
		return true;
	const char *pAddr = Client()->ConnectAddressString();
	if(pAddr && pAddr[0] && str_find_nocase(pAddr, "kog.tw") != nullptr)
		return true;
	return false;
}

void CJustClient::UpdateKogAutoLogin()
{
	if(m_KogAutoLoginDone || !g_Config.m_JcKogAutoLogin)
		return;
	if(Client()->State() != IClient::STATE_ONLINE || m_KogOnlineSince == 0)
		return;
	if(!GameClient()->m_Snap.m_pLocalInfo)
		return;

	const int64_t Now = time_get();
	const int64_t Freq = time_freq();
	if(Now - m_KogOnlineSince < (Freq * 9) / 10)
		return;

	if(!IsCurrentServerKoG())
	{
		if(Now - m_KogOnlineSince > Freq * 5)
			m_KogAutoLoginDone = true;
		return;
	}

	m_KogAutoLoginDone = true;
	const CBindSlot Slot = ParseKogLoginBind();
	if(Slot.m_Key == KEY_UNKNOWN)
		return;

	const char *pCmd = GameClient()->m_Binds.Get(Slot);
	if(pCmd && pCmd[0] != '\0')
	{
		Console()->ExecuteLineStroked(1, pCmd, IConsole::CLIENT_ID_UNSPECIFIED);
		log_info("justclient", "KoG Auto-Login triggered bind '%s'", g_Config.m_JcKogLoginBind);
	}
	else
	{
		log_info("justclient", "KoG Auto-Login skipped: no command bound to '%s'", g_Config.m_JcKogLoginBind);
	}
}

// =========================================================================
// Procedural Soft Glow & Optical Shockwave Ring Textures
// =========================================================================
void CJustClient::InitFxTextures()
{
	constexpr int SIZE = 64;
	std::vector<uint8_t> vGlow(SIZE * SIZE * 4, 0);
	std::vector<uint8_t> vRing(SIZE * SIZE * 4, 0);

	for(int y = 0; y < SIZE; ++y)
	{
		for(int x = 0; x < SIZE; ++x)
		{
			const float nx = ((x + 0.5f) / (float)SIZE) * 2.0f - 1.0f;
			const float ny = ((y + 0.5f) / (float)SIZE) * 2.0f - 1.0f;
			const float r = std::sqrt(nx * nx + ny * ny);
			const size_t Idx = ((size_t)y * SIZE + x) * 4;

			// Soft radial Gaussian bloom with crisp inner core
			float GlowA = 0.0f;
			if(r < 1.0f)
			{
				const float EdgeFade = 1.0f - r * r;
				GlowA = std::exp(-r * r * 3.8f) * EdgeFade;
				GlowA = std::clamp(GlowA, 0.0f, 1.0f);
			}
			vGlow[Idx + 0] = 255;
			vGlow[Idx + 1] = 255;
			vGlow[Idx + 2] = 255;
			vGlow[Idx + 3] = (uint8_t)std::round(GlowA * 255.0f);

			// Smooth feathered optical shockwave ring peaking around r = 0.78
			float RingA = 0.0f;
			if(r < 1.0f)
			{
				const float d = (r - 0.78f) / 0.14f;
				const float Band = std::exp(-d * d);
				const float InnerTail = (r < 0.78f) ? (0.14f * std::pow(r / 0.78f, 3.0f)) : 0.0f;
				const float OuterCut = std::clamp((1.0f - r) / 0.08f, 0.0f, 1.0f);
				RingA = std::clamp((Band + InnerTail) * OuterCut, 0.0f, 1.0f);
			}
			vRing[Idx + 0] = 255;
			vRing[Idx + 1] = 255;
			vRing[Idx + 2] = 255;
			vRing[Idx + 3] = (uint8_t)std::round(RingA * 255.0f);
		}
	}

	CImageInfo GlowImg;
	GlowImg.m_Width = SIZE;
	GlowImg.m_Height = SIZE;
	GlowImg.m_Format = CImageInfo::FORMAT_RGBA;
	GlowImg.m_pData = vGlow.data();
	m_GlowTex = Graphics()->LoadTextureRaw(GlowImg, 0, "justclient_glow");

	CImageInfo RingImg;
	RingImg.m_Width = SIZE;
	RingImg.m_Height = SIZE;
	RingImg.m_Format = CImageInfo::FORMAT_RGBA;
	RingImg.m_pData = vRing.data();
	m_RingTex = Graphics()->LoadTextureRaw(RingImg, 0, "justclient_ring");
}

// =========================================================================
// #11 Cinematic Speed-Pull Unified Tee Mesh Deformation
// =========================================================================
void CJustClient::BeginSpeedPullRender(int ClientId, vec2 Position, vec2 Vel, bool Local)
{
	m_ActiveSpeedPull.m_Active = false;
	if(!g_Config.m_JcSpeedPullFx || ClientId < 0 || ClientId >= MAX_CLIENTS)
		return;
	if(!Local && !g_Config.m_JcSpeedPullOthers)
		return;

	SSpeedPullState &Sp = m_aSpeedPull[ClientId];
	const int64_t Now = time_get();
	const float Dt = (Sp.m_LastTime > 0) ? std::clamp((float)(Now - Sp.m_LastTime) / (float)time_freq(), 0.0005f, 0.05f) : (1.0f / 60.0f);
	Sp.m_LastTime = Now;

	const float Strength = std::clamp(g_Config.m_JcSpeedPullStrength, 20, 150) / 100.0f;
	const float Speed = length(Vel);
	if(!Sp.m_Init || distance(Sp.m_LagPos, Position) > 150.0f)
	{
		Sp.m_Init = true;
		Sp.m_LagPos = Position;
		Sp.m_PrevVel = Vel;
		Sp.m_SmoothDir = Speed > 0.5f ? (Vel / Speed) : vec2(1.0f, 0.0f);
		Sp.m_PullIntensity = 0.0f;
		return;
	}

	const float Accel = length(Vel - Sp.m_PrevVel) / std::max(Dt, 0.008f);
	Sp.m_PrevVel = Vel;
	Sp.m_LagPos = mix(Sp.m_LagPos, Position, std::clamp(Dt * 18.0f, 0.0f, 1.0f));

	if(Speed > 1.2f)
	{
		const vec2 VelDir = Vel / Speed;
		if(dot(Sp.m_SmoothDir, VelDir) < 0.0f)
			Sp.m_SmoothDir = VelDir;
		else
		{
			vec2 Blended = mix(Sp.m_SmoothDir, VelDir, std::clamp(Dt * 26.0f, 0.0f, 1.0f));
			const float Len = length(Blended);
			Sp.m_SmoothDir = Len > 0.001f ? (Blended / Len) : VelDir;
		}
	}

	const float SpeedDrive = std::clamp((Speed - 6.0f) / 14.0f, 0.0f, 1.0f);
	const float AccelDrive = std::clamp((Accel - 65.0f) / 260.0f, 0.0f, 1.0f);
	const float TargetIntensity = std::clamp(std::max(SpeedDrive, AccelDrive * 0.90f), 0.0f, 1.0f);
	const float Rate = (TargetIntensity > Sp.m_PullIntensity) ? 20.0f : 9.5f;
	Sp.m_PullIntensity += (TargetIntensity - Sp.m_PullIntensity) * std::clamp(Dt * Rate, 0.0f, 1.0f);

	if(Sp.m_PullIntensity < 0.02f || Speed < 0.8f)
		return;

	m_ActiveSpeedPull.m_Active = true;
	m_ActiveSpeedPull.m_Forward = Sp.m_SmoothDir;
	m_ActiveSpeedPull.m_Intensity = Sp.m_PullIntensity;
	m_ActiveSpeedPull.m_StretchPx = (16.0f + 56.0f * Sp.m_PullIntensity) * Strength;
}

// =========================================================================
// #1 Last Freeze Trajectory + #13 Shockwave + #14 Vortex + #18 Surface FX
// =========================================================================
void CJustClient::SpawnShockwave(vec2 Pos, float StartR, float EndR, float Life, ColorRGBA Color, bool Vortex)
{
	if(m_vShockwaves.size() >= 48)
		m_vShockwaves.erase(m_vShockwaves.begin());
	SShockwave Sw;
	Sw.m_Pos = Pos;
	Sw.m_Age = 0.0f;
	Sw.m_Life = Life;
	Sw.m_StartR = StartR;
	Sw.m_EndR = EndR;
	Sw.m_Color = Color;
	Sw.m_Vortex = Vortex;
	Sw.m_Rot = (float)(time_get() % 360) * 0.0174533f;
	m_vShockwaves.push_back(Sw);
}

void CJustClient::SpawnSparks(vec2 Pos, int Count, float MinSpeed, float MaxSpeed, float Size, float Life, ColorRGBA Color, float Gravity, bool Additive, vec2 BaseVel)
{
	static uint32_t s_Seed = 0x9E3779B9u;
	auto Rand01 = [&]() -> float {
		s_Seed = s_Seed * 1664525u + 1013904223u;
		return (float)((s_Seed >> 8) & 0x00FFFFFFu) / (float)0x01000000u;
	};

	for(int i = 0; i < Count; ++i)
	{
		if(m_vSparks.size() >= 220)
			m_vSparks.erase(m_vSparks.begin());
		const float Angle = Rand01() * 6.2831853f;
		const float Spd = MinSpeed + Rand01() * (MaxSpeed - MinSpeed);
		SSpark Sp;
		Sp.m_Pos = Pos + vec2(std::cos(Angle), std::sin(Angle)) * (2.0f + Rand01() * 6.0f);
		Sp.m_Vel = BaseVel + vec2(std::cos(Angle), std::sin(Angle)) * Spd;
		Sp.m_Age = 0.0f;
		Sp.m_Life = Life * (0.65f + 0.7f * Rand01());
		Sp.m_Size = Size * (0.7f + 0.6f * Rand01());
		Sp.m_Color = Color;
		Sp.m_Gravity = Gravity;
		Sp.m_Additive = Additive;
		m_vSparks.push_back(Sp);
	}
}

void CJustClient::SpawnPortalVortex(vec2 Pos, ColorRGBA Color)
{
	SpawnShockwave(Pos, 10.0f, 68.0f, 0.52f, Color, true);
	SpawnShockwave(Pos, 4.0f, 44.0f, 0.36f, ColorRGBA(1.0f, 1.0f, 1.0f, Color.a * 0.85f), true);
	// Upward rising glowing motes
	SpawnSparks(Pos, 14, 25.0f, 95.0f, 7.5f, 0.70f, Color, -110.0f, true, vec2(0.0f, -55.0f));
}

void CJustClient::OnExplosionFx(vec2 Pos, float Alpha)
{
	if(Alpha <= 0.1f)
		return;
	if(g_Config.m_JcShockwaveFx)
	{
		SpawnShockwave(Pos, 12.0f, 118.0f, 0.38f, ColorRGBA(1.0f, 0.74f, 0.30f, 0.85f * Alpha));
		SpawnShockwave(Pos, 6.0f, 72.0f, 0.24f, ColorRGBA(1.0f, 0.96f, 0.82f, 0.75f * Alpha));
		SpawnSparks(Pos, 14, 110.0f, 340.0f, 8.0f, 0.48f, ColorRGBA(1.0f, 0.76f, 0.34f, 0.95f * Alpha), 500.0f, true);
	}
	if(g_Config.m_JcMicroShake)
		AddCameraShake(0.68f, Pos, 850.0f);
}

void CJustClient::OnHammerHitFx(vec2 Pos, float Alpha)
{
	if(Alpha <= 0.1f)
		return;
	if(g_Config.m_JcShockwaveFx)
	{
		SpawnShockwave(Pos, 8.0f, 60.0f, 0.28f, ColorRGBA(0.75f, 0.92f, 1.0f, 0.80f * Alpha));
		SpawnSparks(Pos, 10, 90.0f, 260.0f, 6.5f, 0.36f, ColorRGBA(0.85f, 0.96f, 1.0f, 0.92f * Alpha), 420.0f, true);
	}
	if(g_Config.m_JcMicroShake)
		AddCameraShake(0.42f, Pos, 620.0f);
}

void CJustClient::AddCameraShake(float Strength, vec2 WorldPos, float MaxDist)
{
	if(!g_Config.m_JcMicroShake)
		return;
	const float Dist = distance(WorldPos, GameClient()->m_Camera.m_Center);
	if(Dist >= MaxDist)
		return;
	const float Falloff = 1.0f - (Dist / MaxDist);
	m_ShakeTrauma = std::min(1.0f, m_ShakeTrauma + Strength * Falloff * Falloff);
}

void CJustClient::ApplyCameraShake(vec2 &Center)
{
	if(!g_Config.m_JcMicroShake || m_ShakeTrauma <= 0.001f)
	{
		m_ShakeTrauma = 0.0f;
		return;
	}
	const float Dt = std::clamp(Client()->RenderFrameTime(), 0.0f, 0.05f);
	m_ShakePhase += Dt * 58.0f;
	m_ShakeTrauma = std::max(0.0f, m_ShakeTrauma - Dt * 4.4f);

	const float Amp = (m_ShakeTrauma * m_ShakeTrauma) * 7.5f * (std::clamp(g_Config.m_JcMicroShakeStrength, 10, 100) / 100.0f);
	Center.x += std::sin(m_ShakePhase * 1.13f) * Amp;
	Center.y += std::cos(m_ShakePhase * 1.47f) * Amp;
}

void CJustClient::UpdateWorldFx()
{
	const int64_t Now = time_get();
	const float Dt = (m_FxLastUpdateTime > 0) ? std::clamp((float)(Now - m_FxLastUpdateTime) / (float)time_freq(), 0.0f, 0.05f) : (1.0f / 60.0f);
	m_FxLastUpdateTime = Now;

	if(m_FrozenTrajTimer > 0.0f)
	{
		m_FrozenTrajTimer = std::max(0.0f, m_FrozenTrajTimer - Dt);
		if(m_FrozenTrajTimer <= 0.0f)
			m_vFrozenTraj.clear();
	}

	// Step shockwaves
	for(size_t i = 0; i < m_vShockwaves.size();)
	{
		m_vShockwaves[i].m_Age += Dt;
		if(m_vShockwaves[i].m_Vortex)
			m_vShockwaves[i].m_Rot += Dt * 5.2f;
		if(m_vShockwaves[i].m_Age >= m_vShockwaves[i].m_Life)
			m_vShockwaves.erase(m_vShockwaves.begin() + i);
		else
			++i;
	}

	// Step sparks / dust puffs
	for(size_t i = 0; i < m_vSparks.size();)
	{
		auto &Sp = m_vSparks[i];
		Sp.m_Age += Dt;
		if(Sp.m_Age >= Sp.m_Life)
		{
			m_vSparks.erase(m_vSparks.begin() + i);
			continue;
		}
		Sp.m_Vel.y += Sp.m_Gravity * Dt;
		Sp.m_Vel *= std::max(0.0f, 1.0f - Dt * (Sp.m_Additive ? 2.4f : 4.2f));
		Sp.m_Pos += Sp.m_Vel * Dt;
		++i;
	}

	if(Client()->State() != IClient::STATE_ONLINE)
	{
		m_FxHasPrevLocal = false;
		return;
	}

	// Track local tee (works in normal gameplay + BestClient Fast Practice)
	vec2 LocalPos = vec2(0.0f, 0.0f);
	vec2 LocalVel = vec2(0.0f, 0.0f);
	int JumpedBits = 0;
	bool HookActive = false;
	vec2 HookPos = vec2(0.0f, 0.0f);
	bool HasLocal = false;

	if(GameClient()->m_FastPractice.Active())
	{
		const int PracticeId = GameClient()->m_FastPractice.ControlledPracticeId();
		if(PracticeId >= 0)
		{
			if(const CCharacter *pChar = GameClient()->m_FastPractice.PracticeWorld().GetCharacterById(PracticeId))
			{
				LocalPos = pChar->Core()->m_Pos;
				LocalVel = pChar->Core()->m_Vel;
				JumpedBits = pChar->Core()->m_Jumped;
				HookActive = pChar->Core()->m_HookState == HOOK_GRABBED || pChar->Core()->m_HookState == HOOK_FLYING;
				HookPos = pChar->Core()->m_HookPos;
				HasLocal = true;
			}
		}
	}
	else if(GameClient()->m_Snap.m_LocalClientId >= 0 && !GameClient()->m_Snap.m_SpecInfo.m_Active && GameClient()->m_Snap.m_aCharacters[GameClient()->m_Snap.m_LocalClientId].m_Active)
	{
		const auto &Pred = GameClient()->m_aClients[GameClient()->m_Snap.m_LocalClientId].m_Predicted;
		LocalPos = Pred.m_Pos;
		LocalVel = Pred.m_Vel;
		JumpedBits = Pred.m_Jumped;
		HookActive = Pred.m_HookState == HOOK_GRABBED || Pred.m_HookState == HOOK_FLYING;
		HookPos = Pred.m_HookPos;
		HasLocal = true;
	}

	if(!HasLocal)
	{
		m_FxHasPrevLocal = false;
		return;
	}

	// #1 Record Last Freeze Trajectory ring buffer at 50Hz tick cadence
	const int CurTick = Client()->GameTick(g_Config.m_ClDummy);
	if(g_Config.m_JcFreezeTrajectory && CurTick != m_TrajLastTick)
	{
		m_TrajLastTick = CurTick;
		if(!m_vTrajRing.empty() && distance(m_vTrajRing.back().m_Pos, LocalPos) > 220.0f)
			m_vTrajRing.clear();
		STrajSample Sample;
		Sample.m_Pos = LocalPos;
		Sample.m_Jumped = (JumpedBits != 0 && JumpedBits != m_PrevJumpedBits);
		Sample.m_Hooked = HookActive;
		Sample.m_HookPos = HookPos;
		m_vTrajRing.push_back(Sample);
		if(m_vTrajRing.size() > 75)
			m_vTrajRing.erase(m_vTrajRing.begin());
		m_PrevJumpedBits = JumpedBits;
	}

	const CCollision *pCol = Collision();
	const bool Grounded = pCol && (pCol->CheckPoint(LocalPos.x - 10.0f, LocalPos.y + 16.0f) || pCol->CheckPoint(LocalPos.x + 10.0f, LocalPos.y + 16.0f));

	if(m_FxHasPrevLocal)
	{
		const float JumpDist = distance(m_FxPrevLocalPos, LocalPos);

		// #14 Teleport detection (sudden jump > 115px while alive -> swirling portal vortex at departure & arrival)
		if(g_Config.m_JcPortalVortexFx && JumpDist > 115.0f)
		{
			SpawnPortalVortex(m_FxPrevLocalPos, ColorRGBA(0.42f, 0.85f, 1.0f, 0.92f));
			SpawnPortalVortex(LocalPos, ColorRGBA(0.68f, 0.78f, 1.0f, 0.96f));
		}
		else if(pCol)
		{
			// #18 Landing Dust Puffs (triggers cleanly on real jumps & drops)
			if(g_Config.m_JcSurfaceFx && Grounded && !m_FxPrevGrounded && m_FxPrevLocalVel.y > 3.2f)
			{
				const float Strength = std::clamp((m_FxPrevLocalVel.y - 2.5f) / 8.5f, 0.45f, 1.0f);
				const vec2 FootPos(LocalPos.x, LocalPos.y + 13.0f);
				SpawnSparks(FootPos + vec2(-6.0f, 0.0f), 5, 28.0f, 95.0f * Strength, 20.0f * Strength, 0.48f, ColorRGBA(0.90f, 0.90f, 0.92f, 0.55f * Strength), -24.0f, false, vec2(-48.0f * Strength, -14.0f));
				SpawnSparks(FootPos + vec2(6.0f, 0.0f), 5, 28.0f, 95.0f * Strength, 20.0f * Strength, 0.48f, ColorRGBA(0.90f, 0.90f, 0.92f, 0.55f * Strength), -24.0f, false, vec2(48.0f * Strength, -14.0f));
			}

			// #13 & #19 Hard Wall Impact Shockwave + Sparks + Micro Shake
			const float SpeedDropX = absolute(m_FxPrevLocalVel.x) - absolute(LocalVel.x);
			const bool TouchLeft = pCol->CheckPoint(LocalPos.x - 15.5f, LocalPos.y) || pCol->CheckPoint(LocalPos.x - 18.0f, LocalPos.y);
			const bool TouchRight = pCol->CheckPoint(LocalPos.x + 15.5f, LocalPos.y) || pCol->CheckPoint(LocalPos.x + 18.0f, LocalPos.y);
			if(SpeedDropX > 3.5f && (TouchLeft || TouchRight) && (Now - m_FxLastWallHitTime) > (time_freq() / 6))
			{
				m_FxLastWallHitTime = Now;
				const float Side = TouchRight ? 1.0f : -1.0f;
				const vec2 HitPos(LocalPos.x + Side * 14.0f, LocalPos.y);
				if(g_Config.m_JcShockwaveFx)
				{
					SpawnShockwave(HitPos, 8.0f, 54.0f, 0.28f, ColorRGBA(0.94f, 0.97f, 1.0f, 0.85f));
					SpawnSparks(HitPos, 10, 70.0f, 230.0f, 7.5f, 0.38f, ColorRGBA(1.0f, 0.90f, 0.65f, 0.95f), 420.0f, true, vec2(-Side * 85.0f, -24.0f));
				}
				if(g_Config.m_JcMicroShake)
					AddCameraShake(std::clamp(SpeedDropX / 14.0f, 0.20f, 0.58f), HitPos, 500.0f);
			}

			// #18 Wall-Slide Sparks when sliding fast vertically along a solid wall
			if(g_Config.m_JcSurfaceFx && !Grounded && (TouchLeft || TouchRight) && absolute(LocalVel.y) > 2.2f && (Now - m_FxLastWallSparkTime) > (time_freq() / 28))
			{
				m_FxLastWallSparkTime = Now;
				const float Side = TouchRight ? 1.0f : -1.0f;
				const vec2 EdgePos(LocalPos.x + Side * 14.0f, LocalPos.y);
				SpawnSparks(EdgePos, 3, 28.0f, 105.0f, 6.8f, 0.32f, ColorRGBA(1.0f, 0.86f, 0.48f, 0.92f), 360.0f, true, vec2(-Side * 55.0f, -LocalVel.y * 9.0f));
			}
		}
	}

	m_FxHasPrevLocal = true;
	m_FxPrevLocalPos = LocalPos;
	m_FxPrevLocalVel = LocalVel;
	m_FxPrevGrounded = Grounded;
}

void CJustClient::RenderFreezeTrajectory()
{
	if(!g_Config.m_JcFreezeTrajectory || m_FrozenTrajTimer <= 0.0f || m_vFrozenTraj.size() < 2)
		return;
	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	if(!m_GlowTex.IsValid() || !m_RingTex.IsValid())
		InitFxTextures();

	const CScreenRect WorldScreen = Graphics()->MapScreenToWorld(GameClient()->m_Camera.m_Center.x, GameClient()->m_Camera.m_Center.y, 100.0f, 100.0f, 100.0f, 0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	Graphics()->MapScreen(WorldScreen);

	const float GlobalAlpha = std::clamp(m_FrozenTrajTimer / 1.1f, 0.0f, 1.0f);
	const size_t Count = m_vFrozenTraj.size();

	// Helper: smooth cyan -> luminous ice-white -> coral-red gradient approaching the freeze point
	auto TrajColor = [&](float T, float AlphaMul) -> ColorRGBA {
		ColorRGBA Col;
		if(T < 0.72f)
		{
			const float K = T / 0.72f;
			Col = ColorRGBA(0.28f + 0.56f * K, 0.84f + 0.14f * K, 1.0f, 1.0f);
		}
		else
		{
			const float K = (T - 0.72f) / 0.28f;
			Col = ColorRGBA(0.84f + 0.16f * K, 0.98f - 0.56f * K, 1.0f - 0.62f * K, 1.0f);
		}
		Col.a = std::pow(T, 1.35f) * AlphaMul * GlobalAlpha;
		return Col;
	};

	// Precompute smooth mitered normals for clean continuous ribbon joints
	std::vector<vec2> vNormals(Count, vec2(0.0f, -1.0f));
	for(size_t i = 0; i < Count; ++i)
	{
		vec2 Dir(0.0f, 0.0f);
		if(i > 0)
		{
			const vec2 D = m_vFrozenTraj[i].m_Pos - m_vFrozenTraj[i - 1].m_Pos;
			const float L = length(D);
			if(L > 0.5f && L < 200.0f)
				Dir += D / L;
		}
		if(i + 1 < Count)
		{
			const vec2 D = m_vFrozenTraj[i + 1].m_Pos - m_vFrozenTraj[i].m_Pos;
			const float L = length(D);
			if(L > 0.5f && L < 200.0f)
				Dir += D / L;
		}
		const float L = length(Dir);
		if(L > 0.001f)
			vNormals[i] = vec2(-Dir.y, Dir.x) / L;
		else if(i > 0)
			vNormals[i] = vNormals[i - 1];
	}

	// Pass 1: Soft outer additive atmospheric glow ribbon
	Graphics()->TextureClear();
	Graphics()->BlendAdditive();
	Graphics()->QuadsBegin();
	for(size_t i = 1; i < Count; ++i)
	{
		const vec2 A = m_vFrozenTraj[i - 1].m_Pos;
		const vec2 B = m_vFrozenTraj[i].m_Pos;
		const float Len = distance(A, B);
		if(Len < 0.5f || Len > 200.0f)
			continue;
		const float T0 = (float)(i - 1) / (float)(Count - 1);
		const float T1 = (float)i / (float)(Count - 1);
		const float W0 = (2.2f + T0 * 6.5f) * 1.95f;
		const float W1 = (2.2f + T1 * 6.5f) * 1.95f;
		const ColorRGBA C0 = TrajColor(T0, 0.24f);
		const ColorRGBA C1 = TrajColor(T1, 0.24f);
		Graphics()->SetColor4(C0, C0, C1, C1);
		IGraphics::CFreeformItem Quad(
			A.x - vNormals[i - 1].x * W0, A.y - vNormals[i - 1].y * W0,
			A.x + vNormals[i - 1].x * W0, A.y + vNormals[i - 1].y * W0,
			B.x - vNormals[i].x * W1, B.y - vNormals[i].y * W1,
			B.x + vNormals[i].x * W1, B.y + vNormals[i].y * W1);
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	}
	Graphics()->QuadsEnd();

	// Pass 2: Crisp tapered inner ribbon core
	Graphics()->BlendNormal();
	Graphics()->QuadsBegin();
	for(size_t i = 1; i < Count; ++i)
	{
		const vec2 A = m_vFrozenTraj[i - 1].m_Pos;
		const vec2 B = m_vFrozenTraj[i].m_Pos;
		const float Len = distance(A, B);
		if(Len < 0.5f || Len > 200.0f)
			continue;
		const float T0 = (float)(i - 1) / (float)(Count - 1);
		const float T1 = (float)i / (float)(Count - 1);
		const float W0 = 1.1f + T0 * 3.1f;
		const float W1 = 1.1f + T1 * 3.1f;
		const ColorRGBA C0 = TrajColor(T0, 0.88f);
		const ColorRGBA C1 = TrajColor(T1, 0.88f);
		Graphics()->SetColor4(C0, C0, C1, C1);
		IGraphics::CFreeformItem Quad(
			A.x - vNormals[i - 1].x * W0, A.y - vNormals[i - 1].y * W0,
			A.x + vNormals[i - 1].x * W0, A.y + vNormals[i - 1].y * W0,
			B.x - vNormals[i].x * W1, B.y - vNormals[i].y * W1,
			B.x + vNormals[i].x * W1, B.y + vNormals[i].y * W1);
		Graphics()->QuadsDrawFreeform(&Quad, 1);
	}
	Graphics()->QuadsEnd();

	// Pass 3: Luminous tapered last-hook beam + target contact ring
	for(int i = (int)Count - 1; i >= 0; --i)
	{
		if(m_vFrozenTraj[i].m_Hooked)
		{
			const vec2 From = m_vFrozenTraj[i].m_Pos;
			const vec2 To = m_vFrozenTraj[i].m_HookPos;
			const vec2 Diff = To - From;
			const float Len = length(Diff);
			if(Len > 6.0f && Len < 500.0f)
			{
				const vec2 Perp = vec2(-Diff.y, Diff.x) / Len;
				// Outer additive beam halo + crisp core
				Graphics()->TextureClear();
				Graphics()->BlendAdditive();
				Graphics()->QuadsBegin();
				const ColorRGBA HaloA(0.32f, 0.88f, 1.0f, 0.24f * GlobalAlpha);
				const ColorRGBA HaloB(0.55f, 0.96f, 1.0f, 0.36f * GlobalAlpha);
				Graphics()->SetColor4(HaloA, HaloA, HaloB, HaloB);
				IGraphics::CFreeformItem HaloQuad(
					From.x - Perp.x * 4.5f, From.y - Perp.y * 4.5f,
					From.x + Perp.x * 4.5f, From.y + Perp.y * 4.5f,
					To.x - Perp.x * 3.0f, To.y - Perp.y * 3.0f,
					To.x + Perp.x * 3.0f, To.y + Perp.y * 3.0f);
				Graphics()->QuadsDrawFreeform(&HaloQuad, 1);
				const ColorRGBA CoreA(0.52f, 0.94f, 1.0f, 0.65f * GlobalAlpha);
				const ColorRGBA CoreB(0.92f, 0.99f, 1.0f, 0.85f * GlobalAlpha);
				Graphics()->SetColor4(CoreA, CoreA, CoreB, CoreB);
				IGraphics::CFreeformItem CoreQuad(
					From.x - Perp.x * 1.4f, From.y - Perp.y * 1.4f,
					From.x + Perp.x * 1.4f, From.y + Perp.y * 1.4f,
					To.x - Perp.x * 1.0f, To.y - Perp.y * 1.0f,
					To.x + Perp.x * 1.0f, To.y + Perp.y * 1.0f);
				Graphics()->QuadsDrawFreeform(&CoreQuad, 1);
				Graphics()->QuadsEnd();

				if(m_RingTex.IsValid())
				{
					Graphics()->TextureSet(m_RingTex);
					Graphics()->QuadsBegin();
					Graphics()->SetColor(0.48f, 0.94f, 1.0f, 0.82f * GlobalAlpha);
					IGraphics::CQuadItem Ring(To.x, To.y, 18.0f, 18.0f);
					Graphics()->QuadsDraw(&Ring, 1);
					Graphics()->QuadsEnd();
				}
				if(m_GlowTex.IsValid())
				{
					Graphics()->TextureSet(m_GlowTex);
					Graphics()->QuadsBegin();
					Graphics()->SetColor(0.85f, 0.98f, 1.0f, 0.85f * GlobalAlpha);
					IGraphics::CQuadItem Dot(To.x, To.y, 10.0f, 10.0f);
					Graphics()->QuadsDraw(&Dot, 1);
					Graphics()->QuadsEnd();
				}
				Graphics()->BlendNormal();
			}
			break;
		}
	}

	// Pass 4: Jump / air-jump markers (crisp hollow gold ring + warm glowing core)
	if(m_RingTex.IsValid() && m_GlowTex.IsValid())
	{
		Graphics()->BlendAdditive();
		Graphics()->TextureSet(m_RingTex);
		Graphics()->QuadsBegin();
		for(size_t i = 0; i < Count; ++i)
		{
			if(!m_vFrozenTraj[i].m_Jumped)
				continue;
			const vec2 P = m_vFrozenTraj[i].m_Pos;
			Graphics()->SetColor(1.0f, 0.82f, 0.32f, 0.84f * GlobalAlpha);
			IGraphics::CQuadItem Ring(P.x, P.y, 20.0f, 20.0f);
			Graphics()->QuadsDraw(&Ring, 1);
		}
		Graphics()->QuadsEnd();

		Graphics()->TextureSet(m_GlowTex);
		Graphics()->QuadsBegin();
		for(size_t i = 0; i < Count; ++i)
		{
			if(!m_vFrozenTraj[i].m_Jumped)
				continue;
			const vec2 P = m_vFrozenTraj[i].m_Pos;
			Graphics()->SetColor(1.0f, 0.95f, 0.72f, 0.88f * GlobalAlpha);
			IGraphics::CQuadItem Core(P.x, P.y, 11.0f, 11.0f);
			Graphics()->QuadsDraw(&Core, 1);
		}
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}

	// Pass 5: Exact freeze-point impact ring + coral-white bloom marker
	{
		const vec2 EndPos = m_vFrozenTraj.back().m_Pos;
		const float Pulse = 1.0f + 0.14f * std::sin((3.2f - m_FrozenTrajTimer) * 7.5f);
		Graphics()->BlendAdditive();
		if(m_RingTex.IsValid())
		{
			Graphics()->TextureSet(m_RingTex);
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 0.44f, 0.40f, 0.90f * GlobalAlpha);
			IGraphics::CQuadItem Ring(EndPos.x, EndPos.y, 28.0f * Pulse, 28.0f * Pulse);
			Graphics()->QuadsDraw(&Ring, 1);
			Graphics()->QuadsEnd();
		}
		if(m_GlowTex.IsValid())
		{
			Graphics()->TextureSet(m_GlowTex);
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 0.82f, 0.74f, 0.88f * GlobalAlpha);
			IGraphics::CQuadItem Core(EndPos.x, EndPos.y, 18.0f, 18.0f);
			Graphics()->QuadsDraw(&Core, 1);
			Graphics()->QuadsEnd();
		}
		Graphics()->BlendNormal();
	}
}

void CJustClient::RenderWorldFx()
{
	if(Client()->State() != IClient::STATE_ONLINE)
		return;
	if(m_vShockwaves.empty() && m_vSparks.empty())
		return;

	const CScreenRect WorldScreen = Graphics()->MapScreenToWorld(GameClient()->m_Camera.m_Center.x, GameClient()->m_Camera.m_Center.y, 100.0f, 100.0f, 100.0f, 0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	Graphics()->MapScreen(WorldScreen);

	// 1. Soft optical shockwaves & portal vortex rings
	if(!m_vShockwaves.empty() && m_RingTex.IsValid())
	{
		Graphics()->BlendAdditive();
		Graphics()->TextureSet(m_RingTex);
		Graphics()->QuadsBegin();
		for(const auto &Sw : m_vShockwaves)
		{
			const float T = std::clamp(Sw.m_Age / Sw.m_Life, 0.0f, 1.0f);
			const float Inv = 1.0f - T;
			const float Eased = 1.0f - Inv * Inv * Inv;
			const float Radius = Sw.m_StartR + (Sw.m_EndR - Sw.m_StartR) * Eased;
			const float Fade = Inv * Inv;
			Graphics()->SetColor(Sw.m_Color.r, Sw.m_Color.g, Sw.m_Color.b, Sw.m_Color.a * Fade);
			Graphics()->QuadsSetRotation(Sw.m_Rot);
			IGraphics::CQuadItem Quad(Sw.m_Pos.x, Sw.m_Pos.y, Radius * 2.0f, Radius * 2.0f);
			Graphics()->QuadsDraw(&Quad, 1);
			if(Sw.m_Vortex)
			{
				// Secondary counter-rotating subtle elliptical swirl
				Graphics()->SetColor(Sw.m_Color.r, Sw.m_Color.g, Sw.m_Color.b, Sw.m_Color.a * Fade * 0.55f);
				Graphics()->QuadsSetRotation(-Sw.m_Rot * 1.4f);
				IGraphics::CQuadItem Inner(Sw.m_Pos.x, Sw.m_Pos.y, Radius * 1.55f, Radius * 1.10f);
				Graphics()->QuadsDraw(&Inner, 1);
			}
		}
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}

	// 2. Non-additive landing dust puffs
	if(!m_vSparks.empty() && m_GlowTex.IsValid())
	{
		Graphics()->BlendNormal();
		Graphics()->TextureSet(m_GlowTex);
		Graphics()->QuadsBegin();
		for(const auto &Sp : m_vSparks)
		{
			if(Sp.m_Additive)
				continue;
			const float T = std::clamp(Sp.m_Age / Sp.m_Life, 0.0f, 1.0f);
			const float Fade = 1.0f - T;
			const float Sz = Sp.m_Size * (0.8f + T * 0.9f);
			Graphics()->SetColor(Sp.m_Color.r, Sp.m_Color.g, Sp.m_Color.b, Sp.m_Color.a * Fade);
			Graphics()->QuadsSetRotation(0.0f);
			IGraphics::CQuadItem Quad(Sp.m_Pos.x, Sp.m_Pos.y, Sz, Sz);
			Graphics()->QuadsDraw(&Quad, 1);
		}
		Graphics()->QuadsEnd();

		// 3. Additive glowing embers, wall sparks & portal motes
		Graphics()->BlendAdditive();
		Graphics()->TextureSet(m_GlowTex);
		Graphics()->QuadsBegin();
		for(const auto &Sp : m_vSparks)
		{
			if(!Sp.m_Additive)
				continue;
			const float T = std::clamp(Sp.m_Age / Sp.m_Life, 0.0f, 1.0f);
			const float Fade = (1.0f - T) * (1.0f - T * 0.4f);
			const float Sz = Sp.m_Size * (1.0f - T * 0.45f);
			const float Angle = std::atan2(Sp.m_Vel.y, Sp.m_Vel.x);
			const float Streak = std::clamp(length(Sp.m_Vel) / 140.0f, 1.0f, 2.6f);
			Graphics()->SetColor(Sp.m_Color.r, Sp.m_Color.g, Sp.m_Color.b, Sp.m_Color.a * Fade);
			Graphics()->QuadsSetRotation(Angle);
			IGraphics::CQuadItem Quad(Sp.m_Pos.x, Sp.m_Pos.y, Sz * Streak, Sz * 0.72f);
			Graphics()->QuadsDraw(&Quad, 1);
		}
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}
}

// =========================================================================
// #31 Server & Map History (Last 30 Played)
// =========================================================================
void CJustClient::LoadServerHistory()
{
	m_vHistory.clear();
	IOHANDLE File = Storage()->OpenFile(HISTORY_FILE, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
		return;

	char aBuf[16384];
	const unsigned Read = io_read(File, aBuf, sizeof(aBuf) - 1);
	io_close(File);
	aBuf[Read] = '\0';

	char *pLine = aBuf;
	while(pLine && *pLine)
	{
		char *pNext = strchr(pLine, '\n');
		if(pNext)
			*pNext++ = '\0';
		if(char *pCr = strchr(pLine, '\r'))
			*pCr = '\0';

		// Format: addr\tserver\tmap\ttimestamp\tduration
		char *apCols[5] = {};
		char *pCur = pLine;
		for(int c = 0; c < 5 && pCur; ++c)
		{
			apCols[c] = pCur;
			char *pTab = strchr(pCur, '\t');
			if(pTab)
			{
				*pTab = '\0';
				pCur = pTab + 1;
			}
			else
			{
				pCur = nullptr;
			}
		}
		if(apCols[0] && apCols[0][0] != '\0')
		{
			SHistoryEntry E;
			E.m_Addr = apCols[0];
			E.m_ServerName = apCols[1] ? apCols[1] : "";
			E.m_MapName = apCols[2] ? apCols[2] : "";
			E.m_LastPlayed = apCols[3] ? apCols[3] : "";
			E.m_DurationSec = apCols[4] ? str_toint(apCols[4]) : 0;
			m_vHistory.push_back(std::move(E));
			if(m_vHistory.size() >= 30)
				break;
		}
		pLine = pNext;
	}
}

void CJustClient::SaveServerHistory()
{
	IOHANDLE File = Storage()->OpenFile(HISTORY_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
		return;
	auto Sanitize = [](const std::string &In) {
		std::string Out = In;
		for(char &Ch : Out)
		{
			if(Ch == '\t' || Ch == '\n' || Ch == '\r')
				Ch = ' ';
		}
		return Out;
	};
	for(const auto &E : m_vHistory)
	{
		char aLine[512];
		str_format(aLine, sizeof(aLine), "%s\t%s\t%s\t%s\t%d\n",
			Sanitize(E.m_Addr).c_str(),
			Sanitize(E.m_ServerName).c_str(),
			Sanitize(E.m_MapName).c_str(),
			Sanitize(E.m_LastPlayed).c_str(),
			E.m_DurationSec);
		io_write(File, aLine, str_length(aLine));
	}
	io_close(File);
}

void CJustClient::FlushActiveHistoryDuration()
{
	if(m_HistorySessionStart <= 0 || m_HistoryActiveAddr.empty())
		return;
	const int Elapsed = (int)((time_get() - m_HistorySessionStart) / time_freq());
	m_HistorySessionStart = 0;
	if(Elapsed <= 0)
		return;
	for(auto &E : m_vHistory)
	{
		if(E.m_Addr == m_HistoryActiveAddr && E.m_MapName == m_HistoryActiveMap)
		{
			E.m_DurationSec += Elapsed;
			break;
		}
	}
	SaveServerHistory();
}

void CJustClient::RecordServerHistory(const char *pAddr, const char *pServerName, const char *pMapName)
{
	if(!pAddr || !pAddr[0])
		return;
	const std::string Addr = pAddr;
	const std::string Map = pMapName ? pMapName : "";
	const std::string Name = (pServerName && pServerName[0]) ? pServerName : pAddr;

	if(m_HistoryActiveAddr == Addr && m_HistoryActiveMap == Map && m_HistorySessionStart > 0)
	{
		// Update server name if it arrived late
		if(!m_vHistory.empty() && m_vHistory[0].m_Addr == Addr && m_vHistory[0].m_MapName == Map && m_vHistory[0].m_ServerName == Addr && Name != Addr)
		{
			m_vHistory[0].m_ServerName = Name;
			SaveServerHistory();
		}
		return;
	}

	FlushActiveHistoryDuration();

	char aTime[32];
	str_timestamp_format(aTime, sizeof(aTime), "%Y-%m-%d %H:%M");

	int PrevDur = 0;
	for(size_t i = 0; i < m_vHistory.size(); ++i)
	{
		if(m_vHistory[i].m_Addr == Addr && m_vHistory[i].m_MapName == Map)
		{
			PrevDur = m_vHistory[i].m_DurationSec;
			m_vHistory.erase(m_vHistory.begin() + i);
			break;
		}
	}

	SHistoryEntry Entry;
	Entry.m_Addr = Addr;
	Entry.m_ServerName = Name;
	Entry.m_MapName = Map;
	Entry.m_LastPlayed = aTime;
	Entry.m_DurationSec = PrevDur;
	m_vHistory.insert(m_vHistory.begin(), std::move(Entry));
	if(m_vHistory.size() > 30)
		m_vHistory.resize(30);

	m_HistoryActiveAddr = Addr;
	m_HistoryActiveMap = Map;
	m_HistorySessionStart = time_get();
	SaveServerHistory();
}

void CJustClient::ClearServerHistory()
{
	m_vHistory.clear();
	m_HistorySessionStart = 0;
	m_HistoryActiveAddr.clear();
	m_HistoryActiveMap.clear();
	SaveServerHistory();
}

// =========================================================================
// #39 Clipboard IP Connect Banner (DDNet Native Theme)
// =========================================================================
static bool ExtractServerAddressFromClipboard(const char *pRaw, char *pOut, size_t OutSize)
{
	if(!pRaw || !pRaw[0])
		return false;

	const char *p = str_utf8_skip_whitespaces(pRaw);
	if(!p || !*p)
		return false;

	char aBuf[128];
	str_copy(aBuf, p, sizeof(aBuf));
	// Stop at first newline or whitespace
	for(char *c = aBuf; *c; ++c)
	{
		if(*c == '\r' || *c == '\n' || *c == ' ' || *c == '\t')
		{
			*c = '\0';
			break;
		}
	}

	const char *pAddr = aBuf;
	if(str_startswith_nocase(pAddr, "ddnet://"))
		pAddr += 8;
	else if(str_startswith_nocase(pAddr, "tw-0.6+udp://"))
		pAddr += 13;
	else if(str_startswith_nocase(pAddr, "tw-0.7+udp://"))
		pAddr += 13;

	const char *pColon = strrchr(pAddr, ':');
	if(!pColon || pColon == pAddr || !pColon[1])
		return false;

	// Verify port is numeric 1..65535
	int Port = 0;
	for(const char *d = pColon + 1; *d; ++d)
	{
		if(*d < '0' || *d > '9')
			return false;
		Port = Port * 10 + (*d - '0');
		if(Port > 65535)
			return false;
	}
	if(Port < 1024 || Port > 65535)
		return false;

	// Verify host has at least one dot and only valid hostname/IP chars
	bool HasDot = false;
	for(const char *h = pAddr; h < pColon; ++h)
	{
		const char ch = *h;
		if(ch == '.')
			HasDot = true;
		else if(!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '[' || ch == ']' || ch == ':'))
			return false;
	}
	if(!HasDot)
		return false;

	str_copy(pOut, pAddr, OutSize);
	return true;
}

void CJustClient::UpdateClipboardConnect()
{
	if(!g_Config.m_JcClipboardConnect || !GameClient()->m_Menus.IsActive())
		return;
	const int64_t Now = time_get();
	if(Now < m_NextClipboardPoll)
		return;
	m_NextClipboardPoll = Now + (time_freq() * 6) / 10;

	const std::string ClipText = Input()->GetClipboardText();
	char aExtracted[128];
	if(!ExtractServerAddressFromClipboard(ClipText.c_str(), aExtracted, sizeof(aExtracted)))
	{
		m_ClipboardAddr.clear();
		return;
	}

	if(m_DismissedClipboard == aExtracted)
		return;
	if(Client()->State() == IClient::STATE_ONLINE && str_comp_nocase(Client()->ConnectAddressString(), aExtracted) == 0)
		return;

	m_ClipboardAddr = aExtracted;
}

void CJustClient::RenderClipboardBanner()
{
	if(!g_Config.m_JcClipboardConnect || m_ClipboardAddr.empty() || !GameClient()->m_Menus.IsActive())
		return;

	const CUIRect *pScreen = Ui()->Screen();
	const float W = 400.0f;
	const float H = 34.0f;
	const float BottomOffset = m_CrashRestoreAvailable ? 54.0f : 12.0f;
	CUIRect Box = {(pScreen->w - W) * 0.5f, pScreen->h - H - BottomOffset, W, H};

	// 100% DDNet default theme panel + buttons
	BestClientUiTheme::DrawUiMainPanel(&Box, ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), false, IGraphics::CORNER_ALL, 6.0f);
	Box.Margin(6.0f, &Box);

	CUIRect TextRect, BtnConnect, BtnDismiss;
	Box.VSplitRight(64.0f, &Box, &BtnDismiss);
	Box.VSplitRight(5.0f, &Box, nullptr);
	Box.VSplitRight(76.0f, &TextRect, &BtnConnect);
	TextRect.VSplitRight(6.0f, &TextRect, nullptr);

	char aLabel[160];
	str_format(aLabel, sizeof(aLabel), "Clipboard server: %s", m_ClipboardAddr.c_str());
	SLabelProperties Props;
	Props.m_MaxWidth = TextRect.w;
	Props.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&TextRect, aLabel, 11.5f, TEXTALIGN_ML, Props);

	static CButtonContainer s_ClipConnBtn, s_ClipDismissBtn;
	if(GameClient()->m_Menus.DoButton_Menu(&s_ClipConnBtn, Localize("Connect"), 0, &BtnConnect))
	{
		const std::string Target = m_ClipboardAddr;
		m_DismissedClipboard = Target;
		m_ClipboardAddr.clear();
		Client()->Connect(Target.c_str());
	}
	if(GameClient()->m_Menus.DoButton_Menu(&s_ClipDismissBtn, Localize("Close"), 0, &BtnDismiss))
	{
		m_DismissedClipboard = m_ClipboardAddr;
		m_ClipboardAddr.clear();
	}
}

// =========================================================================
// #40 Unlimited Custom Favorite Server Folders (Create / Rename / Delete)
// =========================================================================
void CJustClient::LoadServerTags()
{
	m_vFavFolders.clear();
	m_ServerFolderMap.clear();
	IOHANDLE File = Storage()->OpenFile(SERVER_TAGS_FILE, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
	{
		// Clean starter folders on fresh install (user can rename, delete, or create unlimited folders)
		m_vFavFolders = {"KoG", "Practice"};
		return;
	}
	char aBuf[16384];
	const unsigned Read = io_read(File, aBuf, sizeof(aBuf) - 1);
	io_close(File);
	aBuf[Read] = '\0';

	bool HasNewFormat = false;
	char *pLine = aBuf;
	while(pLine && *pLine)
	{
		char *pNext = strchr(pLine, '\n');
		if(pNext)
			*pNext++ = '\0';
		if(char *pCr = strchr(pLine, '\r'))
			*pCr = '\0';

		if(pLine[0] == 'F' && pLine[1] == '\t' && pLine[2] != '\0')
		{
			HasNewFormat = true;
			std::string Name = pLine + 2;
			if(std::find(m_vFavFolders.begin(), m_vFavFolders.end(), Name) == m_vFavFolders.end())
				m_vFavFolders.push_back(std::move(Name));
		}
		else if(pLine[0] == 'S' && pLine[1] == '\t')
		{
			HasNewFormat = true;
			char *pAddr = pLine + 2;
			if(char *pTab = strchr(pAddr, '\t'))
			{
				*pTab = '\0';
				const char *pFolder = pTab + 1;
				if(pAddr[0] != '\0' && pFolder[0] != '\0')
				{
					m_ServerFolderMap[pAddr] = pFolder;
					if(std::find(m_vFavFolders.begin(), m_vFavFolders.end(), std::string(pFolder)) == m_vFavFolders.end())
						m_vFavFolders.emplace_back(pFolder);
				}
			}
		}
		else if(!HasNewFormat)
		{
			// Legacy numeric tag migration
			if(char *pTab = strchr(pLine, '\t'))
			{
				*pTab = '\0';
				const int Tag = str_toint(pTab + 1);
				static const char *s_apLegacy[] = {"", "KoG", "Practice", "Friends", "Custom"};
				if(pLine[0] != '\0' && Tag >= 1 && Tag <= 4)
				{
					const std::string Folder = s_apLegacy[Tag];
					m_ServerFolderMap[pLine] = Folder;
					if(std::find(m_vFavFolders.begin(), m_vFavFolders.end(), Folder) == m_vFavFolders.end())
						m_vFavFolders.push_back(Folder);
				}
			}
		}
		pLine = pNext;
	}

	if(m_vFavFolders.empty())
		m_vFavFolders = {"KoG", "Practice"};
}

void CJustClient::SaveServerTags()
{
	IOHANDLE File = Storage()->OpenFile(SERVER_TAGS_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
		return;
	auto Sanitize = [](const std::string &In) {
		std::string Out = In;
		for(char &Ch : Out)
		{
			if(Ch == '\t' || Ch == '\n' || Ch == '\r')
				Ch = ' ';
		}
		return Out;
	};
	for(const auto &Folder : m_vFavFolders)
	{
		char aLine[256];
		str_format(aLine, sizeof(aLine), "F\t%s\n", Sanitize(Folder).c_str());
		io_write(File, aLine, str_length(aLine));
	}
	for(const auto &Pair : m_ServerFolderMap)
	{
		char aLine[320];
		str_format(aLine, sizeof(aLine), "S\t%s\t%s\n", Sanitize(Pair.first).c_str(), Sanitize(Pair.second).c_str());
		io_write(File, aLine, str_length(aLine));
	}
	io_close(File);
}

void CJustClient::SetActiveFavFolderIndex(int Index)
{
	m_FavFolderFilter = std::clamp(Index, 0, (int)m_vFavFolders.size());
}

bool CJustClient::CreateFavFolder(const char *pName)
{
	if(!pName)
		return false;
	char aClean[48];
	str_copy(aClean, str_utf8_skip_whitespaces(pName), sizeof(aClean));
	str_utf8_trim_right(aClean);
	if(aClean[0] == '\0')
		return false;
	for(const auto &Existing : m_vFavFolders)
	{
		if(str_comp_nocase(Existing.c_str(), aClean) == 0)
			return false;
	}
	m_vFavFolders.emplace_back(aClean);
	m_FavFolderFilter = (int)m_vFavFolders.size();
	SaveServerTags();
	return true;
}

bool CJustClient::RenameFavFolder(int FolderIdx, const char *pNewName)
{
	if(FolderIdx < 0 || FolderIdx >= (int)m_vFavFolders.size() || !pNewName)
		return false;
	char aClean[48];
	str_copy(aClean, str_utf8_skip_whitespaces(pNewName), sizeof(aClean));
	str_utf8_trim_right(aClean);
	if(aClean[0] == '\0')
		return false;
	for(int i = 0; i < (int)m_vFavFolders.size(); ++i)
	{
		if(i != FolderIdx && str_comp_nocase(m_vFavFolders[i].c_str(), aClean) == 0)
			return false;
	}
	const std::string OldName = m_vFavFolders[FolderIdx];
	m_vFavFolders[FolderIdx] = aClean;
	for(auto &Pair : m_ServerFolderMap)
	{
		if(Pair.second == OldName)
			Pair.second = aClean;
	}
	SaveServerTags();
	return true;
}

void CJustClient::DeleteFavFolder(int FolderIdx)
{
	if(FolderIdx < 0 || FolderIdx >= (int)m_vFavFolders.size())
		return;
	const std::string Removed = m_vFavFolders[FolderIdx];
	m_vFavFolders.erase(m_vFavFolders.begin() + FolderIdx);
	for(auto It = m_ServerFolderMap.begin(); It != m_ServerFolderMap.end();)
	{
		if(It->second == Removed)
			It = m_ServerFolderMap.erase(It);
		else
			++It;
	}
	if(m_FavFolderFilter > (int)m_vFavFolders.size())
		m_FavFolderFilter = 0;
	else if(m_FavFolderFilter == FolderIdx + 1)
		m_FavFolderFilter = 0;
	SaveServerTags();
}

const char *CJustClient::GetServerFolder(const char *pAddr) const
{
	if(!pAddr || !pAddr[0])
		return "";
	const auto It = m_ServerFolderMap.find(pAddr);
	return It != m_ServerFolderMap.end() ? It->second.c_str() : "";
}

void CJustClient::SetServerFolder(const char *pAddr, const char *pFolder)
{
	if(!pAddr || !pAddr[0])
		return;
	if(!pFolder || !pFolder[0])
		m_ServerFolderMap.erase(pAddr);
	else
		m_ServerFolderMap[pAddr] = pFolder;
	SaveServerTags();
}

void CJustClient::CycleServerFolder(const char *pAddr)
{
	if(!pAddr || !pAddr[0] || m_vFavFolders.empty())
		return;
	const std::string Cur = GetServerFolder(pAddr);
	if(Cur.empty())
	{
		SetServerFolder(pAddr, m_vFavFolders[0].c_str());
		return;
	}
	for(size_t i = 0; i < m_vFavFolders.size(); ++i)
	{
		if(m_vFavFolders[i] == Cur)
		{
			if(i + 1 < m_vFavFolders.size())
				SetServerFolder(pAddr, m_vFavFolders[i + 1].c_str());
			else
				SetServerFolder(pAddr, "");
			return;
		}
	}
	SetServerFolder(pAddr, m_vFavFolders[0].c_str());
}

// =========================================================================
// #41 Mentions & Whispers Inbox + Pinned Anti-Spam Overlay Above Chat
// =========================================================================
void CJustClient::AddInboxMessage(const char *pAuthor, const char *pMessage, bool IsWhisper)
{
	if((!g_Config.m_JcMentionsInbox && !g_Config.m_JcMentionsPin) || !pMessage || !pMessage[0])
		return;
	char aTime[16];
	str_timestamp_format(aTime, sizeof(aTime), "%H:%M:%S");

	SInboxEntry Entry;
	Entry.m_Time = aTime;
	Entry.m_Author = (pAuthor && pAuthor[0]) ? pAuthor : "Server";
	Entry.m_Message = pMessage;
	Entry.m_Server = Client()->ServerInfo().m_aName;
	Entry.m_IsWhisper = IsWhisper;
	Entry.m_CreatedTime = time_get();

	m_vInbox.insert(m_vInbox.begin(), std::move(Entry));
	if(m_vInbox.size() > 80)
		m_vInbox.resize(80);
	m_UnreadInbox++;
}

void CJustClient::ClearInbox()
{
	m_vInbox.clear();
	m_UnreadInbox = 0;
}

void CJustClient::RenderPinnedMentions()
{
	if(!g_Config.m_JcMentionsPin || Client()->State() != IClient::STATE_ONLINE || m_vInbox.empty())
		return;
	if(GameClient()->m_Menus.IsActive())
		return;

	const int64_t Now = time_get();
	const float Freq = (float)time_freq();
	const float MaxSec = (float)std::clamp(g_Config.m_JcMentionsPinSec, 3, 60);

	struct SPinnedItem
	{
		const SInboxEntry *m_pEntry;
		float m_Alpha;
		int m_RemainingSec;
	};
	// Collect up to 4 active pinned mentions/whispers (newest at bottom, right above chat)
	std::vector<SPinnedItem> vActive;
	for(const auto &Entry : m_vInbox)
	{
		if(Entry.m_CreatedTime <= 0)
			continue;
		const float AgeSec = (float)(Now - Entry.m_CreatedTime) / Freq;
		if(AgeSec >= MaxSec)
			continue;
		const float Remaining = MaxSec - AgeSec;
		const float Alpha = std::clamp(Remaining / 1.5f, 0.0f, 1.0f);
		vActive.push_back({&Entry, Alpha, std::max(1, (int)std::ceil(Remaining))});
		if(vActive.size() >= 4)
			break;
	}
	if(vActive.empty())
		return;

	// Ui()->Screen() is 600px tall in DDNet; chat sits on the bottom-left (~y=280..540) and weapon HUD is top-left (~y=0..125)
	const CUIRect *pScreen = Ui()->Screen();
	const float BoxW = std::min(360.0f, pScreen->w * 0.42f);
	const float RowH = 22.0f;
	const float Gap = 3.0f;
	const float X = 14.0f;
	float BottomY = pScreen->h * 0.46f;

	for(const auto &Item : vActive)
	{
		const SInboxEntry &E = *Item.m_pEntry;
		const float Alpha = Item.m_Alpha;

		CUIRect Outer = {X, BottomY - RowH, BoxW, RowH};
		BottomY -= (RowH + Gap);

		// DDNet default theme translucent dark pill with subtle 1px border & whisper/mention accent bar
		Outer.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f * Alpha), IGraphics::CORNER_ALL, 5.0f);
		CUIRect Row;
		Outer.Margin(1.0f, &Row);
		Row.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.66f * Alpha), IGraphics::CORNER_ALL, 4.0f);

		CUIRect Accent;
		Row.VSplitLeft(3.5f, &Accent, &Row);
		const ColorRGBA AccentCol = E.m_IsWhisper ? ColorRGBA(0.95f, 0.44f, 0.44f, 0.94f * Alpha) : ColorRGBA(0.98f, 0.80f, 0.34f, 0.94f * Alpha);
		Accent.Draw(AccentCol, IGraphics::CORNER_L, 4.0f);

		Row.VMargin(6.0f, &Row);
		CUIRect TextRect, TimeRect;
		Row.VSplitRight(28.0f, &TextRect, &TimeRect);
		TextRect.VSplitRight(4.0f, &TextRect, nullptr);

		char aLine[240];
		str_format(aLine, sizeof(aLine), "%s %s: %s", E.m_IsWhisper ? "[PM]" : "[@]", E.m_Author.c_str(), E.m_Message.c_str());

		SLabelProperties Props;
		Props.SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f * Alpha));
		Props.m_MaxWidth = TextRect.w;
		Props.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&TextRect, aLine, 11.5f, TEXTALIGN_ML, Props);

		char aSec[16];
		str_format(aSec, sizeof(aSec), "%ds", Item.m_RemainingSec);
		SLabelProperties TimeProps;
		TimeProps.SetColor(ColorRGBA(0.75f, 0.78f, 0.82f, 0.88f * Alpha));
		Ui()->DoLabel(&TimeRect, aSec, 9.5f, TEXTALIGN_MR, TimeProps);
	}
}
