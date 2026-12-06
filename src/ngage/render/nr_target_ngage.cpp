// nr_target_ngage.cpp - rd::RasterTarget on CNRenderer (device build).
// CNRenderer is reached through the C glue in bench/nrenderer/nr_glue.*
// (compiled with GCC2 for the SDK's C++ ABI). PC counterpart:
// src/host/nr_target_host.cpp.
#include "nr_target.h"
extern "C" {
#include "nr_glue.h"
}

namespace rd {

// The RasterTarget bits are CNRenderer's TRenderState bits (nr_glue.h).
static_assert(RasterTarget::DepthEnable == NR_DEPTH_ENABLE && RasterTarget::DepthWrite == NR_DEPTH_WRITE &&
              RasterTarget::ColorWrite == NR_COLOR_WRITE && RasterTarget::Texture == NR_TEXTURE &&
              RasterTarget::ColorKey == NR_COLORKEY && RasterTarget::DoubleSide == NR_DOUBLE_SIDE &&
              RasterTarget::Blend50 == NR_ALPHA_BLEND, "state bits must match CNRenderer");

class NgageTarget : public RasterTarget
{
public:
	bool Open(void *nativeWindow)
	{
		if(nr_open(nativeWindow, &m_w, &m_h) != 0) return false;
		nr_set_blend(128, 128);    // EAlpha50: the only blend used (on while NR_ALPHA_BLEND is set)
		return true;
	}
	int  Width() const override { return m_w; }
	int  Height() const override { return m_h; }
	void Begin(uint32 rgb) override { nr_begin(rgb); }
	void SetStates(unsigned s) override { nr_set_states(s); }
	void SetTexture(const uint16 *t, int lw, int lh) override { nr_set_texture((void *)t, lw, lh); }
	void Draw(const ScreenVertex *tris, int count) override { nr_draw((nr_vertex *)tris, count); }
	void Present() override { nr_present(); }
private:
	int m_w = 176, m_h = 208;
};

static NgageTarget g_ngageTarget;

// Opens CNRenderer on the window and makes it the librw backend's target.
bool OpenNgageTarget(void *nativeWindow)
{
	if(!g_ngageTarget.Open(nativeWindow)) return false;
	SetRasterTarget(&g_ngageTarget);
	return true;
}

void CloseNgageTarget()
{
	SetRasterTarget(nullptr);
	nr_close();
}

} // namespace rd
