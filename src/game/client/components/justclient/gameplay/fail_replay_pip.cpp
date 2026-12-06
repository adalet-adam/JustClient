#include "../justclient.h"

#include <base/color.h>
#include <base/math.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <generated/client_data.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/bestclient/hud_editor.h>
#include <game/client/components/hud_layout.h>
#include <game/client/components/menus.h>
#include <game/client/components/players.h>
#include <game/client/components/scoreboard.h>
#include <game/client/gameclient.h>
#include <game/client/laser_data.h>
#include <game/client/prediction/entities/character.h>
#include <game/client/projectile_data.h>
#include <game/client/render.h>
#include <game/client/ui.h>
#include <game/collision.h>

#include <algorithm>
#include <cmath>

namespace
{
void DrawReplaySegment(IGraphics *pGraphics, vec2 A, vec2 B, float HalfW)
{
	const vec2 Diff = B - A;
	const float Len = length(Diff);
	if(Len < 0.5f)
		return;
	const vec2 Perp = vec2(-Diff.y, Diff.x) * (HalfW / Len);
	IGraphics::CFreeformItem Q(
		A.x - Perp.x, A.y - Perp.y,
		A.x + Perp.x, A.y + Perp.y,
		B.x - Perp.x, B.y - Perp.y,
		B.x + Perp.x, B.y + Perp.y);
	pGraphics->QuadsDrawFreeform(&Q, 1);
}
}

void CJustClient::ResetFailReplayBuffer()
{
	m_vReplayRing.clear();
	m_ReplayRingHead = 0;
	m_ReplayRingCount = 0;
	m_ReplayLastRecordTick = -1;
	m_ReplayPendingAutoFrames = 0;
	m_vReplayClip.clear();
	m_ReplayTriggerFrameIdx = -1;
	m_FailReplayPlaying = false;
	m_FailReplayTimeSec = 0.0;
	m_FailReplayLastWallTime = 0;
	m_FailReplayCursor = 0.0f;
	m_FailReplayHoldEnd = 0.0f;
	m_FailReplayAlpha = 0.0f;
}

void CJustClient::StopFailReplay()
{
	m_FailReplayPlaying = false;
	m_ReplayPendingAutoFrames = 0;
}

void CJustClient::NotifyFailReplayFreeze()
{
	if(g_Config.m_JcFailReplay != 2)
		return;
	if(Client()->State() != IClient::STATE_ONLINE)
		return;
	if(m_ReplayRingCount < 15)
		return;
	// Capture ~12 post-freeze ticks (~0.24s) so the player clearly sees the freeze impact
	m_ReplayPendingAutoFrames = 12;
}

