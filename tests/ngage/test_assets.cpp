// test_assets.cpp - native asset readers (src/ngage/assets/ngasset_read) and
// the int16 mesh path of the geometry front end. Synthetic data only: runs
// without the game files.
#include "ngasset_read.h"
#include "fx_render.h"
#include <cstdio>
#include <cstring>
#include <vector>

void fx::OverflowTrap(const char *w) { std::printf("TRAP %s\n", w); }

static int g_fail = 0;
#define CHECK(c) do { if(!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); g_fail++; } } while(0)

static void put16(std::vector<uint8_t> &b, int v) { b.push_back(v & 255); b.push_back((v >> 8) & 255); }
static void put32(std::vector<uint8_t> &b, uint32_t v) { for(int i = 0; i < 4; i++) b.push_back((v >> (8 * i)) & 255); }

static std::vector<uint8_t> texture(int fmt, int lw, int lh, const std::vector<int> &pal, const std::vector<uint8_t> &texels, int flags)
{
	std::vector<uint8_t> b;
	put32(b, NG_PLATFORM); put32(b, 0x1106);
	char name[32] = "tex", mask[32] = "";
	b.insert(b.end(), name, name + 32); b.insert(b.end(), mask, mask + 32);
	b.push_back(lw); b.push_back(lh); b.push_back(fmt); b.push_back(flags);
	put16(b, (int)pal.size()); put16(b, 0);
	for(int c : pal) put16(b, c);
	b.insert(b.end(), texels.begin(), texels.end());
	return b;
}

static void test_textures()
{
	// PAL4 4x2: indices 0..3 repeated, palette with the key colour at 1
	std::vector<uint8_t> t4 = { 0x10, 0x32, 0x10, 0x32 };
	auto b = texture(NG_TEX_PAL4, 2, 1, { 0x0f00, NG_COLORKEY, 0x00f0, 0x000f }, t4, NG_TEXF_COLORKEY);
	ng::TextureInfo info;
	uint16_t px[8];
	CHECK(ng::ParseTexture(b.data(), b.size(), info, px));
	CHECK(info.log2w == 2 && info.log2h == 1 && info.flags == NG_TEXF_COLORKEY && !strcmp(info.name, "tex"));
	const uint16_t want4[8] = { 0x0f00, NG_COLORKEY, 0x00f0, 0x000f, 0x0f00, NG_COLORKEY, 0x00f0, 0x000f };
	CHECK(!memcmp(px, want4, sizeof(px)));
	// PAL8 2x2
	auto b8 = texture(NG_TEX_PAL8, 1, 1, { 0x0123, 0x0456, 0x0789 }, { 2, 1, 0, 2 }, 0);
	uint16_t p8[4];
	CHECK(ng::ParseTexture(b8.data(), b8.size(), info, p8));
	CHECK(p8[0] == 0x0789 && p8[1] == 0x0456 && p8[2] == 0x0123 && p8[3] == 0x0789);
	// malformed: index beyond the palette, truncated texels, bad platform
	auto bad = texture(NG_TEX_PAL8, 1, 1, { 0x0123 }, { 0, 1, 0, 0 }, 0);
	CHECK(!ng::ParseTexture(bad.data(), bad.size(), info, p8));
	CHECK(!ng::ParseTexture(b8.data(), b8.size() - 1, info, p8));
	b8[0] = 13;
	CHECK(!ng::ParseTexture(b8.data(), b8.size(), info, p8));
}

// A geometry with two meshes: a quad (2 triangles) and a triangle.
struct Built { std::vector<uint8_t> bytes; std::vector<int16_t> pos, uv; std::vector<uint8_t> light; };

