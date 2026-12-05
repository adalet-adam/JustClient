/* Copyright © 2026 BestProject Team */
#include "info_randomizer.h"

#include <base/color.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/shared/config.h>
#include <engine/shared/hidden_settings.h>

#include <game/client/components/countryflags.h>
#include <game/client/components/skins.h>
#include <game/client/components/skins7.h>
#include <game/client/gameclient.h>

#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
constexpr const char *s_apNamePrefixes[] = {
	"Neo", "Vex", "Koi", "Zed", "Lux", "Nyx", "Ace", "Kip",
	"Sol", "Ryn", "Hex", "Pax", "Taz", "Dex", "Orb", "Jyn",
	"Mox", "Vyn", "Kai", "Zyn", "Ash", "Fox", "Sky", "Bit",
	"Ice", "Arc", "Ion", "Fae", "Onyx", "Nova", "Echo", "Rune"};

constexpr const char *s_apNameSuffixes[] = {
	"Tee", "Hook", "Dash", "Flip", "Spin", "Wave", "Flux", "Core",
	"Byte", "Edge", "Glow", "Drift", "Spark", "Pulse", "Shift", "Zoom",
	"Star", "Mist", "Peak", "Bolt", "Wind", "Loop", "Vibe", "Drop"};

constexpr const char *s_apClanTags[] = {
	"Gores", "DDNet", "Hook", "Flux", "Nova", "Apex", "Zero", "Echo",
	"Pulse", "Void", "Drift", "Vibe", "Orbit", "Prism", "Wave", "Sync",
	"Spark", "Core", "Byte", "Frost", "Flash", "Cloud", "Shift", "Peak",
	"[BC]", "<3", "^^", "o_O", "xD", "UwU", "GG", "EZ"};

const char *CooldownSourceName(int Source)
{
	switch(Source)
	{
	case 1: return "server_packet";
	case 2: return "learned_snapshot";
	case 3: return "no_cooldown";
	default: return "detecting";
	}
}
} // namespace

uint32_t CInfoRandomizer::NextRand()
{
	if(m_RngState == 0)
		m_RngState = static_cast<uint64_t>(time_get()) ^ 0x9E3779B97F4A7C15ULL;
	uint64_t x = m_RngState;
	x ^= x >> 12;
	x ^= x << 25;
	x ^= x >> 27;
	m_RngState = x;
	return static_cast<uint32_t>((x * 2685821657736338717ULL) >> 32);
}

void CInfoRandomizer::FormatStatus(char *pBuf, size_t BufSize) const
{
	const int Conn = (g_Config.m_ClDummy && g_HiddenSettings.m_RandomInfoDummy) ? 1 : 0;
	const CConnState &State = m_aStates[Conn];
	const int CurTick = Client()->GameTick(Conn);
	const int TickSpeed = std::max(1, Client()->GameTickSpeed());
	const int ServerNextTick = GameClient()->m_aNextChangeInfo[Conn];

	int RemainingMs = 0;
	const int64_t Now = time_get();
	const int64_t Freq = time_freq();
	if(g_HiddenSettings.m_RandomInfoAutoCooldown)
	{
		if(ServerNextTick > CurTick)
			RemainingMs = (ServerNextTick - CurTick) * 1000 / TickSpeed;
		else if(State.m_NextProbeTime > Now)
			RemainingMs = static_cast<int>((State.m_NextProbeTime - Now) * 1000 / Freq);
	}
	else if(State.m_LastSendTime > 0)
	{
		const int64_t Target = State.m_LastSendTime + static_cast<int64_t>(g_HiddenSettings.m_RandomInfoIntervalMs) * Freq / 1000;
		if(Target > Now)
			RemainingMs = static_cast<int>((Target - Now) * 1000 / Freq);
	}

	str_format(
		pBuf,
		BufSize,
		"Mode: %s | Cooldown: %s (%dms) | Next: %dms",
		g_HiddenSettings.m_RandomInfoAutoCooldown ? "Auto" : "Manual",
		CooldownSourceName(static_cast<int>(State.m_Source)),
		State.m_DetectedCooldownMs,
		RemainingMs);
}

