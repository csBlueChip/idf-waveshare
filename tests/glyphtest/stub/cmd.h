/* PC stubs for glyph.c (tests/glyphtest) */
typedef void (*cmdReply_t)(const char *text);
typedef const char *(*cmdHandler_t)(int argc, char *argv[], cmdReply_t reply);
typedef enum { CMD_G_SYSTEM, CMD_G_CONSOLE, CMD_G_OUTPUT } cmdGroup_t;
extern cmdHandler_t g_gfx;
static inline int cmdRegister(const char *n, cmdGroup_t g, int a, int b, cmdHandler_t h, const char *x) { g_gfx = h; return 0; }
