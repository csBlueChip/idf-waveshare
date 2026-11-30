#pragma once

/*
 * Dev-mode password (the game engine's !!DEVMODE <password>, GAME_API.txt).
 * NV game.devpwd if it is set, else derived from the firmware version:
 *   version x.y.z written x.yy.zzz, dots removed, 1 added to every digit,
 *   then each running sum as a symbol: A=1 .. Z=26, 0=27 .. 9=36, A=37 ...
 *   e.g. 0.7.92 -> 0.07.092 -> 007092 -> 1 1 8 1 10 3 -> sums 1 2 10 11 21 24
 *   -> ABJKUX
 * Either is accepted in upper or lower case. Not a secret (the version is
 * shown on the Wait screen): it only keeps players from stumbling in.
 */

#include <stdbool.h>
#include <stddef.h>

/* The password derived from version ("0.7.92"); "" if version is not x.y.z. */
void devPassword(const char *version, char *out, size_t n);

/* pw is the dev-mode password (NV game.devpwd, else the derived one). */
bool devPasswordOk(const char *pw);
