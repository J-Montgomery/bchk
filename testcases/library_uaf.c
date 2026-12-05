// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: uaf: b

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    void *OWNER p = malloc(16);
    int *BORROW b = p;
    free(p);
    int v = *b;
    (void)v;
}
