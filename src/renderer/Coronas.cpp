#include "common.h"

#include "main.h"
#include "General.h"
#include "Entity.h"
#include "RenderBuffer.h"
#include "TxdStore.h"
#include "Camera.h"
#include "Sprite.h"
#include "Timer.h"
#include "World.h"
#include "Weather.h"
#include "Collision.h"
#include "Timecycle.h"
#include "Coronas.h"
#include "PointLights.h"
#include "Shadows.h"
#include "Clock.h"
#include "Bridge.h"
#ifdef PSP
#include "../skel/psp/psptune.h"
#include "Game.h"
#include "CutsceneMgr.h"
#include "Pools.h"
#include "Building.h"
#include "Dummy.h"
#include "ModelInfo.h"
#include "2dEffect.h"
#include "Draw.h"
#endif

struct FlareDef
{
	float position;
	float size;
	int16 red;
	int16 green;
	int16 blue;
	int16 alpha;
	int16 texture;
};

FlareDef SunFlareDef[] = {
	{ -0.5f, 15.0f, 50, 50, 0, 200, 1 },
	{ -1.0f, 10.0f, 50, 20, 0, 200, 2 },
	{ -1.5f, 15.0f, 50, 0, 0, 200, 3 },
	{ -2.5f, 25.0f, 50, 0, 0, 200, 1 },
	{ 0.5f, 12.5f, 40, 40, 25, 200, 1 },
	{ 0.05f, 20.0f, 30, 22, 9, 200, 2 },
	{ 1.3f, 7.5f, 50, 30, 9, 200, 3 },
	{ 0.0f, 0.0f, 255, 255, 255, 255, 0 }
};

FlareDef HeadLightsFlareDef[] = {
	{ -0.5f, 15.5, 70, 70, 70, 200, 1 },
	{ -1.0f, 10.0, 70, 70, 70, 200, 2 },
	{ -1.5f, 5.5f, 50, 50, 50, 200, 3 },
	{ 0.5f, 12.0f, 50, 50, 50, 200, 1 },
	{ 0.05f, 20.0f, 40, 40, 40, 200, 2 },
	{ 1.3f, 8.0f, 60, 60, 60, 200, 3 },
	{ -2.0f, 12.0f, 50, 50, 50, 200, 1 },
	{ -2.3f, 15.0f, 40, 40, 40, 200, 2 },
	{ -3.0f, 16.0f, 40, 40, 40, 200, 3 },
	{ 0.0f, 0.0f, 255, 255, 255, 255, 0 }
};


RwTexture *gpCoronaTexture[9] = { nil, nil, nil, nil, nil, nil, nil, nil, nil };

float CCoronas::LightsMult = 1.0f;
float CCoronas::SunScreenX;
float CCoronas::SunScreenY;
int CCoronas::MoonSize;
bool CCoronas::SunBlockedByClouds;
int CCoronas::bChangeBrightnessImmediately;

CRegisteredCorona CCoronas::aCoronas[NUMCORONAS];

const char aCoronaSpriteNames[][32] = {
	"coronastar",
	"corona",
	"coronamoon",
	"coronareflect",
	"coronaheadlightline",
	"coronahex",
	"coronacircle",
	"coronaringa",
	"streek"
};

#ifdef PSP
// Clean-room distant 2DFX LOD lights built once from reVC's loaded C2dEffect data.
// Zero external files, zero per-frame heap allocations, zero software double math.
#define PSP_LOD_MAX_LIGHTS   2560
#define PSP_LOD_GRID_DIM     16
#define PSP_LOD_GRID_CELLS   (PSP_LOD_GRID_DIM * PSP_LOD_GRID_DIM)
#define PSP_LOD_MAX_VISIBLE  256

#define PSP_LOD_MIN_X   (-1800.0f)
#define PSP_LOD_MAX_X   ( 1000.0f)
#define PSP_LOD_MIN_Y   (-1900.0f)
#define PSP_LOD_MAX_Y   ( 1700.0f)
#define PSP_LOD_CELL_W  ((PSP_LOD_MAX_X - PSP_LOD_MIN_X) / (float)PSP_LOD_GRID_DIM) // 175.0 m
#define PSP_LOD_CELL_H  ((PSP_LOD_MAX_Y - PSP_LOD_MIN_Y) / (float)PSP_LOD_GRID_DIM) // 225.0 m
#define PSP_LOD_INV_CW  (1.0f / PSP_LOD_CELL_W)
#define PSP_LOD_INV_CH  (1.0f / PSP_LOD_CELL_H)
#define PSP_LOD_CELL_R  143.0f

enum {
	PSP_LOD_SIZE_MASK    = 0x0Fu, // bits 0..3: quantized world radius (1..15 -> 0.25..3.75 m)
	PSP_LOD_FLAG_TRAFFIC = 0x10u, // bit 4: traffic pole (10-min red/green alternation)
	PSP_LOD_FLAG_ALWAYS  = 0x20u, // bit 5: always-on / aviation beacon
	PSP_LOD_FLAG_FLASH   = 0x40u, // bit 6: slow flashing buoy/tower light
	PSP_LOD_FLAG_BIG     = 0x80u  // bit 7: long-distance / high-elevation skyline beacon
};

struct PspLodLight {
	float x, y, z;
	uint8 r, g, b;
	uint8 packed;
};

static PspLodLight s_pspLodLights[PSP_LOD_MAX_LIGHTS];             // 40,960 B BSS
static uint16 s_pspLodCellStart[PSP_LOD_GRID_CELLS];               //    512 B BSS
static uint16 s_pspLodCellCount[PSP_LOD_GRID_CELLS];               //    512 B BSS
static rw::psp::PspSprite2D s_pspLodSprites[PSP_LOD_MAX_VISIBLE];  // 10,240 B BSS
static int s_pspLodLightCount = 0;

static inline int
pspLodCellIndex(float x, float y)
{
	int cx = (int)((x - PSP_LOD_MIN_X) * PSP_LOD_INV_CW);
	int cy = (int)((y - PSP_LOD_MIN_Y) * PSP_LOD_INV_CH);
	if(cx < 0) cx = 0; else if(cx >= PSP_LOD_GRID_DIM) cx = PSP_LOD_GRID_DIM - 1;
	if(cy < 0) cy = 0; else if(cy >= PSP_LOD_GRID_DIM) cy = PSP_LOD_GRID_DIM - 1;
	return cy * PSP_LOD_GRID_DIM + cx;
}

static void
pspEmitOrCountEntityLights(CEntity *e, bool writePass, uint16 *writeCursor, int &totalOut, int &rawCount, int &trafficCollapsed)
{
	if(e == nil || e->m_area != AREA_MAIN_MAP)
		return;
	CBaseModelInfo *mi = CModelInfo::GetModelInfo(e->GetModelIndex());
	if(mi == nil)
		return;
	int nFx = mi->GetNum2dEffects();
	if(nFx <= 0)
		return;

	// Accumulate LIGHT_SPECIAL bulbs on this pole (mtraffic1 / mtraffic2) into 1 representative point
	float trSumX = 0.0f, trSumY = 0.0f, trSumZ = 0.0f;
	int trCount = 0;

	for(int i = 0; i < nFx; i++){
		C2dEffect *fx = mi->Get2dEffect(i);
		if(fx == nil || fx->type != EFFECT_LIGHT)
			continue;
		uint8 lt = fx->light.lightType;
		if(lt == LIGHT_BRIDGE_FLASH1 || lt == LIGHT_BRIDGE_FLASH2)
			continue;
		if(fx->light.flags & LIGHTFLAG_HIDE_OBJECT)
			continue;

		CVector wp = e->GetMatrix() * fx->pos;
		if(wp.z < -15.0f || wp.z > 530.0f)
			continue;

		if(!writePass)
			rawCount++;

		if(lt == LIGHT_SPECIAL){
			trSumX += wp.x;
			trSumY += wp.y;
			trSumZ += wp.z;
			trCount++;
			continue;
		}

		if(fx->light.size <= 0.05f)
			continue;
		if(fx->col.r == 0 && fx->col.g == 0 && fx->col.b == 0)
			continue;

		int cell = pspLodCellIndex(wp.x, wp.y);
		if(!writePass){
			if(totalOut < PSP_LOD_MAX_LIGHTS){
				s_pspLodCellCount[cell]++;
				totalOut++;
			}
		}else{
			uint16 endIdx = (uint16)(s_pspLodCellStart[cell] + s_pspLodCellCount[cell]);
			if(writeCursor[cell] < endIdx){
				int q = (int)(fx->light.size * 4.0f + 0.5f);
				if(q < 1) q = 1; else if(q > 15) q = 15;
				uint8 flags = (uint8)(q & PSP_LOD_SIZE_MASK);
				if(lt == LIGHT_ON || lt == LIGHT_FLICKER ||
				   lt == LIGHT_FLASH1 || lt == LIGHT_FLASH2 || lt == LIGHT_FLASH3 ||
				   lt == LIGHT_RANDOM_FLICKER)
					flags |= PSP_LOD_FLAG_ALWAYS;
				if(lt == LIGHT_FLASH1 || lt == LIGHT_FLASH1_NIGHT ||
				   lt == LIGHT_FLASH2 || lt == LIGHT_FLASH2_NIGHT ||
				   lt == LIGHT_FLASH3 || lt == LIGHT_FLASH3_NIGHT)
					flags |= PSP_LOD_FLAG_FLASH;
				if((fx->light.flags & LIGHTFLAG_LONG_DIST) || fx->light.dist >= 150.0f || wp.z >= 35.0f)
					flags |= PSP_LOD_FLAG_BIG;

				PspLodLight &dst = s_pspLodLights[writeCursor[cell]++];
				dst.x = wp.x;
				dst.y = wp.y;
				dst.z = wp.z;
				dst.r = fx->col.r;
				dst.g = fx->col.g;
				dst.b = fx->col.b;
				dst.packed = flags;
			}
		}
	}

	if(trCount > 0){
		float invN = 1.0f / (float)trCount;
		float tx = trSumX * invN;
		float ty = trSumY * invN;
		float tz = trSumZ * invN;
		int cell = pspLodCellIndex(tx, ty);
		if(!writePass){
			trafficCollapsed += (trCount - 1);
			if(totalOut < PSP_LOD_MAX_LIGHTS){
				s_pspLodCellCount[cell]++;
				totalOut++;
			}
		}else{
			uint16 endIdx = (uint16)(s_pspLodCellStart[cell] + s_pspLodCellCount[cell]);
			if(writeCursor[cell] < endIdx){
				PspLodLight &dst = s_pspLodLights[writeCursor[cell]++];
				dst.x = tx;
				dst.y = ty;
				dst.z = tz;
				dst.r = 255u;
				dst.g = 160u;
				dst.b = 0u;
				dst.packed = (uint8)(4u | PSP_LOD_FLAG_TRAFFIC);
			}
		}
	}
}

