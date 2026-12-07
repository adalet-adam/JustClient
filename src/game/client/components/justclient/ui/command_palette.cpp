#include "../justclient.h"

#include <base/io.h>
#include <base/log.h>
#include <base/math.h>
#include <base/os.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/demo.h>
#include <engine/font_icons.h>
#include <engine/friends.h>
#include <engine/graphics.h>
#include <engine/map.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/client_data.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/bestclient/settings_search.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/components/camera.h>
#include <game/client/components/chat.h>
#include <game/client/components/menus.h>
#include <game/client/components/sounds.h>
#include <game/client/gameclient.h>
#include <game/client/laser_data.h>
#include <game/client/pickup_data.h>
#include <game/client/prediction/entities/character.h>
#include <game/client/projectile_data.h>
#include <game/client/render.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/collision.h>
#include <game/localization.h>
#include <game/mapitems.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	bool ContainsCaseInsensitive(const char *pHaystack, const char *pNeedle)
	{
		if(!pNeedle || pNeedle[0] == '\0')
			return true;
		if(!pHaystack)
			return false;
		return str_find_nocase(pHaystack, pNeedle) != nullptr;
	}

	struct SPaletteItem
	{
		std::string m_Title;
		std::string m_Category;
		std::string m_Status;
		int m_ActionId = 0;
		int *m_pToggleVar = nullptr;
	};
}
void CJustClient::TogglePalette()
{
	m_PaletteOpen = !m_PaletteOpen;
	if(m_PaletteOpen)
	{
		m_PaletteInput.Clear();
		m_PaletteSelected = 0;
		m_PaletteInput.Activate(EInputPriority::UI);
	}
	else
	{
		m_PaletteInput.Deactivate();
	}
}


