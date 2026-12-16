/* effects.h - smoke, dust and fire that come from the aircraft itself: wheel dust on dirt,
 * jet-blast dust at low level, and the fire and smoke of a crash. */
#ifndef EFFECTS_H
#define EFFECTS_H

#include "flight.h"
#include "particles.h"

typedef struct Effects {
    int   was_crashed;
    float smoke_time;        /* seconds the crash site keeps smoking */
    Vec3  crash_pos;
    float dust_acc;
    float blast_acc;
} Effects;

void effects_init(Effects *e);
void effects_update(Effects *e, const Aircraft *a, ParticleSystem *ps, float dt);

#endif
