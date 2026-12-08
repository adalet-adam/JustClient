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
static int gs_SelectedClientFilter = -1; // -1 = All, otherwise SETTINGS_NAV_GROUP_*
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
	case SETTINGS_NAV_LEAF_JC_INPUT: return "Input & Latency";
	case SETTINGS_NAV_LEAF_JC_VISUALS: return "Visuals & FX";
	case SETTINGS_NAV_LEAF_JC_CAMERAS: return "Cameras & Map";
	case SETTINGS_NAV_LEAF_JC_MEDIA: return "Clips & Audio";
	case SETTINGS_NAV_LEAF_JC_SOCIAL: return "Social & QoL";
	case SETTINGS_NAV_LEAF_JC_CONFIG: return "Config";
	case SETTINGS_NAV_LEAF_JC_INFO: return "Info";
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
		gs_SelectedClientFilter = -1;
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

static void RenderOverviewSections(CMenus *pMenus, CUi *pUi, const CUIRect &Workspace, float &TotalHeight)
{
	static const int s_aJcLeaves[] = {
		SETTINGS_NAV_LEAF_JC_INPUT,
		SETTINGS_NAV_LEAF_JC_VISUALS,
		SETTINGS_NAV_LEAF_JC_CAMERAS,
		SETTINGS_NAV_LEAF_JC_MEDIA,
		SETTINGS_NAV_LEAF_JC_SOCIAL,
		SETTINGS_NAV_LEAF_JC_CONFIG,
		SETTINGS_NAV_LEAF_JC_INFO,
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

	const float ColGap = 14.0f;
	const float SectionGap = 12.0f;
	const float BoxPad = 10.0f;
	const float HeadlineH = 22.0f;
	const float HeadlineGap = 6.0f;
	const float BtnH = 22.0f;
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
			if(IsLeafVisible(pLeaves[i], g_Config.m_TcTClientSettingsTabs, g_Config.m_BcBestClientSettingsTabs, g_Config.m_JcSettingsTabs))
				vVisible.push_back(pLeaves[i]);
		}

		const int NumRows = ((int)vVisible.size() + 1) / 2;
		const float SectionH = BoxPad * 2.0f + HeadlineH + HeadlineGap + NumRows * BtnH + std::max(0, NumRows - 1) * BtnGap;

		const int Col = aColY[0] <= aColY[1] ? 0 : 1;
		CUIRect SectionRect = {aColX[Col], aColY[Col], aColW[Col], SectionH};
		aColY[Col] += SectionH + SectionGap;

		if(gs_ResultsScroll.RectClipped(SectionRect))
			continue;

		// Default DDNet translucent section panel (no extra window chrome or borders)
		DrawUiBlock(&SectionRect, IGraphics::CORNER_ALL, 5.0f);

		CUIRect Inner;
		SectionRect.Margin(BoxPad, &Inner);

		CUIRect Header;
		Inner.HSplitTop(HeadlineH, &Header, &Inner);
		pUi->DoLabel(&Header, GroupName(Group), 16.0f, TEXTALIGN_ML);
		Inner.HSplitTop(HeadlineGap, nullptr, &Inner);

		const float CellW = (Inner.w - BtnGap) * 0.5f;
		for(size_t i = 0; i < vVisible.size(); ++i)
		{
			const int Row = (int)(i / 2);
			const int CellCol = (int)(i % 2);
			CUIRect Btn = {
				Inner.x + CellCol * (CellW + BtnGap),
				Inner.y + Row * (BtnH + BtnGap),
				CellW,
				BtnH,
			};
			if(gs_ResultsScroll.RectClipped(Btn))
				continue;
			const int Leaf = vVisible[i];
			if(pMenus->DoButton_Menu(&s_aQuickLeafBtns[Leaf], LeafLabel(Leaf), 0, &Btn, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_ALL, 5.0f))
			{
				CloseSearchTab();
				ApplyLeaf(pMenus, Leaf);
				return;
			}
		}
	}

	TotalHeight = std::max(aColY[0], aColY[1]) - Workspace.y;
}

