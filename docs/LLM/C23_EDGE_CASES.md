# C edge cases for bchk

bchk must handle these C constructs and situations to prove temporal memory safety under BC-TOOL-013. The target is C89 through C23, including matching GNU dialects. Each entry gives the expected handling. Clause numbers refer to the N3220 working draft of ISO/IEC 9899:2024 unless an edition is named. Annex M describes earlier language changes but does not replace the earlier standards. Edition-specific rules need their own references and tests. Some entries cover Clang extensions because bchk sees them in the AST.

The list does not mark the entries the extractor already handles. Use it as a checklist when reviewing the model for completeness and as a source for test cases. Each entry can become one test or a small group of tests.

## How to read an entry

Each entry has an ID, a clause, a minimal example and a handling statement. The example shows the boundary case. It is usually a program that bchk must reject, or a program that a naive design would reject in error.

The handling statement starts with one of these words:

| Handling | Meaning |
|---|---|
| `REJECT` | bchk must report an error for the construct itself, whatever else the program does. |
| `TRACK` | bchk accepts the construct and must emit enough facts for the rules to catch the violation in the example. |
| `ACCEPT` | The construct is safe. bchk must accept it when nothing else is wrong. A rejection is a false positive. |
| `IGNORE` | The construct produces no events and needs no facts. |
| `ASSUME` | The case is a documented trust assumption. bchk cannot check it, so the README must state it. |

Some entries give two options, for example "TRACK, or REJECT until modelled". The first option is the full design. The second is a sound interim choice.

The examples use the annotations from `headers/borrowck.h`. They omit `#include` lines when the headers are obvious. Handling describes the target model. A sound interim rejection remains in force until its stated facts and rules exist. An ACCEPT statement is conditional on the selected language mode accepting the syntax.

The extractor records syntax, identity, types, raw annotations, evaluation structure and CFG facts. Datalog derives containment, roles, overlap, ownership transitions, loans, contract effects and errors. An instruction to reject or track a construct describes that combined behavior. It does not authorize a semantic check in the extractor. The host must also refuse verification after a front-end, extraction or solver failure.

## 1. Tool boundary

### BC-TOOL-001 Language mode

Clause: 6.7.7.4p13, 6.9.2, Annex M

```c
int g();
void h(int *OWNER p) { g(p); }
int g(q) int *OWNER q; { free(q); return 0; }
```

Handling: ACCEPT supported Clang modes from C89 through C23 and their GNU dialects. Use the build's mode without rewriting `-std`. Emit language-mode facts from Clang's language options. One normalized model can represent mode-specific declarations and calls. Constructs that differ between standards have their own entries: unprototyped functions (BC-CALL-013), K&R definitions (BC-CALL-014), implicit declarations (BC-DECL-029) and role syntax (BC-DECL-036). In C23, `int g();` means `int g(void)`, so Clang rejects this example through BC-TOOL-002. Reject freestanding or implementation-specific entry modes until an entry and termination profile exists. Library availability uses a separate profile (BC-LIB-001).

### BC-TOOL-002 Clang errors

Clause: 5.1.1.3, 6.8.7.2p1

```c
void f(int n) {
    goto L;
    { int a[n];
L:      a[0] = 0; }
}
```

Handling: REJECT when `tool.run` returns nonzero or the diagnostics engine reports any error. An AST produced during error recovery cannot support verification. Skip invalid declarations and mark the fact set incomplete. A failed CFG build, unsupported node, failed solver run or incomplete cross-file check also prevents verification. Suppressing a safety diagnostic with `-bchk-disable` must leave the result unverified.

### BC-TOOL-003 Warnings for constraint violations

Clause: 6.3.2.3p5 and p6, 6.5.5p3, 6.2.7p2

```c
int *OWNER p = 4096;
long v = p;
```

Handling: REJECT. Promote these warnings to errors: `-Wint-conversion`, `-Wint-to-pointer-cast`, `-Wincompatible-pointer-types`, `-Wincompatible-function-pointer-types` and `-Wreturn-type`. Do not replace this list with blanket `-Werror` or `-pedantic-errors`. Older modes permit constructs that those policies can diagnose. Keep mode-specific Clang errors. In C89/C90, implicit declarations use BC-DECL-029. Prototype checks use BC-CALL-013 and BC-CALL-014. Append required promotions after build flags and reject `-w` or pragmas that defeat them. The AST checks in BC-EXPR-010 give a second guard.

### BC-TOOL-004 Unmodelled syntax nodes

Clause: 4p2, 5.1.1.3

```c
int f(int *BORROW p) { return ({ int t = *p; t; }); }
```

Handling: REJECT any `Stmt` class, `Expr` class, `CastKind`, builtin ID, `Decl` kind, attribute kind, `Type` class or CFG element kind that the extractor does not model explicitly. bchk accepts a program when no error fact exists, so a silent skip in the decoder is a silent accept. The decoder must be default-deny. The modelled CFG element kinds are `CFGStmt`, `CFGLifetimeEnds`, `CFGScopeBegin`, `CFGScopeEnd` and `CFGLoopExit`. Every other kind, including `CFGCleanupFunction`, is rejected. Type classes such as `AutoType`, `TypeOfType` and `TypeOfExprType` use BC-DECL-037. Scalar type coverage uses BC-DECL-016. Emit an unsupported-kind or extraction-failure fact and derive its error in datalog. A decoder failure must never disappear while changing the schema. Promote `-Wunknown-attributes` and `-Wignored-attributes` to errors, because dropped attributes cannot reach an AST check. Compiler-specific node and CFG behavior needs a target-version test before it leaves default-deny.

### BC-TOOL-005 Conditional compilation on the tool macro

Clause: 6.10.2p4

```c
#ifdef BCHK_ANNOTATIONS
    free(p);
#else
    free(p); free(p);
#endif
```

Handling: ASSUME behavioral equivalence between the checked translation unit and the shipped one under the production flags plus the tool's annotation expansion. Enforce the detectable part with preprocessor facts: REJECT uses of `BCHK_ANNOTATIONS` outside the trusted annotation definitions in `headers/borrowck.h`. Reject user definitions or undefinitions of that macro and of `OWNER`, `BORROW`, `MUT_BORROW`, `LIFETIME_BOUND`, `GLOBALS`, `DESTROY` and `ASSUME_INIT`. This includes command-line options and forced includes. Permit the tool's own injected definition. The trusted header may change annotation attributes only. A callback check cannot prove equivalence of arbitrary alternate builds, so the remaining assumption belongs in BC-TOOL-013.

### BC-TOOL-006 User headers that redefine library names

Clause: 5.1.1.2 phases 1 to 4, 7.1.4

```c
#define free(p) ((void)0)
void f(void) { int *OWNER p = malloc(4); free(p); }
```

Handling: TRACK the expansion that Clang parses. A macro does not itself bind a summary. A call in its expansion needs the resolved callee and contract under BC-LIB-001. If expansion removes a drop, the owner remains live and the leak rule applies. REJECT a redefinition that violates the selected library profile's reserved-name rules. Permit the `#undef` used to obtain a library function's address under 7.1.4. Independently protect the annotation macros under BC-TOOL-005.

### BC-TOOL-007 Pragmas

Clause: 6.10.8p1 and p2, 6.10.11p1, 6.11.6

```c
#pragma weak helper
#pragma redefine_extname helper_impl free
#pragma omp parallel for
```

Handling: REJECT every pragma outside an explicit target-profile allowlist. Apply the same check to `#pragma`, `_Pragma`, supported `__pragma` forms and macro-produced pragmas. The standard forms are `FP_CONTRACT`, `FENV_ACCESS`, `FENV_DEC_ROUND`, `FENV_ROUND` and `CX_LIMITED_RANGE`, with their specified arguments and edition availability. Other `STDC` forms are not implicitly allowed. Permit `once`, layout-recorded `pack`, and diagnostic push and pop that preserve required errors. Trusted implementation headers need an explicit pragma profile. Reject user attempts to acquire system-header status or inject attributes. Also reject `weak`, `redefine_extname`, unmodelled binding changes and `-fopenmp`. Emit preprocessor and layout facts. Datalog derives policy violations.

### BC-TOOL-008 Role agreement across translation units

Clause: 6.2.7p1, 5.1.1.1p1, J.2(14)

In `a.c`:

```c
void f(int *BORROW p);
int main(void) { int x; f(&x); return 0; }
```

In `b.c`:

```c
void f(int *OWNER p) { free(p); }
```

Handling: TRACK every external-linkage function and object with its C type and temporal contract. Compare C compatibility and composite-type rules across files, including parameter adjustment, array bounds, member types, member names and order, alignment specifiers, bit-field widths, enum values and fixed underlying types. Include target ABI and layout-affecting options. Compare resolved roles, bounds, effects, out-parameter state and noreturn separately from C types. Datalog derives `err_contract_mismatch` from incompatible declarations or uncovered body effects. An incomplete declaration can be compatible with a completed type. Canonical `TagDecl` identity is local to one translation unit. Match compatible untagged types structurally. Collect `unsequenced` and `reproducible` assertions from all declarations and check their obligations under BC-DECL-025. Omission of those assertions is not a mismatch. Missing input files or comparison evidence prevent a whole-program verification claim. Trusted external contracts still use BC-TOOL-011.

### BC-TOOL-009 Internal-linkage names in several translation units

Clause: 6.2.2p3

In `a.c`:

```c
static int *OWNER g;
```

In `b.c`:

```c
static int *BORROW g;
```

Handling: TRACK. Identify every entity with internal linkage by translation unit and name. For a function, identify its parameters the same way. Find them by `Linkage::Internal`, because a file-scope `constexpr` object has internal linkage without the `static` keyword. Two internal-linkage entities with the same name are distinct objects.

### BC-TOOL-010 Non-static inline definitions

Clause: 6.7.5, J.1(20)

In `a.c`:

```c
inline int *BORROW get(int *BORROW p) { return p; }
```

In `b.c`:

```c
int *BORROW get(int *BORROW p) { static int z; return &z; }
```

Handling: TRACK definition kind as well as the contract under BC-TOOL-008. An external-linkage inline definition can be an alternative body without being the required external definition. Check each candidate body and require a contract that covers every possible body. If the external definition is outside the checked set, require its separate trusted declaration under BC-TOOL-011. Do not infer the external contract solely from one inline body. Internal-linkage functions that are used need a definition in their translation unit. Emit declaration and definition kinds and derive these checks in datalog.

### BC-TOOL-011 Trust in contracts of external functions

Clause: 6.7.7.4p5, 5.1.1.1

```c
void keep(int *BORROW p);
void f(void) { int x = 0; keep(&x); }
```

Handling: ASSUME. This is the single trust rule for bodiless functions. A function without a body in the checked translation units has a contract when a summary exists for it, or when a declaration outside the system headers gives a resolved role to every pointer level of its parameters and result. The contract must cover every effect relevant to the model: roles, lifetime flows, global access, retained pointers, out-parameter preconditions and postconditions, callback targets and timing, allocation and destruction, noreturn and forbidden execution properties. Missing effects mean none. External borrowed results still require an explicit source under BC-LOAN-016. Missing source information makes the contract incomplete rather than supplying an implicit static origin. Trust therefore includes the absence of hidden handlers, threads, nonlocal jumps and later callbacks. A declaration cannot override a mandatory library summary or erase its properties (BC-LIB-001). A bodiless function with neither form of contract is rejected at its call sites (BC-CALL-002). The README must state these assumptions and the limit of checking only the supplied files.

### BC-TOOL-012 System headers

Clause: 7.1.2, 5.1.1.2

```c
#include <stdio.h>
int main(void) {
    FILE *OWNER f = fopen("a", "r");
    if (!f) return 1;
    fclose(f);
    return 0;
}
```

Handling: ACCEPT trusted implementation headers without demanding user annotations on every declaration. Record declaration provenance and the configured implementation-header roots. `isInSystemHeader` alone does not establish trust because `-isystem` can mark user files. `headers/borrowck.h` remains checked user-model input. Take library contracts from summaries and skip unmodelled implementation inline bodies. Such a body does not count as a checked definition. A call still needs a summary. Exempting a header declaration must not exempt a user object's visible pointer-bearing fields. Reject user field access, aggregate copies and byte writes that would expose unannotated pointer state until a field contract exists. Keep `FILE` opaque under BC-LIB-019. A user redeclaration of a library function must agree with its summary and C type (BC-LIB-001).

### BC-TOOL-013 Conditions of the temporal guarantee

Clause: 4p2, 5.1.1.1, 5.1.2.4p5, 5.1.2.5, 6.2.4p2

```c
void external(int *BORROW p);
void f(void) { int x = 0; external(&x); }
```

Handling: ASSUME that the deployed program uses the checked configuration, target ABI and complete external contracts. The example is safe only if `external` obeys BC-TOOL-011 and does not retain `p`. The single-threaded model assumes no hidden threads, asynchronous user handlers, unmodelled nonlocal transfers or runtime code replacement. Checked calls that could create those effects are rejected. Bounds, null checks, alignment and general scalar initialization remain outside the proof. Unrelated undefined behavior can invalidate a C execution, so the guarantee is conditional on those external obligations. This condition never assumes away dangling pointers, invalid ownership transfer or pointer initialization that the model must check. Record trusted annotations, allocator guarantees and the all-bits-zero null-pointer assumption explicitly. Explicit `unreachable` assertions are also trusted and must never execute (BC-FLOW-003). Do not claim that Clang defines `__STDC_ANALYZABLE__` or require Annex L as a substitute for these obligations.

## 2. Declarations and types

### BC-DECL-001 Pointer parameter without a role

Clause: 6.7.7.2

```c
int f(char *ptr) { return 0; }
```

Handling: REJECT with `err_ptr_missing_role`. This also applies to parameters of prototypes without a body, because call sites need their roles.

### BC-DECL-002 Pointer object without a role

Clause: 6.7.7.2

```c
int *g;
void f(void) { int *p = 0; }
```

Handling: REJECT with `err_ptr_missing_role`. This covers globals, locals, static locals and block-scope `extern` objects.

### BC-DECL-003 Position of the role annotation

Clause: 6.7.7.2p1

```c
int f(OWNER char *a, char OWNER *b, char *OWNER c, char *d OWNER);
int g(char *OWNER *BORROW pp);
```

Handling: Roles are type attributes (`annotate_type`). A role written directly after a `*` applies to that pointer level and, by default, to every level inside it (BC-DECL-031). So `c` is an owning pointer, and `pp` is a borrowed pointer to an owning pointer. ACCEPT that position. REJECT a role on a type that is not a pointer, such as `OWNER char` in `a` and `char OWNER` in `b`. REJECT the position after the declarator name in `d` in every declarator: parameters, objects, fields and return types. That position is a declaration attribute and names no pointer level.

### BC-DECL-004 Function pointer objects and parameters

Clause: 6.7.7.4, 6.3.2.1p4

```c
void apply(void (*fn)(int));
```

Handling: ACCEPT without a data role. A function pointer does not own or borrow an object. Exclude it from the role requirement with `isFunctionPointerType()`. Calls through it fall under BC-CALL-003.

### BC-DECL-005 Pointer to pointer

Clause: 6.7.7.2

```c
void f(int *OWNER *MUT_BORROW out);
void g(int **MUT_BORROW out);
void h(int *OWNER *p);
typedef int *OWNER owned_int;
void k(owned_int *BORROW p);
```

Handling: TRACK a resolved role on every pointer level. In `f`, the outer level is a mutable borrow and the inner level is an owner. In `g`, the inner level inherits MUT_BORROW (BC-DECL-031). REJECT `h`, because its outermost level has no role, so nothing can be inherited. Roles written in a typedef apply wherever the typedef is used, so `k` has an owner behind a borrow. Read roles from the type before canonicalization, because `getCanonicalType()` drops the `AttributedType` sugar that holds them.

### BC-DECL-006 Arrays of pointers

Clause: 6.7.7.3p7

```c
void f(void) { int x; int *a[1]; a[0] = &x; }
void g(int *OWNER a[]);
```

Handling: REJECT an array of pointers without a role on its element type. `int *OWNER a[4]` gives each element the owner role. A parameter of array type is adjusted to a pointer, so `int *OWNER a[]` becomes a pointer to an owner. The added outer level has no written role. Reject that spelling and require `int *OWNER *BORROW a` or another explicit outer role. Never inherit the element's OWNER role outward. Record written and adjusted types separately.

### BC-DECL-007 Pointer fields in structs

Clause: 6.7.3.2

```c
struct Node { int value; struct Node *next; };
```

Handling: REJECT a pointer field without a role. Read role annotations on `FieldDecl`s and create field places for them.

### BC-DECL-008 Two roles on one entity

Clause: 6.7.7.1p5

```c
int *OWNER BORROW p;
```

Handling: REJECT. A place must have exactly one role.

### BC-DECL-009 Redeclarations with different roles

Clause: 6.2.7p2, 6.9.3p2

```c
void take(int *BORROW p);
void take(int *OWNER p) { free(p); }
extern int *BORROW g;
int *OWNER g;
```

Handling: REJECT with `err_contract_mismatch` when two declarations of one function or object give different roles. Compare every redeclaration, for objects as well as functions. Do not let the first declaration win silently.

### BC-DECL-010 Function declared through a typedef

Clause: 6.7.9p3

```c
typedef void consume_fn(int *OWNER p);
consume_fn consume;
void g(int *OWNER q) { consume(q); }
```

Handling: TRACK. With roles as type attributes, the role is part of the function type in the typedef, so the synthesized parameters of `consume` carry it. Read the roles from the parameter types. Run the missing-role check on synthesized parameters too, and REJECT a typedef'd function type whose pointer parameters have no roles.

### BC-DECL-011 Return-value role

Clause: 6.7.7.4, 6.9.2

```c
char *OWNER make(void);
char *find(char *BORROW s);
```

Handling: TRACK the role of a pointer return type from the return type, one role per level (BC-RET-011). REJECT a pointer return type without a role, as in `find`. Section 9 lists what each return role means at the `return` statement and at the caller.

### BC-DECL-012 Unions

Clause: 6.7.3.2p18

```c
union U { int x; float f; };
void f(void) { union V { int x; }; }
typedef union { int a; } T;
struct S { union { int *p; long n; }; };
```

Handling: REJECT a union type that contains a pointer at any depth: at file scope, in a function body, behind a typedef, as a named member and as an anonymous member of a struct. The type walk must look inside struct fields and array elements. ACCEPT a union whose members contain no pointer, such as `union U` here. Taking a member's address still creates a loan. Treat distinct member views and their subobjects as potentially overlapping through the union storage. Preserve that union ancestor when resolving anonymous-member paths. Apply ordinary read and write conflicts to these views. Pointer-free storage does not establish disjointness.

### BC-DECL-013 Atomic types and operations

Clause: 6.2.5p25, 6.7.3.5p4, 7.17

```c
struct S { _Atomic(int *) p; };
_Atomic int *a[2];
static atomic_flag fl = ATOMIC_FLAG_INIT;
_Atomic int counter;
```

Handling: REJECT an `AtomicType` that is a pointer or contains a pointer, wherever it is reachable: a variable, field, array element, pointee level, parameter, return type below the top level, cast, compound literal, `sizeof` or `typeof` operand, or typedef. Also REJECT `AtomicExpr` and the casts `CK_AtomicToNonAtomic` and `CK_NonAtomicToAtomic` on such types, and builtins whose names start with `__atomic_`, `__sync_` or `__c11_atomic_` when an argument points to a type that is or recursively contains a pointer, including a record or array. ACCEPT an atomic type without pointers, such as `counter`, which is inert under the single-threaded assumption. `atomic_flag` holds no pointer and is accepted. A top-level `_Atomic` on a return type is dropped by 6.7.7.4p4, so `_Atomic(int *) f(void)` returns a plain `int *`, which BC-DECL-011 checks.

### BC-DECL-014 Thread storage duration

Clause: 6.2.4p4, 6.7.2p3 and p4

```c
thread_local int *OWNER t;
int *g(void) { return (thread_local int[]){1}; }
```

Handling: REJECT every object with thread storage duration, including `thread_local`, `_Thread_local`, GNU `__thread` and thread-storage compound literals. Check Clang's storage-duration facts, independent of spelling. The pointer-free case remains a deliberate restriction of the single-threaded model.

### BC-DECL-015 Volatile pointers

Clause: 6.7.4.1p8

```c
int *OWNER volatile g;
```

Handling: ACCEPT as an ordinary pointer. With signals, threads and atomics rejected, only hardware or a debugger can change a volatile pointer, and that is outside the abstract machine.

### BC-DECL-016 Qualifiers and specifiers with no temporal effect

Clause: 6.7.1, 6.7.2, 6.7.4

```c
void f(int *restrict BORROW p, const int *BORROW q);
register int r;
enum E { A, B };
struct B { unsigned x : 3; };
_BitInt(12) w;
```

Handling: IGNORE pointer-free arithmetic, enum, bit-field, `_BitInt`, complex and decimal value computation for temporal state after validating the node kind. Their operands still produce ordinary pointer uses when present. Keep `const` and other qualifier facts needed for C compatibility and read-only storage. Borrow restrictions still apply to every object. `restrict` adds C obligations that remain within BC-TOOL-013's conditions. Strip top-level qualifiers when comparing adjusted parameter types. A scalar type does not authorize an unknown builtin or bodiless call.

### BC-DECL-017 constexpr objects

Clause: 6.6p7, 6.7.2p16 and p17, 6.2.2p3

```c
const int *BORROW f(void) { constexpr int c = 1; return &c; }
```

Handling: TRACK a `constexpr` object by its storage duration, with `hasGlobalStorage()` as for other objects. A block-scope `constexpr` object without `static` is automatic, so the example returns a dangling pointer and must be rejected. A `static constexpr` object is a static local, and a file-scope `constexpr` object is a global with internal linkage (BC-TOOL-009). Returning their addresses is accepted. Treat a `ConstantExpr` wrapper as transparent.

### BC-DECL-018 Tag scope and type identity

Clause: 6.2.1p7, 6.7.3.4p9

```c
struct S { int x; };
void f(void) {
    struct S { int *OWNER p; };
    struct S s;
}
```

Handling: TRACK. Identify type symbols by the canonical `TagDecl`, because two distinct types can print as the same name. Keep the printed name for display only. A canonical `TagDecl` is per translation unit, so untagged structs are matched across files by structure (BC-TOOL-008).

