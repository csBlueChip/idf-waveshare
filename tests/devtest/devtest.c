/* PC test of the dev-mode password derivation (src/devpwd.c). Run by
 * tests/scrtest/run.sh. */
#include <stdio.h>
#include "devpwd.h"

int main(void)
{
	static const char *v[] = { "0.7.92", "0.7.93", "1.0.0", "0.0.0", "9.99.999", "10.1.1", "0.7", "x", NULL };
	char out[32];
	for (int i = 0; v[i]; i++) {
		devPassword(v[i], out, sizeof(out));
		printf("%-9s %s\n", v[i], out[0] ? out : "(none)");
	}
	devPassword("0.7.92", out, 4);
	printf("short buffer: %s\n", out);
	return 0;
}
