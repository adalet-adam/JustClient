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
#include <game/client/components/bestclient/inputs.h>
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

void CJustClient::TriggerInstantUnfreezeFx(vec2 Pos, int Tick)
{
	if(!g_Config.m_JcShockwaveFx)
		return;
	if(Tick == m_LastInstantUnfreezeTick)
		return;
	m_LastInstantUnfreezeTick = Tick;
	SpawnShockwave(Pos, 10.0f, 56.0f, 0.34f, ColorRGBA(0.45f, 0.88f, 1.0f, 0.78f));
	SpawnSparks(Pos, 10, 70.0f, 220.0f, 7.0f, 0.42f, ColorRGBA(0.60f, 0.94f, 1.0f, 0.90f), 320.0f, true);
}

void CJustClient::UpdateLagMetrics()
{
	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	const int64_t Now = time_get();
	const int64_t Freq = time_freq();
	const int GameTick = Client()->GameTick(g_Config.m_ClDummy);

	float CurrentPing = 0.0f;
	const auto &Snap = GameClient()->m_Snap;
	if(Snap.m_LocalClientId >= 0 && Snap.m_apPlayerInfos[Snap.m_LocalClientId])
		CurrentPing = (float)Snap.m_apPlayerInfos[Snap.m_LocalClientId]->m_Latency;

	if(CurrentPing > 0.0f)
	{
		if(m_AvgPing <= 0.1f)
			m_AvgPing = CurrentPing;
		const float Diff = std::abs(CurrentPing - m_AvgPing);
		m_PingJitter = m_PingJitter * 0.85f + Diff * 0.15f;
		m_AvgPing = m_AvgPing * 0.92f + CurrentPing * 0.08f;

		if(m_Session.m_AvgPingMs <= 0.1f)
			m_Session.m_AvgPingMs = CurrentPing;
		else
			m_Session.m_AvgPingMs = m_Session.m_AvgPingMs * 0.98f + CurrentPing * 0.02f;
	}

	float SnapDtSec = 0.02f;
	if(m_LastSnapTime > 0 && GameTick > m_LastSnapGameTick)
	{
		const float SnapGapMs = (Now - m_LastSnapTime) * 1000.0f / (float)Freq;
		const int TickStep = GameTick - m_LastSnapGameTick;
		SnapDtSec = std::clamp(SnapGapMs / 1000.0f, 0.005f, 0.25f);

		const float ExpectedMs = TickStep * (1000.0f / (float)std::max(Client()->GameTickSpeed(), 1));
		const float IntervalJitter = std::clamp(std::abs(SnapGapMs - ExpectedMs), 0.0f, 120.0f);
		m_SnapJitterMs = m_SnapJitterMs * 0.88f + IntervalJitter * 0.12f;

		if(g_Config.m_JcLagDetector)
		{
			if(TickStep >= 4 || SnapGapMs > 110.0f)
			{
				char aBuf[64];
				if(m_PingJitter < 15.0f && SnapGapMs > 90.0f && TickStep <= 2)
				{
					str_format(aBuf, sizeof(aBuf), "SERVER LAG  %.0fms", SnapGapMs);
					m_LagBadgeColor = ColorRGBA(0.95f, 0.45f, 0.18f, 0.92f);
				}
				else
				{
					str_format(aBuf, sizeof(aBuf), "PACKET LOSS  %.0fms", SnapGapMs);
					m_LagBadgeColor = ColorRGBA(0.92f, 0.22f, 0.26f, 0.92f);
				}
				m_LagBadgeText = aBuf;
				m_LagBadgeExpire = Now + Freq * 2;
			}
			else if(m_PingJitter >= 18.0f)
			{
				char aBuf[64];
				str_format(aBuf, sizeof(aBuf), "PING JITTER  +%.0fms", m_PingJitter);
				m_LagBadgeColor = ColorRGBA(0.95f, 0.72f, 0.18f, 0.92f);
				m_LagBadgeText = aBuf;
				m_LagBadgeExpire = Now + Freq * 2;
			}
		}
	}

	const float CombinedJitter = std::max(m_PingJitter, m_SnapJitterMs * 0.7f);
	BcInputs::UpdateJustAdaptive(m_AvgPing, CombinedJitter, SnapDtSec);

	m_LastSnapTime = Now;
	m_LastSnapGameTick = GameTick;
}

