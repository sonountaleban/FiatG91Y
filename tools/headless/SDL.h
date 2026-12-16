/* Minimal stand-in for SDL.h so the game logic can be built and tested without SDL or OpenGL
 * (tools/step5_test.c). Only what mesh.c / objload.c use. */
#ifndef HEADLESS_SDL_H
#define HEADLESS_SDL_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SDL_malloc  malloc
#define SDL_realloc realloc
#define SDL_free    free
#define SDL_strlen  strlen
#define SDL_Log     printf
int snprintf(char *s, size_t n, const char *f, ...);   /* not in C89 headers */
#define SDL_snprintf snprintf
#endif
