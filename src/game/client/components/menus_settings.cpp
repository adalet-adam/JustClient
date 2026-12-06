/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/dbg.h>
#include <base/math.h>
#include <base/str.h>

#include <engine/config.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <unordered_map>
// bestclient
#include <engine/updater.h>
#include <SDL.h>
// bestclient

#include <game/client/components/menu_background.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h> // bestclient
// bestclient
#include <game/client/components/bestclient/ui_theme/settings_nav.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/ui_scrollregion.h>
#include <game/client/components/bestclient/settings_search.h>
// bestclient
#include <game/localization.h>

void CMenus::SetNeedSendInfo()
{
	if(m_Dummy)
		m_NeedSendDummyinfo = true;
	else
		m_NeedSendinfo = true;
}

CUi::EPopupMenuFunctionResult CMenus::PopupSettingsCountrySelection(void *pContext, CUIRect View, bool Active) // bestclient
{
	SPopupSettingsCountrySelectionContext *pPopupContext = static_cast<SPopupSettingsCountrySelectionContext *>(pContext);
	CMenus *pMenus = pPopupContext->m_pMenus;

	static CListBox s_ListBox;
	s_ListBox.SetActive(Active);
	s_ListBox.DoStart(50.0f, pMenus->GameClient()->m_CountryFlags.Num(), 8, 1, -1, &View, false);

	if(pPopupContext->m_New)
	{
		pPopupContext->m_New = false;
		s_ListBox.ScrollToSelected();
	}

	for(size_t i = 0; i < pMenus->GameClient()->m_CountryFlags.Num(); ++i)
	{
		const CCountryFlags::CCountryFlag &Entry = pMenus->GameClient()->m_CountryFlags.GetByIndex(i);
		const CListboxItem Item = s_ListBox.DoNextItem(&Entry, Entry.m_CountryCode == pPopupContext->m_Selection);
		if(!Item.m_Visible)
			continue;

		CUIRect FlagRect, Label;
		Item.m_Rect.Margin(5.0f, &FlagRect);
		FlagRect.HSplitBottom(12.0f, &FlagRect, &Label);
		Label.HSplitTop(2.0f, nullptr, &Label);
		const float OldWidth = FlagRect.w;
		FlagRect.w = FlagRect.h * 2.0f;
		FlagRect.x += (OldWidth - FlagRect.w) / 2.0f;
		pMenus->GameClient()->m_CountryFlags.Render(Entry.m_CountryCode, ColorRGBA(1.0f, 1.0f, 1.0f, 1.0f), FlagRect.x, FlagRect.y, FlagRect.w, FlagRect.h);
		pMenus->Ui()->DoLabel(&Label, Entry.m_aCountryCodeString, 10.0f, TEXTALIGN_MC);
	}

	const int NewSelected = s_ListBox.DoEnd();
	if(NewSelected >= 0 && (size_t)NewSelected < pMenus->GameClient()->m_CountryFlags.Num())
		pPopupContext->m_Selection = pMenus->GameClient()->m_CountryFlags.GetByIndex(NewSelected).m_CountryCode;
	if(s_ListBox.WasItemSelected() || s_ListBox.WasItemActivated())
	{
		if(pPopupContext->m_pCountry != nullptr && NewSelected >= 0 && (size_t)NewSelected < pMenus->GameClient()->m_CountryFlags.Num())
		{
			*pPopupContext->m_pCountry = pPopupContext->m_Selection;
			pMenus->SetNeedSendInfo();
		}
		return CUi::POPUP_CLOSE_CURRENT;
	}

	return CUi::POPUP_KEEP_OPEN;
} // bestclient

