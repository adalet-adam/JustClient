#include "../justclient.h"

#include <base/color.h>
#include <base/math.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/friends.h>
#include <engine/graphics.h>
#include <engine/shared/config.h>
#include <engine/textrender.h>

#include <game/client/components/bestclient/hud_editor.h>
#include <game/client/components/camera.h>
#include <game/client/components/hud_layout.h>
#include <game/client/components/items.h>
#include <game/client/components/maplayers.h>
#include <game/client/components/menus.h>
#include <game/client/components/players.h>
#include <game/client/components/scoreboard.h>
#include <game/client/gameclient.h>
#include <game/client/ui.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
class CScopedRoundedPip
{
	IGraphics *m_pGraphics;
	bool m_Rounded = false;
	bool m_Viewport = false;

public:
	explicit CScopedRoundedPip(IGraphics *pGraphics) :
		m_pGraphics(pGraphics) {}

	~CScopedRoundedPip()
	{
		if(m_Viewport)
		{
			m_pGraphics->ClipDisable();
			m_pGraphics->PopPreviewViewport();
		}
		if(m_Rounded)
		{
			m_pGraphics->EndRoundedPip();
		}
	}

	void Begin(int X, int Y, int W, int H, float RadiusPx)
	{
		if(RadiusPx >= 1.0f)
		{
			m_pGraphics->BeginRoundedPip(X, Y, W, H, RadiusPx);
			m_Rounded = true;
		}
		m_pGraphics->PushPreviewViewport(X, Y, W, H);
		m_Viewport = true;
	}
};
}

void CJustClient::ResetPipState()
{
	m_PipTrackedClientId = -1;
	m_PipCamInit = false;
	m_PipFadeAlpha = 0.0f;
	m_PipFreezePulse = 0.0f;
	m_PipPrevTargetFrozen = false;
}

void CJustClient::TogglePipCam()
{
	g_Config.m_JcPipCam = g_Config.m_JcPipCam ? 0 : 1;
	ShowToast("PiP Camera", g_Config.m_JcPipCam ? "Picture-in-Picture enabled" : "Picture-in-Picture disabled", nullptr, false, 2.2f);
}

void CJustClient::CyclePipTarget()
{
	m_PipCycleOffset++;
	if(!g_Config.m_JcPipCam)
		g_Config.m_JcPipCam = 1;
	if(g_Config.m_JcPipMode == 1 || g_Config.m_JcPipMode == 3)
		g_Config.m_JcPipMode = 0;
	m_PipCamInit = false;
}

void CJustClient::SetPipTargetName(const char *pName)
{
	if(!pName || pName[0] == '\0')
	{
		g_Config.m_JcPipTarget[0] = '\0';
		g_Config.m_JcPipMode = 0;
		ShowToast("PiP Camera", "Switched to Auto target (Dummy / Team)", nullptr, false, 2.5f);
		return;
	}
	str_copy(g_Config.m_JcPipTarget, pName, sizeof(g_Config.m_JcPipTarget));
	g_Config.m_JcPipMode = 3;
	g_Config.m_JcPipCam = 1;
	m_PipCamInit = false;
	char aSub[96];
	str_format(aSub, sizeof(aSub), "Tracking player: %s", g_Config.m_JcPipTarget);
	ShowToast("PiP Camera", aSub, nullptr, false, 2.8f);
}