void CJustClient::UpdateFreezeAndSession()
{
	const int64_t Now = time_get();
	const double Dt = (m_LastSessionUpdate > 0) ? std::clamp((Now - m_LastSessionUpdate) / (double)time_freq(), 0.0, 0.25) : 0.0;
	m_LastSessionUpdate = Now;

	if(Client()->State() != IClient::STATE_ONLINE)
		return;

	m_Session.m_PlayTimeSec += Dt;

	// Frame spike check for lag detector
	if(g_Config.m_JcLagDetector && Client()->RenderFrameTime() > 0.045f && Now > m_LagBadgeExpire)
	{
		char aBuf[64];
		str_format(aBuf, sizeof(aBuf), "FRAME SPIKE  %.0fms", Client()->RenderFrameTime() * 1000.0f);
		m_LagBadgeText = aBuf;
		m_LagBadgeColor = ColorRGBA(0.68f, 0.36f, 0.95f, 0.92f);
		m_LagBadgeExpire = Now + time_freq() * 2;
	}

	// Track freezes in BestClient Fast Practice mode
	const bool PracticeActive = GameClient()->m_FastPractice.Active();
	if(PracticeActive)
	{
		const int PracticeId = GameClient()->m_FastPractice.ControlledPracticeId();
		if(PracticeId >= 0)
		{
			const bool IsFrozen = GameClient()->m_FastPractice.ShouldShowPracticeFrozenSkin(PracticeId);
			if(IsFrozen && !m_WasFrozenPractice)
			{
				m_Session.m_Freezes++;
				NotifyFailReplayFreeze();
				if(g_Config.m_JcFreezeTrajectory && m_vTrajRing.size() >= 2)
				{
					m_vFrozenTraj = m_vTrajRing;
					m_FrozenTrajTimer = 3.2f;
				}
				if(const CCharacter *pChar = GameClient()->m_FastPractice.PracticeWorld().GetCharacterById(PracticeId))
				{
					const vec2 Pos = pChar->Core()->m_Pos;
					bool Merged = false;
					for(auto &Pt : m_vHeatPoints)
					{
						if(distance(Pt.m_Pos, Pos) < 42.0f)
						{
							Pt.m_Pos = mix(Pt.m_Pos, Pos, 1.0f / (Pt.m_Count + 1));
							Pt.m_Count++;
							Merged = true;
							break;
						}
					}
					if(!Merged && m_vHeatPoints.size() < 512)
						m_vHeatPoints.push_back({Pos, 1});
				}
			}
			else if(!IsFrozen && m_WasFrozenPractice)
			{
				m_Session.m_Unfreezes++;
				if(g_Config.m_JcShockwaveFx)
				{
					if(const CCharacter *pChar = GameClient()->m_FastPractice.PracticeWorld().GetCharacterById(PracticeId))
					{
						const vec2 Pos = pChar->Core()->m_Pos;
						SpawnShockwave(Pos, 10.0f, 56.0f, 0.34f, ColorRGBA(0.45f, 0.88f, 1.0f, 0.78f));
						SpawnSparks(Pos, 10, 70.0f, 220.0f, 7.0f, 0.42f, ColorRGBA(0.60f, 0.94f, 1.0f, 0.90f), 320.0f, true);
					}
				}
			}
			m_WasFrozenPractice = IsFrozen;
		}
		m_WasFrozenNormal = false;
		return;
	}

	m_WasFrozenPractice = false;
	const auto &Snap = GameClient()->m_Snap;
	if(Snap.m_LocalClientId >= 0 && !Snap.m_SpecInfo.m_Active)
	{
		const auto &ClientData = GameClient()->m_aClients[Snap.m_LocalClientId];
		const bool IsFrozen = ClientData.m_Predicted.m_FreezeEnd > 0 || ClientData.m_Predicted.m_LiveFrozen;
		if(IsFrozen && !m_WasFrozenNormal)
		{
			m_Session.m_Freezes++;
			NotifyFailReplayFreeze();
			if(g_Config.m_JcFreezeTrajectory && m_vTrajRing.size() >= 2)
			{
				m_vFrozenTraj = m_vTrajRing;
				m_FrozenTrajTimer = 3.2f;
			}
			const vec2 Pos = ClientData.m_Predicted.m_Pos;
			bool Merged = false;
			for(auto &Pt : m_vHeatPoints)
			{
				if(distance(Pt.m_Pos, Pos) < 42.0f)
				{
					Pt.m_Pos = mix(Pt.m_Pos, Pos, 1.0f / (Pt.m_Count + 1));
					Pt.m_Count++;
					Merged = true;
					break;
				}
			}
			if(!Merged && m_vHeatPoints.size() < 512)
				m_vHeatPoints.push_back({Pos, 1});
		}
		else if(!IsFrozen && m_WasFrozenNormal)
		{
			m_Session.m_Unfreezes++;
			const int PredTick = Client()->PredGameTick(g_Config.m_ClDummy);
			const bool AlreadyTriggeredInstant = m_LastInstantUnfreezeTick >= 0 && std::abs(PredTick - m_LastInstantUnfreezeTick) <= 8;
			if(g_Config.m_JcShockwaveFx && !AlreadyTriggeredInstant)
			{
				const vec2 Pos = ClientData.m_Predicted.m_Pos;
				SpawnShockwave(Pos, 10.0f, 56.0f, 0.34f, ColorRGBA(0.45f, 0.88f, 1.0f, 0.78f));
				SpawnSparks(Pos, 10, 70.0f, 220.0f, 7.0f, 0.42f, ColorRGBA(0.60f, 0.94f, 1.0f, 0.90f), 320.0f, true);
			}
		}
		m_WasFrozenNormal = IsFrozen;

		// Max speed tracking (tiles/s: vel is px/tick, 50 ticks/s, 32 px/tile)
		const float SpeedTiles = length(ClientData.m_Predicted.m_Vel) * (50.0f / 32.0f);
		if(SpeedTiles > m_Session.m_MaxSpeedTilesPerSec && SpeedTiles < 250.0f)
			m_Session.m_MaxSpeedTilesPerSec = SpeedTiles;

		// Race finish tracking
		const bool RaceFinished = ClientData.m_FinishTimeSeconds > 0 || ClientData.m_FinishTimeMillis > 0;
		if(RaceFinished && !m_PrevRaceFinished)
		{
			m_Session.m_Finishes++;
			if(g_Config.m_JcPortalVortexFx)
				SpawnPortalVortex(ClientData.m_Predicted.m_Pos, ColorRGBA(0.45f, 1.0f, 0.65f, 0.90f));
		}
		m_PrevRaceFinished = RaceFinished;
	}
}


