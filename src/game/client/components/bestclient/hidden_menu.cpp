/* Copyright © 2026 BestProject Team */
#include "hidden_menu.h"

#include <base/io.h>
#include <base/str.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/shared/hidden_settings.h>
#include <engine/storage.h>

#include <game/client/components/menus.h>
#include <game/client/gameclient.h>

#include <algorithm>
#include <cstdint>

namespace
{
constexpr const char *STATE_FILE_PATH = "BestClient/ui_state.bin";
constexpr uint32_t STATE_FILE_MAGIC = 0x55535431u;
constexpr uint32_t STATE_FILE_VERSION = 1u;

struct SStateFileHeader
{
	uint32_t m_Magic;
	uint32_t m_Version;
	uint32_t m_PayloadSize;
};

constexpr ColorRGBA SECTION_BG_COLOR(0.0f, 0.0f, 0.0f, 0.28f);
constexpr ColorRGBA ACCENT_ACTIVE_COLOR(0.22f, 0.56f, 0.92f, 0.88f);
constexpr ColorRGBA ACCENT_IDLE_COLOR(0.20f, 0.23f, 0.30f, 0.72f);
constexpr ColorRGBA MUTED_TEXT_COLOR(0.75f, 0.78f, 0.85f, 0.92f);

bool DoCheckRow(CGameClient *pGameClient, const void *pId, const char *pLabel, int *pValue, CUIRect &Rect)
{
	CUIRect Row;
	Rect.HSplitTop(20.0f, &Row, &Rect);
	Rect.HSplitTop(5.0f, nullptr, &Rect);
	if(pGameClient->m_Menus.DoButton_CheckBox(pId, pLabel, *pValue, &Row))
	{
		*pValue = *pValue ? 0 : 1;
		return true;
	}
	return false;
}

bool DoSliderRow(
	CUi *pUi,
	const void *pId,
	int *pValue,
	const char *pLabel,
	int Min,
	int Max,
	CUIRect &Rect,
	const IScrollbarScale *pScale = &CUi::ms_LinearScrollbarScale,
	const char *pSuffix = "")
{
	CUIRect Row;
	Rect.HSplitTop(20.0f, &Row, &Rect);
	Rect.HSplitTop(6.0f, nullptr, &Rect);
	return pUi->DoScrollbarOption(pId, pValue, &Row, pLabel, Min, Max, pScale, 0u, pSuffix);
}
} // namespace

void CHiddenMenu::OnInit()
{
	LoadState();
	m_Unlocked = (g_HiddenSettings.m_MenuPersistOpen != 0);
	m_ExpandRequested = false;
	if(!m_Unlocked && g_Config.m_UiSettingsPage == CMenus::SETTINGS_HIDDEN)
		g_Config.m_UiSettingsPage = CMenus::SETTINGS_GENERAL;
}

void CHiddenMenu::OnShutdown()
{
	if(!g_HiddenSettings.m_MenuPersistOpen && g_Config.m_UiSettingsPage == CMenus::SETTINGS_HIDDEN)
		g_Config.m_UiSettingsPage = CMenus::SETTINGS_GENERAL;
	SaveState();
}

void CHiddenMenu::SetUnlocked(bool Unlocked)
{
	m_Unlocked = Unlocked;
	if(m_Unlocked)
	{
		m_ExpandRequested = true;
		if(GameClient()->m_Menus.IsActive())
			g_Config.m_UiSettingsPage = CMenus::SETTINGS_HIDDEN;
	}
	else
	{
		m_ExpandRequested = false;
		if(g_Config.m_UiSettingsPage == CMenus::SETTINGS_HIDDEN)
			g_Config.m_UiSettingsPage = CMenus::SETTINGS_GENERAL;
	}
}

bool CHiddenMenu::ConsumeExpandRequest()
{
	const bool WasRequested = m_ExpandRequested;
	m_ExpandRequested = false;
	return WasRequested;
}

void CHiddenMenu::SetActiveTab(int Tab)
{
	m_ActiveTab = std::clamp(Tab, 0, NUM_TABS - 1);
}

