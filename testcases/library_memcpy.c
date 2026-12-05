// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: verified

#include <string.h>

#include "borrowck.h"

void f(void) {
    char a[8];
    char b[8];
    memcpy(a, b, sizeof a);
    memmove(a, b, sizeof a);
    memset(a, 0, sizeof a);
}