static void
pspBuildLodLights(void)
{
	s_pspLodLightCount = 0;
	memset(s_pspLodCellStart, 0, sizeof(s_pspLodCellStart));
	memset(s_pspLodCellCount, 0, sizeof(s_pspLodCellCount));

	CBuildingPool *bPool = CPools::GetBuildingPool();
	CDummyPool *dPool = CPools::GetDummyPool();
	if(bPool == nil && dPool == nil)
		return;

	int totalOut = 0, rawCount = 0, trafficCollapsed = 0;

	// Pass 1: count lights per 16x16 grid cell (0 heap allocations)
	if(bPool){
		int n = bPool->GetSize();
		for(int i = 0; i < n; i++)
			pspEmitOrCountEntityLights(bPool->GetSlot(i), false, nil, totalOut, rawCount, trafficCollapsed);
	}
	if(dPool){
		int n = dPool->GetSize();
		for(int i = 0; i < n; i++)
			pspEmitOrCountEntityLights(dPool->GetSlot(i), false, nil, totalOut, rawCount, trafficCollapsed);
	}

	uint16 writeCursor[PSP_LOD_GRID_CELLS];
	uint16 offset = 0;
	for(int c = 0; c < PSP_LOD_GRID_CELLS; c++){
		s_pspLodCellStart[c] = offset;
		writeCursor[c] = offset;
		offset = (uint16)(offset + s_pspLodCellCount[c]);
	}

	// Pass 2: populate lights directly into cell-sorted contiguous BSS slices
	if(bPool){
		int n = bPool->GetSize();
		for(int i = 0; i < n; i++)
			pspEmitOrCountEntityLights(bPool->GetSlot(i), true, writeCursor, totalOut, rawCount, trafficCollapsed);
	}
	if(dPool){
		int n = dPool->GetSize();
		for(int i = 0; i < n; i++)
			pspEmitOrCountEntityLights(dPool->GetSlot(i), true, writeCursor, totalOut, rawCount, trafficCollapsed);
	}

	s_pspLodLightCount = (int)offset;
	debug("LODLIGHTS: built %d lights in 16x16 grid (raw=%d, trafficCollapsed=%d)\n",
		s_pspLodLightCount, rawCount, trafficCollapsed);
}

static void
pspRenderLodLights(int screenw, int screenh,
	float pspNearClip, float pspFarClip, float pspZDiff, float pspZDenom,
	float psp2DNearZ, float psp2DFarZ)
{
	if(!pspLodLightsMenu || s_pspLodLightCount <= 0 || rw::psp::fxTest != 0)
		return;
	if(CGame::currArea != AREA_MAIN_MAP || CCutsceneMgr::IsRunning())
		return;

	uint32 hr = CClock::GetHours();
	if(hr >= 7u && hr < 19u)
		return;

	uint32 mn = CClock::GetMinutes();
	uint32 nTime = hr * 60u + mn;
	float timeFade;
	if(nTime >= 19u * 60u)
		timeFade = ((float)nTime - 1140.0f) * (1.0f / 300.0f);
	else if(nTime < 3u * 60u)
		timeFade = 1.0f;
	else
		timeFade = (420.0f - (float)nTime) * (1.0f / 240.0f);
	if(timeFade <= 0.01f)
		return;
	if(timeFade > 1.0f)
		timeFade = 1.0f;

	RwTexture *tex = gpCoronaTexture[1] ? gpCoronaTexture[1] : gpCoronaTexture[0];
	if(tex == nil)
		return;

	float farEnd = Min(pspActiveLodDist, pspFarClip - 10.0f);
	float nearStart = Max(75.0f, pspActiveFgDist * 0.80f);
	if(farEnd <= nearStart + 15.0f)
		return;

	float nearEnd = nearStart + 40.0f;
	float invNearSpan = 1.0f / 40.0f;
	float nearStartSqr = nearStart * nearStart;
	float farEndSqr = farEnd * farEnd;

	int preset = (int)pspFogPresetMenu;
	float farFadeStart;
	if(preset == 4)
		farFadeStart = farEnd * 0.65f;	// PS2: gentle 35% fade into warm atmospheric haze
	else if(preset == 5)
		farFadeStart = farEnd * 0.85f;	// PC: crisp skyline brightness until final 15%
	else
		farFadeStart = farEnd * 0.78f;	// LOW/MED/HIGH/DYN: smooth 22% horizon falloff
	float invFarSpan = 1.0f / Max(1.0f, farEnd - farFadeStart);

	// RGB565 additive anti-saturation ceiling (keeps Ocean Drive rows vivid without clipping to flat white)
	float fogDamp = 1.0f / (1.0f + CWeather::Foggyness * 0.35f);
	float maxAlpha = ((preset == 4) ? 96.0f : 108.0f) * fogDamp;

	CVector camPos = TheCamera.GetPosition();
	CVector camFwd = TheCamera.GetForward();
	float fwdLen2D = sqrtf(camFwd.x * camFwd.x + camFwd.y * camFwd.y);
	float fwd2Dx = (fwdLen2D > 0.001f) ? (camFwd.x / fwdLen2D) : 0.0f;
	float fwd2Dy = (fwdLen2D > 0.001f) ? (camFwd.y / fwdLen2D) : 0.0f;
	bool useCellForwardCull = (fwdLen2D > 0.25f);

	int cx0 = (int)((camPos.x - farEnd - PSP_LOD_MIN_X) * PSP_LOD_INV_CW);
	int cx1 = (int)((camPos.x + farEnd - PSP_LOD_MIN_X) * PSP_LOD_INV_CW);
	int cy0 = (int)((camPos.y - farEnd - PSP_LOD_MIN_Y) * PSP_LOD_INV_CH);
	int cy1 = (int)((camPos.y + farEnd - PSP_LOD_MIN_Y) * PSP_LOD_INV_CH);
	if(cx0 < 0) cx0 = 0; else if(cx0 >= PSP_LOD_GRID_DIM) cx0 = PSP_LOD_GRID_DIM - 1;
	if(cx1 < 0) cx1 = 0; else if(cx1 >= PSP_LOD_GRID_DIM) cx1 = PSP_LOD_GRID_DIM - 1;
	if(cy0 < 0) cy0 = 0; else if(cy0 >= PSP_LOD_GRID_DIM) cy0 = PSP_LOD_GRID_DIM - 1;
	if(cy1 < 0) cy1 = 0; else if(cy1 >= PSP_LOD_GRID_DIM) cy1 = PSP_LOD_GRID_DIM - 1;

	bool trafficPhaseA = (mn < 10u) || (mn >= 20u && mn < 30u) || (mn >= 40u && mn < 50u);
	uint32 flashTick = CTimer::GetTimeInMilliseconds();
	float fScreenW = (float)screenw;
	float fScreenH = (float)screenh;
	float zScale = (pspZDiff > 0.001f) ? ((psp2DFarZ - psp2DNearZ) * pspFarClip / pspZDiff) : 0.0f;

	int visCount = 0;
	for(int cy = cy0; cy <= cy1 && visCount < PSP_LOD_MAX_VISIBLE; cy++){
		float cellCenterY = PSP_LOD_MIN_Y + ((float)cy + 0.5f) * PSP_LOD_CELL_H;
		float dcy = cellCenterY - camPos.y;
		for(int cx = cx0; cx <= cx1 && visCount < PSP_LOD_MAX_VISIBLE; cx++){
			int cell = cy * PSP_LOD_GRID_DIM + cx;
			uint16 count = s_pspLodCellCount[cell];
			if(count == 0)
				continue;
			if(useCellForwardCull){
				float cellCenterX = PSP_LOD_MIN_X + ((float)cx + 0.5f) * PSP_LOD_CELL_W;
				float dcx = cellCenterX - camPos.x;
				if(dcx * fwd2Dx + dcy * fwd2Dy < -PSP_LOD_CELL_R)
					continue;
			}

			int start = (int)s_pspLodCellStart[cell];
			int end = start + (int)count;
			for(int i = start; i < end && visCount < PSP_LOD_MAX_VISIBLE; i++){
				const PspLodLight &l = s_pspLodLights[i];
				float dx = l.x - camPos.x;
				float dy = l.y - camPos.y;
				float dz = l.z - camPos.z;
				float d2 = dx * dx + dy * dy + dz * dz;
				if(d2 <= nearStartSqr || d2 >= farEndSqr)
					continue;
				if(dx * camFwd.x + dy * camFwd.y + dz * camFwd.z <= 0.0f)
					continue;

				uint8 packed = l.packed;
				if((packed & PSP_LOD_FLAG_FLASH) && (((flashTick + (uint32)i * 73u) & 0x200u) == 0u))
					continue;

				CVector sc;
				float sw, sh;
				if(!CSprite::CalcScreenCoors(CVector(l.x, l.y, l.z), &sc, &sw, &sh, true))
					continue;
				if(sc.x < -8.0f || sc.y < -8.0f || sc.x > fScreenW + 8.0f || sc.y > fScreenH + 8.0f)
					continue;
				if(sc.z <= pspNearClip + 1.0f)
					continue;

				float dist = sqrtf(d2);
				float nearFade = (dist < nearEnd) ? ((dist - nearStart) * invNearSpan) : 1.0f;
				float farFade = (dist > farFadeStart) ? ((farEnd - dist) * invFarSpan) : 1.0f;
				if(farFade <= 0.0f)
					continue;
				if(preset == 4 && dist > farFadeStart)
					farFade = farFade * (0.65f + 0.35f * farFade);

				float effTime = (packed & PSP_LOD_FLAG_ALWAYS) ? Min(1.0f, timeFade * 1.35f) : timeFade;
				int intens = (int)(maxAlpha * effTime * nearFade * farFade);
				if(intens < 6)
					continue;

				float baseSize = (float)(packed & PSP_LOD_SIZE_MASK) * 0.25f;
				float distGrow = 0.0025f * dist + 0.25f;
				if(distGrow > 4.0f) distGrow = 4.0f;
				float worldRad = baseSize * distGrow * ((packed & PSP_LOD_FLAG_BIG) ? 1.2f : 1.0f);
				float cw = sw * worldRad;
				float ch = sh * worldRad;
				if(cw < 1.25f) cw = 1.25f; else if(cw > 7.0f) cw = 7.0f;
				if(ch < 1.25f) ch = 1.25f; else if(ch > 7.0f) ch = 7.0f;

				uint8 r = l.r, g = l.g, b = l.b;
				if(packed & PSP_LOD_FLAG_TRAFFIC){
					bool odd = ((((int)l.x) | ((int)l.y)) & 1) != 0;
					bool isRed = (trafficPhaseA == odd);
					r = isRed ? 255u : 0u;
					g = isRed ? 0u : 255u;
					b = 0u;
				}

				int pr = ((int)r * intens) >> 8;
				int pg = ((int)g * intens) >> 8;
				int pb = ((int)b * intens) >> 8;
				if(pr > 255) pr = 255;
				if(pg > 255) pg = 255;
				if(pb > 255) pb = 255;
				if((pr | pg | pb) == 0)
					continue;

				// Conservative distance-scaled 16-bit Z-bias (0.75..2.2 m) prevents self-flicker
				// against LOD poles while preserving occlusion behind skyscrapers & islands.
				float rawZ = sc.z;
				float zStep = (pspZDenom > 0.0f) ? ((pspZDiff * rawZ * rawZ) / pspZDenom) : 0.0f;
				float bias = zStep * 2.0f;
				if(bias < 0.75f) bias = 0.75f;
				else if(bias > 2.2f) bias = 2.2f;
				float drawZ = rawZ - bias;
				if(drawZ <= pspNearClip + 0.1f)
					continue;
				float screenz = psp2DNearZ + (drawZ - pspNearClip) * zScale / drawZ;

				rw::psp::PspSprite2D &sp = s_pspLodSprites[visCount++];
				sp.x0 = sc.x - cw;
				sp.y0 = sc.y - ch;
				sp.x1 = sc.x + cw;
				sp.y1 = sc.y + ch;
				sp.u0 = 0.0f;
				sp.v0 = 0.0f;
				sp.u1 = 1.0f;
				sp.v1 = 1.0f;
				sp.screenZ = screenz;
				sp.color = (uint32)pr | ((uint32)pg << 8) | ((uint32)pb << 16) | 0xFF000000u;
			}
		}
	}

	if(visCount > 0){
		RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(tex));
		rw::psp::drawSprites2DBatch(s_pspLodSprites, visCount);
	}
}
#endif

