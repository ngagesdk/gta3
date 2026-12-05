/* gta3nrbench - Nokia NRenderer benchmark for the GTA III port.
 *
 * NRenderer rasterises screen-space triangles only, so this
 * program does the transform, near-plane rejection, back-face culling and
 * projection itself in Q16.16 - the frame rate includes that CPU cost, as a
 * real engine would pay it. Logs to E:\gta3nr.txt (C:\ without a card).
 * No sleeping inside timed loops: on Symbian even User::After(0) waits for
 * the next 15.6 ms tick, which rounded the first results to 64/n fps.
 * About 40 seconds, exits by itself; C or right soft quits.
 */
#include <stdio.h>
#include <sys/time.h>
#include <sys/reent.h>
#include <ngage/fixed.h>
#include "ngage_window.h"
#include "nr_glue.h"
#include "city.h"

#define W 176
#define H 208
#define FOCAL 180            /* pixels: 104 / tan(30 deg), 60 deg vertical FOV like the GL bench */
#define NEAR_FX (4 << 16)
#define GROUND_TILES 10      /* ground as 10x10 tiles so near-plane rejection stays local */

static FILE *g_log;
static int g_running = 1, g_focus = 1;
static unsigned short g_tex[64 * 64];

/* per-vertex transform cache: stamp == frame means valid for this frame */
static int g_stamp[CITY_NVERTS];
static int g_sx[CITY_NVERTS], g_sy[CITY_NVERTS], g_ooz[CITY_NVERTS];
static nr_vertex g_out[(CITY_MAX_BLD * CITY_TRIS_PER) * 3];
static nr_vertex g_ground[GROUND_TILES * GROUND_TILES * 2 * 3];

/* camera: 18 deg down, centre 260 ahead and 70 below, yawing around the centre */
static ngage_fixed g_c, g_s;
static const ngage_fixed K_COS72 = NGAGE_FX(0.309017), K_SIN72 = NGAGE_FX(0.951057);

static void logline(const char *s) { if(g_log) { fputs(s, g_log); fflush(g_log); } }
static long long now_us(void) { struct timeval tv; gettimeofday(&tv, 0); return (long long)tv.tv_sec * 1000000LL + tv.tv_usec; }

/* world (integer units) -> screen. Returns 0 if behind the near plane. */
static int project(int x, int y, int z, int *sx, int *sy, int *ooz)
{
	ngage_fixed cx  = g_c * x - g_s * y;                       /* Q16.16 */
	ngage_fixed cy0 = g_s * x + g_c * y + (260 << 16);
	ngage_fixed cz0 = (z - 70) << 16;
	ngage_fixed cy  = ngage_fx_mul(K_COS72, cy0) + ngage_fx_mul(K_SIN72, cz0);
	ngage_fixed d   = ngage_fx_mul(K_SIN72, cy0) - ngage_fx_mul(K_COS72, cz0);
	ngage_fixed inv;
	if(d < NEAR_FX) return 0;
	inv = (ngage_fixed)(0xFFFFFFFFu / (unsigned)d);            /* 1/d, Q16.16 */
	*ooz = inv;
	*sx = W / 2 + ((ngage_fx_mul(cx, inv) * FOCAL) >> 16);
	*sy = H / 2 - ((ngage_fx_mul(cy, inv) * FOCAL) >> 16);
	return 1;
}

static int vert(int v, int frame)
{
	if(g_stamp[v] != frame) {
		if(!project(city_pos[v * 3], city_pos[v * 3 + 1], city_pos[v * 3 + 2], &g_sx[v], &g_sy[v], &g_ooz[v]))
			g_ooz[v] = 0;
		g_stamp[v] = frame;
	}
	return g_ooz[v] != 0;
}

static int visible(int x0, int y0, int x1, int y1, int x2, int y2)
{
	/* front faces are counter-clockwise on screen (y down) -> negative area */
	int area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
	if(area >= 0) return 0;
	if(x0 < 0 && x1 < 0 && x2 < 0) return 0;
	if(x0 >= W && x1 >= W && x2 >= W) return 0;
	if(y0 < 0 && y1 < 0 && y2 < 0) return 0;
	if(y0 >= H && y1 >= H && y2 >= H) return 0;
	/* guard band: NRenderer's own clipping is not documented */
	if(x0 < -1024 || x1 < -1024 || x2 < -1024 || x0 > 1200 || x1 > 1200 || x2 > 1200) return 0;
	if(y0 < -1024 || y1 < -1024 || y2 < -1024 || y0 > 1232 || y1 > 1232 || y2 > 1232) return 0;
	return 1;
}