void CHiddenMenu::LoadState()
{
	if(!Storage())
		return;

	IOHANDLE File = Storage()->OpenFile(STATE_FILE_PATH, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
		return;

	SStateFileHeader Header{};
	SHiddenSettings Loaded{};
	if(io_read(File, &Header, sizeof(Header)) == sizeof(Header) &&
		Header.m_Magic == STATE_FILE_MAGIC &&
		Header.m_Version == STATE_FILE_VERSION &&
		Header.m_PayloadSize == sizeof(SHiddenSettings))
	{
		if(io_read(File, &Loaded, sizeof(Loaded)) == sizeof(Loaded))
		{
			Loaded.ClampAll();
			g_HiddenSettings = Loaded;
		}
	}
	io_close(File);
}

void CHiddenMenu::SaveState() const
{
	if(!Storage())
		return;

	Storage()->CreateFolder("BestClient", IStorage::TYPE_SAVE);
	IOHANDLE File = Storage()->OpenFile(STATE_FILE_PATH, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
		return;

	SStateFileHeader Header{STATE_FILE_MAGIC, STATE_FILE_VERSION, sizeof(SHiddenSettings)};
	io_write(File, &Header, sizeof(Header));
	io_write(File, &g_HiddenSettings, sizeof(SHiddenSettings));
	io_close(File);
}

bool CHiddenMenu::RenderInfoRandomizerTab(CUIRect View)
{
	bool Changed = false;
	CUIRect HeaderRect, TopRow, ModeRow, StatusBox, LeftCol, RightCol;

	View.HSplitTop(22.0f, &HeaderRect, &View);
	Ui()->DoLabel(&HeaderRect, "Info Randomizer", 16.0f, TEXTALIGN_ML);
	View.HSplitTop(8.0f, nullptr, &View);

	View.HSplitTop(24.0f, &TopRow, &View);
	CUIRect EnableRect, NowBtn;
	TopRow.VSplitRight(130.0f, &EnableRect, &NowBtn);
	EnableRect.VSplitRight(8.0f, &EnableRect, nullptr);
	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_RandomInfo, "Enable Character Randomizer", &g_HiddenSettings.m_RandomInfo, EnableRect);
	if(GameClient()->m_Menus.DoButton_Menu(&m_RiNowButton, "Randomize Now", 0, &NowBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, ACCENT_ACTIVE_COLOR))
	{
		GameClient()->m_InfoRandomizer.TriggerNow();
	}

	View.HSplitTop(6.0f, nullptr, &View);
	View.HSplitTop(26.0f, &StatusBox, &View);
	StatusBox.Draw(SECTION_BG_COLOR, IGraphics::CORNER_ALL, 5.0f);
	StatusBox.Margin(6.0f, &StatusBox);
	char aStatus[192];
	GameClient()->m_InfoRandomizer.FormatStatus(aStatus, sizeof(aStatus));
	TextRender()->TextColor(MUTED_TEXT_COLOR);
	Ui()->DoLabel(&StatusBox, aStatus, 11.0f, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	View.HSplitTop(10.0f, nullptr, &View);
	View.HSplitTop(22.0f, &ModeRow, &View);
	{
		CUIRect LabelRect;
		ModeRow.VSplitLeft(110.0f, &LabelRect, &ModeRow);
		Ui()->DoLabel(&LabelRect, "Cooldown Mode:", 12.0f, TEXTALIGN_ML);

		static const char *s_apModes[2] = {"Auto-Detect Server", "Manual Interval"};
		const float BtnW = (ModeRow.w - 6.0f) / 2.0f;
		for(int i = 0; i < 2; i++)
		{
			CUIRect Btn;
			ModeRow.VSplitLeft(BtnW, &Btn, &ModeRow);
			if(i == 0)
				ModeRow.VSplitLeft(6.0f, nullptr, &ModeRow);
			const int ModeVal = (i == 0) ? 1 : 0;
			const bool Selected = (g_HiddenSettings.m_RandomInfoAutoCooldown == ModeVal);
			if(GameClient()->m_Menus.DoButton_Menu(&m_aRiModeButtons[i], s_apModes[i], Selected ? 1 : 0, &Btn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, Selected ? ACCENT_ACTIVE_COLOR : ACCENT_IDLE_COLOR))
			{
				g_HiddenSettings.m_RandomInfoAutoCooldown = ModeVal;
				Changed = true;
			}
		}
	}

	View.HSplitTop(10.0f, nullptr, &View);
	Changed |= DoSliderRow(Ui(), &g_HiddenSettings.m_RandomInfoIntervalMs, &g_HiddenSettings.m_RandomInfoIntervalMs, "Interval (Manual / 0s Server Min)", 100, 30000, View, &CUi::ms_LogarithmicScrollbarScale, " ms");
	Changed |= DoSliderRow(Ui(), &g_HiddenSettings.m_RandomInfoAutoMarginMs, &g_HiddenSettings.m_RandomInfoAutoMarginMs, "Auto-Detect Safety Margin", 0, 1000, View, &CUi::ms_LinearScrollbarScale, " ms");

	View.HSplitTop(10.0f, nullptr, &View);
	View.VSplitMid(&LeftCol, &RightCol, 16.0f);

	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_RandomInfoSkin, "Randomize Tee Skin", &g_HiddenSettings.m_RandomInfoSkin, LeftCol);
	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_RandomInfoColor, "Randomize Body & Feet Colors", &g_HiddenSettings.m_RandomInfoColor, LeftCol);
	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_RandomInfoClan, "Randomize Clan Tag", &g_HiddenSettings.m_RandomInfoClan, LeftCol);
	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_RandomInfoFlag, "Randomize Country Flag", &g_HiddenSettings.m_RandomInfoFlag, LeftCol);

	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_RandomInfoName, "Randomize Player Name", &g_HiddenSettings.m_RandomInfoName, RightCol);
	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_RandomInfoDummy, "Also Randomize Dummy", &g_HiddenSettings.m_RandomInfoDummy, RightCol);
	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_RandomInfoRestore, "Restore Original Profile on Off/Exit", &g_HiddenSettings.m_RandomInfoRestore, RightCol);

	return Changed;
}