void CJustClient::TriggerFailReplay(bool FromAutoFreeze)
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	if(!FromAutoFreeze && g_Config.m_JcFailReplay == 0)
	{
		ShowToast("Fail Replay", "Enable Manual or Auto Freeze mode in JustClient -> Gameplay", nullptr, false, 3.0f);
		return;
	}

	if(!FromAutoFreeze && m_FailReplayPlaying && m_FailReplayCursor < std::max(1.0f, (float)m_vReplayClip.size() * 0.65f))
	{
		StopFailReplay();
		return;
	}

	if(m_ReplayRingCount < 6)
	{
		if(!FromAutoFreeze)
			ShowToast("Fail Replay", "Not enough recent frames buffered yet", nullptr, false, 2.2f);
		return;
	}

	const double WantSec = (double)std::clamp(g_Config.m_JcFailReplaySec, 2, 6) + (FromAutoFreeze ? 0.25 : 0.0);
	const int LatestRingIdx = (m_ReplayRingHead - 1 + FAIL_REPLAY_RING_CAP) % FAIL_REPLAY_RING_CAP;
	const double LatestTime = m_vReplayRing[LatestRingIdx].m_CaptureTimeSec;
	const double CutoffTime = LatestTime - WantSec;

	// Find earliest frame in ring within WantSec real seconds of LatestTime
	int TakeCount = 0;
	for(int k = 1; k <= m_ReplayRingCount; ++k)
	{
		const int RingIdx = (m_ReplayRingHead - k + FAIL_REPLAY_RING_CAP) % FAIL_REPLAY_RING_CAP;
		TakeCount = k;
		if(m_vReplayRing[RingIdx].m_CaptureTimeSec <= CutoffTime)
			break;
	}
	if(TakeCount < 3)
		return;

	m_vReplayClip.clear();
	m_vReplayClip.reserve((size_t)TakeCount);

	const int StartIdx = (m_ReplayRingHead - TakeCount + FAIL_REPLAY_RING_CAP) % FAIL_REPLAY_RING_CAP;
	for(int i = 0; i < TakeCount; ++i)
	{
		const int RingIdx = (StartIdx + i) % FAIL_REPLAY_RING_CAP;
		m_vReplayClip.push_back(m_vReplayRing[RingIdx]);
	}

	// Find exact freeze transition frame near end of clip for timeline red marker
	m_ReplayTriggerFrameIdx = (int)m_vReplayClip.size() - 1;
	for(int i = (int)m_vReplayClip.size() - 1; i >= 1; --i)
	{
		if(m_vReplayClip[i].m_LocalFrozen && !m_vReplayClip[i - 1].m_LocalFrozen)
		{
			m_ReplayTriggerFrameIdx = i;
			break;
		}
	}

	m_FailReplayPlaying = true;
	m_FailReplayTimeSec = m_vReplayClip.front().m_CaptureTimeSec;
	m_FailReplayLastWallTime = time_get();
	m_FailReplayCursor = 0.0f;
	m_FailReplayHoldEnd = 1.15f;
}

