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

