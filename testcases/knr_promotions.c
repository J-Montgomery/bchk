// RUN: %bchk %s -- -std=gnu89 -I headers
// CHECK: verified

#include "borrowck.h"

double h(a)
    float a;
{
    return a;
}

int f(void) {
    return (int)h(1) + (int)h(2.0);
}
