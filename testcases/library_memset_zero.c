// RUN: %bchk --bchk-profile summary/linux.profile %s -- -std=c23 -I headers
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
