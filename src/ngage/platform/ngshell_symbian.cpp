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
#include <hal.h>
extern "C" {
#include "ngshell.h"
}

#ifndef NGSHELL_DEFAULT_APP_DIR
#define NGSHELL_DEFAULT_APP_DIR "E:\\System\\Apps\\GTA3\\"
#endif

static void RestoreCpuClock();                         // Display > CPU clock, at the end

namespace {

// TApaSystemEvent (apgtask.h): what the task list's "close" (TApaTask::EndTask)
// sends to the window group as an EEventUser event
const TInt KApaSystemEventShutdown = 1;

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
	TBool iQuit;                                   // closed from outside (task list)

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
		if(s->iQuit) {                             // ngshell_run then calls close()
			CActiveScheduler::Stop();
			return 0;
		}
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
	case EEventUser:
		// closed from the task list: the clock goes back to 104 MHz at once,
		// before the game's shutdown (the system kills a task that takes
		// too long to close), then the frame loop ends and close() runs
		if(*(TInt *)e.EventData() == KApaSystemEventShutdown) {
			RestoreCpuClock();
			iShell.iQuit = ETrue;
		}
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
	RestoreCpuClock();                                 // 104 MHz, the phone's own clock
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

// Display > CPU clock (Frontend.cpp), done the way the Pulse overclocking app
// does it (Pulse.app itself: its hwtricks.dll only does lights, vibration and
// contrast). Pulse ships no driver: the phone's ROM has the
// logical device "PLD01", and a one-byte command goes to it through
// RDevice::GetCaps. Command 0x80 | n switches the CPU to clock n of the
// model's table, command n switches clock n off again (back to 104 MHz).
// Pulse never switches from one raised clock straight to another: it switches
// the old one off, waits 250 ms and then switches the new one on. Read from
// Pulse.app (Thumb) by its EUSER calls: User::LoadLogicalDevice,
// RDevice::Open, RDevice::GetCaps, User::After.
namespace {

struct TClockStep { TUint8 iMHz; TUint8 iCode; };

// N-Gage (EModel 0x101f8c19): 130, 136, 143, 147, 149 and 156 MHz are 10-15
const TClockStep KClocksNGage[] = {
	{ 130, 10 }, { 136, 11 }, { 143, 12 }, { 147, 13 }, { 149, 14 }, { 156, 15 }
};
// N-Gage QD (any other model): 117 to 156 MHz are 1-9
const TClockStep KClocksQD[] = {
	{ 117, 1 }, { 121, 2 }, { 123, 3 }, { 130, 4 }, { 136, 5 }, { 143, 6 }, { 147, 7 }, { 149, 8 }, { 156, 9 }
};
const TInt KNGageModel = 0x101f8c19;

// The clocks the game may set (ngshell.h): the others in the tables above
// are still known, so a clock Pulse left behind can be switched off, but
// are refused as targets. Classic 130 / 147, QD 123 (and 104 on both).
TBool ClockViable(TInt mhz)
{
	if(mhz == NGS_CPU_CLOCK_STOCK) return ETrue;
	if(ngshell_is_classic_model()) return mhz == 130 || mhz == 147;
	return mhz == 123;
}
const TInt KClockSettle = 250000;                      // us, Pulse's wait between commands

// 0 = no command for this clock on this model (104 MHz, or a clock it does not have)
TInt ClockCode(TInt mhz)
{
	TInt model = 0;
	HAL::Get(HALData::EModel, model);
	const TClockStep *table = KClocksQD;
	TInt count = sizeof(KClocksQD) / sizeof(KClocksQD[0]);
	if(model == KNGageModel) {
		table = KClocksNGage;
		count = sizeof(KClocksNGage) / sizeof(KClocksNGage[0]);
	}
	for(TInt i = 0; i < count; i++)
		if(table[i].iMHz == mhz) return table[i].iCode;
	return 0;
}

void ClockCommand(RDevice &device, TInt command)
{
	TBuf8<1> buf;
	buf.SetLength(1);
	buf[0] = (TUint8)command;
	device.GetCaps(buf);
}

// Pulse keeps the clock it set in the global chunk "Pulse" (byte 0) while it
// runs; the game reads it as the clock at startup and keeps it up to date, so
// either can change the clock after the other.
TInt PulseChunkClock()
{
	RChunk chunk;
	if(chunk.OpenGlobal(_L("Pulse"), EFalse) != KErrNone) return 0;
	TInt mhz = chunk.Base()[0];
	chunk.Close();
	return mhz;
}

void PulseChunkSet(TInt mhz)
{
	RChunk chunk;
	if(chunk.OpenGlobal(_L("Pulse"), EFalse) != KErrNone) return;
	chunk.Base()[0] = (TUint8)mhz;
	chunk.Close();
}

TInt g_cpuClock = 0;                                   // 0 = not read yet

} // namespace

extern "C" int ngshell_set_cpu_clock(int mhz)
{
	if(g_cpuClock == 0) {
		g_cpuClock = PulseChunkClock();
		if(g_cpuClock == 0 || (g_cpuClock != NGS_CPU_CLOCK_STOCK && ClockCode(g_cpuClock) == 0))
			g_cpuClock = NGS_CPU_CLOCK_STOCK;
	}
	if(!ClockViable(mhz)) return KErrNotSupported;
	TInt newCode = ClockCode(mhz);
	if(mhz != NGS_CPU_CLOCK_STOCK && newCode == 0) return KErrNotSupported;
	if(mhz == g_cpuClock) return KErrNone;

	_LIT(KDriver, "PLD01");
	// The driver comes with Pulse: its SIS installs C:\System\Libs\pld01.ldd
	// (with pl01.dll and the recogniser PulseD.mdl, which loads it at boot).
	// LoadLogicalDevice("PLD01") failed with KErrNotFound (-1) on a phone
	// where Pulse works, so it is also loaded by its full path on C: and E:.
	// The device is opened only once a load says it is there (loaded now or
	// already): EKA2L1 stopped the game at RDevice::Open of a missing device.
	// Last, the game's own copy (launcher/pulse/, installed by gta3.sis when
	// present at build time): ngclk.ldd + ngck.dll in !:\System\Libs, the same
	// driver under other file names (ngclk.ldd imports ngck.dll), so it never
	// clashes with an installed Pulse (no file owned by two packages). The
	// device it makes is still "PLD01": whichever copy loads first, Pulse and
	// the game both open it. Pulse's own driver is tried first.
	TInt loadRc = User::LoadLogicalDevice(KDriver);
	if(loadRc != KErrNone && loadRc != KErrAlreadyExists)
		loadRc = User::LoadLogicalDevice(_L("C:\\System\\Libs\\PLD01.LDD"));
	if(loadRc != KErrNone && loadRc != KErrAlreadyExists)
		loadRc = User::LoadLogicalDevice(_L("E:\\System\\Libs\\PLD01.LDD"));
	if(loadRc != KErrNone && loadRc != KErrAlreadyExists) {
		TFileName own;
		own.Copy(TPtrC8((const TUint8 *)ngshell_app_dir()).Left(2));	// the game's drive
		own.Append(_L("\\System\\Libs\\NGCLK.LDD"));
		loadRc = User::LoadLogicalDevice(own);
		if(loadRc != KErrNone && loadRc != KErrAlreadyExists)
			loadRc = User::LoadLogicalDevice(_L("NGCLK"));
	}
	RDevice device;
	TInt rc = loadRc;
	if(loadRc == KErrNone || loadRc == KErrAlreadyExists)
		rc = device.Open(KDriver);
	if(rc != KErrNone) {
		TBuf<80> line;
		line.Format(_L("cpu clock: no PLD01 driver (load %d, open %d)"), loadRc, rc);
		TraceLine(line);
		return rc;
	}
	TInt oldCode = ClockCode(g_cpuClock);              // 0 at 104 MHz
	if(oldCode) {
		ClockCommand(device, oldCode);                 // back to 104 MHz
		if(newCode) User::After(KClockSettle);
	}
	if(newCode) ClockCommand(device, 0x80 | newCode);
	device.Close();
	User::After(KClockSettle);                         // as Pulse: let the clock settle

	TBuf<48> line;
	line.Format(_L("cpu clock: %d -> %d MHz"), g_cpuClock, mhz);
	TraceLine(line);
	g_cpuClock = mhz;
	PulseChunkSet(mhz);
	return KErrNone;
}

// ngshell.h: the original N-Gage ("Classic") has machine UID 0x101f8c19, the
// QD another one
extern "C" int ngshell_is_classic_model(void)
{
	TInt phone_id = 0;
	HAL::Get(HALData::EMachineUid, phone_id);
	return (0x101f8c19 == phone_id);
}

// ngshell_run, on exit: back to 104 MHz, the phone's own clock, whatever the
// game or Pulse had set (nothing is sent when it already runs at 104)
static void RestoreCpuClock()
{
	ngshell_set_cpu_clock(NGS_CPU_CLOCK_STOCK);
}
