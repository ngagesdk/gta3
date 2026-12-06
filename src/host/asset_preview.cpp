// asset_preview.cpp - PC tool: render a baked N-Gage DFF (+ TXD) through the
// geometry front end (gta3_render, int16 MeshQ path) and the host NRenderer
// approximation, and write a PPM image. Checks the baked formats end to end.
//
//   gta3_asset_preview model.dff textures.txd out.ppm [yaw_degrees] [pitch_degrees]
#include "nrenderer.h"
#include "ngasset_read.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

void fx::OverflowTrap(const char *what) { std::fprintf(stderr, "fixed-point overflow: %s\n", what); }

namespace {

enum { ID_STRUCT = 1, ID_STRING = 2, ID_EXTENSION = 3, ID_TEXTURE = 6, ID_MATERIAL = 7, ID_MATLIST = 8,
       ID_FRAMELIST = 0x0E, ID_GEOMETRY = 0x0F, ID_CLUMP = 0x10, ID_ATOMIC = 0x14, ID_TEXNATIVE = 0x15,
       ID_TEXDICT = 0x16, ID_GEOMLIST = 0x1A, ID_NATIVEDATA = 0x510 };

std::vector<uint8_t> ReadFile(const char *path)
{
	std::vector<uint8_t> b;
	if(FILE *f = std::fopen(path, "rb")) {
		std::fseek(f, 0, SEEK_END); b.resize(std::ftell(f)); std::fseek(f, 0, SEEK_SET);
		if(std::fread(b.data(), 1, b.size(), f) != b.size()) b.clear();
		std::fclose(f);
	}
	return b;
}

int32_t I32(const uint8_t *p) { return (int32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24); }
Real R32(const uint8_t *p) { return Real::FromRaw(I32(p)); }   // Q16.16 after baking
uint32_t Version(uint32_t lib) { return (lib & 0xFFFF0000) ? (((lib >> 14) & 0x3FF00) + 0x30000) | ((lib >> 16) & 0x3F) : lib << 8; }
std::string Lower(const char *s) { std::string r(s); for(char &c : r) c = (char)std::tolower((unsigned char)c); return r; }
Real FromDouble(double d) { return Real::FromRaw((int32_t)std::lround(d * 65536.0)); }

struct Texture { int w = 0, h = 0, flags = 0; std::vector<uint16_t> texels; };
struct Geometry {
	std::vector<uint8_t> native;            // keeps the view's memory alive (2-byte aligned)
	ng::GeometryView view;
	std::vector<std::string> materialTextures;
	CVector centre; Real radius;
};
struct Atomic { int frame, geometry; };

std::map<std::string, Texture> LoadTxd(const std::vector<uint8_t> &f)
{
	std::map<std::string, Texture> out;
	ng::Chunk dict;
	if(!ng::FindChunk(f.data(), f.size(), ID_TEXDICT, dict)) return out;
	ng::ChunkIter it(dict.data, dict.size); ng::Chunk c;
	while(it.Next(c)) {
		if(c.type != ID_TEXNATIVE) continue;
		ng::Chunk s;
		if(!ng::FindChunk(c.data, c.size, ID_STRUCT, s)) continue;
		ng::TextureInfo info;
		if(!ng::ParseTexture(s.data, s.size, info, nullptr)) { std::fprintf(stderr, "bad texture\n"); continue; }
		Texture t; t.w = 1 << info.log2w; t.h = 1 << info.log2h; t.flags = info.flags;
		t.texels.resize(t.w * t.h);
		ng::ParseTexture(s.data, s.size, info, t.texels.data());
		out[Lower(info.name)] = std::move(t);
	}
	return out;
}

bool LoadDff(const std::vector<uint8_t> &f, std::vector<CMatrix> &frames, std::vector<Geometry> &geos, std::vector<Atomic> &atomics)
{
	ng::Chunk clump;
	if(!ng::FindChunk(f.data(), f.size(), ID_CLUMP, clump)) return false;
	ng::ChunkIter it(clump.data, clump.size); ng::Chunk c;
	while(it.Next(c)) {
		if(c.type == ID_FRAMELIST) {
			ng::Chunk s; ng::FindChunk(c.data, c.size, ID_STRUCT, s);
			int n = I32(s.data);
			std::vector<int> parent(n);
			std::vector<CMatrix> local(n);
			for(int i = 0; i < n; i++) {
				const uint8_t *p = s.data + 4 + i * 56;
				CMatrix &m = local[i];
				m.GetRight()    = CVector(R32(p), R32(p + 4), R32(p + 8));      // RW right
				m.GetForward()  = CVector(R32(p + 12), R32(p + 16), R32(p + 20)); // RW up
				m.GetUp()       = CVector(R32(p + 24), R32(p + 28), R32(p + 32)); // RW at
				m.GetPosition() = CVector(R32(p + 36), R32(p + 40), R32(p + 44));
				parent[i] = I32(p + 48);
			}
			frames.resize(n);
			for(int i = 0; i < n; i++)    // parents come first in RW frame lists
				frames[i] = parent[i] >= 0 ? frames[parent[i]] * local[i] : local[i];
		} else if(c.type == ID_GEOMLIST) {
			ng::ChunkIter gi(c.data, c.size); ng::Chunk g;
			while(gi.Next(g)) {
				if(g.type != ID_GEOMETRY) continue;
				Geometry geo;
				ng::ChunkIter ci(g.data, g.size); ng::Chunk k;
				while(ci.Next(k)) {
					if(k.type == ID_STRUCT) {
						int o = 16 + (Version(k.version) < 0x34000 ? 12 : 0);   // first morph target's sphere
						geo.centre = CVector(R32(k.data + o), R32(k.data + o + 4), R32(k.data + o + 8));
						geo.radius = R32(k.data + o + 12);
					} else if(k.type == ID_MATLIST) {
						ng::ChunkIter mi(k.data, k.size); ng::Chunk m;
						while(mi.Next(m)) {
							if(m.type != ID_MATERIAL) continue;
							std::string name;
							ng::Chunk tex, str;
							if(ng::FindChunk(m.data, m.size, ID_TEXTURE, tex) && ng::FindChunk(tex.data, tex.size, ID_STRING, str))
								name = Lower((const char *)str.data);
							geo.materialTextures.push_back(name);
						}
					} else if(k.type == ID_EXTENSION) {
						ng::Chunk nd;
						if(ng::FindChunk(k.data, k.size, ID_NATIVEDATA, nd)) {
							geo.native.assign(nd.data, nd.data + nd.size);
						}
					}
				}
				if(geo.native.empty() || !ng::ParseGeometry(geo.native.data(), geo.native.size(), geo.view)) {
					std::fprintf(stderr, "geometry %zu: no valid native data\n", geos.size());
					return false;
				}
				geos.push_back(std::move(geo));
			}
		} else if(c.type == ID_ATOMIC) {
			ng::Chunk s; ng::FindChunk(c.data, c.size, ID_STRUCT, s);
			atomics.push_back({ I32(s.data), I32(s.data + 4) });
		}
	}
	return true;
}

struct Output { host::NRenderer *r; int failed; };
void Flush(rd::TriSink &sink)
{
	Output &o = *static_cast<Output *>(sink.user);
	const char *error = nullptr;
	if(!o.r->DrawTriangles(sink.buf, sink.count, error)) { std::fprintf(stderr, "rasterizer: %s\n", error); o.failed++; }
	sink.count = 0;
}

} // namespace

