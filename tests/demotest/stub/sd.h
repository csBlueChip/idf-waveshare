#pragma once
/* PC stub of src/sd.h for the demo engine test: the "card" is a folder. */
#ifndef SD_MOUNT_POINT
#define SD_MOUNT_POINT	"demo_sd"
#endif
#define ESP_OK		0
static inline void sdLock(void) { }
static inline void sdUnlock(void) { }
static inline int  sdEnsureMounted(void) { return ESP_OK; }
