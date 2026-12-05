/* city.h - procedural benchmark city. Z-up world, integer units. */
#ifndef GTA3_BENCH_CITY_H
#define GTA3_BENCH_CITY_H

#define CITY_GRID      20                       /* 20 x 20 blocks */
#define CITY_MAX_BLD   (CITY_GRID * CITY_GRID)  /* 400 buildings */
#define CITY_SPACING   40                       /* units between block centres */
#define CITY_VERTS_PER 20                       /* 5 faces x 4 corners (no floor) */
#define CITY_IDX_PER   30                       /* 5 faces x 2 triangles */
#define CITY_TRIS_PER  10
#define CITY_NVERTS    (CITY_MAX_BLD * CITY_VERTS_PER + 4)   /* + ground quad */
#define CITY_GROUND_V  (CITY_MAX_BLD * CITY_VERTS_PER)      /* first ground vertex */
#define CITY_GROUND_I  (CITY_MAX_BLD * CITY_IDX_PER)        /* first ground index */

extern short          city_pos[CITY_NVERTS * 3];   /* x, y, z */
extern short          city_uv[CITY_NVERTS * 2];    /* texture repeats (1 = whole texture) */
extern unsigned short city_idx[CITY_MAX_BLD * CITY_IDX_PER + 6];  /* nearest-to-centre buildings first, ground last */

void city_build(void);
void city_texture444(unsigned short *dst);   /* 64x64 0x0RGB 12-bit (NRenderer, EColor4K) */

#endif
