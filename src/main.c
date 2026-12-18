/* jetsim - step 2: Fiat G.91Y flight model over a desert terrain (ANSI C,
 * SDL2 + OpenGL 2.1 fixed function). Flat shading, sun/moon/sky lighting, fog,
 * runway take-off and landing, terrain collision. F1 shows the GL report.
 *
 * This file is the application layer: it owns the window loop, the sky, the HUD and the wiring of
 * the game modules. The sections, in order:
 *   capability report   what the OpenGL driver offers (F1), to decide later features
 *   sky / time of day   the sun, moon and sky colours for an hour of the day (pure maths, no GL)
 *   rendering           sky dome, sun/moon discs, stars, lights, afterburner flames
 *   scene               the Scene struct, restart, joystick mapping, input helpers
 *   HUD and render()    one frame, from the sky to the text on top
 *   model loading, command line
 *   main()              start-up, then the loop: input -> fixed 60 Hz simulation -> draw -> frame cap
 * Everything platform specific (window, events, timing) is behind plat.h; the flight model, world,
 * objects, particles and terrain are separate modules that know nothing about OpenGL state kept here. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "glh.h"
#include "plat.h"
#include "vmath.h"
#include "mesh.h"
#include "font.h"
#include "assets.h"
#include "objload.h"
#include "models.h"
#include "terrain.h"
#include "world.h"
#include "objects.h"
#include "particles.h"
#include "weapons.h"
#include "effects.h"
#include "flight.h"
#include "camera.h"

#define SIM_DT_MS  (1000.0 / 60.0)  /* the simulation always advances in steps of 1/60 s, whatever the frame rate */
#define MAX_LINES  16               /* capability report: at most this many lines ... */
#define LINE_LEN   96               /* ... of this many characters (the HUD font is 6 px per character) */
#define FOG_START_FRAC 0.12f      /* fog starts at this fraction of the terrain view distance */

#ifdef _DEBUG
#define TITLE "JetSim [DEBUG]"
#else
#define TITLE "JetSim"
#endif

/* Everything the renderer needs to know about the sky at one moment. sky_update() fills it from the
 * hour of the day; render() only reads it. Lights are directional (w = 0 in the position, so the
 * 4-vector is a direction towards the light, not a place). */
typedef struct Sky {
    float sun_dir[4];     /* light direction (towards the sun), w = 0 */
    float sun_col[4];
    float moon_dir[4];
    float moon_col[4];
    float fill_dir[4];
    float fill_col[4];
    float ambient[4];
    float horizon[3];
    float zenith[3];
    float sun_vec[3];     /* unit vector towards the sun, for the sky disc */
    float sun_warm;       /* 0 = white-yellow, 1 = deep orange */
    float sun_vis;        /* sun disc opacity (0 below the horizon) */
    float moon_vis;       /* moon disc opacity */
    float moon_halo;      /* moon halo opacity: faint in the orange dusk */
    float moon_warm;      /* 0 = white-blue (high), 1 = yellow-orange (on the horizon) */
    float star_vis;       /* 0 by day, 1 in the dark */
    float star_angle;     /* rotation of the star sphere about the celestial pole, radians */
} Sky;

/* The OpenGL capability report: text lines built once at start-up and shown on F1. */
typedef struct Report {
    char line[MAX_LINES][LINE_LEN];
    int nlines;
} Report;

/* Application state that is not part of the simulated world: display switches and the clock. */
typedef struct App {
    float hour;                    /* time of day, 0..24 (drives the sky; decoupled from the simulation) */
    float time;                    /* simulated seconds since start (stops while paused) */
    int paused, tod_auto, fog_on, light_on, wire, show_report, vsync;   /* the F-key toggles */
    double fps, frame_ms;          /* averaged over half a second, for the HUD */
} App;

/* ------------------------------------------------------------------ */
/* capability report                                                   */

/* Is 'name' one of the words of the space separated extension list? A plain strstr() would also
 * match inside a longer name (GL_ARB_shadow inside GL_ARB_shadow_ambient), so the match must start
 * at the beginning or after a space, and end at a space or at the end of the string. */
static int ext_has(const char *exts, const char *name)
{
    const char *p = exts;
    size_t n = strlen(name);

    if (!exts) return 0;
    while ((p = strstr(p, name)) != NULL) {
        if ((p == exts || p[-1] == ' ') && (p[n] == ' ' || p[n] == '\0'))
            return 1;
        p += n;
    }
    return 0;
}

/* The next free line of the report. When the report is full, a scratch buffer is returned instead,
 * so callers can keep writing without checking and nothing overflows (the extra lines are lost). */
static char *next_line(Report *r)
{
    static char scratch[LINE_LEN];
    if (r->nlines >= MAX_LINES)
        return scratch;
    return r->line[r->nlines++];
}

static const char *yesno(int v) { return v ? "YES" : "NO"; }

/* Asks the driver what it can do and writes the answers into the report (and to the log).
 * The point is to know, on each machine (a PC, AROS with a software renderer...), which techniques
 * are available for later steps: shadow mapping needs depth textures and shadow comparison, and if
 * they are missing the report says to use projected shadows instead. A feature counts as present if
 * the OpenGL version is high enough to include it in the core (1.3 multitexture, 1.4 depth texture and
 * shadow compare, 2.0 non-power-of-two textures, 3.0 framebuffer objects) or if the extension is listed. */
static void query_caps(Report *r, int vsync)
{
    const char *vendor, *renderer, *version, *exts;
    int maj = 0, min = 0, depth, stencil, dbuf, maxtex = 0;
    int ver14, has_depth, has_shadow, has_fbo, has_npot, has_mt;
    int i;

    r->nlines = 0;
    vendor   = (const char *)glGetString(GL_VENDOR);
    renderer = (const char *)glGetString(GL_RENDERER);
    version  = (const char *)glGetString(GL_VERSION);
    exts     = (const char *)glGetString(GL_EXTENSIONS);
    if (!vendor) vendor = "?";
    if (!renderer) renderer = "?";
    if (!version) version = "?";
    sscanf(version, "%d.%d", &maj, &min);         /* "2.1 Mesa 23.0" -> 2, 1 */
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxtex);
    plat_gl_bits(&depth, &stencil, &dbuf);

    ver14      = (maj > 1 || (maj == 1 && min >= 4));
    has_depth  = ver14 || ext_has(exts, "GL_ARB_depth_texture");
    has_shadow = ver14 || ext_has(exts, "GL_ARB_shadow");
    has_fbo    = maj >= 3 || ext_has(exts, "GL_EXT_framebuffer_object")
                          || ext_has(exts, "GL_ARB_framebuffer_object");
    has_npot   = maj >= 2 || ext_has(exts, "GL_ARB_texture_non_power_of_two");
    has_mt     = (maj > 1 || (maj == 1 && min >= 3))
                          || ext_has(exts, "GL_ARB_multitexture");

    SDL_snprintf(next_line(r), LINE_LEN, "VENDOR: %s", vendor);
    SDL_snprintf(next_line(r), LINE_LEN, "RENDERER: %s", renderer);
    SDL_snprintf(next_line(r), LINE_LEN, "VERSION: %s", version);
    SDL_snprintf(next_line(r), LINE_LEN, "DEPTH BITS: %d  STENCIL BITS: %d  DOUBLE BUFFER: %s",
                 depth, stencil, yesno(dbuf));
    SDL_snprintf(next_line(r), LINE_LEN, "VSYNC: %s  MAX TEXTURE: %d", yesno(vsync), maxtex);
    SDL_snprintf(next_line(r), LINE_LEN, "DEPTH TEXTURE: %s  SHADOW COMPARE: %s",
                 yesno(has_depth), yesno(has_shadow));
    SDL_snprintf(next_line(r), LINE_LEN, "FBO: %s  NPOT TEXTURES: %s  MULTITEXTURE: %s",
                 yesno(has_fbo), yesno(has_npot), yesno(has_mt));
    SDL_snprintf(next_line(r), LINE_LEN, "STENCIL BUFFER: %s", yesno(stencil > 0));
    SDL_snprintf(next_line(r), LINE_LEN, "SHADOW MAPPING: %s",
                 (has_depth && has_shadow)
                     ? (has_fbo ? "POSSIBLE (FBO)" : "POSSIBLE (COPY TO TEXTURE)")
                     : "NOT AVAILABLE - USE PROJECTED SHADOWS");

    for (i = 0; i < r->nlines; i++)
        SDL_Log("%s", r->line[i]);
}

/* ------------------------------------------------------------------ */
/* sky / time of day                                                   */

/* Where the sun is: a site in the Sahel / sub-Saharan Africa (13 N) at a declination of
 * +16 deg (late April / mid August), solar noon at 12:15 local time. That gives sunrise
 * about 06:00 and sunset about 18:30, a short tropical dusk (civil twilight ends ~18:55,
 * astronomical ~19:35) and a sun that passes almost overhead at noon. */
#define SITE_LAT_DEG   13.0f      /* latitude of the imaginary site, degrees north */
#define SITE_DEC_DEG   16.0f      /* declination of the sun on the chosen day (the season) */
#define SOLAR_NOON     12.25f     /* local clock time when the sun crosses the meridian */
#define DEG2RAD        0.01745329f

