# C edge cases for bchk

This document lists the C constructs and situations that bchk must handle to prove temporal memory safety. Each entry gives the expected handling. bchk supports every C standard, from C89 to C23. The source is the N3220 working draft of ISO/IEC 9899:2024, and clause numbers refer to that draft. C is strongly backward compatible, so most entries apply to every standard. Entries for constructs that differ between standards say so. Some entries cover Clang extensions that Clang accepts in C mode, because bchk sees them in the AST.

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

The examples use the annotations from `headers/borrowck.h`. They omit `#include` lines when the headers are obvious.

## 1. Tool boundary

### BC-TOOL-001 Language mode

Clause: 6.7.7.4p13, 6.9.2, Annex M

```c
int g();
void h(int *OWNER p) { g(p); }
int g(q) int *OWNER q; { free(q); return 0; }
```

Handling: ACCEPT every C standard that Clang supports. Use the mode the build passes. Do not force C23. Constructs that differ between standards get their own entries: unprototyped functions (BC-CALL-013), K&R definitions (BC-CALL-014), implicit declarations (BC-DECL-029) and the role syntax (BC-DECL-036). In C23, `int g();` means `int g(void)`, so the example is a constraint violation there and Clang rejects it through BC-TOOL-002.

### BC-TOOL-002 Clang errors

Clause: 5.1.1.3, 6.8.7.2p1

```c
void f(int n) {
    goto L;
    { int a[n];
L:      a[0] = 0; }
}
```

Handling: REJECT when `tool.run` returns nonzero or the diagnostics engine reports any error. Skip extraction of declarations where `isInvalidDecl()` is true. Clang can recover from an error and still build an AST, so the extractor must not run on it.

### BC-TOOL-003 Warnings for constraint violations

Clause: 6.3.2.3p5, 6.5.5p3, 6.2.7p2

```c
int *OWNER p = 4096;
long v = p;
```

Handling: REJECT. Promote these warnings to errors: `-Wint-conversion`, `-Wint-to-pointer-cast`, `-Wincompatible-pointer-types`, `-Wincompatible-function-pointer-types` and `-Wreturn-type`. Do not promote `-Wimplicit-function-declaration` or `-Wstrict-prototypes`, because older standards allow those constructs and bchk handles them in the AST (BC-DECL-029, BC-CALL-013, BC-CALL-014). The AST checks in BC-EXPR-010 give a second guard.

### BC-TOOL-004 Unmodelled syntax nodes

Clause: 4p2, 5.1.1.3

```c
int f(int *BORROW p) { return ({ int t = *p; t; }); }
```

Handling: REJECT any `Stmt` class, `Expr` class, `CastKind`, builtin ID, `Decl` kind, attribute kind, `Type` class or CFG element kind that the extractor does not model explicitly. bchk accepts a program when no error fact exists, so a silent skip in the decoder is a silent accept. The decoder must be default-deny. The modelled CFG element kinds are `CFGStmt`, `CFGLifetimeEnds`, `CFGScopeBegin`, `CFGScopeEnd` and `CFGLoopExit`. Every other kind, including `CFGCleanupFunction`, is rejected. Type classes such as `AutoType`, `TypeOfType`, `TypeOfExprType` and `BitIntType` are modelled through BC-DECL-037. Promote `-Wunknown-attributes` and `-Wignored-attributes` to errors, because Clang drops an attribute it does not know, and the dropped attribute never reaches this check.

### BC-TOOL-005 Conditional compilation on the tool macro

Clause: 6.10.2p4

```c
#ifdef BCHK_ANNOTATIONS
    free(p);
#else
    free(p); free(p);
#endif
```

Handling: ASSUME that the checked translation unit is the shipped one, preprocessed with the production flags plus `-DBCHK_ANNOTATIONS`. Optionally REJECT uses of `BCHK_ANNOTATIONS` outside `headers/borrowck.h` with a `PPCallbacks` hook.

### BC-TOOL-006 User headers that redefine library names

Clause: 5.1.1.2 phases 1 to 4, 7.1.4

```c
#define free(p) ((void)0)
void f(void) { int *OWNER p = malloc(4); free(p); }
```

Handling: REJECT a macro definition in user code whose name is a summarized library function. The extractor sees the AST after expansion, so a redefined `free` changes what bchk checks.

### BC-TOOL-007 Pragmas

Clause: 6.10.8p1

```c
#pragma weak helper
#pragma redefine_extname helper_impl free
#pragma omp parallel for
```

Handling: REJECT every pragma outside an allowlist. The allowlist holds the `STDC` pragmas, `once`, `pack`, and `diagnostic push` and `pop` when they do not lower an error. `weak` and `redefine_extname` change which function a call binds to. Also REJECT `-fopenmp`.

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

Handling: TRACK. Emit a contract signature for every external-linkage function and external object, and for every struct type with pointer fields, tagged or untagged. A function's signature holds its resolved roles, bounds, effects and noreturn, including inferred ones (BC-CALL-015). Compare the signatures across all input files and report `err_contract_mismatch` on a difference. Match untagged structs structurally, by member order and resolved member roles, because a canonical `TagDecl` is per translation unit and two untagged structs in different files can be compatible (6.2.7p1). As an alternative, ASSUME that all annotations come from one shared header and check that every translation unit includes it.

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

Handling: TRACK through BC-TOOL-008. A call can use either definition, so both must carry the same role signature. Each body is checked in its own translation unit.

### BC-TOOL-011 Trust in contracts of external functions

Clause: 6.7.7.4p5, 5.1.1.1

```c
void keep(int *BORROW p);
void f(void) { int x = 0; keep(&x); }
```

Handling: ASSUME. This is the single trust rule for bodiless functions. A function without a body in the checked translation units has a contract when a summary exists for it, or when a declaration outside the system headers gives a resolved role to every pointer level of its parameters and result. That contract is trusted at call sites: its roles, `LIFETIME_BOUND` targets, `GLOBALS` effects and noreturn. A missing `GLOBALS` or bound on such a declaration means none. bchk cannot check that the real body obeys it. A bodiless function with neither form of contract is rejected at its call sites (BC-CALL-002). The README must say this, and that a library linked without the same headers has no guarantee.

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

