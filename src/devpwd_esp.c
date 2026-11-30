/* devPasswordOk on the board: NV game.devpwd, else the derived password. */
#include "devpwd.h"

#include <strings.h>
#include "esp_app_desc.h"
#include "nv.h"

bool devPasswordOk(const char *pw)
{
	char        derived[32];
	const char *want = nvGet("game.devpwd");
	if (!want || !*want) {
		devPassword(esp_app_get_description()->version, derived, sizeof(derived));
		want = derived;
	}
	return pw && *want && strcasecmp(pw, want) == 0;
}
