#include "../justclient.h"

#include <base/color.h>
#include <base/math.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>

#include <generated/protocol.h>

#include <game/client/components/camera.h>
#include <game/client/gameclient.h>
#include <game/collision.h>

#include <algorithm>
#include <cmath>

namespace
{
vec2 CatmullRom(vec2 P0, vec2 P1, vec2 P2, vec2 P3, float t)
{
	const float t2 = t * t;
	const float t3 = t2 * t;
	return (P1 * 2.0f +
		(P2 - P0) * t +
		(P0 * 2.0f - P1 * 5.0f + P2 * 4.0f - P3) * t2 +
		(-P0 + P1 * 3.0f - P2 * 3.0f + P3) * t3) * 0.5f;
}

void RenderChainAlongPolyline(
	IGraphics *pGraphics,
	IGraphics::CTextureHandle HeadTex,
	IGraphics::CTextureHandle ChainTex,
	int QuadContainerIdx,
	int HeadQuadOffset,
	int ChainQuadOffset,
	const vec2 *pPts,
	int NumPts,
	ColorRGBA Tint,
	float HeadScale,
	bool DrawHead)
{
	if(NumPts < 2 || QuadContainerIdx < 0)
		return;

	// Build cumulative arc length starting from HookPos (pPts[NumPts - 1]) toward TeePos (pPts[0])
	static vec2 s_aRevPts[128];
	static float s_aArc[128];
	const int Count = std::min(NumPts, 128);
	for(int i = 0; i < Count; ++i)
		s_aRevPts[i] = pPts[Count - 1 - i];

	s_aArc[0] = 0.0f;
	for(int i = 1; i < Count; ++i)
		s_aArc[i] = s_aArc[i - 1] + distance(s_aRevPts[i - 1], s_aRevPts[i]);

	const float TotalLen = s_aArc[Count - 1];
	if(TotalLen < 2.0f)
		return;

	auto SampleAtArc = [&](float Dist, vec2 &OutPos, vec2 &OutDirToTee) {
		int Seg = 1;
		while(Seg < Count - 1 && s_aArc[Seg] < Dist)
			Seg++;
		const float SegLen = std::max(0.001f, s_aArc[Seg] - s_aArc[Seg - 1]);
		const float Frac = std::clamp((Dist - s_aArc[Seg - 1]) / SegLen, 0.0f, 1.0f);
		OutPos = mix(s_aRevPts[Seg - 1], s_aRevPts[Seg], Frac);
		const vec2 Delta = s_aRevPts[Seg] - s_aRevPts[Seg - 1];
		const float DL = length(Delta);
		OutDirToTee = DL > 0.001f ? (Delta / DL) : vec2(1.0f, 0.0f);
	};

	// Draw hook head at exact anchor tip aligned to final rope tangent
	if(DrawHead && HeadTex.IsValid())
	{
		vec2 TipPos = s_aRevPts[0];
		vec2 TipDirToTee(1.0f, 0.0f);
		SampleAtArc(std::min(16.0f, TotalLen * 0.5f), TipPos, TipDirToTee);
		TipPos = s_aRevPts[0];

		pGraphics->TextureSet(HeadTex);
		pGraphics->SetColor(Tint);
		pGraphics->QuadsSetRotation(angle(TipDirToTee) + pi);
		pGraphics->RenderQuadContainerAsSprite(QuadContainerIdx, HeadQuadOffset, TipPos.x, TipPos.y, HeadScale, HeadScale);
	}

	// Draw chain links at authentic DDNet 24px spacing along the smooth curve
	if(ChainTex.IsValid())
	{
		static IGraphics::SRenderSpriteInfo s_aLinks[1024];
		int LinkCount = 0;
		for(float d = 24.0f; d < TotalLen && LinkCount < 1024; d += 24.0f)
		{
			vec2 LinkPos, DirToTee;
			SampleAtArc(d, LinkPos, DirToTee);
			s_aLinks[LinkCount].m_Pos[0] = LinkPos.x;
			s_aLinks[LinkCount].m_Pos[1] = LinkPos.y;
			s_aLinks[LinkCount].m_Scale = 1.0f;
			s_aLinks[LinkCount].m_Rotation = angle(DirToTee) + pi;
			LinkCount++;
		}
		if(LinkCount > 0)
		{
			pGraphics->TextureSet(ChainTex);
			pGraphics->SetColor(Tint);
			pGraphics->RenderQuadContainerAsSpriteMultiple(QuadContainerIdx, ChainQuadOffset, LinkCount, s_aLinks);
		}
	}

	pGraphics->QuadsSetRotation(0.0f);
	pGraphics->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
}
}

