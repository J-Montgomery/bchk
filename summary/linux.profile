#ifndef BCHK_SUMMARY_LINUX_PROFILE_H
#define BCHK_SUMMARY_LINUX_PROFILE_H

#include <sys/time.h>

#include "borrowck.h"

int gettimeofday(struct timeval *MUT_BORROW tp, void *BORROW tzp);

#endif
