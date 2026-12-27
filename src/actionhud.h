#ifndef PADBIND_ACTIONHUD_H
#define PADBIND_ACTIONHUD_H

/* Rewrites the controller HUD's button guides (uGUIActionPalette) from the
 * addon's bindings: the trigger slots name what LT and RT do, and holding a
 * modifier lists every chord it leads. */
void actionhud_install(void (*log)(const char *line));

#endif
