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
	constexpr const char *SESSION_LOCK_FILE = "justclient_session.lock";
}
void CJustClient::WriteSessionLock(const char *pAddr, const char *pServerName, const char *pMapName)
{
	if(!pAddr || pAddr[0] == '\0')
		return;
	IOHANDLE File = Storage()->OpenFile(SESSION_LOCK_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
		return;
	char aBuf[512];
	str_format(aBuf, sizeof(aBuf), "%s\n%s\n%s\n", pAddr, pServerName ? pServerName : "", pMapName ? pMapName : "");
	io_write(File, aBuf, (unsigned)str_length(aBuf));
	io_close(File);
}

void CJustClient::ClearSessionLock()
{
	Storage()->RemoveFile(SESSION_LOCK_FILE, IStorage::TYPE_SAVE);
}

void CJustClient::CheckCrashLockOnStartup()
{
	m_CrashRestoreAvailable = false;
	if(!g_Config.m_JcCrashRestore)
	{
		ClearSessionLock();
		return;
	}

	IOHANDLE File = Storage()->OpenFile(SESSION_LOCK_FILE, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
		return;

	char aBuf[512];
	const unsigned ReadBytes = io_read(File, aBuf, sizeof(aBuf) - 1);
	io_close(File);
	aBuf[ReadBytes] = '\0';

	// Consume the stale crash lock immediately so normal restarts won't repeat it
	ClearSessionLock();

	std::vector<std::string> vLines;
	const char *pCur = aBuf;
	while(*pCur)
	{
		const char *pEnd = str_find(pCur, "\n");
		std::string Line = pEnd ? std::string(pCur, pEnd - pCur) : std::string(pCur);
		if(!Line.empty() && Line.back() == '\r')
			Line.pop_back();
		vLines.push_back(std::move(Line));
		if(!pEnd)
			break;
		pCur = pEnd + 1;
	}

	if(!vLines.empty() && !vLines[0].empty())
	{
		m_CrashAddr = vLines[0];
		m_CrashServerName = (vLines.size() > 1 && !vLines[1].empty()) ? vLines[1] : m_CrashAddr;
		m_CrashMapName = (vLines.size() > 2) ? vLines[2] : "";
		m_CrashRestoreAvailable = true;
	}
}

void CJustClient::ReconnectCrashServer()
{
	if(!m_CrashRestoreAvailable || m_CrashAddr.empty())
		return;
	const std::string Addr = m_CrashAddr;
	m_CrashRestoreAvailable = false;
	Client()->Connect(Addr.c_str());
}

void CJustClient::DismissCrashRestore()
{
	m_CrashRestoreAvailable = false;
}


void CJustClient::RenderCrashRestoreBanner()
{
	if(!m_CrashRestoreAvailable || Client()->State() != IClient::STATE_OFFLINE || !GameClient()->m_Menus.IsActive())
		return;

	BestClientUiTheme::CMenuThemeScope ThemeScope(true);
	const CUIRect *pScreen = Ui()->Screen();
	const float BannerW = 420.0f;
	const float BannerH = 52.0f;
	CUIRect Banner = {(pScreen->w - BannerW) * 0.5f, 28.0f, BannerW, BannerH};

	BestClientUiTheme::DrawUiMainPanel(&Banner, ColorRGBA(0.0f, 0.0f, 0.0f, 0.72f), false, IGraphics::CORNER_ALL, 10.0f);
	CUIRect Inner = Banner;
	Inner.Margin(8.0f, &Inner);

	CUIRect InfoArea, ButtonsArea;
	Inner.VSplitRight(170.0f, &InfoArea, &ButtonsArea);
	InfoArea.VSplitRight(8.0f, &InfoArea, nullptr);

	CUIRect TitleRect, SubRect;
	InfoArea.HSplitTop(18.0f, &TitleRect, &SubRect);
	Ui()->DoLabel(&TitleRect, Localize("Unexpected shutdown detected"), 12.0f, TEXTALIGN_ML);

	char aSub[160];
	if(!m_CrashMapName.empty())
		str_format(aSub, sizeof(aSub), "%s (%s)", m_CrashServerName.c_str(), m_CrashMapName.c_str());
	else
		str_copy(aSub, m_CrashServerName.c_str());
	Ui()->DoLabel(&SubRect, aSub, 10.0f, TEXTALIGN_ML);

	CUIRect ReconnectBtn, DismissBtn;
	ButtonsArea.HMargin(4.0f, &ButtonsArea);
	ButtonsArea.VSplitRight(56.0f, &ReconnectBtn, &DismissBtn);
	ReconnectBtn.VSplitRight(5.0f, &ReconnectBtn, nullptr);

	static CButtonContainer s_ReconnectBtn, s_DismissBtn;
	if(GameClient()->m_Menus.DoButton_Menu(&s_ReconnectBtn, Localize("Reconnect"), 0, &ReconnectBtn))
		ReconnectCrashServer();
	if(GameClient()->m_Menus.DoButton_Menu(&s_DismissBtn, Localize("Close"), 0, &DismissBtn))
		DismissCrashRestore();
}

