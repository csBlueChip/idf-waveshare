#pragma once

/*
 * gameStdout() conversion of GAME_M_OUT copies (game.h section 3): the
 * portable core, also built for the PC test (tests/gametest).
 *   colour  NONE: SGR codes removed; ANSI: every escape kept; IPN / IPL: SGR
 *           -> \iN \i9N \pN \p9N / \iL \ilL \pL \plL, resets -> \ip \id \pd;
 *           other escape sequences removed (except ANSI).
 *   gfx     GC: glyph markers -> \gX; UTF8 / ASCII: markers are turned into
 *           glyphs by the caller first (glyph.c tables); any left -> ASCII.
 *   esc     a literal \ -> \\ when codes are written (IPN / IPL / GC);
 *           DOUBLE: then every \ doubled.
 */

#include "game.h"

/* DEC line drawing sent as it is (ESC ( 0 ... ESC ( B, e.g. by gprintRaw):
 * the built-in dec table's characters (l w k t n u m v j q x a) -> glyph
 * markers, the ESC ( x sequences removed; other characters kept. Run before
 * the glyph table and gameOutConv (not for colour ANSI: kept as sent).
 * NULL = text has no ESC ( 0 (or out of memory): use it as it is. */
char *gameOutDec(const char *text);

/* text -> a malloc'd copy (NULL = out of memory). */
char *gameOutConv(const char *text, gameColour_t colour, gameGfx_t gfx, gameEsc_t esc);
