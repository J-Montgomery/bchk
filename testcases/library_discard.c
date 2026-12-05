// RUN: %bchk --bchk-profile summary/linux.profile %s -- -std=c23 -I headers
// CHECK: leak: malloc

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    malloc(16);
}
