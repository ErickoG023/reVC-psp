// librw PSP backend: render device on the GE via sceGu.
//
// Conventions (kept identical to the gl3 backend so game code behaves the same):
//  - view matrix is left handed (x flipped), camera looks down +z
//  - GL style projection, depth range (65535, 0), depth test GEQUAL
//  - Im2D screen z in [0,1] (near..far) maps to depth 65535*(1-z)
//  - colours are RGBA bytes = GE ABGR words

#include <stdio.h>
#include <stdlib.h>
#include <malloc.h>
#include <string.h>
#include <assert.h>

#include "../rwbase.h"
#include "../rwerror.h"
#include "../rwplg.h"
#include "../rwrender.h"
#include "../rwpipeline.h"
#include "../rwobjects.h"
#include "../rwengine.h"
#include "rwpsp.h"

#if defined(RW_PSP) && !defined(N3DS)

#include <pspkernel.h>
#include <pspgu.h>
#include <pspdisplay.h>
#include <pspge.h>

// sceGu internals, needed to batch stall address updates
extern "C" {
	struct GuDisplayListInternal { unsigned int *start; unsigned int *current; int parent_context; };
	extern GuDisplayListInternal *gu_list;
	extern int ge_list_executed[2];
	int __real_sceGeListUpdateStallAddr(int qid, void *stall);
	int __wrap_sceGeListUpdateStallAddr(int qid, void *stall);
}

// The display list is written through the cache. sceGuStart hands out the
// uncached mirror of the list, so every command word used to be a separate
// uncached write to RAM; on a PSP whose memory is slow that made drawing the
// world 10x slower. Now the list stays cached and the new part is written
// back to RAM just before the GE is allowed to read it (every stall address
// update, including the ones inside sceGu).
static uint32_t listBegin, listEndAddr;	// the frame list, cached addresses
static uint32_t wbFrom;	// written back up to here
static bool listCached;

static inline uint32_t cachedAddr(const void *p) { return (uint32_t)(uintptr_t)p & ~0x40000000u; }

// sceGuClear writes clear vertices into the command list AFTER sceGuGetMemory moves gu_list->current;
// rewind wbFrom to pre so the next GE stall/finish linearly flushes those clear vertices to RAM.
static inline void
guClearTracked(int flags)
{
	uint32_t pre = cachedAddr(gu_list->current);
	sceGuClear(flags);
	if(listCached && pre < wbFrom)
		wbFrom = pre;
}

extern "C" int
__wrap_sceGeListUpdateStallAddr(int qid, void *stall)
{
	uint32_t to = cachedAddr(stall);
	if(listCached && to > listBegin && to <= listEndAddr){
		uint32_t from = wbFrom;
		if(from < listBegin || from > to) from = listBegin;
		from &= ~63u;
		if(to > from)
			sceKernelDcacheWritebackRange((void*)from, to - from);
		wbFrom = to;
	}
	return __real_sceGeListUpdateStallAddr(qid, stall);
}

