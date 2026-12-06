/* Copyright © 2026 BestProject Team */
#include "settings_search.h"

#include <base/str.h>
#include <base/vmath.h>

#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/input.h>
#include <engine/keys.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <game/client/components/bestclient/ui_theme/settings_nav.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/components/menus.h>
#include <game/client/gameclient.h>
#include <game/client/lineinput.h>
#include <game/client/ui.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>
#include <array>
#include <vector>

namespace BestClientSettingsSearch
{

using namespace BestClientUiTheme;

static constexpr float HIGHLIGHT_DURATION = 1.6f;
static constexpr ColorRGBA HIGHLIGHT_COLOR = ColorRGBA(1.0f, 0.28f, 0.28f, 1.0f);

static const SEntry gs_aCatalog[] = {
#include "settings_search_catalog.inl"
};

static CLineInputBuffered<128> gs_SearchInput;
static CScrollRegion gs_ResultsScroll;
static bool gs_SearchTabOpen = false;
static bool gs_ForceSearchFocus = false;
static bool gs_aClientCollapsed[SETTINGS_NAV_GROUP_COUNT] = {};
static char gs_aLastQuery[128] = "";
static int gs_PendingAppearanceTab = -1;

static const void *gs_pHighlightId = nullptr;
static float gs_HighlightTime = 0.0f;
static bool gs_PendingScroll = false;
static CScrollRegion *gs_pActiveScroll = nullptr;
static std::vector<CScrollRegion *> gs_vScrollStack;
static const void *gs_pBlockHighlightDrawn = nullptr;

static const int gs_aClientOrder[4] = {
	SETTINGS_NAV_GROUP_JUSTCLIENT,
	SETTINGS_NAV_GROUP_BESTCLIENT,
	SETTINGS_NAV_GROUP_TCLIENT,
	SETTINGS_NAV_GROUP_DDNET,
};

static const char *CatalogText(const SEntry &Entry, const char *pText)
{
	if(!pText)
		return "";
	const int Group = GroupForLeaf(Entry.m_Leaf);
	if(Group == SETTINGS_NAV_GROUP_BESTCLIENT)
		return BcLocalize(pText);
	if(Group == SETTINGS_NAV_GROUP_TCLIENT)
		return TCLocalize(pText);
	if(Group == SETTINGS_NAV_GROUP_JUSTCLIENT)
		return pText;
	return Localize(pText);
}

static const char *LeafLabel(int Leaf)
{
	switch(Leaf)
	{
	case SETTINGS_NAV_LEAF_GENERAL: return Localize("General");
	case SETTINGS_NAV_LEAF_TEE: return Localize("Tee");
	case SETTINGS_NAV_LEAF_APPEARANCE: return Localize("Appearance");
	case SETTINGS_NAV_LEAF_CONTROLS: return Localize("Controls");
	case SETTINGS_NAV_LEAF_GRAPHICS: return Localize("Graphics");
	case SETTINGS_NAV_LEAF_SOUND: return Localize("Sound");
	case SETTINGS_NAV_LEAF_DDNET: return Localize("DDNet");
	case SETTINGS_NAV_LEAF_ASSETS: return Localize("Assets");
	case SETTINGS_NAV_LEAF_CREDITS: return Localize("Credits");
	case SETTINGS_NAV_LEAF_TC_SETTINGS: return TCLocalize("Settings");
	case SETTINGS_NAV_LEAF_TC_BIND_WHEEL: return TCLocalize("Bind Wheel");
	case SETTINGS_NAV_LEAF_TC_WAR_LIST: return TCLocalize("War List");
	case SETTINGS_NAV_LEAF_TC_CHAT_BINDS: return TCLocalize("Chat Binds");
	case SETTINGS_NAV_LEAF_TC_STATUS_BAR: return TCLocalize("Status Bar");
	case SETTINGS_NAV_LEAF_TC_INFO: return TCLocalize("Info");
	case SETTINGS_NAV_LEAF_TC_PROFILE: return Localize("Profiles");
	case SETTINGS_NAV_LEAF_TC_CONFIGS: return Localize("Configs");
	case SETTINGS_NAV_LEAF_BC_VISUALS: return BcLocalize("Visuals");
	case SETTINGS_NAV_LEAF_BC_GAMEPLAY: return BcLocalize("Gameplay");
	case SETTINGS_NAV_LEAF_BC_OTHERS: return BcLocalize("Others");
	case SETTINGS_NAV_LEAF_BC_CONFIGS: return BcLocalize("Configs");
	case SETTINGS_NAV_LEAF_BC_INFO: return BcLocalize("Info");
	case SETTINGS_NAV_LEAF_JC_VISUALS: return "Visuals";
	case SETTINGS_NAV_LEAF_JC_GAMEPLAY: return "Gameplay";
	case SETTINGS_NAV_LEAF_JC_OTHERS: return "Others";
	case SETTINGS_NAV_LEAF_JC_CONFIG: return "Config";
	default: return Localize("Settings");
	}
}

static const char *GroupName(int Group)
{
	switch(Group)
	{
	case SETTINGS_NAV_GROUP_JUSTCLIENT: return "JustClient";
	case SETTINGS_NAV_GROUP_BESTCLIENT: return Localize("BestClient");
	case SETTINGS_NAV_GROUP_TCLIENT: return TCLocalize("TClient");
	case SETTINGS_NAV_GROUP_DDNET: return Localize("DDNet");
	default: return Localize("Settings");
	}
}

static const char *GroupLabel(int Leaf)
{
	return GroupName(GroupForLeaf(Leaf));
}

static void FormatSubPath(const SEntry &Entry, char *pBuf, size_t BufSize)
{
	const char *pLeaf = LeafLabel(Entry.m_Leaf);
	const char *pSection = (Entry.m_pSection && Entry.m_pSection[0]) ? CatalogText(Entry, Entry.m_pSection) : nullptr;
	if(pSection && str_comp(pSection, pLeaf) != 0)
		str_format(pBuf, BufSize, "%s > %s", pLeaf, pSection);
	else
		str_copy(pBuf, pLeaf, BufSize);
}

static bool TokenMatchesEntry(const SEntry &Entry, const char *pToken)
{
	if(str_utf8_find_nocase(CatalogText(Entry, Entry.m_pName), pToken) || str_utf8_find_nocase(Entry.m_pName, pToken))
		return true;
	if(Entry.m_pSection && Entry.m_pSection[0])
	{
		if(str_utf8_find_nocase(CatalogText(Entry, Entry.m_pSection), pToken) || str_utf8_find_nocase(Entry.m_pSection, pToken))
			return true;
	}
	if(str_utf8_find_nocase(LeafLabel(Entry.m_Leaf), pToken))
		return true;
	if(str_utf8_find_nocase(GroupLabel(Entry.m_Leaf), pToken))
		return true;
	return false;
}

static bool EntryMatches(const SEntry &Entry, const char *pQuery)
{
	if(!pQuery || !pQuery[0])
		return false;
	const char *p = pQuery;
	bool AnyToken = false;
	while(*p)
	{
		while(*p == ' ' || *p == '\t')
			++p;
		if(!*p)
			break;
		char aToken[64];
		size_t Len = 0;
		while(*p && *p != ' ' && *p != '\t' && Len + 1 < sizeof(aToken))
			aToken[Len++] = *p++;
		aToken[Len] = '\0';
		while(*p && *p != ' ' && *p != '\t')
			++p;
		AnyToken = true;
		if(!TokenMatchesEntry(Entry, aToken))
			return false;
	}
	return AnyToken;
}

static int AppearanceTabForSection(const char *pSection)
{
	if(!pSection)
		return -1;
	if(str_comp(pSection, "HUD") == 0)
		return 0;
	if(str_comp(pSection, "Chat") == 0)
		return 1;
	if(str_comp(pSection, "Name Plate") == 0)
		return 2;
	if(str_comp(pSection, "Hook Collisions") == 0)
		return 3;
	if(str_comp(pSection, "Info Messages") == 0)
		return 4;
	if(str_comp(pSection, "Laser") == 0)
		return 5;
	return -1;
}

static void NavigateTo(CMenus *pMenus, const SEntry &Entry)
{
	CloseSearchTab();
	ApplyLeaf(pMenus, Entry.m_Leaf);
	if(Entry.m_Leaf == SETTINGS_NAV_LEAF_APPEARANCE)
		gs_PendingAppearanceTab = AppearanceTabForSection(Entry.m_pSection);
	gs_pHighlightId = Entry.m_pId;
	if(Entry.m_pRequireEnabled && *Entry.m_pRequireEnabled == 0)
		gs_pHighlightId = Entry.m_pRequireEnabled;
	gs_HighlightTime = HIGHLIGHT_DURATION;
	gs_PendingScroll = true;
}

bool IsSearchTabOpen()
{
	return gs_SearchTabOpen;
}

void OpenSearchTab(const char *pQuery)
{
	gs_SearchTabOpen = true;
	gs_ForceSearchFocus = true;
	if(pQuery != nullptr)
	{
		gs_SearchInput.Set(pQuery);
		for(bool &Collapsed : gs_aClientCollapsed)
			Collapsed = false;
	}
}

void CloseSearchTab()
{
	gs_SearchTabOpen = false;
	gs_ForceSearchFocus = false;
}

bool ConsumeAppearanceTab(int &CurTab)
{
	if(gs_PendingAppearanceTab < 0)
		return false;
	CurTab = gs_PendingAppearanceTab;
	gs_PendingAppearanceTab = -1;
	return true;
}

void RenderCornerButton(CMenus *pMenus, CUi *pUi, CGameClient *pGameClient, IInput *pInput, CUIRect Corner)
{
	CUIRect BtnRect = Corner;
	BtnRect.VMargin(10.0f, &BtnRect);
	BtnRect.HMargin(11.0f, &BtnRect);

	static CButtonContainer s_SearchCornerBtn;
	if(pMenus->DoButton_Menu(&s_SearchCornerBtn, "", gs_SearchTabOpen ? 1 : 0, &BtnRect, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f))
	{
		if(gs_SearchTabOpen)
			CloseSearchTab();
		else
			OpenSearchTab();
	}

	CUIRect Inner, IconRect, LabelRect;
	BtnRect.VMargin(8.0f, &Inner);
	Inner.VSplitLeft(14.0f, &IconRect, &LabelRect);
	LabelRect.VSplitLeft(5.0f, nullptr, &LabelRect);

	pUi->TextRender()->SetFontPreset(EFontPreset::ICON_FONT);
	pUi->TextRender()->SetRenderFlags(ETextRenderFlags::TEXT_RENDER_FLAG_ONLY_ADVANCE_WIDTH | ETextRenderFlags::TEXT_RENDER_FLAG_NO_X_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_Y_BEARING | ETextRenderFlags::TEXT_RENDER_FLAG_NO_PIXEL_ALIGNMENT | ETextRenderFlags::TEXT_RENDER_FLAG_NO_OVERSIZE);
	pUi->DoLabel(&IconRect, FontIcon::MAGNIFYING_GLASS, 11.0f, TEXTALIGN_MC);
	pUi->TextRender()->SetRenderFlags(0);
	pUi->TextRender()->SetFontPreset(EFontPreset::DEFAULT_FONT);
	pUi->DoLabel(&LabelRect, Localize("Search"), 12.0f, TEXTALIGN_ML);

	if(!pUi->IsPopupOpen() && !pGameClient->m_GameConsole.IsActive() && pInput->ModifierIsPressed() && pInput->KeyPress(KEY_F))
		OpenSearchTab();
}

static void DrawWindowChrome(CUi *pUi, const CUIRect &WinRect, int Group, const char *pBadgeText, bool Collapsed, bool ClipInteractive, CUIRect &OutBodyRect)
{
	const float TitleBarH = 24.0f;
	// Subtle 1px rounded desktop-window border
	WinRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.16f), IGraphics::CORNER_ALL, 6.0f);

	CUIRect Inner;
	WinRect.Margin(1.0f, &Inner);

	CUIRect TitleBar;
	if(Collapsed)
	{
		TitleBar = Inner;
		OutBodyRect = {0.0f, 0.0f, 0.0f, 0.0f};
	}
	else
	{
		Inner.HSplitTop(TitleBarH, &TitleBar, &OutBodyRect);
		OutBodyRect.HSplitTop(1.0f, nullptr, &OutBodyRect); // 1px hairline divider
	}

	const int TitleCorners = Collapsed ? IGraphics::CORNER_ALL : IGraphics::CORNER_T;
	DrawUiMainPanel(&TitleBar, ColorRGBA(0.0f, 0.0f, 0.0f, 0.68f), false, TitleCorners, 5.0f);

	CUIRect TitleContent = TitleBar;
	TitleContent.VMargin(8.0f, &TitleContent);

	CUIRect MinBtn, BadgeRect, NameRect;
	TitleContent.VSplitRight(18.0f, &TitleContent, &MinBtn);
	MinBtn.HMargin(4.0f, &MinBtn);
	TitleContent.VSplitRight(6.0f, &TitleContent, nullptr);

	const float BadgeW = std::max(24.0f, pUi->TextRender()->TextWidth(10.0f, pBadgeText) + 12.0f);
	TitleContent.VSplitRight(BadgeW, &NameRect, &BadgeRect);
	BadgeRect.HMargin(4.0f, &BadgeRect);
	NameRect.VSplitRight(6.0f, &NameRect, nullptr);

	// Client window title
	SLabelProperties TitleProps;
	TitleProps.m_MaxWidth = NameRect.w;
	TitleProps.m_EllipsisAtEnd = true;
	pUi->DoLabel(&NameRect, GroupName(Group), 12.5f, TEXTALIGN_ML, TitleProps);

	// Match/tab count pill
	BadgeRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.09f), IGraphics::CORNER_ALL, 3.0f);
	SLabelProperties BadgeProps;
	BadgeProps.SetColor(ColorRGBA(0.84f, 0.84f, 0.84f, 1.0f));
	pUi->DoLabel(&BadgeRect, pBadgeText, 10.0f, TEXTALIGN_MC, BadgeProps);

	// Minimize/expand window button
	static char s_aTitleBtnIds[SETTINGS_NAV_GROUP_COUNT];
	const bool TitleHot = ClipInteractive && pUi->HotItem() == &s_aTitleBtnIds[Group];
	MinBtn.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, TitleHot ? 0.24f : 0.10f), IGraphics::CORNER_ALL, 3.0f);
	pUi->DoLabel(&MinBtn, Collapsed ? "+" : "-", 11.5f, TEXTALIGN_MC);

	if(ClipInteractive && pUi->DoButtonLogic(&s_aTitleBtnIds[Group], 0, &TitleBar, BUTTONFLAG_LEFT))
		gs_aClientCollapsed[Group] = !gs_aClientCollapsed[Group];

	if(!Collapsed)
		DrawUiBlock(&OutBodyRect, IGraphics::CORNER_B, 5.0f);
}

