// fx_real.h - Q16.16 fixed-point core for the N-Gage port.
//
// Rules this header enforces:
//  * No float/double ever reaches generated code. Real can be built from a
//    floating-point *literal* only: that constructor is consteval, so
//    `Real k = 0.98f;` folds to an integer at compile time, while
//    `Real k = someFloatVariable;` is a compile error.
//  * Real is Q16.16 in an int32 (range +-32767.99998, step 1.5e-5).
//  * Wide is Q32.32 in an int64. Squared lengths and dot products return
//    Wide, because e.g. (200 units)^2 = 40000 already overflows Real, and
//    small squares need the extra fraction bits: (0.003)^2 = 9e-6 is below
//    one step of Q16.16 but exact in Q32.32. Range +-2.1e9.
//  * Division never uses the C library: a reciprocal LUT plus Newton steps.
//    ARM920T has neither an FPU nor a hardware divider nor CLZ.
//
// Build with -DNGAGE_FX_CHECK on the host to trap overflow while porting.
#pragma once

#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ < 3
#error "fx_real.h needs a C++20 compiler. On the N-Gage use NGAGE_CXX_BACKEND=clang (set before project()), not the GCC2 backend."
#endif

namespace fx {

typedef signed char        int8;
typedef unsigned char      uint8;
typedef int                int32;
typedef unsigned int       uint32;
typedef long long          int64;
typedef unsigned long long uint64;

#if defined(__GNUC__) || defined(__clang__)
#define FX_INLINE inline __attribute__((always_inline))
#else
#define FX_INLINE inline
#endif

#ifdef NGAGE_FX_CHECK
void OverflowTrap(const char *what);   // defined by the host test harness
#define FX_CHECK_RANGE(v, what) do { if ((v) > 0x7fffffffLL || (v) < -0x80000000LL) ::fx::OverflowTrap(what); } while (0)
#else
#define FX_CHECK_RANGE(v, what) do { } while (0)
#endif

namespace lut {
extern const int32  kSin[257];
extern const int32  kAtan[257];
extern const uint32 kRecip[256];
extern const uint32 kRsqrt[192];
extern const uint32 kExp2[257];
extern const int32  kLog2[257];
extern const uint8  kClz8[256];
}

FX_INLINE int Clz32(uint32 x)
{
	int n = 0;
	if(!(x & 0xffff0000u)) { n += 16; x <<= 16; }
	if(!(x & 0xff000000u)) { n += 8;  x <<= 8;  }
	return n + lut::kClz8[x >> 24];
}

FX_INLINE int Clz64(uint64 x)
{
	uint32 hi = (uint32)(x >> 32);
	return hi ? Clz32(hi) : 32 + Clz32((uint32)x);
}

FX_INLINE int32 Sat32(int64 v)
{
	return v > 0x7fffffffLL ? 0x7fffffff : (v < -0x7fffffffLL ? -0x7fffffff : (int32)v);
}

// ---- out-of-line integer kernels (fx_math.cpp) --------------------------
int32  DivRaw(int32 a, int32 b);         // (a<<16)/b, saturating
int32  RecipRaw(int32 a);                // (1<<32)/a, saturating
int32  RecipRawFast(int32 a);            // the same with one Newton step (~1e-5 rel.), for 1/z etc.
int32  SqrtRaw(uint32 a);                // sqrt of Q16.16
int32  SqrtRaw64(uint64 a);              // sqrt of a Q16.16 value held in 64 bits, saturating
int32  RsqrtRaw(uint32 a);               // 1/sqrt of Q16.16 (a > 0)
int32  RsqrtRaw64(uint64 a);             // 1/sqrt of a Wide (Q32.32, a > 0), Q16.16 result
int32  Atan2Raw(int32 y, int32 x);       // radians, Q16.16
int32  Exp2Raw(int32 a);
uint32 IsqrtU64(uint64 v);               // round(sqrt(v)) for plain integers
// Scale (x,y,z) to unit length using a 64-bit sum of raw squares, so tiny
// and huge vectors both normalise exactly. Returns false for a zero vector.
bool   NormaliseRaw(int32 &x, int32 &y, int32 &z);
int32  Log2Raw(int32 a);                 // a > 0
int32  PowRaw(int32 x, int32 y);         // x^y, x > 0 (0 for x <= 0)

// Integer types for the Real (op) int shortcuts. These must be templates
// restricted to integers: a plain `operator*(Real, int)` wins overload
// resolution for `x * 0.5f` (float->int is a standard conversion, the
// literal-only Real constructor is user-defined) and silently truncates the
// literal to 0.
template<typename T> struct IsInt { static constexpr bool value = false; };
template<> struct IsInt<char> { static constexpr bool value = true; };
template<> struct IsInt<signed char> { static constexpr bool value = true; };
template<> struct IsInt<unsigned char> { static constexpr bool value = true; };
template<> struct IsInt<short> { static constexpr bool value = true; };
template<> struct IsInt<unsigned short> { static constexpr bool value = true; };
template<> struct IsInt<int> { static constexpr bool value = true; };
template<> struct IsInt<unsigned> { static constexpr bool value = true; };
template<> struct IsInt<long> { static constexpr bool value = true; };
template<> struct IsInt<unsigned long> { static constexpr bool value = true; };
template<> struct IsInt<long long> { static constexpr bool value = true; };
template<> struct IsInt<unsigned long long> { static constexpr bool value = true; };
template<typename T> concept Integer = IsInt<T>::value;

// ---- Real ---------------------------------------------------------------
struct Real
{
	int32 raw;

