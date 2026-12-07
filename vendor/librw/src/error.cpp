#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#ifdef __SYMBIAN32__
#include "ngstdio.h"	// ESTLIB has no vsnprintf: gta3_fx provides it (src/ngage/platform)
#endif

#include "rwbase.h"
#include "rwerror.h"

namespace rw {

static Error error;

void
setError(Error *e)
{
	error = *e;
}

Error*
getError(Error *e)
{
	*e = error;
	error.plugin = 0;
	error.code = 0;
	return e;
}

#define ECODE(c, s) s

const char *errstrs[] = {
	"No error",
#include "base.err"
};

#undef ECODE

#ifdef __SYMBIAN32__
extern "C" void ngshell_debug(const char *message);	// ngshell_symbian.cpp: also E:\\gta3\\trace.txt
#endif

void
logLine(const char *fmt, ...)
{
	char line[320];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	for(size_t n = strlen(line); n > 0 && (line[n-1] == '\n' || line[n-1] == '\r'); n--)
		line[n-1] = '\0';
#ifdef __SYMBIAN32__
	ngshell_debug(line);
#else
	fprintf(stderr, "%s\n", line);
#endif
}

char*
dbgsprint(uint32 code, ...)
{
	va_list ap;
	static char strbuf[512];

	if(code & 0x80000000)
		code &= ~0x80000000;
	va_start(ap, code);
	vsprintf(strbuf, errstrs[code], ap);
	va_end(ap);
	return strbuf;
}

}