/* Computes the whole look of the sky for a time of day. No OpenGL here, only numbers.
 *
 * Sun position: the standard astronomical formulas. The hour angle h is how far the sun has moved
 * from the meridian (15 degrees per hour); with the site's latitude and the sun's declination:
 *     sin(elevation) = sin(lat) sin(dec) + cos(lat) cos(dec) cos(h)
 * and the east and north components of the direction follow from the same triangle. The direction
 * is then mapped to the game's axes (+X east, -Z north, +Y up).
 *
 * Colours: every quantity is a blend between a "night" and a "day" value (n_xxx / d_xxx below), driven
 * by smooth 0..1 curves of the sun's elevation e in degrees. m_smooth(a, b, e) rises from 0 at a to 1
 * at b (and falls if a > b). Different curves are used on purpose: direct sunlight switches on in a few
 * degrees around the horizon, while the general sky brightness changes slowly from -13 to +8 degrees,
 * which gives a long glow after sunset. 'warm' reddens the sun near the horizon, 'twil' adds an orange
 * tint to the horizon colour around sunset and sunrise (strongest at -2 degrees). */
static void sky_update(Sky *s, float hour)
{
    /* colour table: n_ = night, d_ = day, c_ = fixed colours, RGB 0..1 */
    static const float c_white[3]   = { 1.00f, 0.97f, 0.90f };      /* sunlight high in the sky */
    static const float c_orange[3]  = { 1.00f, 0.52f, 0.22f };     /* sunlight at the horizon */
    static const float c_moon[3]    = { 0.15f, 0.19f, 0.30f };      /* faint blue moonlight */
    static const float n_amb[3]     = { 0.07f, 0.08f, 0.16f };      /* ambient light: what shadowed faces get */
    static const float d_amb[3]     = { 0.32f, 0.34f, 0.40f };
    static const float n_fill[3]    = { 0.025f, 0.035f, 0.07f };    /* fill light from straight above (the sky) */
    static const float d_fill[3]    = { 0.16f, 0.20f, 0.28f };
    static const float n_hor[3]     = { 0.05f, 0.06f, 0.12f };      /* sky colour at the horizon (also the fog colour) */
    static const float d_hor[3]     = { 0.82f, 0.78f, 0.68f };
    static const float n_zen[3]     = { 0.015f, 0.03f, 0.09f };     /* sky colour straight up */
    static const float d_zen[3]     = { 0.28f, 0.50f, 0.84f };
    static const float tw_tint[3]   = { 0.45f, 0.20f, 0.05f };     /* orange added to the horizon at dusk and dawn */
    float h, lat, dec, sin_e, east, north, e, sun_k, sky_k, warm, twil, v, moon;
    Vec3 d;
    int i;

    h = (hour - SOLAR_NOON) * 15.0f * DEG2RAD;           /* hour angle */
    lat = SITE_LAT_DEG * DEG2RAD;
    dec = SITE_DEC_DEG * DEG2RAD;
    sin_e = m_sin(lat) * m_sin(dec) + m_cos(lat) * m_cos(dec) * m_cos(h);
    east  = -m_cos(dec) * m_sin(h);
    north = m_sin(dec) * m_cos(lat) - m_cos(dec) * m_sin(lat) * m_cos(h);
    d = v3_norm(v3(east, sin_e, -north));                /* +X east, -Z north */
    e = m_asin(m_clampf(sin_e, -1.0f, 1.0f)) / DEG2RAD;  /* sun elevation, degrees */

    sun_k = m_smooth(-1.0f, 5.0f, e);                    /* direct sunlight: full from +5 degrees, none under -1 */
    sky_k = m_smooth(-13.0f, 8.0f, e);                   /* sky brightness: long twilight glow */
    warm = 1.0f - m_clampf(e / 20.0f, 0.0f, 1.0f);       /* 1 at the horizon, 0 from 20 degrees up */
    twil = m_clampf(1.0f - m_fabs(e + 2.0f) / 12.0f, 0.0f, 1.0f);   /* a tent: peak at -2 degrees, zero beyond +-12 */

    /* lights: the sun from its real direction, the "fill" light always from straight above (sky light) */
    s->sun_dir[0] = d.x; s->sun_dir[1] = d.y; s->sun_dir[2] = d.z; s->sun_dir[3] = 0.0f;
    s->fill_dir[0] = 0.0f; s->fill_dir[1] = 1.0f; s->fill_dir[2] = 0.0f; s->fill_dir[3] = 0.0f;
    for (i = 0; i < 3; i++) {
        s->sun_col[i]  = m_lerpf(c_white[i], c_orange[i], warm) * sun_k;      /* white to orange, off at night */
        s->ambient[i]  = m_lerpf(n_amb[i], d_amb[i], sky_k);
        s->fill_col[i] = m_lerpf(n_fill[i], d_fill[i], sky_k);
        v = m_lerpf(n_hor[i], d_hor[i], sky_k) + tw_tint[i] * twil * 0.5f;
        s->horizon[i]  = m_clampf(v, 0.0f, 1.0f);
        s->zenith[i]   = m_lerpf(n_zen[i], d_zen[i], sky_k);
    }
    s->sun_col[3] = s->fill_col[3] = s->ambient[3] = 1.0f;

    /* moon: always opposite the sun (a full moon), lights the land once the sun is low */
    moon = m_smooth(-4.0f, -16.0f, e);
    s->moon_dir[0] = -d.x; s->moon_dir[1] = -d.y; s->moon_dir[2] = -d.z; s->moon_dir[3] = 0.0f;
    for (i = 0; i < 3; i++)
        s->moon_col[i] = c_moon[i] * moon;
    s->moon_col[3] = 1.0f;

    /* values for the discs and stars that are drawn in the sky */
    s->sun_vec[0] = d.x; s->sun_vec[1] = d.y; s->sun_vec[2] = d.z;
    s->sun_warm = warm;
    s->sun_vis = m_smooth(-12.0f, -3.0f, e);             /* the disc is clipped at the horizon; this only fades the glow */
    s->moon_vis = m_smooth(2.0f, -2.0f, e);
    s->moon_halo = m_smooth(-2.0f, -10.0f, e);
    s->star_vis = m_smooth(-5.0f, -17.0f, e);              /* appear in the dusk, full in the dark */
    s->star_angle = hour * 15.0f * DEG2RAD;                /* the sky turns 15 deg an hour */
    s->moon_warm = 1.0f - m_smooth(0.0f, 18.0f, -e);     /* the moon is the sun mirrored: elevation = -e */
}

/* ------------------------------------------------------------------ */
/* rendering                                                           */

#define DISC_SEG  32            /* segments of a sun / moon disc */
#define SKY_DIST  3000.0f       /* radius of the sky sphere, m. The sky is drawn with only the camera ROTATION,
                                 * so it never moves with the camera position: its distance only has to be
                                 * larger than the near plane and smaller than the far plane (view range + 2 km) */
#define DOME_SEG  24            /* segments around the horizon of the dome */

/* Sky dome: bands by elevation angle, drawn in 3D with only the camera
 * rotation loaded, so the horizon follows both pitch and roll.
 *
 * The dome is a half sphere made of 7 rings (bands) of 24 quads. Each ring edge has a colour that is
 * a blend of horizon and zenith colour; the GPU interpolates between the edges (smooth shading), which
 * gives a gradient with no texture. The blend weights tt[] are NOT proportional to the angle: the
 * colour changes quickly in the first degrees above the horizon, so the horizon stays a crisp line.
 * Depth test, lighting, fog and culling are off: the sky is simply painted first, behind everything. */
static void draw_sky_dome(const Sky *s, const float rot[16])
{
    /* the colour changes fast just above the horizon, so the horizon line stays crisp */
    static const float elev_deg[8] = { 0.0f, 1.5f, 4.0f, 8.0f, 16.0f, 32.0f, 56.0f, 90.0f };   /* ring elevations */
    static const float tt[8]       = { 0.0f, 0.12f, 0.24f, 0.40f, 0.58f, 0.78f, 0.93f, 1.0f };   /* colour blend per ring */
    float e0, e1, r0, r1, ya, yb, t0, t1, a0, a1, c0[3], c1[3];
    int i, j, k;

    glLoadMatrixf(rot);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_LIGHTING);
    glDisable(GL_FOG);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glShadeModel(GL_SMOOTH);              /* the 3D pass leaves GL_FLAT set */

    glBegin(GL_QUADS);
    for (j = 0; j < 7; j++) {
        e0 = elev_deg[j] * PI_F / 180.0f;
        e1 = elev_deg[j + 1] * PI_F / 180.0f;
        t0 = tt[j];
        t1 = tt[j + 1];
        for (k = 0; k < 3; k++) {
            c0[k] = m_lerpf(s->horizon[k], s->zenith[k], t0);
            c1[k] = m_lerpf(s->horizon[k], s->zenith[k], t1);
        }
        r0 = SKY_DIST * m_cos(e0);  ya = SKY_DIST * m_sin(e0);       /* ring radius and height on the sphere */
        r1 = SKY_DIST * m_cos(e1);  yb = SKY_DIST * m_sin(e1);
        for (i = 0; i < DOME_SEG; i++) {
            a0 = (float)i * 2.0f * PI_F / (float)DOME_SEG;
            a1 = (float)(i + 1) * 2.0f * PI_F / (float)DOME_SEG;
            glColor3f(c0[0], c0[1], c0[2]);
            glVertex3f(r0 * m_cos(a0), ya, r0 * m_sin(a0));
            glVertex3f(r0 * m_cos(a1), ya, r0 * m_sin(a1));
            glColor3f(c1[0], c1[1], c1[2]);
            glVertex3f(r1 * m_cos(a1), yb, r1 * m_sin(a1));
            glVertex3f(r1 * m_cos(a0), yb, r1 * m_sin(a0));
        }
    }
    glEnd();
}