void
CCoronas::Init(void)
{
	int i;

	CTxdStore::PushCurrentTxd();
	CTxdStore::SetCurrentTxd(CTxdStore::FindTxdSlot("particle"));

	for(i = 0; i < 9; i++)
		if(gpCoronaTexture[i] == nil)
			gpCoronaTexture[i] = RwTextureRead(aCoronaSpriteNames[i], nil);

	CTxdStore::PopCurrentTxd();

	for(i = 0; i < NUMCORONAS; i++)
		aCoronas[i].id = 0;
#ifdef PSP
	pspBuildLodLights();
#endif
}

void
CCoronas::Shutdown(void)
{
	int i;
	for(i = 0; i < 9; i++)
		if(gpCoronaTexture[i]){
			RwTextureDestroy(gpCoronaTexture[i]);
			gpCoronaTexture[i] = nil;
		}
#ifdef PSP
	s_pspLodLightCount = 0;
#endif
}

void
CCoronas::Update(void)
{
	int i;
	static int LastCamLook = 0;

	LightsMult = Min(LightsMult + 0.03f * CTimer::GetTimeStep(), 1.0f);

	int CamLook = 0;
	if(TheCamera.Cams[TheCamera.ActiveCam].LookingLeft) CamLook |= 1;
	if(TheCamera.Cams[TheCamera.ActiveCam].LookingRight) CamLook |= 2;
	if(TheCamera.Cams[TheCamera.ActiveCam].LookingBehind) CamLook |= 4;
	// BUG?
	if(TheCamera.GetLookDirection() == LOOKING_BEHIND) CamLook |= 8;

	if(LastCamLook != CamLook)
		bChangeBrightnessImmediately = 3;
	else
		bChangeBrightnessImmediately = Max(bChangeBrightnessImmediately-1, 0);
	LastCamLook = CamLook;

	for(i = 0; i < NUMCORONAS; i++)
		if(aCoronas[i].id != 0)
			aCoronas[i].Update();
}

void
CCoronas::RegisterCorona(uint32 id, uint8 red, uint8 green, uint8 blue, uint8 alpha,
	const CVector &coors, float size, float drawDist, RwTexture *tex,
	int8 flareType, uint8 reflection, uint8 LOScheck, uint8 drawStreak, float someAngle,
	bool useNearDist, float nearDist)
{
	int i;

#ifdef PSP
	// Project2DFX-style distant night lights: allow LOD_* skyline, hotel neons,
	// and streetlight coronas out to the 310 m LOD horizon (LOS raycasts stay
	// disabled past 85 m so distant coronas cost near-zero CPU).
	if(id != SUN_CORE && id != SUN_CORONA){
		float maxDist = Min(pspActiveLodDist, 550.0f);
		if(maxDist < 120.0f)
			maxDist = 120.0f;
		float boosted = drawDist * 1.8f;
		if(boosted > maxDist)
			boosted = maxDist;
		if(boosted > drawDist)
			drawDist = boosted;
		else if(drawDist > maxDist)
			drawDist = maxDist;
	}
#endif
	if(sq(drawDist) < (TheCamera.GetPosition() - coors).MagnitudeSqr2D())
		return;

	if(useNearDist){
		float dist = (TheCamera.GetPosition() - coors).Magnitude();
		if(dist < 35.0f)
			return;
		if(dist < 50.0f)
			alpha *= (dist - 35.0f)/(50.0f - 35.0f);
	}

	for(i = 0; i < NUMCORONAS; i++)
		if(aCoronas[i].id == id)
			break;

	if(i == NUMCORONAS){
		// add a new one

		// find empty slot
		for(i = 0; i < NUMCORONAS; i++)
			if(aCoronas[i].id == 0)
				break;
		if(i == NUMCORONAS)
			return;		// no space

		aCoronas[i].fadeAlpha = 0;
		aCoronas[i].offScreen = true;
		aCoronas[i].firstUpdate = true;
		aCoronas[i].renderReflection = false;
		aCoronas[i].lastLOScheck = 0;
		aCoronas[i].sightClear = false;
		aCoronas[i].losBlocked = false;
		aCoronas[i].hasValue[0] = false;
		aCoronas[i].hasValue[1] = false;
		aCoronas[i].hasValue[2] = false;
		aCoronas[i].hasValue[3] = false;
		aCoronas[i].hasValue[4] = false;
		aCoronas[i].hasValue[5] = false;

	}else{
		// use existing one

		if(aCoronas[i].fadeAlpha == 0 && alpha == 0){
			// unregister
			aCoronas[i].id = 0;
			return;
		}
	}

	aCoronas[i].id = id;
	aCoronas[i].red = red;
	aCoronas[i].green = green;
	aCoronas[i].blue = blue;
	aCoronas[i].alpha = alpha;
	aCoronas[i].coors = coors;
	aCoronas[i].size = size;
	aCoronas[i].someAngle = someAngle;
	aCoronas[i].registeredThisFrame = true;
	aCoronas[i].drawDist = drawDist;
	aCoronas[i].texture = tex;
	aCoronas[i].flareType = flareType;
	aCoronas[i].reflection = reflection;
	aCoronas[i].LOScheck = LOScheck;
	aCoronas[i].drawStreak = drawStreak;
	aCoronas[i].useNearDist = useNearDist;
	aCoronas[i].nearDist = nearDist;
}

void
CCoronas::RegisterCorona(uint32 id, uint8 red, uint8 green, uint8 blue, uint8 alpha,
	const CVector &coors, float size, float drawDist, uint8 type,
	int8 flareType, uint8 reflection, uint8 LOScheck, uint8 drawStreak, float someAngle,
	bool useNearDist, float nearDist)
{
	RegisterCorona(id, red, green, blue, alpha, coors, size, drawDist,
		gpCoronaTexture[type], flareType, reflection, LOScheck, drawStreak, someAngle,
		useNearDist, nearDist);
}

void
CCoronas::UpdateCoronaCoors(uint32 id, const CVector &coors, float drawDist, float someAngle)
{
	int i;

#ifdef PSP
	if(id != SUN_CORE && id != SUN_CORONA){
		float maxDist = Min(pspActiveLodDist, 550.0f);
		if(maxDist < 120.0f)
			maxDist = 120.0f;
		float boosted = drawDist * 1.8f;
		if(boosted > maxDist)
			boosted = maxDist;
		if(boosted > drawDist)
			drawDist = boosted;
		else if(drawDist > maxDist)
			drawDist = maxDist;
	}
#endif
	if(sq(drawDist) < (TheCamera.GetPosition() - coors).MagnitudeSqr2D())
		return;

	for(i = 0; i < NUMCORONAS; i++)
		if(aCoronas[i].id == id)
			break;

	if(i == NUMCORONAS)
		return;

	if(aCoronas[i].fadeAlpha == 0)
		aCoronas[i].id = 0;	// faded out, remove
	else{
		aCoronas[i].coors = coors;
		aCoronas[i].someAngle = someAngle;
	}
}