namespace rw {
namespace psp {

#define BUF_WIDTH 512
#define SCR_WIDTH 480
#define SCR_HEIGHT 272
#ifdef PSP_LITE
#define LIST_SIZE (640*1024)	// PSP-1000: short draw distance, fewer draws
#else
#define LIST_SIZE (640*1024)	// peak measured ~204 KB; keeps >3x headroom while freeing 896 KB BSS
#endif

static uint32 __attribute__((aligned(64))) displayList[LIST_SIZE/4];
static int32 curDepthBias;
extern int32 worldDepthBias, decalDepthBias;
static void bakeFrameStart(void);
extern uint32 bakeEpoch;
void overlayDiscard(void);
int32 fxTest;

// right after sceGuStart(GU_DIRECT, displayList): write the list through the cache
static void
cacheTheList(void)
{
	gu_list->start = (unsigned int*)cachedAddr(gu_list->start);
	gu_list->current = (unsigned int*)cachedAddr(gu_list->current);
	listBegin = cachedAddr(displayList);
	listEndAddr = listBegin + LIST_SIZE;
	wbFrom = cachedAddr(gu_list->current);
	listCached = true;
}

static bool frameOpen;
static bool geInitialised;
// Triple buffering: the CPU never waits for the GE or for vblank at the end
// of a frame. The finished frame is flipped at the start of the next one
// (normally long done by then, the game logic runs in between).
#define FB_SIZE (BUF_WIDTH*SCR_HEIGHT*2)
static void *fbRel[3];		// VRAM relative colour buffers
static void *zbp;
static int32 drawIdx;		// buffer the GE draws into
static int32 dispIdx;		// buffer on screen (or queued for the next vblank)
static int32 pendingIdx = -1;	// finished frame waiting to be shown
static uint32 flipVcount;
uint32 frameCounter;
uint32 drawCalls;
uint32 vertsDrawn, geWaitUs, lastFrameVerts, lastFrameDraws;
uint32 frameStartUs;
float32 cpuFrameMs;
float32 cpuLogicMs;
float32 cpuVisMs;
float32 cpuRenderMs;
float32 gpuFrameMs;
uint32 lastFrameCpuUs;
uint32 lastFrameRenderUs;
uint32 lastFrameGeWaitUs;
PspGeStats geStats;
uint32 bakeRecTexSw, bakeRecTexUp;
static uint32 frameLogicUs, frameVisUs, frameGeWaitUs, frameVblankWaitUs;

void
frameTimingBegin(uint32 tStart)
{
	frameStartUs = tStart;
	frameLogicUs = 0;
	frameVisUs = 0;
	frameGeWaitUs = 0;
	frameVblankWaitUs = 0;
	geStats.vblankWaitUs = 0;
	geStats.frameListEndUs = 0;
}

void
frameRecordLogicUs(uint32 us)
{
	frameLogicUs = us;
}

void
frameRecordVisUs(uint32 us)
{
	frameVisUs = us;
}
static bool listFull;
// past this the 3D draws are dropped, so the display list can never
// overflow (64 KB stay free for the state commands and the frame end)
static unsigned int *listLimit;
uint32 listPeakBytes;	// most display list used in a frame (log)
uint32 listDroppedDraws;

RGBA im3dMaterialColor = { 255, 255, 255, 255 };
SurfaceProperties im3dSurfaceProps = { 1.0f, 1.0f, 1.0f };
static uint32 waterWaveGlow;
static PspDynPointLight dynPtLights[2];
static int32 numDynPtLights;

void
setDynamicPointLights(const PspDynPointLight *lights, int32 count)
{
	if(count < 0) count = 0;
	if(count > 2) count = 2;
	if(count > 0 && lights != nil)
		memcpy(dynPtLights, lights, (size_t)count * sizeof(PspDynPointLight));
	numDynPtLights = count;
}

static inline uint32 rgbaToGE(const RGBA &c) { return c.red | c.green<<8 | c.blue<<16 | (uint32)c.alpha<<24; }

static uint8 clampByte(float f) { if(f <= 0.0f) return 0; if(f >= 1.0f) return 255; return (uint8)(f*255.0f + 0.5f); }

//
// Render state
//

struct RwStateCache {
	Raster *raster;
	uint32 addressU, addressV;
	uint32 filter;
	bool32 vertexAlpha;
	bool32 textureAlpha;
	bool32 textureCutout;
	uint32 alphaFunc;
	uint32 alphaRef;
	uint32 srcblend, destblend;
	bool32 ztest, zwrite;
	uint32 cullmode;
	bool32 fogEnable;
	uint32 fogColor;
	float32 fogStart, fogEnd;
	bool32 gsalpha;
	uint32 gsalpharef;
};
static RwStateCache rs;
// something in rs changed since the last flushRenderState (most draws in a
// row change nothing: the flush is skipped then)
static bool rsDirty = true;	// texture part
static bool rsStateDirty = true;	// blending, alpha test, depth, cull

// what we last sent to the GE
struct GeState {
	int32 texEnable;
	Raster *texRaster;
	uint32 texMode, texFormat;
	uint32 *clutPtr;
	int32 clutBlocks;
	int32 texFilter, texWrapU, texWrapV;
	int32 blend;
	int32 blendSrc, blendDst;
	uint32 fixA, fixB;
	int32 alphaTest, alphaFunc, alphaRef;
	int32 depthTest, depthFunc, depthMask;
	int32 cull, frontFace;
	int32 fog;
	float32 fogStart, fogEnd;
	uint32 fogColor;
	int32 lighting;
};
static GeState ge;
static bool geStateValid;
static bool worldMatValid;
static uint32 lastWorldMat[12];
static void flushIm2DBatch(void);
// Forget everything we sent: the next draw sends all of it again. (Only
// clearing geStateValid wasn't enough: blend factors, alpha test values and
// fog were still compared with old values, so after the motion blur or a HUD
// replay changed them behind our back, the light glows (coronas) were drawn
// with the blur's blend factors: black squares around car lights, street
// lights and the sun.)
static inline void
invalidateGeState(void)
{
	geStateValid = 0;
	worldMatValid = false;
	memset(&ge, 0xFF, sizeof(ge));
	ge.clutPtr = nil;
	ge.clutBlocks = 0;
	// (not NaN for the floats: built with -ffast-math, NaN compares can't be trusted)
	ge.fogStart = ge.fogEnd = -1.0e30f;
}


// matrices
static ScePspFMatrix4 camView, camProj;
static float32 camNearZ = 1.0f;
uint32 camSerial;

// for the CPU clipping of triangles the GE would drop (psppipe.cpp): the
// camera-relative view matrix, projection scales and near plane
void
getClipCamera(float32 *view16, float32 *projX, float32 *projY, float32 *nearZ)
{
	memcpy(view16, &camView, 16*sizeof(float32));
	*projX = camProj.x.x;
	*projY = camProj.y.y;
	*nearZ = camNearZ;
}
static int32 matrixMode;	// 0 = 3D camera, 1 = 2D identity
static ScePspFMatrix4 identityMat;

static int32 viewportX, viewportY, viewportW, viewportH;

static inline void
convMatrix(ScePspFMatrix4 *out, const Matrix *m)
{
	out->x.x = m->right.x; out->x.y = m->right.y; out->x.z = m->right.z; out->x.w = 0.0f;
	out->y.x = m->up.x;    out->y.y = m->up.y;    out->y.z = m->up.z;    out->y.w = 0.0f;
	out->z.x = m->at.x;    out->z.y = m->at.y;    out->z.z = m->at.z;    out->z.w = 0.0f;
	out->w.x = m->pos.x;   out->w.y = m->pos.y;   out->w.z = m->pos.z;   out->w.w = 1.0f;
}

// Waiting for the GE to finish. The time the wait started is visible to the
// freeze watchdog: a GE that hangs on a broken display list would otherwise
// freeze the game for good (the sound threads keep playing).
volatile uint32 geSyncStart;	// 0: not waiting
static void
geSync(void)
{
	uint32 t = sceKernelGetSystemTimeLow();
	geSyncStart = t ? t : 1;
	sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
	geSyncStart = 0;
}

// watchdog thread: the GE has been busy for seconds, cancel what it's doing
void
geRecover(void)
{
	PspGeBreakParam bp;
	memset(&bp, 0, sizeof(bp));
	sceGeBreak(1, &bp);	// cancel the queued lists; the waiting sync returns
}

// Memory the GE may still read (vertex/index buffers, textures, palettes)
// is only given back once the GE is done with the frames that used it:
// freeing it while the previous frame was still being drawn let new data
// (another model streaming in) appear as garbage polygons or wrong
// textures for a frame. Freed after the GE sync at the start of the next
// frame, or at once (after a sync) when an allocation fails.
#define GEFREE_MAX 4096
static void *geFreeList[GEFREE_MAX];
static int32 geFreeCount;
uint32 geFreedBytesPending;

static void
geFlushFrees(void)
{
	for(int32 i = 0; i < geFreeCount; i++)
		rwFree(geFreeList[i]);
	geFreeCount = 0;
}

// rwmem: a pointer from rwMalloc (not an aligned one)
void
geDeferFree(void *rwmem)
{
	if(rwmem == nil)
		return;
	if(!geInitialised){
		rwFree(rwmem);
		return;
	}
	if(geFreeCount == GEFREE_MAX){
		if(!frameOpen){
			geSync();
			geFlushFrees();
		}else{
			// Never call geSync(GU_SYNC_FINISH) while frameOpen is true (active list is stalled!)
			rwFree(rwmem);
			return;
		}
	}
	geFreeList[geFreeCount++] = rwmem;
}

// an allocation failed: wait for the GE and free everything waiting
bool32
geFlushFreesNow(void)
{
	if(geFreeCount == 0 || frameOpen)
		return 0;
	geSync();
	geFlushFrees();
	return 1;
}

bool32
isFrameOpen(void)
{
	return frameOpen ? 1 : 0;
}

bool32
geFreeListNearFull(void)
{
	return geFreeCount >= GEFREE_MAX - 256 ? 1 : 0;
}

static void
presentPending(void)
{
	if(pendingIdx < 0)
		return;
	{
		uint32 tPreSync = sceKernelGetSystemTimeLow();
		geSync();
		uint32 tPostSync = sceKernelGetSystemTimeLow();
		uint32 waitUs = tPostSync - tPreSync;
		geWaitUs += waitUs;
		frameGeWaitUs += waitUs;
	}
	geFlushFrees();	// every list sent so far is done
	// the buffer we'll draw into next may still be scanned out if the
	// previous flip hasn't happened yet
	if(sceDisplayGetVcount() == flipVcount){
		uint32 tPreVbl = sceKernelGetSystemTimeLow();
		sceDisplayWaitVblankStart();
		frameVblankWaitUs += sceKernelGetSystemTimeLow() - tPreVbl;
	}
	sceDisplaySetFrameBuf((void*)((uintptr)sceGeEdramGetAddr() + (uintptr)fbRel[pendingIdx]),
		BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_565, PSP_DISPLAY_SETBUF_NEXTFRAME);
	flipVcount = sceDisplayGetVcount();
	int32 freeIdx = 3 - pendingIdx - dispIdx;
	dispIdx = pendingIdx;
	drawIdx = freeIdx;
	pendingIdx = -1;
}

// Like sceGuDrawArray but without a kernel call per draw:
// the GE stall address is only advanced every few draws.
static unsigned int *stallSent;
static int32 drawsSinceStall;

static void
kickGE(void)
{
	unsigned int *cur = gu_list->current;
	if(cur == stallSent)
		return;
	sceGeListUpdateStallAddr(ge_list_executed[0], cur);
	stallSent = cur;
	drawsSinceStall = 0;
}

void
drawArray(int32 prim, int32 vtype, int32 count, const void *indices, const void *vertices)
{
	unsigned int *p = gu_list->current;
	if(p >= listLimit){
		listFull = true;
		listDroppedDraws++;
		return;
	}
	if(vtype)
		*p++ = (18 << 24) | (vtype & 0xffffff);
	if(indices){
		*p++ = (16 << 24) | (((uintptr)indices >> 8) & 0xf0000);
		*p++ = (2 << 24) | ((uintptr)indices & 0xffffff);
	}
	if(vertices){
		*p++ = (16 << 24) | (((uintptr)vertices >> 8) & 0xf0000);
		*p++ = (1 << 24) | ((uintptr)vertices & 0xffffff);
	}
	*p++ = (4 << 24) | (prim << 16) | count;
	gu_list->current = p;
	vertsDrawn += count;
	{
		uint32 tris = 0;
		if(prim == GU_TRIANGLES) tris = (uint32)count / 3u;
		else if((prim == GU_TRIANGLE_STRIP || prim == GU_TRIANGLE_FAN) && count >= 3) tris = (uint32)(count - 2);
		else if(prim == GU_SPRITES) tris = (uint32)count;
		geStats.draws++;
		geStats.verts += (uint32)count;
		geStats.tris += tris;
	}
	if(++drawsSinceStall >= 32)
		kickGE();
}

void
ensureFrame(void)
{
	if(frameOpen)
		return;
	presentPending();
	if(geFreeCount){	// (no frame was pending)
		uint32 tPreSync = sceKernelGetSystemTimeLow();
		geSync();
		uint32 waitUs = sceKernelGetSystemTimeLow() - tPreSync;
		geWaitUs += waitUs;
		frameGeWaitUs += waitUs;
		geFlushFrees();
	}
	sceGuStart(GU_DIRECT, displayList);
	cacheTheList();
	// (the list may be addressed through the uncached mirror: start from
	// where sceGu writes, not from displayList)
	listLimit = gu_list->current + (LIST_SIZE - 64*1024)/4;
	sceGuDrawBufferList(GU_PSM_5650, fbRel[drawIdx], BUF_WIDTH);
	stallSent = gu_list->current;
	drawsSinceStall = 0;
	frameOpen = true;
	listFull = false;
	bakeFrameStart();
	lastFrameDraws = drawCalls;
	lastFrameVerts = vertsDrawn;
	drawCalls = 0;
	vertsDrawn = 0;
	instanceUsedUs = 0;
	// GE keeps its registers between lists, but our cache may be stale
	// if anything else touched the GE, so just resend everything at frame start
	invalidateGeState();
	invalidateLightingCache();
}

void*
allocFrameMemory(uint32 size)
{
	ensureFrame();
	if(listFull)
		return nil;
	uint32 alignedWords = (size + 3u) >> 2;
	uint32 totalBytes = 8u + (alignedWords << 2);
	// keep some space for the commands that end the frame
	if((uint32)sceGuCheckList() + totalBytes + 64u*1024u > LIST_SIZE){
		listFull = true;
		return nil;
	}
	// Emit BASE+JUMP directly into gu_list->current without triggering sceGeListUpdateStallAddr;
	// kickGE() flushes all allocated data and advances the stall address linearly in batches.
	unsigned int *p = gu_list->current;
	unsigned int *next = p + 2 + alignedWords;
	uint32 nextAddr = (uint32)(uintptr_t)next;
	p[0] = (16u << 24) | ((nextAddr >> 8) & 0xf0000u);
	p[1] = (8u << 24) | (nextAddr & 0xffffffu);
	gu_list->current = next;
	return p + 2;
}

static bool
haveListSpace(void)
{
	ensureFrame();
	if(listFull)
		return false;
	if((uint32)sceGuCheckList() + 64*1024 > LIST_SIZE){
		listFull = true;
		return false;
	}
	return true;
}

static void
set3DMatrices(void)
{
	if(matrixMode != 0){
		sceGuSetMatrix(GU_PROJECTION, &camProj);
		sceGuSetMatrix(GU_VIEW, &camView);
		matrixMode = 0;
	}
}

static void
set2DMatrices(void)
{
	if(matrixMode != 1){
		sceGuSetMatrix(GU_PROJECTION, &identityMat);
		sceGuSetMatrix(GU_VIEW, &identityMat);
		sceGuSetMatrix(GU_MODEL, &identityMat);
		worldMatValid = false;
		matrixMode = 1;
	}
}

// 3x4 matrix straight into the display list (what sceGuSetMatrix(GU_MODEL)
// and sceGuBoneMatrix do, without the per-float function calls)
static inline uint32
geFloat(float32 f)
{
	union { float32 f; uint32 i; } u;
	u.f = f;
	return u.i >> 8;
}

static inline unsigned int*
writeMatrix43(unsigned int *p, uint32 dataCmd, const Matrix *m)
{
	*p++ = dataCmd | geFloat(m->right.x);
	*p++ = dataCmd | geFloat(m->right.y);
	*p++ = dataCmd | geFloat(m->right.z);
	*p++ = dataCmd | geFloat(m->up.x);
	*p++ = dataCmd | geFloat(m->up.y);
	*p++ = dataCmd | geFloat(m->up.z);
	*p++ = dataCmd | geFloat(m->at.x);
	*p++ = dataCmd | geFloat(m->at.y);
	*p++ = dataCmd | geFloat(m->at.z);
	*p++ = dataCmd | geFloat(m->pos.x);
	*p++ = dataCmd | geFloat(m->pos.y);
	*p++ = dataCmd | geFloat(m->pos.z);
	return p;
}

// Camera relative rendering: the GE keeps matrices as 24 bit floats (16 bit
// mantissa), so world positions ~1000 m away from the origin only have
// 1.5-3 cm steps. Characters (bones in world space) jiggled, the camera
// shook and markers wobbled. The camera position is taken out on the CPU
// in full float precision instead: the view matrix has no translation and
// every world matrix is relative to the camera.
V3d camWorldPos;

void
setWorldMatrixCameraSpace(const Matrix *mat)
{
	flushIm2DBatch();
	ensureFrame();
	set3DMatrices();
	uint32 w[12];
	w[0]  = geFloat(mat->right.x); w[1]  = geFloat(mat->right.y); w[2]  = geFloat(mat->right.z);
	w[3]  = geFloat(mat->up.x);    w[4]  = geFloat(mat->up.y);    w[5]  = geFloat(mat->up.z);
	w[6]  = geFloat(mat->at.x);    w[7]  = geFloat(mat->at.y);    w[8]  = geFloat(mat->at.z);
	w[9]  = geFloat(mat->pos.x);   w[10] = geFloat(mat->pos.y);   w[11] = geFloat(mat->pos.z);
	if(worldMatValid && memcmp(w, lastWorldMat, sizeof(w)) == 0)
		return;
	unsigned int *p = gu_list->current;
	if(p >= listLimit)
		return;
	*p++ = 0x3a << 24;	// WORLD_MATRIX_NUMBER 0
	const uint32 cmd = 0x3b << 24;
	for(int32 i = 0; i < 12; i++)
		*p++ = cmd | w[i];
	gu_list->current = p;
	memcpy(lastWorldMat, w, sizeof(w));
	worldMatValid = true;
}

void
setWorldMatrix(Matrix *mat)
{
	Matrix m;
	m.right = mat->right;
	m.up = mat->up;
	m.at = mat->at;
	m.pos.x = mat->pos.x - camWorldPos.x;
	m.pos.y = mat->pos.y - camWorldPos.y;
	m.pos.z = mat->pos.z - camWorldPos.z;
	setWorldMatrixCameraSpace(&m);
}

void
setBoneMatrix(int32 slot, const Matrix *mat)
{
	unsigned int *p = gu_list->current;
	if(p >= listLimit)
		return;
	*p++ = (0x2a << 24) | (slot*12);	// BONE_MATRIX_NUMBER
	p = writeMatrix43(p, 0x2b << 24, mat);
	gu_list->current = p;
}

static uint32 blendSrcMap[] = {
	GU_FIX,	// invalid
	GU_FIX,	// zero
	GU_FIX,	// one
	GU_FIX,	// src color (invalid for src)
	GU_FIX,	// inv src color (invalid for src)
	GU_SRC_ALPHA,
	GU_ONE_MINUS_SRC_ALPHA,
	GU_DST_ALPHA,
	GU_ONE_MINUS_DST_ALPHA,
	GU_DST_COLOR,
	GU_ONE_MINUS_DST_COLOR,
	GU_SRC_ALPHA,
};
static uint32 blendDstMap[] = {
	GU_FIX,
	GU_FIX,
	GU_FIX,
	GU_SRC_COLOR,
	GU_ONE_MINUS_SRC_COLOR,
	GU_SRC_ALPHA,
	GU_ONE_MINUS_SRC_ALPHA,
	GU_DST_ALPHA,
	GU_ONE_MINUS_DST_ALPHA,
	GU_FIX,	// dst color (invalid for dst)
	GU_FIX,
	GU_SRC_ALPHA,
};

static uint32
blendFix(uint32 rwblend)
{
	switch(rwblend){
	case BLENDZERO: return 0;
	case BLENDONE: return 0xFFFFFF;
	case BLENDSRCCOLOR: case BLENDINVSRCCOLOR:
	case BLENDDESTCOLOR: case BLENDINVDESTCOLOR:
		return 0xFFFFFF;
	}
	return 0;
}

static int32 alphaFuncMap[] = { GU_ALWAYS, GU_GEQUAL, GU_LESS };

static int32
filterMap(uint32 filter, bool mip)
{
	switch(filter){
	case Texture::NEAREST: return GU_NEAREST;
	case Texture::LINEAR: return GU_LINEAR;
	case Texture::MIPNEAREST: return mip ? GU_NEAREST_MIPMAP_NEAREST : GU_NEAREST;
	case Texture::MIPLINEAR: return mip ? GU_NEAREST_MIPMAP_LINEAR : GU_NEAREST;
	case Texture::LINEARMIPNEAREST: return mip ? GU_LINEAR_MIPMAP_NEAREST : GU_LINEAR;
	case Texture::LINEARMIPLINEAR: return mip ? GU_LINEAR_MIPMAP_LINEAR : GU_LINEAR;
	}
	return GU_LINEAR;
}

static inline uint32
log2Exp(uint32 v)
{
	uint32 e = 0;
	while((1u << e) < v) e++;
	return e;
}

// The texture commands straight into the display list: sceGuTexMode and
// sceGuTexImage each send a texture flush of their own (three per bind
// before), and every sceGu call costs a function call per word.
static void
bindRaster(Raster *raster)
{
	if(raster == nil || listFull)
		return;
	PspRaster *natras = GETPSPRASTEREXT(raster);
	if(natras == nil || natras->data == nil)
		return;
	if(gu_list->current + 36 >= listLimit){
		listFull = true;
		return;
	}
	int32 n = natras->numLevels;
	if(n < 1) n = 1;
	if(n > 8) n = 8;
	unsigned int *p = gu_list->current;
	uint32 tm = (uint32)(((n-1) << 16) | (natras->swizzled ? 1 : 0));
	uint32 tf = (uint32)natras->psm;
	if(!geStateValid || tm != ge.texMode){
		*p++ = (0xC2u << 24) | tm;	// TEX_MODE
		ge.texMode = tm;
	}
	if(!geStateValid || tf != ge.texFormat){
		*p++ = (0xC3u << 24) | tf;	// TEX_FORMAT
		ge.texFormat = tf;
	}
	if((natras->psm == PSM_T4 || natras->psm == PSM_T8) && natras->palette != nil){
		int32 blocks = natras->psm == PSM_T4 ? 2 : 32;
		if(natras->palette != ge.clutPtr || blocks != ge.clutBlocks){
			uint32 cbp = (uint32)(uintptr)natras->palette;
			*p++ = (0xC5u << 24) | GU_PSM_8888 | (0xFF << 8);		// CLUT_FORMAT
			*p++ = (0xB0u << 24) | (cbp & 0xFFFFFF);			// CLUT_BUF_PTR
			*p++ = (0xB1u << 24) | ((cbp >> 8) & 0xF0000);			// CLUT_BUF_WIDTH
			*p++ = (0xC4u << 24) | (uint32)blocks;				// CLUT_LOAD
			ge.clutPtr = natras->palette;
			ge.clutBlocks = blocks;
			geStats.texUp++;
			bakeRecTexUp++;
		}
	}
	for(int32 i = 0; i < n; i++){
		uint32 tbp = (uint32)(uintptr)(natras->data + natras->levelOffset[i]);
		*p++ = ((0xA0u + i) << 24) | (tbp & 0xFFFFFF);					// TEX_ADDR
		*p++ = ((0xA8u + i) << 24) | ((tbp >> 8) & 0xF0000) | natras->levelBufWidth[i];	// TEX_BUF_WIDTH
		*p++ = ((0xB8u + i) << 24) | (log2Exp(natras->levelHeight[i]) << 8) | log2Exp(natras->levelWidth[i]);	// TEX_SIZE
	}
	gu_list->current = p;
	*gu_list->current++ = 0xCBu << 24;	// TEX_FLUSH
	geStats.texSw++;
	bakeRecTexSw++;
}

void
evictRaster(Raster *raster)
{
	if(rs.raster == raster)
		flushIm2DBatch();
	if(rs.raster == raster){
		rs.raster = nil;
		rs.textureAlpha = 0;
		rs.textureCutout = 0;
		rsDirty = true;
		rsStateDirty = true;
	}
	if(ge.texRaster == raster)
		ge.texRaster = nil;
	if(raster){
		PspRaster *natras = GETPSPRASTEREXT(raster);
		if(natras->palette && ge.clutPtr == natras->palette){
			ge.clutPtr = nil;
			ge.clutBlocks = 0;
		}
	}
	// Invalidate recorded HUD overlay and baked building lists so neither
	// replays a freed TEX_ADDR / CLUT_ADDR pointer to the hardware GE.
	overlayDiscard();
	bakeEpoch++;
}

// Bring GE state in line with the RW state
void
flushRenderState(void)
{
	ensureFrame();
	if(!rsDirty && !rsStateDirty && geStateValid)
		return;
	bool force = !geStateValid;
	bool doTex = rsDirty || force, doState = rsStateDirty || force;
	rsDirty = false;
	rsStateDirty = false;

	if(doTex){
	// texture
		Raster *ras = rs.raster;
		PspRaster *natras = ras ? GETPSPRASTEREXT(ras) : nil;
		if(natras && natras->data == nil)
			natras = nil, ras = nil;
		int32 texEnable = ras != nil;
		if(force || texEnable != ge.texEnable){
			if(texEnable) sceGuEnable(GU_TEXTURE_2D);
			else sceGuDisable(GU_TEXTURE_2D);
			ge.texEnable = texEnable;
		}
		if(texEnable){
			if(force || ras != ge.texRaster){
				bindRaster(ras);
				ge.texRaster = ras;
			}
			bool mip = natras->numLevels > 1;
			int32 fMin = mip ? (rs.filter == Texture::NEAREST ? GU_NEAREST_MIPMAP_NEAREST : GU_LINEAR_MIPMAP_LINEAR) : filterMap(rs.filter, false);
			int32 fMag = (rs.filter == Texture::NEAREST || rs.filter == Texture::MIPNEAREST || rs.filter == Texture::MIPLINEAR) ? GU_NEAREST : GU_LINEAR;
			int32 fKey = fMin | (fMag << 8);
			if(force || fKey != ge.texFilter){
				sceGuTexFilter(fMin, fMag);
				ge.texFilter = fKey;
			}
			int32 wu = rs.addressU == Texture::CLAMP || rs.addressU == Texture::BORDER ? GU_CLAMP : GU_REPEAT;
			int32 wv = rs.addressV == Texture::CLAMP || rs.addressV == Texture::BORDER ? GU_CLAMP : GU_REPEAT;
			if(force || wu != ge.texWrapU || wv != ge.texWrapV){
				sceGuTexWrap(wu, wv);
				ge.texWrapU = wu;
				ge.texWrapV = wv;
			}
		}

	}
	if(doState){
	// blending & alpha test:
	// - Opaque non-cutout geometry (!vertexAlpha && !textureAlpha): both GU_BLEND
	//   and GU_ALPHA_TEST stay strictly OFF for full 1-pixel/clock GE fillrate.
	// - Strictly 1-bit alpha-test cutout (!vertexAlpha && textureAlpha && textureCutout,
	//   normal SRCALPHA/INVSRCALPHA blend, alphaTest >= 3): keep GU_ALPHA_TEST ON
	//   and turn GU_BLEND OFF so passing pixels (alpha >= 253) skip eDRAM RMW blending.
		int32 needsAlpha = rs.vertexAlpha || rs.textureAlpha;
		int32 cutoutOnly = !rs.vertexAlpha && rs.textureAlpha && rs.textureCutout &&
			rs.alphaFunc == ALPHAGREATEREQUAL && rs.alphaRef >= 3 &&
			rs.srcblend == BLENDSRCALPHA && rs.destblend == BLENDINVSRCALPHA;
		int32 blend = (needsAlpha && !cutoutOnly) || (waterWaveGlow != 0);
		if(force || blend != ge.blend){
			if(blend) sceGuEnable(GU_BLEND);
			else sceGuDisable(GU_BLEND);
			ge.blend = blend;
		}
		if(blend){
			int32 src = waterWaveGlow ? GU_FIX : blendSrcMap[rs.srcblend];
			int32 dst = waterWaveGlow ? GU_FIX : blendDstMap[rs.destblend];
			uint32 fixA = waterWaveGlow ? waterWaveGlow : blendFix(rs.srcblend);
			uint32 fixB = waterWaveGlow ? 0xFFFFFFu : blendFix(rs.destblend);
			if(force || src != ge.blendSrc || dst != ge.blendDst || fixA != ge.fixA || fixB != ge.fixB){
				sceGuBlendFunc(GU_ADD, src, dst, fixA, fixB);
				ge.blendSrc = src;
				ge.blendDst = dst;
				ge.fixA = fixA;
				ge.fixB = fixB;
			}
		}

		// alpha test: strictly OFF for opaque geometry (!needsAlpha)
		int32 at = needsAlpha && rs.alphaFunc != ALPHAALWAYS;
		if(force || at != ge.alphaTest){
			if(at) sceGuEnable(GU_ALPHA_TEST);
			else sceGuDisable(GU_ALPHA_TEST);
			ge.alphaTest = at;
		}
		if(at){
			int32 func = alphaFuncMap[rs.alphaFunc];
			int32 ref = rs.alphaRef;
			if(force || func != ge.alphaFunc || ref != ge.alphaRef){
				sceGuAlphaFunc(func, ref, 0xFF);
				ge.alphaFunc = func;
				ge.alphaRef = ref;
			}
		}

		// depth
		int32 depthTest = rs.ztest || rs.zwrite;
		int32 depthFunc = rs.ztest ? GU_GEQUAL : GU_ALWAYS;
		int32 depthMask = rs.zwrite ? 0 : 1;	// 1 disables writes
		if(force || depthTest != ge.depthTest){
			if(depthTest) sceGuEnable(GU_DEPTH_TEST);
			else sceGuDisable(GU_DEPTH_TEST);
			ge.depthTest = depthTest;
		}
		if(force || depthFunc != ge.depthFunc){
			sceGuDepthFunc(depthFunc);
			ge.depthFunc = depthFunc;
		}
		if(force || depthMask != ge.depthMask){
			sceGuDepthMask(depthMask);
			ge.depthMask = depthMask;
		}

		// culling
		int32 cull = rs.cullmode != CULLNONE;
		if(force || cull != ge.cull){
			if(cull) sceGuEnable(GU_CULL_FACE);
			else sceGuDisable(GU_CULL_FACE);
			ge.cull = cull;
		}
		if(cull){
			// (sceGuFrontFace(GU_CCW) is the GE's start-up state, and the one
			// that keeps the front faces of RW geometry: GU_CW here used to
			// cull the wrong side whenever it actually got sent)
			int32 ff = rs.cullmode == CULLBACK ? GU_CCW : GU_CW;
			if(force || ff != ge.frontFace){
				sceGuFrontFace(ff);
				ge.frontFace = ff;
			}
		}

	}
	geStateValid = true;
}

static void
setFogState(bool32 enable)
{
	// fog only makes sense for transformed geometry
	int32 fog = enable && rs.fogEnable && rs.fogEnd > rs.fogStart;
	if(!geStateValid || fog != ge.fog){
		if(fog) sceGuEnable(GU_FOG);
		else sceGuDisable(GU_FOG);
		ge.fog = fog;
	}
	if(fog && (rs.fogStart != ge.fogStart || rs.fogEnd != ge.fogEnd || rs.fogColor != ge.fogColor)){
		// GE fog = (viewZ + fog1) * fog2, our view z is positive into the screen
		sceGuSendCommandi(0xCF, rs.fogColor & 0xFFFFFF);	// FOG_COLOR
		sceGuSendCommandf(0xCD, -rs.fogEnd);			// FOG1
		sceGuSendCommandf(0xCE, -1.0f/(rs.fogEnd - rs.fogStart));	// FOG2
		ge.fogStart = rs.fogStart;
		ge.fogEnd = rs.fogEnd;
		ge.fogColor = rs.fogColor;
	}
}

void
setLighting(int32 on)
{
	if(!geStateValid || on != ge.lighting){
		if(on) sceGuEnable(GU_LIGHTING);
		else sceGuDisable(GU_LIGHTING);
		ge.lighting = on;
	}
}

void
setRasterForDraw(Raster *raster)
{
	if(raster != rs.raster){
		flushIm2DBatch();
		rs.raster = raster;
		rsDirty = true;
		bool32 alpha = 0;
		bool32 cutout = 0;
		if(raster){
			PspRaster *natras = GETPSPRASTEREXT(raster);
			alpha = natras->hasAlpha;
			cutout = natras->cutoutAlpha;
		}
		if(alpha != rs.textureAlpha || cutout != rs.textureCutout)
			rsStateDirty = true;
		rs.textureAlpha = alpha;
		rs.textureCutout = cutout;
	}
}

void
setTexture(Texture *tex)
{
	if(tex == nil || tex->raster == nil){
		setRasterForDraw(nil);
		return;
	}
	Raster *ras = tex->raster;
	if(ras->platform != PLATFORM_PSP){
		setRasterForDraw(nil);
		return;
	}
	setRasterForDraw(ras);
	uint32 f = tex->getFilter(), u = tex->getAddressU(), v = tex->getAddressV();
	if(f != rs.filter || u != rs.addressU || v != rs.addressV){
		flushIm2DBatch();
		rs.filter = f;
		rs.addressU = u;
		rs.addressV = v;
		rsDirty = true;
	}
}

// diagnostics: what the next draw will use (the squares hunt)
void
describeDrawState(char *buf, int32 len)
{
	Raster *r = rs.raster;
	PspRaster *n = r ? GETPSPRASTEREXT(r) : nil;
	snprintf(buf, len, "raster %p plat %d data %p psm %d %dx%d lv %d swz %d texalpha %d | vtxalpha %d blend %d/%d atest %d ref %d ztest %d zwrite %d filter %d addr %d/%d fog %d cull %d | ge tex %d blend %d %d/%d fix %06x/%06x atest %d",
		(void*)r, r ? r->platform : -1, n ? (void*)n->data : nil, n ? n->psm : -1,
		n ? n->levelWidth[0] : 0, n ? n->levelHeight[0] : 0, n ? n->numLevels : 0, n ? n->swizzled : 0, (int)rs.textureAlpha,
		(int)rs.vertexAlpha, rs.srcblend, rs.destblend, rs.alphaFunc, rs.alphaRef, (int)rs.ztest, (int)rs.zwrite,
		rs.filter, rs.addressU, rs.addressV, (int)rs.fogEnable, rs.cullmode,
		ge.texEnable, ge.blend, ge.blendSrc, ge.blendDst, ge.fixA, ge.fixB, ge.alphaTest);
}

bool32
getAlphaBlend(void)
{
	return rs.vertexAlpha || rs.textureAlpha;
}

static void *getRenderState(int32 state);
static void
setRenderState(int32 state, void *pvalue)
{
	uint32 value = (uint32)(uintptr)pvalue;
	if(state != TEXTURERASTER){
		// most calls set what is already set (every mesh sets vertex alpha)
		if(getRenderState(state) == pvalue)
			return;
		flushIm2DBatch();
		if(state == TEXTUREADDRESS || state == TEXTUREADDRESSU || state == TEXTUREADDRESSV || state == TEXTUREFILTER)
			rsDirty = true;
		else
			rsStateDirty = true;
	}
	switch(state){
	case TEXTURERASTER:
		setRasterForDraw((Raster*)pvalue);
		break;
	case TEXTUREADDRESS:
		rs.addressU = rs.addressV = value;
		break;
	case TEXTUREADDRESSU:
		rs.addressU = value;
		break;
	case TEXTUREADDRESSV:
		rs.addressV = value;
		break;
	case TEXTUREFILTER:
		rs.filter = value;
		break;
	case VERTEXALPHA:
		rs.vertexAlpha = value;
		break;
	case SRCBLEND:
		if(value < nelem(blendSrcMap)) rs.srcblend = value;
		break;
	case DESTBLEND:
		if(value < nelem(blendDstMap)) rs.destblend = value;
		break;
	case ZTESTENABLE:
		rs.ztest = value;
		break;
	case ZWRITEENABLE:
		rs.zwrite = value;
		break;
	case FOGENABLE:
		rs.fogEnable = value;
		break;
	case FOGCOLOR:
		rs.fogColor = value;
		break;
	case CULLMODE:
		rs.cullmode = value;
		break;
	case ALPHATESTFUNC:
		if(value <= ALPHALESS) rs.alphaFunc = value;
		break;
	case ALPHATESTREF:
		rs.alphaRef = value;
		break;
	case GSALPHATEST:
		rs.gsalpha = value;
		break;
	case GSALPHATESTREF:
		rs.gsalpharef = value;
		break;
	default:
		break;
	}
}

static void*
getRenderState(int32 state)
{
	uint32 val;
	switch(state){
	case TEXTURERASTER:
		return rs.raster;
	case TEXTUREADDRESS:
		val = rs.addressU == rs.addressV ? rs.addressU : 0;
		break;
	case TEXTUREADDRESSU: val = rs.addressU; break;
	case TEXTUREADDRESSV: val = rs.addressV; break;
	case TEXTUREFILTER: val = rs.filter; break;
	case VERTEXALPHA: val = rs.vertexAlpha; break;
	case SRCBLEND: val = rs.srcblend; break;
	case DESTBLEND: val = rs.destblend; break;
	case ZTESTENABLE: val = rs.ztest; break;
	case ZWRITEENABLE: val = rs.zwrite; break;
	case FOGENABLE: val = rs.fogEnable; break;
	case FOGCOLOR: val = rs.fogColor; break;
	case CULLMODE: val = rs.cullmode; break;
	case ALPHATESTFUNC: val = rs.alphaFunc; break;
	case ALPHATESTREF: val = rs.alphaRef; break;
	case GSALPHATEST: val = rs.gsalpha; break;
	case GSALPHATESTREF: val = rs.gsalpharef; break;
	default: val = 0;
	}
	return (void*)(uintptr)val;
}

static void
resetRenderState(void)
{
	memset(&rs, 0, sizeof(rs));
	rsDirty = true;
	rsStateDirty = true;
	rs.alphaFunc = ALPHAGREATEREQUAL;
	rs.alphaRef = 10;
	rs.srcblend = BLENDSRCALPHA;
	rs.destblend = BLENDINVSRCALPHA;
	rs.ztest = 1;
	rs.zwrite = 1;
	rs.cullmode = CULLNONE;
	rs.filter = Texture::LINEAR;
	rs.addressU = rs.addressV = Texture::WRAP;
	rs.fogColor = 0xFFFFFFFF;
	rs.gsalpharef = 128;
	invalidateGeState();
	invalidateLightingCache();
}

//
// Lighting
//

static RGBAf ambientLight;
static int32 numGeLights;

// what was last sent for lights / material, to skip redundant GE commands
struct GeLightCache {
	int32 n;		// -1 = invalid
	int32 type[4];
	float32 v[4][3];
	uint32 col[4];
	float32 att[4];
};
static GeLightCache lightCache = { -1 };
static uint32 matCache[6];
static bool matCacheValid;

void
invalidateLightingCache(void)
{
	lightCache.n = -1;
	matCacheValid = false;
}

//
// Baked models. Most of a frame's CPU time on the PSP went into turning
// every mesh of every building into GE commands again, the same commands
// each frame: material, texture, blending, draw (a few dozen cache misses
// per mesh on the real hardware). A building's commands are now recorded
// the first time it's drawn and the next frames just CALL the copy, after
// the world matrix and the lights.
// The copy is only valid in the same context (lighting, blend modes, depth
// bias...): a key of those goes with it. The pool is emptied when it's full
// (at the start of a frame, once the GE is done) and the models record
// themselves again.
//
int32 bakeEnabled = 1;
uint32 bakeEpoch = 1;
uint32 bakeStats[8];	// recorded, replayed, rejected, pool resets, atomics allowed, of those clipped
static uint32 *bakePool;
static uint32 bakePoolWords, bakeUsed;
static bool bakeFull;
static bool bakeRecTouchesLights;
#ifdef PSP_LITE
#define BAKE_POOL_BYTES (448*1024)
#else
#define BAKE_POOL_BYTES (640*1024)
#endif

static void
bakeFrameStart(void)
{
	if(bakePool == nil && bakeEnabled){
		bakePool = (uint32*)memalign(64, BAKE_POOL_BYTES);
		bakePoolWords = bakePool ? BAKE_POOL_BYTES/4 : 0;
		if(bakePool == nil)
			bakeEnabled = 0;
	}
	if(bakeFull){
		// the GE is done with the last frame (it was synced before)
		bakeUsed = 0;
		bakeFull = false;
		bakeEpoch++;
		bakeStats[3]++;
		geStats.bakeResets++;
	}
}

// everything a mesh draw may set, except the matrices, the lights and the
// fog distances (set outside the recorded commands)
void
invalidateBake(void)
{
	bakeEpoch++;
	geStats.bakeResets++;
}

static void
bakeForgetState(void)
{
	float32 fs = ge.fogStart, fe = ge.fogEnd;
	uint32 fc = ge.fogColor;
	memset(&ge, 0xFF, sizeof(ge));
	ge.clutPtr = nil;
	ge.clutBlocks = 0;
	ge.fogStart = fs; ge.fogEnd = fe; ge.fogColor = fc;
	rsDirty = true;
	rsStateDirty = true;
	matCacheValid = false;
	curDepthBias = -1;
}

uint32
bakeContextKey(int32 lit)
{
	// Quantize ambient RGB by 3 bits (>> 3, steps of 8/255) so pre-lit world
	// geometry receives authentic RenderWare +ambient illumination while keeping
	// the 640 KB baked building display-list pool at >99% hit rate.
	uint32 amb = lit ? ((clampByte(ambientLight.red)>>3) | (clampByte(ambientLight.green)>>3)<<8 | (clampByte(ambientLight.blue)>>3)<<16) : 0;
	uint32 k = (lit ? 1 : 0) | rs.srcblend<<1 | rs.destblend<<5 | rs.alphaFunc<<9 | (rs.ztest ? 1 : 0)<<11 |
		(rs.zwrite ? 1 : 0)<<12 | rs.cullmode<<13 | (rs.fogEnable ? 1 : 0)<<15 | (rs.alphaRef & 0xFF)<<16 |
		(worldDepthBias & 0xF)<<24 | (decalDepthBias & 0xF)<<28;
	return k ^ amb*0x9E3779B1u;
}

// start recording: returns where the commands start, nil when not possible
unsigned int*
bakeRecordStart(int32 lit)
{
	ensureFrame();
	if(!bakeEnabled || bakePool == nil || bakeFull || listFull)
		return nil;
	set3DMatrices();
	bakeForgetState();
	bakeRecTouchesLights = false;
	bakeRecTexSw = 0;
	bakeRecTexUp = 0;
	if(!lit)
		lightCache.n = -1;	// (an unlit mesh then switches the lights off itself)
	return gu_list->current;
}

uint32*
bakeRecordEnd(unsigned int *start, uint8 *touchesLights)
{
	unsigned int *end = gu_list->current;
	if(touchesLights)
		*touchesLights = 0;
	if(start == nil || listFull || end <= start)
		return nil;
	uint32 n = end - start;
	uint32 lo = (uintptr)listBegin & 0x0FFFFFFF, hi = lo + LIST_SIZE;
	bool touchedLights = bakeRecTouchesLights;
	for(uint32 i = 0; i < n; i++){
		uint32 c = start[i] >> 24;
		// no jumps, calls or list ends, no data in the frame's list
		if(c == 8 || c == 9 || c == 10 || c == 11 || c == 12 || c == 15){
			bakeStats[2]++;
			return nil;
		}
		if(c >= 0x18 && c <= 0x1B)
			touchedLights = true;	// GU_LIGHT0..3 enable/disable
		if(c == 16 && i+1 < n){
			uint32 c2 = start[i+1] >> 24;
			uint32 a = ((start[i] & 0xF0000) << 8) | (start[i+1] & 0xFFFFFF);
			if((c2 == 1 || c2 == 2) && a >= lo && a < hi){
				bakeStats[2]++;
				return nil;
			}
		}
	}
	if(bakeUsed + n + 1 > bakePoolWords){
		bakeFull = true;
		return nil;
	}
	uint32 *b = bakePool + bakeUsed;
	memcpy(b, start, n*4);
	b[n] = 11u << 24;	// RET
	sceKernelDcacheWritebackRange(b, (n+1)*4);
	bakeUsed += (n + 1 + 15) & ~15u;	// (64 byte steps, nothing else shares a cache line)
	bakeStats[0]++;
	if(touchesLights)
		*touchesLights = touchedLights ? 1 : 0;
	return b;
}

bool32
bakeReplay(uint32 *b, uint8 touchesLights)
{
	ensureFrame();
	if(listFull || gu_list->current + 8 >= listLimit)
		return 0;
	unsigned int *p = gu_list->current;
	uint32 a = (uintptr)b & 0x0FFFFFFF;
	*p++ = (16u << 24) | ((a >> 8) & 0xF0000);
	*p++ = (10u << 24) | (a & 0xFFFFFF);	// CALL
	gu_list->current = p;
	// the copy changed the GE state behind the caches
	bakeForgetState();
	if(touchesLights)
		lightCache.n = -1;
	bakeStats[1]++;
	if(++drawsSinceStall >= 32)
		kickGE();
	return 1;
}

static RGBAf staticWorldAmbient = { 0.5f, 0.5f, 0.5f, 1.0f };

void
setStaticWorldAmbient(float32 r, float32 g, float32 b)
{
	staticWorldAmbient.red = r;
	staticWorldAmbient.green = g;
	staticWorldAmbient.blue = b;
	staticWorldAmbient.alpha = 1.0f;
}

static bool32 vehSpecActive;
static uint32 vehSpecMatColor;
static int32 vehSpecLightCount;

int32
setupStaticAmbient(void)
{
	ensureFrame();
	if(vehSpecActive)
		setVehicleSpecular(0, 0.0f, 0);
	ambientLight = staticWorldAmbient;
	if(lightCache.n != 0){
		for(int32 i = 0; i < 4; i++)
			sceGuDisable(GU_LIGHT0+i);
		lightCache.n = 0;
		bakeRecTouchesLights = true;
	}
	numGeLights = 0;
	return 1;
}

// returns whether the geometry is lit
int32
setupLights(Atomic *atomic)
{
	WorldLights lightData;
	Light *directionals[8];
	Light *locals[8];
	lightData.directionals = directionals;
	lightData.numDirectionals = 8;
	lightData.locals = locals;
	lightData.numLocals = 8;

	ensureFrame();
	if(vehSpecActive)
		setVehicleSpecular(0, 0.0f, 0);
	int32 lit = 0;
	if(atomic == nil || (atomic->geometry->flags & Geometry::LIGHT)){
		if(atomic)
			((World*)engine->currentWorld)->enumerateLights(atomic, &lightData);
		else
			((World*)engine->currentWorld)->enumerateLights(&lightData);
		lit = 1;
	}else{
		lightData.numAmbients = 0;
		lightData.numDirectionals = 0;
		lightData.numLocals = 0;
	}

	if(!lit){
		numGeLights = 0;
		return 0;
	}

	ambientLight = lightData.numAmbients ? lightData.ambient : makeRGBAf(0.0f, 0.0f, 0.0f, 1.0f);

	// Fast path for ambient-only geometry when directional/point lights are already off
	if(lightData.numDirectionals == 0 && lightData.numLocals == 0 && lightCache.n == 0){
		numGeLights = 0;
		return 1;
	}

	GeLightCache lc;
	int32 n = 0;
	for(int32 i = 0; i < lightData.numDirectionals && n < 4; i++){
		Light *l = lightData.directionals[i];
		V3d *at = &l->getFrame()->getLTM()->at;
		// GE wants the direction towards the light
		lc.type[n] = GU_DIRECTIONAL;
		lc.v[n][0] = -at->x; lc.v[n][1] = -at->y; lc.v[n][2] = -at->z;
		lc.col[n] = clampByte(l->color.red) | clampByte(l->color.green)<<8 | clampByte(l->color.blue)<<16;
		lc.att[n] = 0.0f;
		n++;
	}
	for(int32 i = 0; i < lightData.numLocals && n < 4; i++){
		Light *l = lightData.locals[i];
		if(l->getType() != Light::POINT)
			continue;
		V3d *pos = &l->getFrame()->getLTM()->pos;
		lc.type[n] = GU_POINTLIGHT;
		lc.v[n][0] = pos->x - camWorldPos.x; lc.v[n][1] = pos->y - camWorldPos.y; lc.v[n][2] = pos->z - camWorldPos.z;
		lc.col[n] = clampByte(l->color.red) | clampByte(l->color.green)<<8 | clampByte(l->color.blue)<<16;
		// RW falls off linearly to zero at the radius, approximate it
		float r = l->radius > 0.0f ? l->radius : 1.0f;
		lc.att[n] = 1.5f / r;
		n++;
	}
	// Apply the <= 2 frame-stable dynamic point lights ONLY to dynamic/detailed meshes
	// (vehicles, peds, dynamic objects rendered with ActivateDirectional -> numDirectionals > 0),
	// never to static world road/building slabs (DeActivateDirectional -> numDirectionals == 0).
	if(lightData.numDirectionals > 0 && numDynPtLights > 0){
		for(int32 k = 0; k < numDynPtLights && n < 4; k++){
			const PspDynPointLight &pl = dynPtLights[k];
			lc.type[n] = GU_POINTLIGHT;
			lc.v[n][0] = pl.x - camWorldPos.x;
			lc.v[n][1] = pl.y - camWorldPos.y;
			lc.v[n][2] = pl.z - camWorldPos.z;
			lc.col[n] = pl.col;
			float32 r = pl.radius > 1.0f ? pl.radius : 1.0f;
			lc.att[n] = 1.5f / r;
			n++;
		}
	}
	lc.n = n;
	bool allSame = lightCache.n == n;
	for(int32 i = 0; i < n; i++){
		bool same = lightCache.n >= 0 && i < lightCache.n &&
			lightCache.type[i] == lc.type[i] && lightCache.col[i] == lc.col[i] &&
			lightCache.v[i][0] == lc.v[i][0] && lightCache.v[i][1] == lc.v[i][1] &&
			lightCache.v[i][2] == lc.v[i][2] && lightCache.att[i] == lc.att[i];
		if(same)
			continue;
		allSame = false;
		ScePspFVector3 v = { lc.v[i][0], lc.v[i][1], lc.v[i][2] };
		sceGuLight(i, lc.type[i], GU_DIFFUSE, &v);
		sceGuLightColor(i, GU_DIFFUSE, lc.col[i]);
		if(lc.type[i] == GU_POINTLIGHT)
			sceGuLightAtt(i, 1.0f, lc.att[i], 0.0f);
		else if(lightCache.n < 0 || i >= lightCache.n || lightCache.type[i] == GU_POINTLIGHT)
			sceGuLightAtt(i, 1.0f, 0.0f, 0.0f);
	}
	if(!allSame){
		for(int32 i = 0; i < 4; i++){
			bool was = lightCache.n >= 0 && i < lightCache.n;
			bool now = i < n;
			if(lightCache.n < 0 || was != now){
				if(now) sceGuEnable(GU_LIGHT0+i);
				else sceGuDisable(GU_LIGHT0+i);
			}
		}
		lightCache = lc;
	}
	numGeLights = n;
	return 1;
}

static inline uint32
scaleColor(const RGBA &c, float s, uint8 alpha)
{
	return clampByte(c.red/255.0f*s) | clampByte(c.green/255.0f*s)<<8 |
		clampByte(c.blue/255.0f*s)<<16 | (uint32)alpha<<24;
}

void
setVehicleSpecular(bool32 enable, float32 power, uint32 specMatColor)
{
	if(enable){
		int32 activeLights = numGeLights < lightCache.n ? numGeLights : lightCache.n;
		if(activeLights <= 0)
			return;
		if(activeLights > 4)
			activeLights = 4;
		for(int32 i = 0; i < activeLights; i++){
			ScePspFVector3 v = { lightCache.v[i][0], lightCache.v[i][1], lightCache.v[i][2] };
			uint32 c = lightCache.col[i];
			// Subtle crisp specular light derived from active directional/point light
			uint32 sr = (((c & 0xFFu) * 165u) >> 8);
			uint32 sg = ((((c >> 8) & 0xFFu) * 165u) >> 8);
			uint32 sb = ((((c >> 16) & 0xFFu) * 165u) >> 8);
			uint32 scol = sr | (sg << 8) | (sb << 16);
			sceGuLight(i, lightCache.type[i], GU_DIFFUSE_AND_SPECULAR, &v);
			sceGuLightColor(i, GU_SPECULAR, scol);
		}
		sceGuLightMode(GU_SEPARATE_SPECULAR_COLOR);
		sceGuSpecular(power);
		vehSpecActive = 1;
		vehSpecMatColor = specMatColor & 0xFFFFFFu;
		vehSpecLightCount = activeLights;
		matCacheValid = false;
	}else if(vehSpecActive){
		int32 restoreLights = vehSpecLightCount;
		if(restoreLights > lightCache.n) restoreLights = lightCache.n;
		if(restoreLights > 4) restoreLights = 4;
		for(int32 i = 0; i < restoreLights; i++){
			ScePspFVector3 v = { lightCache.v[i][0], lightCache.v[i][1], lightCache.v[i][2] };
			sceGuLight(i, lightCache.type[i], GU_DIFFUSE, &v);
			sceGuLightColor(i, GU_SPECULAR, 0);
		}
		sceGuLightMode(GU_SINGLE_COLOR);
		sceGuSpecular(0.0f);
		vehSpecActive = 0;
		vehSpecMatColor = 0;
		vehSpecLightCount = 0;
		matCacheValid = false;
	}
}

// RW lighting: col = clamp(prelight + amb*surfAmb + sum(diffuse)*surfDiff) * matColor
// which maps exactly onto GE lighting:
//   emissive + matAmbient*globalAmbient + sum(light*matDiffuse*NdotL)
void
setMaterialLighting(Atomic *atomic, uint32 geoflags, const RGBA &color,
	const SurfaceProperties &surfprops, bool32 prelit, bool32 lit)
{
	static RGBA white = { 255, 255, 255, 255 };
	const RGBA &mat = (geoflags & Geometry::MODULATE) ? color : white;
	uint32 matGE = rgbaToGE(mat);

	if(!lit){
		if(!prelit){
			// no vertex colour: GE uses the material ambient colour
			setLighting(0);
			if(!matCacheValid || matCache[0] != 1 || matCache[1] != matGE){
				sceGuColor(matGE);
				matCache[0] = 1;
				matCache[1] = matGE;
				matCacheValid = true;
			}
		}else if(matGE == 0xFFFFFFFF){
			setLighting(0);
		}else{
			// vertex colour * material colour
			setLighting(1);
			if(lightCache.n != 0){
				for(int32 i = 0; i < 4; i++)
					sceGuDisable(GU_LIGHT0+i);
				lightCache.n = 0;
				bakeRecTouchesLights = true;
			}
			numGeLights = 0;
			if(!matCacheValid || matCache[0] != 2 || matCache[1] != matGE){
				sceGuColorMaterial(GU_AMBIENT);
				sceGuAmbient(matGE);
				sceGuModelColor(0, matGE, 0, 0);
				matCache[0] = 2;
				matCache[1] = matGE;
				matCacheValid = true;
			}
		}
		return;
	}

	setLighting(1);
	// most meshes in a row have the same material colour, surface
	// properties and ambient light: skip the colour maths then
	static uint32 lastCol, lastPrelit;
	static float32 lastAmb, lastDiff, lastR, lastG, lastB;
	uint32 col = mat.red | mat.green<<8 | mat.blue<<16 | (uint32)mat.alpha<<24;
	if(matCacheValid && col == lastCol && (uint32)prelit == lastPrelit &&
	   surfprops.ambient == lastAmb && surfprops.diffuse == lastDiff &&
	   ambientLight.red == lastR && ambientLight.green == lastG && ambientLight.blue == lastB &&
	   matCache[0] == (prelit ? 3u : 4u))
		return;
	lastCol = col; lastPrelit = prelit;
	lastAmb = surfprops.ambient; lastDiff = surfprops.diffuse;
	lastR = ambientLight.red; lastG = ambientLight.green; lastB = ambientLight.blue;
	RGBA amb;
	amb.red = clampByte(ambientLight.red*surfprops.ambient);
	amb.green = clampByte(ambientLight.green*surfprops.ambient);
	amb.blue = clampByte(ambientLight.blue*surfprops.ambient);
	amb.alpha = 255;
	uint32 diff = scaleColor(mat, surfprops.diffuse, mat.alpha);
	if(prelit){
		// emissive = ambient light * material, vertex colour * material via ambient
		// x/255 for x <= 65025 without a division
#define DIV255(x) (((uint32)(x)*0x8081u) >> 23)
		uint32 emis = DIV255(mat.red*amb.red) | DIV255(mat.green*amb.green)<<8 | DIV255(mat.blue*amb.blue)<<16;
#undef DIV255
		uint32 specCol = vehSpecActive ? vehSpecMatColor : 0u;
		if(!matCacheValid || matCache[0] != 3 || matCache[1] != matGE || matCache[2] != emis || matCache[3] != diff || vehSpecActive){
			sceGuColorMaterial(GU_AMBIENT);
			sceGuAmbient(matGE);
			sceGuModelColor(emis, matGE, diff, specCol);
			matCache[0] = 3; matCache[1] = matGE; matCache[2] = emis; matCache[3] = diff;
			matCacheValid = !vehSpecActive;
		}
	}else{
		uint32 ambGE = rgbaToGE(amb);
		uint32 specCol = vehSpecActive ? vehSpecMatColor : 0u;
		if(!matCacheValid || matCache[0] != 4 || matCache[1] != matGE || matCache[2] != ambGE || matCache[3] != diff || vehSpecActive){
			sceGuColorMaterial(0);
			sceGuAmbient(ambGE);
			sceGuModelColor(0, matGE, diff, specCol);
			sceGuAmbientColor(matGE);
			matCache[0] = 4; matCache[1] = matGE; matCache[2] = ambGE; matCache[3] = diff;
			matCacheValid = !vehSpecActive;
		}
	}
}

//
// Camera
//

static void
beginUpdate(Camera *cam)
{
	flushIm2DBatch();
	ensureFrame();

	// View Matrix
	Matrix inv;
	Matrix::invert(&inv, cam->getFrame()->getLTM());
	float view[16], proj[16];
	view[0]  = -inv.right.x;
	view[1]  =  inv.right.y;
	view[2]  =  inv.right.z;
	view[3]  =  0.0f;
	view[4]  = -inv.up.x;
	view[5]  =  inv.up.y;
	view[6]  =  inv.up.z;
	view[7]  =  0.0f;
	view[8]  =  -inv.at.x;
	view[9]  =   inv.at.y;
	view[10] =  inv.at.z;
	view[11] =  0.0f;
	view[12] = -inv.pos.x;
	view[13] =  inv.pos.y;
	view[14] =  inv.pos.z;
	view[15] =  1.0f;
	memcpy(&cam->devView, view, sizeof(RawMatrix));

	// Projection Matrix
	float32 invwx = 1.0f/cam->viewWindow.x;
	float32 invwy = 1.0f/cam->viewWindow.y;
	float32 invz = 1.0f/(cam->farPlane-cam->nearPlane);

	proj[0] = invwx;
	proj[1] = 0.0f;
	proj[2] = 0.0f;
	proj[3] = 0.0f;

	proj[4] = 0.0f;
	proj[5] = invwy;
	proj[6] = 0.0f;
	proj[7] = 0.0f;

	proj[8] = cam->viewOffset.x*invwx;
	proj[9] = cam->viewOffset.y*invwy;
	proj[12] = -proj[8];
	proj[13] = -proj[9];
	if(cam->projection == Camera::PERSPECTIVE){
		proj[10] = (cam->farPlane+cam->nearPlane)*invz;
		proj[11] = 1.0f;

		proj[14] = -2.0f*cam->nearPlane*cam->farPlane*invz;
		proj[15] = 0.0f;
	}else{
		proj[10] = 2.0f*invz;
		proj[11] = 0.0f;

		proj[14] = -(cam->farPlane+cam->nearPlane)*invz;
		proj[15] = 1.0f;
	}
	memcpy(&cam->devProj, proj, sizeof(RawMatrix));

	memcpy(&camView, view, sizeof(camView));
	memcpy(&camProj, proj, sizeof(camProj));
	camNearZ = cam->nearPlane;
	camSerial++;
	// camera relative (see setWorldMatrix): no translation in the view
	camView.w.x = camView.w.y = camView.w.z = 0.0f;
	camWorldPos = cam->getFrame()->getLTM()->pos;
	lightCache.n = -1;	// point lights are camera relative too
	matrixMode = -1;
	set3DMatrices();

	rs.fogStart = cam->fogPlane;
	rs.fogEnd = (fogEndOverride > 0.0f && fogEndOverride < cam->farPlane) ? fogEndOverride : cam->farPlane;
	if(rs.fogStart >= rs.fogEnd - 10.0f)
		rs.fogStart = rs.fogEnd - 10.0f;

	// viewport / scissor for sub rasters
	Raster *fb = cam->frameBuffer;
	int32 x = 0, y = 0, w = SCR_WIDTH, h = SCR_HEIGHT;
	if(fb && fb != fb->parent){
		x = fb->offsetX;
		y = fb->offsetY;
		w = fb->width;
		h = fb->height;
	}
	if(x != viewportX || y != viewportY || w != viewportW || h != viewportH){
		sceGuOffset(2048 - (w/2) - x, 2048 - (h/2) - y);
		sceGuViewport(2048, 2048, w, h);
		sceGuScissor(x, y, x+w, y+h);
		viewportX = x; viewportY = y; viewportW = w; viewportH = h;
	}
}

static void
endUpdate(Camera *cam)
{
	flushIm2DBatch();
}

static void
clearCamera(Camera *cam, RGBA *col, uint32 mode)
{
	flushIm2DBatch();
	ensureFrame();
	int flags = 0;
	// Outdoor sky dome + horizon overwrite 100% of color pixels: skip the
	// redundant color buffer clear when skipColorClear is set. Also omit
	// GU_STENCIL_BUFFER_BIT on 16-bit GU_PSM_5650 (no stencil bits; setting
	// it forces an unnecessary color-buffer eDRAM write pass).
	if((mode & Camera::CLEARIMAGE) && !skipColorClear){
		sceGuClearColor(rgbaToGE(*col));
		flags |= GU_COLOR_BUFFER_BIT;
	}
	if(mode & Camera::CLEARZ){
		sceGuClearDepth(0);
		flags |= GU_DEPTH_BUFFER_BIT;
	}
	if(flags){
		// sceGuClear fills its vertices in after sceGuGetMemory moved the
		// stall address: without this they stayed in the CPU cache and the
		// GE cleared with whatever was in RAM, leaving strips of the colour
		// and depth buffers uncleared (black squares and rectangles on a
		// real PSP, PPSSPP has no cache)
		guClearTracked(flags | GU_FAST_CLEAR_BIT);
	}
}

static void
showRaster(Raster *raster, uint32 flags)
{
	flushIm2DBatch();
	ensureFrame();
	uint32 used = (uint32)sceGuCheckList();
	if(used > listPeakBytes)
		listPeakBytes = used;
	geStats.geListCap = LIST_SIZE;
	geStats.geListSum += used;
	if(used > geStats.geListPeak)
		geStats.geListPeak = used;
	geStats.vblankWaitUs = frameVblankWaitUs;
	uint32 tPreFinish = sceKernelGetSystemTimeLow();
	if(frameStartUs != 0){
		uint32 elapsedUs = tPreFinish - frameStartUs;
		uint32 excludedUs = frameGeWaitUs + frameVblankWaitUs;
		uint32 cpuUs = elapsedUs > excludedUs ? (elapsedUs - excludedUs) : 0u;
		uint32 lvUs = frameLogicUs + frameVisUs;
		uint32 renderUs = cpuUs > lvUs ? (cpuUs - lvUs) : 0u;
		lastFrameCpuUs = cpuUs;
		lastFrameRenderUs = renderUs;
		lastFrameGeWaitUs = frameGeWaitUs;
		if(elapsedUs < 500000u){
			float32 cpuMs = (float32)cpuUs * 0.001f;
			float32 logicMs = (float32)frameLogicUs * 0.001f;
			float32 visMs = (float32)frameVisUs * 0.001f;
			float32 renderMs = (float32)renderUs * 0.001f;
			float32 gpuWaitMs = (float32)frameGeWaitUs * 0.001f;
			if(cpuFrameMs <= 0.0f && gpuFrameMs <= 0.0f){
				cpuFrameMs = cpuMs;
				cpuLogicMs = logicMs;
				cpuVisMs = visMs;
				cpuRenderMs = renderMs;
				gpuFrameMs = gpuWaitMs;
			}else{
				cpuFrameMs += (cpuMs - cpuFrameMs) * 0.12f;
				cpuLogicMs += (logicMs - cpuLogicMs) * 0.12f;
				cpuVisMs += (visMs - cpuVisMs) * 0.12f;
				cpuRenderMs += (renderMs - cpuRenderMs) * 0.12f;
				gpuFrameMs += (gpuWaitMs - gpuFrameMs) * 0.12f;
			}
		}
		frameStartUs = 0;
	}
	frameVblankWaitUs = 0;
	frameGeWaitUs = 0;
	sceGuFinish();	// GE keeps working while the CPU starts the next frame
	geStats.frameListEndUs = sceKernelGetSystemTimeLow();
	frameOpen = false;
	pendingIdx = drawIdx;
	(void)flags;	// no tearing either way: flips happen on vblank
	frameCounter++;
}

static bool32
rasterRenderFast(Raster *raster, int32 x, int32 y)
{
	// no copies from the frame buffer
	return 0;
}

//
// Im2D: drawn in transform mode with identity matrices, so the GE clips
// and texture coordinates stay normalized.
//

struct GeVert2D
{
	float32 u, v;
	uint32 color;
	float32 x, y, z;
};
#define VTYPE_2D (GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D)

static int32 primTypeMap[] = {
	GU_POINTS,	// none
	GU_LINES,
	GU_LINE_STRIP,
	GU_TRIANGLES,
	GU_TRIANGLE_STRIP,
	GU_TRIANGLE_FAN,
	GU_POINTS
};

static GeVert2D*
convertIm2D(void *vertices, int32 numVertices)
{
	GeVert2D *out = (GeVert2D*)allocFrameMemory(numVertices*sizeof(GeVert2D));
	if(out == nil)
		return nil;
	Im2DVertex *in = (Im2DVertex*)vertices;
	Camera *cam = (Camera*)engine->currentCamera;
	float32 sx = 2.0f/SCR_WIDTH, sy = 2.0f/SCR_HEIGHT;
	float32 ox = 0.0f, oy = 0.0f;
	if(cam && cam->frameBuffer){
		sx = 2.0f/cam->frameBuffer->width;
		sy = 2.0f/cam->frameBuffer->height;
	}
	for(int32 i = 0; i < numVertices; i++){
		out[i].u = in[i].u;
		out[i].v = in[i].v;
		out[i].color = in[i].r | in[i].g<<8 | in[i].b<<16 | (uint32)in[i].a<<24;
		out[i].x = (in[i].x + ox)*sx - 1.0f;
		out[i].y = 1.0f - (in[i].y + oy)*sy;
		float32 z = in[i].z*2.0f - 1.0f;
		if(z < -0.99999f) z = -0.99999f;
		if(z > 0.99999f) z = 0.99999f;
		out[i].z = z;
	}
	return out;
}

// Constant depth offset (polygon offset) through the viewport z centre.
// The 16 bit depth buffer can't separate ground layers that are only a few
// cm apart at a distance, so roads (set by the game) and alpha blended
// decals/shadows are pulled slightly towards the camera.
float32 fogEndOverride = 0.0f;
bool32 skipColorClear = false;
int32 worldDepthBias = 0;
int32 decalDepthBias = 2;
// (curDepthBias: declared at the top)

static void
applyDepthBias(int32 is3D)
{
	int32 b = 0;
	if(is3D)
		b = worldDepthBias + (getAlphaBlend() ? decalDepthBias : 0);
	if(b == curDepthBias)
		return;
	curDepthBias = b;
	sceGuDepthOffset((unsigned int)b);
	sceGuDepthRange(65535, 0);
}

// 2D overlay cache: the commands of the HUD are copied out of the display
// list after they were built and the next frame just calls the copy
// instead of building them again (the game draws its HUD every other
// frame). The copy is self contained: every cached GE state is sent at
// its start, and the CPU side state cache is thrown away after it.
#define OVERLAY_MAX_WORDS (64*1024/4)
static uint32 *overlayBuf;
static uint32 overlayWords;
static bool overlayValid;
static unsigned int *overlayStart;
uint32 overlayBytes;	// size of the last copy (log)

void invalidateLightingCache(void);
static void
forgetGeState(void)
{
	invalidateGeState();
	invalidateLightingCache();	// (material colour, lights)
	matrixMode = -1;
	curDepthBias = -1;
	inSystemDialog = 0;
}

void
overlayBegin(void)
{
	flushIm2DBatch();
	ensureFrame();
	overlayStart = nil;
	if(listFull || gu_list->current + 256 >= listLimit)
		return;
	if(overlayBuf == nil){
		overlayBuf = (uint32*)memalign(64, OVERLAY_MAX_WORDS*4);
		if(overlayBuf == nil)
			return;
	}
	overlayStart = gu_list->current;
	forgetGeState();
	sceGuDisable(GU_LIGHTING);
	sceGuDisable(GU_FOG);
	ge.lighting = 0;
	ge.fog = 0;
}

void
overlayEnd(void)
{
	flushIm2DBatch();
	unsigned int *end = gu_list->current;
	overlayValid = false;
	if(overlayStart == nil || listFull || end <= overlayStart)
		return;
	uint32 n = end - overlayStart;
	if(n + 1 > OVERLAY_MAX_WORDS)
		return;
	const uint32 *src = (const uint32*)overlayStart;
	uint32 *dst = overlayBuf;
	uint32 from = (uintptr)overlayStart & 0x0FFFFFFF;
	uint32 to = (uintptr)end & 0x0FFFFFFF;
	uint32 base = (uintptr)overlayBuf & 0x0FFFFFFF;
	uint32 i = 0;
	while(i < n){
		uint32 w = src[i];
		if((w >> 24) == 16 && i+1 < n){
			uint32 w2 = src[i+1];
			uint32 c2 = w2 >> 24;
			if(c2 == 1 || c2 == 2 || c2 == 8 || c2 == 10){
				// BASE + vertex/index address, jump or call
				uint32 a = ((w & 0xF0000) << 8) | (w2 & 0xFFFFFF);
				if(a >= from && a <= to){
					uint32 na = a - from + base;
					dst[i] = (16 << 24) | ((na >> 8) & 0xF0000);
					dst[i+1] = (c2 << 24) | (na & 0xFFFFFF);
					if(c2 == 8){
						// jump over data (sceGuGetMemory): copy it as it is
						uint32 j = (a - from) / 4;
						if(j < i+2 || j > n)
							return;	// not what we expect, don't use the copy
						memcpy(&dst[i+2], &src[i+2], (j - i - 2)*4);
						i = j;
						continue;
					}
				}else{
					dst[i] = w;
					dst[i+1] = w2;
				}
				i += 2;
				continue;
			}
		}
		dst[i++] = w;
	}
	dst[n] = 11 << 24;	// RET
	sceKernelDcacheWritebackRange(overlayBuf, (n+1)*4);
	overlayWords = n + 1;
	overlayBytes = overlayWords*4;
	overlayValid = true;
}

bool32
overlayReplay(void)
{
	flushIm2DBatch();
	if(!overlayValid || fxTest == 108)
		return 0;
	ensureFrame();
	if(listFull || gu_list->current + 16 >= listLimit)
		return 0;
	unsigned int *p = gu_list->current;
	uint32 a = (uintptr)overlayBuf & 0x0FFFFFFF;
	*p++ = (16 << 24) | ((a >> 8) & 0xF0000);
	*p++ = (10 << 24) | (a & 0xFFFFFF);	// CALL
	gu_list->current = p;
	// the GE now has whatever state the copy left behind
	forgetGeState();
	ge.lighting = 0;
	ge.fog = 0;
	return 1;
}

void
overlayDiscard(void)
{
	overlayValid = false;
}

// testing (squares hunt): the game's sprite buffer drawn in through mode
// (screen pixels, texel UVs) instead of through the transform
int32 im2DThrough;
int32 logSpriteDraws;
struct GeVert2DT
{
	float32 u, v;
	uint32 color;
	float32 x, y, z;
};
#define VTYPE_2DT (GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_2D)
static GeVert2DT*
convertIm2DThrough(void *vertices, int32 numVertices)
{
	Im2DVertex *in = (Im2DVertex*)vertices;
	for(int32 i = 0; i < numVertices; i++)
		if(in[i].x < 0.0f || in[i].y < 0.0f || in[i].x > 1000.0f || in[i].y > 1000.0f)
			return nil;	// through mode can't do negative coordinates
	GeVert2DT *out = (GeVert2DT*)allocFrameMemory(numVertices*sizeof(GeVert2DT));
	if(out == nil)
		return nil;
	float32 tw = 1.0f, th = 1.0f;
	if(rs.raster){
		PspRaster *natras = GETPSPRASTEREXT(rs.raster);
		tw = natras->levelWidth[0];
		th = natras->levelHeight[0];
	}
	for(int32 i = 0; i < numVertices; i++){
		out[i].u = in[i].u*tw;
		out[i].v = in[i].v*th;
		out[i].color = in[i].r | in[i].g<<8 | in[i].b<<16 | (uint32)in[i].a<<24;
		out[i].x = in[i].x;
		out[i].y = in[i].y;
		float32 z = in[i].z;
		if(z < 0.0f) z = 0.0f;
		if(z > 1.0f) z = 1.0f;
		out[i].z = 65535.0f*(1.0f - z);
	}
	return out;
}

// Pre-allocated static scratch buffer for coalescing consecutive 2D TRILIST/TRIFAN
// draws (CFont glyphs, CSprite2d quads, radar blips, shadows) sharing identical
// GE render state into a single allocFrameMemory + sceGuDrawArray call.
#define IM2D_BATCH_MAX 512
static GeVert2D im2dBatchBuf[IM2D_BATCH_MAX];
static int32 im2dBatchCount;

static inline void
convIm2DVert(GeVert2D &dst, const Im2DVertex &src, float32 sx, float32 sy)
{
	dst.u = src.u;
	dst.v = src.v;
	dst.color = src.r | src.g<<8 | src.b<<16 | (uint32)src.a<<24;
	dst.x = src.x*sx - 1.0f;
	dst.y = 1.0f - src.y*sy;
	float32 z = src.z*2.0f - 1.0f;
	if(z < -0.99999f) z = -0.99999f;
	if(z > 0.99999f) z = 0.99999f;
	dst.z = z;
}

static void
prepare2D(void)
{
	flushRenderState();
	applyDepthBias(0);
	set2DMatrices();
	setLighting(0);
	setFogState(0);
}

static void
flushIm2DBatch(void)
{
	int32 n = im2dBatchCount;
	if(n <= 0)
		return;
	im2dBatchCount = 0;
	if(!haveListSpace())
		return;
	GeVert2D *v = (GeVert2D*)allocFrameMemory(n*sizeof(GeVert2D));
	if(v == nil)
		return;
	memcpy(v, im2dBatchBuf, n*sizeof(GeVert2D));
	prepare2D();
	drawArray(GU_TRIANGLES, VTYPE_2D, n, nil, v);
	drawCalls++;
}

void
im2DRenderPrimitive(PrimitiveType primType, void *vertices, int32 numVertices)
{
	if(numVertices <= 0)
		return;
	if(!im2DThrough && (primType == PRIMTYPETRILIST || primType == PRIMTYPETRIFAN)){
		int32 needed = (primType == PRIMTYPETRILIST) ? numVertices : (numVertices >= 3 ? (numVertices - 2)*3 : 0);
		if(needed <= 0)
			return;
		if(needed <= IM2D_BATCH_MAX){
			if(im2dBatchCount + needed > IM2D_BATCH_MAX)
				flushIm2DBatch();
			Im2DVertex *in = (Im2DVertex*)vertices;
			Camera *cam = (Camera*)engine->currentCamera;
			float32 sx = 2.0f/SCR_WIDTH, sy = 2.0f/SCR_HEIGHT;
			if(cam && cam->frameBuffer){
				sx = 2.0f/cam->frameBuffer->width;
				sy = 2.0f/cam->frameBuffer->height;
			}
			GeVert2D *dst = im2dBatchBuf + im2dBatchCount;
			if(primType == PRIMTYPETRILIST){
				for(int32 i = 0; i < numVertices; i++)
					convIm2DVert(dst[i], in[i], sx, sy);
			}else{
				GeVert2D v0;
				convIm2DVert(v0, in[0], sx, sy);
				GeVert2D vPrev;
				convIm2DVert(vPrev, in[1], sx, sy);
				int32 out = 0;
				for(int32 i = 2; i < numVertices; i++){
					GeVert2D vCur;
					convIm2DVert(vCur, in[i], sx, sy);
					dst[out++] = v0;
					dst[out++] = vPrev;
					dst[out++] = vCur;
					vPrev = vCur;
				}
			}
			im2dBatchCount += needed;
			return;
		}
	}
	flushIm2DBatch();
	if(!haveListSpace())
		return;
	if(im2DThrough){
		GeVert2DT *t = convertIm2DThrough(vertices, numVertices);
		if(t){
			prepare2D();
			drawArray(primTypeMap[primType], VTYPE_2DT, numVertices, nil, t);
			drawCalls++;
			return;
		}
	}
	GeVert2D *v = convertIm2D(vertices, numVertices);
	if(v == nil)
		return;
	prepare2D();
	drawArray(primTypeMap[primType], VTYPE_2D, numVertices, nil, v);
	drawCalls++;
}

#define SPRITE2D_BATCH_MAX 64
static GeVert2DT sprite2dScratch[SPRITE2D_BATCH_MAX * 2];

// Clean-room batched GU_SPRITES submission (2 verts/quad, through-mode 2D).
// Respects active RW raster/blend/depth state, flushes im2dBatchBuf first,
// clips strictly to framebuffer bounds (and 0..4095 GE limits), and writes
// identical Z and packed ABGR color to both vertices. Zero heap allocations.
void
drawSprites2DBatch(const PspSprite2D *sprites, int32 count)
{
	if(sprites == nil || count <= 0)
		return;
	flushIm2DBatch();
	ensureFrame();
	if(listFull || !haveListSpace())
		return;

	Camera *cam = (Camera*)engine->currentCamera;
	int32 ox = 0, oy = 0, fbW = SCR_WIDTH, fbH = SCR_HEIGHT;
	if(cam && cam->frameBuffer){
		Raster *fb = cam->frameBuffer;
		fbW = fb->width;
		fbH = fb->height;
		if(fb != fb->parent){
			ox = fb->offsetX;
			oy = fb->offsetY;
		}
	}
	float32 maxX = (float32)fbW, maxY = (float32)fbH;
	float32 fOx = (float32)ox, fOy = (float32)oy;

	Raster *ras = rs.raster;
	PspRaster *natras = ras ? GETPSPRASTEREXT(ras) : nil;
	if(natras && (natras->data == nil || natras->levelWidth[0] == 0 || natras->levelHeight[0] == 0))
		natras = nil;
	float32 tw = natras ? (float32)natras->levelWidth[0] : 1.0f;
	float32 th = natras ? (float32)natras->levelHeight[0] : 1.0f;

	int32 idx = 0;
	bool prepared = false;
	while(idx < count){
		int32 chunk = count - idx;
		if(chunk > SPRITE2D_BATCH_MAX)
			chunk = SPRITE2D_BATCH_MAX;
		GeVert2DT *dst = sprite2dScratch;
		int32 outSprites = 0;
		for(int32 i = 0; i < chunk; i++){
			const PspSprite2D &s = sprites[idx + i];
			float32 x0 = s.x0, y0 = s.y0, x1 = s.x1, y1 = s.y1;
			float32 w = x1 - x0;
			float32 h = y1 - y0;
			if(w <= 0.0f || h <= 0.0f)
				continue;
			if(x1 <= 0.0f || y1 <= 0.0f || x0 >= maxX || y0 >= maxY)
				continue;
			float32 u0 = s.u0, v0 = s.v0, u1 = s.u1, v1 = s.v1;
			float32 du = (u1 - u0) / w;
			float32 dv = (v1 - v0) / h;
			if(x0 < 0.0f){ u0 += du * (-x0); x0 = 0.0f; }
			if(x1 > maxX){ u1 -= du * (x1 - maxX); x1 = maxX; }
			if(y0 < 0.0f){ v0 += dv * (-y0); y0 = 0.0f; }
			if(y1 > maxY){ v1 -= dv * (y1 - maxY); y1 = maxY; }
			if(x1 <= x0 || y1 <= y0)
				continue;
			x0 += fOx; x1 += fOx;
			y0 += fOy; y1 += fOy;
			if(x0 < 0.0f || y0 < 0.0f || x1 > 4095.0f || y1 > 4095.0f)
				continue;

			float32 sz = s.screenZ;
			if(sz < 0.0f) sz = 0.0f;
			else if(sz > 1.0f) sz = 1.0f;
			float32 gz = 65535.0f * (1.0f - sz);
			if(gz < 0.0f) gz = 0.0f;
			else if(gz > 65535.0f) gz = 65535.0f;
			uint32 col = s.color;

			dst[0].u = u0 * tw; dst[0].v = v0 * th; dst[0].color = col;
			dst[0].x = x0;      dst[0].y = y0;      dst[0].z = gz;
			dst[1].u = u1 * tw; dst[1].v = v1 * th; dst[1].color = col;
			dst[1].x = x1;      dst[1].y = y1;      dst[1].z = gz;
			dst += 2;
			outSprites++;
		}
		idx += chunk;
		if(outSprites <= 0)
			continue;
		if(!haveListSpace())
			return;
		int32 nVerts = outSprites * 2;
		GeVert2DT *v = (GeVert2DT*)allocFrameMemory((uint32)nVerts * sizeof(GeVert2DT));
		if(v == nil)
			return;
		memcpy(v, sprite2dScratch, (uint32)nVerts * sizeof(GeVert2DT));
		if(!prepared){
			prepare2D();
			if(natras){
				// Clamp sprite border UVs in through-mode so GU_REPEAT textures never wrap edges.
				if(ge.texWrapU != GU_CLAMP || ge.texWrapV != GU_CLAMP){
					sceGuTexWrap(GU_CLAMP, GU_CLAMP);
					ge.texWrapU = -1;
					ge.texWrapV = -1;
				}
				// GU_TRANSFORM_2D has no mip derivatives; pin bilinear level 0 if raster has mips.
				if(natras->numLevels > 1){
					sceGuTexFilter(GU_LINEAR, GU_LINEAR);
					ge.texFilter = -1;
				}
			}
			prepared = true;
		}
		drawArray(GU_SPRITES, VTYPE_2DT, nVerts, nil, v);
		drawCalls++;
		geStats.d2Batches++;
		geStats.d2Sprites += (uint32)outSprites;
	}
}

void
im2DRenderIndexedPrimitive(PrimitiveType primType,
	void *vertices, int32 numVertices,
	void *indices, int32 numIndices)
{
	flushIm2DBatch();
	if(numVertices <= 0 || numIndices <= 0 || !haveListSpace())
		return;
	GeVert2D *v = convertIm2D(vertices, numVertices);
	if(v == nil)
		return;
	uint16 *idx = (uint16*)allocFrameMemory(numIndices*2);
	if(idx == nil)
		return;
	memcpy(idx, indices, numIndices*2);
	prepare2D();
	drawArray(primTypeMap[primType], VTYPE_2D|GU_INDEX_16BIT, numIndices, idx, v);
	drawCalls++;
}

static Im2DVertex tmpprimbuf[3];

void
im2DRenderLine(void *vertices, int32 numVertices, int32 vert1, int32 vert2)
{
	Im2DVertex *verts = (Im2DVertex*)vertices;
	tmpprimbuf[0] = verts[vert1];
	tmpprimbuf[1] = verts[vert2];
	im2DRenderPrimitive(PRIMTYPELINELIST, tmpprimbuf, 2);
}

void
im2DRenderTriangle(void *vertices, int32 numVertices, int32 vert1, int32 vert2, int32 vert3)
{
	Im2DVertex *verts = (Im2DVertex*)vertices;
	tmpprimbuf[0] = verts[vert1];
	tmpprimbuf[1] = verts[vert2];
	tmpprimbuf[2] = verts[vert3];
	im2DRenderPrimitive(PRIMTYPETRILIST, tmpprimbuf, 3);
}

//
// Im3D
//

struct GeVert3D
{
	float32 u, v;
	uint32 color;
	float32 x, y, z;
};
#define VTYPE_3D (GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D)

static GeVert3D *im3dVerts;
static int32 im3dNumVerts;
static bool im3dWorldIdent;

void
im3DTransform(void *vertices, int32 numVertices, Matrix *world, uint32 flags)
{
	flushIm2DBatch();
	im3dVerts = nil;
	im3dNumVerts = 0;
	im3dWorldIdent = false;
	if(numVertices <= 0 || !haveListSpace())
		return;
	GeVert3D *out = (GeVert3D*)allocFrameMemory(numVertices*sizeof(GeVert3D));
	if(out == nil)
		return;
	Im3DVertex *in = (Im3DVertex*)vertices;
	const float32 ox = world ? 0.0f : camWorldPos.x;
	const float32 oy = world ? 0.0f : camWorldPos.y;
	const float32 oz = world ? 0.0f : camWorldPos.z;
	for(int32 i = 0; i < numVertices; i++){
		out[i].u = in[i].u;
		out[i].v = in[i].v;
		out[i].color = in[i].r | in[i].g<<8 | in[i].b<<16 | (uint32)in[i].a<<24;
		out[i].x = in[i].position.x - ox;
		out[i].y = in[i].position.y - oy;
		out[i].z = in[i].position.z - oz;
	}
	if(world)
		setWorldMatrix(world);
	else{
		static Matrix ident;
		ident.setIdentity();
		setWorldMatrixCameraSpace(&ident);
		im3dWorldIdent = true;
	}
	if((flags & im3d::VERTEXUV) == 0)
		setRasterForDraw(nil);
	im3dVerts = out;
	im3dNumVerts = numVertices;
}

static void
prepare3DIm(void)
{
	flushRenderState();
	applyDepthBias(1);
	set3DMatrices();
	setLighting(0);
	setFogState(1);
}

enum {
	IM3D_CL_NEAR    = 1,
	IM3D_CL_RIGHT   = 2,
	IM3D_CL_LEFT    = 4,
	IM3D_CL_TOP     = 8,
	IM3D_CL_BOTTOM  = 16,
	IM3D_CL_GUARD   = 31,
	IM3D_CL_VRIGHT  = 32,
	IM3D_CL_VLEFT   = 64,
	IM3D_CL_VTOP    = 128,
	IM3D_CL_VBOTTOM = 256,
	IM3D_CL_INVIS   = IM3D_CL_NEAR | IM3D_CL_VRIGHT | IM3D_CL_VLEFT | IM3D_CL_VTOP | IM3D_CL_VBOTTOM
};

struct Im3DClipVert {
	float32 vx, vy, vz;
	float32 x, y, z;
	float32 u, v;
	uint8 r, g, b, a;
};

static uint16 s_im3dKeepIdx[1536];
static GeVert3D s_im3dClipVerts[192];

static inline uint32
im3dOutcode(float32 vx, float32 vy, float32 vz, float32 nearZ, float32 gx, float32 gy, float32 visX, float32 visY)
{
	uint32 c = 0;
	if(vz < nearZ) c |= IM3D_CL_NEAR;
	float32 gzx = gx * vz, gzy = gy * vz;
	if(vx > gzx) c |= IM3D_CL_RIGHT;
	if(-vx > gzx) c |= IM3D_CL_LEFT;
	if(vy > gzy) c |= IM3D_CL_TOP;
	if(-vy > gzy) c |= IM3D_CL_BOTTOM;
	float32 vzx = visX * vz, vzy = visY * vz;
	if(vx > vzx) c |= IM3D_CL_VRIGHT;
	if(-vx > vzx) c |= IM3D_CL_VLEFT;
	if(vy > vzy) c |= IM3D_CL_VTOP;
	if(-vy > vzy) c |= IM3D_CL_VBOTTOM;
	return c;
}

static inline float32
im3dPlaneDist(const Im3DClipVert *p, int plane, float32 nearZ, float32 gx, float32 gy)
{
	switch(plane){
	case 0: return p->vz - nearZ;
	case 1: return gx * p->vz - p->vx;
	case 2: return gx * p->vz + p->vx;
	case 3: return gy * p->vz - p->vy;
	default: return gy * p->vz + p->vy;
	}
}

static inline void
im3dLerpVert(Im3DClipVert *o, const Im3DClipVert *a, const Im3DClipVert *b, float32 t)
{
	o->vx = a->vx + (b->vx - a->vx) * t;
	o->vy = a->vy + (b->vy - a->vy) * t;
	o->vz = a->vz + (b->vz - a->vz) * t;
	o->x  = a->x  + (b->x  - a->x)  * t;
	o->y  = a->y  + (b->y  - a->y)  * t;
	o->z  = a->z  + (b->z  - a->z)  * t;
	o->u  = a->u  + (b->u  - a->u)  * t;
	o->v  = a->v  + (b->v  - a->v)  * t;
	o->r  = (uint8)(a->r + ((int32)b->r - (int32)a->r) * t + 0.5f);
	o->g  = (uint8)(a->g + ((int32)b->g - (int32)a->g) * t + 0.5f);
	o->b  = (uint8)(a->b + ((int32)b->b - (int32)a->b) * t + 0.5f);
	o->a  = (uint8)(a->a + ((int32)b->a - (int32)a->a) * t + 0.5f);
}

static void
flushIm3dKeep(int32 &keepCount)
{
	if(keepCount <= 0)
		return;
	uint16 *idx = (uint16*)allocFrameMemory((uint32)keepCount * 2u);
	if(idx != nil){
		memcpy(idx, s_im3dKeepIdx, (uint32)keepCount * 2u);
		drawArray(GU_TRIANGLES, VTYPE_3D | GU_INDEX_16BIT, keepCount, idx, im3dVerts);
		drawCalls++;
	}
	keepCount = 0;
}

static void
flushIm3dClip(int32 &clipCount)
{
	if(clipCount <= 0)
		return;
	uint32 bytes = (uint32)clipCount * (uint32)sizeof(GeVert3D);
	GeVert3D *dst = (GeVert3D*)allocFrameMemory(bytes);
	if(dst != nil){
		memcpy(dst, s_im3dClipVerts, bytes);
		drawArray(GU_TRIANGLES, VTYPE_3D, clipCount, nil, dst);
		drawCalls++;
	}
	clipCount = 0;
}

void
im3DRenderPrimitive(PrimitiveType primType)
{
	if(im3dVerts == nil || fxTest == 104)
		return;
	prepare3DIm();
	drawArray(primTypeMap[primType], VTYPE_3D, im3dNumVerts, nil, im3dVerts);
	drawCalls++;
}

void
im3DRenderIndexedPrimitive(PrimitiveType primType, void *indices, int32 numIndices)
{
	if(im3dVerts == nil || indices == nil || numIndices <= 0 || fxTest == 104)
		return;
	const uint16 *inIdx = (const uint16*)indices;
	if(clipEnabled && im3dWorldIdent && primType == PRIMTYPETRILIST && numIndices >= 3 &&
	   engine->currentCamera != nil && camProj.x.x > 0.0f && camProj.y.y > 0.0f && camNearZ > 0.0f){
		// Exact CPU near-plane & GE 12-bit guard-band clipping for large world-space
		// Im3D triangles (water quads, boat wakes, sun reflection) so real PSP-2000
		// hardware never drops triangles whose corners cross z < nearZ or +/-2048 px.
		const float32 *v = (const float32*)&camView;
		const float32 px = camProj.x.x;
		const float32 py = camProj.y.y;
		const float32 nearZ = camNearZ * 1.01f;
		const float32 gx = 1800.0f / (240.0f * px);
		const float32 gy = 1800.0f / (136.0f * py);
		const float32 visX = 1.05f / px;
		const float32 visY = 1.05f / py;

		prepare3DIm();
		int32 keepCount = 0;
		int32 clipCount = 0;
		int32 numTris = numIndices / 3;
		for(int32 t = 0; t < numTris; t++){
			uint16 i0 = inIdx[t * 3 + 0];
			uint16 i1 = inIdx[t * 3 + 1];
			uint16 i2 = inIdx[t * 3 + 2];
			if(i0 >= im3dNumVerts || i1 >= im3dNumVerts || i2 >= im3dNumVerts)
				continue;
			const GeVert3D *g0 = &im3dVerts[i0];
			const GeVert3D *g1 = &im3dVerts[i1];
			const GeVert3D *g2 = &im3dVerts[i2];
			float32 vx0 = g0->x * v[0] + g0->y * v[4] + g0->z * v[8];
			float32 vy0 = g0->x * v[1] + g0->y * v[5] + g0->z * v[9];
			float32 vz0 = g0->x * v[2] + g0->y * v[6] + g0->z * v[10];
			float32 vx1 = g1->x * v[0] + g1->y * v[4] + g1->z * v[8];
			float32 vy1 = g1->x * v[1] + g1->y * v[5] + g1->z * v[9];
			float32 vz1 = g1->x * v[2] + g1->y * v[6] + g1->z * v[10];
			float32 vx2 = g2->x * v[0] + g2->y * v[4] + g2->z * v[8];
			float32 vy2 = g2->x * v[1] + g2->y * v[5] + g2->z * v[9];
			float32 vz2 = g2->x * v[2] + g2->y * v[6] + g2->z * v[10];
			uint32 c0 = im3dOutcode(vx0, vy0, vz0, nearZ, gx, gy, visX, visY);
			uint32 c1 = im3dOutcode(vx1, vy1, vz1, nearZ, gx, gy, visX, visY);
			uint32 c2 = im3dOutcode(vx2, vy2, vz2, nearZ, gx, gy, visX, visY);
			if((c0 & c1 & c2) & IM3D_CL_INVIS)
				continue;
			uint32 codes = (c0 | c1 | c2) & IM3D_CL_GUARD;
			if(codes == 0){
				if(keepCount + 3 > (int32)(sizeof(s_im3dKeepIdx) / sizeof(s_im3dKeepIdx[0])))
					flushIm3dKeep(keepCount);
				s_im3dKeepIdx[keepCount++] = i0;
				s_im3dKeepIdx[keepCount++] = i1;
				s_im3dKeepIdx[keepCount++] = i2;
				continue;
			}
			// Clip straddling triangle in 3D view space against the 5 guard-band planes
			Im3DClipVert pool[24];
			Im3DClipVert *bufA[10], *bufB[10];
			Im3DClipVert **inP = bufA, **resP = bufB;
			const GeVert3D *srcG[3] = { g0, g1, g2 };
			const float32 svx[3] = { vx0, vx1, vx2 };
			const float32 svy[3] = { vy0, vy1, vy2 };
			const float32 svz[3] = { vz0, vz1, vz2 };
			for(int k = 0; k < 3; k++){
				Im3DClipVert *p = &pool[k];
				const GeVert3D *g = srcG[k];
				p->vx = svx[k]; p->vy = svy[k]; p->vz = svz[k];
				p->x = g->x; p->y = g->y; p->z = g->z;
				p->u = g->u; p->v = g->v;
				p->r = (uint8)(g->color & 0xFFu);
				p->g = (uint8)((g->color >> 8) & 0xFFu);
				p->b = (uint8)((g->color >> 16) & 0xFFu);
				p->a = (uint8)((g->color >> 24) & 0xFFu);
				inP[k] = p;
			}
			int np = 3, n = 3;
			for(int plane = 0; plane < 5 && n >= 3; plane++){
				if(!(codes & (1u << plane)))
					continue;
				int m = 0;
				float32 da = im3dPlaneDist(inP[0], plane, nearZ, gx, gy);
				for(int k = 0; k < n; k++){
					Im3DClipVert *a = inP[k];
					Im3DClipVert *b = inP[k + 1 < n ? k + 1 : 0];
					float32 db = im3dPlaneDist(b, plane, nearZ, gx, gy);
					if(da >= 0.0f)
						resP[m++] = a;
					if((da >= 0.0f) != (db >= 0.0f) && np < 24 && m < 10){
						float32 denom = da - db;
						float32 frac = (denom != 0.0f) ? (da / denom) : 0.0f;
						if(frac < 0.0f) frac = 0.0f;
						else if(frac > 1.0f) frac = 1.0f;
						Im3DClipVert *o = &pool[np++];
						im3dLerpVert(o, a, b, frac);
						resP[m++] = o;
					}
					if(m >= 10)
						break;
					da = db;
				}
				Im3DClipVert **tmp = inP; inP = resP; resP = tmp;
				n = m;
			}
			if(n < 3)
				continue;
			for(int k = 1; k + 1 < n; k++){
				if(clipCount + 3 > (int32)(sizeof(s_im3dClipVerts) / sizeof(s_im3dClipVerts[0])))
					flushIm3dClip(clipCount);
				const Im3DClipVert *tri[3] = { inP[0], inP[k], inP[k + 1] };
				for(int c = 0; c < 3; c++){
					GeVert3D *d = &s_im3dClipVerts[clipCount++];
					d->u = tri[c]->u;
					d->v = tri[c]->v;
					d->color = (uint32)tri[c]->r | ((uint32)tri[c]->g << 8) | ((uint32)tri[c]->b << 16) | ((uint32)tri[c]->a << 24);
					d->x = tri[c]->x;
					d->y = tri[c]->y;
					d->z = tri[c]->z;
				}
			}
		}
		flushIm3dKeep(keepCount);
		flushIm3dClip(clipCount);
		return;
	}
	uint16 *idx = (uint16*)allocFrameMemory(numIndices*2);
	if(idx == nil)
		return;
	memcpy(idx, indices, numIndices*2);
	prepare3DIm();
	drawArray(primTypeMap[primType], VTYPE_3D|GU_INDEX_16BIT, numIndices, idx, im3dVerts);
	drawCalls++;
}

void
im3DEnd(void)
{
	im3dVerts = nil;
	im3dNumVerts = 0;
	im3dWorldIdent = false;
}

// used by the pipelines before a draw
void
prepareGeometryDraw(void)
{
	flushIm2DBatch();
	flushRenderState();
	applyDepthBias(1);
	set3DMatrices();
	setFogState(1);
}

//
// Frame buffer grab (screenshots)
//

// Motion blur like VCS (the PS2 "trails"): the blur buffer, the frame
// before, is blended over the new frame, then the GE copies the result
// back into the blur buffer. Both run on the GE (a full screen sprite and a
// VRAM copy, well under a millisecond); nothing for the CPU.
// Call before the HUD is drawn; alpha 0 (off) .. 255.
#define BLUR_REL (4*FB_SIZE)	// after the three colour buffers and the depth buffer
static bool blurValid;
static const uint32 BLUR_GAIN5 = 13, BLUR_GAIN6 = 8;	// (measured in PPSSPP's GE emulation)

struct BlurVert { uint16 u, v; int16 x, y, z; };

// A system dialog (the PSP's save / load screens) on top of the last game
// frame, dimmed. step() is called once per frame after the background was
// drawn (it calls the utility's update, which draws the dialog into the
// same buffer) and returns 0 when the dialog is gone.
volatile int32 inSystemDialog;
static uint32 __attribute__((aligned(64))) dialogList[2048];
void
utilityDialog(int32 (*step)(void))
{
	inSystemDialog = 1;
	if(frameOpen){
		// what the game had started of this frame isn't shown
		sceGuFinish();
		frameOpen = false;
	}
	geSync();
	geFlushFrees();
	if(pendingIdx >= 0){
		sceDisplayWaitVblankStart();
		sceDisplaySetFrameBuf((void*)((uintptr)sceGeEdramGetAddr() + (uintptr)fbRel[pendingIdx]),
			BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_565, PSP_DISPLAY_SETBUF_IMMEDIATE);
		dispIdx = pendingIdx;
		pendingIdx = -1;
	}
	listCached = false;
	uint8 *edram = (uint8*)sceGeEdramGetAddr();
	int32 bg = dispIdx;
	int32 bufs[2], nb = 0;
	for(int32 i = 0; i < 3; i++)
		if(i != bg) bufs[nb++] = i;
	int32 k = 0;
	for(;;){
		int32 cur = bufs[k];
		sceGuStart(GU_DIRECT, dialogList);
		sceGuDrawBufferList(GU_PSM_5650, fbRel[cur], BUF_WIDTH);
		sceGuCopyImage(GU_PSM_5650, 0, 0, SCR_WIDTH, SCR_HEIGHT, BUF_WIDTH, edram + (uintptr)fbRel[bg],
			0, 0, BUF_WIDTH, edram + (uintptr)fbRel[cur]);
		sceGuTexSync();
		sceGuDisable(GU_DEPTH_TEST);
		sceGuDepthMask(GU_TRUE);
		sceGuDisable(GU_TEXTURE_2D);
		sceGuDisable(GU_ALPHA_TEST);
		sceGuDisable(GU_CULL_FACE);
		sceGuDisable(GU_FOG);
		sceGuDisable(GU_LIGHTING);
		sceGuEnable(GU_BLEND);
		sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
		struct DimVert { uint32 color; int16 x, y, z; int16 pad; };
		DimVert *v = (DimVert*)sceGuGetMemory(2*sizeof(DimVert));
		v[0].color = v[1].color = 0x90000000;
		v[0].x = 0; v[0].y = 0; v[0].z = 0;
		v[1].x = SCR_WIDTH; v[1].y = SCR_HEIGHT; v[1].z = 0;
		sceGuDrawArray(GU_SPRITES, GU_COLOR_8888|GU_VERTEX_16BIT|GU_TRANSFORM_2D, 2, nil, v);
		sceGuFinish();
		sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
		int32 more = step();
		sceDisplayWaitVblankStart();
		sceDisplaySetFrameBuf(edram + (uintptr)fbRel[cur], BUF_WIDTH, PSP_DISPLAY_PIXEL_FORMAT_565, PSP_DISPLAY_SETBUF_IMMEDIATE);
		dispIdx = cur;
		k ^= 1;
		if(!more)
			break;
	}
	// the game's next frame goes into a buffer that isn't on screen
	drawIdx = dispIdx == 0 ? 1 : 0;
	pendingIdx = -1;
	flipVcount = sceDisplayGetVcount() - 1;
	blurValid = false;
	overlayValid = false;
	invalidateGeState();
	invalidateLightingCache();
	matrixMode = -1;
	curDepthBias = -1;
	inSystemDialog = 0;
}

void
resetMotionBlur(void)
{
	blurValid = false;
}

void
motionBlur(int32 alpha)
{
	flushIm2DBatch();
	ensureFrame();
	if(alpha <= 0 || listFull){
		blurValid = false;	// start from a fresh copy next time
		return;
	}
	if(alpha > 230) alpha = 230;
	uint8 *edram = (uint8*)sceGeEdramGetAddr();
	void *cur = edram + (uintptr)fbRel[drawIdx];
	void *acc = edram + BLUR_REL;
	if(blurValid){
		// 32 pixel wide strips: the texture cache likes them
		const int32 strips = SCR_WIDTH/32;
		BlurVert *v = (BlurVert*)allocFrameMemory(strips*2*sizeof(BlurVert));
		if(v == nil)
			return;
		for(int32 i = 0; i < strips; i++){
			int16 x0 = i*32, x1 = x0 + 32;
			v[i*2+0] = { (uint16)x0, 0, x0, 0, 0 };
			v[i*2+1] = { (uint16)x1, SCR_HEIGHT, x1, SCR_HEIGHT, 0 };
		}
		forgetGeState();
		sceGuDisable(GU_DEPTH_TEST);
		sceGuDepthMask(GU_TRUE);
		sceGuDisable(GU_ALPHA_TEST);
		sceGuDisable(GU_CULL_FACE);
		sceGuDisable(GU_FOG);
		sceGuDisable(GU_LIGHTING);
		ge.fog = 0;
		ge.lighting = 0;
		sceGuEnable(GU_TEXTURE_2D);
		sceGuTexMode(GU_PSM_5650, 0, 0, 0);
		sceGuTexImage(0, 512, 512, BUF_WIDTH, acc);
		sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
		sceGuTexFilter(GU_NEAREST, GU_NEAREST);
		sceGuTexWrap(GU_CLAMP, GU_CLAMP);
		sceGuTexFlush();
		sceGuEnable(GU_BLEND);
		// The 16 bit frame buffer rounds every blend down a little, and the
		// blur feeds back into itself: without a small extra weight the picture
		// settles about one colour step darker.
		// (red and blue have 5 bits, green 6: they need more)
		uint32 a = alpha;
		uint32 b5 = 255 - alpha + BLUR_GAIN5, b6 = 255 - alpha + BLUR_GAIN6;
		if(b5 > 255) b5 = 255;
		if(b6 > 255) b6 = 255;
		sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, a | a<<8 | a<<16, b5 | b6<<8 | b5<<16);
		drawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, strips*2, nil, v);
		sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);	// what the rest of the renderer expects
		forgetGeState();
	}
	// the blended frame becomes the next blur buffer
	sceGuCopyImage(GU_PSM_5650, 0, 0, SCR_WIDTH, SCR_HEIGHT, BUF_WIDTH, cur, 0, 0, BUF_WIDTH, acc);
	sceGuTexSync();
	blurValid = true;
}