/* One triangle of a sky disc, clipped against the horizon plane (y >= 0) so a disc
 * sinks behind the horizon instead of showing below it. v = x,y,z,alpha per vertex.
 *
 * This is one step of the Sutherland-Hodgman polygon clipping algorithm: walk the three edges; keep
 * the vertices above the plane, and where an edge crosses the plane add the crossing point (found by
 * linear interpolation of all four values, so the alpha is interpolated too). A triangle cut by a
 * plane gives 0, 3 or 4 vertices, hence the small fan. The depth buffer cannot do this job because
 * the sky is drawn with depth testing off. */
static void emit_clipped(float v[3][4], const float col[3])
{
    float o[4][4], s;
    int n = 0, i, k, pin, qin;
    const float *p, *q;

    for (i = 0; i < 3; i++) {
        p = v[i];                            /* edge p -> q */
        q = v[(i + 1) % 3];
        pin = p[1] >= 0.0f;
        qin = q[1] >= 0.0f;
        if (pin) {
            for (k = 0; k < 4; k++) o[n][k] = p[k];
            n++;
        }
        if (pin != qin) {
            s = p[1] / (p[1] - q[1]);
            for (k = 0; k < 4; k++) o[n][k] = p[k] + (q[k] - p[k]) * s;
            o[n][1] = 0.0f;
            n++;
        }
    }
    if (n < 3)
        return;
    glBegin(GL_TRIANGLE_FAN);
    for (i = 0; i < n; i++) {
        glColor4f(col[0], col[1], col[2], o[i][3]);
        glVertex3f(o[i][0], o[i][1], o[i][2]);
    }
    glEnd();
}

/* Stylised sky disc: soft halo plus a flat solid core, as a camera-facing billboard far
 * away, clipped at the horizon. Call with only the camera rotation loaded in the
 * modelview matrix and depth testing off.
 *
 * dir = unit direction of the centre, radius = fraction of SKY_DIST, alpha = opacity of the core,
 * halo = opacity of the glow. The disc lies in the plane perpendicular to dir, spanned by r and u
 * (built from a cross product with world up; if dir points straight up that product vanishes, so an
 * arbitrary axis is used). The halo is a wider fan (4.5 x the radius) that is translucent in the
 * middle and fully transparent at the rim; the core is drawn on top of it. */
static void draw_sky_disc(const float dir[3], float radius, const float col[3],
                          float alpha, float halo)
{
    Vec3 d, r, u, c, p0, p1;
    float ang, rad, tri[3][4];
    int i, k_pass;

    if (alpha <= 0.002f && halo <= 0.002f)
        return;
    d = v3_norm(v3(dir[0], dir[1], dir[2]));
    r = v3_cross(d, v3(0.0f, 1.0f, 0.0f));
    if (v3_len(r) < 0.01f) r = v3(1.0f, 0.0f, 0.0f);
    r = v3_norm(r);
    u = v3_cross(r, d);
    c = v3_scale(d, SKY_DIST);
    radius *= SKY_DIST;

    /* halo (centre translucent, edge transparent), then the flat core */
    for (k_pass = 0; k_pass < 2; k_pass++) {            /* pass 0 = halo, pass 1 = core */
        rad = k_pass == 0 ? radius * 4.5f : radius;
        for (i = 0; i < DISC_SEG; i++) {
            ang = (float)i * 2.0f * PI_F / (float)DISC_SEG;
            p0 = v3_add(c, v3_add(v3_scale(r, m_cos(ang) * rad), v3_scale(u, m_sin(ang) * rad)));
            ang = (float)(i + 1) * 2.0f * PI_F / (float)DISC_SEG;
            p1 = v3_add(c, v3_add(v3_scale(r, m_cos(ang) * rad), v3_scale(u, m_sin(ang) * rad)));
            tri[0][0] = c.x;  tri[0][1] = c.y;  tri[0][2] = c.z;  tri[0][3] = k_pass == 0 ? halo * 0.40f : alpha;
            tri[1][0] = p0.x; tri[1][1] = p0.y; tri[1][2] = p0.z; tri[1][3] = k_pass == 0 ? 0.0f : alpha;
            tri[2][0] = p1.x; tri[2][1] = p1.y; tri[2][2] = p1.z; tri[2][3] = k_pass == 0 ? 0.0f : alpha;
            emit_clipped(tri, col);
        }
    }
}

/* ------------------------------------------------------------------ */
/* stars: a fixed random sky, turning about the celestial pole           */

#define NSTARS 900

typedef struct Star {
    float x, y, z;         /* unit vector */
    float b;               /* brightness 0..1 */
    float c[3];            /* colour */
} Star;

static Star g_star[NSTARS];
static int g_stars_ready = 0;

/* A private random generator with a fixed seed: the star pattern is the same on every run (and is
 * not affected by anything else that uses random numbers). Same recurrence as the particle system's. */
static unsigned long g_rng = 12345UL;

/* next number 0..1 (uses 24 bits of the generator state) */
static float frand(void)               /* 0..1 */
{
    g_rng = (g_rng * 1664525UL + 1013904223UL) & 0xFFFFFFFFUL;
    return (float)(g_rng >> 8) / 16777216.0f;
}

/* Makes the star field once. A point is uniformly distributed on a sphere if its height z is uniform
 * in -1..1 and its angle around the axis is uniform in 0..2 pi (Archimedes: equal heights cut equal
 * areas), which avoids the crowding at the poles you would get from random latitudes. */
static void stars_init(void)
{
    int i;
    float z, ph, r, t, f;

    for (i = 0; i < NSTARS; i++) {
        z = 2.0f * frand() - 1.0f;
        ph = 2.0f * PI_F * frand();
        r = m_sqrt(1.0f - z * z);
        g_star[i].x = r * m_cos(ph);
        g_star[i].y = z;
        g_star[i].z = r * m_sin(ph);
        f = frand();
        g_star[i].b = 0.25f + 0.75f * f * f * f;          /* many dim stars, a few bright ones */
        t = frand();                                      /* colour: 60 % white, 25 % bluish, 15 % orange */
        if (t < 0.6f)       { g_star[i].c[0] = 1.00f; g_star[i].c[1] = 1.00f; g_star[i].c[2] = 1.00f; }
        else if (t < 0.85f) { g_star[i].c[0] = 0.78f; g_star[i].c[1] = 0.86f; g_star[i].c[2] = 1.00f; }
        else                { g_star[i].c[0] = 1.00f; g_star[i].c[1] = 0.88f; g_star[i].c[2] = 0.68f; }
    }
    g_stars_ready = 1;
}

/* Draws the stars as points, turning with the time of day. Call with only the camera rotation loaded
 * and depth testing off (like the dome).
 *
 * The whole sphere rotates about the celestial pole, which is the north direction tilted up by the
 * latitude of the site; the angle is 15 degrees per hour (star_angle). The rotation of a vector v about
 * a unit axis k by an angle is done with Rodrigues' formula:  v cos + (k x v) sin + k (k.v)(1 - cos).
 * Stars below the horizon are skipped and the ones near it are dimmed (haze). Two passes draw the dim
 * stars 1 pixel and the bright ones (brightness above 0.72) 2 pixels big: the point size cannot be
 * changed between glBegin and glEnd, so the stars are sorted by size by looping twice. */
static void draw_stars(const Sky *s)
{
    float lat, kx, ky, kz, ca, sa, kd, vx, vy, vz, rx, ry, rz, a, hz;
    int i, pass;

    if (s->star_vis <= 0.01f)
        return;
    if (!g_stars_ready)
        stars_init();
    lat = SITE_LAT_DEG * DEG2RAD;
    kx = 0.0f; ky = m_sin(lat); kz = -m_cos(lat);          /* celestial pole: north, lat above the horizon */
    ca = m_cos(s->star_angle);
    sa = m_sin(s->star_angle);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (pass = 0; pass < 2; pass++) {
        glPointSize(pass == 0 ? 1.0f : 2.0f);
        glBegin(GL_POINTS);
        for (i = 0; i < NSTARS; i++) {
            if ((g_star[i].b > 0.72f) != (pass == 1))
                continue;
            vx = g_star[i].x; vy = g_star[i].y; vz = g_star[i].z;
            kd = kx * vx + ky * vy + kz * vz;
            rx = vx * ca + (ky * vz - kz * vy) * sa + kx * kd * (1.0f - ca);
            ry = vy * ca + (kz * vx - kx * vz) * sa + ky * kd * (1.0f - ca);
            rz = vz * ca + (kx * vy - ky * vx) * sa + kz * kd * (1.0f - ca);
            if (ry <= 0.0f)
                continue;                                   /* below the horizon */
            hz = m_smooth(0.0f, 0.12f, ry);                 /* dimmer in the haze near the horizon */
            a = g_star[i].b * s->star_vis * hz;
            if (a < 0.02f)
                continue;
            glColor4f(g_star[i].c[0], g_star[i].c[1], g_star[i].c[2], a);
            glVertex3f(rx * SKY_DIST, ry * SKY_DIST, rz * SKY_DIST);
        }
        glEnd();
    }
    glDisable(GL_BLEND);
    glPointSize(1.0f);
}

