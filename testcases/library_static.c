// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: verified

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    char *BORROW r = getenv("PATH");
    (void)r;
}
