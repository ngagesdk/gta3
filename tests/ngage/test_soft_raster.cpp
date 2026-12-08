// test_soft_raster.cpp - rd::SoftRaster (the device's own rasteriser,
// src/ngage/render/soft_raster.cpp) against the host NRenderer model, which
// follows CNRenderer's documented rules (docs/NGAGE_ASSETS.md).
//
// The same random triangles, states and textures go through both; colour and
// depth must agree. SoftRaster works in fixed point and NRenderer in double,
// so a pixel exactly on an edge or a texel boundary may land differently:
// a small mismatch rate is allowed, anything more is a bug.
#include "nr_target_host.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

void fx::OverflowTrap(const char *what) { std::fprintf(stderr, "fixed-point overflow: %s\n", what); std::abort(); }

static void Check(bool condition, const char *what)
{
	if(!condition) { std::fprintf(stderr, "FAIL: %s\n", what); std::exit(1); }
}

static unsigned gSeed = 12345;
static unsigned Rand() { gSeed = gSeed * 1103515245u + 12345u; return gSeed >> 8; }
static int Range(int lo, int hi) { return lo + (int)(Rand() % (unsigned)(hi - lo + 1)); }

using host::HostTarget;
using host::NRenderer;
using rd::RasterTarget;

struct Pair
{
	HostTarget model, soft;
	Pair() { soft.UseSoftRaster(true); }
	void States(unsigned s) { model.SetStates(s); soft.SetStates(s); }
	void Texture(const std::uint16_t *t, int lw, int lh) { model.SetTexture(t, lw, lh); soft.SetTexture(t, lw, lh); }
	void Begin(std::uint32_t rgb) { model.Begin(rgb); soft.Begin(rgb); }
	void Draw(const rd::ScreenVertex *v, int n) { model.Draw(v, n); soft.Draw(v, n); }
	int ColourDiff() const
	{
		const std::uint16_t *a = const_cast<HostTarget &>(model).Renderer().Pixels();
		const std::uint16_t *b = const_cast<HostTarget &>(soft).Renderer().Pixels();
		int n = 0;
		for(int i = 0; i < NRenderer::Width * NRenderer::Height; i++) n += a[i] != b[i];
		return n;
	}
	int DepthDiff(int tolerance) const
	{
		const std::uint16_t *a = const_cast<HostTarget &>(model).Renderer().Depth();
		const std::uint16_t *b = const_cast<HostTarget &>(soft).Soft().Depth();
		int n = 0;
		for(int i = 0; i < NRenderer::Width * NRenderer::Height; i++) n += std::abs(a[i] - b[i]) > tolerance;
		return n;
	}
};

static void Exact(Pair &p, const char *what)
{
	int c = p.ColourDiff(), d = p.DepthDiff(0);
	if(c || d) { std::fprintf(stderr, "%s: %d colour, %d depth pixels differ\n", what, c, d); Check(false, what); }
}

