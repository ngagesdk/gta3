// nr_target_ngage.cpp - rd::RasterTarget on CNRenderer (device build).
// CNRenderer is reached through the C glue in bench/nrenderer/nr_glue.*
// (compiled with GCC2 for the SDK's C++ ABI). PC counterpart:
// src/host/nr_target_host.cpp.
//
// With NGAGE_SOFT_RASTER (CMake GTA3_SOFT_RASTER, default ON) the triangles
// are drawn by the game's own rasteriser (soft_raster.h) into CNRenderer's
// back buffer; CNRenderer only provides that buffer and shows it.
#include "nr_target.h"
#ifdef NGAGE_SOFT_RASTER
#include "soft_raster.h"
#include <new>
#include <cstdio>    // cxxstd: adds snprintf (ESTLIB lacks it)
#endif
extern "C" {
#include "nr_glue.h"
}
extern "C" void ngshell_debug(const char *message) __attribute__((weak));

namespace rd {

// The RasterTarget bits are CNRenderer's TRenderState bits (nr_glue.h).
static_assert((unsigned)RasterTarget::DepthEnable == (unsigned)NR_DEPTH_ENABLE && (unsigned)RasterTarget::DepthWrite == (unsigned)NR_DEPTH_WRITE &&
              (unsigned)RasterTarget::ColorWrite == (unsigned)NR_COLOR_WRITE && (unsigned)RasterTarget::Texture == (unsigned)NR_TEXTURE &&
              (unsigned)RasterTarget::ColorKey == (unsigned)NR_COLORKEY && (unsigned)RasterTarget::DoubleSide == (unsigned)NR_DOUBLE_SIDE &&
              (unsigned)RasterTarget::Blend50 == (unsigned)NR_ALPHA_BLEND, "state bits must match CNRenderer");

static void Trace(const char *line)
{
	if(ngshell_debug) ngshell_debug(line);
}

class NgageTarget : public RasterTarget
{
public:
	// Only ever a static object. The alignas(8) member makes the class over-aligned,
	// so the virtual deleting destructor would reference operator delete(void *,
	// std::align_val_t), which the N-Gage runtime does not provide. A class-scope
	// delete stops that lookup.
	static void operator delete(void *) {}

	bool Open(void *nativeWindow, void *wsSession, void *screenDevice)
	{
		if(wsSession) nr_set_display(wsSession, screenDevice);
		if(nr_open(nativeWindow, &m_w, &m_h) != 0) return false;
		nr_set_blend(128, 128);    // EAlpha50: the only blend used (on while NR_ALPHA_BLEND is set)
#ifdef NGAGE_SOFT_RASTER
		int stride = 0;
		uint16 *fb = (uint16 *)nr_back_buffer(&stride);
		if(fb && stride > 0) {
			m_soft = new(m_softStorage) SoftRaster(fb, stride, m_w, m_h);
			if(!m_soft->Ok()) {
				m_soft->~SoftRaster();
				m_soft = nullptr;
				Trace("soft raster: no memory for the depth buffer, using CNRenderer");
			} else {
				const char *why = nullptr;
				bool same = m_soft->SelfTest(why);
				char line[96];
				snprintf(line, sizeof(line), "soft raster: on, ARM spans %s%s%s",
					SoftRaster::AsmAvailable() ? (same ? "on" : "OFF (") : "not built",
					same ? "" : why, same ? "" : ")");
				Trace(line);
			}
		}
#endif
		return true;
	}
	void Close()
	{
#ifdef NGAGE_SOFT_RASTER
		if(m_soft) { m_soft->~SoftRaster(); m_soft = nullptr; }
#endif
	}
	int  Width() const override { return m_w; }
	int  Height() const override { return m_h; }
	void Begin(uint32 rgb) override
	{
#ifdef NGAGE_SOFT_RASTER
		if(m_soft) {
			nr_begin_scene();
			Refresh();
			m_soft->Begin(rgb);
			return;
		}
#endif
		nr_begin(rgb);
	}
	void SetStates(unsigned s) override
	{
#ifdef NGAGE_SOFT_RASTER
		if(m_soft) { m_soft->SetStates(s); return; }
#endif
		nr_set_states(s);
	}
	void SetTexture(const uint16 *t, int lw, int lh) override
	{
#ifdef NGAGE_SOFT_RASTER
		if(m_soft) { m_soft->SetTexture(t, lw, lh); return; }
#endif
		nr_set_texture((void *)t, lw, lh);
	}
	void Draw(const ScreenVertex *tris, int count) override
	{
#ifdef NGAGE_SOFT_RASTER
		if(m_soft) { m_soft->Draw(tris, count); return; }
#endif
		nr_draw((nr_vertex *)tris, count);
	}
	void Present() override { nr_present(); }
	uint16 *BackBuffer(int &stride) override
	{
#ifdef NGAGE_SOFT_RASTER
		if(m_soft) Refresh();
#endif
		return (uint16 *)nr_back_buffer(&stride);
	}
private:
#ifdef NGAGE_SOFT_RASTER
	// CNRenderer may swap buffers at EndScene: draw into the current one
	void Refresh()
	{
		int stride = 0;
		uint16 *fb = (uint16 *)nr_back_buffer(&stride);
		if(fb) m_soft->SetColourBuffer(fb, stride);
	}
	SoftRaster *m_soft = nullptr;
	alignas(8) unsigned char m_softStorage[sizeof(SoftRaster)];
#endif
	int m_w = 176, m_h = 208;
};

static NgageTarget g_ngageTarget;

// Opens CNRenderer on the window and makes it the current target. wsSession and
// screenDevice come from ngshell_info (the shell does not use CONE).
bool OpenNgageTarget(void *nativeWindow, void *wsSession, void *screenDevice)
{
	if(!g_ngageTarget.Open(nativeWindow, wsSession, screenDevice)) return false;
	SetRasterTarget(&g_ngageTarget);
	return true;
}

void CloseNgageTarget()
{
	SetRasterTarget(nullptr);
	g_ngageTarget.Close();
	nr_close();
}

} // namespace rd
