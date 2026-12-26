#include "common.h"

#include "AnimBlendHierarchy.h"
#include "AnimBlendClumpData.h"
#include "RpAnimBlend.h"
#include "AnimManager.h"
#include "AnimBlendAssociation.h"
#include "MemoryMgr.h"

#ifdef PSP
// Pre-allocated static BSS pools eliminate per-transition heap fragmentation
// caused by CAnimBlendAssociation + 64B-aligned CAnimBlendNode array alloc/free churn.
enum {
	PSP_ASSOC_POOL_CAP = 192,
	PSP_NODE_SLOT_MAX = 32,
	PSP_NODE_POOL_CAP = 256
};
struct PspAssocSlot {
	uint8 data[sizeof(CAnimBlendAssociation)];
};
static PspAssocSlot __attribute__((aligned(16))) s_pspAssocPool[PSP_ASSOC_POOL_CAP];
static int16 s_pspAssocFree[PSP_ASSOC_POOL_CAP];
static int32 s_pspAssocFreeTop = -1;

struct PspNodeSlot {
	uint8 data[((PSP_NODE_SLOT_MAX * sizeof(CAnimBlendNode) + 63) & ~63)];
};
static PspNodeSlot __attribute__((aligned(64))) s_pspNodePool[PSP_NODE_POOL_CAP];
static int16 s_pspNodeFree[PSP_NODE_POOL_CAP];
static int32 s_pspNodeFreeTop = -1;

void*
CAnimBlendAssociation::operator new(size_t sz)
{
	if(s_pspAssocFreeTop < 0){
		s_pspAssocFreeTop = PSP_ASSOC_POOL_CAP;
		for(int i = 0; i < PSP_ASSOC_POOL_CAP; i++)
			s_pspAssocFree[i] = (int16)(PSP_ASSOC_POOL_CAP - 1 - i);
	}
	if(sz <= sizeof(PspAssocSlot) && s_pspAssocFreeTop > 0){
		int idx = s_pspAssocFree[--s_pspAssocFreeTop];
		return &s_pspAssocPool[idx];
	}
	return malloc(sz);
}

void
CAnimBlendAssociation::operator delete(void *p)
{
	if(p == nil)
		return;
	uintptr a = (uintptr)p;
	uintptr base = (uintptr)s_pspAssocPool;
	if(a >= base && a < base + sizeof(s_pspAssocPool)){
		int idx = (int)((a - base) / sizeof(PspAssocSlot));
		s_pspAssocFree[s_pspAssocFreeTop++] = (int16)idx;
		return;
	}
	free(p);
}

void*
CAnimBlendAssociation::operator new[](size_t sz)
{
	return malloc(sz);
}

void
CAnimBlendAssociation::operator delete[](void *p)
{
	free(p);
}
#endif

CAnimBlendAssociation::CAnimBlendAssociation(void)
{
	groupId = -1;
	nodes = nil;
	blendAmount = 1.0f;
	blendDelta = 0.0f;
	currentTime = 0.0f;
	speed = 1.0f;
	timeStep = 0.0f;
	animId = -1;
	flags = 0;
	callbackType = CB_NONE;
	link.Init();
}

CAnimBlendAssociation::CAnimBlendAssociation(CAnimBlendAssociation &other)
{
	nodes = nil;
	blendAmount = 1.0f;
	blendDelta = 0.0f;
	currentTime = 0.0f;
	speed = 1.0f;
	timeStep = 0.0f;
	callbackType = CB_NONE;
	link.Init();
	Init(other);
}

CAnimBlendAssociation::~CAnimBlendAssociation(void)
{
	FreeAnimBlendNodeArray();
	link.Remove();
}


void
CAnimBlendAssociation::AllocateAnimBlendNodeArray(int n)
{
	int i;
#ifdef PSP
	if(s_pspNodeFreeTop < 0){
		s_pspNodeFreeTop = PSP_NODE_POOL_CAP;
		for(int k = 0; k < PSP_NODE_POOL_CAP; k++)
			s_pspNodeFree[k] = (int16)(PSP_NODE_POOL_CAP - 1 - k);
	}
	if(n > 0 && n <= PSP_NODE_SLOT_MAX && s_pspNodeFreeTop > 0){
		int idx = s_pspNodeFree[--s_pspNodeFreeTop];
		nodes = (CAnimBlendNode*)&s_pspNodePool[idx];
	}else
#endif
	nodes = (CAnimBlendNode*)RwMallocAlign(n*sizeof(CAnimBlendNode), 64);
	for(i = 0; i < n; i++)
		nodes[i].Init();
}

void
CAnimBlendAssociation::FreeAnimBlendNodeArray(void)
{
	if(nodes){
#ifdef PSP
		uintptr a = (uintptr)nodes;
		uintptr base = (uintptr)s_pspNodePool;
		if(a >= base && a < base + sizeof(s_pspNodePool)){
			int idx = (int)((a - base) / sizeof(PspNodeSlot));
			s_pspNodeFree[s_pspNodeFreeTop++] = (int16)idx;
			nodes = nil;
			return;
		}
#endif
		RwFreeAlign(nodes);
		nodes = nil;
	}
}

