/* models.h - procedural low-poly models (the runway).
 * Aircraft, vehicle and building models are OBJ files (see objload.h); only the
 * runway is generated here (the terrain is in terrain.h). */
#ifndef MODELS_H
#define MODELS_H

#include "mesh.h"

void  model_build_runway(Mesh *m);     /* 2 km runway along Z at x = 0, y ~ 0 */

#endif