int main(int argc, char **argv)
{
	if(argc < 4) {
		std::fprintf(stderr, "usage: %s model.dff textures.txd out.ppm [yaw_deg] [pitch_deg]\n", argv[0]);
		return 2;
	}
	std::vector<uint8_t> dff = ReadFile(argv[1]), txd = ReadFile(argv[2]);
	double yaw = argc > 4 ? std::atof(argv[4]) : 35.0, pitch = argc > 5 ? std::atof(argv[5]) : 25.0;
	std::vector<CMatrix> frames; std::vector<Geometry> geos; std::vector<Atomic> atomics;
	if(dff.empty() || !LoadDff(dff, frames, geos, atomics)) { std::fprintf(stderr, "cannot load %s\n", argv[1]); return 1; }
	std::map<std::string, Texture> textures = LoadTxd(txd);

	// camera: orbit the bounds of all atomics (on the host, doubles are fine for the setup)
	double lo[3] = { 1e9, 1e9, 1e9 }, hi[3] = { -1e9, -1e9, -1e9 };
	for(const Atomic &a : atomics) {
		const Geometry &g = geos[a.geometry];
		CVector c = frames[a.frame] * g.centre;
		double cc[3] = { c.x.raw / 65536.0, c.y.raw / 65536.0, c.z.raw / 65536.0 }, r = g.radius.raw / 65536.0;
		for(int k = 0; k < 3; k++) { lo[k] = std::fmin(lo[k], cc[k] - r); hi[k] = std::fmax(hi[k], cc[k] + r); }
	}
	double mid[3], ext = 0;
	for(int k = 0; k < 3; k++) { mid[k] = (lo[k] + hi[k]) / 2; ext = std::fmax(ext, hi[k] - lo[k]); }
	double dist = ext * 1.15 + 1.0, ya = yaw * M_PI / 180, pa = pitch * M_PI / 180;
	double eye[3] = { mid[0] + dist * std::cos(pa) * std::sin(ya), mid[1] - dist * std::cos(pa) * std::cos(ya), mid[2] + dist * std::sin(pa) };
	double fw[3] = { mid[0] - eye[0], mid[1] - eye[1], mid[2] - eye[2] };
	rd::Viewport vp;
	vp.nearZ = FromDouble(std::fmax(0.05, dist - ext));
	vp.farZ = FromDouble(dist + ext * 2);
	rd::Camera cam;
	cam.Setup(CVector(FromDouble(eye[0]), FromDouble(eye[1]), FromDouble(eye[2])),
	          CVector(FromDouble(fw[0] / dist), FromDouble(fw[1] / dist), FromDouble(fw[2] / dist)), CVector(0, 0, 1), vp);

	host::NRenderer r;
	const char *error = nullptr;
	r.Clear(0x406080, 0);
	std::vector<rd::VCache> scratch(NG_MESH_MAX_VERTS);
	rd::GeometryPipeline pipe(scratch.data(), (int)scratch.size());
	rd::ScreenVertex batch[256 * 3];
	Output out = { &r, 0 };
	static const uint16_t white[4] = { 0x0fff, 0x0fff, 0x0fff, 0x0fff };
	std::vector<uint8_t> lit;
	int drawn = 0, missing = 0;
	for(int pass = 0; pass < 2; pass++)              // opaque, then translucent
		for(const Atomic &a : atomics) {
			const Geometry &g = geos[a.geometry];
			const ng::GeometryView &v = g.view;
			for(int m = 0; m < v.numMeshes; m++) {
				NgMesh mh = v.Mesh(m);
				const std::string &tn = g.materialTextures[mh.matIndex];
				auto t = textures.find(tn);
				bool translucent = t != textures.end() && (t->second.flags & NG_TEXF_TRANSLUCENT);
				if(translucent != (pass == 1)) continue;
				unsigned states = host::NRenderer::ColorWrite | host::NRenderer::DepthEnable | host::NRenderer::TextureEnable;
				if(t != textures.end()) {
					if(t->second.flags & NG_TEXF_COLORKEY) states |= host::NRenderer::TextureColorKey;
					if(translucent) { states |= host::NRenderer::AlphaBlending; r.SetBlend(128, 128, error); }
					else states |= host::NRenderer::DepthWrite;
					r.SetTexture(t->second.texels.data(), t->second.w, t->second.h, error);
				} else {
					if(!tn.empty()) missing++;
					states |= host::NRenderer::DepthWrite;
					r.SetTexture(white, 2, 2, error);
				}
				if(!r.SetStates(states, error)) { std::fprintf(stderr, "states: %s\n", error); return 1; }
				// light: prelit, or a fixed directional light on the int8 normals (preview only)
				const uint8_t *light = v.light ? v.light + mh.firstVert : nullptr;
				if(!light && v.normals) {
					lit.resize(mh.numVerts);
					for(int i = 0; i < mh.numVerts; i++) {
						const int8_t *n = v.normals + (mh.firstVert + i) * 3;
						int d = (n[0] * 40 + n[1] * -60 + n[2] * 70) / 100;   // light from (0.4, -0.6, 0.7)
						lit[i] = (uint8_t)(90 + (d > 0 ? d * 165 / 127 : 0));
					}
					light = lit.data();
				}
				rd::MeshQ q = { v.pos + mh.firstVert * 3, v.posShift, v.uv ? v.uv + mh.firstVert * 2 : nullptr, v.uvShift,
				                light, mh.numVerts, v.idx + v.FirstTri(m) * 3, mh.numTris };
				rd::TriSink sink = { batch, 256, 0, Flush, &out, 0 };
				int n = pipe.DrawMesh(cam, &frames[a.frame], q, sink, rd::kCullBack);
				Flush(sink);
				if(n < 0) { std::fprintf(stderr, "mesh exceeds the scratch\n"); return 1; }
				drawn += n;
			}
		}
	if(out.failed) return 1;

	// PPM, 3x nearest upscale for viewing
	const int S = 3, W = host::NRenderer::Width, H = host::NRenderer::Height;
	FILE *f = std::fopen(argv[3], "wb");
	if(!f) return 1;
	std::fprintf(f, "P6\n%d %d\n255\n", W * S, H * S);
	const uint16_t *px = r.Pixels();
	std::vector<uint8_t> row(W * S * 3);
	for(int y = 0; y < H; y++) {
		for(int x = 0; x < W; x++) {
			uint16_t c = px[y * W + x];
			uint8_t rgb[3] = { (uint8_t)((c >> 8 & 15) * 17), (uint8_t)((c >> 4 & 15) * 17), (uint8_t)((c & 15) * 17) };
			for(int s = 0; s < S; s++) std::memcpy(&row[(x * S + s) * 3], rgb, 3);
		}
		for(int s = 0; s < S; s++) std::fwrite(row.data(), 1, row.size(), f);
	}
	std::fclose(f);
	std::printf("%s: %zu atomics, %zu geometries, %d triangles drawn, %d missing textures\n",
	            argv[1], atomics.size(), geos.size(), drawn, missing);
	return 0;
}
