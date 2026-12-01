# C23 edge cases for bchk

This document lists the C23 constructs and situations that bchk must handle to prove temporal memory safety. Each entry gives the expected handling. The source is the N3220 working draft of ISO/IEC 9899:2024. Clause numbers refer to that draft. Some entries cover Clang extensions that Clang accepts in C mode, because bchk sees them in the AST.

The list includes cases that the extractor or the README model already handles. Use it as a checklist when reviewing the model for completeness and as a source for test cases. Each entry can become one test or a small group of tests.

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

Clause: 6.7.7.4p13, 6.9.2

```c
int g();
void h(int *OWNER p) { g(p); }
int f(a) int a; { return a; }
```

Handling: REJECT any translation unit that is not compiled as C23. Before C23, `int g();` has no prototype, so arguments pass with no role contract, and K&R definitions are legal. Check `LangOptions` and reject `FunctionNoProtoType` declarations, K&R definitions and `isKNRPromoted()` parameters.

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

Handling: REJECT. Promote these warnings to errors: `-Wint-conversion`, `-Wint-to-pointer-cast`, `-Wincompatible-pointer-types`, `-Wincompatible-function-pointer-types`, `-Wimplicit-function-declaration`, `-Wstrict-prototypes` and `-Wreturn-type`. The AST checks in BC-EXPR-010 give a second guard.

### BC-TOOL-004 Unmodelled syntax nodes

Clause: 4p2, 5.1.1.3

```c
int f(int *BORROW p) { return ({ int t = *p; t; }); }
```

Handling: REJECT any `Stmt` class, `Expr` class, `CastKind`, builtin ID, `Decl` kind or attribute kind that the extractor does not model explicitly. bchk accepts a program when no error fact exists, so a silent skip in the decoder is a silent accept. The decoder must be default-deny.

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

Handling: TRACK. Emit a role signature for every external-linkage function, external object and struct tag with pointer fields. Compare the signatures across all input files and report `err_contract_mismatch` on a difference. As an alternative, ASSUME that all annotations come from one shared header and check that every translation unit includes it.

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

Handling: TRACK. Identify `static` globals, `static` functions and their parameters by translation unit and name. Two internal-linkage entities with the same name are distinct objects.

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