Handling: ACCEPT. Apply the role, pointer-field, union, atomic and thread-storage checks only to declarations outside system headers, found with `SourceManager::isInSystemHeader`. `headers/borrowck.h` is checked like user code. Declarations in system headers take their contracts from summaries. The standard streams get built-in roles (BC-LIB-018). Bodies of inline functions in system headers are not checked, and a call to one needs a summary like any library call. A user redeclaration of a system function must agree with its summary (BC-DECL-009, BC-TOOL-008).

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

Handling: REJECT an array of pointers without a role on its element type. `int *OWNER a[4]` gives each element the owner role. A parameter of array type is adjusted to a pointer, so `int *OWNER a[]` becomes a pointer to an owner, and its outer level needs a role too (BC-DECL-005). Test the adjusted type, and check that the adjustment keeps the role on the element level.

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

Handling: REJECT a union type that contains a pointer at any depth: at file scope, in a function body, behind a typedef, as a named member and as an anonymous member of a struct. The type walk must look inside struct fields and array elements. ACCEPT a union whose members contain no pointer, such as `union U` here. Its members alias, but no loan, owner or lifetime can depend on that.

### BC-DECL-013 Atomic types and operations

Clause: 6.2.5p25, 6.7.3.5p4, 7.17

```c
struct S { _Atomic(int *) p; };
_Atomic int *a[2];
static atomic_flag fl = ATOMIC_FLAG_INIT;
_Atomic int counter;
```

Handling: REJECT an `AtomicType` that is a pointer or contains a pointer, wherever it is reachable: a variable, field, array element, pointee level, parameter, return type below the top level, cast, compound literal, `sizeof` or `typeof` operand, or typedef. Also REJECT `AtomicExpr` and the casts `CK_AtomicToNonAtomic` and `CK_NonAtomicToAtomic` on such types, and builtins whose names start with `__atomic_`, `__sync_` or `__c11_atomic_` when an argument points to a pointer. ACCEPT an atomic type without pointers, such as `counter`, which is inert under the single-threaded assumption. `atomic_flag` holds no pointer and is accepted. A top-level `_Atomic` on a return type is dropped by 6.7.7.4p4, so `_Atomic(int *) f(void)` returns a plain `int *`, which BC-DECL-011 checks.

### BC-DECL-014 Thread storage duration

Clause: 6.2.4p4, 6.7.1

```c
thread_local int *OWNER t;
int *g(void) { return (thread_local int[]){1}; }
```

Handling: REJECT `thread_local` and `_Thread_local` on objects and on compound literals.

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

Handling: IGNORE `restrict`, `const`, `register`, enums, bit-fields and `_BitInt` for temporal facts. A translator may ignore `restrict`, so ignoring it is sound. Strip top-level qualifiers when comparing parameter types.

### BC-DECL-017 constexpr objects

Clause: 6.7.1, 6.6p7

```c
int *BORROW f(void) { constexpr int c = 1; return &c; }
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

Clause: 6.7.3.2p20 to p25

```c
struct s { size_t n; int *OWNER d[]; };
void f(struct s *MUT_BORROW a, struct s *MUT_BORROW b) { *a = *b; }
```

Handling: TRACK the trailing elements as one dynamic-index place over `d`, written `Array[...]` as for any dynamic index, and include them in the drop obligation of the base object. A struct copy does not copy the flexible member, so after a copy the destination's flexible elements are uninit (BC-LIFE-016). REJECT a flexible array of pointers until this exists. Only the standard `[]` form is a flexible member: test with `isIncompleteArrayType`. A trailing `[1]` array is an ordinary array for struct copies and drops. A trailing `[0]` array (a Clang extension) of pointers is rejected.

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

Handling: REJECT a non-constant size expression that contains a call, an assignment, an increment or another side effect. Check every place a variably modified type can appear: declarations, typedefs, casts, `sizeof`, `typeof`, compound literals and parameters. Walk the whole type of each one. Plain reads are allowed, but every read in an evaluated size expression still produces a use event, so a dangling or unassigned pointer read there is rejected (BC-LIFE-012, BC-LIFE-013):

```c
void f(void) {
    int *BORROW q;
    { int x = 1; q = &x; }
    int (*BORROW pv)[*q];
}
```

Emit these events at the Start point of the declaration, cast, `sizeof` or `typeof` element. Clang's CFG does not add a bound embedded in another type, such as `int (*p)[x]`, as an element, so the extractor must walk the type itself. Treat a size expression whose evaluation is unspecified as evaluated. `alignof` never evaluates its operand (BC-EXPR-004).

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
[[unsequenced]] void drop(int *OWNER p);
void f(int *OWNER p) { drop(p); drop(p); }
```

Handling: REJECT `[[unsequenced]]` and `[[reproducible]]` when the function's contract shows an observable effect: a store through a parameter, a drop or move of an owner, or any `GLOBALS` `writes`, `drops` or `returns` effect, declared or inferred. A false assertion lets the compiler merge or reorder calls that free memory. ACCEPT them on functions that only read through their parameters, such as the standard's own examples with pointer parameters (6.7.13.8.3). Check attributes on function types and typedefs too. Clang versions that do not model these attributes drop them with a warning, so BC-TOOL-004 must turn `-Wunknown-attributes` into an error. Until the Clang in use records them in the AST, the warning rejects them in every case.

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

Clause: 6.5.3.3p2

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

Handling: TRACK one place and one `global_var` fact for all declarations of `g`.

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

Handling: TRACK with restricted access. Through a BORROW level, inner levels allow only shared access. In `a`, the inner MUT_BORROW can be read, but `**p` cannot be written through it. In `b`, the inner owner cannot be moved out or dropped (BC-OWN-009). Inheritance never produces these combinations, because it copies one role inward. Optionally warn when an explicit inner role is stronger than what the outer level allows.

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

Handling: TRACK. `OWNER`, `BORROW` and `MUT_BORROW` must expand to a type attribute (`annotate_type`, BC-DECL-024) that Clang accepts in every C mode, from C89 to C23. `[[clang::annotate_type(...)]]` uses the C23 attribute syntax, so check whether Clang accepts it in older modes and whether it warns there. If it does not, the header needs a spelling for older modes that still attaches to the pointer level. REJECT a translation unit where the role macros do not produce type attributes, because the roles would be lost silently.

### BC-DECL-037 Inferred and typeof types

Clause: 6.7.10, 6.7.3.6

