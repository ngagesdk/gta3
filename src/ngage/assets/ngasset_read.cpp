// ngasset_read.cpp - see ngasset_read.h
#include "ngasset_read.h"
#include <string.h>

namespace ng {

static uint32_t U32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t U16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

bool ChunkIter::Next(Chunk &c)
{
	if(m_end - m_p < 12) return false;
	c.type = U32(m_p); c.size = U32(m_p + 4); c.version = U32(m_p + 8);
	if(c.size > (size_t)(m_end - m_p - 12)) return false;
	c.data = m_p + 12;
	m_p += 12 + c.size;
	return true;
}

bool FindChunk(const uint8_t *p, size_t n, uint32_t type, Chunk &out)
{
	ChunkIter it(p, n);
	Chunk c;
	while(it.Next(c))
		if(c.type == type) { out = c; return true; }
	return false;
}

bool ParseTexture(const uint8_t *p, size_t n, TextureInfo &t, uint16_t *texels)
{
	if(n < 80 || U32(p) != NG_PLATFORM) return false;
	t.filterAddressing = U32(p + 4);
	memcpy(t.name, p + 8, 32); t.name[31] = 0;
	memcpy(t.mask, p + 40, 32); t.mask[31] = 0;
	t.log2w = p[72]; t.log2h = p[73]; t.format = p[74]; t.flags = p[75];
	t.numColors = U16(p + 76);
	if(t.log2w > 10 || t.log2h > 10) return false;
	const int count = 1 << (t.log2w + t.log2h);
	size_t o = 80;
	const uint8_t *pal = p + o;
	size_t texBytes;
	switch(t.format) {
	case NG_TEX_PAL4:  if(t.numColors < 1 || t.numColors > 16) return false; texBytes = (count + 1) / 2; break;
	case NG_TEX_PAL8:  if(t.numColors < 1 || t.numColors > 256) return false; texBytes = count; break;
	case NG_TEX_RAW16: if(t.numColors != 0) return false; texBytes = (size_t)count * 2; break;
	default: return false;
	}
	o += (size_t)t.numColors * 2;
	if(o + texBytes > n) return false;
	if(!texels) return true;
	const uint8_t *src = p + o;
	switch(t.format) {
	case NG_TEX_PAL4:
		for(int i = 0; i < count; i++) {
			int k = (src[i >> 1] >> ((i & 1) * 4)) & 15;
			if(k >= t.numColors) return false;
			texels[i] = U16(pal + 2 * k);
		}
		break;
	case NG_TEX_PAL8:
		for(int i = 0; i < count; i++) {
			int k = src[i];
			if(k >= t.numColors) return false;
			texels[i] = U16(pal + 2 * k);
		}
		break;
	default:
		for(int i = 0; i < count; i++) texels[i] = U16(src + 2 * i);
		break;
	}
	return true;
}

NgMesh GeometryView::Mesh(int i) const
{
	const uint8_t *m = meshes + 8 * i;
	NgMesh r;
	r.matIndex = U16(m); r.firstVert = U16(m + 2); r.numVerts = U16(m + 4); r.numTris = U16(m + 6);
	return r;
}

int GeometryView::FirstTri(int i) const
{
	int t = 0;
	for(int k = 0; k < i; k++) t += U16(meshes + 8 * k + 6);
	return t;
}

bool ParseGeometry(const uint8_t *p, size_t n, GeometryView &g)
{
	if(n < 20 || ((uintptr_t)p & 1) || U32(p) != NG_PLATFORM || U16(p + 4) != NG_GEO_VERSION) return false;
	g.flags = U16(p + 6);
	g.posShift = (int8_t)p[8]; g.uvShift = (int8_t)p[9];
	g.numMeshes = U16(p + 10); g.numVerts = U16(p + 12); g.totalTris = (int)U32(p + 16);
	if(g.posShift < -15 || g.posShift > 15 || g.uvShift < 0 || g.uvShift > 16) return false;
	size_t o = 20;
	g.meshes = p + o; o += (size_t)g.numMeshes * 8;
	if(o > n) return false;
	// meshes: contiguous vertex ranges, triangles add up, ranges inside the vertex count
	int tris = 0, nextVert = 0;
	for(int i = 0; i < g.numMeshes; i++) {
		NgMesh m = g.Mesh(i);
		if(m.firstVert != nextVert || m.numVerts > NG_MESH_MAX_VERTS) return false;
		nextVert += m.numVerts; tris += m.numTris;
	}
	if(nextVert != g.numVerts || tris != g.totalTris) return false;
	const size_t nv = (size_t)g.numVerts;
	auto take = [&](size_t bytes) -> const uint8_t * {
		o += o & 1;
		if(o + bytes > n) return nullptr;
		const uint8_t *r = p + o; o += bytes; return r;
	};
	g.bounds = nullptr;
	if(g.flags & NG_GEO_BOUNDS) { if(!(g.bounds = (const int16_t *)take((size_t)g.numMeshes * 8))) return false; }
	g.cones = nullptr;
	if(g.flags & NG_GEO_CONES) {
		if(!g.bounds) return false;	// tested with the mesh's sphere
		if(!(g.cones = (const int8_t *)take((size_t)g.numMeshes * 4))) return false;
	}
	g.pos = (const int16_t *)take(nv * 6);
	if(!g.pos) return false;
	g.uv = nullptr; g.light = nullptr; g.normals = nullptr; g.bones = g.weights = nullptr;
	if(g.flags & NG_GEO_TEXTURED) { if(!(g.uv = (const int16_t *)take(nv * 4))) return false; }
	if(g.flags & NG_GEO_PRELIT)   { if(!(g.light = take(nv))) return false; }
	if(g.flags & NG_GEO_NORMALS)  { if(!(g.normals = (const int8_t *)take(nv * 3))) return false; }
	if(g.flags & NG_GEO_SKIN)     { if(!(g.bones = take(nv * 4)) || !(g.weights = take(nv * 4))) return false; }
	g.idx = (const uint16_t *)take((size_t)g.totalTris * 6);
	if(!g.idx) return false;
	// every index inside its mesh
	int t0 = 0;
	for(int i = 0; i < g.numMeshes; i++) {
		NgMesh m = g.Mesh(i);
		for(int k = t0 * 3; k < (t0 + m.numTris) * 3; k++)
			if(g.idx[k] >= m.numVerts) return false;
		t0 += m.numTris;
	}
	return true;
}

} // namespace ng
