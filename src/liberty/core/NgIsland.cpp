// NgIsland.cpp - N-Gage: only the current island's buildings are in memory,
// see NgIsland.h.
#include "common.h"

#ifdef GTA_NGAGE
#include <stdio.h>
#include <string.h>
#include "ngshell.h"
#include "NgIsland.h"
#include "Game.h"
#include "Pools.h"
#include "World.h"
#include "Zones.h"
#include "ZoneCull.h"
#include "FileMgr.h"
#include "FileLoader.h"
#include "PlayerInfo.h"
#include "Script.h"
#include "Timer.h"
#include "Building.h"
#include "Treadable.h"
#include "ModelIndices.h"

namespace NgIsland {
namespace {

enum {
	MAX_FILES = 48,
	FILE_NAME = 48,
	SWEEP_MS = 2000,
};

// buildings this close to the player (metres, square) are not deleted yet
const Real keepNear = 250.0f;

enum Mode { MODE_LOAD, MODE_LEVEL, MODE_NEAR, MODE_ONE };

struct SceneFile {
	char name[FILE_NAME];
	uint8 levels;		// islands of the detailed buildings in this file (bit per level)
	int16 firstBuilding;	// global index of its first building / treadable
	int16 firstTreadable;
};

SceneFile files[MAX_FILES];
int numFiles;
SceneFile *currentFile;

uint8 pathModels[(MODELINFOSIZE+7)/8];
int16 slotOfBuilding[NUMBUILDINGS];	// global index -> pool slot
int16 buildingOfSlot[NUMBUILDINGSLOADED];	// pool slot -> global index
int16 slotOfTreadable[NUMTREADABLES];
int16 treadableOfSlot[NUMTREADABLES];

int buildingCount, treadableCount;	// global index of the next instance
int loadedLevel;
bool leftovers;		// buildings of another island are still in memory
uint32 nextSweep;

Mode mode;
bool reparsing;
int targetLevel, targetGlobal;
CVector targetPos;
Real targetRange;
int created;

bool
Pinned(int mi)
{
	// systems that find these once at start and keep the pointer
	return mi == MI_PHONEBOOTH1 || mi == MI_BRIDGELIFT || mi == MI_BRIDGEROADSEGMENT ||
	       mi == MI_BRIDGEWEIGHT || mi == MODELID_CRANE_1 || mi == MODELID_CRANE_2 ||
	       mi == MODELID_CRANE_3;
}

bool
HeldByScript(CEntity *e)
{
	int i;
	for(i = 0; i < MAX_NUM_BUILDING_SWAPS; i++)
		if(CTheScripts::BuildingSwapArray[i].m_pBuilding == e)
			return true;
	for(i = 0; i < MAX_NUM_INVISIBILITY_SETTINGS; i++)
		if(CTheScripts::InvisibilitySettingArray[i] == e)
			return true;
	return false;
}

bool
IsLine(const char *line, const char *word)
{
	for(; *word; word++, line++)
		if(*line != *word)
			return false;
	return true;
}

// Reads the instance sections of one IPL file again and lets
// CFileLoader::LoadObjectInstance create the buildings WantBuilding picks.
void
Reparse(int file, Mode m)
{
	SceneFile *f = &files[file];
	char *line;
	int fd;
	bool inst = false;

	mode = m;
	reparsing = true;
	buildingCount = f->firstBuilding;
	treadableCount = f->firstTreadable;
	CFileMgr::SetDir("");
	fd = CFileMgr::OpenFile(f->name, "rb");
	if(fd > 0){
		for(line = CFileLoader::LoadLine(fd); line; line = CFileLoader::LoadLine(fd)){
			if(*line == '\0' || *line == '#')
				continue;
			if(!inst){
				if(IsLine(line, "inst"))
					inst = true;
				else if(IsLine(line, "zone") || IsLine(line, "cull") || IsLine(line, "pick") || IsLine(line, "path")){
					// skip to the section's end
					for(line = CFileLoader::LoadLine(fd); line && !IsLine(line, "end"); line = CFileLoader::LoadLine(fd));
					if(line == nil)
						break;
				}
			}else if(IsLine(line, "end"))
				break;	// an IPL file has one instance section
			else
				CFileLoader::LoadObjectInstance(line);
		}
		CFileMgr::CloseFile(fd);
	}
	reparsing = false;
	mode = MODE_LOAD;
}

// Buildings created after level load: re-apply the state the cull zone and
// the subway visibility gave the others.
void
AfterReparse(void)
{
	if(CCullZones::OldCullZone >= 0)
		CCullZones::aZones[CCullZones::OldCullZone].DoStuffEnteringZone();
}

void
Unload(void)
{
	CBuildingPool *pool = CPools::GetBuildingPool();
	CVector player(0.0f, 0.0f, 0.0f);
	bool havePlayer = FindPlayerPed() != nil;
	bool left = false;
	int i, removed = 0;

	if(havePlayer)
		player = FindPlayerCoors();
	for(i = pool->GetSize()-1; i >= 0; i--){
		CBuilding *b = pool->GetSlot(i);
		if(b == nil || buildingOfSlot[i] < 0)
			continue;
		if(b->bIsBIGBuilding || b->m_level == LEVEL_GENERIC || b->m_level == loadedLevel)
			continue;
		if(Pinned(b->GetModelIndex()) || HeldByScript(b))
			continue;
		if(b->bImBeingRendered ||
		   havePlayer && Abs(b->GetPosition().x - player.x) < keepNear &&
		                 Abs(b->GetPosition().y - player.y) < keepNear){
			left = true;
			continue;
		}
		CWorld::Remove(b);
		delete b;
		removed++;
	}
	leftovers = left;
	if(removed){
		rw::logLine("island %d: %d buildings deleted, %d/%d in pool", loadedLevel, removed,
			pool->GetNoOfUsedSpaces(), pool->GetSize());
	}
}

}	// namespace

void
Reset(void)
{
	int i;
	for(i = 0; i < NUMBUILDINGS; i++) slotOfBuilding[i] = -1;
	for(i = 0; i < NUMBUILDINGSLOADED; i++) buildingOfSlot[i] = -1;
	for(i = 0; i < NUMTREADABLES; i++) slotOfTreadable[i] = treadableOfSlot[i] = -1;
	memset(pathModels, 0, sizeof(pathModels));
	numFiles = 0;
	currentFile = nil;
	buildingCount = treadableCount = 0;
	loadedLevel = CGame::currLevel == LEVEL_GENERIC ? LEVEL_INDUSTRIAL : CGame::currLevel;
	leftovers = false;
	nextSweep = 0;
	mode = MODE_LOAD;
	reparsing = false;
}

void
BeginScene(const char *filename)
{
	if(numFiles == MAX_FILES){
		currentFile = nil;	// its buildings are then kept like generic ones
		return;
	}
	currentFile = &files[numFiles++];
	strncpy(currentFile->name, filename, FILE_NAME-1);
	currentFile->name[FILE_NAME-1] = '\0';
	currentFile->levels = 0;
	currentFile->firstBuilding = buildingCount;
	currentFile->firstTreadable = treadableCount;
}

void
EndLevelLoad(void)
{
	rw::logLine("island %d: %d of %d buildings in memory (pool %d), %d IPL files, ptr nodes %d/%d",
		loadedLevel, CPools::GetBuildingPool()->GetNoOfUsedSpaces(), buildingCount,
		CPools::GetBuildingPool()->GetSize(), numFiles,
		CPools::GetPtrNodePool()->GetNoOfUsedSpaces(), CPools::GetPtrNodePool()->GetSize());
}

bool Reparsing(void) { return reparsing; }

void
SetPathModel(int mi)
{
	if(mi >= 0 && mi < MODELINFOSIZE)
		pathModels[mi >> 3] |= 1 << (mi & 7);
}

bool
IsPathModel(int mi)
{
	return mi >= 0 && mi < MODELINFOSIZE && (pathModels[mi >> 3] & (1 << (mi & 7)));
}

int
NextBuilding(void)
{
	return buildingCount < NUMBUILDINGS ? buildingCount++ : -1;
}

int
NextTreadable(void)
{
	return treadableCount < NUMTREADABLES ? treadableCount++ : -1;
}

bool
WantBuilding(int global, int modelIndex, bool bigBuilding, const CVector &pos)
{
	int level;

	if(global < 0)
		return !reparsing;
	if(slotOfBuilding[global] >= 0)
		return false;	// already in memory
	if(bigBuilding || Pinned(modelIndex))
		return !reparsing;
	level = CTheZones::GetLevelFromPosition(&pos);
	if(level == LEVEL_GENERIC)
		return !reparsing;
	switch(mode){
	case MODE_LOAD:
		if(currentFile == nil)
			return true;	// file table full: keep everything of it
		currentFile->levels |= 1 << level;
		return level == loadedLevel;
	case MODE_LEVEL:
		return level == targetLevel;
	case MODE_NEAR:
		return level == targetLevel &&
		       Abs(pos.x - targetPos.x) <= targetRange && Abs(pos.y - targetPos.y) <= targetRange &&
		       Abs(pos.z - targetPos.z) <= targetRange;
	case MODE_ONE:
		return global == targetGlobal;
	}
	return false;
}

void
AddBuilding(int global, CBuilding *building)
{
	int slot = CPools::GetBuildingPool()->GetJustIndex(building);
	buildingOfSlot[slot] = global;
	if(global >= 0)
		slotOfBuilding[global] = slot;
	if(reparsing){
		created++;
		if(building->bIsSubway && CCullZones::bCurrentSubwayIsInvisible)
			building->bIsVisible = false;
	}
}

void
AddTreadable(int global, CTreadable *treadable)
{
	int slot = CPools::GetTreadablePool()->GetJustIndex(treadable);
	treadableOfSlot[slot] = global;
	if(global >= 0)
		slotOfTreadable[global] = slot;
}

void
Forget(CBuilding *building)
{
	int slot = CPools::GetBuildingPool()->GetJustIndex_NoFreeAssert(building);
	if(buildingOfSlot[slot] >= 0)
		slotOfBuilding[buildingOfSlot[slot]] = -1;
	buildingOfSlot[slot] = -1;
}

void
Forget(CTreadable *treadable)
{
	int slot = CPools::GetTreadablePool()->GetJustIndex_NoFreeAssert(treadable);
	if(treadableOfSlot[slot] >= 0)
		slotOfTreadable[treadableOfSlot[slot]] = -1;
	treadableOfSlot[slot] = -1;
}

CBuilding*
Building(int global)
{
	if(global < 0 || global >= NUMBUILDINGS || slotOfBuilding[global] < 0)
		return nil;
	return CPools::GetBuildingPool()->GetSlot(slotOfBuilding[global]);
}

CTreadable*
Treadable(int global)
{
	if(global < 0 || global >= NUMTREADABLES || slotOfTreadable[global] < 0)
		return nil;
	return CPools::GetTreadablePool()->GetSlot(slotOfTreadable[global]);
}

int
BuildingIndex(CBuilding *building)
{
	return buildingOfSlot[CPools::GetBuildingPool()->GetJustIndex_NoFreeAssert(building)];
}

int
TreadableIndex(CTreadable *treadable)
{
	return treadableOfSlot[CPools::GetTreadablePool()->GetJustIndex_NoFreeAssert(treadable)];
}

uint32
BuildingHandle(CBuilding *building)
{
	int g = building ? BuildingIndex(building) : -1;
	return g < 0 ? 0 : g + 1;
}

CBuilding*
BuildingFromHandle(uint32 handle)
{
	int g = (int)handle - 1;
	int file;

	if(g < 0 || g >= NUMBUILDINGS)
		return nil;
	if(slotOfBuilding[g] < 0){
		// its island is not in memory: read just this building again
		for(file = numFiles-1; file >= 0 && files[file].firstBuilding > g; file--);
		if(file >= 0){
			targetGlobal = g;
			Reparse(file, MODE_ONE);
			leftovers = true;
		}
	}
	return Building(g);
}

uint32
TreadableHandle(CTreadable *treadable)
{
	int g = treadable ? TreadableIndex(treadable) : -1;
	return g < 0 ? 0 : g + 1;
}

CTreadable*
TreadableFromHandle(uint32 handle)
{
	return Treadable((int)handle - 1);
}

void
SetLevel(int level)
{
	int file;

	if(level == LEVEL_GENERIC || level == loadedLevel)
		return;
	loadedLevel = level;
	uint32 start = ngshell_ms();
	Unload();
	created = 0;
	targetLevel = level;
	for(file = 0; file < numFiles; file++)
		if(files[file].levels & (1 << level))
			Reparse(file, MODE_LEVEL);
	AfterReparse();
	rw::logLine("island %d: %d buildings created in %u ms, %d/%d in pool, ptr nodes %d/%d", level, created,
		(unsigned)(ngshell_ms() - start),
		CPools::GetBuildingPool()->GetNoOfUsedSpaces(), CPools::GetBuildingPool()->GetSize(),
		CPools::GetPtrNodePool()->GetNoOfUsedSpaces(), CPools::GetPtrNodePool()->GetSize());
	nextSweep = CTimer::GetTimeInMilliseconds() + SWEEP_MS;
}

void
Update(void)
{
	if(!leftovers || CTimer::GetTimeInMilliseconds() < nextSweep)
		return;
	nextSweep = CTimer::GetTimeInMilliseconds() + SWEEP_MS;
	Unload();
}

void
LoadNear(const CVector &pos, Real range)
{
	int level = CTheZones::GetLevelFromPosition(&pos);
	int file;

	if(level == LEVEL_GENERIC || level == loadedLevel)
		return;
	created = 0;
	targetLevel = level;
	targetPos = pos;
	targetRange = range;
	for(file = 0; file < numFiles; file++)
		if(files[file].levels & (1 << level))
			Reparse(file, MODE_NEAR);
	if(created){
		AfterReparse();
		leftovers = true;
	}
}

}	// namespace NgIsland

#endif