```c
void f(int *OWNER p) { auto q = p; free(q); free(p); }
void g(int *OWNER p) { __auto_type q = p; typeof(p) r = 0; typeof_unqual(p) s = 0; }
```

Handling: TRACK. C23 `auto` and Clang's `__auto_type` (every C mode) declare an object whose type comes from its initializer. `typeof`, `__typeof__` and `typeof_unqual` name the type of their operand. Desugar `AutoType` to its deduced type, and `TypeOfType` and `TypeOfExprType` to their operand type, before reading roles. In `f`, `q` is an owner, so `auto q = p` moves `p`, and `free(p)` is rejected as a use after move. REJECT an inferred pointer type whose roles do not survive deduction, with `err_ptr_missing_role`, because the role cannot be written in the declarator itself. Test in C89, C11 and C23.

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

Handling: TRACK. Each iteration creates a new `x`. A loan from the previous iteration is dead at the next one, and the read of `*p` must be rejected.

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

Handling: REJECT. Give every place reached through a parameter, a global or a heap pointer an origin that outlives the function. A loan on a local or parameter object that flows into such an origin is an error.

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

Handling: REJECT with `err_static_borrow_esc`. A static local has static storage duration. Classify places with `hasGlobalStorage()`, emit no lifetime end for static locals, and identify them by function and name. ACCEPT returning the address of a static local. It is a static object (BC-RET-005), and the inferred `returns` effect tracks later writes to it (BC-GLOB-014).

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

Handling: TRACK one object per compound literal for each execution of its innermost enclosing block. The body of an `if`, `else`, `while`, `do`, `for` or `switch` is a block even without braces. Emit the lifetime end only on edges that leave that block. A backward `goto` that stays inside the block reaches the same object again (6.5.3.6 EXAMPLE 9). A literal in a loop body is a new object on each iteration, because the body is entered again. A literal in a loop's controlling expression or initializer belongs to the loop statement's block, which executes once.

### BC-LIFE-009 Static and file-scope compound literals

Clause: 6.5.3.6p7, p12

```c
int *BORROW p = (int[]){2, 4};
int *BORROW f(void) { return (static int[]){1}; }
```

Handling: ACCEPT. Give these literals a place with static lifetime and no lifetime end. `thread_local` compound literals fall under BC-DECL-014.

### BC-LIFE-010 Temporary with an array member

Clause: 6.2.4p8, 6.5.3.4p7, 6.5.16 footnote 110

```c
struct S { int a[2]; };
struct S mk(void);
int f(void) { int *BORROW p = mk().a; return *p; }
int g(struct S s1, struct S s2, int c) { int *BORROW p = (c ? s1 : s2).a; return p[0]; }
```

Handling: TRACK a temporary place for every struct or union rvalue: call result, `?:`, comma, assignment, and member access on a non-lvalue struct (6.5.3.4p7). A cast cannot produce a struct value, because a cast type must be scalar or void (6.5.5p2). Its lifetime ends at the end of the full expression. A decay of an array member creates a loan on the temporary. REJECT such a decay until temporaries exist.

### BC-LIFE-011 Jump past a declaration

Clause: 6.8.5.3p7, 6.8.6.1

```c
switch (n) {
    int *OWNER p = malloc(4);
    case 0: free(p); break;
}
```

Handling: REJECT through BC-LIFE-012. The jump skips the initializer, so `p` is indeterminate when it is used.

### BC-LIFE-012 Pointer read before it is assigned

Clause: 6.2.4p6, 6.7.11p10, 7.24.3.3, J.2(11), J.2(20)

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

Clause: 6.2.4p6, 6.7.11p10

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

Handling: REJECT `f` and ACCEPT `h`. An automatic declaration without an initializer is an uninit effect on its place at the Mid point of the declaration. A store, a bind or an initializer is an assign effect. A read at a Start point needs the place assigned on every incoming path. Uninit uses the moved state, so no new state is needed. A loop body and a VLA declaration create a new uninit object on each entry.

### BC-LIFE-017 Static storage starts as null

Clause: 6.7.11p11

```c
int *BORROW g;
void f(void) { static int *BORROW s; int *BORROW a = g; int *BORROW b = s; }
```

Handling: ACCEPT. Objects with static storage duration and no initializer are initialized to null pointers, so they count as assigned from program start.

### BC-LIFE-018 Partial initializers

Clause: 6.7.11p21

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

Handling: ACCEPT. Elements and members without an explicit initializer in a brace initializer are initialized as if static, so pointer ones become null and count as assigned. An empty initializer `= {}` (C23, and a Clang extension before C23) default-initializes the whole object, so a pointer or pointer-bearing object becomes null and counts as assigned.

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

Handling: REJECT the read of `b[3]`. The part of a `realloc` result beyond the old size is indeterminate, even when the old object came from `calloc`. With `Array[...]` places, bchk cannot tell old elements from new ones, so the whole array is uninit after a growing `realloc`, unless the size is provably not larger.

### BC-LIFE-022 ASSUME_INIT

Clause: 6.7.11

```c
void f(void) { int *BORROW p ASSUME_INIT; int v = *p; }
```

Handling: ASSUME. `ASSUME_INIT` (`assume_init`) marks a place as assigned without a store. It is a trusted claim, meant for memory that code outside the translation unit initializes. On a pointer, the claim also has to cover the pointee's lifetime, so the read is accepted on trust.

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
- Through a MUT_BORROW base, the place must hold a valid owner or null again before the borrow's last use and before the function returns. REJECT `take`, which leaves `s->p` moved. ACCEPT `swap`, which stores a new owner first.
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

Handling: TRACK. A store is a strong update only when the destination is one concrete place and the loan has exactly one target. A store to `Array[...]` or through a pointer with several targets is a weak update. It adds a possible value and keeps the moved or dropped state. In the example, `*a[0]` must be rejected, and the store `a[i] = ...` must be rejected as a possible leak. A move or drop of an element at a constant index, such as `free(a[0])`, marks `Array[...]` possibly moved, so a later `free(a[i])` with an unknown `i` is rejected as a possible double free.

### BC-OWN-012 Discarded owner

Clause: 6.3.2.2p2, 6.5.18p2, 6.8.4p2, 6.7.13.3p4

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

