// Single compilation unit for the vendored pl_mpeg (see README.md). Built with warnings disabled.
#define PL_MPEG_IMPLEMENTATION
#define PLM_NO_STDIO
#include <stddef.h> // size_t, which it only takes from <stdio.h>
#include "pl_mpeg.h"
