// RUN: %bchk --bchk-profile summary/linux.profile %s -- -std=c23 -I headers
// CHECK: leak: p

#include <stdlib.h>
#include <string.h>

#include "borrowck.h"

void f(void) {
    int *OWNER p = malloc(4);
    memset(&p, 0, sizeof p);
}
