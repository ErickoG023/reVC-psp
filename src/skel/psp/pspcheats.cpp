// Lightweight in-game Cheat / Dev overlay menu for the PSP port.
// Open/close: hold L + R and press Start (not in menus, cutscenes, fades or dialogs).
// (L + R + Select is reserved for toggling the live FPS HUD.)
// Controls: Up/Down select, Left/Right change value, L/R switch category tab,
// Cross apply/toggle, Circle or Triangle close.
// Zero per-frame cost when closed and zero heap allocations; session-only toggles.
#ifdef PSP
#include <pspctrl.h>
#include "common.h"
#include "crossplatform.h"
#include "Font.h"
#include "Sprite2d.h"
#include "Frontend.h"
#include "CutsceneMgr.h"
#include "PlayerPed.h"
#include "World.h"
#include "Streaming.h"
#include "ModelIndices.h"
#include "VehicleModelInfo.h"
#include "Automobile.h"
#include "Bike.h"
#include "Hud.h"
#include "General.h"
#include "Camera.h"
#include "Clock.h"
#include "Weather.h"
#include "Wanted.h"
#include "Radar.h"
#include "Game.h"
#include "Weapon.h"
#include "WeaponInfo.h"
#include "Timer.h"
#include "psptune.h"
#include "Pools.h"
#include "CarCtrl.h"
#include "PathFind.h"
#include "main.h"
#include "Coronas.h"
#include "Sprite.h"
#include "Script.h"
#include "Object.h"
#include "ModelInfo.h"
#include <strings.h>

// the game's own cheats (Pad.cpp)
void HealthCheat();
void ArmourCheat();
void WeaponCheat1();
void WeaponCheat2();
void WeaponCheat3();
void WantedLevelDownCheat();
extern RwUInt32 gGameState;

enum {
	TAB_PLAYER = 0,
	TAB_VEHICLE,
	TAB_WORLD,
	TAB_TELEPORT,
	TAB_MISSIONS,
	TAB_COUNT
};
static const char *tabNames[TAB_COUNT] = { "PLAYER", "VEHICLE", "WORLD", "WARP", "MISSIONS" };

// Verified against real PC v1.0 main.scm (97 missions) & re3.cpp missions[] table.
// Heavy benchmark missions listed first (*), followed by remaining playable story missions
// (M00 INITIAL, M01 INTRO, M02 HOTEL, and M36..M50 property-buy scripts intentionally excluded).
struct MissionEntry {
	int id;
	const char *title;
	const char *scriptName;
};
static const MissionEntry missionList[] = {
	// Heavy / benchmark missions first
	{ 24, "* The Job",                "BANKJO4" },
	{ 10, "* Sir, Yes Sir!",          "COL_4"   },
	{ 11, "* All Hands On Deck!",     "COL_5"   },
	{ 13, "* Phnom Penh '86",         "BARON2"  },
	{ 16, "* Rub Out",                "BARON5"  },
	{ 17, "* Death Row",              "KENT1"   },
	{ 19, "* Demolition Man",         "SERG3"   },
	{ 33, "* Cop Land",               "PROTEC3" },
	{ 51, "* Cap the Collector",      "CAP_1"   },
	{ 52, "* Keep Your Friends Close","FIN_1"   },
	// Remaining playable story missions (M03..M35)
	{  3, "The Party",                "LAWYER1" },
	{  4, "Back Alley Brawl",         "LAWYER2" },
	{  5, "Jury Fury",                "LAWYER3" },
	{  6, "Riot",                     "LAWYER4" },
	{  7, "Treacherous Swine",        "GENERL1" },
	{  8, "Mall Shootout",            "COL2"    },
	{  9, "Guardian Angels",          "GENERL3" },
	{ 12, "The Chase",                "BARON1"  },
	{ 14, "The Fastest Boat",         "BARON3"  },
	{ 15, "Supply & Demand",          "BARON4"  },
	{ 18, "Four Iron",                "SERG1"   },
	{ 20, "Two Bit Hit",              "SERG2"   },
	{ 21, "No Escape?",               "BANKJO1" },
	{ 22, "The Shootist",             "BANKJO2" },
	{ 23, "The Driver",               "BANKJO3" },
	{ 25, "Gun Runner",               "PHIL1"   },
	{ 26, "Boomshine Saigon",         "PHIL2"   },
	{ 27, "Recruitment Drive",        "PORNO1"  },
	{ 28, "Dildo Dodo",               "PORNO2"  },
	{ 29, "Martha's Mug Shot",        "PORNO3"  },
	{ 30, "G-Spotlight",              "PORNO4"  },
	{ 31, "Shakedown",                "PROTEC1" },
	{ 32, "Bar Brawl",                "PROTEC2" },
	{ 34, "Spilling the Beans",       "COUNT1"  },
	{ 35, "Hit the Courier",          "COUNT2"  },
};
#define NUM_MISSIONS (int)(sizeof(missionList)/sizeof(missionList[0]))
#define VISIBLE_ROWS 7

enum {
	// TAB_PLAYER
	PL_HEAL = 0,
	PL_WEAPONS,
	PL_GOD,
	PL_INF_AMMO,
	PL_CASH,
	PL_WANTED,
	PL_NEVER_WANTED,
	PL_COUNT,
	// TAB_VEHICLE
	VH_SPAWN = 0,
	VH_REPAIR_FLIP,
	VH_BLOW_NEARBY,
	VH_CLEAR_TRAFFIC,
	VH_COUNT,
	// TAB_WORLD
	WD_WEATHER = 0,
	WD_TIME_PRESET,
	WD_TIME_STEP,
	WD_FREEZE_CLOCK,
	WD_CLEAR_AREA,
	WD_COUNT,
	// TAB_TELEPORT
	TP_WAYPOINT = 0,
	TP_OCEAN_VIEW,
	TP_CORTEZ_YACHT,
	TP_STARFISH,
	TP_EL_BANCO,
	TP_MALIBU,
	TP_NORTH_MALL,
	TP_LITTLE_HAVANA,
	TP_AIRPORT,
	TP_DOWNTOWN_VCN,
	TP_COUNT
};

static int tabCounts[TAB_COUNT] = { PL_COUNT, VH_COUNT, WD_COUNT, TP_COUNT, NUM_MISSIONS };

static bool menuOpen;
static int curTab;
static int tabSel[TAB_COUNT];
static int tabScroll[TAB_COUNT];
static int weaponSet;
static int wantedSel;
static int carSel;
static int weatherSel;
static int timeSel = 1; // 12:00
static uint32 oldButtons;
static char message[64];
static uint32 messageTime;

// Session-only cheat toggles (never written to savegames or reVC.ini)
static bool s_godMode;
static bool s_infAmmo;
static bool s_neverWanted;
static bool s_freezeClock;
static uint8 s_freezeH = 12, s_freezeM = 0;
static uint32 s_lastGameTime;

static const char *weaponSetNames[] = { "Set 1 (Light)", "Set 2 (Heavy)", "Set 3 (Nutter)" };