void CJustClient::ResetRopeHooks()
{
	for(auto &St : m_aRopeHooks)
		St = SRopeHookState{};
}

bool CJustClient::RenderVerletRopeHook(
	int ClientId,
	vec2 TeePos,
	vec2 HookPos,
	int HookState,
	float Alpha,
	int QuadContainerIdx,
	int HeadQuadOffset,
	int ChainQuadOffset,
	ColorRGBA TintColor,
	vec2 &OutHandDir)
{
	if(!g_Config.m_JcRopeHook)
		return false;
	if(ClientId < 0 || ClientId >= MAX_CLIENTS)
		return false;

	const bool IsLocal = (ClientId == GameClient()->m_Snap.m_LocalClientId) ||
			     (Client()->DummyConnected() && ClientId == GameClient()->m_aLocalIds[!g_Config.m_ClDummy]);
	if(!IsLocal && !g_Config.m_JcRopeHookOthers)
		return false;

	const float Dist = distance(TeePos, HookPos);
	if(Dist < 2.0f)
		return false;

	SRopeHookState &St = m_aRopeHooks[ClientId];
	const int64_t Now = time_get();
	const double Freq = (double)time_freq();
	const float Strength = std::clamp(g_Config.m_JcRopeHookStrength, 25, 200) / 100.0f;

	const vec2 ChordDir = (HookPos - TeePos) / Dist;
	const vec2 ChordPerp(-ChordDir.y, ChordDir.x);

	if(!m_InPipRender)
	{
		St.m_LastRenderedFrameTime = Now;
		St.m_LastAlpha = Alpha;
		St.m_LastTint = TintColor;
		St.m_LastQuadContainer = QuadContainerIdx;
		St.m_LastHeadOffset = HeadQuadOffset;
		St.m_LastChainOffset = ChainQuadOffset;

		const float DtRaw = (St.m_LastTime > 0) ? (float)((Now - St.m_LastTime) / Freq) : (1.0f / 60.0f);
		const float Dt = std::clamp(DtRaw, 0.0f, 0.05f);
		St.m_LastTime = Now;

		const bool TeleportJump = St.m_Active && (distance(St.m_PrevTeePos, TeePos) > 260.0f || distance(St.m_PrevHookPos, HookPos) > 320.0f);
		const bool FreshLaunch = !St.m_Active || St.m_Recoiling || TeleportJump || (St.m_PrevHookState <= 0 && HookState > 0);

		if(FreshLaunch)
		{
			St.m_Active = true;
			St.m_Recoiling = false;
			St.m_AccumDt = 0.0f;
			St.m_SlackLen = std::max(Dist * (1.0f + 0.14f * Strength), 32.0f);
			St.m_PluckAmp = 0.0f;
			St.m_PluckPhase = 0.0f;

			// Determine lively whip direction from Tee movement so the rope arcs naturally with inertia
			const vec2 TeeVel = GameClient()->m_aClients[ClientId].m_Predicted.m_Vel;
			const float SideBias = dot(TeeVel, ChordPerp);
			const float WhipSign = (std::abs(SideBias) > 0.35f) ? (SideBias > 0.0f ? -1.0f : 1.0f) : ((ChordDir.x >= 0.0f) ? -1.0f : 1.0f);
			const float WhipMag = std::clamp(11.0f + length(TeeVel) * 0.9f, 10.0f, 26.0f) * Strength;

			for(int i = 0; i < ROPE_HOOK_NODES; ++i)
			{
				const float u = (float)i / (float)(ROPE_HOOK_NODES - 1);
				const vec2 Base = mix(TeePos, HookPos, u);
				// Clean S-curve launch whip wave
				const float Wave = std::sin(u * pi * 2.0f) * (1.0f - u * 0.4f) * WhipSign * WhipMag * 0.25f;
				St.m_aPos[i] = Base + ChordPerp * Wave;
				// Seed transverse velocity into Verlet prev positions so it actively whips outward
				const float VelWave = std::sin(u * pi) * WhipSign * WhipMag * 0.14f;
				St.m_aPrev[i] = St.m_aPos[i] - ChordPerp * VelWave;
			}
		}
		else
		{
			// Detect hook latch transition: snap taut + guitar-string tension twang!
			if(St.m_PrevHookState == HOOK_FLYING && HookState == HOOK_GRABBED)
			{
				St.m_PluckAmp = std::clamp(Dist * 0.038f, 3.5f, 14.5f) * Strength;
				St.m_PluckPhase = 0.0f;
				St.m_SlackLen = std::min(St.m_SlackLen, Dist * 1.02f);

				// Give interior nodes a crisp snap impulse toward the taut chord
				for(int i = 1; i < ROPE_HOOK_NODES - 1; ++i)
				{
					const float u = (float)i / (float)(ROPE_HOOK_NODES - 1);
					const vec2 ChordPt = mix(TeePos, HookPos, u);
					St.m_aPos[i] = mix(St.m_aPos[i], ChordPt, 0.38f);
				}
			}

			// Fixed 240Hz Verlet sub-stepping for 100% FPS-independent rock-solid rope physics
			constexpr float FIXED_DT = 1.0f / 240.0f;
			St.m_AccumDt = std::min(St.m_AccumDt + Dt, FIXED_DT * 10.0f);

			const vec2 PrevTee = St.m_PrevTeePos;
			const vec2 PrevHook = St.m_PrevHookPos;
			const int Steps = (int)(St.m_AccumDt / FIXED_DT);

			for(int s = 0; s < Steps; ++s)
			{
				St.m_AccumDt -= FIXED_DT;
				const float StepFrac = (float)(s + 1) / (float)std::max(1, Steps);
				const vec2 StepTee = mix(PrevTee, TeePos, StepFrac);
				const vec2 StepHook = mix(PrevHook, HookPos, StepFrac);
				const float StepDist = std::max(2.0f, distance(StepTee, StepHook));

				// Dynamic slack / tension length evolution
				if(HookState == HOOK_FLYING)
				{
					const float TargetSlack = StepDist * (1.0f + 0.12f * Strength);
					St.m_SlackLen = mix(St.m_SlackLen, TargetSlack, std::clamp(FIXED_DT * 14.0f, 0.0f, 1.0f));
				}
				else if(HookState == HOOK_GRABBED)
				{
					if(StepDist >= St.m_SlackLen)
					{
						// Pulled taut!
						St.m_SlackLen = StepDist;
					}
					else
					{
						// Swinging inward / slack: gradually reels in while letting excess rope droop naturally
						const float ReelRate = 3.8f / std::max(0.5f, Strength);
						St.m_SlackLen = mix(St.m_SlackLen, StepDist, std::clamp(FIXED_DT * ReelRate, 0.0f, 1.0f));
						const float MaxSlack = StepDist * (1.0f + 0.24f * Strength);
						St.m_SlackLen = std::min(St.m_SlackLen, MaxSlack);
					}
				}
				else
				{
					// Retracting
					St.m_SlackLen = std::max(StepDist * 1.04f, mix(St.m_SlackLen, StepDist * 1.06f, std::clamp(FIXED_DT * 16.0f, 0.0f, 1.0f)));
				}

				// Tension ratio: 1.0 = razor taut, 0.0 = very slack
				const float SlackRatio = std::clamp((St.m_SlackLen - StepDist) / std::max(24.0f, StepDist * 0.22f), 0.0f, 1.0f);
				const float Gravity = mix(240.0f, 920.0f, SlackRatio) * Strength;
				const float Damping = (HookState == HOOK_GRABBED) ? 0.988f : 0.984f;

				// Verlet integration for interior nodes
				for(int i = 1; i < ROPE_HOOK_NODES - 1; ++i)
				{
					const vec2 Cur = St.m_aPos[i];
					vec2 Vel = (Cur - St.m_aPrev[i]) * Damping;
					// Clamp runaway velocities on teleports/extreme speed
					const float MaxStepVel = 18.0f;
					const float VLen = length(Vel);
					if(VLen > MaxStepVel)
						Vel *= (MaxStepVel / VLen);
					St.m_aPrev[i] = Cur;
					St.m_aPos[i] = Cur + Vel + vec2(0.0f, Gravity * FIXED_DT * FIXED_DT);
				}

				// Iterative distance constraints + endpoint pinning
				const float SegLen = std::max(1.0f, St.m_SlackLen / (float)(ROPE_HOOK_NODES - 1));
				constexpr int ITERATIONS = 7;
				for(int iter = 0; iter < ITERATIONS; ++iter)
				{
					St.m_aPos[0] = StepTee;
					St.m_aPos[ROPE_HOOK_NODES - 1] = StepHook;

					for(int i = 0; i < ROPE_HOOK_NODES - 1; ++i)
					{
						const vec2 Delta = St.m_aPos[i + 1] - St.m_aPos[i];
						const float D = length(Delta);
						if(D < 0.0001f)
							continue;
						const float Diff = (D - SegLen) / D;
						if(i == 0)
						{
							St.m_aPos[i + 1] -= Delta * Diff;
						}
						else if(i == ROPE_HOOK_NODES - 2)
						{
							St.m_aPos[i] += Delta * Diff;
						}
						else
						{
							St.m_aPos[i] += Delta * (Diff * 0.5f);
							St.m_aPos[i + 1] -= Delta * (Diff * 0.5f);
						}
					}
				}

				St.m_aPos[0] = StepTee;
				St.m_aPos[ROPE_HOOK_NODES - 1] = StepHook;

				// Gentle wall drape: push sagging interior nodes out of solid map walls
				for(int i = 1; i < ROPE_HOOK_NODES - 1; ++i)
				{
					if(Collision()->CheckPoint(St.m_aPos[i]))
					{
						const float u = (float)i / (float)(ROPE_HOOK_NODES - 1);
						const vec2 SafePt = mix(StepTee, StepHook, u);
						if(!Collision()->CheckPoint(St.m_aPrev[i]))
							St.m_aPos[i] = mix(St.m_aPrev[i], SafePt, 0.20f);
						else
							St.m_aPos[i] = mix(St.m_aPos[i], SafePt, 0.45f);
					}
				}
			}

			// Advance high-frequency latch pluck vibration
			if(St.m_PluckAmp > 0.05f)
			{
				St.m_PluckPhase += Dt * 64.0f;
				St.m_PluckAmp *= std::exp(-Dt * 12.0f);
			}
			else
			{
				St.m_PluckAmp = 0.0f;
			}
		}

		St.m_PrevHookState = HookState;
		St.m_PrevTeePos = TeePos;
		St.m_PrevHookPos = HookPos;
	}

	// Build smooth Catmull-Rom spline polyline from Verlet nodes (+ decaying latch twang)
	vec2 aNodes[ROPE_HOOK_NODES];
	for(int i = 0; i < ROPE_HOOK_NODES; ++i)
	{
		const float u = (float)i / (float)(ROPE_HOOK_NODES - 1);
		vec2 P = St.m_aPos[i];
		if(i == 0)
			P = TeePos;
		else if(i == ROPE_HOOK_NODES - 1)
			P = HookPos;
		else if(St.m_PluckAmp > 0.05f)
		{
			const float Vib = std::sin(St.m_PluckPhase) * std::sin(u * pi) * St.m_PluckAmp;
			P += ChordPerp * Vib;
		}
		aNodes[i] = P;
	}

	constexpr int SUBS = 3;
	static vec2 s_aSpline[(ROPE_HOOK_NODES - 1) * SUBS + 1];
	int SplineCount = 0;
	for(int i = 0; i < ROPE_HOOK_NODES - 1; ++i)
	{
		const vec2 P0 = aNodes[std::max(0, i - 1)];
		const vec2 P1 = aNodes[i];
		const vec2 P2 = aNodes[i + 1];
		const vec2 P3 = aNodes[std::min(ROPE_HOOK_NODES - 1, i + 2)];
		for(int k = 0; k < SUBS; ++k)
		{
			s_aSpline[SplineCount++] = CatmullRom(P0, P1, P2, P3, (float)k / (float)SUBS);
		}
	}
	s_aSpline[SplineCount++] = aNodes[ROPE_HOOK_NODES - 1];

	// Output smooth first-segment tangent so the Tee's hand physically aims along the rope curve!
	const vec2 HandDelta = s_aSpline[std::min(2, SplineCount - 1)] - TeePos;
	const float HandLen = length(HandDelta);
	OutHandDir = HandLen > 0.001f ? (HandDelta / HandLen) : ChordDir;

	RenderChainAlongPolyline(
		Graphics(),
		GameClient()->m_GameSkin.m_SpriteHookHead,
		GameClient()->m_GameSkin.m_SpriteHookChain,
		QuadContainerIdx,
		HeadQuadOffset,
		ChainQuadOffset,
		s_aSpline,
		SplineCount,
		TintColor,
		1.0f,
		true);

	return true;
}

