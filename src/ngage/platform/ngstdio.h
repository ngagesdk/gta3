// ngstdio.h - bounded string formatting for the N-Gage.
//
// Symbian 6.1's C library (ESTLIB) has sprintf/vsprintf but no snprintf or
// vsnprintf. ngstdio.c provides ng_snprintf/ng_vsnprintf (C99 semantics:
// always NUL-terminates when size > 0, returns the length the full output
// would have) and, on the device only, exports them as snprintf/vsnprintf.
// The PC build keeps the C library's versions; the ng_ names exist on both
// so tests/ngage/test_ngstdio.cpp can compare them against glibc.
//
// Conversions: d i u o x X c s p %, flags - 0 + space #, width and precision
// (also *), length hh h l ll z j t. No floating point: %f/%e/%g print "?"
// (the port has no floats; a leftover one should be visible, not crash).
#pragma once
#include <stdarg.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int ng_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int ng_snprintf(char *buf, size_t size, const char *fmt, ...);

#ifdef __SYMBIAN32__
int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int snprintf(char *buf, size_t size, const char *fmt, ...);
#endif

#ifdef __cplusplus
}
#endif
