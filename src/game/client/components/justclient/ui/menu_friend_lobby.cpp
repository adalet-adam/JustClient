#include "../justclient.h"

#include <base/io.h>
#include <base/log.h>
#include <base/math.h>
#include <base/os.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/font_icons.h>
#include <engine/friends.h>
#include <engine/graphics.h>
#include <engine/keys.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/client_data.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/menus.h>
#include <game/client/gameclient.h>
#include <game/client/render.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	uint32_t LobbyNextRand(uint32_t &State)
	{
		State ^= State << 13;
		State ^= State >> 17;
		State ^= State << 5;
		return State;
	}

	float LobbyRandRange(uint32_t &State, float MinVal, float MaxVal)
	{
		const float T = (float)(LobbyNextRand(State) & 0x00FFFFFF) / 16777215.0f;
		return MinVal + (MaxVal - MinVal) * T;
	}

	uint32_t LobbyHashStr(const char *pStr)
	{
		uint32_t H = 2166136261u;
		for(const unsigned char *p = reinterpret_cast<const unsigned char *>(pStr); *p; ++p)
		{
			H ^= *p;
			H *= 16777619u;
		}
		return H == 0 ? 1u : H;
	}

	int DetectLobbyBiome()
	{
		const char *pMap = g_Config.m_ClMenuMap;
		if(str_comp_nocase(pMap, "auto") == 0 || pMap[0] == '\0')
		{
			switch(time_season())
			{
			case ETimeSeason::WINTER:
			case ETimeSeason::XMAS:
			case ETimeSeason::NEWYEAR:
				return 1; // WINTER
			case ETimeSeason::SUMMER:
				return 2; // JUNGLE
			case ETimeSeason::AUTUMN:
			case ETimeSeason::HALLOWEEN:
				return 3; // DESERT
			default:
				return 0; // GRASS
			}
		}
		if(str_find_nocase(pMap, "winter") || str_find_nocase(pMap, "newyear") || str_find_nocase(pMap, "xmas") || str_find_nocase(pMap, "snow"))
			return 1; // WINTER
		if(str_find_nocase(pMap, "jungle") || str_find_nocase(pMap, "forest") || str_find_nocase(pMap, "summer"))
			return 2; // JUNGLE
		if(str_find_nocase(pMap, "desert") || str_find_nocase(pMap, "autumn") || str_find_nocase(pMap, "halloween"))
			return 3; // DESERT
		return 0; // GRASS
	}

	const char *BiomeDisplayName(int Biome)
	{
		switch(Biome)
		{
		case 1: return "Winter";
		case 2: return "Jungle";
		case 3: return "Desert";
		default: return "Grass";
		}
	}

	struct SBiomeTiles
	{
		int m_Fill;
		int m_Var1;
		int m_Var2;
		int m_Top;
		int m_TopL;
		bool m_TopLFlip;
		int m_TopR;
		int m_Bot;
		int m_BotL;
		bool m_BotLFlip;
		int m_BotR;
	};

	SBiomeTiles GetBiomeTiles(int Biome)
	{
		switch(Biome)
		{
		case 1: // winter_main.png
			return {1, 1, 1, 19, 16, false, 20, 97, 96, false, 100};
		case 2: // jungle_main.png
			return {1, 1, 1, 16, 5, true, 5, 52, 37, true, 37};
		case 3: // desert_main.png
			return {1, 2, 3, 16, 32, false, 33, 18, 35, false, 34};
		default: // grass_main.png
			return {1, 2, 3, 16, 4, false, 5, 52, 36, false, 37};
		}
	}
}

