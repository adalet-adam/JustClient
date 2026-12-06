#include "../justclient.h"

#include <base/color.h>
#include <base/math.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <game/client/components/bestclient/hud_editor.h>
#include <game/client/components/camera.h>
#include <game/client/components/controls.h>
#include <game/client/components/hud_layout.h>
#include <game/client/components/menus.h>
#include <game/client/components/scoreboard.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/collision.h>
#include <game/mapitems.h>

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_map>

namespace
{
bool IsSwitchTriggerType(int Type)
{
	return Type == TILE_SWITCHOPEN || Type == TILE_SWITCHTIMEDOPEN || Type == TILE_SWITCHCLOSE || Type == TILE_SWITCHTIMEDCLOSE;
}

bool IsSwitchOpenType(int Type)
{
	return Type == TILE_SWITCHOPEN || Type == TILE_SWITCHTIMEDOPEN;
}

bool IsTeleEntranceTile(int Type)
{
	return Type == TILE_TELEIN || Type == TILE_TELEINEVIL || Type == TILE_TELEINWEAPON || Type == TILE_TELEINHOOK ||
	       Type == TILE_TELECHECKIN || Type == TILE_TELECHECKINEVIL || Type == TILE_TELECHECK;
}

bool IsFreezeTile(int Tile)
{
	return Tile == TILE_FREEZE || Tile == TILE_DFREEZE || Tile == TILE_LFREEZE;
}

void DrawWorldRectOutline(IGraphics *pGraphics, vec2 MinPos, vec2 MaxPos, float Thickness, ColorRGBA Color)
{
	const float W = MaxPos.x - MinPos.x;
	const float H = MaxPos.y - MinPos.y;
	pGraphics->TextureClear();
	pGraphics->QuadsBegin();
	pGraphics->SetColor(Color);
	IGraphics::CQuadItem aLines[4] = {
		IGraphics::CQuadItem(MinPos.x, MinPos.y, W, Thickness),
		IGraphics::CQuadItem(MinPos.x, MaxPos.y - Thickness, W, Thickness),
		IGraphics::CQuadItem(MinPos.x, MinPos.y + Thickness, Thickness, std::max(0.0f, H - Thickness * 2.0f)),
		IGraphics::CQuadItem(MaxPos.x - Thickness, MinPos.y + Thickness, Thickness, std::max(0.0f, H - Thickness * 2.0f)),
	};
	pGraphics->QuadsDrawTL(aLines, 4);
	pGraphics->QuadsEnd();
}

void DrawThickSegment(IGraphics *pGraphics, vec2 A, vec2 B, float HalfW, ColorRGBA Color)
{
	const vec2 Diff = B - A;
	const float Len = length(Diff);
	if(Len < 0.5f)
		return;
	const vec2 Perp = vec2(-Diff.y, Diff.x) * (HalfW / Len);
	IGraphics::CFreeformItem Quad(
		A.x - Perp.x, A.y - Perp.y,
		A.x + Perp.x, A.y + Perp.y,
		B.x - Perp.x, B.y - Perp.y,
		B.x + Perp.x, B.y + Perp.y);
	pGraphics->QuadsDrawFreeform(&Quad, 1);
}
}