struct WeatherOpt { int16 type; const char *name; };
static const WeatherOpt weatherOpts[] = {
	{ -1,                "AUTO" },
	{ WEATHER_EXTRA_SUNNY, "EXTRA SUNNY" },
	{ WEATHER_SUNNY,     "SUNNY" },
	{ WEATHER_CLOUDY,    "CLOUDY" },
	{ WEATHER_RAINY,     "RAINY" },
	{ WEATHER_FOGGY,     "FOGGY" },
	{ WEATHER_HURRICANE, "HURRICANE" },
};
#define NUM_WEATHER_OPTS (int)(sizeof(weatherOpts)/sizeof(weatherOpts[0]))

struct TimeOpt { uint8 h, m; const char *name; };
static const TimeOpt timeOpts[] = {
	{  7,  0, "07:00" },
	{ 12,  0, "12:00" },
	{ 17, 30, "17:30" },
	{ 20,  0, "20:00" },
	{ 23, 30, "23:30" },
	{  3,  0, "03:00" },
};
#define NUM_TIME_OPTS (int)(sizeof(timeOpts)/sizeof(timeOpts[0]))

// Verified from /data/maps/**/*.ipl, paths.ipl exterior car nodes, and psp_perf4.log
struct TeleportSpot { const char *name; float x, y, z; };
static const TeleportSpot teleportSpots[] = {
	{ "Ocean View Hotel",      223.0f, -1276.0f, 11.5f }, // spawn baseline (psp_perf4.log / oceandrv.ipl)
	{ "Cortez Yacht / Marina", -238.0f, -1359.0f,  8.0f }, // washints pierentrance02 / psp_perf4.log
	{ "Starfish Island",       -446.6f,  -473.6f, 10.1f }, // starisl.ipl / paths.ipl car node
	{ "El Banco (Plaza)",      -854.9f,  -349.3f,  9.9f }, // littleha/bank ext. paths.ipl car node
	{ "Malibu Club",            487.3f,  -104.3f,  9.5f }, // CLUB.ipl / paths.ipl car node
	{ "North Point Mall",       291.5f,  1071.8f, 12.1f }, // mall.ipl / paths.ipl car node
	{ "Little Havana",        -1058.0f,  -474.0f, 11.0f }, // convoy road (psp_perf4.log / littleha.ipl)
	{ "Airport Terminal",     -1433.3f,  -831.2f, 13.6f }, // airport.ipl / paths.ipl car node
	{ "Downtown (VCN Rd)",     -674.8f,   693.6f,  9.9f }, // downtows.ipl / paths.ipl car node
};
#define NUM_TELEPORTS (int)(sizeof(teleportSpots)/sizeof(teleportSpots[0]))

// Curated favorites first for fast testing, followed by remaining drivable VC vehicles
struct CheatCar { int id; const char *name; };
static CheatCar cars[] = {
	{ MI_RHINO, "Rhino (tank)" }, { MI_CHEETAH, "Cheetah" }, { MI_INFERNUS, "Infernus" },
	{ MI_PCJ600, "PCJ-600 (bike)" }, { MI_MAVERICK, "Maverick (heli)" }, { MI_BARRACKS, "Barracks OL" },
	{ MI_PATRIOT, "Patriot" }, { MI_ADMIRAL, "Admiral" }, { MI_FAGGIO, "Faggio (bike)" },
	{ MI_BANSHEE, "Banshee" }, { MI_COMET, "Comet" }, { MI_STINGER, "Stinger" },
	{ MI_DELUXO, "Deluxo" }, { MI_PHEONIX, "Phoenix" }, { MI_SABRE, "Sabre" },
	{ MI_SABRETUR, "Sabre Turbo" }, { MI_STALLION, "Stallion" }, { MI_VOODOO, "Voodoo" },
	{ MI_ESPERANT, "Esperanto" }, { MI_HERMES, "Hermes" }, { MI_CUBAN, "Cuban Hermes" },
	{ MI_HOTRING, "Hotring Racer" }, { MI_HOTRINA, "Hotring Racer 2" }, { MI_HOTRINB, "Hotring Racer 3" },
	{ MI_BLOODRA, "Bloodring Banger" }, { MI_BLOODRB, "Bloodring Banger 2" },
	{ MI_SENTINEL, "Sentinel" }, { MI_SENTXS, "Sentinel XS" }, { MI_WASHING, "Washington" },
	{ MI_STRETCH, "Stretch" }, { MI_LANDSTAL, "Landstalker" }, { MI_IDAHO, "Idaho" },
	{ MI_PEREN, "Perennial" }, { MI_MANANA, "Manana" }, { MI_MOONBEAM, "Moonbeam" },
	{ MI_GLENDALE, "Glendale" }, { MI_OCEANIC, "Oceanic" }, { MI_WALTON, "Walton" },
	{ MI_REGINA, "Regina" }, { MI_VIRGO, "Virgo" }, { MI_GREENWOO, "Greenwood" },
	{ MI_BLISTAC, "Blista Compact" }, { MI_RANCHER, "Rancher" }, { MI_SANDKING, "Sandking" },
	{ MI_MESA, "Mesa Grande" }, { MI_BFINJECT, "BF Injection" }, { MI_BOBCAT, "Bobcat" },
	{ MI_TAXI, "Taxi" }, { MI_CABBIE, "Cabbie" }, { MI_ZEBRA, "Zebra Cab" },
	{ MI_KAUFMAN, "Kaufman Cab" }, { MI_POLICE, "Police" }, { MI_VICECHEE, "Vice Squad Cheetah" },
	{ MI_FBICAR, "FBI Washington" }, { MI_FBIRANCH, "FBI Rancher" }, { MI_ENFORCER, "Enforcer" },
	{ MI_AMBULAN, "Ambulance" }, { MI_FIRETRUCK, "Firetruck" }, { MI_SECURICA, "Securicar" },
	{ MI_ROMERO, "Romero's Hearse" }, { MI_LOVEFIST, "Love Fist" }, { MI_MRWHOOP, "Mr Whoopee" },
	{ MI_PONY, "Pony" }, { MI_RUMPO, "Rumpo" }, { MI_BURRITO, "Burrito" },
	{ MI_GANGBUR, "Gang Burrito" }, { MI_SPAND, "Spand Express" }, { MI_TOPFUN, "Top Fun" },
	{ MI_BOXVILLE, "Boxville" }, { MI_BENSON, "Benson" }, { MI_MULE, "Mule" },
	{ MI_YANKEE, "Yankee" }, { MI_FLATBED, "Flatbed" }, { MI_PACKER, "Packer" },
	{ MI_LINERUN, "Linerunner" }, { MI_TRASH, "Trashmaster" }, { MI_BUS, "Bus" },
	{ MI_COACH, "Coach" }, { MI_CADDY, "Caddy" }, { MI_BAGGAGE, "Baggage Handler" },
	{ MI_FREEWAY, "Freeway (bike)" }, { MI_SANCHEZ, "Sanchez (bike)" },
	{ MI_ANGEL, "Angel (bike)" }, { MI_PIZZABOY, "Pizza Boy (bike)" },
	{ MI_POLMAV, "Police Maverick (heli)" }, { MI_VCNMAV, "VCN Maverick (heli)" },
	{ MI_SPARROW, "Sparrow (heli)" }, { MI_SEASPAR, "Sea Sparrow (heli)" }, { MI_HUNTER, "Hunter (heli)" },
};
#define NUM_CARS (int)(sizeof(cars)/sizeof(cars[0]))

