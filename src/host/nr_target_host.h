// nr_target_host.h - rd::RasterTarget on the host NRenderer approximation.
// PC counterpart of src/ngage/render/nr_target_ngage.cpp.
#pragma once
#include "nr_target.h"
#include "nrenderer.h"
#include "soft_raster.h"

namespace host {

class HostTarget : public rd::RasterTarget
{
public:
	int  Width() const override { return NRenderer::Width; }
	int  Height() const override { return NRenderer::Height; }
	void Begin(std::uint32_t rgb) override;
	void SetStates(unsigned states) override;
	void SetTexture(const std::uint16_t *texels, int log2w, int log2h) override;
	void Draw(const rd::ScreenVertex *tris, int count) override;
	void Present() override { m_frames++; if(m_present) m_present(m_renderer.Pixels(), m_user); }
	std::uint16_t *BackBuffer(int &stride) override { stride = NRenderer::Width; return m_renderer.Pixels(); }

	// Draw with the game's own rasteriser (src/ngage/render/soft_raster.h,
	// the device's with GTA3_SOFT_RASTER) instead of the NRenderer model,
	// into the same pixels. Renderer().Depth() is then not updated.
	void UseSoftRaster(bool on) { m_useSoft = on; }
	bool UsesSoftRaster() const { return m_useSoft; }
	rd::SoftRaster &Soft() { return m_soft; }

	// Called with the 176x208 0x0RGB frame on Present (SDL window, file, test).
	void OnPresent(void (*fn)(const std::uint16_t *pixels, void *user), void *user) { m_present = fn; m_user = user; }
	NRenderer &Renderer() { return m_renderer; }
	int Errors() const { return m_errors; }
	int Frames() const { return m_frames; }
	int Triangles() const { return m_tris; }

private:
	void Check(bool ok, const char *error);
	NRenderer m_renderer;
	rd::SoftRaster m_soft{m_renderer.Pixels(), NRenderer::Width, NRenderer::Width, NRenderer::Height};
	bool m_useSoft = false;
	void (*m_present)(const std::uint16_t *, void *) = nullptr;
	void *m_user = nullptr;
	int m_errors = 0, m_frames = 0, m_tris = 0;
};

} // namespace host
