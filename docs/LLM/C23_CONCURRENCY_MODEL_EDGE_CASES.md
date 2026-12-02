# C concurrency edge cases for bchk

bchk must handle the C constructs below to prove that a program has no data races, in addition to temporal memory safety. It extends `docs/C23_EDGE_CASES.md`. It uses the same entry format and handling words, and it cites that document's entries by ID. The source is the N3220 working draft of ISO/IEC 9899:2024. Entries about POSIX threads cite POSIX.1-2024 by function name. `docs/CONCURRENCY_MODEL_PLAN.md` is the work list.

## The model

A data race needs two threads that access one memory location, with at least one write, at least one access that is not atomic, and no ordering between the accesses (5.1.2.5). The roles already prevent the same conflict inside one thread. BORROW gives shared access with no writes through inner levels (BC-DECL-033). MUT_BORROW is exclusive. OWNER moves. The concurrency model applies this rule at each point where data crosses from one thread to another:

- A spawn argument crosses when the thread starts.
- A thread result crosses at the join.
- A global or pseudo-global is reachable from every thread at once.
- Guarded data crosses under a lock.

Two derived type properties decide what may cross. A type is Send when an owner or exclusive borrow of it may move to another thread. A type is Sync when two threads may hold shared borrows of it at the same time. The names come from Rust, and the derivation follows Rust's auto traits.

The guarantee covers threads that start in the checked files through a modelled spawn function. A thread that starts anywhere else is outside it (BC-CONC-002).

## How to read an entry

Each entry has an ID, a clause, a minimal example and a handling statement. The handling words `REJECT`, `TRACK`, `ACCEPT`, `IGNORE` and `ASSUME` have the meanings given in `docs/C23_EDGE_CASES.md`. "TRACK, or REJECT until modelled" names the full design first and a sound interim choice second.

The examples use these annotations in addition to those in `headers/borrowck.h`. The spellings are placeholders until the plan fixes them.

| Annotation | Placed on | Meaning |
|---|---|---|
| `NOT_SEND`, `NOT_SYNC` | a struct or typedef | Removes the property that the derivation would give. |
| `ASSERT_SEND`, `ASSERT_SYNC` | a struct or typedef | Adds the property as a trusted assumption. |
| `GUARDED_BY(m)` | a field or global | Every access needs the lock on `m`. |
| `ACQUIRES(m)`, `RELEASES(m)`, `REQUIRES(m)` | a function | The function returns with `m` locked, returns with `m` unlocked, or needs `m` locked on entry. |
| `THREAD_ENTRY(T)` | a bodiless function | The function is a thread entry whose `void *` parameter points to a `T`. |

## Entries this document replaces

These entries in `docs/C23_EDGE_CASES.md` describe the single-threaded model. When the concurrency plan lands, the entries named here take their place.

| Entry | Single-threaded handling | Replaced by |
|---|---|---|
| BC-CALL-012 | REJECT every `CONCURRENT` call | BC-CONC-002, BC-CONC-003, BC-THRD-001 to BC-THRD-020 |
| BC-DECL-013 | Pointer-free atomics are inert | BC-ATOM-001 to BC-ATOM-012 |
| BC-DECL-014 | REJECT `thread_local` | BC-TLS-001 to BC-TLS-006 |
| BC-DECL-033 | No writes through a BORROW level | BC-ATOM-001, BC-LOCK-012 |
| BC-FLOW-008 | Live owners at program exit are allowed | BC-THRD-014 |
| BC-OWN-022 | Destroy functions take pointers | BC-THRD-008 |
| BC-TOOL-008 | Signatures carry roles, bounds and effects | BC-CONC-011 |
| BC-LIB-024 | `errno` is a static `int` | BC-TLS-006 |

## 1. Model boundary

### BC-CONC-001 Programs that start no thread

Clause: 5.1.2.5

```c
int g;
int main(void) { g = 1; return g; }
```

Handling: ACCEPT under the rules of `docs/C23_EDGE_CASES.md`, with no change. The rules in this document add checks only where a thread entry exists (BC-THRD-007). A program with no spawn call has no thread entry, so every global keeps its single-threaded rules.

### BC-CONC-002 Threads that start outside the checked files

Clause: 5.1.2.5, 7.28

```c
void lib_start_worker(void (*cb)(void));
int g;
void on_event(void) { g++; }
void f(void) { lib_start_worker(on_event); }
```

Handling: REJECT every call to a function whose contract has the `CONCURRENT` property, unless the function is one of the modelled spawn functions (BC-CONC-003). A library that runs a callback on its own thread must carry `CONCURRENT` on its summary, as in BC-CALL-012. ASSUME that no thread starts in code bchk does not see, other than through such a function. The README must state the guarantee in these terms: a program whose threads all start in the checked files through a modelled spawn function has no data races.

### BC-CONC-003 The modelled spawn functions

Clause: 7.28.5.1, POSIX `pthread_create`

```c
thrd_create(&t, worker, arg);
pthread_create(&p, NULL, pworker, arg);
```

Handling: TRACK `thrd_create` and `pthread_create` through one spawn contract (BC-THRD-001). `pthread_create` with a non-null attribute argument is accepted only for the attributes in BC-CONC-008. Every other function with the `CONCURRENT` property stays rejected.

### BC-CONC-004 Signals and threads

Clause: 7.14, POSIX `pthread_kill`, `pthread_sigmask`, `sigwait`

```c
pthread_kill(t, SIGUSR1);
sigwait(&set, &sig);
```

Handling: REJECT through the `ASYNC` property (BC-CALL-009). A signal handler interrupts its own thread in the middle of an expression, so it can see a place in the middle of an update. Async-signal safety is a separate property from Sync, which covers sharing between threads. `sigwait` runs no handler, but its summary stays `ASYNC` until signal masks are modelled.

### BC-CONC-005 Thread cancellation

Clause: POSIX `pthread_cancel`, `pthread_setcancelstate`, `pthread_testcancel`

```c
pthread_cancel(t);
```

Handling: REJECT. Cancellation ends a thread at a cancellation point inside a callee, and with asynchronous cancellation at any point. Owners and lock loans of the cancelled thread are lost there, and cleanup handlers run outside every visible call path.

