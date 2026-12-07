// RUN: %bchk %s -- -std=c23 -I headers
// CHECK: verified

#include <borrowck.h>
#include <stdlib.h>

void store(int *BORROW *MUT_BORROW dst,
           int *BORROW src LIFETIME_BOUND(dst));

int use_value(int *BORROW ptr);

void f(void) {
    int *OWNER x = calloc(1, sizeof(int));
    if (!x) return;

    int *BORROW p = 0;
    int *BORROW *MUT_BORROW q = &p;
    int *BORROW r = x;

    store(q, r);
    int v = use_value(p);   // Last use of `p` (and `r` / `q` for this borrow)

    free(x);                // Safe under NLL: no borrows are used after this point
    (void)v;
}
