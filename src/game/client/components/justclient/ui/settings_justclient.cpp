/* (c) Magnus Auvinen. See licence.txt in the root of the distribution for more information. */
/* If you are missing that file, acquire a complete release at teeworlds.com.                */
#include <game/client/components/menus.h>

#include <base/dbg.h>
#include <base/math.h>
#include <base/str.h>

#include <engine/config.h>
#include <engine/font_icons.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/storage.h>

#include <game/client/components/bestclient/inputs.h>
#include <game/client/components/bestclient/settings_search.h>
#include <game/client/components/bestclient/ui_theme/settings_nav.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/client/ui_scrollregion.h>
#include <game/localization.h>

#include <algorithm>
#include <string>
#include <vector>

void CMenus::RenderSettingsJustClient(CUIRect MainView)
{
	constexpr int JC_TAB_COUNT = 7;
	constexpr int JC_TAB_INFO = 6;
	auto IsJcTabHidden = [](int Tab) -> bool {
		return Tab >= 0 && Tab < JC_TAB_INFO && ((g_Config.m_JcSettingsTabs & (1 << Tab)) != 0);
	};
	m_JustClientSettingsTab = std::clamp(m_JustClientSettingsTab, 0, JC_TAB_COUNT - 1);
	if(IsJcTabHidden(m_JustClientSettingsTab))
	{
		for(int i = 0; i < JC_TAB_COUNT; ++i)
		{
			if(!IsJcTabHidden(i))
			{
				m_JustClientSettingsTab = i;
				break;
			}
		}
	}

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
		static CButtonContainer s_aJcTabs[JC_TAB_COUNT];
		static const char *s_apJcTabNames[JC_TAB_COUNT] = {"Input", "Visuals", "Cameras", "Clips & Audio", "Social & QoL", "Config", "Info"};
		int aVisibleTabs[JC_TAB_COUNT];
		int NumVisibleTabs = 0;
		int ActiveVisibleIdx = 0;
		for(int i = 0; i < JC_TAB_COUNT; i++)
		{
			if(IsJcTabHidden(i))
				continue;
			if(i == m_JustClientSettingsTab)
				ActiveVisibleIdx = NumVisibleTabs;
			aVisibleTabs[NumVisibleTabs++] = i;
		}
		const float TabGap = 4.0f;
		const float TabW = (TabBar.w - TabGap * std::max(0, NumVisibleTabs - 1)) / (float)std::max(1, NumVisibleTabs);
		const float TabBarLeft = TabBar.x;
		const float TabBarBottom = TabBar.y + TabBar.h;
		CUIRect TabCursor = TabBar;
		for(int v = 0; v < NumVisibleTabs; v++)
		{
			const int i = aVisibleTabs[v];
			CUIRect Btn;
			TabCursor.VSplitLeft(TabW, &Btn, &TabCursor);
			if(v < NumVisibleTabs - 1)
				TabCursor.VSplitLeft(TabGap, nullptr, &TabCursor);
			const int Corners = NumVisibleTabs == 1 ? IGraphics::CORNER_ALL : (v == 0 ? IGraphics::CORNER_L : (v == NumVisibleTabs - 1 ? IGraphics::CORNER_R : IGraphics::CORNER_NONE));
			if(DoButton_MenuTab(&s_aJcTabs[i], s_apJcTabNames[i], m_JustClientSettingsTab == i, &Btn, Corners, nullptr, nullptr, nullptr, nullptr, 4.0f))
				m_JustClientSettingsTab = i;
		}
		// Smooth animated underline indicator under active tab
		static float s_IndX = -1.0f;
		const float TargetIndX = ActiveVisibleIdx * (TabW + TabGap);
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

	// Tab 5 (Config) shows all JustClient config variables (TClient Configs style, DDNet default theme)
	if(m_JustClientSettingsTab == 5)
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

	// Shared UI row helpers (used across all JustClient feature tabs)
	auto NextRow = [&](CUIRect &Block, bool First, float BodyBottom, CUIRect &OutRow) -> bool {
		if(!First)
			Block.HSplitTop(MarginSmall, nullptr, &Block);
		Block.HSplitTop(LineSize, &OutRow, &Block);
		return (OutRow.y + OutRow.h <= BodyBottom);
	};

	auto AttachTooltip = [&](const void *pId, const CUIRect &Row, const char *pTip) {
		if(!pTip || pTip[0] == '\0')
			return;
		if(Ui()->MouseHovered(&Row) && !Ui()->IsPopupOpen() && Ui()->HotItem() == nullptr)
			Ui()->SetHotItem(pId);
		GameClient()->m_Tooltips.DoToolTip(pId, &Row, pTip, 260.0f);
	};

	auto AddCheck = [&](CUIRect &Block, bool First, float BodyBottom, const void *pId, const char *pLabel, int *pVal, const char *pTip = nullptr) {
		CUIRect Row;
		if(NextRow(Block, First, BodyBottom, Row))
		{
			DoButton_CheckBoxAutoVMarginAndSet(pId, pLabel, pVal, &Row, LineSize);
			BestClientSettingsSearch::DrawItemHighlight(pVal, &Row);
			AttachTooltip(pId, Row, pTip);
		}
	};

	auto AddSlider = [&](CUIRect &Block, bool First, float BodyBottom, const void *pId, int *pVal, const char *pLabel, int Min, int Max, const char *pSuffix = "", const char *pTip = nullptr) {
		CUIRect Row;
		if(NextRow(Block, First, BodyBottom, Row))
		{
			Ui()->DoScrollbarOption(pId, pVal, &Row, pLabel, Min, Max, &CUi::ms_LinearScrollbarScale, 0u, pSuffix);
			BestClientSettingsSearch::DrawItemHighlight(pVal, &Row);
			AttachTooltip(pId, Row, pTip);
		}
	};

	auto FindCommandBind = [&](const char *pCmd) -> CBindSlot {
		for(int Mod = 0; Mod < KeyModifier::COMBINATION_COUNT; ++Mod)
		{
			for(int Key = 0; Key < KEY_LAST; ++Key)
			{
				if(str_comp(GameClient()->m_Binds.Get(Key, Mod), pCmd) == 0)
					return CBindSlot(Key, Mod);
			}
		}
		return CBindSlot(KEY_UNKNOWN, KeyModifier::NONE);
	};

	auto AddCommandBind = [&](CUIRect &Block, bool First, float BodyBottom, CButtonContainer *pReaderId, CButtonContainer *pClearId, const char *pLabel, const char *pCmd, const char *pTip = nullptr) {
		CUIRect Row;
		if(!NextRow(Block, First, BodyBottom, Row))
			return;
		CUIRect LabelRect, BindRect;
		Row.VSplitMid(&LabelRect, &BindRect, MarginSmall);
		Ui()->DoLabel(&LabelRect, pLabel, 12.0f, TEXTALIGN_ML);
		const CBindSlot CurBind = FindCommandBind(pCmd);
		const auto Result = GameClient()->m_KeyBinder.DoKeyReader(pReaderId, pClearId, &BindRect, CurBind, false);
		if(!Result.m_Aborted && Result.m_Bind != CurBind)
		{
			if(CurBind.m_Key != KEY_UNKNOWN)
				GameClient()->m_Binds.Bind(CurBind.m_Key, "", false, CurBind.m_ModifierMask);
			if(Result.m_Bind.m_Key != KEY_UNKNOWN)
				GameClient()->m_Binds.Bind(Result.m_Bind.m_Key, pCmd, false, Result.m_Bind.m_ModifierMask);
		}
		AttachTooltip(pReaderId, Row, pTip);
	};

	// Tab 6 (Info): Default DDNet / BestClient / TClient style Info tab
	if(m_JustClientSettingsTab == 6)
	{
		CUIRect LeftView, RightView, LowerLeftView, Label, Button;
		MainView.HSplitTop(10.0f, nullptr, &MainView);
		MainView.HSplitTop(10.0f, nullptr, &MainView);
		MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);
		LeftView.VSplitLeft(MarginSmall, nullptr, &LeftView);
		RightView.VSplitRight(MarginSmall, &RightView, nullptr);
		LeftView.HSplitMid(&LeftView, &LowerLeftView, 0.0f);

		// Left Top: JustClient Links (ONLY GitHub & Discord)
		LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
		Ui()->DoLabel(&Label, "JustClient Links", HeadlineFontSize, TEXTALIGN_ML);
		LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);

		static CButtonContainer s_JcGitHubBtn, s_JcDiscordBtn;
		CUIRect BtnLeft, BtnRight;
		LeftView.HSplitTop(LineSize * 2.0f, &Button, &LeftView);
		Button.VSplitMid(&BtnLeft, &BtnRight, MarginSmall);
		if(DoButtonLineSize_Menu(&s_JcGitHubBtn, "GitHub", 0, &BtnLeft, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
			Client()->ViewLink("https://github.com/adalet-adam/JustClient");
		if(DoButtonLineSize_Menu(&s_JcDiscordBtn, "Discord", 0, &BtnRight, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
			Client()->ViewLink("https://discord.gg/NYeshFcJUM");

		// Left Bottom: Config Files (anchored to bottom of left column, matching BestClient/TClient)
		LeftView = LowerLeftView;
		LeftView.HSplitBottom(LineSize * 2.0f + MarginSmall * 2.0f + HeadlineFontSize, nullptr, &LeftView);
		LeftView.HSplitTop(HeadlineHeight, &Label, &LeftView);
		Ui()->DoLabel(&Label, Localize("Config Files"), HeadlineFontSize, TEXTALIGN_ML);
		LeftView.HSplitTop(MarginSmall, nullptr, &LeftView);

		char aBuf[128 + IO_MAX_PATH_LENGTH];
		LeftView.HSplitTop(LineSize * 2.0f, &Button, &LeftView);
		static CButtonContainer s_JcConfigBtn;
		if(DoButtonLineSize_Menu(&s_JcConfigBtn, "JustClient Settings", 0, &Button, LineSize, false, nullptr, IGraphics::CORNER_ALL, 5.0f, 0.0f, ColorRGBA(0.0f, 0.0f, 0.0f, 0.25f)))
		{
			Storage()->GetCompletePath(IStorage::TYPE_SAVE, s_aConfigDomains[ConfigDomain::JUSTCLIENT].m_aConfigPath, aBuf, sizeof(aBuf));
			Client()->ViewFile(aBuf);
		}

		// Right: JustClient Developer (adalet adam with perry skin + GitHub arrow)
		RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
		Ui()->DoLabel(&Label, "JustClient Developer", HeadlineFontSize, TEXTALIGN_ML);
		RightView.HSplitTop(MarginSmall * 2.0f, nullptr, &RightView);

		const float TeeSize = 64.0f;
		const float DevNameFontSize = 24.0f;
		const float CardSize = TeeSize + MarginSmall * 2.0f;
		CUIRect DevCardRect, TeeRect;
		RightView.HSplitTop(CardSize, &DevCardRect, &RightView);
		DevCardRect.VSplitLeft(CardSize, &TeeRect, &Label);
		Label.VSplitLeft(TextRender()->TextWidth(DevNameFontSize, "adalet adam"), &Label, &Button);
		Button.VSplitLeft(MarginSmall, nullptr, &Button);
		Button.w = DevNameFontSize;
		Button.h = DevNameFontSize;
		Button.y = Label.y + (Label.h / 2.0f - Button.h / 2.0f);
		Ui()->DoLabel(&Label, "adalet adam", DevNameFontSize, TEXTALIGN_ML);
		static CButtonContainer s_DevGithubBtn;
		if(Ui()->DoButton_FontIcon(&s_DevGithubBtn, FontIcon::ARROW_UP_RIGHT_FROM_SQUARE, 0, &Button, IGraphics::CORNER_ALL))
			Client()->ViewLink("https://github.com/adalet-adam");
		RenderDevSkin(TeeRect.Center(), TeeSize, "perry", "perry", false, 0, 0, 0, false, true);

		// Hide Settings Tabs (default DDNet style, matching BestClient/TClient Info tab)
		RightView.HSplitTop(MarginSmall * 3.0f, nullptr, &RightView);
		RightView.HSplitTop(HeadlineHeight, &Label, &RightView);
		Ui()->DoLabel(&Label, Localize("Hide Settings Tabs"), HeadlineFontSize, TEXTALIGN_ML);
		RightView.HSplitTop(MarginSmall, nullptr, &RightView);

		static const char *s_apHideableTabNames[JC_TAB_INFO] = {
			"Input & Latency",
			"Visuals & FX",
			"Cameras & Map",
			"Clips & Audio",
			"Social & QoL",
			"Config",
		};
		CUIRect LeftTabs, RightTabs;
		RightView.VSplitMid(&LeftTabs, &RightTabs, MarginSmall);
		static CButtonContainer s_aHideTabButtons[JC_TAB_INFO];
		for(int Tab = 0; Tab < JC_TAB_INFO; ++Tab)
		{
			int Hidden = (g_Config.m_JcSettingsTabs & (1 << Tab)) != 0 ? 1 : 0;
			CUIRect *pCol = (Tab % 2 == 0) ? &LeftTabs : &RightTabs;
			DoButton_CheckBoxAutoVMarginAndSet(&s_aHideTabButtons[Tab], s_apHideableTabNames[Tab], &Hidden, pCol, LineSize);
			if(Hidden)
				g_Config.m_JcSettingsTabs |= (1 << Tab);
			else
				g_Config.m_JcSettingsTabs &= ~(1 << Tab);
		}
		return;
	}

	// Tab 3 (Clips & Audio): Full-height Instant Clips on right + Per-Event Audio Mixer on left (no nested CScrollRegion around CListBox)
	if(m_JustClientSettingsTab == 3)
	{
		static bool s_ClipsInit = false;
		if(!s_ClipsInit)
		{
			s_ClipsInit = true;
			GameClient()->m_JustClient.RefreshClipList();
		}

		// Confirm modal state when opening/rendering a clip while connected to a server
		enum EClipConfirmAction
		{
			CLIP_CONFIRM_NONE = 0,
			CLIP_CONFIRM_PLAY,
			CLIP_CONFIRM_MP4,
			CLIP_CONFIRM_GIF,
			CLIP_CONFIRM_SAVE_GIF,
		};
		static int s_ConfirmAction = CLIP_CONFIRM_NONE;
		static std::string s_ConfirmDemoPath;
		static std::string s_ConfirmClipName;

		MainView.VSplitRight(5.0f, &MainView, nullptr);
		MainView.VSplitLeft(5.0f, nullptr, &MainView);

		CUIRect LeftView, RightView;
		MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);

		// Left: Audio Mixer (5 channel sliders smoothly reveal when enabled)
		static float s_MixerPhase = 1.0f;
		const float MixerSubH = BCUiAnimations::ModuleReveal(s_MixerPhase, g_Config.m_JcSndMixer != 0, 5.0f * (LineSize + MarginSmall), Dt);
		const float MixerBoxH = BoxOuterH(RowsH(1) + MixerSubH);
		CUIRect MixerBox;
		LeftView.HSplitTop(MixerBoxH, &MixerBox, nullptr);
		{
			CUIRect DrawBox = MixerBox;
			DrawBox.y += BoxSlideOffset(0);
			CUIRect Body;
			DrawRegionBox(DrawBox, "Audio Mixer", Body);
			const float BodyBottom = Body.y + Body.h + 2.0f;

			AddCheck(Body, true, BodyBottom, &g_Config.m_JcSndMixer, "Custom Volume Mixer", &g_Config.m_JcSndMixer,
				"Adjust volume separately for hooks, weapons, freeze, other players, and chat.");
			if(MixerSubH > 4.0f)
			{
				AddSlider(Body, false, BodyBottom, &g_Config.m_JcSndVolOwnHook, &g_Config.m_JcSndVolOwnHook, "Own Hook", 0, 100, "%");
				AddSlider(Body, false, BodyBottom, &g_Config.m_JcSndVolOwnHammer, &g_Config.m_JcSndVolOwnHammer, "Own Weapons", 0, 100, "%");
				AddSlider(Body, false, BodyBottom, &g_Config.m_JcSndVolFreeze, &g_Config.m_JcSndVolFreeze, "Freeze & Pain", 0, 100, "%");
				AddSlider(Body, false, BodyBottom, &g_Config.m_JcSndVolOthers, &g_Config.m_JcSndVolOthers, "Other Players", 0, 100, "%");
				AddSlider(Body, false, BodyBottom, &g_Config.m_JcSndVolChat, &g_Config.m_JcSndVolChat, "Chat & Mentions", 0, 100, "%");
			}
		}

		// Right: Full-height Instant Clips + Keybinds + Quality + Saved Clips + Video/GIF Export
		{
			static float s_ClipsSubPhase = 1.0f;
			const float ClipsSubH = BCUiAnimations::ModuleReveal(s_ClipsSubPhase, g_Config.m_ClReplays != 0, 5.0f * (LineSize + MarginSmall), Dt);

			CUIRect DrawBox = RightView;
			DrawBox.y += BoxSlideOffset(1);
			CUIRect Body;
			DrawRegionBox(DrawBox, "Instant Clips", Body);

			CUIRect Row, ColA, ColB;
			Body.HSplitTop(LineSize, &Row, &Body);
			Row.VSplitMid(&ColA, &ColB, MarginSmall);
			DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_ClReplays, "Replay Buffer", &g_Config.m_ClReplays, &ColA, LineSize);
			BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_ClReplays, &ColA);
			GameClient()->m_Tooltips.DoToolTip(&g_Config.m_ClReplays, &ColA, "Continuously records recent gameplay in memory so you can save clips anytime.", 250.0f);
			if(g_Config.m_ClReplays)
			{
				DoButton_CheckBoxAutoVMarginAndSet(&g_Config.m_JcClipThumbnails, "Thumbnails", &g_Config.m_JcClipThumbnails, &ColB, LineSize);
				BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcClipThumbnails, &ColB);
				GameClient()->m_Tooltips.DoToolTip(&g_Config.m_JcClipThumbnails, &ColB, "Saves a preview image with each clip for hovering over the list below.", 250.0f);
			}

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
					BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcClipDuration, &ColA);
					Ui()->DoScrollbarOption(&g_Config.m_JcClipGifSeconds, &g_Config.m_JcClipGifSeconds, &ColB, "GIF", 3, 15, &CUi::ms_LinearScrollbarScale, 0u, " s");
					BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcClipGifSeconds, &ColB);
				}

				static CButtonContainer s_SaveClipKeyReader, s_SaveClipKeyClear, s_SaveGifKeyReader, s_SaveGifKeyClear;
				AddCommandBind(SubArea, false, SubBottom, &s_SaveClipKeyReader, &s_SaveClipKeyClear, "Save Clip Key", "jc_clip_save",
					"Press this key in-game to save the last seconds as a clip.");
				AddCommandBind(SubArea, false, SubBottom, &s_SaveGifKeyReader, &s_SaveGifKeyClear, "Save GIF Key", "jc_clip_gif",
					"Press this key to save and export a short animated GIF.");

				// Export Quality selector: Low / Medium / High
				SubArea.HSplitTop(MarginSmall, nullptr, &SubArea);
				SubArea.HSplitTop(LineSize, &Row, &SubArea);
				if(Row.y + Row.h <= SubBottom)
				{
					CUIRect Lbl, Seg, Q0, Q1, Q2;
					Row.VSplitLeft(92.0f, &Lbl, &Seg);
					Ui()->DoLabel(&Lbl, "Export Quality", 12.0f, TEXTALIGN_ML);
					const float SegW = (Seg.w - 4.0f) / 3.0f;
					Seg.VSplitLeft(SegW, &Q0, &Seg);
					Seg.VSplitLeft(2.0f, nullptr, &Seg);
					Seg.VSplitLeft(SegW, &Q1, &Seg);
					Seg.VSplitLeft(2.0f, nullptr, &Q2);
					static CButtonContainer s_QualLow, s_QualMed, s_QualHigh;
					if(DoButton_Menu(&s_QualLow, "Low", g_Config.m_JcClipQuality == 0, &Q0, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
						g_Config.m_JcClipQuality = 0;
					if(DoButton_Menu(&s_QualMed, "Medium", g_Config.m_JcClipQuality == 1, &Q1, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
						g_Config.m_JcClipQuality = 1;
					if(DoButton_Menu(&s_QualHigh, "High", g_Config.m_JcClipQuality == 2, &Q2, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
						g_Config.m_JcClipQuality = 2;
					BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcClipQuality, &Row);
					AttachTooltip(&g_Config.m_JcClipQuality, Row, "Controls FPS, resolution, and bitrate when exporting clips to MP4 or GIF.");
				}

				SubArea.HSplitTop(MarginSmall, nullptr, &SubArea);
				SubArea.HSplitTop(LineSize, &Row, &SubArea);
				if(Row.y + Row.h <= SubBottom)
				{
					CUIRect BtnSave, BtnGif, BtnClipsDir, BtnVidDir, BtnRefresh;
					const float W5 = (Row.w - 4.0f * MarginSmall) / 5.0f;
					Row.VSplitLeft(W5, &BtnSave, &Row);
					Row.VSplitLeft(MarginSmall, nullptr, &Row);
					Row.VSplitLeft(W5, &BtnGif, &Row);
					Row.VSplitLeft(MarginSmall, nullptr, &Row);
					Row.VSplitLeft(W5, &BtnClipsDir, &Row);
					Row.VSplitLeft(MarginSmall, nullptr, &Row);
					Row.VSplitLeft(W5, &BtnVidDir, &Row);
					Row.VSplitLeft(MarginSmall, nullptr, &BtnRefresh);
					static CButtonContainer s_SaveClipBtn, s_SaveGifBtn, s_OpenFolderBtn, s_OpenVidFolderBtn, s_RefreshClipsBtn;
					if(DoButton_Menu(&s_SaveClipBtn, "Save Clip", 0, &BtnSave))
						GameClient()->m_JustClient.SaveClip(false);
					if(DoButton_Menu(&s_SaveGifBtn, "Save GIF", 0, &BtnGif))
					{
						if(Client()->State() == IClient::STATE_ONLINE)
						{
							s_ConfirmAction = CLIP_CONFIRM_SAVE_GIF;
							s_ConfirmDemoPath.clear();
							s_ConfirmClipName.clear();
						}
						else
						{
							GameClient()->m_JustClient.SaveClip(true);
						}
					}
					if(DoButton_Menu(&s_OpenFolderBtn, "Clips", 0, &BtnClipsDir))
						GameClient()->m_JustClient.OpenClipsFolder();
					if(DoButton_Menu(&s_OpenVidFolderBtn, "Videos", 0, &BtnVidDir))
						GameClient()->m_JustClient.OpenVideosFolder();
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

			CUIRect ListRect, ActionRow;
			Body.HSplitBottom(LineSize, &ListRect, &ActionRow);
			ListRect.HSplitBottom(MarginSmall, &ListRect, nullptr);

			int HoveredClip = -1;
			s_ClipsListBox.SetActive(!Ui()->IsPopupOpen() && s_ConfirmAction == CLIP_CONFIRM_NONE);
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

			// Action buttons: Play | To Video (MP4) | To GIF
			CUIRect PlayBtn, Mp4Btn, GifBtn;
			const float ActW = (ActionRow.w - 2.0f * MarginSmall) / 3.0f;
			ActionRow.VSplitLeft(ActW, &PlayBtn, &ActionRow);
			ActionRow.VSplitLeft(MarginSmall, nullptr, &ActionRow);
			ActionRow.VSplitLeft(ActW, &Mp4Btn, &ActionRow);
			ActionRow.VSplitLeft(MarginSmall, nullptr, &GifBtn);

			const bool HasSelection = s_SelectedClip >= 0 && s_SelectedClip < (int)vClips.size();
			const bool IsExporting = GameClient()->m_JustClient.IsExportingClip();

			static CButtonContainer s_PlaySelectedClipBtn, s_ExportMp4Btn, s_ExportGifBtn;
			const bool PlayRequested = HasSelection && s_ConfirmAction == CLIP_CONFIRM_NONE &&
				(s_ClipsListBox.WasItemActivated() || DoButton_Menu(&s_PlaySelectedClipBtn, Localize("Play"), 0, &PlayBtn));
			const bool Mp4Requested = HasSelection && !IsExporting && s_ConfirmAction == CLIP_CONFIRM_NONE &&
				DoButton_Menu(&s_ExportMp4Btn, IsExporting ? "Exporting..." : "To Video", 0, &Mp4Btn);
			const bool GifRequested = HasSelection && !IsExporting && s_ConfirmAction == CLIP_CONFIRM_NONE &&
				DoButton_Menu(&s_ExportGifBtn, IsExporting ? "Exporting..." : "To GIF", 0, &GifBtn);

			if(PlayRequested)
			{
				if(Client()->State() == IClient::STATE_ONLINE)
				{
					s_ConfirmAction = CLIP_CONFIRM_PLAY;
					s_ConfirmDemoPath = vClips[s_SelectedClip].m_DemoRelPath;
					s_ConfirmClipName = vClips[s_SelectedClip].m_Name;
				}
				else
				{
					Client()->DemoPlayer_Play(vClips[s_SelectedClip].m_DemoRelPath.c_str(), IStorage::TYPE_SAVE);
				}
			}
			else if(Mp4Requested)
			{
				if(Client()->State() == IClient::STATE_ONLINE)
				{
					s_ConfirmAction = CLIP_CONFIRM_MP4;
					s_ConfirmDemoPath = vClips[s_SelectedClip].m_DemoRelPath;
					s_ConfirmClipName = vClips[s_SelectedClip].m_Name;
				}
				else
				{
					GameClient()->m_JustClient.ExportClip(vClips[s_SelectedClip].m_DemoRelPath.c_str(), vClips[s_SelectedClip].m_Name.c_str(), false);
				}
			}
			else if(GifRequested)
			{
				if(Client()->State() == IClient::STATE_ONLINE)
				{
					s_ConfirmAction = CLIP_CONFIRM_GIF;
					s_ConfirmDemoPath = vClips[s_SelectedClip].m_DemoRelPath;
					s_ConfirmClipName = vClips[s_SelectedClip].m_Name;
				}
				else
				{
					GameClient()->m_JustClient.ExportClip(vClips[s_SelectedClip].m_DemoRelPath.c_str(), vClips[s_SelectedClip].m_Name.c_str(), true);
				}
			}

			// Default DDNet style confirmation overlay when online (prevents accidental server disconnect)
			if(s_ConfirmAction != CLIP_CONFIRM_NONE)
			{
				const CUIRect *pScreen = Ui()->Screen();
				pScreen->Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.45f), IGraphics::CORNER_NONE, 0.0f);
				const float PopW = 360.0f;
				const float PopH = 122.0f;
				CUIRect Pop = {(pScreen->w - PopW) * 0.5f, (pScreen->h - PopH) * 0.5f, PopW, PopH};
				Pop.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.78f), IGraphics::CORNER_ALL, 10.0f);
				Pop.Margin(14.0f, &Pop);

				CUIRect TitleR, MsgR, BtnRow, NoBtn, YesBtn;
				Pop.HSplitTop(22.0f, &TitleR, &Pop);
				Pop.HSplitTop(6.0f, nullptr, &Pop);
				Pop.HSplitBottom(24.0f, &MsgR, &BtnRow);
				MsgR.HSplitBottom(8.0f, &MsgR, nullptr);

				const char *pPopTitle = s_ConfirmAction == CLIP_CONFIRM_PLAY ? "Play Clip?" :
					(s_ConfirmAction == CLIP_CONFIRM_MP4 ? "Export Video?" : "Export GIF?");
				Ui()->DoLabel(&TitleR, pPopTitle, 16.0f, TEXTALIGN_MC);
				Ui()->DoLabel(&MsgR, "This will disconnect you from the current server.\nAre you sure?", 12.0f, TEXTALIGN_MC, {.m_MaxWidth = MsgR.w});

				BtnRow.VSplitMid(&NoBtn, &YesBtn, 12.0f);
				static CButtonContainer s_ClipConfirmNo, s_ClipConfirmYes;
				if(DoButton_Menu(&s_ClipConfirmNo, Localize("No"), 0, &NoBtn) || Ui()->ConsumeHotkey(CUi::HOTKEY_ESCAPE))
				{
					s_ConfirmAction = CLIP_CONFIRM_NONE;
				}
				else if(DoButton_Menu(&s_ClipConfirmYes, Localize("Yes"), 0, &YesBtn) || Ui()->ConsumeHotkey(CUi::HOTKEY_ENTER))
				{
					const int Act = s_ConfirmAction;
					const std::string DemoPath = s_ConfirmDemoPath;
					const std::string ClipName = s_ConfirmClipName;
					s_ConfirmAction = CLIP_CONFIRM_NONE;
					if(Act == CLIP_CONFIRM_PLAY)
						Client()->DemoPlayer_Play(DemoPath.c_str(), IStorage::TYPE_SAVE);
					else if(Act == CLIP_CONFIRM_MP4)
						GameClient()->m_JustClient.ExportClip(DemoPath.c_str(), ClipName.c_str(), false);
					else if(Act == CLIP_CONFIRM_GIF)
						GameClient()->m_JustClient.ExportClip(DemoPath.c_str(), ClipName.c_str(), true);
					else if(Act == CLIP_CONFIRM_SAVE_GIF)
						GameClient()->m_JustClient.SaveClip(true);
				}
			}

			if(HoveredClip >= 0 && s_ConfirmAction == CLIP_CONFIRM_NONE)
			{
				IGraphics::CTextureHandle Thumb = GameClient()->m_JustClient.GetClipThumbnail((size_t)HoveredClip);
				if(Thumb.IsValid())
				{
					const CUIRect *pScreen = Ui()->Screen();
					const float PW = 192.0f;
					const float PH = 108.0f;
					CUIRect Preview = {std::min(Ui()->MouseX() + 14.0f, pScreen->w - PW - 10.0f), std::min(Ui()->MouseY() + 14.0f, pScreen->h - PH - 10.0f), PW, PH};
					Preview.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.72f), IGraphics::CORNER_ALL, 5.0f);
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
		return;
	}

	// Tab 4 (Social & QoL): Left scrollable column (HUD & Interface, Chat & Social, KoG Auto-Login) + Right column (Session Summary, Player Notes)
	if(m_JustClientSettingsTab == 4)
	{
		MainView.VSplitRight(5.0f, &MainView, nullptr);
		MainView.VSplitLeft(5.0f, nullptr, &MainView);

		CUIRect LeftView, RightView;
		MainView.VSplitMid(&LeftView, &RightView, MarginBetweenViews);

		// Left column has its own scroll region so small screens stay comfortable without nesting RightView's CListBox
		{
			static CScrollRegion s_JcSocialLeftScroll;
			CScrollRegionParams LeftScrollParams;
			LeftScrollParams.m_ScrollUnit = 48.0f;
			LeftScrollParams.m_ScrollbarMargin = 4.0f;
			s_JcSocialLeftScroll.Begin(&LeftView, &LeftScrollParams);

			CUIRect LeftCol = LeftView;
			const float StartY = LeftCol.y + 2.0f;
			LeftCol.y = StartY;
			int BoxIdx = 0;
			auto BeginLeftRegion = [&](float InnerContentH, const char *pTitle, CUIRect &OutBody, float &OutBodyBottom) {
				const float H = BoxOuterH(InnerContentH);
				CUIRect BoxRect = {LeftCol.x, LeftCol.y + BoxSlideOffset(BoxIdx++), LeftCol.w, H};
				LeftCol.y += H + BlockGap;
				DrawRegionBox(BoxRect, pTitle, OutBody);
				OutBodyBottom = OutBody.y + OutBody.h + 2.0f;
			};

			// Left Box 1: HUD & Interface
			CUIRect HudBody;
			float HudBottom = 0.0f;
			BeginLeftRegion(RowsH(6), "HUD & Interface", HudBody, HudBottom);
			AddCheck(HudBody, true, HudBottom, &g_Config.m_JcMenuFriendLobby, "Main Menu Friend Map", &g_Config.m_JcMenuFriendLobby,
				"Shows a live DDNet map in the main menu with online friends. Double-click a friend to join their server.");
			AddCheck(HudBody, false, HudBottom, &g_Config.m_JcLagDetector, "Lag Warning Badge", &g_Config.m_JcLagDetector,
				"Shows a small corner warning when server lag, packet loss, ping spikes, or frame drops happen.");
			AddCheck(HudBody, false, HudBottom, &g_Config.m_JcSessionHud, "Session Stats HUD", &g_Config.m_JcSessionHud,
				"Shows a compact live playtime, finishes, freezes, and ping widget while playing.");
			AddCheck(HudBody, false, HudBottom, &g_Config.m_JcPaletteHotkey, "Quick Command Menu (Ctrl+K)", &g_Config.m_JcPaletteHotkey,
				"Press Ctrl+K anywhere to quickly search and run JustClient settings and actions.");
			AddCheck(HudBody, false, HudBottom, &g_Config.m_JcClipboardConnect, "Clipboard Join Banner", &g_Config.m_JcClipboardConnect,
				"Detects a copied server address in your clipboard and offers a 1-click Connect banner.");
			AddCheck(HudBody, false, HudBottom, &g_Config.m_JcCrashRestore, "Crash Reconnect Prompt", &g_Config.m_JcCrashRestore,
				"Offers a 1-click reconnect banner only after an unexpected crash (never on normal quit).");

			// Left Box 2: Chat & Social
			static float s_PinPhase = 1.0f;
			const float PinSubH = BCUiAnimations::ModuleReveal(s_PinPhase, g_Config.m_JcMentionsPin != 0, LineSize + MarginSmall, Dt);
			CUIRect SocBody;
			float SocBottom = 0.0f;
			BeginLeftRegion(RowsH(4) + PinSubH, "Chat & Social", SocBody, SocBottom);
			AddCheck(SocBody, true, SocBottom, &g_Config.m_JcDiscordRpc, "Discord Rich Presence", &g_Config.m_JcDiscordRpc,
				"Displays your current server, player count, and elapsed time in Discord.");
			AddCheck(SocBody, false, SocBottom, &g_Config.m_JcMentionsPin, "Pin Mentions in Chat", &g_Config.m_JcMentionsPin,
				"Keeps mentions and whispers stuck at the top of chat if spam would push them off-screen.");
			if(PinSubH > 4.0f)
				AddSlider(SocBody, false, SocBottom, &g_Config.m_JcMentionsPinSec, &g_Config.m_JcMentionsPinSec, "Pin Time", 3, 60, " s");
			AddCheck(SocBody, false, SocBottom, &g_Config.m_JcPlayerNotesScoreboard, "Scoreboard Player Notes", &g_Config.m_JcPlayerNotesScoreboard,
				"Displays your saved personal notes next to players' names in the scoreboard.");
			AddCheck(SocBody, false, SocBottom, &g_Config.m_JcSeeBestClientPlayers, "Show BestClient Badges", &g_Config.m_JcSeeBestClientPlayers,
				"Shows BestClient icons on other players (read-only; never reports your own presence).");

			// Left Box 3: KoG Auto-Login
			static float s_KogPhase = 0.0f;
			const float KogSubH = BCUiAnimations::ModuleReveal(s_KogPhase, g_Config.m_JcKogAutoLogin != 0, LineSize + MarginSmall, Dt);
			CUIRect KogBody;
			float KogBottom = 0.0f;
			BeginLeftRegion(RowsH(1) + KogSubH, "KoG Auto-Login", KogBody, KogBottom);
			AddCheck(KogBody, true, KogBottom, &g_Config.m_JcKogAutoLogin, "Auto-Login on KoG", &g_Config.m_JcKogAutoLogin,
				"Automatically triggers your login keybind shortly after joining a King of Gores server.");
			if(KogSubH > 4.0f)
			{
				CUIRect Row;
				if(NextRow(KogBody, false, KogBottom, Row))
				{
					CUIRect LabelRect, BindRect;
					Row.VSplitMid(&LabelRect, &BindRect, MarginSmall);
					Ui()->DoLabel(&LabelRect, "Login Key", 12.0f, TEXTALIGN_ML);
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

			CUIRect LeftContentRect = {LeftView.x, StartY, LeftView.w, (LeftCol.y - StartY) + 4.0f};
			s_JcSocialLeftScroll.AddRect(LeftContentRect);
			s_JcSocialLeftScroll.End();
		}

		// Right Top: Session Summary
		const float SessionBoxH = BoxOuterH(5.0f * 20.0f + MarginSmall + LineSize);
		CUIRect SessionBox, NotesBox;
		RightView.HSplitTop(SessionBoxH, &SessionBox, &NotesBox);
		NotesBox.HSplitTop(BlockGap, nullptr, &NotesBox);
		{
			CUIRect DrawBox = SessionBox;
			DrawBox.y += BoxSlideOffset(3);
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

		// Right Bottom: Player Notes
		{
			const auto &NotesMap = GameClient()->m_JustClient.PlayerNotes();
			CUIRect DrawBox = NotesBox;
			DrawBox.y += BoxSlideOffset(4);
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

	// Tabs 0 (Input & Latency), 1 (Visuals & FX), 2 (Cameras & Map): Clean 2-column region boxes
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

	if(m_JustClientSettingsTab == 0)
	{
		// Tab 0 (Input & Latency) — Left Box 1: Just Input
		const bool JustActive = g_Config.m_BcInputs == BC_INPUTS_JUST;
		const bool JustAuto = g_Config.m_JcJustInputAuto != 0;
		static float s_JustInputPhase = 0.0f;
		const float JustSubRows = JustAuto ? 3.0f : 4.0f;
		const float JustSubH = BCUiAnimations::ModuleReveal(s_JustInputPhase, JustActive, JustSubRows * (LineSize + MarginSmall), Dt);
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
				AttachTooltip(&s_JcEnableJustInput, Row, "Smooth, low-latency input prediction mode calibrated for responsive movement and hooking.");
			}
		}
		if(JustSubH > 4.0f)
		{
			AddCheck(JustBody, false, JustBottom, &g_Config.m_JcJustInputAuto, "Auto-Tune (Ping & Jitter)", &g_Config.m_JcJustInputAuto,
				"Automatically adapts Prediction Offset and Teleport Smoothing to your live ping and network jitter.");
			if(JustAuto)
			{
				CUIRect Row;
				if(NextRow(JustBody, false, JustBottom, Row))
				{
					char aLiveBuf[96];
					const float LiveOff = BcInputs::EffectiveOffsetTicks();
					const float LiveDecay = BcInputs::JustEffectiveErrorDecayMs();
					const float LivePing = BcInputs::JustLivePingMs();
					const float LiveJitter = BcInputs::JustLiveJitterMs();
					if(Client()->State() == IClient::STATE_ONLINE && LivePing > 0.5f)
						str_format(aLiveBuf, sizeof(aLiveBuf), "Live Auto: %.2ft  |  %.0f ms  (%.0fms ping, ±%.0fms)", LiveOff, LiveDecay, LivePing, LiveJitter);
					else
						str_format(aLiveBuf, sizeof(aLiveBuf), "Live Auto: %.2ft  |  %.0f ms  (adapts in-game)", LiveOff, LiveDecay);
					SLabelProperties LiveProps;
					LiveProps.SetColor(ColorRGBA(0.68f, 0.88f, 1.0f, 0.92f));
					Ui()->DoLabel(&Row, aLiveBuf, 11.5f, TEXTALIGN_ML, LiveProps);
				}
			}
			else
			{
				CUIRect Row;
				if(NextRow(JustBody, false, JustBottom, Row))
				{
					DoTickAmountSlider(&g_Config.m_JcJustInputAmount, &Row, "Prediction Offset", 0, 150);
					BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcJustInputAmount, &Row);
					AttachTooltip(&g_Config.m_JcJustInputAmount, Row, "Fine-tunes prediction timing in ticks. Default 1.00 works best for most pings.");
				}
				AddSlider(JustBody, false, JustBottom, &g_Config.m_JcJustInputErrorDecay, &g_Config.m_JcJustInputErrorDecay, "Teleport Smoothing", 0, 150, " ms",
					"Smoothly blends small prediction corrections over this duration to prevent sudden snaps.");
			}
			AddCheck(JustBody, false, JustBottom, &g_Config.m_JcJustInputOthers, "Apply to Other Players", &g_Config.m_JcJustInputOthers,
				"Applies Just Input prediction and short (15-28 ms) anti-teleport smoothing to other tees.");
		}

		// Tab 0 — Left Box 2: Input
		CUIRect InpBody;
		float InpBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(7), "Input", InpBody, InpBottom);
		AddCheck(InpBody, true, InpBottom, &g_Config.m_JcLateInputPoll, "Poll Input Before Render", &g_Config.m_JcLateInputPoll,
			"Reads mouse and keyboard state right before drawing each frame for lower input delay.");
		AddCheck(InpBody, false, InpBottom, &g_Config.m_JcPresendInputPoll, "Poll Input Before Send", &g_Config.m_JcPresendInputPoll,
			"Reads inputs right before sending each 50 Hz network packet to the server.");
		AddCheck(InpBody, false, InpBottom, &g_Config.m_BcInputDebounce, "Input Debounce", &g_Config.m_BcInputDebounce,
			"Filters accidental double-presses from noisy keyboard or mouse switches.");
		AddSlider(InpBody, false, InpBottom, &g_Config.m_JcWorldClockBoostMs, &g_Config.m_JcWorldClockBoostMs, "Snapshot Boost", 0, 18, " ms",
			"Shrinks the interpolation buffer to see world movement sooner (0 = vanilla smooth). Auto-disabled in spectator.");
		AddSlider(InpBody, false, InpBottom, &g_Config.m_JcVisualExtrapMs, &g_Config.m_JcVisualExtrapMs, "Micro Extrapolation", 0, 15, " ms",
			"Visually projects your tee a few milliseconds forward safely against walls for snappier feel.");
		AddCheck(InpBody, false, InpBottom, &g_Config.m_JcFastVisualHook, "Instant Hook & Shots", &g_Config.m_JcFastVisualHook,
			"Syncs hook tip, hammer, projectiles, and lasers 1:1 with your tee's prediction and micro extrapolation lead.");
		AddCheck(InpBody, false, InpBottom, &g_Config.m_JcInstantEvents, "Instant Sounds & Effects", &g_Config.m_JcInstantEvents,
			"Plays predicted jump, hook, hammer, weapon, and freeze/unfreeze feedback immediately without double-play.");

		// Tab 0 — Right Box 1: Performance (all FPS, queue, swapchain & audio latency knobs in one clean box)
		static float s_UltraFpsPhase = 1.0f;
		const float UltraSubH = BCUiAnimations::ModuleReveal(s_UltraFpsPhase, g_Config.m_JcUltraFps != 0, LineSize + MarginSmall, Dt);
		CUIRect PerfBody;
		float PerfBottom = 0.0f;
		BeginRegion(RightCol, RowsH(6) + UltraSubH, "Performance", PerfBody, PerfBottom);
		AddCheck(PerfBody, true, PerfBottom, &g_Config.m_JcUltraFps, "Uncapped FPS", &g_Config.m_JcUltraFps,
			"Runs the game loop uncapped while pacing visual frames to your monitor for minimal input lag.");
		if(UltraSubH > 4.0f)
			AddSlider(PerfBody, false, PerfBottom, &g_Config.m_JcPresentRate, &g_Config.m_JcPresentRate, "Target Present Hz", 0, 1000, " Hz",
				"Visual present rate cap in Hz for Uncapped FPS (0 = automatic 2x monitor Hz).");
		AddCheck(PerfBody, false, PerfBottom, &g_Config.m_JcVulkanLowLatencyPacing, "Low-Latency Queue", &g_Config.m_JcVulkanLowLatencyPacing,
			"Keeps the Vulkan GPU render queue empty to prevent frame buildup lag.");
		AddCheck(PerfBody, false, PerfBottom, &g_Config.m_JcVulkanTearFree, "Fast Sync (Mailbox)", &g_Config.m_JcVulkanTearFree,
			"Uses Vulkan MAILBOX mode when VSync is off: uncapped FPS with no screen tearing.");
		AddCheck(PerfBody, false, PerfBottom, &g_Config.m_JcVulkanMinSwapImages, "Min Swapchain Buffers", &g_Config.m_JcVulkanMinSwapImages,
			"Uses the minimum Vulkan swapchain image count to lower display lag when VSync is off.");
		AddSlider(PerfBody, false, PerfBottom, &g_Config.m_GfxHudCacheHz, &g_Config.m_GfxHudCacheHz, "HUD Refresh Rate", 0, 500, " Hz",
			"Limits how often HUD elements redraw to save CPU/GPU (0 = every frame).");
		AddSlider(PerfBody, false, PerfBottom, &g_Config.m_SndBufferSize, &g_Config.m_SndBufferSize, "Audio Buffer Size", 64, 2048, "",
			"Smaller buffer lowers audio delay; increase if you hear crackling.");
	}
	else if(m_JustClientSettingsTab == 1)
	{
		// Tab 1 (Visuals & FX) — Left Box 1: Hook Physics
		static float s_RopeHookPhase = 1.0f;
		const float RopeHookSubH = BCUiAnimations::ModuleReveal(s_RopeHookPhase, g_Config.m_JcRopeHook != 0, 3.0f * (LineSize + MarginSmall), Dt);
		CUIRect RhBody;
		float RhBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(1) + RopeHookSubH, "Hook Physics", RhBody, RhBottom);
		AddCheck(RhBody, true, RhBottom, &g_Config.m_JcRopeHook, "Better Hook Physics", &g_Config.m_JcRopeHook,
			"Adds realistic slack, tension, and whip movement to the hook chain (visual only, identical hitbox).");
		if(RopeHookSubH > 4.0f)
		{
			AddSlider(RhBody, false, RhBottom, &g_Config.m_JcRopeHookStrength, &g_Config.m_JcRopeHookStrength, "Physics Strength", 25, 200, "%");
			AddCheck(RhBody, false, RhBottom, &g_Config.m_JcRopeHookRecoil, "Release Recoil", &g_Config.m_JcRopeHookRecoil,
				"Snaps the released hook chain smoothly back into your hand instead of vanishing instantly.");
			AddCheck(RhBody, false, RhBottom, &g_Config.m_JcRopeHookOthers, "Show on Other Players", &g_Config.m_JcRopeHookOthers);
		}

		// Tab 1 — Left Box 2: Speed Stretch
		static float s_SpeedPullPhase = 1.0f;
		const float SpeedPullSubH = BCUiAnimations::ModuleReveal(s_SpeedPullPhase, g_Config.m_JcSpeedPullFx != 0, 2.0f * (LineSize + MarginSmall), Dt);
		CUIRect SpBody;
		float SpBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(1) + SpeedPullSubH, "Speed Stretch", SpBody, SpBottom);
		AddCheck(SpBody, true, SpBottom, &g_Config.m_JcSpeedPullFx, "Speed Stretch", &g_Config.m_JcSpeedPullFx,
			"Stretches the back of your tee smoothly when accelerating at high speed.");
		if(SpeedPullSubH > 4.0f)
		{
			AddSlider(SpBody, false, SpBottom, &g_Config.m_JcSpeedPullStrength, &g_Config.m_JcSpeedPullStrength, "Strength", 20, 150, "%");
			AddCheck(SpBody, false, SpBottom, &g_Config.m_JcSpeedPullOthers, "Show on Other Players", &g_Config.m_JcSpeedPullOthers);
		}

		// Tab 1 — Left Box 3: Bloom
		static float s_BloomPhase = 0.0f;
		const float BloomSubH = BCUiAnimations::ModuleReveal(s_BloomPhase, g_Config.m_JcBloom != 0, 2.0f * (LineSize + MarginSmall), Dt);
		CUIRect BlBody;
		float BlBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(1) + BloomSubH, "Bloom", BlBody, BlBottom);
		AddCheck(BlBody, true, BlBottom, &g_Config.m_JcBloom, "Enable Bloom", &g_Config.m_JcBloom,
			"Adds soft glow around lasers, projectiles, pickups, teleporters, frozen tees, and explosions.");
		if(BloomSubH > 4.0f)
		{
			AddSlider(BlBody, false, BlBottom, &g_Config.m_JcBloomStrength, &g_Config.m_JcBloomStrength, "Bloom Strength", 10, 150, "%");
			AddSlider(BlBody, false, BlBottom, &g_Config.m_JcBloomRadius, &g_Config.m_JcBloomRadius, "Bloom Radius", 50, 150, "%");
		}

		// Tab 1 — Left Box 4: Color & HDR (100% live GPU shader — NO graphics restart required!)
		static float s_HdrPhase = 0.0f;
		const float HdrSubH = BCUiAnimations::ModuleReveal(s_HdrPhase, g_Config.m_JcVulkanHdr != 0, LineSize + MarginSmall, Dt);
		CUIRect ColBody;
		float ColBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(3) + HdrSubH, "Color & HDR", ColBody, ColBottom);
		AddSlider(ColBody, true, ColBottom, &g_Config.m_JcVulkanVibrance, &g_Config.m_JcVulkanVibrance, "Color Vibrance", 0, 100, "%",
			"Boosts color vibrancy live on GPU.");
		AddSlider(ColBody, false, ColBottom, &g_Config.m_JcVulkanSharpness, &g_Config.m_JcVulkanSharpness, "Sharpness", 0, 100, "%",
			"Crisp live GPU sharpening.");
		AddCheck(ColBody, false, ColBottom, &g_Config.m_JcVulkanHdr, "HDR Mode", &g_Config.m_JcVulkanHdr,
			"Enhances contrast and highlight brightness live on GPU (uses HDR10 swapchain on Vulkan when supported).");
		if(HdrSubH > 4.0f)
			AddSlider(ColBody, false, ColBottom, &g_Config.m_JcVulkanHdrNits, &g_Config.m_JcVulkanHdrNits, "HDR Brightness", 80, 1000, " nits",
				"Adjusts HDR white brightness target live (typical: 200-300 nits).");

		// Tab 1 — Right Box 1: Effects
		static float s_ShakePhase = 0.0f;
		const float ShakeSubH = BCUiAnimations::ModuleReveal(s_ShakePhase, g_Config.m_JcMicroShake != 0, LineSize + MarginSmall, Dt);
		CUIRect FxBody;
		float FxBottom = 0.0f;
		BeginRegion(RightCol, RowsH(5) + ShakeSubH, "Effects", FxBody, FxBottom);
		AddCheck(FxBody, true, FxBottom, &g_Config.m_JcShockwaveFx, "Hit & Explosion Waves", &g_Config.m_JcShockwaveFx,
			"Adds soft rings and sparks on explosions, hammer hits, hard wall impacts, and unfreeze.");
		AddCheck(FxBody, false, FxBottom, &g_Config.m_JcSurfaceFx, "Landing Dust & Sparks", &g_Config.m_JcSurfaceFx,
			"Spawns soft dust puffs on landing and sparks when sliding fast against walls.");
		AddCheck(FxBody, false, FxBottom, &g_Config.m_JcPortalVortexFx, "Teleporter & Finish FX", &g_Config.m_JcPortalVortexFx,
			"Shows ring effects on teleporters and when finishing a map.");
		AddCheck(FxBody, false, FxBottom, &g_Config.m_JcFreezeTrajectory, "Freeze Path Trail", &g_Config.m_JcFreezeTrajectory,
			"Briefly draws your last 1.5s movement path, jumps, and hook right after you freeze.");
		AddCheck(FxBody, false, FxBottom, &g_Config.m_JcMicroShake, "Screen Shake", &g_Config.m_JcMicroShake,
			"Subtle screen shake on explosions, hammer hits, and hard wall impacts.");
		if(ShakeSubH > 4.0f)
			AddSlider(FxBody, false, FxBottom, &g_Config.m_JcMicroShakeStrength, &g_Config.m_JcMicroShakeStrength, "Shake Strength", 10, 100, "%");

		// Tab 1 — Right Box 2: Freeze Heatmap
		static float s_HeatmapPhase = 0.0f;
		const float HeatmapSubH = BCUiAnimations::ModuleReveal(s_HeatmapPhase, g_Config.m_JcFreezeHeatmap != 0, 2.0f * (LineSize + MarginSmall), Dt);
		CUIRect HmBody;
		float HmBottom = 0.0f;
		BeginRegion(RightCol, RowsH(1) + HeatmapSubH, "Freeze Heatmap", HmBody, HmBottom);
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
				GameClient()->m_Tooltips.DoToolTip(&s_HmOff, &BtnOff, "Marks spots where you freeze most often on the current map as a glowing heatmap.", 260.0f);
				GameClient()->m_Tooltips.DoToolTip(&s_HmAlways, &BtnAlways, "Always show your freeze heatmap on the current map.", 260.0f);
				GameClient()->m_Tooltips.DoToolTip(&s_HmPractice, &BtnPractice, "Show your freeze heatmap only while in Practice mode.", 260.0f);
			}
		}
		if(HeatmapSubH > 4.0f)
		{
			AddSlider(HmBody, false, HmBottom, &g_Config.m_JcFreezeHeatmapAlpha, &g_Config.m_JcFreezeHeatmapAlpha, "Opacity", 10, 100, "%");
			CUIRect Row;
			if(NextRow(HmBody, false, HmBottom, Row))
			{
				static CButtonContainer s_ClearHmBtn;
				char aBuf[64];
				str_format(aBuf, sizeof(aBuf), "Clear (%d)", GameClient()->m_JustClient.HeatmapPointCount());
				if(DoButton_Menu(&s_ClearHmBtn, aBuf, 0, &Row))
					GameClient()->m_JustClient.ClearHeatmap();
			}
		}
	}
	else if(m_JustClientSettingsTab == 2)
	{
		// Tab 2 (Cameras & Map) — Left Box 1: PiP Camera
		static float s_PipPhase = 0.0f;
		const int PipExtraRows = (g_Config.m_JcPipMode == 3) ? 8 : 7;
		const float PipSubH = BCUiAnimations::ModuleReveal(s_PipPhase, g_Config.m_JcPipCam != 0, (float)PipExtraRows * (LineSize + MarginSmall), Dt);
		CUIRect PipBody;
		float PipBottom = 0.0f;
		BeginRegion(LeftCol, RowsH(1) + PipSubH, "PiP Camera", PipBody, PipBottom);
		AddCheck(PipBody, true, PipBottom, &g_Config.m_JcPipCam, "Enable PiP Camera", &g_Config.m_JcPipCam,
			"Opens a live second game camera in the corner tracking your dummy or a teammate. Commands: jc_pip_toggle, jc_pip_cycle, jc_pip_target.");
		if(PipSubH > 4.0f)
		{
			{
				CUIRect Row;
				if(NextRow(PipBody, false, PipBottom, Row))
				{
					CUIRect BtnA, BtnD, BtnT, BtnN;
					const float SegW = (Row.w - 6.0f) / 4.0f;
					Row.VSplitLeft(SegW, &BtnA, &Row);
					Row.VSplitLeft(2.0f, nullptr, &Row);
					Row.VSplitLeft(SegW, &BtnD, &Row);
					Row.VSplitLeft(2.0f, nullptr, &Row);
					Row.VSplitLeft(SegW, &BtnT, &Row);
					Row.VSplitLeft(2.0f, nullptr, &BtnN);
					static CButtonContainer s_PipAuto, s_PipDummy, s_PipTeam, s_PipName;
					if(DoButton_Menu(&s_PipAuto, "Auto", g_Config.m_JcPipMode == 0, &BtnA, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
						g_Config.m_JcPipMode = 0;
					if(DoButton_Menu(&s_PipDummy, "Dummy", g_Config.m_JcPipMode == 1, &BtnD, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
						g_Config.m_JcPipMode = 1;
					if(DoButton_Menu(&s_PipTeam, "Team", g_Config.m_JcPipMode == 2, &BtnT, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
						g_Config.m_JcPipMode = 2;
					if(DoButton_Menu(&s_PipName, "Name", g_Config.m_JcPipMode == 3, &BtnN, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
						g_Config.m_JcPipMode = 3;
					CUIRect FullRow = {BtnA.x, BtnA.y, BtnN.x + BtnN.w - BtnA.x, BtnA.h};
					BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcPipMode, &FullRow);
				}
			}
			if(g_Config.m_JcPipMode == 3)
			{
				CUIRect Row;
				if(NextRow(PipBody, false, PipBottom, Row))
				{
					static CLineInputBuffered<32> s_PipTargetInput;
					static bool s_PipTargetInit = false;
					if(!s_PipTargetInit)
					{
						s_PipTargetInput.Set(g_Config.m_JcPipTarget);
						s_PipTargetInit = true;
					}
					else if(!s_PipTargetInput.IsActive() && str_comp(s_PipTargetInput.GetString(), g_Config.m_JcPipTarget) != 0)
					{
						s_PipTargetInput.Set(g_Config.m_JcPipTarget);
					}
					CUIRect Lbl, Edit;
					Row.VSplitLeft(62.0f, &Lbl, &Edit);
					Ui()->DoLabel(&Lbl, "Player:", 12.0f, TEXTALIGN_ML);
					if(Ui()->DoEditBox(&s_PipTargetInput, &Edit, 12.0f))
						str_copy(g_Config.m_JcPipTarget, s_PipTargetInput.GetString(), sizeof(g_Config.m_JcPipTarget));
					BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcPipTarget, &Row);
				}
			}
			{
				CUIRect Row;
				if(NextRow(PipBody, false, PipBottom, Row))
				{
					static CButtonContainer s_PipHudEditBtn;
					if(DoButton_Menu(&s_PipHudEditBtn, "Edit PiP Positions (HUD Editor)", 0, &Row))
					{
						if(Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK)
						{
							SetActive(false);
							GameClient()->m_HudEditor.Activate();
						}
						else
						{
							GameClient()->m_JustClient.ShowToast("HUD Editor", "Join a server or demo to move PiP windows", nullptr, false, 3.0f);
						}
					}
					AttachTooltip(&s_PipHudEditBtn, Row, "Drag and resize PiP Camera, TP Peek, and Fail Replay freely anywhere on screen inside the HUD Editor.");
				}
			}
			AddSlider(PipBody, false, PipBottom, &g_Config.m_JcPipSize, &g_Config.m_JcPipSize, "Window Size", 15, 45, "%");
			AddSlider(PipBody, false, PipBottom, &g_Config.m_JcPipZoom, &g_Config.m_JcPipZoom, "Camera Zoom", 50, 250, "%");
			AddCheck(PipBody, false, PipBottom, &g_Config.m_JcPipFreezeAlert, "Freeze Alert Border", &g_Config.m_JcPipFreezeAlert,
				"Highlights the PiP label in red when your tracked dummy or partner freezes.");
			static CButtonContainer s_PipToggleReader, s_PipToggleClear, s_PipCycleReader, s_PipCycleClear;
			AddCommandBind(PipBody, false, PipBottom, &s_PipToggleReader, &s_PipToggleClear, "Toggle Key", "jc_pip_toggle",
				"Keybind to quickly toggle the PiP camera on or off.");
			AddCommandBind(PipBody, false, PipBottom, &s_PipCycleReader, &s_PipCycleClear, "Cycle Target Key", "jc_pip_cycle",
				"Keybind to switch PiP camera to the next dummy, teammate, or friend.");
		}

		// Tab 2 — Right Box 1: Fail Replay
		static float s_FailReplayPhase = 1.0f;
		const float FailReplaySubH = BCUiAnimations::ModuleReveal(s_FailReplayPhase, g_Config.m_JcFailReplay != 0, 4.0f * (LineSize + MarginSmall), Dt);
		CUIRect FrBody;
		float FrBottom = 0.0f;
		BeginRegion(RightCol, RowsH(1) + FailReplaySubH, "Fail Replay", FrBody, FrBottom);
		{
			CUIRect Row;
			if(NextRow(FrBody, true, FrBottom, Row))
			{
				CUIRect B0, B1, B2;
				const float SegW = (Row.w - 4.0f) / 3.0f;
				Row.VSplitLeft(SegW, &B0, &Row);
				Row.VSplitLeft(2.0f, nullptr, &Row);
				Row.VSplitLeft(SegW, &B1, &Row);
				Row.VSplitLeft(2.0f, nullptr, &B2);
				static CButtonContainer s_FrOff, s_FrManual, s_FrAuto;
				if(DoButton_Menu(&s_FrOff, "Off", g_Config.m_JcFailReplay == 0, &B0, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
					g_Config.m_JcFailReplay = 0;
				if(DoButton_Menu(&s_FrManual, "Manual", g_Config.m_JcFailReplay == 1, &B1, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
					g_Config.m_JcFailReplay = 1;
				if(DoButton_Menu(&s_FrAuto, "Auto Freeze", g_Config.m_JcFailReplay == 2, &B2, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
					g_Config.m_JcFailReplay = 2;
				CUIRect FullRow = {B0.x, B0.y, B2.x + B2.w - B0.x, B0.h};
				BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcFailReplay, &FullRow);
				AttachTooltip(&g_Config.m_JcFailReplay, FullRow, "Replays your last few seconds in smooth slow-motion inside a corner PiP without leaving the server.");
			}
		}
		if(FailReplaySubH > 4.0f)
		{
			static CButtonContainer s_FrKeyReader, s_FrKeyClear;
			AddCommandBind(FrBody, false, FrBottom, &s_FrKeyReader, &s_FrKeyClear, "Replay Key", "jc_fail_replay",
				"Press this key anytime to instantly replay your last few seconds in slow-motion (press again to close).");
			AddSlider(FrBody, false, FrBottom, &g_Config.m_JcFailReplaySpeed, &g_Config.m_JcFailReplaySpeed, "Playback Speed", 15, 100, "%",
				"Real-time slow-motion replay speed (15% = 0.15x ultra slow-mo, 35% = 0.35x, 100% = normal speed).");
			AddSlider(FrBody, false, FrBottom, &g_Config.m_JcFailReplaySec, &g_Config.m_JcFailReplaySec, "Replay Window", 2, 6, " s");
			AddSlider(FrBody, false, FrBottom, &g_Config.m_JcFailReplaySize, &g_Config.m_JcFailReplaySize, "Window Size", 18, 42, "%");
		}

		// Tab 2 — Right Box 2: Map Helpers
		static float s_TpPeekPhase = 1.0f;
		const float TpPeekSubH = BCUiAnimations::ModuleReveal(s_TpPeekPhase, g_Config.m_JcTpPeek != 0, LineSize + MarginSmall, Dt);
		CUIRect TpBody;
		float TpBottom = 0.0f;
		BeginRegion(RightCol, RowsH(3) + TpPeekSubH, "Map Helpers", TpBody, TpBottom);
		{
			CUIRect Row;
			if(NextRow(TpBody, true, TpBottom, Row))
			{
				CUIRect Lbl, Seg;
				Row.VSplitLeft(96.0f, &Lbl, &Seg);
				Ui()->DoLabel(&Lbl, "TP Exit Peek", 12.0f, TEXTALIGN_ML);
				CUIRect B0, B1, B2;
				const float SegW = (Seg.w - 4.0f) / 3.0f;
				Seg.VSplitLeft(SegW, &B0, &Seg);
				Seg.VSplitLeft(2.0f, nullptr, &Seg);
				Seg.VSplitLeft(SegW, &B1, &Seg);
				Seg.VSplitLeft(2.0f, nullptr, &B2);
				static CButtonContainer s_TpOff, s_TpNear, s_TpAim;
				if(DoButton_Menu(&s_TpOff, "Off", g_Config.m_JcTpPeek == 0, &B0, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
					g_Config.m_JcTpPeek = 0;
				if(DoButton_Menu(&s_TpNear, "Near/Aim", g_Config.m_JcTpPeek == 1, &B1, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
					g_Config.m_JcTpPeek = 1;
				if(DoButton_Menu(&s_TpAim, "Aim", g_Config.m_JcTpPeek == 2, &B2, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
					g_Config.m_JcTpPeek = 2;
				BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcTpPeek, &Row);
				AttachTooltip(&g_Config.m_JcTpPeek, Row, "Shows a live PiP preview of a teleporter's exit (and freeze warning) when near or aiming at its entrance.");
			}
		}
		if(TpPeekSubH > 4.0f)
			AddSlider(TpBody, false, TpBottom, &g_Config.m_JcTpPeekSize, &g_Config.m_JcTpPeekSize, "TP Peek Size", 14, 36, "%");
		{
			CUIRect Row;
			if(NextRow(TpBody, false, TpBottom, Row))
			{
				CUIRect Lbl, Seg;
				Row.VSplitLeft(96.0f, &Lbl, &Seg);
				Ui()->DoLabel(&Lbl, "Switch X-Ray", 12.0f, TEXTALIGN_ML);
				CUIRect B0, B1, B2;
				const float SegW = (Seg.w - 4.0f) / 3.0f;
				Seg.VSplitLeft(SegW, &B0, &Seg);
				Seg.VSplitLeft(2.0f, nullptr, &Seg);
				Seg.VSplitLeft(SegW, &B1, &Seg);
				Seg.VSplitLeft(2.0f, nullptr, &B2);
				static CButtonContainer s_SwOff, s_SwNear, s_SwAlways;
				if(DoButton_Menu(&s_SwOff, "Off", g_Config.m_JcSwitchXray == 0, &B0, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_L))
					g_Config.m_JcSwitchXray = 0;
				if(DoButton_Menu(&s_SwNear, "Near/Aim", g_Config.m_JcSwitchXray == 1, &B1, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_NONE))
					g_Config.m_JcSwitchXray = 1;
				if(DoButton_Menu(&s_SwAlways, "Always", g_Config.m_JcSwitchXray == 2, &B2, BUTTONFLAG_LEFT, nullptr, IGraphics::CORNER_R))
					g_Config.m_JcSwitchXray = 2;
				BestClientSettingsSearch::DrawItemHighlight(&g_Config.m_JcSwitchXray, &Row);
				AttachTooltip(&g_Config.m_JcSwitchXray, Row, "Draws glowing lines connecting switches to their doors/targets (also bindable via +jc_switch_xray).");
			}
		}
		static CButtonContainer s_SwXrayReader, s_SwXrayClear;
		AddCommandBind(TpBody, false, TpBottom, &s_SwXrayReader, &s_SwXrayClear, "X-Ray Hold Key", "+jc_switch_xray",
			"Hold this key anytime to reveal all switch-to-door connections on screen.");
	}

	CUIRect ContentRect = {MainView.x, StartY, MainView.w, std::max(LeftCol.y - StartY, RightCol.y - StartY) + 8.0f};
	s_JcScrollRegion.AddRect(ContentRect);
	s_JcScrollRegion.End();
}
