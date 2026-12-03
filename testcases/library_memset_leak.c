// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: leak: p

#include <stdlib.h>
#include <string.h>

#include "borrowck.h"

void f(void) {
    int *OWNER p = malloc(4);
    memset(&p, 0, sizeof p);
}
