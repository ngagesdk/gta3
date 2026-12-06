// rw_preview.cpp - PC tool: load baked N-Gage assets through librw itself
// (fixed point, RW_NGAGE backend in vendor/librw/src/ngage) and render them
// to the host NRenderer approximation. Exercises the same code the device
// runs: TXD/DFF stream readers, native texture/geometry/skin plugins, the
// atomic pipeline, camera setup and the RasterTarget output.
//
//   gta3_rw_preview model.dff textures.txd out.ppm [yaw_degrees] [pitch_degrees]
#include <rw.h>
#include "nr_target_host.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>

#if defined(__GLIBC__)
#include <execinfo.h>
#endif
static int g_overflows;
void fx::OverflowTrap(const char *what)
{
	if(g_overflows++ >= 3) return;
	std::fprintf(stderr, "fixed-point overflow: %s\n", what);
#if defined(__GLIBC__)
	void *frames[12];
	backtrace_symbols_fd(frames, backtrace(frames, 12), 2);
#endif
}
// librw opens files through the engine's case-insensitive fopen
FILE *_fcaseopen(const char *name, const char *mode) { return std::fopen(name, mode); }

using namespace rw;

static float32 FromDouble(double d) { return float32::FromRaw((int32)std::lround(d * 65536.0)); }
static double ToDouble(float32 r) { return r.raw / 65536.0; }

static void WritePpm(const std::uint16_t *px, void *user)
{
	const char *path = (const char *)user;
	FILE *f = std::fopen(path, "wb");
	if(!f) { std::fprintf(stderr, "cannot write %s\n", path); return; }
	std::fprintf(f, "P6\n%d %d\n255\n", host::NRenderer::Width, host::NRenderer::Height);
	for(int i = 0; i < host::NRenderer::Width * host::NRenderer::Height; i++) {
		unsigned c = px[i];
		unsigned char rgb[3] = { (unsigned char)(((c >> 8) & 15) * 17), (unsigned char)(((c >> 4) & 15) * 17), (unsigned char)((c & 15) * 17) };
		std::fwrite(rgb, 1, 3, f);
	}
	std::fclose(f);
}

static Atomic *BoundsCB(Atomic *a, void *data)
{
	double *b = (double *)data;
	Sphere *s = a->getWorldBoundingSphere();
	double c[3] = { ToDouble(s->center.x), ToDouble(s->center.y), ToDouble(s->center.z) }, r = ToDouble(s->radius);
	for(int k = 0; k < 3; k++) { b[k] = std::fmin(b[k], c[k] - r); b[3 + k] = std::fmax(b[3 + k], c[k] + r); }
	return a;
}

