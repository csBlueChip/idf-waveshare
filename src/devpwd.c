#include "devpwd.h"

#include <stdio.h>
#include <string.h>

#define DEV_SYMBOLS	"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"

void devPassword(const char *version, char *out, size_t n)
{
	unsigned x, y, z;
	char     digits[32];
	size_t   o = 0;
	int      sum = 0;

	if (n == 0) {
		return;
	}
	out[0] = '\0';
	if (sscanf(version, "%u.%u.%u", &x, &y, &z) != 3) {
		return;
	}
	snprintf(digits, sizeof(digits), "%u%02u%03u", x, y, z);	/* x.yy.zzz without dots */
	for (const char *d = digits; *d && o + 1 < n; d++) {
		sum += (*d - '0') + 1;
		out[o++] = DEV_SYMBOLS[(sum - 1) % 36];
	}
	out[o] = '\0';
}