### BC-DECL-019 Anonymous members

Clause: 6.7.3.2p15

```c
struct W {
    struct { int *OWNER a; };
    struct { int *OWNER b; };
} w;
```

Handling: TRACK. Identify field places by `FieldDecl`. Map `w.a` through the `IndirectFieldDecl` to one place. Skip bit-field members in the place model, because no pointer to a bit-field exists.

### BC-DECL-020 Incomplete struct behind an owner

Clause: 6.7.3.4p12

```c
struct S;
void drop(struct S *OWNER p) { free(p); }
```

Handling: REJECT `free` or any drop summary on an owner whose pointee type is incomplete, unless the type has a destroy function. An incomplete type may hold owners that would leak. The pointer-containment check needs a third answer, "unknown". A `void *` owner is handled by BC-OWN-023: it keeps the type it had before the conversion, so it is incomplete only when that type is unknown.

### BC-DECL-021 Flexible array members

Clause: 6.7.3.2p20 to p28

```c
struct s { size_t n; int *OWNER d[]; };
void f(struct s *MUT_BORROW a, struct s *MUT_BORROW b) { *a = *b; }
```

Handling: TRACK the trailing elements with dynamic-index places and preserve their drop obligations. A struct assignment copies the fixed part. It does not transfer the source flexible elements. Under 6.7.3.2p28, destination flexible elements within the first `sizeof(struct)` bytes can become indeterminate. Elements beyond that range retain their old state. Never erase a live nested owner by marking the whole tail uninit. A fresh destination tail starts uninit. Require layout and extent facts sufficient for these distinctions, or REJECT the operation. Keep pointer-bearing flexible arrays rejected until their element state and drop obligations exist. Only `[]` is a standard flexible member. A trailing `[1]` is an ordinary array. Reject the trailing `[0]` extension when its element type recursively contains a pointer.

### BC-DECL-022 Variable length arrays

Clause: 6.2.4p7, 6.7.7.3

```c
void f(int n) {
    int *BORROW p;
    { int a[n]; p = a; }
    int v = *p;
}
```

Handling: TRACK the VLA lifetime end on every edge that leaves its scope, including `break`, `continue`, `return` and a backward `goto` to a label before the declaration. Add a test for each path. REJECT VLA objects if any path lacks a lifetime end.

### BC-DECL-023 Side effects in variably modified types

Clause: 6.5.5p5, 6.7.3.6p4, 6.7.7.3p5, 6.9.2p11

```c
void f(int *OWNER p, int a[(free(p), 1)]) { free(p); }
void g(int *OWNER p) { (void)(char (*)[take(p)])0; free(p); }
void h(int *OWNER p) { int (*vp)[(free(p), 1)]; free(p); }
```

Handling: REJECT a non-constant size expression that can be evaluated and contains a call, an assignment, an increment or another side effect. Check every place a variably modified type can appear: declarations, typedefs, casts, `sizeof`, `typeof`, compound literals and parameters. Walk the whole type of each one. Plain reads are allowed, but every read in an evaluated size expression still produces a use event, so a dangling or unassigned pointer read there is rejected (BC-LIFE-012, BC-LIFE-013):

```c
void f(void) {
    int *BORROW q;
    { int x = 1; q = &x; }
    int (*BORROW pv)[*q];
}
```

Emit these events where the size expression can execute, including definition-entry parameter bounds and embedded type names. A prototype-scope bound creates no runtime event. Do not evaluate a bound merely because it appears inside an unevaluated operand. Where the standard leaves evaluation unspecified, require both alternatives to be safe or conservatively reject a pointer-sensitive case. `sizeof` evaluates its operand for a variable length array type. `typeof` evaluates its operand for a variably modified type. `alignof` never evaluates its operand (BC-EXPR-004). Match each bound to one event identity so a type walk cannot duplicate a CFG event.

### BC-DECL-024 Implementation-defined attributes

Clause: 6.7.13.1p2, 6.7.1p10

```c
extern int *OWNER h __attribute__((alias("g")));
__attribute__((constructor)) void init(void);
void f(void) { int *p [[gnu::cleanup(drop)]] = 0; }
```

Handling: REJECT every attribute outside an allowlist, checked by `attr::Kind`. The allowlist holds `deprecated`, `maybe_unused`, `nodiscard`, `fallthrough`, `noreturn`, `_Noreturn`, `lifetimebound`, `unused`, `aligned` (from `_Alignas` and `alignas`), `annotate_type` with a `bc_` tag for the roles, and `annotate` with a `bc_` tag for `LIFETIME_BOUND`, `GLOBALS`, `DESTROY` and `ASSUME_INIT`. Type attributes are found through `AttributedType` sugar. `unsequenced` and `reproducible` are handled by BC-DECL-025. The rejected set includes `alias`, `ifunc`, `weak`, `constructor`, `destructor`, `cleanup`, `section`, `transparent_union`, `returns_twice`, `interrupt` and asm labels.

### BC-DECL-025 unsequenced and reproducible

Clause: 6.7.13.8, J.2(83)

```c
int *OWNER make(void) [[unsequenced]];
void f(void) { int *OWNER a = make(); int *OWNER b = make(); free(a); free(b); }
```

Handling: TRACK these as distinct function-type assertions. `reproducible` requires effectlessness and idempotence. `unsequenced` also requires statelessness and independence (6.7.13.8.1p5 to p9). Checking only `GLOBALS` writes is insufficient. Include allocation, destruction, retained state and indirect access to errno, locale, conversion state, floating-point state and streams. The minimal implementation rejects an assertion it cannot prove. A conservative supported subset may allow only stateless parameter reads with no allocation, move, drop, observable write or mutable hidden state. This deliberately rejects some valid attributed functions. Collect assertions from every declaration and type use, then check each possible body in datalog. Dropping an attribute on a compatible declaration is allowed. Do not require equal assertion flags across files. Reject a dropped or unknown attribute diagnostic under BC-TOOL-004.

### BC-DECL-026 Attributes and declarations with no temporal effect

Clause: 6.7.11, 6.7.12, 6.7.13

```c
static_assert(sizeof(int) == 4);
[[nodiscard]] int f(void);
alignas(16) int buf[4];
```

Handling: IGNORE `static_assert` and `_Static_assert` (`StaticAssertDecl`), `alignas` and `_Alignas` (`AlignedAttr`), `[[nodiscard]]`, `[[maybe_unused]]`, `[[deprecated]]` and `[[fallthrough]]`. The C11 to C17 keyword spellings and the C23 spellings give the same AST nodes. Unwrap `AttributedStmt` when walking statements.

### BC-DECL-027 Block-scope extern object

Clause: 6.2.2p4, 6.7.2p3, 6.7.11p6

```c
int *BORROW g;
void f(void) {
    extern int *BORROW g;
    int x = 0;
    g = &x;
}
```

Handling: TRACK the block-scope declaration as the same place as the file-scope `g`, with static lifetime. The example stores a local address in a static object and must be rejected. Identify the place by the canonical declaration.

### BC-DECL-028 Block-scope function declaration

Clause: 6.7.2p13, 6.7.7.4p16, 7.1.4p2

```c
void f(int *OWNER q) {
    void consume(int *OWNER p);
    consume(q);
}
```

Handling: TRACK. Emit the same facts as for a file-scope declaration: roles, the unbodied-function check and the summary lookup. Visit declarations at every depth.

### BC-DECL-029 Implicit function declaration

Clause: 6.5.3.3, Annex M.5 (implicit declarations were removed after C90)

```c
void f(int *OWNER p) { undeclared(p); }
int undeclared(int *OWNER q) { free(q); return 0; }
```

Handling: TRACK in C89 and C90, where a call to an undeclared function implicitly declares `int undeclared()`. Treat the implicit declaration like an unprototyped one (BC-CALL-013): take the contract from a later declaration with parameter information in the same redeclaration chain, here the definition. REJECT the call when no such declaration exists. C99 and later have no implicit declarations, and Clang reports an error or a warning by mode.

### BC-DECL-030 Tentative definitions and repeated declarations

Clause: 6.9.3p2

```c
int *OWNER g;
int *OWNER g;
extern int *OWNER g;
```

Handling: TRACK one place and one `global_var` fact for all declarations of `g`. Record declaration and definition kinds separately. A compatible eligible tentative definition receives default initialization only if no full definition supplies its initializer. Reject an internal-linkage tentative array whose written type remains incomplete, even if Clang completes it as an extension. Preserve the written type before that completion.

### BC-DECL-031 Role inheritance across pointer levels

Clause: 6.7.7.2

```c
void drop_all(char **OWNER v, size_t n);
size_t count(const char **BORROW names);
void same(char *OWNER *OWNER v, size_t n);
```

Handling: TRACK. A pointer level without a role takes the role of the nearest annotated level outside it. `v` in `drop_all` is an owned array of owned strings, and `names` is a borrowed array of borrowed strings. Redeclarations compare resolved roles, so `drop_all` and `same` have the same contract. Diagnostics must print the resolved role of each level.

### BC-DECL-032 Mixed roles need explicit inner levels

Clause: 6.7.7.2, 6.5.17.2

```c
void make(int **MUT_BORROW out) { *out = malloc(sizeof **out); }
void make_ok(int *OWNER *MUT_BORROW out) { *out = malloc(sizeof **out); }
```

Handling: REJECT `make` and ACCEPT `make_ok`. In `make`, the inner level inherits MUT_BORROW, so storing an allocation result there is an owner flowing into a borrow (BC-RET-004). The usual out-parameter mixes roles and must spell the inner one. The diagnostic should name the inherited role and suggest the explicit form.

### BC-DECL-033 Invalid role combinations

Clause: 6.7.7.2

```c
void a(int *MUT_BORROW *BORROW p);
void b(int *OWNER *BORROW p);
```

Handling: TRACK with restricted access. Through a BORROW level, inner levels allow only shared access. In `a`, reading the inner MUT_BORROW can supply shared access, but `**p` cannot be written through it. In `b`, the inner owner cannot be moved out or dropped (BC-OWN-009). Preserve this restriction through derived values, assignments, casts, calls and returns. Reading the inner pointer must not create independent mutable permission or remove the shared-access dependency.

Require recursively matching roles for stored pointer slots beneath a pointer view. Apply this compatibility check at assignments, calls, casts and returns, including shared views. Reject a conversion that relabels an OWNER or MUT_BORROW slot as a BORROW slot. Borrowing the pointer value stored in the slot remains allowed under the ordinary value-conversion rules. Inheritance resolves missing annotations and grants no conversion permission. Optionally warn when an explicit inner role is stronger than what the outer level allows.

### BC-DECL-034 Typedef inner roles with an unannotated outer level

Clause: 6.7.9

```c
typedef int *OWNER owned_int;
void f(owned_int *p);
owned_int g;
```

Handling: REJECT `f`, because its outer level has no role and the typedef role is on an inner level. ACCEPT `g`, because its only pointer level comes from the typedef with a role.

### BC-DECL-035 Function pointer levels

Clause: 6.7.7.4, 6.3.2.1p4

```c
void set_cb(void (**MUT_BORROW slot)(int), void (*cb)(int));
```

Handling: TRACK. The outer level of `slot` is a mutable borrow. The function pointer level inside it takes no role, and inheritance skips it (BC-DECL-004).

### BC-DECL-036 Role syntax in every language mode

Clause: 6.7.13, Annex M

```c
int *OWNER p;
```

Handling: TRACK. Use `[[clang::annotate_type(...)]]` after the pointer star in each supported Clang mode and verify that its type sugar survives. Local LLVM 18 libclang probes retained an attributed pointer type in C89, C99, C11, C17, C23-preview and matching GNU modes. The GNU `__attribute__((annotate_type(...)))` spelling was unknown. `-pedantic-errors` rejects double-bracket syntax as an extension before C23. Document this diagnostic-policy limit without changing the language mode. These probes do not prove every declaration form. Require tests for nested pointers, typedefs, parameters and returns on each supported Clang version. Reject any configuration that drops the attribute.

### BC-DECL-037 Inferred and typeof types

Clause: 6.7.10, 6.7.3.6

```c
void f(int *OWNER p) { auto q = p; free(q); free(p); }
void g(int *OWNER p) { __auto_type q = p; typeof(p) r = 0; typeof_unqual(p) s = 0; }
```

Handling: TRACK. C23 `auto` and Clang's `__auto_type` (every C mode) declare an object whose type comes from its initializer. `typeof`, `__typeof__` and `typeof_unqual` name the type of their operand. Desugar `AutoType` to its deduced type, and `TypeOfType` and `TypeOfExprType` to their operand type, before reading roles. In `f`, `q` is an owner, so `auto q = p` moves `p`, and `free(p)` is rejected as a use after move. REJECT an inferred pointer type whose roles do not survive deduction, with `err_ptr_missing_role`, because the role cannot be written in the declarator itself. Test in C89, C11 and C23.

### BC-DECL-038 Names in annotations and summaries

Clause: 6.2.1, 6.4.2.1, 6.4.3, 6.7.13

```c
struct State { int count; } state;
GLOBALS(writes(state.count)) void update(void);
```

Handling: TRACK the complete annotation token sequence and resolved declaration chain. Parse C identifiers with the same decoded characters as Clang, including supported Unicode names. Reject truncated names, trailing tokens, malformed paths and ambiguous or missing targets. Resolve ordinary names where the annotation is visible. A function-level annotation that names a later static local uses an explicit function-body lookup and must resolve to one declaration. Shadowed names require an unambiguous representation or rejection. Parameter contracts use indices after name resolution. Summary-only pseudo-globals occupy a separate namespace and cannot acquire member paths without a declared type. Record each path as written and resolve it to a declaration chain. Datalog checks target kinds, overlap and contract coverage.

### BC-DECL-039 Unnamed parameters and declaration identity

Clause: 6.2.1, 6.7.7.4, 6.9.2

```c
void consume(int *OWNER, int *BORROW);
void consume(int *OWNER item, int *BORROW view) { free(item); }
```

Handling: TRACK parameters by function identity and declaration index. A missing name is not an empty shared identity. Match redeclarations by parameter position and adjusted type. Local and static objects use canonical declaration identity within the translation unit. Distinct same-name declarations in nested blocks remain distinct. A block-scope `extern` denotes the same linked entity as its compatible visible declaration. Display names are not identity keys.

## 3. Storage duration and lifetime

### BC-LIFE-001 Automatic object at scope exit

Clause: 6.2.4p6

```c
void f(int c) {
    int *BORROW p = 0;
    for (;;) { int x = 0; p = &x; if (c) break; }
    int v = *p;
}
```

Handling: TRACK a lifetime end on every exit from the block: normal exit, `break`, `continue`, `goto` and `return`. The example uses `p` after `x` ends and must be rejected.

### BC-LIFE-002 New object per loop iteration

Clause: 6.2.4p6, 6.8.6.1p3

```c
void f(int n) {
    int *BORROW p = 0;
    for (int i = 0; i < n; i++) { int x = i; if (p) { int y = *p; } p = &x; }
}
```

Handling: TRACK. Each iteration creates a new `x`. The object referred to from the previous iteration has ended, so the read of `*p` must be rejected. A new instance at the same source site or runtime address cannot restore the old pointer's validity. Apply the same identity rule to recursive activations and repeated allocation. A finite abstraction must preserve ended-instance alternatives and outstanding ownership obligations. Summary labels alone cannot establish exact-slot transfer or unique ownership.

### BC-LIFE-003 Returning the address of a local

Clause: 6.2.4p2, J.2(9)

```c
int *BORROW f(void) { int x = 0; return &x; }
```

Handling: REJECT with `err_dangling_ret`.

### BC-LIFE-004 Local address stored where it outlives the function

Clause: 6.2.4p2, J.2(9), J.2(10)

```c
void f(int *MUT_BORROW *MUT_BORROW out) { int x = 0; *out = &x; }
struct S { int *BORROW p; };
void g(struct S *MUT_BORROW s) { int y; s->p = &y; }
```

Handling: REJECT the examples because each leaves a local-address loan in externally observable storage. Returning access to caller-owned storage requires valid borrow state. A temporary local-address store can be accepted if a strong replacement removes it before re-exposure, including normal return or an observing call. Apply declared lifetime bounds to surviving parameter-derived loans. Globals follow their observation and exit rules under BC-GLOB-013, BC-GLOB-033 and BC-GLOB-035. Explicit output-initialization guarantees remain separate. A local object that never escapes may contain a dead borrow if no later operation reads it.

### BC-LIFE-005 Parameters at function exit

Clause: 6.2.4p6, 6.9.2

```c
void f(int *OWNER p) { }
```

Handling: TRACK a lifetime end for every parameter at function exit. The example leaks the object that `p` owns and must be rejected.

### BC-LIFE-006 Static local that stores an automatic address

Clause: 6.2.4p3, 6.6p11, 6.7.11p11

```c
int f(void) {
    static int *BORROW keep;
    int x = 1;
    int r = keep ? *keep : 0;
    keep = &x;
    return r;
}
```

Handling: TRACK canonical declaration identity and static lifetime. Emit no lifetime end for static locals. Distinct same-name static locals in different blocks remain distinct. The example must be rejected with `err_static_borrow_esc`. Returning the address of a static local is accepted, and its inferred global effects track later accesses (BC-GLOB-014).

### BC-LIFE-007 Static objects that hold pointers across calls

Clause: 6.9.3p2

```c
int *OWNER g;
void b(void) { free(g); }
void c(void) { b(); b(); }
```

Handling: TRACK through the global effects in section 10. `b` must declare `GLOBALS(drops(g))`, and it must leave `g` holding a valid owner or null when it returns (BC-GLOB-013). In the example, `b` frees `g` and leaves it dangling, so it must be rejected. Until the tool models the global effects in section 10, REJECT non-const objects with static storage duration that contain owners or mutable borrows.

### BC-LIFE-008 Automatic compound literal

Clause: 6.2.4p6, 6.5.3.6p6, 6.8.1p3

```c
int f(int c) {
    int *BORROW p = 0;
    if (c) p = (int[]){1, 2};
    return *p;
}
int *BORROW g(void) { return (int[]){1, 2, 3}; }
```

Handling: TRACK one automatic object per compound literal for each execution of its innermost enclosing block. Selection and iteration statements are primary blocks under 6.8.1. Their statement bodies are secondary blocks, including brace-less bodies. A literal in a controlling expression, a `for` initializer or a `for` increment belongs to the statement's primary block. Emit lifetime ends only on edges that leave the associated block. A backward `goto` within that block reaches the same object again. Its initializer runs again at each evaluation and must obey the overwrite rule for live owners. A loop-body literal has a new object on each block entry. A prototype-scope literal creates no object and evaluates no initializer. Apply BC-LIFE-009's storage-duration exceptions before this rule.

### BC-LIFE-009 Static and file-scope compound literals

Clause: 6.5.3.6p7, p12

```c
int *BORROW p = (int[]){2, 4};
int *BORROW f(void) { return (static int[]){1}; }
```

Handling: TRACK file-scope literals and literals with `static` as static storage, with no block-exit lifetime end. A block-scope `constexpr` literal is automatic and follows BC-LIFE-008. `register` also gives automatic storage. Thread-storage literals are rejected by BC-DECL-014. Reject storage-class combinations that Clang diagnoses and the unsupported `auto`, `extern` and `typedef` literal forms under 6.5.3.6p7. Storage-class specifiers in compound literals are C23 syntax.

### BC-LIFE-010 Temporary with an array member

Clause: 6.2.4p8, 6.5.3.4p7, 6.5.16 footnote 110

```c
struct S { int a[2]; };
struct S mk(void);
int f(void) { int *BORROW p = mk().a; return *p; }
int g(struct S s1, struct S s2, int c) { int *BORROW p = (c ? s1 : s2).a; return p[0]; }
```

Handling: TRACK a value carrier for each struct rvalue used by the analysis. C gives an addressable temporary with temporary lifetime to a non-lvalue struct or union value that recursively contains an array member (6.2.4p8). Its lifetime ends with the containing full expression, and modifying it is undefined. Reject a mutable loan or direct write to that temporary. Array decay issues a loan that ends there. Call results, `?:`, comma, assignment values and non-lvalue member access must preserve their source ownership and loans. A value carrier is not automatically a C lifetime-bearing object. Full expressions include initializers outside compound literals, expression statements, controlling expressions, each `for` expression, return expressions and the implicit evaluation of variably modified declarators (6.8.1p4 and p5). Emit full-expression boundaries. Reject the decay until the temporary and its boundary are modelled.

### BC-LIFE-011 Jump past a declaration

Clause: 6.8.5.3p7, 6.8.6.1

```c
switch (n) {
    int *OWNER p = malloc(4);
    case 0: free(p); break;
}
```

Handling: TRACK block-entry uninitialized state as well as reached declarations. This catches paths that enter a scope through a label and skip the initializer. The example must be rejected through BC-LIFE-012. Do not treat a syntactically present initializer as assignment on a path that bypasses it.

### BC-LIFE-012 Pointer read before it is assigned

Clause: 6.2.4p6, 6.7.11p11, 7.24.3.6, J.2(11), J.2(20)

```c
void f(void) { int *OWNER p; free(p); }
void g(void) { int *BORROW q; int v = *q; }
struct S { int *OWNER a; };
void h(void) { struct S *OWNER s = malloc(sizeof *s); free(s->a); free(s); }
```

Handling: REJECT a read of a pointer-bearing place that is not definitely assigned on every path. An indeterminate pointer has no origin and no loan, so these cases otherwise pass. The check reuses the move state: an uninitialized place is in the moved state, and the use-after-move rule reports the read. Only places whose type contains a pointer are checked, so integer initialization stays out of scope. BC-LIFE-016 to BC-LIFE-022 give the details.

### BC-LIFE-013 Use of a dead pointer value without a dereference

Clause: 6.2.4p2, J.2(10)

```c
int *BORROW p;
{ int x = 0; p = &x; }
int same = (p == NULL);
```

Handling: REJECT. Any use of a pointer after its object ends is undefined behavior, without a dereference. Comparison, copy, passing as an argument and conversion all count as uses.

### BC-LIFE-014 Label placement

Clause: 6.8.2p4, 6.8.3p2

```c
void f(void) {
    goto L;
L:  int x = 0;
    (void)x;
}
```

