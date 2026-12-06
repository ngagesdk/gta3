#pragma once

class CSprite
{
	static Real m_f2DNearScreenZ;
	static Real m_f2DFarScreenZ;
	static Real m_fRecipNearClipPlane;
	static int32 m_bFlushSpriteBufferSwitchZTest;
public:
	static Real CalcHorizonCoors(void);
	static bool CalcScreenCoors(const RwV3d &in, RwV3d *out, Real *outw, Real *outh, bool farclip);
	static void InitSpriteBuffer(void);
	static void InitSpriteBuffer2D(void);
	static void FlushSpriteBuffer(void);
	static void RenderOneXLUSprite(Real x, Real y, Real z, Real w, Real h, uint8 r, uint8 g, uint8 b, int16 intens, Real recipz, uint8 a);
	static void RenderOneXLUSprite_Rotate_Aspect(Real x, Real y, Real z, Real w, Real h, uint8 r, uint8 g, uint8 b, int16 intens, Real recipz, Real roll, uint8 a);
	static void RenderBufferedOneXLUSprite(Real x, Real y, Real z, Real w, Real h, uint8 r, uint8 g, uint8 b, int16 intens, Real recipz, uint8 a);
	static void RenderBufferedOneXLUSprite_Rotate_Dimension(Real x, Real y, Real z, Real w, Real h, uint8 r, uint8 g, uint8 b, int16 intens, Real recipz, Real roll, uint8 a);
	static void RenderBufferedOneXLUSprite_Rotate_Aspect(Real x, Real y, Real z, Real w, Real h, uint8 r, uint8 g, uint8 b, int16 intens, Real recipz, Real roll, uint8 a);
	// cx/y is the direction in which the colour changes
	static void RenderBufferedOneXLUSprite_Rotate_2Colours(Real x, Real y, Real z, Real w, Real h, uint8 r1, uint8 g1, uint8 b1, uint8 r2, uint8 g2, uint8 b2, Real cx, Real cy, Real recipz, Real rotation, uint8 a);
	static void Set6Vertices2D(RwIm2DVertex *verts, const CRect &r, const CRGBA &c0, const CRGBA &c1, const CRGBA &c2, const CRGBA &c3);
	static void Set6Vertices2D(RwIm2DVertex *verts, Real x1, Real y1, Real x2, Real y2, Real x3, Real y3, Real x4, Real y4,
		const CRGBA &c0, const CRGBA &c1, const CRGBA &c2, const CRGBA &c3);
	static void RenderBufferedOneXLUSprite2D(Real x, Real y, Real w, Real h, const RwRGBA &colour, int16 intens, uint8 alpha);
	static void RenderBufferedOneXLUSprite2D_Rotate_Dimension(Real x, Real y, Real w, Real h, const RwRGBA &colour, int16 intens, Real rotation, uint8 alpha);

};