Handling: ASSUME. A summary or an annotated prototype of a function without a body is a trusted contract. bchk cannot check that the real body obeys it. The README must say this, and that a library linked without the same headers has no guarantee.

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
```

Handling: ACCEPT all four positions with the same meaning, as long as roles are declaration attributes. If roles move to `annotate_type`, each position names a different pointer level, and BC-DECL-005 applies.

### BC-DECL-004 Function pointer objects and parameters

Clause: 6.7.7.4, 6.3.2.1p4

```c
void apply(void (*fn)(int));
```

Handling: ACCEPT without a data role. A function pointer does not own or borrow an object. Exclude it from the role requirement with `isFunctionPointerType()`. Calls through it fall under BC-CALL-003.

### BC-DECL-005 Pointer to pointer

Clause: 6.7.7.2

```c
int main(int argc, char OWNER **argv);
void f(int *OWNER *MUT_BORROW out);
```

Handling: TRACK a role per pointer level with `annotate_type`, or REJECT multi-level pointers whose inner levels carry no role. A declaration attribute gives a role only to the outer level.

### BC-DECL-006 Arrays of pointers

Clause: 6.7.7.3p7

```c
void f(void) { int x; int *a[1]; a[0] = &x; }
void g(int *OWNER a[]);
```

Handling: REJECT an array of pointers without a role on its elements. A parameter of array type is adjusted to a pointer, so `int *OWNER a[]` is a pointer to pointer and BC-DECL-005 applies to it. Test the adjusted type.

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

Handling: REJECT. Clang creates unnamed parameters with no attributes for `consume`, so its pointer parameter has no role. Run the missing-role check on synthesized parameters of declarations without a body.

### BC-DECL-011 Return-value role

Clause: 6.7.7.4, 6.9.2

```c
OWNER char *make(void);
char *find(char *BORROW s);
```

Handling: TRACK the role of a pointer return type from the function declaration. REJECT a pointer return type without a role. Section 9 lists what each return role means at the `return` statement and at the caller.

### BC-DECL-012 Unions

Clause: 6.7.3.2p18

```c
union U { int x; float f; };
void f(void) { union V { int x; }; }
typedef union { int a; } T;
struct S { union { int *p; long n; }; };
```

Handling: REJECT every union type: at file scope, in a function body, behind a typedef, as a named member and as an anonymous member of a struct. The type walk must look inside struct fields and array elements.

### BC-DECL-013 Atomic types and operations

Clause: 6.2.5p25, 6.7.3.5p4, 7.17

```c
struct S { _Atomic(int *) p; };
_Atomic int *a[2];
_Atomic(int *) f(void);
static atomic_flag fl = ATOMIC_FLAG_INIT;
```

Handling: REJECT any `AtomicType` reachable from a variable, field, array element, pointee level, parameter, return type, cast, compound literal, `sizeof` operand or typedef. Also REJECT `AtomicExpr`, the casts `CK_AtomicToNonAtomic` and `CK_NonAtomicToAtomic`, `atomic_flag`, and builtins whose names start with `__atomic_`, `__sync_` or `__c11_atomic_`.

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

Handling: TRACK a block-scope `constexpr` object as an automatic object. The example returns a dangling pointer and must be rejected. Treat a `ConstantExpr` wrapper as transparent.

### BC-DECL-018 Tag scope and type identity

Clause: 6.2.1p7, 6.7.3.4p9

```c
struct S { int x; };
void f(void) {
    struct S { int *OWNER p; };
    struct S s;
}
```

Handling: TRACK. Identify type symbols by the canonical `TagDecl`, because two distinct types can print as the same name. Keep the printed name for display only.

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

Handling: REJECT `free` or any drop summary on an owner of an incomplete type or of `void *`, unless the type has a destroy contract. An incomplete type may hold owners that would leak. The pointer-containment check needs a third answer, "unknown".

### BC-DECL-021 Flexible array members

Clause: 6.7.3.2p20 to p25

```c
struct s { size_t n; int *OWNER d[]; };
void f(struct s *MUT_BORROW a, struct s *MUT_BORROW b) { *a = *b; }
```

Handling: TRACK the trailing elements as the place `index(d, ANY)` and include them in the drop obligation of the base object. A struct copy does not copy the flexible member. REJECT a flexible array of pointers until this exists.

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

Handling: REJECT a non-constant size expression that contains a call, an assignment, an increment or another side effect. Check every place a variably modified type can appear: declarations, typedefs, casts, `sizeof`, `typeof`, compound literals and parameters. Walk the whole type of each one. Plain reads of locals are allowed.

### BC-DECL-024 Implementation-defined attributes

Clause: 6.7.13.1p2, 6.7.1p10

```c
extern int *OWNER h __attribute__((alias("g")));
__attribute__((constructor)) void init(void);
void f(void) { int *p [[gnu::cleanup(drop)]] = 0; }
```

Handling: REJECT every attribute outside an allowlist, checked by `attr::Kind`. The allowlist holds `deprecated`, `maybe_unused`, `nodiscard`, `fallthrough`, `noreturn`, `_Noreturn`, `lifetimebound`, `unused`, and `annotate` with a `bc_` tag. The rejected set includes `alias`, `ifunc`, `weak`, `constructor`, `destructor`, `cleanup`, `section`, `transparent_union`, `returns_twice`, `interrupt` and asm labels.

### BC-DECL-025 unsequenced and reproducible

Clause: 6.7.13.8, J.2(83)

```c
[[unsequenced]] void drop(int *OWNER p);
void f(int *OWNER p) { drop(p); drop(p); }
```

Handling: REJECT `[[unsequenced]]` and `[[reproducible]]` on a function with a pointer parameter or a pointer result. A false assertion lets the compiler merge or reorder calls that free memory.

### BC-DECL-026 Attributes and declarations with no temporal effect

Clause: 6.7.11, 6.7.12, 6.7.13

```c
static_assert(sizeof(int) == 4);
[[nodiscard]] int f(void);
alignas(16) int buf[4];
```

Handling: IGNORE `static_assert`, `alignas`, `[[nodiscard]]`, `[[maybe_unused]]`, `[[deprecated]]` and `[[fallthrough]]`. Unwrap `AttributedStmt` when walking statements.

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
```