void CMenus::RenderSettings(CUIRect MainView)
{
	// bestclient
	if(m_AssetsEditorState.m_Open)
		SDL_ShowCursor(SDL_ENABLE);
	if(m_AssetsEditorState.m_Open && m_AssetsEditorState.m_ExploreSide >= 0 && !Ui()->IsPopupOpen() && Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
		m_AssetsEditorState.m_ExploreSide = -1;
	if(m_AssetsEditorState.m_Open && m_AssetsEditorState.m_ExploreSide < 0 && g_Config.m_UiSettingsPage == SETTINGS_ASSETS)
	{
		RenderAssetsEditorScreen(*Ui()->Screen());
		return;
	}
	// bestclient

	// render background
	CUIRect Button, TabBar, RestartBar;
	// bestclient
	const float TabBarWidth = 120.0f;
	const bool NavOnLeft = BestClientUiTheme::IsSettingsNavOnLeft();
	if(NavOnLeft)
		MainView.VSplitLeft(TabBarWidth, &TabBar, &MainView);
	else
		MainView.VSplitRight(TabBarWidth, &MainView, &TabBar);
	BestClientUiTheme::DrawUiMainPanel(&MainView, ms_ColorTabbarActive, false, IGraphics::CORNER_B, 10.0f);
	// bestclient
	MainView.Margin(20.0f, &MainView);

	const bool NeedRestart = m_NeedRestartGraphics || m_NeedRestartSound || m_NeedRestartUpdate || m_NeedRestartDiscord; // bestclient
	if(NeedRestart)
	{
		MainView.HSplitBottom(20.0f, &MainView, &RestartBar);
		MainView.HSplitBottom(10.0f, &MainView, nullptr);
	}

	if(g_Config.m_UiSettingsPage == SETTINGS_LANGUAGE || g_Config.m_UiSettingsPage == SETTINGS_PLAYER) // bestclient
		g_Config.m_UiSettingsPage = g_Config.m_UiSettingsPage == SETTINGS_LANGUAGE ? SETTINGS_GENERAL : SETTINGS_TEE; // bestclient
	if(g_Config.m_UiSettingsPage == SETTINGS_HIDDEN && !GameClient()->m_HiddenMenu.IsUnlocked()) // bestclient
		g_Config.m_UiSettingsPage = SETTINGS_GENERAL; // bestclient

	TabBar.HSplitTop(50.0f, &Button, &TabBar);
	// bestclient
	BestClientUiTheme::DrawUiMainPanel(&Button, ms_ColorTabbarActive, false, NavOnLeft ? IGraphics::CORNER_BL : IGraphics::CORNER_BR, 10.0f);
	const bool ExploreLockCorner = m_AssetsEditorState.m_Open && m_AssetsEditorState.m_ExploreSide >= 0;
	if(!ExploreLockCorner)
	{
		BestClientSettingsSearch::Update(Client()->RenderFrameTime());
		BestClientSettingsSearch::RenderCornerButton(this, Ui(), GameClient(), Input(), Button);
	}
	// bestclient

	// bestclient
	if(BestClientUiTheme::IsNewTabOption())
	{
		RenderSettingsNavNewStyle(TabBar);
	}
	else
	{
		// bestclient
		const char *apTabs[SETTINGS_LENGTH] = {
			Localize("Language"),
			Localize("General"),
			Localize("Player"),
			Client()->IsSixup() ? "Tee 0.7" : Localize("Tee"),
			Localize("Appearance"),
			Localize("Controls"),
			Localize("Graphics"),
			Localize("Sound"),
			Localize("DDNet"),
			Localize("Assets"),
			TCLocalize("TClient"), // TClient
			Localize("BestClient"), // bestclient
			Localize("Profiles"), // TClient
			Localize("Configs"), // TClient
			Localize("Credits"),
			"JustClient", // JustClient
			"Extras"}; // bestclient
		static CButtonContainer s_aTabButtons[SETTINGS_LENGTH];
		const int TabCorners = NavOnLeft ? IGraphics::CORNER_L : IGraphics::CORNER_R;

		const bool SearchOpen = BestClientSettingsSearch::IsSearchTabOpen();
		for(int i = 0; i < SETTINGS_LENGTH; i++)
		{
			if(i == SETTINGS_LANGUAGE || i == SETTINGS_PLAYER) // bestclient
				continue; // bestclient
			if(i == SETTINGS_HIDDEN && !GameClient()->m_HiddenMenu.IsUnlocked()) // bestclient
				continue; // bestclient
			TabBar.HSplitTop(10.0f, nullptr, &TabBar);
			TabBar.HSplitTop(26.0f, &Button, &TabBar);
			// bestclient
			const bool ExploreLock = m_AssetsEditorState.m_Open && m_AssetsEditorState.m_ExploreSide >= 0;
			const bool AssetsTab = i == SETTINGS_ASSETS;
			if(DoButton_MenuTab(&s_aTabButtons[i], apTabs[i], !SearchOpen && g_Config.m_UiSettingsPage == i, &Button, TabCorners, &m_aAnimatorsSettingsTab[i], nullptr, nullptr, nullptr, 10.0f, nullptr, true, IGraphics::CORNER_NONE, -1.0f, ExploreLock && !AssetsTab ? 0.35f : 1.0f) && (!ExploreLock || AssetsTab))
			{
				BestClientSettingsSearch::CloseSearchTab();
				g_Config.m_UiSettingsPage = i;
			}
			// bestclient
		}
		// bestclient
	}
	// bestclient

	// bestclient
	if(m_AssetsEditorState.m_Open && m_AssetsEditorState.m_ExploreSide >= 0 && g_Config.m_UiSettingsPage != SETTINGS_ASSETS)
		m_AssetsEditorState.m_ExploreSide = -1;
	if(BestClientSettingsSearch::IsSearchTabOpen())
		BestClientSettingsSearch::RenderSearchTab(this, Ui(), GameClient(), MainView);
	else if(BestClientUiTheme::IsNewTabOption())
		RenderSettingsContentNewStyle(MainView);
	else
		RenderSettingsContentLegacyStyle(MainView);
	// bestclient

	if(NeedRestart)
	{
		// bestclient
		CUIRect RestartWarning, RestartButton;
#if defined(CONF_AUTOUPDATE)
		const bool UpdateReady = Updater()->GetCurrentState() == IUpdater::NEED_RESTART;
#else
		const bool UpdateReady = false;
#endif
		if(UpdateReady)
		{
			TextRender()->TextColor(0.7f, 1.0f, 0.7f, 1.0f);
			Ui()->DoLabel(&RestartBar, Localize("BestClient update downloaded! Restart to apply."), 14.0f, TEXTALIGN_ML);
			TextRender()->TextColor(1.0f, 1.0f, 1.0f, 1.0f);
		}
		else
		{
			RestartBar.VSplitRight(125.0f, &RestartWarning, &RestartButton);
			RestartWarning.VSplitRight(10.0f, &RestartWarning, nullptr);
			Ui()->DoLabel(&RestartWarning, Localize("You must restart the game for all settings to take effect."), 14.0f, TEXTALIGN_ML);

			static CButtonContainer s_RestartButton;
			if(DoButton_Menu(&s_RestartButton, Localize("Restart"), 0, &RestartButton))
			{
				if(Client()->State() == IClient::STATE_ONLINE || GameClient()->Editor()->HasUnsavedData())
				{
					m_Popup = POPUP_RESTART;
				}
				else
				{
					Client()->Restart();
				}
			}
		}
		// bestclient
	}
}

bool CMenus::RenderHslaScrollbars(CUIRect *pRect, unsigned int *pColor, bool Alpha, float DarkestLight)
{
	const unsigned PrevPackedColor = *pColor;
	ColorHSLA Color(*pColor, Alpha);
	const ColorHSLA OriginalColor = Color;
	const char *apLabels[] = {Localize("Hue"), Localize("Sat."), Localize("Lht."), Localize("Alpha")};
	const float SizePerEntry = 20.0f;
	const float MarginPerEntry = 5.0f;
	const float PreviewMargin = 2.5f;
	const float PreviewHeight = 40.0f + 2 * PreviewMargin;
	const float OffY = (SizePerEntry + MarginPerEntry) * (3 + (Alpha ? 1 : 0)) - PreviewHeight;

	CUIRect Preview;
	pRect->VSplitLeft(PreviewHeight, &Preview, pRect);
	Preview.HSplitTop(OffY / 2.0f, nullptr, &Preview);
	Preview.HSplitTop(PreviewHeight, &Preview, nullptr);

	Preview.Draw(ColorRGBA(0.15f, 0.15f, 0.15f, 1.0f), IGraphics::CORNER_ALL, 4.0f + PreviewMargin);
	Preview.Margin(PreviewMargin, &Preview);
	Preview.Draw(color_cast<ColorRGBA>(Color.UnclampLighting(DarkestLight)), IGraphics::CORNER_ALL, 4.0f + PreviewMargin);

	auto &&RenderHueRect = [&](CUIRect *pColorRect) {
		float CurXOff = pColorRect->x;
		const float SizeColor = pColorRect->w / 6;

		// red to yellow
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(1, 0, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		// yellow to green
		CurXOff += SizeColor;
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 1, 0, 1),
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(1, 1, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// green to turquoise
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 1, 0, 1),
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 1, 0, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// turquoise to blue
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 1, 1, 1),
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(0, 1, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// blue to purple
		{
			Graphics()->SetColor4(
				ColorRGBA(0, 0, 1, 1),
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(0, 0, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}

		CurXOff += SizeColor;
		// purple to red
		{
			Graphics()->SetColor4(
				ColorRGBA(1, 0, 1, 1),
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 0, 0, 1),
				ColorRGBA(1, 0, 1, 1));

			IGraphics::CFreeformItem Freeform(
				CurXOff, pColorRect->y,
				CurXOff + SizeColor, pColorRect->y,
				CurXOff, pColorRect->y + pColorRect->h,
				CurXOff + SizeColor, pColorRect->y + pColorRect->h);
			Graphics()->QuadsDrawFreeform(&Freeform, 1);
		}
	};

	auto &&RenderSaturationRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColor) {
		ColorHSLA LeftColor = color_cast<ColorHSLA>(CurColor);
		ColorHSLA RightColor = color_cast<ColorHSLA>(CurColor);

		LeftColor.s = 0.0f;
		RightColor.s = 1.0f;

		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(LeftColor);
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(RightColor);

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	auto &&RenderLightingRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColor) {
		ColorHSLA LeftColor = color_cast<ColorHSLA>(CurColor);
		ColorHSLA RightColor = color_cast<ColorHSLA>(CurColor);

		LeftColor.l = DarkestLight;
		RightColor.l = 1.0f;

		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(LeftColor);
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(RightColor);

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	auto &&RenderAlphaRect = [&](CUIRect *pColorRect, const ColorRGBA &CurColorFull) {
		const ColorRGBA LeftColorRGBA = color_cast<ColorRGBA>(color_cast<ColorHSLA>(CurColorFull).WithAlpha(0.0f));
		const ColorRGBA RightColorRGBA = color_cast<ColorRGBA>(color_cast<ColorHSLA>(CurColorFull).WithAlpha(1.0f));

		Graphics()->SetColor4(LeftColorRGBA, RightColorRGBA, RightColorRGBA, LeftColorRGBA);

		IGraphics::CFreeformItem Freeform(
			pColorRect->x, pColorRect->y,
			pColorRect->x + pColorRect->w, pColorRect->y,
			pColorRect->x, pColorRect->y + pColorRect->h,
			pColorRect->x + pColorRect->w, pColorRect->y + pColorRect->h);
		Graphics()->QuadsDrawFreeform(&Freeform, 1);
	};

	for(int i = 0; i < 3 + Alpha; i++)
	{
		CUIRect Button, Label;
		pRect->HSplitTop(SizePerEntry, &Button, pRect);
		pRect->HSplitTop(MarginPerEntry, nullptr, pRect);
		Button.VSplitLeft(140.0f, &Label, &Button);
		Label.VMargin(10.0f, &Label);

		Button.Draw(ColorRGBA(0.15f, 0.15f, 0.15f, 1.0f), IGraphics::CORNER_ALL, 1.0f);

		CUIRect Rail;
		Button.Margin(2.0f, &Rail);

		char aBuf[32];

		// Hue
		if(i == 0)
			str_format(aBuf, sizeof(aBuf), "%s: %.1f° (%03d)", apLabels[i], Color[i] * 360.0f, round_to_int(Color[i] * 255.0f));
		// Lht
		else if(i == 2)
		{
			// handle internal light clamping, see `UnclampLighting`
			float Lht = DarkestLight + Color[i] * (1.0f - DarkestLight);
			str_format(aBuf, sizeof(aBuf), "%s: %.1f%% (%03d)", apLabels[i], Lht * 100.0f, round_to_int(Color[i] * 255.0f));
		}
		// Sat and Alpha
		else
			str_format(aBuf, sizeof(aBuf), "%s: %.1f%% (%03d)", apLabels[i], Color[i] * 100.0f, round_to_int(Color[i] * 255.0f));
		Ui()->DoLabel(&Label, aBuf, 12.0f, TEXTALIGN_ML);

		ColorRGBA HandleColor;
		Graphics()->TextureClear();
		Graphics()->TrianglesBegin();
		if(i == 0)
		{
			RenderHueRect(&Rail);
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, 1.0f, 0.5f, 1.0f));
		}
		else if(i == 1)
		{
			RenderSaturationRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, 1.0f, 0.5f, 1.0f)));
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, 0.5f, 1.0f));
		}
		else if(i == 2)
		{
			RenderLightingRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, 0.5f, 1.0f)));
			HandleColor = color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, Color.l, 1.0f).UnclampLighting(DarkestLight));
		}
		else if(i == 3)
		{
			RenderAlphaRect(&Rail, color_cast<ColorRGBA>(ColorHSLA(Color.h, Color.s, Color.l, 1.0f).UnclampLighting(DarkestLight)));
			HandleColor = color_cast<ColorRGBA>(Color.UnclampLighting(DarkestLight));
		}
		Graphics()->TrianglesEnd();

		Color[i] = Ui()->DoScrollbarH(&((char *)pColor)[i], &Button, Color[i], &HandleColor);
	}

	if(OriginalColor != Color)
	{
		*pColor = Color.Pack(Alpha);
	}
	return PrevPackedColor != *pColor;
}

