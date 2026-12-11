// fx_render.h - fixed-point geometry front end for Nokia's CNRenderer.
//
// NRenderer only rasterises screen-space triangles, so everything before
// that happens here, in Q16.16 with no division except one reciprocal per
// projected vertex:
//
//   sphere/sector cull -> model*view transform (64-bit accumulation)
//   -> per-vertex outcodes -> trivial reject -> near/guard-band clipping
//   -> projection -> back-face cull -> batched ScreenVertex output
//
// View space: x = screen right, d = depth along the view direction, z = up.
// World is z-up, as in GTA. Screen y grows downwards.
//
// Guard band: NRenderer clips triangles that cross the screen edge itself
// (verified on the device), but its coordinates are plain ints and very
// large values are untested, so geometry is clipped in view space against
// a band `guard` pixels outside the screen. Only triangles that leave that
// band (or cross the near plane) take the slow clipping path.
#pragma once
#include "Matrix.h"

namespace rd {

using fx::int32;
using fx::int64;
using fx::uint32;
using fx::uint8;
typedef unsigned short uint16;

// Same 6-word layout as nr_vertex (bench/nrenderer/nr_glue.h) and what
// CNRenderer::DrawTriangleList expects: integer pixel x/y, 1/z in Q16.16
// (larger = nearer), u/v in Q16.16 (1.0 = whole texture), light 0..255.
struct ScreenVertex { int32 x, y, ooz, u, v, light; };
static_assert(sizeof(ScreenVertex) == 24, "must match nr_vertex");

struct Viewport
{
	int  width  = 176;
	int  height = 208;
	int  cx     = 88;          // projection centre, pixels
	int  cy     = 104;
	int  focal  = 180;         // pixels; 104/tan(30 deg) = 60 deg vertical FOV
	Real nearZ  = Real(1);
	Real farZ   = Real(120);   // fog = far clip (draw distance)
	int  guard  = 512;         // guard band, pixels beyond each screen edge
};

// Pixels-per-unit focal length for a vertical field of view, without float:
// focal = (height/2) / tan(fov/2).
int FocalForFov(int height, Real fovRadians);

// Outcode bits
enum : uint16 {
	kOutNear = 1 << 0, kOutFar = 1 << 1,
	kOutLeft = 1 << 2, kOutRight = 1 << 3, kOutTop = 1 << 4, kOutBottom = 1 << 5,
	kOutGL = 1 << 6, kOutGR = 1 << 7, kOutGT = 1 << 8, kOutGB = 1 << 9,
	kOutScreenMask = kOutNear | kOutFar | kOutLeft | kOutRight | kOutTop | kOutBottom,
	kOutClipMask   = kOutNear | kOutGL | kOutGR | kOutGT | kOutGB,
};

class Camera
{
public:
	// Explicit basis. right = front x up after re-orthogonalisation.
	void Setup(const CVector &pos, const CVector &front, const CVector &up, const Viewport &vp);
	// From CCamera's matrix as dca3 builds it (Camera.cpp): GetForward() is
	// the view direction, GetUp() is up, and GetRight() is actually LEFT.
	void SetupFromCamMatrix(const CMatrix &m, const Viewport &vp) { Setup(m.GetPosition(), m.GetForward(), m.GetUp(), vp); }

	CVector ToView(const CVector &world) const;      // (x, d, z)
	// 0 = outside the frustum (incl. beyond far), 1 = intersects, 2 = fully inside
	// the screen frustum. Use 2 to skip nothing yet; kept for sector streaming.
	int SphereTest(const CVector &centre, Real radius) const;
	bool SphereVisible(const CVector &centre, Real radius) const { return SphereTest(centre, radius) != 0; }

	uint16 OutCode(int32 x, int32 d, int32 z) const;
	const Viewport &Port() const { return m_vp; }

