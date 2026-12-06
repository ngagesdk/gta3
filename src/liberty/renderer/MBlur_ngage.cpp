// MBlur_ngage.cpp - CMBlur for the N-Gage: no motion blur or colour overlays
// (they need render-to-texture; CNRenderer draws straight to the screen).
// MBlur.cpp is the Dreamcast implementation.
#ifdef GTA_NGAGE
#include "common.h"
#include "MBlur.h"

bool CMBlur::ms_bJustInitialised;
bool CMBlur::ms_bScaledBlur;
uint8_t CMBlur::BlurOn;

RwBool CMBlur::MotionBlurOpen(RwCamera *cam) { BlurOn = false; return false; }
RwBool CMBlur::MotionBlurClose(void) { return true; }
void CMBlur::CreateImmediateModeData(RwCamera *cam, RwRect *rect) {}
void CMBlur::MotionBlurRender(RwCamera *cam, uint32 red, uint32 green, uint32 blue, uint32 blur, int32 type, uint32 bluralpha) {}
void CMBlur::OverlayRender(RwCamera *cam, RwRaster *raster, RwRGBA color, int32 type, int32 bluralpha) {}
#endif
