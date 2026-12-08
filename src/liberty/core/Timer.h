#pragma once

class CTimer
{
#ifdef NGAGE_LOGIC_HZ
public:
	// NgFixedStep.cpp: set while Idle runs a fixed logic step; Update then
	// takes it as the frame time and allows a time step that long
	static uint32 ms_ngFixedStepMs;
private:
#endif

	static uint32 m_snTimeInMilliseconds;
	static uint32 m_snTimeInMillisecondsPauseMode;
	static uint32 m_snTimeInMillisecondsNonClipped;
	static uint32 m_snPreviousTimeInMilliseconds;
	static uint32 m_FrameCounter;
	static Real ms_fTimeScale;
	static Real ms_fTimeStep;
	static Real ms_fTimeStepNonClipped;
#ifdef FIX_BUGS
	static uint32 m_LogicalFrameCounter;
	static uint32 m_LogicalFramesPassed;
#endif
public:
	static bool  m_UserPause;
	static bool  m_CodePause;

	static const Real &GetTimeStep(void) { return ms_fTimeStep; }
	static void SetTimeStep(Real ts) { ms_fTimeStep = ts; }
	static Real GetTimeStepInSeconds() { return ms_fTimeStep / 50.0f; }
#ifdef GTA_NGAGE
	// step / 50 * 1000 = step * 20, exact in fixed point (dividing first rounds)
	static uint32 GetTimeStepInMilliseconds() { return (uint32)(int32)(ms_fTimeStep * 20); }
#else
	static uint32 GetTimeStepInMilliseconds() { return (uint32)(int32)(ms_fTimeStep / 50.0f * 1000.0f); }
#endif
	static const Real &GetTimeStepNonClipped(void) { return ms_fTimeStepNonClipped; }
	static Real GetTimeStepNonClippedInSeconds(void) { return ms_fTimeStepNonClipped / 50.0f; }
#ifdef GTA_NGAGE
	static Real GetTimeStepNonClippedInMilliseconds(void) { return ms_fTimeStepNonClipped * 20; }
#else
	static Real GetTimeStepNonClippedInMilliseconds(void) { return ms_fTimeStepNonClipped / 50.0f * 1000.0f; }
#endif
	static void SetTimeStepNonClipped(Real ts) { ms_fTimeStepNonClipped = ts; }
	static const uint32 &GetFrameCounter(void) { return m_FrameCounter; }
	static void SetFrameCounter(uint32 fc) { m_FrameCounter = fc; }
	static const uint32 &GetTimeInMilliseconds(void) { return m_snTimeInMilliseconds; }
	static void SetTimeInMilliseconds(uint32 t) { m_snTimeInMilliseconds = t; }
	static uint32 GetTimeInMillisecondsNonClipped(void) { return m_snTimeInMillisecondsNonClipped; }
	static void SetTimeInMillisecondsNonClipped(uint32 t) { m_snTimeInMillisecondsNonClipped = t; }
	static uint32 GetTimeInMillisecondsPauseMode(void) { return m_snTimeInMillisecondsPauseMode; }
	static void SetTimeInMillisecondsPauseMode(uint32 t) { m_snTimeInMillisecondsPauseMode = t; }
	static uint32 GetPreviousTimeInMilliseconds(void) { return m_snPreviousTimeInMilliseconds; }
	static void SetPreviousTimeInMilliseconds(uint32 t) { m_snPreviousTimeInMilliseconds = t; }
	static const Real &GetTimeScale(void) { return ms_fTimeScale; }
	static void SetTimeScale(Real ts) { ms_fTimeScale = ts; }
	static uint32 GetCyclesPerFrame();

	static bool GetIsPaused() { return m_UserPause || m_CodePause; }
	static bool GetIsUserPaused() { return m_UserPause; }
	static bool GetIsCodePaused() { return m_CodePause; }
	static void SetCodePause(bool pause) { m_CodePause = pause; }
	
	static void Initialise(void);
	static void Shutdown(void);
	static void Update(void);
	static void Suspend(void);
	static void Resume(void);
	static uint32 GetCyclesPerMillisecond(void);
	static uint32 GetCurrentTimeInCycles(void);
	static bool GetIsSlowMotionActive(void);
	static void Stop(void);
	static void StartUserPause(void);
	static void EndUserPause(void);

	friend bool GenericLoad(void);
	friend bool GenericSave(int file);
	friend class CMemoryCard;

#ifdef FIX_BUGS
	static Real GetDefaultTimeStep(void) { return 50.0f / 30.0f; }
	static Real GetTimeStepFix(void) { return GetTimeStep() / GetDefaultTimeStep(); }
	static uint32 GetLogicalFrameCounter(void) { return m_LogicalFrameCounter; }
	static uint32 GetLogicalFramesPassed(void) { return m_LogicalFramesPassed; }
#endif
};