int main()
{
	static Pair p;
	const unsigned CW = RasterTarget::ColorWrite, DW = RasterTarget::DepthWrite, DT = RasterTarget::DepthEnable;
	const unsigned TEX = RasterTarget::Texture, KEY = RasterTarget::ColorKey, DS = RasterTarget::DoubleSide;
	const unsigned B50 = RasterTarget::Blend50;

	// clear honours the write masks
	p.States(CW | DW); p.Begin(0x123456); Exact(p, "clear");
	p.States(CW);      p.Begin(0xabcdef); Exact(p, "colour-only clear");
	p.States(CW | DW); p.Begin(0);

	// axis-aligned quads hit pixel centres exactly: no tolerance
	rd::ScreenVertex quad[6] = {
		{0, 0, 100, 0, 0, 255}, {10, 0, 100, 65536, 0, 255}, {10, 10, 100, 65536, 65536, 255},
		{0, 0, 100, 0, 0, 255}, {10, 10, 100, 65536, 65536, 255}, {0, 10, 100, 0, 65536, 255}
	};
	p.States(CW | DW | DT); p.Draw(quad, 2); Exact(p, "flat quad");
	std::uint16_t checker[16];
	for(int i = 0; i < 16; i++) checker[i] = (std::uint16_t)(((i ^ (i >> 2)) & 1) ? 0x0f00 : 0x00f0);
	p.Texture(checker, 2, 2);
	p.States(CW | DW | DT | TEX); p.Draw(quad, 2); Exact(p, "textured quad");
	p.States(CW | B50 | TEX); p.Draw(quad, 2); Exact(p, "blended quad");
	rd::ScreenVertex back[3] = { quad[0], quad[2], quad[1] };
	p.States(CW | DW | DT); p.Begin(0); p.Draw(back, 1); Exact(p, "back face dropped");
	p.States(CW | DW | DT | DS); p.Draw(back, 1); Exact(p, "double-sided back face");

	// random triangles, states and textures
	static std::uint16_t tex[128 * 128];
	const unsigned stateSets[] = {
		CW | DW | DT | TEX, CW | DW | DT | TEX | KEY, CW | DW | DT, CW | DT | TEX,
		CW | DW | DT | TEX | DS, CW | TEX | B50, CW | DT | TEX | KEY | B50, DW | DT, CW,
	};
	long long colourBad = 0, depthBad = 0, covered = 0;
	const int rounds = 400;
	for(int round = 0; round < rounds; round++) {
		int lw = Range(0, 7), lh = Range(0, 7);
		for(int i = 0; i < (1 << (lw + lh)); i++) tex[i] = (std::uint16_t)(Rand() % 8 == 0 ? 0 : (Rand() & 0x0fff) | 1);
		unsigned states = stateSets[Rand() % (sizeof stateSets / sizeof stateSets[0])];
		p.States(CW | DW); p.Begin(Rand() & 0xffffff);
		p.Texture(tex, lw, lh);
		p.States(states);
		rd::ScreenVertex tris[3 * 8];
		int n = Range(1, 8);
		bool small = round % 2 == 0;
		for(int i = 0; i < 3 * n; i++) {
			rd::ScreenVertex &v = tris[i];
			if(small) { v.x = Range(-20, 196); v.y = Range(-20, 228); }
			else      { v.x = Range(-400, 576); v.y = Range(-400, 608); }
			v.ooz = round % 5 == 0 ? Range(0, 80000) : Range(200, 60000);
			v.u = Range(-4 * 65536, 4 * 65536);
			v.v = Range(-4 * 65536, 4 * 65536);
			v.light = 255;
		}
		const std::uint16_t *before = p.model.Renderer().Pixels();
		std::vector<std::uint16_t> clear(before, before + NRenderer::Width * NRenderer::Height);
		p.Draw(tris, n);
		int changed = 0;
		for(int i = 0; i < NRenderer::Width * NRenderer::Height; i++) changed += before[i] != clear[i];
		covered += changed;
		colourBad += p.ColourDiff();
		int dd = p.DepthDiff(1);
		depthBad += dd;
		if(dd && std::getenv("SOFT_RASTER_VERBOSE")) {
			const std::uint16_t *a = p.model.Renderer().Depth(), *b = p.soft.Soft().Depth();
			int worst = 0, at = 0;
			for(int i = 0; i < NRenderer::Width * NRenderer::Height; i++) if(std::abs(a[i] - b[i]) > worst) { worst = std::abs(a[i] - b[i]); at = i; }
			std::printf("round %d states %#x n %d: %d depth, worst %d at %d,%d (model %d soft %d)\n", round, states, n, dd, worst, at % 176, at / 176, a[at], b[at]);
		}
	}
	std::printf("soft raster: %lld covered pixels, %lld colour and %lld depth mismatches\n", covered, colourBad, depthBad);
	Check(covered > 100000, "random triangles cover the screen");
	Check(colourBad * 1000 <= covered, "colour mismatch rate at most 0.1%");
	Check(depthBad * 1000 <= covered, "depth mismatch rate at most 0.1%");

	rd::SoftRaster::Stats s;
	p.soft.Soft().TakeStats(s);
	std::printf("soft raster: %d triangles, %d drawn, %d spans, %d pixels\n", s.tris, s.trisDrawn, s.spans, s.pixels);
	std::puts("test_soft_raster: ok");
	return 0;
}
