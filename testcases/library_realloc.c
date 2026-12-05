// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: verified

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    int *OWNER p = malloc(4 * sizeof *p);
    p = realloc(p, 8 * sizeof *p);
    free(p);
}
