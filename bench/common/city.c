/* city.c - see city.h */
#include "city.h"

short          city_pos[CITY_NVERTS * 3];
short          city_uv[CITY_NVERTS * 2];
unsigned short city_idx[CITY_MAX_BLD * CITY_IDX_PER + 6];

static unsigned g_seed = 12345;
static unsigned rnd(void) { g_seed = g_seed * 1103515245u + 12345u; return (g_seed >> 16) & 0x7fff; }

static void quad_idx(unsigned short *idx, int base)
{
	idx[0] = (unsigned short)base; idx[1] = (unsigned short)(base + 1); idx[2] = (unsigned short)(base + 2);
	idx[3] = (unsigned short)base; idx[4] = (unsigned short)(base + 2); idx[5] = (unsigned short)(base + 3);
}

static void set_v(int v, int x, int y, int z, int u, int t)
{
	city_pos[v * 3] = (short)x; city_pos[v * 3 + 1] = (short)y; city_pos[v * 3 + 2] = (short)z;
	city_uv[v * 2] = (short)u;  city_uv[v * 2 + 1] = (short)t;
}

static int dist2(int b)
{
	int gx = b % CITY_GRID, gy = b / CITY_GRID;
	return (2 * gx - CITY_GRID + 1) * (2 * gx - CITY_GRID + 1) + (2 * gy - CITY_GRID + 1) * (2 * gy - CITY_GRID + 1);
}

/* Faces wind counter-clockwise seen from outside (OpenGL front faces). */
void city_build(void)
{
	static int order[CITY_MAX_BLD];
	int half = CITY_GRID * CITY_SPACING / 2;
	int gx, gy, i, j;
	g_seed = 12345;
	for(gy = 0; gy < CITY_GRID; gy++)
		for(gx = 0; gx < CITY_GRID; gx++) {
			int b = gy * CITY_GRID + gx, v = b * CITY_VERTS_PER;
			int x0 = gx * CITY_SPACING - half + 8, x1 = x0 + 24;
			int y0 = gy * CITY_SPACING - half + 8, y1 = y0 + 24;
			int h = 20 + (int)(rnd() % 60), ty = h / 10;
			set_v(v + 0, x0, y0, 0, 0, 0);  set_v(v + 1, x1, y0, 0, 2, 0);  set_v(v + 2, x1, y0, h, 2, ty);  set_v(v + 3, x0, y0, h, 0, ty);
			set_v(v + 4, x1, y0, 0, 0, 0);  set_v(v + 5, x1, y1, 0, 2, 0);  set_v(v + 6, x1, y1, h, 2, ty);  set_v(v + 7, x1, y0, h, 0, ty);
			set_v(v + 8, x1, y1, 0, 0, 0);  set_v(v + 9, x0, y1, 0, 2, 0);  set_v(v + 10, x0, y1, h, 2, ty); set_v(v + 11, x1, y1, h, 0, ty);
			set_v(v + 12, x0, y1, 0, 0, 0); set_v(v + 13, x0, y0, 0, 2, 0); set_v(v + 14, x0, y0, h, 2, ty); set_v(v + 15, x0, y1, h, 0, ty);
			set_v(v + 16, x0, y0, h, 0, 0); set_v(v + 17, x1, y0, h, 1, 0); set_v(v + 18, x1, y1, h, 1, 1); set_v(v + 19, x0, y1, h, 0, 1);
		}
	for(i = 0; i < CITY_MAX_BLD; i++) order[i] = i;
	for(i = 1; i < CITY_MAX_BLD; i++) {
		int k = order[i], dk = dist2(k);
		for(j = i - 1; j >= 0 && dist2(order[j]) > dk; j--) order[j + 1] = order[j];
		order[j + 1] = k;
	}
	for(i = 0; i < CITY_MAX_BLD; i++) {
		int f;
		for(f = 0; f < 5; f++) quad_idx(&city_idx[i * CITY_IDX_PER + f * 6], order[i] * CITY_VERTS_PER + f * 4);
	}
	set_v(CITY_GROUND_V + 0, -half, -half, 0, 0, 0);
	set_v(CITY_GROUND_V + 1,  half, -half, 0, 40, 0);
	set_v(CITY_GROUND_V + 2,  half,  half, 0, 40, 40);
	set_v(CITY_GROUND_V + 3, -half,  half, 0, 0, 40);
	quad_idx(&city_idx[CITY_GROUND_I], CITY_GROUND_V);
}

/* facade: grey wall with lit and dark windows; channels as 5/6/5 bit values */
static void texel(int x, int y, int *r, int *g, int *b)
{
	int win = (x % 32) > 6 && (x % 32) < 26 && y > 12 && y < 52;
	int lit = (x / 32) & 1;
	if(win) { *r = lit ? 30 : 6; *g = lit ? 58 : 14; *b = lit ? 16 : 12; }
	else    { *r = 14 + ((x ^ y) & 3); *g = 28 + ((x ^ y) & 3); *b = 14 + ((x ^ y) & 3); }
}

void city_texture444(unsigned short *dst)
{
	int x, y, r, g, b;
	for(y = 0; y < 64; y++)
		for(x = 0; x < 64; x++) {
			texel(x, y, &r, &g, &b);
			r >>= 1; g >>= 2; b >>= 1;                 /* 5/6/5 -> 4/4/4 */
			if(r == 0 && g == 0 && b == 0) b = 1;      /* keep pure black free for colour key */
			dst[y * 64 + x] = (unsigned short)((r << 8) | (g << 4) | b);
		}
}
