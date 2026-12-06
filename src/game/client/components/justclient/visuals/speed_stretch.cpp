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
// #11 Cinematic Speed-Pull Unified Tee Mesh Deformation
// =========================================================================
void CJustClient::BeginSpeedPullRender(int ClientId, vec2 Position, vec2 Vel, bool Local)
{
	m_ActiveSpeedPull.m_Active = false;
	if(m_InPipRender || !g_Config.m_JcSpeedPullFx || ClientId < 0 || ClientId >= MAX_CLIENTS)
		return;
	if(!Local && !g_Config.m_JcSpeedPullOthers)
		return;

	SSpeedPullState &Sp = m_aSpeedPull[ClientId];
	const int64_t Now = time_get();
	const float Dt = (Sp.m_LastTime > 0) ? std::clamp((float)(Now - Sp.m_LastTime) / (float)time_freq(), 0.0005f, 0.05f) : (1.0f / 60.0f);
	Sp.m_LastTime = Now;

	const float Strength = std::clamp(g_Config.m_JcSpeedPullStrength, 20, 150) / 100.0f;
	const float Speed = length(Vel);
	if(!Sp.m_Init || distance(Sp.m_LagPos, Position) > 150.0f)
	{
		Sp.m_Init = true;
		Sp.m_LagPos = Position;
		Sp.m_PrevVel = Vel;
		Sp.m_SmoothDir = Speed > 0.5f ? (Vel / Speed) : vec2(1.0f, 0.0f);
		Sp.m_PullIntensity = 0.0f;
		return;
	}

	const float Accel = length(Vel - Sp.m_PrevVel) / std::max(Dt, 0.01f);
	Sp.m_PrevVel = Vel;
	Sp.m_LagPos = mix(Sp.m_LagPos, Position, std::clamp(Dt * 18.0f, 0.0f, 1.0f));

	bool Reversing = false;
	if(Speed > 2.5f)
	{
		const vec2 VelDir = Vel / Speed;
		const float Alignment = dot(Sp.m_SmoothDir, VelDir);
		if(Alignment < 0.15f)
		{
			// Fade smoothly instead of snapping 180 degrees on wall bounces or quick reversals
			Reversing = true;
			if(Sp.m_PullIntensity < 0.08f)
				Sp.m_SmoothDir = VelDir;
		}
		else
		{
			vec2 Blended = mix(Sp.m_SmoothDir, VelDir, std::clamp(Dt * 18.0f, 0.0f, 1.0f));
			const float Len = length(Blended);
			Sp.m_SmoothDir = Len > 0.001f ? (Blended / Len) : VelDir;
		}
	}

	// Stay completely off during normal walking (Speed <= 11.5); bloom smoothly on fast air/hook/boost speeds
	const float RawSpeed = std::clamp((Speed - 11.5f) / 15.0f, 0.0f, 1.0f);
	const float SmoothSpeed = RawSpeed * RawSpeed * (3.0f - 2.0f * RawSpeed);
	const float RawAccel = (Speed > 8.5f) ? std::clamp((Accel - 140.0f) / 340.0f, 0.0f, 1.0f) : 0.0f;
	const float SmoothAccel = RawAccel * RawAccel * (3.0f - 2.0f * RawAccel);
	const float TargetIntensity = Reversing ? 0.0f : std::clamp(std::max(SmoothSpeed, SmoothAccel * 0.72f), 0.0f, 1.0f);

	const float Rate = (TargetIntensity > Sp.m_PullIntensity) ? 14.0f : (Reversing ? 24.0f : 11.0f);
	Sp.m_PullIntensity += (TargetIntensity - Sp.m_PullIntensity) * std::clamp(Dt * Rate, 0.0f, 1.0f);

	if(Sp.m_PullIntensity < 0.015f || Speed < 3.0f)
		return;

	m_ActiveSpeedPull.m_Active = true;
	m_ActiveSpeedPull.m_Forward = Sp.m_SmoothDir;
	m_ActiveSpeedPull.m_Intensity = Sp.m_PullIntensity;
	// Starts smoothly from 0 px (no sudden jump/pop) up to a clean graceful stretch
	m_ActiveSpeedPull.m_StretchPx = (40.0f * Sp.m_PullIntensity) * Strength;
}