void CInfoRandomizer::TriggerNow()
{
	if(Client()->State() != IClient::STATE_ONLINE)
		return;
	const int Conn = g_Config.m_ClDummy ? 1 : 0;
	if(Conn == 1 && !Client()->DummyConnected())
		return;
	if(GameClient()->m_aLocalIds[Conn] < 0)
		return;

	CConnState &State = m_aStates[Conn];
	if(!State.m_HasBackup)
	{
		BackupProfile(Conn, State.m_Backup);
		State.m_HasBackup = true;
	}
	RandomizeAndSend(Conn);
}

void CInfoRandomizer::BackupProfile(int Conn, CProfileBackup &OutBackup) const
{
	if(Conn == 0)
	{
		str_copy(OutBackup.m_aName, g_Config.m_PlayerName);
		str_copy(OutBackup.m_aClan, g_Config.m_PlayerClan);
		OutBackup.m_Country = g_Config.m_PlayerCountry;
		str_copy(OutBackup.m_aSkin, g_Config.m_ClPlayerSkin);
		OutBackup.m_UseCustomColor = g_Config.m_ClPlayerUseCustomColor;
		OutBackup.m_ColorBody = g_Config.m_ClPlayerColorBody;
		OutBackup.m_ColorFeet = g_Config.m_ClPlayerColorFeet;
	}
	else
	{
		str_copy(OutBackup.m_aName, g_Config.m_ClDummyName);
		str_copy(OutBackup.m_aClan, g_Config.m_ClDummyClan);
		OutBackup.m_Country = g_Config.m_ClDummyCountry;
		str_copy(OutBackup.m_aSkin, g_Config.m_ClDummySkin);
		OutBackup.m_UseCustomColor = g_Config.m_ClDummyUseCustomColor;
		OutBackup.m_ColorBody = g_Config.m_ClDummyColorBody;
		OutBackup.m_ColorFeet = g_Config.m_ClDummyColorFeet;
	}

	for(int p = 0; p < protocol7::NUM_SKINPARTS; p++)
	{
		if(CSkins7::ms_apSkinVariables[Conn][p])
			str_copy(OutBackup.m_aaSkin7Parts[p], CSkins7::ms_apSkinVariables[Conn][p]);
		if(CSkins7::ms_apUCCVariables[Conn][p])
			OutBackup.m_aSkin7Ucc[p] = *CSkins7::ms_apUCCVariables[Conn][p];
		if(CSkins7::ms_apColorVariables[Conn][p])
			OutBackup.m_aSkin7Colors[p] = *CSkins7::ms_apColorVariables[Conn][p];
	}
}

void CInfoRandomizer::RestoreProfile(int Conn, const CProfileBackup &Backup) const
{
	if(Conn == 0)
	{
		str_copy(g_Config.m_PlayerName, Backup.m_aName);
		str_copy(g_Config.m_PlayerClan, Backup.m_aClan);
		g_Config.m_PlayerCountry = Backup.m_Country;
		str_copy(g_Config.m_ClPlayerSkin, Backup.m_aSkin);
		g_Config.m_ClPlayerUseCustomColor = Backup.m_UseCustomColor;
		g_Config.m_ClPlayerColorBody = Backup.m_ColorBody;
		g_Config.m_ClPlayerColorFeet = Backup.m_ColorFeet;
	}
	else
	{
		str_copy(g_Config.m_ClDummyName, Backup.m_aName);
		str_copy(g_Config.m_ClDummyClan, Backup.m_aClan);
		g_Config.m_ClDummyCountry = Backup.m_Country;
		str_copy(g_Config.m_ClDummySkin, Backup.m_aSkin);
		g_Config.m_ClDummyUseCustomColor = Backup.m_UseCustomColor;
		g_Config.m_ClDummyColorBody = Backup.m_ColorBody;
		g_Config.m_ClDummyColorFeet = Backup.m_ColorFeet;
	}

	for(int p = 0; p < protocol7::NUM_SKINPARTS; p++)
	{
		if(CSkins7::ms_apSkinVariables[Conn][p])
			str_copy(CSkins7::ms_apSkinVariables[Conn][p], Backup.m_aaSkin7Parts[p], protocol7::MAX_SKIN_ARRAY_SIZE);
		if(CSkins7::ms_apUCCVariables[Conn][p])
			*CSkins7::ms_apUCCVariables[Conn][p] = Backup.m_aSkin7Ucc[p];
		if(CSkins7::ms_apColorVariables[Conn][p])
			*CSkins7::ms_apColorVariables[Conn][p] = Backup.m_aSkin7Colors[p];
	}
}

