// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: double free: p

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    void *OWNER p = malloc(16);
    free(p);
    free(p);
}
