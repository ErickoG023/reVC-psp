#include "common.h"

#include "General.h"
#include "Camera.h"
#include "Renderer.h"
#include "ModelInfo.h"
#include "ModelIndices.h"
#include "AnimManager.h"
#include "custompipes.h"
#ifdef PSP
#include "../skel/psp/psptune.h"
#include "CutsceneMgr.h"
#endif

void
CSimpleModelInfo::DeleteRwObject(void)
{
	int i;
	RwFrame *f;
	for(i = 0; i < m_numAtomics; i++)
		if(m_atomics[i]){
			f = RpAtomicGetFrame(m_atomics[i]);
			RpAtomicDestroy(m_atomics[i]);
			RwFrameDestroy(f);
			m_atomics[i] = nil;
			RemoveTexDictionaryRef();
			if(GetAnimFileIndex() != -1)
				CAnimManager::RemoveAnimBlockRef(GetAnimFileIndex());
		}
}

RwObject*
CSimpleModelInfo::CreateInstance(void)
{
	RpAtomic *atomic;
	if(m_atomics[0] == nil)
		return nil;
	atomic = RpAtomicClone(m_atomics[0]);
	RpAtomicSetFrame(atomic, RwFrameCreate());
	return (RwObject*)atomic;
}

RwObject*
CSimpleModelInfo::CreateInstance(RwMatrix *matrix)
{
	RpAtomic *atomic;
	RwFrame *frame;

	if(m_atomics[0] == nil)
		return nil;
	atomic = RpAtomicClone(m_atomics[0]);
	frame = RwFrameCreate();
	*RwFrameGetMatrix(frame) = *matrix;
	RpAtomicSetFrame(atomic, frame);
	return (RwObject*)atomic;
}

void
CSimpleModelInfo::Init(void)
{
	m_atomics[0] = nil;
	m_atomics[1] = nil;
	m_atomics[2] = nil;
	m_numAtomics = 0;
	m_firstDamaged  = 0;
	m_wetRoadReflection    = 0;
	m_isDamaged     = 0;
	m_isBigBuilding = 0;
	m_noFade        = 0;
	m_drawLast      = 0;
	m_additive      = 0;
	m_isSubway      = 0;
	m_ignoreLight   = 0;
	m_noZwrite      = 0;
	m_noShadows     = 0;
	m_ignoreDrawDist  = 0;
	m_isCodeGlass     = 0;
	m_isArtistGlass   = 0;
#ifdef PSP
	m_pspVegClass     = 0;
#endif
}

void
CSimpleModelInfo::SetAtomic(int n, RpAtomic *atomic)
{
	AddTexDictionaryRef();
	m_atomics[n] = atomic;
	if(GetAnimFileIndex() != -1)
		CAnimManager::AddAnimBlockRef(GetAnimFileIndex());
	RpGeometry *geo = RpAtomicGetGeometry(atomic);
	if(m_ignoreLight)
		RpGeometrySetFlags(geo, RpGeometryGetFlags(geo) & ~rpGEOMETRYLIGHT);
	if(RpGeometryGetFlags(geo) & rpGEOMETRYNORMALS &&
	   RpGeometryGetNumTriangles(geo) > 200)
		debug("%s has %d polys\n", m_name, RpGeometryGetNumTriangles(geo));

#ifdef EXTENDED_PIPELINES
	if(m_wetRoadReflection)
		CustomPipes::AttachGlossPipe(atomic);
	else
		CustomPipes::AttachWorldPipe(atomic);
#endif
}

void
CSimpleModelInfo::SetLodDistances(float *dist)
{
	m_lodDistances[0] = dist[0];
	m_lodDistances[1] = dist[1];
	m_lodDistances[2] = dist[2];
}

void
CSimpleModelInfo::IncreaseAlpha(void)
{
#ifdef PSP
	// no fading on the PSP: alpha blended world objects are expensive to
	// draw (sorted, material colours rewritten), so objects just appear
	m_alpha = 0xFF;
	return;
#endif
	if(m_alpha >= 0xEF)
		m_alpha = 0xFF;
	else
		m_alpha += 0x10;
}

#ifdef PSP
static bool
pspNameContainsIC(const char *hay, const char *needle)
{
	if(hay == nil || needle == nil)
		return false;
	for(const char *p = hay; *p; p++){
		const char *a = p, *b = needle;
		while(*a && *b){
			char ca = (*a >= 'A' && *a <= 'Z') ? (*a + 32) : *a;
			char cb = (*b >= 'A' && *b <= 'Z') ? (*b + 32) : *b;
			if(ca != cb)
				break;
			a++; b++;
		}
		if(*b == '\0')
			return true;
	}
	return false;
}

