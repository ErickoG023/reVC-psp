#include "common.h"

#include "Draw.h"
#include "Frontend.h"
#include "Camera.h"
#include "CutsceneMgr.h"
#include "Timer.h"

float CDraw::ms_fAspectRatio = DEFAULT_ASPECT_RATIO;
#ifdef ASPECT_RATIO_SCALE
float CDraw::ms_fScaledFOV = 45.0f;
#endif

float CDraw::ms_fNearClipZ;
float CDraw::ms_fFarClipZ;
float CDraw::ms_fFOV = 45.0f;
float CDraw::ms_fLODDistance;

uint8 CDraw::FadeValue;
uint8 CDraw::FadeRed;
uint8 CDraw::FadeGreen;
uint8 CDraw::FadeBlue;

#ifdef PROPER_SCALING	
bool CDraw::ms_bProperScaling = true;
#endif
#ifdef  FIX_RADAR
bool CDraw::ms_bFixRadar = true;	
#endif
#ifdef FIX_SPRITES
bool CDraw::ms_bFixSprites = true;	
#endif

#ifdef ASPECT_RATIO_SCALE
float
FindAspectRatio(void)
{
	switch (FrontEndMenuManager.m_PrefsUseWideScreen) {
	case AR_AUTO:
		return SCREEN_WIDTH / SCREEN_HEIGHT;
	default:
	case AR_4_3:
		return 4.0f / 3.0f;
	case AR_5_4:
		return 5.0f / 4.0f;
	case AR_16_10:
		return 16.0f / 10.0f;
	case AR_16_9:
		return 16.0f / 9.0f;
	case AR_21_9:
		return 21.0f / 9.0f;
	};
}
#endif

float
CDraw::CalculateAspectRatio(void)
{
#ifdef ASPECT_RATIO_SCALE
#ifdef PSP
	// Native 16:9 PSP display: preserve exact screen aspect ratio during cutscenes too.
	CDraw::ms_fAspectRatio = FindAspectRatio();
#else
	if (TheCamera.m_WideScreenOn)
		CDraw::ms_fAspectRatio = (5.f / 3.f) * FindAspectRatio() / (16.f / 9.f); // It's used on theatrical showings according to Wiki
	else
		CDraw::ms_fAspectRatio = FindAspectRatio();
#endif
#else
	if(FrontEndMenuManager.m_PrefsUseWideScreen) {
		if (TheCamera.m_WideScreenOn)
			CDraw::ms_fAspectRatio = 5.f / 3.f; // It's used on theatrical showings according to Wiki
		else
			CDraw::ms_fAspectRatio = 16.f / 9.f;
	} else if (TheCamera.m_WideScreenOn) {
		CDraw::ms_fAspectRatio = 5.f/4.f;
	} else {
		CDraw::ms_fAspectRatio = 4.f/3.f;
	}
#endif
	return CDraw::ms_fAspectRatio;
}

#ifdef ASPECT_RATIO_SCALE
// convert a 4:3 hFOV to vFOV,
// then convert that vFOV to hFOV for our aspect ratio,
// i.e. HOR+
float
CDraw::ConvertFOV(float hfov)
{
	// => tan(hFOV/2) = tan(vFOV/2)*aspectRatio
	// => tan(vFOV/2) = tan(hFOV/2)/aspectRatio
	float ar1 = DEFAULT_ASPECT_RATIO;
	float ar2 = GetAspectRatio();
	hfov = DEGTORAD(hfov);
	float vfov = Atan(Tan(hfov * 0.5f) / ar1) * 2.0f;
	hfov = Atan(Tan(vfov * 0.5f) * ar2) * 2.0f;
	return RADTODEG(hfov);
}
#endif

void
CDraw::SetFOV(float fov)
{
#ifdef ASPECT_RATIO_SCALE
#ifdef PSP
	// Keep authored horizontal FOV in cutscenes & widescreen shots (avoiding
	// HOR+ 85.65° x 55.41° over-widening that exposes off-stage actors & edges),
	// matching original reVC and FusionFix logic while preserving full HOR+ gameplay.
	// Smoothly blend FOV transitions on non-cutscene widescreen toggles (payphones,
	// scripted camera shots) so the view doesn't snap ~15.65° in a single frame.
	static float s_wideBlend = 0.0f;
	static uint32 s_lastFovFrame = 0xFFFFFFFFu;
	if (CCutsceneMgr::IsRunning()) {
		s_wideBlend = 1.0f;
		s_lastFovFrame = CTimer::GetFrameCounter();
		ms_fScaledFOV = fov;
	} else {
		float target = TheCamera.m_WideScreenOn ? 1.0f : 0.0f;
		uint32 curFrame = CTimer::GetFrameCounter();
		if (TheCamera.m_bJust_Switched) {
			s_wideBlend = target;
			s_lastFovFrame = curFrame;
		} else if (curFrame != s_lastFovFrame) {
			s_lastFovFrame = curFrame;
			if (s_wideBlend != target) {
				float step = CTimer::GetTimeStepInSeconds() * 3.5f;
				if (step < 0.0f) step = 0.0f;
				else if (step > 0.35f) step = 0.35f;
				if (s_wideBlend < target) {
					s_wideBlend += step;
					if (s_wideBlend > target) s_wideBlend = target;
				} else {
					s_wideBlend -= step;
					if (s_wideBlend < target) s_wideBlend = target;
				}
			}
		}
		if (s_wideBlend <= 0.0f)
			ms_fScaledFOV = ConvertFOV(fov);
		else if (s_wideBlend >= 1.0f)
			ms_fScaledFOV = fov;
		else {
			float horPlus = ConvertFOV(fov);
			ms_fScaledFOV = horPlus + (fov - horPlus) * s_wideBlend;
		}
	}
#else
	if (!CCutsceneMgr::IsRunning())
		ms_fScaledFOV = ConvertFOV(fov);
	else
		ms_fScaledFOV = fov;
#endif
#endif
	ms_fFOV = fov;
}

#ifdef PROPER_SCALING	
float CDraw::ScaleY(float y)
{
	return ms_bProperScaling ? y : y * ((float)DEFAULT_SCREEN_HEIGHT/SCREEN_HEIGHT_NTSC);
}
#endif 
