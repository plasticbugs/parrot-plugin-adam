// MSVC has no strings.h. The plugin includes it for strcasecmp(), which
// MSVC has as _stricmp(), so the simulator's Windows build takes this one.
#pragma once
#include <string.h>
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
