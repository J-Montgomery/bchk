// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: leak: file

#include <stdio.h>

#include "borrowck.h"

void f(void) {
    FILE *OWNER file = fopen("data", "r");
    (void)file;
}
