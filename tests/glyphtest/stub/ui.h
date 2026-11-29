enum { UI_NONE, UI_BLE, UI_TELNET, UI_WEB, UI_UART, UI_USB };
static inline int uiActive(void) { return UI_UART; }
static inline int uiHasClient(void) { return 1; }
