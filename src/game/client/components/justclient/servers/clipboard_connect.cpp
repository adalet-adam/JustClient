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

// =========================================================================
// #39 Clipboard IP Connect Banner (DDNet Native Theme)
// =========================================================================
static bool ExtractServerAddressFromClipboard(const char *pRaw, char *pOut, size_t OutSize)
{
	if(!pRaw || !pRaw[0])
		return false;

	const char *p = str_utf8_skip_whitespaces(pRaw);
	if(!p || !*p)
		return false;

	char aBuf[128];
	str_copy(aBuf, p, sizeof(aBuf));
	// Stop at first newline or whitespace
	for(char *c = aBuf; *c; ++c)
	{
		if(*c == '\r' || *c == '\n' || *c == ' ' || *c == '\t')
		{
			*c = '\0';
			break;
		}
	}

	const char *pAddr = aBuf;
	if(str_startswith_nocase(pAddr, "ddnet://"))
		pAddr += 8;
	else if(str_startswith_nocase(pAddr, "tw-0.6+udp://"))
		pAddr += 13;
	else if(str_startswith_nocase(pAddr, "tw-0.7+udp://"))
		pAddr += 13;

	const char *pColon = strrchr(pAddr, ':');
	if(!pColon || pColon == pAddr || !pColon[1])
		return false;

	// Verify port is numeric 1..65535
	int Port = 0;
	for(const char *d = pColon + 1; *d; ++d)
	{
		if(*d < '0' || *d > '9')
			return false;
		Port = Port * 10 + (*d - '0');
		if(Port > 65535)
			return false;
	}
	if(Port < 1024 || Port > 65535)
		return false;

	// Verify host has at least one dot and only valid hostname/IP chars
	bool HasDot = false;
	for(const char *h = pAddr; h < pColon; ++h)
	{
		const char ch = *h;
		if(ch == '.')
			HasDot = true;
		else if(!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '[' || ch == ']' || ch == ':'))
			return false;
	}
	if(!HasDot)
		return false;

	str_copy(pOut, pAddr, OutSize);
	return true;
}

void CJustClient::UpdateClipboardConnect()
{
	if(!g_Config.m_JcClipboardConnect || !GameClient()->m_Menus.IsActive())
		return;
	const int64_t Now = time_get();
	if(Now < m_NextClipboardPoll)
		return;
	m_NextClipboardPoll = Now + (time_freq() * 6) / 10;

	const std::string ClipText = Input()->GetClipboardText();
	char aExtracted[128];
	if(!ExtractServerAddressFromClipboard(ClipText.c_str(), aExtracted, sizeof(aExtracted)))
	{
		m_ClipboardAddr.clear();
		return;
	}

	if(m_DismissedClipboard == aExtracted)
		return;
	if(Client()->State() == IClient::STATE_ONLINE && str_comp_nocase(Client()->ConnectAddressString(), aExtracted) == 0)
		return;

	m_ClipboardAddr = aExtracted;
}

void CJustClient::RenderClipboardBanner()
{
	if(!g_Config.m_JcClipboardConnect || m_ClipboardAddr.empty() || !GameClient()->m_Menus.IsActive())
		return;

	const CUIRect *pScreen = Ui()->Screen();
	const float W = 400.0f;
	const float H = 34.0f;
	const float BottomOffset = m_CrashRestoreAvailable ? 54.0f : 12.0f;
	CUIRect Box = {(pScreen->w - W) * 0.5f, pScreen->h - H - BottomOffset, W, H};

	// 100% DDNet default theme panel + buttons
	BestClientUiTheme::DrawUiMainPanel(&Box, ColorRGBA(0.0f, 0.0f, 0.0f, 0.5f), false, IGraphics::CORNER_ALL, 6.0f);
	Box.Margin(6.0f, &Box);

	CUIRect TextRect, BtnConnect, BtnDismiss;
	Box.VSplitRight(64.0f, &Box, &BtnDismiss);
	Box.VSplitRight(5.0f, &Box, nullptr);
	Box.VSplitRight(76.0f, &TextRect, &BtnConnect);
	TextRect.VSplitRight(6.0f, &TextRect, nullptr);

	char aLabel[160];
	str_format(aLabel, sizeof(aLabel), "Clipboard server: %s", m_ClipboardAddr.c_str());
	SLabelProperties Props;
	Props.m_MaxWidth = TextRect.w;
	Props.m_EllipsisAtEnd = true;
	Ui()->DoLabel(&TextRect, aLabel, 11.5f, TEXTALIGN_ML, Props);

	static CButtonContainer s_ClipConnBtn, s_ClipDismissBtn;
	if(GameClient()->m_Menus.DoButton_Menu(&s_ClipConnBtn, Localize("Connect"), 0, &BtnConnect))
	{
		const std::string Target = m_ClipboardAddr;
		m_DismissedClipboard = Target;
		m_ClipboardAddr.clear();
		Client()->Connect(Target.c_str());
	}
	if(GameClient()->m_Menus.DoButton_Menu(&s_ClipDismissBtn, Localize("Close"), 0, &BtnDismiss))
	{
		m_DismissedClipboard = m_ClipboardAddr;
		m_ClipboardAddr.clear();
	}
}

