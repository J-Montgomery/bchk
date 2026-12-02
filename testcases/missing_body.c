// RUN: %bchk %s -- -std=c2x -I headers
// CHECK: pointer 'p' has no borrow role
// CHECK: function 'f' has no body
// CHECK: verification failed

#include "borrowck.h"

void f(int *p);

int main(void) {
    f(0);
    return 0;
}