int main(int argc, char **argv)
{
	if(argc < 4) {
		std::fprintf(stderr, "usage: %s model.dff textures.txd out.ppm [yaw_deg] [pitch_deg]\n", argv[0]);
		return 2;
	}
	double yaw = argc > 4 ? std::atof(argv[4]) : 35.0, pitch = argc > 5 ? std::atof(argv[5]) : 25.0;

	static host::HostTarget target;
	target.OnPresent(WritePpm, argv[3]);
	rd::SetRasterTarget(&target);

	if(!Engine::init()) return 1;
	registerMeshPlugin();
	registerNativeDataPlugin();
	registerAtomicRightsPlugin();
	registerMaterialRightsPlugin();
	registerMatFXPlugin();
	registerHAnimPlugin();
	registerSkinPlugin();
	EngineOpenParams params = {};
	if(!Engine::open(&params) || !Engine::start()) { std::fprintf(stderr, "engine start failed\n"); return 1; }

	StreamFile in;
	if(!in.open(argv[2], "rb")) { std::fprintf(stderr, "cannot open %s\n", argv[2]); return 1; }
	TexDictionary *txd = nil;
	if(findChunk(&in, ID_TEXDICTIONARY, nil, nil)) txd = TexDictionary::streamRead(&in);
	in.close();
	if(txd == nil) { std::fprintf(stderr, "no texture dictionary in %s\n", argv[2]); return 1; }
	TexDictionary::setCurrent(txd);
	int numTex = 0;
	FORLIST(lnk, txd->textures) numTex++;

	if(!in.open(argv[1], "rb")) { std::fprintf(stderr, "cannot open %s\n", argv[1]); return 1; }
	Clump *clump = nil;
	if(findChunk(&in, ID_CLUMP, nil, nil)) clump = Clump::streamRead(&in);
	in.close();
	if(clump == nil) { std::fprintf(stderr, "cannot read clump %s\n", argv[1]); return 1; }
	clump->getFrame()->updateObjects();

	// RWP_SKIN=1: attach the HAnim hierarchy to skinned atomics with the
	// matrices of the rest pose (frame LTMs), so the backend's CPU skinning
	// runs; the image must then match the unskinned bind-pose render.
	int skinned = 0;
	if(std::getenv("RWP_SKIN"))
		if(HAnimHierarchy *h = HAnimHierarchy::get(clump)){
			h->attach();
			for(int32 i = 0; i < h->numNodes; i++)
				if(h->nodeInfo[i].frame) h->matrices[i] = *h->nodeInfo[i].frame->getLTM();
			FORLIST(lnk, clump->atomics){
				Atomic *a = Atomic::fromClump(lnk);
				if(Skin::get(a->geometry)){ Skin::setHierarchy(a, h); skinned++; }
			}
		}

	// camera orbiting the clump bounds (doubles are fine for this PC-side setup)
	double b[6] = { 1e9, 1e9, 1e9, -1e9, -1e9, -1e9 };
	FORLIST(lnk, clump->atomics) BoundsCB(Atomic::fromClump(lnk), b);
	double mid[3], ext = 0;
	for(int k = 0; k < 3; k++) { mid[k] = (b[k] + b[3 + k]) / 2; ext = std::fmax(ext, b[3 + k] - b[k]); }
	if(std::getenv("RWP_DEBUG")) std::fprintf(stderr, "bounds %g %g %g .. %g %g %g ext %g\n", b[0], b[1], b[2], b[3], b[4], b[5], ext);
	double dist = ext * 1.15 + 1.0, ya = yaw * M_PI / 180, pa = pitch * M_PI / 180;
	double eye[3] = { mid[0] + dist * std::cos(pa) * std::sin(ya), mid[1] - dist * std::cos(pa) * std::cos(ya), mid[2] + dist * std::sin(pa) };
	double at[3] = { (mid[0] - eye[0]) / dist, (mid[1] - eye[1]) / dist, (mid[2] - eye[2]) / dist };
	// up = z re-orthogonalised against at; right = up x at
	double up[3] = { -at[2] * at[0], -at[2] * at[1], 1 - at[2] * at[2] };
	double ul = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
	for(double &u : up) u /= ul;
	double right[3] = { up[1] * at[2] - up[2] * at[1], up[2] * at[0] - up[0] * at[2], up[0] * at[1] - up[1] * at[0] };

	// RWP_ROTZ=degrees (after the camera is framed): rotate about world z,
	// through the bone matrices if a hierarchy is attached (RWP_SKIN), else
	// through the clump frame. Both must give the same image.
	if(const char *rz = std::getenv("RWP_ROTZ")){
		double r = std::atof(rz) * M_PI / 180;
		Matrix R;
		R.setIdentity();
		R.right = { FromDouble(std::cos(r)), FromDouble(std::sin(r)), 0.0f };
		R.up    = { FromDouble(-std::sin(r)), FromDouble(std::cos(r)), 0.0f };
		R.flags = 0;
		HAnimHierarchy *h = skinned ? HAnimHierarchy::get(clump) : nil;
		if(h){
			for(int32 i = 0; i < h->numNodes; i++){
				Matrix t = h->matrices[i];
				Matrix::mult(&h->matrices[i], &t, &R);
			}
		}else{
			clump->getFrame()->transform(&R, COMBINEPOSTCONCAT);
			clump->getFrame()->updateObjects();
		}
	}

	Camera *cam = Camera::create();
	Frame *cf = Frame::create();
	cam->setFrame(cf);
	cam->frameBuffer = Raster::create(host::NRenderer::Width, host::NRenderer::Height, 0, Raster::CAMERA);
	cam->zBuffer = Raster::create(host::NRenderer::Width, host::NRenderer::Height, 0, Raster::ZBUFFER);
	cam->setNearPlane(FromDouble(std::fmax(0.05, dist - ext)));
	cam->setFarPlane(FromDouble(dist + ext * 2));
	V2d vw = { FromDouble(0.5), FromDouble(0.5 * host::NRenderer::Height / host::NRenderer::Width) };
	cam->setViewWindow(&vw);
	Matrix *m = &cf->matrix;
	m->right = { FromDouble(right[0]), FromDouble(right[1]), FromDouble(right[2]) };
	m->up    = { FromDouble(up[0]), FromDouble(up[1]), FromDouble(up[2]) };
	m->at    = { FromDouble(at[0]), FromDouble(at[1]), FromDouble(at[2]) };
	m->pos   = { FromDouble(eye[0]), FromDouble(eye[1]), FromDouble(eye[2]) };
	cf->updateObjects();

	RGBA bg = makeRGBA(0x40, 0x60, 0x80, 255);
	cam->clear(&bg, Camera::CLEARIMAGE | Camera::CLEARZ);
	cam->beginUpdate();
	SetRenderState(ZTESTENABLE, 1);
	SetRenderState(ZWRITEENABLE, 1);
	SetRenderState(VERTEXALPHA, 1);
	clump->render();
	cam->endUpdate();
	cam->showRaster(0);

	int atomics = 0;
	FORLIST(lnk, clump->atomics) atomics++;
	std::printf("%s: %d textures, %d atomics, %d triangles drawn, %d target errors -> %s\n",
	            argv[1], numTex, atomics, target.Triangles(), target.Errors(), argv[3]);
	if(skinned) std::printf("%d skinned atomics\n", skinned);
	if(g_overflows) std::printf("%d fixed-point overflows\n", g_overflows);
	return target.Errors() || target.Triangles() == 0;
}
