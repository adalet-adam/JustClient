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