	CVector m_pos, m_right, m_front, m_up;
	Viewport m_vp;
	// unit plane normals in (x,d) / (d,z): dist = a*x + b*d etc.
	Real m_lx, m_ld, m_rx, m_rd, m_tz, m_td, m_bz, m_bd;
};

// Baked normal cone (NG_GEO_CONES): every triangle of a mesh has its front
// normal (cross product of its edges, counter-clockwise front faces) within
// the half angle of axis, and all its vertices lie in the sphere. True when
// every triangle faces away from the camera, wherever it lies in the sphere:
// such a mesh draws nothing with kCullBack, so it need not be transformed.
// axis need not be unit length. Conservative: false when in doubt.
bool MeshFacesAway(const Camera &cam, const CVector &centre, Real radius,
                   const CVector &axis, Real cosHalf, Real sinHalf);

struct Mesh
{
	const RwV3d *pos;          // local space
	const int32 *uv;           // u,v pairs, Q16.16 (nullptr = 0,0)
	const uint8 *light;        // per-vertex 0..255 (nullptr = 255)
	int numVerts;
	const uint16 *idx;         // 3 per triangle
	int numTris;
};

// Baked N-Gage mesh (src/ngage/assets/ngasset.h): int16 positions with
// posShift fractional bits (x = pos * 2^-posShift), int16 UVs with uvShift
// fractional bits. Same conventions as Mesh otherwise.
struct MeshQ
{
	const short *pos; int posShift;   // 3 per vertex, local space
	const short *uv;  int uvShift;    // 2 per vertex (nullptr = 0,0)
	const uint8 *light;               // per-vertex 0..255 (nullptr = 255)
	int numVerts;
	const uint16 *idx;                // 3 per triangle
	int numTris;
};

// Output batch. When full, flush() must consume buf[0..count) and reset count.
struct TriSink
{
	ScreenVertex *buf;
	int cap;                   // triangles
	int count;
	void (*flush)(TriSink &);
	void *user;
	int dropped;
};

enum CullMode { kCullNone, kCullBack, kCullFront };

struct Stats
{
	int meshes, meshesCulled;
	int vertsXform, vertsProj;
	int trisIn, trisRejected, trisBackface, trisClipped, trisOut;
	int meshesBack;   // skipped whole: facing away (MeshFacesAway)
	void Clear() { *this = Stats{}; }
};

// Per-vertex scratch. Meshes must have numVerts <= capacity (the asset baker
// splits larger ones).
struct VCache
{
	int32 x, d, z;
	int32 sx, sy, ooz;
	uint16 code;
	uint8 projected, pad;
};

class GeometryPipeline
{
public:
	GeometryPipeline(VCache *scratch, int capacity) : m_cache(scratch), m_cap(capacity) { m_stats.Clear(); }

	// Output triangles are always CLOCKWISE on screen (y down, positive
	// area): that is NRenderer's front-face order, measured on the device
	// (counter-clockwise triangles draw nothing, and its perspective mode
	// culls them even with EDoubleSide). Which input triangles count as
	// front faces is m_frontClockwise (as seen on screen; default false =
	// counter-clockwise, the bench city's order). With kCullNone, back
	// faces are emitted too, flipped to clockwise.
	// model == nullptr means the mesh is already in world space.
	// lightScale 0..256 multiplies vertex light (day/night).
	// Returns triangles emitted, or -1 if the mesh exceeds the scratch.
	int DrawMesh(const Camera &cam, const CMatrix *model, const Mesh &mesh, TriSink &out,
	             CullMode cull = kCullBack, int lightScale = 256);

	// Sphere-culled variant for whole sectors/objects (bounds in world space).
	int DrawMeshCulled(const Camera &cam, const CMatrix *model, const Mesh &mesh,
	                   const CVector &boundCentreWorld, Real boundRadius, TriSink &out,
	                   CullMode cull = kCullBack, int lightScale = 256);

	// Baked int16 meshes: identical output to the Real path for the same values.
	int DrawMesh(const Camera &cam, const CMatrix *model, const MeshQ &mesh, TriSink &out,
	             CullMode cull = kCullBack, int lightScale = 256);
	int DrawMeshCulled(const Camera &cam, const CMatrix *model, const MeshQ &mesh,
	                   const CVector &boundCentreWorld, Real boundRadius, TriSink &out,
	                   CullMode cull = kCullBack, int lightScale = 256);

	Stats m_stats;
	bool m_frontClockwise = false;   // input winding of front faces, on screen
	// Added to prelit vertex light (meshes with a light array) after lightScale,
	// clamped to 255: RenderWare lights prelit world geometry with the world's
	// ambient light on top of its prelit colours (many roads are prelit black).
	int m_lightAdd = 0;

private:
	struct CV { int32 x, d, z, u, v, l; };
	template<class Src> int DrawMeshT(const Camera &cam, const CMatrix *model, const Src &src, TriSink &out,
	                                  CullMode cull, int lightScale);
	void Project(const Camera &cam, int32 x, int32 d, int32 z, int32 &sx, int32 &sy, int32 &ooz) const;
	int  ClipAndEmit(const Camera &cam, const CV in[3], uint16 clipMask, TriSink &out, CullMode cull);
	void Emit(TriSink &out, const ScreenVertex &a, const ScreenVertex &b, const ScreenVertex &c);
	ScreenVertex *Reserve(TriSink &out);

	VCache *m_cache;
	int m_cap;
};

} // namespace rd