/* Size factor of the sun / moon disc: full size at the horizon, shrinking to 55 % higher up (elev_y is
 * the vertical component of the unit direction). In reality the discs have the same size; this
 * exaggeration near the horizon is a stylistic choice that makes sunset more dramatic. */
static float disc_scale(float elev_y)
{
    return m_lerpf(1.0f, 0.55f, m_smooth(0.05f, 0.85f, elev_y));
}

/* Sun and moon discs with alpha blending (the halo needs it). The moon is exactly opposite the sun
 * (a permanent full moon, as sky_update() states); both change colour near the horizon. */
static void draw_celestials(const Sky *s)
{
    static const float sun_hi[3]  = { 1.00f, 0.95f, 0.72f };
    static const float sun_lo[3]  = { 1.00f, 0.50f, 0.18f };
    static const float moon_c[3]  = { 0.82f, 0.88f, 1.00f };
    static const float moon_lo[3] = { 1.00f, 0.74f, 0.38f };
    float mc[3];
    float sc[3], md[3];
    int i;

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (i = 0; i < 3; i++) {
        sc[i] = m_lerpf(sun_hi[i], sun_lo[i], s->sun_warm);
        md[i] = -s->sun_vec[i];
        mc[i] = m_lerpf(moon_c[i], moon_lo[i], s->moon_warm);
    }
    /* both discs shrink as they climb: full size at the horizon, ~55% high up */
    draw_sky_disc(s->sun_vec, 0.042f * disc_scale(s->sun_vec[1]), sc, s->sun_vis, s->sun_vis);
    draw_sky_disc(md, 0.030f * disc_scale(md[1]), mc, s->moon_vis, s->moon_halo);
    glDisable(GL_BLEND);
}

/* Sets up the three OpenGL lights from the sky: LIGHT0 the sun, LIGHT1 the fill light from above,
 * LIGHT2 the moon. Only the diffuse colour is used: ambient comes from the global light-model ambient,
 * and specular is zero because every surface is matte flat-shaded. Light positions are transformed by the
 * modelview matrix that is current when glLightfv(GL_POSITION) is called, so this must be called after
 * the VIEW matrix is loaded: the sun then stays fixed in the world while the camera turns. */
static void apply_lights(const Sky *s)
{
    static const float zero[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, s->ambient);
    glLightfv(GL_LIGHT0, GL_POSITION, s->sun_dir);
    glLightfv(GL_LIGHT0, GL_AMBIENT, zero);
    glLightfv(GL_LIGHT0, GL_DIFFUSE, s->sun_col);
    glLightfv(GL_LIGHT0, GL_SPECULAR, zero);
    glLightfv(GL_LIGHT1, GL_POSITION, s->fill_dir);
    glLightfv(GL_LIGHT1, GL_AMBIENT, zero);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, s->fill_col);
    glLightfv(GL_LIGHT1, GL_SPECULAR, zero);
    glLightfv(GL_LIGHT2, GL_POSITION, s->moon_dir);
    glLightfv(GL_LIGHT2, GL_AMBIENT, zero);
    glLightfv(GL_LIGHT2, GL_DIFFUSE, s->moon_col);
    glLightfv(GL_LIGHT2, GL_SPECULAR, zero);
}

/* ------------------------------------------------------------------ */
/* afterburner flames: one translucent orange cone per nozzle           */

/* One flame: a fan whose tip (alpha 0, 'len' metres behind the nozzle) fades out, and whose base ring
 * (alpha 0.6, radius r) sits on the nozzle exit. With smooth shading the opacity falls along the cone. */
static void flame_cone(float cx, float cy, float cz, float r, float len)
{
    int i;
    float t;

    glBegin(GL_TRIANGLE_FAN);
    glColor4f(1.0f, 0.55f, 0.08f, 0.0f);         /* tip, behind the nozzle (+Z): fades out */
    glVertex3f(cx, cy, cz + len);
    for (i = 0; i <= 12; i++) {
        t = 6.2831853f * (float)i / 12.0f;
        glColor4f(1.0f, 0.5f, 0.05f, 0.6f);
        glVertex3f(cx + r * m_cos(t), cy + r * m_sin(t), cz);
    }
    glEnd();
}

/* Call with the aircraft model matrix applied. A steady orange cone per nozzle whose
 * length follows the afterburner thrust (0 at dry power, full length at 150 %). */
static void draw_afterburner(const Aircraft *a)
{
    const AircraftDef *d = a->def;
    float len;
    int i;

    if (a->ab_level <= 0.01f)
        return;
    glDisable(GL_LIGHTING);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);                    /* translucent: must not hide things drawn after it */
    glShadeModel(GL_SMOOTH);
    len = 4.2f * a->ab_level;                 /* the flame grows with the afterburner light-up */
    for (i = 0; i < d->nnozzle; i++)
        flame_cone(d->nozzle[i].x, d->nozzle[i].y, d->nozzle[i].z, d->nozzle_r * 1.05f, len);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
}

/* ------------------------------------------------------------------ */
/* scene                                                               */

#define START_Z   960.0f

/* Everything that makes up the running game. Ownership, since step 5:
 *  - objs   owns all objects, including the player's Aircraft (allocated by the list);
 *  - ac     is just a convenience pointer to that Aircraft; it stays valid when the object array
 *           grows, because the Aircraft is a separate allocation (see objects_add_aircraft);
 *  - parts  is the particle array; it asks objs for hit tests and damage;
 *  - weap / fx hold the small amounts of state the weapons and effects modules need between steps. */
typedef struct Scene {
    Aircraft *ac;                  /* the player's aircraft: owned by the object list */
    int player_id;                 /* its object id */
    ObjectList objs;               /* aircraft, vehicles, airstrips, buildings */
    ParticleSystem parts;          /* dust, smoke, fire, projectiles */
    Weapons weap;                  /* gun / rocket timers */
    Effects fx;                    /* wheel dust, jet blast, crash smoke state */
    Camera cam;
    Mesh ac_mesh;
    Mesh ac_gear;
    Mesh ac_chute;
    Terrain terrain;
} Scene;

static Scene g_scene;

/* Joystick mapping: change these to suit your stick. Throttle stays on the
 * keyboard (W/S) unless JOY_AXIS_THROTTLE is set to an axis number.
 * An axis of (-1) means "not used". Axis values come from plat.c as -1..1. */
#define JOY_AXIS_ROLL      0
#define JOY_AXIS_PITCH     1
#define JOY_AXIS_YAW       (-1)   /* many sticks have a throttle slider here; use A/D */
#define JOY_AXIS_THROTTLE  (-1)
#define JOY_BTN_BRAKE      0
#define JOY_BTN_GEAR       1
#define JOY_BTN_CAMERA     2
#define JOY_BTN_AFTERBURN  3
#define JOY_BTN_GUN        4      /* hold: cannon (same as the X key) */
#define JOY_BTN_ROCKET     5      /* hold: rocket, one every 0.25 s (same as V) */

/* (Re)creates what stands and drives in the world from the scenario file; the player's aircraft stays.
 * Called at start-up and on every restart, so the convoy starts again from its first position and
 * destroyed buildings are rebuilt. If the file cannot be found, the game still runs with just the
 * runway, so a missing data folder is obvious (a message on the console) but never fatal. */
static void load_scenario(Scene *sc)
{
    int n;
    objects_clear_ground(&sc->objs);
    n = objects_load_scenario(&sc->objs, "scenario.txt");
    if (n < 0) {
        printf("scenario.txt not found: only the runway is placed\n");
        objects_add(&sc->objs, objects_find_def("runway"), v3(0.0f, 0.0f, 0.0f), 0.0f, 0.0f);
    } else {
        printf("scenario.txt: %d objects placed\n", n);
    }
}

/* Restart (R key, and once at start-up): a fresh aircraft on the runway, a clean particle system,
 * weapons re-armed (the aircraft's own re-init refills the rounds), crash effects cleared, and the
 * scenario reloaded. The object pose is copied from the new aircraft state right away, otherwise the
 * first frame would still show the old position. */
static void reset_flight(Scene *sc)
{
    aircraft_init(sc->ac, &DEF_G91Y, v3(0.0f, 0.0f, START_Z), 0.0f);
    camera_init(&sc->cam, sc->ac);
    objects_sync_aircraft(&sc->objs);
    particles_clear(&sc->parts);
    weapons_init(&sc->weap);
    effects_init(&sc->fx);
    load_scenario(sc);
}

/* Moves cur towards target by at most rate * dt and never overshoots. Used to turn the all-or-nothing
 * arrow keys into a smooth stick: holding a key ramps the control up over a fraction of a second and
 * releasing it ramps back, instead of jumping from 0 to full deflection (which would be violent and
 * unlike a real stick). */
static float approach(float cur, float target, float rate, float dt)
{
    float d = target - cur, step = rate * dt;
    if (d > step) return cur + step;
    if (d < -step) return cur - step;
    return target;
}

