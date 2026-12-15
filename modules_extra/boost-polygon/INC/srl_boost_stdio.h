#pragma once
// Skips SRL's printf-only modules/dummy/stdio.h so that libstdc++ <cstdio> sees FILE.
#include_next <stdio.h>
