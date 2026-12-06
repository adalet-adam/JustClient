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
// #41 Mentions & Whispers Inbox + Pinned Anti-Spam Overlay Above Chat
// =========================================================================
void CJustClient::AddInboxMessage(const char *pAuthor, const char *pMessage, bool IsWhisper)
{
	if((!g_Config.m_JcMentionsInbox && !g_Config.m_JcMentionsPin) || !pMessage || !pMessage[0])
		return;
	char aTime[16];
	str_timestamp_format(aTime, sizeof(aTime), "%H:%M:%S");

	SInboxEntry Entry;
	Entry.m_Time = aTime;
	Entry.m_Author = (pAuthor && pAuthor[0]) ? pAuthor : "Server";
	Entry.m_Message = pMessage;
	Entry.m_Server = Client()->ServerInfo().m_aName;
	Entry.m_IsWhisper = IsWhisper;
	Entry.m_CreatedTime = time_get();

	m_vInbox.insert(m_vInbox.begin(), std::move(Entry));
	if(m_vInbox.size() > 80)
		m_vInbox.resize(80);
	m_UnreadInbox++;
}

void CJustClient::ClearInbox()
{
	m_vInbox.clear();
	m_UnreadInbox = 0;
}

void CJustClient::RenderPinnedMentions()
{
	if(!g_Config.m_JcMentionsPin || Client()->State() != IClient::STATE_ONLINE || m_vInbox.empty())
		return;
	if(GameClient()->m_Menus.IsActive())
		return;

	const int64_t Now = time_get();
	const float Freq = (float)time_freq();
	const float MaxSec = (float)std::clamp(g_Config.m_JcMentionsPinSec, 3, 60);

	struct SPinnedItem
	{
		const SInboxEntry *m_pEntry;
		float m_Alpha;
		int m_RemainingSec;
	};
	// Collect up to 4 active pinned mentions/whispers (newest at bottom, right above chat)
	std::vector<SPinnedItem> vActive;
	for(const auto &Entry : m_vInbox)
	{
		if(Entry.m_CreatedTime <= 0)
			continue;
		const float AgeSec = (float)(Now - Entry.m_CreatedTime) / Freq;
		if(AgeSec >= MaxSec)
			continue;
		const float Remaining = MaxSec - AgeSec;
		const float Alpha = std::clamp(Remaining / 1.5f, 0.0f, 1.0f);
		vActive.push_back({&Entry, Alpha, std::max(1, (int)std::ceil(Remaining))});
		if(vActive.size() >= 4)
			break;
	}
	if(vActive.empty())
		return;

	// Ui()->Screen() is 600px tall in DDNet; chat sits on the bottom-left (~y=280..540) and weapon HUD is top-left (~y=0..125)
	const CUIRect *pScreen = Ui()->Screen();
	const float BoxW = std::min(360.0f, pScreen->w * 0.42f);
	const float RowH = 22.0f;
	const float Gap = 3.0f;
	const float X = 14.0f;
	float BottomY = pScreen->h * 0.46f;

	for(const auto &Item : vActive)
	{
		const SInboxEntry &E = *Item.m_pEntry;
		const float Alpha = Item.m_Alpha;

		CUIRect Outer = {X, BottomY - RowH, BoxW, RowH};
		BottomY -= (RowH + Gap);

		// DDNet default theme translucent dark pill with subtle 1px border & whisper/mention accent bar
		Outer.Draw(ColorRGBA(1.0f, 1.0f, 1.0f, 0.14f * Alpha), IGraphics::CORNER_ALL, 5.0f);
		CUIRect Row;
		Outer.Margin(1.0f, &Row);
		Row.Draw(ColorRGBA(0.0f, 0.0f, 0.0f, 0.66f * Alpha), IGraphics::CORNER_ALL, 4.0f);

		CUIRect Accent;
		Row.VSplitLeft(3.5f, &Accent, &Row);
		const ColorRGBA AccentCol = E.m_IsWhisper ? ColorRGBA(0.95f, 0.44f, 0.44f, 0.94f * Alpha) : ColorRGBA(0.98f, 0.80f, 0.34f, 0.94f * Alpha);
		Accent.Draw(AccentCol, IGraphics::CORNER_L, 4.0f);

		Row.VMargin(6.0f, &Row);
		CUIRect TextRect, TimeRect;
		Row.VSplitRight(28.0f, &TextRect, &TimeRect);
		TextRect.VSplitRight(4.0f, &TextRect, nullptr);

		char aLine[240];
		str_format(aLine, sizeof(aLine), "%s %s: %s", E.m_IsWhisper ? "[PM]" : "[@]", E.m_Author.c_str(), E.m_Message.c_str());

		SLabelProperties Props;
		Props.SetColor(ColorRGBA(1.0f, 1.0f, 1.0f, 0.96f * Alpha));
		Props.m_MaxWidth = TextRect.w;
		Props.m_EllipsisAtEnd = true;
		Ui()->DoLabel(&TextRect, aLine, 11.5f, TEXTALIGN_ML, Props);

		char aSec[16];
		str_format(aSec, sizeof(aSec), "%ds", Item.m_RemainingSec);
		SLabelProperties TimeProps;
		TimeProps.SetColor(ColorRGBA(0.75f, 0.78f, 0.82f, 0.88f * Alpha));
		Ui()->DoLabel(&TimeRect, aSec, 9.5f, TEXTALIGN_MR, TimeProps);
	}
}