### BC-CONC-006 Fork handlers

Clause: POSIX `pthread_atfork`, `fork`

```c
pthread_atfork(prepare, parent, child);
```

Handling: REJECT `pthread_atfork` through the `EXIT_TIME`-like rule of BC-CALL-010, because it registers code that runs outside the visible call paths. REJECT `fork` in a function that a thread entry reaches or that runs while a handle is live (BC-THRD-008). The child process has one thread and may hold copies of locked mutexes.

### BC-CONC-007 Process-shared synchronization

Clause: POSIX `pthread_mutexattr_setpshared`, `mmap`

```c
pthread_mutexattr_setpshared(&a, PTHREAD_PROCESS_SHARED);
```

Handling: REJECT. Memory shared between processes is outside the place model.

### BC-CONC-008 Thread attributes

Clause: POSIX `pthread_attr_setstack`, `pthread_attr_setdetachstate`

```c
static char stack[1 << 16];
pthread_attr_setstack(&a, stack, sizeof stack);
pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
```

Handling: REJECT `pthread_attr_setstack` and `pthread_attr_setstackaddr`. They give the thread a caller object as its stack. TRACK `PTHREAD_CREATE_DETACHED` as an immediate detach (BC-THRD-010), which needs the attribute value as a literal constant. ACCEPT size, priority and scheduling attributes, which change no memory.

### BC-CONC-009 Parallel language extensions

Clause: none, Clang extensions

```c
#pragma omp parallel for
for (int i = 0; i < n; i++) a[i] = i;
```

Handling: REJECT OpenMP pragmas and `-fopenmp` through the pragma allowlist (BC-TOOL-007). REJECT Clang blocks through BC-FLOW-009, and `dispatch_async` and similar library calls through `CONCURRENT`.

### BC-CONC-010 volatile as synchronization

Clause: 6.7.4.2, 5.1.2.5

```c
volatile int ready;
int worker(void *arg) { ready = 1; return 0; }
```

Handling: TRACK `volatile` objects as ordinary non-atomic objects. `volatile` orders no access between threads. `ready` is a non-atomic global in a thread's effect set, so BC-SHARE-003 rejects the write. This also applies to `volatile sig_atomic_t`.

### BC-CONC-011 Thread properties across translation units

Clause: 6.2.7p1, 5.1.1.1p1

In `a.c`:

```c
struct Job { int *OWNER buf; };
void run(struct Job *OWNER j);
```

In `b.c`:

```c
struct Job NOT_SEND { int *OWNER buf; };
```

Handling: TRACK. Add Send, Sync, the thread-entry flag and the lock contracts (`ACQUIRES`, `RELEASES`, `REQUIRES`) to the cross-file contract signature (BC-TOOL-008). REJECT a mismatch. Compare the set of globals that thread entries reach across all input files (BC-SHARE-011).

## 2. Types that may cross threads

### BC-SEND-001 Types without pointers

Clause: 6.2.5, 5.1.2.5

```c
struct P { int x; double y; char name[16]; };
```

Handling: ACCEPT every scalar, enum, struct and array type that contains no pointer as Send and Sync. A shared borrow of `struct P` allows only reads (BC-DECL-033), and concurrent reads are no data race.

### BC-SEND-002 Owner levels

Clause: 6.2.5p28

```c
struct Job { struct Buf *OWNER b; };
```

Handling: TRACK `T *OWNER` as Send when `T` is Send, and as Sync when `T` is Sync. The owner is the only path to its pointee, so moving it moves the pointee.

### BC-SEND-003 Borrow levels

Clause: 6.2.5p28

```c
struct View { const struct Counter *BORROW c; };
```

Handling: TRACK `T *BORROW` as Send when `T` is Sync, and as Sync when `T` is Sync. A BORROW sent to another thread is a shared reference held by two threads at the same time. A design that marks `T *BORROW` as Send whenever `T` is Send would let two threads share a pointee that is not Sync.

### BC-SEND-004 Mutable borrow levels

Clause: 6.2.5p28

```c
struct Slot { int *MUT_BORROW out; };
```

Handling: TRACK `T *MUT_BORROW` as Send when `T` is Send, and as Sync when `T` is Sync. The borrow is exclusive, so the receiving thread is the only one that reaches `T` until the loan ends.

### BC-SEND-005 Aggregates

Clause: 6.7.3.2, 6.7.7.3

```c
struct A { int *OWNER p; struct { const int *BORROW q; }; int *OWNER arr[4]; };
```

Handling: TRACK a struct or array as Send when every member, anonymous member and element is Send. Apply the same rule for Sync. Unions that contain pointers stay rejected (BC-DECL-012), so unions need no rule beyond BC-SEND-001.

### BC-SEND-006 Recursive types

Clause: 6.7.3.4

```c
struct Node { int v; struct Node *OWNER next; };
```

Handling: TRACK as the greatest fixpoint. Derive `not_send` and `not_sync` as least fixpoints over the members, and define Send and Sync as their negation. `struct Node` is then Send, because no member makes it non-Send. A least fixpoint on Send itself would never derive the property for a recursive type.

### BC-SEND-007 Incomplete types

Clause: 6.7.3.4p8

```c
struct Opaque;
void use(struct Opaque *OWNER o);
```

Handling: TRACK an incomplete struct type as neither Send nor Sync, unless a declaration or summary gives `ASSERT_SEND` or `ASSERT_SYNC`. When the type is completed in a checked file, use the completed definition. The cross-file signature (BC-CONC-011) must then agree with the assertion.

### BC-SEND-008 Function pointers

Clause: 6.3.2.1p4

```c
struct Ops { int (*run)(int); };
```

Handling: ACCEPT function pointer levels as Send and Sync. They point to code, which has static storage and is never written. Role inheritance already skips them (BC-DECL-031).

### BC-SEND-009 Erased types

Clause: 6.3.2.3p1

```c
struct Job *OWNER j = make_job();
void *OWNER v = j;
thrd_create(&t, worker, v);
```

Handling: TRACK Send and Sync on the original pointee type that BC-OWN-023 records through the conversion. A `void *` value with no recorded original type, such as a `void *` field read back from a struct, is neither Send nor Sync.

