// ngasset_read.h - readers for the N-Gage native asset formats (ngasset.h).
// Integer only, no librw dependency: used by the RW_NGAGE librw backend on the
// device and by the host tools/tests (src/host). All functions bounds-check
// their input and return false on malformed data.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "ngasset.h"

namespace ng {

// ---- RenderWare chunks ----------------------------------------------------
struct Chunk { uint32_t type, size, version; const uint8_t *data; };

// Iterates the chunks in [p, p + n). Usage:
//   ChunkIter it(p, n); Chunk c; while(it.Next(c)) { ... }
class ChunkIter
{
public:
	ChunkIter(const uint8_t *p, size_t n) : m_p(p), m_end(p + n) {}
	bool Next(Chunk &c);
private:
	const uint8_t *m_p, *m_end;
};
// First chunk of the given type in [p, p + n), or false.
bool FindChunk(const uint8_t *p, size_t n, uint32_t type, Chunk &out);

// ---- Textures --------------------------------------------------------------
struct TextureInfo {
	char     name[32], mask[32];
	uint32_t filterAddressing;
	int      log2w, log2h;
	int      flags;            // NgTexFlags
	int      format;           // NgTexFormat
	int      numColors;
};
// p/n: the STRUCT payload of a TEXTURENATIVE chunk. If texels is not null it
// receives (1 << log2w) * (1 << log2h) EColor4K texels (palette expanded;
// keyed texels are NG_COLORKEY).
bool ParseTexture(const uint8_t *p, size_t n, TextureInfo &info, uint16_t *texels);

// ---- Geometry ---------------------------------------------------------------
struct GeometryView {
	int flags;                 // NgGeoFlags
	int posShift, uvShift;
	int numMeshes, numVerts, totalTris;
	const uint8_t  *meshes;    // numMeshes NgMesh records (use Mesh())
	const int16_t  *bounds;    // 4 per mesh (centre xyz, radius as uint16; pos units), or null
	const int8_t   *cones;     // 4 per mesh (axis xyz * 127, cos of half angle * 127), or null
	const int16_t  *pos;       // 3 per vertex
	const int16_t  *uv;        // 2 per vertex, or null
	const uint8_t  *light;     // or null
	const int8_t   *normals;   // 3 per vertex, or null
	const uint8_t  *bones, *weights;   // 4 per vertex, or null
	const uint16_t *idx;       // 3 per triangle, mesh-local
	NgMesh Mesh(int i) const;
	int FirstTri(int i) const; // triangle offset of mesh i in idx
};
// p/n: a NATIVE DATA (0x510) payload, 2-byte aligned in memory. Zero copy:
// the view points into p.
bool ParseGeometry(const uint8_t *p, size_t n, GeometryView &g);

} // namespace ng
