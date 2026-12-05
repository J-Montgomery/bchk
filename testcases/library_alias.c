// RUN: %bchk --bchk-profile summary/posix.profile %s -- -std=c23 -I headers
// CHECK: uaf

#include <string.h>

#include "borrowck.h"

void f(void) {
    char *BORROW r = 0;
    {
        char b[8] = {0};
        char s[8] = {0};
        r = strcpy(b, s);
    }
    (void)r[0];
}