void CJustClient::UpdateFailReplayRecorder()
{
	if(g_Config.m_JcFailReplay <= 0)
		return;
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;

	const int CurTick = Client()->GameTick(g_Config.m_ClDummy);
	if(CurTick == m_ReplayLastRecordTick)
		return;
	m_ReplayLastRecordTick = CurTick;

	const bool PracticeActive = GameClient()->m_FastPractice.Active();
	int LocalId = GameClient()->m_Snap.m_LocalClientId;
	if(PracticeActive && GameClient()->m_FastPractice.ControlledPracticeId() >= 0)
		LocalId = GameClient()->m_FastPractice.ControlledPracticeId();

	if(LocalId < 0 || LocalId >= MAX_CLIENTS)
		return;

	const bool LocalActive = PracticeActive
		? GameClient()->m_FastPractice.IsPracticeParticipant(LocalId)
		: (GameClient()->m_Snap.m_aCharacters[LocalId].m_Active && !GameClient()->m_Snap.m_SpecInfo.m_Active);
	if(!LocalActive)
		return;

	if((int)m_vReplayRing.size() < FAIL_REPLAY_RING_CAP)
		m_vReplayRing.resize(FAIL_REPLAY_RING_CAP);

	SReplayFrame &Frame = m_vReplayRing[m_ReplayRingHead];
	Frame.m_Tick = CurTick;
	Frame.m_CaptureTimeSec = time_get() / (double)time_freq();
	Frame.m_LocalClientId = LocalId;
	Frame.m_vTees.clear();
	Frame.m_vProjs.clear();

	const vec2 FocusPos = GameClient()->m_aClients[LocalId].m_RenderPos;
	Frame.m_FocusPos = FocusPos;
	if(PracticeActive)
		Frame.m_LocalFrozen = GameClient()->m_FastPractice.ShouldShowPracticeFrozenSkin(LocalId);
	else
		Frame.m_LocalFrozen = GameClient()->m_aClients[LocalId].m_Predicted.m_FreezeEnd > 0 || GameClient()->m_aClients[LocalId].m_Predicted.m_LiveFrozen;

	// Record local player + up to 15 nearby active players
	for(int i = 0; i < MAX_CLIENTS; ++i)
	{
		if(Frame.m_vTees.size() >= 16)
			break;
		const bool Active = PracticeActive
			? GameClient()->m_FastPractice.IsPracticeParticipant(i)
			: (GameClient()->m_Snap.m_aCharacters[i].m_Active && GameClient()->m_aClients[i].m_Active);
		if(!Active)
			continue;

		const auto &C = GameClient()->m_aClients[i];
		const vec2 Pos = C.m_RenderPos;
		if(i != LocalId && distance(Pos, FocusPos) > 900.0f)
			continue;

		SReplayTee Tee;
		Tee.m_ClientId = i;
		Tee.m_Pos = Pos;
		Tee.m_IsLocal = (i == LocalId);

		if(PracticeActive)
		{
			if(const CCharacter *pChar = GameClient()->m_FastPractice.PracticeWorld().GetCharacterById(i))
			{
				Tee.m_Vel = pChar->Core()->m_Vel;
				Tee.m_HookState = pChar->Core()->m_HookState;
				Tee.m_HookPos = pChar->Core()->m_HookPos;
				Tee.m_HookedPlayer = pChar->Core()->HookedPlayer();
			}
			Tee.m_Frozen = GameClient()->m_FastPractice.ShouldShowPracticeFrozenSkin(i);
		}
		else if(i == GameClient()->m_aLocalIds[0] || i == GameClient()->m_aLocalIds[1])
		{
			Tee.m_Vel = C.m_Predicted.m_Vel;
			Tee.m_HookState = C.m_Predicted.m_HookState;
			Tee.m_HookPos = C.m_Predicted.m_HookPos;
			Tee.m_HookedPlayer = C.m_Predicted.HookedPlayer();
			Tee.m_Frozen = (C.m_Predicted.m_FreezeEnd != 0 || C.m_Predicted.m_LiveFrozen);
		}
		else
		{
			Tee.m_Vel = vec2((float)C.m_RenderCur.m_VelX, (float)C.m_RenderCur.m_VelY) / 256.0f;
			Tee.m_HookState = C.m_RenderCur.m_HookState;
			Tee.m_HookPos = vec2((float)C.m_RenderCur.m_HookX, (float)C.m_RenderCur.m_HookY);
			Tee.m_HookedPlayer = C.m_RenderCur.m_HookedPlayer;
			Tee.m_Frozen = (C.m_FreezeEnd != 0 || C.m_LiveFrozen ||
				(GameClient()->m_Snap.m_aCharacters[i].m_HasExtendedData && GameClient()->m_Snap.m_aCharacters[i].m_ExtendedData.m_FreezeEnd != 0));
		}

		const float Angle = (float)C.m_RenderCur.m_Angle / 256.0f;
		Tee.m_AimDir = direction(Angle);
		Tee.m_Weapon = C.m_RenderCur.m_Weapon;
		Tee.m_Emote = Tee.m_Frozen ? EMOTE_BLINK : C.m_RenderCur.m_Emote;
		Tee.m_Grounded = Collision()->IsOnGround(Pos, 28.0f);
		Frame.m_vTees.push_back(Tee);
	}

	// Record up to 24 nearby lasers and projectiles from current snapshot
	for(const CSnapEntities &Ent : GameClient()->SnapEntities())
	{
		if(Frame.m_vProjs.size() >= 24)
			break;
		const IClient::CSnapItem Item = Ent.m_Item;
		if(Item.m_Type == NETOBJTYPE_LASER || Item.m_Type == NETOBJTYPE_DDNETLASER)
		{
			CLaserData Data = ExtractLaserInfo(Item.m_Type, Item.m_pData, &GameClient()->m_GameWorld, Ent.m_pDataEx);
			if(distance(Data.m_From, FocusPos) > 950.0f && distance(Data.m_To, FocusPos) > 950.0f)
				continue;
			SReplayProj P;
			P.m_IsLaser = true;
			P.m_Type = Data.m_Type;
			P.m_Pos = Data.m_From;
			P.m_To = Data.m_To;
			Frame.m_vProjs.push_back(P);
		}
		else if(Item.m_Type == NETOBJTYPE_PROJECTILE || Item.m_Type == NETOBJTYPE_DDRACEPROJECTILE || Item.m_Type == NETOBJTYPE_DDNETPROJECTILE)
		{
			CProjectileData Data = ExtractProjectileInfo(Item.m_Type, Item.m_pData, &GameClient()->m_GameWorld, Ent.m_pDataEx);
			const float Time = std::max(0.0f, (CurTick - Data.m_StartTick) / 50.0f);
			if(Time > 5.0f)
				continue;
			const float Curvature = (Data.m_Type == WEAPON_GRENADE) ? 7.0f : ((Data.m_Type == WEAPON_SHOTGUN) ? 1.25f : 1.25f);
			const float Speed = (Data.m_Type == WEAPON_GRENADE) ? 1000.0f : ((Data.m_Type == WEAPON_SHOTGUN) ? 2750.0f : 2200.0f);
			vec2 CurPos = Data.m_StartPos + Data.m_StartVel * (Time * Speed);
			CurPos.y += Curvature * 0.5f * (Time * Speed) * (Time * Speed) / 10000.0f;
			if(distance(CurPos, FocusPos) > 900.0f)
				continue;
			SReplayProj P;
			P.m_IsLaser = false;
			P.m_Type = Data.m_Type;
			P.m_Pos = CurPos;
			Frame.m_vProjs.push_back(P);
		}
	}

	m_ReplayRingHead = (m_ReplayRingHead + 1) % FAIL_REPLAY_RING_CAP;
	if(m_ReplayRingCount < FAIL_REPLAY_RING_CAP)
		m_ReplayRingCount++;

	if(m_ReplayPendingAutoFrames > 0)
	{
		m_ReplayPendingAutoFrames--;
		if(m_ReplayPendingAutoFrames == 0)
			TriggerFailReplay(true);
	}
}

