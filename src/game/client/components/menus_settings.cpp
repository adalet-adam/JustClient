/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include "menus.h"

#include <base/dbg.h>
#include <base/math.h>
#include <base/str.h>

#include <engine/graphics.h>
#include <engine/shared/config.h>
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
			if(DoButton_MenuTab(&s_aTabButtons[i], apTabs[i], g_Config.m_UiSettingsPage == i, &Button, TabCorners, &m_aAnimatorsSettingsTab[i], nullptr, nullptr, nullptr, 10.0f, nullptr, true, IGraphics::CORNER_NONE, -1.0f, ExploreLock && !AssetsTab ? 0.35f : 1.0f) && (!ExploreLock || AssetsTab))
			// bestclient
				g_Config.m_UiSettingsPage = i;
		}
		// bestclient
	}
	// bestclient

	// bestclient
	if(m_AssetsEditorState.m_Open && m_AssetsEditorState.m_ExploreSide >= 0 && g_Config.m_UiSettingsPage != SETTINGS_ASSETS)
		m_AssetsEditorState.m_ExploreSide = -1;
	if(BestClientUiTheme::IsNewTabOption())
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
	const float MarginSmall = 5.0f;
	const float MarginBetweenViews = 20.0f;
	const float LineSize = 20.0f;
	const float HeadlineFontSize = 18.0f;
	const float BlockPadding = 12.0f;

	if(!BestClientUiTheme::IsNewTabOption())
	{
		CUIRect TabBar;
		MainView.HSplitTop(24.0f, &TabBar, &MainView);
		static CButtonContainer s_aJcTabs[4];
		static const char *s_apJcTabNames[4] = {"Performance", "Latency", "QoL & Audio", "Clips & Notes"};
		const float TabW = (TabBar.w - 12.0f) / 4.0f;
		for(int i = 0; i < 4; i++)
		{
			CUIRect Btn;
			TabBar.VSplitLeft(TabW, &Btn, &TabBar);
			if(i < 3)
				TabBar.VSplitLeft(4.0f, nullptr, &TabBar);
			const int Corners = i == 0 ? IGraphics::CORNER_L : (i == 3 ? IGraphics::CORNER_R : IGraphics::CORNER_NONE);
			if(DoButton_MenuTab(&s_aJcTabs[i], s_apJcTabNames[i], m_JustClientSettingsTab == i, &Btn, Corners, nullptr, nullptr, nullptr, nullptr, 4.0f))
				m_JustClientSettingsTab = i;
		}
		MainView.HSplitTop(MarginSmall, nullptr, &MainView);
	}

	// Tab 3 (Clips & Notes) has native CListBox widgets, so render directly on MainView (no nested CScrollRegion!)
	if(m_JustClientSettingsTab == 3)
	{
		static bool s_ClipsInit = false;
		if(!s_ClipsInit)
		{
			s_ClipsInit = true;
			GameClient()->m_JustClient.RefreshClipList();
		}

		CUIRect LeftView, RightView;
		MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
		LeftView.Margin(MarginSmall, &LeftView);
		RightView.Margin(MarginSmall, &RightView);

		// Left Column: Instant Clips controls (top) + Saved Clips CListBox (fills remaining height cleanly)
		CUIRect ClipCtrlBlock, ClipsListBlock;
		const float ClipCtrlH = LineSize + MarginSmall + 6.0f * (LineSize + MarginSmall);
		LeftView.HSplitTop(ClipCtrlH, &ClipCtrlBlock, &ClipsListBlock);
		ClipsListBlock.HSplitTop(14.0f, nullptr, &ClipsListBlock);

		{
			CUIRect Bg = ClipCtrlBlock;
			Bg.w += BlockPadding;
			Bg.h += BlockPadding;
			Bg.x -= BlockPadding * 0.5f;
			Bg.y -= BlockPadding * 0.5f;
			BestClientUiTheme::DrawUiBlock(&Bg, IGraphics::CORNER_ALL, 10.0f);

			CUIRect Label;
			ClipCtrlBlock.HSplitTop(LineSize, &Label, &ClipCtrlBlock);
			Ui()->DoLabel(&Label, "Instant Clips", HeadlineFontSize, TEXTALIGN_ML);

			auto AddRow = [&](CUIRect &Block, CUIRect &OutRow) {
				Block.HSplitTop(MarginSmall, nullptr, &Block);
				Block.HSplitTop(LineSize, &OutRow, &Block);
			};

			CUIRect Row;
			AddRow(ClipCtrlBlock, Row);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_ClReplays, "Replay Buffer", &g_Config.m_ClReplays, &Row, LineSize);
			AddRow(ClipCtrlBlock, Row);
			Ui()->DoScrollbarOption(&g_Config.m_JcClipDuration, &g_Config.m_JcClipDuration, &Row, "Clip Length", 5, 120, &CUi::ms_LinearScrollbarScale, 0u, " s");
			AddRow(ClipCtrlBlock, Row);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_JcClipThumbnails, "Capture Thumbnails", &g_Config.m_JcClipThumbnails, &Row, LineSize);
			AddRow(ClipCtrlBlock, Row);
			Ui()->DoScrollbarOption(&g_Config.m_JcClipGifSeconds, &g_Config.m_JcClipGifSeconds, &Row, "Short GIF Length", 3, 15, &CUi::ms_LinearScrollbarScale, 0u, " s");

			CUIRect BtnSave, BtnGif;
			AddRow(ClipCtrlBlock, Row);
			Row.VSplitMid(&BtnSave, &BtnGif, MarginSmall);
			static CButtonContainer s_SaveClipBtn, s_SaveGifBtn;
			if(DoButton_Menu(&s_SaveClipBtn, "Save Clip", 0, &BtnSave))
				GameClient()->m_JustClient.SaveClip(false);
			if(DoButton_Menu(&s_SaveGifBtn, "Save Short GIF", 0, &BtnGif))
				GameClient()->m_JustClient.SaveClip(true);

			CUIRect BtnFolder, BtnRefresh;
			AddRow(ClipCtrlBlock, Row);
			Row.VSplitMid(&BtnFolder, &BtnRefresh, MarginSmall);
			static CButtonContainer s_OpenFolderBtn, s_RefreshClipsBtn;
			if(DoButton_Menu(&s_OpenFolderBtn, Localize("Open Folder"), 0, &BtnFolder))
				GameClient()->m_JustClient.OpenClipsFolder();
			if(DoButton_Menu(&s_RefreshClipsBtn, Localize("Refresh"), 0, &BtnRefresh))
				GameClient()->m_JustClient.RefreshClipList();
		}

		{
			CUIRect Bg = ClipsListBlock;
			Bg.w += BlockPadding;
			Bg.h += BlockPadding;
			Bg.x -= BlockPadding * 0.5f;
			Bg.y -= BlockPadding * 0.5f;
			BestClientUiTheme::DrawUiBlock(&Bg, IGraphics::CORNER_ALL, 10.0f);

			CUIRect Label;
			ClipsListBlock.HSplitTop(LineSize, &Label, &ClipsListBlock);
			Ui()->DoLabel(&Label, "Saved Clips", HeadlineFontSize, TEXTALIGN_ML);

			const auto &vClips = GameClient()->m_JustClient.Clips();
			static CListBox s_ClipsListBox;
			static int s_SelectedClip = 0;
			if(!vClips.empty())
				s_SelectedClip = std::clamp(s_SelectedClip, 0, (int)vClips.size() - 1);
			else
				s_SelectedClip = -1;

			CUIRect ListRect, PlayRow;
			ClipsListBlock.HSplitTop(MarginSmall, nullptr, &ClipsListBlock);
			ClipsListBlock.HSplitBottom(LineSize, &ListRect, &PlayRow);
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

		// Right Column: Player Notes (fills full RightView cleanly)
		{
			CUIRect NotesBlock = RightView;
			CUIRect Bg = NotesBlock;
			Bg.w += BlockPadding;
			Bg.h += BlockPadding;
			Bg.x -= BlockPadding * 0.5f;
			Bg.y -= BlockPadding * 0.5f;
			BestClientUiTheme::DrawUiBlock(&Bg, IGraphics::CORNER_ALL, 10.0f);

			CUIRect Label;
			NotesBlock.HSplitTop(LineSize, &Label, &NotesBlock);
			Ui()->DoLabel(&Label, "Player Notes", HeadlineFontSize, TEXTALIGN_ML);

			static CLineInputBuffered<32> s_NoteNameInput;
			static CLineInputBuffered<128> s_NoteTextInput;
			CUIRect Row, Lbl, Edit;
			NotesBlock.HSplitTop(MarginSmall, nullptr, &NotesBlock);
			NotesBlock.HSplitTop(LineSize, &Row, &NotesBlock);
			Row.VSplitLeft(56.0f, &Lbl, &Edit);
			Ui()->DoLabel(&Lbl, Localize("Name:"), 12.0f, TEXTALIGN_ML);
			Ui()->DoEditBox(&s_NoteNameInput, &Edit, 12.0f);

			NotesBlock.HSplitTop(MarginSmall, nullptr, &NotesBlock);
			NotesBlock.HSplitTop(LineSize, &Row, &NotesBlock);
			Row.VSplitLeft(56.0f, &Lbl, &Edit);
			Ui()->DoLabel(&Lbl, "Note:", 12.0f, TEXTALIGN_ML);
			Ui()->DoEditBox(&s_NoteTextInput, &Edit, 12.0f);

			NotesBlock.HSplitTop(MarginSmall, nullptr, &NotesBlock);
			NotesBlock.HSplitTop(LineSize, &Row, &NotesBlock);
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

			const auto &NotesMap = GameClient()->m_JustClient.PlayerNotes();
			std::vector<std::pair<std::string, std::string>> vNotes(NotesMap.begin(), NotesMap.end());
			std::sort(vNotes.begin(), vNotes.end(), [](const auto &A, const auto &B) { return A.first < B.first; });

			static CListBox s_NotesListBox;
			static int s_SelectedNote = 0;
			if(!vNotes.empty())
				s_SelectedNote = std::clamp(s_SelectedNote, 0, (int)vNotes.size() - 1);
			else
				s_SelectedNote = -1;

			CUIRect ListRect, RemoveRow;
			NotesBlock.HSplitTop(MarginSmall, nullptr, &NotesBlock);
			NotesBlock.HSplitBottom(LineSize, &ListRect, &RemoveRow);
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

	static CScrollRegion s_JcScrollRegion;
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 60.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	s_JcScrollRegion.Begin(&MainView, &ScrollParams);
	MainView.VSplitRight(5.0f, &MainView, nullptr);
	MainView.VSplitLeft(5.0f, nullptr, &MainView);

	CUIRect LeftView, RightView;
	MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
	LeftView.VSplitLeft(MarginSmall, nullptr, &LeftView);
	RightView.VSplitRight(MarginSmall, &RightView, nullptr);

	CUIRect LeftCol = LeftView;
	CUIRect RightCol = RightView;
	LeftCol.HSplitTop(10.0f, nullptr, &LeftCol);
	RightCol.HSplitTop(10.0f, nullptr, &RightCol);
	float TotalLeftH = 10.0f;
	float TotalRightH = 10.0f;

	auto BeginBlock = [&](CUIRect &Col, float &TotalH, int NumRows, const char *pTitle, CUIRect &OutBlock) {
		const float BlockH = LineSize + MarginSmall + NumRows * (LineSize + MarginSmall);
		OutBlock = {Col.x, Col.y, Col.w, BlockH};
		Col.y += BlockH + 18.0f;
		TotalH += BlockH + 18.0f;
		CUIRect Bg = OutBlock;
		Bg.w += BlockPadding;
		Bg.h += BlockPadding;
		Bg.x -= BlockPadding * 0.5f;
		Bg.y -= BlockPadding * 0.5f;
		BestClientUiTheme::DrawUiBlock(&Bg, IGraphics::CORNER_ALL, 10.0f);

		CUIRect Label;
		OutBlock.HSplitTop(LineSize, &Label, &OutBlock);
		Ui()->DoLabel(&Label, pTitle, HeadlineFontSize, TEXTALIGN_ML);
	};

	auto AddCheck = [&](CUIRect &Block, const void *pId, const char *pLabel, int *pVal) {
		CUIRect Row;
		Block.HSplitTop(MarginSmall, nullptr, &Block);
		Block.HSplitTop(LineSize, &Row, &Block);
		DoButton_CheckBoxAutoVMarginAndSet(pId, pLabel, pVal, &Row, LineSize);
	};

	auto AddSlider = [&](CUIRect &Block, const void *pId, int *pVal, const char *pLabel, int Min, int Max, const char *pSuffix = "") {
		CUIRect Row;
		Block.HSplitTop(MarginSmall, nullptr, &Block);
		Block.HSplitTop(LineSize, &Row, &Block);
		Ui()->DoScrollbarOption(pId, pVal, &Row, pLabel, Min, Max, &CUi::ms_LinearScrollbarScale, 0u, pSuffix);
	};

	if(m_JustClientSettingsTab == 0)
	{
		CUIRect PerfBlock, VulkanBlock;
		BeginBlock(LeftCol, TotalLeftH, 5, "Performance", PerfBlock);
		AddCheck(PerfBlock, &g_Config.m_JcUltraFps, "Maximum FPS Mode", &g_Config.m_JcUltraFps);
		AddSlider(PerfBlock, &g_Config.m_JcPresentRate, &g_Config.m_JcPresentRate, "Present Rate", 0, 1000, " Hz");
		AddCheck(PerfBlock, &g_Config.m_JcVulkanLowLatencyPacing, "Reflex-Style Frame Pacing", &g_Config.m_JcVulkanLowLatencyPacing);
		AddSlider(PerfBlock, &g_Config.m_GfxHudCacheHz, &g_Config.m_GfxHudCacheHz, "HUD Cache Rate", 0, 500, " Hz");
		AddSlider(PerfBlock, &g_Config.m_SndBufferSize, &g_Config.m_SndBufferSize, "Sound Buffer", 64, 2048);

		const int PrevHdr = g_Config.m_JcVulkanHdr;
		const int PrevHdrNits = g_Config.m_JcVulkanHdrNits;
		const int PrevVib = g_Config.m_JcVulkanVibrance;
		const int PrevSharp = g_Config.m_JcVulkanSharpness;

		BeginBlock(RightCol, TotalRightH, 7, "Vulkan & Visuals", VulkanBlock);
		AddCheck(VulkanBlock, &g_Config.m_JcVulkanTearFree, "Tear-Free MAILBOX", &g_Config.m_JcVulkanTearFree);
		AddCheck(VulkanBlock, &g_Config.m_JcVulkanMinSwapImages, "Min Swapchain Images", &g_Config.m_JcVulkanMinSwapImages);
		AddCheck(VulkanBlock, &g_Config.m_JcVulkanHdr, "Vulkan HDR10 / scRGB", &g_Config.m_JcVulkanHdr);
		AddSlider(VulkanBlock, &g_Config.m_JcVulkanHdrNits, &g_Config.m_JcVulkanHdrNits, "HDR Paper White", 80, 1000, " nits");
		AddSlider(VulkanBlock, &g_Config.m_JcVulkanVibrance, &g_Config.m_JcVulkanVibrance, "Color Vibrance", 0, 100, "%");
		AddSlider(VulkanBlock, &g_Config.m_JcVulkanSharpness, &g_Config.m_JcVulkanSharpness, "Texture Sharpness", 0, 100, "%");
		if(PrevHdr != g_Config.m_JcVulkanHdr || (g_Config.m_JcVulkanHdr && PrevHdrNits != g_Config.m_JcVulkanHdrNits) || PrevVib != g_Config.m_JcVulkanVibrance || PrevSharp != g_Config.m_JcVulkanSharpness)
			m_NeedRestartGraphics = true;
		{
			CUIRect Row;
			VulkanBlock.HSplitTop(MarginSmall, nullptr, &VulkanBlock);
			VulkanBlock.HSplitTop(LineSize, &Row, &VulkanBlock);
			static CButtonContainer s_ApplyVisualsBtn;
			if(DoButton_Menu(&s_ApplyVisualsBtn, Localize("Apply"), 0, &Row))
				Console()->ExecuteLine("gfx_restart", IConsole::CLIENT_ID_UNSPECIFIED);
		}
	}
	else if(m_JustClientSettingsTab == 1)
	{
		CUIRect JustBlock, EngineBlock;
		BeginBlock(LeftCol, TotalLeftH, 4, "Just Input", JustBlock);
		{
			CUIRect Row;
			JustBlock.HSplitTop(MarginSmall, nullptr, &JustBlock);
			JustBlock.HSplitTop(LineSize, &Row, &JustBlock);
			static CButtonContainer s_JcEnableJustInput;
			const bool JustActive = g_Config.m_BcInputs == BC_INPUTS_JUST;
			if(DoButton_CheckBox(&s_JcEnableJustInput, "Enable Just Input", JustActive, &Row))
				g_Config.m_BcInputs = JustActive ? BC_INPUTS_OFF : BC_INPUTS_JUST;
		}
		{
			CUIRect Row;
			JustBlock.HSplitTop(MarginSmall, nullptr, &JustBlock);
			JustBlock.HSplitTop(LineSize, &Row, &JustBlock);
			DoTickAmountSlider(&g_Config.m_JcJustInputAmount, &Row, "Offset", 0, 150);
		}
		AddSlider(JustBlock, &g_Config.m_JcJustInputErrorDecay, &g_Config.m_JcJustInputErrorDecay, "Anti-Teleport Decay", 0, 150, " ms");
		AddCheck(JustBlock, &g_Config.m_JcJustInputOthers, "Just Others", &g_Config.m_JcJustInputOthers);

		BeginBlock(RightCol, TotalRightH, 7, "Latency", EngineBlock);
		AddSlider(EngineBlock, &g_Config.m_JcWorldClockBoostMs, &g_Config.m_JcWorldClockBoostMs, "World Clock Boost", 0, 18, " ms");
		AddSlider(EngineBlock, &g_Config.m_JcVisualExtrapMs, &g_Config.m_JcVisualExtrapMs, "Visual Extrapolation", 0, 15, " ms");
		AddCheck(EngineBlock, &g_Config.m_JcFastVisualHook, "Fast Visual Hook & Shots", &g_Config.m_JcFastVisualHook);
		AddCheck(EngineBlock, &g_Config.m_JcInstantEvents, "Instant Audio & Effects", &g_Config.m_JcInstantEvents);
		AddCheck(EngineBlock, &g_Config.m_JcLateInputPoll, "Late Input Poll", &g_Config.m_JcLateInputPoll);
		AddCheck(EngineBlock, &g_Config.m_JcPresendInputPoll, "Pre-Send Input Poll", &g_Config.m_JcPresendInputPoll);
		AddCheck(EngineBlock, &g_Config.m_BcInputDebounce, "Input Debounce", &g_Config.m_BcInputDebounce);
	}
	else if(m_JustClientSettingsTab == 2)
	{
		CUIRect QolBlock, SessionBlock, AudioBlock;
		BeginBlock(LeftCol, TotalLeftH, 9, "QoL & Telemetry", QolBlock);
		AddCheck(QolBlock, &g_Config.m_JcLagDetector, "Auto Lag Detector", &g_Config.m_JcLagDetector);
		AddCheck(QolBlock, &g_Config.m_JcSessionHud, "Session Summary HUD", &g_Config.m_JcSessionHud);
		AddCheck(QolBlock, &g_Config.m_JcCrashRestore, "Crash-Only Reconnect", &g_Config.m_JcCrashRestore);
		AddCheck(QolBlock, &g_Config.m_JcPaletteHotkey, "Command Palette (Ctrl+K)", &g_Config.m_JcPaletteHotkey);
		AddCheck(QolBlock, &g_Config.m_JcPlayerNotesScoreboard, "Player Notes in Scoreboard", &g_Config.m_JcPlayerNotesScoreboard);
		AddCheck(QolBlock, &g_Config.m_JcSeeBestClientPlayers, "See BestClient Players", &g_Config.m_JcSeeBestClientPlayers);
		{
			CUIRect Row, LabelRect, SegRect, BtnOff, BtnAlways, BtnPractice;
			QolBlock.HSplitTop(MarginSmall, nullptr, &QolBlock);
			QolBlock.HSplitTop(LineSize, &Row, &QolBlock);
			Row.VSplitLeft(114.0f, &LabelRect, &SegRect);
			Ui()->DoLabel(&LabelRect, "Freeze Heatmap", 12.0f, TEXTALIGN_ML);
			const float SegW = (SegRect.w - 4.0f) / 3.0f;
			SegRect.VSplitLeft(SegW, &BtnOff, &SegRect);
			SegRect.VSplitLeft(2.0f, nullptr, &SegRect);
			SegRect.VSplitLeft(SegW, &BtnAlways, &SegRect);
			SegRect.VSplitLeft(2.0f, nullptr, &BtnPractice);
			static CButtonContainer s_HmOff, s_HmAlways, s_HmPractice;
			if(DoButton_Menu(&s_HmOff, "Off", g_Config.m_JcFreezeHeatmap == 0, &BtnOff, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
				g_Config.m_JcFreezeHeatmap = 0;
			if(DoButton_Menu(&s_HmAlways, "Always", g_Config.m_JcFreezeHeatmap == 1, &BtnAlways, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
				g_Config.m_JcFreezeHeatmap = 1;
			if(DoButton_Menu(&s_HmPractice, "Practice", g_Config.m_JcFreezeHeatmap == 2, &BtnPractice, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
				g_Config.m_JcFreezeHeatmap = 2;
		}
		AddSlider(QolBlock, &g_Config.m_JcFreezeHeatmapAlpha, &g_Config.m_JcFreezeHeatmapAlpha, "Heatmap Opacity", 10, 100, "%");
		{
			CUIRect Row;
			QolBlock.HSplitTop(MarginSmall, nullptr, &QolBlock);
			QolBlock.HSplitTop(LineSize, &Row, &QolBlock);
			static CButtonContainer s_ClearHmBtn;
			char aBuf[64];
			str_format(aBuf, sizeof(aBuf), "Clear Heatmap (%d)", GameClient()->m_JustClient.HeatmapPointCount());
			if(DoButton_Menu(&s_ClearHmBtn, aBuf, 0, &Row))
				GameClient()->m_JustClient.ClearHeatmap();
		}

		BeginBlock(RightCol, TotalRightH, 6, "Audio Mixer", AudioBlock);
		AddCheck(AudioBlock, &g_Config.m_JcSndMixer, "Enable Audio Mixer", &g_Config.m_JcSndMixer);
		AddSlider(AudioBlock, &g_Config.m_JcSndVolOwnHook, &g_Config.m_JcSndVolOwnHook, "Own Hook", 0, 100, "%");
		AddSlider(AudioBlock, &g_Config.m_JcSndVolOwnHammer, &g_Config.m_JcSndVolOwnHammer, "Own Hammer & Weapons", 0, 100, "%");
		AddSlider(AudioBlock, &g_Config.m_JcSndVolFreeze, &g_Config.m_JcSndVolFreeze, "Freeze & Pain", 0, 100, "%");
		AddSlider(AudioBlock, &g_Config.m_JcSndVolOthers, &g_Config.m_JcSndVolOthers, "Other Players", 0, 100, "%");
		AddSlider(AudioBlock, &g_Config.m_JcSndVolChat, &g_Config.m_JcSndVolChat, "Chat & Mentions", 0, 100, "%");

		BeginBlock(RightCol, TotalRightH, 6, "Session Summary", SessionBlock);
		const auto &Stats = GameClient()->m_JustClient.SessionStats();
		const int TotalSec = (int)Stats.m_PlayTimeSec;
		auto AddStatRow = [&](const char *pKey, const char *pValue) {
			CUIRect Row, LeftR, RightR;
			SessionBlock.HSplitTop(MarginSmall, nullptr, &SessionBlock);
			SessionBlock.HSplitTop(LineSize, &Row, &SessionBlock);
			Row.VSplitMid(&LeftR, &RightR);
			Ui()->DoLabel(&LeftR, pKey, 12.0f, TEXTALIGN_ML);
			Ui()->DoLabel(&RightR, pValue, 12.0f, TEXTALIGN_MR);
		};
		char aVal[64];
		str_format(aVal, sizeof(aVal), "%dh %02dm %02ds", TotalSec / 3600, (TotalSec / 60) % 60, TotalSec % 60);
		AddStatRow("Playtime", aVal);
		str_format(aVal, sizeof(aVal), "%d / %d", Stats.m_Finishes, Stats.m_MapsPlayed);
		AddStatRow("Finishes / Maps", aVal);
		str_format(aVal, sizeof(aVal), "%d / %d", Stats.m_Freezes, Stats.m_Unfreezes);
		AddStatRow("Freezes / Unfreezes", aVal);
		str_format(aVal, sizeof(aVal), "%.1f t/s", Stats.m_MaxSpeedTilesPerSec);
		AddStatRow("Max Speed", aVal);
		str_format(aVal, sizeof(aVal), "%.0f ms", Stats.m_AvgPingMs);
		AddStatRow("Average Ping", aVal);
		{
			CUIRect Row;
			SessionBlock.HSplitTop(MarginSmall, nullptr, &SessionBlock);
			SessionBlock.HSplitTop(LineSize, &Row, &SessionBlock);
			static CButtonContainer s_ResetStatsBtn;
			if(DoButton_Menu(&s_ResetStatsBtn, Localize("Reset"), 0, &Row))
				GameClient()->m_JustClient.ResetSessionStats();
		}
	}

	CUIRect ContentRect;
	ContentRect.x = MainView.x;
	ContentRect.y = MainView.y;
	ContentRect.w = MainView.w;
	ContentRect.h = std::max(TotalLeftH, TotalRightH) + 12.0f;
	s_JcScrollRegion.AddRect(ContentRect);
	s_JcScrollRegion.End();
}
