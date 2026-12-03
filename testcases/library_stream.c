// RUN: %bchk --bchk-profile summary/libc.h %s -- -std=c2x -I headers
// CHECK: verified

#include <stdio.h>

#include "borrowck.h"

void f(void) {
    FILE *OWNER file = fopen("data", "r");
    fgetc(file);
    fclose(file);
    fgetc(stdin);
    fputc('a', stdout);
}