Handling: REJECT. C23 has no implicit declarations, and Clang reports an error.

### BC-DECL-030 Tentative definitions and repeated declarations

Clause: 6.9.3p2

```c
int *OWNER g;
int *OWNER g;
extern int *OWNER g;
```

Handling: TRACK one place and one `global_var` fact for all declarations of `g`.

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

Handling: REJECT with `err_static_borrow_esc`. A static local has static storage duration. Classify places with `hasGlobalStorage()`, emit no lifetime end for static locals, and identify them by function and name. Returning the address of a static local may stay a false positive.

### BC-LIFE-007 Static objects that hold pointers across calls

Clause: 6.9.3p2

```c
int *OWNER g;
void b(void) { free(g); }
void c(void) { b(); b(); }
```

Handling: REJECT non-const objects with static storage duration that contain owners or mutable borrows, unless functions carry contracts that say how they change those objects. The interim allowed form is a `const` BORROW pointer initialized with an address constant.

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

Handling: TRACK one place per compound literal. Its lifetime ends at the end of the innermost enclosing block. The body of an `if`, `else`, `while`, `do`, `for` or `switch` is a block even without braces. Emit the lifetime end on every exit edge. A literal in a loop is a new object on each iteration.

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

Handling: TRACK a temporary place for every struct or union rvalue: call result, `?:`, comma, assignment and cast. Its lifetime ends at the end of the full expression. A decay of an array member creates a loan on the temporary. REJECT such a decay until temporaries exist.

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

Clause: 6.2.4p6, 6.7.11p10, 7.24.3.5, J.2(10)

```c
void f(void) { int *OWNER p; free(p); }
void g(void) { int *BORROW q; int v = *q; }
struct S { int *OWNER a; };
void h(void) { struct S *OWNER s = malloc(sizeof *s); free(s->a); free(s); }
```

Handling: REJECT a read of a pointer-bearing place that is not definitely assigned on every path. The model puts initialization out of scope, but an indeterminate pointer has no origin and no loan, so these cases otherwise pass. Memory from `malloc` is indeterminate, and memory from `calloc` holds null pointers only on common platforms.

### BC-LIFE-013 Use of a dead pointer value without a dereference

Clause: 6.2.4p2, J.2(9)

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

## 4. Ownership and provenance

### BC-OWN-001 Allowed sources of an owner

Clause: 6.5.4.2p3, 6.7.11p5

```c
int x;
int *OWNER a = &x;
char *OWNER s = "abc";
int *OWNER m = malloc(4);
int *OWNER b = &*m;
```

Handling: REJECT an owner initialized or assigned from anything except an allocation summary result, a move from another owner or a null constant. In the example, `a`, `s` and `b` must be rejected. The README example `OWNER s* own = &example;` contradicts this rule.

### BC-OWN-002 Free of an object that was not allocated

Clause: 6.2.4p1, 7.24.3.3p2, J.2(184)

```c
void f(void) { int x = 0; int *OWNER p = &x; free(p); }
```

Handling: REJECT. Track a storage class for every owned object: static, automatic, allocated, literal or temporary. A drop summary accepts only allocated objects.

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

Handling: REJECT. Each allocation summary names a class and each drop summary names the class it accepts. `free` accepts `malloc`, `calloc`, `realloc` and `aligned_alloc`. `fclose` accepts `FILE`.

### BC-OWN-006 Use after move

Clause: 6.3.2.1p2

```c
int *OWNER a = malloc(4);
int *OWNER b = a;
*a = 1;
```

