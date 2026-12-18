/* plat.c - the platform layer: window, OpenGL context, keyboard, joystick, time.
 *
 * This is the only file that talks to SDL's window and input functions; everything else in the game sees
 * only the small interface in plat.h (a KeyId enum and an Input struct). A port to another system or
 * another library therefore has one file to rewrite. (Meshes, textures and drawing calls still use
 * OpenGL through glh.h; this file only creates the context they draw into.) */
#include "glh.h"
#include "plat.h"

static SDL_Window *g_win = NULL;
static SDL_GLContext g_ctx = NULL;
static SDL_Joystick *g_joy = NULL;       /* the first joystick, if any (NULL = keyboard only) */

/* Starts SDL and opens a window with an OpenGL context. Returns 1 on success.
 * Depth buffer: the window is first requested with a 24-bit depth buffer and 8-bit stencil; if the
 * system cannot provide that (software GL drivers often cannot), it falls back to 24/0 and then 16/0,
 * instead of failing. A depth buffer with less precision still works, just with more z-fighting.
 * Fullscreen uses SDL_WINDOW_FULLSCREEN (a real video mode switch to w x h, not "desktop" fullscreen),
 * so a low resolution really renders at that size, which matters for software rendering speed. The
 * first joystick found is opened. */
int plat_init(const char *title, int w, int h, int fullscreen)
{
    /* depth/stencil fallbacks: ask for the best, accept less */
    static const int cfg[3][2] = { {24, 8}, {24, 0}, {16, 0} };
    Uint32 flags;
    int i;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER | SDL_INIT_JOYSTICK) != 0) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 0;
    }

    flags = SDL_WINDOW_OPENGL;
    if (fullscreen)
        flags |= SDL_WINDOW_FULLSCREEN;      /* real mode switch to w x h */
    else
        flags |= SDL_WINDOW_RESIZABLE;

    for (i = 0; i < 3; i++) {
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, cfg[i][0]);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, cfg[i][1]);
        g_win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED,
                                 SDL_WINDOWPOS_CENTERED, w, h, flags);
        if (!g_win) {
            SDL_Log("CreateWindow (depth %d stencil %d) failed: %s",
                    cfg[i][0], cfg[i][1], SDL_GetError());
            continue;
        }
        g_ctx = SDL_GL_CreateContext(g_win);
        if (g_ctx)
            break;
        SDL_Log("CreateContext (depth %d stencil %d) failed: %s",
                cfg[i][0], cfg[i][1], SDL_GetError());
        SDL_DestroyWindow(g_win);
        g_win = NULL;
    }
    if (!g_ctx) {
        SDL_Quit();
        return 0;
    }
    if (SDL_NumJoysticks() > 0) {
        g_joy = SDL_JoystickOpen(0);
        if (g_joy)
            SDL_Log("Joystick: %s", SDL_JoystickName(g_joy));
    }
    return 1;
}

/* Closes the joystick, context and window and quits SDL. Safe to call more than once. */
void plat_shutdown(void)
{
    if (g_joy) SDL_JoystickClose(g_joy);
    g_joy = NULL;
    if (g_ctx) SDL_GL_DeleteContext(g_ctx);
    if (g_win) SDL_DestroyWindow(g_win);
    g_ctx = NULL;
    g_win = NULL;
    SDL_Quit();
}

/* Maps an SDL scancode (the PHYSICAL key position, independent of the keyboard layout, so WASD stay
 * in place on an AZERTY keyboard) to the game's KeyId. -1 = a key the game does not use. */
static int key_from_scancode(int sc)
{
    switch (sc) {
    case SDL_SCANCODE_ESCAPE:       return KEY_ESC;
    case SDL_SCANCODE_SPACE:        return KEY_SPACE;
    case SDL_SCANCODE_UP:           return KEY_UP;
    case SDL_SCANCODE_DOWN:         return KEY_DOWN;
    case SDL_SCANCODE_LEFT:         return KEY_LEFT;
    case SDL_SCANCODE_RIGHT:        return KEY_RIGHT;
    case SDL_SCANCODE_A:            return KEY_A;
    case SDL_SCANCODE_D:            return KEY_D;
    case SDL_SCANCODE_W:            return KEY_W;
    case SDL_SCANCODE_S:            return KEY_S;
    case SDL_SCANCODE_B:            return KEY_B;
    case SDL_SCANCODE_G:            return KEY_G;
    case SDL_SCANCODE_C:            return KEY_C;
    case SDL_SCANCODE_R:            return KEY_R;
    case SDL_SCANCODE_F1:           return KEY_F1;
    case SDL_SCANCODE_F2:           return KEY_F2;
    case SDL_SCANCODE_F3:           return KEY_F3;
    case SDL_SCANCODE_F4:           return KEY_F4;
    case SDL_SCANCODE_F5:           return KEY_F5;
    case SDL_SCANCODE_F6:           return KEY_F6;
    case SDL_SCANCODE_F7:           return KEY_F7;
    case SDL_SCANCODE_F8:           return KEY_F8;
    case SDL_SCANCODE_LEFTBRACKET:  return KEY_LBRACKET;
    case SDL_SCANCODE_RIGHTBRACKET: return KEY_RBRACKET;
    case SDL_SCANCODE_P:            return KEY_P;
    case SDL_SCANCODE_F:            return KEY_F;
    case SDL_SCANCODE_X:            return KEY_X;
    case SDL_SCANCODE_V:            return KEY_V;
    case SDL_SCANCODE_KP_0:         return KEY_KP0;
    case SDL_SCANCODE_KP_1:         return KEY_KP1;
    case SDL_SCANCODE_KP_2:         return KEY_KP2;
    case SDL_SCANCODE_KP_3:         return KEY_KP3;
    case SDL_SCANCODE_KP_4:         return KEY_KP4;
    case SDL_SCANCODE_KP_5:         return KEY_KP5;
    case SDL_SCANCODE_KP_6:         return KEY_KP6;
    case SDL_SCANCODE_KP_7:         return KEY_KP7;
    case SDL_SCANCODE_KP_8:         return KEY_KP8;
    case SDL_SCANCODE_KP_9:         return KEY_KP9;
    case SDL_SCANCODE_KP_PERIOD:    return KEY_KP_PERIOD;
    case SDL_SCANCODE_KP_PLUS:      return KEY_KP_PLUS;
    case SDL_SCANCODE_KP_MINUS:     return KEY_KP_MINUS;
    default:                        return -1;
    }
}

