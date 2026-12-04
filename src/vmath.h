/* vmath.h - tiny float math layer (C89). All libm access goes through m_*()
 * so there is one place to adapt if a platform's libc differs. */
#ifndef VMATH_H
#define VMATH_H

#define PI_F 3.14159265f

typedef struct Vec3 {
    float x, y, z;
} Vec3;

float m_sin(float x);
float m_cos(float x);
float m_tan(float x);
float m_sqrt(float x);
float m_atan2(float y, float x);
float m_asin(float x);
float m_exp(float x);
float m_pow(float x, float y);
float m_fabs(float x);
float m_clampf(float x, float lo, float hi);
float m_lerpf(float a, float b, float t);
float m_smooth(float e0, float e1, float x);

Vec3  v3(float x, float y, float z);
Vec3  v3_add(Vec3 a, Vec3 b);
Vec3  v3_sub(Vec3 a, Vec3 b);
Vec3  v3_scale(Vec3 a, float s);
float v3_dot(Vec3 a, Vec3 b);
Vec3  v3_cross(Vec3 a, Vec3 b);
float v3_len(Vec3 a);
Vec3  v3_norm(Vec3 a);

#endif
