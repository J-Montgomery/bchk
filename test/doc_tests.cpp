#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "test_utils.hpp"

using namespace test;

namespace {

const std::string doc_include_str = default_include_str +
                                    "#include <stddef.h>\n"
                                    "#include <stdlib.h>\n"
                                    "#include <stdio.h>\n"
                                    "#include <string.h>\n"
                                    "#include <time.h>\n"
                                    "#include <wchar.h>\n"
                                    "#include <stdatomic.h>\n"
                                    "#include <setjmp.h>\n"
                                    "#include <signal.h>\n"
                                    "#include <assert.h>\n"
                                    "#include <errno.h>\n"
                                    "#include <stdarg.h>\n"
                                    "#include <stdbool.h>\n"
                                    "#include <stdint.h>\n"
                                    "#include <threads.h>\n";

Report analyzeModeWithSystemSummaries(const std::string &source,
                                      const std::vector<std::string> &flags) {
    std::vector<std::string> paths;
    paths.reserve(system_summaries.size());
    for (std::string_view summary : system_summaries) {
        paths.emplace_back(summary);
    }
    return analyzeSrcString(default_include_str + source, flags, paths,
                            "system");
}

} // namespace

TEST(DocEdgeCases, BC_TOOL_002_ClangErrors) {
    expectRejected("void f(int n) { goto L; { int a[n]; L: a[0] = 0; } }",
                   "err_extract", doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_003_ConstraintViolationWarnings) {
    expectRejected("int *OWNER p = 4096; long v = p;", "err_cast",
                   doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_004_UnmodelledSyntax) {
    expectRejected("int f(int *BORROW p) { return ({ int t = *p; t; }); }",
                   "err_extract", doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_005_ToolMacroGuard) {
    expectRejected("#undef BORROW\nvoid f(int *BORROW p) { (void)p; }",
                   "err_ptr_missing_role", doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_006_LibraryNameRedefinition) {
    expectRejected("#define free(p) ((void)0)\n"
                   "void f(void) { int *OWNER p = malloc(4); free(p); }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_007_Pragmas) {
    expectSafe("#pragma weak helper\n", doc_include_str, true);
    expectSafe("#pragma redefine_extname helper_impl free\n", doc_include_str,
               true);
    expectSafe("#pragma omp parallel for\n", doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_008_RoleAgreementAcrossTranslationUnits) {
    expectRejected("void f(int *BORROW p); void f(int *OWNER p);",
                   "err_role_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_009_InternalLinkageNames) {
    expectSafe("static int *OWNER g;"
               "void f(void) { static int *BORROW g; (void)g; }",
               default_include_str, false);
}

TEST(DocEdgeCases, BC_TOOL_010_NonStaticInlineDefinitions) {
    expectSafe("inline int *BORROW get(int *BORROW p) { return p; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_011_TrustedExternalContracts) {
    expectSafe("void keep(int *BORROW p);"
               "void f(void) { int x = 0; keep(&x); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_012_SystemHeaders) {
    expectSafe("#include <stdio.h>\n"
               "int main(void) {"
               " FILE *OWNER f = fopen(\"a\", \"r\");"
               " if (!f) return 1; fclose(f); return 0; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_TOOL_013_TemporalGuaranteeConditions) {
    expectSafe("void external(int *BORROW p);"
               "void f(void) { int x = 0; external(&x); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_001_PointerParameterWithoutRole) {
    expectRejected("int f(char *ptr) { return 0; }", "err_ptr_missing_role",
                   doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_003_RoleAnnotationPosition) {
    expectRejected("int f(OWNER char *a);", "err_extract", doc_include_str,
                   true);
    expectRejected("int f(char *d OWNER);", "err_extract", doc_include_str,
                   true);
    expectSafe("int g(char *OWNER *BORROW pp);", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_004_FunctionPointerObjectsAndParameters) {
    expectSafe("void apply(void (*fn)(int));", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_005_PointerToPointer) {
    expectSafe("void f(int *OWNER *MUT_BORROW out);"
               "void g(int **MUT_BORROW out);"
               "typedef int *OWNER owned_int;"
               "void k(owned_int *BORROW p);",
               doc_include_str, true);
    expectRejected("void h(int *OWNER *p);", "err_ptr_missing_role",
                   doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_007_PointerFieldsInStructs) {
    expectRejected("struct Node { int value; struct Node *next; };",
                   "err_ptr_missing_role", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_011_ReturnValueRole) {
    expectSafe("char *OWNER make(void);", doc_include_str, true);
    expectRejected("char *find(char *BORROW s);", "err_ptr_missing_role",
                   doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_012_Unions) {
    expectRejected("struct S { union { int *p; long n; }; };",
                   "err_banned_decl", doc_include_str, true);
    expectSafe("union U { int x; float f; };", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_013_AtomicTypes) {
    expectRejected("struct S { _Atomic(int *) p; };", "err_banned_decl",
                   doc_include_str, true);
    expectSafe("_Atomic int counter; static atomic_flag fl = ATOMIC_FLAG_INIT;",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_014_ThreadStorageDuration) {
    expectRejected("thread_local int *OWNER t;", "err_banned_decl",
                   doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_020_IncompleteStructBehindOwner) {
    expectRejected("struct S; void drop(struct S *OWNER p) { free(p); }",
                   "err_incomplete_owner", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_024_ImplementationDefinedAttributes) {
    expectRejected("extern int *OWNER h __attribute__((alias(\"g\")));",
                   "err_extract", doc_include_str, true);
    expectRejected("__attribute__((constructor)) void init(void);",
                   "err_banned_decl", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_026_AttributesWithoutTemporalEffect) {
    expectSafe("static_assert(sizeof(int) == 4);"
               "[[nodiscard]] int f(void);"
               "alignas(16) int buf[4];",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_031_RoleInheritanceAcrossPointerLevels) {
    expectSafe("void drop_all(char **OWNER v, size_t n);"
               "size_t count(const char **BORROW names);"
               "void same(char *OWNER *OWNER v, size_t n);",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_033_InvalidRoleCombinations) {
    expectSafe("void a(int *MUT_BORROW *BORROW p);"
               "void b(int *OWNER *BORROW p);",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_036_RoleSyntaxInEveryLanguageMode) {
    expectSafe("int *OWNER p;", default_include_str, false);
}

TEST(DocEdgeCases, BC_DECL_038_NamesInAnnotationsAndSummaries) {
    expectSafe("struct State { int count; } state;"
               "GLOBALS(writes(state.count)) void update(void);",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_001_AutomaticObjectAtScopeExit) {
    expectRejected("void f(int c) { int *BORROW p = 0;"
                   " for (;;) { int x = 0; p = &x; if (c) break; }"
                   " int v = *p; (void)v; }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_002_NewObjectPerLoopIteration) {
    expectRejected("void f(int n) { int *BORROW p = 0;"
                   " for (int i = 0; i < n; i++) { int x = i;"
                   " if (p) { int y = *p; (void)y; } p = &x; } }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_003_ReturningAddressOfLocal) {
    expectRejected("int *BORROW f(void) { int x = 0; return &x; }",
                   "err_dangling_ret", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_004_LocalAddressStoredOutlivingFunction) {
    expectRejected("void f(int *MUT_BORROW *MUT_BORROW out) {"
                   " int x = 0; *out = &x; }",
                   "err_dangling_borrow", doc_include_str, true);
    expectRejected("struct S { int *BORROW p; };"
                   "void g(struct S *MUT_BORROW s) { int y = 0; s->p = &y; }",
                   "err_dangling_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_005_ParametersAtFunctionExit) {
    expectRejected("void f(int *OWNER p) { }", "err_leak", doc_include_str,
                   true);
}

TEST(DocEdgeCases, BC_LIFE_007_StaticObjectsHoldingPointers) {
    expectRejected("int *OWNER g;"
                   "void b(void) { free(g); }"
                   "void c(void) { b(); b(); }",
                   "err_global_poststate", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_011_JumpPastDeclaration) {
    expectRejected("void f(int n) {"
                   " switch (n) { int *OWNER p;"
                   " case 0: free(p); break; } }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_012_PointerReadBeforeAssignment) {
    expectRejected("void f(void) { int *OWNER p; free(p); }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_013_DeadPointerValueWithoutDereference) {
    expectRejected("int *BORROW p;"
                   "void f(void) { { int x = 0; p = &x; } int same = (p == 0);"
                   " (void)same; }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_014_LabelPlacement) {
    expectSafe("void f(void) { goto L; L: int x = 0; (void)x; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_015_FallingOffEndOfFunction) {
    expectRejected("int *OWNER mk(int c) { if (c) return malloc(4); }",
                   "err_fallthrough", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_016_AssignAndUninitEffects) {
    expectRejected("int g;"
                   "void f(int c) { int *BORROW p; if (c) p = &g;"
                   " int v = *p; (void)v; }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_017_StaticStorageStartsAsNull) {
    expectSafe("int *BORROW g;"
               "void f(void) { static int *BORROW s;"
               " int *BORROW a = g; int *BORROW b = s; (void)a; (void)b; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_018_PartialInitializers) {
    expectSafe("void f(void) { int x = 0;"
               " int *BORROW a[4] = {0};"
               " int *BORROW b[4] = { &x };"
               " struct P { int *BORROW p; int *BORROW q; } s = { .p = &x };"
               " int *BORROW u = a[3], *BORROW v = b[2], *BORROW w = s.q;"
               " int *OWNER e = {}; free(e); (void)u; (void)v; (void)w; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_019_PointerArraysFilledInLoop) {
    expectRejected("void f(int x) { int *BORROW a[4];"
                   " for (int i = 0; i < 4; i++) a[i] = &x;"
                   " int *BORROW p = a[0]; (void)p; }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_020_AllocatedObjects) {
    expectRejected("struct S { int *OWNER a; int *BORROW b; };"
                   "void f(void) { struct S *OWNER m = malloc(sizeof *m);"
                   " struct S *OWNER c = calloc(1, sizeof *c);"
                   " int *BORROW x = c->b; int *BORROW y = m->b;"
                   " free(m); free(c); (void)x; (void)y; }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_022_ASSUME_INIT) {
    expectSafe(
        "void f(void) { int *BORROW p ASSUME_INIT; int v = *p; (void)v; }",
        doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_003_OwnerArithmetic) {
    expectRejected("int *OWNER h(int *OWNER p) { return p + 1; }",
                   "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_005_AllocatorClass) {
    expectRejected(
        "#include <stdio.h>\n"
        "void f(void) { FILE *OWNER f = fopen(\"a\", \"r\"); free(f); }",
        "err_wrong_destroy", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_006_UseAfterMove) {
    expectRejected("void f(void) { int *OWNER a = malloc(4);"
                   " int *OWNER b = a; free(b); (void)a; }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_007_ChainedAssignment) {
    expectRejected("int *OWNER a; int *OWNER b;"
                   "void f(void) { a = b = malloc(4); free(a); free(b); }",
                   "err_global_poststate", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_008_AssignmentInsideCondition) {
    expectSafe("void f(void) { int *OWNER p = malloc(8);"
               " if (p == 0) return; free(p); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_009_MoveOutOfFieldThroughPointer) {
    expectRejected("struct S { int *OWNER p; };"
                   "int *OWNER take(struct S *MUT_BORROW s) { return s->p; }",
                   "err_borrow_moved", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_010_StoreOverLiveOwner) {
    expectRejected("void f(void) { int *OWNER p = malloc(4); p = malloc(8); }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_011_WeakUpdates) {
    expectRejected("int *OWNER a[2] = { malloc(4), malloc(4) };"
                   "void f(int i) { free(a[0]); a[i] = malloc(4); *a[0] = 1; }",
                   "err_owner_write", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_012_DiscardedOwner) {
    expectRejected("void f(void) { malloc(4); }", "err_leak", doc_include_str,
                   true);
}

TEST(DocEdgeCases, BC_OWN_013_OwnerAtScopeEnd) {
    expectRejected("void f(void) { int *OWNER p = malloc(4); (void)p; }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_014_DoubleFree) {
    expectRejected(
        "void f(void) { int *OWNER p = malloc(4); free(p); free(p); }",
        "err_double_free", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_015_UseAfterFree) {
    expectRejected("void f(void) { int *OWNER p = malloc(4);"
                   " int *BORROW q = p; free(p); int v = *q; (void)v; }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_016_FreeWhileBorrowed) {
    expectRejected("void f(void) { int *OWNER p = malloc(4);"
                   " int *BORROW q = p; free(p); (void)q; }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_017_NestedOwners) {
    expectRejected("struct S { int *OWNER p; };"
                   "void drop(struct S *OWNER s) { free(s); }",
                   "err_nested_owner", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_021_ParametersOfMain) {
    expectRejected("int main(int argc, char **OWNER argv) {"
                   " free(argv[1]); return argc; }",
                   "err_main_param", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_022_OneDestroyFunctionPerType) {
    expectRejected("struct Node { int *OWNER p; };"
                   "DESTROY void node_free(struct Node *OWNER n);"
                   "void f(struct Node *OWNER n) { free(n); }",
                   "err_wrong_destroy", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_026_OrdinaryWritesThroughOwner) {
    expectRejected("void f(int *OWNER p) { *p = 2; free(p); }",
                   "err_owner_write", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_027_OwnershipCycles) {
    expectRejected("struct Node { struct Node *OWNER next; };"
                   "void f(void) { struct Node *OWNER p = malloc(sizeof *p);"
                   " p->next = p; free(p); }",
                   "err_double_handoff", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_001_AddressOf) {
    expectRejected("void f(void) { int x = 0; int *BORROW b = &x;"
                   " int *MUT_BORROW m = &x; *m = 1; int v = *b; (void)v; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_004_SharedBorrowWithLiveMutableBorrow) {
    expectRejected("void f(void) { int x = 0; int *MUT_BORROW m = &x;"
                   " int *BORROW b = &x; *m = 1; int v = *b; (void)v; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_005_WriteThroughSharedBorrow) {
    expectRejected("void f(int *BORROW b) { *b = 1; (*b)++; }",
                   "err_mutated_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_009_ArrayIndices) {
    expectSafe("int arr[4];"
               "void f(void) { int *MUT_BORROW a = &arr[0];"
               " int *MUT_BORROW b = &arr[1]; *a = 1; *b = 2; }",
               doc_include_str, true);
    expectRejected("int arr[4];"
                   "void f(int i) { int *MUT_BORROW a = &arr[0];"
                   " int *MUT_BORROW c = &arr[i]; *a = 1; *c = 2; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_012_ReborrowThroughParameters) {
    expectSafe("void set(int *MUT_BORROW p) { *p = 1; }"
               "void f(int *MUT_BORROW m) { set(m); *m = 2; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_014_LifetimeBoundsBetweenPlaces) {
    expectRejected("int *BORROW first(int *BORROW a, int *BORROW b);"
                   "int *BORROW f(void) { int x = 0; int y = 0;"
                   " return first(&x, &y); }",
                   "err_unbound_ptr", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_016_BorrowReturnedWithoutBound) {
    expectSafe("int *BORROW pick(int *BORROW a) { return a; }", doc_include_str,
               true);
    expectRejected(
        "int *BORROW pick2(int *BORROW a);"
        "void f(int *BORROW a) { int *BORROW r = pick2(a); (void)r; }",
        "err_unbound_ptr", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_017_BoundBetweenInputParameters) {
    expectRejected("struct Vec { int *MUT_BORROW items[4]; };"
                   "void push(struct Vec *MUT_BORROW v, int *BORROW p"
                   " LIFETIME_BOUND(v->items[0]));"
                   "void f(struct Vec *MUT_BORROW v) {"
                   " { int x = 1; push(v, &x); } }",
                   "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_020_BoundsOnCalleeChecks) {
    expectRejected("int *BORROW pick(int *BORROW a LIFETIME_BOUND(return),"
                   " int *BORROW b) { return b; }",
                   "err_bound_uncovered", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_025_MutualBounds) {
    expectRejected("struct N { struct N *MUT_BORROW peer; };"
                   "void link(struct N *MUT_BORROW a LIFETIME_BOUND(b),"
                   " struct N *MUT_BORROW b LIFETIME_BOUND(a));"
                   "void f(void) { struct N p = {0}, q = {0};"
                   " link(&p, &q); p.peer = 0; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_030_BoundedCallInLoop) {
    expectRejected("struct Vec { int *MUT_BORROW items[4]; };"
                   "void push(struct Vec *MUT_BORROW v, int *BORROW p"
                   " LIFETIME_BOUND(v->items[0]));"
                   "void f(struct Vec *MUT_BORROW v, int n) {"
                   " for (int i = 0; i < n; i++) { int x = i; push(v, &x); } }",
                   "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_031_ConditionalBoundedCall) {
    expectRejected("struct Vec { int *MUT_BORROW items[4]; };"
                   "void push(struct Vec *MUT_BORROW v, int *BORROW p"
                   " LIFETIME_BOUND(v->items[0]));"
                   "void f(struct Vec *MUT_BORROW v, int c) {"
                   " int x = 1; if (c) push(v, &x); }",
                   "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_033_BoundsOnFunctionsWithoutBody) {
    expectSafe("int *BORROW pick(int *BORROW a LIFETIME_BOUND(return));",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_001_UnsequencedOperands) {
    expectRejected("int take(int *OWNER p) { free(p); return 0; }"
                   "int f(int *OWNER o) { const int *BORROW b = o;"
                   " return *b + take(o); }",
                   "err_borrow_moved", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_002_SequencedOperators) {
    expectSafe("int f(int *BORROW p, int c) {"
               " if (p && *p) { } int v = c ? *p : 0; return v; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_003_AssignmentStoreTiming) {
    expectRejected("void f(void) { int *OWNER o = malloc(sizeof *o);"
                   " int *MUT_BORROW p = o; *p = (free(o), 1); }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_004_UnevaluatedOperands) {
    expectSafe("int f(int *OWNER p) { free(p); return sizeof *p; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_005_GenericSelection) {
    expectSafe(
        "int a; int b;"
        "void f(void) { int *BORROW r = _Generic(0, int: &a, default: &b);"
        " (void)r; }",
        doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_006_CastsChangingTypeOrRole) {
    expectRejected("struct A { int *OWNER p; };"
                   "void f(void) { struct A *MUT_BORROW a = malloc(sizeof *a);"
                   " void *OWNER m = a; free(m); }",
                   "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_007_ByteAccessToPointerStorage) {
    expectRejected("void f(void) { int *OWNER a = malloc(4);"
                   " unsigned char *BORROW s = (unsigned char *)&a;"
                   " unsigned char *MUT_BORROW d = (unsigned char *)&a;"
                   " d[0] = s[0]; }",
                   "err_cast", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_008_StructAndFirstMember) {
    expectRejected("struct S { int x; int y; };"
                   "void f(struct S *MUT_BORROW s) {"
                   " int *MUT_BORROW a = &s->x;"
                   " struct S *MUT_BORROW t = (struct S *)a;"
                   " t->y = 1; s->y = 2; }",
                   "err_cast", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_009_OffsetofAndContainerOf) {
    expectRejected("struct S { int a; int b; } s;"
                   "void f(void) { int *MUT_BORROW pb = &s.b;"
                   " struct S *MUT_BORROW whole ="
                   " (struct S *)((char *)pb - offsetof(struct S, b));"
                   " (void)whole; }",
                   "err_cast", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_010_IntegerToPointer) {
    expectRejected("int *BORROW p = (int *)0x1000;", "err_cast",
                   doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_011_NullPointerConstants) {
    expectSafe("void f(void) { int *BORROW a = 0;"
               " int *BORROW b = nullptr; nullptr_t z = nullptr;"
               " int *BORROW c = z; void *OWNER d = nullptr;"
               " (void)a; (void)b; (void)c; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_012_AggregateCopy) {
    expectSafe("struct S { int *OWNER p; int *BORROW q; int x; };"
               "void sink(struct S s);"
               "struct S dup(struct S s) { return s; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_013_InitializerLists) {
    expectRejected("struct S { int a; int *BORROW p; };"
                   "struct S mk(void) { int x = 0; struct S s = { 1, &x };"
                   " return s; }",
                   "err_dangling_ret", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_014_OverriddenDesignatedInitializer) {
    expectRejected("struct S { int *OWNER p; };"
                   "void f(void) { struct S s = { .p = malloc(4), .p = 0 };"
                   " free(s.p); }",
                   "err_extract", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_015_AddressConstants) {
    expectSafe("int g[4];"
               "static int *BORROW q = &g[1];"
               "static int *BORROW r = g + 2;",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_016_PointerSubtractionAndComparison) {
    expectSafe("void f(int *BORROW p, int *BORROW q) {"
               " long d = q - p; if (p < q) { } (void)d; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_017_StatementExpressions) {
    expectRejected("int f(int *BORROW p) { return ({ int t = *p; t; }); }",
                   "err_extract", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_018_CompoundAssignmentOnPointers) {
    expectSafe("void f(int *BORROW p) { p += 2; }", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_019_FieldCopyAliasesField) {
    expectSafe("struct S { int *BORROW q; int *OWNER o;"
               " struct In { int *BORROW r; } in; };"
               "void f(struct S *MUT_BORROW s, struct S *MUT_BORROW t) {"
               " int *BORROW x = s->q; t->in = s->in; (void)x; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_020_FieldLoansAndMixedRoles) {
    expectSafe("struct M { int *BORROW q; int *MUT_BORROW m; };"
               "void f(void) { int x = 0, y = 0;"
               " struct M a = { &x, &y }; struct M b = a; *b.m = 1; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_021_SourceAfterStructCopy) {
    expectRejected("struct S { int *OWNER p; };"
                   "void f(void) { struct S a = { malloc(4) }; struct S b = a;"
                   " free(a.p); free(b.p); }",
                   "err_double_handoff", doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_022_StoresAfterStructCopy) {
    expectSafe("struct P { int *BORROW a; int *BORROW b; }; int g;"
               "void f(void) { struct P s;"
               " { int x = 0; struct P t = { &x, &g }; s = t; s.a = &g; }"
               " int v = *s.a; int w = *s.b; (void)v; (void)w; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_EXPR_023_StructValuesThroughTemporaries) {
    expectSafe("struct P { int *BORROW a; int *BORROW b; }; int g;"
               "struct P pass(struct P p) { return p; }"
               "void f(void) { struct P r;"
               " { int x = 0; r = pass((struct P){ &g, &x }); }"
               " int v = *r.a; (void)v; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_001_NoreturnFunctionThatReturns) {
    expectRejected("[[noreturn]] void die(void) { }"
                   "void f(void) { int *OWNER p = malloc(4); free(p);"
                   " die(); *p = 1; }",
                   "err_owner_write", doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_002_NoreturnPrototype) {
    expectSafe("[[noreturn]] void fatal(const char *BORROW msg);",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_003_Unreachable) {
    expectSafe("int f(int c) { switch (c) { case 0: return 0; }"
               " __builtin_unreachable(); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_004_IrreducibleControlFlow) {
    expectRejected("void f(int c) { int *BORROW p = 0;"
                   " L: { int x = 0; p = &x; } if (c) goto L;"
                   " int v = *p; (void)v; }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_005_ComputedGoto) {
    expectRejected("void f(void) { void *t = &&L; goto *t; L: ; }",
                   "err_ptr_missing_role", doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_006_InlineAssembly) {
    expectRejected("void f(int *BORROW p) {"
                   " __asm__(\"\" : : \"r\"(p) : \"memory\"); }",
                   "err_extract", doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_007_SetjmpAndLongjmp) {
    expectRejected("#include <setjmp.h>\n"
                   "jmp_buf jb;"
                   "void f(void) { int *OWNER p = malloc(4);"
                   " if (setjmp(jb) == 0) { free(p); longjmp(jb, 1); }"
                   " else { *p = 1; } }",
                   "err_owner_write", doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_008_ProgramTermination) {
    expectSafe("void f(void) { int *OWNER p = malloc(4);"
               " if (!p) exit(1); free(p); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_009_NestedFunctionsAndBlocks) {
    expectRejected("void f(void) { int g(int x) { return x; } }", "err_extract",
                   doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_010_CleanupAttribute) {
    expectRejected("void drop(int *OWNER p);"
                   "void f(void) { int *OWNER p"
                   " __attribute__((cleanup(drop))) = malloc(4); }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_FLOW_011_TwoPointsPerCFGElement) {
    expectRejected("void f(int *OWNER p, int *OWNER q) {"
                   " int *BORROW b = q; free(p);"
                   " int *OWNER t = realloc(q, 16);"
                   " if (!t) { free(q); return; } q = t;"
                   " int v = *b; (void)v; free(q); }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_001_DirectCallInTranslationUnit) {
    expectRejected("void take(int *OWNER p) { free(p); }"
                   "void f(void) { int *OWNER p = malloc(4);"
                   " take(p); *p = 1; }",
                   "err_owner_write", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_002_CallWithoutBodyOrSummary) {
    expectSafe("void ext(int *BORROW p);"
               "void f(void) { int x = 0; ext(&x); }",
               doc_include_str, true);
    expectRejected("void ext2(int *p);"
                   "void f(void) { int x = 0; ext2(&x); }",
                   "err_unbodied_fn", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_003_IndirectCall) {
    expectRejected("void take(int *OWNER p);"
                   "void f(int *OWNER p) { void (*fp)(int *OWNER) = take;"
                   " fp(p); }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_004_FunctionAddressAsValue) {
    expectSafe("void f(void); void (*fp)(void) = f;", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_006_VariadicFunctionDefinitions) {
    expectRejected("#include <stdarg.h>\n"
                   "int *OWNER take(int n, ...) { va_list ap;"
                   " va_start(ap, n); int *OWNER p = va_arg(ap, int *);"
                   " va_end(ap); return p; }",
                   "err_unbodied_fn", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_007_VariadicPointerArguments) {
    expectRejected("extern int register_all(int n, ...);"
                   "void f(int *OWNER p) { register_all(1, p); free(p); }",
                   "err_variadic_arg", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_015_InferredContracts) {
    expectRejected(
        "int counter;"
        "struct Vec { int *BORROW items[8]; unsigned long n; };"
        "void push(struct Vec *MUT_BORROW v, int *BORROW item) {"
        " v->items[v->n++] = item; counter++; }"
        "void f(struct Vec *MUT_BORROW v) {"
        " { int x = 0; push(v, &x); } int y = *v->items[0]; (void)y; }",
        "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_001_OwnerResultAtCallSite) {
    expectSafe("int *OWNER make(void) { return malloc(4); }"
               "void f(void) { int *OWNER p = make(); free(p); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_002_ReturningOwnerMovesIt) {
    expectRejected("int *OWNER bad(int *OWNER p) { free(p); return p; }",
                   "err_double_handoff", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_005_BorrowResultAndBound) {
    expectSafe("const char *BORROW name(void) { return \"fixed\"; }"
               "int g; int *BORROW glob(void) { return &g; }",
               doc_include_str, true);
    expectRejected("int *BORROW first(int *BORROW a LIFETIME_BOUND(return),"
                   " int *BORROW b) { return b; }",
                   "err_bound_uncovered", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_006_MutableBorrowResultAtCallSite) {
    expectRejected(
        "int *MUT_BORROW at(int *MUT_BORROW a LIFETIME_BOUND(return),"
        " unsigned long i);"
        "void f(int *MUT_BORROW arr) {"
        " int *MUT_BORROW p = at(arr, 0); arr[1] = 1; *p = 2; }",
        "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_014_OwnerOutParameter) {
    expectRejected(
        "void make(int *OWNER *MUT_BORROW out) { *out = malloc(4); }"
        "void g(void) { int *OWNER p = malloc(4); make(&p); free(p); }",
        "err_out_occupied", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_015_OutParameterNotWrittenOnEveryPath) {
    expectRejected("void maybe(int *OWNER *MUT_BORROW out, int c) {"
                   " if (c) *out = malloc(4); }"
                   "void f(int c) { int *OWNER p; maybe(&p, c); free(p); }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_018_TwoOutParametersForSamePlace) {
    expectRejected(
        "void two(int *OWNER *MUT_BORROW a, int *OWNER *MUT_BORROW b);"
        "void f(void) { int *OWNER p = 0; two(&p, &p); }",
        "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_001_ReadEffectAgainstMutableBorrow) {
    expectRejected("int counter;"
                   "GLOBALS(reads(counter)) int peek(void) { return counter; }"
                   "void f(void) { int *MUT_BORROW p = &counter; *p = 1;"
                   " int v = peek(); *p = 2; (void)v; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_002_WriteEffectAgainstBorrow) {
    expectRejected("int counter;"
                   "GLOBALS(writes(counter)) void bump(void) { counter++; }"
                   "void f(void) { const int *BORROW r = &counter; bump();"
                   " int v = *r; (void)v; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_003_DropEffectInvalidatesLoans) {
    expectRejected("int *OWNER g_buf;"
                   "GLOBALS(returns(g_buf)) int *BORROW cur(void);"
                   "GLOBALS(drops(g_buf)) void reset(void);"
                   "void f(void) { int *BORROW b = cur(); reset();"
                   " int v = *b; (void)v; }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_004_ReturnedGlobalLoanInvalidation) {
    expectRejected("int *OWNER g_buf;"
                   "GLOBALS(returns(g_buf)) int *BORROW cur(void) {"
                   " return g_buf; }"
                   "GLOBALS(drops(g_buf)) void reset(void);"
                   "void f(void) { int *BORROW b = cur(); reset();"
                   " int v = *b; (void)v; }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_008_EffectUsedButNotDeclared) {
    expectRejected("int counter;"
                   "void bump(void) { counter++; }"
                   "GLOBALS(reads(counter)) void tick(void) { counter = 0; }",
                   "err_effect_uncovered", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_009_EffectDeclaredButNotUsed) {
    expectSafe("int counter;"
               "GLOBALS(writes(counter)) int peek(void) { return counter; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_013_GlobalOwnerStateAtExit) {
    expectRejected("int *OWNER g_buf;"
                   "GLOBALS(drops(g_buf)) void leave_dangling(void) {"
                   " free(g_buf); }",
                   "err_global_poststate", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_015_ArgumentAliasesEffectTarget) {
    expectRejected("int counter;"
                   "GLOBALS(writes(counter)) void add(int *BORROW p) {"
                   " counter += *p; }"
                   "void f(void) { add(&counter); }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_017_BodilessFunctionsAndSummaries) {
    expectSafe("int err; GLOBALS(writes(err)) double my_sqrt(double x);",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_019_DisjointMemberEffects) {
    expectRejected("struct State { int a; int b; } g_state;"
                   "GLOBALS(writes(g_state.a)) void set_a(int v) {"
                   " g_state.a = v; }"
                   "void bad(void) { int *MUT_BORROW pa = &g_state.a;"
                   " set_a(1); *pa = 2; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_021_CoverageOfMemberEffects) {
    expectRejected(
        "struct In { int x; int y; };"
        "struct State { struct In a; int b; } g_state;"
        "GLOBALS(writes(g_state.a)) void other(void) { g_state.b = 1; }",
        "err_effect_uncovered", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_024_PathsThroughGlobalPointer) {
    expectRejected("struct S { int x; int y; };"
                   "struct S *MUT_BORROW g_ptr;"
                   "GLOBALS(writes(g_ptr->x)) void setx(void) { g_ptr->x = 1; }"
                   "void g(void) { int *MUT_BORROW px = &g_ptr->x; setx();"
                   " *px = 2; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_001_SummaryBinding) {
    expectRejected("static void free(void *p) { (void)p; }"
                   "static void *malloc(unsigned long n) { return 0; }"
                   "void f(void) { char *OWNER p = malloc(8); free(p); }",
                   "err_ptr_missing_role", default_include_str, false);
}

TEST(DocEdgeCases, BC_LIB_002_BuiltinSpellings) {
    expectSafe("void f(void) { void *OWNER q = __builtin_malloc(4);"
               " __builtin_free(q); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_003_LibraryMacrosAndGenericForms) {
    expectRejected("void f(const char *BORROW s) {"
                   " char *MUT_BORROW m = strchr(s, 'x'); *m = 'y'; }",
                   "err_effect_unknown", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_004_Allocation) {
    expectSafe("void f(void) { int *OWNER p = malloc(4);"
               " int *OWNER q = calloc(4, sizeof *q);"
               " int *OWNER r = aligned_alloc(64, 128);"
               " free(p); free(q); free(r); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_005_Free) {
    expectSafe("void f(void) { free(0); }", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_006_Realloc) {
    expectSafe("void f(void) { int *OWNER p = malloc(4 * sizeof *p);"
               " p = realloc(p, 8 * sizeof *p); free(p); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_007_ReallocWithSizeZero) {
    expectSafe("void f(void) { int *OWNER p = malloc(4);"
               " p = realloc(p, 8 * sizeof *p); free(p); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_008_FreeSizedAndAligned) {
    expectRejected("#include <stddef.h>\n"
                   "void f(void) { void *OWNER q = malloc(10);"
                   " free_sized(q, 20); }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_009_MemcpyAndMemmove) {
    expectRejected("void f(int *OWNER o2, int *OWNER b) {"
                   " memcpy(&o2, &b, sizeof o2); }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_010_MemsetAndMemsetExplicit) {
    expectRejected("void f(void) { int *OWNER p = malloc(4);"
                   " memset(&p, 0, sizeof p); }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_011_CallsWithSizeZero) {
    expectRejected("void f(int *OWNER p) { free(p); memset(p, 0, 0); }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_012_ResultsAliasingArgument) {
    expectRejected("void f(void) { char *OWNER a = malloc(8);"
                   " char *OWNER b = strcpy(a, \"x\");"
                   " free(a); free(b); }",
                   "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_013_SearchFunctions) {
    expectRejected("char *g(void) { char buf[8] = \"ab\";"
                   " return strchr(buf, 'a'); }",
                   "err_ptr_missing_role", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_014_StrdupAndStrndup) {
    expectRejected("void f(const char *BORROW s) {"
                   " char *OWNER d = strdup(s); (void)d; }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_015_StaticLibraryStorage) {
    expectRejected("void f(void) { const char *BORROW a = strerror(1);"
                   " const char *BORROW b = strerror(2); (void)a; (void)b; }",
                   "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_016_RetainedPointers) {
    expectRejected("#include <stdio.h>\n"
                   "void f(char *BORROW s) { char *BORROW t = strtok(s, \" \");"
                   " free(s); strtok(0, \" \"); (void)t; }",
                   "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_017_FILEStreams) {
    expectRejected("void f(void) { FILE *OWNER file = fopen(\"a\", \"r\");"
                   " fclose(file); fgetc(file); }",
                   "err_use_after_move", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_018_StandardStreams) {
    expectSafe("void f(void) { fgetc(stdin); fputc('a', stdout); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_019_FILEByValue) {
    expectRejected(
        "void f(FILE *BORROW fp) { FILE copy = *fp; fclose(&copy); }",
        "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_020_ByteInputIntoPointerStorage) {
    expectRejected(
        "struct S { int *BORROW p; } v;"
        "void f(FILE *MUT_BORROW fp) { fread(&v, sizeof v, 1, fp); }",
        "err_byte_copy", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_021_ConversionFunctionsWithEndptr) {
    expectRejected("char *BORROW g;"
                   "void f(void) { char buf[8] = \"12x\";"
                   " strtol(buf, &g, 10); }",
                   "err_dangling_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_022_QsortAndBsearchCallbacks) {
    expectSafe(
        "#include <stdlib.h>\n"
        "static int cmp(const void *BORROW a, const void *BORROW b) {"
        " (void)a; (void)b; return 0; }"
        "void f(void) { int v[4] = {0}; qsort(v, 4, sizeof v[0], cmp); }",
        doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_023_Assert) {
    const std::string source = "#include <assert.h>\n"
                               "void f(int *BORROW p) { assert(p != 0); }";
    expectSafe(analyzeWithSummary(
                   source,
                   "#include <borrowck.h>\n"
                   "EXITS void __assert_fail(const char *BORROW assertion,"
                   " const char *BORROW file, unsigned int line,"
                   " const char *BORROW function);",
                   "assert_doc", doc_include_str),
               source);
}

TEST(DocEdgeCases, BC_LIB_024_errno) {
    const std::string source =
        "#include <errno.h>\n"
        "void f(void) { errno = 0; int e = errno; (void)e; }";
    expectSafe(analyzeWithSummary(source,
                                  "#include <borrowck.h>\n"
                                  "int *MUT_BORROW __errno_location(void)"
                                  " GLOBALS(writes(@errno), returns(@errno));",
                                  "errno_doc", doc_include_str),
               source);
}

TEST(DocEdgeCases, BC_LIB_025_Alloca) {
    expectRejected("void f(void) { int *BORROW p = alloca(16); (void)p; }",
                   "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_026_AddressInspection) {
    expectSafe("size_t memalignment(const void *BORROW p);"
               "void f(void) { int *OWNER p = malloc(4);"
               " unsigned long a = memalignment(p); free(p); (void)a; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_027_KillDependencyAndFences) {
    expectSafe("#include <stdatomic.h>\n"
               "void f(int *BORROW p) { int *BORROW q = kill_dependency(p);"
               " (void)q; }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_028_OutputBufferFunctions) {
    expectSafe("void f(char *BORROW text) {"
               " snprintf(0, 0, \"%s\", text); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_029_TimeFunctionsWriteCallerObject) {
    expectSafe("void f(void) { time_t t; time(&t); (void)t; }", doc_include_str,
               true);
}

TEST(DocEdgeCases, BC_LIB_030_WideAndMultibyteStateFlows) {
    expectRejected("void f(wchar_t *MUT_BORROW text, wchar_t *BORROW sep) {"
                   " wchar_t *MUT_BORROW state = 0;"
                   " wchar_t *MUT_BORROW token = wcstok(text, sep, &state);"
                   " token = wcstok(0, sep, &state); (void)token; }",
                   "err_unbodied_fn", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_031_AnnexKBoundsChecking) {
    expectRejected("void f(void *MUT_BORROW dst, const void *BORROW src,"
                   " unsigned long size) { memcpy_s(dst, size, src, size); }",
                   "err_extract", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIB_032_ConditionalSummaryTransitions) {
    expectSafe("void f(char *BORROW text) {"
               " char *BORROW end = 0; strtol(text, &end, 10);"
               " snprintf(0, 0, \"%s\", end); }",
               doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_002_Pointerobjectwithoutarole) {
    expectRejected(R"src(int *g;
void f(void) { int *p = 0; }
)src", "err_ptr_missing_role", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_006_Arraysofpointers) {
    expectRejected(R"src(void f(void) { int x; int *a[1]; a[0] = &x; }
void g(int *OWNER a[]);
)src", "err_ptr_missing_role", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_008_Tworolesononeentity) {
    expectRejected(R"src(int *OWNER BORROW p;
)src", "err_role_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_009_Redeclarationswithdifferentroles) {
    expectRejected(R"src(void take(int *BORROW p);
void take(int *OWNER p) { free(p); }
extern int *BORROW g;
int *OWNER g;
)src", "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_010_Functiondeclaredthroughatypedef) {
    expectSafe(R"src(void consume(int *OWNER p) { free(p); }
typedef void consume_fn(int *OWNER p);
consume_fn consume;
void g(int *OWNER q) { consume(q); }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_015_Volatilepointers) {
    expectSafe(R"src(int *OWNER volatile g;
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_016_Qualifiersandspecifierswithnotemporaleffect) {
    expectSafe(R"src(void f(int *BORROW restrict p, const int *BORROW q);
void g(void) { register int r = 0; (void)r; }
enum E { A, B };
struct B { unsigned x : 3; };
_BitInt(12) w;
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_017_constexprobjects) {
    GTEST_SKIP() << "Clang 18 does not parse C23 constexpr";
}

TEST(DocEdgeCases, BC_DECL_018_Tagscopeandtypeidentity) {
    expectSafe(R"src(struct S { int x; };
void f(void) {
    struct S { int *OWNER p; };
    struct S s;
}
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_019_Anonymousmembers) {
    expectSafe(R"src(struct W {
    struct { int *OWNER a; };
    struct { int *OWNER b; };
} w;
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_021_Flexiblearraymembers) {
    expectRejected(R"src(struct s { size_t n; int *OWNER d[]; };
void f(struct s *MUT_BORROW a, struct s *MUT_BORROW b) { *a = *b; }
)src", "err_banned_decl", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_022_Variablelengtharrays) {
    expectRejected(R"src(void f(int n) {
    int *BORROW p;
    { int a[n]; p = a; }
    int v = *p;
}
)src", "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_023_Sideeffectsinvariablymodifiedtypes) {
    expectRejected(R"src(void f(int *OWNER p, int a[(free(p), 1)]) { free(p); }
void g(int *OWNER p) { (void)(char (*)[take(p)])0; free(p); }
void h(int *OWNER p) { int (*vp)[(free(p), 1)]; free(p); }
)src", "err_extract", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_025_unsequencedandreproducible) {
    GTEST_SKIP() << "Clang 18 rejects [[unsequenced]] as an unknown attribute";
}

TEST(DocEdgeCases, BC_DECL_027_Blockscopeexternobject) {
    expectRejected(R"src(int *BORROW g;
void f(void) {
    extern int *BORROW g;
    int x = 0;
    g = &x;
}
)src", "err_static_borrow_esc", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_028_Blockscopefunctiondeclaration) {
    expectSafe(R"src(void f(int *OWNER q) {
    void consume(int *OWNER p);
    consume(q);
}
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_029_Implicitfunctiondeclaration) {
    const std::vector<std::string> flags = {std::string("-std=c89"), std::string("-I") + BCHK_TEST_INCLUDE_DIR};
    const std::string source = R"src(#include <stdlib.h>
void f(int *OWNER p) { undeclared(p); }
int undeclared(int *OWNER q) { free(q); return 0; }
)src";
    expectSafe(analyzeModeWithSystemSummaries(source, flags), source);
}

TEST(DocEdgeCases, BC_DECL_030_Tentativedefinitionsandrepeateddeclarations) {
    expectSafe(R"src(int *OWNER g;
int *OWNER g;
extern int *OWNER g;
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_032_Mixedrolesneedexplicitinnerlevels) {
    expectCases({
        {R"src(#include <stdlib.h>
void make@(int **MUT_BORROW out) { *out = malloc(sizeof **out); }
)src", {"err_role_conversion", "err_leak"}},
        {R"src(#include <stdlib.h>
void make_ok@(int *OWNER *MUT_BORROW out) {
    *out = malloc(sizeof **out);
}
)src", {}},
    });
}

TEST(DocEdgeCases, BC_DECL_034_Typedefinnerroleswithanunannotatedouterlevel) {
    expectRejected(R"src(typedef int *OWNER owned_int;
void f(owned_int *p);
owned_int g;
)src", "err_ptr_missing_role", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_035_Functionpointerlevels) {
    expectSafe(R"src(void set_cb(void (**MUT_BORROW slot)(int), void (*cb)(int));
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_DECL_037_Inferredandtypeoftypes) {
    expectCases({
        {R"src(#include <stdlib.h>
void f@(int *OWNER p) { auto q = p; free(q); free(p); }
)src", {"err_double_handoff"}},
        {R"src(#include <stdlib.h>
void g@(int *OWNER p) {
    __auto_type q = p;
    typeof(p) r = 0;
    typeof_unqual(p) s = 0;
}
)src", {"err_leak"}},
    });
}

TEST(DocEdgeCases, BC_DECL_039_Unnamedparametersanddeclarationidentity) {
    expectSafe(R"src(void consume(int *OWNER, int *BORROW);
void consume(int *OWNER item, int *BORROW view) { free(item); }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_006_Staticlocalthatstoresanautomaticaddress) {
    expectRejected(R"src(int f(void) {
    static int *BORROW keep;
    int x = 1;
    int r = keep ? *keep : 0;
    keep = &x;
    return r;
}
)src", "err_static_borrow_esc", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LIFE_008_Automaticcompoundliteral) {
    expectCases({
        {R"src(int f(int c) {
    int *BORROW p = 0;
    if (c) p = (int[]){1, 2};
    return *p;
}
)src", {"err_uaf", "err_uaf", "err_dangling_borrow"}},
        {R"src(int *BORROW g(void) { return (int[]){1, 2, 3}; }
)src", {"err_dangling_ret"}},
    });
}

TEST(DocEdgeCases, BC_LIFE_009_Staticandfilescopecompoundliterals) {
    GTEST_SKIP() << "Clang 18 does not parse static compound literals";
}

TEST(DocEdgeCases, BC_LIFE_010_Temporarywithanarraymember) {
    expectCases({
        {R"src(struct S@ { int a[2]; };
struct S@ mk(void);
int f(void) { int *BORROW p = mk().a; return *p; }
)src", {"err_uaf", "err_uaf", "err_dangling_borrow"}},
        {R"src(struct S@ { int a[2]; };
int g(struct S@ s1, struct S@ s2, int c) {
    int *BORROW p = (c ? s1 : s2).a; return p[0];
}
)src", {"err_uaf", "err_dangling_borrow"}},
    });
}

TEST(DocEdgeCases, BC_LIFE_021_Growthbyrealloc) {
    expectRejected(R"src(int *BORROW *OWNER a = calloc(2, sizeof *a);
int *BORROW *OWNER b = realloc(a, 4 * sizeof *b);
int *BORROW p = b[3];
)src", "err_extract", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_001_Allowedsourcesofanowner) {
    expectRejected(R"src(int x;
int *OWNER a = &x;
char *OWNER s = "abc";
int *OWNER m = malloc(4);
int *OWNER b = &*m;
int *BORROW r = b;
void take(int *OWNER p);
void f(void) { take(r); }
)src", "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_002_Freeofanobjectthatwasnotallocated) {
    expectRejected(R"src(void f(void) { int x = 0; int *OWNER p = &x; free(p); }
)src", "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_004_Freeofaninteriorpointer) {
    expectRejected(R"src(struct S { int f; };
void f(void) {
    struct S *OWNER s = malloc(sizeof *s);
    free(&s->f);
}
)src", "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_018_Pointertointeger) {
    expectRejected(R"src(void f(void) {
    int *OWNER p = malloc(4);
    uintptr_t n = (uintptr_t)p;
}
)src", "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_019_Pointertoboolandcomparisons) {
    expectSafe(R"src(void f(void) {
    int *OWNER p = malloc(4);
    if (!p) return;
    bool ok = (bool)p;
    int *BORROW q = p;
    if (p == q) { }
    free(p);
    (void)ok;
}
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_020_Conditionaloperatorwithpointers) {
    expectRejected(R"src(int x;
int *BORROW p;
void f(int c, int *OWNER own, int *BORROW brw) {
    { int z; p = c ? &x : &z; }
    *p = 1;
    free(c ? own : brw);
}
)src", "err_dangling_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_023_Erasingthetypeofanowner) {
    expectRejected(R"src(void f(void) {
    FILE *OWNER f = fopen("a", "r");
    void *OWNER v = f;
    int *OWNER m = malloc(sizeof *m);
    void *OWNER w = m;
    free(w);
    (void)v;
}
)src", "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_024_Onetypefromtwoallocators) {
    expectSafe(R"src(struct Pool; struct T { int a; };
struct T *OWNER pool_get(struct Pool *BORROW p);
void f(struct Pool *BORROW p) { struct T *OWNER t = pool_get(p); free(t); }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_OWN_025_Arenaallocation) {
    expectRejected(R"src(void *MUT_BORROW arena_alloc(struct Arena *BORROW a LIFETIME_BOUND(return), size_t n);
void arena_destroy(struct Arena *OWNER a);
void f(struct Arena *OWNER a) {
    int *MUT_BORROW x = arena_alloc(a, sizeof *x);
    int *MUT_BORROW y = arena_alloc(a, sizeof *y);
    *x = 1; *y = 2;
    arena_destroy(a);
    *x = 3;
}
)src", "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_002_Arraytopointerdecay) {
    expectRejected(R"src(void use(int *BORROW b) { (void)b; }
int *BORROW f(void) { int a[4] = {0}; return a; }
int *BORROW g(void) { int buf[4]; return buf + 1; }
void h(void) { int b[4]; use(b); }
)src", "err_dangling_ret", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_003_Secondmutableborrow) {
    expectRejected(R"src(void f(void) {
    int x;
    int *MUT_BORROW a = &x;
    int *MUT_BORROW b = &x;
    *a = 1;
    (void)b;
}
)src", "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_006_Readmodifywriteoperators) {
    expectRejected(R"src(void f(void) {
    int *OWNER o = malloc(8);
    int *BORROW b = o;
    free(o);
    int v = *++b;
    (void)v;
}
)src", "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_007_Distinctfields) {
    expectSafe(R"src(typedef struct { int a; int b; } s;
s example = {0};
int *MUT_BORROW a_mut = &example.a;
int *MUT_BORROW b_mut = &example.b;
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_008_Parentandchild) {
    expectRejected(R"src(typedef struct { int a; } s;
s example = {0};
s *MUT_BORROW whole = &example;
int *BORROW part = &example.a;
void f(void) { whole->a = 1; (void)part; }
)src", "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_010_Arithmeticonaborrow) {
    expectRejected(R"src(void f(void) {
    int arr[4];
    int *MUT_BORROW a = &arr[0];
    int *MUT_BORROW b = &arr[1];
    int *MUT_BORROW c = a + 1;
    *b = 1; *c = 2;
}
)src", "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_011_Pointerargumentsborrowthewholeobject) {
    expectRejected(R"src(typedef struct Node { int v; } Node;
void g(Node *OWNER *MUT_BORROW p, Node *OWNER *MUT_BORROW q) { free(p[1]); free(*q); }
void f(int *MUT_BORROW a, int *MUT_BORROW b);
Node *OWNER arr[2];
int x;
void run(void) { g(&arr[0], &arr[1]); f(&x, &x); }
)src", "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_013_Stringliterals) {
    expectRejected(R"src(char *MUT_BORROW t = "abc";
const char *BORROW ok = "abc";
void f(void) { t[0] = 'x'; (void)ok; }
)src", "err_mutated_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_015_Addressofadereference) {
    expectSafe(R"src(void f(int *BORROW p) {
    int *BORROW b = &*p;
    int *BORROW c = &p[2];
    (void)b; (void)c;
}
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_018_Storeintoanotherparameterwithoutabound) {
    expectSafe(R"src(struct Vec { int *BORROW items[8]; size_t n; };
void push(struct Vec *MUT_BORROW v, int *BORROW item) { v->items[v->n++] = item; }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_019_Invalidlifetimeboundtargets) {
    expectRejected(R"src(void a(int *BORROW p LIFETIME_BOUND(q));
void b(int *BORROW p LIFETIME_BOUND(p));
void c(int *BORROW p, int n LIFETIME_BOUND(p));
void d(int *BORROW p LIFETIME_BOUND(return));
)src", "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_021_Invariancebehindamutabletarget) {
    expectRejected(R"src(void put(int *BORROW *MUT_BORROW dst, int *BORROW src LIFETIME_BOUND(dst)) { *dst = src; }
int g;
void f(void) {
    int *BORROW keep = &g;
    { int x = 0; put(&keep, &x); }
    int v = *keep;
}
)src", "err_uaf", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_022_Sourceandtargetendatdifferentpoints) {
    expectRejected(R"src(struct Vec { int *BORROW items[8]; size_t n; };
void push(struct Vec *MUT_BORROW v, int *BORROW item) { v->items[v->n++] = item; }
void pick(int *BORROW *MUT_BORROW out, int *BORROW a) { *out = a; }
void f(struct Vec *MUT_BORROW v) {
    { int x = 1; push(v, &x); }
}
void g(void) {
    int *BORROW r;
    { int x = 0; pick(&r, &x); }
    r = &glob;
    int v = *r;
}
int glob;
)src", "err_dangling_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_023_Mutablesourcefrozenwhilethetargetholdsit) {
    expectRejected(R"src(struct MSlot { int *MUT_BORROW item; };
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
)src", "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_024_Targetendsbeforethesource) {
    expectSafe(R"src(struct Vec { int *BORROW items[8]; size_t n; };
void push(struct Vec *MUT_BORROW v, int *BORROW item) { v->items[v->n++] = item; }
void f(void) {
    int *OWNER x = malloc(sizeof *x);
    { struct Vec w = {0}; push(&w, x); }
    free(x);
}
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_026_Boundsforwardedthroughcalls) {
    expectSafe(R"src(struct Vec { int *BORROW items[8]; size_t n; };
void push(struct Vec *MUT_BORROW v, int *BORROW item) { v->items[v->n++] = item; }
void pick(int *BORROW *MUT_BORROW out, int *BORROW a) { *out = a; }
void outer(struct Vec *MUT_BORROW v, int *BORROW item LIFETIME_BOUND(v)) { push(v, item); }
void bare(struct Vec *MUT_BORROW v, int *BORROW item) { push(v, item); }
int *BORROW via(int *BORROW a LIFETIME_BOUND(return)) { int *BORROW r; pick(&r, a); return r; }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_027_Targetwithseveralpointerlevels) {
    expectRejected(R"src(void deep(int *BORROW *MUT_BORROW *MUT_BORROW out, int *BORROW a LIFETIME_BOUND(out));
)src", "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_028_Precisionofaparametertarget) {
    expectRejected(R"src(struct Pair { int *BORROW a; int *BORROW b; };
void set_a(struct Pair *MUT_BORROW p, int *BORROW x LIFETIME_BOUND(p)) { p->a = x; }
void f(struct Pair *MUT_BORROW p) { { int y = 0; set_a(p, &y); } int v = *p->b; }
)src", "err_dangling_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_029_Sourceandtargetthatalias) {
    expectRejected(R"src(struct Vec { int *BORROW items[8]; size_t n; };
void push(struct Vec *MUT_BORROW v, int *BORROW item) { v->items[v->n++] = item; }
void f(struct Vec *MUT_BORROW v) {
    push(v, &v->items[0]);
    v->n = 0;
}
)src", "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_LOAN_032_Returnandparametertargetstogether) {
    expectRejected(R"src(struct Vec { int *BORROW items[8]; size_t n; };
int *BORROW stash(struct Vec *MUT_BORROW v, int *BORROW item LIFETIME_BOUND(v, return)) { v->items[v->n++] = item; return item; }
void f(struct Vec *MUT_BORROW v) {
    int *BORROW r;
    { int x = 0; r = stash(v, &x); }
    int a = *r;
}
)src", "err_dangling_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_005_Castsbetweenfunctiontypes) {
    expectRejected(R"src(void borrow_only(int *BORROW p);
void owner_only(int *OWNER p);
void f(void) {
    void (*fp)(int *OWNER) = (void (*)(int *OWNER))borrow_only;
    void *v = (void *)owner_only;
    (void)fp; (void)v;
}
)src", "err_cast", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_008_printfandscanffamilies) {
    GTEST_SKIP() << "Format correctness is deferred";
}

TEST(DocEdgeCases, BC_CALL_009_Signalhandlers) {
    expectRejected(R"src(int *OWNER g;
void h(int s) { free(g); }
int main(void) { g = malloc(4); signal(SIGINT, h); *g = 1; free(g); return 0; }
)src", "err_unbodied_fn", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_010_Exithandlers) {
    expectRejected(R"src(int *OWNER g;
void bye(void) { free(g); }
int main(void) { g = malloc(4); atexit(bye); free(g); return 0; }
)src", "err_unbodied_fn", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_011_Constructorsanddestructors) {
    expectRejected(R"src(int *OWNER g;
__attribute__((constructor)) void init(void) { free(g); }
__attribute__((destructor)) static void fin(void);
)src", "err_banned_decl", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_012_Threads) {
    expectRejected(R"src(int worker(void *arg) { return *(int *)arg; }
int main(void) { thrd_t t; int local = 1; thrd_create(&t, worker, &local); return 0; }
)src", "err_unbodied_fn", doc_include_str, true);
}

TEST(DocEdgeCases, BC_CALL_013_Callstounprototypedfunctions) {
    const std::vector<std::string> flags = {std::string("-std=c17"), std::string("-I") + BCHK_TEST_INCLUDE_DIR};
    const std::string source = R"src(#include <stdlib.h>
int g();
void h(int *OWNER p) { g(p); }
int g(int *OWNER q) { free(q); return 0; }
)src";
    expectSafe(analyzeModeWithSystemSummaries(source, flags), source);
}

TEST(DocEdgeCases, BC_CALL_014_KRdefinitions) {
    const std::vector<std::string> flags = {std::string("-std=c17"), std::string("-I") + BCHK_TEST_INCLUDE_DIR};
    const std::string source = R"src(int g(q, n) int *OWNER q; int n; { free(q); return n; }
int h(r) int *r; { return *r; }
)src";
    expectRejected(analyzeSrcString(default_include_str + source, flags), source, "err_ptr_missing_role");
}

TEST(DocEdgeCases, BC_RET_003_Ownerresultfromanonownersource) {
    expectRejected(R"src(int *OWNER f(int *BORROW b) { return b; }
int *OWNER g(void) { static int s; return &s; }
int *OWNER h(int *OWNER p) { return p + 1; }
)src", "err_role_conversion", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_004_Ownerresultboundtoaborrow) {
    expectRejected(R"src(int *OWNER make(void);
void f(void) { int *BORROW b = make(); int v = *b; }
)src", "err_leak", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_007_Returningpartofaborrowedobject) {
    expectSafe(R"src(struct S { int x; int *BORROW p; };
int *BORROW fx(struct S *BORROW s LIFETIME_BOUND(return)) { return &s->x; }
int *BORROW fp(struct S *BORROW s LIFETIME_BOUND(return)) { return s->p; }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_008_Movinganownerwhileitisborrowed) {
    expectRejected(R"src(int *OWNER f(int *BORROW *MUT_BORROW out) {
    int *OWNER p = malloc(4);
    *out = p;
    return p;
}
)src", "err_borrow_moved", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_009_Nullownerresult) {
    expectSafe(R"src(int *OWNER f(int c) { if (c) return malloc(4); return NULL; }
void g(int c) { int *OWNER p = f(c); free(p); }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_010_Returnroleonredeclarations) {
    expectRejected(R"src(int *OWNER make(void);
int *BORROW make(void) { static int s; return &s; }
)src", "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_011_Wherethereturnroleiswritten) {
    expectRejected(R"src(OWNER char *a(void);
char *OWNER b(void);
char **c(void);
char *BORROW *OWNER d(void);
char **OWNER e(void);
)src", "err_ptr_missing_role", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_012_Structresultwithpointerfields) {
    expectRejected(R"src(struct S { int *BORROW p; int *OWNER o; };
struct S mk(void) { int x = 0; struct S s = { &x, malloc(4) }; return s; }
)src", "err_dangling_ret", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_013_voidpointerownerresult) {
    expectSafe(R"src(struct T { int a; };
void *OWNER make(size_t n);
void f(void) { struct T *OWNER t = make(sizeof *t); free(t); }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_016_Takinganowneroutofanoutparameter) {
    expectRejected(R"src(int *OWNER take(int *OWNER *MUT_BORROW slot) { return *slot; }
)src", "err_borrow_moved", doc_include_str, true);
}

TEST(DocEdgeCases, BC_RET_017_Borrowoutparameter) {
    expectRejected(R"src(void pick(int *BORROW *MUT_BORROW out, int *BORROW a LIFETIME_BOUND(out)) { *out = a; }
void nobound(int *BORROW *MUT_BORROW out, int *BORROW a) { *out = a; }
void local(int *BORROW *MUT_BORROW out) { int x = 0; *out = &x; }
void stat(int *BORROW *MUT_BORROW out) { static int s; *out = &s; }
void caller(void) { int *BORROW r; { int x = 0; pick(&r, &x); } int v = *r; }
)src", "err_dangling_borrow", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_005_Overlappingreturnedloans) {
    expectRejected(R"src(int g_val;
GLOBALS(returns(g_val)) int *MUT_BORROW slot(void) { return &g_val; }
void f(void) { int *MUT_BORROW a = slot(); int *MUT_BORROW b = slot(); *a = 1; *b = 2; }
)src", "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_006_Argumentstoredintoaglobal) {
    expectRejected(R"src(int *BORROW g_last;
void cache(int *BORROW p LIFETIME_BOUND(g_last)) { g_last = p; }
int s;
void ok(void) { cache(&s); }
void bad(void) { int x = 0; cache(&x); }
void reset(void) { int x = 0; cache(&x); g_last = NULL; }
)src", "err_static_borrow_esc", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_007_Storeintoaglobalwithoutabound) {
    expectSafe(R"src(int *BORROW g_last;
void cache(int *BORROW p) { g_last = p; }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_010_Effectsthroughcalleesandrecursion) {
    expectSafe(R"src(int counter;
GLOBALS(writes(counter)) void bump(void) { counter++; }
void outer(void) { bump(); }
GLOBALS(writes(counter)) void rec(int n) { if (n) { counter++; rec(n - 1); } }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_011_Effectonredeclarations) {
    expectRejected(R"src(int counter;
GLOBALS(reads(counter)) void bump(void);
GLOBALS(writes(counter)) void bump(void) { counter++; }
)src", "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_012_Invalideffectitems) {
    expectRejected(R"src(int n;
GLOBALS(reads(missing)) void a(void);
GLOBALS(drops(n)) void b(void);
void c(int x) GLOBALS(reads(x));
)src", "err_effect_unknown", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_014_Staticlocalreturnedbyafunction) {
    expectCases({
        {R"src(GLOBALS(returns(buf)) char *BORROW fmt(int v) {
    static char buf[16];
    buf[0] = (char)v;
    return buf;
}
void f(void) {
    char *BORROW a = fmt(1);
    char *BORROW b = fmt(2);
    char c = a[0];
    (void)c; (void)b;
}
)src", {"err_effect_uncovered", "err_mut_conflict"}},
    });
}

TEST(DocEdgeCases, BC_GLOB_016_Globalsthecallercannotname) {
    expectSafe(R"src(GLOBALS(writes(@cache)) void cache_put(int v);
GLOBALS(returns(@cache)) const int *BORROW cache_get(void);
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_018_Globalownersattheendoftheprogram) {
    expectSafe(R"src(int *OWNER g_buf;
int main(void) { g_buf = malloc(16); return 0; }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_020_Parentandchildoverlap) {
    expectRejected(R"src(struct In { int x; int y; };
struct State { struct In a; int b; } g_state;
GLOBALS(writes(g_state.a)) void set_a(void);
GLOBALS(reads(g_state.a.x)) int get_ax(void);
void f(void) { struct State *BORROW w = &g_state; set_a(); int v = w->b; }
void g(void) { int *MUT_BORROW px = &g_state.a.x; int v = get_ax(); *px = 1; }
)src", "err_mut_conflict", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_022_Wholeobjectoperations) {
    expectRejected(R"src(struct State { int a; int b; } g_state;
GLOBALS(reads(g_state.a)) int copy(void) { struct State c = g_state; return c.a; }
GLOBALS(writes(g_state.a)) void wipe(void) { memset(&g_state, 0, sizeof g_state); }
void use(struct State *BORROW s);
GLOBALS(reads(g_state.a)) void pass(void) { use(&g_state); }
)src", "err_effect_uncovered", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_023_Arraymembers) {
    expectRejected(R"src(struct State { int arr[8]; } g_state;
GLOBALS(writes(g_state.arr[3])) void set3(void) { g_state.arr[3] = 1; }
GLOBALS(writes(g_state.arr[i])) void seti(int i) { g_state.arr[i] = 1; }
GLOBALS(writes(g_state.arr[*])) void setany(int i) { g_state.arr[i] = 1; }
void f(void) { int *MUT_BORROW p = &g_state.arr[1]; set3(); setany(0); *p = 2; }
)src", "err_effect_unknown", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_025_Anonymousandnestedmembers) {
    expectSafe(R"src(struct State { struct { int a; int b; }; int c; } g_state;
GLOBALS(writes(g_state.a)) void set_a(void) { g_state.a = 1; }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_026_Invalidmemberpaths) {
    expectRejected(R"src(struct State { int a; int arr[4]; int *BORROW p; } g_state;
GLOBALS(reads(g_state.missing)) void a(void);
GLOBALS(reads(g_state->a)) void b(void);
GLOBALS(reads(g_state.a[0])) void c(void);
GLOBALS(reads(g_state.arr[9])) void d(void);
GLOBALS(reads(g_state.p.x)) void e(void);
)src", "err_effect_unknown", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_027_Dropeffectonamember) {
    expectCases({
        {R"src(#include <stdlib.h>
struct State@ { int *OWNER buf; int n; } g_state@;
GLOBALS(drops(g_state@.buf)) void reset@(void) {
    free(g_state@.buf);
    g_state@.buf = NULL;
}
void f@(void) {
    g_state@.buf = malloc(sizeof *g_state@.buf);
    int *BORROW b = g_state@.buf;
    int *BORROW pn = &g_state@.n;
    if (b) { }
    reset@();
    int v = *pn;
    (void)v;
}
)src", {}},
        {R"src(#include <stdlib.h>
struct State@ { int *OWNER buf; int n; } g_state@;
GLOBALS(drops(g_state@.buf)) void reset@(void) {
    free(g_state@.buf);
    g_state@.buf = NULL;
}
void f@(void) {
    g_state@.buf = malloc(sizeof *g_state@.buf);
    int *BORROW b = g_state@.buf;
    int *BORROW pn = &g_state@.n;
    if (b) { }
    reset@();
    int v = *pn;
    int w = *b;
    (void)v; (void)w;
}
)src", {"err_uaf", "err_uaf"}},
    });
}

TEST(DocEdgeCases, BC_GLOB_028_Returnedmemberloan) {
    expectCases({
        {R"src(struct State@ { int a; int b; } g_state@;
GLOBALS(returns(g_state@.a)) int *BORROW get_a@(void) { return &g_state@.a; }
GLOBALS(writes(g_state@.b)) void set_b@(void);
void f@(void) { int *BORROW r = get_a@(); set_b@(); int v = *r; (void)v; }
)src", {}},
        {R"src(struct State@ { int a; int b; } g_state@;
GLOBALS(returns(g_state@.a)) int *BORROW get_a@(void) { return &g_state@.a; }
GLOBALS(writes(g_state@.a)) void set_a@(void);
void g@(void) { int *BORROW r = get_a@(); set_a@(); int v = *r; (void)v; }
)src", {"err_mut_conflict"}},
    });
}

TEST(DocEdgeCases, BC_GLOB_029_Memberpathsonredeclarationsandacrosstranslationunits) {
    expectRejected(R"src(struct State { int a; int b; } g_state;
GLOBALS(writes(g_state.a)) void set_a(void);
GLOBALS(writes(g_state.b)) void set_a(void) { g_state.b = 1; }
)src", "err_contract_mismatch", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_030_Overlappingitemsinonedeclaration) {
    expectSafe(R"src(struct State { int a; int b; } g_state;
GLOBALS(reads(g_state), writes(g_state.a)) void f(void);
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_031_Memberpathsonopaquegroups) {
    expectRejected(R"src(GLOBALS(writes(@cache.count)) void cache_put(int v);
)src", "err_effect_unknown", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_032_Memberpathsonstaticlocalsandblockscopeextern) {
    expectSafe(R"src(struct State { int a; };
struct State g_state;
GLOBALS(returns(st.buf)) char *BORROW name(void) { static struct { char buf[8]; int n; } st; return st.buf; }
GLOBALS(writes(g_state.a)) void set_a(void) { extern struct State g_state; g_state.a = 1; }
)src", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_033_Livenessofaloanheldinaglobal) {
    expectRejected(R"src(int *BORROW g_ptr;
GLOBALS(reads(g_ptr)) int peek(void) { return *g_ptr; }
void other(void);
void ok(void) { int x = 1; g_ptr = &x; int v = peek(); g_ptr = NULL; }
void quiet(void) { int x = 1; g_ptr = &x; other(); g_ptr = NULL; }
void leak(void) { int x = 1; g_ptr = &x; }
)src", "err_static_borrow_esc", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_034_Callsthatmaywriteaglobalkeepitsloans) {
    expectRejected(R"src(int *BORROW g_ptr;
GLOBALS(writes(g_ptr)) void maybe_clear(int c) { if (c) g_ptr = NULL; }
void f(int c) { int x = 1; g_ptr = &x; maybe_clear(c); }
)src", "err_static_borrow_esc", doc_include_str, true);
}

TEST(DocEdgeCases, BC_GLOB_035_Ownereffectsandreturnedgloballoans) {
    expectRejected(R"src(int *OWNER g;
GLOBALS(returns(g)) int *OWNER duplicate(void);
void f(void) { int *OWNER p = duplicate(); free(p); free(g); g = NULL; }
)src", "err_effect_conflict", doc_include_str, true);
}
