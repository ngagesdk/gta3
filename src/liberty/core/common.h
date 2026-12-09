#pragma once

#define _CRT_SECURE_NO_WARNINGS
#define _USE_MATH_DEFINES

#include "src/common_defines.h"

#ifdef __MWERKS__
#define __STDC_LIMIT_MACROS // so we get UINT32_MAX etc
#endif

#ifdef __SWITCH__
#include <switch.h>
#endif

#include <stdint.h>
#include <string.h>
#include <cmath>
#include <cstdio>
#include <algorithm>

#if defined(GTA_NGAGE) && defined(__SYMBIAN32__)
typedef long ssize_t;	// the SDK declares it (as long) only in some headers
#endif
#ifndef __always_inline	// a glibc/newlib <sys/cdefs.h> macro; the Symbian SDK has none
#define __always_inline inline __attribute__((always_inline))
#endif

#ifdef __MWERKS__
#define AUDIO_MSS
#define RWLIBS // codewarrior doesn't support project level defines - so not even this is enough, but still catches most ifdefs
#endif

#if !defined RW_D3D9 && defined LIBRW
#undef WITHD3D
#undef WITHDINPUT
#endif

#if (defined WITHD3D && !defined LIBRW)
#define WITHWINDOWS
#endif

#if defined _WIN32 && defined WITHWINDOWS && !defined _INC_WINDOWS
#include <windows.h>
#endif

#ifdef WITHD3D
	#ifdef LIBRW
		#define WITH_D3D // librw includes d3d9 itself via this right now
	#else
		#ifndef USE_D3D9
		#include <d3d8.h>
		#else
		#include <d3d9.h>
		#endif
	#endif
#endif

#ifdef WITHDINPUT
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#endif

#include <rwcore.h>
#include <rpworld.h>

// Real: the engine's scalar type. float on Dreamcast/PC. On the N-Gage
// (GTA_NGAGE) it is fx::Real (Q16.16, src/ngage/fx), and Wide (int64 Q16.16)
// holds squared distances; librw's float32 is the same type there.
#ifdef GTA_NGAGE
using fx::Real;
using fx::Wide;
#else
typedef float Real;
typedef float Wide;
#endif
// Mass. kg on Dreamcast/PC. On the N-Gage the unit is 16 kg (decided
// 2026-11-30): turn masses reach ~440,000 kg*m^2 (train) and Q16.16 stops at
// 32,767. Masses, turn masses, impulses, forces and buoyancy all use this
// unit, so ratios such as impulse/mass are unchanged. Write kg literals as
// KG(2200.0f); convert loaded kg values with MassFromKg(); a formula that
// needs real kg (e.g. a drag force divided by mass) uses MassToKg().
// MASS_IMMOVABLE replaces the 1e8 kg used for "cannot be pushed".
#ifdef GTA_NGAGE
#define MASS_UNIT_KG 16
#define KG(x) (Real((double)(x) * (1.0 / MASS_UNIT_KG)))
#define MassFromKg(x) ((x) / MASS_UNIT_KG)
#define MassToKg(x) ((x) * MASS_UNIT_KG)
#define MASS_IMMOVABLE (Real(12000))	// 192 t: far above any vehicle, and 2x (bIsHeavy) still fits
#else
#define MASS_UNIT_KG 1
#define KG(x) (x)
#define MassFromKg(x) (x)
#define MassToKg(x) (x)
#define MASS_IMMOVABLE (100000000.0f)
#endif

// "Infinitely far" start value for nearest-hit searches. 1e24 does not fit
// Q16.16; the largest Real does the same job.
// Long-running sums of Reals (lifetime stats such as distance travelled):
// Wide (±2.1e9) on the N-Gage, where a Real would overflow after 32,767.
#ifdef GTA_NGAGE
typedef fx::Wide RealAccum;
#else
typedef float RealAccum;
#endif

#ifdef GTA_NGAGE
#define REAL_HUGE (fx::kMax)
#else
#define REAL_HUGE (1.0e24f)
#endif