void CJustClient::RenderMenuFriendLobbyWorld(const CUIRect &FullScreen, const CUIRect &ArenaRect)
{
	if(!g_Config.m_JcMenuFriendLobby)
		return;

	if(!m_GlowTex.IsValid() || !m_RingTex.IsValid() || !m_MenuDotTex.IsValid() || !m_MenuRefreshTex.IsValid())
		InitFxTextures();

	// #2: Detect active biome from DDNet menu map / season & lazy-load its authentic DDNet tileset + doodads
	m_MenuLobbyActiveBiome = DetectLobbyBiome();
	const int Biome = std::clamp(m_MenuLobbyActiveBiome, 0, NUM_LOBBY_BIOMES - 1);
	if(!m_aMenuBiomeTried[Biome])
	{
		m_aMenuBiomeTried[Biome] = true;
		static constexpr const char *s_apMainTex[NUM_LOBBY_BIOMES] = {
			"mapres/grass_main.png",
			"mapres/winter_main.png",
			"mapres/jungle_main.png",
			"mapres/desert_main.png",
		};
		static constexpr const char *s_apDoodadsTex[NUM_LOBBY_BIOMES] = {
			"mapres/grass_doodads.png",
			"mapres/winter_doodads.png",
			"mapres/jungle_doodads.png",
			"mapres/desert_doodads.png",
		};
		m_aMenuBiomeMainTex[Biome] = Graphics()->LoadTexture(s_apMainTex[Biome], IStorage::TYPE_ALL);
		m_aMenuBiomeDoodadsTex[Biome] = Graphics()->LoadTexture(s_apDoodadsTex[Biome], IStorage::TYPE_ALL);
	}

	const int64_t Now = time();
	const float Dt = std::clamp(Client()->RenderFrameTime(), 0.0f, 0.05f);
	const float TimeSec = (float)(Now % (time_freq() * 3600)) / (float)time_freq();

	// Auto-refresh server browser on start menu so online friends & portal servers appear right away
	if(!ServerBrowser()->IsRefreshing())
	{
		if(!m_MenuLobbyDidInitRefresh || (Now - m_MenuLobbyLastAutoRefresh) > 60 * time_freq())
		{
			ServerBrowser()->Refresh(IServerBrowser::TYPE_INTERNET);
			m_MenuLobbyDidInitRefresh = true;
			m_MenuLobbyLastAutoRefresh = Now;
		}
	}

	// Build responsive DDNet multi-tier platform map layout inside the open arena
	const float TileSize = 28.0f;
	const float GroundY = FullScreen.y + FullScreen.h - TileSize * 2.0f;
	const float ArenaLeft = ArenaRect.x;
	const float ArenaW = std::max(260.0f, ArenaRect.w);
	const float ArenaRight = FullScreen.x + FullScreen.w - 18.0f;
	m_MenuLobbyArenaLeft = ArenaLeft;

	auto RelocateSelfSafe = [&]() {
		if(!m_vMenuLobbyTees.empty() && m_vMenuLobbyTees[0].m_IsSelf)
		{
			SMenuLobbyTee &Self = m_vMenuLobbyTees[0];
			Self.m_Pos = vec2(ArenaRight - 115.0f, GroundY);
			Self.m_Vel = vec2(0.0f, 0.0f);
			Self.m_PlatformIdx = 0;
			Self.m_Grounded = true;
			Self.m_HasAirJump = true;
			Self.m_HookState = 0;
			Self.m_HookTargetTee = -1;
			Self.m_DropThroughTimer = 0.0f;
		}
		m_MenuLobbySelfManualTimer = 0.0f;
		m_aMenuPortals[0].m_Charge = 0.0f;
		m_aMenuPortals[1].m_Charge = 0.0f;
		m_MenuLobbyPortalCooldown = 2.5f;
	};

	// If returning to the Main Menu after playing on a server or being away, clear portal charge & keep Tee out of portals
	if(m_MenuLobbyLastRenderTime > 0 && (Now - m_MenuLobbyLastRenderTime) > time_freq())
	{
		m_aMenuPortals[0].m_Charge = 0.0f;
		m_aMenuPortals[1].m_Charge = 0.0f;
		m_MenuLobbyPortalCooldown = std::max(m_MenuLobbyPortalCooldown, 2.0f);
		if(!m_vMenuLobbyTees.empty() && m_vMenuLobbyTees[0].m_IsSelf)
		{
			const vec2 SelfCenter(m_vMenuLobbyTees[0].m_Pos.x, m_vMenuLobbyTees[0].m_Pos.y - 16.0f);
			if(distance(SelfCenter, m_aMenuPortals[0].m_Pos) < 68.0f || distance(SelfCenter, m_aMenuPortals[1].m_Pos) < 68.0f)
				RelocateSelfSafe();
		}
	}
	m_MenuLobbyLastRenderTime = Now;
	if(m_MenuLobbyPortalCooldown > 0.0f)
		m_MenuLobbyPortalCooldown = std::max(0.0f, m_MenuLobbyPortalCooldown - Dt);

	auto MakeIsland = [&](float NormCenterX, int Tiles, float Y) -> SMenuLobbyPlatform {
		SMenuLobbyPlatform P;
		P.m_NumTiles = std::max(4, Tiles);
		const float W = (float)P.m_NumTiles * TileSize;
		const float CenterX = ArenaLeft + ArenaW * NormCenterX;
		P.m_MinX = std::clamp(CenterX - W * 0.5f, ArenaLeft + 6.0f, FullScreen.x + FullScreen.w - W - 8.0f);
		P.m_MaxX = P.m_MinX + W;
		P.m_Y = Y;
		P.m_IsGround = false;
		return P;
	};

	const int MidTiles = std::clamp((int)std::floor((ArenaW * 0.36f) / TileSize), 5, 10);
	const int TopTiles = std::clamp((int)std::floor((ArenaW * 0.42f) / TileSize), 6, 12);

	SMenuLobbyPlatform aPlatforms[4];
	aPlatforms[0].m_MinX = ArenaLeft + 8.0f;
	aPlatforms[0].m_MaxX = ArenaRight;
	aPlatforms[0].m_Y = GroundY;
	aPlatforms[0].m_NumTiles = (int)std::ceil(FullScreen.w / TileSize) + 1;
	aPlatforms[0].m_IsGround = true;
	aPlatforms[1] = MakeIsland(0.24f, MidTiles, GroundY - TileSize * 4.8f);
	aPlatforms[2] = MakeIsland(0.74f, MidTiles, GroundY - TileSize * 6.2f);
	aPlatforms[3] = MakeIsland(0.49f, TopTiles, GroundY - TileSize * 10.2f);

	// #4: Place Portal 1 on Mid-Left Island & Portal 2 on Mid-Right Island (both under completely open sky)
	m_aMenuPortals[0].m_Pos = vec2(aPlatforms[1].m_MaxX - 38.0f, aPlatforms[1].m_Y - 26.0f);
	m_aMenuPortals[1].m_Pos = vec2(aPlatforms[2].m_MaxX - 38.0f, aPlatforms[2].m_Y - 26.0f);

	// #6: Place Wooden Stats Signpost cleanly on the ground floor
	m_MenuLobbySignPos = vec2(ArenaLeft + ArenaW * 0.38f, GroundY);

	auto SpawnPuff = [&](vec2 Pos, vec2 Vel, float StartR, float EndR, float Life, ColorRGBA Col, bool Ring) {
		if(m_vMenuLobbyPuffs.size() >= 72)
			m_vMenuLobbyPuffs.erase(m_vMenuLobbyPuffs.begin());
		m_vMenuLobbyPuffs.push_back({Pos, Vel, 0.0f, Life, StartR, EndR, Col, Ring});
	};

	// Initialize gentle ambient fireflies / snowflakes / pollen motes once
	if(m_vMenuLobbyMotes.empty())
	{
		uint32_t MoteSeed = 0x51A7F31u;
		m_vMenuLobbyMotes.reserve(24);
		for(int m = 0; m < 24; ++m)
		{
			SMenuLobbyMote M;
			M.m_Pos = vec2(
				LobbyRandRange(MoteSeed, ArenaLeft, ArenaRight),
				LobbyRandRange(MoteSeed, FullScreen.y + 30.0f, GroundY - 12.0f));
			M.m_Vel = vec2(LobbyRandRange(MoteSeed, -10.0f, 10.0f), LobbyRandRange(MoteSeed, -6.0f, 6.0f));
			M.m_Phase = LobbyRandRange(MoteSeed, 0.0f, 6.28f);
			M.m_Size = LobbyRandRange(MoteSeed, 2.2f, 4.0f);
			m_vMenuLobbyMotes.push_back(M);
		}
	}

	// Sync online friends & live portal server info every ~0.5s
	const int CurNumServers = ServerBrowser()->NumServers();
	if(m_vMenuLobbyTees.empty() || CurNumServers != m_MenuLobbyLastNumServers || (Now - m_MenuLobbyLastSync) >= time_freq() / 2)
	{
		m_MenuLobbyLastSync = Now;
		m_MenuLobbyLastNumServers = CurNumServers;

		// Resolve live metadata for Portal 1 & Portal 2
		const char *apPortalAddrs[2] = {g_Config.m_JcMenuPortal1, g_Config.m_JcMenuPortal2};
		const char *apPortalNames[2] = {g_Config.m_JcMenuPortal1Name, g_Config.m_JcMenuPortal2Name};
		for(int p = 0; p < 2; ++p)
		{
			SMenuLobbyPortal &Portal = m_aMenuPortals[p];
			str_copy(Portal.m_aAddress, apPortalAddrs[p]);
			str_copy(Portal.m_aCustomName, apPortalNames[p]);
			Portal.m_HasServer = (Portal.m_aAddress[0] != '\0');
			Portal.m_aName[0] = '\0';
			Portal.m_aMap[0] = '\0';
			Portal.m_NumPlayers = 0;
			Portal.m_MaxPlayers = 0;
			Portal.m_Latency = 0;
			if(Portal.m_HasServer)
			{
				for(int s = 0; s < CurNumServers; ++s)
				{
					const CServerInfo *pEntry = ServerBrowser()->Get(s);
					if(!pEntry)
						continue;
					if(str_comp(pEntry->m_aAddress, Portal.m_aAddress) == 0 || str_find(pEntry->m_aAddress, Portal.m_aAddress) != nullptr)
					{
						str_copy(Portal.m_aName, pEntry->m_aName);
						str_copy(Portal.m_aMap, pEntry->m_aMap);
						Portal.m_NumPlayers = pEntry->m_NumPlayers;
						Portal.m_MaxPlayers = pEntry->m_MaxPlayers;
						Portal.m_Latency = pEntry->m_Latency;
						break;
					}
				}
			}
		}

		struct SOnlineFriendRec
		{
			std::string m_Key;
			CServerInfo::CClient m_Client;
			const CServerInfo *m_pServer;
		};
		std::vector<SOnlineFriendRec> vOnline;
		std::unordered_map<std::string, bool> SeenKeys;

		for(int s = 0; s < CurNumServers; ++s)
		{
			const CServerInfo *pEntry = ServerBrowser()->Get(s);
			if(!pEntry || pEntry->m_FriendState == IFriends::FRIEND_NO)
				continue;
			for(const CServerInfo::CClient &Cl : pEntry->m_vClients)
			{
				if(Cl.m_FriendState != IFriends::FRIEND_PLAYER)
					continue;
				std::string Key = std::string(Cl.m_aName) + "|" + pEntry->m_aAddress;
				if(SeenKeys.count(Key))
					continue;
				SeenKeys[Key] = true;
				vOnline.push_back({Key, Cl, pEntry});
				if(vOnline.size() >= 24)
					break;
			}
			if(vOnline.size() >= 24)
				break;
		}

		std::sort(vOnline.begin(), vOnline.end(), [](const SOnlineFriendRec &A, const SOnlineFriendRec &B) {
			const int CmpSrv = str_comp(A.m_pServer->m_aAddress, B.m_pServer->m_aAddress);
			if(CmpSrv != 0)
				return CmpSrv < 0;
			return str_comp_nocase(A.m_Client.m_aName, B.m_Client.m_aName) < 0;
		});

		m_MenuLobbyOnlineCount = (int)vOnline.size();

		std::unordered_map<std::string, int> ServerPlatform;
		int NextGroupOrder = 0;
		static constexpr int s_aPlatformOrder[4] = {0, 1, 2, 3};
		for(const auto &Rec : vOnline)
		{
			if(ServerPlatform.find(Rec.m_pServer->m_aAddress) == ServerPlatform.end())
			{
				ServerPlatform[Rec.m_pServer->m_aAddress] = s_aPlatformOrder[NextGroupOrder % 4];
				++NextGroupOrder;
			}
		}

		std::unordered_map<std::string, SMenuLobbyTee> OldByKey;
		for(auto &T : m_vMenuLobbyTees)
			OldByKey[T.m_Key] = T;

		std::vector<SMenuLobbyTee> vNext;

		// Always keep our own playable local Tee at index 0
		{
			const std::string SelfKey = "__self__";
			SMenuLobbyTee SelfTee;
			auto ItOld = OldByKey.find(SelfKey);
			if(ItOld != OldByKey.end())
			{
				SelfTee = ItOld->second;
			}
			else
			{
				SelfTee.m_Key = SelfKey;
				SelfTee.m_Seed = LobbyHashStr(g_Config.m_PlayerName[0] ? g_Config.m_PlayerName : "JustClient");
				SelfTee.m_PlatformIdx = 0;
				SelfTee.m_Pos = vec2(ArenaRight - 115.0f, GroundY - 22.0f);
				SelfTee.m_Grounded = false;
				SelfTee.m_LookDir = vec2(-1.0f, 0.0f);
				SelfTee.m_StateTimer = LobbyRandRange(SelfTee.m_Seed, 1.4f, 3.4f);
				SelfTee.m_JumpTimer = LobbyRandRange(SelfTee.m_Seed, 4.0f, 8.0f);
				SelfTee.m_HookCooldown = LobbyRandRange(SelfTee.m_Seed, 4.0f, 9.0f);
				SelfTee.m_ShotCooldown = LobbyRandRange(SelfTee.m_Seed, 6.0f, 12.0f);
				SelfTee.m_WalkSpeed = 56.0f;
			}
			SelfTee.m_IsSelf = true;
			SelfTee.m_Afk = false;
			str_copy(SelfTee.m_aName, g_Config.m_PlayerName[0] ? g_Config.m_PlayerName : "nameless tee");
			str_copy(SelfTee.m_aClan, g_Config.m_PlayerClan);
			str_copy(SelfTee.m_aSkin, g_Config.m_ClPlayerSkin);
			SelfTee.m_CustomSkinColors = g_Config.m_ClPlayerUseCustomColor != 0;
			SelfTee.m_ColorBody = g_Config.m_ClPlayerColorBody;
			SelfTee.m_ColorFeet = g_Config.m_ClPlayerColorFeet;
			SelfTee.m_aServerAddress[0] = '\0';
			SelfTee.m_aServerName[0] = '\0';
			SelfTee.m_aMapName[0] = '\0';
			vNext.push_back(SelfTee);
		}

		int aPlatCounts[4] = {0, 0, 0, 0};
		int aPlatCursor[4] = {0, 0, 0, 0};
		for(const auto &Rec : vOnline)
			++aPlatCounts[ServerPlatform[Rec.m_pServer->m_aAddress]];

		for(const auto &Rec : vOnline)
		{
			const int PlatIdx = ServerPlatform[Rec.m_pServer->m_aAddress];
			const int SlotOnPlat = aPlatCursor[PlatIdx]++;
			const int TotalOnPlat = std::max(1, aPlatCounts[PlatIdx]);
			const SMenuLobbyPlatform &Plat = aPlatforms[PlatIdx];

			SMenuLobbyTee Tee;
			auto ItOld = OldByKey.find(Rec.m_Key);
			if(ItOld != OldByKey.end())
			{
				Tee = ItOld->second;
			}
			else
			{
				Tee.m_Key = Rec.m_Key;
				Tee.m_Seed = LobbyHashStr(Rec.m_Key.c_str());
				Tee.m_PlatformIdx = PlatIdx;
				const float UsableMin = Plat.m_MinX + 24.0f;
				const float UsableMax = std::max(UsableMin + 10.0f, Plat.m_MaxX - 24.0f);
				const float Frac = (float)(SlotOnPlat + 1) / (float)(TotalOnPlat + 1);
				const float SpawnX = std::clamp(UsableMin + (UsableMax - UsableMin) * Frac, UsableMin, UsableMax);
				Tee.m_Pos = vec2(SpawnX, Plat.m_Y - 24.0f - (float)(SlotOnPlat % 3) * 10.0f);
				Tee.m_Vel = vec2(0.0f, 0.0f);
				Tee.m_Grounded = false;
				Tee.m_LookDir = vec2((Tee.m_Seed & 1) ? 1.0f : -1.0f, 0.0f);
				Tee.m_StateTimer = LobbyRandRange(Tee.m_Seed, 0.8f, 3.2f);
				Tee.m_JumpTimer = LobbyRandRange(Tee.m_Seed, 3.0f, 8.5f);
				Tee.m_HookCooldown = LobbyRandRange(Tee.m_Seed, 3.5f, 10.5f);
				Tee.m_ShotCooldown = LobbyRandRange(Tee.m_Seed, 5.0f, 14.0f);
				Tee.m_WalkSpeed = LobbyRandRange(Tee.m_Seed, 44.0f, 70.0f);
				Tee.m_MoveDir = ((Tee.m_Seed >> 2) & 1) ? 1.0f : -1.0f;
			}

			Tee.m_IsSelf = false;
			Tee.m_Afk = Rec.m_Client.m_Afk;
			str_copy(Tee.m_aName, Rec.m_Client.m_aName);
			str_copy(Tee.m_aClan, Rec.m_Client.m_aClan);
			str_copy(Tee.m_aSkin, Rec.m_Client.m_aSkin);
			Tee.m_CustomSkinColors = Rec.m_Client.m_CustomSkinColors;
			Tee.m_ColorBody = Rec.m_Client.m_CustomSkinColorBody;
			Tee.m_ColorFeet = Rec.m_Client.m_CustomSkinColorFeet;
			for(int Part = 0; Part < protocol7::NUM_SKINPARTS; ++Part)
			{
				str_copy(Tee.m_aaSkin7[Part], Rec.m_Client.m_aaSkin7[Part]);
				Tee.m_aUseCustomSkinColor7[Part] = Rec.m_Client.m_aUseCustomSkinColor7[Part];
				Tee.m_aCustomSkinColor7[Part] = Rec.m_Client.m_aCustomSkinColor7[Part];
			}
			str_copy(Tee.m_aServerAddress, Rec.m_pServer->m_aAddress);
			str_copy(Tee.m_aServerName, Rec.m_pServer->m_aName);
			str_copy(Tee.m_aMapName, Rec.m_pServer->m_aMap);
			Tee.m_NumPlayers = Rec.m_pServer->m_NumPlayers;
			Tee.m_MaxPlayers = Rec.m_pServer->m_MaxPlayers;
			Tee.m_Latency = Rec.m_pServer->m_Latency;
			vNext.push_back(Tee);
		}
		m_vMenuLobbyTees = std::move(vNext);
	}

	const int NumTees = (int)m_vMenuLobbyTees.size();
	const vec2 MousePos = Ui()->MousePos();
	const bool PickerOpen = (m_MenuLobbyPortalPickerSlot >= 0);
	const bool ConsoleOpen = GameClient()->m_GameConsole.IsActive() || m_PaletteOpen;
	const bool BlockHover = PickerOpen || Ui()->IsPopupOpen() || Ui()->MouseHovered(&m_MenuLobbyBadgeRect) || MousePos.x < ArenaLeft - 6.0f;

	// Hit-test Portals, Signpost, and Tees
	m_MenuLobbyHoveredPortal = -1;
	m_MenuLobbySignHovered = false;
	const int PrevHovered = m_MenuLobbyHoveredIdx;
	m_MenuLobbyHoveredIdx = -1;

	if(!BlockHover)
	{
		// 1. Check Tees first (so clicking a friend standing near a portal prioritizes the friend!)
		float BestDistSq = 28.0f * 28.0f;
		for(int i = 0; i < NumTees; ++i)
		{
			const vec2 BodyCenter(m_vMenuLobbyTees[i].m_Pos.x, m_vMenuLobbyTees[i].m_Pos.y - 16.0f);
			const float D2 = length_squared(MousePos - BodyCenter);
			if(D2 < BestDistSq)
			{
				BestDistSq = D2;
				m_MenuLobbyHoveredIdx = i;
			}
		}

		// 2. Check the 2 Favorite Server Portals
		if(m_MenuLobbyHoveredIdx < 0)
		{
			for(int p = 0; p < 2; ++p)
			{
				m_aMenuPortals[p].m_Hovered = (distance(MousePos, m_aMenuPortals[p].m_Pos) <= 26.0f);
				if(m_aMenuPortals[p].m_Hovered)
					m_MenuLobbyHoveredPortal = p;
			}
		}
		else
		{
			m_aMenuPortals[0].m_Hovered = false;
			m_aMenuPortals[1].m_Hovered = false;
		}

		// 3. Check Wooden Stats Signpost
		if(m_MenuLobbyHoveredIdx < 0 && m_MenuLobbyHoveredPortal < 0)
		{
			const CUIRect SignHit = {m_MenuLobbySignPos.x - 24.0f, m_MenuLobbySignPos.y - 46.0f, 48.0f, 48.0f};
			m_MenuLobbySignHovered = SignHit.Inside(MousePos);
		}
	}
	else
	{
		m_aMenuPortals[0].m_Hovered = false;
		m_aMenuPortals[1].m_Hovered = false;
	}

	// Portal clicks: right-click (or single-click when empty) opens Favorite Server Picker; double-click joins!
	auto OpenPortalPicker = [&](int Slot) {
		m_MenuLobbyPortalPickerSlot = Slot;
		const char *pCurName = (Slot == 0) ? g_Config.m_JcMenuPortal1Name : g_Config.m_JcMenuPortal2Name;
		m_MenuPortalNameInput.Set(pCurName);
		m_MenuPortalNameInput.SetEmptyText(Slot == 0 ? "Portal 1" : "Portal 2");
	};
	if(m_MenuLobbyHoveredPortal >= 0)
	{
		const int PIdx = m_MenuLobbyHoveredPortal;
		const SMenuLobbyPortal &Portal = m_aMenuPortals[PIdx];
		if(Ui()->MouseButtonClicked(1))
		{
			OpenPortalPicker(PIdx);
		}
		else if(Ui()->MouseButtonClicked(0))
		{
			if(!Portal.m_HasServer)
			{
				OpenPortalPicker(PIdx);
			}
			else
			{
				const bool IsDouble = (m_MenuLobbyLastPortalClickIdx == PIdx) && ((Now - m_MenuLobbyLastPortalClickTime) <= (int64_t)(0.45 * (double)time_freq()));
				if(IsDouble)
				{
					m_MenuLobbyLastPortalClickIdx = -1;
					RelocateSelfSafe();
					str_copy(g_Config.m_UiServerAddress, Portal.m_aAddress);
					Client()->Connect(Portal.m_aAddress);
				}
				else
				{
					m_MenuLobbyLastPortalClickIdx = PIdx;
					m_MenuLobbyLastPortalClickTime = Now;
					SpawnPuff(Portal.m_Pos, vec2(0.0f, 0.0f), 10.0f, 34.0f, 0.36f, PIdx == 0 ? ColorRGBA(0.35f, 0.85f, 1.0f, 0.72f) : ColorRGBA(0.84f, 0.50f, 1.0f, 0.72f), true);
				}
			}
		}
	}

	// Cute greeting emoticon when newly hovering a friend
	if(m_MenuLobbyHoveredIdx >= 0 && m_MenuLobbyHoveredIdx != PrevHovered)
	{
		SMenuLobbyTee &H = m_vMenuLobbyTees[m_MenuLobbyHoveredIdx];
		if(!H.m_Afk && H.m_EmoticonTimer <= 0.0f && (LobbyNextRand(H.m_Seed) % 3) == 0)
		{
			H.m_Emoticon = H.m_IsSelf ? EMOTICON_MUSIC : EMOTICON_HEARTS;
			H.m_EmoticonTimer = 1.6f;
		}
	}

	// Left-click on Tee: single click hops + emotes; double-click joins online friend's server
	if(m_MenuLobbyHoveredIdx >= 0 && Ui()->MouseButtonClicked(0))
	{
		SMenuLobbyTee &Clicked = m_vMenuLobbyTees[m_MenuLobbyHoveredIdx];
		const bool IsDoubleClick = (m_MenuLobbyLastClickKey == Clicked.m_Key) && ((Now - m_MenuLobbyLastClickTime) <= (int64_t)(0.45 * (double)time_freq()));
		if(IsDoubleClick)
		{
			m_MenuLobbyLastClickKey.clear();
			m_MenuLobbyLastClickTime = 0;
			if(!Clicked.m_IsSelf && Clicked.m_aServerAddress[0] != '\0')
			{
				str_copy(g_Config.m_UiServerAddress, Clicked.m_aServerAddress);
				Client()->Connect(Clicked.m_aServerAddress);
			}
			else if(Clicked.m_IsSelf)
			{
				Clicked.m_Vel.y = -245.0f;
				Clicked.m_Grounded = false;
				Clicked.m_Emoticon = EMOTICON_HEARTS;
				Clicked.m_EmoticonTimer = 1.8f;
				SpawnPuff(Clicked.m_Pos, vec2(0.0f, 0.0f), 6.0f, 22.0f, 0.36f, ColorRGBA(0.60f, 0.90f, 1.0f, 0.55f), true);
			}
		}
		else
		{
			m_MenuLobbyLastClickKey = Clicked.m_Key;
			m_MenuLobbyLastClickTime = Now;
			Clicked.m_Emoticon = Clicked.m_IsSelf ? EMOTICON_MUSIC : EMOTICON_HEARTS;
			Clicked.m_EmoticonTimer = 1.6f;
			Clicked.m_EmoteOverride = EMOTE_HAPPY;
			Clicked.m_EmoteOverrideTimer = 1.2f;
			if(Clicked.m_Grounded)
			{
				Clicked.m_Vel.y = -175.0f;
				Clicked.m_Grounded = false;
				SpawnPuff(Clicked.m_Pos, vec2(0.0f, -8.0f), 5.0f, 16.0f, 0.30f, ColorRGBA(0.88f, 0.96f, 0.88f, 0.45f), false);
			}
		}
	}

	// #1: Playable Local Tee Sandbox Controls (WASD / Arrows + Space + Hold Right-Click Hook + Left-Click Hammer!)
	const bool KeyLeft = !ConsoleOpen && !PickerOpen && !Ui()->IsPopupOpen() && (Input()->KeyIsPressed(KEY_A) || Input()->KeyIsPressed(KEY_LEFT));
	const bool KeyRight = !ConsoleOpen && !PickerOpen && !Ui()->IsPopupOpen() && (Input()->KeyIsPressed(KEY_D) || Input()->KeyIsPressed(KEY_RIGHT));
	const bool KeyJumpDown = !ConsoleOpen && !PickerOpen && !Ui()->IsPopupOpen() && (Input()->KeyIsPressed(KEY_SPACE) || Input()->KeyIsPressed(KEY_W) || Input()->KeyIsPressed(KEY_UP));
	const bool KeyJumpPress = KeyJumpDown && !m_MenuLobbySelfPrevJump;
	m_MenuLobbySelfPrevJump = KeyJumpDown;
	const bool KeyDrop = !ConsoleOpen && !PickerOpen && !Ui()->IsPopupOpen() && (Input()->KeyIsPressed(KEY_S) || Input()->KeyIsPressed(KEY_DOWN));
	const bool RightMouseHeld = !BlockHover && m_MenuLobbyHoveredPortal < 0 && Ui()->MouseButton(1) != 0;
	const bool RightMousePressed = RightMouseHeld && !m_MenuLobbySelfPrevRightClick;
	m_MenuLobbySelfPrevRightClick = RightMouseHeld;

	if(KeyLeft || KeyRight || KeyJumpDown || KeyDrop || RightMouseHeld)
	{
		m_MenuLobbySelfManualTimer = 8.0f;
		m_MenuLobbyUserUsedControls = true;
	}
	else if(m_MenuLobbySelfManualTimer > 0.0f)
		m_MenuLobbySelfManualTimer = std::max(0.0f, m_MenuLobbySelfManualTimer - Dt);

	// Left-click empty map while controlling your own Tee -> playful Hammer Swing & nearby Tee boop!
	if(!BlockHover && m_MenuLobbyHoveredIdx < 0 && m_MenuLobbyHoveredPortal < 0 && !m_MenuLobbySignHovered && Ui()->MouseButtonClicked(0) && NumTees > 0 && m_vMenuLobbyTees[0].m_IsSelf)
	{
		SMenuLobbyTee &Self = m_vMenuLobbyTees[0];
		m_MenuLobbySelfManualTimer = 8.0f;
		m_MenuLobbyUserUsedControls = true;
		Self.m_Weapon = WEAPON_HAMMER;
		Self.m_WeaponTimer = 2.0f;
		Self.m_HammerSwing = 0.22f;
		const vec2 BodyCenter(Self.m_Pos.x, Self.m_Pos.y - 16.0f);
		const vec2 AimDir = length_squared(MousePos - BodyCenter) > 4.0f ? normalize(MousePos - BodyCenter) : Self.m_LookDir;
		Self.m_LookDir = AimDir;
		const vec2 HitPos = BodyCenter + AimDir * 24.0f;
		SpawnPuff(HitPos, AimDir * 30.0f, 5.0f, 20.0f, 0.24f, ColorRGBA(1.0f, 0.88f, 0.50f, 0.65f), true);
		for(int j = 1; j < NumTees; ++j)
		{
			SMenuLobbyTee &Other = m_vMenuLobbyTees[j];
			const vec2 OtherCenter(Other.m_Pos.x, Other.m_Pos.y - 16.0f);
			if(distance(HitPos, OtherCenter) < 42.0f)
			{
				const vec2 Push = normalize(OtherCenter - BodyCenter + vec2(0.0f, -12.0f));
				Other.m_Vel.x = std::clamp(Push.x * 210.0f, -240.0f, 240.0f);
				Other.m_Vel.y = -215.0f;
				Other.m_Grounded = false;
				Other.m_EmoteOverride = EMOTE_SURPRISE;
				Other.m_EmoteOverrideTimer = 1.0f;
				Other.m_Emoticon = EMOTICON_EXCLAMATION;
				Other.m_EmoticonTimer = 1.3f;
				SpawnPuff(OtherCenter, vec2(0.0f, 0.0f), 8.0f, 32.0f, 0.30f, ColorRGBA(1.0f, 0.82f, 0.42f, 0.72f), true);
			}
		}
	}

	// Update all Tees
	for(int i = 0; i < NumTees; ++i)
	{
		SMenuLobbyTee &T = m_vMenuLobbyTees[i];
		const bool Hovered = (i == m_MenuLobbyHoveredIdx);
		const bool ManualSelf = (T.m_IsSelf && m_MenuLobbySelfManualTimer > 0.0f);

		T.m_HoverAmount = std::clamp(T.m_HoverAmount + (Hovered ? 8.0f : -6.0f) * Dt, 0.0f, 1.0f);
		if(T.m_EmoticonTimer > 0.0f)
			T.m_EmoticonTimer = std::max(0.0f, T.m_EmoticonTimer - Dt);
		if(T.m_EmoteOverrideTimer > 0.0f)
			T.m_EmoteOverrideTimer = std::max(0.0f, T.m_EmoteOverrideTimer - Dt);
		if(T.m_DropThroughTimer > 0.0f)
			T.m_DropThroughTimer = std::max(0.0f, T.m_DropThroughTimer - Dt);
		if(T.m_HammerSwing > 0.0f)
			T.m_HammerSwing = std::max(0.0f, T.m_HammerSwing - Dt);
		if(T.m_WeaponTimer > 0.0f)
		{
			T.m_WeaponTimer = std::max(0.0f, T.m_WeaponTimer - Dt);
			if(T.m_WeaponTimer <= 0.0f)
				T.m_Weapon = -1;
		}
		if(T.m_ShotCooldown > 0.0f)
			T.m_ShotCooldown = std::max(0.0f, T.m_ShotCooldown - Dt);
		if(T.m_GoalTimer > 0.0f)
		{
			T.m_GoalTimer = std::max(0.0f, T.m_GoalTimer - Dt);
			if(T.m_GoalTimer <= 0.0f)
				T.m_HasGoal = false;
		}
		if(T.m_HookCooldown > 0.0f)
			T.m_HookCooldown = std::max(0.0f, T.m_HookCooldown - Dt);

		if(ManualSelf)
		{
			// Full manual DDNet sandbox movement for your own Tee!
			const float MoveInput = (KeyRight ? 1.0f : 0.0f) - (KeyLeft ? 1.0f : 0.0f);
			const float TargetVx = MoveInput * 165.0f;
			const float AccelRate = T.m_Grounded ? 13.0f : 5.5f;
			T.m_Vel.x += (TargetVx - T.m_Vel.x) * std::clamp(Dt * AccelRate, 0.0f, 1.0f);

			if(KeyDrop && T.m_Grounded && T.m_PlatformIdx > 0)
			{
				T.m_DropThroughTimer = 0.34f;
				T.m_Grounded = false;
				T.m_Vel.y = 45.0f;
			}
			if(KeyJumpPress)
			{
				if(T.m_Grounded)
				{
					T.m_Vel.y = -250.0f;
					T.m_Grounded = false;
					SpawnPuff(T.m_Pos, vec2(0.0f, -6.0f), 4.0f, 15.0f, 0.25f, ColorRGBA(0.90f, 0.96f, 0.90f, 0.44f), false);
				}
				else if(T.m_HasAirJump)
				{
					T.m_HasAirJump = false;
					T.m_Vel.y = -235.0f;
					SpawnPuff(T.m_Pos + vec2(0.0f, 2.0f), vec2(0.0f, 12.0f), 6.0f, 22.0f, 0.34f, ColorRGBA(0.84f, 0.94f, 1.0f, 0.65f), true);
				}
			}

			// Look toward mouse cursor smoothly
			const vec2 BodyCenter(T.m_Pos.x, T.m_Pos.y - 16.0f);
			const vec2 ToMouse = MousePos - BodyCenter;
			if(length_squared(ToMouse) > 4.0f)
				T.m_LookDir = normalize(mix(T.m_LookDir, normalize(ToMouse), std::clamp(Dt * 22.0f, 0.0f, 1.0f)));

			// Manual DDNet Grappling Hook on Right-Click hold!
			if(RightMousePressed)
			{
				const vec2 AimDir = length_squared(ToMouse) > 4.0f ? normalize(ToMouse) : T.m_LookDir;
				T.m_HookState = 1;
				T.m_HookPos = BodyCenter;
				T.m_HookTarget = BodyCenter + AimDir * 310.0f;
				T.m_HookTargetTee = -1;
				T.m_HookTimer = 1.6f;
			}
			if(!RightMouseHeld)
			{
				T.m_HookState = 0;
				T.m_HookTargetTee = -1;
			}
			else if(T.m_HookState == 1)
			{
				// Extend hook along aim ray & test collision with any Tee or platform!
				const vec2 ToEnd = T.m_HookTarget - T.m_HookPos;
				const float Rem = length(ToEnd);
				const float Step = 980.0f * Dt;
				const vec2 PrevHook = T.m_HookPos;
				const vec2 NextHook = (Rem <= Step) ? T.m_HookTarget : (T.m_HookPos + (ToEnd / std::max(0.001f, Rem)) * Step);

				bool Latched = false;
				// Check buddy Tees first
				for(int j = 1; j < NumTees; ++j)
				{
					const vec2 OtherC(m_vMenuLobbyTees[j].m_Pos.x, m_vMenuLobbyTees[j].m_Pos.y - 16.0f);
					if(distance(NextHook, OtherC) < 22.0f)
					{
						T.m_HookPos = OtherC;
						T.m_HookTarget = OtherC;
						T.m_HookTargetTee = j;
						T.m_HookState = 2;
						Latched = true;
						m_vMenuLobbyTees[j].m_EmoteOverride = EMOTE_SURPRISE;
						m_vMenuLobbyTees[j].m_EmoteOverrideTimer = 0.8f;
						SpawnPuff(OtherC, vec2(0.0f, 0.0f), 4.0f, 16.0f, 0.25f, ColorRGBA(0.65f, 0.92f, 1.0f, 0.65f), true);
						break;
					}
				}
				// Check floating islands & ground floor
				if(!Latched)
				{
					for(int p = 0; p < 4; ++p)
					{
						const SMenuLobbyPlatform &P = aPlatforms[p];
						const float TopY = P.m_Y;
						const float BotY = P.m_IsGround ? (FullScreen.y + FullScreen.h) : (P.m_Y + TileSize * 2.0f);
						if(NextHook.x >= P.m_MinX && NextHook.x <= P.m_MaxX && NextHook.y >= TopY && NextHook.y <= BotY)
						{
							T.m_HookPos = NextHook;
							T.m_HookTarget = NextHook;
							T.m_HookState = 2;
							Latched = true;
							SpawnPuff(NextHook, vec2(0.0f, 0.0f), 3.0f, 13.0f, 0.22f, ColorRGBA(1.0f, 0.92f, 0.60f, 0.58f), false);
							break;
						}
						// Also catch thin horizontal crossing cleanly
						if(NextHook.x >= P.m_MinX && NextHook.x <= P.m_MaxX && ((PrevHook.y <= TopY && NextHook.y >= TopY) || (PrevHook.y >= BotY && NextHook.y <= BotY)))
						{
							T.m_HookPos = vec2(NextHook.x, std::clamp(NextHook.y, TopY, BotY));
							T.m_HookTarget = T.m_HookPos;
							T.m_HookState = 2;
							Latched = true;
							break;
						}
					}
				}
				if(!Latched)
				{
					T.m_HookPos = NextHook;
					if(Rem <= Step)
						T.m_HookState = 0; // Missed max range -> retract cleanly
				}
			}
			else if(T.m_HookState == 2)
			{
				if(T.m_HookTargetTee >= 1 && T.m_HookTargetTee < NumTees)
					T.m_HookPos = m_vMenuLobbyTees[T.m_HookTargetTee].m_Pos - vec2(0.0f, 16.0f);
				const vec2 PullVec = T.m_HookPos - BodyCenter;
				const float PullDist = length(PullVec);
				if(PullDist > 26.0f)
				{
					const vec2 PullDir = PullVec / PullDist;
					T.m_Vel += PullDir * (920.0f * Dt);
					T.m_Grounded = false;
					if(T.m_HookTargetTee >= 1 && T.m_HookTargetTee < NumTees)
					{
						m_vMenuLobbyTees[T.m_HookTargetTee].m_Vel -= PullDir * (560.0f * Dt);
						m_vMenuLobbyTees[T.m_HookTargetTee].m_Grounded = false;
					}
				}
			}
		}
		else if(T.m_Afk && !Hovered)
		{
			T.m_HookState = 0;
			T.m_Weapon = -1;
			T.m_Vel.x *= std::exp(-10.0f * Dt);
			T.m_MoveDir = 0.0f;
			if(T.m_EmoticonTimer <= 0.0f && (LobbyNextRand(T.m_Seed) % 180) == 0)
			{
				T.m_Emoticon = EMOTICON_ZZZ;
				T.m_EmoticonTimer = 2.4f;
			}
		}
		else if(Hovered)
		{
			T.m_HookState = 0;
			T.m_Vel.x *= std::exp(-10.0f * Dt);
			const vec2 BodyCenter(T.m_Pos.x, T.m_Pos.y - 16.0f);
			vec2 ToMouse = MousePos - BodyCenter;
			if(length_squared(ToMouse) > 1.0f)
			{
				ToMouse = normalize(ToMouse);
				T.m_LookDir = normalize(mix(T.m_LookDir, ToMouse, std::clamp(Dt * 14.0f, 0.0f, 1.0f)));
			}
		}
		else
		{
			// Autonomous active Tee AI (strolling, double-jumping, island grappling, buddy hooks, playful trick shots!)
			T.m_StateTimer -= Dt;
			if(T.m_StateTimer <= 0.0f)
			{
				if(std::abs(T.m_MoveDir) > 0.1f)
				{
					T.m_MoveDir = 0.0f;
					T.m_StateTimer = LobbyRandRange(T.m_Seed, 1.2f, 3.4f);
					if(T.m_Grounded && T.m_PlatformIdx > 0 && (LobbyNextRand(T.m_Seed) % 7) == 0)
					{
						T.m_DropThroughTimer = 0.38f;
						T.m_Grounded = false;
						T.m_Vel.y = 30.0f;
					}
				}
				else
				{
					T.m_MoveDir = (LobbyNextRand(T.m_Seed) & 1) ? 1.0f : -1.0f;
					T.m_StateTimer = LobbyRandRange(T.m_Seed, 1.3f, 3.2f);
				}
			}

			if(T.m_Grounded)
			{
				const SMenuLobbyPlatform &CurPlat = aPlatforms[std::clamp(T.m_PlatformIdx, 0, 3)];
				if(T.m_Pos.x <= CurPlat.m_MinX + 24.0f && T.m_MoveDir < 0.0f)
					T.m_MoveDir = 1.0f;
				else if(T.m_Pos.x >= CurPlat.m_MaxX - 24.0f && T.m_MoveDir > 0.0f)
					T.m_MoveDir = -1.0f;
			}

			const float TargetVx = T.m_MoveDir * T.m_WalkSpeed;
			const float AccelRate = T.m_Grounded ? 7.5f : 2.8f;
			T.m_Vel.x += (TargetVx - T.m_Vel.x) * std::clamp(Dt * AccelRate, 0.0f, 1.0f);

			// Playful jump & occasional midair double-jump
			T.m_JumpTimer -= Dt;
			if(T.m_JumpTimer <= 0.0f && T.m_Grounded)
			{
				T.m_Vel.y = -LobbyRandRange(T.m_Seed, 185.0f, 240.0f);
				T.m_Grounded = false;
				T.m_JumpTimer = LobbyRandRange(T.m_Seed, 3.5f, 9.0f);
				SpawnPuff(T.m_Pos, vec2(0.0f, -6.0f), 4.0f, 13.0f, 0.26f, ColorRGBA(0.90f, 0.96f, 0.90f, 0.36f), false);
			}
			else if(!T.m_Grounded && T.m_HasAirJump && T.m_Vel.y > -20.0f && T.m_Vel.y < 60.0f && T.m_HookState == 0 && (LobbyNextRand(T.m_Seed) % 140) == 0)
			{
				T.m_HasAirJump = false;
				T.m_Vel.y = -205.0f;
				SpawnPuff(T.m_Pos + vec2(0.0f, 2.0f), vec2(0.0f, 12.0f), 5.0f, 20.0f, 0.34f, ColorRGBA(0.86f, 0.94f, 1.0f, 0.56f), true);
			}

			// #5: Playful Friend Weapons & Harmless Trick Shots (Laser beam / Bouncy confetti grenade / Hammer swing!)
			if(T.m_ShotCooldown <= 0.0f && T.m_HookState == 0 && (LobbyNextRand(T.m_Seed) % 90) == 0)
			{
				const vec2 BodyCenter(T.m_Pos.x, T.m_Pos.y - 16.0f);
				const int Roll = (int)(LobbyNextRand(T.m_Seed) % 3);
				T.m_ShotCooldown = LobbyRandRange(T.m_Seed, 7.5f, 16.0f);
				if(Roll == 0)
				{
					// Harmless glowing DDNet laser shot into the sky
					T.m_Weapon = WEAPON_LASER;
					T.m_WeaponTimer = 2.4f;
					const float Ang = LobbyRandRange(T.m_Seed, -2.55f, -0.55f);
					const vec2 Dir(std::cos(Ang), std::sin(Ang));
					T.m_LookDir = Dir;
					const float Dist = LobbyRandRange(T.m_Seed, 110.0f, 220.0f);
					const vec2 EndP(std::clamp(BodyCenter.x + Dir.x * Dist, ArenaLeft + 12.0f, ArenaRight - 12.0f), std::max(FullScreen.y + 26.0f, BodyCenter.y + Dir.y * Dist));
					if(m_vMenuLobbyShots.size() < 24)
					{
						const ColorRGBA LCol = (LobbyNextRand(T.m_Seed) & 1) ? ColorRGBA(0.36f, 0.80f, 1.0f, 1.0f) : ColorRGBA(0.82f, 0.46f, 1.0f, 1.0f);
						m_vMenuLobbyShots.push_back({true, BodyCenter + Dir * 14.0f, EndP, vec2(0.0f, 0.0f), 0.0f, 0.42f, LCol});
						SpawnPuff(EndP, vec2(0.0f, 0.0f), 4.0f, 18.0f, 0.32f, LCol.WithAlpha(0.75f), true);
					}
				}
				else if(Roll == 1)
				{
					// Playful spinning grenade lob that pops into colorful harmless sparks
					T.m_Weapon = WEAPON_GRENADE;
					T.m_WeaponTimer = 2.2f;
					const float Ang = LobbyRandRange(T.m_Seed, -2.35f, -0.75f);
					const vec2 Dir(std::cos(Ang), std::sin(Ang));
					T.m_LookDir = Dir;
					if(m_vMenuLobbyShots.size() < 24)
						m_vMenuLobbyShots.push_back({false, BodyCenter + Dir * 14.0f, vec2(0.0f, 0.0f), Dir * LobbyRandRange(T.m_Seed, 175.0f, 240.0f), 0.0f, 0.85f, ColorRGBA(1.0f, 0.62f, 0.24f, 1.0f)});
				}
				else
				{
					// Cheerful hammer swing + music/happy emoticon
					T.m_Weapon = WEAPON_HAMMER;
					T.m_WeaponTimer = 1.8f;
					T.m_HammerSwing = 0.24f;
					if(T.m_EmoticonTimer <= 0.0f)
					{
						T.m_Emoticon = EMOTICON_MUSIC;
						T.m_EmoticonTimer = 1.5f;
					}
				}
			}

			// Autonomous Real DDNet Grappling Hook
			if(T.m_HookState == 0 && T.m_HookCooldown <= 0.0f && (LobbyNextRand(T.m_Seed) % 60) == 0)
			{
				const vec2 BodyCenter(T.m_Pos.x, T.m_Pos.y - 16.0f);
				bool LaunchedHook = false;

				if(NumTees > 1 && (LobbyNextRand(T.m_Seed) % 100) < 35)
				{
					int BestBuddy = -1;
					float BestDist = 215.0f;
					for(int j = 0; j < NumTees; ++j)
					{
						if(j == i || m_vMenuLobbyTees[j].m_Afk)
							continue;
						const float D = distance(BodyCenter, m_vMenuLobbyTees[j].m_Pos - vec2(0.0f, 16.0f));
						if(D > 58.0f && D < BestDist)
						{
							BestDist = D;
							BestBuddy = j;
						}
					}
					if(BestBuddy >= 0)
					{
						T.m_HookState = 1;
						T.m_HookPos = BodyCenter;
						T.m_HookTargetTee = BestBuddy;
						T.m_HookTarget = m_vMenuLobbyTees[BestBuddy].m_Pos - vec2(0.0f, 16.0f);
						T.m_HookTimer = 0.52f;
						T.m_HookCooldown = LobbyRandRange(T.m_Seed, 6.0f, 13.0f);
						LaunchedHook = true;
					}
				}

				if(!LaunchedHook)
				{
					int TargetPlat = (int)(LobbyNextRand(T.m_Seed) % 4);
					if(TargetPlat == T.m_PlatformIdx)
						TargetPlat = (TargetPlat + 1) % 4;
					if(TargetPlat > 0)
					{
						const SMenuLobbyPlatform &TP = aPlatforms[TargetPlat];
						const float AnchorX = std::clamp(T.m_Pos.x + LobbyRandRange(T.m_Seed, -60.0f, 60.0f), TP.m_MinX + 20.0f, TP.m_MaxX - 20.0f);
						const vec2 Anchor(AnchorX, TP.m_Y + 6.0f);
						const float D = distance(BodyCenter, Anchor);
						if(D > 75.0f && D < 290.0f)
						{
							T.m_HookState = 1;
							T.m_HookPos = BodyCenter;
							T.m_HookTargetTee = -1;
							T.m_HookTarget = Anchor;
							T.m_HookTimer = 0.65f;
							T.m_HookCooldown = LobbyRandRange(T.m_Seed, 5.5f, 12.0f);
							if(T.m_Grounded && Anchor.y < T.m_Pos.y - 30.0f)
							{
								T.m_Vel.y = -150.0f;
								T.m_Grounded = false;
							}
						}
					}
				}
			}

			// Update autonomous hook extension & pull
			if(T.m_HookState > 0)
			{
				const vec2 BodyCenter(T.m_Pos.x, T.m_Pos.y - 16.0f);
				if(T.m_HookTargetTee >= 0 && T.m_HookTargetTee < NumTees)
					T.m_HookTarget = m_vMenuLobbyTees[T.m_HookTargetTee].m_Pos - vec2(0.0f, 16.0f);
				else if(T.m_HookTargetTee >= NumTees)
					T.m_HookState = 0;

				if(T.m_HookState == 1)
				{
					const vec2 ToTarget = T.m_HookTarget - T.m_HookPos;
					const float Rem = length(ToTarget);
					const float Step = 820.0f * Dt;
					if(Rem <= Step)
					{
						T.m_HookPos = T.m_HookTarget;
						T.m_HookState = 2;
						if(T.m_HookTargetTee >= 0 && T.m_HookTargetTee < NumTees)
						{
							SMenuLobbyTee &Buddy = m_vMenuLobbyTees[T.m_HookTargetTee];
							Buddy.m_EmoteOverride = EMOTE_SURPRISE;
							Buddy.m_EmoteOverrideTimer = 0.9f;
							if(Buddy.m_EmoticonTimer <= 0.0f)
							{
								Buddy.m_Emoticon = (LobbyNextRand(Buddy.m_Seed) & 1) ? EMOTICON_HEARTS : EMOTICON_EXCLAMATION;
								Buddy.m_EmoticonTimer = 1.4f;
							}
						}
					}
					else if(Rem > 0.001f)
					{
						T.m_HookPos += (ToTarget / Rem) * Step;
					}
				}
				else if(T.m_HookState == 2)
				{
					T.m_HookPos = T.m_HookTarget;
					T.m_HookTimer -= Dt;
					const vec2 PullVec = T.m_HookPos - BodyCenter;
					const float PullDist = length(PullVec);
					if(PullDist > 26.0f)
					{
						const vec2 PullDir = PullVec / PullDist;
						T.m_Vel += PullDir * (740.0f * Dt);
						T.m_Grounded = false;
						if(T.m_HookTargetTee >= 0 && T.m_HookTargetTee < NumTees)
						{
							SMenuLobbyTee &Buddy = m_vMenuLobbyTees[T.m_HookTargetTee];
							Buddy.m_Vel -= PullDir * (380.0f * Dt);
							Buddy.m_Grounded = false;
						}
					}
					if(T.m_HookTimer <= 0.0f || PullDist < 36.0f)
					{
						T.m_HookState = 0;
						T.m_HookTargetTee = -1;
						if(T.m_Vel.y < 40.0f)
							T.m_Vel.y = std::min(T.m_Vel.y, -135.0f);
					}
				}
			}

			vec2 DesiredLook = T.m_LookDir;
			if(T.m_HookState > 0)
			{
				const vec2 BodyCenter(T.m_Pos.x, T.m_Pos.y - 16.0f);
				const vec2 ToHook = T.m_HookPos - BodyCenter;
				if(length_squared(ToHook) > 4.0f)
					DesiredLook = normalize(ToHook);
			}
			else if(std::abs(T.m_Vel.x) > 8.0f)
			{
				DesiredLook = normalize(vec2(T.m_Vel.x > 0.0f ? 1.0f : -1.0f, T.m_Grounded ? -0.05f : std::clamp(T.m_Vel.y / 320.0f, -0.5f, 0.4f)));
			}
			else if(!BlockHover)
			{
				const vec2 BodyCenter(T.m_Pos.x, T.m_Pos.y - 16.0f);
				const vec2 ToMouse = MousePos - BodyCenter;
				if(length(ToMouse) < 230.0f && length_squared(ToMouse) > 4.0f)
					DesiredLook = normalize(ToMouse);
			}
			T.m_LookDir = normalize(mix(T.m_LookDir, DesiredLook, std::clamp(Dt * 9.0f, 0.0f, 1.0f)));
		}

		// Soft separation between tees on the same platform (don't push manually controlled SelfTee)
		if(!ManualSelf)
		{
			for(int j = 0; j < NumTees; ++j)
			{
				if(i == j || m_vMenuLobbyTees[j].m_PlatformIdx != T.m_PlatformIdx)
					continue;
				if(!T.m_Grounded || !m_vMenuLobbyTees[j].m_Grounded)
					continue;
				const float Dx = T.m_Pos.x - m_vMenuLobbyTees[j].m_Pos.x;
				if(std::abs(Dx) < 50.0f)
				{
					const float PushDir = (Dx == 0.0f) ? (i < j ? -1.0f : 1.0f) : (Dx > 0.0f ? 1.0f : -1.0f);
					T.m_Pos.x += PushDir * (50.0f - std::abs(Dx)) * std::clamp(Dt * 3.0f, 0.0f, 0.35f);
				}
			}
		}

		// Gravity & true multi-platform 2D landing collision
		const float PrevY = T.m_Pos.y;
		T.m_Vel.y += 500.0f * Dt;
		T.m_Vel.x = std::clamp(T.m_Vel.x, -320.0f, 320.0f);
		T.m_Vel.y = std::clamp(T.m_Vel.y, -380.0f, 460.0f);
		T.m_Pos += T.m_Vel * Dt;

		if(T.m_Pos.x < ArenaLeft + 18.0f)
		{
			T.m_Pos.x = ArenaLeft + 18.0f;
			T.m_Vel.x = std::abs(T.m_Vel.x) * 0.4f;
		}
		else if(T.m_Pos.x > ArenaRight - 18.0f)
		{
			T.m_Pos.x = ArenaRight - 18.0f;
			T.m_Vel.x = -std::abs(T.m_Vel.x) * 0.4f;
		}
		if(T.m_Pos.y < FullScreen.y + 42.0f)
		{
			T.m_Pos.y = FullScreen.y + 42.0f;
			T.m_Vel.y = std::max(0.0f, T.m_Vel.y);
		}

		bool Landed = false;
		if(T.m_Vel.y >= 0.0f)
		{
			if(T.m_DropThroughTimer <= 0.0f)
			{
				for(int p = 3; p >= 1; --p)
				{
					const SMenuLobbyPlatform &P = aPlatforms[p];
					if(T.m_Pos.x >= P.m_MinX + 12.0f && T.m_Pos.x <= P.m_MaxX - 12.0f && PrevY <= P.m_Y + 4.0f && T.m_Pos.y >= P.m_Y)
					{
						if(!T.m_Grounded && T.m_Vel.y > 90.0f)
							SpawnPuff(vec2(T.m_Pos.x, P.m_Y), vec2(0.0f, -6.0f), 4.0f, 15.0f, 0.28f, ColorRGBA(0.88f, 0.96f, 0.86f, 0.42f), false);
						T.m_Pos.y = P.m_Y;
						T.m_Vel.y = 0.0f;
						T.m_PlatformIdx = p;
						T.m_Grounded = true;
						T.m_HasAirJump = true;
						Landed = true;
						break;
					}
				}
			}
			if(!Landed && T.m_Pos.y >= GroundY)
			{
				if(!T.m_Grounded && T.m_Vel.y > 90.0f)
					SpawnPuff(vec2(T.m_Pos.x, GroundY), vec2(0.0f, -6.0f), 4.0f, 16.0f, 0.28f, ColorRGBA(0.88f, 0.96f, 0.86f, 0.44f), false);
				T.m_Pos.y = GroundY;
				T.m_Vel.y = 0.0f;
				T.m_PlatformIdx = 0;
				T.m_Grounded = true;
				T.m_HasAirJump = true;
				Landed = true;
			}
		}
		if(!Landed)
		{
			const SMenuLobbyPlatform &CurPlat = aPlatforms[std::clamp(T.m_PlatformIdx, 0, 3)];
			if(T.m_PlatformIdx > 0 && (T.m_Pos.x < CurPlat.m_MinX + 10.0f || T.m_Pos.x > CurPlat.m_MaxX - 10.0f || T.m_Pos.y < CurPlat.m_Y - 1.5f))
				T.m_Grounded = false;
			else if(T.m_PlatformIdx == 0 && T.m_Pos.y < GroundY - 1.5f)
				T.m_Grounded = false;
		}

		if(T.m_Grounded && std::abs(T.m_Vel.x) > 4.0f)
			T.m_WalkTime = std::fmod(T.m_WalkTime + std::abs(T.m_Vel.x) * Dt * 0.015f, 1.0f);
	}

	// #1 + #4 + #6: Check if our manually controlled Tee walked into a Portal or stands near the Stats Signpost!
	m_MenuLobbySelfNearSign = false;
	if(NumTees > 0 && m_vMenuLobbyTees[0].m_IsSelf)
	{
		const vec2 SelfCenter(m_vMenuLobbyTees[0].m_Pos.x, m_vMenuLobbyTees[0].m_Pos.y - 16.0f);
		m_MenuLobbySelfNearSign = (m_MenuLobbySelfManualTimer > 0.0f && distance(SelfCenter, m_MenuLobbySignPos - vec2(0.0f, 20.0f)) < 36.0f);

		for(int p = 0; p < 2; ++p)
		{
			SMenuLobbyPortal &Portal = m_aMenuPortals[p];
			const bool Inside = Portal.m_HasServer && (m_MenuLobbyPortalCooldown <= 0.0f) && (m_MenuLobbySelfManualTimer > 0.0f) && !PickerOpen && (distance(SelfCenter, Portal.m_Pos) < 26.0f);
			if(Inside)
			{
				Portal.m_Charge += Dt / 0.85f;
				if(Portal.m_Charge >= 1.0f)
				{
					char aTargetAddr[128];
					str_copy(aTargetAddr, Portal.m_aAddress);
					RelocateSelfSafe();
					str_copy(g_Config.m_UiServerAddress, aTargetAddr);
					Client()->Connect(aTargetAddr);
					break;
				}
			}
			else
			{
				Portal.m_Charge = std::max(0.0f, Portal.m_Charge - Dt * 2.5f);
			}
		}
	}

	// Update playful friend trick shots (#5)
	for(size_t s = 0; s < m_vMenuLobbyShots.size();)
	{
		SMenuLobbyShot &S = m_vMenuLobbyShots[s];
		S.m_Age += Dt;
		if(!S.m_IsLaser)
		{
			S.m_Vel.y += 380.0f * Dt;
			S.m_Pos += S.m_Vel * Dt;
			if(S.m_Pos.y >= GroundY - 6.0f)
			{
				S.m_Pos.y = GroundY - 6.0f;
				S.m_Vel.y = -std::abs(S.m_Vel.y) * 0.55f;
				S.m_Vel.x *= 0.8f;
			}
		}
		if(S.m_Age >= S.m_Life)
		{
			if(!S.m_IsLaser)
			{
				SpawnPuff(S.m_Pos, vec2(0.0f, 0.0f), 6.0f, 28.0f, 0.34f, ColorRGBA(1.0f, 0.72f, 0.30f, 0.72f), true);
				SpawnPuff(S.m_Pos, vec2(-22.0f, -28.0f), 3.0f, 9.0f, 0.36f, ColorRGBA(0.45f, 0.90f, 1.0f, 0.70f), false);
				SpawnPuff(S.m_Pos, vec2(24.0f, -24.0f), 3.0f, 9.0f, 0.36f, ColorRGBA(1.0f, 0.48f, 0.65f, 0.70f), false);
			}
			m_vMenuLobbyShots.erase(m_vMenuLobbyShots.begin() + s);
		}
		else
		{
			++s;
		}
	}

	// Update dust puffs & air-jump rings
	for(size_t k = 0; k < m_vMenuLobbyPuffs.size();)
	{
		m_vMenuLobbyPuffs[k].m_Age += Dt;
		m_vMenuLobbyPuffs[k].m_Pos += m_vMenuLobbyPuffs[k].m_Vel * Dt;
		if(m_vMenuLobbyPuffs[k].m_Age >= m_vMenuLobbyPuffs[k].m_Life)
			m_vMenuLobbyPuffs.erase(m_vMenuLobbyPuffs.begin() + k);
		else
			++k;
	}

	// Update ambient biome particles (snowflakes in Winter, fireflies/pollen/embers in other biomes!)
	for(auto &M : m_vMenuLobbyMotes)
	{
		if(Biome == LOBBY_BIOME_WINTER)
		{
			M.m_Pos.x += (std::sin(TimeSec * 1.2f + M.m_Phase) * 14.0f - 8.0f) * Dt;
			M.m_Pos.y += (26.0f + M.m_Size * 4.5f) * Dt;
		}
		else
		{
			M.m_Pos.x += (M.m_Vel.x + std::sin(TimeSec * 0.8f + M.m_Phase) * 6.0f) * Dt;
			M.m_Pos.y += (M.m_Vel.y + std::cos(TimeSec * 1.1f + M.m_Phase) * 5.0f) * Dt;
		}
		if(M.m_Pos.x < ArenaLeft - 10.0f)
			M.m_Pos.x = ArenaRight + 8.0f;
		else if(M.m_Pos.x > ArenaRight + 10.0f)
			M.m_Pos.x = ArenaLeft - 8.0f;
		if(M.m_Pos.y < FullScreen.y + 20.0f)
			M.m_Pos.y = GroundY - 10.0f;
		else if(M.m_Pos.y > GroundY - 6.0f)
			M.m_Pos.y = FullScreen.y + 24.0f;
	}

	// --- RENDER LAYER 0: Biome Ambient Motes / Snowflakes ---
	if(m_GlowTex.IsValid())
	{
		const int Hour = time_houroftheday();
		const bool IsNight = (Hour < 6 || Hour >= 18);
		Graphics()->TextureSet(Biome == LOBBY_BIOME_WINTER && m_MenuDotTex.IsValid() ? m_MenuDotTex : m_GlowTex);
		Graphics()->BlendAdditive();
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetRotation(0.0f);
		for(const auto &M : m_vMenuLobbyMotes)
		{
			const float Twinkle = 0.45f + 0.55f * std::sin(TimeSec * 2.1f + M.m_Phase);
			if(Biome == LOBBY_BIOME_WINTER)
			{
				Graphics()->SetColor(0.92f, 0.96f, 1.0f, 0.70f * Twinkle);
				IGraphics::CQuadItem Flake(M.m_Pos.x, M.m_Pos.y, M.m_Size * 1.4f, M.m_Size * 1.4f);
				Graphics()->QuadsDraw(&Flake, 1);
			}
			else
			{
				if(Biome == LOBBY_BIOME_DESERT)
					Graphics()->SetColor(1.0f, 0.78f, 0.36f, 0.36f * Twinkle);
				else if(Biome == LOBBY_BIOME_JUNGLE)
					Graphics()->SetColor(0.68f, 1.0f, 0.55f, 0.32f * Twinkle);
				else if(IsNight)
					Graphics()->SetColor(1.0f, 0.88f, 0.45f, 0.36f * Twinkle);
				else
					Graphics()->SetColor(0.95f, 1.0f, 0.82f, 0.24f * Twinkle);
				IGraphics::CQuadItem Glow(M.m_Pos.x, M.m_Pos.y, M.m_Size * 4.5f, M.m_Size * 4.5f);
				Graphics()->QuadsDraw(&Glow, 1);
			}
		}
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}

	// --- RENDER LAYER 1: Biome-Specific DDNet Doodads (#2) ---
	const IGraphics::CTextureHandle DoodadsTex = m_aMenuBiomeDoodadsTex[Biome];
	auto DrawDoodad = [&](float U0, float V0, float U1, float V1, float BottomCenterX, float FloorY, float Height, float Alpha = 1.0f) {
		if(!DoodadsTex.IsValid())
			return;
		const float Aspect = (U1 - U0) / std::max(0.0001f, (V1 - V0));
		const float W = Height * Aspect;
		Graphics()->TextureSet(DoodadsTex);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha);
		Graphics()->QuadsSetSubset(U0, V0, U1, V1);
		IGraphics::CQuadItem Item(BottomCenterX - W * 0.5f, FloorY - Height + 1.5f, W, Height);
		Graphics()->QuadsDrawTL(&Item, 1);
		Graphics()->QuadsEnd();
	};

	const float HouseCenterX = FullScreen.x + FullScreen.w - 78.0f;
	if(Biome == LOBBY_BIOME_WINTER)
	{
		DrawDoodad(0.0186f, 0.3760f, 0.3545f, 0.6250f, HouseCenterX, GroundY, 72.0f); // Igloo
		DrawDoodad(0.0117f, 0.0498f, 0.1758f, 0.3750f, ArenaLeft + ArenaW * 0.52f, GroundY, 96.0f); // Star Pine
		DrawDoodad(0.3926f, 0.3809f, 0.5479f, 0.6250f, ArenaLeft + ArenaW * 0.16f, GroundY, 64.0f); // Snowman
		DrawDoodad(0.5850f, 0.3496f, 0.7236f, 0.4375f, ArenaLeft + ArenaW * 0.68f, GroundY, 26.0f); // Gift Sled
		DrawDoodad(0.9014f, 0.7861f, 0.9688f, 1.0000f, ArenaLeft + ArenaW * 0.28f, GroundY, 62.0f); // Snowy Lamppost
		DrawDoodad(0.2129f, 0.1006f, 0.3467f, 0.3750f, aPlatforms[1].m_MinX + 44.0f, aPlatforms[1].m_Y, 74.0f); // Tier Pine
		DrawDoodad(0.3779f, 0.0166f, 0.5605f, 0.3750f, aPlatforms[2].m_MinX + 44.0f, aPlatforms[2].m_Y, 68.0f); // Snow Tree
		DrawDoodad(0.2129f, 0.1006f, 0.3467f, 0.3750f, aPlatforms[3].m_MinX + 46.0f, aPlatforms[3].m_Y, 56.0f); // Small Pine
		if(m_GlowTex.IsValid())
		{
			const float Pulse = 0.85f + 0.15f * std::sin(TimeSec * 2.0f);
			Graphics()->TextureSet(m_GlowTex);
			Graphics()->BlendAdditive();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 0.84f, 0.42f, 0.36f * Pulse);
			IGraphics::CQuadItem LampGlow(ArenaLeft + ArenaW * 0.28f, GroundY - 50.0f, 52.0f, 52.0f);
			Graphics()->QuadsDraw(&LampGlow, 1);
			Graphics()->QuadsEnd();
			Graphics()->BlendNormal();
		}
	}
	else if(Biome == LOBBY_BIOME_JUNGLE)
	{
		DrawDoodad(0.0059f, 0.6875f, 0.3125f, 1.0000f, HouseCenterX, GroundY, 86.0f); // Tiki Hut
		DrawDoodad(0.5000f, 0.3125f, 0.7285f, 0.6875f, ArenaLeft + ArenaW * 0.52f, GroundY, 84.0f); // Owl Totem
		DrawDoodad(0.4375f, 0.8125f, 0.6787f, 1.0000f, ArenaLeft + ArenaW * 0.68f, GroundY, 34.0f); // Treasure Chest
		DrawDoodad(0.0020f, 0.0459f, 0.1055f, 0.3125f, ArenaLeft + ArenaW * 0.14f, GroundY, 56.0f); // Tall Reed
		DrawDoodad(0.5078f, 0.2090f, 0.7188f, 0.3125f, ArenaLeft + ArenaW * 0.26f, GroundY, 28.0f); // Jungle Bush
		DrawDoodad(0.7852f, 0.2822f, 0.9863f, 0.6875f, aPlatforms[1].m_MinX + 42.0f, aPlatforms[1].m_Y, 74.0f); // Tee Totem
		DrawDoodad(0.5078f, 0.2090f, 0.7188f, 0.3125f, aPlatforms[2].m_MinX + 46.0f, aPlatforms[2].m_Y, 26.0f); // Bush
		DrawDoodad(0.3818f, 0.6162f, 0.4844f, 0.6875f, aPlatforms[3].m_MinX + 48.0f, aPlatforms[3].m_Y, 22.0f); // Rock
	}
	else if(Biome == LOBBY_BIOME_DESERT)
	{
		DrawDoodad(0.8291f, 0.2500f, 0.9863f, 0.4375f, HouseCenterX, GroundY, 56.0f); // Campfire
		DrawDoodad(0.7100f, 0.5352f, 0.8008f, 0.7500f, ArenaLeft + ArenaW * 0.52f, GroundY, 74.0f); // Tall Cactus
		DrawDoodad(0.4395f, 0.0938f, 0.6855f, 0.1875f, ArenaLeft + ArenaW * 0.16f, GroundY, 28.0f); // Ranch Fence
		DrawDoodad(0.0400f, 0.2373f, 0.1797f, 0.3125f, ArenaLeft + ArenaW * 0.68f, GroundY, 20.0f); // Desert Skull
		DrawDoodad(0.8174f, 0.5703f, 0.9492f, 0.7500f, aPlatforms[1].m_MinX + 42.0f, aPlatforms[1].m_Y, 64.0f); // Wide Cactus
		DrawDoodad(0.3184f, 0.6152f, 0.4268f, 0.7500f, aPlatforms[2].m_MinX + 44.0f, aPlatforms[2].m_Y, 44.0f); // Pad Cactus
		DrawDoodad(0.5176f, 0.3672f, 0.6592f, 0.4375f, aPlatforms[3].m_MinX + 52.0f, aPlatforms[3].m_Y, 22.0f); // Desert Rock
		if(m_GlowTex.IsValid())
		{
			const float Flicker = 0.82f + 0.18f * std::sin(TimeSec * 5.2f);
			Graphics()->TextureSet(m_GlowTex);
			Graphics()->BlendAdditive();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 0.62f, 0.22f, 0.38f * Flicker);
			IGraphics::CQuadItem FireGlow(HouseCenterX, GroundY - 26.0f, 64.0f, 64.0f);
			Graphics()->QuadsDraw(&FireGlow, 1);
			Graphics()->QuadsEnd();
			Graphics()->BlendNormal();
		}
	}
	else
	{
		DrawDoodad(0.0137f, 0.7041f, 0.3027f, 1.0000f, HouseCenterX, GroundY, 84.0f); // Tee House
		DrawDoodad(0.6494f, 0.3516f, 0.9756f, 0.6875f, ArenaLeft + ArenaW * 0.54f, GroundY, 102.0f); // Tall Tree
		DrawDoodad(0.5156f, 0.2402f, 0.6768f, 0.3125f, ArenaLeft + ArenaW * 0.27f, GroundY, 28.0f); // Berry Bush
		DrawDoodad(0.2852f, 0.0449f, 0.4648f, 0.1250f, ArenaLeft + ArenaW * 0.13f, GroundY, 26.0f); // Wooden Fence
		DrawDoodad(0.4561f, 0.1455f, 0.5293f, 0.1875f, ArenaLeft + ArenaW * 0.69f, GroundY, 18.0f); // Tree Stump
		DrawDoodad(0.6133f, 0.1641f, 0.7129f, 0.1875f, ArenaLeft + ArenaW * 0.21f, GroundY, 11.0f); // Grass Tuft
		DrawDoodad(0.6133f, 0.1641f, 0.7129f, 0.1875f, ArenaLeft + ArenaW * 0.76f, GroundY, 11.0f); // Grass Tuft
		if(m_GlowTex.IsValid())
		{
			const float Pulse = 0.85f + 0.15f * std::sin(TimeSec * 1.6f);
			Graphics()->TextureSet(m_GlowTex);
			Graphics()->BlendAdditive();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 0.78f, 0.36f, 0.30f * Pulse);
			IGraphics::CQuadItem WinGlow(HouseCenterX - 9.0f, GroundY - 29.0f, 44.0f, 44.0f);
			Graphics()->QuadsDraw(&WinGlow, 1);
			Graphics()->QuadsEnd();
			Graphics()->BlendNormal();
		}
		DrawDoodad(0.0283f, 0.3818f, 0.2744f, 0.6875f, aPlatforms[1].m_MinX + 44.0f, aPlatforms[1].m_Y, 82.0f); // Tree Left
		DrawDoodad(0.7051f, 0.2393f, 0.8643f, 0.3125f, aPlatforms[2].m_MinX + 46.0f, aPlatforms[2].m_Y, 26.0f); // Berry Bush
		DrawDoodad(0.0869f, 0.0273f, 0.2236f, 0.1875f, aPlatforms[3].m_MinX + 46.0f, aPlatforms[3].m_Y, 54.0f); // Small Tree
		DrawDoodad(0.6133f, 0.1641f, 0.7129f, 0.1875f, aPlatforms[3].m_MaxX - 56.0f, aPlatforms[3].m_Y, 10.0f); // Grass Tuft
	}

	// #6: Draw Wooden Personal Record & Stats Signpost on the ground floor
	{
		const float Sx = m_MenuLobbySignPos.x;
		const float Sy = m_MenuLobbySignPos.y;
		const bool SignLit = m_MenuLobbySignHovered || m_MenuLobbySelfNearSign;

		if(SignLit && m_GlowTex.IsValid())
		{
			Graphics()->TextureSet(m_GlowTex);
			Graphics()->BlendAdditive();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 0.86f, 0.45f, 0.28f);
			IGraphics::CQuadItem SGlow(Sx, Sy - 26.0f, 54.0f, 54.0f);
			Graphics()->QuadsDraw(&SGlow, 1);
			Graphics()->QuadsEnd();
			Graphics()->BlendNormal();
		}

		// Wooden post + board (DDNet clean warm wood tones)
		CUIRect Post = {Sx - 3.0f, Sy - 36.0f, 6.0f, 38.0f};
		Post.Draw(ColorRGBA(0.36f, 0.23f, 0.13f, 1.0f), IGraphics::CORNER_NONE, 0.0f);
		CUIRect BoardOuter = {Sx - 21.0f, Sy - 42.0f, 42.0f, 22.0f};
		BoardOuter.Draw(SignLit ? ColorRGBA(0.95f, 0.80f, 0.46f, 0.95f) : ColorRGBA(0.24f, 0.15f, 0.08f, 0.95f), IGraphics::CORNER_ALL, 3.0f);
		CUIRect BoardInner;
		BoardOuter.Margin(1.5f, &BoardInner);
		BoardInner.Draw(ColorRGBA(0.54f, 0.36f, 0.20f, 1.0f), IGraphics::CORNER_ALL, 2.0f);
		// Subtle carved text lines on the wooden board
		CUIRect Line1 = {BoardInner.x + 5.0f, BoardInner.y + 4.5f, BoardInner.w - 10.0f, 2.2f};
		CUIRect Line2 = {BoardInner.x + 5.0f, BoardInner.y + 9.5f, BoardInner.w - 14.0f, 2.2f};
		CUIRect Line3 = {BoardInner.x + 5.0f, BoardInner.y + 14.0f, BoardInner.w - 18.0f, 2.0f};
		Line1.Draw(ColorRGBA(0.92f, 0.84f, 0.68f, 0.78f), IGraphics::CORNER_ALL, 1.0f);
		Line2.Draw(ColorRGBA(0.92f, 0.84f, 0.68f, 0.62f), IGraphics::CORNER_ALL, 1.0f);
		Line3.Draw(ColorRGBA(0.92f, 0.84f, 0.68f, 0.50f), IGraphics::CORNER_ALL, 1.0f);
	}

	// --- RENDER LAYER 2: Authentic DDNet Biome Tiles ---
	const SBiomeTiles BT = GetBiomeTiles(Biome);
	const IGraphics::CTextureHandle MainTex = m_aMenuBiomeMainTex[Biome];
	auto DrawTile = [&](int TileIdx, float X, float Y, float Size, bool FlipX = false) {
		const float Eps = 0.75f / 1024.0f;
		const int Col = TileIdx % 16;
		const int Row = TileIdx / 16;
		float U0 = (float)Col / 16.0f + Eps;
		const float V0 = (float)Row / 16.0f + Eps;
		float U1 = (float)(Col + 1) / 16.0f - Eps;
		const float V1 = (float)(Row + 1) / 16.0f - Eps;
		if(FlipX)
			std::swap(U0, U1);
		Graphics()->QuadsSetSubset(U0, V0, U1, V1);
		IGraphics::CQuadItem Quad(X, Y, Size, Size);
		Graphics()->QuadsDrawTL(&Quad, 1);
	};

	for(int p = 1; p < 4; ++p)
	{
		CUIRect Shadow = {aPlatforms[p].m_MinX + 6.0f, aPlatforms[p].m_Y + TileSize * 1.9f, (aPlatforms[p].m_MaxX - aPlatforms[p].m_MinX) - 12.0f, 8.0f};
		Shadow.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.18f), IGraphics::CORNER_ALL, 4.0f);
	}

	if(MainTex.IsValid())
	{
		Graphics()->TextureSet(MainTex);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);

		const int GroundCols = (int)std::ceil(FullScreen.w / TileSize) + 1;
		for(int c = 0; c < GroundCols; ++c)
		{
			const float Tx = FullScreen.x + (float)c * TileSize;
			DrawTile(BT.m_Top, Tx, GroundY, TileSize);
			const int DirtTile = (c % 9 == 3) ? BT.m_Var1 : ((c % 11 == 7) ? BT.m_Var2 : BT.m_Fill);
			DrawTile(DirtTile, Tx, GroundY + TileSize, TileSize);
		}

		for(int p = 1; p < 4; ++p)
		{
			const SMenuLobbyPlatform &P = aPlatforms[p];
			for(int c = 0; c < P.m_NumTiles; ++c)
			{
				const float Tx = P.m_MinX + (float)c * TileSize;
				const bool IsL = (c == 0);
				const bool IsR = (c == P.m_NumTiles - 1);
				DrawTile(IsL ? BT.m_TopL : (IsR ? BT.m_TopR : BT.m_Top), Tx, P.m_Y, TileSize, IsL && BT.m_TopLFlip);
				DrawTile(IsL ? BT.m_BotL : (IsR ? BT.m_BotR : BT.m_Bot), Tx, P.m_Y + TileSize, TileSize, IsL && BT.m_BotLFlip);
			}
		}

		Graphics()->QuadsEnd();
	}

	// --- RENDER LAYER 2.2: The 2 Selectable Favorite Server Portals (#4) ---
	for(int p = 0; p < 2; ++p)
	{
		const SMenuLobbyPortal &Portal = m_aMenuPortals[p];
		const vec2 Center = Portal.m_Pos;
		const ColorRGBA BaseCol = (p == 0) ? ColorRGBA(0.30f, 0.82f, 1.0f, 1.0f) : ColorRGBA(0.80f, 0.46f, 1.0f, 1.0f);
		const ColorRGBA CoreCol = (p == 0) ? ColorRGBA(0.76f, 0.96f, 1.0f, 1.0f) : ColorRGBA(1.0f, 0.80f, 0.96f, 1.0f);
		const float HoverScale = Portal.m_Hovered ? 1.14f : 1.0f;
		const float Pulse = (0.94f + 0.06f * std::sin(TimeSec * 3.0f + (float)p * 2.0f)) * HoverScale;
		const float Dim = Portal.m_HasServer ? 1.0f : 0.48f;

		if(m_GlowTex.IsValid())
		{
			Graphics()->TextureSet(m_GlowTex);
			Graphics()->BlendAdditive();
			Graphics()->QuadsBegin();
			Graphics()->QuadsSetRotation(0.0f);
			Graphics()->SetColor(BaseCol.r, BaseCol.g, BaseCol.b, (Portal.m_Hovered ? 0.55f : 0.36f) * Dim);
			IGraphics::CQuadItem Halo(Center.x, Center.y, 60.0f * Pulse, 64.0f * Pulse);
			Graphics()->QuadsDraw(&Halo, 1);
			Graphics()->SetColor(CoreCol.r, CoreCol.g, CoreCol.b, 0.34f * Dim);
			IGraphics::CQuadItem Core(Center.x, Center.y, 26.0f * Pulse, 30.0f * Pulse);
			Graphics()->QuadsDraw(&Core, 1);
			Graphics()->QuadsEnd();
			Graphics()->BlendNormal();
		}

		if(m_RingTex.IsValid())
		{
			Graphics()->TextureSet(m_RingTex);
			Graphics()->BlendAdditive();
			Graphics()->QuadsBegin();
			Graphics()->QuadsSetRotation(TimeSec * (p == 0 ? 1.8f : -1.8f));
			Graphics()->SetColor(BaseCol.r, BaseCol.g, BaseCol.b, 0.85f * Dim);
			IGraphics::CQuadItem OuterRing(Center.x, Center.y, 40.0f * Pulse, 44.0f * Pulse);
			Graphics()->QuadsDraw(&OuterRing, 1);
			Graphics()->QuadsSetRotation(-TimeSec * (p == 0 ? 2.6f : -2.6f));
			Graphics()->SetColor(CoreCol.r, CoreCol.g, CoreCol.b, 0.72f * Dim);
			IGraphics::CQuadItem InnerRing(Center.x, Center.y, 26.0f * Pulse, 28.0f * Pulse);
			Graphics()->QuadsDraw(&InnerRing, 1);
			Graphics()->QuadsEnd();
			Graphics()->QuadsSetRotation(0.0f);
			Graphics()->BlendNormal();
		}

		// Teleport charge ring when your own Tee stands inside the portal!
		if(Portal.m_Charge > 0.01f)
		{
			const float ChargeR = 23.0f;
			const int Segs = std::max(1, (int)(Portal.m_Charge * 24.0f));
			Graphics()->TextureClear();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.95f);
			for(int s = 0; s < Segs; ++s)
			{
				const float A0 = -pi * 0.5f + ((float)s / 24.0f) * 2.0f * pi;
				const float A1 = -pi * 0.5f + ((float)(s + 1) / 24.0f) * 2.0f * pi;
				const vec2 P0 = Center + vec2(std::cos(A0), std::sin(A0)) * (ChargeR + 2.0f);
				const vec2 P1 = Center + vec2(std::cos(A1), std::sin(A1)) * (ChargeR + 2.0f);
				const vec2 I0 = Center + vec2(std::cos(A0), std::sin(A0)) * (ChargeR - 1.5f);
				const vec2 I1 = Center + vec2(std::cos(A1), std::sin(A1)) * (ChargeR - 1.5f);
				IGraphics::CFreeformItem Arc(P0, P1, I0, I1);
				Graphics()->QuadsDrawFreeform(&Arc, 1);
			}
			Graphics()->QuadsEnd();
		}

		// Compact Portal label above the vortex
		char aTag[64];
		const bool HasCustomName = (Portal.m_aCustomName[0] != '\0');
		if(Portal.m_HasServer)
		{
			if(HasCustomName)
			{
				if(Portal.m_MaxPlayers > 0)
					str_format(aTag, sizeof(aTag), "%s (%d/%d)", Portal.m_aCustomName, Portal.m_NumPlayers, Portal.m_MaxPlayers);
				else
					str_copy(aTag, Portal.m_aCustomName);
			}
			else if(Portal.m_MaxPlayers > 0)
			{
				str_format(aTag, sizeof(aTag), "P%d (%d/%d)", p + 1, Portal.m_NumPlayers, Portal.m_MaxPlayers);
			}
			else
			{
				str_format(aTag, sizeof(aTag), "Portal %d", p + 1);
			}
		}
		else
		{
			if(HasCustomName)
				str_format(aTag, sizeof(aTag), "+ %s", Portal.m_aCustomName);
			else
				str_format(aTag, sizeof(aTag), "+ Portal %d", p + 1);
		}
		const float TagFont = Portal.m_Hovered ? 10.0f : 9.0f;
		const float TagW = TextRender()->TextWidth(TagFont, aTag);
		const float TagX = Center.x - TagW * 0.5f;
		const float TagY = Center.y - 34.0f;
		CUIRect TagPill = {TagX - 4.0f, TagY - 1.5f, TagW + 8.0f, TagFont + 3.0f};
		TagPill.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, Portal.m_Hovered ? 0.55f : 0.34f), IGraphics::CORNER_ALL, 4.0f);
		TextRender()->TextColor(Portal.m_HasServer ? ColorRGBA(CoreCol.r, CoreCol.g, CoreCol.b, 0.96f) : ColorRGBA(0.82f, 0.85f, 0.90f, 0.80f));
		TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.70f);
		TextRender()->Text(TagX, TagY, TagFont, aTag);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
	}

	// --- RENDER LAYER 2.5: Dust Puffs, Air-Jump Rings, Playful Trick Shots (#5), and Real DDNet Hooks ---
	for(const auto &Puff : m_vMenuLobbyPuffs)
	{
		const float T = std::clamp(Puff.m_Age / std::max(Puff.m_Life, 0.01f), 0.0f, 1.0f);
		const float R = mix(Puff.m_StartR, Puff.m_EndR, 1.0f - (1.0f - T) * (1.0f - T));
		const float A = Puff.m_Color.a * (1.0f - T);
		const IGraphics::CTextureHandle Tex = Puff.m_Ring ? m_RingTex : m_GlowTex;
		if(!Tex.IsValid() || A <= 0.01f)
			continue;
		Graphics()->TextureSet(Tex);
		Graphics()->BlendAdditive();
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetRotation(0.0f);
		Graphics()->SetColor(Puff.m_Color.r, Puff.m_Color.g, Puff.m_Color.b, A);
		IGraphics::CQuadItem Q(Puff.m_Pos.x, Puff.m_Pos.y, R * 2.0f, R * 2.0f);
		Graphics()->QuadsDraw(&Q, 1);
		Graphics()->QuadsEnd();
		Graphics()->BlendNormal();
	}

	// Render playful friend lasers & spinning grenades (#5)
	for(const auto &S : m_vMenuLobbyShots)
	{
		const float T = std::clamp(S.m_Age / std::max(S.m_Life, 0.01f), 0.0f, 1.0f);
		const float Fade = 1.0f - T;
		if(S.m_IsLaser)
		{
			const vec2 Diff = S.m_To - S.m_Pos;
			const float Len = length(Diff);
			if(Len > 2.0f)
			{
				const vec2 Dir = Diff / Len;
				const vec2 Perp(-Dir.y, Dir.x);
				if(m_GlowTex.IsValid())
				{
					Graphics()->TextureSet(m_GlowTex);
					Graphics()->BlendAdditive();
					Graphics()->QuadsBegin();
					Graphics()->QuadsSetSubsetFree(0.5f, 0.0f, 0.5f, 1.0f, 0.5f, 0.0f, 0.5f, 1.0f);
					const vec2 Off = Perp * (8.5f * Fade);
					Graphics()->SetColor(S.m_Color.r, S.m_Color.g, S.m_Color.b, 0.72f * Fade);
					IGraphics::CFreeformItem GlowBeam(S.m_Pos - Off, S.m_Pos + Off, S.m_To - Off, S.m_To + Off);
					Graphics()->QuadsDrawFreeform(&GlowBeam, 1);
					Graphics()->QuadsEnd();
					Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
					Graphics()->BlendNormal();
				}
				Graphics()->TextureClear();
				Graphics()->QuadsBegin();
				const vec2 CoreOff = Perp * (2.2f * Fade);
				Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.92f * Fade);
				IGraphics::CFreeformItem CoreBeam(S.m_Pos - CoreOff, S.m_Pos + CoreOff, S.m_To - CoreOff, S.m_To + CoreOff);
				Graphics()->QuadsDrawFreeform(&CoreBeam, 1);
				Graphics()->QuadsEnd();
			}
		}
		else
		{
			const IGraphics::CTextureHandle GrenTex = GameClient()->m_GameSkin.m_aSpriteWeaponProjectiles[WEAPON_GRENADE];
			if(GrenTex.IsValid())
			{
				Graphics()->TextureSet(GrenTex);
				Graphics()->QuadsBegin();
				Graphics()->QuadsSetRotation(S.m_Age * 10.0f);
				Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.96f);
				IGraphics::CQuadItem GQuad(S.m_Pos.x, S.m_Pos.y, 16.0f, 16.0f);
				Graphics()->QuadsDraw(&GQuad, 1);
				Graphics()->QuadsEnd();
				Graphics()->QuadsSetRotation(0.0f);
			}
		}
	}

	// Render real DDNet hook chains & heads for hooking Tees
	const IGraphics::CTextureHandle ChainTex = GameClient()->m_GameSkin.m_SpriteHookChain;
	const IGraphics::CTextureHandle HeadTex = GameClient()->m_GameSkin.m_SpriteHookHead;
	if(ChainTex.IsValid() && HeadTex.IsValid())
	{
		for(const auto &T : m_vMenuLobbyTees)
		{
			if(T.m_HookState <= 0)
				continue;
			const vec2 Start(T.m_Pos.x, T.m_Pos.y - 16.0f);
			const vec2 End = T.m_HookPos;
			const vec2 Diff = End - Start;
			const float Len = length(Diff);
			if(Len < 6.0f)
				continue;
			const float Angle = angle(Diff);
			const vec2 Dir = Diff / Len;

			Graphics()->TextureSet(ChainTex);
			Graphics()->QuadsBegin();
			Graphics()->QuadsSetRotation(Angle);
			Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.92f);
			for(float d = 14.0f; d < Len - 8.0f; d += 12.0f)
			{
				const vec2 P = Start + Dir * d;
				IGraphics::CQuadItem Link(P.x, P.y, 13.0f, 7.5f);
				Graphics()->QuadsDraw(&Link, 1);
			}
			Graphics()->QuadsEnd();

			Graphics()->TextureSet(HeadTex);
			Graphics()->QuadsBegin();
			Graphics()->QuadsSetRotation(Angle);
			Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.96f);
			IGraphics::CQuadItem Head(End.x, End.y, 14.0f, 9.0f);
			Graphics()->QuadsDraw(&Head, 1);
			Graphics()->QuadsEnd();
		}
		Graphics()->QuadsSetRotation(0.0f);
	}

	const char *pHoveredServer = (m_MenuLobbyHoveredIdx >= 0 && m_MenuLobbyHoveredIdx < NumTees && !m_vMenuLobbyTees[m_MenuLobbyHoveredIdx].m_IsSelf)
		? m_vMenuLobbyTees[m_MenuLobbyHoveredIdx].m_aServerAddress
		: "";

	// --- RENDER LAYER 3: Animated Online Friends + Playable Own Tee ---
	const float BaseTeeSize = 36.0f;
	struct SPlacedNameplate
	{
		float m_X0;
		float m_X1;
		float m_Y;
	};
	std::vector<SPlacedNameplate> vPlacedPlates;
	vPlacedPlates.reserve(m_vMenuLobbyTees.size());

	for(int i = 0; i < NumTees; ++i)
	{
		const SMenuLobbyTee &T = m_vMenuLobbyTees[i];
		const SMenuLobbyPlatform &Plat = aPlatforms[std::clamp(T.m_PlatformIdx, 0, 3)];
		const bool Hovered = (i == m_MenuLobbyHoveredIdx);
		const bool SameServerBuddy = (!Hovered && !T.m_IsSelf && pHoveredServer[0] != '\0' && str_comp(T.m_aServerAddress, pHoveredServer) == 0);
		const float TeeSize = BaseTeeSize * (1.0f + T.m_HoverAmount * 0.12f);
		const float FootOffset = TeeSize * 0.36f;
		const float Alpha = (T.m_Afk && !Hovered) ? 0.86f : 1.0f;

		const float FloorY = (T.m_Pos.x >= Plat.m_MinX && T.m_Pos.x <= Plat.m_MaxX && T.m_Pos.y <= Plat.m_Y + 4.0f) ? Plat.m_Y : GroundY;
		const float HeightAboveFloor = std::max(0.0f, FloorY - T.m_Pos.y);
		const float ShadowScale = std::clamp(1.0f - HeightAboveFloor / 150.0f, 0.30f, 1.0f);
		CUIRect FootShadow = {T.m_Pos.x - 12.0f * ShadowScale, FloorY - 1.5f, 24.0f * ShadowScale, 4.5f * ShadowScale};
		FootShadow.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.28f * ShadowScale), IGraphics::CORNER_ALL, 2.2f);

		if(T.m_HoverAmount > 0.01f || SameServerBuddy)
		{
			const float HaloA = Hovered ? (0.50f * T.m_HoverAmount) : 0.36f;
			const ColorRGBA HaloCol = Hovered ? ColorRGBA(0.42f, 0.90f, 1.0f, HaloA) : ColorRGBA(0.36f, 0.92f, 0.62f, HaloA);
			CUIRect Halo = {T.m_Pos.x - 16.0f, FloorY - 3.0f, 32.0f, 6.0f};
			Halo.Draw(HaloCol, IGraphics::CORNER_ALL, 3.0f);
		}

		CTeeRenderInfo TeeInfo;
		TeeInfo.m_Size = TeeSize;
		if(T.m_aSkin[0] != '\0')
		{
			TeeInfo.Apply(GameClient()->m_Skins.Find(T.m_aSkin));
			TeeInfo.ApplyColors(T.m_CustomSkinColors, T.m_ColorBody, T.m_ColorFeet);
		}
		else if(T.m_aaSkin7[protocol7::SKINPART_BODY][0] != '\0')
		{
			for(int Part = 0; Part < protocol7::NUM_SKINPARTS; ++Part)
			{
				GameClient()->m_Skins7.FindSkinPart(Part, T.m_aaSkin7[Part], true)->ApplyTo(TeeInfo.m_aSixup[g_Config.m_ClDummy]);
				GameClient()->m_Skins7.ApplyColorTo(TeeInfo.m_aSixup[g_Config.m_ClDummy], T.m_aUseCustomSkinColor7[Part], T.m_aCustomSkinColor7[Part], Part);
			}
		}
		else
		{
			TeeInfo.Apply(GameClient()->m_Skins.Find("default"));
			TeeInfo.ApplyColors(false, 0, 0);
		}

		CAnimState AnimState;
		AnimState.Set(&g_pData->m_aAnimations[ANIM_BASE], 0.0f);
		if(!T.m_Grounded)
			AnimState.Add(&g_pData->m_aAnimations[ANIM_INAIR], 0.0f, 1.0f);
		else if(T.m_Afk && !Hovered)
			AnimState.Add(T.m_LookDir.x < 0.0f ? &g_pData->m_aAnimations[ANIM_SIT_LEFT] : &g_pData->m_aAnimations[ANIM_SIT_RIGHT], 0.0f, 1.0f);
		else if(std::abs(T.m_Vel.x) > 5.0f)
			AnimState.Add(&g_pData->m_aAnimations[ANIM_WALK], T.m_WalkTime, 1.0f);
		else
			AnimState.Add(&g_pData->m_aAnimations[ANIM_IDLE], 0.0f, 1.0f);

		if(T.m_HammerSwing > 0.0f)
			AnimState.Add(&g_pData->m_aAnimations[ANIM_HAMMER_SWING], std::clamp(1.0f - T.m_HammerSwing / 0.24f, 0.0f, 1.0f), 1.0f);

		int Emote = Hovered ? EMOTE_HAPPY : (T.m_Afk ? EMOTE_BLINK : EMOTE_NORMAL);
		if(T.m_EmoteOverrideTimer > 0.0f)
			Emote = T.m_EmoteOverride;
		const vec2 RenderPos(T.m_Pos.x, T.m_Pos.y - FootOffset);
		RenderTools()->RenderTee(&AnimState, &TeeInfo, Emote, T.m_LookDir, RenderPos, Alpha);

		// #5: Draw equipped playful weapon sprite beside Tee!
		if(T.m_Weapon >= 0 && T.m_Weapon < NUM_WEAPONS && T.m_WeaponTimer > 0.0f)
		{
			const IGraphics::CTextureHandle WepTex = GameClient()->m_GameSkin.m_aSpriteWeapons[T.m_Weapon];
			if(WepTex.IsValid())
			{
				const float WepAlpha = std::clamp(T.m_WeaponTimer * 2.5f, 0.0f, 1.0f) * Alpha;
				float WepAng = angle(T.m_LookDir);
				const bool FlipY = T.m_LookDir.x < 0.0f;
				if(T.m_Weapon == WEAPON_HAMMER && T.m_HammerSwing > 0.0f)
				{
					const float SwingT = 1.0f - (T.m_HammerSwing / 0.24f);
					WepAng += (FlipY ? -1.0f : 1.0f) * std::sin(SwingT * pi) * 1.45f;
				}
				const vec2 WepPos = RenderPos + T.m_LookDir * (T.m_Weapon == WEAPON_HAMMER ? 11.0f : 13.0f);
				const float WepW = (T.m_Weapon == WEAPON_HAMMER) ? 24.0f : 32.0f;
				const float WepH = (T.m_Weapon == WEAPON_HAMMER) ? 18.0f : 16.0f;
				Graphics()->TextureSet(WepTex);
				Graphics()->QuadsBegin();
				Graphics()->QuadsSetRotation(WepAng);
				Graphics()->QuadsSetSubset(0.0f, FlipY ? 1.0f : 0.0f, 1.0f, FlipY ? 0.0f : 1.0f);
				Graphics()->SetColor(1.0f, 1.0f, 1.0f, WepAlpha);
				IGraphics::CQuadItem WepQuad(WepPos.x, WepPos.y, WepW, WepH);
				Graphics()->QuadsDraw(&WepQuad, 1);
				Graphics()->QuadsEnd();
				Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
				Graphics()->QuadsSetRotation(0.0f);
			}
		}

		// Real DDNet Emoticon Bubble
		if(T.m_Emoticon >= 0 && T.m_Emoticon < NUM_EMOTICONS && T.m_EmoticonTimer > 0.0f)
		{
			const IGraphics::CTextureHandle EmoTex = GameClient()->m_EmoticonsSkin.m_aSpriteEmoticons[T.m_Emoticon];
			if(EmoTex.IsValid())
			{
				const float FadeA = std::clamp(T.m_EmoticonTimer * 2.2f, 0.0f, 1.0f);
				const float PopScale = std::min(1.0f, 0.72f + (1.0f - std::clamp(T.m_EmoticonTimer / 2.2f, 0.0f, 1.0f)) * 0.35f);
				const float EmoSize = 20.0f * PopScale;
				const float FloatY = (T.m_Emoticon == EMOTICON_ZZZ) ? (1.0f - std::clamp(T.m_EmoticonTimer / 2.4f, 0.0f, 1.0f)) * 12.0f : std::sin(TimeSec * 4.5f + (float)i) * 2.0f;
				Graphics()->TextureSet(EmoTex);
				Graphics()->QuadsBegin();
				Graphics()->QuadsSetRotation(0.0f);
				Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.92f * FadeA);
				IGraphics::CQuadItem EmoQuad(RenderPos.x + 15.0f, RenderPos.y - 22.0f - FloatY, EmoSize, EmoSize);
				Graphics()->QuadsDraw(&EmoQuad, 1);
				Graphics()->QuadsEnd();
			}
		}

		// Crisp DDNet nameplate above the Tee
		const float NameFont = (Hovered || SameServerBuddy) ? 11.0f : 10.0f;
		const float NameW = TextRender()->TextWidth(NameFont, T.m_aName);
		const float DotSize = 5.0f;
		const float TotalW = DotSize + 3.5f + NameW;
		const float PlateX = T.m_Pos.x - TotalW * 0.5f;
		float PlateY = T.m_Pos.y - TeeSize - 11.0f;

		for(int Pass = 0; Pass < 6; ++Pass)
		{
			bool Collided = false;
			for(const auto &P : vPlacedPlates)
			{
				if(PlateX - 4.0f < P.m_X1 && PlateX + TotalW + 4.0f > P.m_X0 && std::abs(PlateY - P.m_Y) < 12.5f)
				{
					PlateY -= 13.0f;
					Collided = true;
					break;
				}
			}
			if(!Collided)
				break;
		}
		vPlacedPlates.push_back({PlateX - 4.0f, PlateX + TotalW + 4.0f, PlateY});

		if(T.m_HoverAmount > 0.02f || SameServerBuddy)
		{
			const float PillA = Hovered ? (0.50f * T.m_HoverAmount) : 0.36f;
			CUIRect Pill = {PlateX - 4.0f, PlateY - 2.0f, TotalW + 8.0f, NameFont + 4.0f};
			Pill.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, PillA), IGraphics::CORNER_ALL, 4.0f);
		}

		const ColorRGBA DotCol = T.m_IsSelf ? ColorRGBA(0.55f, 0.80f, 1.0f, 0.95f) :
			(T.m_Afk ? ColorRGBA(0.95f, 0.72f, 0.25f, 0.92f) : ColorRGBA(0.32f, 0.92f, 0.48f, 0.96f));
		if(m_MenuDotTex.IsValid())
		{
			const float DrawSize = DotSize * 1.25f;
			Graphics()->TextureSet(m_MenuDotTex);
			Graphics()->QuadsBegin();
			Graphics()->SetColor(DotCol);
			IGraphics::CQuadItem DotQuad(PlateX + DotSize * 0.5f, PlateY + NameFont * 0.5f + 0.5f, DrawSize, DrawSize);
			Graphics()->QuadsDraw(&DotQuad, 1);
			Graphics()->QuadsEnd();
		}
		else
		{
			CUIRect DotRect = {PlateX, PlateY + (NameFont - DotSize) * 0.5f + 0.5f, DotSize, DotSize};
			DotRect.Draw(DotCol, IGraphics::CORNER_ALL, DotSize * 0.5f);
		}

		TextRender()->TextColor(1.0f, 1.0f, 1.0f, (Hovered || SameServerBuddy) ? 1.0f : 0.92f);
		TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.72f);
		TextRender()->Text(PlateX + DotSize + 3.5f, PlateY, NameFont, T.m_aName);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
	}
}