Handling: REJECT with `err_use_after_move`. A read of an owner place for assignment, initialization, a call argument or a return is a move.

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
```

Handling: REJECT a move out of a place under a dereference or an index, unless a replace or swap summary does it. Otherwise `s->p` and the returned owner both own the object.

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

Handling: TRACK. A store is a strong update only when the destination is one concrete place and the loan has exactly one target. A store to `Array[...]` or through a pointer with several targets is a weak update. It adds a possible value and keeps the moved or dropped state. In the example, `*a[0]` must be rejected, and the store `a[i] = ...` must be rejected as a possible leak.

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

Handling: REJECT with `err_leak` for an owner of an allocated object. The object stays alive, but no pointer can drop it. For a BORROW or MUT_BORROW, the conversion is a use with no other effect. The README says this conversion ends the object, which hides the leak.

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

Handling: TRACK the result as the union of the loans of both arms. A move happens only on the path of the arm that runs. REJECT a result that mixes an owner arm with a borrow arm. A null arm adds no loan. The GNU form `a ?: b` gets the same handling.

### BC-OWN-021 Parameters of main

Clause: 5.1.2.3.2p2

```c
int main(int argc, char OWNER **argv) { free(argv[1]); return 0; }
```

Handling: REJECT an OWNER role on `argv`, `envp` or their elements, and REJECT a drop of any value derived from them. `argv` is a mutable borrow, and its strings are static borrows.

## 5. Borrows and loans

### BC-LOAN-001 Address-of

Clause: 6.5.4.2p3

```c
int x = 0;
int *BORROW b = &x;
int *MUT_BORROW m = &x;
```

Handling: TRACK a loan on `x` for each `&x`. The role of the destination gives the loan kind. The example has a shared and a mutable loan live at once and must be rejected.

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

Handling: TRACK `++`, `--` and compound assignment as a read and a write of the operand at the operator element. Clang gives these operands no `LValueToRValue` cast, so the read needs its own event. The example must be rejected.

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
```

Handling: ACCEPT `a` and `b`, because the constant indices differ. REJECT `c`, because a dynamic index is `Array[...]` and conflicts with every index.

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

### BC-LOAN-014 Lifetime-bound results

Clause: 6.7.7.4, 7.26.5

```c
int *BORROW first(int *BORROW a LIFETIME_BOUND, int *BORROW b);
int *BORROW f(void) { int x; int y; return first(&x, &y); }
```

Handling: TRACK `lifetimebound` per parameter. The result keeps the loans of the marked arguments alive and is bounded by them. The example must be rejected. The attribute is on the parameter declaration. `fd->hasAttr<LifetimeBoundAttr>()` does not find it.

### BC-LOAN-015 Address of a dereference

Clause: 6.5.4.2p3

```c
int *BORROW b = &*p;
int *BORROW c = &p[2];
```

Handling: TRACK `&*e` as a copy of `e` and `&e[i]` as `e + i`. Neither is an access to the pointee.

### BC-LOAN-016 Borrow returned without a bound

Clause: 6.2.4p2

```c
int *BORROW pick(int *BORROW a) { return a; }
```

Handling: REJECT a returned borrow that is not tied to a parameter by `lifetimebound`, and is not a static object.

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

Handling: TRACK the write and the bind or store event at the assignment operator, after all operand elements. The left-hand dereference is an address computation. The example must be rejected.

### BC-EXPR-004 Unevaluated operands

Clause: 6.5.4.4p2, 6.5.2.1p3

```c
int f(int *OWNER p) { free(p); return sizeof *p; }
int g(int *OWNER p) { return _Generic(0, int: 0, default: (free(p), 1)); }
```

Handling: IGNORE operands of `sizeof`, `alignof` and `typeof`, and the unselected associations of `_Generic`. They produce no events unless the operand has a variably modified type (BC-DECL-023). `f` and `g` are safe in this respect.

### BC-EXPR-005 Generic selection

Clause: 6.5.2.1

```c
int *BORROW r = _Generic(x, int: &a, default: &b);
```

Handling: TRACK only the selected association, through `getResultExpr()`.

### BC-EXPR-006 Casts that change the pointee type

Clause: 6.3.2.3p7, 6.5.1p6, 7.24.3p1

```c
struct A { int *OWNER p; };
struct C { int *BORROW q; };
void *OWNER m = malloc(sizeof(struct A));
struct A *MUT_BORROW a = m;
struct C *BORROW c = m;
```

Handling: REJECT a pointer conversion, explicit or implicit, that changes the pointee type beyond qualifiers. The exceptions are the first conversion of an allocation result from `void *` to `T *`, and a `void *` round trip that keeps the place. Check `CK_BitCast` and `CK_NoOp` on `ImplicitCastExpr` and `CStyleCastExpr`. Do not strip casts before this check.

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

