#include "borrowck.h"

extern int g;

GLOBALS(writes(g)) void ext(int *BORROW p);