// gotta put this somewhere
#ifdef LIBRW
#define STREAMPOS(str) ((str)->tell())
#define STREAMFILE(str) (((rw::StreamFile*)(str))->file)
#define HIERNODEINFO(hier) ((hier)->nodeInfo)
#define HIERNODEID(hier, i) ((hier)->nodeInfo[i].id)
#define HANIMFRAME(anim, i) ((RwUInt8*)(anim)->keyframes + (i)*(anim)->interpInfo->animKeyFrameSize)
#else
#define RWHALFPIXEL	// always d3d
#define STREAMPOS(str) ((str)->Type.memory.position)
#define STREAMFILE(str) ((str)->Type.file.fpFile)
#define HIERNODEINFO(hier) ((hier)->pNodeInfo)
#define HIERNODEID(hier, i) ((hier)->pNodeInfo[i].nodeID)
#define HANIMFRAME(anim, i) ((RwUInt8*)(anim)->pFrames + (i)*(anim)->interpInfo->keyFrameSize)
#define RpHAnimStdInterpFrame RpHAnimStdKeyFrame
#endif

#ifdef RWHALFPIXEL
#define HALFPX (0.5f)
#else
#define HALFPX (0.0f)
#endif

#define rwVENDORID_ROCKSTAR 0x0253F2

#ifdef GTA_NGAGE
// Real arguments use Min/Max/Clamp(Real, Real...) from src/ngage/math/maths.h,
// where float literals fold to Real at compile time.
template<typename A, typename B> concept NotReal = !std::is_same_v<A, fx::Real> && !std::is_same_v<B, fx::Real>;
template<typename A, typename B> requires NotReal<A, B> __always_inline auto Max(A a, B b) { return ((a > b)? a : b); }
template<typename A, typename B> requires NotReal<A, B> __always_inline auto Min(A a, B b) { return ((a < b)? a : b); }
#else
__always_inline auto Max(auto a, auto b) { return ((a > b)? a : b); }
__always_inline auto Min(auto a, auto b) { return ((a < b)? a : b); }
#endif

// Use this to add const that wasn't there in the original code
#define Const const

#ifndef RW_DC
typedef uint8_t uint8;
typedef int8_t int8;
typedef uint16_t uint16;
typedef int16_t int16;
#ifndef __MWERKS__
typedef uint32_t uint32;
typedef int32_t int32;
#else
typedef unsigned int uint32;
typedef int int32;
#endif
typedef uint64_t uint64;
typedef int64_t int64;
#endif
#ifdef DC_SIM
#include "dc_hle_types.h"
#endif
typedef uintptr_t uintptr;
typedef intptr_t intptr;
// hardcode ucs-2
typedef uint16_t wchar;

typedef uint8 bool8;
typedef uint16 bool16;
typedef uint32 bool32;

#if defined(_MSC_VER) || defined (__MWERKS__)
typedef ptrdiff_t ssize_t;
#endif

#ifndef nil
#define nil NULL
#endif

#include "config.h"

#ifdef PED_SKIN
#include <rphanim.h>
#include <rpskin.h>
#endif

#ifdef __GNUC__
#define TYPEALIGN(n) __attribute__ ((aligned (n)))
#else
#ifdef _MSC_VER
#define TYPEALIGN(n) __declspec(align(n))
#else
#define TYPEALIGN(n)	// unknown compiler...ignore
#endif
#endif

#define ALIGNPTR(p) (void*)((((uintptr)(void*)p) + sizeof(void*)-1) & ~(sizeof(void*)-1))

// PDP-10 like byte functions
#define MASK(p, s) (((1<<(s))-1) << (p))
__always_inline uint32 dpb(uint32 b, uint32 p, uint32 s, uint32 w)
{
	uint32 m = MASK(p,s);
	return (w & ~m) | ((b<<p) & m);
}
__always_inline uint32 ldb(uint32 p, uint32 s, uint32 w)
{
	return (w>>p) & ((1<<s)-1);
}

#include "skeleton.h"
#include "Draw.h"

