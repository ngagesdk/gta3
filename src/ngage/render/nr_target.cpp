// nr_target.cpp - the current rd::RasterTarget (see nr_target.h).
#include "nr_target.h"

namespace rd {
static RasterTarget *g_target;
void SetRasterTarget(RasterTarget *target) { g_target = target; }
RasterTarget *GetRasterTarget() { return g_target; }
}
