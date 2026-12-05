// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: uaf: alias

#include <stdio.h>

#include "borrowck.h"

void f(void) {
    FILE *OWNER file = fopen("data", "r");
    FILE *BORROW alias = file;
    fclose(file);
    feof(alias);
}
