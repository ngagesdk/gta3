// nr_target.h - the rasteriser behind gta3_render's ScreenVertex output.
//
// The N-Gage librw backend (vendor/librw/src/ngage/rwngage.cpp) draws only
// through this interface, so the same backend runs on the device and on the PC:
//   device: CNRenderer via the GCC2 glue    (src/ngage/render/nr_target_ngage.cpp)
//   PC:     host::NRenderer approximation   (src/host/nr_target_host.cpp)
//
// Texels are 16-bit 0x0RGB (the device's 12-bit display format); texel
// 0x0000 is transparent when ColorKey is set. Textures are 2^log2w x 2^log2h
// and stay owned by the caller while bound. NRenderer findings that shape
// this interface (docs/NGAGE_ASSETS.md): untextured triangles with depth
// draw nothing, so callers bind a solid texture instead; CLUTs do not work;
// the only blend is a constant 50/50 mix.
#pragma once
#include "fx_render.h"

namespace rd {

class RasterTarget
{
public:
	enum : unsigned {
		DepthEnable = 0x0001, DepthWrite = 0x0002, ColorWrite = 0x0004,
		Texture = 0x0010, ColorKey = 0x0020, DoubleSide = 0x0400,
		Blend50 = 0x8000,       // constant 50/50 blend with the frame buffer
	};
	virtual ~RasterTarget() {}
	virtual int  Width() const = 0;
	virtual int  Height() const = 0;
	// Start a frame: clear colour (0xRRGGBB) and depth.
	virtual void Begin(uint32 clearRgb) = 0;
	virtual void SetStates(unsigned states) = 0;
	virtual void SetTexture(const uint16 *texels, int log2w, int log2h) = 0;
	virtual void Draw(const ScreenVertex *tris, int count) = 0;   // count = triangles
	virtual void Present() = 0;
	// The 16-bit 0x0RGB back buffer (stride in pixels) for drawing straight
	// into it between Draw calls (the pixel font), or nullptr if there is none.
	virtual uint16 *BackBuffer(int &stride) { stride = 0; return nullptr; }
};

// The target the librw backend draws to. Set before rw::Engine::start().
void SetRasterTarget(RasterTarget *target);
RasterTarget *GetRasterTarget();

} // namespace rd
