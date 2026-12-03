// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: unsupported byte copy

#include <string.h>

#include "borrowck.h"

struct S {
    int *p;
};

void f(void) {
    struct S a;
    struct S b;
    memcpy(&a, &b, sizeof a);
}