uint8
PspGetVegClass(CSimpleModelInfo *mi)
{
	if(mi == nil)
		return 1;
	uint8 c = mi->m_pspVegClass;
	if(c != 0)
		return c;

	// Never touch LOD/BIG buildings, roads, glass, or additive lights
	if(mi->m_isBigBuilding || mi->m_wetRoadReflection || mi->m_ignoreDrawDist ||
	   mi->m_additive || mi->m_isCodeGlass || mi->m_isArtistGlass ||
	   (mi->GetModelType() != MITYPE_SIMPLE && mi->GetModelType() != MITYPE_TIME)){
		mi->m_pspVegClass = 1;
		return 1;
	}

	const char *name = mi->GetModelName();
	// Always preserve solid walls, fences, and stone/concrete planter boxes
	if(pspNameContainsIC(name, "fence") || pspNameContainsIC(name, "wall") ||
	   pspNameContainsIC(name, "planterbox") || pspNameContainsIC(name, "planterbed") ||
	   pspNameContainsIC(name, "planters") || pspNameContainsIC(name, "marinaplanter")){
		mi->m_pspVegClass = 1;
		return 1;
	}

	// Solid hedges & garden mazes: keep 100% collision active, clean 85 m visual distance
	if(pspNameContainsIC(name, "hedge") || pspNameContainsIC(name, "maze")){
		mi->m_pspVegClass = 3;
		return 3;
	}

	CColModel *col = mi->GetColModel();
	bool isTreeName = pspNameContainsIC(name, "tree") && !pspNameContainsIC(name, "street");
	bool isTallTree = mi->m_drawLast && (pspNameContainsIC(name, "palm") || isTreeName);

	// Ground clutter (< 2.2 m height) vs tall vegetation (palms, trees, hedges, mazes):
	// vegClass == 2 -> 42 m cap on low ground grass/clutter;
	// vegClass == 3 -> 85 m cap on tall palms, trees, solid hedges & veg clusters.
	if(mi->m_drawLast){
		bool isClutterName =
			pspNameContainsIC(name, "bush") ||
			pspNameContainsIC(name, "grass") ||
			pspNameContainsIC(name, "weed") ||
			pspNameContainsIC(name, "fern") ||
			pspNameContainsIC(name, "flower") ||
			pspNameContainsIC(name, "shrub") ||
			pspNameContainsIC(name, "ivy") ||
			pspNameContainsIC(name, "kelp") ||
			pspNameContainsIC(name, "reed") ||
			pspNameContainsIC(name, "plants0") ||
			pspNameContainsIC(name, "shplants") ||
			pspNameContainsIC(name, "skyplant") ||
			pspNameContainsIC(name, "treeshad");

		// Alpha-tested low ground clutter with bounding-box height < 2.2 m -> 42 m cap,
		// while preserving tall palm/tree trunks & hedges (>= 2.2 m) at 85 m.
		bool isVegName = isClutterName || isTallTree ||
			pspNameContainsIC(name, "veg") || pspNameContainsIC(name, "gras") ||
			pspNameContainsIC(name, "leaf") || pspNameContainsIC(name, "leaves") ||
			pspNameContainsIC(name, "plant") || pspNameContainsIC(name, "foliage");
		bool isLowVeg = false;
		if(isVegName && col){
			float h = col->boundingBox.max.z - col->boundingBox.min.z;
			if(h > 0.0f && h < 2.2f)
				isLowVeg = true;
		}
		if(mi->GetModelType() == MITYPE_SIMPLE && isLowVeg && !isTallTree){
			mi->m_pspVegClass = 2;
			return 2;
		}
		// Non-collidable tiny decorative clutter (<= 1.25 m radius)
		if(mi->GetModelType() == MITYPE_SIMPLE && col &&
		   col->numSpheres == 0 && col->numBoxes == 0 &&
		   col->numTriangles == 0 && col->numLines == 0 &&
		   col->boundingSphere.radius > 0.0f && col->boundingSphere.radius <= 1.25f){
			mi->m_pspVegClass = 2;
			return 2;
		}
		// All remaining alpha-tested vegetation (palms, trees, veg/vege/vegy clusters,
		// tall bushes, leaves, plants, ivy, ferns): 85 m visual clamp.
		if(isVegName){
			mi->m_pspVegClass = 3;
			return 3;
		}
	}

	// Non-drawLast vegetation meshes (e.g. gf_ivy_balcny*, grassbitsjm, veg* clusters,
	// opaque palms/trees/bushes) excluding solid terrain ground slabs like dock_grassarea.
	if((pspNameContainsIC(name, "palm") || isTreeName || pspNameContainsIC(name, "bush") ||
	    pspNameContainsIC(name, "ivy") || pspNameContainsIC(name, "fern") ||
	    pspNameContainsIC(name, "leaf") || pspNameContainsIC(name, "leaves") ||
	    pspNameContainsIC(name, "veg") ||
	    (pspNameContainsIC(name, "gras") && !pspNameContainsIC(name, "grassarea")))){
		if(col){
			float h = col->boundingBox.max.z - col->boundingBox.min.z;
			if(h > 0.0f && h < 2.2f && !pspNameContainsIC(name, "palm") && !isTreeName){
				mi->m_pspVegClass = 2;
				return 2;
			}
		}
		mi->m_pspVegClass = 3;
		return 3;
	}

	mi->m_pspVegClass = 1;
	return 1;
}