CUIRect CJustClient::GetPipHudEditorRect(HudLayout::EModule Module) const
{
	const float HudH = HudLayout::CANVAS_HEIGHT;
	const float HudW = HudH * Graphics()->ScreenAspect();
	const auto Layout = HudLayout::Get(Module, HudW, HudH);

	float BaseWidthPct = 24.0f;
	if(Module == HudLayout::MODULE_PIP_CAMERA)
		BaseWidthPct = (float)std::clamp(g_Config.m_JcPipSize, 15, 45);
	else if(Module == HudLayout::MODULE_TP_PEEK)
		BaseWidthPct = (float)std::clamp(g_Config.m_JcTpPeekSize, 14, 36);
	else if(Module == HudLayout::MODULE_FAIL_REPLAY)
		BaseWidthPct = (float)std::clamp(g_Config.m_JcFailReplaySize, 18, 42);

	const float Scale = std::clamp(Layout.m_Scale / 100.0f, 0.35f, 2.5f);
	const float Aspect = 16.0f / 10.0f;
	const float W = std::clamp(HudW * (BaseWidthPct / 100.0f) * Scale, 48.0f, HudW * 0.55f);
	const float H = std::clamp(W / Aspect, 30.0f, HudH * 0.55f);

	HudLayout::SModuleRect Clamped = HudLayout::ClampRectToScreen({Layout.m_X, Layout.m_Y, W, H, 7.0f}, HudW, HudH);
	return CUIRect{Clamped.m_X, Clamped.m_Y, Clamped.m_W, Clamped.m_H};
}

CUIRect CJustClient::GetPipUiRect(HudLayout::EModule Module) const
{
	const CUIRect HudRect = GetPipHudEditorRect(Module);
	const CUIRect *pUiScreen = Ui()->Screen();
	const float Scale = pUiScreen->h / HudLayout::CANVAS_HEIGHT;
	return CUIRect{HudRect.x * Scale, HudRect.y * Scale, HudRect.w * Scale, HudRect.h * Scale};
}

bool CJustClient::RenderMiniWorldViewport(const CUIRect &ViewRect, vec2 WorldCenter, float Zoom, bool RenderLiveEntities, float RoundingUi, const std::function<void(const CScreenRect &)> &WorldOverlayFn)
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return false;

	const CUIRect *pUiScreen = Ui()->Screen();
	if(!pUiScreen || pUiScreen->w <= 0.0f || pUiScreen->h <= 0.0f || Graphics()->ScreenWidth() <= 0 || Graphics()->ScreenHeight() <= 0)
		return false;

	const float XScale = Graphics()->ScreenWidth() / pUiScreen->w;
	const float YScale = Graphics()->ScreenHeight() / pUiScreen->h;
	const int X = (int)std::lround(ViewRect.x * XScale) + Graphics()->ViewportX();
	const int Y = (int)std::lround(ViewRect.y * YScale);
	const int W = (int)std::lround(ViewRect.w * XScale);
	const int H = (int)std::lround(ViewRect.h * YScale);
	if(W < 8 || H < 8)
		return false;

	const float RadiusPx = std::clamp(RoundingUi * std::min(XScale, YScale), 0.0f, std::min(W * 0.45f, H * 0.45f));

	const bool WasClipped = Ui()->IsClipped();
	CUIRect SavedClip;
	if(WasClipped)
	{
		SavedClip = *Ui()->ClipArea();
		Ui()->ClipDisable();
	}

	const CScreenRect SavedScreen = Graphics()->GetScreen();
	const float SavedCamZoom = GameClient()->m_Camera.m_Zoom;
	const bool PrevInPip = m_InPipRender;
	m_InPipRender = true;

	{
		CScopedRoundedPip ScopedPip(Graphics());
		ScopedPip.Begin(X, Y, W, H, RadiusPx);

		// Solid backdrop inside the mini-viewport so main gameplay does not bleed through
		Graphics()->MapScreenToSize((float)W, (float)H);
		Graphics()->TextureClear();
		Graphics()->BlendNormal();
		Graphics()->QuadsBegin();
		if(g_Config.m_ClOverlayEntities >= 100)
		{
			ColorRGBA BgCol = color_cast<ColorRGBA>(ColorHSLA(g_Config.m_ClBackgroundEntitiesColor));
			BgCol.a = 1.0f;
			Graphics()->SetColor(BgCol);
		}
		else
		{
			Graphics()->SetColor(0.07f, 0.09f, 0.12f, 1.0f);
		}
		IGraphics::CQuadItem BgQuad(0.0f, 0.0f, (float)W, (float)H);
		Graphics()->QuadsDrawTL(&BgQuad, 1);
		Graphics()->QuadsEnd();

		const int EntityVal = g_Config.m_ClOverlayEntities;
		const bool RenderText = g_Config.m_ClTextEntities != 0;

		if(EntityVal < 100)
		{
			GameClient()->m_MapLayersBackground.RenderAt(WorldCenter, Zoom, EntityVal, RenderText, false);
		}

		Graphics()->MapScreenToInterface(WorldCenter.x, WorldCenter.y, Zoom);
		const CScreenRect MiniWorldScreen = Graphics()->GetScreen();

		if(RenderLiveEntities)
		{
			GameClient()->m_Camera.m_Zoom = Zoom;
			GameClient()->m_Items.OnRender();
			GameClient()->m_Players.OnRender();
			GameClient()->m_Camera.m_Zoom = SavedCamZoom;
		}

		GameClient()->m_MapLayersForeground.RenderAt(WorldCenter, Zoom, EntityVal, RenderText, false);

		if(WorldOverlayFn)
		{
			Graphics()->MapScreen(MiniWorldScreen);
			WorldOverlayFn(MiniWorldScreen);
		}
	}

	m_InPipRender = PrevInPip;
	GameClient()->m_Camera.m_Zoom = SavedCamZoom;
	Graphics()->BlendNormal();
	Graphics()->WrapNormal();
	Graphics()->MapScreen(SavedScreen);
	Ui()->MapScreen();
	if(WasClipped)
		Ui()->ClipEnable(&SavedClip);
	return true;
}

