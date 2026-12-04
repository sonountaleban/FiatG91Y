#include "glh.h"
#include "assets.h"

#define MAX_DIRS 6
#define PATH_LEN 512

static char g_dirs[MAX_DIRS][PATH_LEN];
static int  g_ndirs = 0;
static char g_last[PATH_LEN];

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

void assets_free(void *p)
{
    SDL_free(p);
}

const char *assets_last_dir(void)
{
    return g_last;
}

void assets_search_list(char *buf, int size)
{
    int i, n = 0;
    if (size <= 0) return;
    buf[0] = '\0';
    for (i = 0; i < g_ndirs && n < size - 1; i++)
        n += SDL_snprintf(buf + n, (size_t)(size - n), "  %s\n", g_dirs[i]);
}
