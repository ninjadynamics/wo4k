/* A light folder checked the way the game will read it, before it is installed into manifests/
 * or played with WO4K_LIGHTING_YAML: lighting.yaml, lights.txt and materials.txt side by side,
 * and light/nraceNN.light with its pictures (nraceNN.png, -over.png, -form.png) beside them.
 * The game says little when one of these is wrong: it ignores a lighting.yaml over 64 KB, drops a
 * picture of the wrong size, traces a baked track's light anew when its files are missing, and
 * goes without materials when materials.txt is not beside lighting.yaml. */
#ifndef WO_LIGHTCHECK_H
#define WO_LIGHTCHECK_H

#include "core/wo_base.h"

/* One line of the report: a problem (the game would not show what the folder means) or a note. */
typedef void (*WoLightCheckLine)(void *context, bool problem, const char *text);

/* Check folder, reporting each finding to line (may be NULL); returns the number of problems. */
size_t wo_light_check(const char *folder, WoLightCheckLine line, void *context);

#endif
