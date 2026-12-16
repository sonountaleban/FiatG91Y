/* weapons.h - firing the aircraft's guns and rockets into the particle system.
 * The cannon uses the aircraft's real round count (and so its mass). Rockets are for testing
 * only until the stores step: unlimited, no mass change. */
#ifndef WEAPONS_H
#define WEAPONS_H

#include "flight.h"
#include "particles.h"

typedef struct Weapons {
    float gun_acc;           /* rounds owed to the guns (fractions carry over between steps) */
    int   gun_side;          /* the muzzle the next round leaves from */
    float rocket_timer;      /* time until the next rocket may leave */
    int   rocket_side;
    int   rounds_fired;      /* statistics */
    int   rockets_fired;
} Weapons;

void weapons_init(Weapons *w);
/* One fixed step. owner = object id of the aircraft (its own projectiles never hit it). */
void weapons_update(Weapons *w, Aircraft *a, int owner, ParticleSystem *ps, int fire_gun, int fire_rocket, float dt);

#endif