void CInfoRandomizer::ResetConnectionState(int Conn, bool RestoreFirst, bool SendToServer)
{
	CConnState &State = m_aStates[Conn];
	if(RestoreFirst && State.m_HasBackup && g_HiddenSettings.m_RandomInfoRestore)
	{
		RestoreProfile(Conn, State.m_Backup);
		if(SendToServer && Client()->State() == IClient::STATE_ONLINE && GameClient()->m_aLocalIds[Conn] >= 0)
		{
			if(Conn == 0)
				GameClient()->SendInfo(false);
			else if(Client()->DummyConnected())
				GameClient()->SendDummyInfo(false);
		}
	}
	State = CConnState{};
}

void CInfoRandomizer::RestoreAllIfNeeded(bool SendToServer)
{
	for(int Conn = 0; Conn < NUM_DUMMIES; Conn++)
		ResetConnectionState(Conn, true, SendToServer);
}

void CInfoRandomizer::OnReset()
{
	RestoreAllIfNeeded(false);
}

void CInfoRandomizer::OnStateChange(int NewState, int OldState)
{
	if(NewState != IClient::STATE_ONLINE)
		RestoreAllIfNeeded(false);
}

bool CInfoRandomizer::HasAnyFieldEnabled(bool Sixup) const
{
	if(Sixup)
		return g_HiddenSettings.m_RandomInfoSkin || g_HiddenSettings.m_RandomInfoColor;
	return g_HiddenSettings.m_RandomInfoSkin ||
	       g_HiddenSettings.m_RandomInfoColor ||
	       g_HiddenSettings.m_RandomInfoClan ||
	       g_HiddenSettings.m_RandomInfoName ||
	       g_HiddenSettings.m_RandomInfoFlag;
}

bool CInfoRandomizer::DoesSnapshotMatchExpected(int Conn, int LocalId, const CExpectedInfo &Expected) const
{
	if(LocalId < 0 || LocalId >= MAX_CLIENTS)
		return false;

	if(Client()->IsSixup())
		return GameClient()->GotWantedSkin7(Conn != 0);

	const CGameClient::CClientData &ClientData = GameClient()->m_aClients[LocalId];
	const bool HasNonNameField = Expected.m_CheckSkin || Expected.m_CheckColor || Expected.m_CheckClan || Expected.m_CheckFlag;

	if(Expected.m_CheckSkin && str_comp(ClientData.m_aSkinName, Expected.m_aSkin) != 0)
		return false;
	if(Expected.m_CheckColor)
	{
		if(ClientData.m_UseCustomColor != Expected.m_UseCustomColor ||
			ClientData.m_ColorBody != static_cast<int>(Expected.m_ColorBody) ||
			ClientData.m_ColorFeet != static_cast<int>(Expected.m_ColorFeet))
		{
			return false;
		}
	}
	if(Expected.m_CheckClan && str_comp(ClientData.m_aClan, Expected.m_aClan) != 0)
		return false;
	if(Expected.m_CheckFlag && ClientData.m_Country != Expected.m_Country)
		return false;

	// Name changes are additionally gated by server chat spam protection,
	// so only require name match when no other field was changed.
	if(Expected.m_CheckName && !HasNonNameField)
	{
		if(str_comp(ClientData.m_aName, Expected.m_aName) != 0)
			return false;
	}

	return true;
}

