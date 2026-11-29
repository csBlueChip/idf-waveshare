extern const char *g_nv;			/* every <dev>.gfx.ui */
static inline const char *nvGet(const char *k) { return g_nv; }
static inline const char *nvSetMany(int n, const char **k, const char **v, int *b) { g_nv = v[0]; return 0; }