	Real() = default;                                   // uninitialised, like float
	constexpr Real(int i) : raw((int32)((uint32)i << 16)) {}
	constexpr Real(unsigned i) : raw((int32)(i << 16)) {}
	constexpr Real(long i) : raw((int32)((uint32)i << 16)) {}
	constexpr Real(unsigned long i) : raw((int32)((uint32)i << 16)) {}
	constexpr Real(long long i) : raw((int32)((uint32)i << 16)) {}
	// Literals only. A run-time float here is a compile error, by design.
	// Out-of-range literals (the engine's 999999.9f "infinity" sentinels)
	// saturate to the largest/smallest Real instead of overflowing.
	consteval Real(double d) : raw(d >= 32767.99998 ? 0x7FFFFFFF : d <= -32768.0 ? (int32)0x80000000
	                               : (int32)(d * 65536.0 + (d >= 0 ? 0.5 : -0.5))) {}   // fx-literal-only
	// float literals get their own overload: clang's -Wdouble-promotion flags the
	// implicit float->double conversion even in a consteval argument.
	consteval Real(float f) : Real((double)f) {}                                        // fx-literal-only

	static constexpr Real FromRaw(int32 r) { Real v(0); v.raw = r; return v; }

	constexpr int  ToInt() const { return raw >> 16; }               // floor
	constexpr int  Round() const { return (raw + 0x8000) >> 16; }
	constexpr int  Trunc() const { return raw < 0 ? -((-raw) >> 16) : raw >> 16; }
	// (int)x, (int16)x, (uint8)x ...: truncate toward zero like a float cast
	template<Integer I> explicit constexpr operator I() const { return (I)Trunc(); }
	explicit constexpr operator bool() const { return raw != 0; }

	constexpr Real operator-() const { return FromRaw(-raw); }
	constexpr Real operator+() const { return *this; }

