/* Windows CE port: the Wine debug channels are not used. */
#ifndef CECMD_WINE_DEBUG_H
#define CECMD_WINE_DEBUG_H
#define WINE_DEFAULT_DEBUG_CHANNEL(ch) extern int cecmd_debug_dummy_##ch
#define TRACE(...) do { } while (0)
#define WARN(...) do { } while (0)
#define FIXME(...) do { } while (0)
#define ERR(...) do { } while (0)
#define debugstr_a(s) (s)
#define debugstr_w(s) (s)
#define __WINE_DBCL_FIXME 0
#define __WINE_DBCL_ERR 1
#define __WINE_DBCL_WARN 2
#define __WINE_DBCL_TRACE 3
#endif