### BC-SEND-010 Opt-outs

Clause: 6.7.3.2

```c
struct Gui NOT_SEND { struct Window *OWNER w; };
```

Handling: TRACK `NOT_SEND` and `NOT_SYNC` as facts that block the derivation for that type and every type that contains it. They need no trust, because they only remove permissions. Use them for library types with thread affinity.

### BC-SEND-011 Trusted assertions

Clause: 6.7.3.2

```c
struct Pool ASSERT_SYNC { mtx_t m; struct Item *OWNER items; };
```

Handling: ASSUME. `ASSERT_SEND` and `ASSERT_SYNC` add the property regardless of the members. They follow the trust rule of BC-TOOL-011, so the README must list them as assumptions. Place them on the type definition only. REJECT an assertion that conflicts with an opt-out on the same type or that differs between redeclarations.

### BC-SEND-012 Standard streams

Clause: 7.23.2, 7.23.3

```c
int worker(void *arg) { fputs("hi\n", stdout); return 0; }
```

Handling: ACCEPT `FILE` as Sync. Since C11, each stream has a lock that prevents data races between stream functions. `fclose` and `freopen` stay drops and writes of the stream (BC-LIB-017 to BC-LIB-020), so a thread that holds a borrow of a stream blocks them through the loan rules. Treat the unlocked POSIX forms (`getc_unlocked`, `putc_unlocked` and similar) as writes of the stream place, which BC-SHARE-003 then checks.

### BC-SEND-013 Other library types

Clause: 7.28.1, 7.17.1

```c
struct S { mtx_t m; cnd_t c; atomic_int n; thrd_t t; once_flag f; };
```

Handling: TRACK `mtx_t`, `cnd_t`, `once_flag` and every atomic scalar type as Send and Sync. TRACK `thrd_t` and `pthread_t` as Send and not Sync, because a join consumes the handle (BC-THRD-008). TRACK `tss_t` as Send and Sync, since every thread shares one `tss_t` and only the stored values are per thread. Summaries give these properties, and the derivation for user types reads them from there.

## 3. Thread start and end

### BC-THRD-001 Owned argument

Clause: 7.28.5.1

```c
int worker(void *OWNER arg) { struct Job *OWNER j = arg; run(j); free(j); return 0; }
void f(void) { thrd_t t; struct Job *OWNER j = make_job(); thrd_create(&t, worker, j); use(j); }
```

Handling: TRACK an OWNER argument as a move into the new thread. REJECT the example, because `use(j)` reads a moved owner. The pointee type must be Send (BC-SEND-002). The worker's parameter role must be OWNER.

### BC-THRD-002 Shared borrowed argument

Clause: 7.28.5.1, 7.28.5.6

```c
int worker(void *BORROW arg) { const struct Cfg *BORROW c = arg; return c->n; }
void f(void) { struct Cfg c = {4}; thrd_t t; thrd_create(&t, worker, &c); c.n = 5; thrd_join(t, NULL); }
```

Handling: TRACK a BORROW argument as a loan that the handle `t` holds. This is a lifetime bound from the argument to the out-parameter `t` (BC-LOAN-019). The pointee type must be Sync. REJECT the example, because `c.n = 5` writes a place with a live loan. The loan ends at the join.

### BC-THRD-003 Exclusive borrowed argument

Clause: 7.28.5.1, 7.28.5.6

```c
int worker(void *MUT_BORROW arg) { int *MUT_BORROW p = arg; *p = 1; return 0; }
void f(void) { int x = 0; thrd_t t; thrd_create(&t, worker, &x); int y = x; thrd_join(t, NULL); }
```

Handling: TRACK a MUT_BORROW argument as an exclusive loan that the handle holds. The pointee type must be Send. REJECT the example, because `y = x` reads a place under a live exclusive loan.

### BC-THRD-004 Null argument

Clause: 7.28.5.1

```c
thrd_create(&t, worker, NULL);
```

Handling: ACCEPT. A null argument moves nothing and issues no loan. The worker receives a null pointer with the parameter's role, and the handle holds no loan.

### BC-THRD-005 Argument that may not cross

Clause: 7.28.5.1

```c
struct Gui NOT_SEND { struct Window *OWNER w; };
void f(struct Gui *OWNER g) { thrd_create(&t, worker, g); }
```

Handling: REJECT an OWNER or MUT_BORROW argument whose pointee is not Send, and a BORROW argument whose pointee is not Sync.

### BC-THRD-006 Worker types through void *

Clause: 6.3.2.3p1, 7.28.5.1

```c
int worker(void *OWNER arg) { struct B *OWNER b = arg; free(b); return 0; }
void f(void) { struct A *OWNER a = make_a(); thrd_create(&t, worker, a); }
```

Handling: TRACK the original pointee type of the argument (BC-OWN-023) against the conversion from `void *` in the worker body. REJECT the example, because the worker converts to `struct B` and the argument is a `struct A`. A worker with no body in the checked files needs `THREAD_ENTRY(T)` on its declaration, and the argument type must be `T`. REJECT a bodiless worker without it. REJECT a worker body that converts its parameter to more than one type.

### BC-THRD-007 Thread entries

Clause: 7.28.5.1

```c
THREAD_ENTRY(struct Cfg) int worker(void *BORROW arg);
void f(void) { thrd_create(&t, worker, NULL); worker(NULL); }
```

Handling: TRACK every function whose address reaches a spawn argument as a thread entry. A function can be a thread entry and an ordinary callee. Its inferred contract (BC-CALL-015) is the same in both uses. The set of functions that thread entries reach, closed over the call graph, is the thread-reachable set. BC-SHARE-001 to BC-SHARE-012 use it. ACCEPT the example, where the bodiless worker carries `THREAD_ENTRY` (BC-THRD-006). REJECT a spawn whose function argument is not a direct function designator, so that the set of thread entries is known.

### BC-THRD-008 The handle as an owned resource

Clause: 7.28.5.3, 7.28.5.6

```c
void f(void) { int x = 0; thrd_t t; thrd_create(&t, worker, &x); }
```

