// NgFixedStep.cpp - game logic at a fixed rate, drawing in between; see NgFixedStep.h.
#include "common.h"

#ifdef NGAGE_LOGIC_HZ
#include "crossplatform.h"
#include "skeleton.h"
#include "NgFixedStep.h"
#include "Timer.h"
#include "World.h"
#include "Entity.h"
#include "Camera.h"

int32 gNgLogicSteps;

namespace {

// a placement: position and the three axes of a CMatrix
struct Pose
{
	CVector pos, right, fwd, up;
	void From(CMatrix &m) { pos = m.GetPosition(); right = m.GetRight(); fwd = m.GetForward(); up = m.GetUp(); }
	void To(CMatrix &m) const { m.GetPosition() = pos; m.GetRight() = right; m.GetForward() = fwd; m.GetUp() = up; }
};

// between a and b; the axes are not renormalised (a step turns them a few
// degrees at most, so the shrink is far below a pixel)
Pose Lerp(const Pose &a, const Pose &b, Real t)
{
	Pose p;
	p.pos = a.pos + (b.pos - a.pos) * t;
	p.right = a.right + (b.right - a.right) * t;
	p.fwd = a.fwd + (b.fwd - a.fwd) * t;
	p.up = a.up + (b.up - a.up) * t;
	return p;
}

// Moving more than this in one step is a jump (teleport, respawn, a new
// entity in a freed slot), not motion: drawn where it is, not interpolated.
bool Jump(const Pose &a, const Pose &b)
{
	return (b.pos - a.pos).MagnitudeSqr() > SqrWide(10.0f) || DotProduct(a.fwd, b.fwd) < 0.7f;
}

enum { kMaxEntities = 64 };
struct Rec { CEntity *e; Pose prev, cur; bool moved; };
Rec recs[kMaxEntities];
int numRecs;
Pose camPrev, camCur;
bool camValid, camMoved;

uint32 lastMs, accMs, frameMs;
bool started;		// fixed-rate frames since the last NgLogicReset
Real savedStep;
bool applied;

void ToRwCamera(const Pose &p)
{
	CMatrix &m = TheCamera.GetMatrix();
	p.To(m);
	RwFrame *frame = RwCameraGetFrame(TheCamera.m_pRwCamera);
	*RwMatrixGetPos(RwFrameGetMatrix(frame)) = m.GetPosition();
	*RwMatrixGetAt(RwFrameGetMatrix(frame)) = m.GetForward();
	*RwMatrixGetUp(RwFrameGetMatrix(frame)) = m.GetUp();
	*RwMatrixGetRight(RwFrameGetMatrix(frame)) = m.GetRight();
	RwMatrixUpdate(RwFrameGetMatrix(frame));
	RwFrameUpdateObjects(frame);
	TheCamera.CalculateDerivedValues();	// frustum planes for the render list
}

void ToEntity(CEntity *e, const Pose &p)
{
	p.To(e->GetMatrix());
	e->GetMatrix().UpdateRW();
	e->UpdateRwFrame();
}

}

void
NgLogicReset(void)
{
	started = false;
	numRecs = 0;
	camMoved = false;
}

bool
NgLogicDue(void)
{
	uint32 now = RsTimer();
	if(!started){
		started = true;
		lastMs = now;
		accMs = kNgLogicStepMs;	// the first frame runs the logic
	}
	frameMs = now - lastMs;
	lastMs = now;
	if(frameMs > 1000) frameMs = 1000;	// a pause or a load: do not catch up
	accMs += frameMs;
	if(accMs < (uint32)kNgLogicStepMs)
		return false;
	accMs -= kNgLogicStepMs;
	// at most one step per frame: when a frame takes longer than a step, the
	// game slows down instead of running more steps and falling further behind
	if(accMs > (uint32)kNgLogicStepMs)
		accMs = kNgLogicStepMs;
	return true;
}

void
NgLogicBegin(void)
{
	numRecs = 0;
	for(CPtrNode *node = CWorld::GetMovingEntityList().first; node && numRecs < kMaxEntities; node = node->next){
		CEntity *e = (CEntity*)node->item;
		if(e->m_rwObject == nil) continue;
		recs[numRecs].e = e;
		recs[numRecs].prev.From(e->GetMatrix());
		numRecs++;
	}
	camValid = TheCamera.m_pRwCamera != nil && !TheCamera.WorldViewerBeingUsed;
	if(camValid)
		camPrev.From(TheCamera.GetMatrix());
	gNgLogicSteps++;
}

void
NgLogicEnd(void)
{
	// keep the entities that are still in the moving list: those removed in
	// this step may be gone, and their pointers must not be touched again
	int kept = 0;
	for(CPtrNode *node = CWorld::GetMovingEntityList().first; node; node = node->next){
		CEntity *e = (CEntity*)node->item;
		for(int i = kept; i < numRecs; i++){
			if(recs[i].e != e) continue;
			Rec r = recs[i];
			recs[i] = recs[kept];
			r.cur.From(e->GetMatrix());
			r.moved = !Jump(r.prev, r.cur) &&
			          (r.prev.pos.x != r.cur.pos.x || r.prev.pos.y != r.cur.pos.y || r.prev.pos.z != r.cur.pos.z ||
			           r.prev.fwd.x != r.cur.fwd.x || r.prev.fwd.y != r.cur.fwd.y || r.prev.fwd.z != r.cur.fwd.z ||
			           r.prev.up.z != r.cur.up.z);
			recs[kept++] = r;
			break;
		}
	}
	numRecs = kept;
	if(camValid){
		camCur.From(TheCamera.GetMatrix());
		camMoved = !Jump(camPrev, camCur) && !TheCamera.WorldViewerBeingUsed;
	}else
		camMoved = false;
}

void
NgInterpApply(void)
{
	if(applied || !started) return;
	applied = true;
	// render-path frame time (PreRender: wheel spin, ped skeletons, effects):
	// the real time of this frame, not the logic step
	savedStep = CTimer::GetTimeStep();
	Real step = Real((int32)frameMs) / Real(20);	// ms / 1000 * 50
	Real maxStep = Real(kNgLogicStepMs) / Real(20);
	if(step < 0.01f) step = 0.01f;
	if(step > maxStep) step = maxStep;
	CTimer::SetTimeStep(step);

	Real t = Real((int32)accMs) / Real(kNgLogicStepMs);
	if(t > 1.0f) t = 1.0f;
	for(int i = 0; i < numRecs; i++){
		Rec &r = recs[i];
		if(!r.moved) continue;
		r.cur.From(r.e->GetMatrix());	// the logic state, put back by NgInterpRestore
		ToEntity(r.e, Lerp(r.prev, r.cur, t));
	}
	if(camMoved)
		ToRwCamera(Lerp(camPrev, camCur, t));
}

void
NgInterpRestore(void)
{
	if(!applied) return;
	applied = false;
	CTimer::SetTimeStep(savedStep);
	for(int i = 0; i < numRecs; i++)
		if(recs[i].moved)
			ToEntity(recs[i].e, recs[i].cur);
	if(camMoved)
		ToRwCamera(camCur);
}
#endif
