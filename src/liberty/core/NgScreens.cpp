// NgScreens.cpp - full-screen images drawn pixel for pixel (NgScreens.h).
#include "common.h"

#ifdef GTA_NGAGE
#include <stdlib.h>
#include <string.h>
#include "FileMgr.h"
#include "Sprite2d.h"
#include "NgScreens.h"

extern "C" uint16 *ngage_text_target(int *width, int *height, int *stride);	// rwngage.cpp

namespace {

// three images: the menu cross-fade draws two backgrounds, plus its logo
enum { kNameLen = 24, kSlots = 3, kBindings = 24, kMissing = 24, kMaxColours = 256 };
enum { kFlagTransparent0 = 1 };	// header flags: palette index 0 is not drawn

struct Image
{
	char name[kNameLen];
	int w, h, colours;
	bool transparent0;        // index 0 is see-through (logos)
	uint16 palette[kMaxColours];
	uint8 *pixels;            // w * h palette indices, malloc'd
	uint32 lastUse;
};
Image slots[kSlots];
uint32 useClock;

struct Binding { const CSprite2d *sprite; char name[kNameLen]; };
Binding bindings[kBindings];

char missing[kMissing][kNameLen];
int missingNext;

void
CopyName(char *dst, const char *src)
{
	int i = 0;
	for(; src[i] && i < kNameLen - 1; i++)
		dst[i] = (char)(src[i] >= 'A' && src[i] <= 'Z' ? src[i] - 'A' + 'a' : src[i]);
	dst[i] = '\0';
}

bool
SameName(const char *a, const char *b)
{
	char n[kNameLen];
	CopyName(n, b);
	return strcmp(a, n) == 0;
}

void
Free(Image &img)
{
	free(img.pixels);
	img.pixels = nil;
	img.name[0] = '\0';
}

// Opens screens\NAME.ngs; 0 if there is none.
int
Open(const char *name)
{
	char file[kNameLen + 8];
	CopyName(file, name);
	strcat(file, ".ngs");
	CFileMgr::SetDir("SCREENS\\");
	int fd = CFileMgr::OpenFile(file, "rb");
	CFileMgr::SetDir("");
	return fd;
}

uint16
Get16(const uint8 *p)
{
	return (uint16)(p[0] | p[1] << 8);
}

// Reads screens\NAME.ngs into a slot (the least recently drawn one).
Image *
Load(const char *name)
{
	int fd = Open(name);
	if(fd == 0) return nil;
	uint8 head[12];
	Image *img = nil;
	if(CFileMgr::Read(fd, (const char *)head, 12) == 12 && memcmp(head, "NGS1", 4) == 0){
		int w = Get16(head + 4), h = Get16(head + 6), n = Get16(head + 8), flags = Get16(head + 10);
		if(w > 0 && h > 0 && w <= 512 && h <= 512 && n > 0 && n <= kMaxColours){
			Image *slot = &slots[0];
			for(int i = 1; i < kSlots; i++)
				if(slots[i].lastUse < slot->lastUse) slot = &slots[i];
			Free(*slot);
			uint8 pal[2 * kMaxColours];
			uint8 *pixels = (uint8 *)malloc(w * h);
			if(pixels && CFileMgr::Read(fd, (const char *)pal, 2 * n) == (size_t)(2 * n) &&
			   CFileMgr::Read(fd, (const char *)pixels, w * h) == (size_t)(w * h)){
				for(int i = 0; i < n; i++) slot->palette[i] = Get16(pal + 2 * i) & 0x0FFF;
				for(int i = n; i < kMaxColours; i++) slot->palette[i] = 0;
				slot->pixels = pixels;
				slot->w = w;
				slot->h = h;
				slot->colours = n;
				slot->transparent0 = (flags & kFlagTransparent0) != 0;
				CopyName(slot->name, name);
				img = slot;
			}else
				free(pixels);   // no room or a short file: the texture is drawn instead
		}
	}
	CFileMgr::CloseFile(fd);
	return img;
}

Image *
Find(const char *name)
{
	for(int i = 0; i < kSlots; i++)
		if(slots[i].pixels && SameName(slots[i].name, name)){
			slots[i].lastUse = ++useClock;
			return &slots[i];
		}
	Image *img = Load(name);
	if(img) img->lastUse = ++useClock;
	return img;
}

// Copies the image into the back buffer with its centre at (cx, cy), at its
// own size. The tint scales the palette (cheap: 256 entries, not 36,608
// pixels); a half-transparent draw mixes 50/50 with what is there, like the
// blended text boxes (Font.cpp). With transparent0, index 0 is skipped.
bool
Blit(Image &img, const CRGBA &col, int cx, int cy)
{
	if(col.a < 64) return true;     // (nearly) invisible: nothing to draw
	int w, h, stride;
	uint16 *fb = ngage_text_target(&w, &h, &stride);
	if(fb == nil) return false;
	uint16 pal[kMaxColours];
	bool tinted = col.r != 255 || col.g != 255 || col.b != 255;
	for(int i = 0; i < img.colours; i++){
		uint16 c = img.palette[i];
		if(tinted)
			c = (uint16)(((c >> 8 & 15) * col.r / 255) << 8 | ((c >> 4 & 15) * col.g / 255) << 4 | (c & 15) * col.b / 255);
		pal[i] = col.a < 192 ? (uint16)((c & 0xEEE) >> 1) : c;
	}
	for(int i = img.colours; i < kMaxColours; i++) pal[i] = 0;
	int x0 = cx - img.w / 2, y0 = cy - img.h / 2;
	int sx = x0 < 0 ? -x0 : 0, sy = y0 < 0 ? -y0 : 0;
	int cw = img.w - sx, ch = img.h - sy;
	if(x0 + sx + cw > w) cw = w - x0 - sx;
	if(y0 + sy + ch > h) ch = h - y0 - sy;
	for(int y = 0; y < ch; y++){
		const uint8 *src = img.pixels + (sy + y) * img.w + sx;
		uint16 *dst = fb + (y0 + sy + y) * stride + x0 + sx;
		if(img.transparent0){
			if(col.a < 192){
				for(int x = 0; x < cw; x++) if(src[x]) dst[x] = (uint16)(((dst[x] & 0xEEE) >> 1) + pal[src[x]]);
			}else
				for(int x = 0; x < cw; x++) if(src[x]) dst[x] = pal[src[x]];
		}else if(col.a < 192)
			for(int x = 0; x < cw; x++) dst[x] = (uint16)(((dst[x] & 0xEEE) >> 1) + pal[src[x]]);
		else
			for(int x = 0; x < cw; x++) dst[x] = pal[src[x]];
	}
	return true;
}

Binding *
FindBinding(const CSprite2d *sprite)
{
	for(int i = 0; i < kBindings; i++)
		if(bindings[i].sprite == sprite) return &bindings[i];
	return nil;
}

}	// namespace