#ifdef PSP
struct PspCoronaItem {
	RwRaster *raster;
	float x, y, z, cw, ch, recipz;
	float spritew, spriteh, fogscale;
	int16 totalFade;
	uint8 r, g, b;
	uint8 zTest;       // 1 = ZTESTENABLE TRUE (!LOScheck), 0 = FALSE (LOScheck)
	uint8 useSprite;   // 1 = GU_SPRITES fast path, 0 = TRIFAN path
	uint8 isStreakTex;
};

struct PspFlareItem {
	RwRaster *raster;
	float x, y, z, w, h, recipz;
	uint8 r, g, b;
	uint8 zTest;
	int16 intens;
};

static PspCoronaItem s_pspCoronaItems[NUMCORONAS];
static uint8 s_pspCoronaOrder[NUMCORONAS];
static rw::psp::PspSprite2D s_pspSpriteList[NUMCORONAS];
static PspFlareItem s_pspFlareItems[NUMCORONAS * 4];
static uint8 s_pspFlareOrder[NUMCORONAS * 4];
#endif

static RwIm2DVertex vertexbufferX[2];

void
CCoronas::Render(void)
{
#ifdef PSP
	if(rw::psp::fxTest == 4) return;
#endif
	int i, j;
	int screenw, screenh;

	PUSH_RENDERGROUP("CCoronas::Render");

	screenw = RwRasterGetWidth(RwCameraGetRaster(Scene.camera));
	screenh = RwRasterGetHeight(RwCameraGetRaster(Scene.camera));

	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
#ifdef PSP
	// Disable GU_FOG while drawing coronas so distant streetlights and hotel
	// neons glow vibrantly through the night air instead of washing out in fog.
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)FALSE);
	int pspCoronaCount = 0;
	int pspFlareCount = 0;
	float pspNearClip = CDraw::GetNearClipZ();
	float pspFarClip = CDraw::GetFarClipZ();
	float pspZDenom = 65535.0f * pspNearClip * pspFarClip;
	float pspZDiff = pspFarClip - pspNearClip;
	float psp2DNearZ = CSprite::GetNearScreenZ();
	float psp2DFarZ = CSprite::GetFarScreenZ();
	if(psp2DFarZ <= psp2DNearZ){
		psp2DNearZ = 0.0f;
		psp2DFarZ = 1.0f;
	}
#endif

	bool anyStreaks = false;
	for(i = 0; i < NUMCORONAS; i++){
		if(aCoronas[i].id == 0){
			aCoronas[i].hasValue[0] = false;
			continue;
		}

		bool trackStreak = aCoronas[i].drawStreak != 0;
		if(trackStreak){
			anyStreaks = true;
			for(j = 5; j > 0; j--){
				aCoronas[i].prevX[j] = aCoronas[i].prevX[j-1];
				aCoronas[i].prevY[j] = aCoronas[i].prevY[j-1];
				aCoronas[i].prevRed[j] = aCoronas[i].prevRed[j-1];
				aCoronas[i].prevGreen[j] = aCoronas[i].prevGreen[j-1];
				aCoronas[i].prevBlue[j] = aCoronas[i].prevBlue[j-1];
				aCoronas[i].hasValue[j] = aCoronas[i].hasValue[j-1];
			}
			aCoronas[i].hasValue[0] = false;
		}

		if(aCoronas[i].fadeAlpha == 0 && aCoronas[i].alpha == 0)
			continue;

		CVector spriteCoors;
		float spritew, spriteh;
		if(!CSprite::CalcScreenCoors(aCoronas[i].coors, &spriteCoors, &spritew, &spriteh, true)){
			aCoronas[i].offScreen = true;
			aCoronas[i].sightClear = false;
		}else{
			aCoronas[i].offScreen = false;

			if(spriteCoors.x < 0.0f || spriteCoors.y < 0.0f ||
			   spriteCoors.x > screenw || spriteCoors.y > screenh){
				aCoronas[i].offScreen = true;
				aCoronas[i].sightClear = false;
			}else if(trackStreak
#ifdef PSP
			         && spriteCoors.z < 85.0f
#endif
			        ){
				if(CTimer::GetTimeInMilliseconds() > aCoronas[i].lastLOScheck + 2000){
					aCoronas[i].lastLOScheck = CTimer::GetTimeInMilliseconds();
					aCoronas[i].sightClear = CWorld::GetIsLineOfSightClear(
						aCoronas[i].coors, TheCamera.Cams[TheCamera.ActiveCam].Source,
						true, true, false, false, false, true, false);
				}
			
				// add new streak point
				if(aCoronas[i].sightClear){
					aCoronas[i].prevX[0] = spriteCoors.x;
					aCoronas[i].prevY[0] = spriteCoors.y;
					aCoronas[i].prevRed[0] = aCoronas[i].red;
					aCoronas[i].prevGreen[0] = aCoronas[i].green;
					aCoronas[i].prevBlue[0] = aCoronas[i].blue;
					aCoronas[i].hasValue[0] = true;
				}
			
				// if distance too big, break streak
				if(aCoronas[i].hasValue[1]){
					if(Abs(aCoronas[i].prevX[0] - aCoronas[i].prevX[1]) > 50.0f ||
					   Abs(aCoronas[i].prevY[0] - aCoronas[i].prevY[1]) > 50.0f)
						aCoronas[i].hasValue[0] = false;
				}
			}


			if(aCoronas[i].fadeAlpha && spriteCoors.z < aCoronas[i].drawDist){
				float recipz = 1.0f/spriteCoors.z;
				float fadeDistance = aCoronas[i].drawDist / 2.0f;
				float distanceFade = spriteCoors.z < fadeDistance ? 1.0f : 1.0f - (spriteCoors.z - fadeDistance)/fadeDistance;
				int totalFade = aCoronas[i].fadeAlpha * distanceFade;
#ifdef PSP
				if(totalFade < 8 && aCoronas[i].id != SUN_CORE && aCoronas[i].id != SUN_CORONA)
					continue;

				uint8 zTest = aCoronas[i].LOScheck ? 0 : 1;
				float baseZ = spriteCoors.z;
				if(aCoronas[i].texture){
					float fogscale = CWeather::Foggyness*Min(baseZ, 40.0f)/40.0f + 1.0f;
					float rawZ = baseZ;
					if(aCoronas[i].id == SUN_CORE)
						rawZ = 0.95f * RwCameraGetFarClipPlane(Scene.camera);
					float drawZ = rawZ - aCoronas[i].nearDist;

					// Distance-scaled 16-bit Z-bias: keep close coronas (< 50 m) or LOScheck
					// coronas at their original depth offset so lights do not bleed through walls,
					// and gently ramp up to 2x 16-bit Z-step (capped at 1.25 m) for far/aerial lights.
					if(zTest && aCoronas[i].id != SUN_CORE && aCoronas[i].id != SUN_CORONA && rawZ > 50.0f && pspZDenom > 0.0f){
						float zStep = (pspZDiff * rawZ * rawZ) / pspZDenom;
						float ramp = (rawZ - 50.0f) * (1.0f / 50.0f);
						if(ramp > 1.0f) ramp = 1.0f;
						float extraBias = zStep * 2.0f * ramp;
						if(extraBias > 1.25f) extraBias = 1.25f;
						drawZ -= extraBias;
					}

					float cw, ch;
					uint8 isStreakTex = (aCoronas[i].texture == gpCoronaTexture[8]) ? 1 : 0;
					uint8 useSprite = 0;
					if(isStreakTex){
						float f = 1.0f - aCoronas[i].someAngle*2.0f/PI;
						float wscale = 6.0f*sq(sq(sq(f))) + 0.5f;
						float hscale = 0.35f - (wscale - 0.5f) * 0.06f;
						hscale = Max(hscale, 0.15f);
						cw = spritew * aCoronas[i].size * wscale;
						ch = spriteh * aCoronas[i].size * fogscale * hscale;
					}else{
						cw = spritew * aCoronas[i].size * fogscale;
						ch = spriteh * aCoronas[i].size * fogscale;
						// Enforce a subtle minimum screen radius on distant lights so
						// streetlights & hotel neons preserve saturated colour halos
						// instead of collapsing into 1-pixel white specks.
						if(aCoronas[i].id != SUN_CORE && aCoronas[i].id != SUN_CORONA){
							float minPx = 2.2f * (0.4f + 0.6f * distanceFade);
							if(cw < minPx) cw = minPx;
							if(ch < minPx) ch = minPx;
							// Use fast non-rotated GU_SPRITES for round textures and distant
							// star coronas (>= 25 m); keep close star spikes & sun on TRIFAN.
							if(rw::psp::fxTest == 0 && (aCoronas[i].texture != gpCoronaTexture[0] || rawZ >= 25.0f))
								useSprite = 1;
						}
					}

					PspCoronaItem &it = s_pspCoronaItems[pspCoronaCount];
					it.raster = RwTextureGetRaster(aCoronas[i].texture);
					it.x = spriteCoors.x;
					it.y = spriteCoors.y;
					it.z = drawZ;
					it.cw = cw;
					it.ch = ch;
					it.recipz = recipz;
					it.spritew = spritew;
					it.spriteh = spriteh;
					it.fogscale = fogscale;
					it.totalFade = (int16)totalFade;
					it.r = (uint8)(aCoronas[i].red / fogscale);
					it.g = (uint8)(aCoronas[i].green / fogscale);
					it.b = (uint8)(aCoronas[i].blue / fogscale);
					it.zTest = zTest;
					it.useSprite = useSprite;
					it.isStreakTex = isStreakTex;
					s_pspCoronaOrder[pspCoronaCount] = (uint8)pspCoronaCount;
					pspCoronaCount++;
				}

				if(aCoronas[i].flareType != FLARE_NONE){
					FlareDef *flare;
					switch(aCoronas[i].flareType){
					case FLARE_SUN: flare = SunFlareDef; break;
					case FLARE_HEADLIGHTS: flare = HeadLightsFlareDef; break;
					default: assert(0); flare = nil; break;
					}
					if(flare){
						float flareZ = ((aCoronas[i].id == SUN_CORE) ? (0.95f * RwCameraGetFarClipPlane(Scene.camera)) : baseZ) - aCoronas[i].nearDist;
						float hw = screenw * 0.5f;
						float hh = screenh * 0.5f;
						float aspect = spritew / spriteh;
						for(; flare->texture && pspFlareCount < NUMCORONAS * 4; flare++){
							RwTexture *ftex = gpCoronaTexture[flare->texture + 4];
							if(!ftex) continue;
							PspFlareItem &fi = s_pspFlareItems[pspFlareCount];
							fi.raster = RwTextureGetRaster(ftex);
							fi.x = (spriteCoors.x - hw) * flare->position + hw;
							fi.y = (spriteCoors.y - hh) * flare->position + hh;
							fi.z = flareZ;
							fi.w = 4.0f * flare->size * aspect;
							fi.h = 4.0f * flare->size;
							fi.recipz = recipz;
							fi.r = (uint8)((flare->red * aCoronas[i].red) >> 8);
							fi.g = (uint8)((flare->green * aCoronas[i].green) >> 8);
							fi.b = (uint8)((flare->blue * aCoronas[i].blue) >> 8);
							fi.zTest = zTest;
							fi.intens = (int16)((totalFade * flare->alpha) >> 8);
							s_pspFlareOrder[pspFlareCount] = (uint8)pspFlareCount;
							pspFlareCount++;
						}
					}
				}
#else
				if(aCoronas[i].LOScheck)
					RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)FALSE);
				else
					RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);

				// render corona itself
				if(aCoronas[i].texture){
					float fogscale = CWeather::Foggyness*Min(spriteCoors.z, 40.0f)/40.0f + 1.0f;
					if(CCoronas::aCoronas[i].id == SUN_CORE)
						spriteCoors.z = 0.95f * RwCameraGetFarClipPlane(Scene.camera);
					RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(aCoronas[i].texture));
					spriteCoors.z -= aCoronas[i].nearDist;

					if(aCoronas[i].texture == gpCoronaTexture[8]){
						// what's this?
						float f = 1.0f - aCoronas[i].someAngle*2.0f/PI;
						float wscale = 6.0f*sq(sq(sq(f))) + 0.5f;
						float hscale = 0.35f - (wscale - 0.5f) * 0.06f;
						hscale = Max(hscale, 0.15f);

						CSprite::RenderOneXLUSprite(spriteCoors.x, spriteCoors.y, spriteCoors.z,
							spritew * aCoronas[i].size * wscale,
							spriteh * aCoronas[i].size * fogscale * hscale,
							CCoronas::aCoronas[i].red / fogscale,
							CCoronas::aCoronas[i].green / fogscale,
							CCoronas::aCoronas[i].blue / fogscale,
							totalFade,
							recipz,
							255);
					}else{
						float cw = spritew * aCoronas[i].size * fogscale;
						float ch = spriteh * aCoronas[i].size * fogscale;
						CSprite::RenderOneXLUSprite_Rotate_Aspect(
							spriteCoors.x, spriteCoors.y, spriteCoors.z,
							cw,
							ch,
							CCoronas::aCoronas[i].red / fogscale,
							CCoronas::aCoronas[i].green / fogscale,
							CCoronas::aCoronas[i].blue / fogscale,
							totalFade,
							recipz,
							20.0f * recipz,
							255);
					}
				}

				// render flares
				if(aCoronas[i].flareType != FLARE_NONE){
					FlareDef *flare;

					switch(aCoronas[i].flareType){
					case FLARE_SUN: flare = SunFlareDef; break;
					case FLARE_HEADLIGHTS: flare = HeadLightsFlareDef; break;
					default: assert(0);
					}

					for(; flare->texture; flare++){
						RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(gpCoronaTexture[flare->texture + 4]));
						CSprite::RenderOneXLUSprite(
							(spriteCoors.x - (screenw/2)) * flare->position + (screenw/2),
							(spriteCoors.y - (screenh/2)) * flare->position + (screenh/2),
							spriteCoors.z,
							4.0f*flare->size * spritew/spriteh,
							4.0f*flare->size,
							(flare->red * aCoronas[i].red)>>8,
							(flare->green * aCoronas[i].green)>>8,
							(flare->blue * aCoronas[i].blue)>>8,
							(totalFade * flare->alpha)>>8,
							recipz, 255);
					}
				}
