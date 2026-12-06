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

void CJustClient::ClearHeatmap()
{
	m_vHeatPoints.clear();
}


void CJustClient::RenderFreezeHeatmap()
{
	if(Client()->State() != IClient::STATE_ONLINE || m_vHeatPoints.empty())
		return;

	const int Mode = g_Config.m_JcFreezeHeatmap;
	if(Mode <= 0)
		return;
	if(Mode == 2 && !GameClient()->m_FastPractice.Active())
		return;

	const float AlphaScale = std::clamp(g_Config.m_JcFreezeHeatmapAlpha, 10, 100) / 100.0f;
	const CScreenRect WorldScreen = Graphics()->MapScreenToWorld(GameClient()->m_Camera.m_Center.x, GameClient()->m_Camera.m_Center.y, 100.0f, 100.0f, 100.0f, 0.0f, 0.0f, Graphics()->ScreenAspect(), GameClient()->m_Camera.m_Zoom);
	Graphics()->MapScreen(WorldScreen);

	Graphics()->TextureClear();
	Graphics()->BlendNormal();

	for(const auto &Pt : m_vHeatPoints)
	{
		const float Intensity = std::clamp(0.45f + Pt.m_Count * 0.18f, 0.45f, 1.0f);
		const float OuterR = 26.0f + std::min(Pt.m_Count, 6) * 4.0f;
		const float MidR = OuterR * 0.62f;
		const float CoreR = OuterR * 0.30f;

		// Draw layered soft glow circles
		Graphics()->QuadsBegin();
		Graphics()->SetColor(1.0f, 0.42f, 0.12f, 0.18f * Intensity * AlphaScale);
		Graphics()->DrawCircle(Pt.m_Pos.x, Pt.m_Pos.y, OuterR, 20);
		Graphics()->SetColor(1.0f, 0.22f, 0.14f, 0.32f * Intensity * AlphaScale);
		Graphics()->DrawCircle(Pt.m_Pos.x, Pt.m_Pos.y, MidR, 18);
		Graphics()->SetColor(1.0f, 0.82f, 0.30f, 0.48f * Intensity * AlphaScale);
		Graphics()->DrawCircle(Pt.m_Pos.x, Pt.m_Pos.y, CoreR, 14);
		Graphics()->QuadsEnd();
	}
}

