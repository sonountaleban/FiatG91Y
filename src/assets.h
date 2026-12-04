/* assets.h - locating and reading data files (models, maps, scenarios).
 * Files are read through SDL_RWops so this works the same on every platform.
 * Search order for "aircraft/g91y.obj": <override>/..., data/..., ../data/...,
 * ../../data/... (handy when the IDE runs from bin/Debug), <exe dir>/data/... */
#ifndef ASSETS_H
#define ASSETS_H

#include <stddef.h>

/* override may be NULL. Always succeeds; files are looked up on demand. */
void  assets_init(const char *override_dir);
/* Whole file into a NUL-terminated buffer (free with assets_free). NULL if not found. */
char *assets_read(const char *name, size_t *size);
void  assets_free(void *p);
/* The directory a file was found in last time (for log messages). */
const char *assets_last_dir(void);
/* The folders searched, one per line (for error messages). */
void assets_search_list(char *buf, int size);

#endif
