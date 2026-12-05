// RUN: %bchk --bchk-profile summary/linux.profile %s -- -std=c23 -I headers
// CHECK: invalid pointer role conversion

#include <stdio.h>

#include "borrowck.h"

void f(void) {
    fclose(stdin);
}
