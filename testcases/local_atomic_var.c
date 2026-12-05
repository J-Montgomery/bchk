// RUN: %bchk %s -- -std=c23 -I headers
// CHECK: verified

#include "borrowck.h"

int main(void) {
    _Atomic int a = 0;
    return a;
}
