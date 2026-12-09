/* nr_glue.h - C interface to CNRenderer (Nokia's software rasteriser).
 * CNRenderer is a GCC2-ABI SDK class, so nr_glue.cpp is compiled with GCC2. */
#ifndef NR_GLUE_H
#define NR_GLUE_H
#ifdef __cplusplus
extern "C" {
#endif

/* CNRenderer::TRenderState bits (NRenderer.h) */
enum {
	NR_DEPTH_ENABLE = 0x0001, NR_DEPTH_WRITE = 0x0002, NR_COLOR_WRITE = 0x0004,
	NR_TEXTURE = 0x0010, NR_COLORKEY = 0x0020, NR_BILINEAR = 0x00C0,
	NR_PERSPECTIVE = 0x0100, NR_DOUBLE_SIDE = 0x0400, NR_LIGHTING = 0x1000, NR_SMOOTH = 0x2000,
	NR_DITHER = 0x4000, NR_ALPHA_BLEND = 0x8000
};

/* Front faces for NRenderer are CLOCKWISE on screen (y down): its culling
 * and the perspective path, which culls even with EDoubleSide, reject the
 * other order (found by the state diagnosis on the device).
 *
 * One screen-space vertex, the layout DrawTriangleList expects (6 words):
 * integer pixel x/y, 1/z in 16.16 for the depth buffer (larger = nearer),
 * u/v in 16.16 where 1.0 is the whole texture, white light 0..255. */
typedef struct { int x, y, ooz, u, v, light; } nr_vertex;

/* Optional, before nr_open: the window-server session (RWsSession*) and screen
 * device (CWsScreenDevice*) of an application that does not use CONE
 * (src/ngage/platform/ngshell_symbian.cpp). Without it CCoeEnv::Static() is used. */
void nr_set_display(void *ws_session, void *screen_device);
/* Optional: where nr_glue reports how the frame reaches the screen (direct
 * screen access on, stopped, unavailable). */
void nr_set_trace(void (*fn)(const char *line));
int  nr_open(void *native_window, int *width, int *height);  /* 0 = ok */
void nr_set_states(unsigned mask);       /* exactly these states on, all others off */
int  nr_set_texture(void *texels, int log2w, int log2h);
void nr_set_clut(void *clut);          /* SetTextureCLUT: palette for 8-bit textures (if supported) */
void nr_set_blend(unsigned src, unsigned dst);  /* SetBlendFunc: TBlendFactor values (EAlpha50 = 128) */
void nr_set_color(unsigned rgb);         /* 0xRRGGBB, untextured triangles */
void nr_begin(unsigned clear_rgb);       /* BeginScene + colour/depth clear */
void nr_draw(nr_vertex *tris, int count);
unsigned nr_pixels(void);                /* pixels written since nr_begin (0 in the release library) */
unsigned nr_checksum(void);
unsigned nr_peek(int index);             /* one back-buffer pixel (16-bit) */
void *nr_back_buffer(int *stride);       /* the 16-bit 0x0RGB back buffer and its stride in pixels */
int nr_count_diff(unsigned ref);         /* pixels whose value differs from ref */              /* hash of the back buffer, to tell render modes apart */
void nr_present(void);                   /* blit the back buffer to the window */
void nr_close(void);

#ifdef __cplusplus
}
#endif
#endif
