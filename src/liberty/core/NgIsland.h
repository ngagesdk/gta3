// NgIsland.h - N-Gage: only the current island's buildings are in memory.
//
// The PC game creates every instance of every IPL file at level load and keeps
// them for the whole game. On the N-Gage the detailed (non-LOD) buildings of
// the two islands the player is not on are not created: they are re-read from
// their IPL files when the collision of their island is loaded (the island
// change, CCollision::LoadCollisionWhenINeedIt) and deleted when the player
// has left. LOD buildings, treadables (roads, the path data points at them),
// dummies, generic-level instances and the models other systems keep pointers
// to (phones, the lift bridge, cranes) stay resident.
//
// Every building and treadable keeps the global index it has in the PC load
// order (all instances, including the ones the N-Gage never places), so
// CULLZONE.DAT and save games can refer to buildings that are not in memory
// or sit in a different pool slot.
#pragma once

#ifdef GTA_NGAGE

class CBuilding;
class CTreadable;
class CEntity;

namespace NgIsland {

// level load (CFileLoader::LoadLevel / LoadScene / LoadObjectInstance)
void Reset(void);
void BeginScene(const char *filename);
void EndLevelLoad(void);
bool Reparsing(void);
int NextBuilding(void);		// global index of the instance being read
int NextTreadable(void);
bool WantBuilding(int global, int modelIndex, bool bigBuilding, const CVector &pos);
void AddBuilding(int global, CBuilding *building);
void AddTreadable(int global, CTreadable *treadable);
void SetPathModel(int modelIndex);	// models placed as treadables
bool IsPathModel(int modelIndex);
void Forget(CBuilding *building);	// from operator delete
void Forget(CTreadable *treadable);

// global index <-> entity (nil / -1 when not in memory)
CBuilding *Building(int global);
CTreadable *Treadable(int global);
int BuildingIndex(CBuilding *building);
int TreadableIndex(CTreadable *treadable);

// save games: handle is global index + 1, 0 for none; loading a handle
// re-reads the building if its island is not in memory
uint32 BuildingHandle(CBuilding *building);
CBuilding *BuildingFromHandle(uint32 handle);
uint32 TreadableHandle(CTreadable *treadable);
CTreadable *TreadableFromHandle(uint32 handle);

// the island whose buildings are in memory follows the collision level
void SetLevel(int level);
void Update(void);	// once per frame: deletes buildings left behind near the player
void LoadNear(const CVector &pos, Real range);	// scripts searching another island

}

#define NG_BUILDING_HANDLE(b) NgIsland::BuildingHandle(b)
#define NG_BUILDING_FROM_HANDLE(h) NgIsland::BuildingFromHandle(h)
#define NG_TREADABLE_HANDLE(t) NgIsland::TreadableHandle(t)
#define NG_TREADABLE_FROM_HANDLE(h) NgIsland::TreadableFromHandle(h)
#define NG_CULL_BUILDING(i) NgIsland::Building(i)
#define NG_CULL_TREADABLE(i) NgIsland::Treadable(i)

#else

#define NG_BUILDING_HANDLE(b) (CPools::GetBuildingPool()->GetJustIndex_NoFreeAssert(b) + 1)
#define NG_BUILDING_FROM_HANDLE(h) CPools::GetBuildingPool()->GetSlot((h) - 1)
#define NG_TREADABLE_HANDLE(t) (CPools::GetTreadablePool()->GetJustIndex_NoFreeAssert(t) + 1)
#define NG_TREADABLE_FROM_HANDLE(h) CPools::GetTreadablePool()->GetSlot((h) - 1)
#define NG_CULL_BUILDING(i) CPools::GetBuildingPool()->GetSlot(i)
#define NG_CULL_TREADABLE(i) CPools::GetTreadablePool()->GetSlot(i)

#endif
