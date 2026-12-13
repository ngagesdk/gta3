// rwngage.cpp - librw device/driver for the Nokia N-Gage (RW_NGAGE).
//
// Everything is fixed point (float32 = fx::Real). Assets are the native
// formats written by tools/ngage/bake (PLATFORM_NGAGE = 14):
//   textures - NgTexHeader + palette/texels, expanded to 16-bit 0x0RGB at
//              load (NRenderer has no working CLUT)
//   geometry - chunk 0x510 = NgGeoHeader + int16 streams, kept as loaded and
//              drawn zero-copy through rd::GeometryPipeline (MeshQ path)
//   skin     - header + used bones + Q16.16 inverse bone matrices
// Drawing goes to rd::RasterTarget (CNRenderer on the device, host::NRenderer
// on the PC), so this file is the same on both.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <new>

#include "../rwbase.h"
#include "../rwerror.h"
#include "../rwplg.h"
#include "../rwpipeline.h"
#include "../rwobjects.h"
#include "../rwengine.h"
#include "../rwanim.h"
#include "../rwplugins.h"
#include "../rwrender.h"
#include "rwngage.h"

#include "ngasset_read.h"
#include "fx_render.h"
#include "nr_target.h"

// ngshell.h (uint32_t); weak: librw tests link without the game shell
extern "C" unsigned int ngshell_ms(void) __attribute__((weak));
static inline rw::uint32 NgMs(void) { return ngshell_ms ? ngshell_ms() : 0; }
// time split for NgPerf (ms, 1/64 s ticks on the device: unbiased over many calls).
// sMsBind is the time spent making tinted and additive texel copies (cache
// misses), not the whole bind: timing every bind cost two clock calls per mesh
// and counted the batch flushes inside it twice (they are raster time).
static rw::uint32 sMsAtomics, sMsRaster, sMsBind;
static rw::uint32 sDraws, sTintMisses;	// NRenderer draw calls, tint cache misses
#ifdef __SYMBIAN32__
extern "C" void ngshell_debug(const char *message);
extern "C" void ngshell_heap_debug(const char *stage);
void NgStreamDumpLoaded(void) __attribute__((weak));	// only in the game, not in librw tests
extern "C" int ngage_reclaim_collision_plane(void);
extern bool gNgageTraceTrainStreaming;
#endif
// The game's streaming (Streaming.cpp): free one streamed model or texture
// dictionary to make room, 0 when nothing more can go. Weak: librw tests
// have no streaming.
extern "C" int ngage_reclaim_streaming(void) __attribute__((weak));
// Set when a texture or geometry allocation failed for good: the model or
// texture dictionary being read is incomplete. Streaming.cpp drops it and
// requests it again later instead of the game stopping.
extern "C" int ngage_native_alloc_failed;
int ngage_native_alloc_failed;

// rwMalloc, and when the heap is full first free streamed models, then cached
// collision planes. nil only when neither frees enough (no abort: the caller
// leaves the object incomplete and streaming retries later).
static void*
allocReclaiming(size_t size, rw::uint32 hint, const char *what)
{
	void *p = rwMalloc(size ? size : 1, hint);
	if(p) return p;
	while(p == nil && ngage_reclaim_streaming && ngage_reclaim_streaming())
		p = rwMalloc(size ? size : 1, hint);
#ifdef __SYMBIAN32__
	while(p == nil && ngage_reclaim_collision_plane())
		p = rwMalloc(size ? size : 1, hint);
#endif
	if(p == nil){
		ngage_native_alloc_failed = 1;
		static int reports;
		if(reports++ < 8){
			rw::logLine("ngage: out of memory for %u %s bytes", (unsigned)size, what);
#ifdef __SYMBIAN32__
			ngshell_heap_debug("allocation failure");
#endif
		}
	}
	return p;
}

#define PLUGIN_ID ID_DRIVER


namespace rw {
namespace ngage {

static void*
allocTextureMemory(size_t size, uint32 hint)
{
	return allocReclaiming(size, hint, "texture");
}

// ---------------------------------------------------------------- state

enum { kBatchTris = 128, kSolidCache = 32, kMaxSkinBones = 64 };

struct NgRaster
{
	uint16 *texels;
	uint16 *addTexels;     // dark-keyed copy for additive draws, made on first use
	uint8   log2w, log2h;
	uint8   texFlags;      // NgTexFlags
	uint8   owned;
};
static int32 nativeRasterOffset;
#define NGRASTER(r) PLUGINOFFSET(NgRaster, r, nativeRasterOffset)

struct SolidTex { uint16 colour; uint16 texels[4]; };

static struct State
{
	rd::Camera camera;
	bool cameraValid;
	rd::VCache cache[NG_MESH_MAX_VERTS];
	rd::ScreenVertex batch[kBatchTris * 3];
	rd::TriSink sink;
	rd::GeometryPipeline *pipe;

	// render states
	Raster *texRaster;
	bool vertexAlpha, zTest, zWrite, fog;
	int32 srcBlend, dstBlend, cullMode, addressing, filter, alphaRef;
	RGBA fogColor;

	// what is bound on the target
	unsigned boundStates;
	const uint16 *boundTexels;

	SolidTex solid[kSolidCache];
	int solidNext;
	int lightScale;        // 0..256
	bool skip2D;           // current Im2D primitive is (nearly) transparent
	bool half;             // sky and 3D go to the top-left quarter (ngage_scene_half_begin)
	int trisAtFrame;       // m_stats.trisOut when the last frame was shown
	int atomicsCulled;     // atomics whose bounding sphere was off screen (NgPerf)
	int lastFrameTris;     // triangles sent to the rasteriser in the last frame