Handling: ACCEPT. A label may precede a declaration or end a block in C23. Points come from CFG elements, so a label needs no special case.

### BC-LIFE-015 Falling off the end of a function

Clause: 6.9.2p13

```c
int *OWNER mk(int c) { if (c) return malloc(4); }
```

Handling: REJECT when a function with a pointer return type, or a return type that contains a pointer, can reach its closing brace. Paths that end in a noreturn call are excluded.

### BC-LIFE-016 Assign and uninit effects

Clause: 6.2.4p6, 6.7.11p11

```c
void f(int c) {
    int *BORROW p;
    if (c) p = &g;
    int v = *p;
}
void h(int c) {
    int *BORROW p;
    if (c) p = &g; else p = NULL;
    int *BORROW q = p;
}
```

Handling: TRACK pointer-bearing subplaces as uninitialized when their automatic object instance begins. Exclude parameters, which receive argument state on entry. A reached declaration without an initializer resets its object to uninitialized. A reached initializer or store assigns at its event point. Block-entry state must reach label and switch-entry edges that bypass a declaration. A VLA begins at its declaration. A `for` clause-1 object is not reset on each back edge. Reads require assignment on every incoming path. Moves and uninitialized state can share use-rejection rules, but dropping an aggregate must still account for each live nested owner. Use point-bearing assignment facts instead of the current point-free `var_init(place)`. Empty VLA initialization under BC-LIFE-018 follows the initial uninitialized state.

### BC-LIFE-017 Static storage starts as null

Clause: 6.7.11p11

```c
int *BORROW g;
void f(void) { static int *BORROW s; int *BORROW a = g; int *BORROW b = s; }
```

Handling: ACCEPT. Objects with static storage duration and no initializer are initialized to null pointers, so they count as assigned from program start.

### BC-LIFE-018 Partial initializers

Clause: 6.7.11p4, p11 and p20 to p22

```c
void f(void) {
    int x = 0;
    int *BORROW a[4] = {0};
    int *BORROW b[4] = { &x };
    struct P { int *BORROW p; int *BORROW q; } s = { .p = &x };
    int *BORROW u = a[3], *BORROW v = b[2], *BORROW w = s.q;
    int *OWNER e = {};
    free(e);
}
```

Handling: ACCEPT. Elements and members without an explicit initializer in a brace initializer are initialized as if static, so pointer ones become null and count as assigned. An empty initializer `= {}` (C23, and a Clang extension before C23) default-initializes the object. Pointer subobjects become null and count as assigned. C23 also permits an empty initializer for a VLA. Its initialization assigns every element after lifetime entry. Do not let a later synthetic uninitialized effect overwrite that state.

### BC-LIFE-019 Pointer arrays filled in a loop

Clause: 6.5.3.2, 6.5.17.1p3

```c
void f(int x) {
    int *BORROW a[4];
    for (int i = 0; i < 4; i++) a[i] = &x;
    int *BORROW p = a[0];
}
```

Handling: REJECT, as a known false positive. A store to `a[i]` with a dynamic index is a weak update on `Array[...]`, so it never proves that every element is assigned. Give the array an initializer such as `= {0}` (BC-LIFE-018).

### BC-LIFE-020 Allocated objects

Clause: 7.24.3.2, 7.24.3.3, 7.24.3.6

```c
struct S { int *OWNER a; int *BORROW b; };
void f(void) {
    struct S *OWNER m = malloc(sizeof *m);
    struct S *OWNER c = calloc(1, sizeof *c);
    int *BORROW x = c->b;
    int *BORROW y = m->b;
    free(m); free(c);
}
```

Handling: TRACK. A `malloc` or `aligned_alloc` result has an uninit effect on every pointer-bearing place inside the new object, so the read of `m->b` must be rejected. A `calloc` result counts as definitely initialized to null, so the read of `c->b` is accepted. This is ASSUME: no C standard guarantees that all-bits-zero is a null pointer, so the README must state the platform assumption. Freeing `m` and `c` here is accepted, because their owner fields hold nothing to drop: `m->a` is uninit, and `c->a` is null.

### BC-LIFE-021 Growth by realloc

Clause: 7.24.3.7p2

```c
int *BORROW *OWNER a = calloc(2, sizeof *a);
int *BORROW *OWNER b = realloc(a, 4 * sizeof *b);
int *BORROW p = b[3];
```

Handling: REJECT the raw owner-argument `realloc` in the example under BC-LIB-006. A supported custom consuming replacement must preserve the retained prefix's initialization and nested owner obligations, and treat new pointer-bearing tail storage as uninitialized. Distinguish loans on separate live allocations from references into the allocation being replaced. The latter become unusable when that allocation ends, including references stored inside the preserved prefix. Never erase preserved owners through a blanket uninitialized state. Reject a replacement whose preserved regions, nested obligations or pointer validity cannot be established.

### BC-LIFE-022 ASSUME_INIT

Clause: 6.7.11

```c
void f(void) { int *BORROW p ASSUME_INIT; int v = *p; }
```

Handling: ASSUME that `ASSUME_INIT` supplies valid pointer state. It is a trust escape for initialization outside the checked code. The claim covers roles, pointer provenance, live pointees, ownership uniqueness and outstanding destruction obligations. It must not erase a live owner or supply two owners for one allocation.

The trusted transition must supply origin and permission dependencies sufficient for subsequent checks. Unknown origin cannot imply freshness, disjointness or an empty dependency set. Any lifetime or exclusivity facts supplied through trust remain explicit external obligations. Emit the written assertion as an input fact. Datalog applies the documented trusted transition. Record these assumptions in BC-TOOL-013.

## 4. Ownership and provenance

### BC-OWN-001 Allowed sources of an owner

Clause: 6.5.4.2p3, 6.7.11p5

```c
int x;
int *OWNER a = &x;
char *OWNER s = "abc";
int *OWNER m = malloc(4);
int *OWNER b = &*m;
int *BORROW r = b;
void take(int *OWNER p);
void f(void) { take(r); }
```

Handling: REJECT a value reaching an OWNER destination unless the value has the OWNER role or is null. Owner values are allocation results, OWNER call results and reads of owner places, which move. The destinations are initialization, assignment, call arguments, returns, casts (BC-EXPR-006) and drop arguments. In the example, `a`, `s` and `take(r)` must be rejected. `&*m` has the same value as `m` (BC-LOAN-015), so `b` is a move of `m` and is accepted.

### BC-OWN-002 Free of an object that was not allocated

Clause: 6.2.4p1, 7.24.3.3p2, J.2(184)

```c
void f(void) { int x = 0; int *OWNER p = &x; free(p); }
```

Handling: REJECT through BC-OWN-001. `&x` is not a valid source for an owner, so the owner never exists, and no storage class needs tracking at the drop. Every owner holds null or the exact result of a trusted allocator.

### BC-OWN-003 Owner arithmetic

Clause: 6.5.3.5p2, 6.5.7p9, 7.24.3.3

```c
int *OWNER p = malloc(8 * sizeof *p);
p++;
free(p);
int *OWNER q = malloc(8 * sizeof *q);
int *OWNER r = q + 1;
free(r);
```

Handling: REJECT `+`, `-`, `+=`, `-=`, `++` and `--` when the result has the OWNER role or flows to `free`, `realloc` or an owner place. Arithmetic on an owner may produce only a BORROW or MUT_BORROW.

### BC-OWN-004 Free of an interior pointer

Clause: 7.24.3.3p2, J.2(184)

```c
struct S { int f; } *OWNER s = malloc(sizeof *s);
free(&s->f);
```

Handling: REJECT. A drop needs the exact value returned by the allocator.

### BC-OWN-005 Allocator class

Clause: 7.24.3, 7.23.5.1

```c
FILE *OWNER f = fopen("a", "r");
free(f);
```

Handling: REJECT. Each pointee type has exactly one destroy function. A type without a `DESTROY` function uses `free`, and `FILE` uses `fclose`. A drop of an owner must call the destroy function of the owner's pointee type, so `free(f)` on a `FILE` owner and `fclose` on an `int` owner are both rejected. Owners carry no allocator annotation (BC-OWN-022 to BC-OWN-025).

### BC-OWN-006 Use after move

Clause: 6.3.2.1p2

```c
int *OWNER a = malloc(4);
int *OWNER b = a;
*a = 1;
```

Handling: REJECT with `err_use_after_move`. A read of an owner place for assignment, initialization, a call argument or a return is a move when the destination is an OWNER. When the destination is a BORROW or MUT_BORROW, the read issues a loan of that kind on the owned object and the owner stays valid (BC-OWN-016).

### BC-OWN-007 Chained assignment

Clause: 6.5.17.1p3

```c
int *OWNER a;
int *OWNER b;
a = b = malloc(4);
free(a);
free(b);
```

Handling: TRACK. The value of an assignment expression is a read of the left operand after the store. So `a = b` moves from `b`, and `free(b)` is a use after move.

### BC-OWN-008 Assignment inside a condition

Clause: 6.5.17.1p3, 6.5.10

```c
int *OWNER p;
if ((p = malloc(8)) == NULL) return;
free(p);
```

Handling: ACCEPT. A comparison and a condition do not consume an owner.

### BC-OWN-009 Move out of a field through a pointer

Clause: 6.5.3.4p4

```c
struct S { int *OWNER p; };
int *OWNER take(struct S *MUT_BORROW s) { return s->p; }
int *OWNER swap(struct S *MUT_BORROW s, int *OWNER n) { int *OWNER old = s->p; s->p = n; return old; }
struct Node { int v; struct Node *OWNER next; };
DESTROY void node_free(struct Node *OWNER n) { if (n) { node_free(n->next); free(n); } }
```

Handling: TRACK a move out of a place under a dereference or an index as a partial move of that place, with rules by the role of the base:

- Through a BORROW base, REJECT the move. A shared borrow cannot give up what it reaches.
- Through a MUT_BORROW base, restore the place to a valid owner or null before caller access resumes or another operation can observe it. Intermediate partial state remains local. The restoring store may be the final local use of the borrow. Ending that borrow cannot erase the restoration obligation. REJECT `take`, which leaves `s->p` moved. ACCEPT `swap`, which stores a new owner first.
- Through an OWNER base, ACCEPT. The base object becomes partly moved, and it may then be dropped without the moved field (BC-OWN-017). `node_free` moves `n->next` into the recursive call and then frees `n`.

An element of a local array is a place without a dereference, so `free(a[0])` is an ordinary move (BC-OWN-011).

### BC-OWN-010 Store over a live owner

Clause: 6.5.17.2p2

```c
int *OWNER p = malloc(4);
p = malloc(8);
free(p);
```

Handling: REJECT with `err_leak`. The rule applies to variables, fields, `*pp = x`, `a[i] = x` and struct assignment. The old value must be moved out or dropped before the store.

### BC-OWN-011 Weak updates

Clause: 6.5.17.1p3

```c
int *OWNER a[2] = { malloc(4), malloc(4) };
free(a[0]);
a[i] = malloc(4);
*a[0] = 1;
```

Handling: TRACK strong updates only for one precisely identified slot per possible execution. A unique borrow can identify such a slot without a fixed runtime address. One abstract allocation-site identifier that represents several possible target objects is insufficient.

Require exact source and destination slots for OWNER and MUT_BORROW value transfers, including aggregate and summarized operations. OWNER drops also require an exact slot. Reject a transfer of an OWNER or MUT_BORROW value through a dynamic index or multi-target alias when the slot is uncertain. Mutable access to pointer-free elements remains supported under the ordinary overlap rules. Keep conservative weak updates for shared-borrow values. A weak update joins possible loans and preserves possible invalid state. It cannot prove definite assignment or remove an ownership obligation. A constant-index move also marks overlapping dynamic-index state possibly moved. The example rejects the uncertain owner store and the later read through the moved element.

### BC-OWN-012 Discarded owner

Clause: 6.3.2.2p1, 6.5.18p2, 6.8.4p2, 6.7.13.3p4

```c
malloc(4);
(void)malloc(4);
(malloc(4), 0);
for (;; (void)malloc(4)) { break; }
```

Handling: REJECT with `err_leak`. An owner call result gets a temporary owner place. It leaks if the full expression ends before a move or a drop. A `(void)` cast and `[[nodiscard]]` give no exemption.

### BC-OWN-013 Owner at scope end

Clause: 6.2.4p6

```c
void f(void) { int *OWNER p = malloc(4); }
```

Handling: REJECT with `err_leak`.

### BC-OWN-014 Double free

Clause: 7.24.3.3p2

```c
int *OWNER p = malloc(4);
free(p);
free(p);
```

Handling: REJECT with `err_double_free`.

### BC-OWN-015 Use after free

Clause: 6.2.4p2, J.2(9)

```c
int *OWNER p = malloc(4);
free(p);
*p = 1;
```

Handling: REJECT with `err_uaf`.

### BC-OWN-016 Free while borrowed

Clause: 6.2.4p2

```c
int *OWNER p = malloc(4);
int *BORROW b = p;
free(p);
int v = *b;
```

Handling: REJECT with `err_freed_borrow`. A drop invalidates every live loan on the object.

### BC-OWN-017 Nested owners

Clause: 6.7.3.2

```c
typedef struct Node { int value; struct Node *OWNER next; } Node;
void drop(Node *OWNER n) { free(n); }
```

Handling: REJECT. A field that owns an object must be moved out or freed before the base object is freed.

### BC-OWN-018 Pointer to integer

Clause: 6.3.2.3p6, J.3.8(1)

```c
void f(void) {
    int *OWNER p = malloc(4);
    uintptr_t n = (uintptr_t)p;
}
```

Handling: TRACK the conversion as a use that preserves the owner and its destruction obligation. Converting a pointer to an integer does not end the allocation or consume its owner. The example still leaks because it never drops `p`. Adding `free(p)` makes that ownership path valid. BC-EXPR-010 rejects conversion back from a non-null integer. A BORROW or MUT_BORROW conversion is also a use.

### BC-OWN-019 Pointer to bool and comparisons

Clause: 6.3.1.2, 6.5.9, 6.5.10

```c
int *OWNER p = malloc(4);
if (!p) return;
bool ok = (bool)p;
int *BORROW q = p;
if (p == q) { }
free(p);
```

Handling: ACCEPT. `CK_PointerToBoolean`, `!p` and the comparison operators are uses that consume nothing.

### BC-OWN-020 Conditional operator with pointers

Clause: 6.5.16p5

```c
int x;
int *BORROW p;
{ int z; p = c ? &x : &z; }
*p = 1;
free(c ? own : brw);
```

Handling: TRACK destination-based role conversion for each selected value and every pointer-bearing subobject of an aggregate. A `?:` selects one source, and comma takes its right operand. Moves occur only on the evaluated path. Loans are conservatively joined at merge points. A null arm adds no loan. For an OWNER destination, each possible source must be an owner or null. A BORROW cannot become MUT_BORROW. The comma left operand is discarded and still needs owner-leak checking. Assignment-expression values read the destination after the store, so using that value as an owner moves it onward (BC-OWN-007).

### BC-OWN-021 Parameters of main

Clause: 5.1.2.3.2p2

```c
int main(int argc, char **OWNER argv) { free(argv[1]); return 0; }
int main2(int argc, char *MUT_BORROW *MUT_BORROW argv) { argv[1][0] = 'x'; return 0; }
```

Handling: REJECT an OWNER role on any level of `argv` or an implementation-profile `envp`, and reject a drop of any derived value. Require explicit roles under BC-DECL-001. The accepted `argv` form is `char *MUT_BORROW *MUT_BORROW argv`. It borrows the modifiable array and its modifiable strings from the host. Their lifetime reaches program termination. Do not mistake the host's objects for allocation-summary results.

### BC-OWN-022 One destroy function per type

Clause: 6.7.3.2, 7.24.3.3

```c
struct Node { int v; struct Node *OWNER next; };
DESTROY void node_free(struct Node *OWNER n) { if (n) { node_free(n->next); free(n); } }
DESTROY void node_free_fast(struct Node *OWNER n);
void f(struct Node *OWNER n) { free(n); }
```

Handling: REJECT a second `DESTROY` function for one type, here `node_free_fast`. Reject `f` as an ordinary caller's bypass of the registered destroy. Check the destroy body like any other body. It must discharge nested owners and perform the final storage release. Permit that final `free(n)` inside the registered destroy after those obligations are discharged. This narrow release rule prevents the type-level policy from rejecting its own implementation. It does not give ordinary callers permission to bypass `node_free`.

### BC-OWN-023 Erasing the type of an owner

Clause: 6.3.2.3p1

```c
FILE *OWNER f = fopen("a", "r");
void *OWNER v = f;
int *OWNER m = malloc(sizeof *m);
void *OWNER w = m;
free(w);
```

Handling: TRACK. A conversion to `void *OWNER` keeps the original pointee type and place in the facts, so the destroy function and the nested owners of the original type still apply after the conversion. ACCEPT `free(w)`, because `int` uses `free`. A later `free` of `v` must be rejected, because `FILE` uses `fclose` (BC-OWN-005). If `struct S *OWNER s` with a live owner field `s->p` is converted to `void *` and freed, the drop is rejected by BC-OWN-017. A `void *OWNER` whose original type is unknown, such as the result of a bodiless function, is treated as an incomplete type (BC-DECL-020), unless it comes straight from an allocation summary. A fresh allocation holds no owners and uses `free`.

### BC-OWN-024 One type from two allocators

Clause: 7.24.3

```c
struct T { int a; };
struct T *OWNER pool_get(struct Pool *BORROW p);
void f(struct Pool *BORROW p) { struct T *OWNER t = pool_get(p); free(t); }
```

Handling: ASSUME through BC-TOOL-011. With one destroy function per type, every allocator that returns an owner of a type must hand out objects that the type's destroy function accepts. `pool_get` here claims that `free` can destroy its result. If that is false, the pool must return a wrapper type with its own `DESTROY`. Borrowed arena chunks remain deferred under BC-OWN-025.

### BC-OWN-025 Arena allocation

Clause: 6.2.4p2, 6.7.7.4p5

```c
void *MUT_BORROW arena_alloc(struct Arena *BORROW a LIFETIME_BOUND(return), size_t n);
void arena_destroy(struct Arena *OWNER a);
void f(struct Arena *OWNER a) {
    int *MUT_BORROW x = arena_alloc(a, sizeof *x);
    int *MUT_BORROW y = arena_alloc(a, sizeof *y);
    *x = 1; *y = 2;
    arena_destroy(a);
    *x = 3;
}
```

Handling: REJECT the borrowed-chunk allocator contract in the initial model. A lifetime bound on a shared arena handle does not establish fresh, disjoint mutable regions. A summary cannot bypass this restriction by asserting only the bound. Defer the fresh-region effect, chunk stability and arena reset semantics. Custom allocators that return independent OWNER values remain supported under BC-OWN-024. Ordinary reborrows of existing storage still use the normal access and overlap rules.

### BC-OWN-026 Ordinary writes through an owner

Clause: 6.5.17.2, 6.5.17.3, 6.5.3.5

```c
void f(int *OWNER p) { *p = 2; free(p); }
void g(int *OWNER p) { int *MUT_BORROW m = p; *m = 2; free(p); }
```

Handling: REJECT `f` and ACCEPT `g` when no other live loan conflicts. Ordinary post-initialization writes through an OWNER pointer require an explicit MUT_BORROW view. Do not create an implicit mutable reborrow solely to permit a direct owner write. The mutable view in `g` ends at its last use, before `free(p)`. Direct initialization of uninitialized storage, ownership moves and destruction use their separate rules. Initialization must establish previously uninitialized or moved state and must obey alias and overwrite checks. It cannot authorize repeated ordinary writes by calling them initialization. Existing MUT_BORROW values retain their normal write permission and supported call reborrows. This is a bchk access restriction beyond C's assignment rules.

### BC-OWN-027 Ownership cycles and lost roots

Clause: 6.5.17.2, 6.2.4p2, 7.24.3.3

```c
struct Node { struct Node *OWNER next; };
void f(void) {
    struct Node *OWNER p = malloc(sizeof *p);
    p->next = NULL;
    p->next = p;
}
```

Handling: REJECT the final transfer. It moves the root owner into its own allocation. The allocation's ownership obligation remains, but no usable owner outside that allocation can reach it. Unchanged bytes in moved `p` cannot recover ownership.

Require live owned allocations to remain reachable from usable owner roots in frames, globals or value carriers through acyclic nested ownership. Reject cycles through several allocations and transfers into an owned descendant. Check possible cycles and lost roots at merges and summarized transfers. Unknown ancestry cannot establish safe transfer. Ordinary rooted recursive structures remain supported. Ownership cycles are separate from retained-borrow cycles under BC-LOAN-025.

## 5. Borrows and loans

### BC-LOAN-001 Address-of

Clause: 6.5.4.2p3

```c
int x = 0;
int *BORROW b = &x;
int *MUT_BORROW m = &x;
*m = 1;
int v = *b;
```

Handling: TRACK a loan on `x` for each `&x`. The role of the destination gives the loan kind. The later read of `*b` keeps the shared loan live while the mutable loan is used, so the example must be rejected. Without that read, the shared loan ends at its last use and the example is accepted.

### BC-LOAN-002 Array-to-pointer decay

Clause: 6.3.2.1p3, 6.5.3.2p2, 6.7.7.4p6

```c
int *BORROW f(void) { int a[4] = {0}; return a; }
int *BORROW g(void) { int buf[4]; return buf + 1; }
void h(void) { int b[4]; use(b); }
```

Handling: TRACK `CK_ArrayToPointerDecay` exactly as `&a[0]` on the array place. This covers array fields, VLAs, compound literals and string literals. `f` and `g` must be rejected.

### BC-LOAN-003 Second mutable borrow

Clause: 6.2.4

```c
int x;
int *MUT_BORROW a = &x;
int *MUT_BORROW b = &x;
*a = 1;
```

Handling: REJECT with `err_mut_conflict`.

### BC-LOAN-004 Shared borrow with a live mutable borrow

Clause: 6.2.4

```c
int x;
int *MUT_BORROW m = &x;
int *BORROW b = &x;
*m = 1;
int v = *b;
```

Handling: REJECT with `err_mut_conflict`.

### BC-LOAN-005 Write through a shared borrow

Clause: 6.5.17.2, 6.5.3.5p2

```c
void f(int *BORROW b) { *b = 1; (*b)++; }
```

