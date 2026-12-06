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

void CJustClient::ShowToast(const char *pTitle, const char *pSubtitle, const char *pFolderPath, bool AskOpenFolder, float DurationSec)
{
	m_Toast.m_Active = true;
	m_Toast.m_Title = pTitle ? pTitle : "";
	m_Toast.m_Subtitle = pSubtitle ? pSubtitle : "";
	m_Toast.m_FolderPath = pFolderPath ? pFolderPath : "";
	m_Toast.m_AskOpenFolder = AskOpenFolder && !m_Toast.m_FolderPath.empty();
	m_Toast.m_ExpireTime = time_get() + (int64_t)(DurationSec * (float)time_freq());
}


void CJustClient::RenderToast()
{
	if(!m_Toast.m_Active)
		return;

	const int64_t Now = time_get();
	if(Now >= m_Toast.m_ExpireTime)
	{
		m_Toast.m_Active = false;
		return;
	}

	BestClientUiTheme::CMenuThemeScope ThemeScope(true);
	const bool CanInteract = GameClient()->m_Menus.IsActive();
	const CUIRect *pScreen = Ui()->Screen();
	const bool ShowButtons = m_Toast.m_AskOpenFolder && CanInteract;
	const float ToastW = 280.0f;
	const float ToastH = ShowButtons ? 68.0f : 44.0f;
	CUIRect Box = CanInteract
		? CUIRect{(pScreen->w - ToastW) * 0.5f, m_AutoJoinActive ? 28.0f : 3.0f, ToastW, ToastH}
		: CUIRect{pScreen->w - ToastW - 12.0f, pScreen->h - ToastH - 12.0f, ToastW, ToastH};

	BestClientUiTheme::DrawUiMainPanel(&Box, ColorRGBA(0.0f, 0.0f, 0.0f, 0.84f), false, IGraphics::CORNER_ALL, 8.0f);
	CUIRect Inner = Box;
	Inner.Margin(8.0f, &Inner);

	CUIRect TitleRect, SubRow, BtnRow;
	Inner.HSplitTop(15.0f, &TitleRect, &SubRow);
	Ui()->DoLabel(&TitleRect, m_Toast.m_Title.c_str(), 12.0f, TEXTALIGN_ML);

	if(ShowButtons)
	{
		SubRow.HSplitBottom(22.0f, &SubRow, &BtnRow);
		SubRow.HSplitBottom(4.0f, &SubRow, nullptr);
	}

	Ui()->DoLabel(&SubRow, m_Toast.m_Subtitle.c_str(), 10.0f, TEXTALIGN_ML);

	if(ShowButtons)
	{
		CUIRect OpenBtn, CloseBtn;
		BtnRow.VSplitRight(64.0f, &OpenBtn, &CloseBtn);
		OpenBtn.VSplitRight(5.0f, &OpenBtn, nullptr);

		static CButtonContainer s_OpenFolderBtn, s_CloseToastBtn;
		if(GameClient()->m_Menus.DoButton_Menu(&s_OpenFolderBtn, Localize("Open Folder"), 0, &OpenBtn))
		{
			os_open_file(m_Toast.m_FolderPath.c_str());
			m_Toast.m_Active = false;
		}
		if(GameClient()->m_Menus.DoButton_Menu(&s_CloseToastBtn, Localize("Close"), 0, &CloseBtn))
		{
			m_Toast.m_Active = false;
		}
	}
}

