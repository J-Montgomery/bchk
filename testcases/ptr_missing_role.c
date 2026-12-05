// RUN: %bchk %s -- -std=c23 -I headers
// CHECK: pointer 'p' has no borrow role
// CHECK: verification failed

#include "borrowck.h"

void f(char *p) {}

int main(void) {
    f("x");
    return 0;
}