Handling: REJECT with `err_mutated_borrow`.

### BC-LOAN-006 Read-modify-write operators

Clause: 6.5.3.5p2, 6.5.17.3p4

```c
int *OWNER o = malloc(8);
int *BORROW b = o;
free(o);
int v = *++b;
```

Handling: TRACK `++`, `--` and compound assignment as a read of the operand at the Start point of the operator element and a write at its Mid point (BC-FLOW-011). Clang gives these operands no `LValueToRValue` cast, so the read needs its own event. The example must be rejected.

### BC-LOAN-007 Distinct fields

Clause: 6.7.3.2

```c
typedef struct { int a; int b; } s;
s example = {0};
int *MUT_BORROW a_mut = &example.a;
int *MUT_BORROW b_mut = &example.b;
```

Handling: ACCEPT. Distinct fields are distinct places.

### BC-LOAN-008 Parent and child

Clause: 6.7.3.2

```c
s example = {0};
s *MUT_BORROW whole = &example;
int *BORROW part = &example.a;
whole->a = 1;
```

Handling: REJECT. A mutable borrow of a struct conflicts with any borrow of its fields, and the reverse. Shared borrows of a parent and a child may coexist.

### BC-LOAN-009 Array indices

Clause: 6.5.3.2

```c
int arr[4];
int *MUT_BORROW a = &arr[0];
int *MUT_BORROW b = &arr[1];
int *MUT_BORROW c = &arr[i];
*a = 1; *b = 2; *c = 3;
int *MUT_BORROW d = &(1[arr]);
```

Handling: ACCEPT `a` and `b`, because the constant indices differ. REJECT `c`, because a dynamic index is `Array[...]` and conflicts with every index, and the later stores keep all three loans live. A direct subscript with a constant index on a known array place gives `index(place, k)`. Explicit pointer arithmetic gives `Array[...]` (BC-LOAN-010, BC-LOAN-015). The subscript operator is commutative, so build the index place from the pointer-typed operand (`ArraySubscriptExpr::getBase()` and `getIdx()`). `1[arr]` is the same place as `arr[1]`, so `d` conflicts with `b`.

### BC-LOAN-010 Arithmetic on a borrow

Clause: 6.5.7p9

```c
int arr[4];
int *MUT_BORROW a = &arr[0];
int *MUT_BORROW b = &arr[1];
int *MUT_BORROW c = a + 1;
*b = 1; *c = 2;
```

Handling: TRACK arithmetic as a derivation from existing authority. An ordinary MUT_BORROW destination moves mutable source authority into the derived value. In-place arithmetic updates the same slot. A shared destination uses shared conversion, and supported call reborrows preserve their parent dependency.

Use the conservative footprint `Array[...]` on the base array and check live-loan conflicts. This widened footprint approximates overlap and grants no authority beyond the source's retained region. Reject when the operation's required authority cannot be established. The example rejects because the derived footprint conflicts with the live loan in `b`. For an object outside an array, the footprint stays the object (6.5.7p8).

### BC-LOAN-011 Pointer arguments borrow the whole object

Clause: 6.5.7, J.2(43)

```c
void g(Node *OWNER *MUT_BORROW p, Node *OWNER *MUT_BORROW q) { free(p[1]); free(*q); }
Node *OWNER arr[2];
g(&arr[0], &arr[1]);
f(&x, &x);
```

Handling: REJECT. A pointer argument borrows the whole base object, which is `Array[...]` for an array, unless the callee contract marks the parameter as one element with no arithmetic. All arguments of one call are live together, so two mutable borrows of the same object conflict.

### BC-LOAN-012 Reborrow through parameters

Clause: 6.5.3.3

```c
void set(int *MUT_BORROW p) { *p = 1; }
void f(int *MUT_BORROW m) { set(m); *m = 2; }
```

Handling: ACCEPT the example. Passing a mutable borrow to a borrowing parameter creates an implicit child reborrow rather than copying exclusive permission. If no loan escapes, the child can end when the call returns. If a result, out-parameter or global retains a derived loan, keep the child dependency until its last possible use or a valid replacement. Restore parent access only after conflicting child loans end. Shared reborrows permit compatible parent reads while excluding writes and ownership transfers. Nested reborrows preserve the same dependency transitively.

### BC-LOAN-013 String literals

Clause: 6.4.5, J.2(32)

```c
char *MUT_BORROW t = "abc";
t[0] = 'x';
const char *BORROW ok = "abc";
```

Handling: TRACK a literal as static read-only storage, including a direct subscript that creates no named borrow. Reject a direct write such as `"abc"[0] = 'x'` and every mutable or owning view of the literal. Shared loans are allowed. `__func__` and supported predefined function-name arrays use the same read-only policy. A string literal used to initialize a character array copies bytes into that separate array (6.7.11p15, p16 and p22). It creates no loan from that array to the literal, and a short initializer zero-fills the remainder.

### BC-LOAN-014 Lifetime bounds between places

Clause: 6.7.7.4, 7.26.5

```c
int *BORROW first(int *BORROW a LIFETIME_BOUND(return), int *BORROW b);
int *BORROW f(void) { int x; int y; return first(&x, &y); }
```

Handling: TRACK `LIFETIME_BOUND(target, ...)` on a parameter. It says that values derived from the parameter may flow into each target, so each target must not outlive the argument's loans. A target is `return`, the name of another parameter, or the name of a global. A parameter name stands for the places reached through that parameter. A global target is covered in BC-GLOB-006. Use `LIFETIME_BOUND(return)` explicitly. A function-like variadic macro cannot also expand in a bare object-like form.

At the call site, the loans of the marked argument flow into the result or into the objects behind the target arguments, and they stay live while those values are used. The example must be rejected. The tie constrains both sides. The target cannot use the value after the source's object ends, and a mutable source stays frozen while the target holds its loan. Both constraints start at the call point and end at the last use under NLL rules, so the two sides can end at different points (BC-LOAN-021 to BC-LOAN-033). The attribute is on the parameter declaration, so `fd->hasAttr<LifetimeBoundAttr>()` does not find it. Clang's own `lifetimebound` covers only the `return` target, so the general form needs a `bc_` annotation.

### BC-LOAN-015 Address of a dereference

Clause: 6.5.4.2p3

```c
int *BORROW b = &*p;
int *BORROW c = &p[2];
```

Handling: TRACK `&*e` as the same value as `e`, so binding it to an OWNER moves `e` (BC-OWN-001). TRACK `&e[i]` as `e + i`, except that a constant index on a known array place gives the element place (BC-LOAN-009). Neither is an access to the pointee.

### BC-LOAN-016 Borrow returned without a declared bound

Clause: 6.2.4p2

```c
int *BORROW pick(int *BORROW a) { return a; }
int *BORROW pick2(int *BORROW a);
```

Handling: ACCEPT `pick`, whose bound `a LIFETIME_BOUND(return)` is inferred from its body (BC-CALL-015). Reject a call to bodiless `pick2` until its borrowed result has a declared source. Every external BORROW or MUT_BORROW result needs a parameter-to-result bound, a named global return source or an explicit summary origin. Apply this requirement to borrowed subobjects of aggregate results too. An omitted source establishes neither static lifetime nor disjointness. Named hidden-state origins must preserve possible aliasing between functions and repeated calls. A null result adds no loan, but does not excuse an undeclared non-null alternative.

### BC-LOAN-017 Bound between two input parameters

Clause: 6.5.3.3, 6.2.4p2

```c
struct Vec { int *BORROW items[8]; size_t n; };
void push(struct Vec *MUT_BORROW v, int *BORROW item LIFETIME_BOUND(v)) { v->items[v->n++] = item; }
void f(struct Vec *MUT_BORROW v) {
    { int x = 1; push(v, &x); }
    int y = *v->items[0];
}
```

Handling: TRACK. Inside `push`, the store of `item` into a place reached through `v` is allowed because of the bound. At the call site, the loan on `x` flows into the object behind `v` and stays live while that object's contents are used. The example uses `v->items[0]` after `x` ends and must be rejected. If `item` is a MUT_BORROW, its mutable loan stays live for the same span, so the caller cannot use `x` while `v` holds the borrow.

### BC-LOAN-018 Store into another parameter without a bound

Clause: 6.5.17.2, 6.2.4p2

```c
struct Vec { int *BORROW items[8]; size_t n; };
void push(struct Vec *MUT_BORROW v, int *BORROW item) { v->items[v->n++] = item; }
```

Handling: TRACK. A store of a value derived from one parameter into a place reached through another parameter is a bound. For a definition, the bound is inferred from the body (BC-CALL-015), so `push` has the contract `item LIFETIME_BOUND(v)` and callers are checked against it. REJECT the store only when a declared contract on a declaration of the function omits that bound, because callers in other translation units see only the declared contract.

### BC-LOAN-019 Invalid lifetime bound targets

Clause: 6.7.7.4

```c
void a(int *BORROW p LIFETIME_BOUND(q));
void b(int *BORROW p LIFETIME_BOUND(p));
void c(int *BORROW p, int n LIFETIME_BOUND(p));
void d(int *BORROW p LIFETIME_BOUND(return));
```

Handling: REJECT a bound that names a parameter or global that does not exist, names its own parameter, sits on a parameter with no pointer in its type, sits on an OWNER parameter, or names `return` on a function whose result holds no pointer. An OWNER argument moves into the callee, so a bound on it has no meaning. A parameter target must be a MUT_BORROW parameter, because nothing can be stored through a shared borrow. REJECT a BORROW parameter target. The other valid targets are `return`, a global and a pseudo-global (BC-GLOB-006, BC-GLOB-016). A global target names the global's own place, so the role of the value it holds does not matter. Compare bounds across redeclarations like roles (BC-DECL-009).

### BC-LOAN-020 Bounds on the callee's own checks

Clause: 6.8.7.5, 6.5.17.2

```c
int *BORROW pick(int *BORROW a LIFETIME_BOUND(return), int *BORROW b) { return b; }
void keep(int *BORROW p LIFETIME_BOUND(out), int *BORROW *MUT_BORROW out) { int z; *out = &z; }
```

Handling: REJECT both. When a definition declares its bounds, they must cover the flows of its body: a declared bound permits flows only from the marked parameter to its targets. `pick` returns a value from `b`, which has no declared bound. Without the declared bound on `a`, the contract of `pick` would be inferred instead, as `b LIFETIME_BOUND(return)` (BC-CALL-015). `keep` stores a local address, which no bound can permit (BC-LIFE-004).

### BC-LOAN-021 Invariance behind a mutable target

Clause: 6.5.3.3, 6.5.17.2

```c
void put(int *BORROW *MUT_BORROW dst, int *BORROW src LIFETIME_BOUND(dst)) { *dst = src; }
int g;
void f(void) {
    int *BORROW keep = &g;
    { int x = 0; put(&keep, &x); }
    int v = *keep;
}
```

Handling: TRACK. The loan on `x` flows into the origin of the place behind `dst`, which is `keep` in the caller. The flow must reach `keep` itself, because `keep` is read later through its own name. That origin is invariant behind a MUT_BORROW: the longer origin of `&g` does not cover the shorter loan. The example must be rejected.

### BC-LOAN-022 Source and target end at different points

Clause: 6.2.4p2

```c
void f(struct Vec *MUT_BORROW v) {
    { int x = 1; push(v, &x); }
}
void g(void) {
    int *BORROW r;
    { int x = 0; pick(&r, &x); }
    r = &glob;
    int v = *r;
}
```

Handling: REJECT `f` and ACCEPT `g`. Returning access to a caller-owned object makes its contents observable again. In `f`, the caller could read the loan on `x` after `x` ends. The callee must restore valid borrow state before returning access, even without a later read inside the callee. A temporary local-address store is permitted only if valid state is restored before re-exposure.

In `g`, the local store `r = &glob` replaces the dead loan before any read. Location-sensitive subset facts preserve this distinction. Declared output-initialization guarantees remain separate from borrow validity.

### BC-LOAN-023 Mutable source frozen while the target holds it

Clause: 6.5.3.3, 6.2.4

```c
struct MSlot { int *MUT_BORROW item; };
void keep(struct MSlot *MUT_BORROW v, int *MUT_BORROW m LIFETIME_BOUND(v)) {
    v->item = m;
}
void bad(void) {
    int x = 0;
    struct MSlot v = {0};
    keep(&v, &x);
    x = 1;
    int y = *v.item;
    v.item = NULL;
}
void ok(void) {
    int x = 0;
    struct MSlot v = {0};
    keep(&v, &x);
    int y = *v.item;
    v.item = NULL;
    x = 1;
}
```

Handling: REJECT `bad` with `err_mut_conflict` and ACCEPT `ok`. The store in `keep` transfers the mutable value into one exact slot. A whole-object lifetime bound cannot authorize an uncertain dynamic-index transfer (BC-OWN-011). After the call, the mutable loan on `x` lives in `v.item`. The write to `x` in `bad` conflicts with its later use through `v.item`.

In `ok`, the strong null store removes the retained loan before the write to `x`. For a BORROW source, the caller may still read `x` but cannot write it while the loan is live. If the target instead belongs to the caller, restore valid state before returning access. A final local use of that target does not permit leaving a dangling field for the caller (BC-LOAN-022).

### BC-LOAN-024 Target ends before the source

Clause: 6.2.4p2, 7.24.3.3

```c
void f(void) {
    int *OWNER x = malloc(sizeof *x);
    { struct Vec w = {0}; push(&w, x); }
    free(x);
}
```

Handling: ACCEPT. The target `w` ends first, so nothing can use the loan on `*x` after that point, and `x` can be freed. The reverse order, freeing `x` while `w` is still used, is BC-LOAN-017.

### BC-LOAN-025 Mutual bounds

Clause: 6.5.3.3

```c
struct N { struct N *MUT_BORROW peer; };
void link(struct N *MUT_BORROW a LIFETIME_BOUND(b), struct N *MUT_BORROW b LIFETIME_BOUND(a));
void f(void) { struct N p = {0}, q = {0}; link(&p, &q); p.peer = 0; use(q.peer); }
void g(void) { struct N p = {0}, q = {0}; link(&p, &q); use(q.peer); p.peer = 0; }
```

Handling: REJECT contracts that create a retained-borrow dependency cycle between distinct mutable parameter targets. This includes `link` and both example calls. Apply the restriction to declared and inferred flows, including flows composed through other calls. Check the instantiated targets for aliases as well as the formal parameter graph. A contract cannot bypass the restriction by omitting an inferred flow. Defer cyclic permission and loan-ending support. Recursive types, recursive calls and cyclic subset relations used by the analysis remain supported. Datalog convergence alone does not establish safe access or loan termination.

### BC-LOAN-026 Bounds forwarded through calls

Clause: 6.5.3.3

```c
void outer(struct Vec *MUT_BORROW v, int *BORROW item LIFETIME_BOUND(v)) { push(v, item); }
void bare(struct Vec *MUT_BORROW v, int *BORROW item) { push(v, item); }
int *BORROW via(int *BORROW a LIFETIME_BOUND(return)) { int *BORROW r; pick(&r, a); return r; }
```

Handling: ACCEPT the shown forwarding flows when their ordinary call and output-state checks pass. Inside a callee, a bounded call propagates its argument dependencies to the targets. Declared bounds must cover the resulting flows, as in `outer` and `via`. `bare` infers `item LIFETIME_BOUND(v)` from its body. Composition must retain all source dependencies and reject the mutual-retention cycles excluded by BC-LOAN-025. Use the ordinary definite-assignment rule for `r`, including an unconditional initialization guarantee from `pick`.

### BC-LOAN-027 Target with several pointer levels

Clause: 6.7.7.2

```c
void deep(int *BORROW *MUT_BORROW *MUT_BORROW out, int *BORROW a LIFETIME_BOUND(out));
```

Handling: REJECT until targets can name a pointer level, for example `LIFETIME_BOUND(*out)`. With several levels, the bound does not say which pointee place receives the value.

### BC-LOAN-028 Precision of a parameter target

Clause: 6.7.3.2

```c
struct Pair { int *BORROW a; int *BORROW b; };
void set_a(struct Pair *MUT_BORROW p, int *BORROW x LIFETIME_BOUND(p)) { p->a = x; }
void f(struct Pair *MUT_BORROW p) { { int y = 0; set_a(p, &y); } int v = *p->b; }
```

Handling: TRACK field precision according to the available contract. A checked body can infer that only `p->a` receives `x`. A caller with only the broad external bound must conservatively include every permitted destination behind `p`. Field-sensitive aggregate copies do not narrow that external contract.

REJECT `f` even with the precise inferred flow. It leaves a loan on local `y` in caller-owned `p->a` when returning access. That violates BC-LOAN-022 regardless of the read through `p->b`. The rejection is required for valid caller-visible state. The bound syntax still admits only `return`, a MUT_BORROW parameter, a global and a pseudo-global. Written field-specific targets remain deferred, and inferred mappings do not enable the pointer-level targets rejected by BC-LOAN-027.

### BC-LOAN-029 Source and target that alias

Clause: 6.5.3.3, J.2(43)

```c
void f(struct Vec *MUT_BORROW v) {
    push(v, &v->items[0]);
    v->n = 0;
}
```

Handling: REJECT. The call stores a borrow of part of `*v` into `*v`, so `*v` holds a loan on itself. Any later write through `v` conflicts with that loan while it is live. The call itself also has a shared and a mutable borrow of one object live together (BC-LOAN-011).

### BC-LOAN-030 Bounded call in a loop

Clause: 6.8.6.1p3, 6.2.4p6

```c
void f(struct Vec *MUT_BORROW v, int n) {
    for (int i = 0; i < n; i++) { int x = i; push(v, &x); }
    int y = *v->items[0];
}
```

Handling: REJECT. Each iteration adds a loan on a new `x` to `v`, and each `x` ends at the end of its iteration. The read after the loop uses a dead loan.

### BC-LOAN-031 Conditional bounded call

Clause: 6.8.5.2

```c
void f(struct Vec *MUT_BORROW v, int c) {
    { int x = 0; if (c) push(v, &x); }
    int y = *v->items[0];
}
```

Handling: REJECT. The flow happens on one path only, but the read joins both paths, so the loan may be live there.

### BC-LOAN-032 Return and parameter targets together

Clause: 6.8.7.5, 6.5.3.3

```c
int *BORROW stash(struct Vec *MUT_BORROW v, int *BORROW item LIFETIME_BOUND(v, return));
void f(struct Vec *MUT_BORROW v) {
    int *BORROW r;
    { int x = 0; r = stash(v, &x); }
    int a = *r;
}
```

Handling: TRACK both flows. The read of `*r` must be rejected through the `return` target. Returning access to `*v` with a newly dangling field is also rejected under BC-LOAN-022.

A mutable source may have several lifetime-bound targets only when moves, alternative control-flow paths or reborrow dependencies preserve exclusive permission over overlapping storage. Bounds describe possible flows and grant no permission to duplicate a mutable borrow. Preserve the common source identity and possible aliasing across results, retained outputs and globals. Check complete loan lifetimes, including creation and future uses. Accesses in separate statements do not establish exclusivity by themselves.

A child reborrow suspends conflicting parent access until the child ends (BC-LOAN-012). A body that moves a mutable value into an output and then returns the moved source is rejected. Apply the same exclusivity checks to complete external contracts. For example, a contract may place a mutable source in either an output or the result. If safe use depends on knowing which target received it, preserve that distinction or reject the call. Disjoint referent footprints retain their ordinary independent permissions.

### BC-LOAN-033 Bounds on functions without a body

Clause: 6.7.7.4p5

```c
void push(struct Vec *MUT_BORROW v, int *BORROW item LIFETIME_BOUND(v));
```

Handling: ASSUME through BC-TOOL-011. A bound on a prototype or summary is trusted at call sites. A definition in the same translation unit must declare the same bounds (BC-LOAN-019) and is checked against them (BC-LOAN-020).

## 6. Expressions

### BC-EXPR-001 Unsequenced and indeterminately sequenced operands

Clause: 5.1.2.4p3, 6.5.1p3, 6.5.3.3p8, 6.7.11p24, J.2(34)

```c
int take(int *OWNER p) { free(p); return 0; }
int f(int *OWNER o) { const int *BORROW b = o; return *b + take(o); }
int r = use(*p, p);
int s[2] = { *b, (free(p), 0) };
```

Handling: TRACK operand structure and sequencing separately from the CFG's chosen order. Include the function designator, call arguments, binary and assignment operands, array-subscript operands and initializer elements. Relate nested events to their operand subtree. For unsequenced operands, reject conflicting pointer-sensitive writes and uses, including moves, drops, invalidations and mutable loans. Two unsequenced modifications of the same pointer state also reject. Initializer-list expressions are indeterminately sequenced (6.7.11p24). Do not apply C's unsequenced two-write rule to them. Still reject when one permitted order causes a temporal error, such as a drop before another element's pointer use. Preserve sequencing within each operand. Datalog derives conflicts from operation, overlap and sequencing facts.

### BC-EXPR-002 Sequenced operators

Clause: 6.5.14, 6.5.15, 6.5.16, 6.5.18

```c
if (p && *p) { }
int v = c ? *p : (free(p), 0);
```

Handling: TRACK events on the CFG branch where they run. `&&`, `||`, `?:` and comma have sequence points, so their operands follow the CFG paths.

### BC-EXPR-003 Timing of the store in an assignment

Clause: 6.5.17.1p3

```c
int *OWNER o = malloc(sizeof *o);
int *MUT_BORROW p = o;
*p = (free(o), 1);
```

Handling: TRACK the write and the bind or store event at the Mid point of the assignment operator element, after all operand elements (BC-FLOW-011). The left-hand dereference is an address computation. The example must be rejected.

### BC-EXPR-004 Unevaluated operands

Clause: 6.5.4.4p2, 6.5.2.1p3

```c
int f(int *OWNER p) { free(p); return sizeof *p; }
int g(int *OWNER p) { return _Generic(0, int: 0, default: (free(p), 1)); }
```

Handling: IGNORE the value operand of `sizeof` unless its type is a variable length array. `typeof` and `typeof_unqual` evaluate an operand with variably modified type. Lower an evaluated operand with all ordinary effects, including calls, moves and stores. Independently account for size expressions under BC-DECL-023, including unspecified evaluation. Always ignore the `alignof` operand, the `_Generic` controlling expression and unselected associations. Do not assume that a compiler builtin is unevaluated from its name. Reject `__builtin_object_size` and `__builtin_dynamic_object_size` until their target-Clang evaluation behavior is verified and modelled under BC-LIB-002. The ordinary `sizeof` and `_Generic` examples are safe in this respect.

