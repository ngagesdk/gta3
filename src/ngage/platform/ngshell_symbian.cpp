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
#include <e32svr.h>
#include <e32hal.h>
#include <w32std.h>
#include <fbs.h>
#include <f32file.h>
#include <e32std.h>
extern "C" {
#include "ngshell.h"
}

#ifndef NGSHELL_DEFAULT_APP_DIR
#define NGSHELL_DEFAULT_APP_DIR "E:\\System\\Apps\\GTA3\\"
#endif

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
	TUint32 iFrameEndTick, iOutsideTicks;

	// Series 60 blocks a second key while one is held (Avkon's default key
	// block mode): with it, joystick + 5 or up + left came through as the
	// first key alone. Avkon apps opt out with CAknAppUi::SetKeyBlockMode;
	// without an app UI, the raw event EDisableKeyBlock (51) does the same,
	// as SDL's N-Gage renderer does. The mode follows the foreground app, so
	// it is sent again whenever the game gets the focus back.
	void DisableKeyBlocking()
	{
		TRawEvent e;
		e.Set((TRawEvent::TType)51);                   // EDisableKeyBlock
		iWs.SimulateRawEvent(e);
		iWs.Flush();
	}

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
		TUint32 now = User::TickCount();
		if(s->iFrameEndTick) s->iOutsideTicks += now - s->iFrameEndTick;
		ngshell_keep_awake();                          // keeps the backlight on (option)
		if(!s->iFrame(s->iUser)) {
			CActiveScheduler::Stop();
			return 0;
		}
		s->iFrameEndTick = User::TickCount();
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
		iGroup.SetName(_L("GTA3"));                    // the launcher (GTA3.app) finds a running game by it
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
		DisableKeyBlocking();                          // flushes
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
	case EEventFocusGained:
		iShell.DisableKeyBlocking();
		iShell.Push(NGS_EVENT_FOCUS_GAINED, NGS_KEY_NONE);
		break;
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

// Display > Backlight (Frontend.cpp). Reset per frame: the inactivity timeout
// is seconds, a frame is 50-200 ms; a load inside one frame calls
// ngshell_keep_awake from each loading screen it shows (ngage.cpp).
static TBool g_backlightAlwaysOn = ETrue;

extern "C" void ngshell_set_backlight_always_on(int on)
{
	g_backlightAlwaysOn = on ? ETrue : EFalse;
}

extern "C" void ngshell_keep_awake(void)
{
	if(g_backlightAlwaysOn)
		User::ResetInactivityTime();
}

// The game's folder: where the running executable lives, normally
// E:\System\Apps\GTA3\ (the SIS installs the launcher, gta3.exe and the data
// there; C: works the same). Taken from the process's own file name, so the
// install drive is not built in.
static char g_appDir[KMaxFileName + 1];   // plain array: no static constructor

extern "C" const char *ngshell_app_dir(void)
{
	if(g_appDir[0] == 0) {
		TParse parse;
		TFileName exe = RProcess().FileName();
		TPtr8 out((TUint8 *)g_appDir, 0, sizeof(g_appDir) - 1);
		if(parse.Set(exe, NULL, NULL) == KErrNone && parse.DrivePresent() && parse.PathPresent())
			out.Copy(parse.DriveAndPath());
		else
			out.Copy(_L8(NGSHELL_DEFAULT_APP_DIR));
		g_appDir[out.Length()] = 0;
	}
	return g_appDir;
}

// Creates a folder and its parents (RFs::MkDirAll); one that already exists is fine.
extern "C" int ngshell_make_dir(const char *path)
{
	RFs fs;
	TInt rc = fs.Connect();
	if(rc != KErrNone) return rc;
	TFileName name;
	name.Copy(TPtrC8((const TUint8 *)path).Left(name.MaxLength() - 1));
	if(name.Length() == 0 || name[name.Length() - 1] != '\\') name.Append('\\');
	rc = fs.MkDirAll(name);
	fs.Close();
	return rc == KErrAlreadyExists ? KErrNone : rc;
}

