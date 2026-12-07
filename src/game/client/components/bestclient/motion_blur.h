/* Copyright © 2026 BestProject Team */
#ifndef GAME_CLIENT_COMPONENTS_BESTCLIENT_MOTION_BLUR_H
#define GAME_CLIENT_COMPONENTS_BESTCLIENT_MOTION_BLUR_H

#include <base/time.h>

#include <engine/shared/config.h>

#include <algorithm>
#include <cmath>

inline bool BcMotionBlurEnabled()
{
	return g_Config.m_BcMotionBlur != 0 && g_Config.m_BcMotionBlurStrength > 0;
}

inline float BcMotionBlurAdvanceFrameTime(int64_t &LastTime)
{
	const int64_t Now = time_get();
	float FrameTime = 1.0f / 60.0f;
	if(LastTime != 0)
		FrameTime = (Now - LastTime) / (float)time_freq();
	LastTime = Now;
	return std::clamp(FrameTime, 0.001f, 0.1f);
}

inline float BcMotionBlurPersistence(float RefAlpha60, float FrameTime)
{
	RefAlpha60 = std::clamp(RefAlpha60, 0.0f, 0.49f);
	if(RefAlpha60 <= 0.0f)
		return 0.0f;
	// Strictly <= 0.49 guarantees (1 - alpha) > 0.50 so every 8-bit UNORM pixel converges
	// to the exact new frame with ZERO permanent burn-in / ghost trails!
	return std::min(std::pow(RefAlpha60, FrameTime * 60.0f), 0.49f);
}

inline float BcMotionBlurBlendAlpha()
{
	const float StrengthT = std::clamp(g_Config.m_BcMotionBlurStrength / 95.0f, 0.0f, 1.0f);
	// Linear 0..0.49 (0..125/255): smooth responsive slider at any FPS with zero 8-bit burn-in
	return StrengthT * 0.49f;
}

#endif