Handling: TRACK a handle that holds a loan as an owned resource whose destroy function is `thrd_join`, or `pthread_join` for `pthread_t`. REJECT the example, because `t` holds a loan on `x` and reaches no join before `x` ends. This needs a resource-handle type class, because owners in `docs/C23_EDGE_CASES.md` are pointers. A handle that holds no loan has no destroy obligation. Its thread can reach only the owners moved into it and static data, and the sharing rules check the static data (BC-SHARE-003). BC-THRD-012 relies on this for handle arrays.

### BC-THRD-009 Copied handles

Clause: 7.28.5.6

```c
thrd_create(&t, worker, &x);
thrd_t t2 = t;
thrd_join(t, NULL);
thrd_join(t2, NULL);
```

Handling: TRACK a copy of any handle as a move, so the example is rejected as a use of a moved handle. Joining one thread twice is undefined, whether or not the handle holds a loan. REJECT a copy of any handle into a global.

### BC-THRD-010 Detach

Clause: 7.28.5.3, POSIX `pthread_detach`

```c
int x = 0;
thrd_create(&t, worker, &x);
thrd_detach(t);
```

Handling: TRACK `thrd_detach` as a release that ends the join obligation of a handle. ACCEPT it when the handle holds no loan, or only loans on string literals and on globals that are `const`, atomic or guarded. REJECT it in every other case: a loan on automatic or allocated storage, as in the example, or a loan on a plain global (BC-SHARE-010). A detached thread can outlive every frame, and a later write to a plain global races with it (BC-SHARE-010).

### BC-THRD-011 Spawn failure

Clause: 7.28.5.1p3

```c
if (thrd_create(&t, worker, j) != thrd_success) { free(j); return; }
thrd_join(t, NULL);
```

Handling: TRACK, or REJECT until modelled. On failure, no thread runs, `j` is not moved and `t` is indeterminate. The full design gives the spawn contract a result condition: the argument moves and `t` is written only when the result is `thrd_success`. This needs one value fact, a branch on the call result compared with a named constant. The interim choice treats the argument as moved and `t` as written on every path. It rejects the example as a free of a moved owner. It also reports a spurious unjoined handle on a failure path that returns.

### BC-THRD-012 Handles in arrays

Clause: 7.28.5.1, 7.28.5.6

```c
thrd_t ts[8];
for (int i = 0; i < 8; i++) thrd_create(&ts[i], worker, make_job());
for (int i = 0; i < 8; i++) thrd_join(ts[i], NULL);
```

Handling: ACCEPT handles in arrays when no handle holds a loan, as in the example, where each argument is a fresh owner. REJECT loan-holding handles in arrays until modelled. Joins through `Array[...]` make each element possibly joined (BC-OWN-011), so the rules cannot prove that every loan ends. For the same reason, a double join through a dynamic index stays undetected. ASSUME that each element is joined at most once, and say so in the README.

### BC-THRD-013 Returning with a live loan-holding handle

Clause: 6.2.4p6, 7.28.5.6

```c
thrd_t start(void) { int x = 0; thrd_t t; thrd_create(&t, worker, &x); return t; }
```

Handling: REJECT. The handle carries a loan on `x` out of the frame that owns `x`. The existing return rules catch this once the handle carries the lifetime bound from BC-THRD-002.

### BC-THRD-014 Program end with running threads

Clause: 5.1.2.3.4p1, 7.24.4.4

```c
int worker(void *arg) { for (;;) puts("tick"); }
int main(void) { thrd_t t; thrd_create(&t, worker, NULL); thrd_detach(t); return 0; }
```

Handling: REJECT a return from the initial `main`, or a call to `exit`, while a detached or unjoined thread may still run, if that thread's entry reaches globals, pseudo-globals or standard streams. `exit` closes every open stream, so `puts` in the example uses a closed stream. BC-FLOW-008's allowance for live owners at program end does not cover a loan-holding handle, because the thread can still use the loan. ACCEPT the program end when every such thread is joined. ACCEPT `quick_exit`, `_Exit` and `abort` with running threads. They run no stream cleanup before the process ends. ASSUME that the implementation ends every thread before any stream close that another thread could see, and say so in the README.

### BC-THRD-015 thrd_exit

Clause: 7.28.5.5, POSIX `pthread_exit`

```c
int worker(void *arg) { int *OWNER p = malloc(4); thrd_exit(0); }
void helper(void) { thrd_exit(1); }
```

Handling: TRACK `thrd_exit` as a path end for the thread that ends the lifetime of every automatic object in every frame of that thread. bchk sees only the current frame, so REJECT `thrd_exit` in any function other than a thread entry or `main`, such as `helper`. REJECT a direct call to a thread entry that contains `thrd_exit`. In a thread entry or in `main`, REJECT it while a loan-holding handle is live, and REJECT live owners as leaks. The allowance for leaks at program exit covers only the end of the process. A `thrd_exit` in `main` ends `main`'s automatic objects and lets the other threads continue (7.28.5.5), so a loan on one of them must already have ended.

### BC-THRD-016 Thread results

Clause: 7.28.5.6, POSIX `pthread_join`

```c
void *pworker(void *arg) { return malloc(16); }
void *OWNER r; pthread_join(p, &r); free(r);
```

Handling: TRACK the result of a `pthread_create` entry as a value that crosses at the join. Its role must be OWNER with a Send pointee, or BORROW of static storage. The join writes it to the out-parameter (BC-RET-014). REJECT a result that borrows the thread's automatic objects, which end at thread exit. The `int` result of a `thrd_create` entry needs no check.

### BC-THRD-017 Nested spawns

Clause: 7.28.5.1

```c
int inner(void *BORROW a);
int outer(void *BORROW a) { thrd_t t; thrd_create(&t, inner, a); thrd_join(t, NULL); return 0; }
```

Handling: ACCEPT. A thread entry that lends its own BORROW parameter to a nested thread follows the same loan rules. The nested handle holds a reborrow of `a`, which must end before `outer` returns, and the join ends it.

### BC-THRD-018 Thread identity

Clause: 7.28.5.2, 7.28.5.4

```c
if (thrd_equal(thrd_current(), main_thread)) g++;
```

Handling: TRACK `thrd_current`, `thrd_equal`, `thrd_sleep` and `thrd_yield` as calls with no effect. Comparing thread identity is a value test, so the write to `g` is checked as a write from every thread that reaches it.