#ifndef NGAGE_NO_TRACE
// Every diagnostic line also goes to trace.txt in the game's folder: EKA2L1
// buffers its own log and loses the tail when it hangs or is killed. Events
// are written and flushed at once. The perf report's lines (6-8 every 2 s,
// all in one frame) collect in g_traceBuf and go out with one write and flush
// per window (ngshell_trace_flush): a flush to the card per line lengthened
// that frame. Built with GTA3_TRACE=OFF (NGAGE_NO_TRACE) all of it is empty:
// no file, no RDebug output, no heap walks.
static RFs g_traceFs;
static RFile g_traceFile;
static TBool g_traceTried = EFalse;
static TBool g_traceOpen = EFalse;
static TUint8 g_traceBuf[2048];   // plain array: no static constructor
static TInt g_traceLen = 0;

static void TraceWriteOut()
{
	if(g_traceOpen && g_traceLen > 0) {
		g_traceFile.Write(TPtrC8(g_traceBuf, g_traceLen));
		g_traceFile.Flush();
	}
	g_traceLen = 0;
}

static void TraceAppend(const TDesC &line)
{
	RDebug::Print(_L("gta3: %S"), &line);
	if(!g_traceTried) {
		g_traceTried = ETrue;
		if(g_traceFs.Connect() == KErrNone) {
			TFileName name;
			name.Copy(TPtrC8((const TUint8 *)ngshell_app_dir()));
			name.Append(_L("trace.txt"));
			if(g_traceFile.Replace(g_traceFs, name, EFileWrite | EFileShareAny) == KErrNone)
				g_traceOpen = ETrue;
			else
				g_traceFs.Close();
		}
	}
	if(!g_traceOpen) return;
	TBuf8<320> out;
	out.Copy(line.Left(318));
	out.Append('\r');
	out.Append('\n');
	if(g_traceLen + out.Length() > (TInt)sizeof(g_traceBuf)) TraceWriteOut();
	Mem::Copy(g_traceBuf + g_traceLen, out.Ptr(), out.Length());
	g_traceLen += out.Length();
}

// an event: written at once, after anything buffered
static void TraceLine(const TDesC &line)
{
	TraceAppend(line);
	TraceWriteOut();
}

extern "C" void ngshell_debug(const char *message)
{
	TBuf<512> line;
	line.Copy(TPtrC8((const TUint8 *)message).Left(line.MaxLength()));
	TraceLine(line);
}

extern "C" void ngshell_trace_buffered(const char *message)
{
	TBuf<512> line;
	line.Copy(TPtrC8((const TUint8 *)message).Left(line.MaxLength()));
	TraceAppend(line);
}

extern "C" void ngshell_trace_flush(void)
{
	TraceWriteOut();
}
#else
static inline void TraceLine(const TDesC &) {}
extern "C" void ngshell_debug(const char *) {}
extern "C" void ngshell_trace_buffered(const char *) {}
extern "C" void ngshell_trace_flush(void) {}
#endif

extern "C" void ngshell_heap_debug(const char *stage)
{
#ifdef NGAGE_NO_TRACE
	(void)stage;	// the heap walk below costs ~14 ms: nothing to report it to
#else
	TInt largest = 0;
	TInt allocated = 0;
	RHeap &heap = User::Heap();
	TInt freeBytes = heap.Available(largest);
	TInt allocations = heap.AllocSize(allocated);
	TBuf<160> label;
	label.Copy(TPtrC8((const TUint8 *)stage).Left(label.MaxLength()));
	TBuf<288> line;
	line.Format(_L("heap %S: size=%d allocated=%d cells=%d free=%d largest=%d"),
				&label, heap.Size(), allocated, allocations, freeBytes, largest);
	TraceLine(line);
#endif
}

extern "C" int ngshell_heap_allocated(void)
{
	TInt allocated = 0;
	User::Heap().AllocSize(allocated);
	return allocated;
}

extern "C" int ngshell_heap_size(void)
{
	return User::Heap().Size();
}

// The heap grows into free RAM: how far it can still go varies per run (6.61
// MB in early traces, 6.46 MB when it crashed after an island change).
extern "C" int ngshell_ram_free(void)
{
	TMemoryInfoV1Buf info;
	if(UserHal::MemoryInfo(info) != KErrNone) return -1;
	return info().iFreeRamInBytes;
}

// KERN-EXEC 3 said nothing about where it happened. On a CPU exception this
// writes what the game was doing (the open perf sections) and the heap to the
// trace, then takes itself away and returns: the instruction faults again and
// the thread panics as before.
static void (*g_crashHook)(char *, int) = 0;

