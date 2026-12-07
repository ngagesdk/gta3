#include "common.h"

#include "rpworld.h"
#include "Treadable.h"
#include "Pools.h"
#include "NgIsland.h"

void *CTreadable::operator new(size_t sz) throw() { return CPools::GetTreadablePool()->New();  }
void CTreadable::operator delete(void *p, size_t sz) throw() {
#ifdef GTA_NGAGE
	NgIsland::Forget((CTreadable*)p);
#endif
	CPools::GetTreadablePool()->Delete((CTreadable*)p);
}
