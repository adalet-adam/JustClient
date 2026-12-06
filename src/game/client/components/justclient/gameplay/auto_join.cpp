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

void CJustClient::UpdateAutoJoin()
{
	if(!m_AutoJoinActive)
		return;

	const int64_t Now = time_get();
	if(Now < m_AutoJoinNextPoll)
		return;
	m_AutoJoinNextPoll = Now + time_freq() * 2;

	const int NumServers = ServerBrowser()->NumServers();
	for(int i = 0; i < NumServers; i++)
	{
		const CServerInfo *pInfo = ServerBrowser()->Get(i);
		if(!pInfo)
			continue;
		const bool AddrMatch =
			str_comp(pInfo->m_aAddress, m_AutoJoinAddr.c_str()) == 0 ||
			str_find(pInfo->m_aAddress, m_AutoJoinAddr.c_str()) != nullptr ||
			str_find(m_AutoJoinAddr.c_str(), pInfo->m_aAddress) != nullptr;
		if(AddrMatch)
		{
			m_AutoJoinLastPlayers = pInfo->m_NumClients;
			m_AutoJoinLastMax = pInfo->m_MaxClients > 0 ? pInfo->m_MaxClients : pInfo->m_MaxPlayers;
			if(m_AutoJoinName.empty() && pInfo->m_aName[0] != '\0')
				m_AutoJoinName = pInfo->m_aName;

			const bool ClientsHasSlot = pInfo->m_MaxClients <= 0 || pInfo->m_NumClients < pInfo->m_MaxClients;
			const bool PlayersHasSlot = pInfo->m_MaxPlayers <= 0 || pInfo->m_NumPlayers < pInfo->m_MaxPlayers;
			if((pInfo->m_MaxClients > 0 || pInfo->m_MaxPlayers > 0) && ClientsHasSlot && PlayersHasSlot)
			{
				const std::string TargetAddr = m_AutoJoinAddr;
				const std::string TargetName = m_AutoJoinName.empty() ? TargetAddr : m_AutoJoinName;
				m_AutoJoinActive = false;
				GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_CHAT_HIGHLIGHT, 1.0f);
				ShowToast("Slot opened!", TargetName.c_str(), nullptr, false, 5.0f);
				Client()->Connect(TargetAddr.c_str());
				return;
			}
			break;
		}
	}

	// Refresh active server browser tab (supports KoG, DDNet, Favorites, and Internet)
	if(!ServerBrowser()->IsRefreshing())
	{
		ServerBrowser()->Refresh(ServerBrowser()->GetCurrentType());
	}
}


void CJustClient::StartAutoJoin(const char *pAddr, const char *pServerName)
{
	if(!pAddr || pAddr[0] == '\0')
		return;
	m_AutoJoinActive = true;
	m_AutoJoinAddr = pAddr;
	m_AutoJoinName = (pServerName && pServerName[0] != '\0') ? pServerName : pAddr;
	m_AutoJoinLastPlayers = 0;
	m_AutoJoinLastMax = 0;
	m_AutoJoinNextPoll = 0;
}

void CJustClient::CancelAutoJoin()
{
	m_AutoJoinActive = false;
}


void CJustClient::RenderAutoJoinBanner()
{
	if(!m_AutoJoinActive)
		return;

	BestClientUiTheme::CMenuThemeScope ThemeScope(true);
	const CUIRect *pScreen = Ui()->Screen();
	char aBuf[160];
	if(m_AutoJoinLastMax > 0)
		str_format(aBuf, sizeof(aBuf), "Auto-Join: %s (%d/%d)", m_AutoJoinName.c_str(), m_AutoJoinLastPlayers, m_AutoJoinLastMax);
	else
		str_format(aBuf, sizeof(aBuf), "Auto-Join: %s", m_AutoJoinName.c_str());

	const float FontSize = 11.0f;
	const float TextW = TextRender()->TextWidth(FontSize, aBuf);
	const bool CanInteract = GameClient()->m_Menus.IsActive();
	const float CancelW = CanInteract ? 54.0f : 0.0f;
	const float BoxW = std::min(TextW + CancelW + 22.0f, CanInteract ? 320.0f : (pScreen->w - 20.0f));
	const float BoxH = 20.0f;
	CUIRect Box = CanInteract
		? CUIRect{(pScreen->w - BoxW) * 0.5f, 3.0f, BoxW, BoxH}
		: CUIRect{10.0f, pScreen->h - BoxH - 10.0f, BoxW, BoxH};

	BestClientUiTheme::DrawUiMainPanel(&Box, ColorRGBA(0.0f, 0.0f, 0.0f, 0.72f), false, IGraphics::CORNER_ALL, 5.0f);
	CUIRect Inner = Box;
	Inner.Margin(3.0f, &Inner);

	if(CanInteract)
	{
		CUIRect TextRect, CancelBtn;
		Inner.VSplitRight(CancelW, &TextRect, &CancelBtn);
		TextRect.VSplitLeft(5.0f, nullptr, &TextRect);
		Ui()->DoLabel(&TextRect, aBuf, FontSize, TEXTALIGN_ML);

		static CButtonContainer s_AutoJoinCancelBtn;
		if(GameClient()->m_Menus.DoButton_Menu(&s_AutoJoinCancelBtn, Localize("Cancel"), 0, &CancelBtn))
		{
			CancelAutoJoin();
		}
	}
	else
	{
		Ui()->DoLabel(&Inner, aBuf, FontSize, TEXTALIGN_MC);
	}
}

