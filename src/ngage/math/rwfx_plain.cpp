// rwfx_plain.cpp - RwMatrix functions for builds without librw (gta3_fx in
// tests and tools). The game links librw's C API (src/liberty/fakerw/fake.cpp)
// instead: this object is only pulled from the gta3_fx archive when nothing
// else defines these symbols. See rwfx_types.h.
#include "rwfx_types.h"

#ifndef NGAGE_HAVE_LIBRW_FX
// matrix "update" only refreshes the flags
RwMatrix *RwMatrixUpdate(RwMatrix *m) { m->flags &= ~rwMATRIXINTERNALIDENTITY; return m; }
RwMatrix *RwMatrixCreate(void) { RwMatrix *m = new RwMatrix; m->flags = 0; return m; }
int32_t RwMatrixDestroy(RwMatrix *m) { delete m; return 1; }
#endif
