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

void CJustClient::AddBloomPoint(vec2 Pos, float Radius, ColorRGBA Color, float CoreAlpha, float HaloAlpha)
{
	if(m_InPipRender || !g_Config.m_JcBloom || m_vBloomPoints.size() >= 2048)
		return;
	m_vBloomPoints.push_back({Pos, Radius, Color, CoreAlpha, HaloAlpha});
}

void CJustClient::AddBloomBeam(vec2 From, vec2 To, float CoreHalfW, float HaloHalfW, ColorRGBA Color, float CoreAlpha, float HaloAlpha)
{
	if(m_InPipRender || !g_Config.m_JcBloom || m_vBloomBeams.size() >= 512)
		return;
	m_vBloomBeams.push_back({From, To, CoreHalfW, HaloHalfW, Color, CoreAlpha, HaloAlpha});
}

void CJustClient::RebuildEmissiveMapTiles()
{
	m_vEmissiveMapTiles.clear();
	const int MapW = Collision()->GetWidth();
	const int MapH = Collision()->GetHeight();
	if(MapW <= 0 || MapH <= 0)
		return;

	const CTile *pGame = Collision()->GameLayer();
	const CTeleTile *pTele = Collision()->TeleLayer();
	const CSpeedupTile *pSpeedup = Collision()->SpeedupLayer();

	for(int y = 0; y < MapH; ++y)
	{
		for(int x = 0; x < MapW; ++x)
		{
			const int Idx = y * MapW + x;
			const vec2 TilePos((float)x * 32.0f + 16.0f, (float)y * 32.0f + 16.0f);

			if(pGame)
			{
				const unsigned char Tile = pGame[Idx].m_Index;
				if(Tile == TILE_FINISH)
					m_vEmissiveMapTiles.push_back({TilePos, 32.0f, ColorRGBA(1.0f, 0.84f, 0.34f, 1.0f), 0.24f, 0.11f});
				else if(Tile == TILE_START)
					m_vEmissiveMapTiles.push_back({TilePos, 30.0f, ColorRGBA(0.36f, 0.96f, 0.56f, 1.0f), 0.20f, 0.09f});
			}

			if(pTele)
			{
				const unsigned char TType = pTele[Idx].m_Type;
				if(TType == TILE_TELEIN || TType == TILE_TELEINWEAPON || TType == TILE_TELEINHOOK)
					m_vEmissiveMapTiles.push_back({TilePos, 34.0f, ColorRGBA(0.30f, 0.72f, 1.0f, 1.0f), 0.26f, 0.12f});
				else if(TType == TILE_TELEINEVIL)
					m_vEmissiveMapTiles.push_back({TilePos, 34.0f, ColorRGBA(0.98f, 0.34f, 0.50f, 1.0f), 0.28f, 0.13f});
				else if(TType == TILE_TELEOUT)
					m_vEmissiveMapTiles.push_back({TilePos, 30.0f, ColorRGBA(0.45f, 0.88f, 1.0f, 1.0f), 0.20f, 0.09f});
			}

			if(pSpeedup && pSpeedup[Idx].m_Force > 0)
			{
				m_vEmissiveMapTiles.push_back({TilePos, 30.0f, ColorRGBA(0.38f, 0.92f, 1.0f, 1.0f), 0.22f, 0.10f});
			}
		}
	}

	std::sort(m_vEmissiveMapTiles.begin(), m_vEmissiveMapTiles.end(), [](const SEmissiveMapTile &A, const SEmissiveMapTile &B) {
		return A.m_Pos.x < B.m_Pos.x;
	});
}