void CJustClient::RenderRopeHookRecoils()
{
	if(!g_Config.m_JcRopeHook || !g_Config.m_JcRopeHookRecoil)
		return;
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	const int64_t Now = time_get();
	const double Freq = (double)time_freq();
	const CScreenRect WorldScreen = Graphics()->MapScreenToWorld(
		GameClient()->m_Camera.m_Center.x, GameClient()->m_Camera.m_Center.y,
		100.0f, 100.0f, 100.0f, 0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	Graphics()->MapScreen(WorldScreen);

	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		SRopeHookState &St = m_aRopeHooks[i];
		if(!St.m_Active)
			continue;

		// If RenderVerletRopeHook ran for this player within the last ~25ms, hook is still live
		const double SinceRendered = (Now - St.m_LastRenderedFrameTime) / Freq;
		if(!St.m_Recoiling)
		{
			if(SinceRendered < 0.028)
				continue;

			// Player just released hook! Start snappy elastic recoil back into their hand
			const bool Alive = GameClient()->m_Snap.m_aCharacters[i].m_Active ||
					   (GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(i));
			const float LastLen = distance(St.m_aPos[0], St.m_aPos[ROPE_HOOK_NODES - 1]);
			if(!Alive || LastLen < 28.0f || St.m_LastQuadContainer < 0)
			{
				St.m_Active = false;
				St.m_PrevHookState = 0;
				continue;
			}

			St.m_Recoiling = true;
			St.m_RecoilTimer = 0.0f;
			St.m_RecoilLife = std::clamp(0.09f + LastLen / 2200.0f, 0.10f, 0.21f);
			St.m_PrevHookState = 0;
			St.m_LastTime = Now;
		}

		// Step recoil physics
		const float Dt = std::clamp((float)((Now - St.m_LastTime) / Freq), 0.0f, 0.05f);
		St.m_LastTime = Now;
		St.m_RecoilTimer += Dt;

		const bool Alive = GameClient()->m_Snap.m_aCharacters[i].m_Active ||
				   (GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(i));
		if(!Alive || St.m_RecoilTimer >= St.m_RecoilLife)
		{
			St.m_Active = false;
			St.m_Recoiling = false;
			continue;
		}

		const vec2 TeePos = GameClient()->m_aClients[i].m_RenderPos;
		if(distance(TeePos, St.m_aPos[0]) > 260.0f)
		{
			St.m_Active = false;
			St.m_Recoiling = false;
			continue;
		}

		const float T = std::clamp(St.m_RecoilTimer / St.m_RecoilLife, 0.0f, 1.0f);
		const float PullRate = 18.0f + T * 34.0f;

		// Pin base to moving Tee and whip the released tip rapidly back toward TeePos
		St.m_aPos[0] = TeePos;
		const vec2 Tip = St.m_aPos[ROPE_HOOK_NODES - 1];
		const vec2 NewTip = mix(Tip, TeePos, std::clamp(Dt * PullRate, 0.0f, 0.85f));
		St.m_aPos[ROPE_HOOK_NODES - 1] = NewTip;

		const float CurSpan = distance(TeePos, NewTip);
		if(CurSpan < 14.0f)
		{
			St.m_Active = false;
			St.m_Recoiling = false;
			continue;
		}

		// Verlet inertia + slack whip as the chain snaps back
		const float SegLen = std::max(1.0f, (CurSpan * 1.08f) / (float)(ROPE_HOOK_NODES - 1));
		for(int n = 1; n < ROPE_HOOK_NODES - 1; ++n)
		{
			const vec2 Cur = St.m_aPos[n];
			const vec2 Vel = (Cur - St.m_aPrev[n]) * 0.90f;
			St.m_aPrev[n] = Cur;
			const float u = (float)n / (float)(ROPE_HOOK_NODES - 1);
			const vec2 Target = mix(TeePos, NewTip, u);
			St.m_aPos[n] = mix(Cur + Vel + vec2(0.0f, 620.0f * Dt * Dt), Target, std::clamp(Dt * (10.0f + T * 18.0f), 0.0f, 0.75f));
		}
		for(int iter = 0; iter < 4; ++iter)
		{
			St.m_aPos[0] = TeePos;
			St.m_aPos[ROPE_HOOK_NODES - 1] = NewTip;
			for(int n = 0; n < ROPE_HOOK_NODES - 1; ++n)
			{
				const vec2 Delta = St.m_aPos[n + 1] - St.m_aPos[n];
				const float D = length(Delta);
				if(D < 0.001f)
					continue;
				const float Diff = (D - SegLen) / D;
				if(n == 0)
					St.m_aPos[n + 1] -= Delta * Diff;
				else if(n == ROPE_HOOK_NODES - 2)
					St.m_aPos[n] += Delta * Diff;
				else
				{
					St.m_aPos[n] += Delta * (Diff * 0.5f);
					St.m_aPos[n + 1] -= Delta * (Diff * 0.5f);
				}
			}
		}

		// Smooth Catmull-Rom spline for recoil render
		constexpr int SUBS = 2;
		static vec2 s_aSpline[(ROPE_HOOK_NODES - 1) * SUBS + 1];
		int SplineCount = 0;
		for(int n = 0; n < ROPE_HOOK_NODES - 1; ++n)
		{
			const vec2 P0 = St.m_aPos[std::max(0, n - 1)];
			const vec2 P1 = St.m_aPos[n];
			const vec2 P2 = St.m_aPos[n + 1];
			const vec2 P3 = St.m_aPos[std::min(ROPE_HOOK_NODES - 1, n + 2)];
			for(int k = 0; k < SUBS; ++k)
				s_aSpline[SplineCount++] = CatmullRom(P0, P1, P2, P3, (float)k / (float)SUBS);
		}
		s_aSpline[SplineCount++] = St.m_aPos[ROPE_HOOK_NODES - 1];

		const float Fade = (1.0f - T * T);
		ColorRGBA RecoilTint = St.m_LastTint;
		RecoilTint.a *= Fade * 0.88f;

		RenderChainAlongPolyline(
			Graphics(),
			GameClient()->m_GameSkin.m_SpriteHookHead,
			GameClient()->m_GameSkin.m_SpriteHookChain,
			St.m_LastQuadContainer,
			St.m_LastHeadOffset,
			St.m_LastChainOffset,
			s_aSpline,
			SplineCount,
			RecoilTint,
			0.70f + 0.30f * Fade,
			true);
	}
}