#define BLOOM_REL (5*FB_SIZE)	// quarter-res 240x136 (stride 256, ~68 KB) eDRAM neon bloom buffer

void
neonBloom(int32 alpha, uint8 thresh)
{
	flushIm2DBatch();
	ensureFrame();
	// Require at least 2048 bytes (512 words) of display-list headroom before switching draw buffer to BLOOM_REL
	if(alpha <= 0 || listFull || gu_list->current + 512 >= listLimit)
		return;
	if(alpha > 48) alpha = 48;
	uint8 *edram = (uint8*)sceGeEdramGetAddr();
	void *cur = edram + (uintptr)fbRel[drawIdx];
	void *bloom = edram + BLOOM_REL;

	const int32 dsStrips = 8;	// 8 * 30 = 240 px wide
	const int32 usStrips = SCR_WIDTH / 32;	// 15 * 32 = 480 px wide
	struct SolidVert { uint32 color; int16 x, y, z; int16 pad; };
	BlurVert *dsV = (BlurVert*)allocFrameMemory(dsStrips * 2 * sizeof(BlurVert));
	SolidVert *thV = (SolidVert*)allocFrameMemory(2 * sizeof(SolidVert));
	BlurVert *usV = (BlurVert*)allocFrameMemory(usStrips * 2 * sizeof(BlurVert));
	if(dsV == nil || thV == nil || usV == nil)
		return;

	for(int32 i = 0; i < dsStrips; i++){
		int16 sx0 = (int16)(i * 60), sx1 = (int16)(sx0 + 60);
		int16 dx0 = (int16)(i * 30), dx1 = (int16)(dx0 + 30);
		dsV[i*2+0] = { (uint16)sx0, 0, dx0, 0, 0 };
		dsV[i*2+1] = { (uint16)sx1, SCR_HEIGHT, dx1, 136, 0 };
	}
	// Configurable luma subtraction floor: clamps dark shadows/asphalt to 0 while keeping neon & coronas bright
	uint32 th = (uint32)thresh;
	thV[0].color = thV[1].color = 0xFF000000u | th | (th << 8) | (th << 16);
	thV[0].x = 0;   thV[0].y = 0;   thV[0].z = 0;
	thV[1].x = 240; thV[1].y = 136; thV[1].z = 0;
	for(int32 i = 0; i < usStrips; i++){
		int16 sx0 = (int16)(i * 16), sx1 = (int16)(sx0 + 16);
		int16 dx0 = (int16)(i * 32), dx1 = (int16)(dx0 + 32);
		usV[i*2+0] = { (uint16)sx0, 0, dx0, 0, 0 };
		usV[i*2+1] = { (uint16)sx1, 136, dx1, SCR_HEIGHT, 0 };
	}

	forgetGeState();
	sceGuTexSync();
	sceGuDisable(GU_DEPTH_TEST);
	sceGuDepthMask(GU_TRUE);
	sceGuDisable(GU_ALPHA_TEST);
	sceGuDisable(GU_CULL_FACE);
	sceGuDisable(GU_FOG);
	sceGuDisable(GU_LIGHTING);
	ge.fog = 0;
	ge.lighting = 0;

	// Pass 1: Hardware bilinear downsample active 480x272 FB -> 240x136 eDRAM bloom buffer
	sceGuDrawBufferList(GU_PSM_5650, (void*)BLOOM_REL, 256);
	sceGuScissor(0, 0, 240, 136);
	sceGuDisable(GU_BLEND);
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMode(GU_PSM_5650, 0, 0, 0);
	sceGuTexImage(0, 512, 512, BUF_WIDTH, cur);
	sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	sceGuTexFlush();
	drawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, dsStrips * 2, nil, dsV);

	// Pass 2: Subtract dark luma floor inside 240x136 bloom buffer (dst - src, clamped at 0)
	sceGuDisable(GU_TEXTURE_2D);
	sceGuEnable(GU_BLEND);
	sceGuBlendFunc(GU_REVERSE_SUBTRACT, GU_FIX, GU_FIX, 0xFFFFFFu, 0xFFFFFFu);
	drawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, nil, thV);

	// Pass 3: Bilinear additive glow upsample 240x136 -> active 480x272 FB
	sceGuTexSync();
	sceGuDrawBufferList(GU_PSM_5650, fbRel[drawIdx], BUF_WIDTH);
	sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
	sceGuEnable(GU_TEXTURE_2D);
	sceGuTexMode(GU_PSM_5650, 0, 0, 0);
	sceGuTexImage(0, 256, 256, 256, bloom);
	sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
	sceGuTexFilter(GU_LINEAR, GU_LINEAR);
	sceGuTexWrap(GU_CLAMP, GU_CLAMP);
	sceGuTexFlush();
	uint32 a = (uint32)alpha;
	uint32 glowCol = a | (a << 8) | (a << 16);
	sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, glowCol, 0xFFFFFFu);
	drawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, usStrips * 2, nil, usV);

	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	forgetGeState();
	geStats.texSw += 2;
}

