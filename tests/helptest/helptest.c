/* PC test of HELP (cmd.c): groups, A-Z order, form colours, errors. Run by
 * tests/scrtest/run.sh. Colours shown as <ily> <ilg> <ilc> <ilm> <ip>. */
#include <stdio.h>
#include <string.h>
#include "cmd.h"

static const char *nop(int argc, char *argv[], cmdReply_t reply) { return NULL; }
static const char *nopRaw(const char *args, cmdReply_t reply) { return NULL; }

static void show(const char *t)
{
	static const struct { const char *sgr, *name; } c[] = {
		{ "\x1b[93m", "<ily>" }, { "\x1b[92m", "<ilg>" }, { "\x1b[96m", "<ilc>" },
		{ "\x1b[95m", "<ilm>" }, { "\x1b[39m\x1b[49m", "<ip>" },
	};
	while (*t) {
		size_t i, l = 0;
		for (i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
			l = strlen(c[i].sgr);
			if (strncmp(t, c[i].sgr, l) == 0) {
				break;
			}
		}
		if (i < sizeof(c) / sizeof(c[0])) {
			fputs(c[i].name, stdout);
			t += l;
		} else {
			putchar(*t == 0x1b ? '~' : *t);
			t++;
		}
	}
}

static void run(const char *line)
{
	printf("$ %s\n", line);
	cmdExecute(line, show);
}

int main(void)
{
	cmdInit();
	cmdRegister("BTN", CMD_G_HARDWARE, 0, 5, nop,
	            "BTN - global timings and active buttons\n"
	            "BTN n SET deb|long|dbl|rpt ms - one button's timing\n"
	            "BTN n s l d [TACT|TOUCH] - enable button n");
	cmdRegister("LED", CMD_G_HARDWARE, 1, 1, nop, "LED colour - set LED colour (r,g,b or RRGGBB)");
	cmdRegister("INFO", CMD_G_SYSTEM, 0, 0, nop, "INFO - hardware and firmware info");
	cmdRegister("IMU", CMD_G_SENSORS, 0, 4, nop,
	            "IMU REC ms name|* [-f] - record to /imu/name.csv\n"
	            "IMU SIGMO ms [REPEAT] - significant motion");
	cmdRegister("UI", CMD_G_CONSOLE, 0, 2, nop, "UI BLE|TELNET|WEB|UART|USB|MSC DEFAULT - switch, and make it the boot default");
	cmdRegister("FCAT", CMD_G_FILE, 1, 4, nop, "FCAT file [start [count]] [>DEBUG] - show a data file");
	cmdRegisterRaw("PRINT", CMD_G_OUTPUT, nopRaw, "PRINT text - reply text (\\n \\\\ \\# \\$ \\gX, colour \\i.. \\p..)");
	cmdRegister("NOSEP", CMD_G_DRAW, 0, 0, nop, "NOSEP x y");
	printf("bad group: %d\n", cmdRegister("BAD", CMD_GROUPS, 0, 0, nop, "BAD - x") != ESP_OK);
	run("HELP");
	run("help hardware");
	run("HELP btn");
	run("HELP Sensors");
	run("HELP ui");
	run("HELP fcat");
	run("HELP print");
	run("HELP help");
	run("HELP nosep");
	run("HELP nonsense");
	run("HELP a b");
	run("LED");
	cmdRegister("MANY", CMD_G_SCRIPTS, 1, 1, nop,
	            "MANY aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa - x\n"
	            "MANY bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb - x\n"
	            "MANY cccccccccccccccccccccccccccccccccccccccccccccccccc - x\n"
	            "MANY dddddddddddddddddddddddddddddddddddddddddddddddddd - x\n"
	            "MANY eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee - x");
	run("MANY");
	return 0;
}
