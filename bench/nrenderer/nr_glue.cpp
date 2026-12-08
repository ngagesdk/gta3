// nr_glue.cpp - CNRenderer wrapper with a C interface (compiled with GCC2).
// The back buffer is shown with a window graphics context BitBlt into the
// RWindow created by ngage_window.cpp.
#include <coemain.h>
#include <w32std.h>
#include <NRenderer.h>
#include "nr_glue.h"

static CNRenderer* g_nr = 0;
static CWindowGc*  g_gc = 0;
static RWindow*    g_window = 0;
static RWsSession* g_ws = 0;            // nr_set_display(), else CCoeEnv
static CWsScreenDevice* g_device = 0;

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

extern "C" void nr_begin_scene(void)
{
	g_nr->BeginScene();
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
	delete g_gc;
	g_gc = 0;
	delete g_nr;
	g_nr = 0;
}
