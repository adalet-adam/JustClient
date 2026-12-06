#include "../justclient.h"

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
}

void CJustClient::RenderMenuFriendLobbyWorld(const CUIRect &FullScreen, const CUIRect &ArenaRect)
{
	if(!g_Config.m_JcMenuFriendLobby)
		return;

	if(!m_MenuLobbyTexturesTried)
	{
		m_MenuLobbyTexturesTried = true;
		m_MenuGrassMainTex = Graphics()->LoadTexture("mapres/grass_main.png", IStorage::TYPE_ALL);
		m_MenuGrassDoodadsTex = Graphics()->LoadTexture("mapres/grass_doodads.png", IStorage::TYPE_ALL);
	}

	const int64_t Now = time();
	const float Dt = std::clamp(Client()->RenderFrameTime(), 0.0f, 0.05f);

	// Auto-refresh server browser on start menu so online friends appear right away
	if(!ServerBrowser()->IsRefreshing())
	{
		if(!m_MenuLobbyDidInitRefresh || (Now - m_MenuLobbyLastAutoRefresh) > 60 * time_freq())
		{
			ServerBrowser()->Refresh(IServerBrowser::TYPE_INTERNET);
			m_MenuLobbyDidInitRefresh = true;
			m_MenuLobbyLastAutoRefresh = Now;
		}
	}

	// Build responsive DDNet multi-tier grass platform map layout inside the open arena
	const float TileSize = 28.0f;
	const float GroundY = FullScreen.y + FullScreen.h - TileSize * 2.0f;
	const float ArenaLeft = ArenaRect.x;
	const float ArenaW = std::max(260.0f, ArenaRect.w);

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
	// Platform 0: Ground floor (playable stretch across the arena)
	aPlatforms[0].m_MinX = ArenaLeft + 8.0f;
	aPlatforms[0].m_MaxX = FullScreen.x + FullScreen.w - 18.0f;
	aPlatforms[0].m_Y = GroundY;
	aPlatforms[0].m_NumTiles = (int)std::ceil(FullScreen.w / TileSize) + 1;
	aPlatforms[0].m_IsGround = true;
	// Platform 1: Mid-left floating grass island
	aPlatforms[1] = MakeIsland(0.24f, MidTiles, GroundY - TileSize * 4.8f);
	// Platform 2: Mid-right floating grass island (elevated cleanly above the Tee House)
	aPlatforms[2] = MakeIsland(0.74f, MidTiles, GroundY - TileSize * 6.2f);
	// Platform 3: Upper-center floating grass island
	aPlatforms[3] = MakeIsland(0.49f, TopTiles, GroundY - TileSize * 10.2f);

	// Sync online friends from ServerBrowser every ~0.5s (or immediately when server count changes)
	const int CurNumServers = ServerBrowser()->NumServers();
	if(m_vMenuLobbyTees.empty() || CurNumServers != m_MenuLobbyLastNumServers || (Now - m_MenuLobbyLastSync) >= time_freq() / 2)
	{
		m_MenuLobbyLastSync = Now;
		m_MenuLobbyLastNumServers = CurNumServers;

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

		// Sort so friends on the same server are grouped together cleanly
		std::sort(vOnline.begin(), vOnline.end(), [](const SOnlineFriendRec &A, const SOnlineFriendRec &B) {
			const int CmpSrv = str_comp(A.m_pServer->m_aAddress, B.m_pServer->m_aAddress);
			if(CmpSrv != 0)
				return CmpSrv < 0;
			return str_comp_nocase(A.m_Client.m_aName, B.m_Client.m_aName) < 0;
		});

		m_MenuLobbyOnlineCount = (int)vOnline.size();

		// Assign each distinct server group to a platform (same-server friends stay together!)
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

		// Index existing tees by key to preserve physics/positions across refreshes
		std::unordered_map<std::string, SMenuLobbyTee> OldByKey;
		for(auto &T : m_vMenuLobbyTees)
			OldByKey[T.m_Key] = T;

		std::vector<SMenuLobbyTee> vNext;
		if(vOnline.empty())
		{
			// Nobody online: spawn our own local Tee chilling on the ground platform
			const std::string SelfKey = "__self__";
			SMenuLobbyTee Tee;
			auto ItOld = OldByKey.find(SelfKey);
			if(ItOld != OldByKey.end())
			{
				Tee = ItOld->second;
			}
			else
			{
				Tee.m_Key = SelfKey;
				Tee.m_Seed = LobbyHashStr(g_Config.m_PlayerName[0] ? g_Config.m_PlayerName : "JustClient");
				Tee.m_PlatformIdx = 0;
				Tee.m_Pos = vec2(aPlatforms[0].m_MinX + (aPlatforms[0].m_MaxX - aPlatforms[0].m_MinX) * 0.42f, aPlatforms[0].m_Y - 22.0f);
				Tee.m_Grounded = false;
				Tee.m_StateTimer = LobbyRandRange(Tee.m_Seed, 1.2f, 3.0f);
				Tee.m_JumpTimer = LobbyRandRange(Tee.m_Seed, 3.5f, 7.0f);
				Tee.m_WalkSpeed = 48.0f;
			}
			Tee.m_IsSelf = true;
			Tee.m_Afk = false;
			str_copy(Tee.m_aName, g_Config.m_PlayerName[0] ? g_Config.m_PlayerName : "nameless tee");
			str_copy(Tee.m_aClan, g_Config.m_PlayerClan);
			str_copy(Tee.m_aSkin, g_Config.m_ClPlayerSkin);
			Tee.m_CustomSkinColors = g_Config.m_ClPlayerUseCustomColor != 0;
			Tee.m_ColorBody = g_Config.m_ClPlayerColorBody;
			Tee.m_ColorFeet = g_Config.m_ClPlayerColorFeet;
			Tee.m_aServerAddress[0] = '\0';
			Tee.m_aServerName[0] = '\0';
			Tee.m_aMapName[0] = '\0';
			vNext.push_back(Tee);
		}
		else
		{
			// Count how many friends are assigned to each platform so we can spread them cleanly across it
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
					Tee.m_WalkSpeed = LobbyRandRange(Tee.m_Seed, 42.0f, 68.0f);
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
		}
		m_vMenuLobbyTees = std::move(vNext);
	}

	// Hit-test hovered Tee BEFORE physics step so hovered Tee immediately slows & looks at cursor
	const vec2 MousePos = Ui()->MousePos();
	const bool BlockHover = Ui()->IsPopupOpen() || Ui()->MouseHovered(&m_MenuLobbyBadgeRect) || MousePos.x < ArenaLeft - 6.0f;
	m_MenuLobbyHoveredIdx = -1;
	if(!BlockHover)
	{
		float BestDistSq = 30.0f * 30.0f;
		for(int i = 0; i < (int)m_vMenuLobbyTees.size(); ++i)
		{
			const vec2 BodyCenter(m_vMenuLobbyTees[i].m_Pos.x, m_vMenuLobbyTees[i].m_Pos.y - 16.0f);
			const float D2 = length_squared(MousePos - BodyCenter);
			if(D2 < BestDistSq)
			{
				BestDistSq = D2;
				m_MenuLobbyHoveredIdx = i;
			}
		}
	}

	// Handle click & double-click on hovered Tee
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
				Clicked.m_Vel.y = -220.0f;
				Clicked.m_Grounded = false;
			}
		}
		else
		{
			m_MenuLobbyLastClickKey = Clicked.m_Key;
			m_MenuLobbyLastClickTime = Now;
			if(Clicked.m_Grounded)
			{
				Clicked.m_Vel.y = -155.0f;
				Clicked.m_Grounded = false;
			}
		}
	}

	// Update Tee physics & autonomous walking/jumping AI
	for(int i = 0; i < (int)m_vMenuLobbyTees.size(); ++i)
	{
		SMenuLobbyTee &T = m_vMenuLobbyTees[i];
		const SMenuLobbyPlatform &Plat = aPlatforms[std::clamp(T.m_PlatformIdx, 0, 3)];
		const float MinX = Plat.m_MinX + 20.0f;
		const float MaxX = std::max(MinX + 4.0f, Plat.m_MaxX - 20.0f);
		const bool Hovered = (i == m_MenuLobbyHoveredIdx);

		T.m_HoverAmount = std::clamp(T.m_HoverAmount + (Hovered ? 7.5f : -6.0f) * Dt, 0.0f, 1.0f);

		if(T.m_Afk && !Hovered)
		{
			T.m_Vel.x *= std::exp(-10.0f * Dt);
			T.m_MoveDir = 0.0f;
		}
		else if(Hovered)
		{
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
			T.m_StateTimer -= Dt;
			if(T.m_StateTimer <= 0.0f)
			{
				if(std::abs(T.m_MoveDir) > 0.1f)
				{
					T.m_MoveDir = 0.0f;
					T.m_StateTimer = LobbyRandRange(T.m_Seed, 1.4f, 3.8f);
				}
				else
				{
					T.m_MoveDir = (LobbyNextRand(T.m_Seed) & 1) ? 1.0f : -1.0f;
					T.m_StateTimer = LobbyRandRange(T.m_Seed, 1.2f, 3.2f);
				}
			}

			// Turn around smoothly near platform edges
			if(T.m_Pos.x <= MinX + 10.0f && T.m_MoveDir < 0.0f)
				T.m_MoveDir = 1.0f;
			else if(T.m_Pos.x >= MaxX - 10.0f && T.m_MoveDir > 0.0f)
				T.m_MoveDir = -1.0f;

			const float TargetVx = T.m_MoveDir * T.m_WalkSpeed;
			T.m_Vel.x += (TargetVx - T.m_Vel.x) * std::clamp(Dt * 7.0f, 0.0f, 1.0f);

			// Occasional playful jump
			T.m_JumpTimer -= Dt;
			if(T.m_JumpTimer <= 0.0f && T.m_Grounded)
			{
				T.m_Vel.y = -LobbyRandRange(T.m_Seed, 160.0f, 210.0f);
				T.m_Grounded = false;
				T.m_JumpTimer = LobbyRandRange(T.m_Seed, 4.5f, 11.0f);
			}

			// Look direction: follow walk direction, or glance at mouse when idle & nearby
			vec2 DesiredLook = T.m_LookDir;
			if(std::abs(T.m_Vel.x) > 8.0f)
			{
				DesiredLook = normalize(vec2(T.m_Vel.x > 0.0f ? 1.0f : -1.0f, T.m_Grounded ? -0.05f : std::clamp(T.m_Vel.y / 320.0f, -0.5f, 0.4f)));
			}
			else if(!BlockHover)
			{
				const vec2 BodyCenter(T.m_Pos.x, T.m_Pos.y - 16.0f);
				const vec2 ToMouse = MousePos - BodyCenter;
				if(length(ToMouse) < 220.0f && length_squared(ToMouse) > 4.0f)
					DesiredLook = normalize(ToMouse);
			}
			T.m_LookDir = normalize(mix(T.m_LookDir, DesiredLook, std::clamp(Dt * 8.0f, 0.0f, 1.0f)));
		}

		// Soft separation between tees on the same platform so bodies and names stay spaced out
		for(int j = 0; j < (int)m_vMenuLobbyTees.size(); ++j)
		{
			if(i == j || m_vMenuLobbyTees[j].m_PlatformIdx != T.m_PlatformIdx)
				continue;
			const float Dx = T.m_Pos.x - m_vMenuLobbyTees[j].m_Pos.x;
			if(std::abs(Dx) < 52.0f)
			{
				const float PushDir = (Dx == 0.0f) ? (i < j ? -1.0f : 1.0f) : (Dx > 0.0f ? 1.0f : -1.0f);
				T.m_Pos.x += PushDir * (52.0f - std::abs(Dx)) * std::clamp(Dt * 3.0f, 0.0f, 0.35f);
			}
		}

		// Gravity & platform landing
		T.m_Vel.y += 480.0f * Dt;
		T.m_Pos += T.m_Vel * Dt;
		T.m_Pos.x = std::clamp(T.m_Pos.x, MinX, MaxX);
		if(T.m_Pos.y >= Plat.m_Y)
		{
			T.m_Pos.y = Plat.m_Y;
			T.m_Vel.y = 0.0f;
			T.m_Grounded = true;
		}
		else if(T.m_Pos.y < Plat.m_Y - 1.5f)
		{
			T.m_Grounded = false;
		}

		if(T.m_Grounded && std::abs(T.m_Vel.x) > 4.0f)
			T.m_WalkTime = std::fmod(T.m_WalkTime + std::abs(T.m_Vel.x) * Dt * 0.015f, 1.0f);
	}

	// --- RENDER LAYER 1: DDNet Grass Doodads (Trees, Tee House, Bushes, Fence, Rocks) ---
	auto DrawDoodad = [&](float U0, float V0, float U1, float V1, float BottomCenterX, float FloorY, float Height, float Alpha = 1.0f) {
		if(!m_MenuGrassDoodadsTex.IsValid())
			return;
		const float Aspect = (U1 - U0) / std::max(0.0001f, (V1 - V0));
		const float W = Height * Aspect;
		Graphics()->TextureSet(m_MenuGrassDoodadsTex);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, Alpha);
		Graphics()->QuadsSetSubset(U0, V0, U1, V1);
		IGraphics::CQuadItem Item(BottomCenterX - W * 0.5f, FloorY - Height + 1.5f, W, Height);
		Graphics()->QuadsDrawTL(&Item, 1);
		Graphics()->QuadsEnd();
	};

	// Ground floor doodads (Tee House neatly under sky on right, tall tree in open center-right gap, fence/bushes on left)
	DrawDoodad(0.0137f, 0.7041f, 0.3027f, 1.0000f, FullScreen.x + FullScreen.w - 76.0f, GroundY, 84.0f); // Tee House
	DrawDoodad(0.6494f, 0.3516f, 0.9756f, 0.6875f, ArenaLeft + ArenaW * 0.50f, GroundY, 102.0f); // Tall Tree in open center gap
	DrawDoodad(0.5156f, 0.2402f, 0.6768f, 0.3125f, ArenaLeft + ArenaW * 0.30f, GroundY, 28.0f); // Berry Bush
	DrawDoodad(0.2852f, 0.0449f, 0.4648f, 0.1250f, ArenaLeft + ArenaW * 0.14f, GroundY, 26.0f); // Wooden Fence
	DrawDoodad(0.4561f, 0.1455f, 0.5293f, 0.1875f, ArenaLeft + ArenaW * 0.66f, GroundY, 18.0f); // Tree Stump
	DrawDoodad(0.6133f, 0.1641f, 0.7129f, 0.1875f, ArenaLeft + ArenaW * 0.23f, GroundY, 11.0f); // Grass Tuft
	DrawDoodad(0.6133f, 0.1641f, 0.7129f, 0.1875f, ArenaLeft + ArenaW * 0.76f, GroundY, 11.0f); // Grass Tuft

	// Platform 1 (Mid-Left) doodads
	DrawDoodad(0.0283f, 0.3818f, 0.2744f, 0.6875f, aPlatforms[1].m_MinX + 44.0f, aPlatforms[1].m_Y, 82.0f); // Tree Left
	DrawDoodad(0.7812f, 0.1348f, 0.8506f, 0.1875f, aPlatforms[1].m_MaxX - 38.0f, aPlatforms[1].m_Y, 20.0f); // Small Bush

	// Platform 2 (Mid-Right) doodads
	DrawDoodad(0.7051f, 0.2393f, 0.8643f, 0.3125f, aPlatforms[2].m_MaxX - 52.0f, aPlatforms[2].m_Y, 26.0f); // Berry Bush
	DrawDoodad(0.6406f, 0.0537f, 0.7432f, 0.1250f, aPlatforms[2].m_MinX + 42.0f, aPlatforms[2].m_Y, 22.0f); // Rock

	// Platform 3 (Upper-Center) doodads
	DrawDoodad(0.0869f, 0.0273f, 0.2236f, 0.1875f, aPlatforms[3].m_MinX + 46.0f, aPlatforms[3].m_Y, 54.0f); // Small Tree
	DrawDoodad(0.6133f, 0.1641f, 0.7129f, 0.1875f, aPlatforms[3].m_MaxX - 56.0f, aPlatforms[3].m_Y, 10.0f); // Grass Tuft

	// --- RENDER LAYER 2: Authentic DDNet Grass Tiles (Ground Floor + Floating Islands) ---
	auto DrawGrassTile = [&](int TileIdx, float X, float Y, float Size) {
		const float Eps = 0.75f / 1024.0f;
		const int Col = TileIdx % 16;
		const int Row = TileIdx / 16;
		const float U0 = (float)Col / 16.0f + Eps;
		const float V0 = (float)Row / 16.0f + Eps;
		const float U1 = (float)(Col + 1) / 16.0f - Eps;
		const float V1 = (float)(Row + 1) / 16.0f - Eps;
		Graphics()->QuadsSetSubset(U0, V0, U1, V1);
		IGraphics::CQuadItem Quad(X, Y, Size, Size);
		Graphics()->QuadsDrawTL(&Quad, 1);
	};

	// Soft drop shadows under floating islands
	for(int p = 1; p < 4; ++p)
	{
		CUIRect Shadow = {aPlatforms[p].m_MinX + 6.0f, aPlatforms[p].m_Y + TileSize * 1.9f, (aPlatforms[p].m_MaxX - aPlatforms[p].m_MinX) - 12.0f, 8.0f};
		Shadow.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.18f), IGraphics::CORNER_ALL, 4.0f);
	}

	if(m_MenuGrassMainTex.IsValid())
	{
		Graphics()->TextureSet(m_MenuGrassMainTex);
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);

		// Ground floor across full screen width (top grass row + dirt fill row)
		const int GroundCols = (int)std::ceil(FullScreen.w / TileSize) + 1;
		for(int c = 0; c < GroundCols; ++c)
		{
			const float Tx = FullScreen.x + (float)c * TileSize;
			DrawGrassTile(16, Tx, GroundY, TileSize);
			const int DirtTile = (c % 9 == 3) ? 2 : ((c % 11 == 7) ? 3 : 1);
			DrawGrassTile(DirtTile, Tx, GroundY + TileSize, TileSize);
		}

		// Floating 2-tile-thick DDNet grass islands
		for(int p = 1; p < 4; ++p)
		{
			const SMenuLobbyPlatform &P = aPlatforms[p];
			for(int c = 0; c < P.m_NumTiles; ++c)
			{
				const float Tx = P.m_MinX + (float)c * TileSize;
				const int TopTile = (c == 0) ? 4 : (c == P.m_NumTiles - 1 ? 5 : 16);
				const int BotTile = (c == 0) ? 36 : (c == P.m_NumTiles - 1 ? 37 : 52);
				DrawGrassTile(TopTile, Tx, P.m_Y, TileSize);
				DrawGrassTile(BotTile, Tx, P.m_Y + TileSize, TileSize);
			}
		}

		Graphics()->QuadsEnd();
	}

	// --- RENDER LAYER 3: Animated Online Friends (and own Tee if 0 online) ---
	const float BaseTeeSize = 36.0f;
	struct SPlacedNameplate
	{
		float m_X0;
		float m_X1;
		float m_Y;
	};
	std::vector<SPlacedNameplate> vPlacedPlates;
	vPlacedPlates.reserve(m_vMenuLobbyTees.size());

	for(int i = 0; i < (int)m_vMenuLobbyTees.size(); ++i)
	{
		const SMenuLobbyTee &T = m_vMenuLobbyTees[i];
		const SMenuLobbyPlatform &Plat = aPlatforms[std::clamp(T.m_PlatformIdx, 0, 3)];
		const bool Hovered = (i == m_MenuLobbyHoveredIdx);
		const float TeeSize = BaseTeeSize * (1.0f + T.m_HoverAmount * 0.12f);
		const float FootOffset = TeeSize * 0.36f;
		const float Alpha = (T.m_Afk && !Hovered) ? 0.86f : 1.0f;

		// Soft contact shadow on the grass below the Tee
		const float HeightAboveFloor = std::max(0.0f, Plat.m_Y - T.m_Pos.y);
		const float ShadowScale = std::clamp(1.0f - HeightAboveFloor / 140.0f, 0.35f, 1.0f);
		CUIRect FootShadow = {T.m_Pos.x - 12.0f * ShadowScale, Plat.m_Y - 1.5f, 24.0f * ShadowScale, 4.5f * ShadowScale};
		FootShadow.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.28f * ShadowScale), IGraphics::CORNER_ALL, 2.2f);

		// Subtle hover halo under feet
		if(T.m_HoverAmount > 0.01f)
		{
			CUIRect Halo = {T.m_Pos.x - 16.0f, Plat.m_Y - 3.0f, 32.0f, 6.0f};
			Halo.Draw(ColorRGBA(0.42f, 0.88f, 1.0f, 0.45f * T.m_HoverAmount), IGraphics::CORNER_ALL, 3.0f);
		}

		// Build TeeRenderInfo (supports 0.6 skins, 0.7 skins, and default fallback)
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

		// Build real DDNet animation state (walk, in-air, sit for AFK, or idle)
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

		const int Emote = Hovered ? EMOTE_HAPPY : (T.m_Afk ? EMOTE_BLINK : EMOTE_NORMAL);
		const vec2 RenderPos(T.m_Pos.x, T.m_Pos.y - FootOffset);
		RenderTools()->RenderTee(&AnimState, &TeeInfo, Emote, T.m_LookDir, RenderPos, Alpha);

		// Floating "z" when AFK
		if(T.m_Afk && !Hovered)
		{
			const float Bob = std::sin((float)(Now % (time_freq() * 10)) / (float)time_freq() * 2.4f + (float)i) * 2.5f;
			TextRender()->TextColor(0.85f, 0.90f, 1.0f, 0.65f);
			TextRender()->TextOutlineColor(0.0f, 0.0f, 0.0f, 0.45f);
			TextRender()->Text(RenderPos.x + 11.0f, RenderPos.y - 18.0f + Bob, 9.0f, "z");
		}

		// Crisp DDNet nameplate above the Tee (smart vertical stagger so close friends never overlap text)
		const float NameFont = Hovered ? 11.0f : 10.0f;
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

		if(T.m_HoverAmount > 0.02f)
		{
			CUIRect Pill = {PlateX - 4.0f, PlateY - 2.0f, TotalW + 8.0f, NameFont + 4.0f};
			Pill.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.48f * T.m_HoverAmount), IGraphics::CORNER_ALL, 4.0f);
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

		TextRender()->TextColor(1.0f, 1.0f, 1.0f, Hovered ? 1.0f : 0.92f);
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
	{
		m_MenuLobbyRefreshSpinTarget = std::max(m_MenuLobbyRefreshSpinTarget, m_MenuLobbyRefreshSpin) + 6.4f * Dt;
	}
	else if(m_MenuLobbyWasRefreshing)
	{
		// Finish current rotation smoothly to upright 0°
		const float MinTarget = std::ceil(m_MenuLobbyRefreshSpin / TwoPi) * TwoPi;
		m_MenuLobbyRefreshSpinTarget = std::max(m_MenuLobbyRefreshSpinTarget, MinTarget);
	}
	m_MenuLobbyWasRefreshing = Refreshing;

	m_MenuLobbyRefreshSpin += (m_MenuLobbyRefreshSpinTarget - m_MenuLobbyRefreshSpin) * std::clamp(Dt * 8.5f, 0.0f, 1.0f);
	if(!Refreshing && std::abs(m_MenuLobbyRefreshSpinTarget - m_MenuLobbyRefreshSpin) < 0.005f)
	{
		m_MenuLobbyRefreshSpin = 0.0f;
		m_MenuLobbyRefreshSpinTarget = 0.0f;
	}

	// Render supersampled anti-aliased spinning refresh arrow texture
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
	}

	// Hover tooltip card for the hovered friend Tee
	if(m_MenuLobbyHoveredIdx < 0 || m_MenuLobbyHoveredIdx >= (int)m_vMenuLobbyTees.size())
		return;

	const SMenuLobbyTee &T = m_vMenuLobbyTees[m_MenuLobbyHoveredIdx];
	const float CardW = T.m_IsSelf ? 200.0f : 258.0f;
	const float CardH = T.m_IsSelf ? 44.0f : 72.0f;
	const float CardX = std::clamp(T.m_Pos.x - CardW * 0.5f, MainView.x + 8.0f, MainView.x + MainView.w - CardW - 8.0f);
	const float CardY = std::clamp(T.m_Pos.y - 60.0f - CardH, MainView.y + 32.0f, MainView.y + MainView.h - CardH - 8.0f);

	CUIRect Outer = {CardX, CardY, CardW, CardH};
	Outer.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.18f), IGraphics::CORNER_ALL, 6.0f);
	CUIRect Card;
	Outer.Margin(1.0f, &Card);
	Card.Draw(ColorRGBA(0.06f, 0.08f, 0.11f, 0.90f), IGraphics::CORNER_ALL, 5.0f);

	CUIRect Inner;
	Card.Margin(7.0f, &Inner);

	// Line 1: Status dot + Name + [Clan] + AFK badge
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
	if(T.m_aClan[0] != '\0')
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
		Ui()->DoLabel(&Inner, "No friends online right now", 9.8f, TEXTALIGN_ML, SubProps);
		return;
	}

	// Line 2: Server name
	Inner.HSplitTop(3.0f, nullptr, &Inner);
	CUIRect Row2;
	Inner.HSplitTop(13.0f, &Row2, &Inner);
	SLabelProperties SrvProps;
	SrvProps.SetColor(ColorRGBA(0.68f, 0.88f, 1.0f, 0.96f));
	SrvProps.m_MaxWidth = Row2.w;
	SrvProps.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&Row2, T.m_aServerName[0] ? T.m_aServerName : T.m_aServerAddress, 10.2f, TEXTALIGN_ML, SrvProps);

	// Line 3: Map • Players • Ping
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

	// Line 4: Subtle double-click join hint
	Inner.HSplitTop(2.0f, nullptr, &Inner);
	SLabelProperties HintProps;
	HintProps.SetColor(ColorRGBA(0.72f, 0.76f, 0.82f, 0.72f));
	Ui()->DoLabel(&Inner, "Double-click to join", 9.0f, TEXTALIGN_ML, HintProps);
}