### BC-EXPR-005 Generic selection

Clause: 6.5.2.1

```c
int *BORROW r = _Generic(x, int: &a, default: &b);
```

Handling: TRACK only the selected association through the front end's selected-expression information. Suppress runtime events from the controlling expression and every unselected subtree, even if the CFG includes them. Preserve required declaration and type checks. Test target-Clang CFG behavior before relying on which subexpressions appear as elements. A selected move, an unselected drop and an unevaluated controlling-expression drop need separate tests.

### BC-EXPR-006 Casts that change the pointee type or the role

Clause: 6.3.2.3p7, 6.5.1p6, 7.24.3p1

```c
struct A { int *OWNER p; };
struct C { int *BORROW q; };
void *OWNER m = malloc(sizeof(struct A));
struct A *MUT_BORROW a = m;
struct C *BORROW c = m;
```

Handling: REJECT a pointer conversion, explicit or implicit, that changes the retained object type beyond permitted qualifiers. This applies through `void *`, character pointers and incomplete types as well as between complete types. Incomplete containment is unknown and cannot justify a pointer-free exemption. The exceptions are:

- the first conversion of an allocation result from `void *` to `T *`
- a conversion of an owner or borrow to `void *` that keeps the original type and place (BC-OWN-023), and the round trip back to that type
- an argument conversion at a call whose summary models the pre-conversion type, such as `free` and `memcpy` (BC-EXPR-007)
- a conversion to a character pointer for a pointer-free source object, with the original object identity retained for later conversions

Qualifier-only conversions preserve identity and roles. A summarized result that aliases an argument also retains that argument's object type. An erased pointer cannot be assigned a new unrelated type merely because the intermediate C type is `void *`.

Check `CK_BitCast` and `CK_NoOp` on `ImplicitCastExpr` and `CStyleCastExpr`. Do not strip casts before this check.

A cast also converts roles, by the same rules as an assignment to a destination of the cast type. An OWNER cast type requires an owner value or null (BC-OWN-001). A BORROW cast type borrows an owner, copies a shared borrow or creates a shared child reborrow of a mutable source. A MUT_BORROW cast type borrows an owner or moves a mutable source. A shared borrow cannot become a mutable borrow. Preserve parent-child dependencies and the per-level access restrictions of BC-DECL-033. A cast type without a role keeps the operand's role. REJECT any other role change:

```c
void take(int *OWNER p) { free(p); }
void f(void) { int *OWNER o = malloc(4); int *BORROW b = o; take((int *OWNER)b); free(o); }
```

The cast `(int *OWNER)b` must be rejected, because it would let `take` free the object that `o` still owns.

### BC-EXPR-007 Byte access to objects that hold pointers

Clause: 6.2.6.1p4, 6.5.1p7, J.2(36)

```c
int *OWNER a = malloc(4);
int *OWNER b;
unsigned char *BORROW s = (unsigned char *)&a;
unsigned char *MUT_BORROW d = (unsigned char *)&b;
for (size_t i = 0; i < sizeof a; i++) d[i] = s[i];
*(long *)&b = 0;
```

Handling: REJECT unmodelled access to a pointer-bearing object's representation through character or unrelated pointer types. Unknown containment cannot use the pointer-free exemption. This includes implicit call conversions and `nullptr_t` storage. A conversion to `void *` may preserve an owner or borrow only when it retains the original type, roles, origin and nested obligations under BC-EXPR-006. That erased view does not permit byte access or unrelated retyping. A summarized operation can inspect the original type and apply its explicit typed-copy, fill or release rule. Until such a rule applies, byte access to pointer-bearing storage remains rejected. Pointer-free character access still uses the retained original object identity.

### BC-EXPR-008 Struct and first member

Clause: 6.7.3.2p17

```c
struct S { int x; int y; };
void f(struct S *MUT_BORROW s) {
    int *MUT_BORROW a = &s->x;
    struct S *MUT_BORROW t = (struct S *)a;
    t->y = 1;
    s->y = 2;
}
```

Handling: REJECT. The conversion is valid C, but it moves a loan up the place tree and creates two mutable views of `*s`.

### BC-EXPR-009 offsetof and container_of

Clause: 7.21p4

```c
struct S { int a; int b; } s;
int *MUT_BORROW pa = &s.a;
int *MUT_BORROW pb = &s.b;
struct S *MUT_BORROW whole = (struct S *)((char *)pb - offsetof(struct S, b));
```

Handling: REJECT pointer arithmetic whose result leaves the subobject it started in. This covers any `offsetof` value added to or subtracted from a pointer. ACCEPT `offsetof` in integer contexts such as size calculations.

### BC-EXPR-010 Integer to pointer

Clause: 6.3.2.3p5, 6.6p11, 6.10.4.1p7

```c
int *BORROW p = (int *)0x1000;
static int *BORROW q = (int *)0x1000;
void *tbl[] = {
#embed "data.bin"
};
```

Handling: REJECT `CK_IntegralToPointer` in explicit and implicit casts, from `_BitInt`, enum and bool sources, in function bodies and in static initializers. Exempt `CK_NullToPointer`.

### BC-EXPR-011 Null pointer constants

Clause: 6.3.2.3p3, 7.21.2p2

```c
int *BORROW a = 0;
int *BORROW b = nullptr;
nullptr_t z = nullptr;
int *BORROW c = z;
void *OWNER d = NULL;
```

Handling: ACCEPT null conversions with no allocation and no loan. Preserve the ordinary argument or source use when a null value is read from an object. A `nullptr_t` object has no loan and default or empty initialization produces `nullptr`. Its bytes still need protection: an invalid representation makes a later lvalue conversion undefined (7.21.2p3). Apply the pointer-bearing byte-write restrictions of BC-EXPR-007, BC-LIB-009 and BC-LIB-010 to `nullptr_t` storage. Do not treat its scalar type as permission for arbitrary byte input.

### BC-EXPR-012 Aggregate copy

Clause: 6.3.2.1p2, 6.5.3.3p4, 6.5.17.2p1, 6.7.11p14, J.2(51)

```c
struct S { int *OWNER p; int *BORROW q; int x; };
struct S a = { malloc(4), 0, 0 }, b;
b = a;
void sink(struct S s);
struct S dup(struct S s) { return s; }
```

Handling: TRACK every pointer-bearing subobject recursively, including array elements, nested records and anonymous members. An aggregate value read requires each such source subobject to be assigned. Apply role conversion to matching source and destination subobjects. OWNER and MUT_BORROW state moves, while BORROW loans copy. Preserve each subobject's loans, owner identity and reborrow dependencies separately.

Do not merge loans from distinct fields merely because the aggregate is copied. Uncertain indices, aliases and contract flows retain conservative joins. Overwriting a live destination owner leaks.

Copying into another aggregate uses destination field storage with its own identity. An embedded pointer to a source field retains that referent. It does not become a pointer to the corresponding destination field. If the source object ends, a later use of that embedded pointer rejects. OWNER pointer moves preserve the allocated referent's identity and remain subject to BC-RET-008's live-loan restriction.

Apply the rule to assignment, initialization, arguments, returns and value carriers. An exact self-assignment transfers no ownership and leaks nothing. It still requires every pointer-bearing source subobject to be assigned. Byte copies follow the whole-element and provably disjoint pointer-bearing range rules of BC-LIB-009. Flexible tails use BC-DECL-021. After the example's copy, `a.p` is moved and `b.p` owns its allocation.

### BC-EXPR-013 Initializer lists

Clause: 6.7.11p18 to p22

```c
struct S { int a; int *BORROW p; };
struct S mk(void) { int x = 0; struct S s = { 1, &x }; return s; }
int *BORROW tab[4] = { [2] = &g };
```

Handling: TRACK each element of the semantic form of an `InitListExpr` as a store to its field or index place. Resolve designators and brace elision. Treat array fillers and implicit members as null stores. `DesignatedInitUpdateExpr` needs the base and the updater. The example `mk` must be rejected.

### BC-EXPR-014 Designated initializer that is overridden

Clause: 6.7.11p20, footnote 170

```c
struct S { int *OWNER p; };
void f(void) { struct S s = { .p = malloc(4), .p = NULL }; }
```

Handling: REJECT an initializer list with a non-constant overridden initializer. The overridden expression may be omitted, so its allocation, move or drop cannot follow one fixed event path. Inspect the syntactic initializer as well as Clang's semantic form. A constant overridden initializer has no runtime effect and does not require this rejection.

### BC-EXPR-015 Address constants in static initializers

Clause: 6.6p11

```c
extern int g[4];
static int *BORROW q = &g[1];
static int *BORROW r = g + 2;
static void (*fp)(void) = f;
```

Handling: TRACK the value of an allowed initializer constant expression, including named and compound-literal constants supported in the selected edition. The expression must be or evaluate to an allowed 6.6 form. Unevaluated branches do not create runtime events. Decode the evaluated address operations, selected conditional arm, static subobject and constant offset. Preserve function designators as values under BC-CALL-004. Emit static initial values and loans once per object. The integer-to-pointer rejection in BC-EXPR-010 still applies even where C permits an implementation-defined address constant. Reject any form whose value or evaluation context the decoder cannot establish.

### BC-EXPR-016 Pointer subtraction and relational comparison

Clause: 6.5.7p10, 6.5.9

```c
ptrdiff_t d = q - p;
if (p < end) { }
```

Handling: ACCEPT as uses of both pointers. They consume nothing.

### BC-EXPR-017 Statement expressions

Clause: Clang extension

```c
int v = ({ int t = *p; t; });
```

Handling: REJECT, except for a narrowly recognized implementation `assert` wrapper under BC-LIB-023. That exception must decode the evaluated assertion operand and failure path. It does not permit arbitrary user statement expressions.

### BC-EXPR-018 Compound assignment on pointers

Clause: 6.5.17.3

```c
p += 2;
```

Handling: TRACK as a read and a write of `p` with the arithmetic rules of BC-OWN-003 and BC-LOAN-010.

### BC-EXPR-019 Field copy aliases that field

Clause: 6.5.3.4, 6.5.17.2

```c
struct S { int *BORROW q; int *OWNER o; struct In { int *BORROW r; } in; };
void f(struct S *MUT_BORROW s, struct S *MUT_BORROW t) {
    int *BORROW x = s->q;
    t->in = s->in;
}
```

Handling: TRACK. Copying one field aliases exactly that field, with the ordinary rules for its role. `x` receives the loans of `s->q` only. A struct-typed field such as `in` uses recursive field-by-field transfer within that subtree (BC-EXPR-012). Thus `t->in.r` receives the loans of `s->in.r` only. Copying `s->o` would be a move out of a place under a dereference (BC-OWN-009).

### BC-EXPR-020 Field loans and mixed roles

Clause: 6.5.17.2

```c
struct M { int *BORROW q; int *MUT_BORROW m; };
void f(void) {
    int x = 0, y = 0;
    struct M a = { &x, &y };
    struct M b = a;
    *b.m = 1;
}
```

Handling: ACCEPT. Copy the shared loans of `a.q` into `b.q` and move the mutable state of `a.m` into `b.m`. The source `a.m` becomes unavailable. The write through `b.m` has exclusive permission on `y`. The shared loan on `x` remains confined to the corresponding shared field. Keep per-field state even when fields have the same role. Conservative joins remain necessary where indices, aliases or contract flows cannot distinguish targets (BC-OWN-011, BC-LOAN-028).

### BC-EXPR-021 Source after a struct copy

Clause: 6.5.17.2, 6.3.2.1p2

```c
struct S { int *OWNER p; int *BORROW q; int n; };
void f(struct S a) {
    struct S b = a;
    int k = a.n;
    int *BORROW r = a.q;
    free(a.p);
    free(b.p);
}
```

Handling: TRACK. The copy moves `a.p` and leaves `a` partly moved. ACCEPT the reads of `a.n` and `a.q`, because non-owner fields stay valid. REJECT `free(a.p)` with `err_use_after_move`. A new store to `a.p` makes it valid again.

### BC-EXPR-022 Stores after a struct copy

Clause: 6.5.17.1p3

```c
struct P { int *BORROW a; int *BORROW b; };
int g;
void f(void) {
    struct P s;
    { int x = 0; struct P t = { &x, &g }; s = t; s.a = &g; }
    int v = *s.a;
    int w = *s.b;
}
```

Handling: ACCEPT. The copy transfers `t.a` into `s.a` and `t.b` into `s.b`, with separate loan sets. The strong store `s.a = &g` replaces its loan on `x`. Both later reads use loans on `g`. Neither destination field retains a loan on `x` at those reads.

### BC-EXPR-023 Struct values through temporaries and calls

Clause: 6.5.3.3p4, 6.8.7.5p3

```c
struct P { int *BORROW a; int *BORROW b; };
struct P pass(struct P p LIFETIME_BOUND(return)) { return p; }
void f(void) {
    struct P r;
    { int x = 0; r = pass((struct P){ &g, &x }); }
    int v = *r.a;
}
```

Handling: ACCEPT the example when callers use the checked body's inferred field mapping. `pass` transfers `p.a` to the result's `a` and `p.b` to its `b`. Thus `r.a` carries the loan on `g`, and `r.b` carries the loan on `x`. The later read of `r.a` is valid. Reading `r.b` after `x` ends would be rejected. A caller with only a broader contract must conservatively join every field flow that contract permits.

Aggregate `?:` and comma values must transfer each pointer-bearing subobject from the evaluated source. OWNER and MUT_BORROW state moves, while BORROW loans copy to corresponding fields. A call result or other discarded aggregate carrying owners needs the same leak check as an owner pointer result. A value carrier can hold those obligations without claiming that every struct rvalue has a C temporary lifetime. Where 6.2.4p8 supplies a language temporary, BC-LIFE-010 ends it at the full-expression boundary.

## 7. Control flow

### BC-FLOW-001 Noreturn function that returns

Clause: 6.7.13.7p4, J.2(68)

```c
[[noreturn]] void die(void) { }
void f(void) { int *OWNER p = malloc(4); free(p); die(); *p = 1; }
```

Handling: TRACK normal returns and reachable fallthrough separately from proven non-returning path ends. Reject a noreturn definition that can return normally or reach its closing brace. A synthetic CFG successor used to represent a noreturn call is not a normal return. Classify it explicitly and test the target Clang CFG. Do not delete a genuine path because a declaration claims noreturn. Check every available body and trust a bodiless noreturn assertion only under BC-TOOL-011.

### BC-FLOW-002 Noreturn prototype

Clause: 6.7.13.7, 7.13.2.1p1

```c
[[noreturn]] void fatal(const char *BORROW msg);
```

Handling: ACCEPT the noreturn attribute on a function without a body when the function has a contract under BC-TOOL-011, a summary or a fully annotated declaration. It is trusted like the rest of the contract. Emit `fn_noreturn` for declarations as well as definitions.

### BC-FLOW-003 unreachable

Clause: 7.21p4, J.2(147)

```c
int f(int c) { switch (c) { case 0: return 0; } unreachable(); }
```

Handling: ASSUME that execution never reaches an explicit `unreachable()` or `__builtin_unreachable()` assertion. Support these assertions without requiring a reachability proof. Their conditions can depend on values outside the analysis. Model the assertion as a path end while preserving all checks before it. The temporal guarantee requires that assertion to hold, including where the compiler uses it to optimize surrounding code. This is an explicit trust escape rather than a proof of reachability. Record its use with the other assumptions under BC-TOOL-013.

### BC-FLOW-004 Loops made with goto and irreducible control flow

Clause: 6.8.6.1p3

```c
L: { int x = 0; p = &x; }
if (c) goto L;
switch (n % 2) { case 0: do { *d++ = *s++;
    case 1: *d++ = *s++; } while (--n > 0); }
```

Handling: TRACK on `cfg_edge` alone. The rules must be correct on irreducible graphs and must not depend on `loop_back_edge`.

### BC-FLOW-005 Computed goto

Clause: Clang extension

```c
void *t = &&L;
goto *t;
L: ;
```

Handling: REJECT `AddrLabelExpr` and `IndirectGotoStmt`.

### BC-FLOW-006 Inline assembly

Clause: J.5.11

```c
__asm__("" : : "r"(p) : "memory");
```

Handling: REJECT.

### BC-FLOW-007 setjmp, longjmp and returns-twice functions

Clause: 7.13.1.1p3, 7.13.2.1p4, J.2(125)

```c
jmp_buf jb;
void f(void) {
    int *OWNER p = malloc(4);
    if (setjmp(jb) == 0) { free(p); longjmp(jb, 1); }
    else { *p = 1; }
}
```

Handling: REJECT every function with `ReturnsTwiceAttr`, every builtin in the setjmp and longjmp family (`__builtin_setjmp`, `__builtin_longjmp`), and every function whose contract has the `CONTEXT_SWITCH` property. The built-in summaries give that property to `setjmp`, `_setjmp`, `sigsetjmp`, `__sigsetjmp`, `longjmp`, `_longjmp`, `siglongjmp`, `getcontext`, `setcontext` and `swapcontext`. Match the resolved callee after macro expansion, because `sigsetjmp` expands to `__sigsetjmp` in glibc. Also REJECT objects of type `jmp_buf`, `sigjmp_buf` and `ucontext_t`. No summary can drop the property.

### BC-FLOW-008 Program termination

Clause: 5.1.2.3.4p1, footnote 7, 7.24.4

```c
void f(void) { int *OWNER p = malloc(4); if (!p) exit(1); free(p); }
```

Handling: TRACK termination as a path end after all required effects. Leaks at program termination are allowed. Pointer validity and retained-buffer checks still apply. `exit` flushes and closes open streams while its callers' automatic objects remain live. Returning from the initial call to `main` ends `main`'s automatic lifetimes before the implicit exit work (5.1.2.3.4 footnote 7). This difference matters once `setvbuf` and `setbuf` retention is modelled (BC-LIB-016). Add implicit uses of live streams and their retained buffers at that work. Conservatively include possible flush uses for `abort`, `_Exit` and `quick_exit`, whose library behavior can include implementation-defined flushing. Do not add uses of unrelated hidden state such as `strtok` solely because execution ends. Reject calls to `main` and uses of its address so a return from it has one termination meaning. Classify synthetic CFG exit edges separately under BC-FLOW-001.

### BC-FLOW-009 Nested functions and blocks

Clause: Clang and GNU extensions

```c
void f(void) { int g(int x) { return x; } }
void (^b)(void) = ^{ };
```

Handling: REJECT.

### BC-FLOW-010 cleanup attribute

Clause: Clang extension

```c
void f(void) { int *OWNER p __attribute__((cleanup(drop))) = malloc(4); }
```

Handling: REJECT through BC-DECL-024. It adds hidden calls at scope exit.

### BC-FLOW-011 Two points per CFG element

Clause: 5.1.2.4p3, 6.5.17.1p3

```c
void f(int *OWNER p, int *OWNER q) {
    int *BORROW b = q;
    free(p);
    int *OWNER t = realloc(q, 16);
    if (!t) { free(q); return; }
    q = t;
    int v = *b;
    free(q);
}
void g(int *BORROW *MUT_BORROW pp) { (*pp)++; }
```

Handling: TRACK each ordered evaluation event with Start and Mid points. Start records uses and Mid records the operation's effects after those uses. Give separate ordered events to successive declarators within one declaration (6.8.1p3). Preserve empty-block, label and branch edges even when no ordinary statement event exists. An AST-node identity and its evaluation context prevent duplicate events when CFG and type traversal meet. Assignment stores occur after operand evaluation. Calls can need separate argument, callee-entry, callee-exit and result events for conditional summaries. Two points are the common event unit. Calls and other compound expressions can need more events. Test `setAllAlwaysAdd()` and target CFG shapes before relying on them.

- `free(p)` uses `p` at Start and invalidates loans on `*p` at Mid, so the call does not conflict with its own use.
- `realloc(q, 16)` is rejected under BC-LIB-006's consuming policy. The null test in the example does not change that restriction. A supported custom consuming replacement checks the input use before its effects and makes old-allocation aliases unusable afterward. Event timing alone cannot establish that every allocation obligation was discharged.
- `(*pp)++` reads `*pp` at Start and writes it at Mid.

Lifetime-end elements and scope ends have only effects, at their Mid point.

## 8. Calls and entry points

### BC-CALL-001 Direct call to a function in the translation unit

Clause: 6.5.3.3

```c
void take(int *OWNER p) { free(p); }
void f(void) { int *OWNER p = malloc(4); take(p); *p = 1; }
```

Handling: TRACK the callee contract from its resolved roles, declared or inferred (BC-CALL-015). The example moves `p` into `take` and must be rejected for the later use. Check every argument against its parameter role in every call, prototyped or not. An OWNER parameter needs an owner value or null (BC-OWN-001). A BORROW parameter issues a shared loan on an owner argument or copies a borrow. A MUT_BORROW parameter needs an argument that can be borrowed mutably, and a BORROW argument cannot supply it. REJECT every other combination. The role macros do not change C type compatibility, so Clang reports none of these mismatches.

```c
void drop(int *OWNER p) { free(p); }
void f(void) { int x = 0; int *BORROW b = &x; drop(b); int v = *b; }
```

The call `drop(b)` must be rejected.

Ordinary calls and returns require fully initialized, usable pointer-bearing state in the exposed object. Null is valid where the contract permits it. Reject passing or returning a partially initialized or partially moved object, including through a pointer. A borrowed input must regain valid state before re-exposure. Intermediate partial state remains local to a checked body.

General partial-initialization and partial-destruction contracts are outside the initial model. Fresh allocation results, simple output slots and final raw storage release use narrow primitive rules under BC-LIFE-020, BC-RET-014, BC-RET-015 and BC-LIB-005. Scalar initialization remains outside scope.

### BC-CALL-002 Call to a function without a body or summary

Clause: 6.7.7.4p5, 6.9.1p5

```c
void ext(int *BORROW p);
void f(void) { int x = 0; ext(&x); }
```