void
setWaterWaveLayer(bool32 enable, float32 uOff, float32 vOff, float32 uScale, float32 vScale, float32 sinA, float32 cosA, uint8 glowAlpha)
{
	ensureFrame();
	if(enable){
		if(listFull || gu_list->current + 32 >= listLimit)
			return;
		ScePspFMatrix4 m;
		memset(&m, 0, sizeof(m));
		m.x.x =  cosA * uScale;
		m.x.y =  sinA * vScale;
		m.y.x = -sinA * uScale;
		m.y.y =  cosA * vScale;
		m.z.z =  1.0f;
		m.w.x =  uOff;
		m.w.y =  vOff;
		m.w.w =  1.0f;
		sceGuTexMapMode(GU_TEXTURE_MATRIX, 0, 0);
		sceGuTexProjMapMode(GU_UV);
		sceGuSetMatrix(GU_TEXTURE, &m);
		uint32 a = (uint32)glowAlpha;
		waterWaveGlow = a | (a << 8) | (a << 16);
		rsStateDirty = true;
		ge.blend = -1;
		ge.blendSrc = -1;
	}else{
		if((uintptr)gu_list->current + 32u < listEndAddr)
			sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 1);
		waterWaveGlow = 0;
		rsStateDirty = true;
		ge.blend = -1;
		ge.blendSrc = -1;
	}
}