void CJustClient::RebuildSwitchXrayCache()
{
	m_vSwitchChannels.clear();
	m_ActiveTpNum = 0;
	m_vActiveTpOuts.clear();
	m_TpPeekAlpha = 0.0f;
	m_TpPeekPosInit = false;

	const CSwitchTile *pSwitch = Collision()->SwitchLayer();
	if(!pSwitch)
		return;

	const int W = Collision()->GetWidth();
	const int H = Collision()->GetHeight();
	if(W <= 0 || H <= 0)
		return;

	const int Total = W * H;
	std::vector<uint8_t> vVisited((size_t)Total, 0);
	std::unordered_map<int, size_t> ChannelIndexMap;

	auto GetOrAddChannel = [&](int Num) -> SSwitchChannel & {
		auto It = ChannelIndexMap.find(Num);
		if(It != ChannelIndexMap.end())
			return m_vSwitchChannels[It->second];
		ChannelIndexMap[Num] = m_vSwitchChannels.size();
		SSwitchChannel Ch;
		Ch.m_Number = Num;
		m_vSwitchChannels.push_back(std::move(Ch));
		return m_vSwitchChannels.back();
	};

	const int aDx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
	const int aDy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};

	for(int y = 0; y < H; ++y)
	{
		for(int x = 0; x < W; ++x)
		{
			const int Idx = y * W + x;
			if(vVisited[Idx])
				continue;

			const int Num = pSwitch[Idx].m_Number;
			const int Type = pSwitch[Idx].m_Type;
			if(Num <= 0 || Type <= 0)
				continue;

			const bool IsTrig = IsSwitchTriggerType(Type);
			const int Delay = pSwitch[Idx].m_Delay;

			// Flood-fill adjacent tiles belonging to the same switch number & role
			std::queue<ivec2> Q;
			Q.push(ivec2(x, y));
			vVisited[Idx] = 1;

			int MinX = x, MaxX = x, MinY = y, MaxY = y;
			double SumX = 0.0, SumY = 0.0;
			int Count = 0;

			while(!Q.empty())
			{
				const ivec2 Cur = Q.front();
				Q.pop();
				MinX = std::min(MinX, Cur.x);
				MaxX = std::max(MaxX, Cur.x);
				MinY = std::min(MinY, Cur.y);
				MaxY = std::max(MaxY, Cur.y);
				SumX += Cur.x * 32.0 + 16.0;
				SumY += Cur.y * 32.0 + 16.0;
				Count++;

				for(int d = 0; d < 8; ++d)
				{
					const int Nx = Cur.x + aDx[d];
					const int Ny = Cur.y + aDy[d];
					if(Nx < 0 || Nx >= W || Ny < 0 || Ny >= H)
						continue;
					const int NIdx = Ny * W + Nx;
					if(vVisited[NIdx])
						continue;
					if(pSwitch[NIdx].m_Number != Num || pSwitch[NIdx].m_Type <= 0)
						continue;
					if(IsSwitchTriggerType(pSwitch[NIdx].m_Type) != IsTrig)
						continue;
					if(IsTrig && pSwitch[NIdx].m_Type != Type)
						continue;
					vVisited[NIdx] = 1;
					Q.push(ivec2(Nx, Ny));
				}
			}

			SSwitchCluster Cl;
			Cl.m_Number = Num;
			Cl.m_Type = Type;
			Cl.m_Delay = Delay;
			Cl.m_IsTrigger = IsTrig;
			Cl.m_TileCount = Count;
			Cl.m_Min = vec2(MinX * 32.0f, MinY * 32.0f);
			Cl.m_Max = vec2((MaxX + 1) * 32.0f, (MaxY + 1) * 32.0f);
			Cl.m_Center = vec2((float)(SumX / Count), (float)(SumY / Count));

			SSwitchChannel &Ch = GetOrAddChannel(Num);
			if(IsTrig)
				Ch.m_vTriggers.push_back(Cl);
			else
				Ch.m_vTargets.push_back(Cl);
		}
	}

	// Keep only channels that connect at least one trigger to at least one target
	m_vSwitchChannels.erase(
		std::remove_if(m_vSwitchChannels.begin(), m_vSwitchChannels.end(), [](const SSwitchChannel &Ch) {
			return Ch.m_vTriggers.empty() || Ch.m_vTargets.empty();
		}),
		m_vSwitchChannels.end());
}