/* Joystick dead zone: ignores the small values an untouched stick reports (drift), and rescales the
 * rest so the output still reaches +-1 and starts from 0 (no jump when leaving the zone). */
static float deadzone(float v)
{
    if (m_fabs(v) < 0.08f) return 0.0f;
    return v > 0.0f ? (v - 0.08f) / 0.92f : (v + 0.08f) / 0.92f;
}

/* Text centred horizontally in a window of width w. The font is 6 pixels per character at scale 1, so the
 * text is half its width (3 px per character) left of the centre. */
static void text_center(int w, float y, float scale, float r, float g, float b, const char *s)
{
    font_text((float)w * 0.5f - (float)strlen(s) * 3.0f * scale, y, scale, r, g, b, s);
}

/* All the text on screen, drawn last, in 2D pixel coordinates (font_begin / font_end set up and
 * restore the 2D projection). Layout: statistics at the top left; help lines and flight data at the
 * bottom (the flight data lines are the important ones, so they are bigger and coloured: green normally,
 * amber under 25 % fuel, red under 10 % or at flameout); warnings in the middle of the screen. */
static void draw_hud(const App *app, const Scene *sc, const Report *rep,
                     int w, int h, int tris)
{
    const Aircraft *a = sc->ac;
    char buf[160];
    int hh, mm, i, hdg;
    float sm, bg, lsm, lbg, y, ttg;

    /* text scales and line heights follow the window size (640x480 .. HD) */
    sm = w >= 960 ? 2.0f : 1.0f;
    bg = sm + 1.0f;
    lsm = 8.0f * sm + 2.0f;
    lbg = 8.0f * bg + 4.0f;

    font_begin(w, h);
    hh = (int)app->hour;                                   /* time of day as hours and minutes */
    mm = (int)((app->hour - (float)hh) * 60.0f);
    SDL_snprintf(buf, sizeof(buf), "FPS %.1f  FRAME %.2f MS  TRIS %d  TIME %02d:%02d",
                 app->fps, app->frame_ms, tris, hh, mm);
    font_text(6.0f, 6.0f, bg, 1.0f, 1.0f, 1.0f, buf);
    SDL_snprintf(buf, sizeof(buf), "TERRAIN DETAIL %s  RANGE %s %d KM  %d TRIS (LIMIT %d)",
                 terrain_detail_name(sc->terrain.detail), terrain_range_name(sc->terrain.range),
                 (int)(terrain_range_dist(sc->terrain.range) / 1000.0f + 0.5f),
                 sc->terrain.ntri, terrain_detail_limit(sc->terrain.detail));
    font_text(6.0f, 6.0f + lbg, sm, 0.8f, 1.0f, 0.8f, buf);
    SDL_snprintf(buf, sizeof(buf), "OBJECTS %d  PARTICLES %d  CANNON ROUNDS %d",
                 objects_count(&sc->objs), particles_count(&sc->parts), a->rounds);
    font_text(6.0f, 6.0f + lbg + lsm, sm, 0.8f, 1.0f, 0.8f, buf);
#ifdef _DEBUG
    font_text((float)w - 5.0f * 6.0f * sm - 8.0f, 6.0f + lbg, sm, 1.0f, 0.4f, 0.4f, "DEBUG");
#endif

    /* bottom block: two help lines, then two flight-data lines */
    y = (float)h - lsm - 2.0f;                          /* second help line */
    font_text(6.0f, y, sm, 0.9f, 0.9f, 0.9f,
              "SPACE PAUSE  F1 REPORT  F2 WIRE  F3 FOG  F4 LIGHT  F5 VSYNC  F6 TIME  F7 DETAIL  [ ] HOUR");
    y -= lsm;
    font_text(6.0f, y, sm, 0.9f, 0.9f, 0.9f,
              "ARROWS PITCH/ROLL  A/D RUDDER  W/S THR (W AGAIN >100%=AB)  B BRAKE  G GEAR  C CAMERA  R RESTART");
    y -= lsm;
    font_text(6.0f, y, sm, 0.9f, 0.9f, 0.9f,
              "F FLAPS  P DRAG CHUTE (ONCE)   KEYPAD VIEWS: 1-9 AROUND  5 DEFAULT  0 TOP  . BELOW  + - ZOOM");
    y -= lsm;
    font_text(6.0f, y, sm, 0.9f, 0.9f, 0.9f, "X CANNON (HOLD)  V ROCKET (TEST, UNLIMITED)");

    /* compass heading: atan2(east, north) of the nose direction, with north = -Z; 57.29578 = degrees per radian */
    hdg = (int)(m_atan2(a->fwd.x, -a->fwd.z) * 57.29578f + 0.5f);
    if (hdg < 0) hdg += 360;
    hdg %= 360;
    y -= lbg + 2.0f;
    /* line 1: heading, thrust, load factor, angle of attack, gear; flaps and chute are appended only when in use */
    SDL_snprintf(buf, sizeof(buf), "HDG %03d  THR %d%%  G %.1f  AOA %.1f  GEAR %s",
                 hdg, (int)(a->thrust_pct + 0.5f), a->g_load,
                 a->alpha * 57.2958f, a->gear_down ? "DOWN" : "UP");
    if (a->flap_pos > 0.01f) {
        size_t n = strlen(buf);
        SDL_snprintf(buf + n, sizeof(buf) - n, "  FLAPS %d", (int)(a->flap_pos * a->def->flap_deg + 0.5f));
    }
    if (a->chute) {
        size_t n = strlen(buf);
        SDL_snprintf(buf + n, sizeof(buf) - n, "  CHUTE");
    }
    font_text(6.0f, y, bg, 0.7f, 1.0f, 0.7f, buf);
    y -= lbg;
    /* line 2: speed (m/s * 3.6 = km/h), Mach, altitude above sea level and above the ground, vertical speed */
    SDL_snprintf(buf, sizeof(buf), "SPD %d KMH  M %.2f  ALT %d M  AGL %d M  VS %.1f M/S",
                 (int)(a->speed * 3.6f), a->mach, (int)a->pos.y, (int)a->agl, a->vsi);
    font_text(6.0f, y, bg, 0.7f, 1.0f, 0.7f, buf);
    y -= lbg;
    {
        /* line 3: fuel, flow and endurance (kg / (kg/s) / 60 = minutes; 999 when the flow is zero) */
        float fcap = a->def->fuel_cap > 1.0f ? a->def->fuel_cap : 1.0f;     /* never divide by 0 */
        float pct = 100.0f * a->fuel / fcap;
        if (a->flameout)
            SDL_snprintf(buf, sizeof(buf), "FUEL 0 KG  FLAMEOUT");
        else
            SDL_snprintf(buf, sizeof(buf), "FUEL %d KG (%d%%)  FLOW %d KG/H  %d MIN",
                         (int)(a->fuel + 0.5f), (int)(pct + 0.5f), (int)(a->fuel_flow * 3600.0f + 0.5f),
                         a->fuel_flow > 0.001f ? (int)(a->fuel / a->fuel_flow / 60.0f) : 999);
        if (a->flameout || pct < 10.0f)
            font_text(6.0f, y, bg, 1.0f, 0.3f, 0.2f, buf);
        else if (pct < 25.0f)
            font_text(6.0f, y, bg, 1.0f, 0.8f, 0.2f, buf);
        else
            font_text(6.0f, y, bg, 0.7f, 1.0f, 0.7f, buf);
    }

    if (sc->cam.mode == CAM_COCKPIT)                       /* a simple aiming cross in the cockpit view */
        text_center(w, (float)h * 0.5f - 4.0f * bg, bg, 0.8f, 1.0f, 0.8f, "+");

    /* short messages when the flight model refused a command */
    if (a->flap_msg)
        text_center(w, (float)h * 0.34f, bg, 1.0f, 0.8f, 0.2f,
                    a->flap_msg == 1 ? "TOO FAST TO LOWER THE FLAPS" : "FLAPS OVER-SPEED - BLOWN BACK");
    if (a->chute_refused)
        text_center(w, (float)h * 0.40f, bg, 1.0f, 0.8f, 0.2f,
                    a->chute_refused == 1 ? "TOO FAST FOR THE DRAG CHUTE"
                                          : "DRAG CHUTE: ONLY ON THE GROUND, WHILE MOVING");

    /* the one big warning: crash > stall > "PULL UP" (under 5 s to impact at the present sink rate, below 400 m) */
    if (a->crashed) {
        SDL_snprintf(buf, sizeof(buf), "CRASHED - %s", a->crash_reason);
        text_center(w, (float)h * 0.30f, bg, 1.0f, 0.3f, 0.3f, buf);
        text_center(w, (float)h * 0.30f + lbg + 4.0f, bg, 1.0f, 1.0f, 1.0f, "PRESS R TO RESTART");
    } else if (a->stalled) {
        text_center(w, (float)h * 0.30f, bg + 1.0f, 1.0f, 0.8f, 0.2f, "STALL");
    } else if (!a->on_ground && a->vsi < -1.0f) {
        ttg = a->agl / -a->vsi;                       /* seconds to impact at this sink rate */
        if (ttg < 5.0f && a->agl < 400.0f)
            text_center(w, (float)h * 0.30f, bg + 1.0f, 1.0f, 0.3f, 0.3f, "PULL UP");
    }

    if (app->show_report) {                                /* F1: the capability report, under the statistics */
        y = 6.0f + lbg + lsm + 8.0f;
        for (i = 0; i < rep->nlines; i++)
            font_text(6.0f, y + (float)i * lsm, sm, 1.0f, 0.9f, 0.5f, rep->line[i]);
    }
    font_end();
}

