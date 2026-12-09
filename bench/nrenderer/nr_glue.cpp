// nr_glue.cpp - CNRenderer wrapper with a C interface (compiled with GCC2).
// The back buffer goes straight to the screen with direct screen access
// (DSA); while that is not running (not started yet, or aborted because
// another window is in front) it is a window graphics context BitBlt into
// the RWindow, through the window server.
#include <coemain.h>
#include <w32std.h>
#include <bitdev.h>                     // CFbsScreenDevice::Update (direct screen access)
#include <bitstd.h>                     // CFbsBitGc
#include <NRenderer.h>
#include "nr_glue.h"

static void (*g_trace)(const char*) = 0;           // nr_set_trace()
extern "C" void nr_set_trace(void (*fn)(const char *line))
{
	g_trace = fn;
}

static CNRenderer* g_nr = 0;
static CWindowGc*  g_gc = 0;
static RWindow*    g_window = 0;
static RWsSession* g_ws = 0;            // nr_set_display(), else CCoeEnv
static CWsScreenDevice* g_device = 0;

// Direct screen access: the window-server present cost an invalidate, a
// redraw cycle and a flush to another process every frame (Present 7-10 ms
// in the device traces, plus the server's own time). With DSA the frame is
// one same-mode blit into the frame buffer from this thread. The window
// server stops it (AbortNow) when something covers the window and offers
// it back (Restart) when the window is visible again.
class CNrDsa : public CBase, public MDirectScreenAccess
{
public:
	CDirectScreenAccess* iDsa;
	CFbsBitGc* iGc;
	TBool iDrawing;
	TInt iStarts, iAborts;

	void ConstructL(RWsSession& aWs, CWsScreenDevice& aDevice, RWindowBase& aWindow)
	{
		iDsa = CDirectScreenAccess::NewL(aWs, aDevice, aWindow, *this);
		Start();
	}
	~CNrDsa()
	{
		if (iDsa) iDsa->Cancel();
		delete iDsa;
	}
	void Start()
	{
		TRAPD(err, iDsa->StartL());
		if (err != KErrNone) {
			iDrawing = EFalse;
			Trace("nr: direct screen access not started (error %d): window-server present", err);
			return;
		}
		iGc = iDsa->Gc();
		RRegion* region = iDsa->DrawingRegion();
		if (region) iGc->SetClippingRegion(region);
		iDrawing = ETrue;
		if (iStarts++ == 0) Trace("nr: direct screen access on", 0);
	}
	void AbortNow(RDirectScreenAccess::TTerminationReasons)
	{
		iDrawing = EFalse;
		if (iAborts++ < 4) Trace("nr: direct screen access stopped (window covered), window-server present", 0);
	}
	void Restart(RDirectScreenAccess::TTerminationReasons)
	{
		Start();
	}
	static void Trace(const char* fmt, TInt value)
	{
		// GCC2 and ESTLIB-free: format with a descriptor
		if (!g_trace) return;
		TBuf8<120> line;
		line.Format(TPtrC8((const TUint8*)fmt), value);
		g_trace((const char*)line.PtrZ());
	}
};
static CNrDsa* g_dsa = 0;

extern "C" void nr_set_display(void* ws_session, void* screen_device)
{
	g_ws = (RWsSession*)ws_session;
	g_device = (CWsScreenDevice*)screen_device;
}

extern "C" int nr_open(void* native_window, int* width, int* height)
{
	g_window = (RWindow*)native_window;
	TRAPD(err, g_nr = CNRenderer::NewL());
	if (err != KErrNone || !g_nr)
		return -1;
	CWsScreenDevice* device = g_device;
	if (!device) {
		CCoeEnv* env = CCoeEnv::Static();
		if (env) device = env->ScreenDevice();
	}
	if (!device || device->CreateContext(g_gc) != KErrNone)
		return -2;
	TSize s = g_nr->Size();
	*width = s.iWidth;
	*height = s.iHeight;
	// direct screen access when the session is known (the game's shell);
	// without it, or if it fails, the window-server present below
	RWsSession* ws = g_ws;
	if (!ws && CCoeEnv::Static()) ws = &CCoeEnv::Static()->WsSession();
	if (ws) {
		g_dsa = new CNrDsa;
		if (g_dsa) {
			TRAPD(derr, g_dsa->ConstructL(*ws, *device, *g_window));
			if (derr != KErrNone) {
				CNrDsa::Trace("nr: direct screen access unavailable (error %d)", derr);
				delete g_dsa;
				g_dsa = 0;
			}
		}
	}
	return 0;
}