Handling: REJECT with `err_leak` for an owner of an allocated object. The object stays alive, but no pointer can drop it. For a BORROW or MUT_BORROW, the conversion is a use with no other effect.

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

Handling: TRACK the result by its destination, using the rules for a single value (BC-OWN-001, BC-OWN-006). For an OWNER destination, every arm must be an owner value or null, and the arm that runs moves. For a BORROW or MUT_BORROW destination, an owner arm issues the matching loan and a borrow arm copies its loans, and the result holds the union of the loans of both arms. A BORROW arm cannot feed a MUT_BORROW destination. A null arm adds no loan. In the example, `free(c ? own : brw)` must be rejected, because `brw` is a borrow arm for an OWNER destination. `int *BORROW r = c ? own : brw;` is accepted. The GNU form `a ?: b` gets the same handling.

### BC-OWN-021 Parameters of main

Clause: 5.1.2.3.2p2

```c
int main(int argc, char **OWNER argv) { free(argv[1]); return 0; }
int main2(int argc, char *MUT_BORROW *MUT_BORROW argv) { argv[1][0] = 'x'; return 0; }
```

Handling: REJECT an OWNER role on any level of `argv` or `envp`, and REJECT a drop of any value derived from them. The accepted form is `char *MUT_BORROW *MUT_BORROW argv`: a mutable borrow of an array of mutable borrows, because the standard makes the strings modifiable (5.1.2.3.2p2). The strings live until program exit.

### BC-OWN-022 One destroy function per type

Clause: 6.7.3.2, 7.24.3.3

```c
struct Node { int v; struct Node *OWNER next; };
DESTROY void node_free(struct Node *OWNER n) { if (n) { node_free(n->next); free(n); } }
DESTROY void node_free_fast(struct Node *OWNER n);
void f(struct Node *OWNER n) { free(n); }
```

Handling: REJECT a second `DESTROY` function for one type, here `node_free_fast`. REJECT `f`: once `struct Node` has a destroy function, an owner of it must be dropped through `node_free`, and plain `free` is rejected. The body of a destroy function is checked like any other: it must drop nested owners before it frees the object (BC-OWN-017).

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

Handling: ASSUME through BC-TOOL-011. With one destroy function per type, every allocator that returns an owner of a type must hand out objects that the type's destroy function accepts. `pool_get` here claims that `free` can destroy its result. If that is false, the pool must return a wrapper type with its own `DESTROY`, or return borrows (BC-OWN-025).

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

Handling: TRACK arena objects as borrows bounded by a shared borrow of the arena. Several results can be live at once, and `arena_destroy` needs the owner with no live loans, so the last store must be rejected. The allocator itself is trusted (ASSUME): its body hands out mutable borrows of disjoint chunks that it reaches through a shared borrow, and bchk cannot prove that the chunks are disjoint. Give it a summary, or keep its body outside the checked translation units. In both cases bchk trusts the body without checking it, as Rust trusts code inside an `unsafe` block.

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

Handling: TRACK. Arithmetic issues a new loan with the footprint `Array[...]` on the base array and checks it against live loans at that point. The example must be rejected. For an object outside an array, the footprint stays the object (6.5.7p8).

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

Handling: ACCEPT. Passing a mutable borrow to a parameter is an implicit reborrow that ends when the call returns.

### BC-LOAN-013 String literals

Clause: 6.4.5, J.2(32)

```c
char *MUT_BORROW t = "abc";
t[0] = 'x';
const char *BORROW ok = "abc";
```

Handling: TRACK a string literal as the address of a static read-only array. ACCEPT it as a BORROW. REJECT it as an OWNER or MUT_BORROW, and REJECT any write through a pointer that came from a literal. `__func__` gets the same handling.

### BC-LOAN-014 Lifetime bounds between places

Clause: 6.7.7.4, 7.26.5

```c
int *BORROW first(int *BORROW a LIFETIME_BOUND(return), int *BORROW b);
int *BORROW f(void) { int x; int y; return first(&x, &y); }
```

Handling: TRACK `LIFETIME_BOUND(target, ...)` on a parameter. It says that values derived from the parameter may flow into each target, so each target must not outlive the argument's loans. A target is `return`, the name of another parameter, or the name of a global. A parameter name stands for the places reached through that parameter. A global target is covered in BC-GLOB-006. The bare form `LIFETIME_BOUND` means `LIFETIME_BOUND(return)`.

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

Handling: ACCEPT `pick`, whose bound `a LIFETIME_BOUND(return)` is inferred from its body (BC-CALL-015). A bodiless declaration such as `pick2` has no inferred bound, so its result is trusted to point to a static object (BC-TOOL-011). Callers then get no loan on the argument from it.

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

Handling: ACCEPT both. A loan that flows through a bound stays live only while the target's contents can still be used. In `f`, nothing reads `v` after `x` ends. In `g`, the store `r = &glob` kills the flowed loan before the read. The subset facts must be location-sensitive, so a tie made at the call point does not force both sides to end at the same point.

### BC-LOAN-023 Mutable source frozen while the target holds it

Clause: 6.5.3.3, 6.2.4

```c
struct MVec { int *MUT_BORROW items[8]; size_t n; };
void mpush(struct MVec *MUT_BORROW v, int *MUT_BORROW m LIFETIME_BOUND(v));
void bad(struct MVec *MUT_BORROW v) { int x = 0; mpush(v, &x); x = 1; use(v); }
void ok(struct MVec *MUT_BORROW v) { int x = 0; mpush(v, &x); use(v); x = 1; }
```

Handling: REJECT `bad` with `err_mut_conflict` and ACCEPT `ok`. After the call, the mutable loan on `x` lives in `v`. The caller cannot use `x` until the last use of `v`'s contents. For a BORROW source, the caller may still read `x` but cannot write it while the loan is live.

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

Handling: TRACK. Each argument's loan flows into the other's object, so the subset graph has a cycle. The rules must terminate on cycles, which datalog does. After the call, each object is frozen while the other's contents are used. REJECT `f`, because it writes `p.peer` while the later read of `q.peer` keeps the mutable loan on `p` live. ACCEPT `g`, because the last use of `q.peer` comes before the write.

### BC-LOAN-026 Bounds forwarded through calls

Clause: 6.5.3.3