	// CPU skinning scratch (one mesh at a time)
	Matrix skinMats[kMaxSkinBones];
	RwV3d skinPos[NG_MESH_MAX_VERTS];
	int32 skinUV[NG_MESH_MAX_VERTS * 2];
} *st;

static uint16
RGB444(uint8 r, uint8 g, uint8 b)
{
	return (uint16)((r >> 4) << 8 | (g >> 4) << 4 | (b >> 4));
}

static void
flushSink(rd::TriSink &s)
{
	if(s.count && rd::GetRasterTarget()){
		uint32 t0 = NgMs();
		rd::GetRasterTarget()->Draw(s.buf, s.count);
		sMsRaster += NgMs() - t0;
		sDraws++;
	}
	s.count = 0;
}

static void
bind(unsigned states, const uint16 *texels, int log2w, int log2h)
{
	rd::RasterTarget *t = rd::GetRasterTarget();
	if(t == nil) return;
	if(states != st->boundStates || texels != st->boundTexels)
		flushSink(st->sink);
	if(texels != st->boundTexels){
		t->SetTexture(texels, log2w, log2h);
		st->boundTexels = texels;
	}
	if(states != st->boundStates){
		t->SetStates(states);
		st->boundStates = states;
	}
}

// Solid colour as a 2x2 texture: untextured triangles with depth draw
// nothing on NRenderer.
static const uint16*
solidTexels(uint16 colour)
{
	if(colour == NG_COLORKEY) colour = NG_COLORKEY_SUBST;
	for(int i = 0; i < kSolidCache; i++)
		if(st->solid[i].colour == colour && st->solid[i].texels[0] == colour)
			return st->solid[i].texels;
	SolidTex &s = st->solid[st->solidNext];
	// the slot may still be bound: flush before overwriting it
	if(st->boundTexels == s.texels){ flushSink(st->sink); st->boundTexels = nil; }
	st->solidNext = (st->solidNext + 1) % kSolidCache;
	s.colour = colour;
	for(int i = 0; i < 4; i++) s.texels[i] = colour;
	return s.texels;
}

// Base states from the current render states. Translucent textures and
// vertex alpha with a non-zero destination blend use the 50/50 blend.
static unsigned
baseStates(bool translucent)
{
	unsigned s = rd::RasterTarget::ColorWrite | rd::RasterTarget::Texture;
	if(st->zTest) s |= rd::RasterTarget::DepthEnable;
	if(st->zWrite && !translucent) s |= rd::RasterTarget::DepthWrite;
	if(translucent) s |= rd::RasterTarget::Blend50;
	return s;
}

static bool
blendingOn(void)
{
	return st->vertexAlpha && st->dstBlend != BLENDZERO;
}

// NRenderer has one blend, a constant 50/50. Vertex alpha (fades, splash
// cross-fades, shadows) maps to: below 64 not drawn, 64..191 the 50% blend,
// 192 and above opaque. Drawing alpha 0 at 50% put fully transparent fades
// and the faded-out splash screen over the 3D view.
enum { ALPHA_SKIP, ALPHA_BLEND, ALPHA_OPAQUE };
static int
alphaClass(uint8 a)
{
	if(!blendingOn() || a >= 192) return ALPHA_OPAQUE;
	return a < 64 ? ALPHA_SKIP : ALPHA_BLEND;
}

// Dark-keyed copy of a texture for additive blending: texels darker than
// about 1/5 brightness, or keyed already, become transparent.
static const uint16*
additiveTexels(NgRaster *n)
{
	if(n->addTexels) return n->addTexels;
	int count = (1 << n->log2w) * (1 << n->log2h);
	if(count > 64 * 64) return nil;
	// plain malloc: made while drawing, it must not make the game's memory
	// functions unload models; without it the texture draws unkeyed
	uint16 *a = (uint16*)malloc(count * sizeof(uint16));
	if(a == nil) return nil;
	uint32 t0 = NgMs();
	bool keyed = (n->texFlags & NG_TEXF_COLORKEY) != 0;
	for(int i = 0; i < count; i++){
		uint16 t = n->texels[i];
		if((keyed && t == NG_COLORKEY) || ((t >> 8 & 15) + 2 * (t >> 4 & 15) + (t & 15)) < 12)
			a[i] = NG_COLORKEY;
		else
			a[i] = t == NG_COLORKEY ? NG_COLORKEY_SUBST : t;
	}
	n->addTexels = a;
	sMsBind += NgMs() - t0;
	return a;
}

// Material colour tints (car paint, dark window glass): NRenderer's light is
// white only, so a tinted copy of the texture is kept in a small cache. Car
// bodies drew untinted grey and their windows white without it.
enum { kTintSlots = 16, kTintMaxTexels = 32 * 32 };
static struct TintSlot { const uint16 *src; uint16 colour; uint16 age; uint16 texels[kTintMaxTexels]; } *tintCache;
static uint16 tintAge;

static const uint16*
tintedTexels(NgRaster *n, RGBA col)
{
	int count = (1 << n->log2w) * (1 << n->log2h);
	if(count > kTintMaxTexels) return n->texels;
	if(tintCache == nil){
		tintCache = (TintSlot*)malloc(sizeof(TintSlot) * kTintSlots);	// while drawing: no reclaiming (see additiveTexels)
		if(tintCache == nil) return n->texels;
		memset(tintCache, 0, sizeof(TintSlot) * kTintSlots);
	}
	uint16 colour = RGB444(col.red, col.green, col.blue);
	TintSlot *victim = &tintCache[0];
	tintAge++;
	for(int i = 0; i < kTintSlots; i++){
		TintSlot &s = tintCache[i];
		if(s.src == n->texels && s.colour == colour){ s.age = tintAge; return s.texels; }
		if((uint16)(tintAge - s.age) > (uint16)(tintAge - victim->age)) victim = &s;
	}
	if(st->boundTexels == victim->texels){ flushSink(st->sink); st->boundTexels = nil; }
	uint32 t0 = NgMs();
	sTintMisses++;
	victim->src = n->texels; victim->colour = colour; victim->age = tintAge;
	int mr = col.red + 1, mg = col.green + 1, mb = col.blue + 1;
	for(int i = 0; i < count; i++){
		uint16 t = n->texels[i];
		if(t == NG_COLORKEY && (n->texFlags & NG_TEXF_COLORKEY)){ victim->texels[i] = t; continue; }
		uint16 o = (uint16)((((t >> 8 & 15) * mr) >> 8) << 8 | (((t >> 4 & 15) * mg) >> 8) << 4 | (((t & 15) * mb) >> 8));
		victim->texels[i] = o == NG_COLORKEY ? NG_COLORKEY_SUBST : o;
	}
	sMsBind += NgMs() - t0;
	return victim->texels;
}

// Bind a raster (or a solid colour when it has no texels).
static void
bindRaster(Raster *r, RGBA col, unsigned extra, bool forceBlend, bool tint = false)
{
	NgRaster *n = r ? NGRASTER(r) : nil;
	if(n && n->texels && blendingOn() && st->dstBlend == BLENDONE){
		// Additive glows (headlights, sparks, flames, rain): the PC adds them,
		// so their black background vanishes. With only the 50% blend that
		// background drew as black boxes; key out the dark texels instead.
		const uint16 *t = additiveTexels(n);
		if(t){
			bind(baseStates(true) | extra | rd::RasterTarget::ColorKey, t, n->log2w, n->log2h);
			return;
		}
	}
	bool translucent = forceBlend || (n && n->texels && (n->texFlags & NG_TEXF_TRANSLUCENT) && blendingOn());
	unsigned s = baseStates(translucent) | extra;
	if(n && n->texels){
		if(n->texFlags & NG_TEXF_COLORKEY) s |= rd::RasterTarget::ColorKey;
		const uint16 *t = n->texels;
		if(tint && (col.red < 240 || col.green < 240 || col.blue < 240))
			t = tintedTexels(n, col);
		bind(s, t, n->log2w, n->log2h);
	}else
		bind(s, solidTexels(RGB444(col.red, col.green, col.blue)), 1, 1);
}

// ---------------------------------------------------------------- matrices

static void
toCMatrix(const Matrix &m, CMatrix &c)
{
	// RW right/up/at/pos = GTA right/forward/up/position
	c.GetRight()    = CVector(m.right.x, m.right.y, m.right.z);
	c.GetForward()  = CVector(m.up.x, m.up.y, m.up.z);
	c.GetUp()       = CVector(m.at.x, m.at.y, m.at.z);
	c.GetPosition() = CVector(m.pos.x, m.pos.y, m.pos.z);
}

// ---------------------------------------------------------------- camera

static void
setupCamera(Camera *cam)
{
	if(cam == nil) return;
	Matrix *ltm = cam->getFrame()->getLTM();
	rd::Viewport vp;
	Raster *fb = cam->frameBuffer;
	if(fb && fb->width > 0 && fb->height > 0){
		vp.width = fb->width;
		vp.height = fb->height;
	}
	if(st->half){
		// Half resolution: the scene goes to the top-left quarter of the back
		// buffer and ngage_scene_half_end() doubles it. Whatever crosses the
		// quarter's right or bottom edge is overwritten by the doubling, so a
		// small guard band is enough; it keeps most triangles off the slow
		// clipping path.
		vp.width >>= 1;
		vp.height >>= 1;
		vp.guard = 8;
	}
	vp.cx = vp.width / 2;
	vp.cy = vp.height / 2;
	// viewWindow.x = tan(hfov/2): focal = (width/2) / viewWindow.x
	if(cam->viewWindow.x > float32(0))
		vp.focal = (int32)(float32(vp.width / 2) / cam->viewWindow.x);
	vp.nearZ = cam->nearPlane;
	vp.farZ = cam->farPlane;
	st->camera.Setup(CVector(ltm->pos.x, ltm->pos.y, ltm->pos.z),
	                 CVector(ltm->at.x, ltm->at.y, ltm->at.z),
	                 CVector(ltm->up.x, ltm->up.y, ltm->up.z), vp);
	st->cameraValid = true;
}

static void
beginUpdate(Camera *cam)
{
	engine->currentCamera = cam;
	setupCamera(cam);
}

static void
endUpdate(Camera *)
{
	flushSink(st->sink);
}

static void
clearCamera(Camera *, RGBA *col, uint32 mode)
{
	flushSink(st->sink);
	if(st->half){	// a frame that never reached ngage_scene_half_end()
		st->half = false;
		setupCamera(engine->currentCamera);
	}
	// NRenderer clears colour and depth together at BeginScene. In game the
	// engine clears only Z each frame (the sky is drawn over the screen), so
	// a Z clear must start the scene as well: otherwise depth was never reset
	// and the last loading screen stayed up behind the HUD.
	if((mode & (Camera::CLEARIMAGE | Camera::CLEARZ)) && rd::GetRasterTarget()){
		// The clear honours the current states: it only resets depth with depth
		// writes on. Frames end with 2D drawing (HUD, text) that has them off, so
		// without this the next frame kept the old depths and the world failed the
		// depth test (black screen with only the HUD, sky and a few objects).
		rd::GetRasterTarget()->SetStates(rd::RasterTarget::ColorWrite | rd::RasterTarget::DepthWrite | rd::RasterTarget::DepthEnable);
		rd::GetRasterTarget()->Begin((uint32)col->red << 16 | (uint32)col->green << 8 | col->blue);
		st->boundStates = ~0u;
		st->boundTexels = nil;
	}
}

extern "C" void ngage_scene_half_end(void);

static void
showRaster(Raster *, uint32)
{
	ngage_scene_half_end();	// no-op unless a frame left half mode on
	flushSink(st->sink);
	// NgPerf clears the stats between frames: then the count starts from 0
	int out = st->pipe->m_stats.trisOut;
	st->lastFrameTris = out >= st->trisAtFrame ? out - st->trisAtFrame : out;
	st->trisAtFrame = out;
	if(rd::GetRasterTarget()) rd::GetRasterTarget()->Present();
}

static bool32
rasterRenderFast(Raster *, int32, int32)
{
	return 0;
}

// ---------------------------------------------------------------- render states

static void
setRenderState(int32 state, void *pvalue)
{
	uint32 value = (uint32)(uintptr)pvalue;
	switch(state){
	case TEXTURERASTER:    st->texRaster = (Raster*)pvalue; break;
	case TEXTUREADDRESS:
	case TEXTUREADDRESSU:
	case TEXTUREADDRESSV:  st->addressing = value; break;   // NRenderer always wraps
	case TEXTUREFILTER:    st->filter = value; break;       // point sampling only
	case VERTEXALPHA:      st->vertexAlpha = !!value; break;
	case SRCBLEND:         st->srcBlend = value; break;
	case DESTBLEND:        st->dstBlend = value; break;
	case ZTESTENABLE:      st->zTest = !!value; break;
	case ZWRITEENABLE:     st->zWrite = !!value; break;
	case FOGENABLE:        st->fog = !!value; break;        // far clip stands in for fog
	case FOGCOLOR:         st->fogColor = *(RGBA*)&value; break;
	case CULLMODE:         st->cullMode = value; break;
	case ALPHATESTREF:     st->alphaRef = value; break;
	default: break;
	}
}

static void*
getRenderState(int32 state)
{
	uint32 v = 0;
	switch(state){
	case TEXTURERASTER:    return st->texRaster;
	case TEXTUREADDRESS:
	case TEXTUREADDRESSU:
	case TEXTUREADDRESSV:  v = st->addressing; break;
	case TEXTUREFILTER:    v = st->filter; break;
	case VERTEXALPHA:      v = st->vertexAlpha; break;
	case SRCBLEND:         v = st->srcBlend; break;
	case DESTBLEND:        v = st->dstBlend; break;
	case ZTESTENABLE:      v = st->zTest; break;
	case ZWRITEENABLE:     v = st->zWrite; break;
	case FOGENABLE:        v = st->fog; break;
	case FOGCOLOR:         memcpy(&v, &st->fogColor, 4); break;
	case CULLMODE:         v = st->cullMode; break;
	case ALPHATESTREF:     v = st->alphaRef; break;
	default: break;
	}
	return (void*)(uintptr)v;
}

static rd::CullMode
cullMode(void)
{
	// Front faces of RW geometry are counter-clockwise on screen.
	return st->cullMode == CULLNONE ? rd::kCullNone :
	       st->cullMode == CULLFRONT ? rd::kCullFront : rd::kCullBack;
}

// ---------------------------------------------------------------- direct pixels

// The back buffer for drawing straight into it (the game's pixel font, see
// Font.cpp), after the triangles still batched here are drawn so the order
// stays right. nil when the target has none.
extern "C" uint16 *
ngage_text_target(int *width, int *height, int *stride)
{
	rd::RasterTarget *t = rd::GetRasterTarget();
	if(t == nil || st == nil) return nil;
	flushSink(st->sink);
	int s = 0;
	uint16 *p = t->BackBuffer(s);
	if(p == nil || s <= 0) return nil;
	*width = t->Width();
	*height = t->Height();
	*stride = s;
	return p;
}

// ---------------------------------------------------------------- half resolution

// The game (main.cpp) brackets the sky and the 3D scene with these when
// Options > Performance > 3D resolution is HALF: that part of the frame is drawn at half width and
// height into the top-left quarter of the back buffer (a quarter of the
// pixels to rasterise; triangle setup costs the same), then every pixel is
// doubled to fill the screen before the HUD and text are drawn at full
// resolution. Returns 0 (and stays at full resolution) when the target has
// no back buffer to double in place.
extern "C" int
ngage_scene_half_begin(void)
{
	rd::RasterTarget *t = rd::GetRasterTarget();
	if(t == nil || st == nil) return 0;
	int stride = 0;
	uint16 *p = t->BackBuffer(stride);
	if(p == nil || stride < t->Width() || ((size_t)p & 3) || (stride & 1) || (t->Width() & 3) || (t->Height() & 1))
		return 0;
	flushSink(st->sink);
	st->half = true;
	setupCamera(engine->currentCamera);
	return 1;
}

// Brightness (menu: Display > Brightness, 0-511, 256 = as drawn): applied to
// the 3D scene while it is doubled (ngage_scene_half_end), one table look-up
// per channel of each of the 88x104 source pixels; at 256 the loop is the
// plain copy. Below 256 the channels are scaled down (0: half); above it they
// are lifted towards white (511: half of the remaining range), which brightens
// dark scenes most. The HUD and text are drawn afterwards and stay as they are.
static int ngBrightness = 256, ngBrightnessBuilt = -1;
static bool ngSceneWasHalf;    // the last scene was doubled (ngage_scene_full_end)
static uint16 ngBrightR[16], ngBrightG[16], ngBrightB[16];

extern "C" void
ngage_set_scene_brightness(int level)
{
	ngBrightness = level < 0 ? 0 : level > 511 ? 511 : level;
}

static void
buildBrightness(int b)
{
	for(int c = 0; c < 16; c++){
		int o = b >= 256 ? c + ((15 - c) * (b - 256) + 256) / 512
		                 : (c * (256 + b) + 256) / 512;
		if(o > 15) o = 15;
		ngBrightR[c] = (uint16)(o << 8);
		ngBrightG[c] = (uint16)(o << 4);
		ngBrightB[c] = (uint16)o;
	}
	ngBrightnessBuilt = b;
}

extern "C" void
ngage_scene_half_end(void)
{
	if(st == nil || !st->half) return;
	flushSink(st->sink);
	st->half = false;
	ngSceneWasHalf = true;
	setupCamera(engine->currentCamera);
	rd::RasterTarget *t = rd::GetRasterTarget();
	int stride = 0;
	uint16 *buf = t ? t->BackBuffer(stride) : nil;
	if(buf == nil) return;
	int w2 = t->Width() >> 1, h2 = t->Height() >> 1;
	// In place, bottom row pair first: source row y is read before rows 2y and
	// 2y+1 (both >= y) are written, and every later source row is above them.
	bool bright = ngBrightness != 256;
	if(bright && ngBrightnessBuilt != ngBrightness) buildBrightness(ngBrightness);
	// Two source pixels (one word) at a time, both output rows written from
	// registers (no second pass to copy the row). Right to left: in row 0 the
	// even output row is the source row, and output words 2x and 2x+1 lie
	// at or past source word x, which has been read by then.
	int words = w2 >> 1;	// w2 is even (ngage_scene_half_begin: width % 4 == 0)
	for(int y = h2 - 1; y >= 0; y--){
		const uint32 *src = (const uint32*)(buf + y * stride);
		uint32 *odd = (uint32*)(buf + (2 * y + 1) * stride);
		uint32 *even = (uint32*)(buf + 2 * y * stride);
		if(bright){
			// 0x0RGB, 4 bits a channel
			for(int x = words - 1; x >= 0; x--){
				uint32 v = src[x];
				uint32 p0 = v & 0xFFFF, p1 = v >> 16;
				uint32 a = ngBrightR[(p0 >> 8) & 15] | ngBrightG[(p0 >> 4) & 15] | ngBrightB[p0 & 15];
				uint32 b = ngBrightR[(p1 >> 8) & 15] | ngBrightG[(p1 >> 4) & 15] | ngBrightB[p1 & 15];
				a |= a << 16;
				b |= b << 16;
				odd[2 * x] = a; odd[2 * x + 1] = b;
				even[2 * x] = a; even[2 * x + 1] = b;
			}
		}else{
			for(int x = words - 1; x >= 0; x--){
				uint32 v = src[x];
				uint32 a = (v & 0xFFFF) | (v << 16);
				uint32 b = (v >> 16) | (v & 0xFFFF0000u);
				odd[2 * x] = a; odd[2 * x + 1] = b;
				even[2 * x] = a; even[2 * x + 1] = b;
			}
		}
	}
}

// Brightness of a full-resolution scene (Options > Performance > 3D
// resolution FULL): the same table, in place over the 176x208 scene before
// the HUD. At 256 nothing is done; after ngage_scene_half_end it is a no-op
// as well (the doubling applied it).

extern "C" void
ngage_scene_full_end(void)
{
	if(st == nil || st->half) return;
	bool wasHalf = ngSceneWasHalf;
	ngSceneWasHalf = false;
	if(wasHalf || ngBrightness == 256) return;
	flushSink(st->sink);
	rd::RasterTarget *t = rd::GetRasterTarget();
	int stride = 0;
	uint16 *buf = t ? t->BackBuffer(stride) : nil;
	if(buf == nil) return;
	if(ngBrightnessBuilt != ngBrightness) buildBrightness(ngBrightness);
	int w = t->Width(), h = t->Height();
	for(int y = 0; y < h; y++){
		uint16 *row = buf + y * stride;
		for(int x = 0; x < w; x++){
			uint32 p = row[x];
			row[x] = ngBrightR[(p >> 8) & 15] | ngBrightG[(p >> 4) & 15] | ngBrightB[p & 15];
		}
	}
}

// ---------------------------------------------------------------- Im2D

static int32
lightOf(uint8 r, uint8 g, uint8 b)
{
	return (r + 2 * g + b) >> 2;   // NRenderer light is white only
}

static void
emit2D(Im2DVertex *v0, Im2DVertex *v1, Im2DVertex *v2)
{
	if(st->skip2D) return;
	Im2DVertex *v[3] = { v0, v1, v2 };
	rd::ScreenVertex *o = &st->batch[st->sink.count * 3];
	int sh = st->half ? 1 : 0;	// the sky (and screen effects) of a half-resolution scene
	for(int i = 0; i < 3; i++){
		o[i].x = (int32)v[i]->x >> sh;
		o[i].y = (int32)v[i]->y >> sh;
		// recipz order is enough for 2D: nearer = larger
		o[i].ooz = v[i]->w > float32(0) ? fx::Recip(v[i]->w).raw : 0x7FFFFFFF;
		o[i].u = v[i]->u.raw;
		o[i].v = v[i]->v.raw;
		o[i].light = lightOf(v[i]->r, v[i]->g, v[i]->b);
	}
	// NRenderer draws clockwise (y down) triangles only: 2D is double-sided
	int64 area = (int64)(o[1].x - o[0].x) * (o[2].y - o[0].y) - (int64)(o[2].x - o[0].x) * (o[1].y - o[0].y);
	if(area == 0) return;
	if(area < 0){ rd::ScreenVertex t = o[1]; o[1] = o[2]; o[2] = t; }
	if(++st->sink.count == st->sink.cap) flushSink(st->sink);
}

static void
begin2D(Im2DVertex *first)
{
	unsigned extra = 0;
	int cls = first ? alphaClass(first->a) : ALPHA_OPAQUE;
	st->skip2D = cls == ALPHA_SKIP;
	if(st->skip2D) return;
	RGBA c = first ? makeRGBA(first->r, first->g, first->b, first->a) : makeRGBA(255, 255, 255, 255);
	bindRaster(st->texRaster, c, extra, cls == ALPHA_BLEND);
}

static void
im2DRenderLine(void *, int32, int32, int32)
{
}

static void
im2DRenderTriangle(void *vertices, int32, int32 a, int32 b, int32 c)
{
	Im2DVertex *v = (Im2DVertex*)vertices;
	begin2D(&v[a]);
	emit2D(&v[a], &v[b], &v[c]);
}

static void
im2DRender(PrimitiveType type, Im2DVertex *v, int32 numVerts, const uint16 *idx, int32 numIdx)
{
	int32 n = idx ? numIdx : numVerts;
	if(n < 3) return;
	begin2D(&v[idx ? idx[0] : 0]);
#define V(i) (&v[idx ? idx[i] : (i)])
	switch(type){
	case PRIMTYPETRILIST:
		for(int32 i = 0; i + 2 < n; i += 3) emit2D(V(i), V(i + 1), V(i + 2));
		break;
	case PRIMTYPETRISTRIP:
		for(int32 i = 0; i + 2 < n; i++) emit2D(V(i), V(i + 1), V(i + 2));
		break;
	case PRIMTYPETRIFAN:
		for(int32 i = 1; i + 1 < n; i++) emit2D(V(0), V(i), V(i + 1));
		break;
	default:
		break;
	}
#undef V
}

static void
im2DRenderPrimitive(PrimitiveType type, void *vertices, int32 numVertices)
{
	im2DRender(type, (Im2DVertex*)vertices, numVertices, nil, 0);
}

static void
im2DRenderIndexedPrimitive(PrimitiveType type, void *vertices, int32 numVertices, void *indices, int32 numIndices)
{
	im2DRender(type, (Im2DVertex*)vertices, numVertices, (uint16*)indices, numIndices);
}

// ---------------------------------------------------------------- Im3D

enum { kIm3DMax = 1024 };
static struct Im3D
{
	Im3DVertex *verts;
	int32 numVerts;
	bool hasWorld;
	CMatrix world;
	RwV3d pos[kIm3DMax];
	int32 uv[kIm3DMax * 2];
	uint8 light[kIm3DMax];
	uint16 tris[kIm3DMax * 3];
} *im3d;

static void
im3DTransform(void *vertices, int32 numVertices, Matrix *world, uint32)
{
	if(numVertices > kIm3DMax) numVertices = kIm3DMax;
	Im3DVertex *v = (Im3DVertex*)vertices;
	im3d->verts = v;
	im3d->numVerts = numVertices;
	im3d->hasWorld = world != nil;
	if(world) toCMatrix(*world, im3d->world);
	for(int32 i = 0; i < numVertices; i++){
		im3d->pos[i].x = v[i].position.x;
		im3d->pos[i].y = v[i].position.y;
		im3d->pos[i].z = v[i].position.z;
		im3d->uv[2 * i] = v[i].u.raw;
		im3d->uv[2 * i + 1] = v[i].v.raw;
		im3d->light[i] = (uint8)lightOf(v[i].r, v[i].g, v[i].b);
	}
}

static void
im3DRender(PrimitiveType type, const uint16 *idx, int32 numIdx)
{
	if(!st->cameraValid || im3d->numVerts < 3) return;
	int32 n = idx ? numIdx : im3d->numVerts, t = 0;
#define I(i) (idx ? idx[i] : (uint16)(i))
	switch(type){
	case PRIMTYPETRILIST:
		for(int32 i = 0; i + 2 < n && t < kIm3DMax; i += 3, t++){
			im3d->tris[3*t] = I(i); im3d->tris[3*t+1] = I(i+1); im3d->tris[3*t+2] = I(i+2); }
		break;
	case PRIMTYPETRISTRIP:
		for(int32 i = 0; i + 2 < n && t < kIm3DMax; i++, t++){
			bool odd = i & 1;   // keep the winding of every other triangle
			im3d->tris[3*t] = I(i); im3d->tris[3*t+1] = I(odd ? i+2 : i+1); im3d->tris[3*t+2] = I(odd ? i+1 : i+2); }
		break;
	case PRIMTYPETRIFAN:
		for(int32 i = 1; i + 1 < n && t < kIm3DMax; i++, t++){
			im3d->tris[3*t] = I(0); im3d->tris[3*t+1] = I(i); im3d->tris[3*t+2] = I(i+1); }
		break;
	default:
		return;
	}
#undef I
	for(int32 i = 0; i < 3 * t; i++)
		if(im3d->tris[i] >= im3d->numVerts) return;
	Im3DVertex *first = &im3d->verts[idx ? idx[0] : 0];
	int cls = alphaClass(first->a);
	if(cls == ALPHA_SKIP) return;
	bindRaster(st->texRaster, makeRGBA(first->r, first->g, first->b, first->a), 0, cls == ALPHA_BLEND);
	rd::Mesh m;
	m.pos = im3d->pos; m.uv = im3d->uv; m.light = im3d->light;
	m.numVerts = im3d->numVerts; m.idx = im3d->tris; m.numTris = t;
	int ambient = st->pipe->m_lightAdd;	// immediate geometry (shadows, coronas, ...) gets no ambient
	st->pipe->m_lightAdd = 0;
	st->pipe->DrawMesh(st->camera, im3d->hasWorld ? &im3d->world : nil, m, st->sink, rd::kCullNone, st->lightScale);
	st->pipe->m_lightAdd = ambient;
}

static void
im3DRenderPrimitive(PrimitiveType type)
{
	im3DRender(type, nil, 0);
}

static void
im3DRenderIndexedPrimitive(PrimitiveType type, void *indices, int32 numIndices)
{
	im3DRender(type, (uint16*)indices, numIndices);
}

static void
im3DEnd(void)
{
	im3d->numVerts = 0;
}

// ---------------------------------------------------------------- device system

static int32
deviceSystem(DeviceReq req, void *arg0, int32 n)
{
	switch(req){
	case DEVICEGETNUMSUBSYSTEMS:    return 1;
	case DEVICEGETCURRENTSUBSYSTEM: return 0;
	case DEVICEGETSUBSSYSTEMINFO:
		strncpy(((SubSystemInfo*)arg0)->name, "N-Gage", 80);
		return 1;
	case DEVICEGETNUMVIDEOMODES:    return 1;
	case DEVICEGETCURRENTVIDEOMODE: return 0;
	case DEVICEGETVIDEOMODEINFO: {
		VideoMode *m = (VideoMode*)arg0;
		m->width = rd::GetRasterTarget() ? rd::GetRasterTarget()->Width() : 176;
		m->height = rd::GetRasterTarget() ? rd::GetRasterTarget()->Height() : 208;
		m->depth = 16;   // 12-bit display, 16-bit buffers
		m->flags = VIDEOMODEEXCLUSIVE;
		return 1;
	}
	case DEVICEGETMAXMULTISAMPLINGLEVELS:
	case DEVICEGETMULTISAMPLINGLEVELS:
		return 1;
	case DEVICEOPEN:
	case DEVICECLOSE:
	case DEVICEINIT:
	case DEVICETERM:
	case DEVICEFINALIZE:
	case DEVICESETSUBSYSTEM:
	case DEVICESETVIDEOMODE:
	case DEVICESETMULTISAMPLINGLEVELS:
		return 1;
	default:
		return 0;
	}
	(void)n;
}

// zNear/zFar only feed Camera::zScale/zShift, which this backend does not
// use; 0..1 keeps calczShiftScale inside the Q16.16 range.
Device renderdevice = {
	0.0f, 1.0f,
	beginUpdate,
	endUpdate,
	clearCamera,
	showRaster,
	rasterRenderFast,
	setRenderState,
	getRenderState,
	im2DRenderLine,
	im2DRenderTriangle,
	im2DRenderPrimitive,
	im2DRenderIndexedPrimitive,
	im3DTransform,
	im3DRenderPrimitive,
	im3DRenderIndexedPrimitive,
	im3DEnd,
	deviceSystem
};

// ---------------------------------------------------------------- rasters

static int
log2Of(int32 v)
{
	int l = 0;
	while((1 << l) < v && l < 15) l++;
	return l;
}

static Raster*
rasterCreate(Raster *r)
{
	NgRaster *n = NGRASTER(r);
	n->texels = nil; n->addTexels = nil; n->owned = 0; n->texFlags = 0;
	n->log2w = (uint8)log2Of(r->width);
	n->log2h = (uint8)log2Of(r->height);
	r->depth = 16;
	r->stride = r->width * 2;
	r->pixels = nil;
	switch(r->type){
	case Raster::NORMAL:
	case Raster::TEXTURE:
		if(r->flags & Raster::DONTALLOCATE) return r;
		if((1 << n->log2w) != r->width || (1 << n->log2h) != r->height){
			// NRenderer textures are powers of two; keep the rounded-up size
			r->width = 1 << n->log2w;
			r->height = 1 << n->log2h;
			r->stride = r->width * 2;
		}
		n->texels = (uint16*)allocTextureMemory(r->width * r->height * sizeof(uint16), MEMDUR_EVENT | ID_RASTERNGAGE);
		if(n->texels == nil) return r;	// no texels: the texture reader gives up on it
		#ifdef __SYMBIAN32__
				if(gNgageTraceTrainStreaming){
			char trace[128];
			sprintf(trace, "train texture: texels %dx%d allocation %p", r->width, r->height, (void*)n->texels);
			ngshell_debug(trace);
		}
#endif
		memset(n->texels, 0, r->width * r->height * 2);
		n->owned = 1;
		r->pixels = (uint8*)n->texels;
		return r;
	default:
		// camera, z-buffer, camera texture: the target owns the frame buffer
		return r;
	}
}

static uint8*
rasterLock(Raster *r, int32, int32)
{
	return (uint8*)NGRASTER(r)->texels;
}

static void rasterUnlock(Raster*, int32) {}
static uint8 *rasterLockPalette(Raster*, int32) { return nil; }
static void rasterUnlockPalette(Raster*) {}
static int32 rasterNumLevels(Raster*) { return 1; }

static bool32
imageFindRasterFormat(Image *img, int32 type, int32 *width, int32 *height, int32 *depth, int32 *format)
{
	*width = 1 << log2Of(img->width);
	*height = 1 << log2Of(img->height);
	*depth = 16;
	*format = (type & 0xF) | Raster::C4444;
	return 1;
}

// Image -> 0x0RGB with colour key 0x0000 for alpha < 128. Images are only
// made at run time by a few engine paths (fonts, screenshots); everything
// loaded from disk is already baked.
static bool32
rasterFromImage(Raster *r, Image *img)
{
	NgRaster *n = NGRASTER(r);
	if(n->texels == nil) return 0;
	int32 w = r->width, h = r->height;
	bool keyed = false, translucent = false;
	for(int32 y = 0; y < h; y++)
		for(int32 x = 0; x < w; x++){
			int32 sx = x * img->width / w, sy = y * img->height / h;
			uint8 *p = img->pixels + sy * img->stride;
			uint8 c[4] = { 0, 0, 0, 255 };
			switch(img->depth){
			case 32: memcpy(c, p + sx * 4, 4); break;
			case 24: memcpy(c, p + sx * 3, 3); break;
			case 8:  memcpy(c, img->palette + p[sx] * 4, 4); break;
			case 4:  memcpy(c, img->palette + ((p[sx >> 1] >> ((sx & 1) * 4)) & 15) * 4, 4); break;
			default: return 0;
			}
			uint16 t = RGB444(c[0], c[1], c[2]);
			if(c[3] < 128){ t = NG_COLORKEY; keyed = true; }
			else{
				if(t == NG_COLORKEY) t = NG_COLORKEY_SUBST;
				if(c[3] < 255) translucent = true;
			}
			n->texels[y * w + x] = t;
		}
	n->texFlags = (keyed ? NG_TEXF_COLORKEY : 0) | (translucent ? NG_TEXF_TRANSLUCENT : 0);
	return 1;
}

static Image*
rasterToImage(Raster*)
{
	return nil;
}

static void*
createNativeRaster(void *object, int32 offset, int32)
{
	NgRaster *n = PLUGINOFFSET(NgRaster, object, offset);
	memset(n, 0, sizeof(*n));
	return object;
}

static void*
destroyNativeRaster(void *object, int32 offset, int32)
{
	NgRaster *n = PLUGINOFFSET(NgRaster, object, offset);
	if(tintCache && n->texels)
		for(int i = 0; i < kTintSlots; i++)
			if(tintCache[i].src == n->texels){
				if(st && st->boundTexels == tintCache[i].texels){ flushSink(st->sink); st->boundTexels = nil; }
				tintCache[i].src = nil;
			}
	if(n->owned && n->texels) rwFree(n->texels);
	if(n->addTexels) free(n->addTexels);
	n->texels = nil;
	n->addTexels = nil;
	n->owned = 0;
	return object;
}

static void*
copyNativeRaster(void *dst, void *src, int32 offset, int32)
{
	NgRaster *d = PLUGINOFFSET(NgRaster, dst, offset);
	*d = *PLUGINOFFSET(NgRaster, src, offset);
	d->owned = 0;   // the source keeps ownership
	d->addTexels = nil;
	return dst;
}

// ---------------------------------------------------------------- native textures


// Runtime texture size cap: > 0 limits the longer side of textures read from now
// on (the game sets it around streamed texture dictionaries; 0 = no cap).
extern "C" { int ngage_texture_cap = 0; }	// C linkage: set from the game (Streaming.cpp)
enum { kCapScratch = 64 * 64 };
static uint16 capScratch[kCapScratch];

// box filter by 2^shift per side; a block with at least half its texels keyed
// stays keyed (NG_COLORKEY), otherwise the unkeyed texels are averaged
static void
downsampleTexels(const uint16 *src, int log2w, int log2h, int shift, uint16 *dst)
{
	int w = 1 << log2w, f = 1 << shift;
	int dw = w >> shift, dh = (1 << log2h) >> shift;
	for(int y = 0; y < dh; y++)
		for(int x = 0; x < dw; x++){
			int r = 0, g = 0, b = 0, n = 0, keyed = 0;
			for(int j = 0; j < f; j++)
				for(int i = 0; i < f; i++){
					uint16 t = src[(y * f + j) * w + x * f + i];
					if(t == NG_COLORKEY){ keyed++; continue; }
					r += t >> 8 & 15; g += t >> 4 & 15; b += t & 15; n++;
				}
			uint16 o;
			if(keyed * 2 >= f * f || n == 0)
				o = NG_COLORKEY;
			else{
				o = (uint16)((r + n / 2) / n << 8 | (g + n / 2) / n << 4 | (b + n / 2) / n);
				if(o == NG_COLORKEY) o = NG_COLORKEY_SUBST;
			}
			dst[y * dw + x] = o;
		}
}

Texture*
readNativeTexture(Stream *stream)
{
	uint32 len;
	if(!findChunk(stream, ID_STRUCT, &len, nil)){
		RWERROR((ERR_CHUNK, "STRUCT"));
		return nil;
	}
	uint8 *buf = stream->mmap(len);
	bool owned = false;
	if(buf && stream->eof()){
		logLine("ngage: truncated native texture");
		return nil;
	}
	if(buf == nil){
		buf = (uint8*)allocTextureMemory(len, MEMDUR_FUNCTION | ID_TEXTURE);
		if(buf == nil){
			logLine("ngage: cannot allocate native texture buffer");
			return nil;
		}
		owned = true;
		if(stream->read8(buf, len) != len){
			logLine("ngage: truncated native texture");
			rwFree(buf);
			return nil;
		}
	}
	ng::TextureInfo info;
	Texture *tex = nil;
	if(ng::ParseTexture(buf, len, info, nil)){
		// runtime size cap (ngage_texture_cap, set by the game's streaming for
		// world and actor texture dictionaries): each halving quarters the RAM
		int shift = 0;
		while(ngage_texture_cap > 0 && shift < 3 &&
		      ((1 << (info.log2w - shift)) > ngage_texture_cap || (1 << (info.log2h - shift)) > ngage_texture_cap) &&
		      info.log2w - shift > 2 && info.log2h - shift > 2)
			shift++;
		if(shift && (1 << (info.log2w + info.log2h)) > kCapScratch)
			shift = 0;	// larger than the scratch buffer: keep it
		if(shift){
			if(!ng::ParseTexture(buf, len, info, capScratch))
				shift = 0;
		}
		int fullLog2w = info.log2w, fullLog2h = info.log2h;
		info.log2w -= shift; info.log2h -= shift;
#ifdef __SYMBIAN32__
		if(gNgageTraceTrainStreaming)
			ngshell_debug("train texture: raster creation begin");
#endif
		Raster *r = Raster::create(1 << info.log2w, 1 << info.log2h, 16,
								   Raster::TEXTURE | Raster::C4444, PLATFORM_NGAGE);
#ifdef __SYMBIAN32__
		if(gNgageTraceTrainStreaming)
			ngshell_debug("train texture: raster creation returned");
#endif
		NgRaster *n = r ? NGRASTER(r) : nil;
		bool parsed = false;
		if(n && n->texels){
			if(shift){
				downsampleTexels(capScratch, fullLog2w, fullLog2h, shift, n->texels);
				parsed = true;
			}else
				parsed = ng::ParseTexture(buf, len, info, n->texels);
		}
		if(parsed){
			n->texFlags = (uint8)info.flags;
			// Glows (coronas, lamp and headlight flares) are drawn additively on the
			// PC. NRenderer has only the 50% blend, which drew their black
			// backgrounds as dark squares around every light: the dark texels
			// become transparent instead.
			if(strncmp(info.name, "corona", 6) == 0){
				int count = (1 << info.log2w) * (1 << info.log2h);
				for(int i = 0; i < count; i++){
					uint16 t = n->texels[i];
					if(((t >> 8 & 15) + 2 * (t >> 4 & 15) + (t & 15)) < 12)
						n->texels[i] = NG_COLORKEY;
				}
				n->texFlags |= NG_TEXF_COLORKEY;
			}
			tex = Texture::create(r);
			if(tex){
				tex->filterAddressing = info.filterAddressing;
				strncpy(tex->name, info.name, 32);
				strncpy(tex->mask, info.mask, 32);
			}
		}
		if(tex == nil && r) r->destroy();
	}else
		logLine("ngage: bad native texture");
	if(owned) rwFree(buf);
	return tex;
}

// ---------------------------------------------------------------- native geometry

static void*
allocGeometryMemory(size_t size)
{
	return allocReclaiming(size, MEMDUR_EVENT | ID_GEOMETRY, "native geometry");
}

static void*
copyGeometryStream(const void *src, size_t size)
{
	if(src == nil) return nil;
	void *dst = allocGeometryMemory(size);
	// nil when the heap is full: the caller frees the rest and the model is
	// loaded again later (the memcpy into nil was a KERN-EXEC 3 in Str load)
	if(dst) memcpy(dst, src, size);
	return dst;
}

void*
destroyNativeData(void *object, int32, int32)
{
	Geometry *geo = (Geometry*)object;
	InstanceDataHeader *h = (InstanceDataHeader*)geo->instData;
	if(h){
		if(h->split){
			ng::GeometryView *v = (ng::GeometryView*)h->view;
			if(v->meshes) rwFree((void*)v->meshes);
			if(v->bounds) rwFree((void*)v->bounds);
			if(v->cones) rwFree((void*)v->cones);
			if(v->pos) rwFree((void*)v->pos);
			if(v->uv) rwFree((void*)v->uv);
			if(v->light) rwFree((void*)v->light);
			if(v->normals) rwFree((void*)v->normals);
			if(v->bones) rwFree((void*)v->bones);
			if(v->weights) rwFree((void*)v->weights);
			if(v->idx) rwFree((void*)v->idx);
		}
		rwFree(h);
		geo->instData = nil;
	}
	return object;
}

Stream*
readNativeData(Stream *stream, int32 len, void *object, int32, int32)
{
	Geometry *geo = (Geometry*)object;
	// [InstanceDataHeader][GeometryView][payload], payload 4-byte aligned
	uint32 hdr = (sizeof(InstanceDataHeader) + sizeof(ng::GeometryView) + 3) & ~3u;
	if(len < 0){
		logLine("ngage: invalid native geometry length");
		abort();
	}
	if(len >= 16384){
		uint32 start = stream->tell();
		uint8 *payload = stream->mmap(len);
		ng::GeometryView source;
		if(payload && !stream->eof() && ng::ParseGeometry(payload, len, source)){
			uint8 *block = (uint8*)allocGeometryMemory(hdr);
			if(block == nil){
				// out of memory: no native data, the model is dropped and
				// loaded again later (ngage_native_alloc_failed)
				ngage_native_alloc_failed = 1;
				stream->seek(start + len, 0);
				geo->instData = nil;
				return stream;
			}
			InstanceDataHeader *h = (InstanceDataHeader*)block;
			ng::GeometryView *v = (ng::GeometryView*)(block + sizeof(InstanceDataHeader));
			*v = source;
			h->platform = PLATFORM_NGAGE;
			h->size = len;
			h->view = v;
			h->split = 1;
			// Positions are the largest vertex stream; allocate them before smaller ones.
			v->pos = (const int16*)copyGeometryStream(source.pos, (size_t)source.numVerts * 6);
			v->idx = (const uint16*)copyGeometryStream(source.idx, (size_t)source.totalTris * 6);
			v->uv = (const int16*)copyGeometryStream(source.uv, (size_t)source.numVerts * 4);
			v->normals = (const int8*)copyGeometryStream(source.normals, (size_t)source.numVerts * 3);
			v->bones = (const uint8*)copyGeometryStream(source.bones, (size_t)source.numVerts * 4);
			v->weights = (const uint8*)copyGeometryStream(source.weights, (size_t)source.numVerts * 4);
			v->light = (const uint8*)copyGeometryStream(source.light, (size_t)source.numVerts);
			v->meshes = (const uint8*)copyGeometryStream(source.meshes, (size_t)source.numMeshes * 8);
			// the chunk spheres too: left pointing into the streaming buffer,
			// later reads overwrote them and pieces were culled at random
			v->bounds = (const int16*)copyGeometryStream(source.bounds, (size_t)source.numMeshes * 8);
			v->cones = (const int8_t*)copyGeometryStream(source.cones, (size_t)source.numMeshes * 4);
			geo->instData = h;
			if((source.pos && !v->pos) || (source.idx && !v->idx) || (source.uv && !v->uv) ||
			   (source.normals && !v->normals) || (source.bones && !v->bones) ||
			   (source.weights && !v->weights) || (source.light && !v->light) || (source.meshes && !v->meshes) ||
			   (source.bounds && !v->bounds) || (source.cones && !v->cones)){
				// a stream did not fit: free the rest, the model is loaded again later
				destroyNativeData(geo, 0, 0);
				ngage_native_alloc_failed = 1;
			}
#ifdef __SYMBIAN32__
			if(gNgageTraceTrainStreaming)
				ngshell_debug("train geometry: copied native data into separate streams");
#endif
			return stream;
		}
		if(payload)
			stream->seek(start, 0);
	}
#ifdef __SYMBIAN32__
	if(gNgageTraceTrainStreaming){
		char trace[112];
		sprintf(trace, "train geometry: native data allocation %u bytes (payload %d)", (unsigned)(hdr + len), len);
		ngshell_debug(trace);
	}
#endif
	uint8 *block = (uint8*)allocGeometryMemory(hdr + (size_t)len);
	if(block == nil){
		stream->seek(len);
		geo->instData = nil;
		return stream;
	}
	InstanceDataHeader *h = (InstanceDataHeader*)block;
	ng::GeometryView *view = (ng::GeometryView*)(block + sizeof(InstanceDataHeader));
	uint8 *payload = block + hdr;
	stream->read8(payload, len);
	h->platform = PLATFORM_NGAGE;
	h->size = len;
	h->view = nil;
	h->split = 0;
	if(ng::ParseGeometry(payload, len, *view))
		h->view = view;
	else
		logLine("ngage: bad native geometry");
	geo->instData = h;
	return stream;
}

Stream*
writeNativeData(Stream *stream, int32, void *, int32, int32)
{
	assert(0 && "N-Gage native data is written by the PC baker");
	return stream;
}

int32
getSizeNativeData(void *object, int32, int32)
{
	Geometry *geo = (Geometry*)object;
	InstanceDataHeader *h = (InstanceDataHeader*)geo->instData;
	return h ? (int32)h->size : 0;
}

// ---------------------------------------------------------------- native skin

Stream*
readNativeSkin(Stream *stream, int32 len, void *object, int32 offset)
{
	Geometry *geometry = (Geometry*)object;
	uint8 header[4];
	stream->read8(header, 4);
	int32 numBones = header[0], numUsed = header[1];
	Skin *skin = rwNewT(Skin, 1, MEMDUR_EVENT | ID_SKIN);
	*PLUGINOFFSET(Skin*, geometry, offset) = skin;
	// per-vertex indices and weights stay in the native geometry streams
	skin->init(numBones, numUsed, 0);
	skin->numWeights = header[2] ? header[2] : 4;
	if(numUsed)
		stream->read8(skin->usedBones, numUsed);
	if(numBones)
		stream->read32(skin->inverseMatrices, numBones * 64);
	int32 rest = len - 4 - numUsed - numBones * 64;
	if(rest > 0) stream->seek(rest);
	return stream;
}

Stream*
writeNativeSkin(Stream *stream, int32, void *, int32)
{
	assert(0 && "N-Gage native skins are written by the PC baker");
	return stream;
}

int32
getSizeNativeSkin(void *object, int32 offset)
{
	Skin *skin = *PLUGINOFFSET(Skin*, object, offset);
	if(skin == nil) return -1;
	return 4 + skin->numUsedBones + skin->numBones * 64;
}

// ---------------------------------------------------------------- atomics

// Bone matrices for a skinned atomic: inverse bind matrix x hierarchy matrix.
// Returns the number of bones, 0 if the atomic has no hierarchy. *worldSpace
// tells whether the results already include the atomic's frame.
static int32
skinMatrices(Atomic *atomic, bool *worldSpace)
{
	Skin *skin = Skin::get(atomic->geometry);
	HAnimHierarchy *hier = Skin::getHierarchy(atomic);
	if(skin == nil || hier == nil || skin->inverseMatrices == nil) return 0;
	int32 n = skin->numBones < hier->numNodes ? skin->numBones : hier->numNodes;
	if(n > kMaxSkinBones) n = kMaxSkinBones;
	Matrix *inv = (Matrix*)skin->inverseMatrices;
	// hierarchy matrices are world LTMs unless LOCALSPACEMATRICES is set
	*worldSpace = !(hier->flags & HAnimHierarchy::LOCALSPACEMATRICES);
	for(int32 i = 0; i < n; i++){
		inv[i].flags = 0;
		Matrix::mult(&st->skinMats[i], &inv[i], &hier->matrices[i]);
	}
	return n;
}

// Skin one mesh into st->skinPos (Q16.16, up to 4 weights per vertex, weights
// sum to 255) and widen its UVs to Q16.16 for the Real mesh path.
static void
skinMesh(const ng::GeometryView &v, const NgMesh &mh, int32 numBones)
{
	const int ps = 16 - v.posShift;   // int16 -> Q16.16 shift (posShift may be < 0)
	for(int32 k = 0; k < mh.numVerts; k++){
		int32 vi = mh.firstVert + k;
		const int16 *p = v.pos + 3 * vi;
		int32 px = ps >= 0 ? (int32)p[0] << ps : (int32)p[0] >> -ps;
		int32 py = ps >= 0 ? (int32)p[1] << ps : (int32)p[1] >> -ps;
		int32 pz = ps >= 0 ? (int32)p[2] << ps : (int32)p[2] >> -ps;
		int64 ax = 0, ay = 0, az = 0;
		const uint8 *b = v.bones + 4 * vi, *w = v.weights + 4 * vi;
		int32 wsum = 0;
		for(int j = 0; j < 4; j++){
			if(w[j] == 0 || b[j] >= numBones) continue;
			const Matrix &m = st->skinMats[b[j]];
			int32 x = (int32)(((int64)m.right.x.raw * px + (int64)m.up.x.raw * py + (int64)m.at.x.raw * pz) >> 16) + m.pos.x.raw;
			int32 y = (int32)(((int64)m.right.y.raw * px + (int64)m.up.y.raw * py + (int64)m.at.y.raw * pz) >> 16) + m.pos.y.raw;
			int32 z = (int32)(((int64)m.right.z.raw * px + (int64)m.up.z.raw * py + (int64)m.at.z.raw * pz) >> 16) + m.pos.z.raw;
			ax += (int64)w[j] * x; ay += (int64)w[j] * y; az += (int64)w[j] * z;
			wsum += w[j];
		}
		RwV3d &o = st->skinPos[k];
		if(wsum == 255){
			// x/255 as x*257/65536 (0.0015% low): no division
			o.x = float32::FromRaw((int32)((ax * 257) >> 16));
			o.y = float32::FromRaw((int32)((ay * 257) >> 16));
			o.z = float32::FromRaw((int32)((az * 257) >> 16));
		}else if(wsum > 0){
			// bones beyond the hierarchy were skipped: renormalise
			o.x = float32::FromRaw((int32)(ax / wsum));
			o.y = float32::FromRaw((int32)(ay / wsum));
			o.z = float32::FromRaw((int32)(az / wsum));
		}else{
			o.x = float32::FromRaw(px); o.y = float32::FromRaw(py); o.z = float32::FromRaw(pz);
		}
		if(v.uv){
			st->skinUV[2 * k]     = (int32)v.uv[2 * vi] << (16 - v.uvShift);
			st->skinUV[2 * k + 1] = (int32)v.uv[2 * vi + 1] << (16 - v.uvShift);
		}
	}
}

// Draw a native geometry; skinned ones are skinned on the CPU per mesh.
static void
drawAtomic(Atomic *atomic)
{
	if(!st->cameraValid || rd::GetRasterTarget() == nil) return;
	Geometry *geo = atomic->geometry;
	InstanceDataHeader *h = (InstanceDataHeader*)geo->instData;
	if(h == nil || h->view == nil) return;
	const ng::GeometryView &v = *(const ng::GeometryView*)h->view;

	Sphere *s = atomic->getWorldBoundingSphere();
	if(!st->camera.SphereVisible(CVector(s->center.x, s->center.y, s->center.z), s->radius)){
		st->atomicsCulled++;
		return;
	}

	CMatrix model;
	toCMatrix(*atomic->getFrame()->getLTM(), model);
	rd::CullMode cull = cullMode();
	bool worldSpace = false;
	int32 numBones = 0;
	if((v.flags & NG_GEO_SKIN) && v.bones && v.weights)
		numBones = skinMatrices(atomic, &worldSpace);
	// chunked static geometry (NG_GEO_BOUNDS): a sphere per mesh, tested
	// before any of its vertices is transformed; with NG_GEO_CONES also
	// whether all its triangles face away (only when back faces are culled)
	const bool meshBounds = v.bounds && !numBones;
	const bool meshSpheres = meshBounds && v.numMeshes > 1;
	const bool meshCones = meshBounds && v.cones && cull == rd::kCullBack && !st->pipe->m_frontClockwise;
	const int ps = v.posShift;
	int32 firstTri = 0;
	for(int32 i = 0; i < v.numMeshes; i++){
		NgMesh mh = v.Mesh(i);
		int32 meshFirstTri = firstTri;
		firstTri += mh.numTris;
		if(mh.matIndex >= geo->matList.numMaterials) continue;
		if(meshBounds){
			const int16 *b = v.bounds + 4 * i;
			// pos units -> Q16.16 (ps fractional bits)
			#define NG_Q(q) Real::FromRaw(ps >= 0 ? (int32)(((int64)(q) << 16) >> ps) : (int32)((int64)(q) << (16 - ps)))
			CVector local(NG_Q(b[0]), NG_Q(b[1]), NG_Q(b[2]));
			Real radius = NG_Q((uint16)b[3]);
			#undef NG_Q
			CVector centre = model * local;
			if(meshSpheres && !st->camera.SphereVisible(centre, radius)){
				st->pipe->m_stats.meshesCulled++;
				continue;
			}
			const int8_t *c = meshCones ? v.cones + 4 * i : nil;	// signed: plain char is unsigned on ARM
			if(c && c[3] > 0){
				// the half angle's sine from its (rounded down) cosine
				Real cosHalf = Real::FromRaw(((int32)c[3] << 16) / 127);
				Real sinHalf = Sqrt(Real(1) - cosHalf * cosHalf);
				CVector axis = Multiply3x3(model, CVector(Real::FromRaw((int32)c[0] << 9), Real::FromRaw((int32)c[1] << 9), Real::FromRaw((int32)c[2] << 9)));
				if(rd::MeshFacesAway(st->camera, centre, radius, axis, cosHalf, sinHalf)){
					st->pipe->m_stats.meshesBack++;
					continue;
				}
			}
		}
		Material *mat = geo->matList.materials[mh.matIndex];
		Raster *r = mat->texture ? mat->texture->raster : nil;
		if(mat->color.alpha < 32 && blendingOn()) continue;	// faded out
		bindRaster(r, mat->color, 0, mat->color.alpha < 128 && blendingOn(), true);
		if(numBones){
			skinMesh(v, mh, numBones);
			rd::Mesh sm;
			sm.pos = st->skinPos;
			sm.uv = v.uv ? st->skinUV : nil;
			sm.light = v.light ? v.light + mh.firstVert : nil;
			sm.numVerts = mh.numVerts;
			sm.idx = v.idx + 3 * meshFirstTri;
			sm.numTris = mh.numTris;
			st->pipe->DrawMesh(st->camera, worldSpace ? nil : &model, sm, st->sink, cull, st->lightScale);
			continue;
		}
		rd::MeshQ q;
		q.pos = v.pos + 3 * mh.firstVert; q.posShift = v.posShift;
		q.uv = v.uv ? v.uv + 2 * mh.firstVert : nil; q.uvShift = v.uvShift;
		q.light = v.light ? v.light + mh.firstVert : nil;
		q.numVerts = mh.numVerts;
		q.idx = v.idx + 3 * meshFirstTri;
		q.numTris = mh.numTris;
		st->pipe->DrawMesh(st->camera, &model, q, st->sink, cull, st->lightScale);
	}
}

static void
defaultRenderCB(ObjPipeline *, Atomic *atomic)
{
	uint32 t0 = NgMs();
	drawAtomic(atomic);
	sMsAtomics += NgMs() - t0;
}

static void
defaultInstance(ObjPipeline *, Atomic *)
{
	// assets are baked: nothing to instance at run time
}

static void
defaultUninstance(ObjPipeline *, Atomic *)
{
}

static ObjPipeline*
makePipeline(void)
{
	ObjPipeline *pipe = ObjPipeline::create();
	pipe->init(PLATFORM_NGAGE);
	pipe->impl.instance = defaultInstance;
	pipe->impl.uninstance = defaultUninstance;
	pipe->impl.render = defaultRenderCB;
	return pipe;
}

// ---------------------------------------------------------------- skin / matfx plugins

static void*
skinOpen(void *o, int32, int32)
{
	skinGlobals.pipelines[PLATFORM_NGAGE] = makePipeline();
	return o;
}

static void*
skinClose(void *o, int32, int32)
{
	if(skinGlobals.pipelines[PLATFORM_NGAGE]){
		skinGlobals.pipelines[PLATFORM_NGAGE]->destroy();
		skinGlobals.pipelines[PLATFORM_NGAGE] = nil;
	}
	return o;
}

void
initSkin(void)
{
	Driver::registerPlugin(PLATFORM_NGAGE, 0, ID_SKIN, skinOpen, skinClose);
}

// Environment maps and bump maps are dropped: plain textured rendering.
static void*
matfxOpen(void *o, int32, int32)
{
	matFXGlobals.pipelines[PLATFORM_NGAGE] = makePipeline();
	return o;
}

static void*
matfxClose(void *o, int32, int32)
{
	if(matFXGlobals.pipelines[PLATFORM_NGAGE]){
		matFXGlobals.pipelines[PLATFORM_NGAGE]->destroy();
		matFXGlobals.pipelines[PLATFORM_NGAGE] = nil;
	}
	return o;
}

void
initMatFX(void)
{
	Driver::registerPlugin(PLATFORM_NGAGE, 0, ID_MATFX, matfxOpen, matfxClose);
}

// ---------------------------------------------------------------- driver

static void*
driverOpen(void *o, int32, int32)
{
	st = rwNewT(State, 1, MEMDUR_GLOBAL | ID_DRIVER);
	memset((void*)st, 0, sizeof(State));
	im3d = rwNewT(Im3D, 1, MEMDUR_GLOBAL | ID_DRIVER);
	memset((void*)im3d, 0, sizeof(Im3D));
	// placement new: no dependence on a global operator new/delete
	alignas(rd::GeometryPipeline) static uint8 pipeStore[sizeof(rd::GeometryPipeline)];
	st->pipe = new(pipeStore) rd::GeometryPipeline(st->cache, NG_MESH_MAX_VERTS);
	st->sink.buf = st->batch;
	st->sink.cap = kBatchTris;
	st->sink.count = 0;
	st->sink.flush = flushSink;
	st->sink.user = nil;
	st->zTest = st->zWrite = true;
	st->srcBlend = BLENDSRCALPHA;
	st->dstBlend = BLENDINVSRCALPHA;
	st->cullMode = CULLNONE;
	st->boundStates = ~0u;
	st->lightScale = 256;
	st->skip2D = false;
	for(int i = 0; i < kSolidCache; i++) st->solid[i].colour = 0xFFFF;   // never a 0x0RGB value

	Driver *d = engine->driver[PLATFORM_NGAGE];
	d->defaultPipeline = makePipeline();
	d->rasterNativeOffset = nativeRasterOffset;
	d->rasterCreate = rasterCreate;
	d->rasterLock = rasterLock;
	d->rasterUnlock = rasterUnlock;
	d->rasterLockPalette = rasterLockPalette;
	d->rasterUnlockPalette = rasterUnlockPalette;
	d->rasterNumLevels = rasterNumLevels;
	d->imageFindRasterFormat = imageFindRasterFormat;
	d->rasterFromImage = rasterFromImage;
	d->rasterToImage = rasterToImage;
	return o;
}

static void*
driverClose(void *o, int32, int32)
{
	Driver *d = engine->driver[PLATFORM_NGAGE];
	if(d->defaultPipeline){
		d->defaultPipeline->destroy();
		d->defaultPipeline = nil;
	}
	st->pipe->~GeometryPipeline();
	rwFree(im3d); im3d = nil;
	rwFree(st); st = nil;
	return o;
}

void
registerPlatformPlugins(void)
{
	Driver::registerPlugin(PLATFORM_NGAGE, 0, PLATFORM_NGAGE, driverOpen, driverClose);
	nativeRasterOffset = Raster::registerPlugin(sizeof(NgRaster), ID_RASTERNGAGE,
	                                            createNativeRaster, destroyNativeRaster, copyNativeRaster);
}

// Day/night brightness for prelit geometry, 0..256.
// World ambient level (0..255) added to prelit vertex light, from the game's time
// cycle (Timecycle.cpp): RenderWare adds the world's ambient light to prelit
// colours, and much of the map is prelit very dark or black.
// Time in atomics (all of drawAtomic), in the rasteriser (NRenderer draws,
// all batches incl. 2D) and in making tinted/additive texel copies since the
// last call, ms.
extern "C" void
ngage_render_times_take(int *atomics, int *raster, int *bind)
{
	*atomics = sMsAtomics; *raster = sMsRaster; *bind = sMsBind;
	sMsAtomics = sMsRaster = sMsBind = 0;
}

// NRenderer draw calls and tint cache misses since the last call, then cleared.
extern "C" void
ngage_render_counts_take(int *draws, int *tintMisses)
{
	*draws = sDraws; *tintMisses = sTintMisses;
	sDraws = sTintMisses = 0;
}

// Geometry counters since the last call (NgPerf: per 2 s window), then cleared.
// detail[7]: meshes culled by their sphere, vertices transformed, vertices
// projected, triangles off screen, facing away, clipped, atomics culled.
extern "C" void
ngage_render_stats_take(int *meshes, int *trisIn, int *trisOut, int *detail)
{
	if(st == nil || st->pipe == nil){
		*meshes = *trisIn = *trisOut = 0;
		for(int i = 0; i < 8; i++) detail[i] = 0;
		return;
	}
	const rd::Stats &s = st->pipe->m_stats;
	*meshes = s.meshes;
	*trisIn = s.trisIn;
	*trisOut = s.trisOut;
	detail[0] = s.meshesCulled;
	detail[1] = s.vertsXform;
	detail[2] = s.vertsProj;
	detail[3] = s.trisRejected;
	detail[4] = s.trisBackface;
	detail[5] = s.trisClipped;
	detail[6] = st->atomicsCulled;
	detail[7] = s.meshesBack;
	st->atomicsCulled = 0;
	st->pipe->m_stats.Clear();
	st->trisAtFrame = 0;
}

// Triangles drawn in the last shown frame (Camera.cpp's triangle budget).
extern "C" int
ngage_render_frame_tris(void)
{
	return st ? st->lastFrameTris : 0;
}

extern "C" void
ngage_set_world_ambient(int level)
{
	if(st && st->pipe) st->pipe->m_lightAdd = level < 0 ? 0 : level > 255 ? 255 : level;
}

void
setLightScale(int scale)
{
	if(st) st->lightScale = scale < 0 ? 0 : scale > 256 ? 256 : scale;
}

}
}