void CJustClient::ResetSessionStats()
{
	m_Session = SSessionStats{};
	m_vVisitedMaps.clear();
}


void CJustClient::RenderLagDetector()
{
	if(!g_Config.m_JcLagDetector || Client()->State() != IClient::STATE_ONLINE)
		return;

	const int64_t Now = time_get();
	if(Now >= m_LagBadgeExpire || m_LagBadgeText.empty())
		return;

	const float Remaining = (m_LagBadgeExpire - Now) / (float)time_freq();
	const float Alpha = std::clamp(Remaining * 2.5f, 0.0f, 1.0f);

	const CUIRect *pScreen = Ui()->Screen();
	const float FontSize = 10.0f;
	const float TextW = TextRender()->TextWidth(FontSize, m_LagBadgeText.c_str());
	const float BoxW = TextW + 16.0f;
	const float BoxH = 20.0f;
	CUIRect Box = {pScreen->w - BoxW - 10.0f, 48.0f, BoxW, BoxH};

	Box.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f * Alpha), IGraphics::CORNER_ALL, 5.0f);
	ColorRGBA TextCol = m_LagBadgeColor;
	TextCol.a = Alpha;
	TextRender()->TextColor(TextCol);
	Ui()->DoLabel(&Box, m_LagBadgeText.c_str(), FontSize, TEXTALIGN_MC);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
}


void CJustClient::RenderSessionHud()
{
	if(!g_Config.m_JcSessionHud || Client()->State() != IClient::STATE_ONLINE)
		return;

	const CUIRect *pScreen = Ui()->Screen();
	const int TotalSec = (int)m_Session.m_PlayTimeSec;
	const int Mins = (TotalSec / 60) % 60;
	const int Hours = TotalSec / 3600;

	char aLine[160];
	if(Hours > 0)
		str_format(aLine, sizeof(aLine), "%dh %02dm | Fin %d | Frz %d | Max %.1f t/s | %.0fms", Hours, Mins, m_Session.m_Finishes, m_Session.m_Freezes, m_Session.m_MaxSpeedTilesPerSec, m_Session.m_AvgPingMs);
	else
		str_format(aLine, sizeof(aLine), "%dm %02ds | Fin %d | Frz %d | Max %.1f t/s | %.0fms", Mins, TotalSec % 60, m_Session.m_Finishes, m_Session.m_Freezes, m_Session.m_MaxSpeedTilesPerSec, m_Session.m_AvgPingMs);

	const float FontSize = 10.0f;
	const float BoxW = TextRender()->TextWidth(FontSize, aLine) + 16.0f;
	const float BoxH = 20.0f;
	const float BottomOffset = (m_AutoJoinActive && !GameClient()->m_Menus.IsActive()) ? 40.0f : 10.0f;
	CUIRect Box = {10.0f, pScreen->h - BoxH - BottomOffset, BoxW, BoxH};
	Box.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.45f), IGraphics::CORNER_ALL, 5.0f);
	Ui()->DoLabel(&Box, aLine, FontSize, TEXTALIGN_MC);
}

