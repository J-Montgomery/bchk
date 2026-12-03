// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: unsupported byte copy

#include <string.h>

#include "borrowck.h"

void f(void) {
    int a[4];
    float b[4];
    memcpy(a, b, sizeof a);
}
