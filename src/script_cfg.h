#pragma once

/* Script language limits (see SCRIPTING.txt section 15). One place to tweak. */

#define SCR_LINE_MAX		200		/* source line / command after substitution */
#define SCR_FILE_MAX		(32 * 1024)	/* a file plus its INSERTs */
#define SCR_INSERT_DEPTH	4
#define SCR_BLOCK_MAX		8		/* IF / LOOP / SWITCH nesting */
#define SCR_STACK_DEF		8		/* call depth (.STACK n) */
#define SCR_STACK_MAX		32
#define SCR_LOCALS		64		/* per call */
#define SCR_GLOBALS		64
#define SCR_NAME_MAX		15		/* variable / function / label / constant */
#define SCR_VAL_MAX		512		/* value length (longer text is cut) */
#define SCR_EVQ			16		/* event queue */
#define SCR_TIMERS		6	/* = TIMER_MAX_SCRIPT (timer.h) */
#define SCR_CONSTS		32
#define SCR_FNAME_MAX		31		/* script / data file name, without extension */
#define SCR_SYS_PREFIX		"/sys/"		/* system scripts: /sys/name (SD:/sys/name.s) */
#define SCR_PNAME_MAX		(SCR_FNAME_MAX + 5)	/* script name incl. "/sys/" */
#define SCR_RUNNAME_MAX		(SCR_PNAME_MAX + 1 + SCR_NAME_MAX)	/* "/sys/name.fn" */
#define SCR_FILES_DEF		4		/* data files with a position: NV run.files default */
#define SCR_FILES_MAX		16		/* run.files / .FILES upper limit */
#define SCR_FREAD_MAX		200		/* bytes per FREAD */
#define SCR_UIVOL_DEF		1		/* UI EVENTS at the start of a run */

/* Internal sizes */
#define SCR_SRC_MAX		24		/* source files per run (main, INSERTs, CALLed) */
#define SCR_MOD_MAX		8		/* script files with functions per run */
#define SCRIPT_RAM_MAX		32		/* RAM scripts (gameScript / gameScriptFile) */
#define SCR_BPT_MAX		16		/* breakpoints */
#define SCR_ARENA		(24 * 1024)	/* scratch per statement (expression values) */
#define SCR_EXPR_DEPTH		16		/* nested ( ) / function calls in one expression */
#define SCR_YIELD_MS		1000		/* host yields 1 tick this often while running */
