// rwfx_types.h - fixed-point layouts of the RenderWare vector/matrix types.
// The N-Gage build of librw must use exactly these definitions so that
// CVector/CMatrix can alias RW memory as the original engine does.
#pragma once
#include "fx_real.h"

using fx::Real;
using fx::Wide;

#ifdef LIBRW
// Engine build: librw (with float32 = fx::Real under GTA_NGAGE) provides
// RwV2d/RwV3d/RwMatrix (same layout as below) and the RwMatrix functions.
#include <rwcore.h>
#define NGAGE_HAVE_LIBRW_FX
#else
// Without librw (gta3_fx, tests): the same layouts under librw's names
// (namespace rw, declared as struct), so that functions taking RwV3d/RwMatrix
// get the same symbol in both builds. gta3_fx's math objects link into the
// game, whose engine sees librw's types; MSVC even encodes struct vs class.
namespace rw {
struct V2d { Real x, y; };
struct V3d { Real x, y, z; };

// RW naming: right/up/at/pos. GTA's "forward" is RW "up", GTA "up" is RW "at".
struct Matrix {
	V3d right; fx::uint32 flags;
	V3d up;    fx::uint32 pad1;
	V3d at;    fx::uint32 pad2;
	V3d pos;   fx::uint32 pad3;
};
}
typedef rw::V2d RwV2d;
typedef rw::V3d RwV3d;
typedef rw::Matrix RwMatrix;

enum { rwMATRIXTYPEORTHONORMAL = 1, rwMATRIXINTERNALIDENTITY = 0x20000 };

#endif // LIBRW

#ifndef NGAGE_HAVE_LIBRW_FX
// Exactly the signatures of librw's C API (src/liberty/fakerw/rwplcore.h;
// MSVC mangles return types too, and int32_t is librw's RwInt32). In the game
// fake.cpp's definitions are linked, which free librw's matrices correctly;
// rwfx_plain.cpp (own object in gta3_fx) has fallbacks for builds without
// librw (tests). Inline versions here would compete with fake.cpp.
#include <stdint.h>
RwMatrix *RwMatrixUpdate(RwMatrix *m);
RwMatrix *RwMatrixCreate(void);
int32_t RwMatrixDestroy(RwMatrix *m);
#endif
