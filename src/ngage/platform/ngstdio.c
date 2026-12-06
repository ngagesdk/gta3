/* ngstdio.c - bounded string formatting for the N-Gage (see ngstdio.h). */
#include "ngstdio.h"

typedef unsigned long long ng_umax;

struct ng_out { char *buf; size_t size; size_t len; };

static void put(struct ng_out *o, char c)
{
	if (o->len + 1 < o->size) o->buf[o->len] = c;
	o->len++;
}

static void pad(struct ng_out *o, char c, int n)
{
	while (n-- > 0) put(o, c);
}

/* Digits of v in base (2..16), least significant first; returns the count. */
static int digits(char *tmp, ng_umax v, unsigned base, int upper)
{
	const char *dig = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	int n = 0;
	/* 64-bit division is a library call on ARMv4T; split into 32-bit steps when possible */
	while (v > 0xFFFFFFFFull) { tmp[n++] = dig[v % base]; v /= base; }
	{
		unsigned long w = (unsigned long)v;
		while (w) { tmp[n++] = dig[w % base]; w /= base; }
	}
	return n;
}

int ng_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
	struct ng_out o;
	o.buf = buf; o.size = size; o.len = 0;

	for (; *fmt; fmt++) {
		int left = 0, zero = 0, plus = 0, space = 0, alt = 0;
		int width = 0, prec = -1, lng = 0;	/* lng: -2 hh, -1 h, 0 int, 1 l, 2 ll/j, 3 size_t/ptrdiff_t */
		char conv;

		if (*fmt != '%') { put(&o, *fmt); continue; }
		fmt++;
		for (;; fmt++) {
			if (*fmt == '-') left = 1;
			else if (*fmt == '0') zero = 1;
			else if (*fmt == '+') plus = 1;
			else if (*fmt == ' ') space = 1;
			else if (*fmt == '#') alt = 1;
			else break;
		}
		if (*fmt == '*') {
			width = va_arg(ap, int);
			if (width < 0) { left = 1; width = -width; }
			fmt++;
		} else {
			while (*fmt >= '0' && *fmt <= '9') width = width * 10 + (*fmt++ - '0');
		}
		if (*fmt == '.') {
			fmt++;
			if (*fmt == '*') { prec = va_arg(ap, int); if (prec < 0) prec = -1; fmt++; }
			else { prec = 0; while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0'); }
		}
		if (*fmt == 'h') { lng = -1; fmt++; if (*fmt == 'h') { lng = -2; fmt++; } }
		else if (*fmt == 'l') { lng = 1; fmt++; if (*fmt == 'l') { lng = 2; fmt++; } }
		else if (*fmt == 'j') { lng = 2; fmt++; }
		else if (*fmt == 'z' || *fmt == 't') { lng = 3; fmt++; }
		conv = *fmt;
		if (!conv) break;

		switch (conv) {
		case '%':
			put(&o, '%');
			break;
		case 'c': {
			char c = (char)va_arg(ap, int);
			if (!left) pad(&o, ' ', width - 1);
			put(&o, c);
			if (left) pad(&o, ' ', width - 1);
			break;
		}
		case 's': {
			const char *s = va_arg(ap, const char *);
			int n = 0;
			if (!s) s = "(null)";
			while (s[n] && (prec < 0 || n < prec)) n++;
			if (!left) pad(&o, ' ', width - n);
			{ int i; for (i = 0; i < n; i++) put(&o, s[i]); }
			if (left) pad(&o, ' ', width - n);
			break;
		}
		case 'd': case 'i': case 'u': case 'o': case 'x': case 'X': case 'p': {
			char tmp[24], sign = 0;
			const char *prefix = "";
			unsigned base = 10;
			ng_umax v;
			int n, zeros, total;

			if (conv == 'p') {
				v = (ng_umax)(size_t)va_arg(ap, void *);
				base = 16; prefix = "0x";
			} else if (conv == 'd' || conv == 'i') {
				long long s;
				switch (lng) {
				case -2: s = (signed char)va_arg(ap, int); break;
				case -1: s = (short)va_arg(ap, int); break;
				case 0:  s = va_arg(ap, int); break;
				case 1:  s = va_arg(ap, long); break;
				case 3:  s = (long long)va_arg(ap, ptrdiff_t); break;
				default: s = va_arg(ap, long long); break;
				}
				if (s < 0) { sign = '-'; v = (ng_umax)0 - (ng_umax)s; }
				else { v = (ng_umax)s; if (plus) sign = '+'; else if (space) sign = ' '; }
			} else {
				switch (lng) {
				case -2: v = (unsigned char)va_arg(ap, unsigned); break;
				case -1: v = (unsigned short)va_arg(ap, unsigned); break;
				case 0:  v = va_arg(ap, unsigned); break;
				case 1:  v = va_arg(ap, unsigned long); break;
				case 3:  v = va_arg(ap, size_t); break;
				default: v = va_arg(ap, unsigned long long); break;
				}
				if (conv == 'o') base = 8;
				else if (conv == 'x' || conv == 'X') base = 16;
				if (alt && v != 0 && base == 16) prefix = conv == 'X' ? "0X" : "0x";
			}

			n = (prec == 0 && v == 0) ? 0 : digits(tmp, v, base, conv == 'X');
			if (n == 0 && prec != 0) tmp[n++] = '0';
			zeros = prec > n ? prec - n : 0;
			if (conv == 'o' && alt && zeros == 0 && (n == 0 || tmp[n - 1] != '0')) zeros = 1;
			{ const char *p; int plen = 0; for (p = prefix; *p; p++) plen++;
			  total = n + zeros + plen + (sign ? 1 : 0);
			  if (zero && !left && prec < 0 && width > total) { zeros += width - total; total = width; }
			  if (!left) pad(&o, ' ', width - total);
			  if (sign) put(&o, sign);
			  for (p = prefix; *p; p++) put(&o, *p); }
			pad(&o, '0', zeros);
			while (n > 0) put(&o, tmp[--n]);
			if (left) pad(&o, ' ', width - total);
			break;
		}
		case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': case 'a': case 'A':
			(void)va_arg(ap, double);	/* consume it; no floating point on the N-Gage */
			put(&o, '?');
			break;
		case 'n':
			(void)va_arg(ap, int *);	/* not supported */
			break;
		default:	/* unknown conversion: print it as written */
			put(&o, '%'); put(&o, conv);
			break;
		}
	}

	if (size > 0) buf[o.len < size ? o.len : size - 1] = '\0';
	return (int)o.len;
}

int ng_snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = ng_vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return n;
}

#ifdef __SYMBIAN32__
int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap)
{
	return ng_vsnprintf(buf, size, fmt, ap);
}

int snprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = ng_vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return n;
}
#endif
