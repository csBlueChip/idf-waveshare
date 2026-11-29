#define SD_MOUNT_POINT "card"		/* run in a copy of the card */
static inline void sdLock(void) {}
static inline void sdUnlock(void) {}
static inline int sdEnsureMounted(void) { return 0; }