#endif
			}
		}
	}

#ifdef PSP
	// Stable insertion sort by (zTest, raster) so each unique bucket flushes at most once.
	for(i = 1; i < pspCoronaCount; i++){
		uint8 key = s_pspCoronaOrder[i];
		const PspCoronaItem &ki = s_pspCoronaItems[key];
		j = i - 1;
		while(j >= 0){
			const PspCoronaItem &ji = s_pspCoronaItems[s_pspCoronaOrder[j]];
			if(ji.zTest > ki.zTest || (ji.zTest == ki.zTest && (uintptr)ji.raster <= (uintptr)ki.raster))
				break;
			s_pspCoronaOrder[j + 1] = s_pspCoronaOrder[j];
			j--;
		}
		s_pspCoronaOrder[j + 1] = key;
	}

	int idx = 0;
	int curZTest = -1;
	RwRaster *curRaster = nil;
	while(idx < pspCoronaCount){
		const PspCoronaItem &head = s_pspCoronaItems[s_pspCoronaOrder[idx]];
		if(curZTest != (int)head.zTest){
			curZTest = (int)head.zTest;
			RwRenderStateSet(rwRENDERSTATEZTESTENABLE, curZTest ? (void*)TRUE : (void*)FALSE);
		}
		if(curRaster != head.raster){
			curRaster = head.raster;
			RwRenderStateSet(rwRENDERSTATETEXTURERASTER, curRaster);
		}
		int runEnd = idx + 1;
		while(runEnd < pspCoronaCount){
			const PspCoronaItem &next = s_pspCoronaItems[s_pspCoronaOrder[runEnd]];
			if(next.zTest != head.zTest || next.raster != head.raster)
				break;
			runEnd++;
		}

		// Fast path: emit all non-rotated coronas in this bucket as one GU_SPRITES batch.
		int spriteCount = 0;
		for(int k = idx; k < runEnd; k++){
			const PspCoronaItem &it = s_pspCoronaItems[s_pspCoronaOrder[k]];
			if(!it.useSprite)
				continue;
			if(it.z < 1.3f || it.z <= pspNearClip + 0.05f)
				continue;
			uint8 cr = it.r, cg = it.g, cb = it.b;
			int16 intens = it.totalFade;
			if(it.z < 2.3f){
				int f = (int)((it.z - 1.3f) * 255.0f);
				cr = (uint8)((f * cr) >> 8);
				cg = (uint8)((f * cg) >> 8);
				cb = (uint8)((f * cb) >> 8);
				intens = (int16)((f * intens) >> 8);
			}
			int pr = (cr * intens) >> 8;
			int pg = (cg * intens) >> 8;
			int pb = (cb * intens) >> 8;
			if(pr < 0) pr = 0; else if(pr > 255) pr = 255;
			if(pg < 0) pg = 0; else if(pg > 255) pg = 255;
			if(pb < 0) pb = 0; else if(pb > 255) pb = 255;

			float screenz = psp2DNearZ +
				(it.z - pspNearClip) * (psp2DFarZ - psp2DNearZ) * pspFarClip /
				(pspZDiff * it.z);

			rw::psp::PspSprite2D &sp = s_pspSpriteList[spriteCount++];
			sp.x0 = it.x - it.cw;
			sp.y0 = it.y - it.ch;
			sp.x1 = it.x + it.cw;
			sp.y1 = it.y + it.ch;
			sp.u0 = 0.0f;
			sp.v0 = 0.0f;
			sp.u1 = 1.0f;
			sp.v1 = 1.0f;
			sp.screenZ = screenz;
			sp.color = (uint32)pr | ((uint32)pg << 8) | ((uint32)pb << 16) | 0xFF000000u;
		}
		if(spriteCount > 0)
			rw::psp::drawSprites2DBatch(s_pspSpriteList, spriteCount);

		// Fallback TRIFAN path for streaks, sun, close rotating star coronas, and fxTest != 0.
		for(int k = idx; k < runEnd; k++){
			const PspCoronaItem &it = s_pspCoronaItems[s_pspCoronaOrder[k]];
			if(it.useSprite)
				continue;
			if(it.isStreakTex){
				CSprite::RenderOneXLUSprite(it.x, it.y, it.z,
					it.cw, it.ch,
					it.r, it.g, it.b,
					it.totalFade, it.recipz, 255);
			}else{
				CSprite::RenderOneXLUSprite_Rotate_Aspect(it.x, it.y, it.z,
					it.cw, it.ch,
					it.r, it.g, it.b,
					it.totalFade, it.recipz, 20.0f * it.recipz, 255);
			}
		}

		idx = runEnd;
	}

	// Render flares after corona buckets, grouped by (zTest, raster) on the TRIFAN path.
	if(pspFlareCount > 0){
		for(i = 1; i < pspFlareCount; i++){
			uint8 key = s_pspFlareOrder[i];
			const PspFlareItem &ki = s_pspFlareItems[key];
			j = i - 1;
			while(j >= 0){
				const PspFlareItem &ji = s_pspFlareItems[s_pspFlareOrder[j]];
				if(ji.zTest > ki.zTest || (ji.zTest == ki.zTest && (uintptr)ji.raster <= (uintptr)ki.raster))
					break;
				s_pspFlareOrder[j + 1] = s_pspFlareOrder[j];
				j--;
			}
			s_pspFlareOrder[j + 1] = key;
		}
		for(i = 0; i < pspFlareCount; i++){
			const PspFlareItem &fi = s_pspFlareItems[s_pspFlareOrder[i]];
			if(curZTest != (int)fi.zTest){
				curZTest = (int)fi.zTest;
				RwRenderStateSet(rwRENDERSTATEZTESTENABLE, curZTest ? (void*)TRUE : (void*)FALSE);
			}
			if(curRaster != fi.raster){
				curRaster = fi.raster;
				RwRenderStateSet(rwRENDERSTATETEXTURERASTER, curRaster);
			}
			CSprite::RenderOneXLUSprite(fi.x, fi.y, fi.z, fi.w, fi.h,
				fi.r, fi.g, fi.b, fi.intens, fi.recipz, 255);
		}
	}

	// Render clean-room distant 2DFX LOD coronas as a single GU_SPRITES batch
	pspRenderLodLights(screenw, screenh, pspNearClip, pspFarClip, pspZDiff, pspZDenom, psp2DNearZ, psp2DFarZ);
