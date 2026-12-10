// ngasset.h - N-Gage native asset formats (written by tools/ngage/bake, read by
// the RW_NGAGE librw backend). Integer data only: no IEEE floats reach the device.
//
// Files keep their RenderWare chunk containers (TXD, DFF, IMG/DIR), so the
// engine's loaders work unchanged; only the native payloads are N-Gage-specific.
#pragma once
#include <stdint.h>

#define NG_PLATFORM 14          // rw::PLATFORM_NGAGE (13 is PLATFORM_DC)

// ---- Textures ------------------------------------------------------------
// TEXTURENATIVE chunk -> STRUCT payload:
//   uint32 platform (NG_PLATFORM)
//   uint32 filterAddressing (as RW)
//   char   name[32], mask[32]
//   NgTexHeader
//   palette: uint16 colour[numColors]       (NG_TEX_PAL4 / NG_TEX_PAL8)
//   texels:  PAL4: 2 per byte, low nibble first; PAL8: 1 byte each;
//            RAW16: uint16 each. Row-major, width = 1 << log2w.
// Colours are 12-bit 0x0RGB, the CNRenderer EColor4K texel format.
enum NgTexFormat { NG_TEX_PAL4 = 0, NG_TEX_PAL8 = 1, NG_TEX_RAW16 = 2 };
enum NgTexFlags {
	NG_TEXF_COLORKEY    = 0x01,  // texels equal to NG_COLORKEY are transparent (ETextureColorKey)
	NG_TEXF_TRANSLUCENT = 0x02,  // source had partial alpha: draw with a fixed blend
};
// Transparent texel value. Opaque source colours that would quantise to it are
// moved to NG_COLORKEY_SUBST. (To be confirmed on the device: which texel value
// ETextureColorKey treats as transparent.)
#define NG_COLORKEY        0x0000
#define NG_COLORKEY_SUBST  0x0001

struct NgTexHeader {
	uint8_t  log2w, log2h;
	uint8_t  format;     // NgTexFormat
	uint8_t  flags;      // NgTexFlags
	uint16_t numColors;  // palette entries (0 for RAW16)
	uint16_t reserved;
};

// ---- Geometry ------------------------------------------------------------
// DFFs keep their RenderWare structure. Every IEEE float field the device
// reads raw (frame matrices, surface properties, bounding spheres, skin
// matrices) is rewritten in place as the Q16.16 bit pattern of the same value,
// so librw's raw 32-bit reads produce correct Reals.
// Geometry STRUCT: NATIVE flag set (0x01000000), no vertex/triangle data;
// morph targets keep only the bounding sphere (hasVertices = hasNormals = 0).
// BIN MESH extension: header-only (no indices), one entry per NgMesh below.
// NATIVE DATA extension (ID 0x510) payload:
//   NgGeoHeader
//   NgMesh mesh[numMeshes]
//   int16  bounds[4 * numMeshes]  if NG_GEO_BOUNDS: per mesh a sphere round its
//                                 vertices, centre x y z in pos units (as pos)
//                                 and radius in pos units read as uint16
//   int8   cones[4 * numMeshes]   if NG_GEO_CONES (only with NG_GEO_BOUNDS): per
//                                 mesh a cone holding every triangle's normal
//                                 (the cross product of its edges, so it points
//                                 out of the front face): axis x y z * 127, and
//                                 the cosine of its half angle * 127, rounded
//                                 down (<= 0: no cone, the mesh is never skipped)
//   int16  pos[3 * numVerts]      value = pos / 2^-posShift  (x = pos * 2^-posShift)
//   int16  uv[2 * numVerts]       if NG_GEO_TEXTURED; u = uv * 2^-uvShift
//   uint8  light[numVerts]        if NG_GEO_PRELIT: luminance of the prelit colour
//   int8   normal[3 * numVerts]   if NG_GEO_NORMALS: unit normal * 127
//   uint8  bones[4 * numVerts], weights[4 * numVerts]   if NG_GEO_SKIN (weights sum to 255)
//   uint16 idx[3 * totalTris]     triangle lists, per mesh, indices local to the mesh
// Streams start on 2-byte boundaries. Each mesh is a contiguous vertex range
// (vertices shared between materials are duplicated) of at most
// NG_MESH_MAX_VERTS vertices, so the renderer sees mesh-local arrays.
// Large static geometry is split into spatial chunks (one mesh per material
// and chunk) with a sphere each, so the renderer skips the ones off screen
// before transforming their vertices. Chunks are also split by the way their
// triangles face, and each gets a normal cone, so the renderer skips whole
// meshes that face away from the camera (NG_GEO_CONES).
// Triangles are in the source winding (RenderWare: counter-clockwise front
// faces, i.e. GeometryPipeline::m_frontClockwise = false).
#define NG_GEO_VERSION     1
#define NG_MESH_MAX_VERTS  1024
enum NgGeoFlags {
	NG_GEO_TEXTURED = 0x01,
	NG_GEO_PRELIT   = 0x02,
	NG_GEO_NORMALS  = 0x04,
	NG_GEO_SKIN     = 0x08,
	NG_GEO_BOUNDS   = 0x10,
	NG_GEO_CONES    = 0x20,
};
struct NgGeoHeader {
	uint32_t platform;     // NG_PLATFORM
	uint16_t version;      // NG_GEO_VERSION
	uint16_t flags;        // NgGeoFlags
	int8_t   posShift;     // fractional bits of pos (x = pos >> posShift in Q16.16 terms)
	int8_t   uvShift;      // fractional bits of uv
	uint16_t numMeshes;
	uint16_t numVerts;
	uint16_t reserved;
	uint32_t totalTris;
};
struct NgMesh {
	uint16_t matIndex;     // into the geometry's material list
	uint16_t firstVert;
	uint16_t numVerts;
	uint16_t numTris;
};

// SKIN extension of a native geometry (read by ngage::readNativeSkin):
//   uint8 numBones, numUsedBones, numWeights, 0     (as the RW header)
//   uint8 usedBones[numUsedBones]                   (only if numUsedBones != 0)
//   int32 inverseMatrices[numBones][16]              Q16.16
// Per-vertex bone indices and weights are in the native data (NG_GEO_SKIN).

// ---- Audio ---------------------------------------------------------------
// Everything is IMA ADPCM, mono, WAV block layout (src/ngage/audio/ima_adpcm.h),
// 256-byte blocks (505 samples), at min(source rate, 8000 Hz).
//
// audio/sfx.sdt: NgSfxHeader, then NgSfxEntry[count] in the PC sfx.SDT order
//                (same sample numbering as the engine's sound list)
// audio/sfx.raw: the blocks; every sound starts at its own block boundary
// audio/<NAME>.wav: streams (radio, police scanner, cutscene/mission audio) as
//                standard WAVE_FORMAT_IMA_ADPCM files, same base names as on PC
#define NG_SFX_MAGIC   0x5846534Eu   // "NSFX"
#define NG_SFX_VERSION 1
#define NG_SFX_BLOCK   256

struct NgSfxHeader {
	uint32_t magic;
	uint16_t version, blockBytes;
	uint32_t count;
};

struct NgSfxEntry {
	uint32_t offset;       // into sfx.raw, bytes
	uint32_t bytes;        // ADPCM bytes (last block may be short)
	uint32_t rate;         // Hz, <= 8000
	uint32_t numSamples;
	int32_t  loopStart;    // samples (0 = whole sound)
	int32_t  loopEnd;      // samples, -1 = end of sound
};