void CInfoRandomizer::RandomizeColors(int Conn)
{
	static constexpr float s_aSchemes[] = {1.0f / 2.0f, 1.0f / 3.0f, -1.0f / 3.0f, 1.0f / 12.0f, -1.0f / 12.0f};
	int *pUseCustomColor = (Conn == 0) ? &g_Config.m_ClPlayerUseCustomColor : &g_Config.m_ClDummyUseCustomColor;
	unsigned *pColorBody = (Conn == 0) ? &g_Config.m_ClPlayerColorBody : &g_Config.m_ClDummyColorBody;
	unsigned *pColorFeet = (Conn == 0) ? &g_Config.m_ClPlayerColorFeet : &g_Config.m_ClDummyColorFeet;

	*pUseCustomColor = 1;
	const unsigned PrevBody = *pColorBody;
	const unsigned PrevFeet = *pColorFeet;

	for(int Attempt = 0; Attempt < 4; Attempt++)
	{
		const float GoalSat = 0.35f + (static_cast<float>(NextRand() & 0xFFFF) / 65535.0f) * 0.65f;
		const float MaxBodyLgt = 1.0f - GoalSat * GoalSat;

		ColorHSLA Body;
		Body.h = static_cast<float>(NextRand() & 0xFFFF) / 65535.0f;
		Body.l = (static_cast<float>(NextRand() & 0xFFFF) / 65535.0f) * MaxBodyLgt;
		Body.s = std::clamp(GoalSat * GoalSat / std::max(0.05f, 1.0f - Body.l), 0.0f, 1.0f);

		ColorHSLA Feet;
		Feet.h = std::fmod(Body.h + s_aSchemes[NextRand() % std::size(s_aSchemes)] + 1.0f, 1.0f);
		Feet.l = static_cast<float>(NextRand() & 0xFFFF) / 65535.0f;
		Feet.s = std::clamp(GoalSat * GoalSat / std::max(0.05f, 1.0f - Feet.l), 0.0f, 1.0f);

		const unsigned NewBody = Body.Pack(false);
		const unsigned NewFeet = Feet.Pack(false);
		*pColorBody = NewBody;
		*pColorFeet = NewFeet;
		if(NewBody != PrevBody || NewFeet != PrevFeet)
			break;
	}
}

void CInfoRandomizer::RandomizeClan(int Conn)
{
	char *pClan = (Conn == 0) ? g_Config.m_PlayerClan : g_Config.m_ClDummyClan;
	const size_t ClanSize = (Conn == 0) ? sizeof(g_Config.m_PlayerClan) : sizeof(g_Config.m_ClDummyClan);

	char aPrev[MAX_CLAN_LENGTH];
	str_copy(aPrev, pClan);

	for(int Attempt = 0; Attempt < 6; Attempt++)
	{
		char aNext[MAX_CLAN_LENGTH];
		if((NextRand() % 4) == 0)
		{
			const char *pBase = s_apClanTags[NextRand() % std::size(s_apClanTags)];
			str_format(aNext, sizeof(aNext), "%s%u", pBase, NextRand() % 100);
		}
		else
		{
			str_copy(aNext, s_apClanTags[NextRand() % std::size(s_apClanTags)]);
		}

		if(str_comp(aNext, aPrev) != 0)
		{
			str_copy(pClan, aNext, ClanSize);
			return;
		}
	}
}

void CInfoRandomizer::RandomizeName(int Conn)
{
	char *pName = (Conn == 0) ? g_Config.m_PlayerName : g_Config.m_ClDummyName;
	const size_t NameSize = (Conn == 0) ? sizeof(g_Config.m_PlayerName) : sizeof(g_Config.m_ClDummyName);

	char aPrev[MAX_NAME_LENGTH];
	str_copy(aPrev, pName);

	for(int Attempt = 0; Attempt < 6; Attempt++)
	{
		const char *pPrefix = s_apNamePrefixes[NextRand() % std::size(s_apNamePrefixes)];
		const char *pSuffix = s_apNameSuffixes[NextRand() % std::size(s_apNameSuffixes)];
		char aNext[MAX_NAME_LENGTH];
		if((NextRand() % 3) == 0)
			str_format(aNext, sizeof(aNext), "%s%s%02u", pPrefix, pSuffix, NextRand() % 100);
		else
			str_format(aNext, sizeof(aNext), "%s%s", pPrefix, pSuffix);

		if(aNext[0] != '\0' && str_comp(aNext, aPrev) != 0)
		{
			str_copy(pName, aNext, NameSize);
			return;
		}
	}
}

void CInfoRandomizer::RandomizeFlag(int Conn)
{
	const size_t NumFlags = GameClient()->m_CountryFlags.Num();
	if(NumFlags == 0)
		return;

	int *pCountry = (Conn == 0) ? &g_Config.m_PlayerCountry : &g_Config.m_ClDummyCountry;
	const int PrevCountry = *pCountry;

	for(int Attempt = 0; Attempt < 8; Attempt++)
	{
		const size_t Idx = NextRand() % NumFlags;
		const int Code = GameClient()->m_CountryFlags.GetByIndex(Idx).m_CountryCode;
		if(NumFlags > 1 && Code == CountryCode::DEFAULT && Attempt < 4)
			continue;
		if(Code != PrevCountry || NumFlags == 1)
		{
			*pCountry = Code;
			return;
		}
	}
}