void CJustClient::DrawPipSubjectLabel(const CUIRect &Outer, const char *pSubject, float Alpha, bool Alert)
{
	if(Alpha <= 0.01f || !pSubject || pSubject[0] == '\0')
		return;

	const float FontSize = 9.0f;
	const float MaxW = std::max(24.0f, Outer.w - 16.0f);
	const float TextW = std::min(MaxW - 10.0f, TextRender()->TextWidth(FontSize, pSubject, -1));
	const float PillW = std::min(MaxW, TextW + 10.0f);
	const float PillH = 14.0f;

	// Clean borderless translucent floating pill in the top-left corner of the rounded PiP
	CUIRect Pill = {Outer.x + 6.0f, Outer.y + 5.5f, PillW, PillH};
	ColorRGBA PillBg = Alert
		? ColorRGBA(0.45f, 0.10f, 0.14f, 0.62f * Alpha)
		: ColorRGBA(0.04f, 0.05f, 0.08f, 0.48f * Alpha);
	Pill.Draw(PillBg, IGraphics::CORNER_ALL, 5.0f);

	CUIRect LabelRect = Pill;
	LabelRect.x += 5.0f;
	LabelRect.w = std::max(8.0f, Pill.w - 10.0f);
	TextRender()->TextColor(Alert ? ColorRGBA(1.0f, 0.78f, 0.80f, 0.98f * Alpha) : ColorRGBA(0.96f, 0.98f, 1.0f, 0.96f * Alpha));
	TextRender()->TextOutlineColor(ColorRGBA(0.0f, 0.0f, 0.0f, 0.68f * Alpha));
	Ui()->DoLabel(&LabelRect, pSubject, FontSize, TEXTALIGN_ML);
	TextRender()->TextColor(TextRender()->DefaultTextColor());
	TextRender()->TextOutlineColor(TextRender()->DefaultTextOutlineColor());
}

void CJustClient::RenderPipHudEditorPreview(HudLayout::EModule Module, const char *pSubject)
{
	if(!HudLayout::IsEnabled(Module))
		return;
	const CUIRect Outer = GetPipUiRect(Module);
	const float Rounding = 10.0f;
	Outer.Draw(ColorRGBA(0.07f, 0.09f, 0.13f, 0.68f), IGraphics::CORNER_ALL, Rounding);
	DrawPipSubjectLabel(Outer, pSubject, 0.95f, false);
}

