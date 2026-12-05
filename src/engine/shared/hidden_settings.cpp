/* Copyright © 2026 BestProject Team */
#include "hidden_settings.h"

#include <algorithm>

SHiddenSettings g_HiddenSettings;

void SHiddenSettings::ResetDefaults()
{
	*this = SHiddenSettings{};
}

void SHiddenSettings::ClampAll()
{
	m_RandomInfo = std::clamp(m_RandomInfo, 0, 1);
	m_RandomInfoAutoCooldown = std::clamp(m_RandomInfoAutoCooldown, 0, 1);
	m_RandomInfoIntervalMs = std::clamp(m_RandomInfoIntervalMs, 100, 60000);
	m_RandomInfoAutoMarginMs = std::clamp(m_RandomInfoAutoMarginMs, 0, 1000);
	m_RandomInfoSkin = std::clamp(m_RandomInfoSkin, 0, 1);
	m_RandomInfoColor = std::clamp(m_RandomInfoColor, 0, 1);
	m_RandomInfoClan = std::clamp(m_RandomInfoClan, 0, 1);
	m_RandomInfoName = std::clamp(m_RandomInfoName, 0, 1);
	m_RandomInfoFlag = std::clamp(m_RandomInfoFlag, 0, 1);
	m_RandomInfoDummy = std::clamp(m_RandomInfoDummy, 0, 1);
	m_RandomInfoRestore = std::clamp(m_RandomInfoRestore, 0, 1);

	m_FakePing = std::clamp(m_FakePing, 0, 1);
	m_FakePingMs = std::clamp(m_FakePingMs, 0, 2500);
	m_FakePingMode = std::clamp(m_FakePingMode, 0, 1);
	m_FakePingJitter = std::clamp(m_FakePingJitter, 0, 500);
	m_FakePingDummy = std::clamp(m_FakePingDummy, 0, 1);

	m_MenuPersistOpen = std::clamp(m_MenuPersistOpen, 0, 1);
}
