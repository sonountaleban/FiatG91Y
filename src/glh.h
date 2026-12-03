/* glh.h - single place that pulls in SDL2 and the OpenGL headers.
 * If a platform (e.g. AROS) needs different includes, change them here only. */
#ifndef GLH_H
#define GLH_H

#include <SDL.h>
#include <SDL_opengl.h>

/* Debug logging: DBG(("fmt %d", x)) - double parentheses because C89 has no
 * variadic macros. Compiled out unless _DEBUG is defined. */
#ifdef _DEBUG
#define DBG(x) SDL_Log x
#else
#define DBG(x) ((void)0)
#endif

#endif