// Keep fxTest symbol/names for existing black-squares diagnostic hooks
static const char *fxTestNames[] = {
	"off (normal)",
	"1: no smoke",
	"2: smoke + glows without picture",
	"3: smoke + glows new method",
	"4: no light glows",
	"5: test pictures",
};

static void
showMessage(const char *msg)
{
	strncpy(message, msg, sizeof(message) - 1);
	message[sizeof(message) - 1] = '\0';
	messageTime = CTimer::GetTimeInMillisecondsPauseMode();
}

static void
resetSessionToggles(void)
{
	CPlayerPed *pl = FindPlayerPed();
	if(pl){
		if(s_godMode){
			pl->bBulletProof = false;
			pl->bFireProof = false;
			pl->bCollisionProof = false;
			pl->bMeleeProof = false;
			pl->bExplosionProof = false;
		}
		if(s_neverWanted && pl->m_pWanted)
			pl->m_pWanted->m_bIgnoredByCops = false;
	}
	s_godMode = false;
	s_infAmmo = false;
	s_neverWanted = false;
	s_freezeClock = false;
	weatherSel = 0;
}

static void
tickActiveToggles(void)
{
	if(gGameState != GS_PLAYING_GAME){
		if(s_godMode || s_infAmmo || s_neverWanted || s_freezeClock)
			resetSessionToggles();
		s_lastGameTime = 0;
		return;
	}
	uint32 now = CTimer::GetTimeInMilliseconds();
	if(now < s_lastGameTime)
		resetSessionToggles();
	s_lastGameTime = now;

	if(!s_godMode && !s_infAmmo && !s_neverWanted && !s_freezeClock)
		return;

	CPlayerPed *pl = FindPlayerPed();
	if(pl == nil)
		return;
	if(s_godMode){
		CPlayerInfo &pi = CWorld::Players[CWorld::PlayerInFocus];
		pl->m_fHealth = (float)pi.m_nMaxHealth;
		pl->m_fArmour = (float)pi.m_nMaxArmour;
		pl->bBulletProof = true;
		pl->bFireProof = true;
		pl->bCollisionProof = true;
		pl->bMeleeProof = true;
		pl->bExplosionProof = true;
	}
	if(s_infAmmo){
		CWeapon *w = pl->GetWeapon();
		if(w && w->m_eWeaponType != WEAPONTYPE_UNARMED && w->m_eWeaponType != WEAPONTYPE_CAMERA && !w->IsTypeMelee()){
			CWeaponInfo *wi = CWeaponInfo::GetWeaponInfo(w->m_eWeaponType);
			if(wi && wi->m_nAmountofAmmunition > 0 && w->m_nAmmoInClip < wi->m_nAmountofAmmunition)
				w->m_nAmmoInClip = wi->m_nAmountofAmmunition;
			if(w->m_nAmmoTotal < 999)
				w->m_nAmmoTotal = 999;
		}
	}
	if(s_neverWanted && pl->m_pWanted){
		if(pl->m_pWanted->GetWantedLevel() != 0)
			pl->m_pWanted->CheatWantedLevel(0);
		pl->m_pWanted->m_bIgnoredByCops = true;
	}
	if(s_freezeClock)
		CClock::SetGameClock(s_freezeH, s_freezeM);
}

static void
repairAndFlipCar(CVehicle *veh)
{
	if(veh == nil)
		return;
	veh->m_fHealth = 1000.0f;
	if(veh->m_vehType == VEHICLE_TYPE_CAR){
		CAutomobile *a = (CAutomobile*)veh;
		a->Damage.SetEngineStatus(0);
		for(int32 i = 0; i < 4; i++)
			a->Damage.SetWheelStatus(i, WHEEL_STATUS_OK);
	}
	if(veh->GetUp().z < 0.7f){
		CVector fwd = veh->GetForward();
		float hdg = CGeneral::GetATanOfXY(fwd.x, fwd.y) - HALFPI;
		CVector p = veh->GetPosition();
		p.z += 0.8f;
		veh->SetOrientation(0.0f, 0.0f, hdg);
		veh->SetPosition(p);
		veh->SetMoveSpeed(0.0f, 0.0f, 0.0f);
		veh->SetTurnSpeed(0.0f, 0.0f, 0.0f);
	}
}

static void
clearAmbientArea(bool clearCars, bool clearPeds)
{
	CPlayerPed *pl = FindPlayerPed();
	CVehicle *pVeh = pl && pl->InVehicle() ? pl->m_pMyVehicle : nil;
	int removed = 0;
	if(clearCars){
		int n = CPools::GetVehiclePool()->GetSize();
		for(int i = 0; i < n; i++){
			CVehicle *v = CPools::GetVehiclePool()->GetSlot(i);
			if(v == nil || v == pVeh || v->VehicleCreatedBy == MISSION_VEHICLE || v->GetStatus() == STATUS_PLAYER)
				continue;
			if(v->pDriver && v->pDriver->IsPlayer())
				continue;
			if(v->bRemoveFromWorld || v->bImBeingRendered)
				continue;
			CWorld::Remove(v);
			delete v;
			removed++;
		}
	}
	if(clearPeds){
		int n = CPools::GetPedPool()->GetSize();
		for(int i = 0; i < n; i++){
			CPed *p = CPools::GetPedPool()->GetSlot(i);
			if(p == nil || p == pl || p->IsPlayer() || p->CharCreatedBy == MISSION_CHAR)
				continue;
			if(p->InVehicle() && p->m_pMyVehicle && p->m_pMyVehicle->VehicleCreatedBy == MISSION_VEHICLE)
				continue;
			if(p->bRemoveFromWorld || p->bImBeingRendered)
				continue;
			CWorld::Remove(p);
			delete p;
			removed++;
		}
	}
	char buf[48];
	snprintf(buf, sizeof(buf), "Cleared %d ambient entities", removed);
	showMessage(buf);
}

static void
blowUpNearbyCars(void)
{
	CPlayerPed *pl = FindPlayerPed();
	if(pl == nil)
		return;
	CVehicle *pVeh = pl->InVehicle() ? pl->m_pMyVehicle : nil;
	CVector pPos = pl->GetPosition();
	int count = 0;
	int n = CPools::GetVehiclePool()->GetSize();
	for(int i = 0; i < n; i++){
		CVehicle *v = CPools::GetVehiclePool()->GetSlot(i);
		if(v == nil || v == pVeh || v->bRenderScorched)
			continue;
		if((v->GetPosition() - pPos).MagnitudeSqr() <= SQR(120.0f)){
			v->BlowUpCar(nil);
			count++;
		}
	}
	char buf[48];
	snprintf(buf, sizeof(buf), "Blew up %d nearby cars", count);
	showMessage(buf);
}

