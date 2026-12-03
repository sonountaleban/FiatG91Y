/* font.h - 5x7 bitmap font drawn from a small generated texture.
 * Doubles as a first test of texturing + alpha blending on the target GL. */
#ifndef FONT_H
#define FONT_H

void font_init(void);
void font_shutdown(void);
/* Switch to a pixel-coordinate overlay (origin top-left). */
void font_begin(int w, int h);
void font_end(void);
/* Upper-case only (lower case is mapped). Drawn with a 1px drop shadow. */
void font_text(float x, float y, float scale,
               float r, float g, float b, const char *s);

#endif