void CJustClient::RenderBloomPass()
{
	if(!g_Config.m_JcBloom || (Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK))
	{
		m_vBloomPoints.clear();
		m_vBloomBeams.clear();
		return;
	}
	if(!m_GlowTex.IsValid())
		InitFxTextures();
	if(!m_GlowTex.IsValid())
	{
		m_vBloomPoints.clear();
		m_vBloomBeams.clear();
		return;
	}

	const float Strength = std::clamp(g_Config.m_JcBloomStrength, 10, 150) / 100.0f;
	const float Zoom = std::max(GameClient()->m_Camera.m_Zoom, 0.25f);
	// Gently keep bloom readable on zoom-out instead of shrinking into invisible sub-pixels
	const float ZoomRadiusComp = std::clamp(std::sqrt(std::max(Zoom, 1.0f)), 1.0f, 2.0f);
	const float RadiusMul = (std::clamp(g_Config.m_JcBloomRadius, 50, 150) / 100.0f) * ZoomRadiusComp;
	const float HdrBoost = g_Config.m_JcVulkanHdr ? 1.15f : 1.0f;
	const float EffStrength = Strength * HdrBoost;

	const CScreenRect WorldScreen = Graphics()->MapScreenToWorld(
		GameClient()->m_Camera.m_Center.x, GameClient()->m_Camera.m_Center.y,
		100.0f, 100.0f, 100.0f, 0.0f, 0.0f, Graphics()->ScreenAspect(), Zoom);
	Graphics()->MapScreen(WorldScreen);

	const float Pad = 180.0f * RadiusMul;
	const float ViewL = WorldScreen.m_TopLeft.x - Pad;
	const float ViewR = WorldScreen.m_BottomRight.x + Pad;
	const float ViewT = WorldScreen.m_TopLeft.y - Pad;
	const float ViewB = WorldScreen.m_BottomRight.y + Pad;

	auto InView = [&](vec2 Pos) -> bool {
		return Pos.x >= ViewL && Pos.x <= ViewR && Pos.y >= ViewT && Pos.y <= ViewB;
	};

	Graphics()->TextureSet(m_GlowTex);
	Graphics()->BlendAdditive();
	Graphics()->QuadsBegin();
	Graphics()->QuadsSetRotation(0.0f);

	// 1. Continuous Gaussian Beam Ribbons (Lasers)
	if(!m_vBloomBeams.empty())
	{
		Graphics()->QuadsSetSubsetFree(
			0.5f, 0.0f,
			0.5f, 1.0f,
			0.5f, 0.0f,
			0.5f, 1.0f);
		for(const auto &B : m_vBloomBeams)
		{
			const vec2 Diff = B.m_To - B.m_From;
			const float Len = length(Diff);
			if(Len < 0.5f)
				continue;
			const vec2 Dir = Diff / Len;
			const vec2 Perp(-Dir.y, Dir.x);

			const float A2 = std::clamp(B.m_HaloAlpha * EffStrength, 0.0f, 0.72f);
			if(A2 > 0.004f)
			{
				const vec2 Off2 = Perp * (B.m_HaloHalfW * RadiusMul);
				Graphics()->SetColor(B.m_Color.r, B.m_Color.g, B.m_Color.b, A2);
				IGraphics::CFreeformItem WideRibbon(
					B.m_From - Off2, B.m_From + Off2,
					B.m_To - Off2, B.m_To + Off2);
				Graphics()->QuadsDrawFreeform(&WideRibbon, 1);
			}

			const float A1 = std::clamp(B.m_CoreAlpha * EffStrength, 0.0f, 0.92f);
			if(A1 > 0.004f)
			{
				const vec2 Off1 = Perp * (B.m_CoreHalfW * RadiusMul);
				Graphics()->SetColor(B.m_Color.r, B.m_Color.g, B.m_Color.b, A1);
				IGraphics::CFreeformItem CoreRibbon(
					B.m_From - Off1, B.m_From + Off1,
					B.m_To - Off1, B.m_To + Off1);
				Graphics()->QuadsDrawFreeform(&CoreRibbon, 1);
			}
		}
		Graphics()->QuadsSetSubset(0.0f, 0.0f, 1.0f, 1.0f);
	}

	// Dual-layer circular Gaussian bloom helper
	auto EmitBloom = [&](vec2 Pos, float BaseRadius, ColorRGBA Col, float CoreAlpha, float HaloAlpha) {
		const float R1 = BaseRadius * RadiusMul;
		const float R2 = BaseRadius * 2.25f * RadiusMul;
		const float A1 = std::clamp(CoreAlpha * EffStrength, 0.0f, 0.92f);
		const float A2 = std::clamp(HaloAlpha * EffStrength, 0.0f, 0.62f);
		if(A2 > 0.004f)
		{
			Graphics()->SetColor(Col.r, Col.g, Col.b, A2);
			IGraphics::CQuadItem Wide(Pos.x, Pos.y, R2 * 2.0f, R2 * 2.0f);
			Graphics()->QuadsDraw(&Wide, 1);
		}
		if(A1 > 0.004f)
		{
			Graphics()->SetColor(Col.r, Col.g, Col.b, A1);
			IGraphics::CQuadItem Core(Pos.x, Pos.y, R1 * 2.0f, R1 * 2.0f);
			Graphics()->QuadsDraw(&Core, 1);
		}
	};

	// 2. Projectiles, Rockets, Pickups & Laser Endpoints from CItems
	for(const auto &Pt : m_vBloomPoints)
	{
		if(InView(Pt.m_Pos))
			EmitBloom(Pt.m_Pos, Pt.m_Radius, Pt.m_Color, Pt.m_CoreAlpha, Pt.m_HaloAlpha);
	}

	// 3. Cached Map Emissive Tiles (Teleporters, Finish/Start, Speedups) — binary-searched by X for O(log N + visible) speed!
	if(!m_vEmissiveMapTiles.empty())
	{
		const bool ZoomedOutTileOpt = Zoom > 1.8f;
		auto It = std::lower_bound(m_vEmissiveMapTiles.begin(), m_vEmissiveMapTiles.end(), ViewL, [](const SEmissiveMapTile &T, float X) {
			return T.m_Pos.x < X;
		});
		int EmittedTiles = 0;
		for(; It != m_vEmissiveMapTiles.end() && It->m_Pos.x <= ViewR; ++It)
		{
			if(It->m_Pos.y < ViewT || It->m_Pos.y > ViewB)
				continue;
			if(ZoomedOutTileOpt)
			{
				const float R = It->m_Radius * 1.45f * RadiusMul;
				const float A = std::clamp((It->m_CoreAlpha + It->m_HaloAlpha * 0.5f) * EffStrength, 0.0f, 0.85f);
				if(A > 0.004f)
				{
					Graphics()->SetColor(It->m_Color.r, It->m_Color.g, It->m_Color.b, A);
					IGraphics::CQuadItem Q(It->m_Pos.x, It->m_Pos.y, R * 2.0f, R * 2.0f);
					Graphics()->QuadsDraw(&Q, 1);
				}
			}
			else
			{
				EmitBloom(It->m_Pos, It->m_Radius, It->m_Color, It->m_CoreAlpha, It->m_HaloAlpha);
			}
			if(++EmittedTiles >= 384)
				break;
		}
	}

	// 4. Frozen frost halo & Ninja aura only (no hook tip glow or generic tee body glow)
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		const auto &Cl = GameClient()->m_aClients[i];
		if(!Cl.m_Active || !GameClient()->m_Snap.m_aCharacters[i].m_Active)
			continue;
		const vec2 Pos = Cl.m_RenderPos;
		if(!InView(Pos))
			continue;

		const bool Frozen = Cl.m_FreezeEnd > 0 || Cl.m_DeepFrozen;
		const bool Ninja = Cl.m_RenderCur.m_Weapon == WEAPON_NINJA;
		if(Frozen)
		{
			EmitBloom(Pos, 38.0f, ColorRGBA(0.42f, 0.88f, 1.0f, 1.0f), 0.34f, 0.16f);
		}
		else if(Ninja)
		{
			EmitBloom(Pos, 40.0f, ColorRGBA(0.76f, 0.46f, 1.0f, 1.0f), 0.38f, 0.18f);
		}
	}

	// 5. Active Shockwaves & Explosions
	for(const auto &W : m_vShockwaves)
	{
		const float T = std::clamp(W.m_Age / std::max(W.m_Life, 0.01f), 0.0f, 1.0f);
		const float Fade = (1.0f - T) * (1.0f - T);
		if(Fade > 0.02f && InView(W.m_Pos))
			EmitBloom(W.m_Pos, mix(W.m_StartR, W.m_EndR, T) * 0.90f, W.m_Color, 0.46f * Fade, 0.22f * Fade);
	}

	Graphics()->QuadsEnd();
	Graphics()->BlendNormal();

	m_vBloomPoints.clear();
	m_vBloomBeams.clear();
}

void CJustClient::RenderHdrPass()
{
	if(g_Config.m_JcVulkanHdr == 0)
		return;

	// Real-time HDR paper-white luminance & contrast pass (zero extra render pass, instant feedback, zero FPS loss)
	const CUIRect *pScreen = Ui()->Screen();
	const float Nits = (float)std::clamp(g_Config.m_JcVulkanHdrNits, 80, 1000);
	Graphics()->TextureClear();

	if(Nits > 200.0f)
	{
		// Crisp additive luminance lift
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