#endif

	// streaks
	if(anyStreaks){
		RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
		RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
		RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);

		for(i = 0; i < NUMCORONAS; i++){
			if(aCoronas[i].id == 0 || !aCoronas[i].drawStreak)
				continue;

			for(j = 0; j < 5; j++){
				if(!aCoronas[i].hasValue[j] || !aCoronas[i].hasValue[j+1])
					continue;

				int alpha1 = (float)(6 - j) / 6 * 128;
				int alpha2 = (float)(6 - (j+1)) / 6 * 128;

				RwIm2DVertexSetScreenX(&vertexbufferX[0], aCoronas[i].prevX[j]);
				RwIm2DVertexSetScreenY(&vertexbufferX[0], aCoronas[i].prevY[j]);
				RwIm2DVertexSetIntRGBA(&vertexbufferX[0], aCoronas[i].prevRed[j] * alpha1 / 256, aCoronas[i].prevGreen[j] * alpha1 / 256, aCoronas[i].prevBlue[j] * alpha1 / 256, 255);
				RwIm2DVertexSetScreenX(&vertexbufferX[1], aCoronas[i].prevX[j+1]);
				RwIm2DVertexSetScreenY(&vertexbufferX[1], aCoronas[i].prevY[j+1]);
				RwIm2DVertexSetIntRGBA(&vertexbufferX[1], aCoronas[i].prevRed[j+1] * alpha2 / 256, aCoronas[i].prevGreen[j+1] * alpha2 / 256, aCoronas[i].prevBlue[j+1] * alpha2 / 256, 255);

#ifdef FIX_BUGS
				RwIm2DVertexSetScreenZ(&vertexbufferX[0], RwIm2DGetNearScreenZ());
				RwIm2DVertexSetCameraZ(&vertexbufferX[0], RwCameraGetNearClipPlane(Scene.camera));
				RwIm2DVertexSetRecipCameraZ(&vertexbufferX[0], 1.0f/RwCameraGetNearClipPlane(Scene.camera));
				RwIm2DVertexSetScreenZ(&vertexbufferX[1], RwIm2DGetNearScreenZ());
				RwIm2DVertexSetCameraZ(&vertexbufferX[1], RwCameraGetNearClipPlane(Scene.camera));
				RwIm2DVertexSetRecipCameraZ(&vertexbufferX[1], 1.0f/RwCameraGetNearClipPlane(Scene.camera));
#endif

				RwIm2DRenderLine(vertexbufferX, 2, 0, 1);
			}
		}
	}

	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
#ifdef PSP
	RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)TRUE);
#endif

	POP_RENDERGROUP();
}

void
CCoronas::RenderReflections(void)
{
#ifdef PSP
	if(rw::psp::fxTest == 4) return;
#endif
	int i;
	CColPoint point;
	CEntity *entity;

	if(CWeather::WetRoads > 0.0f){
		PUSH_RENDERGROUP("CCoronas::RenderReflections");

		CSprite::InitSpriteBuffer();

		RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
		RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
		RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(gpCoronaTexture[3]));

		for(i = 0; i < NUMCORONAS; i++){
			if(aCoronas[i].id == 0 ||
			   aCoronas[i].fadeAlpha == 0 && aCoronas[i].alpha == 0 ||
			   aCoronas[i].reflection == 0)
				continue;
#ifdef PSP
			if(aCoronas[i].offScreen ||
			   (TheCamera.GetPosition() - aCoronas[i].coors).MagnitudeSqr2D() > SQR(60.0f))
				continue;
#endif

			// check if we want a reflection on this corona
			if(aCoronas[i].renderReflection){
				if(((CTimer::GetFrameCounter() + i) & 0xF) == 0 &&
				   CWorld::ProcessVerticalLine(aCoronas[i].coors, -1000.0f, point, entity, true, false, false, false, true, false, nil))
					aCoronas[i].heightAboveRoad = aCoronas[i].coors.z - point.point.z;
			}else{
				if(CWorld::ProcessVerticalLine(aCoronas[i].coors, -1000.0f, point, entity, true, false, false, false, true, false, nil)){
					aCoronas[i].heightAboveRoad = aCoronas[i].coors.z - point.point.z;
					aCoronas[i].renderReflection = true;
				}
			}

			// Don't draw if reflection is too high
			if(aCoronas[i].renderReflection && aCoronas[i].heightAboveRoad < 20.0f){
				// don't draw if camera is below road
				if(CCoronas::aCoronas[i].coors.z - aCoronas[i].heightAboveRoad > TheCamera.GetPosition().z)
					continue;

				CVector coors = aCoronas[i].coors;
				coors.z -= 2.0f*aCoronas[i].heightAboveRoad;

				CVector spriteCoors;
				float spritew, spriteh;
				if(CSprite::CalcScreenCoors(coors, &spriteCoors, &spritew, &spriteh, true)) {
					float drawDist = 0.75f * aCoronas[i].drawDist;
					drawDist = Min(drawDist, 55.0f);
					if(spriteCoors.z < drawDist){
						float fadeDistance = drawDist / 2.0f;
						float distanceFade = spriteCoors.z < fadeDistance ? 1.0f : 1.0f - (spriteCoors.z - fadeDistance)/fadeDistance;
						distanceFade = Clamp(distanceFade, 0.0f, 1.0f);
						float recipz = 1.0f/RwCameraGetNearClipPlane(Scene.camera);
						float heightFade = (20.0f - aCoronas[i].heightAboveRoad)/20.0f;
						int intensity = distanceFade*heightFade * 230.0f * CWeather::WetRoads;

						CSprite::RenderBufferedOneXLUSprite(
#ifdef FIX_BUGS
							spriteCoors.x, spriteCoors.y, spriteCoors.z,
#else
							spriteCoors.x, spriteCoors.y, RwIm2DGetNearScreenZ(),
#endif
							spritew * aCoronas[i].size * 0.75f,
							spriteh * aCoronas[i].size * 2.0f,
							(intensity * CCoronas::aCoronas[i].red)>>8,
							(intensity * CCoronas::aCoronas[i].green)>>8,
							(intensity * CCoronas::aCoronas[i].blue)>>8,
							255,
							recipz,
							255);
					}
				}
			}
		}
		CSprite::FlushSpriteBuffer();

		RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
		RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
		RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
		RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
		RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);

		POP_RENDERGROUP();
	}else{
		for(i = 0; i < NUMCORONAS; i++)
			aCoronas[i].renderReflection = false;
	}
}

