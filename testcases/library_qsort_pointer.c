// RUN: %bchk --bchk-profile summary/linux.profile %s -- -std=c23 -I headers
// CHECK: invalidation of pointer-bearing or unknown storage: qsort

#include <stdlib.h>

#include "borrowck.h"

struct S {
    int *BORROW p;
};

static int cmp_s(const void *BORROW a, const void *BORROW b) {
    (void)a;
    (void)b;
    return 0;
}

void f(struct S *MUT_BORROW v) { qsort(v, 2, sizeof *v, cmp_s); }
