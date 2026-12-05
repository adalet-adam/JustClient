#include "justclient.h"

#include <base/io.h>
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
	LoadPlayerNotes();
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
		g_Config.m_UiSettingsPage = CMenus::SETTINGS_JUSTCLIENT;
		pSelf->GameClient()->m_Menus.SetJustClientSettingsTab(pResult->GetInteger(0));
		pSelf->GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_SETTINGS);
		pSelf->GameClient()->m_Menus.SetActive(true);
	}, this, "Open JustClient settings sub-tab (0..3)");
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
		}
	}
}

void CJustClient::OnStateChange(int NewState, int OldState)
{
	if(NewState == IClient::STATE_ONLINE)
	{
		m_CrashRestoreAvailable = false;
		const CServerInfo &Info = Client()->ServerInfo();
		WriteSessionLock(Client()->ConnectAddressString(), Info.m_aName, GameClient()->Map()->BaseName());
	}
	else if(NewState == IClient::STATE_OFFLINE && OldState == IClient::STATE_ONLINE)
	{
		ClearSessionLock();
	}
}

void CJustClient::OnShutdown()
{
	// Clean exit: remove crash lock so next launch does NOT trigger crash restore banner.
	ClearSessionLock();
	SavePlayerNotes();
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
	UpdateAutoJoin();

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
		}
		m_WasFrozenNormal = IsFrozen;

		// Max speed tracking (tiles/s: vel is px/tick, 50 ticks/s, 32 px/tile)
		const float SpeedTiles = length(ClientData.m_Predicted.m_Vel) * (50.0f / 32.0f);
		if(SpeedTiles > m_Session.m_MaxSpeedTilesPerSec && SpeedTiles < 250.0f)
			m_Session.m_MaxSpeedTilesPerSec = SpeedTiles;

		// Race finish tracking
		const bool RaceFinished = ClientData.m_FinishTimeSeconds > 0 || ClientData.m_FinishTimeMillis > 0;
		if(RaceFinished && !m_PrevRaceFinished)
			m_Session.m_Finishes++;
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

void CJustClient::RenderWorldAndHud()
{
	// Called right BEFORE CMenus::OnRender() so Freeze Heatmap, Lag Detector & Session HUD stay BEHIND menus/settings!
	RenderFreezeHeatmap();
	Ui()->MapScreen();
	RenderLagDetector();
	RenderSessionHud();
}

void CJustClient::RenderMenuOverlays()
{
	// Called INSIDE CMenus::OnRender() BEFORE Ui()->FinishCheck() so every button (Cancel, Open Folder, Close, Reconnect, Palette) clicks 100% reliably!
	Ui()->MapScreen();
	RenderAutoJoinBanner();
	RenderCrashRestoreBanner();
	RenderToast();
	RenderCommandPalette();

	if(m_PaletteOpen || m_AutoJoinActive || m_Toast.m_Active || m_CrashRestoreAvailable)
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