static void
spawnCar(int model)
{
	CPlayerPed *player = FindPlayerPed();
	if(player == nil)
		return;
#ifndef N3DS
	rw::psp::inSystemDialog = 1;
#endif
	CStreaming::RequestModel(model, STREAMFLAGS_DONT_REMOVE);
	CStreaming::LoadAllRequestedModels(false);
#ifndef N3DS
	rw::psp::inSystemDialog = 0;
#endif
	if(CStreaming::ms_aInfoForModel[model].m_loadState != STREAMSTATE_LOADED){
		showMessage("Not enough memory for that car here");
		return;
	}
	CStreaming::SetModelIsDeletable(model);
	CStreaming::SetModelTxdIsDeletable(model);

	CEntity *ref = player->InVehicle() && player->m_pMyVehicle ? (CEntity*)player->m_pMyVehicle : (CEntity*)player;
	CVector fwd = ref->GetForward();
	fwd.z = 0.0f;
	fwd.Normalise();
	float ahead = player->InVehicle() ? 8.5f : 5.5f;
	CVector pos = ref->GetPosition() + fwd * ahead;
	bool found = false;
	float z = CWorld::FindGroundZFor3DCoord(pos.x, pos.y, pos.z + 5.0f, &found);
	pos.z = (found ? z : pos.z) + 1.5f;

	CVehicleModelInfo *mi = (CVehicleModelInfo*)CModelInfo::GetModelInfo(model);
	CVehicle *veh;
	if(mi->m_vehicleType == VEHICLE_TYPE_BIKE)
		veh = new CBike(model, RANDOM_VEHICLE);
	else
		veh = new CAutomobile(model, RANDOM_VEHICLE);
	if(veh == nil){
		showMessage("Too many cars around");
		return;
	}
	veh->SetPosition(pos);
	veh->SetHeading(CGeneral::GetATanOfXY(fwd.x, fwd.y) - HALFPI);
	veh->SetStatus(STATUS_ABANDONED);
	veh->m_nDoorLock = CARLOCK_UNLOCKED;
	CWorld::Add(veh);
	showMessage("Vehicle spawned");
}

static void
safeTeleport(float tx, float ty, float tz, bool hasFallbackZ, const char *label)
{
	CPlayerPed *pl = FindPlayerPed();
	if(pl == nil)
		return;
	CEntity *ent = (pl->InVehicle() && pl->m_pMyVehicle) ? (CEntity*)pl->m_pMyVehicle : (CEntity*)pl;
	CGame::currArea = AREA_MAIN_MAP;
	pl->m_area = AREA_MAIN_MAP;
	ent->m_area = AREA_MAIN_MAP;
#ifndef N3DS
	rw::psp::inSystemDialog = 1;
#endif
	CStreaming::RemoveBuildingsNotInArea(AREA_MAIN_MAP);
	CVector tp(tx, ty, hasFallbackZ ? tz : 20.0f);
	CStreaming::LoadScene(tp);
	CStreaming::LoadSceneCollision(tp);
	bool found = false;
	float gz = CWorld::FindGroundZFor3DCoord(tx, ty, 120.0f, &found);
	if(!found && hasFallbackZ)
		gz = tz;
	else if(!found)
		gz = CWorld::FindGroundZForCoord(tx, ty);
#ifndef N3DS
	rw::psp::inSystemDialog = 0;
#endif
	float zOff = ent->GetDistanceFromCentreOfMassToBaseOfModel();
	if(zOff < 0.8f)
		zOff = pl->InVehicle() ? 1.5f : 1.0f;
	CVector dst(tx, ty, gz + zOff + 0.35f);
	if(pl->InVehicle() && pl->m_pMyVehicle){
		CVehicle *v = pl->m_pMyVehicle;
		v->Teleport(dst);
		v->SetMoveSpeed(0.0f, 0.0f, 0.0f);
		v->SetTurnSpeed(0.0f, 0.0f, 0.0f);
	}else{
		pl->Teleport(dst);
		pl->SetMoveSpeed(0.0f, 0.0f, 0.0f);
		pl->SetTurnSpeed(0.0f, 0.0f, 0.0f);
	}
	TheCamera.SetCameraDirectlyBehindForFollowPed_CamOnAString();
	TheCamera.RestoreWithJumpCut();
	char buf[64];
	snprintf(buf, sizeof(buf), "Warped: %s", label);
	showMessage(buf);
}

// testing aid (autostart.txt "drive"): put the player in a car that
// drives itself around town, the camera follows it
void
pspTestDrive(void)
{
	CPlayerPed *player = FindPlayerPed();
	if(player == nil || player->InVehicle())
		return;
	extern char pspTestDriveModelName[24];
	int model = MI_INFERNUS;
	if(pspTestDriveModelName[0]){
		int32 id;
		if(CModelInfo::GetModelInfo(pspTestDriveModelName, &id))
			model = id;
	}
	spawnCar(model);
	CVehicle *veh = nil;
	float best = 1e9f;
	int n = CPools::GetVehiclePool()->GetSize();
	for(int i = 0; i < n; i++){
		CVehicle *v = CPools::GetVehiclePool()->GetSlot(i);
		if(v == nil || v->GetModelIndex() != model) continue;
		float d = (v->GetPosition() - player->GetPosition()).MagnitudeSqr();
		if(d < best){ best = d; veh = v; }
	}
	if(veh == nil)
		return;
	int node = ThePaths.FindNodeClosestToCoors(player->GetPosition(), PATH_CAR, 200.0f);
	if(node >= 0){
		CVector np = ThePaths.m_pathNodes[node].GetPosition();
		bool found;
		float z = CWorld::FindGroundZFor3DCoord(np.x, np.y, np.z + 3.0f, &found);
		veh->Teleport(CVector(np.x, np.y, (found ? z : np.z) + 1.0f));
	}
	veh->bExplosionProof = veh->bBulletProof = veh->bFireProof = veh->bCollisionProof = veh->bMeleeProof = true;
	player->SetObjective(OBJECTIVE_ENTER_CAR_AS_DRIVER, veh);
	player->WarpPedIntoCar(veh);
	veh->SetStatus(STATUS_PHYSICS);
	veh->bEngineOn = true;
	veh->AutoPilot.m_nCarMission = MISSION_CRUISE;
	extern int pspTestDriveSpeed;
	veh->AutoPilot.m_nCruiseSpeed = pspTestDriveSpeed;
	if(pspTestDriveSpeed == 0)
		veh->AutoPilot.m_nCarMission = MISSION_NONE;
	extern int pspTestPlayerDrives;
	if(pspTestPlayerDrives)
		veh->SetStatus(STATUS_PLAYER);
	veh->AutoPilot.m_nDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
	CCarCtrl::JoinCarWithRoadSystem(veh);
	debug("DRIVE started\n");
}

static void
clampScroll(int tab)
{
	int cnt = tabCounts[tab];
	int sel = tabSel[tab];
	int &top = tabScroll[tab];
	if(cnt <= VISIBLE_ROWS){
		top = 0;
		return;
	}
	if(sel < top)
		top = sel;
	else if(sel >= top + VISIBLE_ROWS)
		top = sel - VISIBLE_ROWS + 1;
	int maxTop = cnt - VISIBLE_ROWS;
	if(top < 0) top = 0;
	if(top > maxTop) top = maxTop;
}