#if defined(PROPER_SCALING) || defined(PS2_HUD)
	#ifdef FORCE_PC_SCALING
		#define DEFAULT_SCREEN_WIDTH  (640)
		#define DEFAULT_SCREEN_HEIGHT (448)
	#else
		#define DEFAULT_SCREEN_WIDTH  (640)
		#define DEFAULT_SCREEN_HEIGHT (480)
	#endif
#elif defined(GTA_PS2)
		#define DEFAULT_SCREEN_WIDTH  (640)
		#define DEFAULT_SCREEN_HEIGHT (480)
#else //elif defined(GTA_PC)
		#define DEFAULT_SCREEN_WIDTH  (640)
		#define DEFAULT_SCREEN_HEIGHT (448)
#endif

#define DEFAULT_ASPECT_RATIO (4.0f/3.0f)
#define DEFAULT_VIEWWINDOW (0.7f)

// game uses maximumWidth/Height, but this probably won't work
// with RW windowed mode
#ifdef GTA_PS2
	#ifdef GTA_PAL
		#define SCREEN_WIDTH  ((Real)640)
		#define SCREEN_HEIGHT ((Real)512)
	#else
		#define SCREEN_WIDTH  ((Real)640)
		#define SCREEN_HEIGHT ((Real)448)
	#endif
#else
#define SCREEN_WIDTH  ((Real)RsGlobal.width)
#define SCREEN_HEIGHT ((Real)RsGlobal.height)
#endif

#define SCREEN_HEIGHT_PAL ((Real)512)
#define SCREEN_HEIGHT_NTSC ((Real)448)

#define SCREEN_ASPECT_RATIO (CDraw::GetAspectRatio())
#define SCREEN_VIEWWINDOW (Tan(DEGTORAD(CDraw::GetScaledFOV() * 0.5f)))

// This scales from PS2 pixel coordinates to the real resolution
#ifdef GTA_NGAGE
// Q16.16: a * 176 overflows for a > ~186 (design space is 640 wide); scale by
// the ratio with a 64-bit intermediate instead (RealMulFrac, defined below)
#define SCREEN_STRETCH_X(a)   RealMulFrac(Real(a), (uint32)RsGlobal.width, DEFAULT_SCREEN_WIDTH)
#define SCREEN_STRETCH_Y(a)   RealMulFrac(Real(a), (uint32)RsGlobal.height, DEFAULT_SCREEN_HEIGHT)
#else
#define SCREEN_STRETCH_X(a)   ((a) * (Real) SCREEN_WIDTH / DEFAULT_SCREEN_WIDTH)
#define SCREEN_STRETCH_Y(a)   ((a) * (Real) SCREEN_HEIGHT / DEFAULT_SCREEN_HEIGHT)
#endif
#define SCREEN_STRETCH_FROM_RIGHT(a)  (SCREEN_WIDTH - SCREEN_STRETCH_X(a))
#define SCREEN_STRETCH_FROM_BOTTOM(a) (SCREEN_HEIGHT - SCREEN_STRETCH_Y(a))

// This scales from PS2 pixel coordinates while optionally maintaining the aspect ratio
#define SCREEN_SCALE_X(a) SCREEN_SCALE_AR(SCREEN_STRETCH_X(a))
#define SCREEN_SCALE_Y(a) SCREEN_STRETCH_Y(a)
#define SCREEN_SCALE_FROM_RIGHT(a) (SCREEN_WIDTH - SCREEN_SCALE_X(a))
#define SCREEN_SCALE_FROM_BOTTOM(a) (SCREEN_HEIGHT - SCREEN_SCALE_Y(a))

#ifdef ASPECT_RATIO_SCALE
#define SCREEN_SCALE_AR(a) ((a) * DEFAULT_ASPECT_RATIO / SCREEN_ASPECT_RATIO)
#define SCALE_AND_CENTER_X(x) ((SCREEN_WIDTH == DEFAULT_SCREEN_WIDTH) ? Real(x) : (SCREEN_WIDTH - SCREEN_SCALE_X(DEFAULT_SCREEN_WIDTH)) / 2 + SCREEN_SCALE_X((x)))   // Real(x): both arms Real (x may be an int)
#ifdef PROPER_SCALING
	#ifndef FORCE_PC_SCALING			
		#undef SCREEN_SCALE_Y	
		#define SCREEN_SCALE_Y(a) CDraw::ScaleY(SCREEN_STRETCH_Y(a))	
	#endif
