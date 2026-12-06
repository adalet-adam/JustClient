#ifndef GAME_CLIENT_COMPONENTS_JUSTCLIENT_JUSTCLIENT_H
#define GAME_CLIENT_COMPONENTS_JUSTCLIENT_JUSTCLIENT_H

#include <base/vmath.h>
#include <engine/console.h>
#include <engine/graphics.h>
#include <engine/input.h>
#include <engine/map.h>
#include <engine/shared/protocol.h>
#include <game/client/component.h>
#include <game/client/components/binds.h>
#include <game/client/lineinput.h>
#include <game/client/ui_rect.h>
#include <generated/protocol7.h>

#include <atomic>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class CAnimState;
class CTeeRenderInfo;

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

	struct SHistoryEntry
	{
		std::string m_Addr;
		std::string m_ServerName;
		std::string m_MapName;
		std::string m_LastPlayed;
		int m_DurationSec = 0;
	};

	struct SInboxEntry
	{
		std::string m_Time;
		std::string m_Author;
		std::string m_Message;
		std::string m_Server;
		bool m_IsWhisper = false;
		int64_t m_CreatedTime = 0;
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
	void RenderWorldEffects();
	void RenderHudOverlays();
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

	// KoG Auto-Login
	CBindSlot ParseKogLoginBind() const;

	// Visual FX (#1, #11, #13, #14, #18, #19)
	struct SSpeedPullRenderState
	{
		bool m_Active = false;
		vec2 m_Forward = vec2(1.0f, 0.0f);
		float m_Intensity = 0.0f;
		float m_StretchPx = 0.0f;
	};
	void BeginSpeedPullRender(int ClientId, vec2 Position, vec2 Vel, bool Local);
	void EndSpeedPullRender() { m_ActiveSpeedPull.m_Active = false; }
	const SSpeedPullRenderState &ActiveSpeedPull() const { return m_ActiveSpeedPull; }
	void OnExplosionFx(vec2 Pos, float Alpha);
	void OnHammerHitFx(vec2 Pos, float Alpha);
	void AddBloomPoint(vec2 Pos, float Radius, ColorRGBA Color, float CoreAlpha, float HaloAlpha);
	void AddBloomBeam(vec2 From, vec2 To, float CoreHalfW, float HaloHalfW, ColorRGBA Color, float CoreAlpha, float HaloAlpha);
	void AddCameraShake(float Strength, vec2 WorldPos, float MaxDist = 900.0f);
	void ApplyCameraShake(vec2 &Center);

	// Server & Map History (#31) + Browser Tab
	const std::vector<SHistoryEntry> &ServerHistory() const { return m_vHistory; }
	void ClearServerHistory();
	bool IsRecentServersTabOpen() const { return m_RecentServersTabOpen; }
	void SetRecentServersTabOpen(bool Open) { m_RecentServersTabOpen = Open; }

	// Custom Favorite Server Folders (#40)
	const std::vector<std::string> &FavFolders() const { return m_vFavFolders; }
	int ActiveFavFolderIndex() const { return m_FavFolderFilter; } // 0 = All, 1..N = m_vFavFolders[i-1]
	void SetActiveFavFolderIndex(int Index);
	bool CreateFavFolder(const char *pName);
	bool RenameFavFolder(int FolderIdx, const char *pNewName);
	void DeleteFavFolder(int FolderIdx);
	const char *GetServerFolder(const char *pAddr) const;
	void SetServerFolder(const char *pAddr, const char *pFolder);
	void CycleServerFolder(const char *pAddr);

	// Mentions & Whispers Inbox + Pinned Overlay (#41)
	void AddInboxMessage(const char *pAuthor, const char *pMessage, bool IsWhisper);
	const std::vector<SInboxEntry> &InboxMessages() const { return m_vInbox; }
	int UnreadInboxCount() const { return m_UnreadInbox; }
	void MarkInboxRead() { m_UnreadInbox = 0; }
	void ClearInbox();

	// Interactive Main Menu Friend Lobby Map
	void RenderMenuFriendLobbyWorld(const CUIRect &FullScreen, const CUIRect &ArenaRect);
	void RenderMenuFriendLobbyOverlay(const CUIRect &MainView);

private:
	struct STrajSample
	{
		vec2 m_Pos = vec2(0.0f, 0.0f);
		bool m_Jumped = false;
		bool m_Hooked = false;
		vec2 m_HookPos = vec2(0.0f, 0.0f);
	};

	struct SSpeedPullState
	{
		bool m_Init = false;
		vec2 m_LagPos = vec2(0.0f, 0.0f);
		vec2 m_PrevVel = vec2(0.0f, 0.0f);
		vec2 m_SmoothDir = vec2(1.0f, 0.0f);
		float m_PullIntensity = 0.0f;
		int64_t m_LastTime = 0;
	};

	struct SShockwave
	{
		vec2 m_Pos = vec2(0.0f, 0.0f);
		float m_Age = 0.0f;
		float m_Life = 0.35f;
		float m_StartR = 8.0f;
		float m_EndR = 72.0f;
		ColorRGBA m_Color = ColorRGBA(1.0f, 1.0f, 1.0f, 0.8f);
		bool m_Vortex = false;
		float m_Rot = 0.0f;
	};

	struct SSpark
	{
		vec2 m_Pos = vec2(0.0f, 0.0f);
		vec2 m_Vel = vec2(0.0f, 0.0f);
		float m_Age = 0.0f;
		float m_Life = 0.45f;
		float m_Size = 6.0f;
		ColorRGBA m_Color = ColorRGBA(1.0f, 0.9f, 0.7f, 0.9f);
		float m_Gravity = 420.0f;
		bool m_Additive = true;
	};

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
	void RenderFreezeTrajectory();
	void RenderWorldFx();
	void RenderBloomPass();
	void RenderHdrPass();
	void RenderLagDetector();
	void RenderAutoJoinBanner();
	void RenderClipboardBanner();
	void RenderPinnedMentions();
	void RenderSessionHud();
	void RenderCrashRestoreBanner();
	void RenderToast();
	void RenderCommandPalette();

	// Helpers
	void InitFxTextures();
	void SpawnShockwave(vec2 Pos, float StartR, float EndR, float Life, ColorRGBA Color, bool Vortex = false);
	void SpawnSparks(vec2 Pos, int Count, float MinSpeed, float MaxSpeed, float Size, float Life, ColorRGBA Color, float Gravity = 420.0f, bool Additive = true, vec2 BaseVel = vec2(0.0f, 0.0f));
	void SpawnPortalVortex(vec2 Pos, ColorRGBA Color);
	void UpdateWorldFx();
	void LoadPlayerNotes();
	void SavePlayerNotes();
	void LoadServerHistory();
	void SaveServerHistory();
	void RecordServerHistory(const char *pAddr, const char *pServerName, const char *pMapName);
	void FlushActiveHistoryDuration();
	void LoadServerTags();
	void SaveServerTags();
	void UpdateClipboardConnect();
	void WriteSessionLock(const char *pAddr, const char *pServerName, const char *pMapName);
	void ClearSessionLock();
	void CheckCrashLockOnStartup();
	void UpdateLagMetrics();
	void UpdateFreezeAndSession();
	void UpdateAutoJoin();
	bool IsCurrentServerKoG() const;
	void UpdateKogAutoLogin();

	// Procedural FX & crisp UI icon textures
	IGraphics::CTextureHandle m_GlowTex;
	IGraphics::CTextureHandle m_RingTex;
	IGraphics::CTextureHandle m_MenuDotTex;
	IGraphics::CTextureHandle m_MenuRefreshTex;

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

	// Last Freeze Trajectory (#1)
	std::vector<STrajSample> m_vTrajRing;
	std::vector<STrajSample> m_vFrozenTraj;
	float m_FrozenTrajTimer = 0.0f;
	int m_TrajLastTick = -1;
	int m_PrevJumpedBits = 0;

	// Speed-Pull Stretch Distortion (#11)
	SSpeedPullState m_aSpeedPull[MAX_CLIENTS];
	SSpeedPullRenderState m_ActiveSpeedPull;

	// Shockwave / Vortex / Surface FX (#13, #14, #18)
	std::vector<SShockwave> m_vShockwaves;
	std::vector<SSpark> m_vSparks;
	struct SBloomPoint
	{
		vec2 m_Pos;
		float m_Radius;
		ColorRGBA m_Color;
		float m_CoreAlpha;
		float m_HaloAlpha;
	};
	struct SBloomBeam
	{
		vec2 m_From;
		vec2 m_To;
		float m_CoreHalfW;
		float m_HaloHalfW;
		ColorRGBA m_Color;
		float m_CoreAlpha;
		float m_HaloAlpha;
	};
	std::vector<SBloomPoint> m_vBloomPoints;
	std::vector<SBloomBeam> m_vBloomBeams;
	bool m_FxHasPrevLocal = false;
	vec2 m_FxPrevLocalPos = vec2(0.0f, 0.0f);
	vec2 m_FxPrevLocalVel = vec2(0.0f, 0.0f);
	bool m_FxPrevGrounded = true;
	int64_t m_FxLastWallSparkTime = 0;
	int64_t m_FxLastWallHitTime = 0;
	int64_t m_FxLastUpdateTime = 0;

	// Micro Camera Shake (#19)
	float m_ShakeTrauma = 0.0f;
	float m_ShakePhase = 0.0f;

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

	// Server & Map History (#31)
	std::vector<SHistoryEntry> m_vHistory;
	int64_t m_HistorySessionStart = 0;
	std::string m_HistoryActiveAddr;
	std::string m_HistoryActiveMap;
	bool m_RecentServersTabOpen = false;

	// Clipboard IP Connect (#39)
	int64_t m_NextClipboardPoll = 0;
	std::string m_ClipboardAddr;
	std::string m_DismissedClipboard;

	// Custom Favorite Server Folders (#40)
	std::vector<std::string> m_vFavFolders;
	std::unordered_map<std::string, std::string> m_ServerFolderMap;
	int m_FavFolderFilter = 0;

	// Mentions & Whispers Inbox (#41)
	std::vector<SInboxEntry> m_vInbox;
	int m_UnreadInbox = 0;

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

	// KoG Auto-Login
	bool m_KogAutoLoginDone = false;
	int64_t m_KogOnlineSince = 0;

	// Interactive Main Menu Friend Lobby Map
	struct SMenuLobbyPlatform
	{
		float m_MinX = 0.0f;
		float m_MaxX = 0.0f;
		float m_Y = 0.0f;
		int m_NumTiles = 0;
		bool m_IsGround = false;
	};
	struct SMenuLobbyTee
	{
		std::string m_Key;
		char m_aName[MAX_NAME_LENGTH] = {};
		char m_aClan[MAX_CLAN_LENGTH] = {};
		char m_aSkin[MAX_SKIN_LENGTH] = {};
		bool m_CustomSkinColors = false;
		int m_ColorBody = 0;
		int m_ColorFeet = 0;
		char m_aaSkin7[protocol7::NUM_SKINPARTS][protocol7::MAX_SKIN_LENGTH] = {};
		bool m_aUseCustomSkinColor7[protocol7::NUM_SKINPARTS] = {};
		int m_aCustomSkinColor7[protocol7::NUM_SKINPARTS] = {};
		bool m_Afk = false;
		bool m_IsSelf = false;
		char m_aServerAddress[128] = {};
		char m_aServerName[64] = {};
		char m_aMapName[MAX_MAP_LENGTH] = {};
		int m_NumPlayers = 0;
		int m_MaxPlayers = 0;
		int m_Latency = 0;
		int m_PlatformIdx = 0;
		vec2 m_Pos = vec2(0.0f, 0.0f);
		vec2 m_Vel = vec2(0.0f, 0.0f);
		vec2 m_LookDir = vec2(1.0f, 0.0f);
		bool m_Grounded = true;
		float m_WalkTime = 0.0f;
		float m_StateTimer = 0.0f;
		float m_JumpTimer = 0.0f;
		float m_MoveDir = 0.0f;
		float m_WalkSpeed = 52.0f;
		float m_HoverAmount = 0.0f;
		uint32_t m_Seed = 1;
	};
	IGraphics::CTextureHandle m_MenuGrassMainTex;
	IGraphics::CTextureHandle m_MenuGrassDoodadsTex;
	bool m_MenuLobbyTexturesTried = false;
	std::vector<SMenuLobbyTee> m_vMenuLobbyTees;
	int m_MenuLobbyOnlineCount = 0;
	int m_MenuLobbyHoveredIdx = -1;
	int64_t m_MenuLobbyLastSync = 0;
	int64_t m_MenuLobbyLastAutoRefresh = 0;
	bool m_MenuLobbyDidInitRefresh = false;
	int m_MenuLobbyLastNumServers = -1;
	std::string m_MenuLobbyLastClickKey;
	int64_t m_MenuLobbyLastClickTime = 0;
	CUIRect m_MenuLobbyBadgeRect = {0.0f, 0.0f, 0.0f, 0.0f};
	float m_MenuLobbyRefreshSpin = 0.0f;
	float m_MenuLobbyRefreshSpinTarget = 0.0f;
	bool m_MenuLobbyWasRefreshing = false;
};

#endif
