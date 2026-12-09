// test_ngstdio.cpp - ng_snprintf (the N-Gage's snprintf, src/ngage/platform/ngstdio.c)
// must match the C library's snprintf for every format the engine can use.
#include "ngstdio.h"
#include <stdio.h>
#include <string.h>
#include <stdint.h>

static int failures = 0, checks = 0;

#define CHECK(size, ...) do {                                                   \
	char a[64], b[64];                                                          \
	memset(a, 'X', sizeof(a)); memset(b, 'X', sizeof(b));                       \
	int na = ng_snprintf(a, size, __VA_ARGS__);                                 \
	int nb = snprintf(b, size, __VA_ARGS__);                                    \
	checks++;                                                                   \
	if (na != nb || memcmp(a, b, sizeof(a)) != 0) {                             \
		failures++;                                                             \
		printf("FAIL line %d: size %d, %s: ng %d \"%.*s\" libc %d \"%.*s\"\n",   \
		       __LINE__, (int)(size), #__VA_ARGS__, na, (int)sizeof(a), a,     \
		       nb, (int)sizeof(b), b);                                          \
	}                                                                           \
} while (0)

int main()
{
	const size_t sizes[] = { 64, 8, 1, 0 };
	for (size_t s : sizes) {
		char *dummy = nullptr; (void)dummy;
		size_t z = s;
		CHECK(z, "%saudio/%s.wav", "E:\\gta3\\", "HEAD");
		CHECK(z, "%d X %d X %d", 176, 208, 12);
		CHECK(z, "%s", "version tag");
		CHECK(z, "plain text, no conversions");
		CHECK(z, "%d %i %u", -42, 0, 4000000000u);
		CHECK(z, "%x %X %o %#x %#X %#o %#o", 0xbeefu, 0xbeefu, 8u, 255u, 255u, 8u, 0u);
		CHECK(z, "[%5d] [%-5d] [%05d] [%+d] [% d] [%+05d]", 42, 42, 42, 42, 42, -42);
		CHECK(z, "[%.3d] [%8.3d] [%-8.3d] [%.0d] [%5.0d]", 7, 7, 7, 0, 0);
		// '0' with a precision is ignored; a non-literal format keeps -Wformat quiet about it
		const char *zero_prec = "[%08.3d]";
		CHECK(z, zero_prec, 7);
		CHECK(z, "[%10s] [%-10s] [%.2s] [%*s] [%-*s] [%.*s]", "abc", "abc", "abc", 6, "ab", 6, "ab", 1, "ab");
		CHECK(z, "[%c] [%3c] [%-3c] %%", 'a', 'b', 'c');
		CHECK(z, "%ld %lu %lld %llu", -123456789L, 123456789UL, -1234567890123LL, 18446744073709551615ULL);
		CHECK(z, "%hhd %hhu %hd %hu", 300, 300, 70000, 70000);
		CHECK(z, "%zu %zd", (size_t)12345, (ptrdiff_t)-12345);
		CHECK(z, "%llx %llX %llo", 0x123456789abcdefULL, 0xfedcba987654321ULL, 01234567012345670ULL);
		CHECK(z, "%d %d", INT32_MIN, INT32_MAX);
		CHECK(z, "%lld %lld", (long long)INT64_MIN, (long long)INT64_MAX);
		CHECK(z, "%*d|%-*d|%*d", 4, 1, 4, 2, -4, 3);
		CHECK(z, "%s", "");
	}
	// %p: glibc prints "0x..." too, except for NULL ("(nil)")
	{
		char a[32]; int v;
		ng_snprintf(a, sizeof(a), "%p", (void *)&v);
		char b[32]; snprintf(b, sizeof(b), "%p", (void *)&v);
		checks++; if (strcmp(a, b)) { failures++; printf("FAIL %%p: %s vs %s\n", a, b); }
	}
	// no floating point: "?" and the argument list stays in step
	{
		char a[32];
		int n = ng_snprintf(a, sizeof(a), "%d %f %d", 1, 2.5, 3);
		checks++; if (n != 5 || strcmp(a, "1 ? 3")) { failures++; printf("FAIL %%f: \"%s\" %d\n", a, n); }
	}
	// return value is the full length when truncated, buffer untouched for size 0
	{
		char a[4] = { 'X', 'X', 'X', 'X' };
		int n = ng_snprintf(a, 0, "hello");
		checks++; if (n != 5 || a[0] != 'X') { failures++; printf("FAIL size 0\n"); }
	}
	printf("ngstdio: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