Handling: REJECT a conversion to a character pointer, `void *` or another type when the source pointee contains a pointer. This includes `uint8_t *` and implicit conversions at call arguments. Byte access is allowed only for objects whose types contain no pointers.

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

Handling: TRACK a struct copy as one event per pointer field. Owner and MUT_BORROW fields move out of the source, which becomes partly moved. BORROW fields copy. Apply this to assignment, initialization, by-value arguments and return. An overwritten owner field is a leak (BC-OWN-010). REJECT these copies for types that contain pointers until the field model exists.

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

Handling: TRACK a closed grammar: `&obj`, `&obj.f`, `&a[k]`, array decay, a function designator, addition or subtraction of an integer constant, null and casts. These produce static loans. REJECT any other initializer form.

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

Handling: ACCEPT the noreturn attribute on a function without a body only when the function has a summary. Emit `fn_noreturn` for declarations as well as definitions.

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

Clause: J.5.10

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

Handling: REJECT every function with `ReturnsTwiceAttr`, every builtin in the setjmp and longjmp family (`__builtin_setjmp`, `__builtin_longjmp`), and the names `setjmp`, `_setjmp`, `sigsetjmp`, `longjmp`, `_longjmp` and `siglongjmp`. Also REJECT objects of type `jmp_buf` and `sigjmp_buf`. The ban must hold even if a user writes a summary.

### BC-FLOW-008 Program termination

Clause: 5.1.2.3.4p1, footnote 7, 7.24.4

```c
void f(void) { int *OWNER p = malloc(4); if (!p) exit(1); free(p); }
```

Handling: TRACK `exit`, `abort`, `_Exit` and `quick_exit` as path ends with no edge to the function exit. `exit` does not end automatic objects of the callers. The README must state whether owners that are live at a termination call count as leaks.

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

## 8. Calls and entry points

### BC-CALL-001 Direct call to a function in the translation unit

Clause: 6.5.3.3

```c
void take(int *OWNER p) { free(p); }
void f(void) { int *OWNER p = malloc(4); take(p); *p = 1; }
```

Handling: TRACK the callee contract from its declared roles. The example moves `p` into `take` and must be rejected for the later use.

### BC-CALL-002 Call to a function without a body or summary

Clause: 6.7.7.4p5, 6.9.1p5

```c
void ext(int *BORROW p);
void f(void) { int x = 0; ext(&x); }
```

Handling: REJECT at the call site with `err_unbodied_fn`. Derive the error from the call, because a prototype that is never called must not produce an error. This also removes the errors for every prototype in an included header.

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

Handling: REJECT a function designator used as anything except the callee of a direct call, unless the receiving summary declares the callback contract. The contract fixes the callback parameter roles and says when the callback runs.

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

Handling: REJECT `signal`, `sigaction`, `sigset` and `raise` by name, whether or not a summary exists. Also REJECT `__attribute__((interrupt))`.

### BC-CALL-010 Exit handlers

Clause: 5.1.2.3.4p1, 7.24.4.4

```c
int *OWNER g;
void bye(void) { free(g); }
int main(void) { g = malloc(4); atexit(bye); free(g); return 0; }
```

Handling: REJECT `atexit` and `at_quick_exit` by name. Handlers run after `main` returns, outside every call path that bchk sees.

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

Handling: REJECT all of `<threads.h>` by name: `thrd_*`, `mtx_*`, `cnd_*`, `tss_*` and `call_once`, and the types `thrd_t`, `mtx_t`, `cnd_t`, `tss_t` and `once_flag`. Also REJECT `pthread_create` and the rest of its family. The ban must hold even if a user writes a summary.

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

