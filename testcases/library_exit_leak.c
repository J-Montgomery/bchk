// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: leak: p

#include <stdlib.h>

#include "borrowck.h"

void f(int c) {
    int *OWNER p = malloc(4 * sizeof *p);
    if (c) exit(0);
    (void)p;
}