static void DrawResultRow(CMenus *pMenus, CUi *pUi, const CUIRect &RowRect, int CatalogIndex, int VisualRowIndex, bool ShowClientPrefix, bool &OutNavigated)
{
	const SEntry &Entry = gs_aCatalog[CatalogIndex];
	const bool Active = !pUi->IsPopupOpen();
	const bool Hot = Active && pUi->HotItem() == &gs_aCatalog[CatalogIndex];

	// Native DDNet list row styling (subtle alternating stripes + standard white hover highlight)
	if(Hot)
		RowRect.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.16f), IGraphics::CORNER_ALL, 3.0f);
	else if((VisualRowIndex & 1) != 0)
		RowRect.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.14f), IGraphics::CORNER_ALL, 3.0f);

	CUIRect Content = RowRect;
	Content.VMargin(8.0f, &Content);

	CUIRect NameRect, PathRect;
	Content.VSplitRight(Content.w * 0.40f, &NameRect, &PathRect);
	NameRect.VSplitRight(8.0f, &NameRect, nullptr);

	SLabelProperties NameProps;
	NameProps.m_MaxWidth = NameRect.w;
	NameProps.m_EllipsisAtEnd = true;
	pUi->DoLabel(&NameRect, CatalogText(Entry, Entry.m_pName), 11.5f, TEXTALIGN_ML, NameProps);

	char aSubPath[192];
	char aRawPath[160];
	FormatSubPath(Entry, aRawPath, sizeof(aRawPath));
	if(ShowClientPrefix)
		str_format(aSubPath, sizeof(aSubPath), "%s > %s", GroupLabel(Entry.m_Leaf), aRawPath);
	else
		str_copy(aSubPath, aRawPath, sizeof(aSubPath));

	SLabelProperties PathProps;
	PathProps.SetColor(ColorRGBA(0.75f, 0.75f, 0.75f, 1.0f));
	PathProps.m_MaxWidth = PathRect.w;
	PathProps.m_EllipsisAtEnd = true;
	pUi->DoLabel(&PathRect, aSubPath, 10.0f, TEXTALIGN_MR, PathProps);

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
	MainView.HSplitTop(22.0f, &HeaderRow, &MainView);
	HeaderRow.VSplitRight(80.0f, &SearchBar, &BackBtn);
	SearchBar.VSplitRight(8.0f, &SearchBar, nullptr);

	pUi->DoEditBox_Search(&gs_SearchInput, &SearchBar, 12.0f, !pUi->IsPopupOpen() && !pGameClient->m_GameConsole.IsActive());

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
		gs_SelectedClientFilter = -1;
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
		if(gs_SelectedClientFilter >= 0 && (gs_SelectedClientFilter >= SETTINGS_NAV_GROUP_COUNT || aGrouped[gs_SelectedClientFilter].empty()))
			gs_SelectedClientFilter = -1;
	}

	// Status line
	CUIRect StatusRow;
	MainView.HSplitTop(6.0f, nullptr, &MainView);
	MainView.HSplitTop(16.0f, &StatusRow, &MainView);
	MainView.HSplitTop(8.0f, nullptr, &MainView);

	SLabelProperties StatusProps;
	StatusProps.SetColor(ColorRGBA(0.76f, 0.76f, 0.76f, 1.0f));
	if(pQuery[0] == '\0')
	{
		pUi->DoLabel(&StatusRow, "Type to search settings or choose a section below", 11.0f, TEXTALIGN_ML, StatusProps);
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
		str_format(aStatus, sizeof(aStatus), "%d %s found",
			TotalMatches,
			TotalMatches == 1 ? "setting" : "settings");
		pUi->DoLabel(&StatusRow, aStatus, 11.0f, TEXTALIGN_ML, StatusProps);
	}

	// Overview mode: clean default DDNet 2-column sections
	if(pQuery[0] == '\0')
	{
		CScrollRegionParams ScrollParams;
		ScrollParams.m_ScrollUnit = 48.0f;
		ScrollParams.m_ScrollbarMargin = 5.0f;
		gs_ResultsScroll.Begin(&MainView, &ScrollParams);
		MainView.VSplitRight(5.0f, &MainView, nullptr);

		float TotalHeight = 0.0f;
		RenderOverviewSections(pMenus, pUi, MainView, TotalHeight);

		CUIRect Bounds = {MainView.x, MainView.y, MainView.w, TotalHeight + 4.0f};
		gs_ResultsScroll.AddRect(Bounds);
		gs_ResultsScroll.End();
		return;
	}

	// Empty search results
	if(TotalMatches == 0)
	{
		CUIRect EmptyBox;
		MainView.HSplitTop(60.0f, &EmptyBox, nullptr);
		DrawUiBlock(&EmptyBox, IGraphics::CORNER_ALL, 5.0f);
		SLabelProperties EmptyProps;
		EmptyProps.SetColor(ColorRGBA(0.78f, 0.78f, 0.78f, 1.0f));
		pUi->DoLabel(&EmptyBox, Localize("No results"), 13.0f, TEXTALIGN_MC, EmptyProps);
		return;
	}

	// Native DDNet filter tabs above the list when matches span multiple clients
	const bool ShowFilterTabs = (MatchedClients > 1);
	if(ShowFilterTabs)
	{
		struct SFilterTab
		{
			int m_Group; // -1 = All
			int m_Count;
		};
		std::vector<SFilterTab> vTabs;
		vTabs.push_back({-1, TotalMatches});
		for(int Group : gs_aClientOrder)
		{
			if(!aGrouped[Group].empty())
				vTabs.push_back({Group, (int)aGrouped[Group].size()});
		}

		CUIRect TabBar;
		MainView.HSplitTop(24.0f, &TabBar, &MainView);
		static CButtonContainer s_aFilterTabBtns[SETTINGS_NAV_GROUP_COUNT + 1];
		const float TabW = TabBar.w / (float)vTabs.size();
		CUIRect TabCursor = TabBar;
		for(size_t t = 0; t < vTabs.size(); ++t)
		{
			CUIRect TabBtn;
			TabCursor.VSplitLeft(TabW, &TabBtn, &TabCursor);
			const int Group = vTabs[t].m_Group;
			char aTabLabel[64];
			if(Group < 0)
				str_format(aTabLabel, sizeof(aTabLabel), "%s (%d)", Localize("All"), vTabs[t].m_Count);
			else
				str_format(aTabLabel, sizeof(aTabLabel), "%s (%d)", GroupName(Group), vTabs[t].m_Count);
			const int Corners = (t == 0) ? IGraphics::CORNER_TL : (t + 1 == vTabs.size() ? IGraphics::CORNER_TR : IGraphics::CORNER_NONE);
			const int BtnIdx = Group < 0 ? 0 : (Group + 1);
			if(pMenus->DoButton_MenuTab(&s_aFilterTabBtns[BtnIdx], aTabLabel, gs_SelectedClientFilter == Group, &TabBtn, Corners, nullptr, nullptr, nullptr, nullptr, 5.0f))
				gs_SelectedClientFilter = Group;
		}
	}

	// Native DDNet list container seamlessly joined to the filter tabs
	DrawUiBlock(&MainView, ShowFilterTabs ? IGraphics::CORNER_B : IGraphics::CORNER_ALL, 5.0f);

	CUIRect ListInner;
	MainView.Margin(6.0f, &ListInner);

	CScrollRegionParams ScrollParams;
	ScrollParams.m_ScrollUnit = 48.0f;
	ScrollParams.m_ScrollbarMargin = 5.0f;
	gs_ResultsScroll.Begin(&ListInner, &ScrollParams);
	ListInner.VSplitRight(5.0f, &ListInner, nullptr);

	const float GroupHeaderH = 22.0f;
	const float RowH = 22.0f;
	const float RowGap = 2.0f;
	const float GroupGap = 8.0f;

	float CurY = ListInner.y;
	bool Navigated = false;
	const bool ShowGroupHeaders = (gs_SelectedClientFilter < 0 && MatchedClients > 1);

	for(int Group : gs_aClientOrder)
	{
		if(Navigated)
			break;
		if(gs_SelectedClientFilter >= 0 && gs_SelectedClientFilter != Group)
			continue;
		const auto &vEntries = aGrouped[Group];
		if(vEntries.empty())
			continue;

		if(ShowGroupHeaders)
		{
			if(CurY > ListInner.y)
				CurY += GroupGap;

			CUIRect GroupHdr = {ListInner.x, CurY, ListInner.w, GroupHeaderH};
			CurY += GroupHeaderH + 3.0f;
			if(!gs_ResultsScroll.RectClipped(GroupHdr))
			{
				CUIRect TitleR, CountR;
				GroupHdr.VSplitRight(48.0f, &TitleR, &CountR);
				TitleR.VSplitLeft(4.0f, nullptr, &TitleR);
				pUi->DoLabel(&TitleR, GroupName(Group), 14.0f, TEXTALIGN_ML);

				char aCnt[24];
				str_format(aCnt, sizeof(aCnt), "(%d)", (int)vEntries.size());
				SLabelProperties CntProps;
				CntProps.SetColor(ColorRGBA(0.70f, 0.70f, 0.70f, 1.0f));
				pUi->DoLabel(&CountR, aCnt, 10.5f, TEXTALIGN_MR, CntProps);

				// Subtle DDNet divider hairline under group label
				CUIRect Divider = {GroupHdr.x + 4.0f, GroupHdr.y + GroupHdr.h - 1.0f, GroupHdr.w - 8.0f, 1.0f};
				Divider.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.12f), IGraphics::CORNER_NONE, 0.0f);
			}
		}

		for(size_t i = 0; i < vEntries.size() && !Navigated; ++i)
		{
			CUIRect RowRect = {ListInner.x, CurY, ListInner.w, RowH};
			CurY += RowH + RowGap;
			if(gs_ResultsScroll.RectClipped(RowRect))
				continue;
			DrawResultRow(pMenus, pUi, RowRect, vEntries[i], (int)i, !ShowGroupHeaders && gs_SelectedClientFilter < 0, Navigated);
		}
	}

	CUIRect Bounds = {ListInner.x, ListInner.y, ListInner.w, (CurY - ListInner.y) + 4.0f};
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