void CJustClient::RenderMenuFriendLobbyOverlay(const CUIRect &MainView)
{
	if(!g_Config.m_JcMenuFriendLobby)
		return;

	// Top-right online friends badge + spinning anti-aliased refresh icon
	const bool Refreshing = ServerBrowser()->IsRefreshing();
	char aBadgeText[64];
	if(Refreshing && m_MenuLobbyOnlineCount == 0)
		str_copy(aBadgeText, "Searching friends...");
	else if(m_MenuLobbyOnlineCount == 1)
		str_copy(aBadgeText, "1 friend online");
	else
		str_format(aBadgeText, sizeof(aBadgeText), "%d friends online", m_MenuLobbyOnlineCount);

	const float BadgeFont = 11.0f;
	const float TextW = TextRender()->TextWidth(BadgeFont, aBadgeText);
	const float BadgeH = 22.0f;
	const float RefreshBtnW = 22.0f;
	const float BadgeW = 10.0f + 6.0f + 6.0f + TextW + 8.0f + RefreshBtnW + 4.0f;

	CUIRect BadgeRect = {MainView.x + MainView.w - BadgeW - 6.0f, MainView.y + 4.0f, BadgeW, BadgeH};
	m_MenuLobbyBadgeRect = BadgeRect;
	BadgeRect.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.34f), IGraphics::CORNER_ALL, 6.0f);

	CUIRect DotArea, TextArea, RefreshBtn;
	BadgeRect.VSplitRight(RefreshBtnW + 2.0f, &TextArea, &RefreshBtn);
	RefreshBtn.Margin(2.0f, &RefreshBtn);
	TextArea.VSplitLeft(18.0f, &DotArea, &TextArea);

	const ColorRGBA StatusDotCol = Refreshing ? ColorRGBA(0.45f, 0.78f, 1.0f, 0.95f) :
		(m_MenuLobbyOnlineCount > 0 ? ColorRGBA(0.32f, 0.92f, 0.48f, 0.98f) : ColorRGBA(0.60f, 0.64f, 0.70f, 0.85f));
	if(m_MenuDotTex.IsValid())
	{
		Graphics()->TextureSet(m_MenuDotTex);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(StatusDotCol);
		IGraphics::CQuadItem DotQuad(DotArea.x + 10.0f, DotArea.y + DotArea.h * 0.5f, 7.5f, 7.5f);
		Graphics()->QuadsDraw(&DotQuad, 1);
		Graphics()->QuadsEnd();
	}
	else
	{
		CUIRect Dot = {DotArea.x + 7.0f, DotArea.y + (DotArea.h - 6.0f) * 0.5f, 6.0f, 6.0f};
		Dot.Draw(StatusDotCol, IGraphics::CORNER_ALL, 3.0f);
	}

	SLabelProperties BadgeLabelProps;
	BadgeLabelProps.SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.94f));
	Ui()->DoLabel(&TextArea, aBadgeText, BadgeFont, TEXTALIGN_ML, BadgeLabelProps);

	static CButtonContainer s_LobbyRefreshBtn;
	const float Dt = std::clamp(Client()->RenderFrameTime(), 0.0f, 0.05f);
	constexpr float TwoPi = 2.0f * pi;

	if(GameClient()->m_Menus.DoButton_Menu(&s_LobbyRefreshBtn, "", 0, &RefreshBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, ColorRGBA(1.0f, 1.0f, 1.0f, 0.12f)))
	{
		ServerBrowser()->Refresh(IServerBrowser::TYPE_INTERNET);
		m_MenuLobbyLastAutoRefresh = time();
		m_MenuLobbyLastSync = 0;
		m_MenuLobbyRefreshSpinTarget = std::max(m_MenuLobbyRefreshSpinTarget, m_MenuLobbyRefreshSpin) + TwoPi;
	}

	if(Refreshing)
		m_MenuLobbyRefreshSpinTarget = std::max(m_MenuLobbyRefreshSpinTarget, m_MenuLobbyRefreshSpin) + 6.4f * Dt;
	else if(m_MenuLobbyWasRefreshing)
		m_MenuLobbyRefreshSpinTarget = std::max(m_MenuLobbyRefreshSpinTarget, std::ceil(m_MenuLobbyRefreshSpin / TwoPi) * TwoPi);
	m_MenuLobbyWasRefreshing = Refreshing;

	m_MenuLobbyRefreshSpin += (m_MenuLobbyRefreshSpinTarget - m_MenuLobbyRefreshSpin) * std::clamp(Dt * 8.5f, 0.0f, 1.0f);
	if(!Refreshing && std::abs(m_MenuLobbyRefreshSpinTarget - m_MenuLobbyRefreshSpin) < 0.005f)
	{
		m_MenuLobbyRefreshSpin = 0.0f;
		m_MenuLobbyRefreshSpinTarget = 0.0f;
	}

	if(m_MenuRefreshTex.IsValid())
	{
		const vec2 Center(RefreshBtn.x + RefreshBtn.w * 0.5f, RefreshBtn.y + RefreshBtn.h * 0.5f);
		const float IconSize = std::min(RefreshBtn.w, RefreshBtn.h) * 0.86f;
		const bool BtnHot = Ui()->HotItem() == &s_LobbyRefreshBtn;
		const float IconAlpha = (BtnHot || Refreshing) ? 0.98f : 0.88f;

		Graphics()->TextureSet(m_MenuRefreshTex);
		Graphics()->QuadsBegin();
		Graphics()->QuadsSetRotation(m_MenuLobbyRefreshSpin);
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, IconAlpha);
		IGraphics::CQuadItem IconQuad(Center.x, Center.y, IconSize, IconSize);
		Graphics()->QuadsDraw(&IconQuad, 1);
		Graphics()->QuadsEnd();
		Graphics()->QuadsSetRotation(0.0f);
	}

	// Subtle, unobtrusive sandbox control & portal discovery hint tucked into the bottom dirt strip
	if(m_MenuLobbyPortalPickerSlot < 0)
	{
		const float HintX = std::max(MainView.x + 290.0f, m_MenuLobbyArenaLeft + 8.0f);
		const float MaxHintW = (MainView.x + MainView.w - 246.0f) - HintX;
		if(MaxHintW >= 180.0f)
		{
			struct SHintToken
			{
				const char *m_pKey;
				const char *m_pText;
			};
			static constexpr SHintToken s_aFullTokens[] = {
				{"WASD", "Move"},
				{"Space", "Jump"},
				{"RMB", "Hook"},
				{nullptr, "Walk into portals to join"},
			};
			static constexpr SHintToken s_aShortTokens[] = {
				{"WASD", "Move"},
				{"RMB", "Hook"},
				{nullptr, "Enter portals"},
			};

			const float HintFont = 9.2f;
			const float KeyFont = 8.4f;
			auto MeasureTokens = [&](const SHintToken *pToks, int Count) -> float {
				float W = 12.0f; // left + right outer padding
				for(int i = 0; i < Count; ++i)
				{
					if(i > 0)
						W += 11.0f; // separator dot spacing
					if(pToks[i].m_pKey)
						W += TextRender()->TextWidth(KeyFont, pToks[i].m_pKey) + 8.0f + 4.0f;
					if(pToks[i].m_pText)
						W += TextRender()->TextWidth(HintFont, pToks[i].m_pText);
				}
				return W;
			};

			const float FullW = MeasureTokens(s_aFullTokens, 4);
			const bool UseFull = (FullW <= MaxHintW);
			const SHintToken *pTokens = UseFull ? s_aFullTokens : s_aShortTokens;
			const int TokenCount = UseFull ? 4 : 3;
			const float PillW = UseFull ? FullW : MeasureTokens(s_aShortTokens, 3);

			if(PillW <= MaxHintW)
			{
				const float PillH = 19.0f;
				const CUIRect HintRect = {HintX, MainView.y + MainView.h - PillH - 7.0f, PillW, PillH};
				const bool HintHover = HintRect.Inside(Ui()->MousePos());
				const float TargetA = HintHover ? 0.94f : (m_MenuLobbyUserUsedControls ? 0.36f : 0.76f);
				m_MenuLobbyHintAlpha += (TargetA - m_MenuLobbyHintAlpha) * std::clamp(Dt * 4.5f, 0.0f, 1.0f);
				const float A = m_MenuLobbyHintAlpha;

				HintRect.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.32f * A), IGraphics::CORNER_ALL, 5.0f);

				float CurX = HintRect.x + 6.0f;
				const float CenterY = HintRect.y + HintRect.h * 0.5f;
				for(int i = 0; i < TokenCount; ++i)
				{
					if(i > 0)
					{
						const char *pSep = "·";
						const float SepW = TextRender()->TextWidth(HintFont, pSep);
						TextRender()->TextColor(0.80f, 0.84f, 0.90f, 0.45f * A);
						TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.40f * A);
						TextRender()->Text(CurX + (11.0f - SepW) * 0.5f, CenterY - HintFont * 0.54f, HintFont, pSep);
						CurX += 11.0f;
					}
					if(pTokens[i].m_pKey)
					{
						const float KeyTextW = TextRender()->TextWidth(KeyFont, pTokens[i].m_pKey);
						const float CapW = KeyTextW + 8.0f;
						const float CapH = 13.0f;
						CUIRect Cap = {CurX, CenterY - CapH * 0.5f, CapW, CapH};
						Cap.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f * A), IGraphics::CORNER_ALL, 3.0f);
						TextRender()->TextColor(0.95f, 0.97f, 1.0f, 0.92f * A);
						TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.50f * A);
						TextRender()->Text(CurX + 4.0f, CenterY - KeyFont * 0.56f, KeyFont, pTokens[i].m_pKey);
						CurX += CapW + 4.0f;
					}
					if(pTokens[i].m_pText)
					{
						const float TextWidth = TextRender()->TextWidth(HintFont, pTokens[i].m_pText);
						TextRender()->TextColor(0.86f, 0.90f, 0.95f, 0.84f * A);
						TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.52f * A);
						TextRender()->Text(CurX, CenterY - HintFont * 0.54f, HintFont, pTokens[i].m_pText);
						CurX += TextWidth;
					}
				}
				TextRender()->TextColor(TextRender()->DefaultTextColor());
				TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
			}
		}
	}

	// #4: Favorite Server & Portal Name Picker Modal when user clicks an empty portal or right-clicks a portal
	if(m_MenuLobbyPortalPickerSlot >= 0 && m_MenuLobbyPortalPickerSlot < 2)
	{
		const CUIRect *pScreen = Ui()->Screen();
		pScreen->Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.45f), IGraphics::CORNER_NONE, 0.0f);

		const float ModalW = 396.0f;
		const float ModalH = 344.0f;
		CUIRect Modal = {(pScreen->w - ModalW) * 0.5f, (pScreen->h - ModalH) * 0.5f, ModalW, ModalH};
		Modal.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.16f), IGraphics::CORNER_ALL, 8.0f);
		CUIRect Inner;
		Modal.Margin(1.0f, &Inner);
		Inner.Draw(ColorRGBA(0.08f, 0.10f, 0.14f, 0.96f), IGraphics::CORNER_ALL, 7.0f);
		Inner.Margin(12.0f, &Inner);

		auto ClosePicker = [&]() {
			m_MenuPortalNameInput.Deactivate();
			m_MenuLobbyPortalPickerSlot = -1;
		};

		CUIRect Header, CloseBtn;
		Inner.HSplitTop(22.0f, &Header, &Inner);
		Header.VSplitRight(22.0f, &Header, &CloseBtn);
		char aTitle[64];
		str_format(aTitle, sizeof(aTitle), "Portal %d — Name & Favorite Server", m_MenuLobbyPortalPickerSlot + 1);
		Ui()->DoLabel(&Header, aTitle, 13.5f, TEXTALIGN_ML);

		static CButtonContainer s_PortalCloseBtn;
		if(GameClient()->m_Menus.DoButton_Menu(&s_PortalCloseBtn, "×", 0, &CloseBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, ColorRGBA(1.0f, 1.0f, 1.0f, 0.12f)) || Input()->KeyPress(KEY_ESCAPE))
		{
			ClosePicker();
			return;
		}

		// Editable custom portal name (live-saved to jc_menu_portal1_name / jc_menu_portal2_name)
		Inner.HSplitTop(8.0f, nullptr, &Inner);
		CUIRect NameRow, NameLabel, NameBox;
		Inner.HSplitTop(22.0f, &NameRow, &Inner);
		NameRow.VSplitLeft(86.0f, &NameLabel, &NameBox);
		SLabelProperties NameLblProps;
		NameLblProps.SetColor(ColorRGBA(0.84f, 0.88f, 0.94f, 0.92f));
		Ui()->DoLabel(&NameLabel, "Portal Name:", 11.0f, TEXTALIGN_ML, NameLblProps);
		if(Ui()->DoClearableEditBox(&m_MenuPortalNameInput, &NameBox, 11.0f))
		{
			if(m_MenuLobbyPortalPickerSlot == 0)
				str_copy(g_Config.m_JcMenuPortal1Name, m_MenuPortalNameInput.GetString());
			else
				str_copy(g_Config.m_JcMenuPortal2Name, m_MenuPortalNameInput.GetString());
			str_copy(m_aMenuPortals[m_MenuLobbyPortalPickerSlot].m_aCustomName, m_MenuPortalNameInput.GetString());
		}

		Inner.HSplitTop(8.0f, nullptr, &Inner);

		// Gather all Favorite Servers from ServerBrowser (fall back to Recent Servers if no favorites exist)
		struct SPickEntry
		{
			std::string m_Addr;
			std::string m_Name;
			std::string m_Map;
			int m_Players;
			int m_MaxPlayers;
			int m_Latency;
		};
		std::vector<SPickEntry> vChoices;
		const int NumSrv = ServerBrowser()->NumServers();
		for(int s = 0; s < NumSrv; ++s)
		{
			const CServerInfo *pSrv = ServerBrowser()->Get(s);
			if(!pSrv || pSrv->m_Favorite == TRISTATE::NONE)
				continue;
			vChoices.push_back({pSrv->m_aAddress, pSrv->m_aName, pSrv->m_aMap, pSrv->m_NumPlayers, pSrv->m_MaxPlayers, pSrv->m_Latency});
		}
		bool ShowingRecentFallback = false;
		if(vChoices.empty() && !m_vHistory.empty())
		{
			ShowingRecentFallback = true;
			for(const auto &H : m_vHistory)
				vChoices.push_back({H.m_Addr, H.m_ServerName.empty() ? H.m_Addr : H.m_ServerName, H.m_MapName, 0, 0, 0});
		}

		if(ShowingRecentFallback)
		{
			CUIRect NoteRow;
			Inner.HSplitTop(15.0f, &NoteRow, &Inner);
			SLabelProperties NoteProps;
			NoteProps.SetColor(ColorRGBA(0.75f, 0.80f, 0.88f, 0.82f));
			Ui()->DoLabel(&NoteRow, "No favorites found yet — showing recent servers:", 10.0f, TEXTALIGN_ML, NoteProps);
			Inner.HSplitTop(4.0f, nullptr, &Inner);
		}

		CUIRect ListRect, BottomRow;
		Inner.HSplitBottom(24.0f, &ListRect, &BottomRow);
		ListRect.HSplitBottom(8.0f, &ListRect, nullptr);

		auto AssignPortal = [&](const char *pAddr, bool ClearName = false) {
			if(m_MenuLobbyPortalPickerSlot == 0)
			{
				str_copy(g_Config.m_JcMenuPortal1, pAddr);
				if(ClearName)
					g_Config.m_JcMenuPortal1Name[0] = '\0';
				else
					str_copy(g_Config.m_JcMenuPortal1Name, m_MenuPortalNameInput.GetString());
			}
			else
			{
				str_copy(g_Config.m_JcMenuPortal2, pAddr);
				if(ClearName)
					g_Config.m_JcMenuPortal2Name[0] = '\0';
				else
					str_copy(g_Config.m_JcMenuPortal2Name, m_MenuPortalNameInput.GetString());
			}
			m_MenuLobbyLastSync = 0;
			ClosePicker();
		};

		if(vChoices.empty())
		{
			SLabelProperties EmptyProps;
			EmptyProps.SetColor(ColorRGBA(0.74f, 0.78f, 0.84f, 0.85f));
			Ui()->DoLabel(&ListRect, "Add servers to Favorites in the Server Browser first.", 11.0f, TEXTALIGN_MC, EmptyProps);
		}
		else
		{
			static CListBox s_PortalListBox;
			static int s_SelectedPick = 0;
			s_SelectedPick = std::clamp(s_SelectedPick, 0, (int)vChoices.size() - 1);
			s_PortalListBox.SetActive(!m_MenuPortalNameInput.IsActive());
			s_PortalListBox.DoStart(26.0f, (int)vChoices.size(), 1, 3, s_SelectedPick, &ListRect, true);
			for(size_t i = 0; i < vChoices.size(); ++i)
			{
				const CListboxItem Item = s_PortalListBox.DoNextItem(reinterpret_cast<const void *>(static_cast<uintptr_t>(0x7D4000 + i)), (int)i == s_SelectedPick);
				if(!Item.m_Visible)
					continue;
				CUIRect R = Item.m_Rect;
				R.VMargin(6.0f, &R);
				CUIRect LeftInfo, RightMeta;
				R.VSplitRight(78.0f, &LeftInfo, &RightMeta);
				CUIRect TopName, SubMap;
				LeftInfo.HSplitTop(14.0f, &TopName, &SubMap);

				SLabelProperties NameProps;
				NameProps.SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
				NameProps.m_MaxWidth = TopName.w;
				NameProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&TopName, vChoices[i].m_Name.c_str(), 10.8f, TEXTALIGN_ML, NameProps);

				SLabelProperties MapProps;
				MapProps.SetColor(ColorRGBA(0.70f, 0.82f, 0.94f, 0.85f));
				MapProps.m_MaxWidth = SubMap.w;
				MapProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&SubMap, vChoices[i].m_Map.c_str(), 9.2f, TEXTALIGN_ML, MapProps);

				if(vChoices[i].m_MaxPlayers > 0)
				{
					char aMeta[32];
					str_format(aMeta, sizeof(aMeta), "%d/%d • %dms", vChoices[i].m_Players, vChoices[i].m_MaxPlayers, std::max(0, vChoices[i].m_Latency));
					SLabelProperties MetaProps;
					MetaProps.SetColor(ColorRGBA(0.80f, 0.88f, 0.84f, 0.90f));
					Ui()->DoLabel(&RightMeta, aMeta, 9.4f, TEXTALIGN_MR, MetaProps);
				}
			}
			const int NewSel = s_PortalListBox.DoEnd();
			if(NewSel >= 0 && NewSel < (int)vChoices.size())
				s_SelectedPick = NewSel;
			if(s_PortalListBox.WasItemActivated() && s_SelectedPick >= 0 && s_SelectedPick < (int)vChoices.size())
			{
				AssignPortal(vChoices[s_SelectedPick].m_Addr.c_str());
				return;
			}

			CUIRect SelectBtn, ClearBtn;
			BottomRow.VSplitMid(&ClearBtn, &SelectBtn, 8.0f);
			static CButtonContainer s_PortalClearBtn, s_PortalSelectBtn;
			if(GameClient()->m_Menus.DoButton_Menu(&s_PortalClearBtn, "Clear Portal", 0, &ClearBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f))
			{
				AssignPortal("", true);
				return;
			}
			if(GameClient()->m_Menus.DoButton_Menu(&s_PortalSelectBtn, "Set Portal", 0, &SelectBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f))
			{
				AssignPortal(vChoices[s_SelectedPick].m_Addr.c_str());
				return;
			}
		}
		if(vChoices.empty())
		{
			static CButtonContainer s_PortalClearOnlyBtn;
			if(GameClient()->m_Menus.DoButton_Menu(&s_PortalClearOnlyBtn, "Clear Portal", 0, &BottomRow, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f))
				AssignPortal("", true);
		}
		return;
	}

	// #4: Hover tooltip for Portal 1 / Portal 2
	if(m_MenuLobbyHoveredPortal >= 0 && m_MenuLobbyHoveredPortal < 2)
	{
		const SMenuLobbyPortal &Portal = m_aMenuPortals[m_MenuLobbyHoveredPortal];
		const float CardW = 256.0f;
		const float CardH = Portal.m_HasServer ? 74.0f : 48.0f;
		const float CardX = std::clamp(Portal.m_Pos.x - CardW * 0.5f, MainView.x + 8.0f, MainView.x + MainView.w - CardW - 8.0f);
		const float CardY = std::clamp(Portal.m_Pos.y - 44.0f - CardH, MainView.y + 32.0f, MainView.y + MainView.h - CardH - 8.0f);

		CUIRect Outer = {CardX, CardY, CardW, CardH};
		Outer.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f), IGraphics::CORNER_ALL, 6.0f);
		CUIRect Card;
		Outer.Margin(1.0f, &Card);
		Card.Draw(ColorRGBA(0.06f, 0.08f, 0.11f, 0.92f), IGraphics::CORNER_ALL, 5.0f);
		CUIRect Inner;
		Card.Margin(7.0f, &Inner);

		CUIRect Row1;
		Inner.HSplitTop(15.0f, &Row1, &Inner);
		char aHead[64];
		if(Portal.m_aCustomName[0] != '\0')
			str_copy(aHead, Portal.m_aCustomName);
		else
			str_format(aHead, sizeof(aHead), "Favorite Portal %d", m_MenuLobbyHoveredPortal + 1);
		SLabelProperties HProps;
		HProps.SetColor(m_MenuLobbyHoveredPortal == 0 ? ColorRGBA(0.55f, 0.90f, 1.0f, 1.0f) : ColorRGBA(0.88f, 0.65f, 1.0f, 1.0f));
		HProps.m_MaxWidth = Row1.w;
		HProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&Row1, aHead, 11.2f, TEXTALIGN_ML, HProps);

		if(!Portal.m_HasServer)
		{
			Inner.HSplitTop(3.0f, nullptr, &Inner);
			SLabelProperties SubP;
			SubP.SetColor(ColorRGBA(0.80f, 0.84f, 0.88f, 0.88f));
			Ui()->DoLabel(&Inner, "Click to name & assign a favorite server", 9.6f, TEXTALIGN_ML, SubP);
			return;
		}

		Inner.HSplitTop(3.0f, nullptr, &Inner);
		CUIRect Row2;
		Inner.HSplitTop(13.0f, &Row2, &Inner);
		SLabelProperties NameP;
		NameP.SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
		NameP.m_MaxWidth = Row2.w;
		NameP.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&Row2, Portal.m_aName[0] ? Portal.m_aName : Portal.m_aAddress, 10.2f, TEXTALIGN_ML, NameP);

		Inner.HSplitTop(2.0f, nullptr, &Inner);
		CUIRect Row3, PingR;
		Inner.HSplitTop(13.0f, &Row3, &Inner);
		Row3.VSplitRight(42.0f, &Row3, &PingR);
		char aMapLine[128];
		if(Portal.m_MaxPlayers > 0)
			str_format(aMapLine, sizeof(aMapLine), "%s (%d/%d)", Portal.m_aMap[0] ? Portal.m_aMap : "-", Portal.m_NumPlayers, Portal.m_MaxPlayers);
		else
			str_copy(aMapLine, Portal.m_aAddress);
		SLabelProperties MetaP;
		MetaP.SetColor(ColorRGBA(0.82f, 0.86f, 0.90f, 0.90f));
		MetaP.m_MaxWidth = Row3.w;
		MetaP.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&Row3, aMapLine, 9.5f, TEXTALIGN_ML, MetaP);

		if(Portal.m_MaxPlayers > 0)
		{
			char aPing[24];
			str_format(aPing, sizeof(aPing), "%d ms", std::max(0, Portal.m_Latency));
			SLabelProperties PingP;
			PingP.SetColor(Portal.m_Latency < 60 ? ColorRGBA(0.42f, 0.92f, 0.54f, 0.96f) : (Portal.m_Latency < 120 ? ColorRGBA(0.98f, 0.82f, 0.36f, 0.96f) : ColorRGBA(0.96f, 0.44f, 0.42f, 0.96f)));
			Ui()->DoLabel(&PingR, aPing, 9.5f, TEXTALIGN_MR, PingP);
		}

		Inner.HSplitTop(2.0f, nullptr, &Inner);
		SLabelProperties HintP;
		HintP.SetColor(ColorRGBA(0.72f, 0.76f, 0.82f, 0.75f));
		Ui()->DoLabel(&Inner, "Double-click / enter to join • Right-click to edit", 8.6f, TEXTALIGN_ML, HintP);
		return;
	}

	// #6: Hover / Nearby Personal Record & Activity Board for the Wooden Signpost!
	if(m_MenuLobbySignHovered || m_MenuLobbySelfNearSign)
	{
		const int RecentCount = std::min((int)m_vHistory.size(), 3);
		const float CardW = 246.0f;
		const float CardH = 82.0f + (RecentCount > 0 ? (14.0f + (float)RecentCount * 12.5f) : 0.0f);
		const float CardX = std::clamp(m_MenuLobbySignPos.x - CardW * 0.5f, MainView.x + 8.0f, MainView.x + MainView.w - CardW - 8.0f);
		const float CardY = std::clamp(m_MenuLobbySignPos.y - 54.0f - CardH, MainView.y + 32.0f, MainView.y + MainView.h - CardH - 8.0f);

		CUIRect Outer = {CardX, CardY, CardW, CardH};
		Outer.Draw(ColorRGBA(0.95f, 0.82f, 0.50f, 0.30f), IGraphics::CORNER_ALL, 6.0f);
		CUIRect Card;
		Outer.Margin(1.0f, &Card);
		Card.Draw(ColorRGBA(0.08f, 0.07f, 0.06f, 0.92f), IGraphics::CORNER_ALL, 5.0f);
		CUIRect Inner;
		Card.Margin(8.0f, &Inner);

		CUIRect RowTitle;
		Inner.HSplitTop(15.0f, &RowTitle, &Inner);
		char aSignTitle[64];
		str_format(aSignTitle, sizeof(aSignTitle), "Personal Board • %s", BiomeDisplayName(m_MenuLobbyActiveBiome));
		SLabelProperties TitleP;
		TitleP.SetColor(ColorRGBA(1.0f, 0.88f, 0.54f, 0.98f));
		Ui()->DoLabel(&RowTitle, aSignTitle, 11.2f, TEXTALIGN_ML, TitleP);
		Inner.HSplitTop(4.0f, nullptr, &Inner);

		auto AddStatLine = [&](const char *pKey, const char *pVal) {
			CUIRect R, K, V;
			Inner.HSplitTop(13.0f, &R, &Inner);
			R.VSplitMid(&K, &V);
			SLabelProperties KP;
			KP.SetColor(ColorRGBA(0.76f, 0.78f, 0.82f, 0.90f));
			Ui()->DoLabel(&K, pKey, 9.6f, TEXTALIGN_ML, KP);
			SLabelProperties VP;
			VP.SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f));
			Ui()->DoLabel(&V, pVal, 9.6f, TEXTALIGN_MR, VP);
		};

		const int TotalSec = (int)m_Session.m_PlayTimeSec;
		char aBuf[64];
		str_format(aBuf, sizeof(aBuf), "%dh %02dm %02ds", TotalSec / 3600, (TotalSec / 60) % 60, TotalSec % 60);
		AddStatLine("Session Playtime", aBuf);
		str_format(aBuf, sizeof(aBuf), "%d / %d", m_Session.m_Finishes, m_Session.m_MapsPlayed);
		AddStatLine("Finishes / Maps", aBuf);
		str_format(aBuf, sizeof(aBuf), "%.1f tiles/s", m_Session.m_MaxSpeedTilesPerSec);
		AddStatLine("Top Speed", aBuf);
		str_format(aBuf, sizeof(aBuf), "%.0f ms", m_Session.m_AvgPingMs);
		AddStatLine("Avg Ping", aBuf);

		if(RecentCount > 0)
		{
			Inner.HSplitTop(4.0f, nullptr, &Inner);
			CUIRect RecHdr;
			Inner.HSplitTop(12.0f, &RecHdr, &Inner);
			SLabelProperties RecHP;
			RecHP.SetColor(ColorRGBA(0.68f, 0.86f, 1.0f, 0.90f));
			Ui()->DoLabel(&RecHdr, "Recent Maps", 9.4f, TEXTALIGN_ML, RecHP);
			for(int r = 0; r < RecentCount; ++r)
			{
				CUIRect R;
				Inner.HSplitTop(12.5f, &R, &Inner);
				const auto &H = m_vHistory[r];
				char aLine[96];
				str_format(aLine, sizeof(aLine), "• %s (%dm)", H.m_MapName.empty() ? H.m_ServerName.c_str() : H.m_MapName.c_str(), std::max(1, H.m_DurationSec / 60));
				SLabelProperties LineP;
				LineP.SetColor(ColorRGBA(0.88f, 0.90f, 0.94f, 0.88f));
				LineP.m_MaxWidth = R.w;
				LineP.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&R, aLine, 9.2f, TEXTALIGN_ML, LineP);
			}
		}
		return;
	}

	// Hover tooltip card for the hovered friend Tee
	if(m_MenuLobbyHoveredIdx < 0 || m_MenuLobbyHoveredIdx >= (int)m_vMenuLobbyTees.size())
		return;

	const SMenuLobbyTee &T = m_vMenuLobbyTees[m_MenuLobbyHoveredIdx];

	std::string AlsoHere;
	int AlsoCount = 0;
	if(!T.m_IsSelf && T.m_aServerAddress[0] != '\0')
	{
		for(int j = 0; j < (int)m_vMenuLobbyTees.size(); ++j)
		{
			if(j == m_MenuLobbyHoveredIdx || m_vMenuLobbyTees[j].m_IsSelf)
				continue;
			if(str_comp(m_vMenuLobbyTees[j].m_aServerAddress, T.m_aServerAddress) == 0)
			{
				if(!AlsoHere.empty())
					AlsoHere += ", ";
				if(AlsoCount < 3)
					AlsoHere += m_vMenuLobbyTees[j].m_aName;
				++AlsoCount;
			}
		}
		if(AlsoCount > 3)
		{
			char aMore[16];
			str_format(aMore, sizeof(aMore), " +%d", AlsoCount - 3);
			AlsoHere += aMore;
		}
	}

	const float CardW = T.m_IsSelf ? 242.0f : 264.0f;
	const float CardH = T.m_IsSelf ? 48.0f : (AlsoCount > 0 ? 86.0f : 72.0f);
	const float CardX = std::clamp(T.m_Pos.x - CardW * 0.5f, MainView.x + 8.0f, MainView.x + MainView.w - CardW - 8.0f);
	const float CardY = std::clamp(T.m_Pos.y - 62.0f - CardH, MainView.y + 32.0f, MainView.y + MainView.h - CardH - 8.0f);

	CUIRect Outer = {CardX, CardY, CardW, CardH};
	Outer.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f), IGraphics::CORNER_ALL, 6.0f);
	CUIRect Card;
	Outer.Margin(1.0f, &Card);
	Card.Draw(ColorRGBA(0.06f, 0.08f, 0.11f, 0.90f), IGraphics::CORNER_ALL, 5.0f);

	CUIRect Inner;
	Card.Margin(7.0f, &Inner);

	CUIRect Row1;
	Inner.HSplitTop(15.0f, &Row1, &Inner);
	const ColorRGBA CardDotCol = T.m_IsSelf ? ColorRGBA(0.55f, 0.80f, 1.0f, 1.0f) :
		(T.m_Afk ? ColorRGBA(0.95f, 0.72f, 0.25f, 1.0f) : ColorRGBA(0.32f, 0.92f, 0.48f, 1.0f));
	if(m_MenuDotTex.IsValid())
	{
		Graphics()->TextureSet(m_MenuDotTex);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(CardDotCol);
		IGraphics::CQuadItem CardDotQuad(Row1.x + 3.0f, Row1.y + 7.5f, 7.5f, 7.5f);
		Graphics()->QuadsDraw(&CardDotQuad, 1);
		Graphics()->QuadsEnd();
	}
	else
	{
		CUIRect CardDot = {Row1.x, Row1.y + 4.5f, 6.0f, 6.0f};
		CardDot.Draw(CardDotCol, IGraphics::CORNER_ALL, 3.0f);
	}
	Row1.VSplitLeft(11.0f, nullptr, &Row1);

	char aHeader[128];
	if(T.m_IsSelf)
		str_format(aHeader, sizeof(aHeader), "%s (You)", T.m_aName);
	else if(T.m_aClan[0] != '\0')
		str_format(aHeader, sizeof(aHeader), "%s [%s]%s", T.m_aName, T.m_aClan, T.m_Afk ? " (AFK)" : "");
	else
		str_format(aHeader, sizeof(aHeader), "%s%s", T.m_aName, T.m_Afk ? " (AFK)" : "");
	SLabelProperties HeaderProps;
	HeaderProps.SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.98f));
	HeaderProps.m_MaxWidth = Row1.w;
	HeaderProps.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&Row1, aHeader, 11.5f, TEXTALIGN_ML, HeaderProps);

	if(T.m_IsSelf)
	{
		Inner.HSplitTop(3.0f, nullptr, &Inner);
		SLabelProperties SubProps;
		SubProps.SetColor(ColorRGBA(0.74f, 0.78f, 0.84f, 0.88f));
		Ui()->DoLabel(&Inner, "WASD/Space to move • Hold Right-Click to hook", 9.0f, TEXTALIGN_ML, SubProps);
		return;
	}

	Inner.HSplitTop(3.0f, nullptr, &Inner);
	CUIRect Row2;
	Inner.HSplitTop(13.0f, &Row2, &Inner);
	SLabelProperties SrvProps;
	SrvProps.SetColor(ColorRGBA(0.68f, 0.88f, 1.0f, 0.96f));
	SrvProps.m_MaxWidth = Row2.w;
	SrvProps.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&Row2, T.m_aServerName[0] ? T.m_aServerName : T.m_aServerAddress, 10.2f, TEXTALIGN_ML, SrvProps);

	Inner.HSplitTop(2.0f, nullptr, &Inner);
	CUIRect Row3, PingRect;
	Inner.HSplitTop(13.0f, &Row3, &Inner);
	Row3.VSplitRight(42.0f, &Row3, &PingRect);

	char aMapPlayers[128];
	str_format(aMapPlayers, sizeof(aMapPlayers), "%s  (%d/%d)", T.m_aMapName[0] ? T.m_aMapName : "-", T.m_NumPlayers, T.m_MaxPlayers);
	SLabelProperties MetaProps;
	MetaProps.SetColor(ColorRGBA(0.84f, 0.86f, 0.90f, 0.90f));
	MetaProps.m_MaxWidth = Row3.w;
	MetaProps.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&Row3, aMapPlayers, 9.6f, TEXTALIGN_ML, MetaProps);

	char aPing[24];
	str_format(aPing, sizeof(aPing), "%d ms", std::max(0, T.m_Latency));
	SLabelProperties PingProps;
	const ColorRGBA PingCol = T.m_Latency < 60 ? ColorRGBA(0.42f, 0.92f, 0.54f, 0.96f) :
		(T.m_Latency < 120 ? ColorRGBA(0.98f, 0.82f, 0.36f, 0.96f) : ColorRGBA(0.96f, 0.44f, 0.42f, 0.96f));
	PingProps.SetColor(PingCol);
	Ui()->DoLabel(&PingRect, aPing, 9.6f, TEXTALIGN_MR, PingProps);

	if(AlsoCount > 0)
	{
		Inner.HSplitTop(2.0f, nullptr, &Inner);
		CUIRect RowSquad;
		Inner.HSplitTop(12.0f, &RowSquad, &Inner);
		char aSquad[160];
		str_format(aSquad, sizeof(aSquad), "With: %s", AlsoHere.c_str());
		SLabelProperties SquadProps;
		SquadProps.SetColor(ColorRGBA(0.46f, 0.94f, 0.68f, 0.92f));
		SquadProps.m_MaxWidth = RowSquad.w;
		SquadProps.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&RowSquad, aSquad, 9.2f, TEXTALIGN_ML, SquadProps);
	}

	Inner.HSplitTop(2.0f, nullptr, &Inner);
	SLabelProperties HintProps;
	HintProps.SetColor(ColorRGBA(0.72f, 0.76f, 0.82f, 0.72f));
	Ui()->DoLabel(&Inner, "Double-click to join • Right-click to hook", 8.8f, TEXTALIGN_ML, HintProps);
}