static void RenderOverviewWindows(CMenus *pMenus, CUi *pUi, const CUIRect &Workspace, float &TotalHeight)
{
	static const int s_aJcLeaves[] = {
		SETTINGS_NAV_LEAF_JC_VISUALS,
		SETTINGS_NAV_LEAF_JC_GAMEPLAY,
		SETTINGS_NAV_LEAF_JC_OTHERS,
		SETTINGS_NAV_LEAF_JC_CONFIG,
	};
	static const int s_aBcLeaves[] = {
		SETTINGS_NAV_LEAF_BC_VISUALS,
		SETTINGS_NAV_LEAF_BC_GAMEPLAY,
		SETTINGS_NAV_LEAF_BC_OTHERS,
		SETTINGS_NAV_LEAF_BC_CONFIGS,
		SETTINGS_NAV_LEAF_BC_INFO,
	};
	static const int s_aTcLeaves[] = {
		SETTINGS_NAV_LEAF_TC_SETTINGS,
		SETTINGS_NAV_LEAF_TC_BIND_WHEEL,
		SETTINGS_NAV_LEAF_TC_WAR_LIST,
		SETTINGS_NAV_LEAF_TC_CHAT_BINDS,
		SETTINGS_NAV_LEAF_TC_STATUS_BAR,
		SETTINGS_NAV_LEAF_TC_PROFILE,
		SETTINGS_NAV_LEAF_TC_CONFIGS,
		SETTINGS_NAV_LEAF_TC_INFO,
	};
	static const int s_aDdLeaves[] = {
		SETTINGS_NAV_LEAF_GENERAL,
		SETTINGS_NAV_LEAF_TEE,
		SETTINGS_NAV_LEAF_APPEARANCE,
		SETTINGS_NAV_LEAF_CONTROLS,
		SETTINGS_NAV_LEAF_GRAPHICS,
		SETTINGS_NAV_LEAF_SOUND,
		SETTINGS_NAV_LEAF_DDNET,
		SETTINGS_NAV_LEAF_ASSETS,
	};

	const float ColGap = 12.0f;
	const float WinGap = 12.0f;
	const float TitleBarH = 24.0f;
	const float BodyPad = 7.0f;
	const float BtnH = 24.0f;
	const float BtnGap = 5.0f;

	CUIRect LeftCol, RightCol;
	Workspace.VSplitMid(&LeftCol, &RightCol, ColGap);
	float aColY[2] = {Workspace.y, Workspace.y};
	const float aColX[2] = {LeftCol.x, RightCol.x};
	const float aColW[2] = {LeftCol.w, RightCol.w};

	static CButtonContainer s_aQuickLeafBtns[SETTINGS_NAV_LEAF_COUNT];

	for(int idx = 0; idx < 4; ++idx)
	{
		const int Group = gs_aClientOrder[idx];
		const int *pLeaves = nullptr;
		int LeafCount = 0;
		if(Group == SETTINGS_NAV_GROUP_JUSTCLIENT)
		{
			pLeaves = s_aJcLeaves;
			LeafCount = (int)std::size(s_aJcLeaves);
		}
		else if(Group == SETTINGS_NAV_GROUP_BESTCLIENT)
		{
			pLeaves = s_aBcLeaves;
			LeafCount = (int)std::size(s_aBcLeaves);
		}
		else if(Group == SETTINGS_NAV_GROUP_TCLIENT)
		{
			pLeaves = s_aTcLeaves;
			LeafCount = (int)std::size(s_aTcLeaves);
		}
		else
		{
			pLeaves = s_aDdLeaves;
			LeafCount = (int)std::size(s_aDdLeaves);
		}

		std::vector<int> vVisible;
		vVisible.reserve(LeafCount);
		for(int i = 0; i < LeafCount; ++i)
		{
			if(IsLeafVisible(pLeaves[i], g_Config.m_TcTClientSettingsTabs, g_Config.m_BcBestClientSettingsTabs))
				vVisible.push_back(pLeaves[i]);
		}

		const bool Collapsed = gs_aClientCollapsed[Group];
		const int NumRows = ((int)vVisible.size() + 1) / 2;
		const float BodyH = Collapsed ? 0.0f : (BodyPad * 2.0f + NumRows * BtnH + std::max(0, NumRows - 1) * BtnGap);
		const float WinH = 2.0f + TitleBarH + (Collapsed ? 0.0f : (1.0f + BodyH));

		const int Col = aColY[0] <= aColY[1] ? 0 : 1;
		CUIRect WinRect = {aColX[Col], aColY[Col], aColW[Col], WinH};
		aColY[Col] += WinH + WinGap;

		char aBadge[32];
		str_format(aBadge, sizeof(aBadge), "%d", (int)vVisible.size());

		const bool Visible = !gs_ResultsScroll.RectClipped(WinRect);
		CUIRect BodyRect;
		if(Visible)
			DrawWindowChrome(pUi, WinRect, Group, aBadge, Collapsed, !pUi->IsPopupOpen(), BodyRect);

		if(Visible && !Collapsed)
		{
			CUIRect Grid;
			BodyRect.Margin(BodyPad, &Grid);
			const float CellW = (Grid.w - BtnGap) * 0.5f;
			for(size_t i = 0; i < vVisible.size(); ++i)
			{
				const int Row = (int)(i / 2);
				const int CellCol = (int)(i % 2);
				CUIRect Btn = {
					Grid.x + CellCol * (CellW + BtnGap),
					Grid.y + Row * (BtnH + BtnGap),
					CellW,
					BtnH,
				};
				if(gs_ResultsScroll.RectClipped(Btn))
					continue;
				const int Leaf = vVisible[i];
				if(pMenus->DoButton_Menu(&s_aQuickLeafBtns[Leaf], LeafLabel(Leaf), 0, &Btn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 4.0f))
				{
					CloseSearchTab();
					ApplyLeaf(pMenus, Leaf);
					return;
				}
			}
		}
	}

	TotalHeight = std::max(aColY[0], aColY[1]) - Workspace.y;
}

