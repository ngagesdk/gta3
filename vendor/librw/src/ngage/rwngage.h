// rwngage.h - librw device declarations for the Nokia N-Gage (RW_NGAGE).
// All coordinates are fx::Real (float32 is Q16.16 under GTA_NGAGE).
// The renderer itself lives in src/ngage/render (CNRenderer front end);
// this header only provides the types the engine expects from a device.
#pragma once
namespace rw {

#ifdef RW_NGAGE
struct EngineOpenParams
{
	void *window;   // RWindow* from the Symbian app shell
};
#endif

namespace ngage {

void registerPlatformPlugins(void);

extern Device renderdevice;

// Native data (PLATFORM_NGAGE, baked by tools/ngage/bake). The view points
// either into the payload following the header or into separately owned streams.
struct InstanceDataHeader : rw::InstanceDataHeader
{
	uint32 size;      // payload bytes
	void  *view;      // ng::GeometryView* (owned)
	uint32 split;     // view streams are separately allocated
	int16 *meshSpheres; // per mesh: centre x,y,z and radius (uint16) in position units, or nil
};

void  *destroyNativeData(void *object, int32 offset, int32 size);
Stream *readNativeData(Stream *stream, int32 len, void *object, int32, int32);
Stream *writeNativeData(Stream *stream, int32 len, void *object, int32, int32);
int32  getSizeNativeData(void *object, int32 offset, int32 size);

Stream *readNativeSkin(Stream *stream, int32 len, void *object, int32 offset);
Stream *writeNativeSkin(Stream *stream, int32 len, void *object, int32 offset);
int32  getSizeNativeSkin(void *object, int32 offset);
void   initSkin(void);
void   initMatFX(void);

Texture *readNativeTexture(Stream *stream);

// Day/night brightness applied to prelit vertex light, 0..256.
void setLightScale(int scale);

struct Im3DVertex
{
	V3d     position;
	uint8   r, g, b, a;
	float32 u, v;

	void setX(float32 x) { this->position.x = x; }
	void setY(float32 y) { this->position.y = y; }
	void setZ(float32 z) { this->position.z = z; }
	void setColor(uint8 r, uint8 g, uint8 b, uint8 a) {
		this->r = r; this->g = g; this->b = b; this->a = a; }
	void setU(float32 u) { this->u = u; }
	void setV(float32 v) { this->v = v; }

	float32 getX(void) { return this->position.x; }
	float32 getY(void) { return this->position.y; }
	float32 getZ(void) { return this->position.z; }
	RGBA getColor(void) { return makeRGBA(this->r, this->g, this->b, this->a); }
	float32 getU(void) { return this->u; }
	float32 getV(void) { return this->v; }
};

// Screen-space vertex (HUD, sprites, coronas). x/y in pixels.
struct Im2DVertex
{
	float32 x, y, z, w;
	uint8   r, g, b, a;
	float32 u, v;

	void setScreenX(float32 x) { this->x = x; }
	void setScreenY(float32 y) { this->y = y; }
	void setScreenZ(float32 z) { this->z = z; }
	void setCameraZ(float32 z) { this->w = z; }
	void setRecipCameraZ(float32 recipz) { (void)recipz; }
	void setColor(uint8 r, uint8 g, uint8 b, uint8 a) {
		this->r = r; this->g = g; this->b = b; this->a = a; }
	void setU(float32 u, float32 recipz) { (void)recipz; this->u = u; }
	void setV(float32 v, float32 recipz) { (void)recipz; this->v = v; }

	float32 getScreenX(void) { return this->x; }
	float32 getScreenY(void) { return this->y; }
	float32 getScreenZ(void) { return this->z; }
	float32 getCameraZ(void) { return this->w; }
	float32 getRecipCameraZ(void) { return fx::Recip(this->w); }
	RGBA getColor(void) { return makeRGBA(this->r, this->g, this->b, this->a); }
	float32 getU(void) { return this->u; }
	float32 getV(void) { return this->v; }
};

}
}
