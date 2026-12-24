/* What is heard of a world: events, daily life in view, the background. */
#ifndef FIRMAMENT_HEARING_H
#define FIRMAMENT_HEARING_H
#include "render.h"

/* once for every tick of the world, before its effects are cleared */
void hear_tick(const FwWorld *w, const FwView *v, double t);
/* once for every frame: daily life and, when beds is set, the background */
void hear_view(const FwWorld *w, const FwView *v, int beds, double t);

#endif
