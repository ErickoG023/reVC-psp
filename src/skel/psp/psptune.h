#pragma once

// Performance settings for the PSP port.
// Defaults are tuned for a stable 30 fps on a PSP-2000/3000; they can be
// changed without rebuilding in psp_settings.txt in the game folder.
struct PspTune
{
	float drawDistance;	// max far clip in metres (PC is ~1000+)
	float lodScale;		// multiplies model draw distances (PC default 1.2)
	float pedDensity;	// multiplies pedestrian density
	float carDensity;	// multiplies traffic density
	int shadows;		// 0 none, 1 player + cars only, 2 all
	int particles;		// 0 reduced, 1 full
	int detailWater;	// 0 flat water only, 1 PC wavy water near camera
	int vsync;		// wait for vblank when presenting
	int showFps;		// debug line in the log every 60 frames
	int carReflections;	// environment map shine on cars
	float groundFix;	// split world triangles bigger than this (metres), 0 = off
	int audio;		// sound on/off
	int music;		// radio, cutscene and mission speech (mp3 streams)
	int sfxCacheKB;		// memory for sound effects
	float nearClip;		// camera near plane (PC 0.9), further = less depth flicker
	int roadDepthBias;	// depth units roads are pulled towards the camera
	int decalDepthBias;	// same for alpha blended geometry (markings, shadows)
	int audioRate;		// 44100 or 22050 (less CPU)
	int autoQuality;	// lower the draw distance when the game can't hold 30 fps
	float minDrawDistance;	// lowest it goes
	int fpsTarget;		// 30 or 20
	int halfRateHud;	// 1: HUD built every other frame (replayed in between)
	int fpsCounter;		// 1: "FPS : 30" at the bottom right of the screen
	int colourFilter;	// 0 off, 1 PC (flat tint), 2 VCS (PS2 brightness, half its tint), 3 PS2 (exact console filter)
	int motionBlur;		// 0 off, 1 VCS-like trails when driving fast, 2 stronger
	int dynamicLod;		// 0: fixed distances (default); 1: gentle dynamic FG LOD [0.85f, 1.0f]
	float fgDrawDist;	// base max draw distance for non-LOD foreground buildings (metres, default 135)
	float lodDrawDist;	// max draw distance for streamed LOD_* silhouettes (metres, default 460)
	int ps2FogBlend;	// 0-100%: PostFx1 (BlurRGB) warm tint blended into horizon fog (default 25)
	int dynamicFog;		// 1: performance-adaptive horizon & hardware fog (protects 25 FPS floor)
};

extern PspTune pspTune;
extern float pspDynDrawDistance;	// draw distance in use (auto quality)
extern float pspDynLodScale;	// lod scale in use
extern float pspDynDensity;	// people/traffic multiplier in use (auto quality, 0.6 - 1)
extern float pspDynDetail;	// share of lod_scale in use (auto quality, 0.6 - 1)
extern int pspFpsShown;	// frames per second for the on-screen counter
extern float pspHudFps;		// smoothed full-frame FPS (includes vblank/swap)
extern float pspHudFrameMs;	// smoothed full-frame duration in ms
extern int pspHudFpsVisible;	// live on-screen FPS HUD toggle (init from showFps)
extern float pspEmaFrameMs;	// EMA of pre-vsync CPU work time (L+V+R) in ms
extern float pspEmaWorkMs;	// EMA of pre-vsync CPU work time (L+V+R) in ms
extern float pspDynHorizonT;	// hysteresis-stabilized [0.0f, 1.0f] horizon factor
extern float pspActiveFgDist;	// live interpolated foreground non-LOD cutoff [95, 160] m
extern float pspActiveLodDist;	// live interpolated LOD_* skyline horizon [320, 580] m (+ altitude bonus to 650 m)
extern float pspActiveVehDist;	// live interpolated ambient vehicle cull radius [52, 105] m
extern float pspActivePedDist;	// live interpolated ambient ped cull radius [38, 78] m
extern float pspDynFgLodScale;	// live foreground scale ratio (pspActiveFgDist / maxFgDist)
extern float pspPropCullPx;	// dynamic projected screen-size prop cull threshold [4.5f, 7.0f] px
extern signed char pspDynamicFogMenu;	// synced Graphics menu toggle (0=Off, 1=On)
extern signed char pspFogPresetMenu;	// Graphics menu Fog Preset (0=LOW, 1=MEDIUM, 2=HIGH, 3=DYNAMIC, 4=PS2, 5=PC)
extern signed char pspFpsLimitMenu;	// Graphics menu FPS Limit (0=30 FPS, 1=20 FPS)
extern signed char pspFpsCounterMenu;	// Graphics menu FPS Counter (0=OFF, 1=ON)
extern signed char pspCarReflMenu;	// Graphics menu Car Reflections + Specular (0=OFF, 1=ON)
extern signed char pspColourFilterMenu;	// Graphics menu PS2 Colour Filter (0=OFF, 1=VCS, 2=PS2)
extern signed char pspTrailsMenu;	// Graphics menu PS2 Trails (0=OFF, 1=SPEED, 2=PS2)
extern signed char pspLodLightsMenu;	// Graphics menu 2DFX LOD Lights (0=OFF, 1=ON)
extern signed char pspEnhancedLightsMenu;	// Graphics menu Night Lights (0=OFF, 1=ON)
void pspApplyFogPresetImmediate(int preset);
void pspApplyCarReflectionsImmediate(int on);
void pspApplyColourFilterImmediate(int mode);
void pspApplyTrailsImmediate(int mode);
void pspApplyLodLightsImmediate(int on);
void pspApplyEnhancedLightsImmediate(int on);