void CJustClient::RenderPipCamera()
{
	if(Client()->State() != IClient::STATE_ONLINE && Client()->State() != IClient::STATE_DEMOPLAYBACK)
		return;
	if(GameClient()->m_Menus.IsActive() || GameClient()->m_Scoreboard.IsActive())
		return;

	const bool InHudEditor = GameClient()->m_HudEditor.IsActive();
	if(!g_Config.m_JcPipCam || !HudLayout::IsEnabled(HudLayout::MODULE_PIP_CAMERA))
	{
		m_PipFadeAlpha = 0.0f;
		if(InHudEditor)
			RenderPipHudEditorPreview(HudLayout::MODULE_PIP_CAMERA, "PiP Camera");
		return;
	}

	const float Dt = std::clamp(Client()->RenderFrameTime(), 0.001f, 0.05f);
	const int LocalId = GameClient()->m_Snap.m_LocalClientId;
	const int DummySlot = !g_Config.m_ClDummy;
	const int DummyId = Client()->DummyConnected() ? GameClient()->m_aLocalIds[DummySlot] : -1;

	auto IsClientActiveChar = [&](int Id) -> bool {
		if(Id < 0 || Id >= MAX_CLIENTS)
			return false;
		if(GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(Id))
			return true;
		return GameClient()->m_Snap.m_aCharacters[Id].m_Active && GameClient()->m_aClients[Id].m_Active;
	};

	const vec2 LocalPos = (LocalId >= 0 && IsClientActiveChar(LocalId)) ? GameClient()->m_aClients[LocalId].m_RenderPos : GameClient()->m_Camera.m_Center;
	const int LocalTeam = (LocalId >= 0 && LocalId < MAX_CLIENTS) ? GameClient()->m_Teams.Team(LocalId) : 0;

	int TargetId = -1;
	bool TargetIsDummy = false;

	const int Mode = std::clamp(g_Config.m_JcPipMode, 0, 3);
	if(Mode == 1)
	{
		if(IsClientActiveChar(DummyId))
		{
			TargetId = DummyId;
			TargetIsDummy = true;
		}
	}
	else if(Mode == 3 && g_Config.m_JcPipTarget[0] != '\0')
	{
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(i == LocalId || !IsClientActiveChar(i))
				continue;
			if(str_utf8_find_nocase(GameClient()->m_aClients[i].m_aName, g_Config.m_JcPipTarget) != nullptr)
			{
				TargetId = i;
				TargetIsDummy = (i == DummyId);
				break;
			}
		}
	}
	else
	{
		std::vector<int> vCandidates;
		if(Mode == 0 && IsClientActiveChar(DummyId) && DummyId != LocalId)
			vCandidates.push_back(DummyId);

		std::vector<std::pair<float, int>> vTeam;
		std::vector<std::pair<float, int>> vFriends;
		std::vector<std::pair<float, int>> vOthers;

		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(i == LocalId || i == DummyId || !IsClientActiveChar(i))
				continue;
			const float Dist = distance(LocalPos, GameClient()->m_aClients[i].m_RenderPos);
			const bool SameTeam = (LocalTeam > 0 && GameClient()->m_Teams.Team(i) == LocalTeam);
			const bool IsFriend = GameClient()->Friends()->IsFriend(GameClient()->m_aClients[i].m_aName, GameClient()->m_aClients[i].m_aClan, true);
			if(SameTeam)
				vTeam.emplace_back(Dist, i);
			else if(IsFriend)
				vFriends.emplace_back(Dist, i);
			else if(Mode == 0 && m_PipCycleOffset > 0)
				vOthers.emplace_back(Dist, i);
		}
		std::sort(vTeam.begin(), vTeam.end());
		std::sort(vFriends.begin(), vFriends.end());
		std::sort(vOthers.begin(), vOthers.end());

		for(const auto &E : vTeam)
			vCandidates.push_back(E.second);
		for(const auto &E : vFriends)
			vCandidates.push_back(E.second);
		for(const auto &E : vOthers)
			vCandidates.push_back(E.second);

		if(!vCandidates.empty())
		{
			const int PickIdx = m_PipCycleOffset % (int)vCandidates.size();
			TargetId = vCandidates[PickIdx];
			TargetIsDummy = (TargetId == DummyId);
		}
	}

	if(TargetId < 0)
	{
		m_PipFadeAlpha = std::max(0.0f, m_PipFadeAlpha - Dt * 6.0f);
		m_PipTrackedClientId = -1;
		if(InHudEditor)
			RenderPipHudEditorPreview(HudLayout::MODULE_PIP_CAMERA, "PiP Camera");
		return;
	}

	const vec2 TargetPos = GameClient()->m_aClients[TargetId].m_RenderPos;
	if(!m_PipCamInit || m_PipTrackedClientId != TargetId || distance(m_PipSmoothPos, TargetPos) > 520.0f)
	{
		m_PipSmoothPos = TargetPos;
		m_PipCamInit = true;
		m_PipTrackedClientId = TargetId;
	}
	else
	{
		m_PipSmoothPos = mix(m_PipSmoothPos, TargetPos, std::clamp(Dt * 14.0f, 0.0f, 1.0f));
	}

	m_PipFadeAlpha = std::min(1.0f, m_PipFadeAlpha + Dt * 7.5f);

	bool TargetFrozen = false;
	const auto &TC = GameClient()->m_aClients[TargetId];
	if(GameClient()->m_FastPractice.Active() && GameClient()->m_FastPractice.IsPracticeParticipant(TargetId))
		TargetFrozen = GameClient()->m_FastPractice.ShouldShowPracticeFrozenSkin(TargetId);
	else if(TargetId == GameClient()->m_aLocalIds[0] || TargetId == GameClient()->m_aLocalIds[1])
		TargetFrozen = (TC.m_Predicted.m_FreezeEnd != 0 || TC.m_Predicted.m_LiveFrozen);
	else
		TargetFrozen = (TC.m_FreezeEnd != 0 || TC.m_LiveFrozen || (GameClient()->m_Snap.m_aCharacters[TargetId].m_HasExtendedData && GameClient()->m_Snap.m_aCharacters[TargetId].m_ExtendedData.m_FreezeEnd != 0));

	if(TargetFrozen && !m_PipPrevTargetFrozen)
		m_PipFreezePulse = 1.0f;
	m_PipPrevTargetFrozen = TargetFrozen;
	if(!TargetFrozen)
		m_PipFreezePulse = std::max(0.0f, m_PipFreezePulse - Dt * 2.0f);

	const CUIRect Outer = GetPipUiRect(HudLayout::MODULE_PIP_CAMERA);
	const float PipZoom = std::clamp(g_Config.m_JcPipZoom, 50, 250) / 100.0f;
	const bool AlertActive = g_Config.m_JcPipFreezeAlert && TargetFrozen;
	const float Rounding = 10.0f;

	RenderMiniWorldViewport(Outer, m_PipSmoothPos, PipZoom, true, Rounding, [&](const CScreenRect &) {
		if(!m_RingTex.IsValid())
			InitFxTextures();
		if(m_RingTex.IsValid())
		{
			const float Pulse = 0.5f + 0.5f * std::sin((float)(time_get() / (double)time_freq()) * 5.0f);
			const float R = AlertActive ? (36.0f + Pulse * 8.0f) : (32.0f + Pulse * 3.0f);
			const ColorRGBA RingCol = AlertActive ? ColorRGBA(1.0f, 0.34f, 0.38f, 0.80f) : ColorRGBA(0.35f, 0.85f, 1.0f, 0.42f);
			Graphics()->TextureSet(m_RingTex);
			Graphics()->BlendAdditive();
			Graphics()->QuadsBegin();
			Graphics()->SetColor(RingCol);
			IGraphics::CQuadItem Q(TargetPos.x - R, TargetPos.y - R, R * 2.0f, R * 2.0f);
			Graphics()->QuadsDrawTL(&Q, 1);
			Graphics()->QuadsEnd();
			Graphics()->BlendNormal();
		}
	});

	const char *pSubject = (TC.m_aName[0] != '\0') ? TC.m_aName : (TargetIsDummy ? "Dummy" : "Player");
	DrawPipSubjectLabel(Outer, pSubject, m_PipFadeAlpha * HudLayout::AlphaFactor(HudLayout::MODULE_PIP_CAMERA), AlertActive);
}
