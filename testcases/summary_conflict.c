// RUN: %bchk --bchk-summaries testcases/summary_conflict.h %s -- -std=c2x -I headers
// CHECK: summary conflicts with a checked definition

#include "borrowck.h"

void ext(int *BORROW p) {}
