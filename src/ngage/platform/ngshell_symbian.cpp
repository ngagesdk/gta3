// ngshell_symbian.cpp - ngshell.h on Symbian (device build, GCC2).
// PC counterpart: src/host/ngshell_sdl.cpp. Window setup follows
// bench/nrenderer/ngage_window.cpp (adapted from the N-Gage toolchain).
#include <coemain.h>
#include <e32base.h>
#include <e32keys.h>
#include <w32std.h>
extern "C" {
#include "ngshell.h"
}

namespace {

enum { KQueue = 32 };

ngshell_key KeyOf(TInt scan)
{
	switch(scan) {
	case EStdKeyUpArrow:    return NGS_KEY_UP;
	case EStdKeyDownArrow:  return NGS_KEY_DOWN;
	case EStdKeyLeftArrow:  return NGS_KEY_LEFT;
	case EStdKeyRightArrow: return NGS_KEY_RIGHT;
	case EStdKeyDevice3:    return NGS_KEY_SELECT;
	case EStdKeyDevice0:    return NGS_KEY_SOFTLEFT;
	case EStdKeyDevice1:    return NGS_KEY_SOFTRIGHT;
	case EStdKeyBackspace:  return NGS_KEY_CLEAR;
	case '*':               return NGS_KEY_STAR;
	case EStdKeyHash:       return NGS_KEY_HASH;
	default:
		if(scan >= '0' && scan <= '9') return (ngshell_key)(NGS_KEY_0 + (scan - '0'));
		return NGS_KEY_NONE;
	}
}

class CShell;

// Window-server events as an active object: queued for ngshell_poll().
class CEvents : public CActive
{
public:
	CEvents(CShell &shell) : CActive(EPriorityStandard), iShell(shell) { CActiveScheduler::Add(this); }
	~CEvents() { Cancel(); }
	void Arm();
private:
	void RunL();
	void DoCancel();
	CShell &iShell;
};

class CShell : public CBase
{
public:
	CCoeEnv *iEnv;
	RWindow iWindow;
	TBool iWindowOpen;
	CEvents *iEvents;
	CIdle *iIdle;
	ngshell_frame_fn iFrame;
	void *iUser;
	ngshell_event iQueue[KQueue];
	TInt iHead, iTail;
	TUint32 iKeys;
	TBool iFocus;
	TUint32 iStartTick;

	void Push(ngshell_event_type type, ngshell_key key)
	{
		if(type == NGS_EVENT_KEY_DOWN && key) iKeys |= 1u << key;
		if(type == NGS_EVENT_KEY_UP && key) iKeys &= ~(1u << key);
		if(type == NGS_EVENT_FOCUS_LOST) { iFocus = EFalse; iKeys = 0; }
		if(type == NGS_EVENT_FOCUS_GAINED) iFocus = ETrue;
		TInt next = (iTail + 1) % KQueue;
		if(next == iHead) return;                      // full: drop
		iQueue[iTail].type = type;
		iQueue[iTail].key = key;
		iTail = next;
	}

	static TInt Frame(TAny *self)
	{
		CShell *s = (CShell *)self;
		User::ResetInactivityTime();                   // keep the backlight on
		if(!s->iFrame(s->iUser)) {
			CActiveScheduler::Stop();
			return 0;
		}
		return 1;                                      // call again
	}
};

void CEvents::Arm()
{
	iShell.iEnv->WsSession().EventReady(&iStatus);
	SetActive();
}

void CEvents::RunL()
{
	if(iStatus.Int() != KErrNone) return;
	TWsEvent e;
	iShell.iEnv->WsSession().GetEvent(e);
	Arm();
	switch(e.Type()) {
	case EEventKeyDown:     iShell.Push(NGS_EVENT_KEY_DOWN, KeyOf(e.Key()->iScanCode)); break;
	case EEventKeyUp:       iShell.Push(NGS_EVENT_KEY_UP, KeyOf(e.Key()->iScanCode)); break;
	case EEventFocusLost:   iShell.Push(NGS_EVENT_FOCUS_LOST, NGS_KEY_NONE); break;
	case EEventFocusGained: iShell.Push(NGS_EVENT_FOCUS_GAINED, NGS_KEY_NONE); break;
	default: break;
	}
}

void CEvents::DoCancel()
{
	iShell.iEnv->WsSession().EventReadyCancel();
}

CShell *g_shell = 0;

int Bits(TDisplayMode m)
{
	switch(m) {
	case EColor4K:  return 12;
	case EColor64K: return 16;
	case EColor16M: return 24;
	case EColor256: return 8;
	default:        return 12;
	}
}

void Destroy(CShell *s)
{
	if(!s) return;
	delete s->iIdle;
	delete s->iEvents;
	if(s->iWindowOpen) s->iWindow.Close();
	if(s->iEnv) s->iEnv->DestroyEnvironment();
	delete s;
}

} // namespace

