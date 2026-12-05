#ifndef GAME_CLIENT_COMPONENTS_JUSTCLIENT_JUSTCLIENT_H
#define GAME_CLIENT_COMPONENTS_JUSTCLIENT_JUSTCLIENT_H

#include <base/vmath.h>
#include <engine/console.h>
#include <engine/graphics.h>
#include <engine/input.h>
#include <game/client/component.h>
#include <game/client/lineinput.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class CJustClient : public CComponent
{
public:
	struct SSessionStats
	{
		double m_PlayTimeSec = 0.0;
		int m_Finishes = 0;
		int m_Freezes = 0;
		int m_Unfreezes = 0;
		float m_MaxSpeedTilesPerSec = 0.0f;
		float m_AvgPingMs = 0.0f;
		int m_MapsPlayed = 0;
	};

	struct SClipEntry
	{
		std::string m_Name;
		std::string m_DemoRelPath;
		std::string m_ThumbRelPath;
		bool m_HasThumb = false;
		bool m_ThumbTried = false;
		IGraphics::CTextureHandle m_ThumbTex;
	};

	struct SHeatPoint
	{
		vec2 m_Pos = vec2(0.0f, 0.0f);
		int m_Count = 1;
	};

	struct SToast
	{
		bool m_Active = false;
		std::string m_Title;
		std::string m_Subtitle;
		std::string m_FolderPath;
		bool m_AskOpenFolder = false;
		int64_t m_ExpireTime = 0;
	};

	int Sizeof() const override { return sizeof(*this); }

	void OnInit() override;
	void OnConsoleInit() override;
	void OnReset() override;
	void OnMapLoad() override;
	void OnStateChange(int NewState, int OldState) override;
	void OnNewSnapshot() override;
	void OnUpdate() override;
	void OnRender() override;
	void RenderWorldAndHud();
	void RenderMenuOverlays();
	bool OnCursorMove(float x, float y, IInput::ECursorType CursorType) override;
	bool OnInput(const IInput::CEvent &Event) override;
	void OnShutdown() override;

	// Instant Clip / Medal Alternative
	void SaveClip(bool ExportGif = false);
	void OpenClipsFolder();
	void RefreshClipList();
	const std::vector<SClipEntry> &Clips() const { return m_vClips; }
	IGraphics::CTextureHandle GetClipThumbnail(size_t Index);

	// Auto-Join / Slot Sniper
	void StartAutoJoin(const char *pAddr, const char *pServerName);
	void CancelAutoJoin();
	bool IsAutoJoinActive() const { return m_AutoJoinActive; }
	const std::string &AutoJoinServerName() const { return m_AutoJoinName; }
	const std::string &AutoJoinAddr() const { return m_AutoJoinAddr; }

	// Freeze Heatmap
	void ClearHeatmap();
	int HeatmapPointCount() const { return (int)m_vHeatPoints.size(); }

	// Session Stats
	const SSessionStats &SessionStats() const { return m_Session; }
	void ResetSessionStats();

	// Player / Friend Notes
	const char *GetPlayerNote(const char *pName) const;
	void SetPlayerNote(const char *pName, const char *pNote);
	void RemovePlayerNote(const char *pName);
	const std::unordered_map<std::string, std::string> &PlayerNotes() const { return m_PlayerNotes; }

	// Command Palette (Ctrl+K)
	void TogglePalette();
	bool IsPaletteOpen() const { return m_PaletteOpen; }

	// Crash-Only Session Restore
	bool HasCrashRestore() const { return m_CrashRestoreAvailable; }
	void ReconnectCrashServer();
	void DismissCrashRestore();

	// Toast helper
	void ShowToast(const char *pTitle, const char *pSubtitle, const char *pFolderPath = nullptr, bool AskOpenFolder = false, float DurationSec = 7.0f);

private:
	// Console callbacks
	static void ConSaveClip(IConsole::IResult *pResult, void *pUserData);
	static void ConSaveClipGif(IConsole::IResult *pResult, void *pUserData);
	static void ConOpenClips(IConsole::IResult *pResult, void *pUserData);
	static void ConAutoJoin(IConsole::IResult *pResult, void *pUserData);
	static void ConAutoJoinCancel(IConsole::IResult *pResult, void *pUserData);
	static void ConHeatmapClear(IConsole::IResult *pResult, void *pUserData);
	static void ConNote(IConsole::IResult *pResult, void *pUserData);
	static void ConPalette(IConsole::IResult *pResult, void *pUserData);

	// Sub-renderers
	void RenderFreezeHeatmap();
	void RenderHdrPass();
	void RenderLagDetector();
	void RenderAutoJoinBanner();
	void RenderSessionHud();
	void RenderCrashRestoreBanner();
	void RenderToast();
	void RenderCommandPalette();

	// Persistence helpers
	void LoadPlayerNotes();
	void SavePlayerNotes();
	void WriteSessionLock(const char *pAddr, const char *pServerName, const char *pMapName);
	void ClearSessionLock();
	void CheckCrashLockOnStartup();
	void UpdateLagMetrics();
	void UpdateFreezeAndSession();
	void UpdateAutoJoin();

	// Lag detector state
	int64_t m_LastSnapTime = 0;
	int m_LastSnapGameTick = -1;
	float m_AvgPing = 0.0f;
	float m_PingJitter = 0.0f;
	int64_t m_LagBadgeExpire = 0;
	std::string m_LagBadgeText;
	ColorRGBA m_LagBadgeColor = ColorRGBA(0.95f, 0.35f, 0.25f, 0.92f);

	// Freeze heatmap state
	std::string m_HeatmapMapName;
	std::vector<SHeatPoint> m_vHeatPoints;
	bool m_WasFrozenNormal = false;
	bool m_WasFrozenPractice = false;

	// Session stats state
	SSessionStats m_Session;
	int64_t m_LastSessionUpdate = 0;
	std::vector<std::string> m_vVisitedMaps;
	bool m_PrevRaceFinished = false;

	// Auto-Join state
	bool m_AutoJoinActive = false;
	std::string m_AutoJoinAddr;
	std::string m_AutoJoinName;
	int m_AutoJoinLastPlayers = 0;
	int m_AutoJoinLastMax = 0;
	int64_t m_AutoJoinNextPoll = 0;

	// Clips & Thumbnails
	std::vector<SClipEntry> m_vClips;
	bool m_ClipsLoaded = false;
	int64_t m_PendingClipRefreshTime = 0;
	std::atomic<bool> m_GifExportReady{false};
	std::string m_GifExportPendingPath;
	std::string m_GifExportPendingFolder;

	// Player Notes
	std::unordered_map<std::string, std::string> m_PlayerNotes;

	// Crash-Only Restore
	bool m_CrashRestoreAvailable = false;
	std::string m_CrashAddr;
	std::string m_CrashServerName;
	std::string m_CrashMapName;

	// Toast
	SToast m_Toast;

	// Command Palette (Ctrl+K)
	bool m_PaletteOpen = false;
	CLineInputBuffered<128> m_PaletteInput;
	int m_PaletteSelected = 0;
	int m_PaletteScrollDelta = 0;
};

#endif
