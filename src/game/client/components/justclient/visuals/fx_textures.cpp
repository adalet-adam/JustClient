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
// Procedural Soft Glow & Optical Shockwave Ring Textures
// =========================================================================
void CJustClient::InitFxTextures()
{
	constexpr int SIZE = 64;
	std::vector<uint8_t> vGlow(SIZE * SIZE * 4, 0);
	std::vector<uint8_t> vRing(SIZE * SIZE * 4, 0);

	for(int y = 0; y < SIZE; ++y)
	{
		for(int x = 0; x < SIZE; ++x)
		{
			const float nx = ((x + 0.5f) / (float)SIZE) * 2.0f - 1.0f;
			const float ny = ((y + 0.5f) / (float)SIZE) * 2.0f - 1.0f;
			const float r = std::sqrt(nx * nx + ny * ny);
			const size_t Idx = ((size_t)y * SIZE + x) * 4;

			// Soft radial Gaussian bloom with crisp inner core
			float GlowA = 0.0f;
			if(r < 1.0f)
			{
				const float EdgeFade = 1.0f - r * r;
				GlowA = std::exp(-r * r * 3.8f) * EdgeFade;
				GlowA = std::clamp(GlowA, 0.0f, 1.0f);
			}
			vGlow[Idx + 0] = 255;
			vGlow[Idx + 1] = 255;
			vGlow[Idx + 2] = 255;
			vGlow[Idx + 3] = (uint8_t)std::round(GlowA * 255.0f);

			// Smooth feathered optical shockwave ring peaking around r = 0.78
			float RingA = 0.0f;
			if(r < 1.0f)
			{
				const float d = (r - 0.78f) / 0.14f;
				const float Band = std::exp(-d * d);
				const float InnerTail = (r < 0.78f) ? (0.14f * std::pow(r / 0.78f, 3.0f)) : 0.0f;
				const float OuterCut = std::clamp((1.0f - r) / 0.08f, 0.0f, 1.0f);
				RingA = std::clamp((Band + InnerTail) * OuterCut, 0.0f, 1.0f);
			}
			vRing[Idx + 0] = 255;
			vRing[Idx + 1] = 255;
			vRing[Idx + 2] = 255;
			vRing[Idx + 3] = (uint8_t)std::round(RingA * 255.0f);
		}
	}

	CImageInfo GlowImg;
	GlowImg.m_Width = SIZE;
	GlowImg.m_Height = SIZE;
	GlowImg.m_Format = CImageInfo::FORMAT_RGBA;
	GlowImg.m_pData = vGlow.data();
	m_GlowTex = Graphics()->LoadTextureRaw(GlowImg, 0, "justclient_glow");

	CImageInfo RingImg;
	RingImg.m_Width = SIZE;
	RingImg.m_Height = SIZE;
	RingImg.m_Format = CImageInfo::FORMAT_RGBA;
	RingImg.m_pData = vRing.data();
	m_RingTex = Graphics()->LoadTextureRaw(RingImg, 0, "justclient_ring");

	// Crisp anti-aliased status dot texture (64x64 analytical SDF circle)
	std::vector<uint8_t> vDot(SIZE * SIZE * 4, 0);
	for(int y = 0; y < SIZE; ++y)
	{
		for(int x = 0; x < SIZE; ++x)
		{
			const float nx = ((x + 0.5f) / (float)SIZE) * 2.0f - 1.0f;
			const float ny = ((y + 0.5f) / (float)SIZE) * 2.0f - 1.0f;
			const float r = std::sqrt(nx * nx + ny * ny);
			float A = std::clamp((0.82f - r) / 0.10f, 0.0f, 1.0f);
			A = A * A * (3.0f - 2.0f * A);
			const size_t Idx = ((size_t)y * SIZE + x) * 4;
			vDot[Idx + 0] = 255;
			vDot[Idx + 1] = 255;
			vDot[Idx + 2] = 255;
			vDot[Idx + 3] = (uint8_t)std::round(A * 255.0f);
		}
	}
	CImageInfo DotImg;
	DotImg.m_Width = SIZE;
	DotImg.m_Height = SIZE;
	DotImg.m_Format = CImageInfo::FORMAT_RGBA;
	DotImg.m_pData = vDot.data();
	m_MenuDotTex = Graphics()->LoadTextureRaw(DotImg, 0, "justclient_dot");

	// Crisp 4x4 supersampled anti-aliased circular refresh arrow texture (128x128)
	constexpr int ICON_SIZE = 128;
	std::vector<uint8_t> vRefresh(ICON_SIZE * ICON_SIZE * 4, 0);
	const float ArcR = 0.53f;
	const float HalfStroke = 0.092f;
	const float StartA = 0.72f;
	const float SweepA = 4.62f;
	const float EndA = StartA + SweepA;
	const vec2 StartCap(std::cos(StartA) * ArcR, std::sin(StartA) * ArcR);
	const vec2 EndRad(std::cos(EndA), std::sin(EndA));
	const vec2 EndTan(-std::sin(EndA), std::cos(EndA));
	const vec2 ArrowBase = EndRad * ArcR;
	const vec2 ArrowTip = ArrowBase + EndTan * 0.35f;
	const vec2 ArrowOut = ArrowBase - EndTan * 0.14f + EndRad * 0.31f;
	const vec2 ArrowIn = ArrowBase - EndTan * 0.14f - EndRad * 0.28f;

	auto PointInTri = [](vec2 P, vec2 A, vec2 B, vec2 C) -> bool {
		auto Cross2 = [](vec2 U, vec2 V) -> float { return U.x * V.y - U.y * V.x; };
		const float D1 = Cross2(B - A, P - A);
		const float D2 = Cross2(C - B, P - B);
		const float D3 = Cross2(A - C, P - C);
		const bool HasNeg = (D1 < 0.0f) || (D2 < 0.0f) || (D3 < 0.0f);
		const bool HasPos = (D1 > 0.0f) || (D2 > 0.0f) || (D3 > 0.0f);
		return !(HasNeg && HasPos);
	};

	for(int y = 0; y < ICON_SIZE; ++y)
	{
		for(int x = 0; x < ICON_SIZE; ++x)
		{
			int Hits = 0;
			for(int sy = 0; sy < 4; ++sy)
			{
				for(int sx = 0; sx < 4; ++sx)
				{
					const float nx = (((float)x + ((float)sx + 0.5f) * 0.25f) / (float)ICON_SIZE) * 2.0f - 1.0f;
					const float ny = (((float)y + ((float)sy + 0.5f) * 0.25f) / (float)ICON_SIZE) * 2.0f - 1.0f;
					const vec2 P(nx, ny);
					const float R = length(P);
					float A = std::atan2(ny, nx);
					while(A < StartA)
						A += 2.0f * pi;
					bool Inside = false;
					if(A <= EndA && std::abs(R - ArcR) <= HalfStroke)
						Inside = true;
					else if(length(P - StartCap) <= HalfStroke)
						Inside = true;
					else if(PointInTri(P, ArrowTip, ArrowOut, ArrowIn))
						Inside = true;
					if(Inside)
						++Hits;
				}
			}
			const size_t Idx = ((size_t)y * ICON_SIZE + x) * 4;
			vRefresh[Idx + 0] = 255;
			vRefresh[Idx + 1] = 255;
			vRefresh[Idx + 2] = 255;
			vRefresh[Idx + 3] = (uint8_t)std::round(((float)Hits / 16.0f) * 255.0f);
		}
	}
	CImageInfo RefreshImg;
	RefreshImg.m_Width = ICON_SIZE;
	RefreshImg.m_Height = ICON_SIZE;
	RefreshImg.m_Format = CImageInfo::FORMAT_RGBA;
	RefreshImg.m_pData = vRefresh.data();
	m_MenuRefreshTex = Graphics()->LoadTextureRaw(RefreshImg, 0, "justclient_refresh_icon");
}