extern "C" void nr_set_states(unsigned mask)
{
	g_nr->SetRenderState(CNRenderer::EAllStates, EFalse);
	if (mask)
		g_nr->SetRenderState((CNRenderer::TRenderState)mask, ETrue);
}

extern "C" int nr_set_texture(void* texels, int log2w, int log2h)
{
	return g_nr->SetTexturePower2(texels, log2w, log2h) ? 1 : 0;
}

extern "C" void nr_set_clut(void* clut)
{
	g_nr->SetTextureCLUT(clut);
}

extern "C" void nr_set_blend(unsigned src, unsigned dst)
{
	g_nr->SetBlendFunc(src, dst);
}

extern "C" void nr_set_color(unsigned rgb)
{
	g_nr->SetCurrentColor(rgb);
}

extern "C" void nr_begin(unsigned clear_rgb)
{
	g_nr->BeginScene();
	g_nr->Clear(clear_rgb, 0);
	g_nr->ClearStatisticCounters();
}

extern "C" void nr_draw(nr_vertex* tris, int count)
{
	if (count > 0)
		g_nr->DrawTriangleList((TInt*)tris, count);
}

extern "C" unsigned nr_pixels(void)
{
	return g_nr->GetPixelCounter();
}

extern "C" unsigned nr_checksum(void)
{
	const TUint16* p = (const TUint16*)g_nr->BackBufferAddress();
	TInt n = g_nr->Size().iWidth * g_nr->Size().iHeight;
	TUint h = 2166136261u;                     // FNV-1a over the 16-bit pixels
	for (TInt i = 0; i < n; i++)
		h = (h ^ p[i]) * 16777619u;
	return h;
}

extern "C" void *nr_back_buffer(int *stride)
{
	if (stride) *stride = g_nr->Size().iWidth;
	return g_nr->BackBufferAddress();
}

extern "C" unsigned nr_peek(int index)
{
	return ((const TUint16*)g_nr->BackBufferAddress())[index];
}

extern "C" int nr_count_diff(unsigned ref)
{
	const TUint16* p = (const TUint16*)g_nr->BackBufferAddress();
	TInt n = g_nr->Size().iWidth * g_nr->Size().iHeight, c = 0;
	for (TInt i = 0; i < n; i++)
		if (p[i] != (TUint16)ref)
			c++;
	return c;
}

extern "C" void nr_present(void)
{
	g_nr->EndScene();
	if (g_dsa && g_dsa->iDrawing) {
		g_dsa->iGc->BitBlt(TPoint(0, 0), g_nr->Bitmap());
		g_dsa->iDsa->ScreenDevice()->Update();
		return;
	}
	// Draw inside a redraw cycle: the window is never validated otherwise and
	// the window server discards drawing done outside BeginRedraw/EndRedraw
	// (first device run: the bench ran to the end but nothing was visible).
	g_window->Invalidate();
	g_window->BeginRedraw();
	g_gc->Activate(*g_window);
	g_gc->BitBlt(TPoint(0, 0), g_nr->Bitmap());
	g_gc->Deactivate();
	g_window->EndRedraw();
	if (g_ws) g_ws->Flush();
	else CCoeEnv::Static()->WsSession().Flush();
}

extern "C" void nr_close(void)
{
	delete g_dsa;
	g_dsa = 0;
	delete g_gc;
	g_gc = 0;
	delete g_nr;
	g_nr = 0;
}
