// RUN: %bchk %s -- -std=c2x -I headers
// CHECK: verified

#include "borrowck.h"

int main(void) {
    _Atomic int a = 0;
    return a;
}
