/* Copyright © 2026 BestProject Team */
#ifndef GAME_CLIENT_COMPONENTS_BESTCLIENT_INFO_RANDOMIZER_H
#define GAME_CLIENT_COMPONENTS_BESTCLIENT_INFO_RANDOMIZER_H

#include <engine/client.h>
#include <engine/console.h>
#include <engine/shared/protocol.h>

#include <generated/protocol7.h>

#include <game/client/component.h>

#include <cstdint>

class CInfoRandomizer : public CComponent
{
public:
	int Sizeof() const override { return sizeof(*this); }

	void OnReset() override;
	void OnStateChange(int NewState, int OldState) override;
	void OnUpdate() override;

	void TriggerNow();
	void FormatStatus(char *pBuf, size_t BufSize) const;

private:
	enum class ECooldownSource
	{
		UNKNOWN,
		SERVER_PACKET,
		LEARNED_SNAPSHOT,
		NONE_DETECTED,
	};

	struct CProfileBackup
	{
		char m_aName[MAX_NAME_LENGTH] = "";
		char m_aClan[MAX_CLAN_LENGTH] = "";
		int m_Country = CountryCode::DEFAULT;
		char m_aSkin[MAX_SKIN_LENGTH] = "default";
		int m_UseCustomColor = 0;
		unsigned m_ColorBody = 0;
		unsigned m_ColorFeet = 0;

		char m_aaSkin7Parts[protocol7::NUM_SKINPARTS][protocol7::MAX_SKIN_ARRAY_SIZE] = {};
		int m_aSkin7Ucc[protocol7::NUM_SKINPARTS] = {};
		unsigned m_aSkin7Colors[protocol7::NUM_SKINPARTS] = {};
	};

	struct CExpectedInfo
	{
		bool m_CheckSkin = false;
		bool m_CheckColor = false;
		bool m_CheckClan = false;
		bool m_CheckName = false;
		bool m_CheckFlag = false;

		char m_aName[MAX_NAME_LENGTH] = "";
		char m_aClan[MAX_CLAN_LENGTH] = "";
		int m_Country = CountryCode::DEFAULT;
		char m_aSkin[MAX_SKIN_LENGTH] = "";
		int m_UseCustomColor = 0;
		unsigned m_ColorBody = 0;
		unsigned m_ColorFeet = 0;
	};

	struct CConnState
	{
		bool m_WasEnabled = false;
		bool m_HasBackup = false;
		CProfileBackup m_Backup;

		ECooldownSource m_Source = ECooldownSource::UNKNOWN;
		int m_PrevServerCooldownTick = -1;
		int m_ObservedServerCooldownTick = -1;
		int m_DetectedCooldownMs = 0;

		int64_t m_LastSendTime = 0;
		int m_LastSendGameTick = -1;
		int64_t m_LastAcceptedTime = 0;
		int64_t m_NextProbeTime = 0;
		int m_ProbeBackoffMs = 1000;
		bool m_WaitingAccept = false;
		bool m_SawRejectionThisCycle = false;

		CExpectedInfo m_Expected;
	};

	CConnState m_aStates[NUM_DUMMIES];
	uint64_t m_RngState = 0;

	uint32_t NextRand();
	void BackupProfile(int Conn, CProfileBackup &OutBackup) const;
	void RestoreProfile(int Conn, const CProfileBackup &Backup) const;
	void RestoreAllIfNeeded(bool SendToServer);
	void ResetConnectionState(int Conn, bool RestoreFirst, bool SendToServer);

	bool HasAnyFieldEnabled(bool Sixup) const;
	bool DoesSnapshotMatchExpected(int Conn, int LocalId, const CExpectedInfo &Expected) const;
	void RandomizeColors(int Conn);
	void RandomizeClan(int Conn);
	void RandomizeName(int Conn);
	void RandomizeFlag(int Conn);
	void RandomizeAndSend(int Conn);
	void UpdateConnection(int Conn);
};

#endif
