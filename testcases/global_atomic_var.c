// RUN: %bchk %s -- -std=c23 -I headers
// CHECK: verified

#include "borrowck.h"

_Atomic int a = 0;
int main(void) {
    return a;
}