```c
void outer(struct Vec *MUT_BORROW v, int *BORROW item LIFETIME_BOUND(v)) { push(v, item); }
void bare(struct Vec *MUT_BORROW v, int *BORROW item) { push(v, item); }
int *BORROW via(int *BORROW a LIFETIME_BOUND(return)) { int *BORROW r; pick(&r, a); return r; }
```

Handling: ACCEPT all three. Inside a callee, a call to another bounded function creates a flow from the argument to the target. Declared bounds must permit every flow that the inner calls create, as in `outer` and `via`. `bare` declares no bound, so its contract `item LIFETIME_BOUND(v)` is inferred (BC-CALL-015). Flows compose: `a` reaches `r` through `pick`, then `r` reaches the result.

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

Handling: TRACK conservatively. A parameter target stands for every place reached through it, so the loan on `y` flows into both `p->a` and `p->b`. The example is rejected, which is a false positive. Targets that name fields, such as `p->a`, would remove it. The syntax admits only `return`, a MUT_BORROW parameter, a global and a pseudo-global (BC-LOAN-019).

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

Handling: TRACK both flows. The read of `*r` must be rejected through the `return` target, and any later read of `v`'s contents must be rejected through the `v` target.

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

Handling: REJECT an expression where one operand moves, frees, invalidates, mutably borrows or writes a place that a sibling operand reads, borrows or uses. The siblings are call arguments, operands of binary operators other than `&&`, `||`, `?:` and comma, assignment operands and initializer-list elements. Clang's CFG fixes one order, but C permits others, so the CFG order alone is not enough.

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

Handling: IGNORE the operands of `sizeof`, `typeof` and `typeof_unqual`, unless the operand has a variably modified type. Then it is evaluated, and every read and dereference in it produces events (BC-DECL-023). IGNORE in every case the operand of `alignof`, the controlling expression and unselected associations of `_Generic`, and the arguments of `__builtin_object_size` and `__builtin_dynamic_object_size`. None of these is ever evaluated. `f` and `g` are safe in this respect.

### BC-EXPR-005 Generic selection

Clause: 6.5.2.1

```c
int *BORROW r = _Generic(x, int: &a, default: &b);
```

Handling: TRACK only the selected association, through `getResultExpr()`. Clang's CFG has no case for `GenericSelectionExpr`, so it adds the controlling expression and every association as elements. Mark the controlling expression and the unselected subtrees, and emit no events for CFG elements inside them. Test a drop in the controlling expression, a drop in an unselected association and a move in the selected one.

### BC-EXPR-006 Casts that change the pointee type or the role

Clause: 6.3.2.3p7, 6.5.1p6, 7.24.3p1

```c
struct A { int *OWNER p; };
struct C { int *BORROW q; };
void *OWNER m = malloc(sizeof(struct A));
struct A *MUT_BORROW a = m;
struct C *BORROW c = m;
```

Handling: REJECT a pointer conversion, explicit or implicit, between two distinct complete object types that changes the pointee type beyond qualifiers. The exceptions are:

- the first conversion of an allocation result from `void *` to `T *`
- a conversion of an owner or borrow to `void *` that keeps the original type and place (BC-OWN-023), and the round trip back to that type
- an argument conversion at a call whose summary models the pre-conversion type, such as `free` and `memcpy` (BC-EXPR-007)

Check `CK_BitCast` and `CK_NoOp` on `ImplicitCastExpr` and `CStyleCastExpr`. Do not strip casts before this check.

A cast also converts roles, by the same rules as an assignment to a destination of the cast type. An OWNER cast type requires an owner value or null (BC-OWN-001). A BORROW or MUT_BORROW cast type issues the matching loan on an owner, or copies a borrow's loans, and a BORROW cannot become a MUT_BORROW. A cast type without a role keeps the operand's role. REJECT any other role change:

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

Handling: REJECT a conversion to a character pointer, `void *` or another type when the source pointee contains a pointer. This includes `uint8_t *` and implicit conversions at call arguments. Byte access is allowed only for objects whose types contain no pointers. Two conversions are exempt, because the summary sees the original type: an argument of a call whose summary models the pre-conversion pointee type, such as `free(s)` for a struct owner or `memcpy` under BC-LIB-009, and a conversion to `void *OWNER` that keeps the type (BC-OWN-023).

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

Handling: ACCEPT. Treat every `CK_NullToPointer` result as the null constant with no loan. A `nullptr_t` object carries no loans.

### BC-EXPR-012 Aggregate copy

Clause: 6.3.2.1p2, 6.5.3.3p4, 6.5.17.2p1, 6.7.11p14, J.2(51)

```c
struct S { int *OWNER p; int *BORROW q; int x; };
struct S a = { malloc(4), 0, 0 }, b;
b = a;
void sink(struct S s);
struct S dup(struct S s) { return s; }
```

