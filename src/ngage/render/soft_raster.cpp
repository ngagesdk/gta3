// soft_raster.cpp - see soft_raster.h. Integer only, no division in the
// pixel loops: one normalised reciprocal per triangle (table seed + Newton,
// as fx::DivRaw) and one fx::DivRaw per edge.
#include "soft_raster.h"
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

namespace rd {

using fx::uint64;

namespace {

enum : unsigned {
	F_DT = 1, F_DW = 2, F_CW = 4, F_TEX = 8, F_KEY = 16, F_BLEND = 32,
	F_ALL = 63,
};

unsigned SpanFlags(unsigned states)
{
	unsigned f = 0;
	if(states & RasterTarget::DepthEnable) f |= F_DT;
	if(states & RasterTarget::DepthWrite)  f |= F_DW;
	if(states & RasterTarget::ColorWrite)  f |= F_CW;
	if(states & RasterTarget::Texture)     f |= F_TEX;
	if((states & RasterTarget::ColorKey) && (states & RasterTarget::Texture)) f |= F_KEY;
	if(states & RasterTarget::Blend50)     f |= F_BLEND;
	return f;
}

// 1/a for a > 0 as y * 2^-s, y in (2^30, 2^31] (fx_math.cpp RecipCore).
struct InvArea { uint32 y; int s; };

InvArea Inverse(uint32 a)
{
	int n = fx::Clz32(a);
	uint32 m = a << n;
	uint32 y = fx::lut::kRecip[(m >> 23) & 0xff];
	for(int k = 0; k < 2; k++) {
		uint32 my = (uint32)(((uint64)m * y) >> 32);
		uint32 e = 0x80000000u - my;
		y = (uint32)(((uint64)y * e) >> 30);
	}
	return InvArea{ y, 62 - n };
}

// n * 2^extra / area, n signed with |n| < 2^47; the low 64 bits.
int64 Grad(int64 n, const InvArea &r, int extra)
{
	bool neg = n < 0;
	uint64 un = neg ? (uint64)-n : (uint64)n;
	uint32 nl = (uint32)un, nh = (uint32)(un >> 32);
	int k = r.s - extra;                  // >= 15 for extra <= 16
	uint64 q = ((uint64)nl * r.y) >> k;
	uint64 h = (uint64)nh * r.y;
	q += k <= 32 ? h << (32 - k) : h >> (k - 32);
	return neg ? -(int64)q : (int64)q;
}

inline uint16 Avg444(uint16 s, uint16 d)
{
	// floor((s + d) / 2) per 4-bit channel
	return (uint16)((s & d) + (((s ^ d) & 0xEEE) >> 1));
}

// One span in C, specialised on the span flags. z is depth << 8.
struct SpanC
{
	uint16 *dst, *zb;
	int n;
	uint32 u, v, du, dv;
	int64 z, dz;
	const uint16 *tex;
	int lw;
	int ush, vsh;
	uint32 umask, vmask;
};

template<unsigned F>
void DrawSpan(const SpanC &s)
{
	uint16 *dst = s.dst, *zb = s.zb;
	uint32 u = s.u, v = s.v;
	int64 z = s.z;
	for(int i = 0; i < s.n; i++, u += s.du, v += s.dv, z += s.dz) {
		uint32 d = 0;
		if(F & (F_DT | F_DW)) {
			int64 zz = z >> 8;
			d = zz < 0 ? 0 : zz > 65535 ? 65535 : (uint32)zz;
			if((F & F_DT) && d < zb[i]) continue;
		}
		uint16 c = 0x0FFF;
		if(F & F_TEX) {
			c = s.tex[(((v >> s.vsh) & s.vmask) << s.lw) | ((u >> s.ush) & s.umask)];
			if((F & F_KEY) && c == 0) continue;
		}
		if(F & F_DW) zb[i] = (uint16)d;
		if(F & F_CW) dst[i] = (F & F_BLEND) ? Avg444(c, dst[i]) : c;
	}
}

typedef void (*SpanFn)(const SpanC &);
#define SR_X(i) &DrawSpan<(i)>,
#define SR_X4(i) SR_X(i) SR_X(i + 1) SR_X(i + 2) SR_X(i + 3)
#define SR_X16(i) SR_X4(i) SR_X4(i + 4) SR_X4(i + 8) SR_X4(i + 12)
const SpanFn kSpans[64] = { SR_X16(0) SR_X16(16) SR_X16(32) SR_X16(48) };
#undef SR_X
#undef SR_X4
#undef SR_X16

void Fill16(uint16 *p, int n, uint16 value)
{
	if(n <= 0) return;
	if(((size_t)p & 2) != 0) { *p++ = value; n--; }
	uint32 pair = (uint32)value | (uint32)value << 16;
	uint32 *w = (uint32 *)p;
	int pairs = n >> 1;
	for(int i = 0; i < pairs; i++) w[i] = pair;
	if(n & 1) p[n - 1] = value;
}

#if defined(__arm__) && !defined(NGAGE_SOFT_RASTER_NO_ASM)
const bool kHaveAsm = true;
static_assert(sizeof(void *) == 4, "SpanArgs layout assumes 32-bit pointers");
static_assert(__builtin_offsetof(SpanArgs, depthOffset) == 4 && __builtin_offsetof(SpanArgs, count) == 8 &&
              __builtin_offsetof(SpanArgs, u) == 12 && __builtin_offsetof(SpanArgs, v) == 16 && __builtin_offsetof(SpanArgs, z) == 20 &&
              __builtin_offsetof(SpanArgs, du) == 24 && __builtin_offsetof(SpanArgs, dv) == 28 && __builtin_offsetof(SpanArgs, dz) == 32 &&
              __builtin_offsetof(SpanArgs, tex) == 36 && __builtin_offsetof(SpanArgs, lw) == 40 && __builtin_offsetof(SpanArgs, lh) == 44,
              "SpanArgs layout is hard-coded in soft_span_arm.cpp");
#else
const bool kHaveAsm = false;
#endif

} // namespace

#if !(defined(__arm__) && !defined(NGAGE_SOFT_RASTER_NO_ASM))
// no ARM spans in this build (soft_span_arm.cpp is empty): never called,
// m_useAsm stays false, these only satisfy the linker
extern "C" void ng_span_zw_tex(const SpanArgs *) {}
extern "C" void ng_span_zw_tex_key(const SpanArgs *) {}
#endif

SoftRaster::SoftRaster(uint16 *colour, int stride, int width, int height)
	: m_colour(colour), m_depth(nullptr), m_stride(stride), m_w(width), m_h(height)
{
	m_depth = (uint16 *)malloc((size_t)width * height * sizeof(uint16));
	if(m_depth) memset(m_depth, 0, (size_t)width * height * sizeof(uint16));
	m_useAsm = kHaveAsm;
}

SoftRaster::~SoftRaster()
{
	free(m_depth);
}

bool SoftRaster::AsmAvailable()
{
	return kHaveAsm;
}

void SoftRaster::Clear(uint32 rgb, unsigned states)
{
	if((states & ColorWrite) && m_colour) {
		uint16 c = (uint16)(((rgb >> 12) & 0xf00) | ((rgb >> 8) & 0x0f0) | ((rgb >> 4) & 0x00f) | ((rgb >> 16) & 0xf000));
		if(m_stride == m_w)
			Fill16(m_colour, m_w * m_h, c);
		else
			for(int y = 0; y < m_h; y++) Fill16(m_colour + y * m_stride, m_w, c);
	}
	if((states & DepthWrite) && m_depth)
		Fill16(m_depth, m_w * m_h, 0);
}

void SoftRaster::Begin(uint32 rgb)
{
	Clear(rgb, m_states);
}

void SoftRaster::SetTexture(const uint16 *texels, int log2w, int log2h)
{
	m_tex = texels;
	m_lw = log2w < 0 ? 0 : log2w > 12 ? 12 : log2w;
	m_lh = log2h < 0 ? 0 : log2h > 12 ? 12 : log2h;
}

void SoftRaster::Draw(const ScreenVertex *tris, int count)
{
	if(!m_depth || !m_colour || !tris) return;
	unsigned f = SpanFlags(m_states);
	if(!(f & (F_CW | F_DW))) return;                   // writes nothing
	if((f & F_TEX) && m_tex == nullptr) return;
	for(int i = 0; i < count; i++)
		DrawTriangle(tris[3 * i], tris[3 * i + 1], tris[3 * i + 2]);
}

void SoftRaster::DrawTriangle(const ScreenVertex &a0, const ScreenVertex &b0, const ScreenVertex &c0)
{
	m_stats.tris++;
	const ScreenVertex *a = &a0, *b = &b0, *c = &c0;
	int64 area = (int64)(b->x - a->x) * (c->y - a->y) - (int64)(b->y - a->y) * (c->x - a->x);
	if(area == 0) return;
	if(area < 0) {
		if(!(m_states & DoubleSide)) return;
		const ScreenVertex *t = b; b = c; c = t;
		area = -area;
	}
	// off screen?
	int minx = a->x, maxx = a->x, miny = a->y, maxy = a->y;
	if(b->x < minx) minx = b->x; if(b->x > maxx) maxx = b->x;
	if(c->x < minx) minx = c->x; if(c->x > maxx) maxx = c->x;
	if(b->y < miny) miny = b->y; if(b->y > maxy) maxy = b->y;
	if(c->y < miny) miny = c->y; if(c->y > maxy) maxy = c->y;
	if(maxx < 0 || maxy < 0 || minx >= m_w || miny >= m_h || area >= ((int64)1 << 31)) return;

	const unsigned f = SpanFlags(m_states);
	const bool needZ = (f & (F_DT | F_DW)) != 0, needTex = (f & F_TEX) != 0;

	// plane gradients: A(x, y) = A(a) + gx (x - ax) + gy (y - ay)
	const int32 dx1 = b->x - a->x, dy1 = b->y - a->y, dx2 = c->x - a->x, dy2 = c->y - a->y;
	const InvArea inv = Inverse((uint32)area);
	// value at the centre of pixel (0, 0), and the steps
	uint32 u00 = 0, v00 = 0, dux = 0, duy = 0, dvx = 0, dvy = 0;
	int64 z00 = 0, dzx = 0, dzy = 0;        // depth << 16 for the setup (a step
	                                         // short by 2^-8 would be 2 depth units
	                                         // off 500 pixels on); spans get << 8
	int64 dzx8 = 0;
	bool fastZ = false;
	if(needTex) {
		// the gradients are short by up to a few units in the last place, which
		// over a screen adds up to well under kTexBias (2^-20 of a texture
		// period, while 16.16 vertex u/v resolve 2^-16): the bias makes a pixel
		// centre exactly on a texel boundary take the texel after it, as
		// NRenderer's floor() does
		const uint32 kTexBias = 1u << 12;
		int64 du1 = (int64)b->u - a->u, du2 = (int64)c->u - a->u;
		int64 dv1 = (int64)b->v - a->v, dv2 = (int64)c->v - a->v;
		int64 gx = Grad(du1 * dy2 - du2 * dy1, inv, 16), gy = Grad(du2 * dx1 - du1 * dx2, inv, 16);
		dux = (uint32)gx; duy = (uint32)gy;
		u00 = ((uint32)a->u << 16) - (uint32)gx * (uint32)a->x - (uint32)gy * (uint32)a->y + (uint32)((gx + gy) >> 1) + kTexBias;
		gx = Grad(dv1 * dy2 - dv2 * dy1, inv, 16); gy = Grad(dv2 * dx1 - dv1 * dx2, inv, 16);
		dvx = (uint32)gx; dvy = (uint32)gy;
		v00 = ((uint32)a->v << 16) - (uint32)gx * (uint32)a->x - (uint32)gy * (uint32)a->y + (uint32)((gx + gy) >> 1) + kTexBias;
	}
	if(needZ) {
		auto clampZ = [](int32 o) -> int64 { return o < 0 ? 0 : o > 0x7FFFFF ? 0x7FFFFF : o; };
		int64 za = clampZ(a->ooz), zb = clampZ(b->ooz), zc = clampZ(c->ooz);
		int64 dz1 = zb - za, dz2 = zc - za;
		dzx = Grad(dz1 * dy2 - dz2 * dy1, inv, 16);
		dzy = Grad(dz2 * dx1 - dz1 * dx2, inv, 16);
		z00 = (za << 16) - dzx * a->x - dzy * a->y + ((dzx + dzy) >> 1);
		dzx8 = dzx >> 8;
		// the assembly spans take depth as is: every pixel centre the spans
		// visit (inside, or within a pixel of an edge) must stay in 0..65535
		int64 zmax = za > zb ? za : zb; if(zc > zmax) zmax = zc;
		int64 zmin = za < zb ? za : zb; if(zc < zmin) zmin = zc;
		int64 slack = (((dzx < 0 ? -dzx : dzx) + (dzy < 0 ? -dzy : dzy)) >> 16) + 1;
		fastZ = zmax + slack <= 65535 && zmin - slack >= 0 &&
		        (dzx8 >> 31) == (dzx8 >> 63);   // the span step fits in 32 bits
	}

	// sort by y: p0 top, p1 middle, p2 bottom
	const ScreenVertex *p0 = a, *p1 = b, *p2 = c, *t;
	if(p1->y < p0->y) { t = p0; p0 = p1; p1 = t; }
	if(p2->y < p0->y) { t = p0; p0 = p2; p2 = t; }
	if(p2->y < p1->y) { t = p1; p1 = p2; p2 = t; }
	if(p2->y == p0->y) return;
	// middle vertex right of the long edge p0-p2: long edge is on the left
	bool longLeft = (int64)(p1->x - p0->x) * (p2->y - p0->y) - (int64)(p1->y - p0->y) * (p2->x - p0->x) > 0;

	// rows whose centre is in [p0.y, p2.y)
	int y = p0->y < 0 ? 0 : p0->y;
	int yEnd = p2->y > m_h ? m_h : p2->y;
	if(y >= yEnd) return;

	// edge x at the centre of row y, 16.16: x_a + (y + 0.5 - y_a) * slope
	struct Edge { int32 x, step; };
	auto edgeAt = [](const ScreenVertex *s, const ScreenVertex *e, int row) -> Edge {
		int32 slope = fx::DivRaw(e->x - s->x, e->y - s->y);
		int64 x = ((int64)s->x << 16) + (int64)slope * (row - s->y) + (slope >> 1);
		return Edge{ (int32)x, slope };
	};
	Edge longE = edgeAt(p0, p2, y);

	const unsigned fi = f & F_ALL;
	const SpanFn fn = kSpans[fi];
	const bool asmZW = m_useAsm && fastZ && needTex && m_lw >= 1 && m_lw <= 7 &&
	                   (fi == (F_DT | F_DW | F_CW | F_TEX) || fi == (F_DT | F_DW | F_CW | F_TEX | F_KEY));

	SpanC s;
	s.du = dux; s.dv = dvx; s.dz = dzx8; s.tex = m_tex; s.lw = m_lw;
	s.ush = m_lw ? 32 - m_lw : 31; s.umask = m_lw ? (1u << m_lw) - 1 : 0;
	s.vsh = m_lh ? 32 - m_lh : 31; s.vmask = m_lh ? (1u << m_lh) - 1 : 0;
	uint32 urow = u00 + duy * (uint32)y, vrow = v00 + dvy * (uint32)y;
	int64 zrow = z00 + dzy * y;

	for(int half = 0; half < 2; half++) {
		const ScreenVertex *s0 = half == 0 ? p0 : p1, *s1 = half == 0 ? p1 : p2;
		int rowEnd = s1->y > m_h ? m_h : s1->y;
		if(y >= rowEnd) continue;
		Edge shortE = edgeAt(s0, s1, y);
		for(; y < rowEnd; y++, urow += duy, vrow += dvy, zrow += dzy, longE.x += longE.step, shortE.x += shortE.step) {
			int32 xl = longLeft ? longE.x : shortE.x;
			int32 xr = longLeft ? shortE.x : longE.x;
			int x0 = (xl + 0x7FFF) >> 16, x1 = (xr + 0x7FFF) >> 16;
			if(x0 < 0) x0 = 0;
			if(x1 > m_w) x1 = m_w;
			if(x0 >= x1) continue;
			m_stats.spans++;
			m_stats.pixels += x1 - x0;
			uint16 *dst = m_colour + y * m_stride + x0;
			uint16 *zbuf = m_depth + y * m_w + x0;
			uint32 u = urow + dux * (uint32)x0, v = vrow + dvx * (uint32)x0;
			int64 z = (zrow + dzx * x0) >> 8;
			if(asmZW) {
				SpanArgs sa;
				sa.dst = dst; sa.depthOffset = (int32)((char *)zbuf - (char *)dst); sa.count = x1 - x0;
				sa.u = u; sa.v = v; sa.z = (int32)z; sa.du = dux; sa.dv = dvx; sa.dz = (int32)dzx8;
				sa.tex = m_tex; sa.lw = m_lw; sa.lh = m_lh;
				if(fi & F_KEY) ng_span_zw_tex_key(&sa); else ng_span_zw_tex(&sa);
				continue;
			}
			s.dst = dst; s.zb = zbuf; s.n = x1 - x0; s.u = u; s.v = v; s.z = z;
			fn(s);
		}
	}
	m_stats.trisDrawn++;
}

bool SoftRaster::SelfTest(const char *&why)
{
	why = nullptr;
	if(!kHaveAsm) return true;
#if defined(__arm__) && !defined(NGAGE_SOFT_RASTER_NO_ASM)
	enum { N = 96 };
	// 32 KB for the test only: from the heap and back, not in .bss for good
	uint16 *tex = (uint16 *)malloc(128 * 128 * sizeof(uint16));
	if(!tex) { why = "no memory for the test"; m_useAsm = false; return false; }
	uint16 colA[N], colB[N], zA[N], zB[N];
	uint32 seed = 12345;
	auto rnd = [&seed]() { seed = seed * 1664525u + 1013904223u; return seed; };
	for(int i = 0; i < 128 * 128; i++) tex[i] = (uint16)((rnd() >> 8) & 0xFFF) & ((rnd() & 7) ? 0xFFF : 0);
	for(int iter = 0; iter < 64; iter++) {
		int lw = 1 + iter % 7, lh = 1 + (iter / 7) % 7;
		bool key = (iter & 1) != 0;
		int n = 1 + (int)(rnd() % N);
		for(int i = 0; i < N; i++) { colA[i] = colB[i] = (uint16)(rnd() & 0xFFF); zA[i] = zB[i] = (uint16)(rnd() & 0xFFFF); }
		uint32 u = rnd(), v = rnd(), du = rnd() >> (rnd() % 24), dv = rnd() >> (rnd() % 24);
		if(rnd() & 1) du = 0u - du;
		// depth stays within 1000..60000 +- 96 * 8: no saturation, as in the real fast path
		int32 z = (int32)((1000u << 8) + rnd() % (59000u << 8)), dz = (int32)(rnd() % 4096) - 2048;
		// ties: the depth test is >=, so an equal depth must pass
		for(int i = 0; i < n; i++) if((rnd() & 3) == 0) zA[i] = zB[i] = (uint16)((z + dz * i) >> 8);
		SpanArgs sa;
		sa.dst = colA; sa.depthOffset = (int32)((char *)zA - (char *)colA); sa.count = n;
		sa.u = u; sa.v = v; sa.z = z; sa.du = du; sa.dv = dv; sa.dz = dz;
		sa.tex = tex; sa.lw = lw; sa.lh = lh;
		if(key) ng_span_zw_tex_key(&sa); else ng_span_zw_tex(&sa);
		SpanC s;
		s.dst = colB; s.zb = zB; s.n = n; s.u = u; s.v = v; s.du = du; s.dv = dv; s.z = z; s.dz = dz;
		s.tex = tex; s.lw = lw; s.ush = 32 - lw; s.umask = (1u << lw) - 1; s.vsh = 32 - lh; s.vmask = (1u << lh) - 1;
		if(key) DrawSpan<F_DT | F_DW | F_CW | F_TEX | F_KEY>(s); else DrawSpan<F_DT | F_DW | F_CW | F_TEX>(s);
		if(memcmp(colA, colB, sizeof(colA)) != 0) why = key ? "keyed span colour differs" : "span colour differs";
		else if(memcmp(zA, zB, sizeof(zA)) != 0) why = key ? "keyed span depth differs" : "span depth differs";
		if(why) break;
	}
	free(tex);
	if(why) { m_useAsm = false; return false; }
#endif
	return true;
}

} // namespace rd
