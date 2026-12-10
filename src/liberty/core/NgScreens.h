#pragma once
// NgScreens.h - full-screen images (boot splash, loading screens, island
// splashes, menu backgrounds) drawn pixel for pixel into the back buffer.
//
// tools/ngage/bake/bake_screens.py turns 176x208 PNGs into screens\NAME.ngs
// (a palette of up to 256 12-bit colours and one byte per pixel, ~37 KB).
// A sprite bound to a screen name draws that image instead of its texture
// when it is drawn over the whole screen (CSprite2d::Draw); without the
// file everything stays as it was (the TXD texture, stretched).
//
// At most two images are in memory at once, loaded when first drawn: the
// menu's cross-fade draws two backgrounds per frame.

class CSprite2d;
class CRect;
class CRGBA;

#ifdef GTA_NGAGE

// Is there a screens\NAME.ngs? (Missing names are remembered.)
bool NgScreenAvailable(const char *name);
// Draw `sprite` as screens\NAME.ngs from now on; nil unbinds (and frees
// images nothing is bound to any more).
void NgScreenBind(const CSprite2d *sprite, const char *name);
const char *NgScreenBoundName(const CSprite2d *sprite);
// For CSprite2d::Draw: true if the sprite is bound and the rect covers the
// screen (then it was drawn, tinted by col.rgb; col.a < 64 draws nothing,
// < 192 mixes it half and half with what is there).
bool NgScreenDrawSprite(const CSprite2d *sprite, const CRect &rect, const CRGBA &col);
// Draw an image by name over the whole screen (the boot splash).
bool NgScreenDraw(const char *name, const CRGBA &col);
// Free every image that is not bound.
void NgScreenFreeUnbound(void);

#endif