static void DrawResultRow(CMenus *pMenus, CUi *pUi, const CUIRect &RowRect, int CatalogIndex, bool &OutNavigated)
{
	const SEntry &Entry = gs_aCatalog[CatalogIndex];
	const bool Active = !pUi->IsPopupOpen();
	const bool Hot = Active && pUi->HotItem() == &gs_aCatalog[CatalogIndex];

	DrawUiButton(&RowRect, ColorRGBA(1.0f, 1.0f, 1.0f, Hot ? 0.28f : 0.11f), Hot, IGraphics::CORNER_ALL, 4.0f);

	CUIRect Content = RowRect;
	Content.VMargin(7.0f, &Content);

	CUIRect NameRect, PathRect;
	Content.VSplitRight(Content.w * 0.38f, &NameRect, &PathRect);
	NameRect.VSplitRight(6.0f, &NameRect, nullptr);

	SLabelProperties NameProps;
	NameProps.m_MaxWidth = NameRect.w;
	NameProps.m_EllipsisAtEnd = true;
	pUi->DoLabel(&NameRect, CatalogText(Entry, Entry.m_pName), 11.5f, TEXTALIGN_ML, NameProps);

	char aSubPath[160];
	FormatSubPath(Entry, aSubPath, sizeof(aSubPath));
	SLabelProperties PathProps;
	PathProps.SetColor(ColorRGBA(0.76f, 0.76f, 0.76f, 1.0f));
	PathProps.m_MaxWidth = PathRect.w;
	PathProps.m_EllipsisAtEnd = true;
	pUi->DoLabel(&PathRect, aSubPath, 9.5f, TEXTALIGN_MR, PathProps);

	if(Active && pUi->DoButtonLogic(&gs_aCatalog[CatalogIndex], 0, &RowRect, BUTTONFLAG_LEFT))
	{
		NavigateTo(pMenus, Entry);
		OutNavigated = true;
	}
}