Handling: TRACK a whole-struct copy like an `Array[...]` access. Each pointer field of the destination receives the union of the loans held by all pointer fields of the source. Ownership still moves per field: each OWNER and MUT_BORROW field of the source moves to its matching field in the destination, and the source becomes partly moved. BORROW fields copy. Apply this to assignment, initialization, by-value arguments, return and `memcpy` of identical types (BC-LIB-009). An overwritten owner field in the destination is a leak (BC-OWN-010). After `b = a` in the example, `a.p` is moved, so a later `free(a.p)` is a use after move (BC-EXPR-021). BC-EXPR-019 to BC-EXPR-023 cover the details.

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
struct S s = { .p = malloc(4), .p = NULL };
```

Handling: REJECT an initializer list that initializes one subobject twice when either initializer is not a constant. The standard leaves open whether the overridden initializer runs.

### BC-EXPR-015 Address constants in static initializers

Clause: 6.6p11

```c
extern int g[4];
static int *BORROW q = &g[1];
static int *BORROW r = g + 2;
static void (*fp)(void) = f;
```

Handling: TRACK the address constants of 6.6p9 to 6.6p12: a null pointer, a function designator, array and function decay, an lvalue that designates an object with static storage duration and is reached with `.`, `->`, `[]`, `*` and `&` without an access, such an address plus or minus an integer constant expression, a cast of an allowed form, and a conditional whose arms are all allowed forms. Object addresses produce static loans. Decode global and static initializers in this pass, and emit their loans and initial values. REJECT any other initializer form. A function designator stored this way is a plain value (BC-CALL-004), and only a call through it is checked (BC-CALL-003).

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

Handling: REJECT.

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

Handling: TRACK. Copying one field aliases exactly that field, with the ordinary rules for its role. `x` receives the loans of `s->q` only. A struct-typed field such as `in` is a whole-struct copy of that subtree only (BC-EXPR-012), so `t->in.r` receives the loans of `s->in` and of nothing else in `*s`. Copying `s->o` would be a move out of a place under a dereference (BC-OWN-009).

### BC-EXPR-020 Collapsed loans and mixed roles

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

Handling: REJECT, as a known false positive. The copy gives `b.m` the union of the loans of `a.q` and `a.m`, so `b.m` may hold the shared loan on `x`, and a write through it is a write through a possible shared loan. An optional refinement collapses loans only among fields with the same role. That would accept this example and stay sound.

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

Handling: TRACK. After the copy, `s.a` and `s.b` are separate places again. The strong store `s.a = &g` replaces the collapsed loans in `s.a`, so the read of `*s.a` is accepted. `s.b` still holds the collapsed loan on `x`, so the read of `*s.b` must be rejected.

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

Handling: REJECT. A struct value that passes through a parameter, a return, a temporary or a compound literal carries one collapsed loan set. After the call, `r.a` may hold the loan on `x`, so the read is rejected. This is less precise than per-field tracking, but it is sound, and it keeps struct rvalues to one origin each.

## 7. Control flow

### BC-FLOW-001 Noreturn function that returns

Clause: 6.7.13.7p4, J.2(68)

```c
[[noreturn]] void die(void) { }
void f(void) { int *OWNER p = malloc(4); free(p); die(); *p = 1; }
```

Handling: REJECT a function with a body and the noreturn attribute when its exit point is reachable from its entry. Clang's CFG cuts the path after every noreturn call, so code after the call is never checked.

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

Handling: TRACK `unreachable()` and `__builtin_unreachable()` as the end of a path, like a noreturn call. Checks before the call still apply.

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

Handling: TRACK `exit`, `abort`, `_Exit` and `quick_exit` as path ends with no edge to the function exit. `exit` does not end automatic objects of the callers. ACCEPT owners that are live at a termination call: leaks at program exit are allowed. A return from the initial call to `main` is equal to a call to `exit` (5.1.2.3.4p1), so owners that are live at that return are also allowed. C permits a recursive call to `main`, and a return from it is an ordinary return. REJECT calls to `main` and uses of its address in checked code, so that every return from `main` is a return from the initial call. Other checks still apply on the path to the call, and the README must state this policy.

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

Handling: TRACK each CFG element as two points, Start and Mid, with the edges Start to Mid and Mid to the Start of the next element. Start holds the element's uses: reads of operands, the read half of `++`, `--` and compound assignment, and the uses of call arguments. Mid holds the element's effects: stores, moves, new loans, kills, invalidations, drops, new owners, and the `GLOBALS` and `LIFETIME_BOUND` effects of a call.

- `free(p)` uses `p` at Start and invalidates loans on `*p` at Mid, so the call does not conflict with its own use.
- `realloc(q, 16)` uses `q` at Start. It is written in the form that BC-LIB-006 accepts. At Mid, it invalidates the loan in `b`, moves the old owner and creates the new one. The later read of `*b` must be rejected.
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

Handling: REJECT a call through a function pointer, unless the function pointer type carries a role contract.

### BC-CALL-004 Function address as a value

Clause: 6.3.2.1p4, J.2(25)

```c
static int cmp(const void *BORROW a, const void *BORROW b);
qsort(v, n, sizeof *v, cmp);
void (*fp)(void) = f;
```

Handling: ACCEPT a function designator as a value. Storing a function address has no temporal effect. The hazards are calls through it, which BC-CALL-003 rejects, and callees that keep or call it. So REJECT passing a function address to a function whose contract does not declare a callback contract for that parameter. A function with a body in the checked translation units has its calls checked there (BC-CALL-003). A summary or bodiless contract must declare the callback parameter roles and when the callback runs, or the call is rejected.

### BC-CALL-005 Casts between function types

Clause: 6.3.2.3p8, J.5.8

```c
void (*fp)(int *OWNER) = (void (*)(int *OWNER))borrow_only;
void *v = (void *)f;
```

Handling: REJECT casts that change a function pointer type, and casts between function pointers and object pointers.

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

Handling: REJECT a pointer argument, or an argument that contains a pointer, in the variadic part of any call, unless the callee summary has a clause for variadic arguments. The clause gives their role and says whether the callee keeps them.

### BC-CALL-008 printf and scanf families

Clause: 7.23.6.1p8, 7.23.6.2p12, J.2(170), J.2(173)

```c
printf("%n", &x);
scanf("%d", b);
sscanf(buf, "%p", &q);
```

Handling: REJECT while no summary exists. A summary needs a literal format string. It treats printf pointer arguments as shared reads, rejects `%n`, treats scanf pointer arguments as mutable borrows, and rejects `%p` in scanf formats.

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

Clause: 6.5.3.3p6, 6.7.7.4p14 (C17), Annex M

```c
int g();
void h(int *OWNER p) { g(p); }
int g(int *OWNER q) { free(q); return 0; }
void k(int *OWNER p) { other(p); }
int other();
```

Handling: TRACK in C17 and earlier. A call through a declaration without a prototype takes its contract from the declaration in the same redeclaration chain that has parameter information: a prototype or a definition, wherever it is in the translation unit. In `h`, the definition of `g` gives the parameter an OWNER role, so the call moves `p`. REJECT the call in `k`, because no declaration of `other` gives parameter information. Also REJECT a call whose argument count or argument roles do not match that declaration. Default argument promotions do not affect pointers.

### BC-CALL-014 K&R definitions

Clause: 6.9.2p6 (C17), Annex M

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
int *BORROW first(int *BORROW a LIFETIME_BOUND, int *BORROW b) { return b; }
```

Handling: ACCEPT a BORROW or MUT_BORROW result that points to a static object. A result that points to an argument's object must come from a parameter with a `return` bound, declared or inferred (BC-LOAN-014, BC-LOAN-016, BC-CALL-015). REJECT `first`, because it returns a loan from `b`, which has no `return` bound.

### BC-RET-006 Mutable borrow result at the call site

Clause: 6.5.3.3

