// RUN: %bchk --bchk-profile testcases/summary_profile.h %s -- -std=c2x -I headers
// CHECK: mut conflict

#include "borrowck.h"

int g;
void ext(int *BORROW p);

void f(void) {
    int *BORROW r = &g;
    ext(&g);
    int v = *r;
    (void)v;
}