void CJustClient::UpdateTeleSwitchState()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
	{
		m_TpPeekAlpha = 0.0f;
		m_ActiveTpNum = 0;
		return;
	}

	const CTeleTile *pTele = Collision()->TeleLayer();
	const int W = Collision()->GetWidth();
	const int H = Collision()->GetHeight();
	if(!pTele || W <= 0 || H <= 0)
	{
		m_TpPeekAlpha = 0.0f;
		m_ActiveTpNum = 0;
		return;
	}

	const float Dt = std::clamp(Client()->RenderFrameTime(), 0.001f, 0.05f);
	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	const bool HasLocal = LocalId >= 0 && LocalId < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalId].m_Active;
	const vec2 LocalPos = HasLocal ? GameClient()->m_aClients[LocalId].m_RenderPos : GameClient()->m_Camera.m_Center;

	// Track last touched teleporter checkpoint tile for TILE_TELECHECKIN / TILE_TELECHECKINEVIL
	if(HasLocal)
	{
		const int Tx = std::clamp((int)(LocalPos.x / 32.0f), 0, W - 1);
		const int Ty = std::clamp((int)(LocalPos.y / 32.0f), 0, H - 1);
		const int Idx = Ty * W + Tx;
		if(pTele[Idx].m_Type == TILE_TELECHECK && pTele[Idx].m_Number > 0)
			m_LastTeleCheckpoint = pTele[Idx].m_Number;
	}

	if(!g_Config.m_JcTpPeek)
	{
		m_TpPeekAlpha = std::max(0.0f, m_TpPeekAlpha - Dt * 8.0f);
		return;
	}

	const vec2 AimWorldPos = GameClient()->m_Camera.m_Center + GameClient()->m_Controls.m_aMousePos[g_Config.m_ClDummy];

	int FoundNum = 0;
	int FoundType = 0;
	bool FoundIsCheck = false;
	vec2 FoundInPos(0.0f, 0.0f);
	float BestDist = 1e9f;

	auto ScanAround = [&](vec2 Center, int RadiusTiles, float PriorityBias) {
		const int Cx = (int)(Center.x / 32.0f);
		const int Cy = (int)(Center.y / 32.0f);
		for(int dy = -RadiusTiles; dy <= RadiusTiles; ++dy)
		{
			const int y = Cy + dy;
			if(y < 0 || y >= H)
				continue;
			for(int dx = -RadiusTiles; dx <= RadiusTiles; ++dx)
			{
				const int x = Cx + dx;
				if(x < 0 || x >= W)
					continue;
				const int Idx = y * W + x;
				const int Type = pTele[Idx].m_Type;
				if(!IsTeleEntranceTile(Type))
					continue;

				int Num = pTele[Idx].m_Number;
				bool IsCheck = false;
				if(Type == TILE_TELECHECKIN || Type == TILE_TELECHECKINEVIL)
				{
					IsCheck = true;
					Num = m_LastTeleCheckpoint;
				}
				else if(Type == TILE_TELECHECK)
				{
					IsCheck = true;
				}
				if(Num <= 0)
					continue;

				const vec2 TileCenter(x * 32.0f + 16.0f, y * 32.0f + 16.0f);
				const float D = distance(Center, TileCenter) + PriorityBias;
				if(D < BestDist)
				{
					const auto &vOuts = IsCheck ? Collision()->TeleCheckOuts(Num - 1) : Collision()->TeleOuts(Num - 1);
					if(!vOuts.empty())
					{
						BestDist = D;
						FoundNum = Num;
						FoundType = Type;
						FoundIsCheck = IsCheck;
						FoundInPos = TileCenter;
					}
				}
			}
		}
	};

	// Cursor aim scan always active (modes 1 & 2); proximity scan active in mode 1
	ScanAround(AimWorldPos, 2, 0.0f);
	if(g_Config.m_JcTpPeek == 1 && HasLocal)
		ScanAround(LocalPos, 3, 28.0f);

	if(FoundNum > 0)
	{
		const bool Changed = (FoundNum != m_ActiveTpNum || FoundIsCheck != m_ActiveTpIsCheck);
		m_ActiveTpNum = FoundNum;
		m_ActiveTpTileType = FoundType;
		m_ActiveTpIsCheck = FoundIsCheck;
		m_ActiveTpInPos = FoundInPos;

		const auto &vOuts = FoundIsCheck ? Collision()->TeleCheckOuts(FoundNum - 1) : Collision()->TeleOuts(FoundNum - 1);
		m_vActiveTpOuts = vOuts;
		if(Changed || m_ActiveTpOutIndex >= (int)m_vActiveTpOuts.size())
			m_ActiveTpOutIndex = 0;

		if(!m_vActiveTpOuts.empty())
		{
			// Pick the closest exit to the entrance (or cycle gently if multiple exits every 2.4s)
			int OutIdx = 0;
			if(m_vActiveTpOuts.size() > 1)
				OutIdx = ((int)((time_get() / (double)time_freq()) / 2.4)) % (int)m_vActiveTpOuts.size();
			m_ActiveTpOutIndex = OutIdx;

			const vec2 TargetExit = m_vActiveTpOuts[OutIdx];
			if(!m_TpPeekPosInit || Changed || distance(m_TpPeekSmoothPos, TargetExit) > 640.0f)
			{
				m_TpPeekSmoothPos = TargetExit;
				m_TpPeekPosInit = true;
			}
			else
			{
				m_TpPeekSmoothPos = mix(m_TpPeekSmoothPos, TargetExit, std::clamp(Dt * 12.0f, 0.0f, 1.0f));
			}

			// Check for freeze tiles within 2 tiles of exit
			m_TpExitHasFreezeNear = false;
			const int Ex = (int)(TargetExit.x / 32.0f);
			const int Ey = (int)(TargetExit.y / 32.0f);
			for(int dy = -2; dy <= 2 && !m_TpExitHasFreezeNear; ++dy)
			{
				const int y = Ey + dy;
				if(y < 0 || y >= H)
					continue;
				for(int dx = -2; dx <= 2; ++dx)
				{
					const int x = Ex + dx;
					if(x < 0 || x >= W)
						continue;
					const int Idx = y * W + x;
					if(IsFreezeTile(Collision()->GetTileIndex(Idx)) || IsFreezeTile(Collision()->GetFrontTileIndex(Idx)))
					{
						m_TpExitHasFreezeNear = true;
						break;
					}
				}
			}

			m_TpPeekAlpha = std::min(1.0f, m_TpPeekAlpha + Dt * 7.5f);
			return;
		}
	}

	m_TpPeekAlpha = std::max(0.0f, m_TpPeekAlpha - Dt * 6.5f);
	if(m_TpPeekAlpha <= 0.01f)
	{
		m_ActiveTpNum = 0;
		m_TpPeekPosInit = false;
	}
}