void CJustClient::RenderCommandPalette()
{
	if(!m_PaletteOpen)
		return;

	BestClientUiTheme::CMenuThemeScope ThemeScope(true);
	const bool NeedOwnCursor = !GameClient()->m_Menus.IsActive();
	if(NeedOwnCursor)
	{
		Ui()->StartCheck();
		Ui()->Update();
	}

	const CUIRect *pScreen = Ui()->Screen();
	pScreen->Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.68f), IGraphics::CORNER_NONE, 0.0f);

	const float ModalW = std::min(440.0f, pScreen->w - 40.0f);
	const float ModalH = std::min(340.0f, pScreen->h - 60.0f);
	CUIRect Modal = {(pScreen->w - ModalW) * 0.5f, (pScreen->h - ModalH) * 0.42f, ModalW, ModalH};
	BestClientUiTheme::DrawUiMainPanel(&Modal, ColorRGBA(0.0f, 0.0f, 0.0f, 0.85f), false, IGraphics::CORNER_ALL, 10.0f);

	CUIRect Inner = Modal;
	Inner.Margin(12.0f, &Inner);

	CUIRect Header, SearchRow, ListArea, Footer;
	Inner.HSplitTop(22.0f, &Header, &Inner);
	{
		CUIRect TitleRect, CloseBtn;
		Header.VSplitRight(60.0f, &TitleRect, &CloseBtn);
		Ui()->DoLabel(&TitleRect, "JustClient", 16.0f, TEXTALIGN_ML);
		static CButtonContainer s_PaletteCloseBtn;
		if(GameClient()->m_Menus.DoButton_Menu(&s_PaletteCloseBtn, Localize("Close"), 0, &CloseBtn))
		{
			if(NeedOwnCursor)
				Ui()->FinishCheck();
			TogglePalette();
			return;
		}
	}

	Inner.HSplitTop(6.0f, nullptr, &Inner);
	Inner.HSplitTop(22.0f, &SearchRow, &ListArea);
	ListArea.HSplitTop(6.0f, nullptr, &ListArea);
	ListArea.HSplitBottom(16.0f, &ListArea, &Footer);
	ListArea.HSplitBottom(4.0f, &ListArea, nullptr);

	Ui()->DoEditBox_Search(&m_PaletteInput, &SearchRow, 12.0f, false);

	// Build filtered command list
	std::vector<SPaletteItem> vAll = {
		{"Save Instant Clip", "Clips", "", 1, nullptr},
		{"Save Short GIF Clip", "Clips", "", 2, nullptr},
		{"Open Clips Folder", "Clips", "", 3, nullptr},
		{"Clear Freeze Heatmap", "QoL", "", 4, nullptr},
		{"Reset Session Stats", "Stats", "", 5, nullptr},
		{"Cancel Auto-Join", "Server", m_AutoJoinActive ? "Active" : "Off", 6, nullptr},
		{"Maximum FPS Mode", "Performance", g_Config.m_JcUltraFps ? "On" : "Off", 0, &g_Config.m_JcUltraFps},
		{"Vulkan Tear-Free (MAILBOX)", "Vulkan", g_Config.m_JcVulkanTearFree ? "On" : "Off", 0, &g_Config.m_JcVulkanTearFree},
		{"Reflex-Style Frame Pacing", "Vulkan", g_Config.m_JcVulkanLowLatencyPacing ? "On" : "Off", 0, &g_Config.m_JcVulkanLowLatencyPacing},
		{"Vulkan HDR10 / scRGB", "Vulkan", g_Config.m_JcVulkanHdr ? "On" : "Off", 0, &g_Config.m_JcVulkanHdr},
		{"Optical Bloom", "Visuals", g_Config.m_JcBloom ? "On" : "Off", 0, &g_Config.m_JcBloom},
		{"Auto Lag Detector", "QoL", g_Config.m_JcLagDetector ? "On" : "Off", 0, &g_Config.m_JcLagDetector},
		{"Session Summary HUD", "Stats", g_Config.m_JcSessionHud ? "On" : "Off", 0, &g_Config.m_JcSessionHud},
		{"Per-Event Audio Mixer", "Audio", g_Config.m_JcSndMixer ? "On" : "Off", 0, &g_Config.m_JcSndMixer},
		{"Player Notes in Scoreboard", "Notes", g_Config.m_JcPlayerNotesScoreboard ? "On" : "Off", 0, &g_Config.m_JcPlayerNotesScoreboard},
		{"See BestClient Players", "QoL", g_Config.m_JcSeeBestClientPlayers ? "On" : "Off", 0, &g_Config.m_JcSeeBestClientPlayers},
		{"Discord Rich Presence", "Social", g_Config.m_JcDiscordRpc ? "On" : "Off", 0, &g_Config.m_JcDiscordRpc},
		{"Fast Visual Hook & Shots", "Latency", g_Config.m_JcFastVisualHook ? "On" : "Off", 0, &g_Config.m_JcFastVisualHook},
		{"Instant Audio & Effects", "Latency", g_Config.m_JcInstantEvents ? "On" : "Off", 0, &g_Config.m_JcInstantEvents},
		{"Crash-Only Reconnect", "Safety", g_Config.m_JcCrashRestore ? "On" : "Off", 0, &g_Config.m_JcCrashRestore},
		{"Freeze Heatmap Mode", "QoL", g_Config.m_JcFreezeHeatmap == 0 ? "Off" : (g_Config.m_JcFreezeHeatmap == 1 ? "Always" : "Fast Practice"), 7, nullptr},
		{"Just Input Mode", "Latency", g_Config.m_BcInputs == BC_INPUTS_JUST ? "On" : "Off", 8, nullptr},
		{"Speed-Pull Distortion", "Visuals", g_Config.m_JcSpeedPullFx ? "On" : "Off", 0, &g_Config.m_JcSpeedPullFx},
		{"Verlet Rope Hook Physics", "Visuals", g_Config.m_JcRopeHook ? "On" : "Off", 0, &g_Config.m_JcRopeHook},
		{"Shockwave & Ember Impact", "Visuals", g_Config.m_JcShockwaveFx ? "On" : "Off", 0, &g_Config.m_JcShockwaveFx},
		{"Teleport & Finish Vortex", "Visuals", g_Config.m_JcPortalVortexFx ? "On" : "Off", 0, &g_Config.m_JcPortalVortexFx},
		{"Landing Dust & Wall Sparks", "Visuals", g_Config.m_JcSurfaceFx ? "On" : "Off", 0, &g_Config.m_JcSurfaceFx},
		{"Last Freeze Trajectory", "Visuals", g_Config.m_JcFreezeTrajectory ? "On" : "Off", 0, &g_Config.m_JcFreezeTrajectory},
		{"Micro Camera Shake", "Visuals", g_Config.m_JcMicroShake ? "On" : "Off", 0, &g_Config.m_JcMicroShake},
		{"Picture-in-Picture Camera", "Camera", g_Config.m_JcPipCam ? "On" : "Off", 0, &g_Config.m_JcPipCam},
		{"Cycle PiP Camera Target", "Camera", "Next", 10, nullptr},
		{"Teleporter Live Exit Peek", "Camera", g_Config.m_JcTpPeek == 0 ? "Off" : (g_Config.m_JcTpPeek == 1 ? "Near/Aim" : "Aim Only"), 11, nullptr},
		{"Switch-to-Door X-Ray", "Visuals", g_Config.m_JcSwitchXray == 0 ? "Off" : (g_Config.m_JcSwitchXray == 1 ? "Near/Aim" : "Always"), 12, nullptr},
		{"Play Slow-Mo Fail Replay", "Replay", m_FailReplayPlaying ? "Stop" : "Play", 13, nullptr},
		{"Fail Replay Mode", "Replay", g_Config.m_JcFailReplay == 0 ? "Off" : (g_Config.m_JcFailReplay == 1 ? "Manual" : "Auto Freeze"), 14, nullptr},
		{"Edit PiP Positions (HUD Editor)", "Camera", "Open", 15, nullptr},
		{"Open JustClient Configs", "Configs", "Open", 9, nullptr},
	};

	const char *pQuery = m_PaletteInput.GetString();
	std::vector<SPaletteItem> vFiltered;
	for(const auto &Item : vAll)
	{
		if(ContainsCaseInsensitive(Item.m_Title.c_str(), pQuery) || ContainsCaseInsensitive(Item.m_Category.c_str(), pQuery))
			vFiltered.push_back(Item);
	}

	int ExecuteIdx = -1;
	static CListBox s_PaletteListBox;
	bool WantScrollToSelected = false;
	if(m_PaletteScrollDelta != 0)
	{
		m_PaletteSelected += m_PaletteScrollDelta;
		m_PaletteScrollDelta = 0;
		WantScrollToSelected = true;
	}
	if(!vFiltered.empty())
		m_PaletteSelected = std::clamp(m_PaletteSelected, 0, (int)vFiltered.size() - 1);
	else
		m_PaletteSelected = 0;

	s_PaletteListBox.SetActive(true);
	s_PaletteListBox.DoStart(22.0f, (int)vFiltered.size(), 1, 3, m_PaletteSelected, &ListArea, true);
	if(WantScrollToSelected)
		s_PaletteListBox.ScrollToSelected();
	for(size_t i = 0; i < vFiltered.size(); i++)
	{
		const CListboxItem Item = s_PaletteListBox.DoNextItem(reinterpret_cast<const void *>(static_cast<uintptr_t>(0x7C1000 + i)), (int)i == m_PaletteSelected);
		if(!Item.m_Visible)
			continue;

		CUIRect Row = Item.m_Rect;
		Row.VMargin(2.0f, &Row);
		CUIRect LeftRect, RightRect;
		Row.VSplitRight(96.0f, &LeftRect, &RightRect);
		LeftRect.VSplitLeft(6.0f, nullptr, &LeftRect);
		RightRect.VSplitRight(6.0f, &RightRect, nullptr);

		Ui()->DoLabel(&LeftRect, vFiltered[i].m_Title.c_str(), 11.5f, TEXTALIGN_ML);
		const char *pRightText = !vFiltered[i].m_Status.empty() ? vFiltered[i].m_Status.c_str() : vFiltered[i].m_Category.c_str();
		Ui()->DoLabel(&RightRect, pRightText, 10.5f, TEXTALIGN_MR);
	}
	const int NewSelected = s_PaletteListBox.DoEnd();
	if(NewSelected >= 0 && NewSelected < (int)vFiltered.size())
		m_PaletteSelected = NewSelected;

	if(s_PaletteListBox.WasItemActivated() || Input()->KeyPress(KEY_RETURN) || Input()->KeyPress(KEY_KP_ENTER))
		ExecuteIdx = m_PaletteSelected;

	if(ExecuteIdx >= 0 && ExecuteIdx < (int)vFiltered.size())
	{
		const auto &Chosen = vFiltered[ExecuteIdx];
		if(Chosen.m_pToggleVar)
		{
			*Chosen.m_pToggleVar = (*Chosen.m_pToggleVar == 0) ? 1 : 0;
		}
		else
		{
			switch(Chosen.m_ActionId)
			{
			case 1: SaveClip(false); break;
			case 2: SaveClip(true); break;
			case 3: OpenClipsFolder(); break;
			case 4: ClearHeatmap(); ShowToast("Freeze Heatmap", "Cleared for current map.", nullptr, false, 3.0f); break;
			case 5: ResetSessionStats(); ShowToast("Session Stats", "Reset.", nullptr, false, 3.0f); break;
			case 6: CancelAutoJoin(); break;
			case 7: g_Config.m_JcFreezeHeatmap = (g_Config.m_JcFreezeHeatmap + 1) % 3; break;
			case 8: g_Config.m_BcInputs = (g_Config.m_BcInputs == BC_INPUTS_JUST) ? BC_INPUTS_OFF : BC_INPUTS_JUST; break;
			case 9:
				BestClientSettingsSearch::CloseSearchTab();
				g_Config.m_UiSettingsPage = CMenus::SETTINGS_JUSTCLIENT;
				GameClient()->m_Menus.SetJustClientSettingsTab(3);
				GameClient()->m_Menus.SetShowStart(false);
				GameClient()->m_Menus.SetMenuPage(CMenus::PAGE_SETTINGS);
				GameClient()->m_Menus.SetActive(true);
				break;
			case 10: CyclePipTarget(); break;
			case 11: g_Config.m_JcTpPeek = (g_Config.m_JcTpPeek + 1) % 3; break;
			case 12: g_Config.m_JcSwitchXray = (g_Config.m_JcSwitchXray + 1) % 3; break;
			case 13: TriggerFailReplay(false); break;
			case 14: g_Config.m_JcFailReplay = (g_Config.m_JcFailReplay + 1) % 3; break;
			case 15:
				if(Client()->State() == IClient::STATE_ONLINE || Client()->State() == IClient::STATE_DEMOPLAYBACK)
				{
					GameClient()->m_Menus.SetActive(false);
					GameClient()->m_HudEditor.Activate();
				}
				else
				{
					ShowToast("HUD Editor", "Join a server or demo first to move PiP windows", nullptr, false, 3.0f);
				}
				break;
			default: break;
			}
		}
		if(NeedOwnCursor)
			Ui()->FinishCheck();
		TogglePalette();
		return;
	}

	Ui()->DoLabel(&Footer, "Enter / Double-click: Run   Esc: Close", 9.5f, TEXTALIGN_MC);

	if(NeedOwnCursor)
	{
		Ui()->FinishCheck();
		RenderTools()->RenderCursor(vec2(Ui()->MouseX(), Ui()->MouseY()), 24.0f);
	}
}

