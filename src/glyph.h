#pragma once

/*
 * Text graphics for the UI: glyph markers (ansi.h) -> the bytes of a table.
 *
 * Tables: built in ascii, dec (VT100 line drawing) and utf8 (= utf8:dbl.thn.50);
 * more in a .cfg file in SD:/sys (default graphics.cfg):
 *   [ascii] [dec] [utf8:variant]       variant 1..26 chars
 *   [utf8=utf8:dbl.thn.50]             alias line
 *   7=\xE2\x94\x8C  8=...              code=bytes, split on space / new line;
 *                                      bytes: \xHH, \e (ESC), \\, others as is
 *   # comment                          '#' + space or '#' at the end of a line
 * Only the active UI's table is held (read when needed). A code missing from
 * a table, or an unknown table, gives ascii; utf8:x with x missing gives the
 * built-in utf8.
 *
 * NV <dev>.gfx.ui (uart usb telnet ble): ascii | dec | utf8 | utf8:variant.
 * The web UI uses utf8 (GFX MODE can change it for the session).
 *
 * Commands registered by glyphInit():
 *   GFX                         uart:ascii usb:ascii telnet:ascii web:utf8 ble:ascii
 *   GFX UART|USB|TELNET|BLE name   store in NV
 *   GFX MODE name               the current UI, this session only
 *                               (both: name a built-in or a table of the
 *                               loaded file, else ERR)
 *   GFX LOAD [file[.cfg]]       use SD:/sys/file (default graphics.cfg);
 *                               bad lines: warnings
 *   GFX SHOW file[.gfx] [name]  SD:/images/file.gfx: its section names on one
 *                               line, or section name printed by its type:
 *                               [txt|name] (PRINT escapes), [gfx|name]
 *                               (PRINTG), [utf8|name] (ansiUtf8Shapes),
 *                               ended by [/name]
 */

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#define GLYPH_NAME_MAX	31	/* "utf8:" + 26 */

/* Register GFX. */
esp_err_t glyphInit(void);

/* name is ascii | dec | utf8 | utf8:variant (variant 1..26 of A-Z a-z 0-9 . _ -). */
bool glyphNameOk(const char *name);

/* text with markers -> a malloc'd copy with ui's glyphs (uiIf_t), or NULL if
 * text has no markers (send it as it is) or out of memory (markers become
 * ASCII in place is the caller's fallback). */
char *glyphApply(const char *text, int ui);

/* As glyphApply with the table called name (ascii, utf8, ...) instead of a
 * UI's; its own cache, so the UI's table stays loaded. */
char *glyphApplyTable(const char *text, const char *name);

/* Table name of the current UI ($.gfx); ascii with no client. */
const char *glyphActiveName(void);

/* A UI session ended: GFX MODE no longer applies. */
void glyphSessionEnd(void);