// Safely remove M00 (INITIAL) bridge hurricane barriers ($7120/$7124/$7128)
// if they still exist in early saves so West Island missions (e.g. The Job,
// Sir Yes Sir!) are never blocked when jumped into directly.
static int
unlockBridgeBarriers(void)
{
	static const uint32 kBarrierGlobals[3] = { 7120u, 7124u, 7128u };
	int removed = 0;
	for(int i = 0; i < 3; i++){
		uint32 off = kBarrierGlobals[i];
		if(off + sizeof(int32) > SIZE_MAIN_SCRIPT)
			continue;
		int32 handle = *(int32*)&CTheScripts::ScriptSpace[off];
		if(handle <= 0)
			continue;
		CObject *obj = CPools::GetObjectPool()->GetAt(handle);
		if(obj == nil || obj->bRemoveFromWorld)
			continue;
		CBaseModelInfo *mi = CModelInfo::GetModelInfo(obj->GetModelIndex());
		if(mi == nil || mi->GetModelName() == nil)
			continue;
		const char *nm = mi->GetModelName();
		if(strcasecmp(nm, "nt_roadblockci") != 0 &&
		   strcasecmp(nm, "nt_roadblockgf") != 0 &&
		   strcasecmp(nm, "wsh_roadblock") != 0)
			continue;
		CWorld::Remove(obj);
		CWorld::RemoveReferencesToDeletedObject(obj);
		delete obj;
		*(int32*)&CTheScripts::ScriptSpace[off] = 0;
		removed++;
	}
	return removed;
}

static void
launchSelectedMission(int listIdx)
{
	if(listIdx < 0 || listIdx >= NUM_MISSIONS)
		return;
	if(gGameState != GS_PLAYING_GAME){
		showMessage("Blocked: not in gameplay");
		return;
	}
	if(CCutsceneMgr::IsRunning() || CCutsceneMgr::IsCutsceneProcessing()){
		showMessage("Blocked: cutscene running");
		return;
	}
	if(TheCamera.GetScreenFadeStatus() != FADE_0){
		showMessage("Blocked: screen fading");
		return;
	}
	CPlayerInfo &pi = CWorld::Players[CWorld::PlayerInFocus];
	CPlayerPed *pl = FindPlayerPed();
	if(pl == nil || pi.m_WBState != WBSTATE_PLAYING ||
	   pl->GetPedState() == PED_DEAD || pl->GetPedState() == PED_ARRESTED){
		showMessage("Blocked: player wasted/busted");
		return;
	}
	const MissionEntry &me = missionList[listIdx];
	if(me.id < 0 || me.id >= CTheScripts::NumberOfMissionScripts){
		showMessage("Blocked: invalid mission ID");
		return;
	}

	menuOpen = false;
#ifndef N3DS
	rw::psp::geFlushFreesNow();
#endif
	int barriers = unlockBridgeBarriers();
	pspMissionSelectorUsed = true;
	extern bool pspAutosavePending;
	pspAutosavePending = false;
	pspLogMissionLaunch(me.id, me.scriptName, barriers);
	CTheScripts::SwitchToMission(me.id);
	showMessage("TEST MODE: do not overwrite main save");
}

static void
applyItem(void)
{
	CPlayerPed *pl = FindPlayerPed();
	if(pl == nil)
		return;
	int s = tabSel[curTab];
	switch(curTab){
	case TAB_PLAYER:
		switch(s){
		case PL_HEAL:
			HealthCheat();
			ArmourCheat();
			if(pl->InVehicle() && pl->m_pMyVehicle)
				repairAndFlipCar(pl->m_pMyVehicle);
			showMessage("Health, armor & car restored");
			break;
		case PL_WEAPONS:
			if(weaponSet == 0) WeaponCheat1();
			else if(weaponSet == 1) WeaponCheat2();
			else WeaponCheat3();
			showMessage(weaponSetNames[weaponSet]);
			break;
		case PL_GOD:
			s_godMode = !s_godMode;
			if(!s_godMode){
				pl->bBulletProof = false;
				pl->bFireProof = false;
				pl->bCollisionProof = false;
				pl->bMeleeProof = false;
				pl->bExplosionProof = false;
			}
			showMessage(s_godMode ? "God mode ON" : "God mode OFF");
			break;
		case PL_INF_AMMO:
			s_infAmmo = !s_infAmmo;
			showMessage(s_infAmmo ? "Infinite ammo ON" : "Infinite ammo OFF");
			break;
		case PL_CASH:
			CWorld::Players[CWorld::PlayerInFocus].m_nMoney += 100000;
			showMessage("+$100,000 added");
			break;
		case PL_WANTED:
			if(pl->m_pWanted){
				if(wantedSel == 0)
					WantedLevelDownCheat();
				else
					pl->m_pWanted->CheatWantedLevel(wantedSel);
			}
			{
				char buf[32];
				snprintf(buf, sizeof(buf), "Wanted set to %d", wantedSel);
				showMessage(buf);
			}
			break;
		case PL_NEVER_WANTED:
			s_neverWanted = !s_neverWanted;
			if(pl->m_pWanted){
				if(s_neverWanted){
					pl->m_pWanted->CheatWantedLevel(0);
					pl->m_pWanted->m_bIgnoredByCops = true;
				}else
					pl->m_pWanted->m_bIgnoredByCops = false;
			}
			showMessage(s_neverWanted ? "Never wanted ON" : "Never wanted OFF");
			break;
		}
		break;

	case TAB_VEHICLE:
		switch(s){
		case VH_SPAWN:
			spawnCar(cars[carSel].id);
			break;
		case VH_REPAIR_FLIP:
			if(pl->InVehicle() && pl->m_pMyVehicle){
				repairAndFlipCar(pl->m_pMyVehicle);
				showMessage("Vehicle repaired & flipped");
			}else
				showMessage("Enter a vehicle first");
			break;
		case VH_BLOW_NEARBY:
			blowUpNearbyCars();
			break;
		case VH_CLEAR_TRAFFIC:
			clearAmbientArea(true, false);
			break;
		}
		break;

	case TAB_WORLD:
		switch(s){
		case WD_WEATHER:
			if(weatherOpts[weatherSel].type < 0){
				CWeather::ReleaseWeather();
				showMessage("Weather: AUTO");
			}else{
				CWeather::ForceWeatherNow(weatherOpts[weatherSel].type);
				char buf[48];
				snprintf(buf, sizeof(buf), "Weather: %s", weatherOpts[weatherSel].name);
				showMessage(buf);
			}
			break;
		case WD_TIME_PRESET:
			CClock::SetGameClock(timeOpts[timeSel].h, timeOpts[timeSel].m);
			s_freezeH = timeOpts[timeSel].h;
			s_freezeM = timeOpts[timeSel].m;
			{
				char buf[32];
				snprintf(buf, sizeof(buf), "Time set to %s", timeOpts[timeSel].name);
				showMessage(buf);
			}
			break;
		case WD_TIME_STEP:
			{
				uint8 nh = (uint8)((CClock::GetHours() + 1) % 24);
				CClock::SetGameClock(nh, CClock::GetMinutes());
				s_freezeH = nh;
				s_freezeM = CClock::GetMinutes();
			}
			break;
		case WD_FREEZE_CLOCK:
			s_freezeClock = !s_freezeClock;
			s_freezeH = CClock::GetHours();
			s_freezeM = CClock::GetMinutes();
			showMessage(s_freezeClock ? "Clock frozen" : "Clock resumed");
			break;
		case WD_CLEAR_AREA:
			clearAmbientArea(true, true);
			break;
		}
		break;

	case TAB_TELEPORT:
		if(s == TP_WAYPOINT){
			if(CRadar::TargetMarkerId == -1){
				showMessage("No map waypoint set");
			}else{
				menuOpen = false;
				safeTeleport(CRadar::TargetMarkerPos.x, CRadar::TargetMarkerPos.y, 20.0f, false, "Waypoint");
			}
		}else{
			const TeleportSpot &sp = teleportSpots[s - 1];
			menuOpen = false;
			safeTeleport(sp.x, sp.y, sp.z, true, sp.name);
		}
		break;

	case TAB_MISSIONS:
		launchSelectedMission(s);
		break;
	}
}