void RenderSearchTab(CMenus *pMenus, CUi *pUi, CGameClient *pGameClient, CUIRect MainView)
{
	if(!pUi->IsPopupOpen() && !pGameClient->m_GameConsole.IsActive() && pUi->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
	{
		CloseSearchTab();
		return;
	}

	if(gs_ForceSearchFocus)
	{
		pUi->SetActiveItem(&gs_SearchInput);
		gs_SearchInput.SelectAll();
		gs_ForceSearchFocus = false;
	}

	// Top bar: native DDNet search input + Back button
	CUIRect HeaderRow, SearchBar, BackBtn;
	MainView.HSplitTop(24.0f, &HeaderRow, &MainView);
	HeaderRow.VSplitRight(84.0f, &SearchBar, &BackBtn);
	SearchBar.VSplitRight(8.0f, &SearchBar, nullptr);

	pUi->DoEditBox_Search(&gs_SearchInput, &SearchBar, 13.0f, !pUi->IsPopupOpen() && !pGameClient->m_GameConsole.IsActive());

	static CButtonContainer s_BackBtn;
	if(pMenus->DoButton_Menu(&s_BackBtn, Localize("Back"), 0, &BackBtn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f))
	{
		CloseSearchTab();
		return;
	}

	const char *pQuery = gs_SearchInput.GetString();
	if(str_comp(pQuery, gs_aLastQuery) != 0)
	{
		str_copy(gs_aLastQuery, pQuery, sizeof(gs_aLastQuery));
		for(bool &Collapsed : gs_aClientCollapsed)
			Collapsed = false;
	}

	// Filter catalog grouped by client
	std::array<std::vector<int>, SETTINGS_NAV_GROUP_COUNT> aGrouped;
	int TotalMatches = 0;
	int MatchedClients = 0;
	if(pQuery[0] != '\0')
	{
		for(int i = 0; i < (int)std::size(gs_aCatalog); ++i)
		{
			if(!EntryMatches(gs_aCatalog[i], pQuery))
				continue;
			const int Group = GroupForLeaf(gs_aCatalog[i].m_Leaf);
			if(Group < 0 || Group >= SETTINGS_NAV_GROUP_COUNT)
				continue;
			aGrouped[Group].push_back(i);
			TotalMatches++;
		}
		for(int Group : gs_aClientOrder)
		{
			if(!aGrouped[Group].empty())
				MatchedClients++;
		}
	}

	// Status bar
	CUIRect StatusRow;
	MainView.HSplitTop(6.0f, nullptr, &MainView);
	MainView.HSplitTop(16.0f, &StatusRow, &MainView);
	MainView.HSplitTop(8.0f, nullptr, &MainView);

	SLabelProperties StatusProps;
	StatusProps.SetColor(ColorRGBA(0.78f, 0.78f, 0.78f, 1.0f));
	if(pQuery[0] == '\0')
	{
		pUi->DoLabel(&StatusRow, "Type to search all settings across JustClient, BestClient, TClient & DDNet — or pick a client section below", 11.0f, TEXTALIGN_ML, StatusProps);
	}
	else if(TotalMatches == 0)
	{
		char aStatus[160];
		str_format(aStatus, sizeof(aStatus), "No settings matching \"%s\"", pQuery);
		pUi->DoLabel(&StatusRow, aStatus, 11.0f, TEXTALIGN_ML, StatusProps);
	}
	else
	{
		char aStatus[128];
		str_format(aStatus, sizeof(aStatus), "%d %s across %d %s",
			TotalMatches,
			TotalMatches == 1 ? "setting" : "settings",
			MatchedClients,
			MatchedClients == 1 ? "client" : "clients");
		pUi->DoLabel(&StatusRow, aStatus, 11.0f, TEXTALIGN_ML, StatusProps);
	}

	// Scrollable desktop-window workspace
	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 48.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	gs_ResultsScroll.Begin(&MainView, &ScrollParams);
	MainView.VSplitLeft(2.0f, nullptr, &MainView);
	MainView.VSplitRight(6.0f, &MainView, nullptr);

	float TotalHeight = 0.0f;
	if(pQuery[0] == '\0')
	{
		RenderOverviewWindows(pMenus, pUi, MainView, TotalHeight);
	}
	else if(TotalMatches == 0)
	{
		CUIRect EmptyBox = {MainView.x, MainView.y + 8.0f, MainView.w, 64.0f};
		DrawUiBlock(&EmptyBox, IGraphics::CORNER_ALL, 8.0f);
		SLabelProperties EmptyProps;
		EmptyProps.SetColor(ColorRGBA(0.8f, 0.8f, 0.8f, 1.0f));
		pUi->DoLabel(&EmptyBox, Localize("No results"), 13.5f, TEXTALIGN_MC, EmptyProps);
		TotalHeight = 80.0f;
	}
	else
	{
		const float ColGap = 12.0f;
		const float WinGap = 12.0f;
		const float TitleBarH = 24.0f;
		const float BodyPad = 6.0f;
		const float RowH = 24.0f;
		const float RowGap = 3.0f;

		bool Navigated = false;

		if(MatchedClients == 1)
		{
			// Single matching client: wide desktop window with 2 internal columns when > 5 matches
			int OnlyGroup = SETTINGS_NAV_GROUP_JUSTCLIENT;
			for(int Group : gs_aClientOrder)
			{
				if(!aGrouped[Group].empty())
				{
					OnlyGroup = Group;
					break;
				}
			}
			const auto &vEntries = aGrouped[OnlyGroup];
			const bool Collapsed = gs_aClientCollapsed[OnlyGroup];
			const bool TwoCols = vEntries.size() > 5;
			const int NumRows = TwoCols ? (((int)vEntries.size() + 1) / 2) : (int)vEntries.size();
			const float BodyH = Collapsed ? 0.0f : (BodyPad * 2.0f + NumRows * RowH + std::max(0, NumRows - 1) * RowGap);
			const float WinH = 2.0f + TitleBarH + (Collapsed ? 0.0f : (1.0f + BodyH));

			CUIRect WinRect = {MainView.x, MainView.y, MainView.w, WinH};
			char aBadge[32];
			str_format(aBadge, sizeof(aBadge), "%d", (int)vEntries.size());

			CUIRect BodyRect;
			if(!gs_ResultsScroll.RectClipped(WinRect))
				DrawWindowChrome(pUi, WinRect, OnlyGroup, aBadge, Collapsed, !pUi->IsPopupOpen(), BodyRect);

			if(!Collapsed && !gs_ResultsScroll.RectClipped(WinRect))
			{
				CUIRect Inner;
				BodyRect.Margin(BodyPad, &Inner);
				const float CellGap = 6.0f;
				const float CellW = TwoCols ? ((Inner.w - CellGap) * 0.5f) : Inner.w;
				for(size_t i = 0; i < vEntries.size() && !Navigated; ++i)
				{
					const int Row = TwoCols ? (int)(i / 2) : (int)i;
					const int Col = TwoCols ? (int)(i % 2) : 0;
					CUIRect RowRect = {
						Inner.x + Col * (CellW + CellGap),
						Inner.y + Row * (RowH + RowGap),
						CellW,
						RowH,
					};
					if(gs_ResultsScroll.RectClipped(RowRect))
						continue;
					DrawResultRow(pMenus, pUi, RowRect, vEntries[i], Navigated);
				}
			}
			TotalHeight = WinH + WinGap;
		}
		else
		{
			// 2..4 matching clients: balanced 2-column desktop-window masonry
			CUIRect LeftCol, RightCol;
			MainView.VSplitMid(&LeftCol, &RightCol, ColGap);
			float aColY[2] = {MainView.y, MainView.y};
			const float aColX[2] = {LeftCol.x, RightCol.x};
			const float aColW[2] = {LeftCol.w, RightCol.w};

			for(int Group : gs_aClientOrder)
			{
				if(Navigated)
					break;
				const auto &vEntries = aGrouped[Group];
				if(vEntries.empty())
					continue;

				const bool Collapsed = gs_aClientCollapsed[Group];
				const int Count = (int)vEntries.size();
				const float BodyH = Collapsed ? 0.0f : (BodyPad * 2.0f + Count * RowH + std::max(0, Count - 1) * RowGap);
				const float WinH = 2.0f + TitleBarH + (Collapsed ? 0.0f : (1.0f + BodyH));

				const int Col = aColY[0] <= aColY[1] ? 0 : 1;
				CUIRect WinRect = {aColX[Col], aColY[Col], aColW[Col], WinH};
				aColY[Col] += WinH + WinGap;

				char aBadge[32];
				str_format(aBadge, sizeof(aBadge), "%d", Count);

				if(gs_ResultsScroll.RectClipped(WinRect))
					continue;

				CUIRect BodyRect;
				DrawWindowChrome(pUi, WinRect, Group, aBadge, Collapsed, !pUi->IsPopupOpen(), BodyRect);
				if(Collapsed)
					continue;

				CUIRect Inner;
				BodyRect.Margin(BodyPad, &Inner);
				for(int i = 0; i < Count && !Navigated; ++i)
				{
					CUIRect RowRect = {
						Inner.x,
						Inner.y + i * (RowH + RowGap),
						Inner.w,
						RowH,
					};
					if(gs_ResultsScroll.RectClipped(RowRect))
						continue;
					DrawResultRow(pMenus, pUi, RowRect, vEntries[i], Navigated);
				}
			}

			TotalHeight = std::max(aColY[0], aColY[1]) - MainView.y;
		}
	}

	CUIRect Bounds = {MainView.x, MainView.y, MainView.w, TotalHeight + 4.0f};
	gs_ResultsScroll.AddRect(Bounds);
	gs_ResultsScroll.End();
}

void Update(float DeltaTime)
{
	gs_pBlockHighlightDrawn = nullptr;
	if(gs_HighlightTime <= 0.0f)
		return;
	gs_HighlightTime -= DeltaTime;
	if(gs_HighlightTime <= 0.0f)
	{
		gs_HighlightTime = 0.0f;
		gs_pHighlightId = nullptr;
		gs_PendingScroll = false;
	}
}

static float HighlightAlpha()
{
	if(gs_HighlightTime <= 0.0f || !gs_pHighlightId)
		return 0.0f;
	const float T = gs_HighlightTime / HIGHLIGHT_DURATION;
	if(T > 0.7f)
		return 1.0f;
	return std::clamp(T / 0.7f, 0.0f, 1.0f);
}

static void ApplyHighlight(const CUIRect *pRect)
{
	const float Alpha = HighlightAlpha();
	if(Alpha <= 0.0f)
		return;

	CUIRect Glow = *pRect;
	Glow.Draw(ColorRGBA(HIGHLIGHT_COLOR.r, HIGHLIGHT_COLOR.g, HIGHLIGHT_COLOR.b, 0.18f * Alpha), IGraphics::CORNER_ALL, 4.0f);
	Glow.DrawOutline(ColorRGBA(HIGHLIGHT_COLOR.r, HIGHLIGHT_COLOR.g, HIGHLIGHT_COLOR.b, Alpha));

	if(gs_PendingScroll && gs_pActiveScroll)
	{
		gs_pActiveScroll->AddRect(*pRect, false);
		gs_pActiveScroll->ScrollHere(CScrollRegion::SCROLLHERE_CENTER, true);
		gs_PendingScroll = false;
	}
}

void DrawBlockHighlight(const void *pId, const CUIRect *pRect)
{
	if(!pId || !pRect || pId != gs_pHighlightId)
		return;
	gs_pBlockHighlightDrawn = pId;
	ApplyHighlight(pRect);
}

void DrawItemHighlight(const void *pId, const CUIRect *pRect)
{
	if(!pId || !pRect || pId != gs_pHighlightId)
		return;
	if(pId == gs_pBlockHighlightDrawn)
		return;
	ApplyHighlight(pRect);
}

void SetActiveScrollRegion(CScrollRegion *pRegion)
{
	if(!pRegion)
		return;
	gs_vScrollStack.push_back(pRegion);
	gs_pActiveScroll = pRegion;
}

void ClearActiveScrollRegion(CScrollRegion *pRegion)
{
	if(!pRegion)
		return;
	for(int i = (int)gs_vScrollStack.size() - 1; i >= 0; --i)
	{
		if(gs_vScrollStack[i] != pRegion)
			continue;
		gs_vScrollStack.erase(gs_vScrollStack.begin() + i);
		break;
	}
	gs_pActiveScroll = gs_vScrollStack.empty() ? nullptr : gs_vScrollStack.back();
}

} // namespace BestClientSettingsSearch