void CInfoRandomizer::RandomizeAndSend(int Conn)
{
	CConnState &State = m_aStates[Conn];
	const bool Sixup = Client()->IsSixup();

	if(Sixup)
	{
		if(g_HiddenSettings.m_RandomInfoSkin && g_HiddenSettings.m_RandomInfoColor)
		{
			GameClient()->m_Skins7.RandomizeSkin(Conn);
		}
		else if(g_HiddenSettings.m_RandomInfoSkin)
		{
			int aSavedUcc[protocol7::NUM_SKINPARTS];
			unsigned aSavedColors[protocol7::NUM_SKINPARTS];
			for(int p = 0; p < protocol7::NUM_SKINPARTS; p++)
			{
				aSavedUcc[p] = *CSkins7::ms_apUCCVariables[Conn][p];
				aSavedColors[p] = *CSkins7::ms_apColorVariables[Conn][p];
			}
			GameClient()->m_Skins7.RandomizeSkin(Conn);
			for(int p = 0; p < protocol7::NUM_SKINPARTS; p++)
			{
				*CSkins7::ms_apUCCVariables[Conn][p] = aSavedUcc[p];
				*CSkins7::ms_apColorVariables[Conn][p] = aSavedColors[p];
			}
		}
		else if(g_HiddenSettings.m_RandomInfoColor)
		{
			for(int p = 0; p < protocol7::NUM_SKINPARTS; p++)
			{
				const int Hue = static_cast<int>(NextRand() % 256);
				const int Sat = 100 + static_cast<int>(NextRand() % 156);
				const int Lgt = 64 + static_cast<int>(NextRand() % 192);
				const int Alp = (p == protocol7::SKINPART_MARKING) ? static_cast<int>(NextRand() % 256) : 0;
				*CSkins7::ms_apUCCVariables[Conn][p] = 1;
				*CSkins7::ms_apColorVariables[Conn][p] = static_cast<unsigned>((Alp << 24) | (Hue << 16) | (Sat << 8) | Lgt);
			}
		}
	}
	else
	{
		if(g_HiddenSettings.m_RandomInfoSkin)
		{
			const int SavedUcc = (Conn == 0) ? g_Config.m_ClPlayerUseCustomColor : g_Config.m_ClDummyUseCustomColor;
			const unsigned SavedBody = (Conn == 0) ? g_Config.m_ClPlayerColorBody : g_Config.m_ClDummyColorBody;
			const unsigned SavedFeet = (Conn == 0) ? g_Config.m_ClPlayerColorFeet : g_Config.m_ClDummyColorFeet;
			char aPrevSkin[MAX_SKIN_LENGTH];
			str_copy(aPrevSkin, (Conn == 0) ? g_Config.m_ClPlayerSkin : g_Config.m_ClDummySkin);

			for(int Attempt = 0; Attempt < 4; Attempt++)
			{
				GameClient()->m_Skins.RandomizeSkin(Conn);
				const char *pCurSkin = (Conn == 0) ? g_Config.m_ClPlayerSkin : g_Config.m_ClDummySkin;
				if(str_comp(pCurSkin, aPrevSkin) != 0)
					break;
			}

			if(!g_HiddenSettings.m_RandomInfoColor)
			{
				if(Conn == 0)
				{
					g_Config.m_ClPlayerUseCustomColor = SavedUcc;
					g_Config.m_ClPlayerColorBody = SavedBody;
					g_Config.m_ClPlayerColorFeet = SavedFeet;
				}
				else
				{
					g_Config.m_ClDummyUseCustomColor = SavedUcc;
					g_Config.m_ClDummyColorBody = SavedBody;
					g_Config.m_ClDummyColorFeet = SavedFeet;
				}
			}
		}

		if(g_HiddenSettings.m_RandomInfoColor)
			RandomizeColors(Conn);
		if(g_HiddenSettings.m_RandomInfoClan)
			RandomizeClan(Conn);
		if(g_HiddenSettings.m_RandomInfoName)
			RandomizeName(Conn);
		if(g_HiddenSettings.m_RandomInfoFlag)
			RandomizeFlag(Conn);
	}

	CExpectedInfo Expected{};
	Expected.m_CheckSkin = g_HiddenSettings.m_RandomInfoSkin != 0;
	Expected.m_CheckColor = g_HiddenSettings.m_RandomInfoColor != 0;
	Expected.m_CheckClan = !Sixup && g_HiddenSettings.m_RandomInfoClan != 0;
	Expected.m_CheckName = !Sixup && g_HiddenSettings.m_RandomInfoName != 0;
	Expected.m_CheckFlag = !Sixup && g_HiddenSettings.m_RandomInfoFlag != 0;

	if(Conn == 0)
	{
		str_copy(Expected.m_aName, g_Config.m_PlayerName);
		str_copy(Expected.m_aClan, g_Config.m_PlayerClan);
		Expected.m_Country = g_Config.m_PlayerCountry;
		str_copy(Expected.m_aSkin, g_Config.m_ClPlayerSkin);
		Expected.m_UseCustomColor = g_Config.m_ClPlayerUseCustomColor;
		Expected.m_ColorBody = g_Config.m_ClPlayerColorBody;
		Expected.m_ColorFeet = g_Config.m_ClPlayerColorFeet;
	}
	else
	{
		str_copy(Expected.m_aName, g_Config.m_ClDummyName);
		str_copy(Expected.m_aClan, g_Config.m_ClDummyClan);
		Expected.m_Country = g_Config.m_ClDummyCountry;
		str_copy(Expected.m_aSkin, g_Config.m_ClDummySkin);
		Expected.m_UseCustomColor = g_Config.m_ClDummyUseCustomColor;
		Expected.m_ColorBody = g_Config.m_ClDummyColorBody;
		Expected.m_ColorFeet = g_Config.m_ClDummyColorFeet;
	}

	State.m_Expected = Expected;
	State.m_LastSendTime = time_get();
	State.m_LastSendGameTick = Client()->GameTick(Conn);
	State.m_PrevServerCooldownTick = GameClient()->m_aNextChangeInfo[Conn];
	State.m_WaitingAccept = true;

	if(Conn == 0)
		GameClient()->SendInfo(false);
	else
		GameClient()->SendDummyInfo(false);
}

