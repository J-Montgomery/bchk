// RUN: %bchk --bchk-profile summary/linux.profile %s -- -std=c23 -I headers
// CHECK: verified

#include <stdlib.h>

#include "borrowck.h"

static int cmp_int(const void *BORROW a, const void *BORROW b) {
    (void)a;
    (void)b;
    return 0;
}

void f(void) {
    int values[4] = {3, 2, 1, 0};
    qsort(values, 4, sizeof values[0], cmp_int);
}