/* Draws one complete frame. Order is important:
 *   1. clear to the horizon colour (also the fog colour, so far terrain fades into the background);
 *   2. projection: 60 degree vertical field of view, near plane 2 m, far plane = view range + 2 km;
 *   3. sky (dome, stars, sun, moon) with only the camera rotation, so it is infinitely far;
 *   4. the world with the full view matrix: fog, lights, terrain, objects, the aircraft;
 *   5. particles (they need the finished depth buffer), then the HUD in 2D.
 * 'tris' counts the triangles drawn, for the HUD. The terrain needs the camera data (TerrainView) to
 * decide its level of detail from the size of triangles on screen. */
static void render(const App *app, const Sky *sky, Scene *sc, const Report *rep, int w, int h)
{
    double top, right;
    float rot[16], view[16], mdl[16], fogc[4], vdist;
    int tris;
    TerrainView tv;

    glViewport(0, 0, w, h);
    glClearColor(sky->horizon[0] * 0.92f, sky->horizon[1] * 0.92f, sky->horizon[2] * 0.92f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    top = 2.0 * m_tan(30.0f * PI_F / 180.0f);          /* near plane 2 m, 60 deg vertical FOV */
    right = top * (double)w / (double)(h > 0 ? h : 1);     /* wider windows see more to the sides, not less up and down */
    vdist = terrain_range_dist(sc->terrain.range);
    glFrustum(-right, right, -top, top, 2.0, (double)vdist + 2000.0);
    glMatrixMode(GL_MODELVIEW);

    camera_rotation_matrix(&sc->cam, rot);
    camera_view_matrix(&sc->cam, view);

    /* sky dome, sun and moon: camera rotation only, behind everything */
    draw_sky_dome(sky, rot);
    glLoadMatrixf(rot);
    draw_stars(sky);
    draw_celestials(sky);

    /* world: from here on the depth buffer and back-face culling are on, with flat shading (every
     * triangle one colour, the look of the project and cheaper than smooth shading) */
    glLoadMatrixf(view);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glShadeModel(GL_FLAT);
    glPolygonMode(GL_FRONT_AND_BACK, app->wire ? GL_LINE : GL_FILL);

    /* linear fog from 12 % of the view range to the end of it: the terrain disappears into the haze
     * instead of being cut off at the far plane */
    if (app->fog_on) {
        fogc[0] = sky->horizon[0] * 0.92f; fogc[1] = sky->horizon[1] * 0.92f;
        fogc[2] = sky->horizon[2] * 0.92f; fogc[3] = 1.0f;
        glEnable(GL_FOG);
        glFogi(GL_FOG_MODE, GL_LINEAR);
        glFogf(GL_FOG_START, vdist * FOG_START_FRAC);
        glFogf(GL_FOG_END, vdist);
        glFogfv(GL_FOG_COLOR, fogc);
    } else {
        glDisable(GL_FOG);
    }

    if (app->light_on) {
        glEnable(GL_LIGHTING);
        glEnable(GL_LIGHT0);
        glEnable(GL_LIGHT1);
        glEnable(GL_LIGHT2);
        glEnable(GL_COLOR_MATERIAL);
        glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
        apply_lights(sky);        /* after the view matrix: the sun is fixed in the world */
    } else {
        glDisable(GL_LIGHTING);
    }

    /* the terrain chooses its triangles from the camera; tan_v, aspect and vp_h let it work out how many
     * pixels a triangle edge covers */
    tv.eye = sc->cam.pos; tv.fwd = sc->cam.fwd; tv.up = sc->cam.up; tv.right = sc->cam.right;
    tv.tan_v = m_tan(30.0f * PI_F / 180.0f);
    tv.aspect = (float)w / (float)(h > 0 ? h : 1);
    tv.vp_h = h;
    tris = terrain_draw(&sc->terrain, &tv);

    /* the objects come right after the terrain: both are opaque and write the depth buffer */
    tris += objects_draw(&sc->objs, sc->cam.pos);        /* runway, buildings, vehicles */

    /* the player's aircraft is drawn here and not by objects_draw(): it needs the gear, chute and flames.
     * In the cockpit view the camera is inside it, so the model is not drawn at all. */
    if (sc->cam.mode != CAM_COCKPIT) {
        aircraft_matrix(sc->ac, mdl);
        glPushMatrix();
        glMultMatrixf(mdl);
        mesh_draw(&sc->ac_mesh);
        tris += sc->ac_mesh.ntri;
        if (sc->ac->gear_down) {
            mesh_draw(&sc->ac_gear);
            tris += sc->ac_gear.ntri;
        }
        draw_afterburner(sc->ac);
        if (sc->ac->chute_open > 0.01f) {
            glTranslatef(0.0f, 0.45f, 6.1f);                 /* attachment point at the tail */
            glScalef(sc->ac->chute_open, sc->ac->chute_open, sc->ac->chute_open);   /* grows as it inflates */
            glDisable(GL_CULL_FACE);                         /* a thin canopy is seen from both sides */
            mesh_draw(&sc->ac_chute);
            glEnable(GL_CULL_FACE);
            tris += sc->ac_chute.ntri;
        }
        glPopMatrix();
    }

    /* particles last: opaque projectile lines, then the semi-transparent sprites. They must come
     * after everything opaque, so the depth buffer already holds the scene (a smoke puff behind a hill
     * or a building is then correctly hidden) and the blending has something to blend with. */
    glDisable(GL_LIGHTING);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    particles_draw(&sc->parts, &tv, vdist);
    draw_hud(app, sc, rep, w, h, tris);
}

/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* model loading                                                       */

/* Loads one OBJ file that the game cannot run without. If it cannot be found, shows an error box that
 * lists the folders that were searched (so the user can see where the data folder should be) and returns 0;
 * the caller then cleans up and exits. (There is no built-in fallback model any more.) */
static int load_required(const char *file, Mesh *m)
{
    char dirs[1024], msg[1600];

    if (obj_load(file, 1.0f, m, NULL))
        return 1;
    assets_search_list(dirs, (int)sizeof(dirs));
    SDL_snprintf(msg, sizeof(msg),
                 "Cannot load required file '%s'.\n\n"
                 "Searched in:\n%s\n"
                 "Run the game from the project folder, or use --data DIR.", file, dirs);
    plat_fatal(msg);
    return 0;
}

/* Loads the airframe, and the gear and chute models if the aircraft definition names them (they are
 * separate files because they are drawn only while the gear is down / the chute is out).
 * Returns 0 after showing a fatal error when a required model is missing. */
static int load_aircraft_meshes(const AircraftDef *d, Mesh *body, Mesh *gear, Mesh *chute)
{
    mesh_init(body);
    mesh_init(gear);
    mesh_init(chute);
    if (!load_required(d->model_file, body))
        return 0;
    if (d->gear_file && !load_required(d->gear_file, gear))
        return 0;
    if (d->chute_file && !load_required(d->chute_file, chute))
        return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* command line                                                        */

#define DEFAULT_W 640            /* small on purpose: software renderers (AROS) are limited by fill rate */
#define DEFAULT_H 480

/* The values of the command line options, set by parse_args(). */
typedef struct Options {
    int width, height;
    int fullscreen;
    int fps_cap;          /* 0 = unlimited */
    int vsync;
    const char *data_dir; /* NULL = search the default places */
    unsigned long seed;   /* terrain seed */
    const char *map_in, *map_save, *bmp_save;
    int map_only;         /* make / save the map, then exit without a window */
} Options;

/* The --help text. Printed in two printf calls because C89 compilers only guarantee string literals
 * of about 500 characters. */
static void print_usage(const char *prog)
{
    printf("JetSim - Fiat G.91Y flight simulator\n\n"
           "Usage: %s [options]\n\n"
           "  -r, --res WxH      window / screen size, e.g. 800x600 (default %dx%d)\n"
           "      --width N      window width\n"
           "      --height N     window height\n",
           prog, DEFAULT_W, DEFAULT_H);
    printf(
           "  -f, --fullscreen   full screen (switches the video mode to the given size)\n"
           "      --fps N        frame rate cap, 0 = unlimited (default 60)\n"
           "      --novsync      do not ask the driver for vsync\n"
           "      --data DIR     data folder (models, maps); default: data/, ../data/, next to the exe\n"
           "      --seed N       terrain seed (default %lu); same seed = same map\n"
           "      --map FILE     load the terrain from a map file instead of generating it\n"
           "      --save-map F   write the terrain to a map file (4096x4096 16-bit, ~32 MB)\n"
           "      --save-bmp F   write the terrain as an 8-bit greyscale bitmap\n"
           "      --map-only     with the two options above: save and exit, no window\n"
           "  -?, --help         show this help\n", TERRAIN_DEFAULT_SEED);
}

/* Reads the command line into *o (which main() has filled with the defaults first). Options that take
 * a value are only accepted when there is a next argument; an unknown or incomplete option prints the
 * usage and fails, so a typo is never silently ignored. The resolution and frame cap are range checked.
 * returns 1 = run, 0 = exit normally (help), -1 = exit with an error */
static int parse_args(int argc, char *argv[], Options *o)
{
    int i, w, h;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-?")) {
            print_usage(argv[0]);
            return 0;
        } else if (!strcmp(argv[i], "--fullscreen") || !strcmp(argv[i], "-f")) {
            o->fullscreen = 1;
        } else if (!strcmp(argv[i], "--novsync")) {
            o->vsync = 0;
        } else if ((!strcmp(argv[i], "--res") || !strcmp(argv[i], "-r")) && i + 1 < argc) {
            i++;
            if (sscanf(argv[i], "%d%*[xX]%d", &w, &h) != 2) {
                printf("Bad resolution '%s' (use WIDTHxHEIGHT)\n", argv[i]);
                return -1;
            }
            o->width = w;
            o->height = h;
        } else if (!strcmp(argv[i], "--width") && i + 1 < argc) {
            o->width = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--height") && i + 1 < argc) {
            o->height = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--data") && i + 1 < argc) {
            o->data_dir = argv[++i];
        } else if (!strcmp(argv[i], "--seed") && i + 1 < argc) {
            o->seed = (unsigned long)strtoul(argv[++i], NULL, 10);
        } else if (!strcmp(argv[i], "--map") && i + 1 < argc) {
            o->map_in = argv[++i];
        } else if (!strcmp(argv[i], "--save-map") && i + 1 < argc) {
            o->map_save = argv[++i];
        } else if (!strcmp(argv[i], "--save-bmp") && i + 1 < argc) {
            o->bmp_save = argv[++i];
        } else if (!strcmp(argv[i], "--map-only")) {
            o->map_only = 1;
        } else if (!strcmp(argv[i], "--fps") && i + 1 < argc) {
            o->fps_cap = atoi(argv[++i]);
        } else {
            printf("Unknown or incomplete option '%s'\n\n", argv[i]);
            print_usage(argv[0]);
            return -1;
        }
    }
    if (o->width < 320 || o->width > 8192 || o->height < 200 || o->height > 8192) {
        printf("Resolution %dx%d is out of range (320x200 .. 8192x8192)\n", o->width, o->height);
        return -1;
    }
    if (o->fps_cap < 0 || o->fps_cap > 1000) {
        printf("--fps must be between 0 and 1000\n");
        return -1;
    }
    return 1;
}