Handling: ACCEPT a BORROW or MUT_BORROW result that points to a static object. A result that points to an argument's object must come from a parameter marked `LIFETIME_BOUND` (BC-LOAN-014, BC-LOAN-016). REJECT `first`, because it returns a loan from `b`, which has no mark.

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
```

Handling: TRACK. A declaration attribute on a function attaches to the `FunctionDecl`, so `OWNER` reads as a function attribute and the extractor must take it as the return role. REJECT a multi-level pointer result such as `c` without a role per level (BC-DECL-005). A function pointer result needs no data role (BC-DECL-004).

### BC-RET-012 Struct result with pointer fields

Clause: 6.8.7.5p3, 6.7.11p14

```c
struct S { int *BORROW p; int *OWNER o; };
struct S mk(void) { int x = 0; struct S s = { &x, malloc(4) }; return s; }
```

Handling: TRACK each pointer field of a returned struct with its own role. BORROW fields need a static or lifetime-bound source, so `mk` must be rejected for `p`. OWNER fields move to the caller, and the caller must drop them (BC-EXPR-012). REJECT struct results with pointer fields until the field model exists.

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

Handling: TRACK whether a callee writes each out-parameter on every path, as part of its contract. If it may skip the write, the caller's place keeps its old state. `f` passes an indeterminate `p` and must be rejected through BC-LIFE-012. With `int *OWNER p = NULL;` it is safe.

### BC-RET-016 Taking an owner out of an out-parameter

Clause: 6.5.3.4p4

```c
int *OWNER take(int *OWNER *MUT_BORROW slot) { return *slot; }
```

Handling: REJECT through BC-OWN-009, unless a swap or replace summary does it. A plain read of `*slot` leaves two owners of one object.

### BC-RET-017 Borrow out-parameter

Clause: 6.5.3.3, 6.2.4p2

```c
void pick(int *BORROW *MUT_BORROW out, int *BORROW a) { *out = a; }
void local(int *BORROW *MUT_BORROW out) { int x = 0; *out = &x; }
void stat(int *BORROW *MUT_BORROW out) { static int s; *out = &s; }
```

Handling: ACCEPT `stat`. REJECT `local` through BC-LIFE-004. REJECT `pick` until a contract can say that the borrow stored in `*out` may come from `a`. `LIFETIME_BOUND` relates only the return value to parameters, so the model needs a parameter-to-parameter bound for this case.

### BC-RET-018 Two out-parameters for the same place

Clause: 6.5.3.3, J.2(43)

```c
void two(int *OWNER *MUT_BORROW a, int *OWNER *MUT_BORROW b);
void f(void) { int *OWNER p = NULL; two(&p, &p); }
```

Handling: REJECT through BC-LOAN-011. Two mutable borrows of `p` are live in one call.

## 10. Library summaries

### BC-LIB-001 Summary binding

Clause: 6.9.1p5, 7.1.2p8, 7.1.3, J.2(104)

```c
static void free(void *p) { (void)p; }
static void *malloc(size_t n) { static char b[8]; return b; }
void f(void) { char *OWNER p = malloc(8); free(p); }
```

Handling: TRACK a summary only on a function with external linkage, no body in the translation unit, a declaration in a system header and a matching signature. REJECT a user definition, with any linkage, of a name that has a summary.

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

Handling: TRACK the result as a new owner of an allocated object. The result may be null.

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

Handling: TRACK `realloc` as a call that invalidates every loan on the old object and returns a new owner. The contents move to the new object, including nested owners, and the old object drops without the nested-owner check. On failure, the result is null and the old owner stays live. Model this with a null-test branch on the result. REJECT `p = realloc(p, n)` until that branch exists, because the failure path leaks.

### BC-LIB-007 realloc with size zero

Clause: 7.24.3.7p3

```c
int *OWNER shrink(int *OWNER p, size_t n) { return realloc(p, n * sizeof *p); }
```

Handling: REJECT a `realloc` call unless the size is a nonzero constant expression or a form that bchk proves nonzero, such as a constant times `sizeof`. The behavior of `realloc(p, 0)` is implementation-defined.

### BC-LIB-008 free_sized and free_aligned_sized

Clause: 7.24.3.4, 7.24.3.5

```c
void *OWNER q = malloc(10);
free_sized(q, 20);
```

Handling: REJECT until the summaries track the allocator class and the requested size.

### BC-LIB-009 memcpy and memmove

Clause: 7.26.2.1, 7.26.2.3, J.2(36)

```c
int *OWNER o2;
memcpy(&o2, &b, sizeof o2);
struct S { int *OWNER p; };
memcpy(d, s, sizeof *d);
memmove(&a[1], &a[0], 3 * sizeof a[0]);
```

Handling: TRACK the pointee type of each argument before its conversion to `void *`. When neither type contains a pointer, the call is a read of the source and a write of the destination. When a type contains a pointer, ACCEPT the call only if both types are the same, and treat it as a struct copy (BC-EXPR-012). Otherwise REJECT it.

### BC-LIB-010 memset and memset_explicit

Clause: 7.26.6.1, 7.26.6.2

```c
int *OWNER p = malloc(4);
memset(&p, 0, sizeof p);
memset(&q, 0xff, sizeof q);
```

Handling: TRACK a call with the literal value `0` on a pointer-bearing object as null stores to every pointer field, with the overwrite rule of BC-OWN-010. The first call in the example leaks. REJECT any other value when the destination contains a pointer.

### BC-LIB-011 Calls with a size of zero

Clause: 7.26.1p3

```c
free(p);
memset(p, 0, 0);
```

Handling: REJECT. Every pointer argument is a use, whatever the size argument is.

### BC-LIB-012 Results that alias an argument

Clause: 7.26.2.1p3, 7.26.3, 7.29.3p1

```c
char *OWNER a = malloc(8);
char *OWNER b = strcpy(a, "x");
free(a);
free(b);
```

Handling: TRACK the result of `memcpy`, `memmove`, `memset`, `strcpy`, `strncpy`, `strcat`, `strncat`, `gmtime_r` and `localtime_r` as a derived loan of the named argument, with that argument's role. The result is never a new owner.

### BC-LIB-013 Search functions

Clause: 7.26.5, 7.24.5.1p5

```c
char *g(void) { char buf[8] = "ab"; return strchr(buf, 'a'); }
void f(const char *BORROW s) { char *MUT_BORROW m = strchr(s, 'x'); *m = 'y'; }
```

Handling: TRACK the result of `strchr`, `strrchr`, `strstr`, `strpbrk`, `memchr` and `bsearch` as a loan on the searched argument with its role. The C signature removes `const`, so take the role from the argument. Both examples must be rejected.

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

Handling: REJECT, or TRACK each result as a BORROW of a named hidden static object. A later call to any function in the same group invalidates earlier loans on that object. The groups are `getenv` with `setenv` and `putenv`, `strerror`, `setlocale` with `localeconv`, the set `localtime`, `gmtime`, `ctime` and `asctime`, and `tmpnam(NULL)`. Prefer the `_r` forms of the time functions.

### BC-LIB-016 Functions that keep a pointer after they return

Clause: 7.23.5.6p2, 7.26.5.9p4, J.2(157), J.2(199)

```c
int main(void) { char buf[BUFSIZ]; setvbuf(stdout, buf, _IOFBF, sizeof buf); return 0; }
char *BORROW t = strtok(s, " ");
free(s);
strtok(NULL, " ");
```

Handling: REJECT `strtok`, `wcstok`, `setvbuf`, `setbuf` and `tss_set` until summaries can say that a call keeps an argument. Such a summary must tie the loan on the kept pointer to the object that keeps it.

### BC-LIB-017 FILE streams

Clause: 7.23.3p4, 7.23.5.1, 7.23.5.4, J.2(153)

```c
FILE *OWNER f = fopen("a", "r");
fclose(f);
int c = fgetc(f);
```

Handling: TRACK `fopen` and `tmpfile` as allocations of the `FILE` class and `fclose` as a drop of that class. Every other stream function borrows the stream. The example uses the stream after close and must be rejected. `freopen` consumes its stream argument and returns the same stream or null.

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

Handling: REJECT `fread`, `fgets`, `fscanf`, `sscanf` and the other library calls that write bytes through `void *` or `char *` when the argument's type before conversion contains a pointer.

### BC-LIB-021 strtol and endptr

Clause: 7.24.1.7

```c
char *BORROW g;
void f(void) { char buf[8] = "12x"; strtol(buf, &g, 10); }
```

Handling: TRACK the store through `endptr` as a pointer derived from `nptr` with the role of `nptr`. The example stores a pointer into a local array in a global and must be rejected. A null `endptr` is valid.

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

Handling: TRACK `errno` as a static `int` object. Its expansion is often a call to a library function, which needs a summary that returns a static BORROW.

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

Handling: REJECT through BC-DECL-013. These names come from `<stdatomic.h>`, which bchk bans.
