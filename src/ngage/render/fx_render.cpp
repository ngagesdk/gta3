// fx_render.cpp - see fx_render.h. Integer only.
#include "fx_render.h"

namespace rd {

using fx::uint64;

int FocalForFov(int height, Real fov)
{
	fx::SinCosPair sc = fx::SinCos(fov / 2);
	// (h/2) * cos/sin, rounded to whole pixels
	Real f = Real(height / 2) * fx::Real::FromRaw(fx::DivRaw(sc.second.raw, sc.first.raw));
	return f.Round();
}

// (a, b) / |(a, b)| for integer a, b (pixel units)
static void NormPair(int a, int b, Real &na, Real &nb)
{
	uint64 sq = (uint64)((int64)a * a + (int64)b * b);
	int32 len = (int32)fx::IsqrtU64(sq << 32);        // |(a,b)| in Q16.16
	na = Real::FromRaw(fx::DivRaw(a << 16, len));
	nb = Real::FromRaw(fx::DivRaw(b << 16, len));
}

void Camera::Setup(const CVector &pos, const CVector &front, const CVector &up, const Viewport &vp)
{
	m_pos = pos;
	m_vp = vp;
	m_front = front; m_front.Normalise();
	m_right = CrossProduct(m_front, up); m_right.Normalise();
	m_up = CrossProduct(m_right, m_front); m_up.Normalise();

	const int f = vp.focal;
	NormPair( f, vp.cx,              m_lx, m_ld);   // f*x + cx*d >= 0
	NormPair(-f, vp.width - vp.cx,   m_rx, m_rd);   // -f*x + (W-cx)*d >= 0
	NormPair(-f, vp.cy,              m_tz, m_td);   // -f*z + cy*d >= 0
	NormPair( f, vp.height - vp.cy,  m_bz, m_bd);   // f*z + (H-cy)*d >= 0
}

CVector Camera::ToView(const CVector &w) const
{
	CVector p = w - m_pos;
	return CVector(DotProduct(m_right, p), DotProduct(m_front, p), DotProduct(m_up, p));
}

int Camera::SphereTest(const CVector &c, Real r) const
{
	CVector v = ToView(c);
	if(v.y + r < m_vp.nearZ || v.y - r > m_vp.farZ) return 0;
	Real dl = fx::Dot2(m_lx, v.x, m_ld, v.y);
	Real dr = fx::Dot2(m_rx, v.x, m_rd, v.y);
	Real dt = fx::Dot2(m_tz, v.z, m_td, v.y);
	Real db = fx::Dot2(m_bz, v.z, m_bd, v.y);
	Real nr = -r;
	if(dl < nr || dr < nr || dt < nr || db < nr) return 0;
	if(dl >= r && dr >= r && dt >= r && db >= r && v.y - r >= m_vp.nearZ && v.y + r <= m_vp.farZ) return 2;
	return 1;
}

// Outcodes on the ARM920T: every product is 32x32->64 (one SMULL). With an
// int64 operand the compiler emits a full 64x64 multiply instead, which on
// the device made this the most expensive part of the vertex loop. The
// guard-band bits are only needed (and only computed) for vertices that are
// already outside a screen edge.
struct OutConsts
{
	int32 f, nearRaw, farRaw;
	int32 kL, kR, kT, kB;          // cx, W-cx, cy, H-cy
	int32 gL, gR, gT, gB;          // the same plus the guard band
	explicit OutConsts(const Viewport &vp)
		: f(vp.focal), nearRaw(vp.nearZ.raw), farRaw(vp.farZ.raw),
		  kL(vp.cx), kR(vp.width - vp.cx), kT(vp.cy), kB(vp.height - vp.cy),
		  gL(vp.cx + vp.guard), gR(vp.width - vp.cx + vp.guard), gT(vp.cy + vp.guard), gB(vp.height - vp.cy + vp.guard) {}
};

static FX_INLINE uint16 ComputeOutCode(const OutConsts &k, int32 x, int32 d, int32 z)
{
	int64 fxx = (int64)k.f * x, fzz = (int64)k.f * z;
	uint16 c = 0;
	if(d < k.nearRaw) c |= kOutNear;
	if(d > k.farRaw)  c |= kOutFar;
	if(fxx + (int64)k.kL * d < 0) c |= kOutLeft;
	if((int64)k.kR * d - fxx < 0) c |= kOutRight;
	if((int64)k.kT * d - fzz < 0) c |= kOutTop;
	if(fzz + (int64)k.kB * d < 0) c |= kOutBottom;
	if(c & (kOutLeft | kOutRight | kOutTop | kOutBottom)) {
		if(fxx + (int64)k.gL * d < 0) c |= kOutGL;
		if((int64)k.gR * d - fxx < 0) c |= kOutGR;
		if((int64)k.gT * d - fzz < 0) c |= kOutGT;
		if(fzz + (int64)k.gB * d < 0) c |= kOutGB;
	}
	return c;
}

uint16 Camera::OutCode(int32 x, int32 d, int32 z) const
{
	return ComputeOutCode(OutConsts(m_vp), x, d, z);
}

// Signed distance of a view-space point to a clip plane (inside >= 0).
static FX_INLINE int64 PlaneDist(const Viewport &vp, uint16 plane, int32 x, int32 d, int32 z)
{
	int64 fxx = (int64)vp.focal * x, fzz = (int64)vp.focal * z;
	int32 G = vp.guard;
	switch(plane) {
	case kOutNear: return (int64)d - vp.nearZ.raw;
	case kOutGL:   return fxx + (int64)(vp.cx + G) * d;
	case kOutGR:   return (int64)(vp.width - vp.cx + G) * d - fxx;
	case kOutGT:   return (int64)(vp.cy + G) * d - fzz;
	default:       return fzz + (int64)(vp.height - vp.cy + G) * d;   // kOutGB
	}
}

// t = num/den in Q2.30, for 0 <= num <= den, den > 0. Two DivRaw steps give
// ~30 bits, so a vertex 1000 units away still lands within a hair of the plane.
static int32 ClipT30(int64 num, int64 den)
{
	int s = 64 - fx::Clz64((uint64)den) - 28;          // den < 2^28
	if(s > 0) { num >>= s; den >>= s; }
	if(den <= 0) return 0;
	int32 n = (int32)num, dn = (int32)den;
	int32 q1 = fx::DivRaw(n, dn);                       // Q16
	int32 r = (int32)(((int64)n << 16) - (int64)q1 * dn);
	int32 q2 = fx::DivRaw(r, dn);                       // next 16 bits, signed
	int64 t32 = ((int64)q1 << 16) + q2;
	int64 t30 = (t32 + 2) >> 2;
	if(t30 < 0) t30 = 0;
	if(t30 > (1 << 30)) t30 = 1 << 30;
	return (int32)t30;
}

static FX_INLINE int32 Lerp30(int32 a, int32 b, int32 t30)
{
	return a + (int32)((((int64)b - a) * t30) >> 30);
}

void GeometryPipeline::Project(const Camera &cam, int32 x, int32 d, int32 z, int32 &sx, int32 &sy, int32 &ooz) const
{
	const Viewport &vp = cam.m_vp;
	int32 inv = fx::RecipRawFast(d);                    // 1/d, Q16.16 (one Newton step is plenty for a pixel)
	// x/d fits 32 bits (the vertex is inside the guard band), so both
	// products stay 32x32->64
	int32 px = (int32)(((int64)x * inv) >> 16);         // x/d, Q16.16
	int32 pz = (int32)(((int64)z * inv) >> 16);
	sx = vp.cx + (int32)(((int64)px * vp.focal + 0x8000) >> 16);
	sy = vp.cy - (int32)(((int64)pz * vp.focal + 0x8000) >> 16);
	ooz = inv;
}

// Room for one triangle in the batch (flushing if full), or nullptr if the
// sink is still full afterwards (counted as dropped).
ScreenVertex *GeometryPipeline::Reserve(TriSink &out)
{
	if(out.count >= out.cap) {
		if(out.flush) out.flush(out);
		if(out.count >= out.cap) { out.dropped++; return nullptr; }
	}
	m_stats.trisOut++;
	return &out.buf[out.count++ * 3];
}

void GeometryPipeline::Emit(TriSink &out, const ScreenVertex &a, const ScreenVertex &b, const ScreenVertex &c)
{
	if(out.count >= out.cap) {
		if(out.flush) out.flush(out);
		if(out.count >= out.cap) { out.dropped++; return; }
	}
	ScreenVertex *o = &out.buf[out.count * 3];
	o[0] = a; o[1] = b; o[2] = c;
	out.count++;
	m_stats.trisOut++;
}

// Screen area sign (y down): > 0 = clockwise, < 0 = counter-clockwise.
static FX_INLINE int64 Area2(const ScreenVertex &a, const ScreenVertex &b, const ScreenVertex &c)
{
	return (int64)(b.x - a.x) * (c.y - a.y) - (int64)(c.x - a.x) * (b.y - a.y);
}

// Returns 0 = drop, 1 = emit as is, 2 = emit flipped. Emitted triangles are
// always clockwise on screen (area > 0), NRenderer's front-face order.
static FX_INLINE int CullDecision(int64 area, CullMode cull, bool frontClockwise)
{
	if(area == 0) return 0;
	bool front = frontClockwise ? area > 0 : area < 0;
	if(cull == kCullBack && !front) return 0;
	if(cull == kCullFront && front) return 0;
	return area > 0 ? 1 : 2;
}

int GeometryPipeline::ClipAndEmit(const Camera &cam, const CV in[3], uint16 clipMask, TriSink &out, CullMode cull)
{
	static const uint16 kPlanes[5] = { kOutNear, kOutGL, kOutGR, kOutGT, kOutGB };
	CV bufA[12], bufB[12];
	CV *src = bufA, *dst = bufB;
	int n = 3;
	src[0] = in[0]; src[1] = in[1]; src[2] = in[2];
	const Viewport &vp = cam.m_vp;

	for(int p = 0; p < 5; p++) {
		uint16 pl = kPlanes[p];
		if(!(clipMask & pl)) continue;
		int m = 0;
		int64 da = PlaneDist(vp, pl, src[n - 1].x, src[n - 1].d, src[n - 1].z);
		const CV *a = &src[n - 1];
		for(int i = 0; i < n; i++) {
			const CV *b = &src[i];
			int64 db = PlaneDist(vp, pl, b->x, b->d, b->z);
			bool ina = da >= 0, inb = db >= 0;
			if(ina != inb) {
				// t from the inside vertex towards the outside one
				const CV *pi = ina ? a : b, *po = ina ? b : a;
				int64 di = ina ? da : db, dout = ina ? db : da;
				int32 t = ClipT30(di, di - dout);
				CV &v = dst[m++];
				v.x = Lerp30(pi->x, po->x, t);
				v.d = Lerp30(pi->d, po->d, t);
				v.z = Lerp30(pi->z, po->z, t);
				v.u = Lerp30(pi->u, po->u, t);
				v.v = Lerp30(pi->v, po->v, t);
				v.l = Lerp30(pi->l, po->l, t);
				if(pl == kOutNear) v.d = vp.nearZ.raw;   // exactly on the plane
			}
			if(inb) dst[m++] = *b;
			a = b; da = db;
		}
		n = m;
		if(n < 3) return 0;
		CV *t = src; src = dst; dst = t;
	}

	ScreenVertex sv[12];
	for(int i = 0; i < n; i++) {
		Project(cam, src[i].x, src[i].d, src[i].z, sv[i].x, sv[i].y, sv[i].ooz);
		sv[i].u = src[i].u; sv[i].v = src[i].v; sv[i].light = src[i].l;
	}
	m_stats.vertsProj += n;

	int64 area = 0;
	for(int i = 1; i + 1 < n; i++) area += Area2(sv[0], sv[i], sv[i + 1]);
	int dec = CullDecision(area, cull, m_frontClockwise);
	if(!dec) { m_stats.trisBackface++; return 0; }
	int emitted = 0;
	for(int i = 1; i + 1 < n; i++) {
		if(Area2(sv[0], sv[i], sv[i + 1]) == 0) continue;
		if(dec == 1) Emit(out, sv[0], sv[i], sv[i + 1]);
		else         Emit(out, sv[0], sv[i + 1], sv[i]);
		emitted++;
	}
	return emitted;
}

// Vertex sources for DrawMeshT: transform one vertex with the composite
// matrix (Q16.16 rows m, translation t) and fetch u/v (Q16.16) and light.
struct SrcReal
{
	const Mesh &m;
	int numVerts, numTris; const uint16 *idx;
	explicit SrcReal(const Mesh &mesh) : m(mesh), numVerts(mesh.numVerts), numTris(mesh.numTris), idx(mesh.idx) {}
	FX_INLINE void Transform(const int32 mt[3][3], const int32 t[3], int i, int32 v[3]) const {
		const RwV3d &p = m.pos[i];
		for(int r = 0; r < 3; r++)
			v[r] = (int32)(((int64)mt[r][0] * p.x.raw + (int64)mt[r][1] * p.y.raw + (int64)mt[r][2] * p.z.raw +
			                ((int64)t[r] << 16)) >> 16);
	}
	void TransformAll(const int32 mt[3][3], const int32 t[3], VCache *cache) const {
		for(int i = 0; i < numVerts; i++) {
			int32 v[3];
			Transform(mt, t, i, v);
			cache[i].x = v[0]; cache[i].d = v[1]; cache[i].z = v[2];
		}
	}
	FX_INLINE int32 U(int vi) const { return m.uv ? m.uv[vi * 2] : 0; }
	FX_INLINE int32 V(int vi) const { return m.uv ? m.uv[vi * 2 + 1] : 0; }
	FX_INLINE int L(int vi) const { return m.light ? m.light[vi] : 255; }
	FX_INLINE bool HasLight() const { return m.light != nullptr; }
};

struct SrcQ
{
	const MeshQ &m;
	int numVerts, numTris; const uint16 *idx;
	explicit SrcQ(const MeshQ &mesh) : m(mesh), numVerts(mesh.numVerts), numTris(mesh.numTris), idx(mesh.idx) {}
	// int16 with s fractional bits: m (Q16.16) * p (Qs) is Q(16+s); the
	// translation joins at that scale and one shift returns Q16.16.
	FX_INLINE void Transform(const int32 mt[3][3], const int32 t[3], int i, int32 v[3]) const {
		const short *p = &m.pos[i * 3];
		const int s = m.posShift;
		for(int r = 0; r < 3; r++) {
			int64 acc = (int64)mt[r][0] * p[0] + (int64)mt[r][1] * p[1] + (int64)mt[r][2] * p[2];
			v[r] = s >= 0 ? (int32)((acc + ((int64)t[r] << s)) >> s) : (int32)((acc << -s) + t[r]);
		}
	}
	// All vertices, one output row at a time: a row needs 3 matrix entries,
	// its translation and the shift, so the whole loop stays in registers.
	// With every row at once the ARM920T reloaded ~35 constants from the
	// stack per vertex (12 matrix/translation values plus the outcode
	// constants do not fit 13 registers). For 0 < s < 32 the 64-bit shift
	// is two 32-bit ones, and the translation is added after it:
	// (acc + (t << s)) >> s == (acc >> s) + t, bit for bit the same result.
	void TransformAll(const int32 mt[3][3], const int32 t[3], VCache *cache) const {
		const int s = m.posShift;
		if(s <= 0 || s >= 32) {
			for(int i = 0; i < numVerts; i++) {
				int32 v[3];
				Transform(mt, t, i, v);
				cache[i].x = v[0]; cache[i].d = v[1]; cache[i].z = v[2];
			}
			return;
		}
		TransformRow(mt[0], t[0], s, &cache[0].x, cache);
		TransformRow(mt[1], t[1], s, &cache[0].d, cache);
		TransformRow(mt[2], t[2], s, &cache[0].z, cache);
	}
	void TransformRow(const int32 row[3], int32 tr, int s, int32 *dst, VCache *cache) const {
		const int32 a = row[0], b = row[1], c = row[2];
		const int ls = 32 - s;
		const short *p = m.pos;
		const int stride = (int)(sizeof(VCache) / sizeof(int32));
		static_assert(sizeof(VCache) % sizeof(int32) == 0, "VCache stride in words");
		(void)cache;
		for(int i = numVerts; i > 0; i--, p += 3, dst += stride) {
			int64 acc = (int64)a * p[0] + (int64)b * p[1] + (int64)c * p[2];
			uint32 lo = (uint32)acc, hi = (uint32)(acc >> 32);
			*dst = (int32)((lo >> s) | (hi << ls)) + tr;
		}
	}
	FX_INLINE int32 U(int vi) const { return m.uv ? (int32)m.uv[vi * 2] * (1 << (16 - m.uvShift)) : 0; }
	FX_INLINE int32 V(int vi) const { return m.uv ? (int32)m.uv[vi * 2 + 1] * (1 << (16 - m.uvShift)) : 0; }
	FX_INLINE int L(int vi) const { return m.light ? m.light[vi] : 255; }
	FX_INLINE bool HasLight() const { return m.light != nullptr; }
};

int GeometryPipeline::DrawMesh(const Camera &cam, const CMatrix *model, const Mesh &mesh, TriSink &out,
                               CullMode cull, int lightScale)
{
	return DrawMeshT(cam, model, SrcReal(mesh), out, cull, lightScale);
}

int GeometryPipeline::DrawMesh(const Camera &cam, const CMatrix *model, const MeshQ &mesh, TriSink &out,
                               CullMode cull, int lightScale)
{
	return DrawMeshT(cam, model, SrcQ(mesh), out, cull, lightScale);
}

static FX_INLINE int ClampLight(int l) { return l > 255 ? 255 : l; }

template<class Src>
int GeometryPipeline::DrawMeshT(const Camera &cam, const CMatrix *model, const Src &mesh, TriSink &out,
                                CullMode cull, int lightScale)
{
	if(mesh.numVerts > m_cap) return -1;
	m_stats.meshes++;

	// Composite local -> view rows. world = R*x + F*y + U*z + P (CMatrix * CVector).
	const CVector *axes[3] = { &cam.m_right, &cam.m_front, &cam.m_up };
	int32 m[3][3], t[3];
	for(int r = 0; r < 3; r++) {
		const CVector &A = *axes[r];
		if(model) {
			m[r][0] = DotProduct(A, model->GetRight()).raw;
			m[r][1] = DotProduct(A, model->GetForward()).raw;
			m[r][2] = DotProduct(A, model->GetUp()).raw;
			t[r] = DotProduct(A, model->GetPosition() - cam.m_pos).raw;
		} else {
			m[r][0] = A.x.raw; m[r][1] = A.y.raw; m[r][2] = A.z.raw;
			t[r] = DotProduct(A, -cam.m_pos).raw;
		}
	}

	mesh.TransformAll(m, t, m_cache);
	const OutConsts k(cam.m_vp);
	for(int i = 0; i < mesh.numVerts; i++) {
		VCache &c = m_cache[i];
		c.code = ComputeOutCode(k, c.x, c.d, c.z);
		c.projected = 0;
	}
	m_stats.vertsXform += mesh.numVerts;

	const bool lit = mesh.HasLight() && m_lightAdd > 0;
	int emitted = 0;
	for(int tri = 0; tri < mesh.numTris; tri++) {
		const uint16 *ix = &mesh.idx[tri * 3];
		m_stats.trisIn++;
		VCache *vc[3] = { &m_cache[ix[0]], &m_cache[ix[1]], &m_cache[ix[2]] };
		uint16 andc = vc[0]->code & vc[1]->code & vc[2]->code;
		if(andc & kOutScreenMask) { m_stats.trisRejected++; continue; }
		uint16 orc = (vc[0]->code | vc[1]->code | vc[2]->code) & kOutClipMask;

		if(orc) {
			m_stats.trisClipped++;
			CV in[3];
			for(int k = 0; k < 3; k++) {
				int vi = ix[k];
				in[k].x = vc[k]->x; in[k].d = vc[k]->d; in[k].z = vc[k]->z;
				in[k].u = mesh.U(vi);
				in[k].v = mesh.V(vi);
				in[k].l = lit ? ClampLight((mesh.L(vi) * lightScale >> 8) + m_lightAdd) : (mesh.L(vi) * lightScale) >> 8;
			}
			emitted += ClipAndEmit(cam, in, orc, out, cull);
			continue;
		}

		// fast path: project (once per vertex), cull on the cached screen
		// positions, and only then fetch u/v/light and write straight into
		// the output batch
		for(int k = 0; k < 3; k++) {
			VCache &c = *vc[k];
			if(!c.projected) { Project(cam, c.x, c.d, c.z, c.sx, c.sy, c.ooz); c.projected = 1; m_stats.vertsProj++; }
		}
		int64 area = (int64)(vc[1]->sx - vc[0]->sx) * (vc[2]->sy - vc[0]->sy) - (int64)(vc[2]->sx - vc[0]->sx) * (vc[1]->sy - vc[0]->sy);
		int dec = CullDecision(area, cull, m_frontClockwise);
		if(!dec) { m_stats.trisBackface++; continue; }
		ScreenVertex *o = Reserve(out);
		if(!o) continue;
		static const uint8 kOrder[2][3] = { { 0, 1, 2 }, { 0, 2, 1 } };
		const uint8 *ord = kOrder[dec - 1];
		for(int k = 0; k < 3; k++) {
			int j = ord[k], vi = ix[j];
			const VCache &c = *vc[j];
			ScreenVertex &sv = o[k];
			sv.x = c.sx; sv.y = c.sy; sv.ooz = c.ooz;
			sv.u = mesh.U(vi); sv.v = mesh.V(vi);
			sv.light = lit ? ClampLight((mesh.L(vi) * lightScale >> 8) + m_lightAdd) : (mesh.L(vi) * lightScale) >> 8;
		}
		emitted++;
	}
	return emitted;
}

int GeometryPipeline::DrawMeshCulled(const Camera &cam, const CMatrix *model, const Mesh &mesh,
                                     const CVector &centre, Real radius, TriSink &out, CullMode cull, int lightScale)
{
	if(!cam.SphereVisible(centre, radius)) { m_stats.meshesCulled++; return 0; }
	return DrawMesh(cam, model, mesh, out, cull, lightScale);
}

int GeometryPipeline::DrawMeshCulled(const Camera &cam, const CMatrix *model, const MeshQ &mesh,
                                     const CVector &centre, Real radius, TriSink &out, CullMode cull, int lightScale)
{
	if(!cam.SphereVisible(centre, radius)) { m_stats.meshesCulled++; return 0; }
	return DrawMesh(cam, model, mesh, out, cull, lightScale);
}

} // namespace rd
