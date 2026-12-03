// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: verified

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    int *OWNER p = malloc(4 * sizeof *p);
    (void)p;
    exit(0);
}