bool CHiddenMenu::RenderFakePingTab(CUIRect View)
{
	bool Changed = false;
	CUIRect HeaderRect, TopRow, ModeRow;

	View.HSplitTop(22.0f, &HeaderRect, &View);
	Ui()->DoLabel(&HeaderRect, "Fake Scoreboard Ping", 16.0f, TEXTALIGN_ML);
	View.HSplitTop(8.0f, nullptr, &View);

	View.HSplitTop(24.0f, &TopRow, &View);
	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_FakePing, "Enable Fake Scoreboard Ping (0ms Input Lag)", &g_HiddenSettings.m_FakePing, TopRow);

	View.HSplitTop(8.0f, nullptr, &View);
	View.HSplitTop(22.0f, &ModeRow, &View);
	{
		CUIRect LabelRect;
		ModeRow.VSplitLeft(92.0f, &LabelRect, &ModeRow);
		Ui()->DoLabel(&LabelRect, "Ping Mode:", 12.0f, TEXTALIGN_ML);

		static const char *s_apModes[2] = {"Target Total Ping", "Add On Top Of Real Ping"};
		const float BtnW = (ModeRow.w - 6.0f) / 2.0f;
		for(int i = 0; i < 2; i++)
		{
			CUIRect Btn;
			ModeRow.VSplitLeft(BtnW, &Btn, &ModeRow);
			if(i == 0)
				ModeRow.VSplitLeft(6.0f, nullptr, &ModeRow);
			const bool Selected = (g_HiddenSettings.m_FakePingMode == i);
			if(GameClient()->m_Menus.DoButton_Menu(&m_aFpModeButtons[i], s_apModes[i], Selected ? 1 : 0, &Btn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f, 0.0f, Selected ? ACCENT_ACTIVE_COLOR : ACCENT_IDLE_COLOR))
			{
				g_HiddenSettings.m_FakePingMode = i;
				Changed = true;
			}
		}
	}

	View.HSplitTop(12.0f, nullptr, &View);
	const char *pMsLabel = (g_HiddenSettings.m_FakePingMode == 0) ? "Target Scoreboard Ping" : "Extra Added Ping";
	Changed |= DoSliderRow(Ui(), &g_HiddenSettings.m_FakePingMs, &g_HiddenSettings.m_FakePingMs, pMsLabel, 0, 2500, View, &CUi::ms_LinearScrollbarScale, " ms");
	Changed |= DoSliderRow(Ui(), &g_HiddenSettings.m_FakePingJitter, &g_HiddenSettings.m_FakePingJitter, "Per-Second Random Jitter", 0, 500, View, &CUi::ms_LinearScrollbarScale, " ms");

	View.HSplitTop(6.0f, nullptr, &View);
	Changed |= DoCheckRow(GameClient(), &g_HiddenSettings.m_FakePingDummy, "Apply Fake Ping To Dummy", &g_HiddenSettings.m_FakePingDummy, View);

	View.HSplitTop(12.0f, nullptr, &View);
	CUIRect NoteBox;
	View.HSplitTop(74.0f, &NoteBox, &View);
	NoteBox.Draw(SECTION_BG_COLOR, IGraphics::CORNER_ALL, 6.0f);
	NoteBox.Margin(8.0f, &NoteBox);
	SLabelProperties Props;
	Props.m_MaxWidth = NoteBox.w;
	TextRender()->TextColor(MUTED_TEXT_COLOR);
	Ui()->DoLabel(
		&NoteBox,
		"Visible to all players in the scoreboard by acknowledging slightly older stored snapshots without delaying gameplay inputs. Safely capped below the server's 3000ms snapshot history window.",
		11.0f,
		TEXTALIGN_TL,
		Props);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	return Changed;
}

