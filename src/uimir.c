#include "uimir.h"

#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "lcd.h"
#include "led.h"
#include "ser.h"
#include "ui.h"

#define TAG			"uimir"
#define UIMIR_BAND_USB		(16 * 1024)	/* one frame's payload + 'M', at most (also telnet) */
#define UIMIR_BAND_UART		(4 * 1024)
#define UIMIR_BAND_BLE		(2 * 1024)
#define UIMIR_BLE_MIN_MS	500		/* BLE: one update at most this often */
#define UIMIR_LED_MIN_MS	100		/* <<LED r,g,b>> at most this often */
#define UIMIR_STACK		3072
#define UIMIR_TEXT_GAP_MS	50		/* text first: a reply is done after this quiet */
#define UIMIR_TEXT_MAX_MS	500		/* ... but a band at least this often */

static TaskHandle_t   s_task;
static uint8_t       *s_buf;			/* 3 + the largest band */
static volatile bool  s_on;
static volatile int   s_ui;			/* uiIf_t it is on for */
static volatile bool  s_ledDirty;

static void uimirSet(bool on);
static void uimirNotify(void);
static void uimirLedHook(uint8_t r, uint8_t g, uint8_t b);
static void uimirTask(void *arg);
static void uimirLed(int ui, int64_t *last);

/* ================= Public API ================= */

bool uimirLine(const char *line)
{
	bool on = strcmp(line, "<<SCR ON>>") == 0;
	if (!on && strcmp(line, "<<SCR OFF>>") != 0) {
		return false;
	}
	uimirSet(on);
	return true;
}

void uimirStop(void)
{
	if (s_on) {
		s_on = false;
		lcdMirrorSet(false, NULL);
	}
}

/* ================= Internals ================= */

static void uimirSet(bool on)
{
	int ui = uiActive();
	if (!on || (ui != UI_BLE && ui != UI_TELNET && ui != UI_UART && ui != UI_USB)) {
		uimirStop();
		return;
	}
	if (!s_buf && !(s_buf = heap_caps_malloc(3 + UIMIR_BAND_USB, MALLOC_CAP_SPIRAM))) {
		ESP_LOGW(TAG, "no memory for the mirror");
		return;
	}
	if (!s_task && xTaskCreate(uimirTask, "uimir", UIMIR_STACK, NULL, 4, &s_task) != pdPASS) {
		s_task = NULL;
		ESP_LOGW(TAG, "no memory for the mirror task");
		return;
	}
	s_ui       = ui;
	s_on       = true;
	s_ledDirty = true;				/* the colour once, at the start */
	ledOnChange(uimirLedHook);			/* the web UI sets its own when it starts */
	if (lcdMirrorSet(true, uimirNotify) != ESP_OK) {
		s_on = false;
		ESP_LOGW(TAG, "no memory for the LCD mirror");
	}
}

static void uimirNotify(void)
{
	TaskHandle_t t = s_task;
	if (t) {
		xTaskNotifyGive(t);
	}
}

static void uimirLedHook(uint8_t r, uint8_t g, uint8_t b)
{
	if (s_on) {
		s_ledDirty = true;
		uimirNotify();
	}
}

/* Woken after screen updates: the changed area in bands, each a whole frame
 * sent between text messages (uiSendRaw). Changes meanwhile are merged. */
static void uimirTask(void *arg)
{
	int64_t ledLast = 0, bleLast = 0;
	for (;;) {
		ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
		int ui = s_ui;
		if (!s_on) {
			continue;
		}
		uimirLed(ui, &ledLast);
		if (ui == UI_BLE) {
			int64_t now = esp_timer_get_time() / 1000;
			if (now - bleLast < UIMIR_BLE_MIN_MS) {
				vTaskDelay(pdMS_TO_TICKS(UIMIR_BLE_MIN_MS - (now - bleLast)));
			}
			bleLast = esp_timer_get_time() / 1000;
		}
		size_t band = (ui == UI_BLE) ? UIMIR_BAND_BLE : (ui == UI_UART) ? UIMIR_BAND_UART : UIMIR_BAND_USB;
		while (s_on && s_ui == ui) {
			if (ui == UI_USB && !serHostConnected(SER_USB)) {
				uimirStop();			/* host gone: the next one may be a plain terminal */
				break;
			}
			uiTextQuiet(UIMIR_TEXT_GAP_MS, UIMIR_TEXT_MAX_MS);	/* replies go first */
			if (!s_on || s_ui != ui) {
				break;
			}
			size_t n = lcdMirrorTake(s_buf + 3, band);	/* 'M' rot x y w h pixels */
			if (n == 0) {
				break;
			}
			size_t pl = n - 1;			/* after 'M' */
			s_buf[0]  = UIMIR_START;
			s_buf[1]  = 'M';
			s_buf[2]  = pl & 0xFF;
			s_buf[3]  = pl >> 8;			/* over the 'M' lcdMirrorTake wrote */
			esp_err_t e = uiSendRaw(ui, s_buf, n + 3, false);
			if (e == ESP_FAIL) {
				uimirStop();			/* part of a frame lost: the app is out of step */
				ESP_LOGW(TAG, "frame not sent: mirror off");
			}
			if (e != ESP_OK) {
				break;
			}
		}
	}
}

/* <<LED r,g,b>> if the colour changed, at most every UIMIR_LED_MIN_MS. */
static void uimirLed(int ui, int64_t *last)
{
	if (!s_ledDirty) {
		return;
	}
	int64_t now = esp_timer_get_time() / 1000;
	if (now - *last < UIMIR_LED_MIN_MS) {
		vTaskDelay(pdMS_TO_TICKS(UIMIR_LED_MIN_MS - (now - *last)));
	}
	s_ledDirty = false;
	uint8_t c[3];
	char    t[24];
	ledShown(c);
	int l = snprintf(t, sizeof(t), "<<LED %u,%u,%u>>\n", c[0], c[1], c[2]);
	uiSendRaw(ui, (const uint8_t *)t, l, true);
	*last = esp_timer_get_time() / 1000;
}
