#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/*
 * Command parser - transport independent.
 *   - '#' starts a comment to end of line ("\#" or a '#' inside quotes is not
 *     a comment; it is passed on for the command, e.g. TEXT prints '#').
 *     Blank/comment-only lines are ignored silently.
 *   - Line is split on spaces/tabs.
 *   - Command names are case-insensitive.
 *   - Handlers receive only the arguments (argv[0] = first arg, not the name).
 *   - Handler returns NULL on success (parser replies "OK"),
 *     or an error string (parser replies "ERR <string>").
 */

#define CMD_MAX_COMMANDS  64
#define CMD_MAX_ARGS      18
#define CMD_LINE_MAX      200

/* Sends text back to whoever issued the command (BLE, UART, ...). */
typedef void (*cmdReply_t)(const char *text);

typedef const char *(*cmdHandler_t)(int argc, char *argv[], cmdReply_t reply);

/* HELP groups, in HELP order. A new group: an entry here and its name in
 * s_groupNames (cmd.c), same place. */
typedef enum {
	CMD_G_SYSTEM, CMD_G_CONSOLE, CMD_G_OUTPUT, CMD_G_FILE, CMD_G_SCREEN,
	CMD_G_DRAW, CMD_G_TEXTBOX, CMD_G_SENSORS, CMD_G_HARDWARE, CMD_G_SCRIPTS,
	CMD_GROUPS
} cmdGroup_t;

/* Clear registry and register built-in commands (HELP). */
esp_err_t cmdInit(void);

/* Register a command in a HELP group. help = one line per form, '\n'
 * between them, each "form - what it does", e.g.
 *   "LED colour - set LED colour (r,g,b or RRGGBB)"
 *   "STOP - stop the script\nSTOP NOW - stop, and cut a long command short"
 * HELP colours the form: the command, the first keyword after it (capitals
 * and '|' only, not in [ ]), the other arguments; the text after " - ". */
esp_err_t cmdRegister(const char *name, cmdGroup_t group, int minArgs, int maxArgs,
                      cmdHandler_t handler, const char *help);

/* Raw handler: receives the rest of the line after the command name and ONE
 * separating space/tab, untouched (further spaces preserved; trailing blanks
 * and the comment are already removed). Same return rules. */
typedef const char *(*cmdRawHandler_t)(const char *args, cmdReply_t reply);

/* Register a raw command (no tokenising, e.g. TEXT). */
esp_err_t cmdRegisterRaw(const char *name, cmdGroup_t group, cmdRawHandler_t handler, const char *help);

/* A lock for a group's commands: fn(true) before a command of group g runs,
 * fn(false) after it (and the post hook). Two commands of the same locked
 * group never overlap; commands of other groups can run meanwhile. Set by
 * the module that owns the resource (lcd.c: SCREEN, DRAW, TEXTBOX). */
typedef void (*cmdLockFn_t)(bool take);
void cmdSetGroupLock(cmdGroup_t g, cmdLockFn_t fn);

/* Optional function run after every executed command (e.g. screen update). */
typedef void (*cmdPostHook_t)(void);
esp_err_t cmdSetPostHook(cmdPostHook_t hook);

/* Optional gate run before every command: return NULL to allow it, or the
 * error text to refuse it ("ERR text"). E.g. the SD manager's exclusive mode. */
typedef const char *(*cmdGate_t)(int argc, char *argv[]);
void cmdSetGate(cmdGate_t gate);

/* Reject all further commands ("ERR commands disabled") until reboot. */
void cmdDisable(void);

/* Registered commands: count and the name of entry i (0..count-1), in
 * registration order. */
int         cmdCount(void);
const char *cmdName(int i);

/* A command of that name is registered. */
bool cmdExists(const char *name);

/* Parse and run one line (no trailing newline). Empty lines are ignored. */
void cmdExecute(const char *line, cmdReply_t reply);

/* Strict 0..255 decimal parse. Rejects empty, sign, non-digits, overflow. */
bool cmdParseU8(const char *str, uint8_t *out);

/* A colour as one word: "0" (black), "r,g,b" (three 0..255 decimals), "RRGGBB" (exactly
 * six hex digits, either case; a 6-digit word is always hex) or "@h,s,l"
 * (HSL: h 0..359, s and l 0..100 %, whole decimals; converted to the nearest
 * RGB888). */
bool cmdParseColour(const char *str, uint8_t rgb[3]);
#define CMD_COLOUR_ERR	"colour must be 0, r,g,b, RRGGBB or @h,s,l"

/* Strict signed decimal parse within min..max. Optional leading '-'. */
bool cmdParseInt(const char *str, int min, int max, int *out);