#endif
#else
#define SCREEN_SCALE_AR(a) (a)
#define SCALE_AND_CENTER_X(x) SCREEN_STRETCH_X(x)
#endif

#include "maths.h"
#include "Vector.h"
#ifdef GTA_PS2
#include "VuVector.h"
#define CVUVECTOR CVuVector
#else
#define CVUVECTOR CVector
#endif
#include "Vector2D.h"
#include "Matrix.h"
#include "Rect.h"

// Scale-safe helpers. The N-Gage versions (src/ngage/math) keep squares in
// 64 bits; here they are the plain float operations.
#ifndef GTA_NGAGE
__always_inline float SqrWide(float x) { return x*x; }
__always_inline float Ratio(float a, float b) { return a/b; }
inline float DotProductWide(const CVector &a, const CVector &b) { return DotProduct(a, b); }
inline CVector CrossProductUnit(const CVector &a, const CVector &b) { CVector n = CrossProduct(a, b); n.Normalise(); return n; }
#endif
// r * k as an integer, for converting Real seconds/factors to milliseconds and
// counts: the product can exceed the Real range on the N-Gage (e.g. 280*dist*
// interval reaches ~90,000), so it is formed in 64 bits there (truncates
// toward zero like the float -> int conversion it replaces).
#ifdef GTA_NGAGE
inline int32 RealMulToInt(Real r, int32 k) { int64 p = (int64)r.raw * k; return (int32)(p < 0 ? -((-p) >> 16) : p >> 16); }
#else
inline int32 RealMulToInt(float r, int32 k) { return (int32)(r * k); }
#endif
// n / d for unsigned counts (e.g. a millisecond timer difference / 600) as
// a Real, saturating at 32000 on the N-Gage. Unsigned on purpose: a timer that
// has already passed wraps to a huge difference, as it did in float.
#ifdef GTA_NGAGE
inline Real RealFromRatio(uint32 n, uint32 d) { if(d == 0) return Real(32000); uint32 q = n / d; if(q >= 32000) return Real(32000); return Real::FromRaw((fx::int32)((q << 16) + ((uint64)(n % d) << 16) / d)); }
#else
inline float RealFromRatio(uint32 n, uint32 d) { return (float)n / d; }
#endif

