// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: unsupported byte copy

#include <string.h>

#include "borrowck.h"

void f(void) {
    int a[4];
    float b[4];
    memcpy(a, b, sizeof a);
}