/* ------------------------------------------------------------------ */

/* Debug builds only: report any OpenGL error flagged since the last check, with the place it was found
 * (errors stay flagged until read, so check after each major phase). In release builds this vanishes. */
#ifdef _DEBUG
static void gl_check(const char *where)
{
    GLenum e;
    while ((e = glGetError()) != GL_NO_ERROR)
        SDL_Log("GL ERROR 0x%04X at %s", (unsigned)e, where);
}
#else
#define gl_check(where) ((void)0)
#endif

/* Start-up, the main loop and shutdown.
 *
 * The loop follows the classic "fix your timestep" pattern: each pass measures how much real time the last
 * frame took and adds it to an accumulator; the simulation then runs in as many FIXED 1/60 s steps as the
 * accumulator holds, and one frame is drawn. The physics therefore behaves the same at 20 or 200 fps (the
 * flight model and particles were tuned for a constant step) and a slow frame just runs several steps. */
int main(int argc, char *argv[])
{
    Input in;
    App app;
    Sky sky;
    Report rep;
    Options opt;
    Scene *sc = &g_scene;
    Controls ctl;
    double accum = 0.0, fps_acc = 0.0;
    unsigned long last, now, frame_end, target_ms;
    int fps_frames = 0, w, h, r;
    float kp = 0.0f, kr = 0.0f, ky = 0.0f, dtf, tgt;
    double frame_ms;

    opt.width = DEFAULT_W;
    opt.height = DEFAULT_H;
    opt.fullscreen = 0;
    opt.fps_cap = 60;
    opt.vsync = 1;
    opt.data_dir = NULL;
    opt.seed = TERRAIN_DEFAULT_SEED;
    opt.map_in = opt.map_save = opt.bmp_save = NULL;
    opt.map_only = 0;
    r = parse_args(argc, argv, &opt);
    if (r <= 0)
        return r < 0 ? 1 : 0;

    memset(&in, 0, sizeof(in));
    memset(&app, 0, sizeof(app));
    memset(&ctl, 0, sizeof(ctl));
    ctl.throttle_set = -1.0f;              /* < 0 = "no absolute throttle setting from a joystick axis" */
    app.hour = 15.5f;                      /* start in the afternoon */
    app.fog_on = 1;
    app.light_on = 1;
    app.show_report = 0;

    /* The terrain comes first, before any window exists: generating it takes seconds, and --map-only
     * (make or convert a map file, then quit) must work on a machine with no display. */
    if (opt.map_in) {
        printf("Loading map %s ...\n", opt.map_in);
        if (!terrain_load(&sc->terrain, opt.map_in)) {
            printf("Cannot load map '%s' (missing, damaged or not a 4096x4096 JSMP v1 file)\n", opt.map_in);
            return 1;
        }
    } else {
        printf("Generating the terrain, seed %lu (a few seconds; --save-map keeps it) ...\n", opt.seed);
        if (!terrain_generate(&sc->terrain, opt.seed)) {
            printf("Out of memory for the terrain\n");
            return 1;
        }
    }
    if (opt.map_save) {
        if (terrain_save(&sc->terrain, opt.map_save)) printf("Saved map %s\n", opt.map_save);
        else { printf("Cannot write %s\n", opt.map_save); terrain_free(&sc->terrain); return 1; }
    }
    if (opt.bmp_save) {
        if (terrain_save_bmp(&sc->terrain, opt.bmp_save)) printf("Saved bitmap %s\n", opt.bmp_save);
        else { printf("Cannot write %s\n", opt.bmp_save); terrain_free(&sc->terrain); return 1; }
    }
    if (opt.map_only) {
        terrain_free(&sc->terrain);
        return 0;
    }
    terrain_make_current(&sc->terrain);        /* terrain_height() (used by the physics) reads this terrain */

    if (!plat_init(TITLE, opt.width, opt.height, opt.fullscreen)) {
        terrain_free(&sc->terrain);
        return 1;
    }
    DBG(("Debug build (_DEBUG defined)"));
    DBG(("options: %dx%d fullscreen %d fps cap %d vsync %d", opt.width, opt.height,
         opt.fullscreen, opt.fps_cap, opt.vsync));
    app.vsync = plat_set_vsync(opt.vsync);
    target_ms = opt.fps_cap > 0 ? (unsigned long)(1000 / opt.fps_cap) : 0;     /* ms per frame for the cap, 0 = none */

    font_init();
    assets_init(opt.data_dir);             /* from here on data files are found (models, scenario) */
    if (!load_aircraft_meshes(&DEF_G91Y, &sc->ac_mesh, &sc->ac_gear, &sc->ac_chute)) {
        mesh_free(&sc->ac_mesh);
        mesh_free(&sc->ac_gear);
        mesh_free(&sc->ac_chute);
        font_shutdown();
        plat_shutdown();
        return 1;
    }
    /* step 5 start-up order: the object list first; then the object models (a missing model only
     * hides that object type); then tell the physics which list to ask for collisions
     * (world_set_objects) and build its air table from the current weather (world_physics_refresh);
     * only then create the player's aircraft, as the first object. */
    objects_init(&sc->objs);
    objects_defs_load();
    world_set_objects(&sc->objs);
    world_physics_refresh();
    sc->player_id = objects_add_aircraft(&sc->objs, objects_find_def("g91y"), v3(0.0f, 0.0f, START_Z), 0.0f, &sc->ac);
    if (sc->player_id < 0) {
        plat_fatal("Cannot create the player's aircraft (out of memory?).");
        return 1;
    }
    particles_init(&sc->parts, 0, &sc->objs);        /* 0 = default maximum (4000 particles) */
    reset_flight(sc);
    query_caps(&rep, app.vsync);
    gl_check("init");
    DBG(("terrain seed %lu, aircraft %d tris", sc->terrain.seed, sc->ac_mesh.ntri));

    last = plat_ticks();
    while (!in.quit) {
        now = plat_ticks();
        frame_ms = (double)(now - last);
        last = now;
        /* Cap a long frame (window dragged, debugger stop, disk stall) at 250 ms: otherwise the accumulator
         * would hold seconds of time and the game would freeze while it catches up. The simulation just
         * runs a little slower than real time after such a hiccup. */
        if (frame_ms > 250.0) frame_ms = 250.0;
        dtf = (float)(frame_ms / 1000.0);       /* the frame time, for things that ramp per frame (keys, zoom) */

        /* input: in.pressed = went down since the last poll (one-shot actions), in.down = held (continuous) */
        plat_poll(&in);
        if (in.pressed[KEY_ESC])   in.quit = 1;
        if (in.pressed[KEY_SPACE]) app.paused = !app.paused;
        if (in.pressed[KEY_F1])    app.show_report = !app.show_report;
        if (in.pressed[KEY_F2])    app.wire = !app.wire;
        if (in.pressed[KEY_F3])    app.fog_on = !app.fog_on;
        if (in.pressed[KEY_F7])    terrain_set_detail(&sc->terrain, (sc->terrain.detail + 1) % TERRAIN_DETAILS);
        /* the terrain range is fixed at VERY FAR (128 km); terrain_set_range() is kept for later */
        if (in.pressed[KEY_F4])    app.light_on = !app.light_on;
        if (in.pressed[KEY_F5])    app.vsync = plat_set_vsync(!app.vsync);
        if (in.pressed[KEY_F6])    app.tod_auto = !app.tod_auto;
        if (in.pressed[KEY_R])     { reset_flight(sc); kp = kr = ky = 0.0f; }
        if (in.pressed[KEY_C] || in.joy_pressed[JOY_BTN_CAMERA]) {
            camera_next_mode(&sc->cam);
            camera_update(&sc->cam, sc->ac, 0.0f);
        }

        /* keypad camera: a ring of views around the aircraft (like looking down at a clock)
         *   7 front-left   8 front   9 front-right
         *   4 left         5 default 6 right
         *   1 rear-left    2 rear    3 rear-right      0 top   . below   + / - zoom */
        if (in.pressed[KEY_KP5] || in.pressed[KEY_KP2]) camera_default_view(&sc->cam);
        if (in.pressed[KEY_KP8]) camera_set_view(&sc->cam, 180.0f, 10.0f);
        if (in.pressed[KEY_KP4]) camera_set_view(&sc->cam, -90.0f, 6.0f);
        if (in.pressed[KEY_KP6]) camera_set_view(&sc->cam, 90.0f, 6.0f);
        if (in.pressed[KEY_KP7]) camera_set_view(&sc->cam, -135.0f, 14.0f);
        if (in.pressed[KEY_KP9]) camera_set_view(&sc->cam, 135.0f, 14.0f);
        if (in.pressed[KEY_KP1]) camera_set_view(&sc->cam, -45.0f, 14.0f);
        if (in.pressed[KEY_KP3]) camera_set_view(&sc->cam, 45.0f, 14.0f);
        if (in.pressed[KEY_KP0]) camera_set_view(&sc->cam, 0.0f, 89.0f);
        if (in.pressed[KEY_KP_PERIOD]) camera_set_view(&sc->cam, 0.0f, -89.0f);
        if (in.down[KEY_KP_PLUS])  camera_zoom(&sc->cam, 1.0f - 1.2f * dtf);
        if (in.down[KEY_KP_MINUS]) camera_zoom(&sc->cam, 1.0f + 1.2f * dtf);

        /* flight controls: keys ramp smoothly, a joystick (if present) adds to them.
         * kp / kr / ky are the smoothed key deflections (they live across frames); a key ramps in at
         * 3..4 per second and back to centre faster (6..8 per second). Down arrow = stick back = pitch +1.
         * The throttle keys do not set the throttle but its RATE of change (0.4 per second). */
        tgt = (in.down[KEY_DOWN] ? 1.0f : 0.0f) - (in.down[KEY_UP] ? 1.0f : 0.0f);
        kp = approach(kp, tgt, tgt != 0.0f ? 3.0f : 6.0f, dtf);
        tgt = (in.down[KEY_RIGHT] ? 1.0f : 0.0f) - (in.down[KEY_LEFT] ? 1.0f : 0.0f);
        kr = approach(kr, tgt, tgt != 0.0f ? 4.0f : 8.0f, dtf);
        tgt = (in.down[KEY_D] ? 1.0f : 0.0f) - (in.down[KEY_A] ? 1.0f : 0.0f);
        ky = approach(ky, tgt, tgt != 0.0f ? 4.0f : 8.0f, dtf);
        ctl.pitch = kp;
        ctl.roll = kr;
        ctl.yaw = ky;
        ctl.brake = in.down[KEY_B] ? 1.0f : 0.0f;
        ctl.throttle_rate = ((in.down[KEY_W] ? 1.0f : 0.0f) - (in.down[KEY_S] ? 1.0f : 0.0f)) * 0.4f;
        ctl.throttle_set = -1.0f;
        if (in.joy_present) {                  /* the joystick adds to the keys; the sums are clamped to -1..1 */
            ctl.roll  = m_clampf(ctl.roll  + deadzone(in.joy_axis[JOY_AXIS_ROLL]), -1.0f, 1.0f);
            ctl.pitch = m_clampf(ctl.pitch + deadzone(in.joy_axis[JOY_AXIS_PITCH]), -1.0f, 1.0f);
            if (JOY_AXIS_YAW >= 0)
                ctl.yaw = m_clampf(ctl.yaw + deadzone(in.joy_axis[JOY_AXIS_YAW]), -1.0f, 1.0f);
            if (in.joy_down[JOY_BTN_BRAKE]) ctl.brake = 1.0f;
            if (JOY_AXIS_THROTTLE >= 0)
                ctl.throttle_set = m_clampf((1.0f - in.joy_axis[JOY_AXIS_THROTTLE]) * 0.5f, 0.0f, 1.0f);
        }
        /* one-shot commands: set here on the key press, and cleared inside the simulation step that
         * consumes them (below), so a press is never lost if a frame happens to run no step, nor
         * delivered twice if it runs several */
        if (in.pressed[KEY_P])
            ctl.chute_toggle = 1;
        if (in.pressed[KEY_F])
            ctl.flap_toggle = 1;
        if (in.pressed[KEY_G] || in.joy_pressed[JOY_BTN_GEAR])
            ctl.gear_toggle = 1;
        /* W stops at 100 %; press it again to go on into the afterburner range (up to ~150 %) */
        if (in.pressed[KEY_W])
            ctl.ab_request = 1;
        if (in.joy_pressed[JOY_BTN_AFTERBURN])
            ctl.ab_toggle = 1;

        accum += frame_ms;
        while (accum >= SIM_DT_MS) {                      /* as many fixed steps as the elapsed time allows */
            float dt = (float)(SIM_DT_MS / 1000.0);
            if (!app.paused) {                            /* paused: the world stands still, the camera does not */
                app.time += dt;
                /* Order of one fixed step. The aircraft moves first; the object list mirrors its new
                 * pose; then the things that depend on it: weapons (launch from the new muzzle
                 * positions), effects (dust under the new position), the other objects (vehicles drive,
                 * wrecks smoke), and last the particles (projectiles fly and may hit what the objects
                 * just did this step). The fire keys are read as "held down", not as one-shot presses. */
                aircraft_step(sc->ac, &ctl, dt);
                objects_sync_aircraft(&sc->objs);
                weapons_update(&sc->weap, sc->ac, sc->player_id, &sc->parts,
                               in.down[KEY_X] || in.joy_down[JOY_BTN_GUN],
                               in.down[KEY_V] || in.joy_down[JOY_BTN_ROCKET], dt);
                effects_update(&sc->fx, sc->ac, &sc->parts, dt);
                objects_update(&sc->objs, &sc->parts, dt);
                particles_update(&sc->parts, dt);
                ctl.gear_toggle = 0;               /* consumed */
                ctl.ab_request = 0;
                ctl.ab_toggle = 0;
                ctl.chute_toggle = 0;
                ctl.flap_toggle = 0;
                if (app.tod_auto) app.hour += dt * 0.5f;       /* F6 automatic time: half an hour per second */
            }
            camera_update(&sc->cam, sc->ac, dt);   /* also while paused: inspect the model */
            if (in.down[KEY_RBRACKET]) app.hour += dt * 2.0f;      /* ] and [ : 2 hours per second, also when paused */
            if (in.down[KEY_LBRACKET]) app.hour -= dt * 2.0f;
            if (app.hour >= 24.0f) app.hour -= 24.0f;              /* wrap round midnight */
            if (app.hour < 0.0f)   app.hour += 24.0f;
            accum -= SIM_DT_MS;
        }

        /* drawing: once per frame, with whatever state the last step left (no interpolation between steps) */
        sky_update(&sky, app.hour);
        plat_size(&w, &h);                    /* the window may have been resized: ask every frame */
        render(&app, &sky, sc, &rep, w, h);
        gl_check("render");
        plat_swap();

        /* frame statistics for the HUD: average over half a second so the numbers are readable */
        fps_frames++;
        fps_acc += frame_ms;
        if (fps_acc >= 500.0) {
            app.fps = (double)fps_frames * 1000.0 / fps_acc;
            app.frame_ms = fps_acc / (double)fps_frames;
            DBG(("fps %.1f  frame %.2f ms  spd %.0f  alt %.0f", app.fps, app.frame_ms,
                 (double)sc->ac->speed, (double)sc->ac->pos.y));
            fps_frames = 0;
            fps_acc = 0.0;
        }

        /* frame cap: some drivers (AROS) ignore vsync, so the app paces itself: sleep for whatever is left
         * of the frame's time slot (measured from the start of this frame). Sleeping also leaves the CPU
         * to other programs. */
        if (target_ms > 0) {
            frame_end = plat_ticks();
            if (frame_end - now < target_ms)
                plat_delay(target_ms - (frame_end - now));
        }
    }

    mesh_free(&sc->ac_mesh);
    mesh_free(&sc->ac_gear);
    mesh_free(&sc->ac_chute);
    /* release in reverse order of creation: particles (they point at the objects), the object list
     * (also frees the player's Aircraft), then the shared object models */
    particles_free(&sc->parts);
    objects_free(&sc->objs);
    objects_defs_free();
    terrain_free(&sc->terrain);
    font_shutdown();
    plat_shutdown();
    return 0;
}