static Built geometry(int posShift, int uvShift, bool bounds = false, bool cones = false)
{
	Built g;
	const int nv = 7;
	const int P[nv][3] = { { -400, -300, 10 }, { 420, -300, 12 }, { 420, 310, -8 }, { -400, 310, 0 },
	                       { 1000, 900, 300 }, { 1200, 900, 280 }, { 1100, 1200, 260 } };
	const int UV[nv][2] = { { 0, 0 }, { 256, 0 }, { 256, 256 }, { 0, 256 }, { 0, 0 }, { 512, 0 }, { 256, 384 } };
	for(int i = 0; i < nv; i++) {
		for(int k = 0; k < 3; k++) g.pos.push_back((int16_t)P[i][k]);
		for(int k = 0; k < 2; k++) g.uv.push_back((int16_t)UV[i][k]);
		g.light.push_back((uint8_t)(40 + 30 * i));
	}
	std::vector<uint8_t> &b = g.bytes;
	put32(b, NG_PLATFORM); put16(b, NG_GEO_VERSION); put16(b, NG_GEO_TEXTURED | NG_GEO_PRELIT | (bounds ? NG_GEO_BOUNDS : 0) | (cones ? NG_GEO_CONES : 0));
	b.push_back((uint8_t)(int8_t)posShift); b.push_back((uint8_t)uvShift);
	put16(b, 2); put16(b, nv); put16(b, 0); put32(b, 3);
	put16(b, 0); put16(b, 0); put16(b, 4); put16(b, 2);       // mesh 0: verts 0..3, 2 tris
	put16(b, 1); put16(b, 4); put16(b, 3); put16(b, 1);       // mesh 1: verts 4..6, 1 tri
	if(bounds) {                                              // spheres: centre xyz, radius (uint16)
		put16(b, 10); put16(b, 5); put16(b, 2); put16(b, 520);
		put16(b, 1100); put16(b, 1050); put16(b, 280); put16(b, 40000);
	}
	if(cones) {                                               // axis xyz * 127, cos * 127
		const int8_t c[8] = { 0, 0, 127, 120, -127, 0, 0, -3 };
		for(int8_t v : c) b.push_back((uint8_t)v);
	}
	for(int16_t v : g.pos) put16(b, v);
	for(int16_t v : g.uv) put16(b, v);
	b.insert(b.end(), g.light.begin(), g.light.end());
	if(b.size() & 1) b.push_back(0);
	const int idx[9] = { 0, 1, 2, 0, 2, 3, 0, 1, 2 };
	for(int v : idx) put16(b, v);
	return g;
}

static void flush(rd::TriSink &s) { auto *v = (std::vector<rd::ScreenVertex> *)s.user; v->insert(v->end(), s.buf, s.buf + s.count * 3); s.count = 0; }

static void test_geometry(int posShift, int uvShift)
{
	Built g = geometry(posShift, uvShift);
	ng::GeometryView v;
	CHECK(ng::ParseGeometry(g.bytes.data(), g.bytes.size(), v));
	CHECK(v.numMeshes == 2 && v.numVerts == 7 && v.totalTris == 3 && v.uv && v.light && !v.normals);
	CHECK(v.Mesh(1).firstVert == 4 && v.FirstTri(1) == 2);

	// same mesh as Reals (exactly representable: int16 * 2^-posShift), rendered both ways
	rd::Viewport vp; rd::Camera cam;
	// top-down view onto the meshes' plane (local z = 0), 30 units above it
	cam.Setup(CVector(3, 20, 28), CVector(0, 0, -1), CVector(0, 1, 0), vp);
	CMatrix model; model.SetRotateZ(Real(0.4f)); model.GetPosition() = CVector(3, 20, -2);
	std::vector<rd::VCache> scratch(16);
	for(int m = 0; m < v.numMeshes; m++) {
		NgMesh mh = v.Mesh(m);
		rd::MeshQ q = { v.pos + mh.firstVert * 3, v.posShift, v.uv + mh.firstVert * 2, v.uvShift,
		                v.light + mh.firstVert, mh.numVerts, v.idx + v.FirstTri(m) * 3, mh.numTris };
		std::vector<RwV3d> pr(mh.numVerts); std::vector<rd::int32> ur(mh.numVerts * 2);
		for(int i = 0; i < mh.numVerts; i++) {
			const int16_t *p = q.pos + i * 3;
			auto r = [&](int x) { return posShift >= 0 ? Real::FromRaw(x * (1 << (16 - posShift))) : Real::FromRaw(x * 65536 * (1 << -posShift)); };
			pr[i] = { r(p[0]), r(p[1]), r(p[2]) };
			ur[i * 2] = q.uv[i * 2] * (1 << (16 - uvShift)); ur[i * 2 + 1] = q.uv[i * 2 + 1] * (1 << (16 - uvShift));
		}
		rd::Mesh f = { pr.data(), ur.data(), q.light, mh.numVerts, q.idx, mh.numTris };
		std::vector<rd::ScreenVertex> a, b;
		rd::ScreenVertex buf[8 * 3];
		rd::GeometryPipeline pipe(scratch.data(), (int)scratch.size());
		rd::TriSink sa = { buf, 8, 0, flush, &a, 0 }, sb = { buf, 8, 0, flush, &b, 0 };
		int na = pipe.DrawMesh(cam, &model, q, sa, rd::kCullNone); flush(sa);
		int nb = pipe.DrawMesh(cam, &model, f, sb, rd::kCullNone); flush(sb);
		CHECK(na == nb);
		if(posShift == 8) CHECK(na >= mh.numTris);    // near: every triangle drawn (clipping may add more)
		CHECK(a.size() == b.size() && !memcmp(a.data(), b.data(), a.size() * sizeof(rd::ScreenVertex)));
	}

	// malformed: truncated, out-of-range index, wrong mesh ranges, odd address
	CHECK(!ng::ParseGeometry(g.bytes.data(), g.bytes.size() - 2, v));
	std::vector<uint8_t> bad = g.bytes;
	bad[bad.size() - 2] = 9;                                  // last index of mesh 1 -> 9 (>= 3 verts)
	CHECK(!ng::ParseGeometry(bad.data(), bad.size(), v));
	bad = g.bytes; bad[20 + 8 + 2] = 5;                       // mesh 1 firstVert 5 (not contiguous)
	CHECK(!ng::ParseGeometry(bad.data(), bad.size(), v));
	std::vector<uint8_t> odd(g.bytes.size() + 1); memcpy(odd.data() + 1, g.bytes.data(), g.bytes.size());
	CHECK(!ng::ParseGeometry(odd.data() + 1, g.bytes.size(), v));
}

