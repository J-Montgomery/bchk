// RUN: %bchk --bchk-summaries testcases/summary_conflict.h %s -- -std=c23 -I headers
// CHECK: summary conflicts with checked definition: ext

#include "borrowck.h"

void ext(int *BORROW p) {}