bool CHiddenMenu::RenderSettingsTab(CUIRect View)
{
	bool Changed = false;
	CUIRect HeaderRect, Card;

	View.HSplitTop(22.0f, &HeaderRect, &View);
	Ui()->DoLabel(&HeaderRect, "Extras Settings", 16.0f, TEXTALIGN_ML);
	View.HSplitTop(8.0f, nullptr, &View);

	View.HSplitTop(92.0f, &Card, &View);
	Card.Draw(SECTION_BG_COLOR, IGraphics::CORNER_ALL, 6.0f);
	Card.Margin(10.0f, &Card);

	Changed |= DoCheckRow(
		GameClient(),
		&g_HiddenSettings.m_MenuPersistOpen,
		"Keep Extras menu unlocked after game restart",
		&g_HiddenSettings.m_MenuPersistOpen,
		Card);

	SLabelProperties Props;
	Props.m_MaxWidth = Card.w;
	TextRender()->TextColor(MUTED_TEXT_COLOR);
	Ui()->DoLabel(
		&Card,
		"Default OFF: whenever the game is closed and relaunched, the Extras category disappears from Settings until unlocked again via the hidden 3-letter console command.",
		11.0f,
		TEXTALIGN_TL,
		Props);
	TextRender()->TextColor(TextRender()->DefaultTextColor());

	View.HSplitTop(12.0f, nullptr, &View);

	CUIRect SummaryBox;
	View.HSplitTop(54.0f, &SummaryBox, &View);
	SummaryBox.Draw(SECTION_BG_COLOR, IGraphics::CORNER_ALL, 6.0f);
	SummaryBox.Margin(10.0f, &SummaryBox);

	char aSummary[256];
	str_format(
		aSummary,
		sizeof(aSummary),
		"Active Modules:  Info Randomizer [%s]   |   Fake Ping [%s]",
		g_HiddenSettings.m_RandomInfo ? "ON" : "OFF",
		g_HiddenSettings.m_FakePing ? "ON" : "OFF");
	Ui()->DoLabel(&SummaryBox, aSummary, 12.0f, TEXTALIGN_ML);

	View.HSplitTop(14.0f, nullptr, &View);
	CUIRect ResetRow, ResetBtn;
	View.HSplitTop(26.0f, &ResetRow, &View);
	ResetRow.VSplitLeft(185.0f, &ResetBtn, nullptr);
	if(GameClient()->m_Menus.DoButton_Menu(&m_ResetDefaultsButton, "Reset All Settings", 0, &ResetBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.75f, 0.24f, 0.24f, 0.85f)))
	{
		g_HiddenSettings.ResetDefaults();
		Changed = true;
	}

	return Changed;
}

void CHiddenMenu::RenderSettingsContent(CUIRect MainView, bool NewNavStyle)
{
	if(!NewNavStyle)
	{
		CUIRect TabBar;
		MainView.HSplitTop(24.0f, &TabBar, &MainView);
		static const char *s_apTabNames[NUM_TABS] = {
			"Info Randomizer",
			"Fake Ping",
			"Settings",
		};
		const float TabW = (TabBar.w - 6.0f * (NUM_TABS - 1)) / static_cast<float>(NUM_TABS);
		for(int i = 0; i < NUM_TABS; i++)
		{
			CUIRect TabBtn;
			TabBar.VSplitLeft(TabW, &TabBtn, &TabBar);
			if(i < NUM_TABS - 1)
				TabBar.VSplitLeft(6.0f, nullptr, &TabBar);
			const bool Selected = (m_ActiveTab == i);
			if(GameClient()->m_Menus.DoButton_Menu(&m_aLegacyTabButtons[i], s_apTabNames[i], Selected ? 1 : 0, &TabBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, Selected ? ACCENT_ACTIVE_COLOR : ACCENT_IDLE_COLOR))
				m_ActiveTab = i;
		}
		MainView.HSplitTop(12.0f, nullptr, &MainView);
	}

	bool Changed = false;
	switch(m_ActiveTab)
	{
	case TAB_INFO_RANDOMIZER:
		Changed = RenderInfoRandomizerTab(MainView);
		break;
	case TAB_FAKE_PING:
		Changed = RenderFakePingTab(MainView);
		break;
	case TAB_SETTINGS:
		Changed = RenderSettingsTab(MainView);
		break;
	default:
		Changed = RenderInfoRandomizerTab(MainView);
		break;
	}

	if(Changed)
	{
		g_HiddenSettings.ClampAll();
		SaveState();
	}
}
