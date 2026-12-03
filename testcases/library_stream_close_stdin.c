// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: invalid pointer role conversion

#include <stdio.h>

#include "borrowck.h"

void f(void) {
    fclose(stdin);
}
