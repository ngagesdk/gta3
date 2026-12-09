// NgFixedStep.h - game logic at a fixed rate, drawing in between (N-Gage).
//
// Build option GTA3_LOGIC_HZ -> NGAGE_LOGIC_HZ (0: off, every frame runs the
// logic as before; positive rates must be at least 17 to keep each step within
// the engine's 60 ms timestep limit). With it, Idle (main.cpp) runs
// CGame::Process only when a logic step of 1000 / NGAGE_LOGIC_HZ ms is due, at most one per frame, and
// draws every frame. Frames in between show the camera and every moving
// entity interpolated between their last two logic steps, so motion stays
// smooth while the logic costs only its fixed rate. The picture is one logic
// step behind the logic.
#pragma once

#ifdef NGAGE_LOGIC_HZ
#include "common.h"

enum { kNgLogicStepMs = 1000 / NGAGE_LOGIC_HZ };

// Frame start (Idle): real time since the last frame goes into the
// accumulator; true when a logic step is due now (the caller then runs
// CTimer::Update and CGame::Process between NgLogicBegin and NgLogicEnd).
bool NgLogicDue(void);
void NgLogicReset(void);   // a frame outside the fixed rate (menu): every frame runs the logic
void NgLogicBegin(void);   // record where the camera and moving entities are
void NgLogicEnd(void);     // keep those that still exist as "previous"

// Around the drawing of the 3D scene: place camera and moving entities
// between their previous and current logic state, and the frame time for
// the render path (PreRender: shadows, wheels, ped skeletons); then back.
void NgInterpApply(void);
void NgInterpRestore(void);

extern int32 gNgLogicSteps;	// NgPerf: logic steps in the window
#endif