void
CCoronas::RenderSunReflection(void)
{
#ifdef PSP
	if(rw::psp::fxTest == 4) return;
#endif
	float sunZDir = CTimeCycle::GetSunDirection().z;
	if(sunZDir > -0.05f){
		float intensity = (0.3f - Abs(sunZDir - 0.25f))/0.3f *
			(1.0f - CWeather::CloudCoverage) *
			(1.0f - CWeather::Foggyness) *
			(1.0f - CWeather::Wind);
		if(intensity > 0.0f){
			int r = (CTimeCycle::GetSunCoreRed() + CTimeCycle::GetSunCoronaRed())*intensity*0.25f;
			int g = (CTimeCycle::GetSunCoreGreen() + CTimeCycle::GetSunCoronaGreen())*intensity*0.25f;
			int b = (CTimeCycle::GetSunCoreBlue() + CTimeCycle::GetSunCoronaBlue())*intensity*0.25f;

			CVector sunPos = 40.0f*CTimeCycle::GetSunDirection() + TheCamera.GetPosition();
			sunPos.z = 0.5f*CWeather::Wind + 6.1f;
			CVector sunDir = CTimeCycle::GetSunDirection();
			sunDir.z = 0.0;
			sunDir.Normalise();

			TempBufferIndicesStored = 6;
			TempBufferRenderIndexList[0] = 2;
			TempBufferRenderIndexList[1] = 1;
			TempBufferRenderIndexList[2] = 0;
			TempBufferRenderIndexList[3] = 2;
			TempBufferRenderIndexList[4] = 3;
			TempBufferRenderIndexList[5] = 1;

			// 60 unit square in sun direction
			TempBufferVerticesStored = 4;
			RwIm3DVertexSetRGBA(&TempBufferRenderVertices[0], r, g, b, 255);
			RwIm3DVertexSetPos(&TempBufferRenderVertices[0],
				sunPos.x + 30.0f*sunDir.y,
				sunPos.y - 30.0f*sunDir.x,
				sunPos.z);
			RwIm3DVertexSetRGBA(&TempBufferRenderVertices[1], r, g, b, 255);
			RwIm3DVertexSetPos(&TempBufferRenderVertices[1],
				sunPos.x - 30.0f*sunDir.y,
				sunPos.y + 30.0f*sunDir.x,
				sunPos.z);
			RwIm3DVertexSetRGBA(&TempBufferRenderVertices[2], r, g, b, 255);
			RwIm3DVertexSetPos(&TempBufferRenderVertices[2],
				sunPos.x + 60.0f*sunDir.x + 30.0f*sunDir.y,
				sunPos.y + 60.0f*sunDir.y - 30.0f*sunDir.x,
				sunPos.z);
			RwIm3DVertexSetRGBA(&TempBufferRenderVertices[3], r, g, b, 255);
			RwIm3DVertexSetPos(&TempBufferRenderVertices[3],
				sunPos.x + 60.0f*sunDir.x - 30.0f*sunDir.y,
				sunPos.y + 60.0f*sunDir.y + 30.0f*sunDir.x,
				sunPos.z);

			RwIm3DVertexSetU(&TempBufferRenderVertices[0], 0.0f);
			RwIm3DVertexSetV(&TempBufferRenderVertices[0], 1.0f);
			RwIm3DVertexSetU(&TempBufferRenderVertices[1], 1.0f);
			RwIm3DVertexSetV(&TempBufferRenderVertices[1], 1.0f);
			RwIm3DVertexSetU(&TempBufferRenderVertices[2], 0.0f);
			RwIm3DVertexSetV(&TempBufferRenderVertices[2], 0.5f);
			RwIm3DVertexSetU(&TempBufferRenderVertices[3], 1.0f);
			RwIm3DVertexSetV(&TempBufferRenderVertices[3], 0.5f);

			int timeInc = 0;
			int sideInc = 0;
			int fwdInc = 0;
			for(int i = 0; i < 20; i++){
				TempBufferRenderIndexList[TempBufferIndicesStored + 0] = TempBufferVerticesStored;
				TempBufferRenderIndexList[TempBufferIndicesStored + 1] = TempBufferVerticesStored-1;
				TempBufferRenderIndexList[TempBufferIndicesStored + 2] = TempBufferVerticesStored-2;
				TempBufferRenderIndexList[TempBufferIndicesStored + 3] = TempBufferVerticesStored;
				TempBufferRenderIndexList[TempBufferIndicesStored + 4] = TempBufferVerticesStored+1;
				TempBufferRenderIndexList[TempBufferIndicesStored + 5] = TempBufferVerticesStored-1;
				TempBufferIndicesStored += 6;

				// What a weird way to do it...
				float fwdLen = fwdInc/20 + 60;
				float sideLen = sideInc/20 + 30;
				sideLen += 10.0f*Sin((float)(CTimer::GetTimeInMilliseconds()+timeInc & 0x7FF)/0x800*TWOPI);
				timeInc += 900;
				sideInc += 970;
				fwdInc += 1440;

				RwIm3DVertexSetRGBA(&TempBufferRenderVertices[TempBufferVerticesStored+0], r, g, b, 255);
				RwIm3DVertexSetPos(&TempBufferRenderVertices[TempBufferVerticesStored+0],
					sunPos.x + fwdLen*sunDir.x + sideLen*sunDir.y,
					sunPos.y + fwdLen*sunDir.y - sideLen*sunDir.x,
					sunPos.z);

				RwIm3DVertexSetRGBA(&TempBufferRenderVertices[TempBufferVerticesStored+1], r, g, b, 255);
				RwIm3DVertexSetPos(&TempBufferRenderVertices[TempBufferVerticesStored+1],
					sunPos.x + fwdLen*sunDir.x - sideLen*sunDir.y,
					sunPos.y + fwdLen*sunDir.y + sideLen*sunDir.x,
					sunPos.z);

				RwIm3DVertexSetU(&TempBufferRenderVertices[TempBufferVerticesStored+0], 0.0f);
				RwIm3DVertexSetV(&TempBufferRenderVertices[TempBufferVerticesStored+0], 0.5f);
				RwIm3DVertexSetU(&TempBufferRenderVertices[TempBufferVerticesStored+1], 1.0f);
				RwIm3DVertexSetV(&TempBufferRenderVertices[TempBufferVerticesStored+1], 0.5f);
				TempBufferVerticesStored += 2;
			}


			RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)FALSE);
			RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
			RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)FALSE);
			RwRenderStateSet(rwRENDERSTATEFOGTYPE, (void*)rwFOGTYPELINEAR);
			RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDONE);
			RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDONE);
			RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
			RwRenderStateSet(rwRENDERSTATETEXTURERASTER, RwTextureGetRaster(gpCoronaTexture[4]));
			if(RwIm3DTransform(TempBufferRenderVertices, TempBufferVerticesStored, nil, rwIM3D_VERTEXUV)){
				RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, TempBufferRenderIndexList, TempBufferIndicesStored);
				RwIm3DEnd();
			}
			RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, (void*)TRUE);
			RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)TRUE);
			RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
			RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
			RwRenderStateSet(rwRENDERSTATEFOGENABLE, (void*)FALSE);
			RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)FALSE);
			TempBufferVerticesStored = 0;
			TempBufferIndicesStored = 0;
		}
	}
}

void 
CCoronas::DoSunAndMoon(void)
{
	// yeah, moon is done somewhere else....

	CVector sunCoors = CTimeCycle::GetSunDirection();
	sunCoors *= 150.0f;
	sunCoors += TheCamera.GetPosition();

	if(CTimeCycle::GetSunDirection().z > -0.2f){
		float size = ((CGeneral::GetRandomNumber()&0xFF) * 0.005f + 10.0f) * CTimeCycle::GetSunSize();
		RegisterCorona(SUN_CORE,
			CTimeCycle::GetSunCoreRed(), CTimeCycle::GetSunCoreGreen(), CTimeCycle::GetSunCoreBlue(),
			255, sunCoors, size,
			999999.88f, TYPE_STAR, FLARE_NONE, REFLECTION_OFF, LOSCHECK_OFF, STREAK_OFF, 0.0f);

		if(CTimeCycle::GetSunDirection().z > 0.0f && !CGame::IsInInterior())
			RegisterCorona(SUN_CORONA,
				CTimeCycle::GetSunCoronaRed(), CTimeCycle::GetSunCoronaGreen(), CTimeCycle::GetSunCoronaBlue(),
				255, sunCoors, 25.0f * CTimeCycle::GetSunSize(),
				999999.88f, TYPE_STAR, FLARE_SUN, REFLECTION_OFF, LOSCHECK_ON, STREAK_OFF, 0.0f);
	}

	CVector spriteCoors;
	float spritew, spriteh;
	if(CSprite::CalcScreenCoors(sunCoors, &spriteCoors, &spritew, &spriteh, true)) {
		SunScreenX = spriteCoors.x;
		SunScreenY = spriteCoors.y;
	}else{
		SunScreenX = 1000000.0f;
		SunScreenY = 1000000.0f;
	}
}

