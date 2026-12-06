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

CBindSlot CJustClient::ParseKogLoginBind() const
{
	const char *pBindString = g_Config.m_JcKogLoginBind;
	if(!pBindString || !pBindString[0])
		return EMPTY_BIND_SLOT;

	char aToken[32];
	int ModifierMask = KeyModifier::NONE;
	const char *pCur = pBindString;
	while(true)
	{
		const char *pPlus = str_find(pCur, "+");
		if(!pPlus)
			break;
		const size_t Len = std::min<size_t>(pPlus - pCur, sizeof(aToken) - 1);
		mem_copy(aToken, pCur, Len);
		aToken[Len] = '\0';
		if(str_comp_nocase(aToken, "shift") == 0)
			ModifierMask |= (1 << KeyModifier::SHIFT);
		else if(str_comp_nocase(aToken, "ctrl") == 0)
			ModifierMask |= (1 << KeyModifier::CTRL);
		else if(str_comp_nocase(aToken, "alt") == 0)
			ModifierMask |= (1 << KeyModifier::ALT);
		else if(str_comp_nocase(aToken, "gui") == 0)
			ModifierMask |= (1 << KeyModifier::GUI);
		else
			return EMPTY_BIND_SLOT;
		pCur = pPlus + 1;
	}

	const int Key = Input()->FindKeyByName(pCur);
	if(Key == KEY_UNKNOWN || Key == KEY_ESCAPE)
		return EMPTY_BIND_SLOT;
	return CBindSlot(Key, ModifierMask);
}

bool CJustClient::IsCurrentServerKoG() const
{
	const CServerInfo &Info = Client()->ServerInfo();
	if(str_comp_nocase(Info.m_aCommunityId, "kog") == 0)
		return true;
	if(str_find_nocase(Info.m_aName, "kog.tw") != nullptr || str_find_nocase(Info.m_aName, "king of gores") != nullptr)
		return true;
	if(str_find_nocase(Info.m_aGameType, "gores") != nullptr && str_find_nocase(Info.m_aName, "kog") != nullptr)
		return true;
	const char *pAddr = Client()->ConnectAddressString();
	if(pAddr && pAddr[0] && str_find_nocase(pAddr, "kog.tw") != nullptr)
		return true;
	return false;
}

void CJustClient::UpdateKogAutoLogin()
{
	if(m_KogAutoLoginDone || !g_Config.m_JcKogAutoLogin)
		return;
	if(Client()->State() != IClient::STATE_ONLINE || m_KogOnlineSince == 0)
		return;
	if(!GameClient()->m_Snap.m_pLocalInfo)
		return;

	const int64_t Now = time_get();
	const int64_t Freq = time_freq();
	if(Now - m_KogOnlineSince < (Freq * 9) / 10)
		return;

	if(!IsCurrentServerKoG())
	{
		if(Now - m_KogOnlineSince > Freq * 5)
			m_KogAutoLoginDone = true;
		return;
	}

	m_KogAutoLoginDone = true;
	const CBindSlot Slot = ParseKogLoginBind();
	if(Slot.m_Key == KEY_UNKNOWN)
		return;

	const char *pCmd = GameClient()->m_Binds.Get(Slot);
	if(pCmd && pCmd[0] != '\0')
	{
		Console()->ExecuteLineStroked(1, pCmd, IConsole::CLIENT_ID_UNSPECIFIED);
		log_info("justclient", "KoG Auto-Login triggered bind '%s'", g_Config.m_JcKogLoginBind);
	}
	else
	{
		log_info("justclient", "KoG Auto-Login skipped: no command bound to '%s'", g_Config.m_JcKogLoginBind);
	}
}

