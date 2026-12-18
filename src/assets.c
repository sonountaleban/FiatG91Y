/* assets.c - finds and reads the game's data files (models, scenario, ...).
 *
 * The program may be started from many places: from the project folder, from the IDE's bin/Debug,
 * from a release folder, or from AROS with the data next to the executable. Instead of one fixed path,
 * assets_init() builds a short list of folders to try and assets_read() uses the first one that holds
 * the file. Files are read with SDL_RWops (not fopen) so the same code works on every platform SDL
 * supports. A file name is always relative to the data folder, e.g. "aircraft/g91y.obj". */
#include "glh.h"
#include "assets.h"

#define MAX_DIRS 6
#define PATH_LEN 512

static char g_dirs[MAX_DIRS][PATH_LEN];     /* folders to search, each ending in '/' (or ':' on AROS) */
static int  g_ndirs = 0;
static char g_last[PATH_LEN];               /* folder the last successful read came from */

/* Appends a folder to the search list (ignored if the list is full or the name is empty) and makes sure
 * it ends with a separator, so "dir" + "file" can simply be concatenated. ':' also counts as a
 * separator: an Amiga/AROS volume name such as "Work:" is already a complete prefix. */
static void add_dir(const char *d)
{
    size_t n;
    if (g_ndirs >= MAX_DIRS || !d || !d[0])
        return;
    SDL_snprintf(g_dirs[g_ndirs], PATH_LEN, "%s", d);
    n = SDL_strlen(g_dirs[g_ndirs]);
    if (n > 0 && g_dirs[g_ndirs][n - 1] != '/' && g_dirs[g_ndirs][n - 1] != ':')
        SDL_snprintf(g_dirs[g_ndirs] + n, PATH_LEN - n, "/");
    g_ndirs++;
}

/* Builds the search list, in priority order: the --data folder if one was given, then "data",
 * "../data" and "../../data" relative to the working directory (so running from bin/Debug of the IDE
 * still finds the project's data folder), and finally "data" next to the executable. */
void assets_init(const char *override_dir)
{
    char *base;
    char tmp[PATH_LEN];

    g_ndirs = 0;
    g_last[0] = '\0';
    add_dir(override_dir);
    add_dir("data");
    add_dir("../data");
    add_dir("../../data");
    base = SDL_GetBasePath();
    if (base) {
        SDL_snprintf(tmp, PATH_LEN, "%sdata", base);
        add_dir(tmp);
        SDL_free(base);
    }
}

/* Reads a whole file into a new buffer with a NUL added after the data, so text files can be used as
 * C strings directly. Tries each folder in turn. Returns NULL if no folder has it; the caller releases
 * the buffer with assets_free(). *size (if given) is the length without the NUL. */
char *assets_read(const char *name, size_t *size)
{
    char path[PATH_LEN];
    SDL_RWops *f;
    Sint64 len;
    char *buf;
    int i;

    for (i = 0; i < g_ndirs; i++) {
        SDL_snprintf(path, PATH_LEN, "%s%s", g_dirs[i], name);
        f = SDL_RWFromFile(path, "rb");
        if (!f)
            continue;
        len = SDL_RWsize(f);
        if (len < 0) { SDL_RWclose(f); continue; }
        buf = (char *)SDL_malloc((size_t)len + 1);
        if (!buf) { SDL_RWclose(f); return NULL; }
        if (len > 0 && SDL_RWread(f, buf, 1, (size_t)len) != (size_t)len) {
            SDL_free(buf);
            SDL_RWclose(f);
            continue;
        }
        buf[len] = '\0';
        SDL_RWclose(f);
        if (size) *size = (size_t)len;
        SDL_snprintf(g_last, PATH_LEN, "%s", g_dirs[i]);
        return buf;
    }
    return NULL;
}

/* The buffer came from SDL_malloc, so it is freed with SDL_free. */
void assets_free(void *p)
{
    SDL_free(p);
}

/* Folder the last successful assets_read() found its file in (for log messages). */
const char *assets_last_dir(void)
{
    return g_last;
}

/* Writes the folder list, one per line, into buf: used in the "file not found" error box so the user
 * can see where the game looked. */
void assets_search_list(char *buf, int size)
{
    int i, n = 0;
    if (size <= 0) return;
    buf[0] = '\0';
    for (i = 0; i < g_ndirs && n < size - 1; i++)
        n += SDL_snprintf(buf + n, (size_t)(size - n), "  %s\n", g_dirs[i]);
}