Handling: REJECT at the call site with `err_unbodied_fn` when the callee has no body in the checked translation units and no contract under BC-TOOL-011. A summary is a contract, and so is a declaration outside the system headers that resolves a role on every pointer level. The example is accepted, because `ext` has such a declaration. A call to `void ext2(int *p);` would be rejected. Derive the error from the call, because a prototype that is never called must not produce an error. This also removes the errors for every prototype in an included header.

### BC-CALL-003 Indirect call

Clause: 6.5.3.3p1

```c
void (*fp)(int *OWNER) = take;
fp(p);
```

Handling: REJECT every call through a function pointer in checked code, even when its type carries roles. Parameter roles alone do not establish lifetime flows, effects, retention, output guarantees or execution properties. Storing an address remains allowed under BC-CALL-004. Callback invocation through a summary is also deferred. Revisit complete callable function-pointer contracts and compatibility checks as described in the plan's deferred callback section.

### BC-CALL-004 Function address as a value

Clause: 6.3.2.1p4, J.2(25)

```c
static int cmp(const void *BORROW a, const void *BORROW b);
qsort(v, n, sizeof *v, cmp);
void (*fp)(void) = f;
```

Handling: ACCEPT storing or copying a function address as an inert value while BC-CALL-003 rejects indirect calls. Reject a call that invokes or retains a function-pointer argument in the initial model. Apply this restriction recursively through aggregate and variadic arguments. A checked direct callee may receive an inert address if its body satisfies the same restrictions. A bodiless callee needs a complete contract establishing no invocation or retention. Unknown callback behavior rejects. Keep `qsort` and other callback-invoking APIs deferred even when the callback is a direct function designator. A future callable function-pointer contract must specify parameter and result roles, lifetime flows, global effects, retention, output guarantees, noreturn and execution properties. Enforce that contract at assignments and conversions.

### BC-CALL-005 Casts between function types

Clause: 6.3.2.3p8, J.5.8

```c
void (*fp)(int *OWNER) = (void (*)(int *OWNER))borrow_only;
void *v = (void *)f;
```

Handling: REJECT explicit or implicit conversions that change a function pointer's C type, and conversions between function and object pointers. A compatible function-address assignment does not authorize invocation or retention. Apply BC-CALL-003 and BC-CALL-004 to every use. Callable function-pointer contract compatibility remains deferred.

### BC-CALL-006 Variadic function definitions

Clause: 7.16

```c
int *OWNER take(int n, ...) {
    va_list ap;
    va_start(ap, n);
    int *OWNER p = va_arg(ap, int *);
    va_end(ap);
    return p;
}
```

Handling: REJECT a variadic function with a body, `VAArgExpr`, and the builtins `__builtin_va_start`, `__builtin_va_copy`, `__builtin_va_end` and `__builtin_va_arg_pack`. Also REJECT objects and parameters of type `va_list`.

### BC-CALL-007 Pointer arguments in the variadic part of a call

Clause: 7.16p3

```c
extern int register_all(int n, ...);
register_all(1, p);
free(p);
```

Handling: REJECT a pointer argument, or an argument that contains a pointer, in the variadic part unless a summary covers that exact converted argument position. Use types after default argument promotions and array or function decay. A fixed-shape clause gives the required count, type, role, retention and effects per position. A format-driven call needs the per-call mapping in BC-CALL-008. A generic permission for all variadic pointers is insufficient. Unsupported `va_list` and `v*` paths remain rejected under BC-CALL-006.

### BC-CALL-008 printf and scanf families

Clause: 7.23.6.1p8, 7.23.6.2p12, J.2(170), J.2(173)

```c
printf("%n", &x);
scanf("%d", b);
sscanf(buf, "%p", &q);
```

Handling: REJECT until a family summary and literal-format parser exist. Parse the decoded literal after escape handling and concatenation (6.4.5p5 and p6). Emit descriptive conversion and argument-position facts. Datalog checks actual argument count, promoted types and roles in both directions. A pointer at a scalar conversion is invalid too. In printf, star width and precision consume preceding `int` arguments. In scanf, assignment-suppression star consumes no pointer argument. Model length modifiers and scansets explicitly. Reject unknown conversions, modifiers, positional forms, extensions and non-literal formats. Reject every printf `%n` form and every scanf `%p` form, including decoded and length-modified spellings. Output strings are shared reads. Scanf destinations need mutable access and cannot overwrite pointer-bearing storage under BC-LIB-020. Apply the same parser contract to wide or Annex K families when supported. Keep `v*` calls rejected until `va_list` provenance exists.

### BC-CALL-009 Signal handlers

Clause: 5.1.2.4p5, 7.14.1.1

```c
int *OWNER g;
void h(int s) { free(g); }
int main(void) { g = malloc(4); signal(SIGINT, h); *g = 1; free(g); return 0; }
```

Handling: REJECT every call to a function whose contract has the `ASYNC` property: it registers a handler that runs at an unknown point. Name lists cannot be complete (`bsd_signal`, `sysv_signal`, `sigvec` and others), so the property sits on the summary of the resolved callee, after macro expansion. The built-in summaries give `ASYNC` to `signal`, `sigaction`, `sigset` and the other registration functions, and no summary can drop it. Also REJECT `__attribute__((interrupt))`. ACCEPT `raise` as an ordinary call that may return. Without a registered handler, it reaches only the default or ignored disposition, which runs no user code.

### BC-CALL-010 Exit handlers

Clause: 5.1.2.3.4p1, 7.24.4.4

```c
int *OWNER g;
void bye(void) { free(g); }
int main(void) { g = malloc(4); atexit(bye); free(g); return 0; }
```

Handling: REJECT every call to a function whose contract has the `EXIT_TIME` property: it registers code that runs after `main` returns, outside every call path that bchk sees. The built-in summaries give `EXIT_TIME` to `atexit`, `at_quick_exit` and `on_exit`. The property sits on the resolved callee, and no summary can drop it.

### BC-CALL-011 Constructors and destructors

Clause: 5.1.2.1p1, 6.7.1p10

```c
__attribute__((constructor)) void init(void) { free(g); }
__attribute__((destructor)) static void fin(void);
```

Handling: REJECT through BC-DECL-024, including `init_priority` and section-based init arrays.

### BC-CALL-012 Threads

Clause: 5.1.2.5p1, 7.28

```c
int worker(void *arg) { return *(int *)arg; }
int main(void) { thrd_t t; int local = 1; thrd_create(&t, worker, &local); return 0; }
```

Handling: REJECT every call to a function whose contract has the `CONCURRENT` property: it starts code that may run at the same time as the caller. The built-in summaries give `CONCURRENT` to all of `<threads.h>` (C11 and later) and to `pthread_create` and its family, and no summary can drop it. They cover these names: `thrd_*`, `mtx_*`, `cnd_*`, `tss_*` and `call_once`, and the types `thrd_t`, `mtx_t`, `cnd_t`, `tss_t` and `once_flag`. Also REJECT `pthread_create` and the rest of its family. The ban must hold even if a user writes a summary.

### BC-CALL-013 Calls to unprototyped functions

Clause: C17 6.5.2.2p6 and 6.7.6.3p14, Annex M.2 (C23 removal)

```c
int g();
void h(int *OWNER p) { g(p); }
int g(int *OWNER q) { free(q); return 0; }
void k(int *OWNER p) { other(p); }
int other();
```

Handling: TRACK in C17 and earlier. A call through a declaration without a prototype takes its contract from the declaration in the same redeclaration chain that has parameter information: a prototype or a definition, wherever it is in the translation unit. In `h`, the definition of `g` gives the parameter an OWNER role, so the call moves `p`. REJECT the call in `k`, because no declaration of `other` gives parameter information. Also REJECT a call whose argument count, roles or promoted C types do not match the effective declaration or definition. Preserve no-prototype call form separately from the function's normalized type. Apply the selected edition's default-promotion and compatibility rules, including their narrow exceptions. A later declaration cannot repair an incompatible call ABI. Pointers do not undergo default argument promotion, but their types still need compatibility.

### BC-CALL-014 K&R definitions

Clause: C17 6.9.1p6, Annex M.2 (C23 removal)

```c
int g(q, n) int *OWNER q; int n; { free(q); return n; }
int h(r) int *r; { return *r; }
```

Handling: TRACK `g` in C17 and earlier. The roles come from the parameter declarations in the declaration list, and the role rules apply to them as to prototype parameters. REJECT `h`, because its pointer parameter has no role (BC-DECL-001). A K&R definition does not supply a prototype for later calls, so callers use BC-CALL-013. The existing `knr_promoted` fact stays as information. Promoted parameters are never pointers.

### BC-CALL-015 Inferred contracts

Clause: 6.9.1

```c
int counter;
struct Vec { int *BORROW items[8]; size_t n; };
void push(struct Vec *MUT_BORROW v, int *BORROW item) { v->items[v->n++] = item; counter++; }
void f(struct Vec *MUT_BORROW v) { { int x = 0; push(v, &x); } int y = *v->items[0]; }
```

Handling: TRACK. For every function whose body bchk sees, infer its `LIFETIME_BOUND` flows and its `GLOBALS` effects from the body, with a fixpoint over the call graph. Callers use the inferred contract. `push` gets `item LIFETIME_BOUND(v)` and `writes(counter)`, so `f` must be rejected. Roles are not inferred: every pointer level still needs a role, and the outermost one is written (BC-DECL-005). Declared annotations stay optional on definitions. When present, they must cover the inferred contract (BC-LOAN-020, BC-GLOB-008). A function that other translation units call needs its contract on the declaration they see, and BC-TOOL-008 compares that declaration with the inferred contract. Bodiless functions keep their trusted contracts (BC-TOOL-011).

## 9. Return values and out-parameters

These entries cover the role of a function result, both at the `return` statement in the callee and where the caller uses the value. Out-parameters are pointer-to-pointer parameters that a callee writes to return a value. They need a role per pointer level (BC-DECL-005).

### BC-RET-001 Owner result at the call site

Clause: 6.5.3.3, 6.8.7.5

```c
int *OWNER make(void) { return malloc(4); }
void f(void) { int *OWNER p = make(); free(p); }
void g(void) { make(); }
```

Handling: TRACK an OWNER result as a transfer of ownership to the caller. The caller must move the result into an owner place, pass it to a parameter that takes ownership, or drop it. `f` is safe. `g` leaks through BC-OWN-012.

### BC-RET-002 Returning an owner moves it

Clause: 6.8.7.5

```c
int *OWNER pass(int *OWNER p) { return p; }
int *OWNER bad(int *OWNER p) { free(p); return p; }
int *OWNER twice(void) { int *OWNER a = malloc(4); int *OWNER b = a; return a; }
```

Handling: TRACK `return p` as a move out of `p`, with no leak at function exit. ACCEPT `pass`. REJECT `bad` as a use after free and `twice` as a use after move.

### BC-RET-003 Owner result from a non-owner source

Clause: 6.8.7.5, 6.5.17.1

```c
int *OWNER f(int *BORROW b) { return b; }
int *OWNER g(void) { static int s; return &s; }
int *OWNER h(int *OWNER p) { return p + 1; }
```

Handling: REJECT. An OWNER result follows the source rules of BC-OWN-001: an allocation result, a move from an owner, or null. A borrow, an address of a non-allocated object and arithmetic on an owner are all invalid sources.

### BC-RET-004 Owner result bound to a borrow

Clause: 6.5.3.3, 6.5.17.1

```c
int *OWNER make(void);
void f(void) { int *BORROW b = make(); int v = *b; }
```

Handling: REJECT. The result is a temporary owner, and the borrow keeps no owner alive. The object leaks at the end of the full expression, and `b` then borrows an object that nobody owns.

### BC-RET-005 Borrow result and its bound

Clause: 6.8.7.5, 6.2.4p2

```c
const char *BORROW name(void) { return "fixed"; }
int *BORROW glob(void) { return &g; }
int *BORROW first(int *BORROW a LIFETIME_BOUND(return), int *BORROW b) { return b; }
```

Handling: ACCEPT a BORROW or MUT_BORROW result that points to a static object. A result that points to an argument's object must come from a parameter with a `return` bound, declared or inferred (BC-LOAN-014, BC-LOAN-016, BC-CALL-015). REJECT `first`, because it returns a loan from `b`, which has no `return` bound.

### BC-RET-006 Mutable borrow result at the call site

Clause: 6.5.3.3

```c
int *MUT_BORROW at(int *MUT_BORROW a LIFETIME_BOUND(return), size_t i);
void f(int *MUT_BORROW arr) {
    int *MUT_BORROW p = at(arr, 0);
    arr[1] = 1;
    *p = 2;
}
```

Handling: REJECT. A MUT_BORROW result reborrows its bound argument mutably. While the result is live, the caller cannot use the argument. A BORROW result keeps a shared loan, so the caller can still read the argument but cannot write it.

### BC-RET-007 Returning part of a borrowed object

Clause: 6.5.3.4, 6.8.7.5

```c
struct S { int x; int *BORROW p; };
int *BORROW fx(struct S *BORROW s LIFETIME_BOUND(return)) { return &s->x; }
int *BORROW fp(struct S *BORROW s LIFETIME_BOUND(return)) { return s->p; }
```

Handling: TRACK `fx` as a loan on the field storage `s->x`. TRACK `fp` as a copy of the borrow value stored in `s->p`, including that value's referent dependencies. Borrowing an aggregate does not imply that its field referents live as long as its storage.

At the call boundary, validate reachable initialized borrow fields for the access and escape interval required by the contract. Propagate their actual dependencies to results and retained targets. Extend this validation through nested aggregates and pointer levels with a finite conservative closure. Uninitialized fields remain subject to definite assignment and require an explicit output contract when initialization is intended. Reject calls whose field dependencies cannot be established. A move of an OWNER field out of `*s` follows BC-OWN-009.

### BC-RET-008 Moving an owner while it is borrowed

Clause: 6.8.7.5, 6.2.4p2

```c
int *OWNER f(int *BORROW *MUT_BORROW out) {
    int *OWNER p = malloc(4);
    *out = p;
    return p;
}
```

Handling: REJECT with `err_borrow_moved`. A return, an assignment or an argument that moves an owner must not happen while a loan on its object can still be used through another place.

### BC-RET-009 Null owner result

Clause: 6.8.7.5, 7.24.3.3

```c
int *OWNER f(int c) { if (c) return malloc(4); return NULL; }
void g(int c) { int *OWNER p = f(c); free(p); }
```

Handling: ACCEPT. An OWNER result may be null, and `free(NULL)` is valid.

### BC-RET-010 Return role on redeclarations

Clause: 6.2.7p2

```c
int *OWNER make(void);
int *BORROW make(void) { static int s; return &s; }
```

Handling: REJECT with `err_contract_mismatch` when two declarations of a function give different return roles. This extends BC-DECL-009 to results.

### BC-RET-011 Where the return role is written

Clause: 6.7.7.4, 6.7.13

```c
OWNER char *a(void);
char *OWNER b(void);
char **c(void);
char *BORROW *OWNER d(void);
char **OWNER e(void);
```

Handling: TRACK the return role from the return type, with inheritance across levels (BC-DECL-003, BC-DECL-031). ACCEPT `b`, `d` and `e`. `e` returns an owned array of owned strings. REJECT `a`, because the role sits on `char`, and REJECT `c`, because its outermost level has no role. A function pointer result needs no data role (BC-DECL-004).

### BC-RET-012 Struct result with pointer fields

Clause: 6.8.7.5p3, 6.7.11p14

```c
struct S { int *BORROW p; int *OWNER o; };
struct S mk(void) { int x = 0; struct S s = { &x, malloc(4) }; return s; }
```

Handling: TRACK a returned struct by recursive field-by-field transfer (BC-EXPR-012). Each BORROW field retains its own loans, and each loan needs a static or lifetime-bound source. `mk` must be rejected because its `p` field borrows local `x`. OWNER and MUT_BORROW fields move to the caller one by one. Preserve each owner's identity and destruction obligation.

### BC-RET-013 void pointer owner result

Clause: 6.3.2.3p1, 7.24.3

```c
void *OWNER make(size_t n);
void f(void) { struct T *OWNER t = make(sizeof *t); free(t); }
```

Handling: TRACK a first typed view only when a trusted allocation summary or complete result contract supplies the required fresh-storage state. A `void *OWNER` result alone does not prove freshness or absence of nested owners. If its original type or object state is unknown, use BC-DECL-020's incomplete-type rule and reject unsafe reinterpretation or release. A retained typed object can round-trip only to its original type under BC-EXPR-006. This prevents a generic owner result from bypassing field initialization or destruction obligations.

### BC-RET-014 Owner out-parameter

Clause: 6.5.3.3, 6.5.17.2

```c
void make(int *OWNER *MUT_BORROW out) { *out = malloc(4); }
void f(void) { int *OWNER p = NULL; make(&p); free(p); }
void g(void) { int *OWNER p = malloc(4); make(&p); free(p); }
```

Handling: TRACK `make` as an output-only operation. It stores an owner into the caller's exact slot without reading the incoming pointer value. Require no live owner obligation in that slot on entry. A null, moved or uninitialized slot is empty for this purpose.

The output exception permits a moved or uninitialized slot only when the callee establishes valid state before any read and on every normal return. ACCEPT `f`. REJECT `g`, because `make` overwrites the live owner in `p`.

The type `int *OWNER *MUT_BORROW` alone does not establish output-only behavior. A checked in/out operation may read a valid incoming owner, move or destroy it, and restore the slot before returning access. Infer its input requirements from the body or use a complete external contract. Apply the restoration rule of BC-OWN-009 and unconditional output guarantees of BC-RET-015.

### BC-RET-015 Out-parameter not written on every path

Clause: 6.5.3.3, 6.2.4p6

```c
void maybe(int *OWNER *MUT_BORROW out, int c) { if (c) *out = malloc(4); }
void f(int c) { int *OWNER p; maybe(&p, c); free(p); }
```

Handling: TRACK whether a callee initializes each out-parameter on every normal return. Only an unconditional guarantee establishes definite initialization. For a possible write, join the incoming state with every permitted written state, including their loans and ownership obligations. Preserve possible uninitialized or moved state. A status-code test does not refine output initialization in the initial model. `f` passes an uninitialized `p` and must be rejected through BC-LIFE-012. With `int *OWNER p = NULL;` it is safe when every permitted write supplies a valid owner or null. Reject an external contract whose output alternatives cannot be represented safely.

### BC-RET-016 Taking an owner out of an out-parameter

Clause: 6.5.3.4p4

```c
int *OWNER take(int *OWNER *MUT_BORROW slot) { return *slot; }
```

Handling: REJECT through BC-OWN-009. The return moves the owner from `*slot`, so the caller-visible slot remains moved when access resumes. The pointer bytes that remain in `*slot` do not make a second owner. A checked swap or replace can move the old owner into a local, restore `*slot` to a valid owner or null, and return the local. Apply the full-state rule for call and return boundaries (BC-CALL-001). No general partial-state contract is supported.

### BC-RET-017 Borrow out-parameter

Clause: 6.5.3.3, 6.2.4p2

```c
void pick(int *BORROW *MUT_BORROW out, int *BORROW a LIFETIME_BOUND(out)) { *out = a; }
void nobound(int *BORROW *MUT_BORROW out, int *BORROW a) { *out = a; }
void local(int *BORROW *MUT_BORROW out) { int x = 0; *out = &x; }
void stat(int *BORROW *MUT_BORROW out) { static int s; *out = &s; }
void caller(void) { int *BORROW r; { int x = 0; pick(&r, &x); } int v = *r; }
```

Handling: ACCEPT `pick`, `nobound` and `stat`. `nobound` gets the inferred bound `a LIFETIME_BOUND(out)` (BC-CALL-015). REJECT `local` through BC-LIFE-004. At the call site, the loan on `x` flows into `r` through the bound, so `caller` uses `r` after `x` ends and must be rejected (BC-LOAN-014).

### BC-RET-018 Two out-parameters for the same place

Clause: 6.5.3.3, J.2(43)

```c
void two(int *OWNER *MUT_BORROW a, int *OWNER *MUT_BORROW b);
void f(void) { int *OWNER p = NULL; two(&p, &p); }
```

Handling: REJECT through BC-LOAN-011. Two mutable borrows of `p` are live in one call.

## 10. Global effects

A function declares how it touches objects with static storage duration through a function-level `GLOBALS(...)` annotation. Each item names a global and an effect:

| Effect | Meaning at the call site |
|---|---|
| `reads(g)` | A shared loan on `g` for the duration of the call. |
| `writes(g)` | A mutable loan on `g` for the duration of the call. |
| `drops(g)` | The call may free or replace an owner stored in `g`. Every caller loan on the old pointee is invalidated. |
| `returns(g)` | The result is a loan on `g` or on its pointee. |

A store of an argument into a global is a lifetime bound with a global target, `LIFETIME_BOUND(g)`, and is not a `GLOBALS` item. A function with a body has its effects inferred from the body when it declares no `GLOBALS` (BC-CALL-015). A bodiless function without `GLOBALS` has no global effects (BC-GLOB-017). Many examples in this section omit `GLOBALS` on definitions for that reason. The macro emits a `bc_globals` annotation, and the extractor emits one fact per item, for example `fn_global_effect(fn, kind, place)`.

An item can name a whole global or a path into it:

```
path := global { "." member | "->" member | "[" constant "]" | "[*]" }
```

The extractor resolves each path to a place in the place model. Effects then conflict by place-tree overlap. Two paths overlap when one is a prefix of the other or when both reach the same element. `[*]` is `Array[...]` and overlaps every index. BC-GLOB-019 to BC-GLOB-032 cover member paths.

### BC-GLOB-001 Read effect against a caller's mutable borrow

Clause: 6.5.3.3, 6.2.4

```c
int counter;
GLOBALS(reads(counter)) int peek(void) { return counter; }
void f(void) { int *MUT_BORROW p = &counter; *p = 1; int v = peek(); *p = 2; }
```

Handling: REJECT with `err_mut_conflict`. The call takes a shared loan on `counter` while the mutable loan in `p` is still live. Plain integer globals need effects too, because borrow exclusivity covers every object.

### BC-GLOB-002 Write effect against a caller's borrow

Clause: 6.5.3.3, 6.2.4

```c
int counter;
GLOBALS(writes(counter)) void bump(void) { counter++; }
void f(void) { const int *BORROW r = &counter; bump(); int v = *r; }
void g(void) { const int *BORROW r = &counter; int v = *r; bump(); }
```