// Dedicated Quality-of-Life (QoL) toggles — all default to 0 (OFF / VANILLA / NORMAL)
// Persisted in reVC.ini under [QoL]; zero cost when disabled.
struct PspQoL {
	signed char autoAim;     // 0=VANILLA, 1=IMPROVED (stickier lock-on & +30% range)
	signed char aimSens;     // 0=NORMAL (1.0x), 1=LOW (0.65x), 2=HIGH (1.45x)
	signed char keepWeapons; // 0=OFF, 1=ON (keep weapons on Wasted/Busted)
	signed char quickCam;    // 0=OFF, 1=ON (quick L-tap recenter behind Tommy on foot)
	signed char carCam;      // 0=VANILLA, 1=HIGHER (raised chase cam for traffic visibility)
	signed char noCamShake;  // 0=OFF, 1=ON (disable explosion/speed camera jitter)
	signed char bikeGrip;    // 0=OFF, 1=ON (no fall off bikes on minor bumps/ramming)
	signed char autoFlip;    // 0=OFF, 1=ON (auto-right upside-down player car)
	signed char autoSprint;  // 0=OFF, 1=ON (full analog push auto-sprints without X mashing)
	signed char radarZoom;      // 0=VANILLA, 1=WIDE (wider minimap range)
	signed char keepRadio;      // 0=OFF, 1=ON (remember last radio station across vehicles)
	signed char thirdPersonAim; // 0=OFF, 1=ON (keep 3rd-person aim on rifles/RPG/heavy; Sniper & Camera kept 1st-person)
	signed char moveHeavyWeap;  // 0=OFF, 1=ON (walk/strafe while firing heavy/2H weapons; Sniper excluded)
};
extern PspQoL pspQoL;
void pspResetQoLDefaults(void);

// Mission Selector (Approach C: session test lock, watchdog grace, 0-overhead tag)
extern bool pspMissionSelectorUsed;
extern char pspActiveMissionName[12];
extern volatile unsigned int pspMissionLaunchGraceUntil;
void pspLogMissionLaunch(int id, const char *scriptName, int barriersRemoved);

void pspLoadTune(void);
int pspStreamingBudget(void);	// bytes for streamed models
void pspMemMark(const char *what);	// logs heap use

// Frame profiler (ms per frame in reVC_log.txt), slots:
//  0 process 1 renderlist 2 scene 3 effects 4 2d 5 menus 6 endframe 7 horizon
//  8 roads 9 world 10 water 11 fading/boats 12 shadows 13 coronas 14 particles 15 other fx
// 16 streaming 17 scripts 18 population 19 world process 20 camera/rest 21 misc updates
// 24 motion blur/colour filter 25 hud 26 radar 27 messages/other 2d 28 fonts
// 29 alpha list insertion
#define PSPPROF_SLOTS 32
extern unsigned int pspProf[PSPPROF_SLOTS];
unsigned int pspTimeUs(void);
#define PSPPROF_DECL unsigned int pspT_ = pspTimeUs()
extern volatile int pspLastLap;	// the frame part that finished last (freeze watchdog)
extern volatile int pspPrevLap;	// frame part before pspLastLap
#define PSPPROF_LAP(n) do { unsigned int t_ = pspTimeUs(); pspProf[n] += t_ - pspT_; pspT_ = t_; pspPrevLap = pspLastLap; pspLastLap = (n); } while(0)

// Compact 120-frame background breakdown logger -> psp_perf.log (zero heap allocs)
struct PspPerfAccum
{
	unsigned int frames;
	unsigned int ftSum, ftMin, ftMax, ftCount;
	unsigned int ftH[4];	// frame time buckets: <35, 35-50, 50-67, >67 ms
	unsigned int lTotal, lCpuRun;
	unsigned int lWorld, lCars, lPeds, lCam, lAudio;
	unsigned int lStream, lScript, lPart, lCorona;
	unsigned int wAnim, wCtrl, wColl, wPeds, wVehs;
	unsigned int vTotal;
	unsigned int rTotal, rGeWait;
	unsigned int rRoads, rBldg, rCut, rFade, rWater, rShad, rCorona, rFx, r2D;
	unsigned int fxPre, fxPart, fxBlur;
	unsigned int blDraws, blFallback, blPeds;
	unsigned int mxW, mxR, mxSt, mxSc, mx2D;
	unsigned int swUs, mmUs;
	unsigned int visVeh;
	unsigned int prtSpr, prtOth;
	unsigned int ptLightsSum, dynPtLightsSum;
	unsigned int pAI, pTh, cPass;
	unsigned int rayLos, rayVert;
	unsigned int stReads, stSectors;
};
extern PspPerfAccum pspPerfAccum;
void pspPerfLogTick(void);

struct PspAudioStats
{
	int decodeTid, mixTid;
	unsigned int sfxUsed, sfxTotal, sfxHits, sfxMisses, sfxEvicts;
};
void pspGetAudioStats(PspAudioStats *out, bool reset);
