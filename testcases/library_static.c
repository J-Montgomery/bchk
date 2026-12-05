// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: verified

#include <stdlib.h>

#include "borrowck.h"

void f(void) {
    char *BORROW r = getenv("PATH");
    (void)r;
}