/* Collects all pending events and updates 'in'. Two kinds of key state are kept:
 *   down[k]    - the key is held right now (continuous controls: throttle, brake, firing);
 *   pressed[k] - the key went down since the previous call (one-shot actions: gear, flaps, camera).
 *                It is cleared at the start of every call and ignores the keyboard auto-repeat.
 * The same pair exists for joystick buttons. Joystick axes are scaled to -1..1; axes the stick does
 * not have read 0. 'resized' tells the caller to re-read the window size. */
void plat_poll(Input *in)
{
    SDL_Event e;
    int k, i;

    for (i = 0; i < KEY_COUNT; i++)
        in->pressed[i] = 0;
    for (i = 0; i < JOY_MAX_BUTTONS; i++)
        in->joy_pressed[i] = 0;
    in->resized = 0;

    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT:
            in->quit = 1;
            break;
        case SDL_KEYDOWN:
            k = key_from_scancode((int)e.key.keysym.scancode);
            if (k >= 0) {
                if (!e.key.repeat)
                    in->pressed[k] = 1;
                in->down[k] = 1;
            }
            break;
        case SDL_KEYUP:
            k = key_from_scancode((int)e.key.keysym.scancode);
            if (k >= 0)
                in->down[k] = 0;
            break;
        case SDL_JOYBUTTONDOWN:
            if (e.jbutton.button < JOY_MAX_BUTTONS) {
                in->joy_pressed[e.jbutton.button] = 1;
                in->joy_down[e.jbutton.button] = 1;
            }
            break;
        case SDL_JOYBUTTONUP:
            if (e.jbutton.button < JOY_MAX_BUTTONS)
                in->joy_down[e.jbutton.button] = 0;
            break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED)
                in->resized = 1;
            break;
        default:
            break;
        }
    }

    in->joy_present = (g_joy != NULL);
    if (g_joy) {
        int na = SDL_JoystickNumAxes(g_joy);
        for (i = 0; i < JOY_MAX_AXES; i++)
            in->joy_axis[i] = (i < na)
                ? (float)SDL_JoystickGetAxis(g_joy, i) / 32767.0f : 0.0f;
    }
}

/* Reports an unrecoverable error: log line plus a message box (a console window is not always visible,
 * e.g. when started from an icon). The caller cleans up and exits afterwards. */
void plat_fatal(const char *message)
{
    SDL_Log("FATAL: %s", message);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "JetSim - fatal error", message, g_win);
}

/* Shows the finished frame (double-buffer swap). */
void plat_swap(void)
{
    SDL_GL_SwapWindow(g_win);
}

/* Asks the driver to wait for the monitor refresh. Not every driver honours it (AROS may not), so the
 * real state is read back and returned; main.c has its own frame cap that does not depend on it. */
int plat_set_vsync(int on)
{
    if (SDL_GL_SetSwapInterval(on ? 1 : 0) != 0)
        return 0;
    return SDL_GL_GetSwapInterval() != 0;
}

/* Current window size in pixels (the user can resize it); the viewport and the projection follow it. */
void plat_size(int *w, int *h)
{
    SDL_GetWindowSize(g_win, w, h);
}

/* Reports the buffers the window really got (for the F1 report and the debug log). */
void plat_gl_bits(int *depth, int *stencil, int *dbuf)
{
    *depth = 0; *stencil = 0; *dbuf = 0;
    SDL_GL_GetAttribute(SDL_GL_DEPTH_SIZE, depth);
    SDL_GL_GetAttribute(SDL_GL_STENCIL_SIZE, stencil);
    SDL_GL_GetAttribute(SDL_GL_DOUBLEBUFFER, dbuf);
}

/* Milliseconds since SDL started (the game's clock for the fixed-step simulation). */
unsigned long plat_ticks(void)
{
    return (unsigned long)SDL_GetTicks();
}

/* Sleeps for the frame cap, so the game does not use a whole CPU core for nothing. */
void plat_delay(unsigned long ms)
{
    SDL_Delay((Uint32)ms);
}
