// RUN: %bchk --bchk-profile summary/linux.profile %s -- -std=c23 -I headers
// CHECK: leak: p

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    void *OWNER p = malloc(16);
    (void)p;
}