### BC-THRD-019 call_once

Clause: 7.28.2.1

```c
static once_flag fl = ONCE_FLAG_INIT;
static int *OWNER table;
void init(void) { table = make_table(); }
const int *BORROW get(void) { call_once(&fl, init); return table; }
```

Handling: TRACK, or REJECT until modelled. `call_once` runs the callback once and orders its writes before every return from `call_once` on the same flag. The full design accepts writes to a global inside the callback when every other access to that global follows a `call_once` on the same flag. The interim choice treats the callback as called directly at each site. BC-SHARE-003 then rejects the write to `table` when a thread entry reaches `get`.

### BC-THRD-020 Unmodelled thread functions

Clause: POSIX `pthread_setspecific`, `pthread_barrier_wait`, `pthread_spin_lock`

```c
pthread_barrier_wait(&b);
```

Handling: REJECT every thread function without a summary, through BC-CALL-002. Barriers, spin locks and the POSIX thread-specific data functions need their own summaries. `pthread_rwlock_*` is covered by BC-LOCK-016.

## 4. Shared globals

### BC-SHARE-001 Globals that no thread reaches

Clause: 6.2.4p3

```c
int count;
int worker(void *arg) { return 0; }
int main(void) { thrd_create(&t, worker, NULL); count++; thrd_join(t, NULL); return count; }
```

Handling: ACCEPT. A global outside the effect set of every function in the thread-reachable set (BC-THRD-007) keeps its single-threaded rules. The inferred `GLOBALS` effects (BC-CALL-015) give the effect sets.

### BC-SHARE-002 Constant globals

Clause: 6.7.4

```c
static const char *const BORROW names[] = {"a", "b"};
int worker(void *arg) { return names[0][0]; }
```

Handling: ACCEPT `const` globals in the effect set of a thread entry, when their type is Sync. Nothing writes them after initialization.

### BC-SHARE-003 Plain globals written by a thread

Clause: 5.1.2.5

```c
int hits;
int worker(void *arg) { hits++; return 0; }
```

Handling: REJECT a write or drop by a thread-reachable function to a global that is not atomic and not guarded. This covers static locals, block-scope `extern` objects and globals named by member paths.

### BC-SHARE-004 Plain globals read by a thread and written elsewhere

Clause: 5.1.2.5

```c
int limit = 10;
int worker(void *arg) { return limit; }
int main(void) { thrd_create(&t, worker, NULL); limit = 20; thrd_join(t, NULL); return 0; }
```

Handling: REJECT a write anywhere to a non-atomic, unguarded global that a thread-reachable function reads. Once BC-SHARE-005 is modelled, writes in the single-threaded region are exempt.

### BC-SHARE-005 Writes before the first spawn

Clause: 7.28.5.1p2

```c
int limit;
int worker(void *arg) { return limit; }
int main(void) { limit = 10; thrd_create(&t, worker, NULL); thrd_join(t, NULL); limit = 20; return 0; }
```

Handling: TRACK, or REJECT until modelled. The completion of `thrd_create` is ordered before the start of the new thread, so writes before every spawn are race-free. The single-threaded region is the set of CFG points in `main` from which no spawn call is reachable backward, plus the functions called only from those points. After every handle is joined and no thread was detached, `main` is single-threaded again. The full design accepts both writes in the example. The interim choice accepts no writes to a global that a thread reads. The region is sound only for threads that start in the checked files (BC-CONC-002).

### BC-SHARE-006 Atomic globals

Clause: 7.17.6, 6.5.17.2

```c
atomic_int hits;
int worker(void *arg) { hits++; hits = hits + 1; return 0; }
```

Handling: ACCEPT reads, writes and compound assignments of atomic scalar globals from any thread. A compound assignment on an atomic object is one atomic read-modify-write. `hits = hits + 1` is two separate atomic accesses, so it can lose an update, but it is no data race.

### BC-SHARE-007 Guarded globals

Clause: 7.28.4

```c
mtx_t m;
int total GUARDED_BY(m);
int worker(void *arg) { mtx_lock(&m); total++; mtx_unlock(&m); return 0; }
```

Handling: ACCEPT accesses to a guarded global under its lock (BC-LOCK-001).

### BC-SHARE-008 Pseudo-globals of the library

Clause: 7.24.5, 7.29.3.3, 7.26.5.8

```c
int worker(void *arg) { time_t now = time(NULL); struct tm *BORROW t = localtime(&now); return t->tm_hour; }
```

Handling: REJECT a pseudo-global effect that is not thread-safe in a thread-reachable function, and a write anywhere to a pseudo-global that a thread reaches. `localtime` writes `@tm`, so the example is rejected. Mark each pseudo-global in `summary/std.summaries` as thread-safe or not. The glibc manual's `MT-Safe` and `MT-Unsafe race:` notes are one source. `strtok`, `localtime`, `gmtime`, `asctime`, `ctime`, `strerror`, `setlocale`, `localeconv` and `rand` are not thread-safe. `strtok_r`, `localtime_r`, `gmtime_r`, `strerror_r` and the Annex K `_s` forms write a caller object and are safe. `setlocale` and `localeconv` have no such form, so no thread-reachable function can call them.

### BC-SHARE-009 getenv and setenv

Clause: 7.24.4.6, POSIX `setenv`

```c
int worker(void *arg) { return getenv("HOME") != NULL; }
void f(void) { setenv("HOME", "/", 1); }
```

Handling: TRACK `getenv` as a read and `setenv`, `unsetenv` and `putenv` as writes of `@environ`. BC-SHARE-004 then rejects the example when `f` runs outside the single-threaded region.

### BC-SHARE-010 Static loans held by detached threads

Clause: 7.28.5.3

```c
int limit = 10;
void f(void) { thrd_create(&t, worker, &limit); thrd_detach(t); limit = 20; }
```

Handling: REJECT. The loan on `limit` outlives the handle, so the later write races with the thread. BC-THRD-010 allows a detached thread only loans on `const`, atomic or guarded globals and on string literals.

### BC-SHARE-011 Globals across translation units

Clause: 6.2.2p2, 6.9p5

In `a.c`:

```c
extern int limit;
int worker(void *arg) { return limit; }
void go(void) { thrd_t t; thrd_create(&t, worker, NULL); thrd_join(t, NULL); }
```

In `b.c`:

```c
int limit;
void set(int v) { limit = v; }
```

Handling: TRACK over all input files, and REJECT the write in `set`. The thread-reachable set and the effect sets cross files through the contract signatures (BC-CONC-011). A global that a thread reaches in one file and that another file writes is rejected as in BC-SHARE-004. ASSUME nothing about files outside the input set, and say so in the README. Opaque group names (BC-GLOB-016) carry a thread-safe flag in the same way.

### BC-SHARE-012 Memory locations

Clause: 3.14 in C17, 6.7.3.2

```c
struct F { unsigned a : 4; unsigned b : 4; int c; } g;
int worker(void *arg) { g.a = 1; return 0; }
void f(void) { g.b = 2; g.c = 3; }
```

Handling: TRACK conflicts per memory location. Distinct members are distinct memory locations, so `g.c` does not conflict with `g.a`. A sequence of adjacent bit-fields is one memory location, so the write to `g.b` conflicts with the write to `g.a`. The place-tree overlap of BC-GLOB-013 must merge adjacent bit-field members into one place for this check. A zero-width bit-field starts a new memory location.

## 5. Locks

### BC-LOCK-001 Guarded data

Clause: 7.28.4.3, 7.28.4.6

```c
struct Acct { mtx_t m; int bal GUARDED_BY(m); };
void dep(struct Acct *BORROW a, int v) { a->bal += v; }
```

Handling: REJECT an access to a guarded place at a point where the lock loan on its mutex is not live. The example writes `bal` without the lock. `GUARDED_BY` names a sibling field or a global mutex.

### BC-LOCK-002 Lock and unlock as a loan

Clause: 7.28.4.3, 7.28.4.6

```c
void dep(struct Acct *BORROW a, int v) { mtx_lock(&a->m); a->bal += v; mtx_unlock(&a->m); }
```

Handling: TRACK `mtx_lock` as a MUT_BORROW loan on the set of places that the mutex guards. `mtx_unlock` kills it. ACCEPT the example. Accesses to guarded places need this loan.

The lock annotations are bchk `annotate` attributes, and bchk derives every lock check from its own lock and unlock facts. Clang's thread-safety attributes (`guarded_by`, `acquire_capability`, `release_capability`, `requires_capability`) are rejected through the attribute allowlist (BC-DECL-024), so their checks cannot run beside bchk's. Clang 18.1.3 showed three gaps in C mode. `guarded_by(m)` on a field cannot name a sibling field, because C has no implicit `this` lookup ("use of undeclared identifier 'm'"). The `[[clang::guarded_by]]` spelling is an unknown attribute in every C mode, including C23. `mtx_t` carries no `capability` attribute, so the contracts need a wrapper typedef. Clang's analysis also misses a borrow that escapes the lock (BC-LOCK-005).

### BC-LOCK-003 Relocking a plain mutex

Clause: 7.28.4.3

```c
mtx_lock(&m); mtx_lock(&m);
```

Handling: REJECT a lock of a plain mutex while its lock loan is live. A second lock by the same thread is undefined for a non-recursive mutex. For a mutex initialized with `mtx_recursive` as a literal constant, TRACK a lock count. Otherwise treat it as plain.

### BC-LOCK-004 Unlock without the lock

Clause: 7.28.4.6

```c
mtx_unlock(&m);
```

Handling: REJECT an unlock where the lock loan is not live on every path. The behavior is undefined.

### BC-LOCK-005 Borrows of guarded data

Clause: 7.28.4.6

```c
mtx_lock(&a->m);
int *BORROW p = &a->bal;
mtx_unlock(&a->m);
int v = *p;
```

Handling: REJECT. A loan derived from a guarded place is bound to the lock loan and ends at the unlock.

### BC-LOCK-006 Lock contracts on functions

Clause: 6.7.7.4

```c
void lock_acct(struct Acct *BORROW a) ACQUIRES(a->m) { mtx_lock(&a->m); }
void dep_locked(struct Acct *BORROW a, int v) REQUIRES(a->m) { a->bal += v; }
```

Handling: TRACK `ACQUIRES`, `RELEASES` and `REQUIRES` as part of the contract. Infer them from visible bodies with the same fixpoint as `GLOBALS` (BC-CALL-015). A declared contract must cover the inferred one. They are required on bodiless declarations that lock, unlock or touch guarded data. A contract path may go through a parameter, such as `a->m`. REJECT an assignment to a parameter that a lock contract names, so the path keeps one value for the whole call. REJECT a contract path through any other pointer, as in BC-LOCK-015. A function that returns with a lock it did not hold on entry without `ACQUIRES` is rejected.

### BC-LOCK-007 Lock state at merge points

Clause: 7.28.4.3

```c
if (c) mtx_lock(&m);
total++;
if (c) mtx_unlock(&m);
```

Handling: REJECT. The lock loan is live on one incoming path and dead on the other. bchk has no value facts, so it cannot relate the two tests of `c`. The access to `total` is rejected, and so is the second unlock.

### BC-LOCK-008 trylock and timedlock

Clause: 7.28.4.4, 7.28.4.5

```c
if (mtx_trylock(&m) == thrd_success) { total++; mtx_unlock(&m); }
```

Handling: TRACK, or REJECT until modelled. The lock loan exists only on the success branch. This needs the same result-condition fact as BC-THRD-011. The interim choice rejects `mtx_trylock` and `mtx_timedlock`.

### BC-LOCK-009 Condition variables

Clause: 7.28.3.6, 7.28.3.5

```c
struct Q { mtx_t m; cnd_t c; int n GUARDED_BY(m); int items[8] GUARDED_BY(m); };
mtx_lock(&q->m);
int *BORROW head = &q->items[0];
while (q->n == 0) cnd_wait(&q->c, &q->m);
int v = *head;
```

Handling: REJECT. `cnd_wait` and `cnd_timedwait` need the lock loan. It ends the loan and issues a new one, so loans derived from guarded data are invalidated across the wait. Another thread can change `q->items` while the lock is released. `cnd_signal` and `cnd_broadcast` have no memory effect. Spurious wakeups change nothing in the model.