float
PspGetFadeDistance(CSimpleModelInfo *mi)
{
	if(!mi->m_isBigBuilding && !mi->m_wetRoadReflection && !mi->m_ignoreDrawDist){
		if(PspGetVegClass(mi) == 3)
			return (pspDynHorizonT >= 0.55f) ? 14.0f : 0.0f;
	}
	return 20.0f;
}

// lod_scale makes detailed models switch to their low detail version
// sooner. Big ones (a multi storey car park) would then show their
// closed low detail box while you're already driving in: never switch
// closer than the model's own size plus a margin.
// For BIG / LOD_* buildings, decouple far draw distance from pspDynLodScale
// so distant skyline silhouettes do not vanish inside FarClip while
// pspDynLodScale continues to govern high-detail near transitions.
static inline float
ScaledLodDistance(CSimpleModelInfo *mi, float d)
{
	if(mi->m_isBigBuilding){
		float mult = TheCamera.GenerationDistMultiplier > 0.0f ?
			TheCamera.GenerationDistMultiplier : 1.0f;
		float r = d * mult * CRenderer::ms_lodDistScale;
		// Preserve full across-the-bay island silhouettes (IslandLODmainland/beach,
		// d >= 2500 m, or ignoreDrawDist); cap streamed city LOD_* proxies at lod_draw_dist (460 m).
		if(!mi->m_ignoreDrawDist && d < 2500.0f){
			float lodCap = pspActiveLodDist;
			if(r > lodCap) r = lodCap;
		}
		return r;
	}
	uint8 vegClass = PspGetVegClass(mi);
	float r = d * TheCamera.LODDistMultiplier;
	if(vegClass == 2){
		// Small bushes, hedges & ground foliage: cull completely when pspDynHorizonT < 0.60f,
		// and cap strictly at <= 42 m even at t=1.0.
		if(pspDynHorizonT < 0.60f)
			return 0.0f;
		float lowCap = 42.0f * pspDynFgLodScale;
		if(lowCap > 42.0f) lowCap = 42.0f;
		return r > lowCap ? lowCap : r;
	}
	if(vegClass == 3){
		// Tall palms & trees: aggressive 48 m (t=0) -> 115 m (t=1) dynamic range.
		// Disable alpha-fading below pspDynHorizonT = 0.55f so trees route straight
		// through the static fast-path instead of spiking Fd:.
		float treeCap = 48.0f + 67.0f * pspDynHorizonT;
		float fgLim = pspActiveFgDist + 20.0f;
		if(treeCap > fgLim) treeCap = fgLim;
		if(treeCap > d) treeCap = d;
		float target = (d >= 55.0f && r < treeCap) ? treeCap : r;
		if(target > treeCap) target = treeCap;
		float fadeBand = (pspDynHorizonT >= 0.55f) ? 14.0f : 0.0f;
		float solidDist = target - fadeBand;
		return solidDist > 20.0f ? solidDist : 20.0f;
	}
	CColModel *col = mi->GetColModel();
	if(!mi->m_wetRoadReflection && !mi->m_ignoreDrawDist && mi->GetModelType() != MITYPE_WEAPON){
		float rad = (col && col->boundingSphere.radius > 0.0f) ? col->boundingSphere.radius : 0.0f;
		// Small non-LOD props/dummies (< 5 m radius): cap to 55 m * dynamic scale
		if(rad > 0.0f && rad < 5.0f){
			float propCap = 55.0f * pspDynFgLodScale;
			if(r > propCap) r = propCap;
			return r;
		}
		// Detailed foreground buildings: cap at effectiveFgCap (default 130 m * dynamic scale)
		// so multi-material buildings hand off to single-draw LOD_* proxies earlier,
		// while keeping a bounding-radius safety floor so giant buildings never vanish nearby.
		float floorMin = rad > 0.0f ? (rad + 20.0f) : 0.0f;
		if(floorMin > d) floorMin = d;
		float fgCap = CCutsceneMgr::IsRunning() ? Min(pspActiveFgDist, 95.0f) : pspActiveFgDist;
		if(fgCap < floorMin) fgCap = floorMin;
		if(r > fgCap) r = fgCap;
		if(r < floorMin) r = floorMin;
		return r;
	}
	if(col){
		float m = col->boundingSphere.radius + 30.0f;
		if(m > d) m = d;
		if(r < m) r = m;
	}
	return r;
}
#define LODDIST(d) ScaledLodDistance(this, d)
#else
#define LODDIST(d) ((d) * TheCamera.LODDistMultiplier)
#endif

