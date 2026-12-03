// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: verified

#include <string.h>

#include "borrowck.h"

struct S {
    int *BORROW p;
};

void f(void) {
    struct S a;
    memset(&a, 0, sizeof a);
}
