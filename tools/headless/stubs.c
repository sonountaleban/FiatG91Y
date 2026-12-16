/* Stubs for the headless test: no-op OpenGL calls and a stdio version of assets.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "SDL_opengl.h"
#include "../../src/assets.h"

void glEnableClientState(GLenum a) { (void)a; }
void glDisableClientState(GLenum a) { (void)a; }
void glVertexPointer(int n, GLenum t, int s, const void *p) { (void)n; (void)t; (void)s; (void)p; }
void glNormalPointer(GLenum t, int s, const void *p) { (void)t; (void)s; (void)p; }
void glColorPointer(int n, GLenum t, int s, const void *p) { (void)n; (void)t; (void)s; (void)p; }
void glDrawArrays(GLenum m, int f, int n) { (void)m; (void)f; (void)n; }

static char g_dir[256] = "data";

void assets_init(const char *override_dir) { if (override_dir) { strncpy(g_dir, override_dir, sizeof(g_dir) - 1); } }

char *assets_read(const char *name, size_t *size)
{
    char path[600];
    FILE *f;
    long n;
    char *buf;
    sprintf(path, "%s/%s", g_dir, name);
    f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { free(buf); fclose(f); return NULL; }
    buf[n] = '\0';
    fclose(f);
    if (size) *size = (size_t)n;
    return buf;
}

void assets_free(void *p) { free(p); }
const char *assets_last_dir(void) { return g_dir; }
void assets_search_list(char *buf, int size) { (void)size; strcpy(buf, g_dir); }
