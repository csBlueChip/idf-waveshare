#pragma once

/*
 * LCD mirror for the serial, BLE and telnet UIs (BLE, TELNET, UART, USB). The web UI has its
 * own (web.c, binary WebSocket frames).
 *
 * A client opts in with the line <<SCR ON>> and out with <<SCR OFF>> (no
 * reply). A plain terminal never sends it, so it never gets binary data. Off
 * again when the session ends (connect / disconnect / UI switch) or the USB
 * host goes away.
 *
 * While on, between whole text messages:
 *   0x1F 'M' len16 payload        len16: u16 LE, the bytes of payload
 *   payload = rotation (1 byte), x y w h (u16 LE, native 172 x 320), then
 *             w x h RGB565 (u16 LE) - the web frame without its 'M'
 * in bands of at most UIMIR_BAND_* bytes, and <<LED r,g,b>> lines (at most
 * every 100 ms). BLE: one update (all its bands) at most every 500 ms.
 * Text first: before each band the mirror waits while text is waiting or was
 * sent in the last 50 ms (a band at least every 500 ms).
 * No text sent to a UI contains 0x1F (uiSendText makes it '?').
 * A frame not sent whole (USB host stalled): mirror off - <<SCR ON>> again.
 * Telnet: frames are sent raw (no "\r\n", 0xFF not doubled): the client must
 * be plain TCP, not a telnet protocol client.
 */

#include <stdbool.h>

#define UIMIR_START		0x1F	/* frame start byte */

/* A line from the BLE / TELNET / UART / USB UI: true if it was <<SCR ON>> / <<SCR OFF>>
 * (handled here, not a command). Main task. */
bool uimirLine(const char *line);

/* The session ended: mirror off (any task; nothing if it is not on). */
void uimirStop(void);