float
CSimpleModelInfo::GetLodDistance(int i)
{
	return LODDIST(m_lodDistances[i]);
}

float
CSimpleModelInfo::GetNearDistance(void)
{
#ifdef PSP
	// a low detail model hides exactly where its detailed model ends,
	// including the PSP's size minimum (otherwise both were drawn in between:
	// overdraw and the two fighting in the depth buffer)
	if(m_isBigBuilding && GetRelatedModel())
		return GetRelatedModel()->GetLargestLodDistance();
#endif
	return m_lodDistances[2] * TheCamera.LODDistMultiplier;
}

float
CSimpleModelInfo::GetLargestLodDistance(void)
{
	float d;
	if(m_firstDamaged == 0 || m_isDamaged)
		d = m_lodDistances[m_numAtomics-1];
	else
		d = m_lodDistances[m_firstDamaged-1];
	return LODDIST(d);
}

RpAtomic*
CSimpleModelInfo::GetAtomicFromDistance(float dist)
{
	int i;
	i = 0;
	if(m_isDamaged)
		i = m_firstDamaged;
	for(; i < m_numAtomics; i++)
		if(dist < LODDIST(m_lodDistances[i]))
			return m_atomics[i];
	return nil;
}

RpAtomic*
CSimpleModelInfo::GetFirstAtomicFromDistance(float dist)
{
	if(dist < LODDIST(m_lodDistances[0]))
		return m_atomics[0];
	return nil;
}

void
CSimpleModelInfo::FindRelatedModel(int32 minID, int32 maxID)
{
	int i;
	CBaseModelInfo *mi;
	for(i = minID; i <= maxID; i++){
		mi = CModelInfo::GetModelInfo(i);
		if(mi && mi != this &&
		   !CGeneral::faststrcmp(GetModelName()+3, mi->GetModelName()+3)){
			assert(mi->IsSimple());
			this->SetRelatedModel((CSimpleModelInfo*)mi);
			return;
		}
	}
}

#define NEAR_DRAW_DIST 0.0f	// 100.0f in liberty city

void
CSimpleModelInfo::SetupBigBuilding(int32 minID, int32 maxID)
{
	CSimpleModelInfo *related;
	if(m_lodDistances[0] > LOD_DISTANCE && GetRelatedModel() == nil){
		m_isBigBuilding = 1;
		FindRelatedModel(minID, maxID);
		related = GetRelatedModel();
		if(related){
#ifdef PSP
			// the plain distance (GetLargestLodDistance has a minimum on the PSP)
			m_lodDistances[2] = related->m_firstDamaged == 0 || related->m_isDamaged ?
				related->m_lodDistances[related->m_numAtomics-1] : related->m_lodDistances[related->m_firstDamaged-1];
#else
			m_lodDistances[2] = related->GetLargestLodDistance()/TheCamera.LODDistMultiplier;
#endif
			if(m_drawLast){
				m_drawLast = false;
				debug("%s was draw last\n", GetModelName());
			}
		}else
			m_lodDistances[2] = NEAR_DRAW_DIST;
	}
}