// r * n / d with n, d integers (e.g. a path length times elapsed ms / window ms),
// formed in 64 bits: neither r*n nor n alone has to fit a Real.
#ifdef GTA_NGAGE
inline Real RealMulFrac(Real r, uint32 n, uint32 d) { return Real::FromRaw((fx::int32)((int64)r.raw * n / (int64)d)); }
#else
inline float RealMulFrac(float r, uint32 n, uint32 d) { return r * n / d; }
#endif
// whole part of a (non-negative) RealAccum, and an int as a RealAccum (e.g. ms clocks)
#ifdef GTA_NGAGE
inline int32 RealAccumToInt(fx::Wide a) { return (int32)(a.raw >> 32); }
inline fx::Wide RealAccumFromInt(int32 i) { return fx::Wide::FromRaw((int64)i << 32); }
#else
inline int32 RealAccumToInt(float a) { return (int32)a; }
inline float RealAccumFromInt(int32 i) { return (float)i; }
#endif
// Millisecond timestamps that the original code keeps in a float (bullet,
// shot and explosion timers). On the N-Gage they must be integers: as Real
// they would overflow after 32.7 s of game time. Dreamcast keeps the float.
#ifdef GTA_NGAGE
typedef uint32 MsTimeF;
#else
typedef float MsTimeF;
#endif
// Reading decimal numbers from the data files: strtod on Dreamcast/PC,
// an integer-only parser on the N-Gage (no float reaches the game).
#ifdef GTA_NGAGE
#include "fx_scan.h"
#define ScanReals fx::ScanReals	// sscanf whose %f stores into a Real
#else
#define ScanReals sscanf
#endif
#ifdef GTA_NGAGE
inline Real ReadReal(const char *s) { return fx::ParseReal(s); }
#else
inline float ReadReal(const char *s) { return (float)strtod(s, nil); }
#endif
// Text of a Real for printf-style output: "%s" with RealStr(x) instead of "%f"
// ("%.2f" -> RealStr(x, 2), "%5.1f" -> RealStr(x, 1, 5)). A Real passed to
// "%f" prints garbage on the N-Gage and shifts every argument after it.
// The text lives in a ring of 8 static buffers: use at most 8 per call.
#ifdef GTA_NGAGE
inline const char *RealStr(Real r, int decimals = 6, int width = 0)
{
	static char ring[8][24];
	static uint32 slot;
	char *out = ring[slot++ & 7];
	if(decimals < 0) decimals = 0;
	if(decimals > 6) decimals = 6;
	uint32 mag = r.raw < 0 ? (uint32)0 - (uint32)r.raw : (uint32)r.raw;
	uint32 whole = mag >> 16, pow10 = 1;
	for(int i = 0; i < decimals; i++) pow10 *= 10;
	uint64 prod = (uint64)(mag & 0xFFFF) * pow10;
	uint32 frac = (uint32)(prod >> 16), rem = (uint32)prod & 0xFFFF;
	uint32 last = decimals ? frac : whole;
	if(rem > 0x8000 || (rem == 0x8000 && (last & 1))) frac++;	// round half to even, as printf
	if(frac >= pow10 && decimals) { frac -= pow10; whole++; }
	if(!decimals) { whole += frac; frac = 0; }
	const char *sign = r.raw < 0 ? "-" : "";	// printf keeps "-0.0" too
	char num[24];
	if(decimals) snprintf(num, sizeof(num), "%s%u.%0*u", sign, (unsigned)whole, decimals, (unsigned)frac);
	else snprintf(num, sizeof(num), "%s%u", sign, (unsigned)whole);
	snprintf(out, sizeof(ring[0]), "%*s", width, num);
	return out;
}
#else
inline const char *RealStr(float r, int decimals = 6, int width = 0)
{
	static char ring[8][48];
	static uint32 slot;
	char *out = ring[slot++ & 7];
	snprintf(out, sizeof(ring[0]), "%*.*f", width, decimals, (double)r);
	return out;
}
#endif
// A mass or turn mass in kg from a text data file, in the engine's mass unit.
// On the N-Gage values too large for Real (e.g. "immovable" entries) are
// capped at MASS_IMMOVABLE before the 16 kg conversion instead of saturating.
#ifdef GTA_NGAGE
inline Real ReadMassFromKg(const char *s) {
	long ip = strtol(s, nil, 10);
	if(ip >= 32000 || ip <= -32000) return ip > 0 ? MASS_IMMOVABLE : -MASS_IMMOVABLE;
	Real r = fx::ParseReal(s) / MASS_UNIT_KG;
	return r > MASS_IMMOVABLE ? MASS_IMMOVABLE : r;
}
#else
inline float ReadMassFromKg(const char *s) { return (float)strtod(s, nil); }
#endif
// A float stored in a binary game file (4 bytes, IEEE-754): converted with
// integer operations on the N-Gage.
#ifdef GTA_NGAGE
inline Real RealFromFileFloat(uint32 bits) { return fx::FromFloatBits(bits); }
#else
inline float RealFromFileFloat(uint32 bits) { float f; memcpy(&f, &bits, 4); return f; }
#endif
// A value that is an IEEE float in the PC/Dreamcast file and that the N-Gage
// asset baker (tools/ngage/bake) stores as its Q16.16 bit pattern instead
// ('ANPQ' animations, 'COLQ' collision): read as is on the N-Gage.
#ifdef GTA_NGAGE
inline Real RealFromBaked(uint32 bits) { return Real::FromRaw((int32)bits); }
#else
inline float RealFromBaked(uint32 bits) { return RealFromFileFloat(bits); }
#endif
// a*b < 0 and a*b > 0 without forming the product (it can overflow fixed point)
template<typename T> __always_inline bool SignsDiffer(T a, T b) { return (a < 0 && b > 0) || (a > 0 && b < 0); }
template<typename T> __always_inline bool SignsMatch(T a, T b) { return (a > 0 && b > 0) || (a < 0 && b < 0); }