void CJustClient::RenderSwitchXrayWorld()
{
	if(!g_Config.m_JcSwitchXray && !m_SwitchXrayHold)
		return;
	if(m_vSwitchChannels.empty())
		return;
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	const CScreenRect WorldScreen = Graphics()->MapScreenToWorld(
		GameClient()->m_Camera.m_Center.x, GameClient()->m_Camera.m_Center.y,
		100.0f, 100.0f, 100.0f, 0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	Graphics()->MapScreen(WorldScreen);

	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	const bool HasLocal = LocalId >= 0 && LocalId < MAX_CLIENTS && GameClient()->m_Snap.m_aCharacters[LocalId].m_Active;
	const vec2 LocalPos = HasLocal ? GameClient()->m_aClients[LocalId].m_RenderPos : GameClient()->m_Camera.m_Center;
	const vec2 AimWorldPos = GameClient()->m_Camera.m_Center + GameClient()->m_Controls.m_aMousePos[g_Config.m_ClDummy];
	const float Zoom = std::max(0.25f, GameClient()->m_Camera.m_Zoom);
	const float NowSec = (float)(time_get() / (double)time_freq());
	const bool ShowAllInView = m_SwitchXrayHold || g_Config.m_JcSwitchXray == 2;

	auto RectDistToPoint = [](const SSwitchCluster &Cl, vec2 Pt) -> float {
		const float Cx = std::clamp(Pt.x, Cl.m_Min.x, Cl.m_Max.x);
		const float Cy = std::clamp(Pt.y, Cl.m_Min.y, Cl.m_Max.y);
		return distance(vec2(Cx, Cy), Pt);
	};

	auto IsClusterNearScreen = [&](const SSwitchCluster &Cl) -> bool {
		const float Pad = 120.0f * Zoom;
		return !(Cl.m_Max.x < WorldScreen.m_TopLeft.x - Pad || Cl.m_Min.x > WorldScreen.m_BottomRight.x + Pad ||
			 Cl.m_Max.y < WorldScreen.m_TopLeft.y - Pad || Cl.m_Min.y > WorldScreen.m_BottomRight.y + Pad);
	};

	struct SOffscreenBadge
	{
		vec2 m_WorldPos;
		ColorRGBA m_Color;
		char m_aText[48];
	};
	std::vector<SOffscreenBadge> vBadges;

	int DrawnChannels = 0;
	for(const SSwitchChannel &Ch : m_vSwitchChannels)
	{
		if(DrawnChannels >= 12)
			break;

		bool ChannelActive = false;
		if(ShowAllInView)
		{
			for(const auto &Tr : Ch.m_vTriggers)
			{
				if(IsClusterNearScreen(Tr))
				{
					ChannelActive = true;
					break;
				}
			}
			if(!ChannelActive)
			{
				for(const auto &Tg : Ch.m_vTargets)
				{
					if(IsClusterNearScreen(Tg))
					{
						ChannelActive = true;
						break;
					}
				}
			}
		}
		else
		{
			for(const auto &Tr : Ch.m_vTriggers)
			{
				if(RectDistToPoint(Tr, AimWorldPos) < 92.0f || (HasLocal && RectDistToPoint(Tr, LocalPos) < 165.0f))
				{
					ChannelActive = true;
					break;
				}
			}
			if(!ChannelActive)
			{
				for(const auto &Tg : Ch.m_vTargets)
				{
					if(RectDistToPoint(Tg, AimWorldPos) < 92.0f || (HasLocal && RectDistToPoint(Tg, LocalPos) < 130.0f))
					{
						ChannelActive = true;
						break;
					}
				}
			}
		}

		if(!ChannelActive)
			continue;
		DrawnChannels++;

		const float Pulse = 0.70f + 0.30f * std::sin(NowSec * 5.2f + Ch.m_Number * 0.7f);
		const float BoxThick = 2.4f * Zoom;

		// Highlight every trigger cluster
		for(const auto &Tr : Ch.m_vTriggers)
		{
			const bool IsOpen = IsSwitchOpenType(Tr.m_Type);
			const ColorRGBA Col = IsOpen ? ColorRGBA(0.28f, 0.96f, 0.64f, 0.90f * Pulse) : ColorRGBA(1.0f, 0.36f, 0.44f, 0.90f * Pulse);
			DrawWorldRectOutline(Graphics(), Tr.m_Min - vec2(2.0f, 2.0f), Tr.m_Max + vec2(2.0f, 2.0f), BoxThick, Col);
		}

		// Highlight every target cluster
		for(const auto &Tg : Ch.m_vTargets)
		{
			const bool OpenBias = IsSwitchOpenType(Ch.m_vTriggers.front().m_Type);
			const ColorRGBA Col = OpenBias ? ColorRGBA(0.32f, 0.88f, 1.0f, 0.88f * Pulse) : ColorRGBA(1.0f, 0.52f, 0.36f, 0.88f * Pulse);
			DrawWorldRectOutline(Graphics(), Tg.m_Min - vec2(2.0f, 2.0f), Tg.m_Max + vec2(2.0f, 2.0f), BoxThick, Col);
		}

		// Draw animated curved dashed connection lines from each trigger to its targets (capped for clean readability)
		int DrawnLinks = 0;
		for(const auto &Tr : Ch.m_vTriggers)
		{
			const bool IsOpen = IsSwitchOpenType(Tr.m_Type);
			const ColorRGBA LineCol = IsOpen ? ColorRGBA(0.30f, 0.96f, 0.68f, 0.80f) : ColorRGBA(1.0f, 0.38f, 0.46f, 0.80f);
			const ColorRGBA GlowCol = ColorRGBA(LineCol.r, LineCol.g, LineCol.b, 0.24f);

			for(const auto &Tg : Ch.m_vTargets)
			{
				if(DrawnLinks >= 10)
					break;
				DrawnLinks++;

				const vec2 P0 = Tr.m_Center;
				const vec2 P2 = Tg.m_Center;
				const float Dist = distance(P0, P2);
				if(Dist < 12.0f)
					continue;

				// Gentle arc midpoint offset perpendicular to line
				const vec2 Dir = (P2 - P0) / Dist;
				const vec2 Perp(-Dir.y, Dir.x);
				const float Arc = std::min(Dist * 0.14f, 96.0f);
				const vec2 P1 = (P0 + P2) * 0.5f + Perp * Arc;

				const int Steps = std::clamp((int)(Dist / 26.0f), 10, 48);
				const float DashPhase = std::fmod(NowSec * 3.2f, 1.0f);

				// Soft glow pass
				Graphics()->TextureClear();
				Graphics()->BlendAdditive();
				Graphics()->QuadsBegin();
				Graphics()->SetColor(GlowCol);
				vec2 PrevPt = P0;
				for(int s = 1; s <= Steps; ++s)
				{
					const float t = (float)s / (float)Steps;
					const float it = 1.0f - t;
					const vec2 Pt = P0 * (it * it) + P1 * (2.0f * it * t) + P2 * (t * t);
					DrawThickSegment(Graphics(), PrevPt, Pt, 3.6f * Zoom, GlowCol);
					PrevPt = Pt;
				}
				Graphics()->QuadsEnd();

				// Animated flowing dashes from trigger -> target
				Graphics()->QuadsBegin();
				Graphics()->SetColor(LineCol);
				PrevPt = P0;
				for(int s = 1; s <= Steps; ++s)
				{
					const float t = (float)s / (float)Steps;
					const float it = 1.0f - t;
					const vec2 Pt = P0 * (it * it) + P1 * (2.0f * it * t) + P2 * (t * t);
					const float Pattern = std::fmod(t * (Steps * 0.45f) - DashPhase, 1.0f);
					const float ModP = Pattern < 0.0f ? (Pattern + 1.0f) : Pattern;
					if(ModP < 0.58f)
						DrawThickSegment(Graphics(), PrevPt, Pt, 1.55f * Zoom, LineCol);
					PrevPt = Pt;
				}
				Graphics()->QuadsEnd();
				Graphics()->BlendNormal();

				// Off-screen target edge badge if target lies outside viewport
				const bool TargetOnScreen =
					Tg.m_Center.x >= WorldScreen.m_TopLeft.x && Tg.m_Center.x <= WorldScreen.m_BottomRight.x &&
					Tg.m_Center.y >= WorldScreen.m_TopLeft.y && Tg.m_Center.y <= WorldScreen.m_BottomRight.y;
				if(!TargetOnScreen && vBadges.size() < 8)
				{
					const vec2 ViewCenter = (WorldScreen.m_TopLeft + WorldScreen.m_BottomRight) * 0.5f;
					const vec2 Half = (WorldScreen.m_BottomRight - WorldScreen.m_TopLeft) * 0.5f - vec2(74.0f * Zoom, 26.0f * Zoom);
					const vec2 Delta = Tg.m_Center - ViewCenter;
					const float ScaleX = std::abs(Delta.x) > 1e-3f ? (Half.x / std::abs(Delta.x)) : 1e9f;
					const float ScaleY = std::abs(Delta.y) > 1e-3f ? (Half.y / std::abs(Delta.y)) : 1e9f;
					const float S = std::min(1.0f, std::min(ScaleX, ScaleY));

					SOffscreenBadge Badge;
					Badge.m_WorldPos = ViewCenter + Delta * S;
					Badge.m_Color = LineCol;
					const int DistTiles = (int)std::lround(Dist / 32.0f);
					if(Tr.m_Delay > 0 && (Tr.m_Type == TILE_SWITCHTIMEDOPEN || Tr.m_Type == TILE_SWITCHTIMEDCLOSE))
						str_format(Badge.m_aText, sizeof(Badge.m_aText), "SW #%d (%ds)  %dt", Ch.m_Number, Tr.m_Delay, DistTiles);
					else
						str_format(Badge.m_aText, sizeof(Badge.m_aText), "SW #%d  %dt", Ch.m_Number, DistTiles);
					vBadges.push_back(Badge);
				}
			}
		}
	}

	// Render off-screen switch target badges in world coordinates
	if(!vBadges.empty())
	{
		const float FontSize = 11.5f * Zoom;
		for(const auto &B : vBadges)
		{
			const float TextW = TextRender()->TextWidth(FontSize, B.m_aText, -1);
			const float PadX = 6.0f * Zoom;
			const float PadY = 3.2f * Zoom;
			const float BoxW = TextW + PadX * 2.0f;
			const float BoxH = FontSize + PadY * 2.0f;
			const vec2 TL = B.m_WorldPos - vec2(BoxW * 0.5f, BoxH * 0.5f);

			Graphics()->TextureClear();
			Graphics()->BlendNormal();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(0.05f, 0.06f, 0.09f, 0.84f);
			IGraphics::CQuadItem Bg(TL.x, TL.y, BoxW, BoxH);
			Graphics()->QuadsDrawTL(&Bg, 1);
			Graphics()->QuadsEnd();

			DrawWorldRectOutline(Graphics(), TL, TL + vec2(BoxW, BoxH), 1.2f * Zoom, ColorRGBA(B.m_Color.r, B.m_Color.g, B.m_Color.b, 0.90f));

			TextRender()->TextColor(ColorRGBA(0.95f, 0.98f, 1.0f, 0.96f));
			TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.72f));
			TextRender()->Text(TL.x + PadX, TL.y + PadY * 0.7f, FontSize, B.m_aText, -1.0f);
		}
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
	}

	Graphics()->BlendNormal();
}