// Called with the raw PSP buttons every frame. Returns true when the menu
// takes the input (the game then gets no buttons this frame).
bool
pspCheatMenuInput(uint32 b)
{
	uint32 pressed = b & ~oldButtons;
	oldButtons = b;

	tickActiveToggles();

	bool allowed = gGameState == GS_PLAYING_GAME &&
	               !FrontEndMenuManager.m_bMenuActive &&
	               !CCutsceneMgr::IsRunning() &&
	               TheCamera.GetScreenFadeStatus() == FADE_0 &&
	               FindPlayerPed() != nil;
#ifndef N3DS
	if(rw::psp::inSystemDialog)
		allowed = false;
#endif
	if(!allowed){
		menuOpen = false;
		return false;
	}

	bool combo = (b & PSP_CTRL_LTRIGGER) && (b & PSP_CTRL_RTRIGGER) && (pressed & PSP_CTRL_START);
	if(combo){
		menuOpen = !menuOpen;
		if(menuOpen){
			CPlayerPed *pl = FindPlayerPed();
			if(pl && pl->m_pWanted)
				wantedSel = Clamp(pl->m_pWanted->GetWantedLevel(), 0, 6);
		}
		return true;
	}
	if(!menuOpen)
		return false;

	// L / R switch category tabs (ignored on same frame as combo)
	if(pressed & PSP_CTRL_LTRIGGER){
		curTab = (curTab + TAB_COUNT - 1) % TAB_COUNT;
		clampScroll(curTab);
	}
	if(pressed & PSP_CTRL_RTRIGGER){
		curTab = (curTab + 1) % TAB_COUNT;
		clampScroll(curTab);
	}

	int cnt = tabCounts[curTab];
	if(pressed & PSP_CTRL_UP){
		tabSel[curTab] = (tabSel[curTab] + cnt - 1) % cnt;
		clampScroll(curTab);
	}
	if(pressed & PSP_CTRL_DOWN){
		tabSel[curTab] = (tabSel[curTab] + 1) % cnt;
		clampScroll(curTab);
	}

	int dir = (pressed & PSP_CTRL_RIGHT) ? 1 : (pressed & PSP_CTRL_LEFT) ? -1 : 0;
	if(dir){
		int s = tabSel[curTab];
		if(curTab == TAB_PLAYER){
			if(s == PL_WEAPONS) weaponSet = (weaponSet + 3 + dir) % 3;
			else if(s == PL_WANTED) wantedSel = (wantedSel + 7 + dir) % 7;
			else if(s == PL_GOD || s == PL_INF_AMMO || s == PL_NEVER_WANTED) applyItem();
		}else if(curTab == TAB_VEHICLE){
			if(s == VH_SPAWN) carSel = (carSel + NUM_CARS + dir) % NUM_CARS;
		}else if(curTab == TAB_WORLD){
			if(s == WD_WEATHER) weatherSel = (weatherSel + NUM_WEATHER_OPTS + dir) % NUM_WEATHER_OPTS;
			else if(s == WD_TIME_PRESET) timeSel = (timeSel + NUM_TIME_OPTS + dir) % NUM_TIME_OPTS;
			else if(s == WD_TIME_STEP){
				uint8 nh = (uint8)((CClock::GetHours() + 24 + dir) % 24);
				CClock::SetGameClock(nh, CClock::GetMinutes());
				s_freezeH = nh;
				s_freezeM = CClock::GetMinutes();
			}else if(s == WD_FREEZE_CLOCK) applyItem();
		}else if(curTab == TAB_MISSIONS){
			int ns = s + dir * VISIBLE_ROWS;
			if(ns < 0) ns = 0;
			if(ns >= cnt) ns = cnt - 1;
			tabSel[curTab] = ns;
			clampScroll(curTab);
		}
	}

	if(pressed & PSP_CTRL_CROSS)
		applyItem();
	if(pressed & (PSP_CTRL_CIRCLE | PSP_CTRL_TRIANGLE))
		menuOpen = false;
	return true;
}

void
pspCheatMessage(const char *msg)
{
	showMessage(msg);
}

bool
pspCheatMenuOpen(void)
{
	return menuOpen;
}

static void
printLine(float x, float y, const char *s, const CRGBA &col)
{
	wchar buf[96];
	AsciiToUnicode(s, buf);
	CFont::SetColor(col);
	CFont::PrintString(x, y, buf);
}

// squares hunt: the smoke picture drawn a few different ways, side by side
extern RwRaster *gpSmoke2Raster;
static void
quad(float x, float y, float s, RwRaster *ras, uint8 a, bool add)
{
	RwIm2DVertex v[4];
	float z = RwIm2DGetNearScreenZ(), rz = 1.0f/RwCameraGetNearClipPlane(Scene.camera);
	float xs[4] = { x, x, x+s, x+s }, ys[4] = { y, y+s, y+s, y }, us[4] = { 0, 0, 1, 1 }, vs[4] = { 0, 1, 1, 0 };
	for(int i = 0; i < 4; i++){
		RwIm2DVertexSetScreenX(&v[i], xs[i]);
		RwIm2DVertexSetScreenY(&v[i], ys[i]);
		RwIm2DVertexSetScreenZ(&v[i], z);
		RwIm2DVertexSetRecipCameraZ(&v[i], rz);
		RwIm2DVertexSetIntRGBA(&v[i], 255, 255, 255, a);
		RwIm2DVertexSetU(&v[i], us[i], rz);
		RwIm2DVertexSetV(&v[i], vs[i], rz);
	}
	RwRenderStateSet(rwRENDERSTATEZTESTENABLE, (void*)FALSE);
	RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)(add ? rwBLENDONE : rwBLENDSRCALPHA));
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)(add ? rwBLENDONE : rwBLENDINVSRCALPHA));
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, ras);
	RwIm2DRenderPrimitive(rwPRIMTYPETRIFAN, v, 4);
}
static void
drawTestPictures(void)
{
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
	CSprite2d::DrawRect(CRect(SCREEN_SCALE_X(5.0f), SCREEN_SCALE_Y(30.0f), SCREEN_SCALE_X(400.0f), SCREEN_SCALE_Y(110.0f)), CRGBA(60, 60, 140, 255));
	float s = SCREEN_SCALE_X(64.0f), y = SCREEN_SCALE_Y(38.0f);
	quad(SCREEN_SCALE_X(10.0f), y, s, gpSmoke2Raster, 255, false);
	quad(SCREEN_SCALE_X(80.0f), y, s, gpSmoke2Raster, 100, false);
	rw::psp::im2DThrough = 1;
	quad(SCREEN_SCALE_X(150.0f), y, s, gpSmoke2Raster, 255, false);
	rw::psp::im2DThrough = 0;
	quad(SCREEN_SCALE_X(220.0f), y, s, RwTextureGetRaster(gpCoronaTexture[0]), 255, true);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, gpSmoke2Raster);
	CSprite::RenderOneXLUSprite(SCREEN_SCALE_X(322.0f), y + s*0.5f, RwIm2DGetNearScreenZ(), s*0.5f, s*0.5f,
		255, 255, 255, 255, 1.0f/RwCameraGetNearClipPlane(Scene.camera), 255);
	RwRenderStateSet(rwRENDERSTATESRCBLEND, (void*)rwBLENDSRCALPHA);
	RwRenderStateSet(rwRENDERSTATEDESTBLEND, (void*)rwBLENDINVSRCALPHA);
	RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
}