void CJustClient::RenderFailReplayPip()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;
	if(GameClient()->m_Menus.IsActive() || GameClient()->m_Scoreboard.IsActive())
		return;

	const bool InHudEditor = GameClient()->m_HudEditor.IsActive();
	const int64_t Now = time_get();
	const double RealDt = (m_FailReplayLastWallTime > 0)
		? std::clamp((Now - m_FailReplayLastWallTime) / (double)time_freq(), 0.0, 0.1)
		: 0.0;
	m_FailReplayLastWallTime = Now;

	if(!m_FailReplayPlaying || m_vReplayClip.size() < 2 || !HudLayout::IsEnabled(HudLayout::MODULE_FAIL_REPLAY))
	{
		m_FailReplayAlpha = std::max(0.0f, m_FailReplayAlpha - (float)RealDt * 6.0f);
		if(InHudEditor)
			RenderPipHudEditorPreview(HudLayout::MODULE_FAIL_REPLAY, "Fail Replay");
		return;
	}

	const double SpeedFactor = std::clamp(g_Config.m_JcFailReplaySpeed, 15, 100) / 100.0;
	const double StartTime = m_vReplayClip.front().m_CaptureTimeSec;
	const double EndTime = m_vReplayClip.back().m_CaptureTimeSec;
	const double TotalDur = std::max(0.05, EndTime - StartTime);

	if(m_FailReplayTimeSec < EndTime)
	{
		m_FailReplayTimeSec = std::min(EndTime, m_FailReplayTimeSec + RealDt * SpeedFactor);
		m_FailReplayAlpha = std::min(1.0f, m_FailReplayAlpha + (float)RealDt * 8.0f);
	}
	else
	{
		m_FailReplayHoldEnd -= (float)RealDt;
		if(m_FailReplayHoldEnd <= 0.0f)
		{
			m_FailReplayAlpha = std::max(0.0f, m_FailReplayAlpha - (float)RealDt * 5.0f);
			if(m_FailReplayAlpha <= 0.01f)
			{
				m_FailReplayPlaying = false;
				return;
			}
		}
	}

	// Find exact bracketing recorded frames by real wall-clock capture time
	int IdxA = 0;
	const int LastIdx = (int)m_vReplayClip.size() - 1;
	while(IdxA < LastIdx - 1 && m_vReplayClip[IdxA + 1].m_CaptureTimeSec <= m_FailReplayTimeSec)
		IdxA++;
	const int IdxB = std::min(IdxA + 1, LastIdx);
	const double SegDur = m_vReplayClip[IdxB].m_CaptureTimeSec - m_vReplayClip[IdxA].m_CaptureTimeSec;
	const float Frac = (SegDur > 1e-6)
		? (float)std::clamp((m_FailReplayTimeSec - m_vReplayClip[IdxA].m_CaptureTimeSec) / SegDur, 0.0, 1.0)
		: 0.0f;
	m_FailReplayCursor = (float)IdxA + Frac;
	const float Progress = (float)std::clamp((m_FailReplayTimeSec - StartTime) / TotalDur, 0.0, 1.0);

	const SReplayFrame &FrameA = m_vReplayClip[IdxA];
	const SReplayFrame &FrameB = m_vReplayClip[IdxB];
	const vec2 FocusPos = (distance(FrameA.m_FocusPos, FrameB.m_FocusPos) > 360.0f)
		? FrameB.m_FocusPos
		: mix(FrameA.m_FocusPos, FrameB.m_FocusPos, Frac);

	const CUIRect Outer = GetPipUiRect(HudLayout::MODULE_FAIL_REPLAY);
	const float Rounding = 10.0f;
	const bool AtImpact = (m_ReplayTriggerFrameIdx >= 0 && IdxA >= m_ReplayTriggerFrameIdx - 2);
	const ColorRGBA Accent = AtImpact ? ColorRGBA(1.0f, 0.34f, 0.42f, 1.0f) : ColorRGBA(0.95f, 0.56f, 0.24f, 1.0f);

	RenderMiniWorldViewport(Outer, FocusPos, 0.78f, false, Rounding, [&](const CScreenRect &) {
		// 1. Subtle recorded movement trail for the local player up to current replay cursor
		if(IdxA >= 1)
		{
			const int TrailStart = std::max(0, IdxA - 55);
			Graphics()->TextureClear();
			Graphics()->BlendAdditive();
			Graphics()->QuadsBegin();
			for(int k = TrailStart + 1; k <= IdxA; ++k)
			{
				const vec2 P0 = m_vReplayClip[k - 1].m_FocusPos;
				const vec2 P1 = m_vReplayClip[k].m_FocusPos;
				if(distance(P0, P1) > 180.0f)
					continue;
				const float T = (float)(k - TrailStart) / (float)std::max(1, IdxA - TrailStart);
				ColorRGBA Col = (k >= m_ReplayTriggerFrameIdx - 4)
					? ColorRGBA(1.0f, 0.38f, 0.42f, T * 0.70f)
					: ColorRGBA(0.32f, 0.88f, 1.0f, T * 0.58f);
				Graphics()->SetColor(Col);
				DrawReplaySegment(Graphics(), P0, P1, 1.5f + T * 2.2f);
			}
			Graphics()->QuadsEnd();
			Graphics()->BlendNormal();
		}

		// 2. Recorded lasers & projectiles
		for(const auto &Proj : FrameA.m_vProjs)
		{
			if(Proj.m_IsLaser)
			{
				Graphics()->TextureClear();
				Graphics()->BlendAdditive();
				Graphics()->QuadsBegin();
				Graphics()->SetColor(0.30f, 0.72f, 1.0f, 0.45f);
				DrawReplaySegment(Graphics(), Proj.m_Pos, Proj.m_To, 4.5f);
				Graphics()->SetColor(0.85f, 0.96f, 1.0f, 0.92f);
				DrawReplaySegment(Graphics(), Proj.m_Pos, Proj.m_To, 1.8f);
				Graphics()->QuadsEnd();
				Graphics()->BlendNormal();
			}
			else
			{
				if(!m_GlowTex.IsValid())
					InitFxTextures();
				if(m_GlowTex.IsValid())
				{
					const ColorRGBA PCol = (Proj.m_Type == WEAPON_GRENADE)
						? ColorRGBA(1.0f, 0.52f, 0.22f, 0.92f)
						: ColorRGBA(0.95f, 0.88f, 0.45f, 0.88f);
					const float R = (Proj.m_Type == WEAPON_GRENADE) ? 14.0f : 9.0f;
					Graphics()->TextureSet(m_GlowTex);
					Graphics()->BlendAdditive();
					Graphics()->QuadsBegin();
					Graphics()->SetColor(PCol);
					IGraphics::CQuadItem Q(Proj.m_Pos.x - R, Proj.m_Pos.y - R, R * 2.0f, R * 2.0f);
					Graphics()->QuadsDrawTL(&Q, 1);
					Graphics()->QuadsEnd();
					Graphics()->BlendNormal();
				}
			}
		}

		// 3. Recorded hooks (using real DDNet hook chain & head sprites!)
		const IGraphics::CTextureHandle ChainTex = GameClient()->m_GameSkin.m_SpriteHookChain;
		const IGraphics::CTextureHandle HeadTex = GameClient()->m_GameSkin.m_SpriteHookHead;

		auto FindTeeInFrame = [](const SReplayFrame &F, int ClientId) -> const SReplayTee * {
			for(const auto &T : F.m_vTees)
				if(T.m_ClientId == ClientId)
					return &T;
			return nullptr;
		};

		for(const auto &TeeA : FrameA.m_vTees)
		{
			if(TeeA.m_HookState <= 0)
				continue;
			const SReplayTee *pTeeB = FindTeeInFrame(FrameB, TeeA.m_ClientId);
			vec2 Pos = TeeA.m_Pos;
			vec2 HookPos = TeeA.m_HookPos;
			if(pTeeB && distance(TeeA.m_Pos, pTeeB->m_Pos) < 220.0f)
			{
				Pos = mix(TeeA.m_Pos, pTeeB->m_Pos, Frac);
				if(pTeeB->m_HookState > 0 && distance(TeeA.m_HookPos, pTeeB->m_HookPos) < 260.0f)
					HookPos = mix(TeeA.m_HookPos, pTeeB->m_HookPos, Frac);
			}

			const vec2 Diff = HookPos - Pos;
			const float Len = length(Diff);
			if(Len < 6.0f || Len > 600.0f)
				continue;
			const float Angle = std::atan2(Diff.y, Diff.x);

			if(ChainTex.IsValid() && HeadTex.IsValid())
			{
				const float Step = 20.0f;
				Graphics()->TextureSet(ChainTex);
				Graphics()->BlendNormal();
				Graphics()->QuadsBegin();
				Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.94f);
				Graphics()->QuadsSetRotation(Angle);
				for(float d = Step; d < Len - 12.0f; d += Step)
				{
					const vec2 Pt = Pos + Diff * (d / Len);
					IGraphics::CQuadItem Link(Pt.x, Pt.y, 24.0f, 12.0f);
					Graphics()->QuadsDraw(&Link, 1);
				}
				Graphics()->QuadsEnd();

				Graphics()->TextureSet(HeadTex);
				Graphics()->QuadsBegin();
				Graphics()->SetColor(1.0f, 1.0f, 1.0f, 0.98f);
				Graphics()->QuadsSetRotation(Angle);
				IGraphics::CQuadItem Head(HookPos.x, HookPos.y, 24.0f, 16.0f);
				Graphics()->QuadsDraw(&Head, 1);
				Graphics()->QuadsEnd();
				Graphics()->QuadsSetRotation(0.0f);
			}
		}

		// 4. Recorded Tees (real skins + frozen ninja skin!)
		for(const auto &TeeA : FrameA.m_vTees)
		{
			if(TeeA.m_ClientId < 0 || TeeA.m_ClientId >= MAX_CLIENTS)
				continue;

			const SReplayTee *pTeeB = FindTeeInFrame(FrameB, TeeA.m_ClientId);
			vec2 Pos = TeeA.m_Pos;
			vec2 Vel = TeeA.m_Vel;
			vec2 AimDir = TeeA.m_AimDir;
			if(pTeeB && distance(TeeA.m_Pos, pTeeB->m_Pos) < 220.0f)
			{
				Pos = mix(TeeA.m_Pos, pTeeB->m_Pos, Frac);
				Vel = mix(TeeA.m_Vel, pTeeB->m_Vel, Frac);
				vec2 BlendedAim = mix(TeeA.m_AimDir, pTeeB->m_AimDir, Frac);
				if(length(BlendedAim) > 0.001f)
					AimDir = normalize(BlendedAim);
			}

			CTeeRenderInfo TeeInfo = GameClient()->m_aClients[TeeA.m_ClientId].m_RenderInfo;
			TeeInfo.m_Size = 64.0f;
			TeeInfo.m_TeeRenderFlags = 0;
			if(TeeA.m_Frozen)
			{
				TeeInfo.m_TeeRenderFlags |= TEE_EFFECT_FROZEN | TEE_NO_WEAPON;
				if(g_Config.m_ClShowNinja && GameClient()->m_Players.NinjaTeeRenderInfo())
				{
					TeeInfo.m_aSixup[g_Config.m_ClDummy].Reset();
					TeeInfo.ApplySkin(GameClient()->m_Players.NinjaTeeRenderInfo()->TeeRenderInfo());
					TeeInfo.m_CustomColoredSkin = false;
					TeeInfo.m_ColorBody = ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f);
					TeeInfo.m_ColorFeet = ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f);
				}
			}

			CAnimState AnimState;
			AnimState.Set(&g_pData->m_aAnimations[ANIM_BASE], 0.0f);
			if(TeeA.m_Grounded)
			{
				if(std::abs(Vel.x) > 0.4f)
					AnimState.Add(&g_pData->m_aAnimations[ANIM_WALK], std::fmod(m_FailReplayCursor * 0.06f, 1.0f), 1.0f);
				else
					AnimState.Add(&g_pData->m_aAnimations[ANIM_IDLE], std::fmod(m_FailReplayCursor * 0.02f, 1.0f), 1.0f);
			}
			else
			{
				AnimState.Add(&g_pData->m_aAnimations[ANIM_INAIR], 0.0f, 1.0f);
			}

			RenderTools()->RenderTee(&AnimState, &TeeInfo, TeeA.m_Emote, AimDir, Pos, 1.0f);

			// Impact pulse ring on the local Tee when hitting freeze!
			if(TeeA.m_IsLocal && AtImpact && m_RingTex.IsValid())
			{
				const float ImpactT = std::clamp((m_FailReplayCursor - (float)(m_ReplayTriggerFrameIdx - 2)) / 14.0f, 0.0f, 1.0f);
				const float R = 26.0f + ImpactT * 42.0f;
				Graphics()->TextureSet(m_RingTex);
				Graphics()->BlendAdditive();
				Graphics()->QuadsBegin();
				Graphics()->SetColor(1.0f, 0.32f, 0.38f, (1.0f - ImpactT * 0.7f) * 0.85f);
				IGraphics::CQuadItem Q(Pos.x - R, Pos.y - R, R * 2.0f, R * 2.0f);
				Graphics()->QuadsDrawTL(&Q, 1);
				Graphics()->QuadsEnd();
				Graphics()->BlendNormal();
			}
		}
	});

	const float EffAlpha = m_FailReplayAlpha * HudLayout::AlphaFactor(HudLayout::MODULE_FAIL_REPLAY);

	// Sleek bottom timeline scrub bar tucked cleanly inside the rounded PiP
	CUIRect Timeline = {Outer.x + 10.0f, Outer.y + Outer.h - 8.0f, std::max(10.0f, Outer.w - 20.0f), 3.0f};
	Timeline.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.52f * EffAlpha), IGraphics::CORNER_ALL, 1.5f);

	CUIRect Fill = Timeline;
	Fill.w = std::max(2.0f, Timeline.w * Progress);
	Fill.Draw(ColorRGBA(Accent.r, Accent.g, Accent.b, 0.92f * EffAlpha), IGraphics::CORNER_ALL, 1.5f);

	if(m_ReplayTriggerFrameIdx > 0 && LastIdx > 0)
	{
		const float MarkFrac = (float)std::clamp((m_vReplayClip[m_ReplayTriggerFrameIdx].m_CaptureTimeSec - StartTime) / TotalDur, 0.0, 1.0);
		CUIRect Mark = {Timeline.x + Timeline.w * MarkFrac - 1.0f, Timeline.y - 1.5f, 2.0f, Timeline.h + 3.0f};
		Mark.Draw(ColorRGBA(1.0f, 0.25f, 0.30f, 0.95f * EffAlpha), IGraphics::CORNER_ALL, 1.0f);
	}

	DrawPipSubjectLabel(Outer, "Fail Replay", EffAlpha, AtImpact);
}