void
CAnimBlendAssociation::Init(RpClump *clump, CAnimBlendHierarchy *hier)
{
	int i;
	AnimBlendFrameData *frame;

	CAnimBlendClumpData *clumpData = *RPANIMBLENDCLUMPDATA(clump);
	numNodes = clumpData->numFrames;
	AllocateAnimBlendNodeArray(numNodes);
	for(i = 0; i < numNodes; i++)
		nodes[i].association = this;
	hierarchy = hier;

	// Init every node from a sequence and a Clump frame
	// NB: This is where the order of nodes is defined
	for(i = 0; i < hier->numSequences; i++){
		CAnimBlendSequence *seq = &hier->sequences[i];
		if(seq->boneTag == -1)
			frame = RpAnimBlendClumpFindFrame(clump, seq->name);
		else
			frame = RpAnimBlendClumpFindBone(clump, seq->boneTag);
		if(frame && seq->numFrames > 0)
			nodes[frame - clumpData->frames].sequence = seq;
	}
}

void
CAnimBlendAssociation::Init(CAnimBlendAssociation &assoc)
{
	int i;

	hierarchy = assoc.hierarchy;
	numNodes = assoc.numNodes;
	flags = assoc.flags;
	animId = assoc.animId;
	groupId = assoc.groupId;
	AllocateAnimBlendNodeArray(numNodes);
	for(i = 0; i < numNodes; i++){
		nodes[i] = assoc.nodes[i];
		nodes[i].association = this;
	}
}

void
CAnimBlendAssociation::SetBlend(float amount, float delta)
{
	blendAmount = amount;
	blendDelta = delta;
}

void
CAnimBlendAssociation::SetFinishCallback(void (*cb)(CAnimBlendAssociation*, void*), void *arg)
{
	callbackType = CB_FINISH;
	callback = cb;
	callbackArg = arg;
}

void
CAnimBlendAssociation::SetDeleteCallback(void (*cb)(CAnimBlendAssociation*, void*), void *arg)
{
	callbackType = CB_DELETE;
	callback = cb;
	callbackArg = arg;
}

void
CAnimBlendAssociation::SetCurrentTime(float time)
{
	int i;

	for(currentTime = time; currentTime >= hierarchy->totalLength; currentTime -= hierarchy->totalLength)
		if (!IsRepeating()) {
			currentTime = hierarchy->totalLength;
			break;
		}

	CAnimManager::UncompressAnimation(hierarchy);
#ifdef ANIM_COMPRESSION
	// strangely PC has this but android doesn't
	if(hierarchy->keepCompressed){
		for(i = 0; i < numNodes; i++)
			if(nodes[i].sequence)
				nodes[i].SetupKeyFrameCompressed();
	}else
#endif
	{
		for(i = 0; i < numNodes; i++)
			if(nodes[i].sequence)
				nodes[i].FindKeyFrame(currentTime);
	}
}

void
CAnimBlendAssociation::SyncAnimation(CAnimBlendAssociation *other)
{
	SetCurrentTime(other->currentTime/other->hierarchy->totalLength * hierarchy->totalLength);
}

void
CAnimBlendAssociation::Start(float time)
{
	flags |= ASSOC_RUNNING;
	SetCurrentTime(time);
}

void
CAnimBlendAssociation::UpdateTimeStep(float timeDelta, float relSpeed)
{
	if(IsRunning())
		timeStep = (flags & ASSOC_MOVEMENT ? relSpeed*hierarchy->totalLength : speed) * timeDelta;
}

bool
CAnimBlendAssociation::UpdateTime(float timeDelta, float relSpeed)
{
	if(!IsRunning())
		return true;
	if(currentTime >= hierarchy->totalLength){
		flags &= ~ASSOC_RUNNING;
		return true;
	}

	currentTime += timeStep;

	if(currentTime >= hierarchy->totalLength){
		// Ran past end

		if(IsRepeating())
			currentTime -= hierarchy->totalLength;
		else{
			currentTime = hierarchy->totalLength;
			if(flags & ASSOC_FADEOUTWHENDONE){
				flags |= ASSOC_DELETEFADEDOUT;
				blendDelta = -4.0f;
			}
			if(callbackType == CB_FINISH){
				callbackType = CB_NONE;
				callback(this, callbackArg);
			}
		}
	}
	return true;
}

// return whether we still exist after this function
bool
CAnimBlendAssociation::UpdateBlend(float timeDelta)
{
	blendAmount += blendDelta * timeDelta;

	if(blendAmount <= 0.0f && blendDelta < 0.0f){
		// We're faded out and are not fading in
		blendAmount = 0.0f;
		blendDelta = Max(0.0f, blendDelta);
		if(flags & ASSOC_DELETEFADEDOUT){
			if(callbackType == CB_FINISH || callbackType == CB_DELETE)
				callback(this, callbackArg);
			delete this;
			return false;
		}
	}

	if(blendAmount > 1.0f){
		// Maximally faded in, clamp values
		blendAmount = 1.0f;
		blendDelta = Min(0.0f, blendDelta);
	}

	return true;
}
