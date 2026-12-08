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

	const int CurState = Client()->State();
	if(m_AutoJoinConnecting)
	{
		if(CurState == IClient::STATE_ONLINE)
		{
			const std::string TargetName = m_AutoJoinName.empty() ? m_AutoJoinAddr : m_AutoJoinName;
			m_AutoJoinActive = false;
			m_AutoJoinConnecting = false;
			GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_CHAT_HIGHLIGHT, 1.0f);
			ShowToast("Connected!", TargetName.c_str(), nullptr, false, 4.0f);
			return;
		}
		if(CurState == IClient::STATE_CONNECTING || CurState == IClient::STATE_LOADING)
			return;

		// Returned to OFFLINE: if server became full right as we tried to join, keep sniping automatically!
		m_AutoJoinConnecting = false;
		const char *pErr = Client()->ErrorString();
		const bool WasFull = pErr && str_find_nocase(pErr, "full") != nullptr;
		if(!WasFull && pErr && pErr[0] != '\0')
		{
			m_AutoJoinActive = false;
			return;
		}
		Client()->SetReconnectTime(0);
		m_AutoJoinNextPoll = 0;
		m_AutoJoinLastDirectReq = 0;
	}

	const int64_t Now = time_get();
	const int64_t Freq = time_freq();

	// Resolve address once if not resolved yet
	if(!m_AutoJoinHasNetAddr && !m_AutoJoinAddr.empty())
	{
		if(net_addr_from_str(&m_AutoJoinNetAddr, m_AutoJoinAddr.c_str()) == 0)
			m_AutoJoinHasNetAddr = true;
	}

	// Send direct UDP server info ping every 250ms (8x faster than full browser refresh!)
	if(m_AutoJoinHasNetAddr)
	{
		if(Now - m_AutoJoinLastDirectReq >= Freq / 4)
		{
			m_AutoJoinLastDirectReq = Now;
			ServerBrowser()->RequestServerInfo(m_AutoJoinNetAddr);
		}
	}
	else if(Now - m_AutoJoinLastFullRefresh >= Freq * 3)
	{
		m_AutoJoinLastFullRefresh = Now;
		if(!ServerBrowser()->IsRefreshing())
			ServerBrowser()->Refresh(ServerBrowser()->GetCurrentType());
	}

	// Check fresh server entry every 50ms so we react immediately as soon as the UDP reply lands
	if(Now < m_AutoJoinNextPoll)
		return;
	m_AutoJoinNextPoll = Now + Freq / 20;

	const CServerInfo *pMatchedInfo = nullptr;
	if(m_AutoJoinHasNetAddr)
	{
		if(const IServerBrowser::CServerEntry *pEntry = ServerBrowser()->Find(m_AutoJoinNetAddr))
		{
			if(pEntry->m_GotInfo)
				pMatchedInfo = &pEntry->m_Info;
		}
	}
	if(!pMatchedInfo)
	{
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
				pMatchedInfo = pInfo;
				if(!m_AutoJoinHasNetAddr && pInfo->m_NumAddresses > 0)
				{
					m_AutoJoinNetAddr = pInfo->m_aAddresses[0];
					m_AutoJoinHasNetAddr = true;
				}
				break;
			}
		}
	}

	if(pMatchedInfo)
	{
		m_AutoJoinLastPlayers = pMatchedInfo->m_NumClients;
		m_AutoJoinLastMax = pMatchedInfo->m_MaxClients > 0 ? pMatchedInfo->m_MaxClients : pMatchedInfo->m_MaxPlayers;
		if((m_AutoJoinName.empty() || m_AutoJoinName == m_AutoJoinAddr) && pMatchedInfo->m_aName[0] != '\0')
			m_AutoJoinName = pMatchedInfo->m_aName;

		const bool ClientsHasSlot = pMatchedInfo->m_MaxClients <= 0 || pMatchedInfo->m_NumClients < pMatchedInfo->m_MaxClients;
		const bool PlayersHasSlot = pMatchedInfo->m_MaxPlayers <= 0 || pMatchedInfo->m_NumPlayers < pMatchedInfo->m_MaxPlayers;
		if((pMatchedInfo->m_MaxClients > 0 || pMatchedInfo->m_MaxPlayers > 0) && ClientsHasSlot && PlayersHasSlot)
		{
			m_AutoJoinConnecting = true;
			Client()->Connect(m_AutoJoinAddr.c_str());
			return;
		}
	}
}


void CJustClient::StartAutoJoin(const char *pAddr, const char *pServerName)
{
	if(!pAddr || pAddr[0] == '\0')
		return;
	m_AutoJoinActive = true;
	m_AutoJoinConnecting = false;
	m_AutoJoinAddr = pAddr;
	m_AutoJoinName = (pServerName && pServerName[0] != '\0') ? pServerName : pAddr;
	m_AutoJoinHasNetAddr = (net_addr_from_str(&m_AutoJoinNetAddr, pAddr) == 0);
	m_AutoJoinLastPlayers = 0;
	m_AutoJoinLastMax = 0;
	m_AutoJoinNextPoll = 0;
	m_AutoJoinLastDirectReq = 0;
	m_AutoJoinLastFullRefresh = 0;
}

void CJustClient::CancelAutoJoin()
{
	m_AutoJoinActive = false;
	m_AutoJoinConnecting = false;
}


void CJustClient::RenderAutoJoinBanner()
{
	if(!m_AutoJoinActive)
		return;

	const CUIRect *pScreen = Ui()->Screen();
	char aBuf[160];
	if(m_AutoJoinConnecting)
		str_format(aBuf, sizeof(aBuf), "Auto-Join: Joining %s...", m_AutoJoinName.c_str());
	else if(m_AutoJoinLastMax > 0)
		str_format(aBuf, sizeof(aBuf), "Auto-Join: %s (%d/%d)", m_AutoJoinName.c_str(), m_AutoJoinLastPlayers, m_AutoJoinLastMax);
	else
		str_format(aBuf, sizeof(aBuf), "Auto-Join: %s", m_AutoJoinName.c_str());

	const float FontSize = 11.0f;
	const float TextW = TextRender()->TextWidth(FontSize, aBuf);
	const bool CanInteract = GameClient()->m_Menus.IsActive();
	const float CancelW = CanInteract ? 54.0f : 0.0f;
	const float BoxW = std::min(TextW + CancelW + 22.0f, CanInteract ? 340.0f : (pScreen->w - 20.0f));
	const float BoxH = 20.0f;
	CUIRect Box = CanInteract
		? CUIRect{(pScreen->w - BoxW) * 0.5f, 3.0f, BoxW, BoxH}
		: CUIRect{10.0f, pScreen->h - BoxH - 10.0f, BoxW, BoxH};

	// Default DDNet style translucent panel
	Box.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), IGraphics::CORNER_ALL, 5.0f);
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