void
CRegisteredCorona::Update(void)
{
	if(!registeredThisFrame)
		alpha = 0;

#ifdef PSP
	// The line of sight test (buildings between the light and the camera)
	// every 4th frame, the coronas in turn: the sun's line crosses half the
	// map and was one of the most expensive things in a frame. For far
	// lights only the first 300 m from the camera are checked.
	bool blocked = false;
	if(LOScheck){
		if(CCoronas::SunBlockedByClouds && id == CCoronas::SUN_CORONA)
			blocked = true;
		else if(!offScreen){
			bool isSun = (id == CCoronas::SUN_CORONA || id == CCoronas::SUN_CORE);
			uint32 mask = isSun ? 3u : 7u;
			if(((CTimer::GetFrameCounter() + (uint32)((uintptr)this / sizeof(CRegisteredCorona))) & mask) == 0 || firstUpdate){
				CVector cam = TheCamera.GetPosition();
				CVector from = coors;
				CVector d = from - cam;
				float lenSq = d.MagnitudeSqr();
				if(!isSun && lenSq > SQR(85.0f)){
					// Distant streetlights/building coronas rely on Z-test & distance fade
					// rather than burning CPU raycasts across map sectors.
					losBlocked = false;
				}else{
					float len = Sqrt(lenSq);
					float maxLosDist = isSun ? 300.0f : Min(85.0f, drawDist);
					if(len > maxLosDist && len > 0.001f)
						from = cam + d*(maxLosDist/len);
					losBlocked = !CWorld::GetIsLineOfSightClear(from, cam, true, false, false, false, false, false);
				}
			}
			blocked = losBlocked;
		}
	}
	if(blocked){
#else
	if(LOScheck &&
	   (CCoronas::SunBlockedByClouds && id == CCoronas::SUN_CORONA ||
	    !CWorld::GetIsLineOfSightClear(coors, TheCamera.GetPosition(), true, false, false, false, false, false))){
#endif
		// Corona is blocked, fade out
		fadeAlpha = Max(fadeAlpha - 15.0f*CTimer::GetTimeStep(), 0.0f);
	}else if(offScreen){
		// Same when off screen
		fadeAlpha = Max(fadeAlpha - 15.0f*CTimer::GetTimeStep(), 0.0f);
	}else{
		// Visible
		if(alpha > fadeAlpha){
			// fade in
			fadeAlpha = Min(fadeAlpha + 15.0f*CTimer::GetTimeStep(), alpha);
			if(CCoronas::bChangeBrightnessImmediately)
				fadeAlpha = alpha;
		}else if(alpha < fadeAlpha){
			// too visible, decrease alpha but not below alpha
			fadeAlpha = Max(fadeAlpha - 15.0f*CTimer::GetTimeStep(), alpha);
		}

		// darken scene when the sun is visible
		if(id == CCoronas::SUN_CORONA)
			CCoronas::LightsMult = Max(CCoronas::LightsMult - CTimer::GetTimeStep()*0.06f, 0.6f);
	}

	// remove if invisible
	if(fadeAlpha == 0 && !firstUpdate)
		id = 0;
	firstUpdate = false;
	registeredThisFrame = false;
}

void
CEntity::ProcessLightsForEntity(void)
{
	int i, n;
	C2dEffect *effect;
	CVector pos;
	bool lightOn, lightFlickering;
	uint32 flashTimer1, flashTimer2, flashTimer3;

	if(bRenderDamaged || !bIsVisible || GetUp().z < 0.96f)
		return;

	flashTimer1 = 0;
	flashTimer2 = 0;
	flashTimer3 = 0;

	n = CModelInfo::GetModelInfo(GetModelIndex())->GetNum2dEffects();
	for(i = 0; i < n; i++, flashTimer1 += 0x80, flashTimer2 += 0x100, flashTimer3 += 0x200){
		effect = CModelInfo::GetModelInfo(GetModelIndex())->Get2dEffect(i);

		switch(effect->type){
		case EFFECT_LIGHT:
			pos = GetMatrix() * effect->pos;

			lightOn = false;
			lightFlickering = false;
			switch(effect->light.lightType){
			case LIGHT_ON:
				lightOn = true;
				break;
			case LIGHT_ON_NIGHT:
				if(CClock::GetHours() > 18 || CClock::GetHours() < 7)
					lightOn = true;
				break;
			case LIGHT_FLICKER:
				if((CTimer::GetTimeInMilliseconds() ^ m_randomSeed) & 0x60)
					lightOn = true;
				else
					lightFlickering = true;
				if((CTimer::GetTimeInMilliseconds()>>11 ^ m_randomSeed) & 3)
					lightOn = true;
				break;
			case LIGHT_FLICKER_NIGHT:
				if(CClock::GetHours() > 18 || CClock::GetHours() < 7 || CWeather::WetRoads > 0.5f){
					if((CTimer::GetTimeInMilliseconds() ^ m_randomSeed) & 0x60)
						lightOn = true;
					else
						lightFlickering = true;
					if((CTimer::GetTimeInMilliseconds()>>11 ^ m_randomSeed) & 3)
						lightOn = true;
				}
				break;
			case LIGHT_FLASH1:
				if((CTimer::GetTimeInMilliseconds() + flashTimer1) & 0x200)
					lightOn = true;
				break;
			case LIGHT_FLASH1_NIGHT:
				if(CClock::GetHours() > 18 || CClock::GetHours() < 7)
					if((CTimer::GetTimeInMilliseconds() + flashTimer1) & 0x200)
						lightOn = true;
				break;
			case LIGHT_FLASH2:
				if((CTimer::GetTimeInMilliseconds() + flashTimer2) & 0x400)
					lightOn = true;
				break;
			case LIGHT_FLASH2_NIGHT:
				if(CClock::GetHours() > 18 || CClock::GetHours() < 7)
					if((CTimer::GetTimeInMilliseconds() + flashTimer2) & 0x400)
						lightOn = true;
				break;
			case LIGHT_FLASH3:
				if((CTimer::GetTimeInMilliseconds() + flashTimer3) & 0x800)
					lightOn = true;
				break;
			case LIGHT_FLASH3_NIGHT:
				if(CClock::GetHours() > 18 || CClock::GetHours() < 7)
					if((CTimer::GetTimeInMilliseconds() + flashTimer3) & 0x800)
						lightOn = true;
				break;
			case LIGHT_RANDOM_FLICKER:
				if(m_randomSeed > 16)
					lightOn = true;
				else{
					if((CTimer::GetTimeInMilliseconds() ^ m_randomSeed*8) & 0x60)
						lightOn = true;
					else
						lightFlickering = true;
					if((CTimer::GetTimeInMilliseconds()>>11 ^ m_randomSeed*8) & 3)
						lightOn = true;
				}
				break;
			case LIGHT_RANDOM_FLICKER_NIGHT:
				if(CClock::GetHours() > 18 || CClock::GetHours() < 7){
					if(m_randomSeed > 16)
						lightOn = true;
					else{
						if((CTimer::GetTimeInMilliseconds() ^ m_randomSeed*8) & 0x60)
							lightOn = true;
						else
							lightFlickering = true;
						if((CTimer::GetTimeInMilliseconds()>>11 ^ m_randomSeed*8) & 3)
							lightOn = true;
					}
				}
				break;
			case LIGHT_BRIDGE_FLASH1:
				if(CBridge::ShouldLightsBeFlashing() && CTimer::GetTimeInMilliseconds() & 0x200)
					lightOn = true;
				break;
			case LIGHT_BRIDGE_FLASH2:
				if(CBridge::ShouldLightsBeFlashing() && (CTimer::GetTimeInMilliseconds() & 0x1FF) < 60)
					lightOn = true;
				break;
			}

			if(effect->light.flags & LIGHTFLAG_HIDE_OBJECT){
				if(lightOn)
					bDoNotRender = false;
				else
					bDoNotRender = true;
				return;
			}

			// Corona
			if(lightOn)
				CCoronas::RegisterCorona((uintptr)this + i,
					effect->col.r, effect->col.g, effect->col.b, 255,
					pos, effect->light.size, effect->light.dist,
					effect->light.corona, effect->light.flareType, effect->light.roadReflection,
					effect->light.flags&LIGHTFLAG_LOSCHECK, CCoronas::STREAK_OFF, 0.0f,
					!!(effect->light.flags&LIGHTFLAG_LONG_DIST));
			else if(lightFlickering)
				CCoronas::RegisterCorona((uintptr)this + i,
					0, 0, 0, 255,
					pos, effect->light.size, effect->light.dist,
					effect->light.corona, effect->light.flareType, effect->light.roadReflection,
					effect->light.flags&LIGHTFLAG_LOSCHECK, CCoronas::STREAK_OFF, 0.0f,
					!!(effect->light.flags&LIGHTFLAG_LONG_DIST));

			// Pointlight & light shadow (skip beyond 55 m on PSP so distant 2dfx
			// entities only emit near-zero-cost glowing coronas)
			bool nearForLightFx;
#ifdef PSP
			nearForLightFx = (pos - TheCamera.GetPosition()).MagnitudeSqr2D() <= SQR(55.0f);
#else
			nearForLightFx = true;
#endif
			bool alreadyProcessedFog;
			alreadyProcessedFog = false;
			if(nearForLightFx && effect->light.range != 0.0f && lightOn){
				if(effect->col.r == 0 && effect->col.g == 0 && effect->col.b == 0){
					CPointLights::AddLight(CPointLights::LIGHT_POINT,
						pos, CVector(0.0f, 0.0f, 0.0f),
						effect->light.range,
						0.0f, 0.0f, 0.0f,
						CPointLights::FOG_NONE, true);
				}else{
					CPointLights::AddLight(CPointLights::LIGHT_POINT,
						pos, CVector(0.0f, 0.0f, 0.0f),
						effect->light.range,
						effect->col.r*CTimeCycle::GetSpriteBrightness()/255.0f,
						effect->col.g*CTimeCycle::GetSpriteBrightness()/255.0f,
						effect->col.b*CTimeCycle::GetSpriteBrightness()/255.0f,
						(effect->light.flags & LIGHTFLAG_FOG) >> 1,
						true);
					alreadyProcessedFog = true; 
				}
			}

			if(nearForLightFx && !alreadyProcessedFog){
				if(effect->light.flags & LIGHTFLAG_FOG_ALWAYS){
					CPointLights::AddLight(CPointLights::LIGHT_FOGONLY_ALWAYS,
						pos, CVector(0.0f, 0.0f, 0.0f),
						0.0f,
						effect->col.r/255.0f, effect->col.g/255.0f, effect->col.b/255.0f,
						CPointLights::FOG_ALWAYS, true);
				}else if(effect->light.flags & LIGHTFLAG_FOG_NORMAL && lightOn && effect->light.range == 0.0f){
					CPointLights::AddLight(CPointLights::LIGHT_FOGONLY,
						pos, CVector(0.0f, 0.0f, 0.0f),
						0.0f,
						effect->col.r/255.0f, effect->col.g/255.0f, effect->col.b/255.0f,
						CPointLights::FOG_NORMAL, true);
				}
			}

			// Light shadow
			if(nearForLightFx && effect->light.shadowSize != 0.0f){
				if(lightOn){
					float shSize = effect->light.shadowSize;
					float shMult = CTimeCycle::GetSpriteBrightness() * effect->light.shadowIntensity / 255.0f;
#ifdef PSP
					if(pspEnhancedLightsMenu && CWeather::WetRoads > 0.1f){
						float wet = Clamp((CWeather::WetRoads - 0.1f) * (1.0f / 0.9f), 0.0f, 1.0f);
						shSize *= (1.0f + 0.30f * wet);
						shMult *= (1.0f + 0.45f * wet);
					}
#endif
					uint8 sr = (uint8)Min(255.0f, effect->col.r * shMult);
					uint8 sg = (uint8)Min(255.0f, effect->col.g * shMult);
					uint8 sb = (uint8)Min(255.0f, effect->col.b * shMult);
					CShadows::StoreStaticShadow((uintptr)this + i, SHADOWTYPE_ADDITIVE,
						effect->light.shadow, &pos,
						shSize, 0.0f,
						0.0f, -shSize,
						128,
						sr, sg, sb,
						15.0f, 1.0f, 40.0f, false, 0.0f);
				}else if(lightFlickering){
					CShadows::StoreStaticShadow((uintptr)this + i, SHADOWTYPE_ADDITIVE,
						effect->light.shadow, &pos,
						effect->light.shadowSize, 0.0f,
						0.0f, -effect->light.shadowSize,
						0, 0.0f, 0.0f, 0.0f,
						15.0f, 1.0f, 40.0f, false, 0.0f);
				}
			}
			break;

		case EFFECT_SUNGLARE:
			if(CWeather::SunGlare >= 0.0f){
				CVector pos = GetMatrix() * effect->pos;
				CVector glareDir = pos - GetPosition();
				glareDir.Normalise();
				CVector camDir = TheCamera.GetPosition() - pos;
				float dist = camDir.Magnitude();
				camDir *= 2.0f/dist;
				glareDir += camDir;
				glareDir.Normalise();
				float camAngle = -DotProduct(glareDir, CTimeCycle::GetSunDirection());
				if(camAngle > 0.0f){
					float intens = Sqrt(camAngle) * CWeather::SunGlare;
					pos += camDir;
					CCoronas::RegisterCorona((uintptr)this + 33 + i,
						intens * (CTimeCycle::GetSunCoreRed() + 2*255)/3.0f,
						intens * (CTimeCycle::GetSunCoreGreen() + 2*255)/3.0f,
						intens * (CTimeCycle::GetSunCoreBlue() + 2*255)/3.0f,
						255,
						pos, 0.5f*CWeather::SunGlare*Sqrt(dist), 120.0f,
						CCoronas::TYPE_STAR, CCoronas::FLARE_NONE,
						CCoronas::REFLECTION_OFF, CCoronas::LOSCHECK_OFF,
						CCoronas::STREAK_OFF, 0.0f);
				}
			}
			break;
		}
	}
}
