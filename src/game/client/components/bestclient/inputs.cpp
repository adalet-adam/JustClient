/* Copyright © 2026 BestProject Team */
#include "inputs.h"

#include <base/math.h>
#include <engine/shared/config.h>

#include <algorithm>
#include <cmath>

namespace
{
	float FastModeOffsetTicks()
	{
		if(g_Config.m_BcInputs != BC_INPUTS_FAST || g_Config.m_TcFastInputAmount <= 0)
			return 0.0f;
		return g_Config.m_TcFastInputAmount / 20.0f;
	}

	float BestModeOffsetTicks()
	{
		if(g_Config.m_BcInputs != BC_INPUTS_BEST || g_Config.m_BcBestInputAmount <= 0)
			return 0.0f;

		float Offset = g_Config.m_BcBestInputAmount / 100.0f;

		if(g_Config.m_BcBestInputSmoothing > 0)
			Offset *= 1.0f - (g_Config.m_BcBestInputSmoothing / 200.0f);

		if(g_Config.m_BcBestInputLatencyComp > 0)
			Offset *= 1.0f + (g_Config.m_BcBestInputLatencyComp / 100.0f);

		return Offset;
	}

	float SaikoModeOffsetTicks()
	{
		if(g_Config.m_BcInputs != BC_INPUTS_SAIKO || g_Config.m_BcSaikoInputAmount <= 0)
			return 0.0f;
		return g_Config.m_BcSaikoInputAmount / 100.0f;
	}

	float DeltaModeOffsetTicks()
	{
		if(g_Config.m_BcInputs != BC_INPUTS_DELTA || g_Config.m_BcDeltaInputAmount <= 0)
			return 0.0f;
		return g_Config.m_BcDeltaInputAmount / 100.0f;
	}

	float FModeOffsetTicks()
	{
		if(g_Config.m_BcInputs != BC_INPUTS_F || g_Config.m_BcFInputAmount <= 0)
			return 0.0f;
		return g_Config.m_BcFInputAmount / 1000.0f;
	}

	float s_JustAutoOffsetTicks = 1.0f;
	float s_JustAutoDecayMs = 45.0f;
	float s_JustLivePingMs = 0.0f;
	float s_JustLiveJitterMs = 0.0f;
	bool s_JustAdaptiveInit = false;

	float JustModeOffsetTicks()
	{
		if(g_Config.m_BcInputs != BC_INPUTS_JUST)
			return 0.0f;
		if(g_Config.m_JcJustInputAuto != 0)
			return s_JustAutoOffsetTicks;
		if(g_Config.m_JcJustInputAmount <= 0)
			return 0.0f;
		return std::clamp(g_Config.m_JcJustInputAmount, 0, 150) / 100.0f;
	}
} // namespace

void BcInputs::ResetJustAdaptive()
{
	s_JustAutoOffsetTicks = 1.0f;
	s_JustAutoDecayMs = 45.0f;
	s_JustLivePingMs = 0.0f;
	s_JustLiveJitterMs = 0.0f;
	s_JustAdaptiveInit = false;
}

void BcInputs::UpdateJustAdaptive(float PingMs, float JitterMs, float DtSec)
{
	const float ClampedPing = std::clamp(PingMs, 0.0f, 350.0f);
	const float ClampedJitter = std::clamp(JitterMs, 0.0f, 100.0f);
	s_JustLivePingMs = ClampedPing;
	s_JustLiveJitterMs = ClampedJitter;

	// If ping hasn't been sampled yet (first few frames after joining), keep default calibrated targets.
	const float EffPing = (ClampedPing > 0.5f) ? ClampedPing : 40.0f;
	const float EffJitter = (ClampedPing > 0.5f) ? ClampedJitter : 0.0f;

	// Prediction offset:
	// - Clean low/mid ping (<= 60ms): rock-solid 1.00 tick
	// - Clean higher ping (60..140ms): gentle lead up to 1.08 ticks, easing back above 140ms
	// - Jitter pulls offset down smoothly (toward 0.70 ticks) to avoid rollback snaps
	float BaseOffset = 1.0f;
	if(EffPing > 60.0f && EffPing <= 140.0f)
		BaseOffset = 1.0f + ((EffPing - 60.0f) / 80.0f) * 0.08f;
	else if(EffPing > 140.0f)
		BaseOffset = 1.08f - std::clamp((EffPing - 140.0f) / 120.0f, 0.0f, 1.0f) * 0.13f;

	const float JitterPenalty = std::clamp((EffJitter - 3.0f) / 25.0f, 0.0f, 1.0f) * 0.30f;
	const float TargetOffset = std::clamp(BaseOffset - JitterPenalty, 0.70f, 1.12f);

	// Anti-teleport settling time (ms): snappy on LAN/low ping, smoother on high ping or jitter
	const float TargetDecayMs = std::clamp(24.0f + EffPing * 0.35f + EffJitter * 2.2f, 25.0f, 105.0f);

	if(!s_JustAdaptiveInit)
	{
		s_JustAutoOffsetTicks = TargetOffset;
		s_JustAutoDecayMs = TargetDecayMs;
		s_JustAdaptiveInit = true;
		return;
	}

	const float SafeDt = std::clamp(DtSec, 0.001f, 0.25f);
	const float Alpha = 1.0f - std::exp(-SafeDt / 1.2f);
	s_JustAutoOffsetTicks = mix(s_JustAutoOffsetTicks, TargetOffset, Alpha);
	s_JustAutoDecayMs = mix(s_JustAutoDecayMs, TargetDecayMs, Alpha);
}

