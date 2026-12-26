#ifndef PADIMPORTS_H
#define PADIMPORTS_H

#include <windows.h>

/* Starts the addon and routes the game's XInput imports through it. Call it
 * outside DllMain; repeated calls do nothing. */
void pad_imports_install(HMODULE self);

#endif