void CJustClient::RenderTpPeekPip()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;
	if(GameClient()->m_Menus.IsActive() || GameClient()->m_Scoreboard.IsActive())
		return;

	const bool InHudEditor = GameClient()->m_HudEditor.IsActive();
	if(m_TpPeekAlpha <= 0.02f || m_ActiveTpNum <= 0 || m_vActiveTpOuts.empty() || !HudLayout::IsEnabled(HudLayout::MODULE_TP_PEEK))
	{
		if(InHudEditor)
			RenderPipHudEditorPreview(HudLayout::MODULE_TP_PEEK, "TP #1");
		return;
	}

	const CUIRect Outer = GetPipUiRect(HudLayout::MODULE_TP_PEEK);
	const float Rounding = 10.0f;
	const float NowSec = (float)(time_get() / (double)time_freq());
	const ColorRGBA Accent = m_TpExitHasFreezeNear
		? ColorRGBA(1.0f, 0.62f, 0.24f, 1.0f)
		: ColorRGBA(0.32f, 0.88f, 1.0f, 1.0f);

	RenderMiniWorldViewport(Outer, m_TpPeekSmoothPos, 0.90f, true, Rounding, [&](const CScreenRect &) {
		if(!m_RingTex.IsValid())
			InitFxTextures();

		const float Pulse = 0.5f + 0.5f * std::sin(NowSec * 6.5f);
		for(size_t i = 0; i < m_vActiveTpOuts.size(); ++i)
		{
			const vec2 Pt = m_vActiveTpOuts[i];
			const bool Primary = ((int)i == m_ActiveTpOutIndex);
			const float R = Primary ? (24.0f + Pulse * 8.0f) : 18.0f;

			if(m_RingTex.IsValid())
			{
				Graphics()->TextureSet(m_RingTex);
				Graphics()->BlendAdditive();
				Graphics()->QuadsBegin();
				Graphics()->SetColor(Accent.r, Accent.g, Accent.b, Primary ? 0.92f : 0.45f);
				IGraphics::CQuadItem Q(Pt.x - R, Pt.y - R, R * 2.0f, R * 2.0f);
				Graphics()->QuadsDrawTL(&Q, 1);
				Graphics()->QuadsEnd();
				Graphics()->BlendNormal();
			}

			DrawWorldRectOutline(Graphics(), Pt - vec2(16.0f, 16.0f), Pt + vec2(16.0f, 16.0f), Primary ? 2.4f : 1.5f, ColorRGBA(Accent.r, Accent.g, Accent.b, Primary ? 0.95f : 0.55f));
		}
	});

	const float EffAlpha = m_TpPeekAlpha * HudLayout::AlphaFactor(HudLayout::MODULE_TP_PEEK);

	// Minimal translucent pill warning at bottom if freeze is right next to the exit
	if(m_TpExitHasFreezeNear)
	{
		const char *pWarn = "Freeze near exit";
		const float WarnW = std::min(Outer.w - 14.0f, TextRender()->TextWidth(7.8f, pWarn, -1) + 12.0f);
		CUIRect WarnPill = {Outer.x + (Outer.w - WarnW) * 0.5f, Outer.y + Outer.h - 17.0f, WarnW, 12.5f};
		WarnPill.Draw(ColorRGBA(0.55f, 0.14f, 0.12f, 0.72f * EffAlpha), IGraphics::CORNER_ALL, 5.0f);
		TextRender()->TextColor(ColorRGBA(1.0f, 0.90f, 0.76f, 0.96f * EffAlpha));
		TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.70f * EffAlpha));
		Ui()->DoLabel(&WarnPill, pWarn, 7.6f, TEXTALIGN_MC);
		TextRender()->TextColor(TextRender()->DefaultTextColor());
		TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
	}

	char aSubject[48];
	const char *pPrefix = m_ActiveTpIsCheck ? "CP" : "TP";
	if(m_vActiveTpOuts.size() > 1)
		str_format(aSubject, sizeof(aSubject), "%s #%d (%d/%d)", pPrefix, m_ActiveTpNum, m_ActiveTpOutIndex + 1, (int)m_vActiveTpOuts.size());
	else
		str_format(aSubject, sizeof(aSubject), "%s #%d", pPrefix, m_ActiveTpNum);

	DrawPipSubjectLabel(Outer, aSubject, EffAlpha, m_TpExitHasFreezeNear);
}