extern "C" int ngshell_run(ngshell_open_fn open, ngshell_frame_fn frame, ngshell_close_fn close, void *user)
{
	if(g_shell || !frame) return -1;
	CShell *s = new CShell;                            // CBase zero-fills
	if(!s) return -1;
	g_shell = s;
	s->iFrame = frame;
	s->iUser = user;
	s->iFocus = ETrue;
	s->iStartTick = User::TickCount();
	// window server session, root window group, screen device, active scheduler
	CCoeEnv *env = new CCoeEnv;
	TInt err = env ? KErrNone : KErrNoMemory;
	if(env) TRAP(err, env->ConstructL(ETrue));
	if(err != KErrNone) { delete env; g_shell = 0; delete s; return -1; }
	s->iEnv = env;
	env->Cancel();                                     // we read window-server events ourselves
	env->RootWin().SetOrdinalPosition(0);
	s->iWindow = RWindow(env->WsSession());
	if(s->iWindow.Construct(env->RootWin(), (TUint32)s) != KErrNone) { Destroy(s); g_shell = 0; return -1; }
	s->iWindowOpen = ETrue;
	TSize size = env->ScreenDevice()->SizeInPixels();
	s->iWindow.SetRequiredDisplayMode(env->ScreenDevice()->DisplayMode());
	s->iWindow.SetExtent(TPoint(0, 0), size);
	s->iWindow.Activate();
	env->WsSession().Flush();

	s->iEvents = new CEvents(*s);
	TRAP(err, s->iIdle = CIdle::NewL(CActive::EPriorityIdle));
	if(!s->iEvents || err != KErrNone) { Destroy(s); g_shell = 0; return -1; }
	s->iEvents->Arm();

	ngshell_info info;
	info.native_window = &s->iWindow;
	info.width = size.iWidth;
	info.height = size.iHeight;
	info.color_bits = Bits(env->ScreenDevice()->DisplayMode());
	int rc = open ? open(&info, user) : 0;
	if(rc == 0) {
		s->iIdle->Start(TCallBack(CShell::Frame, s));
		CActiveScheduler::Start();                     // returns after Frame() stops it
	}
	if(close) close(user);
	Destroy(s);
	g_shell = 0;
	return rc;
}

extern "C" int ngshell_poll(ngshell_event *ev)
{
	CShell *s = g_shell;
	if(!s || !ev || s->iHead == s->iTail) return 0;
	*ev = s->iQueue[s->iHead];
	s->iHead = (s->iHead + 1) % KQueue;
	return 1;
}

extern "C" uint32_t ngshell_keys(void) { return g_shell ? g_shell->iKeys : 0; }

extern "C" uint32_t ngshell_ms(void)
{
	// system tick = 1/64 s (15.625 ms): ms = ticks * 1000 / 64
	TUint32 t = g_shell ? User::TickCount() - g_shell->iStartTick : 0;
	return (uint32_t)(t * 125u / 8u);
}

extern "C" void ngshell_present(const uint16_t *, int, int) {}   // CNRenderer draws to the window