Image*
grabFrameBuffer(void)
{
	// Never call geSync(GU_SYNC_FINISH) while a display list is open (stalled list deadlock)
	if(frameOpen)
		return nil;
	Image *img = Image::create(SCR_WIDTH, SCR_HEIGHT, 32);
	if(img == nil)
		return nil;
	img->allocate();
	if(img->pixels == nil){
		img->destroy();
		return nil;
	}
	// the last finished frame
	geSync();
	int32 idx = pendingIdx >= 0 ? pendingIdx : dispIdx;
	uint16 *vram = (uint16*)((uintptr)sceGeEdramGetAddr() + (uintptr)fbRel[idx]);
	vram = (uint16*)((uintptr)vram | 0x40000000);
	for(int y = 0; y < SCR_HEIGHT; y++)
		for(int x = 0; x < SCR_WIDTH; x++){
			uint16 c = vram[y*BUF_WIDTH + x];
			uint8 *d = img->pixels + y*img->stride + x*4;
			d[0] = (c&0x1F)*255/31;
			d[1] = ((c>>5)&0x3F)*255/63;
			d[2] = ((c>>11)&0x1F)*255/31;
			d[3] = 255;
		}
	return img;
}

//
// Device system
//

static int
initGE(void)
{
	if(geInitialised)
		return 1;
	// VRAM layout: two 16 bit colour buffers and a 16 bit depth buffer
	fbRel[0] = (void*)0;
	fbRel[1] = (void*)FB_SIZE;
	fbRel[2] = (void*)(2*FB_SIZE);
	zbp = (void*)(3*FB_SIZE);
	drawIdx = 0;
	dispIdx = 1;
	pendingIdx = -1;

	sceGuInit();
	sceGuStart(GU_DIRECT, displayList);
	cacheTheList();
	sceGuDrawBuffer(GU_PSM_5650, fbRel[0], BUF_WIDTH);
	sceGuDispBuffer(SCR_WIDTH, SCR_HEIGHT, fbRel[1], BUF_WIDTH);
	sceGuDepthBuffer(zbp, BUF_WIDTH);
	sceGuFrontFace(GU_CCW);
	sceGuOffset(2048 - (SCR_WIDTH/2), 2048 - (SCR_HEIGHT/2));
	sceGuViewport(2048, 2048, SCR_WIDTH, SCR_HEIGHT);
	viewportX = 0; viewportY = 0; viewportW = SCR_WIDTH; viewportH = SCR_HEIGHT;
	sceGuDepthRange(65535, 0);
	sceGuScissor(0, 0, SCR_WIDTH, SCR_HEIGHT);
	sceGuEnable(GU_SCISSOR_TEST);
	sceGuEnable(GU_CLIP_PLANES);
	{
		// Standard 4x4 ordered Bayer matrix for hardware RGB565 dithering
		static const ScePspIMatrix4 ditherMatrix = {
			{ -4,  0, -3,  1 },
			{  2, -2,  3, -1 },
			{ -3,  1, -4,  0 },
			{  3, -1,  2, -2 }
		};
		sceGuSetDither(&ditherMatrix);
		sceGuEnable(GU_DITHER);
	}
	sceGuShadeModel(GU_SMOOTH);
	sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
	sceGuTexLevelMode(GU_TEXTURE_AUTO, -0.35f);
	sceGuTexScale(1.0f, 1.0f);
	sceGuTexOffset(0.0f, 0.0f);
	sceGuTexMapMode(GU_TEXTURE_COORDS, 0, 1);
	sceGuSpecular(0.0f);
	for(int i = 0; i < 4; i++){
		sceGuLightColor(i, GU_AMBIENT, 0);
		sceGuLightColor(i, GU_SPECULAR, 0);
		sceGuLightAtt(i, 1.0f, 0.0f, 0.0f);
	}
	sceGuLightMode(GU_SINGLE_COLOR);
	{
		// unused bone slots get weight 0, keep them finite
		ScePspFMatrix4 id;
		memset(&id, 0, sizeof(id));
		id.x.x = id.y.y = id.z.z = id.w.w = 1.0f;
		for(int i = 0; i < 8; i++)
			sceGuBoneMatrix(i, &id);
	}
	sceGuClearColor(0);
	sceGuClearDepth(0);
	guClearTracked(GU_COLOR_BUFFER_BIT|GU_DEPTH_BUFFER_BIT);
	sceGuFinish();
	geSync();
	sceDisplayWaitVblankStart();
	sceGuDisplay(GU_TRUE);
	flipVcount = sceDisplayGetVcount() - 1;

	memset(&identityMat, 0, sizeof(identityMat));
	identityMat.x.x = identityMat.y.y = identityMat.z.z = identityMat.w.w = 1.0f;
	camView = identityMat;
	camProj = identityMat;
	matrixMode = -1;
	frameOpen = false;
	invalidateGeState();
	// Pre-allocate long-lived render pools at boot so they sit packed at the
	// bottom of the heap instead of creating mid-session fragmentation fenceposts.
	if(bakePool == nil && bakeEnabled){
		bakePool = (uint32*)memalign(64, BAKE_POOL_BYTES);
		bakePoolWords = bakePool ? BAKE_POOL_BYTES/4 : 0;
		if(bakePool == nil)
			bakeEnabled = 0;
	}
	if(overlayBuf == nil)
		overlayBuf = (uint32*)memalign(64, OVERLAY_MAX_WORDS*4);
	initClipCache();
	geInitialised = true;
	resetRenderState();
	return 1;
}

