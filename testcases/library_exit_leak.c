// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: leak: p

#include <stdlib.h>

#include "borrowck.h"

void f(int c) {
    int *OWNER p = malloc(4 * sizeof *p);
    if (c) exit(0);
    (void)p;
}