void CMenus::RenderSettingsJustClient(CUIRect MainView)
{
	m_JustClientSettingsTab = std::clamp(m_JustClientSettingsTab, 0, 3);

	const float MarginSmall = 5.0f;
	const float MarginBetweenViews = 18.0f;
	const float BlockPadding = 12.0f;
	const float BlockGap = 14.0f;
	const float HeadlineHeight = 20.0f;
	const float HeadlineFontSize = 18.0f;
	const float LineSize = 20.0f;
	const float Dt = std::clamp(Client()->RenderFrameTime(), 0.0f, 0.05f);

	// Smooth tab entrance & staggered region-box slide animation
	static int s_LastJcTab = -1;
	static float s_TabAnimT = 1.0f;
	if(s_LastJcTab != m_JustClientSettingsTab)
	{
		s_LastJcTab = m_JustClientSettingsTab;
		s_TabAnimT = BCUiAnimations::SettingsUiAnimationEnabled() ? 0.0f : 1.0f;
	}
	else if(s_TabAnimT < 1.0f)
	{
		if(BCUiAnimations::SettingsUiAnimationEnabled())
			s_TabAnimT = std::min(1.0f, s_TabAnimT + Dt / 0.24f);
		else
			s_TabAnimT = 1.0f;
	}

	auto BoxSlideOffset = [&](int BoxIdx) -> float {
		if(!BCUiAnimations::SettingsUiAnimationEnabled() || s_TabAnimT >= 1.0f)
			return 0.0f;
		const float Delay = BoxIdx * 0.10f;
		const float LocalT = BCUiAnimations::Clamp01((s_TabAnimT - Delay) / std::max(0.25f, 1.0f - Delay));
		return (1.0f - BCUiAnimations::EaseOutCubic(LocalT)) * 12.0f;
	};

	if(!BestClientUiTheme::IsNewTabOption())
	{
		CUIRect TabBar;
		MainView.HSplitTop(26.0f, &TabBar, &MainView);
		static CButtonContainer s_aJcTabs[4];
		static const char *s_apJcTabNames[4] = {"Visuals", "Gameplay", "Others", "Config"};
		const float TabW = (TabBar.w - 12.0f) / 4.0f;
		const float TabBarLeft = TabBar.x;
		const float TabBarBottom = TabBar.y + TabBar.h;
		CUIRect TabCursor = TabBar;
		for(int i = 0; i < 4; i++)
		{
			CUIRect Btn;
			TabCursor.VSplitLeft(TabW, &Btn, &TabCursor);
			if(i < 3)
				TabCursor.VSplitLeft(4.0f, nullptr, &TabCursor);
			const int Corners = i == 0 ? IGraphics::CORNER_L : (i == 3 ? IGraphics::CORNER_R : IGraphics::CORNER_NONE);
			if(DoButton_MenuTab(&s_aJcTabs[i], s_apJcTabNames[i], m_JustClientSettingsTab == i, &Btn, Corners, nullptr, nullptr, nullptr, nullptr, 4.0f))
				m_JustClientSettingsTab = i;
		}
		// Smooth animated underline indicator under active tab
		static float s_IndX = -1.0f;
		const float TargetIndX = m_JustClientSettingsTab * (TabW + 4.0f);
		if(s_IndX < 0.0f || !BCUiAnimations::SettingsUiAnimationEnabled())
			s_IndX = TargetIndX;
		else
			s_IndX += (TargetIndX - s_IndX) * std::min(1.0f, Dt * 16.0f);
		CUIRect Ind = {TabBarLeft + s_IndX + 6.0f, TabBarBottom - 2.0f, TabW - 12.0f, 2.0f};
		Ind.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.72f), IGraphics::CORNER_ALL, 1.0f);
		MainView.HSplitTop(10.0f, nullptr, &MainView);
	}

	// Native DDNet/BestClient region box helper (clean rounded translucent block, zero extra chrome)
	auto DrawRegionBox = [&](const CUIRect &OuterRect, const char *pTitle, CUIRect &OutContent) {
		BestClientUiTheme::DrawUiBlock(&OuterRect, IGraphics::CORNER_ALL, 10.0f);
		OutContent = OuterRect;
		OutContent.Margin(BlockPadding * 0.5f + 2.0f, &OutContent);
		CUIRect TitleRect;
		OutContent.HSplitTop(HeadlineHeight, &TitleRect, &OutContent);
		Ui()->DoLabel(&TitleRect, pTitle, HeadlineFontSize, TEXTALIGN_ML);
		OutContent.HSplitTop(MarginSmall, nullptr, &OutContent);
	};

	auto RowsH = [&](int Count) -> float {
		if(Count <= 0)
			return 0.0f;
		return Count * LineSize + (Count - 1) * MarginSmall;
	};

	auto BoxOuterH = [&](float InnerContentH) -> float {
		return (BlockPadding * 0.5f + 2.0f) * 2.0f + HeadlineHeight + MarginSmall + InnerContentH;
	};

	// Tab 3 (Config) shows all JustClient config variables (TClient Configs style, DDNet default theme)
	if(m_JustClientSettingsTab == 3)
	{
		struct SIntStage
		{
			int m_Value;
		};
		struct SStrStage
		{
			std::string m_Value;
		};
		struct SColStage
		{
			unsigned m_Value;
		};
		static std::unordered_map<const SConfigVariable *, SIntStage> s_StagedInts;
		static std::unordered_map<const SConfigVariable *, SStrStage> s_StagedStrs;
		static std::unordered_map<const SConfigVariable *, SColStage> s_StagedCols;

		struct SIntState
		{
			CLineInputNumber m_Input;
			int m_LastValue = 0;
			bool m_Inited = false;
		};
		struct SStrState
		{
			CLineInputBuffered<512> m_Input;
			bool m_Inited = false;
		};
		struct SColState
		{
			unsigned m_LastValue = 0;
			unsigned m_Working = 0;
			bool m_Inited = false;
		};
		static std::unordered_map<const SConfigVariable *, SIntState> s_IntInputs;
		static std::unordered_map<const SConfigVariable *, SStrState> s_StrInputs;
		static std::unordered_map<const SConfigVariable *, SColState> s_ColInputs;

		auto ClearStagedAndCaches = [&]() {
			s_StagedInts.clear();
			s_StagedStrs.clear();
			s_StagedCols.clear();
			s_IntInputs.clear();
			s_StrInputs.clear();
			s_ColInputs.clear();
		};

		static CLineInputBuffered<128> s_SearchInput;
		static bool s_CompactList = false;
		static bool s_OnlyModified = false;

		constexpr float FontSize = 12.0f;
		constexpr float EditBoxFontSize = 12.0f;
		constexpr float ColorPickerLineSize = 25.0f;
		constexpr float ColorPickerLabelSize = 13.0f;
		constexpr float MarginExtraSmall = 2.0f;

		// Collect all JustClient config variables up-front so Reset All & count are always accurate
		std::vector<const SConfigVariable *> vAllJcVars;
		vAllJcVars.reserve(64);
		auto Collector = [](const SConfigVariable *pVar, void *pUserData) {
			if(pVar->m_ConfigDomain == ConfigDomain::JUSTCLIENT)
				static_cast<std::vector<const SConfigVariable *> *>(pUserData)->push_back(pVar);
		};
		ConfigManager()->PossibleConfigVariables("", CFGFLAG_CLIENT, Collector, &vAllJcVars);
		std::sort(vAllJcVars.begin(), vAllJcVars.end(), [](const SConfigVariable *pA, const SConfigVariable *pB) {
			return str_comp(pA->m_pScriptName, pB->m_pScriptName) < 0;
		});

		auto IsEffectiveDefaultVar = [&](const SConfigVariable *pVar) -> bool {
			if(pVar->m_Type == SConfigVariable::VAR_INT)
			{
				const auto *pInt = static_cast<const SIntConfigVariable *>(pVar);
				const auto It = s_StagedInts.find(pVar);
				const int Value = It != s_StagedInts.end() ? It->second.m_Value : *pInt->m_pVariable;
				return Value == pInt->m_Default;
			}
			if(pVar->m_Type == SConfigVariable::VAR_STRING)
			{
				const auto *pStr = static_cast<const SStringConfigVariable *>(pVar);
				const auto It = s_StagedStrs.find(pVar);
				const char *pValue = It != s_StagedStrs.end() ? It->second.m_Value.c_str() : pStr->m_pStr;
				return str_comp(pValue, pStr->m_pDefault) == 0;
			}
			if(pVar->m_Type == SConfigVariable::VAR_COLOR)
			{
				const auto *pCol = static_cast<const SColorConfigVariable *>(pVar);
				const auto It = s_StagedCols.find(pVar);
				const unsigned Value = It != s_StagedCols.end() ? It->second.m_Value : *pCol->m_pVariable;
				return Value == pCol->m_Default;
			}
			return true;
		};

		CUIRect ApplyBar, TopBar, ListArea;
		MainView.VSplitRight(5.0f, &MainView, nullptr);
		MainView.VSplitLeft(5.0f, nullptr, &MainView);
		MainView.HSplitTop(LineSize + MarginSmall, &ApplyBar, &MainView);
		MainView.HSplitTop(LineSize + MarginSmall, &TopBar, &ListArea);
		ListArea.HSplitTop(MarginSmall, nullptr, &ListArea);

		const size_t ChangesCount = s_StagedInts.size() + s_StagedStrs.size() + s_StagedCols.size();
		{
			CUIRect LeftHalf, RightHalf;
			ApplyBar.VSplitMid(&LeftHalf, &RightHalf, 0.0f);

			CUIRect Row = LeftHalf;
			Row.h = LineSize;
			Row.y = ApplyBar.y + (ApplyBar.h - LineSize) / 2.0f;

			const float BtnWidth = 110.0f;
			CUIRect ApplyBtn, ClearBtn, Counter;
			Row.VSplitLeft(BtnWidth, &ApplyBtn, &Row);
			Row.VSplitLeft(MarginSmall, nullptr, &Row);
			Row.VSplitLeft(BtnWidth, &ClearBtn, &Row);
			Row.VSplitLeft(MarginSmall, nullptr, &Counter);

			static CButtonContainer s_ApplyBtn, s_ClearBtn, s_ResetAllBtn;
			const int DisabledStyle = ChangesCount > 0 ? 0 : -1;
			if(DoButton_Menu(&s_ApplyBtn, Localize("Apply Changes"), DisabledStyle, &ApplyBtn) && ChangesCount > 0)
			{
				for(const auto &It : s_StagedInts)
				{
					char aCmd[256];
					str_format(aCmd, sizeof(aCmd), "%s %d", It.first->m_pScriptName, It.second.m_Value);
					Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
				}
				for(const auto &It : s_StagedStrs)
				{
					char aEsc[1024];
					aEsc[0] = '\0';
					char *pDst = aEsc;
					str_escape(&pDst, It.second.m_Value.c_str(), aEsc + sizeof(aEsc));
					char aCmd[1200];
					str_format(aCmd, sizeof(aCmd), "%s \"%s\"", It.first->m_pScriptName, aEsc);
					Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
				}
				for(const auto &It : s_StagedCols)
				{
					char aCmd[256];
					str_format(aCmd, sizeof(aCmd), "%s %u", It.first->m_pScriptName, It.second.m_Value);
					Console()->ExecuteLine(aCmd, IConsole::CLIENT_ID_UNSPECIFIED);
				}
				ClearStagedAndCaches();
			}
			if(DoButton_Menu(&s_ClearBtn, Localize("Clear Changes"), DisabledStyle, &ClearBtn) && ChangesCount > 0)
			{
				ClearStagedAndCaches();
			}

			char aBuf[64];
			str_format(aBuf, sizeof(aBuf), Localize("Changes: %d"), (int)ChangesCount);
			Ui()->DoLabel(&Counter, aBuf, FontSize, TEXTALIGN_ML);

			CUIRect RightRow = RightHalf;
			RightRow.h = LineSize;
			RightRow.y = ApplyBar.y + (ApplyBar.h - LineSize) / 2.0f;
			RightRow.VSplitLeft(16.0f, nullptr, &RightRow);
			CUIRect CompactRect, ModRect, ResetAllRect;
			RightRow.VSplitRight(96.0f, &RightRow, &ResetAllRect);
			RightRow.VSplitRight(MarginSmall, &RightRow, nullptr);
			RightRow.VSplitMid(&CompactRect, &ModRect, MarginSmall);

			static CButtonContainer s_CompactCb, s_ModCb;
			if(DoButton_CheckBox(&s_CompactCb, Localize("Compact List"), s_CompactList, &CompactRect))
				s_CompactList = !s_CompactList;
			if(DoButton_CheckBox(&s_ModCb, Localize("Only modified"), s_OnlyModified, &ModRect))
				s_OnlyModified = !s_OnlyModified;

			bool AnyNonDefault = false;
			for(const SConfigVariable *pVar : vAllJcVars)
			{
				if(!IsEffectiveDefaultVar(pVar))
				{
					AnyNonDefault = true;
					break;
				}
			}
			if(DoButton_Menu(&s_ResetAllBtn, Localize("Reset All"), AnyNonDefault ? 0 : -1, &ResetAllRect) && AnyNonDefault)
			{
				for(const SConfigVariable *pVar : vAllJcVars)
				{
					if(pVar->m_Type == SConfigVariable::VAR_INT)
					{
						const auto *pInt = static_cast<const SIntConfigVariable *>(pVar);
						if(*pInt->m_pVariable != pInt->m_Default)
							s_StagedInts[pVar] = {pInt->m_Default};
						else
							s_StagedInts.erase(pVar);
					}
					else if(pVar->m_Type == SConfigVariable::VAR_STRING)
					{
						const auto *pStr = static_cast<const SStringConfigVariable *>(pVar);
						if(str_comp(pStr->m_pStr, pStr->m_pDefault) != 0)
							s_StagedStrs[pVar] = {std::string(pStr->m_pDefault)};
						else
							s_StagedStrs.erase(pVar);
					}
					else if(pVar->m_Type == SConfigVariable::VAR_COLOR)
					{
						const auto *pCol = static_cast<const SColorConfigVariable *>(pVar);
						if(*pCol->m_pVariable != pCol->m_Default)
							s_StagedCols[pVar] = {pCol->m_Default};
						else
							s_StagedCols.erase(pVar);
					}
				}
			}
		}

		// Filter list by search & modified state
		const char *pSearch = s_SearchInput.GetString();
		std::vector<const SConfigVariable *> vpFiltered;
		vpFiltered.reserve(vAllJcVars.size());
		for(const SConfigVariable *pVar : vAllJcVars)
		{
			if(s_OnlyModified && IsEffectiveDefaultVar(pVar))
				continue;
			if(pSearch && pSearch[0])
			{
				const char *pName = pVar->m_pScriptName ? pVar->m_pScriptName : "";
				const char *pHelp = pVar->m_pHelp ? pVar->m_pHelp : "";
				if(!str_find_nocase(pName, pSearch) && !str_find_nocase(pHelp, pSearch))
					continue;
			}
			vpFiltered.push_back(pVar);
		}

		{
			CUIRect SearchRow = TopBar;
			SearchRow.h = LineSize;
			SearchRow.y = TopBar.y + (TopBar.h - LineSize) / 2.0f;

			CUIRect SearchLabel, SearchEdit, CountLabel;
			SearchRow.VSplitRight(120.0f, &SearchRow, &CountLabel);
			SearchRow.VSplitLeft(56.0f, &SearchLabel, &SearchEdit);
			Ui()->DoLabel(&SearchLabel, Localize("Search"), FontSize, TEXTALIGN_ML);
			Ui()->DoClearableEditBox(&s_SearchInput, &SearchEdit, EditBoxFontSize);

			char aCount[48];
			str_format(aCount, sizeof(aCount), "%d / %d", (int)vpFiltered.size(), (int)vAllJcVars.size());
			SLabelProperties CountProps;
			CountProps.SetColor(ColorRGBA(0.75f, 0.75f, 0.75f, 1.0f));
			Ui()->DoLabel(&CountLabel, aCount, 11.0f, TEXTALIGN_MR, CountProps);
		}

		static CScrollRegion s_JcConfigScroll;
		CScrollRegionParams ScrollParams;
		ScrollParams.m_ScrollUnit = 60.0f;
		ScrollParams.m_ForceShowScrollbar = true;
		s_JcConfigScroll.Begin(&ListArea, &ScrollParams);

		ListArea.VSplitRight(5.0f, &ListArea, nullptr);
		CUIRect Content = ListArea;

		{
			CUIRect Header;
			Content.HSplitTop(22.0f, &Header, &Content);
			if(s_JcConfigScroll.AddRect(Header))
				Ui()->DoLabel(&Header, "JustClient", 16.0f, TEXTALIGN_ML);
			Content.HSplitTop(MarginSmall, nullptr, &Content);
		}

		for(const SConfigVariable *pVar : vpFiltered)
		{
			CUIRect RowItem;
			const float RowHeight = s_CompactList ? (std::max(LineSize, ColorPickerLineSize) + 5.0f) : 52.0f;
			Content.HSplitTop(RowHeight, &RowItem, &Content);
			Content.HSplitTop(MarginExtraSmall, nullptr, &Content);
			if(!s_JcConfigScroll.AddRect(RowItem))
				continue;

			const bool Modified = !IsEffectiveDefaultVar(pVar);
			const ColorRGBA BgModified = ColorRGBA(1.0f, 0.8f, 0.0f, 0.15f);
			const ColorRGBA BgNormal = ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f);
			RowItem.Draw(Modified ? BgModified : BgNormal, IGraphics::CORNER_ALL, 6.0f);

			CUIRect RowContent;
			RowItem.Margin(5.0f, &RowContent);

			CUIRect TopLine, Below;
			if(s_CompactList)
			{
				const float UsedHeight = (pVar->m_Type == SConfigVariable::VAR_COLOR) ? ColorPickerLineSize : LineSize;
				TopLine = RowContent;
				TopLine.h = UsedHeight;
				TopLine.y = round_to_int(RowContent.y + (RowContent.h - UsedHeight) / 2.0f);
				Below = RowContent;
			}
			else
			{
				RowContent.HSplitTop(LineSize, &TopLine, &Below);
			}

			CUIRect NameLine, Right;
			TopLine.VSplitRight(290.0f, &NameLine, &Right);
			NameLine.VSplitLeft(8.0f, nullptr, &NameLine);
			SLabelProperties NameProps;
			NameProps.m_MaxWidth = NameLine.w;
			NameProps.m_EllipsisAtEnd = true;
			Ui()->DoLabel(&NameLine, pVar->m_pScriptName, FontSize, TEXTALIGN_ML, NameProps);

			CUIRect Controls, ResetRect;
			Right.VSplitRight(96.0f, &Controls, &ResetRect);
			Controls.h = LineSize;
			Controls.y = TopLine.y + (TopLine.h - LineSize) / 2.0f;
			ResetRect.h = LineSize;
			ResetRect.y = Controls.y;
			Controls.VSplitRight(MarginSmall, &Controls, nullptr);

			if(!s_CompactList)
			{
				CUIRect Help;
				Below.HSplitTop(2.0f, nullptr, &Below);
				Help = Below;
				Help.VSplitLeft(8.0f, nullptr, &Help);
				SLabelProperties HelpProps;
				HelpProps.SetColor(ColorRGBA(0.78f, 0.78f, 0.78f, 1.0f));
				HelpProps.m_MaxWidth = Help.w;
				HelpProps.m_EllipsisAtEnd = true;
				Ui()->DoLabel(&Help, pVar->m_pHelp ? pVar->m_pHelp : "", 10.5f, TEXTALIGN_ML, HelpProps);
			}

			static std::unordered_map<const SConfigVariable *, CButtonContainer> s_ResetBtns;
			if(Modified && pVar->m_Type != SConfigVariable::VAR_COLOR)
			{
				CButtonContainer &ResetBtn = s_ResetBtns[pVar];
				if(DoButton_Menu(&ResetBtn, Localize("Reset"), 0, &ResetRect))
				{
					if(pVar->m_Type == SConfigVariable::VAR_INT)
					{
						const auto *pInt = static_cast<const SIntConfigVariable *>(pVar);
						if(*pInt->m_pVariable == pInt->m_Default)
							s_StagedInts.erase(pVar);
						else
							s_StagedInts[pVar] = {pInt->m_Default};
					}
					else if(pVar->m_Type == SConfigVariable::VAR_STRING)
					{
						const auto *pStr = static_cast<const SStringConfigVariable *>(pVar);
						if(str_comp(pStr->m_pStr, pStr->m_pDefault) == 0)
							s_StagedStrs.erase(pVar);
						else
							s_StagedStrs[pVar] = {std::string(pStr->m_pDefault)};
					}
				}
			}

			if(pVar->m_Type == SConfigVariable::VAR_INT)
			{
				const auto *pInt = static_cast<const SIntConfigVariable *>(pVar);
				if(pInt->m_Min == 0 && pInt->m_Max == 1)
				{
					const int Effective = s_StagedInts.contains(pVar) ? s_StagedInts[pVar].m_Value : *pInt->m_pVariable;
					if(DoButton_CheckBox(pVar, "", Effective, &Controls))
					{
						const int NewVal = Effective ? 0 : 1;
						if(NewVal == *pInt->m_pVariable)
							s_StagedInts.erase(pVar);
						else
							s_StagedInts[pVar] = {NewVal};
					}
				}
				else
				{
					SIntState &State = s_IntInputs[pVar];
					const int Effective = s_StagedInts.contains(pVar) ? s_StagedInts[pVar].m_Value : *pInt->m_pVariable;
					if(!State.m_Inited)
					{
						State.m_Input.SetInteger(Effective);
						State.m_LastValue = Effective;
						State.m_Inited = true;
					}
					else if(!State.m_Input.IsActive() && State.m_LastValue != Effective)
					{
						State.m_Input.SetInteger(Effective);
						State.m_LastValue = Effective;
					}

					CUIRect InputBox, RangeLabel;
					Controls.VSplitLeft(68.0f, &InputBox, &RangeLabel);
					if(Ui()->DoEditBox(&State.m_Input, &InputBox, EditBoxFontSize))
					{
						const int NewVal = State.m_Input.GetInteger();
						bool InRange = true;
						if(pInt->m_Min != pInt->m_Max)
						{
							if(NewVal < pInt->m_Min)
								InRange = false;
							if(pInt->m_Max != 0 && NewVal > pInt->m_Max)
								InRange = false;
						}
						if(InRange && NewVal != State.m_LastValue)
						{
							if(NewVal == *pInt->m_pVariable)
								s_StagedInts.erase(pVar);
							else
								s_StagedInts[pVar] = {NewVal};
							State.m_LastValue = NewVal;
						}
					}
					if(pInt->m_Min != pInt->m_Max)
					{
						RangeLabel.VSplitLeft(6.0f, nullptr, &RangeLabel);
						char aRange[32];
						str_format(aRange, sizeof(aRange), "(%d..%d)", pInt->m_Min, pInt->m_Max);
						SLabelProperties RangeProps;
						RangeProps.SetColor(ColorRGBA(0.65f, 0.65f, 0.65f, 1.0f));
						Ui()->DoLabel(&RangeLabel, aRange, 10.0f, TEXTALIGN_ML, RangeProps);
					}
				}
			}
			else if(pVar->m_Type == SConfigVariable::VAR_STRING)
			{
				const auto *pStr = static_cast<const SStringConfigVariable *>(pVar);
				SStrState &State = s_StrInputs[pVar];
				const char *pEffective = s_StagedStrs.contains(pVar) ? s_StagedStrs[pVar].m_Value.c_str() : pStr->m_pStr;
				if(!State.m_Inited)
				{
					State.m_Input.Set(pEffective);
					State.m_Inited = true;
				}
				else if(!State.m_Input.IsActive() && str_comp(State.m_Input.GetString(), pEffective) != 0)
				{
					State.m_Input.Set(pEffective);
				}

				if(Ui()->DoEditBox(&State.m_Input, &Controls, EditBoxFontSize))
				{
					const char *pNewVal = State.m_Input.GetString();
					if(str_comp(pNewVal, pStr->m_pStr) == 0)
						s_StagedStrs.erase(pVar);
					else
						s_StagedStrs[pVar] = {std::string(pNewVal)};
				}
			}
			else if(pVar->m_Type == SConfigVariable::VAR_COLOR)
			{
				const auto *pCol = static_cast<const SColorConfigVariable *>(pVar);
				CUIRect ColorRect;
				ColorRect.x = Controls.x;
				ColorRect.h = ColorPickerLineSize;
				ColorRect.y = TopLine.y + (TopLine.h - ColorPickerLineSize) / 2.0f;
				ColorRect.w = ColorPickerLineSize + 8.0f + 60.0f;
				const ColorRGBA DefaultColor = color_cast<ColorRGBA>(ColorHSLA(pCol->m_Default, true).UnclampLighting(pCol->m_DarkestLighting));
				static std::unordered_map<const SConfigVariable *, CButtonContainer> s_ColorResetIds;
				CButtonContainer &ResetId = s_ColorResetIds[pVar];

				SColState &ColState = s_ColInputs[pVar];
				const unsigned Effective = s_StagedCols.contains(pVar) ? s_StagedCols[pVar].m_Value : *pCol->m_pVariable;
				if(!ColState.m_Inited)
				{
					ColState.m_Working = Effective;
					ColState.m_LastValue = Effective;
					ColState.m_Inited = true;
				}
				else
				{
					const bool EditingThis = Ui()->IsPopupOpen(&m_ColorPickerPopupContext) && m_ColorPickerPopupContext.m_pHslaColor == &ColState.m_Working;
					if(!EditingThis && ColState.m_Working != Effective)
					{
						ColState.m_Working = Effective;
						ColState.m_LastValue = Effective;
					}
				}

				DoLine_ColorPicker(&ResetId, ColorPickerLineSize, ColorPickerLabelSize, 0.0f, &ColorRect, "", &ColState.m_Working, DefaultColor, false, nullptr, pCol->m_Alpha);
				if(ColState.m_Working != Effective)
				{
					if(ColState.m_Working == *pCol->m_pVariable)
						s_StagedCols.erase(pVar);
					else
						s_StagedCols[pVar] = {ColState.m_Working};
					ColState.m_LastValue = ColState.m_Working;
				}
			}
		}

		CUIRect EndPad{Content.x, Content.y, Content.w, 6.0f};
		s_JcConfigScroll.AddRect(EndPad);
		s_JcConfigScroll.End();
		return;
	}

	// Tab 2 (Others): Native region boxes + smooth reveal animations (no nested CScrollRegion around CListBox!)
	if(m_JustClientSettingsTab == 2)
	{
		static bool s_ClipsInit = false;
		if(!s_ClipsInit)
		{
			s_ClipsInit = true;
			GameClient()->m_JustClient.RefreshClipList();
		}

		MainView.VSplitRight(5.0f, &MainView, nullptr);
		MainView.VSplitLeft(5.0f, nullptr, &MainView);

		CUIRect LeftView, RightView;
		MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);

		// Left Top Region Box: Audio Mixer (5 channel sliders smoothly reveal when enabled)
		static float s_MixerPhase = 1.0f;
		const float MixerSubH = BCUiAnimations::ModuleReveal(s_MixerPhase, g_Config.m_JcSndMixer != 0, 5.0f * (LineSize + MarginSmall), Dt);
		const float MixerBoxH = BoxOuterH(RowsH(1) + MixerSubH);
		CUIRect MixerBox, ClipsBox;
		LeftView.HSplitTop(MixerBoxH, &MixerBox, &ClipsBox);
		ClipsBox.HSplitTop(BlockGap, nullptr, &ClipsBox);
		{
			CUIRect DrawBox = MixerBox;
			DrawBox.y += BoxSlideOffset(0);
			CUIRect Body;
			DrawRegionBox(DrawBox, "Audio Mixer", Body);
			const float BodyBottom = Body.y + Body.h + 2.0f;

			CUIRect Row;
			Body.HSplitTop(LineSize, &Row, &Body);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_JcSndMixer, "Enable Audio Mixer", &g_Config.m_JcSndMixer, &Row, LineSize);

			auto NextMixerRow = [&](CUIRect &OutRow) -> bool {
				Body.HSplitTop(MarginSmall, nullptr, &Body);
				Body.HSplitTop(LineSize, &OutRow, &Body);
				return MixerSubH > 4.0f && (OutRow.y + OutRow.h <= BodyBottom);
			};

			if(NextMixerRow(Row))
				Ui()->DoScrollbarOption(&g_Config.m_JcSndVolOwnHook, &g_Config.m_JcSndVolOwnHook, &Row, "Own Hook", 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
			if(NextMixerRow(Row))
				Ui()->DoScrollbarOption(&g_Config.m_JcSndVolOwnHammer, &g_Config.m_JcSndVolOwnHammer, &Row, "Own Hammer & Weapons", 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
			if(NextMixerRow(Row))
				Ui()->DoScrollbarOption(&g_Config.m_JcSndVolFreeze, &g_Config.m_JcSndVolFreeze, &Row, "Freeze & Pain", 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
			if(NextMixerRow(Row))
				Ui()->DoScrollbarOption(&g_Config.m_JcSndVolOthers, &g_Config.m_JcSndVolOthers, &Row, "Other Players", 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
			if(NextMixerRow(Row))
				Ui()->DoScrollbarOption(&g_Config.m_JcSndVolChat, &g_Config.m_JcSndVolChat, &Row, "Chat & Mentions", 0, 100, &CUi::ms_LinearScrollbarScale, 0u, "%");
		}

		// Left Bottom Region Box: Instant Clips + Saved Clips list
		{
			static float s_ClipsSubPhase = 1.0f;
			const float ClipsSubH = BCUiAnimations::ModuleReveal(s_ClipsSubPhase, g_Config.m_ClReplays != 0, 2.0f * (LineSize + MarginSmall), Dt);

			CUIRect DrawBox = ClipsBox;
			DrawBox.y += BoxSlideOffset(1);
			CUIRect Body;
			DrawRegionBox(DrawBox, "Instant Clips", Body);

			CUIRect Row, ColA, ColB;
			Body.HSplitTop(LineSize, &Row, &Body);
			Row.VSplitMid(&ColA, &ColB, MarginSmall);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_ClReplays, "Replay Buffer", &g_Config.m_ClReplays, &ColA, LineSize);
			if(g_Config.m_ClReplays)
				DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_JcClipThumbnails, "Thumbnails", &g_Config.m_JcClipThumbnails, &ColB, LineSize);

			if(ClipsSubH > 4.0f)
			{
				CUIRect SubArea;
				Body.HSplitTop(ClipsSubH, &SubArea, &Body);
				const float SubBottom = SubArea.y + SubArea.h + 2.0f;
				SubArea.HSplitTop(MarginSmall, nullptr, &SubArea);
				SubArea.HSplitTop(LineSize, &Row, &SubArea);
				if(Row.y + Row.h <= SubBottom)
				{
					Row.VSplitMid(&ColA, &ColB, MarginSmall);
					Ui()->DoScrollbarOption(&g_Config.m_JcClipDuration, &g_Config.m_JcClipDuration, &ColA, "Clip", 5, 120, &CUi::ms_LinearScrollbarScale, 0u, " s");
					Ui()->DoScrollbarOption(&g_Config.m_JcClipGifSeconds, &g_Config.m_JcClipGifSeconds, &ColB, "GIF", 3, 15, &CUi::ms_LinearScrollbarScale, 0u, " s");
				}
				SubArea.HSplitTop(MarginSmall, nullptr, &SubArea);
				SubArea.HSplitTop(LineSize, &Row, &SubArea);
				if(Row.y + Row.h <= SubBottom)
				{
					CUIRect BtnSave, BtnGif, BtnFolder, BtnRefresh;
					const float W4 = (Row.w - 3.0f * MarginSmall) / 4.0f;
					Row.VSplitLeft(W4, &BtnSave, &Row);
					Row.VSplitLeft(MarginSmall, nullptr, &Row);
					Row.VSplitLeft(W4, &BtnGif, &Row);
					Row.VSplitLeft(MarginSmall, nullptr, &Row);
					Row.VSplitLeft(W4, &BtnFolder, &Row);
					Row.VSplitLeft(MarginSmall, nullptr, &BtnRefresh);
					static CButtonContainer s_SaveClipBtn, s_SaveGifBtn, s_OpenFolderBtn, s_RefreshClipsBtn;
					if(DoButton_Menu(&s_SaveClipBtn, "Save Clip", 0, &BtnSave))
						GameClient()->m_JustClient.SaveClip(false);
					if(DoButton_Menu(&s_SaveGifBtn, "Save GIF", 0, &BtnGif))
						GameClient()->m_JustClient.SaveClip(true);
					if(DoButton_Menu(&s_OpenFolderBtn, "Folder", 0, &BtnFolder))
						GameClient()->m_JustClient.OpenClipsFolder();
					if(DoButton_Menu(&s_RefreshClipsBtn, Localize("Refresh"), 0, &BtnRefresh))
						GameClient()->m_JustClient.RefreshClipList();
				}
			}

			Body.HSplitTop(MarginSmall, nullptr, &Body);
			const auto &vClips = GameClient()->m_JustClient.Clips();
			static CListBox s_ClipsListBox;
			static int s_SelectedClip = 0;
			if(!vClips.empty())
				s_SelectedClip = std::clamp(s_SelectedClip, 0, (int)vClips.size() - 1);
			else
				s_SelectedClip = -1;

			CUIRect ListRect, PlayRow;
			Body.HSplitBottom(LineSize, &ListRect, &PlayRow);
			ListRect.HSplitBottom(MarginSmall, &ListRect, nullptr);

			int HoveredClip = -1;
			s_ClipsListBox.SetActive(!Ui()->IsPopupOpen());
			s_ClipsListBox.DoStart(20.0f, (int)vClips.size(), 1, 3, s_SelectedClip, &ListRect, true);
			for(size_t i = 0; i < vClips.size(); i++)
			{
				const CListboxItem Item = s_ClipsListBox.DoNextItem(reinterpret_cast<const void *>(static_cast<uintptr_t>(0x7C2000 + i)), (int)i == s_SelectedClip);
				if(!Item.m_Visible)
					continue;
				if(Ui()->MouseInside(&Item.m_Rect))
					HoveredClip = (int)i;
				CUIRect LabelRect = Item.m_Rect;
				LabelRect.VSplitLeft(5.0f, nullptr, &LabelRect);
				Ui()->DoLabel(&LabelRect, vClips[i].m_Name.c_str(), 11.5f, TEXTALIGN_ML);
			}
			const int NewSel = s_ClipsListBox.DoEnd();
			if(NewSel >= 0 && NewSel < (int)vClips.size())
				s_SelectedClip = NewSel;

			static CButtonContainer s_PlaySelectedClipBtn;
			const bool PlayRequested = s_ClipsListBox.WasItemActivated() || DoButton_Menu(&s_PlaySelectedClipBtn, Localize("Play"), 0, &PlayRow);
			if(PlayRequested && s_SelectedClip >= 0 && s_SelectedClip < (int)vClips.size())
			{
				Client()->DemoPlayer_Play(vClips[s_SelectedClip].m_DemoRelPath.c_str(), IStorage::TYPE_SAVE);
			}

			if(HoveredClip >= 0)
			{
				IGraphics::CTextureHandle Thumb = GameClient()->m_JustClient.GetClipThumbnail((size_t)HoveredClip);
				if(Thumb.IsValid())
				{
					const CUIRect *pScreen = Ui()->Screen();
					const float PW = 192.0f;
					const float PH = 108.0f;
					CUIRect Preview = {std::min(Ui()->MouseX() + 14.0f, pScreen->w - PW - 10.0f), std::min(Ui()->MouseY() + 14.0f, pScreen->h - PH - 10.0f), PW, PH};
					BestClientUiTheme::DrawUiMainPanel(&Preview, CMenus::ms_ColorTabbarActive, false, IGraphics::CORNER_ALL, 5.0f);
					CUIRect ImgRect = Preview;
					ImgRect.Margin(4.0f, &ImgRect);
					Graphics()->TextureSet(Thumb);
					Graphics()->QuadsBegin();
					Graphics()->SetColor(1.0f, 1.0f, 1.0f, 1.0f);
					IGraphics::CQuadItem Quad(ImgRect.x, ImgRect.y, ImgRect.w, ImgRect.h);
					Graphics()->QuadsDrawTL(&Quad, 1);
					Graphics()->QuadsEnd();
				}
			}
		}

		// Right Top Region Box: Session Summary
		const float SessionBoxH = BoxOuterH(5.0f * 20.0f + MarginSmall + LineSize);
		CUIRect SessionBox, NotesBox;
		RightView.HSplitTop(SessionBoxH, &SessionBox, &NotesBox);
		NotesBox.HSplitTop(BlockGap, nullptr, &NotesBox);
		{
			CUIRect DrawBox = SessionBox;
			DrawBox.y += BoxSlideOffset(2);
			CUIRect Body, Row;
			DrawRegionBox(DrawBox, "Session Summary", Body);

			const auto &Stats = GameClient()->m_JustClient.SessionStats();
			const int TotalSec = (int)Stats.m_PlayTimeSec;
			auto AddStat = [&](const char *pKey, const char *pVal) {
				Body.HSplitTop(18.0f, &Row, &Body);
				CUIRect K, V;
				Row.VSplitMid(&K, &V);
				SLabelProperties KeyProps;
				KeyProps.SetColor(ColorRGBA(0.80f, 0.80f, 0.80f, 1.0f));
				Ui()->DoLabel(&K, pKey, 12.0f, TEXTALIGN_ML, KeyProps);
				Ui()->DoLabel(&V, pVal, 12.0f, TEXTALIGN_MR);
				Body.HSplitTop(2.0f, nullptr, &Body);
			};

			char aVal[64];
			str_format(aVal, sizeof(aVal), "%dh %02dm %02ds", TotalSec / 3600, (TotalSec / 60) % 60, TotalSec % 60);
			AddStat("Playtime", aVal);
			str_format(aVal, sizeof(aVal), "%d / %d", Stats.m_Finishes, Stats.m_MapsPlayed);
			AddStat("Finishes / Maps", aVal);
			str_format(aVal, sizeof(aVal), "%d / %d", Stats.m_Freezes, Stats.m_Unfreezes);
			AddStat("Freezes / Unfreezes", aVal);
			str_format(aVal, sizeof(aVal), "%.1f t/s", Stats.m_MaxSpeedTilesPerSec);
			AddStat("Max Speed", aVal);
			str_format(aVal, sizeof(aVal), "%.0f ms", Stats.m_AvgPingMs);
			AddStat("Average Ping", aVal);

			Body.HSplitTop(MarginSmall - 2.0f, nullptr, &Body);
			Body.HSplitTop(LineSize, &Row, &Body);
			static CButtonContainer s_ResetStatsBtn;
			if(DoButton_Menu(&s_ResetStatsBtn, Localize("Reset"), 0, &Row))
				GameClient()->m_JustClient.ResetSessionStats();
		}

		// Right Bottom Region Box: Player Notes
		{
			const auto &NotesMap = GameClient()->m_JustClient.PlayerNotes();
			CUIRect DrawBox = NotesBox;
			DrawBox.y += BoxSlideOffset(3);
			CUIRect Body, Row, Lbl, Edit;
			DrawRegionBox(DrawBox, "Player Notes", Body);

			static CLineInputBuffered<32> s_NoteNameInput;
			static CLineInputBuffered<128> s_NoteTextInput;
			Body.HSplitTop(LineSize, &Row, &Body);
			Row.VSplitLeft(56.0f, &Lbl, &Edit);
			Ui()->DoLabel(&Lbl, Localize("Name:"), 12.0f, TEXTALIGN_ML);
			Ui()->DoEditBox(&s_NoteNameInput, &Edit, 12.0f);

			Body.HSplitTop(MarginSmall, nullptr, &Body);
			Body.HSplitTop(LineSize, &Row, &Body);
			Row.VSplitLeft(56.0f, &Lbl, &Edit);
			Ui()->DoLabel(&Lbl, "Note:", 12.0f, TEXTALIGN_ML);
			Ui()->DoEditBox(&s_NoteTextInput, &Edit, 12.0f);

			Body.HSplitTop(MarginSmall, nullptr, &Body);
			Body.HSplitTop(LineSize, &Row, &Body);
			static CButtonContainer s_SaveNoteBtn;
			if(DoButton_Menu(&s_SaveNoteBtn, Localize("Save"), 0, &Row))
			{
				if(!s_NoteNameInput.IsEmpty())
				{
					GameClient()->m_JustClient.SetPlayerNote(s_NoteNameInput.GetString(), s_NoteTextInput.GetString());
					s_NoteNameInput.Clear();
					s_NoteTextInput.Clear();
				}
			}

			std::vector<std::pair<std::string, std::string>> vNotes(NotesMap.begin(), NotesMap.end());
			std::sort(vNotes.begin(), vNotes.end(), [](const auto &A, const auto &B) { return A.first < B.first; });

			static CListBox s_NotesListBox;
			static int s_SelectedNote = 0;
			if(!vNotes.empty())
				s_SelectedNote = std::clamp(s_SelectedNote, 0, (int)vNotes.size() - 1);
			else
				s_SelectedNote = -1;

			CUIRect ListRect, RemoveRow;
			Body.HSplitTop(MarginSmall, nullptr, &Body);
			Body.HSplitBottom(LineSize, &ListRect, &RemoveRow);
			ListRect.HSplitBottom(MarginSmall, &ListRect, nullptr);

			s_NotesListBox.SetActive(!Ui()->IsPopupOpen());
			s_NotesListBox.DoStart(20.0f, (int)vNotes.size(), 1, 3, s_SelectedNote, &ListRect, true);
			for(size_t i = 0; i < vNotes.size(); i++)
			{
				const CListboxItem Item = s_NotesListBox.DoNextItem(reinterpret_cast<const void *>(static_cast<uintptr_t>(0x7C3000 + i)), (int)i == s_SelectedNote);
				if(!Item.m_Visible)
					continue;
				CUIRect LabelRect = Item.m_Rect;
				LabelRect.VSplitLeft(5.0f, nullptr, &LabelRect);
				char aLine[192];
				str_format(aLine, sizeof(aLine), "%s: %s", vNotes[i].first.c_str(), vNotes[i].second.c_str());
				Ui()->DoLabel(&LabelRect, aLine, 11.5f, TEXTALIGN_ML);
			}
			const int NewSel = s_NotesListBox.DoEnd();
			if(NewSel >= 0 && NewSel < (int)vNotes.size())
				s_SelectedNote = NewSel;

			static CButtonContainer s_RemoveNoteBtn;
			if(DoButton_Menu(&s_RemoveNoteBtn, Localize("Remove"), 0, &RemoveRow) && s_SelectedNote >= 0 && s_SelectedNote < (int)vNotes.size())
			{
				GameClient()->m_JustClient.RemovePlayerNote(vNotes[s_SelectedNote].first.c_str());
			}
		}
		return;
	}

	// Tabs 0 (Visuals) and 1 (Gameplay): Native DDNet/BestClient region boxes + smooth reveal & slide animations
	static CScrollRegion s_JcScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 54.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_JcScrollRegion.Begin(&MainView, &ScrollParams);
	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);

	CUIRect LeftCol, RightCol;
	MainView.VSplitMid(&LeftCol, &RightCol, MarginBetweenViews);
	const float StartY = LeftCol.y + 4.0f;
	LeftCol.y = StartY;
	RightCol.y = StartY;

	int BoxCounter = 0;
	auto BeginRegion = [&](CUIRect &Col, float InnerContentH, const char *pTitle, CUIRect &OutBody, float &OutBodyBottom) {
		const float H = BoxOuterH(InnerContentH);
		CUIRect BoxRect = {Col.x, Col.y + BoxSlideOffset(BoxCounter++), Col.w, H};
		Col.y += H + BlockGap;
		DrawRegionBox(BoxRect, pTitle, OutBody);
		OutBodyBottom = OutBody.y + OutBody.h + 2.0f;
	};

	auto NextRow = [&](CUIRect &Block, bool First, float BodyBottom, CUIRect &OutRow) -> bool {
		if(!First)
			Block.HSplitTop(MarginSmall, nullptr, &Block);
		Block.HSplitTop(LineSize, &OutRow, &Block);
		return (OutRow.y + OutRow.h <= BodyBottom);
	};

	auto AddCheck = [&](CUIRect &Block, bool First, float BodyBottom, const void *pId, const char *pLabel, int *pVal) {
		CUIRect Row;
		if(NextRow(Block, First, BodyBottom, Row))
			DoButton_CheckBoxAutoVMarginAndSet(pId, pLabel, pVal, &Row, LineSize);
	};

	auto AddSlider = [&](CUIRect &Block, bool First, float BodyBottom, const void *pId, int *pVal, const char *pLabel, int Min, int Max, const char *pSuffix = "") {
		CUIRect Row;
		if(NextRow(Block, First, BodyBottom, Row))
			Ui()->DoScrollbarOption(pId, pVal, &Row, pLabel, Min, Max, &CUi::ms_LinearScrollbarScale, 0u, pSuffix);
	};

	if(m_JustClientSettingsTab == 0)
	{
		// Visuals — Left Box 1: Speed-Pull Distortion (animated reveal)
		static float s_SpeedPullPhase = 1.0f;
		const float SpeedPullSubH = BCUiAnimations::ModuleReveal(s_SpeedPullPhase, g_Config.m_JcSpeedPullFx != 0, 2.0f * (LineSize + MarginSmall), Dt);
		CUIRect SpBody;
		float SpBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(1) + SpeedPullSubH, "Speed-Pull Distortion", SpBody, SpBottom);
		AddCheck(SpBody, true, SpBottom, &g_Config.m_JcSpeedPullFx, "Enable Speed-Pull Distortion", &g_Config.m_JcSpeedPullFx);
		if(SpeedPullSubH > 4.0f)
		{
			AddSlider(SpBody, false, SpBottom, &g_Config.m_JcSpeedPullStrength, &g_Config.m_JcSpeedPullStrength, "Stretch Strength", 20, 150, "%");
			AddCheck(SpBody, false, SpBottom, &g_Config.m_JcSpeedPullOthers, "Apply to Other Players", &g_Config.m_JcSpeedPullOthers);
		}

		// Visuals — Left Box 2: World & Impact Effects (Micro Shake slider smoothly reveals)
		static float s_ShakePhase = 0.0f;
		const float ShakeSubH = BCUiAnimations::ModuleReveal(s_ShakePhase, g_Config.m_JcMicroShake != 0, LineSize + MarginSmall, Dt);
		CUIRect FxBody;
		float FxBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(5) + ShakeSubH, "World & Impact Effects", FxBody, FxBottom);
		AddCheck(FxBody, true, FxBottom, &g_Config.m_JcShockwaveFx, "Shockwave & Ember Impact", &g_Config.m_JcShockwaveFx);
		AddCheck(FxBody, false, FxBottom, &g_Config.m_JcSurfaceFx, "Landing Dust & Wall Sparks", &g_Config.m_JcSurfaceFx);
		AddCheck(FxBody, false, FxBottom, &g_Config.m_JcPortalVortexFx, "Teleport & Finish Vortex", &g_Config.m_JcPortalVortexFx);
		AddCheck(FxBody, false, FxBottom, &g_Config.m_JcFreezeTrajectory, "Last Freeze Trajectory", &g_Config.m_JcFreezeTrajectory);
		AddCheck(FxBody, false, FxBottom, &g_Config.m_JcMicroShake, "Micro Camera Shake", &g_Config.m_JcMicroShake);
		if(ShakeSubH > 4.0f)
			AddSlider(FxBody, false, FxBottom, &g_Config.m_JcMicroShakeStrength, &g_Config.m_JcMicroShakeStrength, "Shake Strength", 10, 100, "%");

		// Visuals — Left Box 3: Freeze Heatmap (Opacity & Clear smoothly reveal)
		static float s_HeatmapPhase = 0.0f;
		const float HeatmapSubH = BCUiAnimations::ModuleReveal(s_HeatmapPhase, g_Config.m_JcFreezeHeatmap != 0, 2.0f * (LineSize + MarginSmall), Dt);
		CUIRect HmBody;
		float HmBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(1) + HeatmapSubH, "Freeze Heatmap", HmBody, HmBottom);
		{
			CUIRect Row;
			if(NextRow(HmBody, true, HmBottom, Row))
			{
				CUIRect BtnOff, BtnAlways, BtnPractice;
				const float SegW = (Row.w - 4.0f) / 3.0f;
				Row.VSplitLeft(SegW, &BtnOff, &Row);
				Row.VSplitLeft(2.0f, nullptr, &Row);
				Row.VSplitLeft(SegW, &BtnAlways, &Row);
				Row.VSplitLeft(2.0f, nullptr, &BtnPractice);
				static CButtonContainer s_HmOff, s_HmAlways, s_HmPractice;
				if(DoButton_Menu(&s_HmOff, "Off", g_Config.m_JcFreezeHeatmap == 0, &BtnOff, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
					g_Config.m_JcFreezeHeatmap = 0;
				if(DoButton_Menu(&s_HmAlways, "Always", g_Config.m_JcFreezeHeatmap == 1, &BtnAlways, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
					g_Config.m_JcFreezeHeatmap = 1;
				if(DoButton_Menu(&s_HmPractice, "Practice", g_Config.m_JcFreezeHeatmap == 2, &BtnPractice, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
					g_Config.m_JcFreezeHeatmap = 2;
				CUIRect FullRow = {BtnOff.x, BtnOff.y, BtnPractice.x + BtnPractice.w - BtnOff.x, BtnOff.h};
				BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcFreezeHeatmap, &FullRow);
			}
		}
		if(HeatmapSubH > 4.0f)
		{
			AddSlider(HmBody, false, HmBottom, &g_Config.m_JcFreezeHeatmapAlpha, &g_Config.m_JcFreezeHeatmapAlpha, "Heatmap Opacity", 10, 100, "%");
			CUIRect Row;
			if(NextRow(HmBody, false, HmBottom, Row))
			{
				static CButtonContainer s_ClearHmBtn;
				char aBuf[64];
				str_format(aBuf, sizeof(aBuf), "Clear Heatmap (%d)", GameClient()->m_JustClient.HeatmapPointCount());
				if(DoButton_Menu(&s_ClearHmBtn, aBuf, 0, &Row))
					GameClient()->m_JustClient.ClearHeatmap();
			}
		}

		// Visuals — Right Box 1: Vulkan & Display (HDR Paper White smoothly reveals)
		const int PrevHdr = g_Config.m_JcVulkanHdr;
		const int PrevHdrNits = g_Config.m_JcVulkanHdrNits;
		const int PrevVib = g_Config.m_JcVulkanVibrance;
		const int PrevSharp = g_Config.m_JcVulkanSharpness;

		static float s_HdrPhase = 0.0f;
		const float HdrSubH = BCUiAnimations::ModuleReveal(s_HdrPhase, g_Config.m_JcVulkanHdr != 0, LineSize + MarginSmall, Dt);
		CUIRect VkBody;
		float VkBottom = 0.0f;
		BeginRegion(RightCol, RowsH(6) + HdrSubH, "Vulkan & Display", VkBody, VkBottom);
		AddCheck(VkBody, true, VkBottom, &g_Config.m_JcVulkanHdr, "Vulkan HDR10 / scRGB", &g_Config.m_JcVulkanHdr);
		if(HdrSubH > 4.0f)
			AddSlider(VkBody, false, VkBottom, &g_Config.m_JcVulkanHdrNits, &g_Config.m_JcVulkanHdrNits, "HDR Paper White", 80, 1000, " nits");
		AddSlider(VkBody, false, VkBottom, &g_Config.m_JcVulkanVibrance, &g_Config.m_JcVulkanVibrance, "Color Vibrance", 0, 100, "%");
		AddSlider(VkBody, false, VkBottom, &g_Config.m_JcVulkanSharpness, &g_Config.m_JcVulkanSharpness, "Texture Sharpness", 0, 100, "%");
		AddCheck(VkBody, false, VkBottom, &g_Config.m_JcVulkanTearFree, "Tear-Free MAILBOX", &g_Config.m_JcVulkanTearFree);
		AddCheck(VkBody, false, VkBottom, &g_Config.m_JcVulkanMinSwapImages, "Min Swapchain Images", &g_Config.m_JcVulkanMinSwapImages);

		if(PrevHdr != g_Config.m_JcVulkanHdr || (g_Config.m_JcVulkanHdr && PrevHdrNits != g_Config.m_JcVulkanHdrNits) || PrevVib != g_Config.m_JcVulkanVibrance || PrevSharp != g_Config.m_JcVulkanSharpness)
			m_NeedRestartGraphics = true;
		{
			CUIRect Row;
			if(NextRow(VkBody, false, VkBottom, Row))
			{
				static CButtonContainer s_ApplyVisualsBtn;
				if(DoButton_Menu(&s_ApplyVisualsBtn, m_NeedRestartGraphics ? "Apply Changes" : Localize("Apply"), 0, &Row))
					Console()->ExecuteLine("gfx_restart", IConsole::CLIENT_ID_UNSPECIFIED);
			}
		}
	}
	else if(m_JustClientSettingsTab == 1)
	{
		// Gameplay — Left Box 1: Just Input (sub-options smoothly reveal)
		const bool JustActive = g_Config.m_BcInputs == BC_INPUTS_JUST;
		static float s_JustInputPhase = 0.0f;
		const float JustSubH = BCUiAnimations::ModuleReveal(s_JustInputPhase, JustActive, 3.0f * (LineSize + MarginSmall), Dt);
		CUIRect JustBody;
		float JustBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(1) + JustSubH, "Just Input", JustBody, JustBottom);
		{
			CUIRect Row;
			if(NextRow(JustBody, true, JustBottom, Row))
			{
				static CButtonContainer s_JcEnableJustInput;
				if(DoButton_CheckBox(&s_JcEnableJustInput, "Enable Just Input", JustActive, &Row))
					g_Config.m_BcInputs = JustActive ? BC_INPUTS_OFF : BC_INPUTS_JUST;
				BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_BcInputs, &Row);
			}
		}
		if(JustSubH > 4.0f)
		{
			CUIRect Row;
			if(NextRow(JustBody, false, JustBottom, Row))
			{
				DoTickAmountSlider(&g_Config.m_JcJustInputAmount, &Row, "Offset", 0, 150);
				BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcJustInputAmount, &Row);
			}
			AddSlider(JustBody, false, JustBottom, &g_Config.m_JcJustInputErrorDecay, &g_Config.m_JcJustInputErrorDecay, "Anti-Teleport Decay", 0, 150, " ms");
			AddCheck(JustBody, false, JustBottom, &g_Config.m_JcJustInputOthers, "Just Others", &g_Config.m_JcJustInputOthers);
		}

		// Gameplay — Left Box 2: Input & Prediction
		CUIRect InpBody;
		float InpBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(7), "Input & Prediction", InpBody, InpBottom);
		AddCheck(InpBody, true, InpBottom, &g_Config.m_JcLateInputPoll, "Late Input Poll", &g_Config.m_JcLateInputPoll);
		AddCheck(InpBody, false, InpBottom, &g_Config.m_JcPresendInputPoll, "Pre-Send Input Poll", &g_Config.m_JcPresendInputPoll);
		AddCheck(InpBody, false, InpBottom, &g_Config.m_BcInputDebounce, "Input Debounce", &g_Config.m_BcInputDebounce);
		AddSlider(InpBody, false, InpBottom, &g_Config.m_JcWorldClockBoostMs, &g_Config.m_JcWorldClockBoostMs, "World Clock Boost", 0, 18, " ms");
		AddSlider(InpBody, false, InpBottom, &g_Config.m_JcVisualExtrapMs, &g_Config.m_JcVisualExtrapMs, "Visual Extrapolation", 0, 15, " ms");
		AddCheck(InpBody, false, InpBottom, &g_Config.m_JcFastVisualHook, "Fast Visual Hook & Shots", &g_Config.m_JcFastVisualHook);
		AddCheck(InpBody, false, InpBottom, &g_Config.m_JcInstantEvents, "Instant Audio & Effects", &g_Config.m_JcInstantEvents);

		// Gameplay — Right Box 1: Performance & Engine (Present Rate smoothly reveals)
		static float s_UltraFpsPhase = 1.0f;
		const float UltraSubH = BCUiAnimations::ModuleReveal(s_UltraFpsPhase, g_Config.m_JcUltraFps != 0, LineSize + MarginSmall, Dt);
		CUIRect PerfBody;
		float PerfBottom = 0.0f;
		BeginRegion(RightCol, RowsH(4) + UltraSubH, "Performance & Engine", PerfBody, PerfBottom);
		AddCheck(PerfBody, true, PerfBottom, &g_Config.m_JcUltraFps, "Maximum FPS Mode", &g_Config.m_JcUltraFps);
		if(UltraSubH > 4.0f)
			AddSlider(PerfBody, false, PerfBottom, &g_Config.m_JcPresentRate, &g_Config.m_JcPresentRate, "Present Rate", 0, 1000, " Hz");
		AddCheck(PerfBody, false, PerfBottom, &g_Config.m_JcVulkanLowLatencyPacing, "Reflex-Style Frame Pacing", &g_Config.m_JcVulkanLowLatencyPacing);
		AddSlider(PerfBody, false, PerfBottom, &g_Config.m_GfxHudCacheHz, &g_Config.m_GfxHudCacheHz, "HUD Cache Rate", 0, 500, " Hz");
		AddSlider(PerfBody, false, PerfBottom, &g_Config.m_SndBufferSize, &g_Config.m_SndBufferSize, "Sound Buffer", 64, 2048);

		// Gameplay — Right Box 2: KoG Auto-Login (KeyBinder smoothly reveals)
		static float s_KogPhase = 0.0f;
		const float KogSubH = BCUiAnimations::ModuleReveal(s_KogPhase, g_Config.m_JcKogAutoLogin != 0, LineSize + MarginSmall, Dt);
		CUIRect KogBody;
		float KogBottom = 0.0f;
		BeginRegion(RightCol, RowsH(1) + KogSubH, "KoG Auto-Login", KogBody, KogBottom);
		AddCheck(KogBody, true, KogBottom, &g_Config.m_JcKogAutoLogin, "Enable KoG Auto-Login", &g_Config.m_JcKogAutoLogin);
		if(KogSubH > 4.0f)
		{
			CUIRect Row;
			if(NextRow(KogBody, false, KogBottom, Row))
			{
				CUIRect LabelRect, BindRect;
				Row.VSplitMid(&LabelRect, &BindRect, MarginSmall);
				Ui()->DoLabel(&LabelRect, "KoG Login Bind", 12.0f, TEXTALIGN_ML);
				static CButtonContainer s_KogLoginReader, s_KogLoginClear;
				const CBindSlot CurBind = GameClient()->m_JustClient.ParseKogLoginBind();
				const auto Result = GameClient()->m_KeyBinder.DoKeyReader(&s_KogLoginReader, &s_KogLoginClear, &BindRect, CurBind, false);
				if(Result.m_Bind != CurBind)
				{
					if(Result.m_Bind.m_Key == KEY_UNKNOWN)
						g_Config.m_JcKogLoginBind[0] = '\0';
					else
						GameClient()->m_Binds.GetKeyBindName(Result.m_Bind.m_Key, Result.m_Bind.m_ModifierMask, g_Config.m_JcKogLoginBind, sizeof(g_Config.m_JcKogLoginBind));
				}
				BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcKogLoginBind, &Row);
			}
		}

		// Gameplay — Right Box 3: Quality of Life (Pin Duration smoothly reveals)
		static float s_PinPhase = 1.0f;
		const float PinSubH = BCUiAnimations::ModuleReveal(s_PinPhase, g_Config.m_JcMentionsPin != 0, LineSize + MarginSmall, Dt);
		CUIRect QolBody;
		float QolBottom = 0.0f;
		BeginRegion(RightCol, RowsH(8) + PinSubH, "Quality of Life", QolBody, QolBottom);
		AddCheck(QolBody, true, QolBottom, &g_Config.m_JcMentionsPin, "Pin Mentions & Whispers in Chat", &g_Config.m_JcMentionsPin);
		if(PinSubH > 4.0f)
			AddSlider(QolBody, false, QolBottom, &g_Config.m_JcMentionsPinSec, &g_Config.m_JcMentionsPinSec, "Pin Duration", 3, 60, " s");
		AddCheck(QolBody, false, QolBottom, &g_Config.m_JcLagDetector, "Auto Lag Detector", &g_Config.m_JcLagDetector);
		AddCheck(QolBody, false, QolBottom, &g_Config.m_JcSessionHud, "Session Summary HUD", &g_Config.m_JcSessionHud);
		AddCheck(QolBody, false, QolBottom, &g_Config.m_JcCrashRestore, "Crash-Only Reconnect", &g_Config.m_JcCrashRestore);
		AddCheck(QolBody, false, QolBottom, &g_Config.m_JcPaletteHotkey, "Command Palette (Ctrl+K)", &g_Config.m_JcPaletteHotkey);
		AddCheck(QolBody, false, QolBottom, &g_Config.m_JcPlayerNotesScoreboard, "Player Notes in Scoreboard", &g_Config.m_JcPlayerNotesScoreboard);
		AddCheck(QolBody, false, QolBottom, &g_Config.m_JcSeeBestClientPlayers, "See BestClient Players", &g_Config.m_JcSeeBestClientPlayers);
		AddCheck(QolBody, false, QolBottom, &g_Config.m_JcClipboardConnect, "Clipboard Server Connect", &g_Config.m_JcClipboardConnect);
	}

	CUIRect ContentRect = {MainView.x, StartY, MainView.w, std::max(LeftCol.y - StartY, RightCol.y - StartY) + 8.0f};
	s_JcScrollRegion.AddRect(ContentRect);
	s_JcScrollRegion.End();
}