```c
int *MUT_BORROW at(int *MUT_BORROW a LIFETIME_BOUND, size_t i);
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
int *BORROW fx(struct S *BORROW s LIFETIME_BOUND) { return &s->x; }
int *BORROW fp(struct S *BORROW s LIFETIME_BOUND) { return s->p; }
```

Handling: TRACK `fx` as a loan on the field `x` of the object behind `s`, bounded by the argument. TRACK `fp` as a copy of the borrow stored in the field. That borrow lives at least as long as the struct that holds it, so the bound on `s` is sound. A move of an OWNER field out of `*s` falls under BC-OWN-009.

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

Handling: TRACK a returned struct as a whole-struct copy (BC-EXPR-012). Its loans are collapsed, so every BORROW field of the result carries the loans of all its pointer fields, and each loan needs a static or lifetime-bound source. `mk` must be rejected for `p`. OWNER fields move to the caller one by one, and the caller must drop each of them.

### BC-RET-013 void pointer owner result

Clause: 6.3.2.3p1, 7.24.3

```c
void *OWNER make(size_t n);
void f(void) { struct T *OWNER t = make(sizeof *t); free(t); }
```

Handling: ACCEPT the first conversion of a `void *` owner result to `T *` (BC-EXPR-006). REJECT a later conversion of the same object to another type.

### BC-RET-014 Owner out-parameter

Clause: 6.5.3.3, 6.5.17.2

```c
void make(int *OWNER *MUT_BORROW out) { *out = malloc(4); }
void f(void) { int *OWNER p = NULL; make(&p); free(p); }
void g(void) { int *OWNER p = malloc(4); make(&p); free(p); }
```

Handling: TRACK a store through an owner out-parameter as a move of ownership into the caller's place. The callee cannot see the old value, so the contract requires that `*out` holds no live owner on entry. The caller must pass an empty place, which is a null or moved-from owner. ACCEPT `f`. REJECT `g`, because the old object in `p` leaks.

### BC-RET-015 Out-parameter not written on every path

Clause: 6.5.3.3, 6.2.4p6

```c
void maybe(int *OWNER *MUT_BORROW out, int c) { if (c) *out = malloc(4); }
void f(int c) { int *OWNER p; maybe(&p, c); free(p); }
```

Handling: TRACK whether a callee writes each out-parameter on every path, as part of its contract. If it may skip the write, the caller's place keeps its old state. `f` passes an uninit `p` and must be rejected through BC-LIFE-012. With `int *OWNER p = NULL;` it is safe.

### BC-RET-016 Taking an owner out of an out-parameter

Clause: 6.5.3.4p4

```c
int *OWNER take(int *OWNER *MUT_BORROW slot) { return *slot; }
```

Handling: REJECT through BC-OWN-009, unless a swap or replace summary does it. A plain read of `*slot` leaves two owners of one object.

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

Handling: REJECT an item that names something that is not an object with static storage duration, or a `drops` item on a global that holds no owner. Resolve names at the function declaration, including block-scope `extern` declarations (BC-DECL-027).

### BC-GLOB-013 Global owner state at function exit

Clause: 6.2.4p2, 7.24.3.3

```c
int *OWNER g_buf;
GLOBALS(drops(g_buf)) void leave_dangling(void) { free(g_buf); }
GLOBALS(drops(g_buf)) void reset(void) { free(g_buf); g_buf = NULL; }
```

Handling: REJECT `leave_dangling` and ACCEPT `reset`. Every global owner must hold a valid owner or null at the entry and exit of every function. A function with `drops(g)` must restore that state before it returns.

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

## 11. Library summaries

### BC-LIB-001 Summary binding

Clause: 6.9.1p5, 7.1.2p8, 7.1.3, J.2(104)

```c
static void free(void *p) { (void)p; }
static void *malloc(size_t n) { static char b[8]; return b; }
void f(void) { char *OWNER p = malloc(8); free(p); }
```

Handling: TRACK a summary on any declaration with external linkage, no body in the checked translation units, the summarized name and a matching signature, wherever it is declared. A program may declare `malloc` itself without including `<stdlib.h>` (7.1.4p2). The system-header location is used only for diagnostics. REJECT a user definition, with any linkage, of a name that has a summary, and compare signatures across files (BC-TOOL-008).

### BC-LIB-002 Builtin spellings

Clause: 7.1.4

```c
void *OWNER q = __builtin_malloc(4);
__builtin_memcpy(d, s, 4);
__builtin___memcpy_chk(d, s, 4, 4);
void *v = __builtin_assume_aligned(p, 8);
```

Handling: TRACK `__builtin_X` and `__builtin___X_chk` with the summary of `X`, found by `getBuiltinID()`. REJECT every other builtin except an allowlist of builtins with no pointer effect, such as `__builtin_expect`.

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

### BC-LIB-005 free

Clause: 7.24.3.3

```c
free(p);
free(NULL);
```

Handling: TRACK `free` as a drop of an owner of the `malloc` class. A null argument is valid and drops nothing.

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

Handling: TRACK `realloc` as a call that invalidates every loan on the old object and returns a new owner. The contents move to the new object, including nested owners, and the old object drops without the nested-owner check. On failure, the result is null and the old owner stays live. Model this with a null-test branch on the result. REJECT `p = realloc(p, n)` until that branch exists, because the failure path leaks. Only the elements up to the lesser of the old and new sizes move. If the pointee type contains owners and the new size may be smaller than the old one, REJECT the call. The owners in the discarded tail would never be dropped, and `Array[...]` cannot tell them apart from the kept ones. This applies in every C mode.

### BC-LIB-007 realloc with size zero

Clause: 7.24.3.7p3

```c
int *OWNER shrink(int *OWNER p, size_t n) { return realloc(p, n * sizeof *p); }
```

Handling: REJECT a `realloc` call on a non-null pointer unless the size is a nonzero constant expression or a form that bchk proves nonzero, such as a constant times `sizeof`. In C17 and earlier, `realloc(p, 0)` is implementation-defined. In C23 it is undefined behavior (7.24.3.7p3). The rejection applies in every mode. `realloc(NULL, n)` behaves like `malloc(n)` and needs no size check.

### BC-LIB-008 free_sized and free_aligned_sized

Clause: 7.24.3.4, 7.24.3.5