bool
NgScreenAvailable(const char *name)
{
	if(name == nil || name[0] == '\0') return false;
	for(int i = 0; i < kSlots; i++)
		if(slots[i].pixels && SameName(slots[i].name, name)) return true;
	for(int i = 0; i < kMissing; i++)
		if(missing[i][0] && SameName(missing[i], name)) return false;
	int fd = Open(name);
	if(fd == 0){
		CopyName(missing[missingNext], name);
		missingNext = (missingNext + 1) % kMissing;
		return false;
	}
	CFileMgr::CloseFile(fd);
	return true;
}

void
NgScreenFreeUnbound(void)
{
	for(int i = 0; i < kSlots; i++){
		if(slots[i].pixels == nil) continue;
		bool used = false;
		for(int b = 0; b < kBindings; b++)
			if(bindings[b].sprite && strcmp(bindings[b].name, slots[i].name) == 0) used = true;
		if(!used) Free(slots[i]);
	}
}

void
NgScreenBind(const CSprite2d *sprite, const char *name)
{
	Binding *b = FindBinding(sprite);
	if(name == nil){
		if(b){
			b->sprite = nil;
			NgScreenFreeUnbound();
		}
		return;
	}
	if(b == nil) b = FindBinding(nil);
	if(b == nil) return;            // table full: that sprite keeps its texture
	b->sprite = sprite;
	CopyName(b->name, name);
	NgScreenFreeUnbound();
}

const char *
NgScreenBoundName(const CSprite2d *sprite)
{
	Binding *b = sprite ? FindBinding(sprite) : nil;
	return b ? b->name : nil;
}

bool
NgScreenDrawSprite(const CSprite2d *sprite, const CRect &rect, const CRGBA &col)
{
	Binding *b = FindBinding(sprite);
	if(b == nil) return false;
	Real l = Min(rect.left, rect.right), r = Max(rect.left, rect.right);
	Real t = Min(rect.top, rect.bottom), bo = Max(rect.top, rect.bottom);
	bool fullScreen = l <= 1.0f && t <= 1.0f && r >= SCREEN_WIDTH - 1.0f && bo >= SCREEN_HEIGHT - 1.0f;
	Image *img = Find(b->name);
	if(img == nil) return false;
	int sw = (int)SCREEN_WIDTH, sh = (int)SCREEN_HEIGHT;
	if(img->w >= sw && img->h >= sh){
		// a screen-sized image (backgrounds, splashes) only replaces full-screen draws
		if(!fullScreen) return false;
		return Blit(*img, col, sw / 2, sh / 2);
	}
	// smaller (logos): at its own size, centred where the sprite would be drawn
	return Blit(*img, col, (int)((l + r) / 2), (int)((t + bo) / 2));
}

bool
NgScreenDraw(const char *name, const CRGBA &col)
{
	Image *img = Find(name);
	return img && Blit(*img, col, (int)SCREEN_WIDTH / 2, (int)SCREEN_HEIGHT / 2);
}

#endif
