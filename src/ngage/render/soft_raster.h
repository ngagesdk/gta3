// soft_raster.h - the game's own triangle rasteriser, in place of CNRenderer.
//
// NRenderer is a closed library whose fill rate is the frame's largest cost
// on the device (a translucent text box alone took ~45 ms). SoftRaster draws
// the same ScreenVertex triangles into a 16-bit 0x0RGB buffer that the owner
// supplies (CNRenderer's back buffer on the device, the host renderer's on
// the PC), with the semantics the game relies on from NRenderer
// (docs/NGAGE_ASSETS.md, src/host/nrenderer.cpp):
//
//   * pixel centres, top-left fill rule; triangles with negative area are
//     dropped unless DoubleSide is set (then drawn flipped)
//   * depth: 16-bit, the vertex 1/z (ooz, Q16.16) interpolated linearly and
//     saturated at 65535; test greater-or-equal; Clear writes depth 0
//   * texels drawn unchanged (the game never enables NRenderer lighting);
//     with ColorKey, texel 0x0000 leaves colour and depth untouched
//   * Blend50: (source + destination) / 2 per channel
//   * u/v: Q16.16 where 1.0 is the whole texture, wrapping
//
// Spans are affine, stepped in 0.32 "texture periods" so that wrapping is
// free. The hottest spans (depth test + write, textured, with and without
// colour key) have ARM assembly versions (soft_span_arm.cpp); a self-test at
// start compares them with the C spans and keeps C if they differ.
#pragma once
#include "nr_target.h"

namespace rd {

class SoftRaster : public RasterTarget
{
public:
	// colour: width x height 16-bit pixels, stride in pixels. The depth buffer
	// is allocated here (width x height x 2 bytes); Ok() is false if that failed.
	SoftRaster(uint16 *colour, int stride, int width, int height);
	~SoftRaster() override;
	bool Ok() const { return m_depth != nullptr; }

	int  Width() const override { return m_w; }
	int  Height() const override { return m_h; }
	void Begin(uint32 clearRgb) override;
	void SetStates(unsigned states) override { m_states = states; }
	void SetTexture(const uint16 *texels, int log2w, int log2h) override;
	void Draw(const ScreenVertex *tris, int count) override;
	void Present() override {}
	uint16 *BackBuffer(int &stride) override { stride = m_stride; return m_colour; }

	// Clear as NRenderer does: colour if ColorWrite is set, depth if DepthWrite.
	void Clear(uint32 rgb, unsigned states);
	// Point at another colour buffer (same size), e.g. when the owner's moves.
	void SetColourBuffer(uint16 *colour, int stride) { m_colour = colour; m_stride = stride; }
	const uint16 *Depth() const { return m_depth; }

	// ARM span routines: available (compiled for ARM), and in use.
	static bool AsmAvailable();
	bool AsmEnabled() const { return m_useAsm; }
	void EnableAsm(bool on) { m_useAsm = on && AsmAvailable(); }
	// Draw test spans with the assembly and the C routines and compare the
	// results; disables the assembly on a mismatch. Returns true if they agree
	// (or there is no assembly). why: a short description of the first mismatch.
	bool SelfTest(const char *&why);

	struct Stats { int tris, trisDrawn, spans, pixels; };
	void TakeStats(Stats &s) { s = m_stats; m_stats = Stats{}; }

private:
	void DrawTriangle(const ScreenVertex &a, const ScreenVertex &b, const ScreenVertex &c);

	uint16 *m_colour;
	uint16 *m_depth;
	int m_stride, m_w, m_h;
	unsigned m_states = ColorWrite;
	const uint16 *m_tex = nullptr;
	int m_lw = 0, m_lh = 0;
	bool m_useAsm = false;
	Stats m_stats{};
};

// Shared with soft_span_arm.cpp: one span's start values and steps.
struct SpanArgs
{
	uint16 *dst;            // first pixel
	int32 depthOffset;      // bytes from a colour pixel to its depth value
	int count;              // pixels, > 0
	uint32 u, v;            // 0.32 texture periods
	int32 z;                // depth << 8 (no saturation needed: <= 65535 << 8)
	uint32 du, dv;
	int32 dz;
	const uint16 *tex;
	int lw, lh;             // texture size, log2
};

} // namespace rd

// ARM span routines (soft_span_arm.cpp), only on ARM builds.
extern "C" void ng_span_zw_tex(const rd::SpanArgs *a);      // depth test >=, depth write, texture
extern "C" void ng_span_zw_tex_key(const rd::SpanArgs *a);  // the same, texel 0 transparent