void
pspCheatMenuDraw(void)
{
	if(rw::psp::fxTest == 5)
		drawTestPictures();
	bool showMsg = message[0] && CTimer::GetTimeInMillisecondsPauseMode() - messageTime < 3500;
	if(!menuOpen && !showMsg && rw::psp::fxTest == 0)
		return;

	CFont::SetBackgroundOff();
	CFont::SetPropOn();
	CFont::SetJustifyOff();
	CFont::SetRightJustifyOff();
	CFont::SetCentreOff();
	CFont::SetWrapx(SCREEN_WIDTH);
	CFont::SetFontStyle(FONT_STANDARD);
	CFont::SetDropShadowPosition(1);
	CFont::SetDropColor(CRGBA(0, 0, 0, 255));

	if(menuOpen){
		int cnt = tabCounts[curTab];
		int sel = tabSel[curTab];
		clampScroll(curTab);
		int top = tabScroll[curTab];
		int vis = cnt < VISIBLE_ROWS ? cnt : VISIBLE_ROWS;

		// Direct 480x272 screen-pixel geometry (leaves right ~106 px open for HUD/FPS/world)
		const float px0 = 14.0f;
		const float py0 = 14.0f;
		const float px1 = 374.0f;
		const float py1 = 248.0f;
		const float headerH = 24.0f;
		const float tabY = py0 + headerH + 3.0f;
		const float tabH = 21.0f;
		const float listY = tabY + tabH + 5.0f;
		const float rowH = 22.0f;
		const float footY = py1 - 22.0f;

		RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);

		// Main high-contrast dark backdrop + crisp 1 px border
		CSprite2d::DrawRect(CRect(px0, py0, px1, py1), CRGBA(8, 10, 18, 228));
		CSprite2d::DrawRect(CRect(px0, py0, px1, py0 + 1.0f), CRGBA(255, 85, 165, 210));
		CSprite2d::DrawRect(CRect(px0, py1 - 1.0f, px1, py1), CRGBA(255, 85, 165, 180));
		CSprite2d::DrawRect(CRect(px0, py0, px0 + 1.0f, py1), CRGBA(255, 85, 165, 180));
		CSprite2d::DrawRect(CRect(px1 - 1.0f, py0, px1, py1), CRGBA(255, 85, 165, 180));

		// Header strip + accent underline
		CSprite2d::DrawRect(CRect(px0 + 1.0f, py0 + 1.0f, px1 - 1.0f, py0 + headerH), CRGBA(48, 10, 38, 238));
		CSprite2d::DrawRect(CRect(px0 + 1.0f, py0 + headerH - 2.0f, px1 - 1.0f, py0 + headerH), CRGBA(255, 75, 165, 255));

		// Category tab pill backgrounds
		const float tabPad = 6.0f;
		const float tabGap = 4.0f;
		const float tabW = ((px1 - px0) - tabPad * 2.0f - tabGap * (float)(TAB_COUNT - 1)) / (float)TAB_COUNT;
		for(int t = 0; t < TAB_COUNT; t++){
			float tx0 = px0 + tabPad + (float)t * (tabW + tabGap);
			float tx1 = tx0 + tabW;
			if(t == curTab){
				CSprite2d::DrawRect(CRect(tx0, tabY, tx1, tabY + tabH), CRGBA(215, 45, 125, 240));
				CSprite2d::DrawRect(CRect(tx0, tabY + tabH - 2.0f, tx1, tabY + tabH), CRGBA(255, 225, 70, 255));
			}else{
				CSprite2d::DrawRect(CRect(tx0, tabY, tx1, tabY + tabH), CRGBA(26, 30, 44, 220));
			}
		}

		// Row backgrounds (selected highlight bar + subtle alternating zebra tint)
		const float rowX0 = px0 + 6.0f;
		const float rowX1 = (cnt > VISIBLE_ROWS) ? (px1 - 12.0f) : (px1 - 6.0f);
		for(int v = 0; v < vis; v++){
			int idx = top + v;
			float ry0 = listY + (float)v * rowH;
			float ry1 = ry0 + rowH - 2.0f;
			if(idx == sel){
				CSprite2d::DrawRect(CRect(rowX0, ry0, rowX1, ry1), CRGBA(210, 42, 120, 232));
				CSprite2d::DrawRect(CRect(rowX0, ry0, rowX0 + 3.0f, ry1), CRGBA(255, 225, 70, 255));
			}else if(v & 1){
				CSprite2d::DrawRect(CRect(rowX0, ry0, rowX1, ry1), CRGBA(24, 28, 42, 130));
			}
		}

		// Vertical scrollbar when list exceeds VISIBLE_ROWS
		if(cnt > VISIBLE_ROWS){
			const float sbX0 = px1 - 8.0f;
			const float sbX1 = px1 - 4.0f;
			const float sbY0 = listY;
			const float sbH = rowH * (float)VISIBLE_ROWS - 2.0f;
			CSprite2d::DrawRect(CRect(sbX0, sbY0, sbX1, sbY0 + sbH), CRGBA(30, 34, 50, 210));
			float thumbH = sbH * ((float)VISIBLE_ROWS / (float)cnt);
			if(thumbH < 14.0f) thumbH = 14.0f;
			float frac = (float)top / (float)(cnt - VISIBLE_ROWS);
			float thumbY = sbY0 + frac * (sbH - thumbH);
			CSprite2d::DrawRect(CRect(sbX0, thumbY, sbX1, thumbY + thumbH), CRGBA(255, 215, 75, 240));
		}

		// Footer bar
		CSprite2d::DrawRect(CRect(px0 + 1.0f, footY - 1.0f, px1 - 1.0f, footY), CRGBA(255, 85, 165, 130));
		CSprite2d::DrawRect(CRect(px0 + 1.0f, footY, px1 - 1.0f, py1 - 1.0f), CRGBA(14, 17, 28, 235));

		// Header text + right-aligned scroll counter (e.g. 1/35)
		CFont::SetScale(SCREEN_SCALE_X(0.70f), SCREEN_SCALE_Y(1.02f));
		printLine(px0 + 8.0f, py0 + 3.0f,
			pspMissionSelectorUsed ? "DEV MENU [TEST MODE]" : "DEV / CHEAT MENU",
			pspMissionSelectorUsed ? CRGBA(255, 220, 75, 255) : CRGBA(255, 135, 200, 255));
		{
			char cntBuf[24];
			snprintf(cntBuf, sizeof(cntBuf), "%d/%d", sel + 1, cnt);
			CFont::SetRightJustifyOn();
			CFont::SetRightJustifyWrap(px0);
			printLine(px1 - 8.0f, py0 + 3.0f, cntBuf, CRGBA(255, 225, 95, 255));
			CFont::SetRightJustifyOff();
		}

		// Category tab labels (centered visually inside each pill)
		CFont::SetScale(SCREEN_SCALE_X(0.56f), SCREEN_SCALE_Y(0.86f));
		CFont::SetCentreOn();
		CFont::SetCentreSize(tabW);
		for(int t = 0; t < TAB_COUNT; t++){
			float tcx = px0 + tabPad + (float)t * (tabW + tabGap) + tabW * 0.5f;
			CRGBA tc = (t == curTab) ? CRGBA(255, 255, 255, 255) : CRGBA(185, 192, 208, 255);
			printLine(tcx, tabY + 3.0f, tabNames[t], tc);
		}
		CFont::SetCentreOff();

		// Visible item rows
		CFont::SetScale(SCREEN_SCALE_X(0.68f), SCREEN_SCALE_Y(1.02f));
		char line[96];
		for(int v = 0; v < vis; v++){
			int i = top + v;
			float ry = listY + (float)v * rowH + 2.0f;
			switch(curTab){
			case TAB_PLAYER:
				switch(i){
				case PL_HEAL:         strcpy(line, "Heal + Armor + Fix Car"); break;
				case PL_WEAPONS:      snprintf(line, sizeof(line), "Weapons: %s", weaponSetNames[weaponSet]); break;
				case PL_GOD:          snprintf(line, sizeof(line), "God Mode: %s", s_godMode ? "ON" : "OFF"); break;
				case PL_INF_AMMO:     snprintf(line, sizeof(line), "Infinite Ammo: %s", s_infAmmo ? "ON" : "OFF"); break;
				case PL_CASH:         strcpy(line, "Add Cash (+$100,000)"); break;
				case PL_WANTED:       snprintf(line, sizeof(line), "Wanted Level: %d stars", wantedSel); break;
				case PL_NEVER_WANTED: snprintf(line, sizeof(line), "Never Wanted: %s", s_neverWanted ? "ON" : "OFF"); break;
				}
				break;
			case TAB_VEHICLE:
				switch(i){
				case VH_SPAWN:         snprintf(line, sizeof(line), "Spawn %d/%d: %s", carSel + 1, NUM_CARS, cars[carSel].name); break;
				case VH_REPAIR_FLIP:   strcpy(line, "Repair + Flip Car"); break;
				case VH_BLOW_NEARBY:   strcpy(line, "Blow Up Nearby Cars"); break;
				case VH_CLEAR_TRAFFIC: strcpy(line, "Clear Ambient Traffic"); break;
				}
				break;
			case TAB_WORLD:
				switch(i){
				case WD_WEATHER:      snprintf(line, sizeof(line), "Weather: %s", weatherOpts[weatherSel].name); break;
				case WD_TIME_PRESET:  snprintf(line, sizeof(line), "Time Preset: %s", timeOpts[timeSel].name); break;
				case WD_TIME_STEP:    snprintf(line, sizeof(line), "Time -1h/+1h (%02d:%02d)", (int)CClock::GetHours(), (int)CClock::GetMinutes()); break;
				case WD_FREEZE_CLOCK: snprintf(line, sizeof(line), "Freeze Clock: %s", s_freezeClock ? "ON" : "OFF"); break;
				case WD_CLEAR_AREA:   strcpy(line, "Clear Traffic + Peds"); break;
				}
				break;
			case TAB_TELEPORT:
				if(i == TP_WAYPOINT)
					snprintf(line, sizeof(line), "GPS / Waypoint (%s)", CRadar::TargetMarkerId != -1 ? "set" : "none");
				else
					strcpy(line, teleportSpots[i - 1].name);
				break;
			case TAB_MISSIONS:
				snprintf(line, sizeof(line), "[M%02d] %s", missionList[i].id, missionList[i].title);
				break;
			}
			if(i == sel){
				printLine(rowX0 + 6.0f, ry, ">", CRGBA(255, 235, 80, 255));
				printLine(rowX0 + 18.0f, ry, line, CRGBA(255, 255, 255, 255));
			}else{
				CRGBA col = (curTab == TAB_MISSIONS && missionList[i].title[0] == '*')
					? CRGBA(255, 230, 155, 255)
					: CRGBA(235, 240, 248, 255);
				printLine(rowX0 + 10.0f, ry, line, col);
			}
		}

		// Footer hint
		CFont::SetScale(SCREEN_SCALE_X(0.54f), SCREEN_SCALE_Y(0.84f));
		printLine(px0 + 8.0f, footY + 4.0f,
			(curTab == TAB_MISSIONS)
				? "[L/R] Tab  [Lt/Rt] Page  [X] Launch  [O] Close"
				: "[L/R] Tab  [Lt/Rt] Val  [X] Ok  [O] Close",
			CRGBA(195, 205, 222, 255));
	}
	if(rw::psp::fxTest && !menuOpen){
		CFont::SetScale(SCREEN_SCALE_X(0.55f), SCREEN_SCALE_Y(0.85f));
		char t[64];
		sprintf(t, "TEST %s", fxTestNames[rw::psp::fxTest]);
		printLine(110.0f, 8.0f, t, CRGBA(255, 255, 0, 255));
	}
	if(showMsg){
		bool isWarn = (strncmp(message, "TEST MODE", 9) == 0 ||
		               strncmp(message, "SAVE LOCKED", 11) == 0 ||
		               strncmp(message, "Blocked:", 8) == 0);
		float my0 = menuOpen ? 250.0f : 236.0f;
		float my1 = my0 + 20.0f;
		RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void*)TRUE);
		RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nil);
		CSprite2d::DrawRect(CRect(14.0f, my0, 374.0f, my1), CRGBA(10, 14, 22, 232));
		CSprite2d::DrawRect(CRect(14.0f, my0, 18.0f, my1),
			isWarn ? CRGBA(255, 195, 50, 255) : CRGBA(90, 235, 120, 255));
		CFont::SetScale(SCREEN_SCALE_X(0.64f), SCREEN_SCALE_Y(0.94f));
		printLine(24.0f, my0 + 2.0f, message,
			isWarn ? CRGBA(255, 220, 80, 255) : CRGBA(130, 250, 145, 255));
	}
	CFont::DrawFonts();
	CFont::SetDropShadowPosition(0);
}
#endif
