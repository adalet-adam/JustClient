/* Copyright © 2026 BestProject Team */
#ifndef ENGINE_SHARED_HIDDEN_SETTINGS_H
#define ENGINE_SHARED_HIDDEN_SETTINGS_H

#include <cstdint>

struct SHiddenSettings
{
	// Character Info Randomizer
	int m_RandomInfo = 0;
	int m_RandomInfoAutoCooldown = 1; // 1 = auto-detect, 0 = manual
	int m_RandomInfoIntervalMs = 500;
	int m_RandomInfoAutoMarginMs = 80;
	int m_RandomInfoSkin = 1;
	int m_RandomInfoColor = 1;
	int m_RandomInfoClan = 1;
	int m_RandomInfoName = 1;
	int m_RandomInfoFlag = 1;
	int m_RandomInfoDummy = 0;
	int m_RandomInfoRestore = 1;

	// Fake Scoreboard Ping
	int m_FakePing = 0;
	int m_FakePingMs = 200;
	int m_FakePingMode = 0; // 0 = target total ping, 1 = add to real ping
	int m_FakePingJitter = 0;
	int m_FakePingDummy = 0;

	// Menu behavior: 0 = always closed on game restart (default), 1 = stay open on restart
	int m_MenuPersistOpen = 0;

	void ResetDefaults();
	void ClampAll();
};

extern SHiddenSettings g_HiddenSettings;

#endif
