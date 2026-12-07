// NgPerf.h - N-Gage performance counter (build option GTA3_PERF -> NGAGE_PERF).
// An FPS line on screen and, every 2 s, a breakdown of where the frame time
// goes, in trace.txt on the device (stderr on the PC). The tbStartTimer /
// tbEndTimer markers of timebars.h feed it. Without NGAGE_PERF it is all
// compiled out.
#pragma once

#ifdef NGAGE_PERF
void NgPerfFrame(void);               // once per frame, at its start
void NgPerfBegin(const char *name);   // tbStartTimer
void NgPerfEnd(const char *name);     // tbEndTimer
void NgPerfDraw(void);                // on-screen counter, after the fade
#endif