static int
termGE(void)
{
	if(geInitialised){
		geSync();
		sceGuTerm();
		geInitialised = false;
	}
	return 1;
}

static int
deviceSystem(DeviceReq req, void *arg, int32 n)
{
	VideoMode *rwmode;
	switch(req){
	case DEVICEOPEN:
		return 1;
	case DEVICECLOSE:
		return 1;
	case DEVICEINIT:
		return initGE();
	case DEVICETERM:
		return termGE();
	case DEVICEFINALIZE:
		resetRenderState();
		return 1;

	case DEVICEGETNUMSUBSYSTEMS:
		return 1;
	case DEVICEGETCURRENTSUBSYSTEM:
		return 0;
	case DEVICESETSUBSYSTEM:
		return n == 0;
	case DEVICEGETSUBSSYSTEMINFO:
		if(n != 0)
			return 0;
		strncpy(((SubSystemInfo*)arg)->name, "PSP GE", sizeof(SubSystemInfo::name));
		return 1;

	case DEVICEGETNUMVIDEOMODES:
		return 1;
	case DEVICEGETCURRENTVIDEOMODE:
		return 0;
	case DEVICESETVIDEOMODE:
		return n == 0;
	case DEVICEGETVIDEOMODEINFO:
		rwmode = (VideoMode*)arg;
		rwmode->width = SCR_WIDTH;
		rwmode->height = SCR_HEIGHT;
		rwmode->depth = 16;
		rwmode->flags = VIDEOMODEEXCLUSIVE;
		return 1;

	case DEVICEGETMAXMULTISAMPLINGLEVELS:
	case DEVICEGETMULTISAMPLINGLEVELS:
		return 1;
	case DEVICESETMULTISAMPLINGLEVELS:
		return 1;
	default:
		return 0;
	}
	return 1;
}

Device renderdevice = {
	0.0f, 1.0f,
	psp::beginUpdate,
	psp::endUpdate,
	psp::clearCamera,
	psp::showRaster,
	psp::rasterRenderFast,
	psp::setRenderState,
	psp::getRenderState,
	psp::im2DRenderLine,
	psp::im2DRenderTriangle,
	psp::im2DRenderPrimitive,
	psp::im2DRenderIndexedPrimitive,
	psp::im3DTransform,
	psp::im3DRenderPrimitive,
	psp::im3DRenderIndexedPrimitive,
	psp::im3DEnd,
	psp::deviceSystem
};

}
}

#endif