static void OnException(TExcType aType)
{
	RThread().SetExceptionHandler(NULL, 0);
	char where[200];
	where[0] = 0;
	if(g_crashHook) g_crashHook(where, sizeof(where));
	TBuf<200> place;
	place.Copy(TPtrC8((const TUint8 *)where).Left(place.MaxLength()));
	TBuf<300> line;
	line.Format(_L("crash: exception %d in %S, free RAM %d K"), (TInt)aType, &place, ngshell_ram_free() / 1024);
	TraceLine(line);
	ngshell_heap_debug("at crash");
}

extern "C" void ngshell_set_crash_hook(void (*describe)(char *out, int size))
{
	g_crashHook = describe;
	// SDK 6.1: the handler belongs to the thread (RThread), User:: has none
	RThread().SetExceptionHandler(OnException, KExceptionFault | KExceptionInteger | KExceptionAbort);
}

// ESTLIB's malloc is the thread heap's User::Alloc: AllocLen reads the cell header.
extern "C" int ngshell_alloc_len(const void *block)
{
	return block ? User::AllocLen(block) : 0;
}

extern "C" int ngshell_error(const char *message, const char *path, int error)
{
	TBuf<128> line1;
	TBuf<256> line2;
	line1.Copy(TPtrC8((const TUint8 *)message).Left(96));
	line1.AppendFormat(_L(" (errno %d)"), error);
	line2.Copy(TPtrC8((const TUint8 *)path).Left(line2.MaxLength()));
	TraceLine(line1);
	TBuf<280> folder;
	folder.Format(_L("data folder: %S"), &line2);
	TraceLine(folder);

	RNotifier notifier;
	TInt rc = notifier.Connect();
	if(rc != KErrNone) {
		RDebug::Print(_L("gta3: cannot connect to notifier (Symbian error %d)"), rc);
		return rc;
	}
	TInt button = 0;
	TRequestStatus status;
	notifier.Notify(line1, line2, _L("OK"), KNullDesC, button, status);
	User::WaitForRequest(status);
	rc = status.Int();
	notifier.Close();
	if(rc != KErrNone) RDebug::Print(_L("gta3: cannot show error (Symbian error %d)"), rc);
	return rc;
}

// Read-only files for the streaming image (CdStreamNgage.cpp). ESTLIB's
// fseek + fread went through its stdio buffer: the seek dropped the buffer,
// the read came in buffer-sized file server requests and was copied again
// (about 300 K/s on the device). RFile::Read(pos, des) is one request that
// lands in the caller's buffer. Only the main thread reads.
static RFs g_fileFs;
static TBool g_fileFsOpen = EFalse;

extern "C" void *ngshell_file_open(const char *path)
{
	if(!g_fileFsOpen) {
		if(g_fileFs.Connect() != KErrNone) return 0;
		g_fileFsOpen = ETrue;
	}
	TFileName name;
	name.Copy(TPtrC8((const TUint8 *)path).Left(name.MaxLength()));
	RFile *file = new RFile;
	if(!file) return 0;
	if(file->Open(g_fileFs, name, EFileRead | EFileShareAny) != KErrNone) {
		delete file;
		return 0;
	}
	return file;
}

extern "C" int ngshell_file_read_at(void *file, unsigned long pos, void *buffer, int size)
{
	if(!file || size < 0) return -1;
	TPtr8 des((TUint8 *)buffer, size);
	if(((RFile *)file)->Read((TInt)pos, des, size) != KErrNone) return -1;
	return des.Length();
}

extern "C" long ngshell_file_size(void *file)
{
	TInt size = 0;
	if(!file || ((RFile *)file)->Size(size) != KErrNone) return -1;
	return size;
}

extern "C" void ngshell_file_close(void *file)
{
	if(!file) return;
	((RFile *)file)->Close();
	delete (RFile *)file;
}

extern "C" uint32_t ngshell_ms(void)
{
	// system tick = 1/64 s (15.625 ms): ms = ticks * 1000 / 64
	TUint32 t = g_shell ? User::TickCount() - g_shell->iStartTick : 0;
	return (uint32_t)(t * 125u / 8u);
}

extern "C" uint32_t ngshell_outside_ms_take(void)
{
	if(!g_shell) return 0;
	TUint32 t = g_shell->iOutsideTicks;
	g_shell->iOutsideTicks = 0;
	return (uint32_t)(t * 125u / 8u);
}

extern "C" void ngshell_present(const uint16_t *, int, int) {}   // CNRenderer draws to the window