### BC-LOCK-010 Mutex initialization and destruction

Clause: 7.28.4.1, 7.28.4.2

```c
mtx_t m;
int worker(void *arg) { mtx_lock(&m); mtx_unlock(&m); return 0; }
int main(void) { thrd_create(&t, worker, NULL); mtx_init(&m, mtx_plain); thrd_join(t, NULL); mtx_destroy(&m); return 0; }
```

Handling: TRACK `mtx_t` and `cnd_t` as uninit until `mtx_init` or `cnd_init` (BC-LIFE-016). REJECT a lock of an uninit mutex. REJECT the init of a mutex that a thread reaches outside the single-threaded region (BC-SHARE-005), as in the example. Until BC-SHARE-005 is modelled, REJECT `mtx_init` of a global mutex that a thread reaches, and ACCEPT it on an object that reaches a thread only through a spawn argument. TRACK `mtx_destroy` and `cnd_destroy` as the destroys, and REJECT it while a thread that reaches the mutex may run. ACCEPT `PTHREAD_MUTEX_INITIALIZER` as an initialized state.

### BC-LOCK-011 Copies of synchronization objects

Clause: 7.28.4, POSIX `pthread_mutex_init`

```c
struct Acct b = *a;
mtx_t m2 = m;
```

Handling: REJECT a copy of `mtx_t`, `cnd_t` or `pthread_mutex_t`, and a struct copy (BC-EXPR-012) or `memcpy` of any type that contains one. POSIX makes a copy of a mutex undefined.

### BC-LOCK-012 Writes through a shared borrow under a lock

Clause: 7.28.4.3

```c
void dep(struct Acct *BORROW a, int v) { mtx_lock(&a->m); a->bal += v; mtx_unlock(&a->m); }
void dep_c(const struct Acct *BORROW a, int v) { mtx_lock(&a->m); a->bal += v; mtx_unlock(&a->m); }
```

Handling: ACCEPT writes to a guarded place through a BORROW level while its lock loan is live, as in `dep`. This is the exception to BC-DECL-033 for guarded data. A struct with a mutex and its guarded members is Sync (BC-SEND-013). REJECT `dep_c`. The `const` qualifier on the struct still applies to its members, so `bal` cannot be written.

### BC-LOCK-013 Lock order

Clause: 7.28.4.3

```c
void ab(void) { mtx_lock(&a); mtx_lock(&b); mtx_unlock(&b); mtx_unlock(&a); }
void ba(void) { mtx_lock(&b); mtx_lock(&a); mtx_unlock(&a); mtx_unlock(&b); }
```

Handling: IGNORE. A deadlock is no memory-safety or data-race violation.

### BC-LOCK-014 Bit-fields under different mutexes

Clause: 3.14 in C17, 6.7.3.2

```c
struct F { mtx_t m1, m2; unsigned a : 4 GUARDED_BY(m1); unsigned b : 4 GUARDED_BY(m2); };
```

Handling: REJECT. `a` and `b` are one memory location (BC-SHARE-012), so two threads that hold different locks can write them at the same time.

### BC-LOCK-015 Guards that name other objects

Clause: 6.7.3.2

```c
struct Item { int v GUARDED_BY(owner->m); struct Pool *BORROW owner; };
```

Handling: REJECT a `GUARDED_BY` path that goes through a pointer, until modelled. The rules cannot prove that `owner` keeps one value while the lock is held. Accept only a sibling field or a global mutex.

### BC-LOCK-016 Reader-writer locks

Clause: POSIX `pthread_rwlock_rdlock`, `pthread_rwlock_wrlock`

```c
pthread_rwlock_t rw;
int total GUARDED_BY(rw);
pthread_rwlock_rdlock(&rw); int v = total; pthread_rwlock_unlock(&rw);
```

Handling: TRACK a read lock as a BORROW loan and a write lock as a MUT_BORROW loan on the guarded set. Reads need either loan, and writes need the write loan. ACCEPT the example.

### BC-LOCK-017 Locks built from atomics

Clause: 7.17.8

```c
atomic_flag busy = ATOMIC_FLAG_INIT;
void lock(void) ACQUIRES(busy) { while (atomic_flag_test_and_set(&busy)) {} }
```

Handling: ASSUME. A user lock function can carry `ACQUIRES` and `RELEASES`, which are trusted on a bodiless declaration and checked against the body only for locking calls the model knows. bchk cannot prove that a spin loop excludes other threads. The README must list user lock contracts as assumptions.

## 6. Atomics

### BC-ATOM-001 Shared writes to atomic scalars

Clause: 7.17.7, 6.2.5p25

```c
struct Stats { atomic_int n; };
void bump(struct Stats *BORROW s) { atomic_fetch_add(&s->n, 1); }
void bump_c(const struct Stats *BORROW s) { atomic_fetch_add(&s->n, 1); }
```

Handling: ACCEPT atomic writes to an atomic scalar through a BORROW level, as in `bump`. This is the exception to BC-DECL-033 for atomics. REJECT `bump_c`, because the `const` on its parameter forbids the write. The atomic generic functions need a pointer to a non-const atomic type, so Clang also reports it through BC-TOOL-002.

### BC-ATOM-002 Atomic access through a plain pointer

Clause: 6.2.5p25, 6.5.1p7

```c
atomic_int n;
int *p = (int *)&n;
*p = 1;
```

Handling: REJECT through the pointee-type cast check (BC-EXPR-007). A plain access to an atomic object is not atomic.

### BC-ATOM-003 Members of atomic structs

Clause: 6.5.2.3

```c
_Atomic struct P { int x, y; } ap;
int v = ap.x;
```

Handling: REJECT. Member access on an atomic struct is undefined. If Clang reports it as an error, BC-TOOL-002 covers it. Otherwise reject it in the decoder. ACCEPT whole-object loads and stores of the struct.

### BC-ATOM-004 Atomic pointers

Clause: 7.17.6

```c
_Atomic(struct Node *OWNER) head;
```

Handling: REJECT until BC-ATOM-005 is modelled, as in BC-DECL-013. An atomic pointer can publish the non-atomic data it points to through a release and acquire pair, and the model has no happens-before relation.