	FX_INLINE Real &operator+=(Real o) { FX_CHECK_RANGE((int64)raw + o.raw, "add"); raw += o.raw; return *this; }
	FX_INLINE Real &operator-=(Real o) { FX_CHECK_RANGE((int64)raw - o.raw, "sub"); raw -= o.raw; return *this; }
	// rounded, not floored: a floor biases repeated damping (v *= f every frame)
	FX_INLINE Real &operator*=(Real o) { int64 p = ((int64)raw * o.raw + 0x8000) >> 16; FX_CHECK_RANGE(p, "mul"); raw = (int32)p; return *this; }
	FX_INLINE Real &operator/=(Real o) { raw = DivRaw(raw, o.raw); return *this; }
	template<Integer I> FX_INLINE Real &operator*=(I i) { FX_CHECK_RANGE((int64)raw * (int32)i, "muli"); raw *= (int32)i; return *this; }
	template<Integer I> FX_INLINE Real &operator/=(I i) { raw /= (int32)i; return *this; }
};

FX_INLINE Real operator+(Real a, Real b) { a += b; return a; }
FX_INLINE Real operator-(Real a, Real b) { a -= b; return a; }
FX_INLINE Real operator*(Real a, Real b) { a *= b; return a; }
FX_INLINE Real operator/(Real a, Real b) { return Real::FromRaw(DivRaw(a.raw, b.raw)); }
// int operands: no shift-and-multiply needed
template<Integer I> FX_INLINE Real operator*(Real a, I i) { a *= i; return a; }
template<Integer I> FX_INLINE Real operator*(I i, Real a) { a *= i; return a; }
template<Integer I> FX_INLINE Real operator/(Real a, I i) { a /= i; return a; }

constexpr bool operator==(Real a, Real b) { return a.raw == b.raw; }
constexpr bool operator!=(Real a, Real b) { return a.raw != b.raw; }
constexpr bool operator< (Real a, Real b) { return a.raw <  b.raw; }
constexpr bool operator<=(Real a, Real b) { return a.raw <= b.raw; }
constexpr bool operator> (Real a, Real b) { return a.raw >  b.raw; }
constexpr bool operator>=(Real a, Real b) { return a.raw >= b.raw; }

// ---- Wide: int64 Q32.32 for squares, dot products, accumulators ---------
struct Wide
{
	int64 raw;
	Wide() = default;
	// Only Real converts to Wide implicitly. Literals and ints go to Real,
	// so `w < 0.01f` and `w * 4` pick the mixed overloads below unambiguously.
	constexpr Wide(Real r) : raw((int64)r.raw * 65536) {}
	static constexpr Wide FromRaw(int64 r) { Wide w(0); w.raw = r; return w; }
	// Narrowing back to Real (floor) saturates; trapped under NGAGE_FX_CHECK.
	// Build with -DFX_AUDIT_WIDE to make this conversion explicit: every place a
	// Wide (a squared distance) silently lands in a Real becomes a compile error.
#ifdef FX_AUDIT_WIDE
	explicit
#endif
	FX_INLINE operator Real() const { FX_CHECK_RANGE(raw >> 16, "wide->real"); return Real::FromRaw(Sat32(raw >> 16)); }
	FX_INLINE Wide &operator+=(Wide o) { raw += o.raw; return *this; }
	FX_INLINE Wide &operator-=(Wide o) { raw -= o.raw; return *this; }
};
FX_INLINE Wide operator+(Wide a, Wide b) { return Wide::FromRaw(a.raw + b.raw); }
FX_INLINE Wide operator-(Wide a, Wide b) { return Wide::FromRaw(a.raw - b.raw); }
FX_INLINE Wide operator-(Wide a) { return Wide::FromRaw(-a.raw); }
// Wide * Real -> Wide without a 128-bit product: split the Wide into
// 32-bit halves. Exact to one step of Q32.32.
FX_INLINE Wide operator*(Wide a, Real b)
{
	bool neg = (a.raw < 0) != (b.raw < 0);
	uint64 ua = a.raw < 0 ? (uint64)-a.raw : (uint64)a.raw;
	uint64 ub = b.raw < 0 ? (uint64)-(int64)b.raw : (uint64)b.raw;
	uint64 r = (((ua >> 32) * ub) << 16) + (((ua & 0xffffffffu) * ub) >> 16);
	return Wide::FromRaw(neg ? -(int64)r : (int64)r);
}
FX_INLINE Wide operator*(Real b, Wide a) { return a * b; }
template<Integer I> FX_INLINE Wide operator*(Wide a, I i) { return Wide::FromRaw(a.raw * (int64)i); }
FX_INLINE Wide operator+(Wide a, Real b) { return a + Wide(b); }
FX_INLINE Wide operator+(Real a, Wide b) { return Wide(a) + b; }
FX_INLINE Wide operator-(Wide a, Real b) { return a - Wide(b); }
FX_INLINE Wide operator-(Real a, Wide b) { return Wide(a) - b; }
Real DivWide(Wide a, Real b);            // Wide / Real -> Real (saturating)
Real RatioWide(Wide a, Wide b);          // Wide / Wide -> Real (saturating), e.g. dot/lensq

// Dividing several values by one divisor (vector / scalar) for the cost of
// one reciprocal, at DivRaw precision. Multiplying by a Real reciprocal
// instead loses precision fast: 1/400 is only 164 steps of Q16.16.
struct Divisor { uint32 y; int s; bool neg, zero; };
Divisor MakeDivisor(int32 b);
FX_INLINE int32 DivBy(int32 a, const Divisor &d)
{
	if(d.zero) return a >= 0 ? 0x7fffffff : -0x7fffffff;
	bool neg = (a < 0) != d.neg;
	uint32 ua = a < 0 ? (uint32)-a : (uint32)a;
	uint64 q = ((uint64)ua * d.y + ((uint64)1 << (d.s - 1))) >> d.s;
	int32 r = q > 0x7fffffffu ? 0x7fffffff : (int32)q;
	return neg ? -r : r;
}
FX_INLINE Real operator/(Wide a, Real b) { return DivWide(a, b); }
FX_INLINE Wide MulWide(Real a, Real b) { return Wide::FromRaw((int64)a.raw * b.raw); }   // exact
FX_INLINE Wide Sqr(Real a) { return MulWide(a, a); }
// a0*b0 + a1*b1 + a2*b2 accumulated in 64 bits, shifted once (3x SMLAL + 1
// shift instead of 3x SMULL+shift). More accurate than three Real products.
FX_INLINE Real Dot3(Real a0, Real b0, Real a1, Real b1, Real a2, Real b2)
{
	int64 acc = (int64)a0.raw * b0.raw + (int64)a1.raw * b1.raw + (int64)a2.raw * b2.raw;
	acc += 0x8000;
	FX_CHECK_RANGE(acc >> 16, "dot3");
	return Real::FromRaw((int32)(acc >> 16));
}
FX_INLINE Real Dot2(Real a0, Real b0, Real a1, Real b1)
{
	int64 acc = (int64)a0.raw * b0.raw + (int64)a1.raw * b1.raw;
	acc += 0x8000;
	FX_CHECK_RANGE(acc >> 16, "dot2");
	return Real::FromRaw((int32)(acc >> 16));
}
constexpr bool operator< (Wide a, Wide b) { return a.raw <  b.raw; }
constexpr bool operator<=(Wide a, Wide b) { return a.raw <= b.raw; }
constexpr bool operator> (Wide a, Wide b) { return a.raw >  b.raw; }
constexpr bool operator>=(Wide a, Wide b) { return a.raw >= b.raw; }
constexpr bool operator==(Wide a, Wide b) { return a.raw == b.raw; }
constexpr bool operator!=(Wide a, Wide b) { return a.raw != b.raw; }
// mixed comparisons resolve without narrowing
constexpr bool operator< (Wide a, Real b) { return a < Wide(b); }
constexpr bool operator> (Wide a, Real b) { return a > Wide(b); }
constexpr bool operator<=(Wide a, Real b) { return a <= Wide(b); }
constexpr bool operator>=(Wide a, Real b) { return a >= Wide(b); }
constexpr bool operator< (Real a, Wide b) { return Wide(a) < b; }
constexpr bool operator> (Real a, Wide b) { return Wide(a) > b; }
constexpr bool operator<=(Real a, Wide b) { return Wide(a) <= b; }
constexpr bool operator>=(Real a, Wide b) { return Wide(a) >= b; }
// without these, `w != 0.0f` narrowed the Wide to Real (saturating; a trap
// under NGAGE_FX_CHECK for squared ranges like 400^2)
constexpr bool operator==(Wide a, Real b) { return a == Wide(b); }
constexpr bool operator!=(Wide a, Real b) { return a != Wide(b); }
constexpr bool operator==(Real a, Wide b) { return Wide(a) == b; }
constexpr bool operator!=(Real a, Wide b) { return Wide(a) != b; }

// ---- constants -----------------------------------------------------------
constexpr Real kZero    = Real::FromRaw(0);
constexpr Real kOne     = Real::FromRaw(0x10000);
constexpr Real kHalf    = Real::FromRaw(0x8000);
constexpr Real kPi      = Real::FromRaw(205887);
constexpr Real kTwoPi   = Real::FromRaw(411775);
constexpr Real kHalfPi  = Real::FromRaw(102944);
constexpr Real kEpsilon = Real::FromRaw(1);
constexpr Real kMax     = Real::FromRaw(0x7fffffff);
constexpr Real kMin     = Real::FromRaw(-0x7fffffff);

// ---- elementary functions --------------------------------------------------
// Kept in fx::fn so that argument-dependent lookup does not find them next
// to the engine's global Sin/Cos/Sqrt wrappers (ADL ignores using-directives).
namespace fn {
FX_INLINE Real Abs(Real a)  { return Real::FromRaw(a.raw < 0 ? -a.raw : a.raw); }
FX_INLINE Real Min(Real a, Real b) { return a < b ? a : b; }
FX_INLINE Real Max(Real a, Real b) { return a > b ? a : b; }
FX_INLINE Real Clamp(Real v, Real lo, Real hi) { return v < lo ? lo : (v > hi ? hi : v); }
FX_INLINE Real Floor(Real a) { return Real::FromRaw(a.raw & ~0xffff); }
FX_INLINE Real Ceil(Real a)  { return Real::FromRaw((a.raw + 0xffff) & ~0xffff); }
FX_INLINE Real Frac(Real a)  { return Real::FromRaw(a.raw & 0xffff); }
FX_INLINE Real Lerp(Real a, Real b, Real t) { return a + (b - a) * t; }
FX_INLINE Real Fmac(Real a, Real b, Real c) { return a * b + c; }
FX_INLINE Real Recip(Real a) { return Real::FromRaw(RecipRaw(a.raw)); }

FX_INLINE Real Sqrt(Real a)      { return Real::FromRaw(a.raw > 0 ? SqrtRaw((uint32)a.raw) : 0); }
FX_INLINE Real Sqrt(Wide a)      { uint32 r = a.raw > 0 ? IsqrtU64((uint64)a.raw) : 0; return Real::FromRaw(r > 0x7fffffffu ? 0x7fffffff : (int32)r); }   // sqrt of Q32.32 = Q16.16
FX_INLINE Real RecipSqrt(Real a) { return Real::FromRaw(a.raw > 0 ? RsqrtRaw((uint32)a.raw) : 0x7fffffff); }
FX_INLINE Real RecipSqrt(Wide a) { return Real::FromRaw(a.raw > 0 ? RsqrtRaw64((uint64)a.raw) : 0x7fffffff); }

// Radians -> binary angle (2^32 per turn). 683565276 = 2^32 / (2*pi), Q16.
FX_INLINE uint32 ToBinAngle(Real rad) { return (uint32)(((int64)rad.raw * 683565276LL) >> 16); }

FX_INLINE int32 SinBin(uint32 ba)
{
	uint32 quad = ba >> 30;
	uint32 p = ba & 0x3fffffffu;
	if(quad & 1) p = 0x40000000u - p;
	uint32 i = p >> 22;                 // 0..256
	int32 f = (int32)((p >> 6) & 0xffff);
	int32 a = lut::kSin[i];
	int32 v = i < 256 ? a + (int32)(((int64)(lut::kSin[i + 1] - a) * f) >> 16) : a;
	return (quad & 2) ? -v : v;
}

FX_INLINE Real Sin(Real r) { return Real::FromRaw(SinBin(ToBinAngle(r))); }
FX_INLINE Real Cos(Real r) { return Real::FromRaw(SinBin(ToBinAngle(r) + 0x40000000u)); }
struct SinCosPair { Real first, second; };
FX_INLINE SinCosPair SinCos(Real r)
{
	uint32 ba = ToBinAngle(r);
	SinCosPair p = { Real::FromRaw(SinBin(ba)), Real::FromRaw(SinBin(ba + 0x40000000u)) };
	return p;
}
FX_INLINE Real Tan(Real r)  { SinCosPair p = SinCos(r); return p.first / p.second; }
FX_INLINE Real Atan2(Real y, Real x) { return Real::FromRaw(Atan2Raw(y.raw, x.raw)); }
FX_INLINE Real Atan(Real x) { return Atan2(x, kOne); }
FX_INLINE Real Asin(Real x)
{
	x = Clamp(x, -kOne, kOne);
	return Atan2(x, Sqrt(kOne - x * x));
}
FX_INLINE Real Acos(Real x)
{
	x = Clamp(x, -kOne, kOne);
	return Atan2(Sqrt(kOne - x * x), x);
}
FX_INLINE Real Exp2(Real a) { return Real::FromRaw(Exp2Raw(a.raw)); }
FX_INLINE Real Log2(Real a) { return Real::FromRaw(Log2Raw(a.raw)); }
FX_INLINE Real Exp(Real a)  { return Exp2(a * Real(1.4426950408889634)); }
FX_INLINE Real Log(Real a)  { return Log2(a) * Real(0.6931471805599453); }
// x^y for x > 0 (GTA uses it for frame-rate independent damping)
// Near 1 (|x-1| <= 1/8, the per-frame damping factors 0.97..0.99999) the
// log/exp go through 32-bit-fraction series instead: Log2 of 0.9999 has
// only ~10 significant steps in Q16.16.
FX_INLINE Real Pow(Real x, Real y) { return Real::FromRaw(PowRaw(x.raw, y.raw)); }
} // namespace fn
using namespace fn;

// Text without floating point: writes e.g. "-12.345"
int Format(char *buf, int size, Real v, int decimals);
// Decimal text -> Real without floating point (replaces strtod/atof in the
// data loaders): optional spaces and sign, digits, '.', digits, optional
// e/E exponent. Rounded to nearest; saturates at +-32767.99998.
// *end (if given) points past the number, or at s if there was none.
Real ParseReal(const char *s, const char **end = nullptr);
// IEEE-754 single-precision bit pattern -> Real, integer only (for float
// fields in binary game files). Rounded; saturates; NaN -> 0.
Real FromFloatBits(uint32 bits);

} // namespace fx