Handling: REJECT `f` and ACCEPT `g`. A write effect conflicts with any caller loan on `counter` that is live after the call. `f` and `g` declare no `GLOBALS`, so their effects are inferred from their bodies (BC-CALL-015), including `writes(counter)` through `bump`.

### BC-GLOB-003 Drop effect invalidates loans on the old pointee

Clause: 6.2.4p2, 7.24.3.3

```c
int *OWNER g_buf;
GLOBALS(drops(g_buf)) void reset(void) { free(g_buf); g_buf = malloc(16); }
void f(void) { int *BORROW b = g_buf; reset(); int v = *b; }
```

Handling: REJECT with `err_freed_borrow`. After the call, `g_buf` may hold a new object, and every loan on the old one is invalid.

### BC-GLOB-004 Returned global loan and later invalidation

Clause: 6.8.7.5, 6.2.4p2

```c
int *OWNER g_buf;
GLOBALS(returns(g_buf)) int *BORROW cur(void) { return g_buf; }
GLOBALS(drops(g_buf)) void reset(void);
void f(void) { int *BORROW b = cur(); reset(); int v = *b; }
void g(void) { int *BORROW b = cur(); int v = *b; reset(); }
```

Handling: REJECT `f` and ACCEPT `g`. A `returns(g)` result is invalidated by a later `writes(g)` or `drops(g)` call, and by a direct write to `g` in the caller.

### BC-GLOB-005 Overlapping returned loans

Clause: 6.8.7.5, 6.2.4

```c
int g_val;
GLOBALS(returns(g_val)) int *MUT_BORROW slot(void) { return &g_val; }
void f(void) { int *MUT_BORROW a = slot(); int *MUT_BORROW b = slot(); *a = 1; *b = 2; }
```

Handling: REJECT with `err_mut_conflict`. Two MUT_BORROW results on the same global are live together. Two BORROW results may overlap.

### BC-GLOB-006 Argument stored into a global

Clause: 6.2.4p3, 6.5.17.2

```c
int *BORROW g_last;
void cache(int *BORROW p LIFETIME_BOUND(g_last)) { g_last = p; }
int s;
void ok(void) { cache(&s); }
void bad(void) { int x = 0; cache(&x); }
void reset(void) { int x = 0; cache(&x); g_last = NULL; }
```

Handling: ACCEPT `ok` and `reset`, and REJECT `bad`. The loan on `x` flows into the origin of `g_last`, which is live at every function exit (BC-GLOB-033). In `bad`, the loan reaches the exit of `bad`, where `x` ends. In `reset`, the strong store `g_last = NULL` kills the loan first. A bounded store into a global also counts as `writes(g_last)`, so the function needs no separate `GLOBALS` item for it.

### BC-GLOB-007 Store into a global without a bound

Clause: 6.5.17.2, 6.2.4p2

```c
int *BORROW g_last;
void cache(int *BORROW p) { g_last = p; }
```

Handling: TRACK. The store gives `cache` the inferred contract `p LIFETIME_BOUND(g_last)` and `writes(g_last)` (BC-CALL-015), and callers are checked as in BC-GLOB-006. REJECT the store only when a declared contract of `cache` omits that bound.

### BC-GLOB-008 Effect used but not declared

Clause: 6.9.1

```c
int counter;
void bump(void) { counter++; }
GLOBALS(reads(counter)) void tick(void) { counter = 0; }
```

Handling: ACCEPT `bump` and REJECT `tick`. `bump` declares no `GLOBALS`, so its effects are inferred from its body: `writes(counter)` (BC-CALL-015). `tick` declares only a read but writes `counter`. When a function declares effects, on its definition or on any declaration, they must cover the inferred effects.

### BC-GLOB-009 Effect declared but not used

Clause: 6.9.1

```c
int counter;
GLOBALS(writes(counter)) int peek(void) { return counter; }
```

Handling: ACCEPT. A declared effect that is wider than the body needs is conservative. `writes(g)` covers `reads(g)`, and `drops(g)` covers `writes(g)`.

### BC-GLOB-010 Effects through callees and recursion

Clause: 6.5.3.3, 6.9.1

```c
int counter;
GLOBALS(writes(counter)) void bump(void) { counter++; }
void outer(void) { bump(); }
GLOBALS(writes(counter)) void rec(int n) { if (n) { counter++; rec(n - 1); } }
```

Handling: ACCEPT `outer` and `rec`. The effects of a callee count as effects of the caller, so the inferred contract of `outer` is `writes(counter)`. If `outer` declared `GLOBALS` without that effect, it would be rejected. Recursive and mutually recursive functions need a fixpoint over the call graph, which datalog provides.

### BC-GLOB-011 Effect on redeclarations

Clause: 6.2.7p2

```c
GLOBALS(reads(counter)) void bump(void);
GLOBALS(writes(counter)) void bump(void) { counter++; }
```

Handling: REJECT with `err_contract_mismatch` when two declarations of a function give different effects. Agreement across translation units follows BC-TOOL-008.

### BC-GLOB-012 Invalid effect items

Clause: 6.7.13

```c
int n;
GLOBALS(reads(missing)) void a(void);
GLOBALS(drops(n)) void b(void);
void c(int x) GLOBALS(reads(x));
```

Handling: REJECT the unrecognized global target in the example. Ordinary global effects must name static-storage objects, and `drops` requires an owner-bearing target. Pseudo-globals come only from an explicit summary namespace under BC-GLOB-016. A `returns(g)` item describes a borrow and cannot produce an OWNER result. Validate owner state transitions under BC-GLOB-035. Resolve names and paths through BC-DECL-038, including explicit body lookup for private static objects.

### BC-GLOB-013 Global owner state at function exit

Clause: 6.2.4p2, 7.24.3.3

```c
int *OWNER g_buf;
GLOBALS(drops(g_buf)) void leave_dangling(void) { free(g_buf); }
GLOBALS(drops(g_buf)) void reset(void) { free(g_buf); g_buf = NULL; }
```

Handling: TRACK valid owner or null state at function entry, normal exit and every call or callback that could observe the global. Reject `leave_dangling` and accept `reset`. A moved or dropped global can be temporarily empty only while no operation can observe it. An observing recursive call cannot rely on the caller restoring the owner later. A declared `drops(g)` covers possible invalidation but does not itself prove the required restoration. Check the body or trust its complete external postcondition under BC-TOOL-011.

### BC-GLOB-014 Static local returned by a function

Clause: 6.2.4p3

```c
GLOBALS(returns(buf)) char *BORROW fmt(int v) { static char buf[16]; buf[0] = (char)v; return buf; }
void f(void) { char *BORROW a = fmt(1); char *BORROW b = fmt(2); char c = a[0]; }
```

Handling: REJECT. A static local is a global that only its function can name. `returns(buf)` names it, and each call writes it, so the second call invalidates `a`. A function that keeps a static local private needs no effect for it.

### BC-GLOB-015 Argument that aliases an effect target

Clause: 6.5.3.3, J.2(43)

```c
int counter;
GLOBALS(writes(counter)) void add(int *BORROW p) { counter += *p; }
void f(void) { add(&counter); }
```

Handling: REJECT. The shared loan in the argument and the mutable loan of the effect are live together for the duration of the call.

### BC-GLOB-016 Globals the caller cannot name

Clause: 6.2.2p3

```c
GLOBALS(writes(@cache)) void cache_put(int v);
GLOBALS(returns(@cache)) const int *BORROW cache_get(void);
```

Handling: TRACK an opaque group name for state that the caller's translation unit cannot name, such as a `static` global in another file or hidden library storage. Calls that share a group name conflict and invalidate each other like a real global. The definition's translation unit maps the group to its real globals and checks the body against them. The `@` spelling is a placeholder.

### BC-GLOB-017 Bodiless functions and summaries

Clause: 6.7.7.4p5

```c
GLOBALS(writes(errno)) double my_sqrt(double x);
```

Handling: ASSUME through BC-TOOL-011. Effects on a prototype or a summary are trusted at call sites. A function without a body in the checked translation units and without `GLOBALS` is assumed to have no global effects, so the summary or prototype author must list them. Inference covers only functions whose bodies bchk sees (BC-CALL-015).

### BC-GLOB-018 Global owners at the end of the program

Clause: 5.1.2.3.4, 7.24.4.4

```c
int *OWNER g_buf;
int main(void) { g_buf = malloc(16); return 0; }
```

Handling: ACCEPT. Leaks at program exit are allowed (BC-FLOW-008), so a global owner that is live at the end of `main` is not a leak. `main` must declare its own effects like any other function.

### BC-GLOB-019 Disjoint member effects

Clause: 6.7.3.2

```c
struct State { int a; int b; } g_state;
GLOBALS(writes(g_state.a)) void set_a(int v) { g_state.a = v; }
void ok(void) { int *MUT_BORROW pb = &g_state.b; set_a(1); *pb = 2; }
void bad(void) { int *MUT_BORROW pa = &g_state.a; set_a(1); *pa = 2; }
```

Handling: ACCEPT `ok` and REJECT `bad`. The effect on `g_state.a` conflicts only with live loans that overlap `g_state.a`.

### BC-GLOB-020 Parent and child overlap

Clause: 6.7.3.2

```c
struct In { int x; int y; };
struct State { struct In a; int b; } g_state;
GLOBALS(writes(g_state.a)) void set_a(void);
GLOBALS(reads(g_state.a.x)) int get_ax(void);
void f(void) { struct State *BORROW w = &g_state; set_a(); int v = w->b; }
void g(void) { int *MUT_BORROW px = &g_state.a.x; int v = get_ax(); *px = 1; }
```

Handling: REJECT both. In `f`, a loan on the whole global overlaps the member effect. In `g`, a mutable loan on `g_state.a.x` overlaps the read of that path. A loan on `g_state.a.y` would not conflict with `get_ax`.

### BC-GLOB-021 Coverage of member effects in the body

Clause: 6.9.1

```c
struct In { int x; int y; };
struct State { struct In a; int b; } g_state;
GLOBALS(writes(g_state.a)) void ok(void) { g_state.a.x = 1; g_state.a.y = 2; }
GLOBALS(writes(g_state.a)) void other(void) { g_state.b = 1; }
GLOBALS(writes(g_state.a)) void whole(void) { g_state = (struct State){0}; }
```

Handling: ACCEPT `ok` and REJECT `other` and `whole`. A declared path covers accesses to itself and to every place below it. It does not cover its parent or its siblings.

### BC-GLOB-022 Whole-object operations

Clause: 6.5.17.2, 7.26.2.1

```c
struct State { int a; int b; } g_state;
GLOBALS(reads(g_state.a)) int copy(void) { struct State c = g_state; return c.a; }
GLOBALS(writes(g_state.a)) void wipe(void) { memset(&g_state, 0, sizeof g_state); }
void use(struct State *BORROW s);
GLOBALS(reads(g_state.a)) void pass(void) { use(&g_state); }
```

Handling: REJECT all three. A struct copy, a byte operation on `&g_state` and passing `&g_state` to a callee each touch every member. The function must declare the whole global, or every member that the operation touches.

### BC-GLOB-023 Array members

Clause: 6.5.3.2, 6.7.7.3

```c
struct State { int arr[8]; } g_state;
GLOBALS(writes(g_state.arr[3])) void set3(void) { g_state.arr[3] = 1; }
GLOBALS(writes(g_state.arr[3])) void seti(int i) { g_state.arr[i] = 1; }
GLOBALS(writes(g_state.arr[*])) void setany(int i) { g_state.arr[i] = 1; }
void f(void) { int *MUT_BORROW p = &g_state.arr[1]; set3(); setany(0); *p = 2; }
```

Handling: ACCEPT `set3` and `setany`. REJECT `seti`, because a dynamic index needs `[*]`. In `f`, the call to `set3` does not overlap the loan on `arr[1]`, but the call to `setany` does, so `f` must be rejected.

### BC-GLOB-024 Paths through a global pointer

Clause: 6.5.3.4

```c
struct S { int x; int y; };
struct S *MUT_BORROW g_ptr;
GLOBALS(writes(g_ptr->x)) void setx(void) { g_ptr->x = 1; }
void f(void) { int *MUT_BORROW py = &g_ptr->y; setx(); *py = 2; }
void g(void) { int *MUT_BORROW px = &g_ptr->x; setx(); *px = 2; }
GLOBALS(writes(g_ptr->x), writes(g_ptr)) void bad(void);
```

Handling: TRACK. An effect through `->` also implies `reads(g_ptr)`. The effect is a loan on the place `g_ptr->x`, reached through the current value of `g_ptr`. Caller loans that were reborrowed through `g_ptr` conflict by path, so ACCEPT `f` and REJECT `g`. While the global holds a mutable borrow of its pointee, the caller cannot take a direct loan on that object, so no other path reaches it. REJECT `bad`, because a function that writes or drops `g_ptr` makes the path name a different place during the call.

### BC-GLOB-025 Anonymous and nested members

Clause: 6.7.3.2p15

```c
struct State { struct { int a; int b; }; int c; } g_state;
GLOBALS(writes(g_state.a)) void set_a(void) { g_state.a = 1; }
```

Handling: TRACK. Resolve `g_state.a` through the `IndirectFieldDecl` to the member place inside the anonymous struct. Paths use the names that C code uses to reach the member.

### BC-GLOB-026 Invalid member paths

Clause: 6.5.3.4, 6.7.13

```c
struct State { int a; int arr[4]; int *BORROW p; } g_state;
GLOBALS(reads(g_state.missing)) void a(void);
GLOBALS(reads(g_state->a)) void b(void);
GLOBALS(reads(g_state.a[0])) void c(void);
GLOBALS(reads(g_state.arr[9])) void d(void);
GLOBALS(reads(g_state.p.x)) void e(void);
```

Handling: REJECT a path with an unknown member, `->` on a non-pointer, `.` on a pointer, an index on a non-array, a constant index outside the array bounds, or a member access on a non-struct. A flexible array member allows any constant index.

### BC-GLOB-027 Drop effect on a member

Clause: 7.24.3.3, 6.2.4p2

```c
struct State { int *OWNER buf; int n; } g_state;
GLOBALS(drops(g_state.buf)) void reset(void) { free(g_state.buf); g_state.buf = NULL; }
void f(void) { int *BORROW b = g_state.buf; int *BORROW pn = &g_state.n; reset(); int v = *pn; int w = *b; }
```

Handling: TRACK. The call invalidates loans on the old pointee of `g_state.buf` and leaves loans on `g_state.n` valid. The read of `*pn` is accepted, and the read of `*b` must be rejected. The exit-state rule of BC-GLOB-013 applies per member, so `reset` must leave `g_state.buf` valid or null.

### BC-GLOB-028 Returned member loan

Clause: 6.8.7.5

```c
struct State { int a; int b; } g_state;
GLOBALS(returns(g_state.a)) int *BORROW get_a(void) { return &g_state.a; }
GLOBALS(writes(g_state.b)) void set_b(void);
GLOBALS(writes(g_state.a)) void set_a(void);
void f(void) { int *BORROW r = get_a(); set_b(); int v = *r; }
void g(void) { int *BORROW r = get_a(); set_a(); int v = *r; }
```

Handling: ACCEPT `f` and REJECT `g`. A `returns` result is invalidated only by later effects that overlap its path.

### BC-GLOB-029 Member paths on redeclarations and across translation units

Clause: 6.2.7p1, 6.2.7p2

```c
GLOBALS(writes(g_state.a)) void set_a(void);
GLOBALS(writes(g_state.b)) void set_a(void) { g_state.b = 1; }
```

Handling: REJECT with `err_contract_mismatch`. Compare paths as resolved member chains, so the same spelling always means the same place. Across translation units, the struct definition must match as well, because a path that resolves in one file may name a different member in another (BC-TOOL-008).

### BC-GLOB-030 Overlapping items in one declaration

Clause: 6.7.13

```c
struct State { int a; int b; } g_state;
GLOBALS(reads(g_state), writes(g_state.a)) void f(void);
```

Handling: ACCEPT. Normalize the items to the strongest effect per place: a write on `g_state.a` and a read on the rest of `g_state`. Duplicate items are harmless.

### BC-GLOB-031 Member paths on opaque groups

Clause: 6.2.2p3

```c
GLOBALS(writes(@cache.count)) void cache_put(int v);
```

Handling: REJECT. An opaque group has no type that the caller can see, so a member path cannot resolve. Use a separate group name for each part that needs its own effect.

### BC-GLOB-032 Member paths on static locals and block-scope extern

Clause: 6.2.4p3, 6.2.2p4

```c
GLOBALS(returns(st.buf)) char *BORROW name(void) { static struct { char buf[8]; int n; } st; return st.buf; }
GLOBALS(writes(g_state.a)) void set_a(void) { extern struct State g_state; g_state.a = 1; }
```

Handling: TRACK. Member paths resolve on static locals and on globals named through block-scope `extern`, the same way as on file-scope globals (BC-GLOB-012, BC-GLOB-014).

### BC-GLOB-033 Liveness of a loan held in a global

Clause: 6.2.4p2, 6.2.4p3

```c
int *BORROW g_ptr;
GLOBALS(reads(g_ptr)) int peek(void) { return *g_ptr; }
void other(void);
void ok(void) { int x = 1; g_ptr = &x; int v = peek(); g_ptr = NULL; }
void quiet(void) { int x = 1; g_ptr = &x; other(); g_ptr = NULL; }
void leak(void) { int x = 1; g_ptr = &x; }
```

Handling: ACCEPT `ok` and `quiet`, and REJECT `leak` with `err_static_borrow_esc`. A global can hold a loan. Its origin is live at later direct uses of the global, at later calls with an effect on it, and at every function exit. In `ok`, the loan on `x` is live at the call to `peek` and dies at the store of `NULL`. In `quiet`, `other` has no effect on `g_ptr`, so it cannot see the loan. In `leak`, the loan reaches the function exit while `x` ends there.

### BC-GLOB-034 Calls that may write a global keep its loans

Clause: 6.5.3.3

```c
int *BORROW g_ptr;
GLOBALS(writes(g_ptr)) void maybe_clear(int c) { if (c) g_ptr = NULL; }
void f(int c) { int x = 1; g_ptr = &x; maybe_clear(c); }
```

Handling: REJECT. A `writes` or `drops` effect is a possible store, so it does not kill the loan that the global holds. The loan on `x` is still live at the function exit. Only a strong store in the function itself kills it (BC-OWN-011).

### BC-GLOB-035 Owner effects and returned global loans

Clause: 6.2.4p2, 6.5.17.2, 7.24.3.3p2

```c
int *OWNER g;
GLOBALS(returns(g)) int *OWNER duplicate(void);
void f(void) { int *OWNER p = duplicate(); free(p); free(g); g = NULL; }
```

Handling: REJECT `duplicate`'s contract. A `returns(g)` loan never creates a second owner of `g`'s allocation. Moving an owner out requires an explicit transfer that restores `g` to valid or null state. A write to an owner-bearing slot needs overwrite checking and a post-call owner state. A may-write effect alone cannot manufacture a fresh allocation, nullness or definite assignment. Separate the global pointer slot from its pointee. A store to the slot does not necessarily end the old pointee's lifetime, although conservative loan invalidation is permitted. If one external contract both drops a global and returns a loan through it, require an explicit post-drop source. Reject the combination until the summary can distinguish old and new values. Inferred bodies must prove the same transitions before an observing call and at normal exit.

## 11. Library summaries

### BC-LIB-001 Summary binding

Clause: 6.9.1p5, 7.1.2p8, 7.1.3, J.2(104)

```c
static void free(void *p) { (void)p; }
static void *malloc(size_t n) { static char b[8]; return b; }
void f(void) { char *OWNER p = malloc(8); free(p); }
```

Handling: TRACK summary applicability using a declared library profile, declaration identity, linkage and C signature. The profile can provide newer C or POSIX functions in an older language mode. Language mode alone does not establish API availability. A compatible manual library declaration may bind without including its header (7.1.4p2). Bind before missing-role checks so the summary can supply roles. Reject incompatible C declarations and conflicting explicit temporal annotations for a profile-provided name. They must not fall through to the generic trusted-prototype rule. Reject user definitions of names that the selected profile reserves for the summarized library entity. A same-spelled user function outside that profile uses its checked body or ordinary trusted contract. Implementation inline bodies remain unchecked unless explicitly supported, and calling one needs a summary. An unsummarized function remains rejected regardless of whether its parameters are pointer-free.

### BC-LIB-002 Builtin spellings

Clause: 7.1.4

```c
void *OWNER q = __builtin_malloc(4);
__builtin_memcpy(d, s, 4);
__builtin___memcpy_chk(d, s, 4, 4);
void *v = __builtin_assume_aligned(p, 8);
```

Handling: TRACK a recognized builtin ID with an exact target-version model. Library aliases can share a summary only after signature and operation matching. Fortified forms also need their extra arguments accounted for. Every allowed builtin needs an argument-evaluation rule and a result rule. A pass-through result retains its source role, type and object identity. A pointer-free result does not imply unevaluated arguments or absent hidden effects. Reject unmodelled builtins, including object-size and assumption builtins whose lowering has not been verified. Require target evidence before treating the operands of `__builtin_assume`, `__builtin_constant_p` or the object-size builtins as unevaluated.

### BC-LIB-003 Library macros and generic forms

Clause: 7.1.4p1, 7.26.5.1p2

```c
char *MUT_BORROW m = strchr(s, 'x');
int c = getc(f);
```

Handling: TRACK the function that the macro expands to. The C23 headers may define `strchr`, `bsearch` and others through `_Generic`, so the extractor must follow `GenericSelectionExpr` to its result. REJECT a macro form that bchk cannot resolve to a summarized function.

### BC-LIB-004 Allocation

Clause: 7.24.3

```c
int *OWNER p = malloc(4);
int *OWNER q = calloc(4, sizeof *q);
int *OWNER r = aligned_alloc(64, 128);
```

Handling: TRACK the result as a new owner of an allocated object. The result may be null. Pointer fields of a `malloc` or `aligned_alloc` object start uninit, and those of a `calloc` object start as null (BC-LIFE-020).

A zero-size allocation can return null or a non-null pointer that cannot be used to access an object. Bounds and zero-extent access remain external spatial obligations under BC-TOOL-013. Do not mark nonexistent elements as initialized. Allocation failure does not create nested owner obligations.

### BC-LIB-005 free

