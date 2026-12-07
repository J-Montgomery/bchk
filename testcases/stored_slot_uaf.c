// RUN: %bchk %s -- -std=c23 -I headers
// CHECK: freed borrow: r

#include <borrowck.h>
#include <stdlib.h>

void store(int *BORROW *MUT_BORROW dst,
           int *BORROW src LIFETIME_BOUND(dst));

void f(void) {
    int *OWNER x = calloc(1, sizeof(int));
    if (!x) return;

    int *BORROW p = 0;
    int *BORROW *MUT_BORROW q = &p;
    int *BORROW r = x;

    store(q, r);
    free(x);
    int y = *p;
    (void)y;
}