// per-mesh spheres (NG_GEO_BOUNDS): read in place, before the vertex streams
static void test_bounds()
{
	Built plain = geometry(8, 8), g = geometry(8, 8, true);
	ng::GeometryView v, pv;
	CHECK(ng::ParseGeometry(plain.bytes.data(), plain.bytes.size(), pv) && pv.bounds == nullptr);
	CHECK(ng::ParseGeometry(g.bytes.data(), g.bytes.size(), v));
	CHECK(v.bounds != nullptr && v.bounds[0] == 10 && v.bounds[3] == 520);
	CHECK(v.bounds[4] == 1100 && (uint16_t)v.bounds[7] == 40000);
	// the rest of the data is where it was
	CHECK(!memcmp(v.pos, pv.pos, 7 * 6) && !memcmp(v.idx, pv.idx, 9 * 2));
	CHECK(!ng::ParseGeometry(g.bytes.data(), 20 + 16 + 8, v));   // bounds cut short

	// normal cones after the spheres
	Built gc = geometry(8, 8, true, true), nob = geometry(8, 8, false, true);
	ng::GeometryView cv;
	CHECK(ng::ParseGeometry(gc.bytes.data(), gc.bytes.size(), cv) && cv.cones && v.cones == nullptr);
	CHECK(cv.cones[2] == 127 && cv.cones[3] == 120 && cv.cones[4] == -127 && cv.cones[7] == -3);
	CHECK(cv.bounds[0] == 10 && !memcmp(cv.pos, pv.pos, 7 * 6) && !memcmp(cv.idx, pv.idx, 9 * 2));
	CHECK(!ng::ParseGeometry(nob.bytes.data(), nob.bytes.size(), cv));          // cones need spheres
	CHECK(!ng::ParseGeometry(gc.bytes.data(), 20 + 16 + 16 + 4, cv));           // cones cut short
}

static void test_chunks()
{
	std::vector<uint8_t> b;
	put32(b, 0x16); put32(b, 4); put32(b, 0x0800ffff); put32(b, 7);
	put32(b, 0x03); put32(b, 0); put32(b, 0x0800ffff);
	ng::Chunk c;
	CHECK(ng::FindChunk(b.data(), b.size(), 0x03, c) && c.size == 0);
	CHECK(ng::FindChunk(b.data(), b.size(), 0x16, c) && c.size == 4 && c.data[0] == 7);
	CHECK(!ng::FindChunk(b.data(), b.size() - 1, 0x03, c));   // truncated second chunk
}

int main()
{
	test_textures();
	test_chunks();
	// shift 8 keeps the meshes in view; larger coordinates (smaller shifts)
	// partly leave it, so those compare the two paths only
	test_geometry(8, 8);
	test_geometry(4, 12);
	test_geometry(0, 9);
	test_geometry(-2, 8);
	test_bounds();
	std::printf(g_fail ? "FAILED %d\n" : "ALL PASS\n", g_fail);
	return g_fail ? 1 : 0;
}