static void put(nr_vertex *o, int v)
{
	o->x = g_sx[v]; o->y = g_sy[v]; o->ooz = g_ooz[v];
	o->u = city_uv[v * 2] << 16; o->v = city_uv[v * 2 + 1] << 16;
	o->light = 255;
}

/* buildings [0, count): returns triangles written to g_out */
static int build_tris(int buildings, int frame)
{
	int i, n = 0, nidx = buildings * CITY_IDX_PER;
	for(i = 0; i < nidx; i += 3) {
		int a = city_idx[i], b = city_idx[i + 1], c = city_idx[i + 2];
		if(!vert(a, frame) || !vert(b, frame) || !vert(c, frame)) continue;
		if(!visible(g_sx[a], g_sy[a], g_sx[b], g_sy[b], g_sx[c], g_sy[c])) continue;
		put(&g_out[n * 3], a); put(&g_out[n * 3 + 1], c); put(&g_out[n * 3 + 2], b);   /* NRenderer winding */
		n++;
	}
	return n;
}

/* ground: 10x10 tiles, 4 texture repeats each (40 across, as in the GL bench) */
static int build_ground(void)
{
	int half = CITY_GRID * CITY_SPACING / 2, step = 2 * half / GROUND_TILES;
	int tx, ty, n = 0;
	for(ty = 0; ty < GROUND_TILES; ty++)
		for(tx = 0; tx < GROUND_TILES; tx++) {
			int x0 = -half + tx * step, y0 = -half + ty * step, x1 = x0 + step, y1 = y0 + step;
			int px[4], py[4], pz[4], u[4], v[4], k, ok = 1;
			int wx[4] = { x0, x1, x1, x0 }, wy[4] = { y0, y0, y1, y1 };
			for(k = 0; k < 4; k++) {
				ok &= project(wx[k], wy[k], 0, &px[k], &py[k], &pz[k]);
				u[k] = (k == 1 || k == 2) ? 4 << 16 : 0;
				v[k] = (k >= 2) ? 4 << 16 : 0;
			}
			if(!ok) continue;
			{
				static const int tri[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
				int t;
				for(t = 0; t < 2; t++) {
					int a = tri[t][0], b = tri[t][1], c = tri[t][2];
					if(!visible(px[a], py[a], px[b], py[b], px[c], py[c])) continue;
					for(k = 0; k < 3; k++) {
						nr_vertex *o = &g_ground[n * 3 + k];
						int q = tri[t][k == 0 ? 0 : 3 - k];        /* NRenderer winding: a, c, b */
						o->x = px[q]; o->y = py[q]; o->ooz = pz[q]; o->u = u[q]; o->v = v[q]; o->light = 255;
					}
					n++;
				}
			}
		}
	return n;
}

/* Draw one triangle and show it; each step is logged first, so a hang
 * leaves the last completed step as the final line of the log. */
static void probe(const char *name, int x0, int y0, int x1, int y1, int x2, int y2)
{
	static nr_vertex t[3];
	char line[96];
	int xs[3] = { x0, x1, x2 }, ys[3] = { y0, y1, y2 }, k;
	for(k = 0; k < 3; k++) {
		t[k].x = xs[k]; t[k].y = ys[k]; t[k].ooz = 1 << 12;
		t[k].u = k == 1 ? 1 << 16 : 0; t[k].v = k == 2 ? 1 << 16 : 0; t[k].light = 255;
	}
	sprintf(line, "probe %s: begin\n", name); logline(line);
	nr_begin(0x203040);
	nr_set_states(NR_COLOR_WRITE | NR_DOUBLE_SIDE | NR_TEXTURE);
	sprintf(line, "probe %s: draw\n", name); logline(line);
	nr_draw(t, 1);
	sprintf(line, "probe %s: present (%u pixels)\n", name, nr_pixels()); logline(line);
	nr_present();
	sprintf(line, "probe %s: ok\n", name); logline(line);
}

/* Which render states actually draw the buildings? 100 buildings, camera at
 * yaw 0, every combination of mode x depth x winding x NRenderer culling;
 * logs how many pixels changed from the clear colour. No ground. */
static void diag_states(void)
{
	static nr_vertex rev[(CITY_MAX_BLD * CITY_TRIS_PER) * 3];
	static const char *mname[3] = { "flat", "tex", "persp" };
	static const unsigned mbits[3] = { 0, NR_TEXTURE, NR_TEXTURE | NR_PERSPECTIVE };
	char line[128];
	int n, i, m, depth, wind, dbl;
	g_c = ngage_fx_cos(0); g_s = ngage_fx_sin(0);
	n = build_tris(100, 1000000);
	for(i = 0; i < n; i++) { rev[i * 3] = g_out[i * 3]; rev[i * 3 + 1] = g_out[i * 3 + 2]; rev[i * 3 + 2] = g_out[i * 3 + 1]; }
	sprintf(line, "-- state diagnosis: %d building triangles, changed pixels of %d\n", n, W * H);
	logline(line);
	logline("   mode   depth  winding   ourcull-only/nrcull-too   (normal = as now emitted)\n");
	for(m = 0; m < 3; m++)
		for(depth = 0; depth < 2; depth++)
			for(wind = 0; wind < 2; wind++) {
				int px[2];
				for(dbl = 0; dbl < 2; dbl++) {
					unsigned ref, st = NR_COLOR_WRITE | mbits[m];
					if(dbl == 0) st |= NR_DOUBLE_SIDE;                  /* 0: NRenderer draws both sides */
					if(depth) st |= NR_DEPTH_ENABLE | NR_DEPTH_WRITE;
					nr_begin(0x5A80B3);
					ref = nr_peek(0);
					nr_set_states(st);
					nr_draw(wind ? rev : g_out, n);
					px[dbl] = nr_count_diff(ref);
				}
				sprintf(line, "   %-5s  %-5s  %-8s  %6d / %6d\n", mname[m], depth ? "on" : "off", wind ? "reversed" : "normal", px[0], px[1]);
				logline(line);
			}
	/* untextured + depth drew nothing in every combination: try the extra states */
	{
		static const char *xname[3] = { "flat+depth+smooth", "flat+depth+light", "flat+depth+both" };
		static const unsigned xbits[3] = { NR_SMOOTH, NR_LIGHTING, NR_SMOOTH | NR_LIGHTING };
		int x;
		for(x = 0; x < 3; x++) {
			unsigned ref;
			nr_begin(0x5A80B3);
			ref = nr_peek(0);
			nr_set_states(NR_COLOR_WRITE | NR_DOUBLE_SIDE | NR_DEPTH_ENABLE | NR_DEPTH_WRITE | xbits[x]);
			nr_draw(g_out, n);
			sprintf(line, "   %-18s       %6d\n", xname[x], nr_count_diff(ref));
			logline(line);
		}
	}
	nr_present();
}

/* Texture features the asset format depends on (logged to gta3nr.txt):
 *  - which texel value ETextureColorKey treats as transparent
 *  - whether SetTextureCLUT turns 8-bit index textures into palette lookups
 *  - constant alpha blending (SetBlendFunc) and blending + colour key together
 * Each test draws a full-screen textured quad over a cleared background. */
static unsigned short g_tex16[64];
static unsigned char  g_tex8[128];     /* 8-bit indices; also readable as 16-bit words */
static unsigned short g_clut[256];

static void fullscreen_quad(void)
{
	static nr_vertex q[6];
	static const int px[4] = { 0, 1, 1, 0 }, py[4] = { 0, 0, 1, 1 };
	static const int tri[6] = { 0, 1, 2, 0, 2, 3 };     /* clockwise on screen (y down) */
	int k;
	for(k = 0; k < 6; k++) {
		int c = tri[k];
		q[k].x = px[c] ? W - 1 : 0; q[k].y = py[c] ? H - 1 : 0; q[k].ooz = 1 << 12;
		q[k].u = px[c] << 16; q[k].v = py[c] << 16; q[k].light = 255;
	}
	nr_draw(q, 2);
}

static void diag_texfeatures(void)
{
	static const unsigned keys[4] = { 0x0000, 0x0F0F, 0x0FFF, 0xF000 };
	char line[128];
	unsigned bg, red;
	int i, k, n;
	logline("-- texture features: colour key, CLUT, blending\n");

	/* reference colours as the back buffer stores them */
	nr_begin(0x0000FF); nr_present(); bg = nr_peek(W * (H / 2) + W / 2);
	for(i = 0; i < 64; i++) g_tex16[i] = 0x0F00;
	nr_set_texture(g_tex16, 3, 3);
	nr_begin(0x0000FF); nr_set_states(NR_COLOR_WRITE | NR_DOUBLE_SIDE | NR_TEXTURE); fullscreen_quad();
	red = nr_peek(W * (H / 2) + W / 2);
	sprintf(line, "   back buffer: blue clear = 0x%04x, red texel 0x0F00 drawn = 0x%04x\n", bg, red); logline(line);

	/* colour key: left half of the texture = candidate key value, right half red */
	for(k = 0; k < 4; k++) {
		for(i = 0; i < 64; i++) g_tex16[i] = (i & 7) < 4 ? keys[k] : 0x0F00;
		nr_set_texture(g_tex16, 3, 3);
		nr_begin(0x0000FF);
		nr_set_states(NR_COLOR_WRITE | NR_DOUBLE_SIDE | NR_TEXTURE | NR_COLORKEY);
		fullscreen_quad();
		n = nr_count_diff(bg);
		sprintf(line, "   colour key, texel 0x%04x on left half: changed %6d of %d (half = keyed)  left pixel 0x%04x\n",
			keys[k], n, W * H, nr_peek(W * (H / 2) + W / 8));
		logline(line);
	}

	/* CLUT: every index byte 5; palette[5] = red. As 16-bit words the texels read 0x0505. */
	for(i = 0; i < 256; i++) g_clut[i] = 0x00F0;
	g_clut[5] = 0x0F00;
	for(i = 0; i < 128; i++) g_tex8[i] = 5;
	nr_set_clut(g_clut);
	nr_set_texture(g_tex8, 3, 3);
	nr_begin(0x0000FF);
	nr_set_states(NR_COLOR_WRITE | NR_DOUBLE_SIDE | NR_TEXTURE);
	fullscreen_quad();
	sprintf(line, "   CLUT: centre pixel 0x%04x (red 0x%04x = palette lookup works; other = raw 16-bit texels)\n",
		nr_peek(W * (H / 2) + W / 2), red);
	logline(line);
	nr_set_clut(0);

	/* constant blending: red over blue at 50/50, then with the colour key as well */
	for(i = 0; i < 64; i++) g_tex16[i] = 0x0F00;
	nr_set_texture(g_tex16, 3, 3);
	nr_begin(0x0000FF);
	nr_set_blend(128, 128);
	nr_set_states(NR_COLOR_WRITE | NR_DOUBLE_SIDE | NR_TEXTURE | NR_ALPHA_BLEND);
	fullscreen_quad();
	sprintf(line, "   blend 50/50 red over blue: centre 0x%04x\n", nr_peek(W * (H / 2) + W / 2)); logline(line);
	for(i = 0; i < 64; i++) g_tex16[i] = (i & 7) < 4 ? 0x0000 : 0x0F00;
	nr_set_texture(g_tex16, 3, 3);
	nr_begin(0x0000FF);
	nr_set_states(NR_COLOR_WRITE | NR_DOUBLE_SIDE | NR_TEXTURE | NR_ALPHA_BLEND | NR_COLORKEY);
	fullscreen_quad();
	sprintf(line, "   blend + key 0x0000: left 0x%04x  right 0x%04x\n",
		nr_peek(W * (H / 2) + W / 8), nr_peek(W * (H / 2) + W * 7 / 8));
	logline(line);
	nr_set_blend(256, 0);
	nr_present();

	nr_set_texture(g_tex, 6, 6);   /* back to the city texture */
}

static void pump_events(void)
{
	ngage_event ev;
	while(ngage_window_poll(&ev)) {
		if(ev.type == NGAGE_EVENT_KEY_DOWN && (ev.key == NGAGE_KEY_CLEAR || ev.key == NGAGE_KEY_SOFTRIGHT)) g_running = 0;
		else if(ev.type == NGAGE_EVENT_FOCUS_LOST) g_focus = 0;
		else if(ev.type == NGAGE_EVENT_FOCUS_GAINED) g_focus = 1;
	}
}

enum { MODE_FLAT, MODE_TEX_FAST, MODE_TEX_NICE, MODE_COUNT };
static const char *k_mode_name[MODE_COUNT] = { "flat ", "tex/fast", "tex/nice" };
static unsigned mode_states(int mode)
{
	unsigned base = NR_COLOR_WRITE | NR_DOUBLE_SIDE;          /* culling is done above */
	if(mode == MODE_FLAT) return base;
	if(mode == MODE_TEX_FAST) return base | NR_TEXTURE;
	return base | NR_TEXTURE | NR_PERSPECTIVE;
}

static void run_city(int buildings, int mode)
{
	char line[256];
	long long t0 = 0, t1 = 0, ta, tb, tc, td, t_xf = 0, t_ras = 0, t_pre = 0;
	int frames = 0, warm = 8;
	long long tris_sum = 0, pix_sum = 0;
	ngage_fixed yaw = 0;
	static int frame_id = 0;
	nr_set_color(0x8C8C99);
	while(g_running) {
		int ng, nb;
		pump_events();
		if(!g_focus) { ngage_window_yield(100000); warm = 8; frames = 0; t_xf = t_ras = t_pre = 0; tris_sum = pix_sum = 0; continue; }
		g_c = ngage_fx_cos(yaw); g_s = ngage_fx_sin(yaw);
		yaw += NGAGE_FX(0.0261799);                            /* 1.5 degrees */
		ta = now_us();
		ng = build_ground();
		nb = build_tris(buildings, ++frame_id);
		tb = now_us();
		if(frame_id == 1) { sprintf(line, "first frame: %d ground + %d building tris, drawing ground\n", ng, nb); logline(line); }
		nr_begin(0x5A80B3);
		nr_set_states(mode_states(mode));                      /* ground: no depth test/write */
		nr_draw(g_ground, ng);
		if(frame_id == 1) logline("first frame: drawing buildings\n");
		nr_set_states(mode_states(mode) | NR_DEPTH_ENABLE | NR_DEPTH_WRITE);
		nr_draw(g_out, nb);
		tc = now_us();
		pix_sum += nr_pixels();
		if(frames == 0 && warm == 8) {             /* first frame of every run: is this mode drawing what we think? */
			sprintf(line, "   [%3d bld %-8s first frame checksum %08x]\n", buildings, k_mode_name[mode], nr_checksum());
			logline(line);
		}
		if(frame_id == 1) logline("first frame: present\n");
		nr_present();
		if(frame_id == 1) logline("first frame: ok\n");
		td = now_us();
		if(warm > 0) { if(--warm == 0) t0 = now_us(); t_xf = t_ras = t_pre = 0; tris_sum = pix_sum = 0; continue; }
		frames++;
		t_xf += tb - ta; t_ras += tc - tb; t_pre += td - tc;
		tris_sum += ng + nb;
		t1 = td;
		if(t1 - t0 >= 2000000) break;
	}
	ngage_window_yield(1000);   /* outside the timed loop: a Symbian sleep always lasts until the next 15.6 ms tick */
	if(frames > 0 && t1 > t0) {
		long long us = t1 - t0;
		long fps10 = (long)((long long)frames * 10000000LL / us);
		long sub = buildings * CITY_TRIS_PER + 2;
		/* time split is approximate: each part is timed with a 15.6 ms clock */
		char pix[24];
		if(pix_sum) sprintf(pix, "%ld", (long)(pix_sum / frames / 1000)); else sprintf(pix, "n/a");
		sprintf(line, "%3d bld %5ld tris  %-8s  %3ld.%ld fps  %4ld ms/f  drawn %4ld  kpix/f %3s  ~xf %ld%% ras %ld%% blit %ld%%\n",
		        buildings, sub, k_mode_name[mode], fps10 / 10, fps10 % 10, (long)(us / 1000 / frames),
		        (long)(tris_sum / frames), pix,
		        (long)(t_xf * 100 / us), (long)(t_ras * 100 / us), (long)(t_pre * 100 / us));
		logline(line);
	}
}

/* two screen-covering triangles per layer, textured, no depth */
static void run_fill(int layers)
{
	static nr_vertex quad[6];
	char line[128];
	long long t0 = 0, t1 = 0;
	int frames = 0, warm = 8, l;
	static const int qx[4] = { 0, W, W, 0 }, qy[4] = { 0, 0, H, H };
	static const int tri[6] = { 0, 1, 2, 0, 2, 3 };       /* clockwise on screen: NRenderer front faces */
	for(l = 0; l < 6; l++) {
		int q = tri[l];
		quad[l].x = qx[q]; quad[l].y = qy[q]; quad[l].ooz = 1 << 12;
		quad[l].u = (q == 1 || q == 2) ? 3 << 16 : 0; quad[l].v = q >= 2 ? 4 << 16 : 0; quad[l].light = 255;
	}
	while(g_running) {
		pump_events();
		if(!g_focus) { ngage_window_yield(100000); warm = 8; frames = 0; continue; }
		nr_begin(0x000000);
		nr_set_states(NR_COLOR_WRITE | NR_DOUBLE_SIDE | NR_TEXTURE);
		for(l = 0; l < layers; l++) nr_draw(quad, 2);
		nr_present();
		if(warm > 0) { if(--warm == 0) t0 = now_us(); continue; }
		frames++;
		t1 = now_us();
		if(t1 - t0 >= 2000000) break;
	}
	ngage_window_yield(1000);   /* outside the timed loop: a Symbian sleep always lasts until the next 15.6 ms tick */
	if(frames > 0 && t1 > t0) {
		long long us = t1 - t0;
		long fps10 = (long)((long long)frames * 10000000LL / us);
		long kpix = (long)((long long)frames * layers * W * H * 1000LL / us);
		sprintf(line, "fill x%d             tex/fast  %3ld.%ld fps  %4ld ms/f  %5ld kpix/s\n",
		        layers, fps10 / 10, fps10 % 10, (long)(us / 1000 / frames), kpix);
		logline(line);
	}
}

int main(int argc, char *argv[])
{
	static const int sizes[] = { 25, 50, 100, 200, 400 };
	ngage_window_info win;
	char line[128];
	int i, m, w = 0, h = 0, r;
	(void)argc; (void)argv;

	g_log = fopen("E:\\gta3nr.txt", "w");
	if(!g_log) g_log = fopen("C:\\gta3nr.txt", "w");
	logline("started\n");
	logline("step: window open\n");
	if(ngage_window_open(&win) != 0) { logline("window failed\n"); goto out; }
	logline("step: NRenderer create\n");
	r = nr_open(win.native_window, &w, &h);
	if(r != 0) { sprintf(line, "NRenderer init failed (%d)\n", r); logline(line); goto out_win; }
	sprintf(line, "gta3 NRenderer bench  back buffer %dx%d  display %d bpp\n", w, h, win.color_bits);
	logline(line);

	logline("step: build city + texture\n");
	city_build();
	city_texture444(g_tex);
	if(!nr_set_texture(g_tex, 6, 6)) logline("SetTexturePower2 failed\n");

	/* Probes: an on-screen triangle, then one crossing the screen edge.
	 * NRenderer's clipping behaviour is undocumented. */
	probe("inside", 20, 20, 150, 40, 40, 180);
	probe("edge", -60, 30, 120, -40, 90, 260);
	ngage_window_yield(500000);
	diag_states();
	diag_texfeatures();

	logline("-- city: buildings x mode (drawn = triangles after culling; xf = CPU transform/cull share)\n");
	for(i = 0; i < 5 && g_running; i++)
		for(m = 0; m < MODE_COUNT && g_running; m++)
			run_city(sizes[i], m);
	logline("-- fill rate: full-screen textured triangles, no depth\n");
	for(i = 1; i <= 4 && g_running; i *= 2) run_fill(i);
	logline(g_running ? "done\n" : "stopped by user\n");

	nr_close();
out_win:
	ngage_window_close();
out:
	if(g_log) fclose(g_log);
	CloseSTDLIB();
	return 0;
}