void CInfoRandomizer::UpdateConnection(int Conn)
{
	CConnState &State = m_aStates[Conn];
	const bool Connected = Client()->State() == IClient::STATE_ONLINE &&
			       GameClient()->m_aLocalIds[Conn] >= 0 &&
			       (Conn == 0 || Client()->DummyConnected());

	if(!Connected)
	{
		if(State.m_HasBackup)
			ResetConnectionState(Conn, true, false);
		return;
	}

	const bool Enabled = g_HiddenSettings.m_RandomInfo != 0 && (Conn == 0 || g_HiddenSettings.m_RandomInfoDummy != 0);
	if(!Enabled)
	{
		if(State.m_HasBackup || State.m_WasEnabled)
			ResetConnectionState(Conn, true, true);
		return;
	}

	if(!HasAnyFieldEnabled(Client()->IsSixup()))
		return;

	if(!State.m_WasEnabled)
	{
		if(!State.m_HasBackup)
		{
			BackupProfile(Conn, State.m_Backup);
			State.m_HasBackup = true;
		}
		State.m_WasEnabled = true;
		State.m_PrevServerCooldownTick = GameClient()->m_aNextChangeInfo[Conn];
	}

	const int64_t Now = time_get();
	const int64_t Freq = time_freq();
	const int CurTick = Client()->GameTick(Conn);
	const int TickSpeed = std::max(1, Client()->GameTickSpeed());
	const int ServerNextTick = GameClient()->m_aNextChangeInfo[Conn];
	const int LocalId = GameClient()->m_aLocalIds[Conn];

	const int IntervalMs = std::clamp(g_HiddenSettings.m_RandomInfoIntervalMs, 100, 60000);
	const int MarginMs = std::clamp(g_HiddenSettings.m_RandomInfoAutoMarginMs, 0, 1000);

	// 1. Observe explicit server cooldown packet (SV_CHANGEINFOCOOLDOWN -> m_aNextChangeInfo).
	if(ServerNextTick > 0 && ServerNextTick != State.m_PrevServerCooldownTick)
	{
		State.m_PrevServerCooldownTick = ServerNextTick;
		State.m_ObservedServerCooldownTick = ServerNextTick;
		State.m_Source = ECooldownSource::SERVER_PACKET;
		const int RefTick = (State.m_LastSendGameTick > 0 && ServerNextTick >= State.m_LastSendGameTick) ? State.m_LastSendGameTick : CurTick;
		State.m_DetectedCooldownMs = std::max(0, (ServerNextTick - RefTick) * 1000 / TickSpeed);
		State.m_WaitingAccept = false;
		State.m_SawRejectionThisCycle = false;
		State.m_ProbeBackoffMs = 1000;
		State.m_LastAcceptedTime = Now;
	}

	// 2. Observe snapshot acceptance for servers that do not send SV_CHANGEINFOCOOLDOWN.
	if(State.m_WaitingAccept)
	{
		if(DoesSnapshotMatchExpected(Conn, LocalId, State.m_Expected))
		{
			if(State.m_LastAcceptedTime > 0)
			{
				if(State.m_SawRejectionThisCycle)
				{
					const int ElapsedMs = static_cast<int>((Now - State.m_LastAcceptedTime) * 1000 / Freq);
					State.m_Source = ECooldownSource::LEARNED_SNAPSHOT;
					State.m_DetectedCooldownMs = std::clamp(ElapsedMs, 500, 30000);
				}
				else if(State.m_Source == ECooldownSource::UNKNOWN)
				{
					State.m_Source = ECooldownSource::NONE_DETECTED;
					State.m_DetectedCooldownMs = 0;
				}
			}

			State.m_LastAcceptedTime = Now;
			State.m_WaitingAccept = false;
			State.m_SawRejectionThisCycle = false;
			State.m_ProbeBackoffMs = 1000;

			const int NextWaitMs = (State.m_Source == ECooldownSource::LEARNED_SNAPSHOT) ?
						       std::max(IntervalMs, State.m_DetectedCooldownMs + MarginMs) :
						       IntervalMs;
			State.m_NextProbeTime = Now + static_cast<int64_t>(NextWaitMs) * Freq / 1000;
		}
		else if((Now - State.m_LastSendTime) > (650 * Freq) / 1000)
		{
			// No cooldown packet and snapshot still has old info -> silent server cooldown.
			State.m_WaitingAccept = false;
			State.m_SawRejectionThisCycle = true;
			State.m_NextProbeTime = Now + static_cast<int64_t>(State.m_ProbeBackoffMs) * Freq / 1000;
			State.m_ProbeBackoffMs = std::min(5000, State.m_ProbeBackoffMs + 1000);
		}
	}

	// 3. Decide whether to trigger next change.
	bool ReadyToSend = false;
	if(!g_HiddenSettings.m_RandomInfoAutoCooldown)
	{
		// Manual interval mode
		const int64_t IntervalTicks = static_cast<int64_t>(IntervalMs) * Freq / 1000;
		ReadyToSend = (State.m_LastSendTime == 0) || (Now >= State.m_LastSendTime + IntervalTicks);
	}
	else if(!State.m_WaitingAccept)
	{
		const int64_t MinInterval = static_cast<int64_t>(IntervalMs) * Freq / 1000;
		const bool PassedMinInterval = (State.m_LastSendTime == 0) || (Now >= State.m_LastSendTime + MinInterval);

		if(State.m_Source == ECooldownSource::SERVER_PACKET || ServerNextTick > CurTick)
		{
			const int MarginTicks = (MarginMs * TickSpeed + 999) / 1000;
			const bool ServerReady = (ServerNextTick <= 0) || (CurTick >= ServerNextTick + MarginTicks);
			ReadyToSend = ServerReady && PassedMinInterval;
		}
		else
		{
			ReadyToSend = (State.m_LastSendTime == 0) || (Now >= State.m_NextProbeTime);
		}
	}

	if(ReadyToSend)
		RandomizeAndSend(Conn);
}

void CInfoRandomizer::OnUpdate()
{
	UpdateConnection(0);
	UpdateConnection(1);
}
