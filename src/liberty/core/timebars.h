#pragma once

#ifdef TIMEBARS
void tbInit();
void tbStartTimer(int32, Const char*);
void tbEndTimer(Const char*);
void tbDisplay();
#elif defined(NGAGE_PERF)
// N-Gage performance counter (NgPerf.cpp): the same markers, summed per section
#include "NgPerf.h"
#define tbInit() NgPerfFrame()
#define tbStartTimer(a, b) NgPerfBegin(b)
#define tbEndTimer(a) NgPerfEnd(a)
#define tbDisplay()
#elif defined(GTA_NGAGE)
// the FPS counter of Options > Performance (NgPerf.cpp) only
#include "NgPerf.h"
#define tbInit() NgFpsFrame()
#define tbStartTimer(a, b)
#define tbEndTimer(a)
#define tbDisplay()
#else
#define tbInit()
#define tbStartTimer(a, b)
#define tbEndTimer(a)
#define tbDisplay()
#endif