class CRGBA
{
public:
	union
	{
	    uint32 color32;
		struct { uint8 r, g, b, a; };
		struct { uint8 red, green, blue, alpha; };
#ifdef RWCORE_H
		struct  { RwRGBA rwRGBA; };
#endif
	};
	
	CRGBA(void) { }
	CRGBA(uint8 r, uint8 g, uint8 b, uint8 a) : r(r), g(g), b(b), a(a) { }
	
	bool operator ==(const CRGBA &right)
	{
		return this->r == right.r && this->g == right.g && this->b == right.b && this->a == right.a;
	}
	
	bool operator !=(const CRGBA &right)
	{
		return !(*this == right);
	}
	
	CRGBA &operator =(const CRGBA &right)
	{
		this->r = right.r;
		this->g = right.g;
		this->b = right.b;
		this->a = right.a;
		return *this;
	}
#ifdef RWCORE_H
	operator RwRGBA &(void) {
		return rwRGBA;
	}
	
	operator RwRGBA *(void) {
		return &rwRGBA;
	}
	
	operator RwRGBA (void) const {
		return rwRGBA;
	}

	CRGBA &operator =(const RwRGBA &right)
	{
		this->r = right.red;
		this->g = right.green;
		this->b = right.blue;
		this->a = right.alpha;
		return *this;
	}
#endif
};

#if (defined(_MSC_VER))
extern int strcasecmp(const char *str1, const char *str2);
#endif

extern wchar *AllocUnicode(const char*src);

template<typename T>
#ifdef GTA_NGAGE
	requires (!std::is_same_v<T, fx::Real>)
#endif
__always_inline T Clamp(T v, auto low, auto high) {
	return std::clamp(v, static_cast<T>(low), static_cast<T>(high));
}

__always_inline auto Clamp2(auto v, auto center, auto radius) {
	return (v > center) ? Min(v, center + radius) : Max(v, center - radius);
}

#define SQR(x) ((x) * (x))
constexpr __always_inline auto sq(auto x) { return SQR(x); }	// constexpr: sq(0.2f) folds

// CodeWarrior has none; neither does the N-Gage build, whose <cmath> (src/ngage/cxxstd)
// does not include the SDK's math.h. One by one: librw's rwbase.h defines M_PI itself.
#if defined(__MWERKS__) || defined(__SYMBIAN32__)
#ifndef M_E
#define M_E        2.71828182845904523536   // e
#endif
#ifndef M_LOG2E
#define M_LOG2E    1.44269504088896340736   // log2(e)
#endif
#ifndef M_LOG10E
#define M_LOG10E   0.434294481903251827651  // log10(e)
#endif
#ifndef M_LN2
#define M_LN2      0.693147180559945309417  // ln(2)
#endif
#ifndef M_LN10
#define M_LN10     2.30258509299404568402   // ln(10)
#endif
#ifndef M_PI
#define M_PI       3.14159265358979323846   // pi
#endif
#ifndef M_PI_2
#define M_PI_2     1.57079632679489661923   // pi/2
#endif
#ifndef M_PI_4
#define M_PI_4     0.785398163397448309616  // pi/4
#endif
#ifndef M_1_PI
#define M_1_PI     0.318309886183790671538  // 1/pi
#endif
#ifndef M_2_PI
#define M_2_PI     0.636619772367581343076  // 2/pi
#endif
#ifndef M_2_SQRTPI
#define M_2_SQRTPI 1.12837916709551257390   // 2/sqrt(pi)
#endif
#ifndef M_SQRT2
#define M_SQRT2    1.41421356237309504880   // sqrt(2)
#endif
#ifndef M_SQRT1_2
#define M_SQRT1_2  0.707106781186547524401  // 1/sqrt(2)
#endif
#endif

