// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: verified

#include <sys/time.h>

#include "borrowck.h"

void f(void) {
    struct timeval tv;
    gettimeofday(&tv, 0);
}
