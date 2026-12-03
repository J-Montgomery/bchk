// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: leak: malloc

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    malloc(16);
}
