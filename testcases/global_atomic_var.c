// RUN: %bchk %s -- -std=c2x -I headers
// CHECK: verified

#include "borrowck.h"

_Atomic int a = 0;
int main(void) {
    return a;
}
