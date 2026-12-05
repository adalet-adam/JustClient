/* Copyright © 2026 BestProject Team */
#ifndef GAME_CLIENT_COMPONENTS_BESTCLIENT_HIDDEN_MENU_H
#define GAME_CLIENT_COMPONENTS_BESTCLIENT_HIDDEN_MENU_H

#include <game/client/component.h>
#include <game/client/ui.h>

class CHiddenMenu : public CComponent
{
public:
	enum
	{
		TAB_INFO_RANDOMIZER = 0,
		TAB_FAKE_PING,
		TAB_SETTINGS,
		NUM_TABS,
	};

	int Sizeof() const override { return sizeof(*this); }

	void OnInit() override;
	void OnShutdown() override;

	bool IsUnlocked() const { return m_Unlocked; }
	void SetUnlocked(bool Unlocked);
	void ToggleUnlocked() { SetUnlocked(!m_Unlocked); }

	bool ConsumeExpandRequest();
	int ActiveTab() const { return m_ActiveTab; }
	void SetActiveTab(int Tab);

	void RenderSettingsContent(CUIRect MainView, bool NewNavStyle);

private:
	bool m_Unlocked = false;
	bool m_ExpandRequested = false;
	int m_ActiveTab = TAB_INFO_RANDOMIZER;

	CButtonContainer m_aLegacyTabButtons[NUM_TABS];
	CButtonContainer m_aRiModeButtons[2];
	CButtonContainer m_RiNowButton;
	CButtonContainer m_aFpModeButtons[2];
	CButtonContainer m_ResetDefaultsButton;

	void LoadState();
	void SaveState() const;

	bool RenderInfoRandomizerTab(CUIRect View);
	bool RenderFakePingTab(CUIRect View);
	bool RenderSettingsTab(CUIRect View);
};

#endif
