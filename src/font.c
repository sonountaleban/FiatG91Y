/* font.c - on-screen text for the HUD, with no font files and no libraries.
 *
 * The font is a classic 5x7 pixel font stored as numbers (below). At start-up it is drawn into a small
 * 64 x 64 texture (an 8 x 8 grid of 8 x 8 texel cells, white with an alpha channel that is 255 where
 * the glyph has a pixel). Text is then drawn as textured quads, one per character, with NEAREST
 * filtering so the pixels stay sharp. This also served as the first test of texturing and alpha
 * blending on the target OpenGL (AROS). */
#include <string.h>
#include "glh.h"
#include "font.h"

#define FONT_FIRST 32
#define FONT_COUNT 59          /* ' ' .. 'Z' */
#define TEX_SIZE   64          /* 8x8 cells of 8x8 texels */

/* The glyphs for ASCII 32 (space) to 90 ('Z'): digits, capital letters and punctuation. 5 columns per
 * glyph, one byte per column, bit 0 = top row (so 0x7F is a full-height vertical bar). There are no
 * lower-case letters: text_pass() maps them to capitals. */
static const unsigned char font5x7[FONT_COUNT][5] = {
    {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00},
    {0x14,0x7F,0x14,0x7F,0x14}, {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62},
    {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00}, {0x00,0x1C,0x22,0x41,0x00},
    {0x00,0x41,0x22,0x1C,0x00}, {0x14,0x08,0x3E,0x08,0x14}, {0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00},
    {0x20,0x10,0x08,0x04,0x02}, {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
    {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10},
    {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00},
    {0x00,0x56,0x36,0x00,0x00}, {0x08,0x14,0x22,0x41,0x00}, {0x14,0x14,0x14,0x14,0x14},
    {0x00,0x41,0x22,0x14,0x08}, {0x02,0x01,0x51,0x09,0x06}, {0x32,0x49,0x79,0x41,0x3E},
    {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
    {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
    {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}
};

static GLuint g_tex = 0;           /* the font texture (0 = not created) */

/* Builds the texture from the glyph table and uploads it. Needs a current GL context. Glyph number g
 * sits in cell (g % 8, g / 8); each glyph uses the left 5 x 7 texels of its 8 x 8 cell. */
void font_init(void)
{
    unsigned char tex[TEX_SIZE * TEX_SIZE * 4];
    int g, col, row, px, py, o;

    memset(tex, 255, sizeof(tex));
    for (o = 3; o < TEX_SIZE * TEX_SIZE * 4; o += 4)
        tex[o] = 0;                       /* white, fully transparent */

    for (g = 0; g < FONT_COUNT; g++) {
        for (col = 0; col < 5; col++) {
            for (row = 0; row < 7; row++) {
                if ((font5x7[g][col] >> row) & 1) {
                    px = (g % 8) * 8 + col;
                    py = (g / 8) * 8 + row;
                    tex[(py * TEX_SIZE + px) * 4 + 3] = 255;
                }
            }
        }
    }

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenTextures(1, &g_tex);
    glBindTexture(GL_TEXTURE_2D, g_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, TEX_SIZE, TEX_SIZE, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, tex);
}

/* Deletes the texture. */
void font_shutdown(void)
{
    if (g_tex)
        glDeleteTextures(1, &g_tex);
    g_tex = 0;
}

/* Switches to a 2D overlay: orthographic projection in pixels with the origin at the TOP-left corner
 * (y grows downwards, like a text screen), and the state text needs: no depth test, lighting, fog or
 * culling, alpha blending, the font texture. The 3D projection and modelview matrices are saved and
 * font_end() puts them back. */
void font_begin(int w, int h)
{
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0.0, (double)w, (double)h, 0.0, -1.0, 1.0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, g_tex);
}

/* Ends the overlay: restores the matrices and switches texturing and blending off (the caller sets
 * the other states it needs for the 3D scene). */
void font_end(void)
{
    glDisable(GL_TEXTURE_2D);
    glDisable(GL_BLEND);
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
}

/* Draws a string once in the current colour. Each character cell is 6 x 8 units (5 px glyph + 1 px gap,
 * 7 px glyph rows + 1 px gap) times 'scale'; the quad takes 6 x 8 texels of the glyph's cell. Lower case
 * is shown as capitals, '_' as '-', and anything outside the table as '?'. */
static void text_pass(float x, float y, float scale, const char *s)
{
    float cx = x;
    float u0, v0, u1, v1;
    int c, g;

    glBegin(GL_QUADS);
    for (; *s; s++) {
        c = (unsigned char)*s;
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c == '_') c = '-';
        if (c < FONT_FIRST || c >= FONT_FIRST + FONT_COUNT) c = '?';
        g = c - FONT_FIRST;
        u0 = (float)((g % 8) * 8) / (float)TEX_SIZE;
        v0 = (float)((g / 8) * 8) / (float)TEX_SIZE;
        u1 = u0 + 6.0f / (float)TEX_SIZE;
        v1 = v0 + 8.0f / (float)TEX_SIZE;
        glTexCoord2f(u0, v0); glVertex2f(cx, y);
        glTexCoord2f(u1, v0); glVertex2f(cx + 6.0f * scale, y);
        glTexCoord2f(u1, v1); glVertex2f(cx + 6.0f * scale, y + 8.0f * scale);
        glTexCoord2f(u0, v1); glVertex2f(cx, y + 8.0f * scale);
        cx += 6.0f * scale;
    }
    glEnd();
}

/* Draws text at pixel position x, y (top-left of the first character) in colour r, g, b (0..1).
 * A dark copy offset by one 'scale' unit down and right is drawn first as a drop shadow, so the text
 * stays readable on both the bright sky and the sand-coloured ground. */
void font_text(float x, float y, float scale,
               float r, float g, float b, const char *s)
{
    glColor4f(0.0f, 0.0f, 0.0f, 0.85f);
    text_pass(x + scale, y + scale, scale, s);
    glColor4f(r, g, b, 1.0f);
    text_pass(x, y, scale, s);
}
