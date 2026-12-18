/* plat.h - thin platform layer. Everything SDL-window/input/time related lives
 * behind this header, so a port only has to look at plat.c. */
#ifndef PLAT_H
#define PLAT_H

/* The keys the game uses. They are abstract ids: plat.c maps the real keys to them, so game code never
 * includes SDL. To use another key, add an id here and a line in key_from_scancode() in plat.c. */
typedef enum KeyId {
    KEY_ESC,
    KEY_SPACE,
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_A,
    KEY_D,
    KEY_W,
    KEY_S,
    KEY_B,
    KEY_G,
    KEY_C,
    KEY_R,
    KEY_F1,
    KEY_F2,
    KEY_F3,
    KEY_F4,
    KEY_F5,
    KEY_F6,
    KEY_F7,
    KEY_F8,
    KEY_LBRACKET,
    KEY_RBRACKET,
    KEY_P, KEY_F, KEY_X, KEY_V,
    KEY_KP0, KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4, KEY_KP5, KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9,
    KEY_KP_PERIOD, KEY_KP_PLUS, KEY_KP_MINUS,
    KEY_COUNT
} KeyId;

#define JOY_MAX_AXES    6
#define JOY_MAX_BUTTONS 12

/* Input state, filled by plat_poll() once per frame. "down" = held now, "pressed" = went down since the
 * last poll (see plat.c). Joystick axes are -1..1; buttons are numbered from 0. */
typedef struct Input {
    int quit;
    int resized;
    int down[KEY_COUNT];     /* currently held */
    int pressed[KEY_COUNT];  /* went down since the last plat_poll() */
    int joy_present;
    float joy_axis[JOY_MAX_AXES];            /* -1..1 */
    int joy_down[JOY_MAX_BUTTONS];
    int joy_pressed[JOY_MAX_BUTTONS];
} Input;

int  plat_init(const char *title, int w, int h, int fullscreen);
void plat_shutdown(void);
void plat_poll(Input *in);
void plat_swap(void);
int  plat_set_vsync(int on);          /* returns 1 if vsync is now on */
void plat_size(int *w, int *h);
void plat_gl_bits(int *depth, int *stencil, int *dbuf);
unsigned long plat_ticks(void);       /* milliseconds */
void plat_delay(unsigned long ms);
/* Shows an error box (and logs it); the caller then cleans up and exits. */
void plat_fatal(const char *message);

#endif