#ifndef DC_SH4
#define F_PI M_PI
#endif
#ifndef GTA_NGAGE	// the N-Gage math layer (src/ngage/math/maths.h) defines these as fixed-point constants
#define PI (Real)F_PI
#define TWOPI (PI*2)
#define HALFPI (PI/2)
#define DEGTORAD(x) ((x) * PI / 180.0f)
#define RADTODEG(x) ((x) * 180.0f / PI)
#endif

#ifdef USE_PS2_RAND
#define MYRAND_MAX		65535
#else
#define MYRAND_MAX		32767
#endif

int myrand(void);
void mysrand(unsigned int seed);

void re3_debug(const char *format, ...);
void re3_trace(const char *filename, unsigned int lineno, const char *func, const char *format, ...);
void re3_assert(const char *expr, const char *filename, unsigned int lineno, const char *func);
void re3_usererror(const char *format, ...);

#define DEBUGBREAK() __debugbreak();

// Switch to enable development messages.
#if 1 
#define DEV(f, ...)
#else
#define DEV(f, ...)   re3_debug("[DEV]: " f, ## __VA_ARGS__)
#endif

#ifndef WITH_LOGGING
#define printf(...)
#define perror(...)
#define re3_debug(...)
#define re3_trace(...)
#define re3_usererror(...)
#endif

#ifdef __MWERKS__
void debug(char *f, ...);
void Error(char *f, ...);
__inline__ void TRACE(char *f, ...) { } // this is re3 only, and so the function needs to be inline - this way no call actually gets placed
// USERERROR only gets used in oal builds ... once
#else
#define debug(f, ...) re3_debug("[DBG]: " f, ## __VA_ARGS__)
#define Error(f, ...) re3_debug("[ERROR]: " f, ## __VA_ARGS__)
#ifndef MASTER
#define TRACE(f, ...) re3_trace(__FILE__, __LINE__, __FUNCTION__, f, ## __VA_ARGS__)
#define USERERROR(f, ...) re3_usererror(f, ## __VA_ARGS__)
#else
#define TRACE(f, ...)
#define USERERROR(f, ...)
#endif
#endif

#ifdef assert
#undef assert
#endif
#if !defined(MASTER)
#define assert(_Expression) (void)( (!!(_Expression)) || (re3_assert(#_Expression, __FILE__, __LINE__, __FUNCTION__), 0) )
#else
#define assert(_Expression) (_Expression)
#endif
#define ASSERT assert

#ifdef __MWERKS__
#define static_assert(bool_constexpr, message)
#endif

#define _TODO(x)
#define _TODOCONST(x) (x)

#ifdef CHECK_STRUCT_SIZES
template<int s, int t> struct check_size {
	static_assert(s == t, "Invalid structure size");
};
#define VALIDATE_SIZE(struc, size) check_size<sizeof(struc), size> struc ## Check
#else
#define VALIDATE_SIZE(struc, size)
#endif
#define VALIDATE_OFFSET(struc, member, offset) static_assert(offsetof(struc, member) == offset, "The offset of " #member " in " #struc " is not " #offset "...")

#define PERCENT(x, p)                    ((Real(x) * (Real(p) / 100.0f)))
#define ARRAY_SIZE(array)                (sizeof(array) / sizeof(array[0]))
#ifdef BIT
#undef BIT
#endif
#define BIT(num)                         (1<<(num))

#ifdef GTA_NGAGE
template<typename T> __always_inline T AbsAny(T a) { return a < T(0) ? -a : a; }	// int, Real, Wide
#define ABS(a) AbsAny(a)
#else
#define ABS(a) std::abs(a)
#endif

__always_inline auto norm(auto value, auto min, auto max) {
	return (Clamp(value, min, max) - min) / (max - min);
}
// we use std::lerp now
//#define lerp(norm, min, max) ( (norm) * ((max) - (min)) + (min) )

#define STRINGIFY(x)                    #x
#define STR(x)                          STRINGIFY(x)
#define CONCAT_(x,y) x##y
#define CONCAT(x,y) CONCAT_(x,y)
