// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: leak: p

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    void *OWNER p = malloc(16);
    (void)p;
}
