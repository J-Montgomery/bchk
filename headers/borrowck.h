#ifndef HOME_JM_SOFTWARE_CPP_BCHK_HEADERS_BORROWCK_H
#define HOME_JM_SOFTWARE_CPP_BCHK_HEADERS_BORROWCK_H

#pragma once

#ifdef BCHK_ANNOTATIONS

#define OWNER [[clang::annotate_type("bc_owner")]]
#define BORROW [[clang::annotate_type("bc_borrow")]]
#define MUT_BORROW [[clang::annotate_type("bc_mut_borrow")]]
#define DESTROY __attribute__((annotate("bc_destroy")))
#define ASSUME_INIT __attribute__((annotate("bc_init")))

#define LIFETIME_BOUND(...)                                                    \
    __attribute__((annotate("bc_lifetime_bound(" #__VA_ARGS__ ")")))

#define GLOBALS(...) __attribute__((annotate("bc_globals(" #__VA_ARGS__ ")")))

#define OUT(...) __attribute__((annotate("bc_out(" #__VA_ARGS__ ")")))
#define INIT(...) __attribute__((annotate("bc_init(" #__VA_ARGS__ ")")))
#define MAY_INIT(...)                                                          \
    __attribute__((annotate("bc_may_init(" #__VA_ARGS__ ")")))
#define RETAIN(...) __attribute__((annotate("bc_retain(" #__VA_ARGS__ ")")))
#define BYTE_COPY(...)                                                         \
    __attribute__((annotate("bc_byte_copy(" #__VA_ARGS__ ")")))
#define BYTE_FILL(...)                                                         \
    __attribute__((annotate("bc_byte_fill(" #__VA_ARGS__ ")")))
#define INVOKE(...) __attribute__((annotate("bc_invoke(" #__VA_ARGS__ ")")))
#define INVALIDATE(...)                                                        \
    __attribute__((annotate("bc_invalidate(" #__VA_ARGS__ ")")))
#define ENTERS __attribute__((annotate("bc_enters")))
#define EXITS __attribute__((annotate("bc_exits")))
#define TRUST __attribute__((annotate("bc_trust")))

#else

#define OWNER
#define BORROW
#define MUT_BORROW
#define LIFETIME_BOUND(...)
#define GLOBALS(...)
#define OUT(...)
#define INIT(...)
#define MAY_INIT(...)
#define RETAIN(...)
#define BYTE_COPY(...)
#define BYTE_FILL(...)
#define INVOKE(...)
#define INVALIDATE(...)
#define ENTERS
#define EXITS
#define TRUST
#define DESTROY
#define ASSUME_INIT

#endif

#endif