### BC-ATOM-005 Ownership transfer through atomic exchange

Clause: 7.17.7.3, 7.17.7.4

```c
struct Node *OWNER old = atomic_exchange_explicit(&head, n, memory_order_acq_rel);
```

Handling: TRACK, or REJECT until modelled. An exchange that moves an owner in and an owner out, with acquire and release ordering, is a sound ownership transfer. The full design accepts `atomic_exchange` and `atomic_compare_exchange` on atomic owners with orders at least `acq_rel`. It rejects loads and stores of atomic owners, which copy an owner. The interim choice keeps BC-ATOM-004.

### BC-ATOM-006 Publishing through a flag

Clause: 7.17.3, 5.1.2.5

```c
int buf[64];
atomic_bool ready;
int worker(void *arg) { buf[0] = 1; atomic_store_explicit(&ready, 1, memory_order_release); return 0; }
```

Handling: REJECT. The program is race-free in C, but `buf` is a plain global written by a thread (BC-SHARE-003). The model has no happens-before relation. Data must cross through spawn arguments, joins or locks. The README must list this as a known false positive.

### BC-ATOM-007 Memory orders on scalars

Clause: 7.17.3

```c
atomic_fetch_add_explicit(&hits, 1, memory_order_relaxed);
```

Handling: ACCEPT every memory order on atomic scalars. Order affects only which values a read sees. No non-atomic data can be shared mutably, so no order can produce a data race.

### BC-ATOM-008 Fences and dependencies

Clause: 7.17.4, 7.17.3.1

```c
atomic_thread_fence(memory_order_seq_cst);
```

Handling: IGNORE fences, `atomic_signal_fence` and `kill_dependency`, as in BC-LIB-027. They add no ordering that the model uses.

### BC-ATOM-009 atomic_init

Clause: 7.17.2

```c
atomic_int n;
int worker(void *arg) { atomic_init(&n, 0); return 0; }
```

Handling: TRACK `atomic_init` as a non-atomic write. REJECT the example under BC-SHARE-003. ACCEPT it on an object that reaches a thread only through a spawn argument. Once BC-SHARE-005 is modelled, also ACCEPT it in the single-threaded region.

### BC-ATOM-010 GCC atomic builtins on plain objects

Clause: none, Clang builtins

```c
int hits;
int worker(void *arg) { __atomic_fetch_add(&hits, 1, __ATOMIC_RELAXED); return 0; }
void f(void) { hits = 0; }
```

Handling: TRACK `__atomic_*` and `__sync_*` builtins on a non-atomic object as non-atomic accesses for the sharing rules. REJECT the example under BC-SHARE-003, and the plain write in `f` under BC-SHARE-004. Only `_Atomic` objects count as atomic. Builtins with a pointer argument that points to a pointer stay rejected (BC-DECL-013).

### BC-ATOM-011 Lock-free queries

Clause: 7.17.5

```c
bool b = atomic_is_lock_free(&n);
```

Handling: ACCEPT with no effect.

### BC-ATOM-012 atomic_flag

Clause: 7.17.8

```c
atomic_flag f = ATOMIC_FLAG_INIT;
atomic_flag_test_and_set(&f);
```

Handling: ACCEPT `atomic_flag` operations from any thread, as atomic scalar writes. A flag guards no data unless a user lock contract says so (BC-LOCK-017).

## 7. Thread storage

### BC-TLS-001 Thread-local objects

Clause: 6.2.4p4, 6.7.1

```c
thread_local int depth;
int worker(void *arg) { depth++; return depth; }
```

Handling: ACCEPT `thread_local` and `_Thread_local` objects that are not OWNER. BC-TLS-003 covers OWNER objects. Each thread has its own instance, so a thread-local object is never in the shared effect set of BC-SHARE-003. Give it the storage class thread, with a lifetime that ends at the exit of its thread.

### BC-TLS-002 Addresses of thread-local objects

Clause: 6.2.4p4

```c
thread_local int depth;
int *BORROW shared;
void f(void) { thrd_create(&t, worker, &depth); shared = &depth; }
```

Handling: REJECT a loan on thread storage that reaches a spawn argument, a thread result or a global that another thread reaches. The object ends when its thread exits, and the other thread could still hold the loan. Within one thread, treat a loan on thread storage like a loan on static storage.

### BC-TLS-003 Thread-local owners

Clause: 6.2.4p4, 7.28.5.5

```c
thread_local char *OWNER scratch;
int worker(void *arg) { scratch = malloc(64); return 0; }
```

Handling: TRACK, or REJECT until modelled. C runs no destructor at thread exit, so a thread-local owner that is live at the exit of a thread entry is a leak. REJECT a thread entry that may return or call `thrd_exit` with a non-null thread-local owner, as in the example. The thread that ends the program keeps the allowance of BC-FLOW-008. The interim choice rejects `thread_local` OWNER objects.

### BC-TLS-004 Thread-local compound literals

Clause: 6.5.2.5p5

```c
int *BORROW g(void) { return (thread_local int[]){1}; }
```

Handling: ACCEPT in C23 with the storage class thread. BC-TLS-002 applies to its address.

### BC-TLS-005 Thread-specific storage

Clause: 7.28.6

```c
tss_t k;
tss_create(&k, free);
tss_set(k, malloc(8));
```

Handling: REJECT `tss_create` with a non-null destructor, because the destructor runs at thread exit outside every visible call path. TRACK, or REJECT until modelled, `tss_set` and `tss_get` with a null destructor. The full design treats each `tss_t` as a thread-local pseudo-global of type `void *`, and `tss_set` as a write of it that keeps its argument. `tss_delete` runs no destructor and is a drop of the `tss_t`. The interim choice rejects `tss_set` and `tss_get`.

### BC-TLS-006 errno

Clause: 7.5p2

```c
int worker(void *arg) { errno = 0; return errno; }
```

Handling: TRACK `errno` as a thread-local `int` object. Since C11, 7.5p2 gives `errno` thread storage duration, so each thread has its own and the example is accepted. On glibc, `__errno_location` returns a loan on thread storage, and BC-TLS-002 applies to it. This replaces the static `int` of BC-LIB-024.
