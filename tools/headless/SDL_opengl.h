#ifndef HEADLESS_GL_H
#define HEADLESS_GL_H
typedef unsigned int GLenum;
#define GL_VERTEX_ARRAY 1
#define GL_NORMAL_ARRAY 2
#define GL_COLOR_ARRAY 3
#define GL_FLOAT 4
#define GL_UNSIGNED_BYTE 5
#define GL_TRIANGLES 6
void glEnableClientState(GLenum a);
void glDisableClientState(GLenum a);
void glVertexPointer(int n, GLenum t, int s, const void *p);
void glNormalPointer(GLenum t, int s, const void *p);
void glColorPointer(int n, GLenum t, int s, const void *p);
void glDrawArrays(GLenum m, int f, int n);
#endif