float BcInputs::JustEffectiveErrorDecayMs()
{
	if(g_Config.m_BcInputs != BC_INPUTS_JUST)
		return 0.0f;
	if(g_Config.m_JcJustInputAuto != 0)
		return s_JustAutoDecayMs;
	return (float)std::clamp(g_Config.m_JcJustInputErrorDecay, 0, 150);
}

float BcInputs::JustLivePingMs()
{
	return s_JustLivePingMs;
}

float BcInputs::JustLiveJitterMs()
{
	return s_JustLiveJitterMs;
}

float BcInputs::EffectiveOffsetTicks()
{
	switch(g_Config.m_BcInputs)
	{
	case BC_INPUTS_FAST: return FastModeOffsetTicks();
	case BC_INPUTS_BEST: return BestModeOffsetTicks();
	case BC_INPUTS_SAIKO: return SaikoModeOffsetTicks();
	case BC_INPUTS_DELTA: return DeltaModeOffsetTicks();
	case BC_INPUTS_F: return FModeOffsetTicks();
	case BC_INPUTS_JUST: return JustModeOffsetTicks();
	default: return 0.0f;
	}
}

int BcInputs::PredictionTicks(float OffsetTicks)
{
	if(OffsetTicks <= 0.0f)
		return 0;
	if(g_Config.m_BcInputs == BC_INPUTS_JUST)
		return 1;
	return (int)std::ceil(OffsetTicks);
}

int BcInputs::PredictionTicksOthers(float OffsetTicks)
{
	return PredictionTicks(OffsetTicks);
}

void BcInputs::ApplyOffset(float OffsetTicks, int &Tick, float &Intra)
{
	if(OffsetTicks <= 0.0f)
		return;

	const int WholeTicks = (int)OffsetTicks;
	const float OffsetIntra = OffsetTicks - WholeTicks;

	const float CombinedIntra = Intra + OffsetIntra;
	const int CarryOverTicks = (int)CombinedIntra;

	Tick += WholeTicks + CarryOverTicks;
	Intra = CombinedIntra - CarryOverTicks;
}

float BcInputs::BestInterpolationAmount(float Fraction, float DeltaLength, bool Enable)
{
	if(!Enable)
		return Fraction;

	const float T = std::clamp(Fraction, 0.0f, 1.0f);
	const float T2 = T * T;
	const float CubicT = 3.0f * T2 - 2.0f * T2 * T;
	switch(std::clamp(g_Config.m_BcBestInputInterpolation, 1, 3))
	{
	case 2:
		return CubicT;
	case 3:
		return mix(T, CubicT, std::clamp(DeltaLength / 1000.0f, 0.0f, 1.0f));
	default:
		return T;
	}
}

vec2 BcInputs::BestInterpolate(vec2 PrevPos, vec2 CurPos, float Fraction, bool Enable)
{
	return mix(PrevPos, CurPos, BestInterpolationAmount(Fraction, length(CurPos - PrevPos), Enable));
}

float BcInputs::BestInterpolate(float PrevPos, float CurPos, float Fraction, bool Enable)
{
	return mix(PrevPos, CurPos, BestInterpolationAmount(Fraction, absolute(CurPos - PrevPos), Enable));
}

bool BcInputs::FastOthers()
{
	return g_Config.m_BcInputs == BC_INPUTS_FAST && g_Config.m_TcFastInputOthers != 0;
}

bool BcInputs::BestOthers()
{
	return g_Config.m_BcInputs == BC_INPUTS_BEST && g_Config.m_BcBestInputOthers != 0;
}

bool BcInputs::SaikoOthers()
{
	return g_Config.m_BcInputs == BC_INPUTS_SAIKO && g_Config.m_BcSaikoInputOthers != 0;
}

bool BcInputs::DeltaOthers()
{
	return g_Config.m_BcInputs == BC_INPUTS_DELTA && g_Config.m_BcDeltaInputOthers != 0;
}

bool BcInputs::FOthers()
{
	return g_Config.m_BcInputs == BC_INPUTS_F && g_Config.m_BcFInputOthers != 0;
}

bool BcInputs::CloudOthers()
{
	return g_Config.m_BcInputs == BC_INPUTS_CLOUD && g_Config.m_BcCloudInputOthers != 0;
}

bool BcInputs::JustOthers()
{
	return g_Config.m_BcInputs == BC_INPUTS_JUST && g_Config.m_JcJustInputOthers != 0;
}

bool BcInputs::AnyOthers()
{
	return FastOthers() || BestOthers() || SaikoOthers() || DeltaOthers() || FOthers() || CloudOthers() || JustOthers();
}

bool BcInputs::ImmediateOthers()
{
	return BestOthers() || SaikoOthers() || DeltaOthers() || JustOthers();
}
