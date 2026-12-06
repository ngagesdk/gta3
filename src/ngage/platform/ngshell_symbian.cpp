// ngshell_symbian.cpp - ngshell.h on Symbian (device build, GCC2).
// PC counterpart: src/host/ngshell_sdl.cpp.
//
// No CONE: the shell owns the window-server session, window group, screen
// device, FBS session and active scheduler. With a CCoeEnv, CONE reads
// window-server events itself; once the active scheduler runs, its read and
// ours collide ("WSERV 8: event read already outstanding", first device
// run of bench/shelltest). Here exactly one active object (CEvents) reads
// events. nr_glue gets the session and screen device via nr_set_display().
#include <e32base.h>
#include <e32keys.h>
#include <w32std.h>
#include <fbs.h>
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

// The only reader of window-server events: queued for ngshell_poll().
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
	CActiveScheduler *iScheduler;
	TBool iFbs;
	RWsSession iWs;
	TBool iWsOpen;
	CWsScreenDevice *iDevice;
	RWindowGroup iGroup;
	TBool iGroupOpen;
	RWindow iWindow;
	TBool iWindowOpen;
	CEvents *iEvents;
	CIdle *iIdle;
	ngshell_frame_fn iFrame;
	void *iUser;
	ngshell_event iQueue[KQueue];
	TInt iHead, iTail;
	TUint32 iKeys;
	TUint32 iStartTick;

	void Push(ngshell_event_type type, ngshell_key key)
	{
		if(type == NGS_EVENT_KEY_DOWN && key) iKeys |= 1u << key;
		if(type == NGS_EVENT_KEY_UP && key) iKeys &= ~(1u << key);
		if(type == NGS_EVENT_FOCUS_LOST) iKeys = 0;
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

	void ConstructL()
	{
		iScheduler = new (ELeave) CActiveScheduler;
		CActiveScheduler::Install(iScheduler);
		User::LeaveIfError(RFbsSession::Connect());    // CNRenderer draws into a CFbsBitmap
		iFbs = ETrue;
		User::LeaveIfError(iWs.Connect());
		iWsOpen = ETrue;
		iDevice = new (ELeave) CWsScreenDevice(iWs);
		User::LeaveIfError(iDevice->Construct());
		iGroup = RWindowGroup(iWs);
		User::LeaveIfError(iGroup.Construct((TUint32)&iGroup, ETrue));   // accepts keyboard focus
		iGroupOpen = ETrue;
		iGroup.SetOrdinalPosition(0);                  // in front: receives the keys
		iWindow = RWindow(iWs);
		User::LeaveIfError(iWindow.Construct(iGroup, (TUint32)&iWindow));
		iWindowOpen = ETrue;
		iWindow.SetRequiredDisplayMode(iDevice->DisplayMode());
		iWindow.SetExtent(TPoint(0, 0), iDevice->SizeInPixels());
		iWindow.Activate();
		iEvents = new (ELeave) CEvents(*this);
		iIdle = CIdle::NewL(CActive::EPriorityIdle);
		iEvents->Arm();
		iWs.Flush();
	}

	~CShell()
	{
		delete iIdle;
		delete iEvents;
		if(iWindowOpen) iWindow.Close();
		if(iGroupOpen) iGroup.Close();
		delete iDevice;
		if(iWsOpen) iWs.Close();
		if(iFbs) RFbsSession::Disconnect();
		if(iScheduler) {
			CActiveScheduler::Install(NULL);
			delete iScheduler;
		}
	}
};

void CEvents::Arm()
{
	iShell.iWs.EventReady(&iStatus);
	SetActive();
}

void CEvents::RunL()
{
	if(iStatus.Int() != KErrNone) return;
	TWsEvent e;
	iShell.iWs.GetEvent(e);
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
	iShell.iWs.EventReadyCancel();
}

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

CShell *g_shell = 0;

} // namespace

extern "C" int ngshell_run(ngshell_open_fn open, ngshell_frame_fn frame, ngshell_close_fn close, void *user)
{
	if(g_shell || !frame) return -1;
	CShell *s = new CShell;                            // CBase zero-fills
	if(!s) return -1;
	TRAPD(err, s->ConstructL());
	if(err != KErrNone) { delete s; return err; }
	g_shell = s;
	s->iFrame = frame;
	s->iUser = user;
	s->iStartTick = User::TickCount();

	ngshell_info info;
	info.native_window = &s->iWindow;
	info.ws_session = &s->iWs;
	info.screen_device = s->iDevice;
	info.width = s->iDevice->SizeInPixels().iWidth;
	info.height = s->iDevice->SizeInPixels().iHeight;
	info.color_bits = Bits(s->iDevice->DisplayMode());
	int rc = open ? open(&info, user) : 0;
	if(rc == 0) {
		s->iIdle->Start(TCallBack(CShell::Frame, s));
		CActiveScheduler::Start();                     // returns after Frame() stops it
	}
	if(close) close(user);
	g_shell = 0;
	delete s;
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