```c
void *OWNER q = malloc(10);
free_sized(q, 20);
```

Handling: TRACK `free_sized` and `free_aligned_sized` as drops by the destroy function `free` (BC-OWN-005). The size and alignment arguments need not match the request. A mismatch is spatial undefined behavior, which is out of scope, and an implementation may ignore the arguments (7.24.3.4 NOTE 1).

### BC-LIB-009 memcpy and memmove

Clause: 7.26.2.1, 7.26.2.3, J.2(36)

```c
int *OWNER o2;
memcpy(&o2, &b, sizeof o2);
struct S { int *OWNER p; };
memcpy(d, s, sizeof *d);
memmove(&a[1], &a[0], 3 * sizeof a[0]);
```

Handling: TRACK the pointee type of each argument before its conversion to `void *`, and the size argument. When neither type contains a pointer, the call is a read of the source and a write of the destination. When a type contains a pointer, ACCEPT the call only if both types are the same and the size is a whole number of elements of that type, written as a constant expression in `sizeof` of the type or of the object. Then treat it as a copy of that many elements: each element is a struct copy (BC-EXPR-012), and every owner in every copied source element moves. With an unknown element range, the elements are `Array[...]` and all of them move. REJECT a size that is not a whole number of elements, such as `sizeof s->p` for a struct, because a partial copy leaves fields indeterminate. Also REJECT an unknown size for pointer-bearing types. `memccpy` writes the destination like `memcpy`, so it gets the same checks, with an unknown copied length.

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

Handling: Every pointer argument is a use, whatever the size argument is, so the `memset` after `free` is rejected (BC-LIFE-013). ACCEPT a zero-size call when every pointer argument is live and assigned, such as the `fread`. The one exception is `strxfrm`, whose first argument may be null when the size is zero (7.26.4.5). Its summary reads `s2`, writes up to `n` bytes of `*s1`, and leaves `*s1` uninit when the result is `n` or more.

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

Handling: REJECT `tss_set`, which keeps its pointer in thread-specific storage after the call returns (BC-CALL-012). REJECT `strtok`, `wcstok`, `setvbuf` and `setbuf` until the summary parser supports lifetime bounds. Then TRACK each kept pointer as a lifetime bound to the object that keeps it. For `setvbuf` and `setbuf`, that is `buf LIFETIME_BOUND(stream)` with the stream parameter a MUT_BORROW (BC-LOAN-019). For `strtok`, it is `s LIFETIME_BOUND(return, @strtok)` with `s` a MUT_BORROW, because `strtok` writes null characters into `s` and returns a pointer into it. Every call has `writes(@strtok)` (BC-GLOB-006, BC-GLOB-016). `wcstok` gets a bound from `s` to `return` and to its context argument `ptr`, with `s` a MUT_BORROW.

### BC-LIB-017 FILE streams

Clause: 7.23.3p4, 7.23.5.1, 7.23.5.4, J.2(153)

```c
FILE *OWNER f = fopen("a", "r");
fclose(f);
int c = fgetc(f);
```

Handling: TRACK `fopen` and `tmpfile` as allocations of the `FILE` class and `fclose` as a drop of that class. Every other stream function borrows the stream. The example uses the stream after close and must be rejected. `freopen` does not consume its stream argument. Its stream parameter accepts an owner, a MUT_BORROW or a standard stream, and the call is a write that invalidates other loans on the stream. The result is the same stream or null. A failed call still closes the stream (7.23.5.4p4), so the caller must use the result as the new handle. `freopen("log.txt", "w", stdout)` is accepted.

### BC-LIB-018 Standard streams

Clause: 7.23.1p3, p4

```c
FILE *OWNER f = fopen("a", "w");
stdout = f;
fclose(stdout);
```

Handling: TRACK `stdin`, `stdout` and `stderr` as static BORROWs that cannot be dropped. REJECT assignment to them. Their header declarations need built-in roles, or bchk reports missing roles for them.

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

Handling: REJECT `fread`, `fgets`, `fscanf`, `sscanf` and every other summarized call that writes bytes through a `void *` or `char *` argument when the argument's type before conversion contains a pointer.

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

Handling: REJECT while no summary exists. A summary requires the callback to be a direct function designator with BORROW parameters, and requires that it does not write pointer-bearing globals. `qsort` moves elements, so it invalidates all element loans and moves owner elements as bytes.

### BC-LIB-023 assert

Clause: 7.2.2.1p2

```c
void f(int *BORROW p) { assert(p != 0); }
```

Handling: TRACK the assertion-failure function of the C library, such as `__assert_fail`, as a noreturn summary. ASSUME that verification uses the production setting of `NDEBUG`.

### BC-LIB-024 errno

Clause: 7.5

```c
int e = errno;
```

Handling: TRACK `errno` as a static `int` object. On glibc it expands to a call of `__errno_location`, so that function needs a summary that returns a static BORROW.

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

Handling: ACCEPT both under the single-threaded assumption, through a summary with no owner, loan, drop or store. `atomic_thread_fence` has no effect. `kill_dependency` returns its argument with the argument's role and place. An atomic type that contains a pointer, and an atomic builtin with a pointer argument, are rejected through BC-DECL-013.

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

Handling: TRACK a MUT_BORROW write of the destination at the first parameter of `sprintf`, `snprintf`, `vsprintf`, `vsnprintf` and every `strfrom` function. The destination is not moved or owned. The write conflicts with the live shared borrow `r`, so the example must be rejected. Apply BC-EXPR-007 and BC-LIB-020 when the destination's pointee contains a pointer. The variadic arguments follow BC-CALL-008.

### BC-LIB-029 Time functions that write a caller object

Clause: 7.29.2.3p2, 7.29.2.5p3, 7.29.2.6p2, 7.29.3.5p2

```c
void f(time_t *MUT_BORROW t) { time(t); }
void g(struct tm *MUT_BORROW tm) { const struct tm *BORROW r = tm; mktime(tm); int s = r->tm_sec; }
```

Handling: TRACK a MUT_BORROW of the pointer argument for each of these, with no kept pointer: `mktime` and `timegm` write `*timeptr`, `time` writes `*timer`, `timespec_get` and `timespec_getres` write `*ts`, and `strftime` writes `s`. In `g`, the write conflicts with the live shared borrow `r`, so the read must be rejected. `time(NULL)` is valid.