Clause: 7.24.3.3

```c
free(p);
free(NULL);
```

Handling: TRACK `free` as a primitive storage release for a compatible owner. A null argument drops nothing. Before a non-null release, require that every nested ownership obligation has been moved out or destroyed and that no surviving usable loan conflicts with release. Uninitialized or moved fields need not be read or restored merely to release the storage. This narrow primitive rule supports local construction cleanup and the final release inside a checked destroy body. Ordinary calls still reject partial object state under BC-CALL-001. Apply the registered destroy restriction of BC-OWN-022 and retained-type checks of BC-OWN-023.

### BC-LIB-006 realloc

Clause: 7.24.3.7p2, p3, J.2(183)

```c
int *OWNER p = malloc(4 * sizeof *p);
int *BORROW first = &p[0];
int *OWNER t = realloc(p, 8 * sizeof *p);
if (!t) { free(p); return; }
int v = *first;
p = realloc(p, 16);
```

Handling: REJECT raw `realloc` on a possibly non-null owner under the current unconditional consuming policy. C preserves the old allocation on failure. Consuming its owner without a replacement would hide a leak, and strict leak checking permits no such exception. This applies to separate and in-place result destinations. A later null test does not restore a consumed owner in this policy. A known null input uses ordinary allocation semantics. Custom allocation replacements may declare an unconditional consuming effect when every normal return discharges or transfers the old allocation's obligations. Check the body or trust its complete external contract. Such an effect makes the input owner unavailable and prevents later use through old-allocation aliases. Preserved nested ownership and initialization must transfer explicitly, and truncated obligations must be discharged. A declaration cannot override standard `realloc`'s failure behavior through a conflicting summary.

### BC-LIB-007 realloc with size zero

Clause: 7.24.3.7p3

```c
int *OWNER shrink(int *OWNER p, size_t n) { return realloc(p, n * sizeof *p); }
```

Handling: REJECT a `realloc` call on a possibly non-null pointer unless its requested size is provably nonzero using supported constant evaluation. An expression such as `n * sizeof *p` does not prove this because `n` can be zero or the product can wrap. Positive constants and positive constant `sizeof` forms can qualify. C23 makes zero size undefined for a non-null input. Earlier editions differ, so rejecting this form in every mode is the common conservative policy. A known null input uses `malloc` semantics, including its zero-size conditions.

### BC-LIB-008 free_sized and free_aligned_sized

Clause: 7.24.3.4, 7.24.3.5

```c
void *OWNER q = malloc(10);
free_sized(q, 20);
```

Handling: REJECT until the summary can prove the exact allocation-family, size and alignment preconditions. `free_sized` accepts null or matching `malloc`, `calloc` and `realloc` results. `free_aligned_sized` accepts null or a matching `aligned_alloc` result. Matching size and alignment are C requirements even if an implementation ignores the arguments. The example has undefined behavior and must not be described as a valid drop. Keep allocator identity and request metadata with the owner through moves and `void *` erasure. These operations are permitted final releases in the `free` destroy family only after their preconditions hold. A minimal implementation can reject the non-null forms without adding value analysis. Plain `free` remains available for compatible allocations.

### BC-LIB-009 memcpy and memmove

Clause: 7.26.2.1, 7.26.2.3, J.2(36)

```c
int *OWNER o2;
memcpy(&o2, &b, sizeof o2);
struct S { int *OWNER p; };
memcpy(d, s, sizeof *d);
memmove(&a[1], &a[0], 3 * sizeof a[0]);
```

Handling: TRACK original pointee types, resolved roles, retained origins and the size before `void *` conversion. Pointer-free copies are source reads and destination writes. Pointer-bearing copies require matching types and roles, a known whole-element count and provably disjoint source and destination footprints. Use a dedicated primitive transition that checks the caller's pre-conversion authority. Require source-transfer authority for OWNER and MUT_BORROW components, destination-write authority, exact exclusive slots and discharged overwrite obligations.

Transfer corresponding components recursively. OWNER and MUT_BORROW state moves despite unchanged source bytes, while BORROW state copies field by field. Ordinary shared source parameters cannot supply this exclusive transfer authority. Preserve embedded pointers' original referents, including addresses of source fields. Never erase an obligation through a weak update or unknown range.

Reject overlapping pointer-bearing `memmove` until overlapping move semantics exist. Pointer-free `memmove` permits overlap with a summary-local read/write transition that creates no incompatible caller loans. Reject unknown lengths, partial elements and pointer-bearing `memccpy`. Copying uninitialized pointer representations can be legal C byte copying. The minimal ownership model deliberately rejects it until that state can be preserved without creating a usable pointer.

Flexible-array records need a distinct byte-range rule. Reject their pointer-bearing copies until layout, overwritten tail state and preserved owners are accounted for. A struct assignment's omitted-tail rule must not be applied blindly to `memcpy`.

### BC-LIB-010 memset and memset_explicit

Clause: 7.26.6.1, 7.26.6.2

```c
int *OWNER p = malloc(4);
memset(&p, 0, sizeof p);
memset(&q, 0xff, sizeof q);
```

Handling: TRACK a call with the literal value `0` on a pointer-bearing object as null stores to every pointer field, with the overwrite rule of BC-OWN-010, when the size covers whole elements of the destination type, as in BC-LIB-009. The first call in the example leaks. REJECT a size that covers only part of an element, such as `sizeof s->a` for a struct, because the remaining pointer fields keep their old values. REJECT any other fill value when the destination contains a pointer.

### BC-LIB-011 Calls with a size of zero

Clause: 7.26.1p3

```c
free(p);
memset(p, 0, 0);
fread(buf, 0, 8, fp);
size_t n = strxfrm(NULL, s, 0);
```

Handling: TRACK every evaluated pointer argument as a use even when the effective byte count is zero. A dead pointer still rejects. Where the function specifies no access for zero count, emit no buffer-content read or write. `fread` and `fwrite` do no data transfer when either size factor is zero. Query forms such as `strxfrm(NULL, s, 0)` and `snprintf(NULL, 0, ...)` require their own nullable summary clause. Null query destinations receive no loan, store or uninitialized effect. Continue to read the source and format arguments. For nonzero `strxfrm`, the destination has mutable access and cannot expose pointer-bearing storage. A result greater than or equal to `n` does not give a valid transformed string.

### BC-LIB-012 Results that alias an argument

Clause: 7.26.2.1p3, 7.26.3, 7.29.3p1

```c
char *OWNER a = malloc(8);
char *OWNER b = strcpy(a, "x");
free(a);
free(b);
```

Handling: TRACK the result as a loan on one named parameter, given per function. The parameter is `s1` for `memcpy`, `memmove`, `memset`, `strcpy`, `strncpy`, `strcat` and `strncat`, `buf` (the second argument) for `gmtime_r` and `localtime_r`, and `s` for `fgets`, whose result may also be null. The result is a BORROW, or a MUT_BORROW when the function writes through that parameter. It is never an OWNER, so storing it in an owner place is rejected (BC-OWN-001), and the example must be rejected. `memccpy` returns a pointer into `s1` after the copied character, or null. Model it as a loan on the whole `s1` object.

### BC-LIB-013 Search functions

Clause: 7.26.5, 7.24.5.1p5

```c
char *g(void) { char buf[8] = "ab"; return strchr(buf, 'a'); }
void f(const char *BORROW s) { char *MUT_BORROW m = strchr(s, 'x'); *m = 'y'; }
```

Handling: TRACK the result of `strchr`, `strrchr`, `strstr`, `strpbrk` and `memchr` as a loan on the searched argument with its role. The C signature removes `const`, so take the role from the argument. Both examples must be rejected. `bsearch` has the same result rule, but it also takes a callback, so it is rejected until its callback contract exists (BC-LIB-022).

### BC-LIB-014 strdup and strndup

Clause: 7.26.2.6, 7.26.2.7

```c
void f(const char *BORROW s) { char *OWNER d = strdup(s); }
```

Handling: TRACK the result as a new owner of the `malloc` class. The example leaks.

### BC-LIB-015 Results in static library storage

Clause: 7.11.1.1, 7.24.4.6, 7.26.6.3, 7.29.3, J.2(120), J.2(189), J.2(201)

```c
const char *BORROW a = strerror(1);
const char *BORROW b = strerror(2);
puts(a);
struct tm *BORROW t1 = localtime(&n);
struct tm *BORROW t2 = gmtime(&n);
```

Handling: REJECT, or TRACK each result as a BORROW of a named hidden static object. Model the hidden object as a pseudo-global in the summary, with `returns` and `writes` effects (BC-GLOB-004, BC-GLOB-016). A later call to any function in the same group invalidates earlier loans on that object. The groups are `getenv` with `setenv` and `putenv`, `strerror`, and `setlocale` with `localeconv`. The time functions use two pseudo-globals (7.29.3p2): `@tm`, returned and written by `localtime` and `gmtime`, and `@time_str`, written and returned by `asctime`, which only reads its `struct tm` argument. `ctime` writes both and returns `@time_str`. Prefer the `_r` forms of the time functions. `tmpnam` has two contracts, chosen at the call site. `tmpnam(NULL)` returns a borrow of `@tmpnam` and writes it. `tmpnam(s)` writes into `s` and returns `s` (`s LIFETIME_BOUND(return)`). REJECT `tmpnam(p)` when `p` is neither a null constant nor a provably non-null pointer.

### BC-LIB-016 Functions that keep a pointer after they return

Clause: 7.23.5.6p2, 7.26.5.9p4, J.2(157), J.2(199)

```c
int main(void) { char buf[BUFSIZ]; setvbuf(stdout, buf, _IOFBF, sizeof buf); return 0; }
char *BORROW t = strtok(s, " ");
free(s);
strtok(NULL, " ");
```

Handling: REJECT `strtok`, `wcstok`, `setvbuf` and `setbuf` until the complete retention model exists. A bound alone is insufficient if later hidden uses are omitted. `setvbuf` and `setbuf` retain a mutable loan on a non-null buffer for as long as the stream may use it. Every explicit stream operation and termination flush keeps that loan live. Closing or reopening the stream ends the association after its last possible buffer use. A null buffer creates no retained loan. Do not kill the association merely because the caller stops naming the stream. `strtok` retains loans in hidden state, and continuation calls read that state even with a null first argument. `wcstok` retains the corresponding loan through the context object and must propagate it on continuation calls. Use BC-LIB-030 and BC-LIB-032 for saved-state flows. Keep `tss_set` rejected under BC-CALL-012.

### BC-LIB-017 FILE streams

Clause: 7.23.3p4, 7.23.5.1, 7.23.5.4, J.2(153)

```c
FILE *OWNER f = fopen("a", "r");
fclose(f);
int c = fgetc(f);
```

Handling: TRACK `fopen` and `tmpfile` as FILE allocations and `fclose` as their destroy. Closing invalidates stream loans and ends retained-buffer associations after the possible final buffer use, even on a reported close error. Other supported stream operations need stream-access facts. Treat state-changing operations as mutable access to hidden stream state while preserving FILE opacity.

Reject `freopen` until its replacement-handle transition exists. For an OWNER argument, consume the old ownership place and issue one result owner or null. Success returns the old pointer value with the replacement stream state. Failure makes the old handle unusable in the model. Do not infer that a failed close and open leaves a usable old FILE. This rule is conservative about the standard's failure-state limits. It prevents a second owner or a later use through an old alias. Preserve any final retained-buffer use before ending the old association. General BORROW, MUT_BORROW and standard-stream reopen forms remain rejected until a separate stream-identity transition exists. Reopening a standard stream stays rejected until stream-identity facts exist (BC-LIB-018). The filename and mode are evaluated shared reads, with the function-specific null-filename permission.

### BC-LIB-018 Standard streams

Clause: 7.23.1p3, p4

```c
FILE *OWNER f = fopen("a", "w");
stdout = f;
fclose(stdout);
```

Handling: TRACK the standard streams as host-supplied FILE resources with static borrowed handles. Reject assignment to their library macros or handle places and direct ownership drops through them. Supply built-in roles through the library profile. Functions without an explicit FILE parameter still use the corresponding stream. Examples include `getchar`, `putchar`, `printf`, `scanf`, `puts`, `perror` and wide equivalents when summarized. Closing, reopening and retained buffers require explicit stream-identity support. Until then, standard-stream `freopen` remains rejected under BC-LIB-017. Static handle storage does not keep a caller-supplied automatic buffer alive.

### BC-LIB-019 FILE by value

Clause: 7.23.3p6

```c
void f(FILE *BORROW fp) { FILE copy = *fp; fclose(&copy); }
```

Handling: REJECT objects of type `FILE`, dereferences of a `FILE *` and member access on `FILE`. `FILE` is opaque.

### BC-LIB-020 Byte input into pointer storage

Clause: 7.23.8.1p2, 7.23.6.2

```c
struct s { int *BORROW p; } v;
fread(&v, sizeof v, 1, f);
```

Handling: REJECT any summarized byte or conversion write that could replace pointer-bearing storage without a modelled pointer transition. Apply the guard to the original destination type, including casts and erased `void *` arguments. It covers byte input, formatted input and wide equivalents. Typed scanf destinations also need the conversion-type and role checks in BC-CALL-008. The explicit typed copy and zero-fill models in BC-LIB-009 and BC-LIB-010 are narrow exceptions. An incomplete destination type has unknown containment and cannot use a pointer-free exemption.

### BC-LIB-021 Conversion functions with endptr

Clause: 7.24.1.5p5, 7.24.1.6p7, 7.24.1.7p5

```c
char *BORROW g;
void f(void) { char buf[8] = "12x"; strtol(buf, &g, 10); }
void h(void) { char buf[8] = "1.5"; (void)strtod(buf, &g); }
```

Handling: TRACK every function with an `endptr` parameter the same way: `strtol`, `strtoll`, `strtoul`, `strtoull`, `strtod`, `strtof`, `strtold`, `strtod32`, `strtod64`, `strtod128`, and the `wcsto` counterparts. Each summary is `nptr LIFETIME_BOUND(endptr)`. The store through `endptr` is a pointer derived from `nptr` with the role of `nptr`. Both examples store a pointer into a local array in a global and must be rejected. A null `endptr` is valid and creates no flow.

### BC-LIB-022 qsort and bsearch callbacks

Clause: 7.24.5p2, p3

```c
int *MUT_BORROW g_arr;
static int cmp(const void *BORROW a, const void *BORROW b) { g_arr[0] = 0; return 0; }
void f(int *MUT_BORROW v, size_t n) { g_arr = v; qsort(v, n, sizeof *v, cmp); }
```

Handling: REJECT `qsort`, `bsearch` and callback-invoking variants in the initial model. This restriction also applies to pointer-free elements, direct comparator designators and zero element counts. Revisit them after callable function-pointer contracts and invocation effects exist (BC-CALL-003, BC-CALL-004). Future support must check comparator effects against library-held permissions, repeated invocation and reentrancy. It also needs explicit element-movement rules and the bsearch result loan. Reject `qsort` permutations of OWNER or MUT_BORROW elements until an ownership-preserving permutation model exists. General array bounds remain external spatial obligations.

### BC-LIB-023 assert

Clause: 7.2.2.1p2

```c
void f(int *BORROW p) { assert(p != 0); }
```

Handling: TRACK the actual preprocessed assertion expansion. `NDEBUG` is tested each time the header is included. An active assertion evaluates its operand with all ordinary moves, drops and reads. A disabled assertion produces no operand events. A system-header GNU statement-expression wrapper can receive a narrow decoder exception when its shape is verified. Suppress the duplicate unevaluated occurrence inside `sizeof` and decode the evaluated occurrence once. Reject an unmodelled wrapper. Give the implementation's failure helper, such as `__assert_fail`, a complete noreturn summary. Assume the shipped preprocessor configuration matches the checked one under BC-TOOL-005.

### BC-LIB-024 errno

Clause: 7.5

```c
int e = errno;
```

Handling: TRACK `errno` as a named mutable scalar place under the single-threaded profile. On glibc, summarize `__errno_location` as returning a MUT_BORROW of that place. A read or write through its result accesses the same origin as other errno effects. This supports `errno = 0` without a shared-borrow write exemption. The underlying thread-local implementation is trusted through the library profile. User thread storage remains rejected by BC-DECL-014.

### BC-LIB-025 alloca

Clause: Clang and GNU builtin

```c
int *BORROW p = alloca(16);
```

Handling: REJECT `alloca`, `__builtin_alloca` and `__builtin_alloca_with_align`.

### BC-LIB-026 Address inspection

Clause: 7.24.9.1p2, 7.23.6.1

```c
int *OWNER p = malloc(4);
size_t a = memalignment(p);
free(p);
```

Handling: TRACK `memalignment` and printf `%p` arguments as uses with a BORROW parameter. They consume nothing. A dangling pointer passed to either is still a use and must be rejected.

### BC-LIB-027 kill_dependency and fences

Clause: 7.17.3.1

```c
int *BORROW q = kill_dependency(p);
atomic_thread_fence(memory_order_seq_cst);
```

Handling: ACCEPT fences under the single-threaded assumption with no temporal effect. `kill_dependency` evaluates its argument and returns that value with the same retained type, role and object identity. An OWNER destination moves it, and a borrow destination applies the ordinary loan conversion. A discarded owner result still leaks. A dangling argument is still a use. This pass-through rule does not grant access to pointer-bearing atomic storage, which remains rejected under BC-DECL-013.

### BC-LIB-028 Output-buffer functions

Clause: 7.23.6.5p2, 7.23.6.6p2, 7.24.1.3p2

```c
void f(void) {
    char buf[8] = "";
    char *BORROW r = buf;
    sprintf(buf, "%d", 1);
    char c = *r;
}
```

Handling: TRACK a MUT_BORROW write of the destination at the first parameter of `sprintf`, `snprintf`, `vsprintf`, `vsnprintf` and every `strfrom` function. The destination is not moved or owned. `snprintf(NULL, 0, ...)` has no destination write, but still evaluates its format and arguments. Wide output counts wide characters. Keep `v*` variants rejected under BC-CALL-006 until valid `va_list` provenance is modelled. The write conflicts with the live shared borrow `r`, so the example must be rejected. Apply BC-EXPR-007 and BC-LIB-020 when the destination's pointee contains a pointer. The variadic arguments follow BC-CALL-008.

### BC-LIB-029 Time functions that write a caller object

Clause: 7.29.2.3p2, 7.29.2.5p3, 7.29.2.6p2, 7.29.3.5p2

```c
void f(time_t *MUT_BORROW t) { time(t); }
void g(struct tm *MUT_BORROW tm) { const struct tm *BORROW r = tm; mktime(tm); int s = r->tm_sec; }
```

Handling: TRACK a MUT_BORROW write of the output object without retention. `mktime` and `timegm` write `*timeptr`, `time` writes a non-null `*timer`, and supported `timespec_get` and `timespec_getres` forms write `*ts`. `strftime` writes its destination. Its format and time input are shared reads. Other timer inputs are also shared reads. In `g`, the write conflicts with the live shared borrow. Permit `time(NULL)` without an output loan. A conditional or failed output does not prove pointer initialization. Keep library types with unmodelled pointer-bearing representation opaque.

### BC-LIB-030 Wide and multibyte state flows

Clause: 7.24.7, 7.24.8, 7.30.1, 7.31.4, 7.31.6

```c
void f(wchar_t *MUT_BORROW text, wchar_t *BORROW sep) {
    wchar_t *MUT_BORROW state = NULL;
    wchar_t *MUT_BORROW token = wcstok(text, sep, &state);
    token = wcstok(NULL, sep, &state);
}
```

Handling: REJECT an unsummarized family. Wide counterparts can reuse verified read, write, alias and whole-element copy rules, with counts in wide elements. Do not require broad library coverage to establish the minimal core. Stateful functions need more than pointer parameter roles. `wcstok` continuation reads the saved context and returns a loan derived from the same source string. The context must retain that source loan. Null input must not produce an unrelated static result. `mbsrtowcs` and `wcsrtombs` read `*src` and can update it to a pointer into the same input or null. Preserve that self-flow and the source lifetime. Their query forms have different write effects. The `mbrtoc*`, `c*rtomb`, narrow multibyte and restartable families need mutable output access and explicit state access. A null state pointer selects hidden library state. Locale changes can invalidate that state. Pointer-backed locale descriptors also need a profile and validity rule. Keep all unsupported forms rejected instead of treating an opaque type or pointer-free result as effect-free.

### BC-LIB-031 Optional bounds-checking interfaces

Clause: Annex K, K.3.1.4, K.3.5, K.3.7, K.3.9

```c
void f(void *MUT_BORROW dst, const void *BORROW src, rsize_t size) {
    memcpy_s(dst, size, src, size);
}
```

Handling: REJECT Annex K calls until the selected library profile and complete normal and runtime-constraint paths exist. A constraint handler can have arbitrary effects and need not return. Bounds checks do not make that callback temporally safe. Violation paths can also zero a destination or change owner out-parameters. `freopen_s` has distinct constraint-violation, ordinary-failure and success transitions. A constraint violation does not simply consume the old stream like ordinary failure. Restartable conversion variants need source-pointer self-flows as in BC-LIB-030. The minimal plan keeps these APIs outside acceptance. Their absence is a deliberate coverage limit.

### BC-LIB-032 Conditional summary transitions

Clause: 6.5.3.3, 7.1.4, 7.23.5.4, 7.24.3.7

```c
void f(char *BORROW text) {
    char *BORROW end = NULL;
    strtol(text, &end, 10);
    snprintf(NULL, 0, "%s", end);
}
```

Handling: TRACK each supported summary as explicit preconditions, possible transitions and postconditions. The example needs a source-to-end loan and a no-destination-write query form. A fixed parameter role alone cannot express every library contract. Support inherited result roles, named alias sources, nullable modes, retained loans, source-pointer self-flows and separate may-write and must-write outputs where an accepted API requires them. Ordinary evaluated arguments remain uses even in a query or failure path. Datalog instantiates and checks transitions from call, type and supported constant facts. Preserve every unknown runtime alternative. Output initialization needs an unconditional normal-return guarantee under BC-RET-015. Status-code tests do not refine output initialization in the initial model. The extractor must not decide summary conditions or emit a semantic success fact from an unknown runtime result. If the required alternatives are not expressible, reject the call. Do not generalize the limited null-test and constant support into a scalar solver.
