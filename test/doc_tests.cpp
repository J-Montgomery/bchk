#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "test_utils.hpp"

using namespace test;

namespace {

Report analyzeDoc(const std::string &source, bool system = true) {
    if (system) {
        const std::string headers = "#include <stddef.h>\n"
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
                                    "#include <stdarg.h>\n";
        return analyzeWithSystemSummaries(headers + source);
    }
    return analyzeSrcString(include_str + source, args);
}

Report analyzeDocMode(const std::string &source, const std::string &mode) {
    std::vector<std::string> mode_args = args;
    mode_args[0] = mode;
    return analyzeSrcString(include_str + source, mode_args);
}

void docSafe(const std::string &source, bool system = true) {
    const Report report = analyzeDoc(source, system);
    EXPECT_TRUE(report.verified) << "Expected acceptance.\n  code: " << source;
    EXPECT_TRUE(report.errors.empty())
        << "Expected no errors.\n  code: " << source;
}

void docReject(const std::string &source, bool system = true) {
    const Report report = analyzeDoc(source, system);
    EXPECT_FALSE(report.verified) << "Expected rejection.\n  code: " << source;
    EXPECT_FALSE(report.errors.empty())
        << "Expected an error relation.\n  code: " << source;
}

void docSafeSummary(const std::string &source, const std::string &summary,
                    const std::string &tag) {
    const Report report = analyzeWithSummary(source, summary, tag);
    EXPECT_TRUE(report.verified) << "Expected acceptance.\n  code: " << source;
    EXPECT_TRUE(report.errors.empty())
        << "Expected no errors.\n  code: " << source;
}

} // namespace

TEST(DocEdgeCases, BC_TOOL_001_LanguageMode) {
    docReject("int g(); void h(void) { g(1); }");
    const Report c89 = analyzeDocMode("int *OWNER p;", "-std=c89");
    EXPECT_TRUE(c89.verified);
}

TEST(DocEdgeCases, BC_TOOL_002_ClangErrors) {
    docReject("void f(int n) { goto L; { int a[n]; L: a[0] = 0; } }");
}

TEST(DocEdgeCases, BC_TOOL_003_ConstraintViolationWarnings) {
    docReject("int *OWNER p = 4096; long v = p;");
}

TEST(DocEdgeCases, BC_TOOL_004_UnmodelledSyntax) {
    docReject("int f(int *BORROW p) { return ({ int t = *p; t; }); }");
}

TEST(DocEdgeCases, BC_TOOL_005_ToolMacroGuard) {
    docReject("#undef BORROW\nvoid f(int *BORROW p) { (void)p; }");
}

TEST(DocEdgeCases, BC_TOOL_006_LibraryNameRedefinition) {
    docReject("#define free(p) ((void)0)\n"
              "void f(void) { int *OWNER p = malloc(4); free(p); }");
}

TEST(DocEdgeCases, BC_TOOL_007_Pragmas) {
    docReject("#pragma weak helper\n");
    docSafe("#pragma STDC FP_CONTRACT ON\n");
}

TEST(DocEdgeCases, BC_TOOL_008_RoleAgreementAcrossTranslationUnits) {
    docReject("void f(int *BORROW p); void f(int *OWNER p);");
}

TEST(DocEdgeCases, BC_TOOL_009_InternalLinkageNames) {
    docSafe("static int *OWNER g;"
            "void f(void) { static int *BORROW g; (void)g; }",
            false);
}

TEST(DocEdgeCases, BC_TOOL_010_NonStaticInlineDefinitions) {
    docSafe("inline int *BORROW get(int *BORROW p) { return p; }");
}

TEST(DocEdgeCases, BC_TOOL_011_TrustedExternalContracts) {
    docSafe("void keep(int *BORROW p);"
            "void f(void) { int x = 0; keep(&x); }");
}

TEST(DocEdgeCases, BC_TOOL_012_SystemHeaders) {
    docSafe("#include <stdio.h>\n"
            "int main(void) {"
            " FILE *OWNER f = fopen(\"a\", \"r\");"
            " if (!f) return 1; fclose(f); return 0; }");
}

TEST(DocEdgeCases, BC_TOOL_013_TemporalGuaranteeConditions) {
    docSafe("void external(int *BORROW p);"
            "void f(void) { int x = 0; external(&x); }");
}

TEST(DocEdgeCases, BC_DECL_001_PointerParameterWithoutRole) {
    docReject("int f(char *ptr) { return 0; }");
}

TEST(DocEdgeCases, BC_DECL_003_RoleAnnotationPosition) {
    docReject("int f(OWNER char *a);");
    docReject("int f(char *d OWNER);");
    docSafe("int g(char *OWNER *BORROW pp);");
}

TEST(DocEdgeCases, BC_DECL_004_FunctionPointerObjectsAndParameters) {
    docSafe("void apply(void (*fn)(int));");
}

TEST(DocEdgeCases, BC_DECL_005_PointerToPointer) {
    docSafe("void f(int *OWNER *MUT_BORROW out);"
            "void g(int **MUT_BORROW out);"
            "typedef int *OWNER owned_int;"
            "void k(owned_int *BORROW p);");
    docReject("void h(int *OWNER *p);");
}

TEST(DocEdgeCases, BC_DECL_007_PointerFieldsInStructs) {
    docReject("struct Node { int value; struct Node *next; };");
}

TEST(DocEdgeCases, BC_DECL_011_ReturnValueRole) {
    docSafe("char *OWNER make(void);");
    docReject("char *find(char *BORROW s);");
}

TEST(DocEdgeCases, BC_DECL_012_Unions) {
    docReject("struct S { union { int *p; long n; }; };");
    docSafe("union U { int x; float f; };");
}

TEST(DocEdgeCases, BC_DECL_013_AtomicTypes) {
    docReject("struct S { _Atomic(int *) p; };");
    docSafe("_Atomic int counter; static atomic_flag fl = ATOMIC_FLAG_INIT;");
}

TEST(DocEdgeCases, BC_DECL_014_ThreadStorageDuration) {
    docReject("thread_local int *OWNER t;");
}

TEST(DocEdgeCases, BC_DECL_020_IncompleteStructBehindOwner) {
    docReject("struct S; void drop(struct S *OWNER p) { free(p); }");
}

TEST(DocEdgeCases, BC_DECL_024_ImplementationDefinedAttributes) {
    docReject("extern int *OWNER h __attribute__((alias(\"g\")));");
    docReject("__attribute__((constructor)) void init(void);");
}

TEST(DocEdgeCases, BC_DECL_026_AttributesWithoutTemporalEffect) {
    docSafe("static_assert(sizeof(int) == 4);"
            "[[nodiscard]] int f(void);"
            "alignas(16) int buf[4];");
}

TEST(DocEdgeCases, BC_DECL_031_RoleInheritanceAcrossPointerLevels) {
    docSafe("void drop_all(char **OWNER v, size_t n);"
            "size_t count(const char **BORROW names);"
            "void same(char *OWNER *OWNER v, size_t n);");
}

TEST(DocEdgeCases, BC_DECL_033_InvalidRoleCombinations) {
    docSafe("void a(int *MUT_BORROW *BORROW p);"
            "void b(int *OWNER *BORROW p);");
}

TEST(DocEdgeCases, BC_DECL_036_RoleSyntaxInEveryLanguageMode) {
    docSafe("int *OWNER p;", false);
}

TEST(DocEdgeCases, BC_DECL_038_NamesInAnnotationsAndSummaries) {
    docSafe("struct State { int count; } state;"
            "GLOBALS(writes(state.count)) void update(void);");
}

TEST(DocEdgeCases, BC_LIFE_001_AutomaticObjectAtScopeExit) {
    docReject("void f(int c) { int *BORROW p = 0;"
              " for (;;) { int x = 0; p = &x; if (c) break; }"
              " int v = *p; (void)v; }");
}

TEST(DocEdgeCases, BC_LIFE_002_NewObjectPerLoopIteration) {
    docReject("void f(int n) { int *BORROW p = 0;"
              " for (int i = 0; i < n; i++) { int x = i;"
              " if (p) { int y = *p; (void)y; } p = &x; } }");
}

TEST(DocEdgeCases, BC_LIFE_003_ReturningAddressOfLocal) {
    docReject("int *BORROW f(void) { int x = 0; return &x; }");
}

TEST(DocEdgeCases, BC_LIFE_004_LocalAddressStoredOutlivingFunction) {
    docReject("void f(int *MUT_BORROW *MUT_BORROW out) {"
              " int x = 0; *out = &x; }");
    docReject("struct S { int *BORROW p; };"
              "void g(struct S *MUT_BORROW s) { int y = 0; s->p = &y; }");
}

TEST(DocEdgeCases, BC_LIFE_005_ParametersAtFunctionExit) {
    docReject("void f(int *OWNER p) { }");
}

TEST(DocEdgeCases, BC_LIFE_007_StaticObjectsHoldingPointers) {
    docReject("int *OWNER g;"
              "void b(void) { free(g); }"
              "void c(void) { b(); b(); }");
}

TEST(DocEdgeCases, BC_LIFE_011_JumpPastDeclaration) {
    docReject("void f(int n) {"
              " switch (n) { int *OWNER p;"
              " case 0: free(p); break; } }");
}

TEST(DocEdgeCases, BC_LIFE_012_PointerReadBeforeAssignment) {
    docReject("void f(void) { int *OWNER p; free(p); }");
}

TEST(DocEdgeCases, BC_LIFE_013_DeadPointerValueWithoutDereference) {
    docReject("int *BORROW p;"
              "void f(void) { { int x = 0; p = &x; } int same = (p == 0);"
              " (void)same; }");
}

TEST(DocEdgeCases, BC_LIFE_014_LabelPlacement) {
    docSafe("void f(void) { goto L; L: int x = 0; (void)x; }");
}

TEST(DocEdgeCases, BC_LIFE_015_FallingOffEndOfFunction) {
    docReject("int *OWNER mk(int c) { if (c) return malloc(4); }");
}

TEST(DocEdgeCases, BC_LIFE_016_AssignAndUninitEffects) {
    docReject("int g;"
              "void f(int c) { int *BORROW p; if (c) p = &g;"
              " int v = *p; (void)v; }");
}

TEST(DocEdgeCases, BC_LIFE_017_StaticStorageStartsAsNull) {
    docSafe("int *BORROW g;"
            "void f(void) { static int *BORROW s;"
            " int *BORROW a = g; int *BORROW b = s; (void)a; (void)b; }");
}

TEST(DocEdgeCases, BC_LIFE_018_PartialInitializers) {
    docSafe("void f(void) { int x = 0;"
            " int *BORROW a[4] = {0};"
            " int *BORROW b[4] = { &x };"
            " struct P { int *BORROW p; int *BORROW q; } s = { .p = &x };"
            " int *BORROW u = a[3], *BORROW v = b[2], *BORROW w = s.q;"
            " int *OWNER e = {}; free(e); (void)u; (void)v; (void)w; }");
}

TEST(DocEdgeCases, BC_LIFE_019_PointerArraysFilledInLoop) {
    docReject("void f(int x) { int *BORROW a[4];"
              " for (int i = 0; i < 4; i++) a[i] = &x;"
              " int *BORROW p = a[0]; (void)p; }");
}

TEST(DocEdgeCases, BC_LIFE_020_AllocatedObjects) {
    docReject("struct S { int *OWNER a; int *BORROW b; };"
              "void f(void) { struct S *OWNER m = malloc(sizeof *m);"
              " struct S *OWNER c = calloc(1, sizeof *c);"
              " int *BORROW x = c->b; int *BORROW y = m->b;"
              " free(m); free(c); (void)x; (void)y; }");
}

TEST(DocEdgeCases, BC_LIFE_022_ASSUME_INIT) {
    docSafe("void f(void) { int *BORROW p ASSUME_INIT; int v = *p; (void)v; }");
}

TEST(DocEdgeCases, BC_OWN_003_OwnerArithmetic) {
    docReject("int *OWNER h(int *OWNER p) { return p + 1; }");
}

TEST(DocEdgeCases, BC_OWN_005_AllocatorClass) {
    docReject("#include <stdio.h>\n"
              "void f(void) { FILE *OWNER f = fopen(\"a\", \"r\"); free(f); }");
}

TEST(DocEdgeCases, BC_OWN_006_UseAfterMove) {
    docReject("void f(void) { int *OWNER a = malloc(4);"
              " int *OWNER b = a; free(b); (void)a; }");
}

TEST(DocEdgeCases, BC_OWN_007_ChainedAssignment) {
    docReject("int *OWNER a; int *OWNER b;"
              "void f(void) { a = b = malloc(4); free(a); free(b); }");
}

TEST(DocEdgeCases, BC_OWN_008_AssignmentInsideCondition) {
    docSafe("void f(void) { int *OWNER p = malloc(8);"
            " if (p == 0) return; free(p); }");
}

TEST(DocEdgeCases, BC_OWN_009_MoveOutOfFieldThroughPointer) {
    docReject("struct S { int *OWNER p; };"
              "int *OWNER take(struct S *MUT_BORROW s) { return s->p; }");
}

TEST(DocEdgeCases, BC_OWN_010_StoreOverLiveOwner) {
    docReject("void f(void) { int *OWNER p = malloc(4); p = malloc(8); }");
}

TEST(DocEdgeCases, BC_OWN_011_WeakUpdates) {
    docReject("int *OWNER a[2] = { malloc(4), malloc(4) };"
              "void f(int i) { free(a[0]); a[i] = malloc(4); *a[0] = 1; }");
}

TEST(DocEdgeCases, BC_OWN_012_DiscardedOwner) {
    docReject("void f(void) { malloc(4); }");
}

TEST(DocEdgeCases, BC_OWN_013_OwnerAtScopeEnd) {
    docReject("void f(void) { int *OWNER p = malloc(4); (void)p; }");
}

TEST(DocEdgeCases, BC_OWN_014_DoubleFree) {
    docReject("void f(void) { int *OWNER p = malloc(4); free(p); free(p); }");
}

TEST(DocEdgeCases, BC_OWN_015_UseAfterFree) {
    docReject("void f(void) { int *OWNER p = malloc(4);"
              " int *BORROW q = p; free(p); int v = *q; (void)v; }");
}

TEST(DocEdgeCases, BC_OWN_016_FreeWhileBorrowed) {
    docReject("void f(void) { int *OWNER p = malloc(4);"
              " int *BORROW q = p; free(p); (void)q; }");
}

TEST(DocEdgeCases, BC_OWN_017_NestedOwners) {
    docReject("struct S { int *OWNER p; };"
              "void drop(struct S *OWNER s) { free(s); }");
}

TEST(DocEdgeCases, BC_OWN_021_ParametersOfMain) {
    docReject("int main(int argc, char **OWNER argv) {"
              " free(argv[1]); return argc; }");
}

TEST(DocEdgeCases, BC_OWN_022_OneDestroyFunctionPerType) {
    docReject("struct Node { int *OWNER p; };"
              "DESTROY void node_free(struct Node *OWNER n);"
              "void f(struct Node *OWNER n) { free(n); }");
}

TEST(DocEdgeCases, BC_OWN_026_OrdinaryWritesThroughOwner) {
    docReject("void f(int *OWNER p) { *p = 2; free(p); }");
}

TEST(DocEdgeCases, BC_OWN_027_OwnershipCycles) {
    docReject("struct Node { struct Node *OWNER next; };"
              "void f(void) { struct Node *OWNER p = malloc(sizeof *p);"
              " p->next = p; free(p); }");
}

TEST(DocEdgeCases, BC_LOAN_001_AddressOf) {
    docReject("void f(void) { int x = 0; int *BORROW b = &x;"
              " int *MUT_BORROW m = &x; *m = 1; int v = *b; (void)v; }");
}

TEST(DocEdgeCases, BC_LOAN_004_SharedBorrowWithLiveMutableBorrow) {
    docReject("void f(void) { int x = 0; int *MUT_BORROW m = &x;"
              " int *BORROW b = &x; *m = 1; int v = *b; (void)v; }");
}

TEST(DocEdgeCases, BC_LOAN_005_WriteThroughSharedBorrow) {
    docReject("void f(int *BORROW b) { *b = 1; (*b)++; }");
}

TEST(DocEdgeCases, BC_LOAN_009_ArrayIndices) {
    docSafe("int arr[4];"
            "void f(void) { int *MUT_BORROW a = &arr[0];"
            " int *MUT_BORROW b = &arr[1]; *a = 1; *b = 2; }");
    docReject("int arr[4];"
              "void f(int i) { int *MUT_BORROW a = &arr[0];"
              " int *MUT_BORROW c = &arr[i]; *a = 1; *c = 2; }");
}

TEST(DocEdgeCases, BC_LOAN_012_ReborrowThroughParameters) {
    docSafe("void set(int *MUT_BORROW p) { *p = 1; }"
            "void f(int *MUT_BORROW m) { set(m); *m = 2; }");
}

TEST(DocEdgeCases, BC_LOAN_014_LifetimeBoundsBetweenPlaces) {
    docReject("int *BORROW first(int *BORROW a, int *BORROW b);"
              "int *BORROW f(void) { int x = 0; int y = 0;"
              " return first(&x, &y); }");
}

TEST(DocEdgeCases, BC_LOAN_016_BorrowReturnedWithoutBound) {
    docSafe("int *BORROW pick(int *BORROW a) { return a; }");
    docReject("int *BORROW pick2(int *BORROW a);"
              "void f(int *BORROW a) { int *BORROW r = pick2(a); (void)r; }");
}

TEST(DocEdgeCases, BC_LOAN_017_BoundBetweenInputParameters) {
    docReject("struct Vec { int *MUT_BORROW items[4]; };"
              "void push(struct Vec *MUT_BORROW v, int *BORROW p"
              " LIFETIME_BOUND(v->items[0]));"
              "void f(struct Vec *MUT_BORROW v) {"
              " { int x = 1; push(v, &x); } }");
}

TEST(DocEdgeCases, BC_LOAN_020_BoundsOnCalleeChecks) {
    docReject("int *BORROW pick(int *BORROW a LIFETIME_BOUND(return),"
              " int *BORROW b) { return b; }");
}

TEST(DocEdgeCases, BC_LOAN_025_MutualBounds) {
    docReject("struct N { struct N *MUT_BORROW peer; };"
              "void link(struct N *MUT_BORROW a LIFETIME_BOUND(b),"
              " struct N *MUT_BORROW b LIFETIME_BOUND(a));"
              "void f(void) { struct N p = {0}, q = {0};"
              " link(&p, &q); p.peer = 0; }");
}

TEST(DocEdgeCases, BC_LOAN_030_BoundedCallInLoop) {
    docReject("struct Vec { int *MUT_BORROW items[4]; };"
              "void push(struct Vec *MUT_BORROW v, int *BORROW p"
              " LIFETIME_BOUND(v->items[0]));"
              "void f(struct Vec *MUT_BORROW v, int n) {"
              " for (int i = 0; i < n; i++) { int x = i; push(v, &x); } }");
}

TEST(DocEdgeCases, BC_LOAN_031_ConditionalBoundedCall) {
    docReject("struct Vec { int *MUT_BORROW items[4]; };"
              "void push(struct Vec *MUT_BORROW v, int *BORROW p"
              " LIFETIME_BOUND(v->items[0]));"
              "void f(struct Vec *MUT_BORROW v, int c) {"
              " int x = 1; if (c) push(v, &x); }");
}

TEST(DocEdgeCases, BC_LOAN_033_BoundsOnFunctionsWithoutBody) {
    docSafe("int *BORROW pick(int *BORROW a LIFETIME_BOUND(return));");
}

TEST(DocEdgeCases, BC_EXPR_001_UnsequencedOperands) {
    docReject("int take(int *OWNER p) { free(p); return 0; }"
              "int f(int *OWNER o) { const int *BORROW b = o;"
              " return *b + take(o); }");
}

TEST(DocEdgeCases, BC_EXPR_002_SequencedOperators) {
    docSafe("int f(int *BORROW p, int c) {"
            " if (p && *p) { } int v = c ? *p : 0; return v; }");
}

TEST(DocEdgeCases, BC_EXPR_003_AssignmentStoreTiming) {
    docReject("void f(void) { int *OWNER o = malloc(sizeof *o);"
              " int *MUT_BORROW p = o; *p = (free(o), 1); }");
}

TEST(DocEdgeCases, BC_EXPR_004_UnevaluatedOperands) {
    docSafe("int f(int *OWNER p) { free(p); return sizeof *p; }");
}

TEST(DocEdgeCases, BC_EXPR_005_GenericSelection) {
    docSafe("int a; int b;"
            "void f(void) { int *BORROW r = _Generic(0, int: &a, default: &b);"
            " (void)r; }");
}

TEST(DocEdgeCases, BC_EXPR_006_CastsChangingTypeOrRole) {
    docReject("struct A { int *OWNER p; };"
              "void f(void) { struct A *MUT_BORROW a = malloc(sizeof *a);"
              " void *OWNER m = a; free(m); }");
}

TEST(DocEdgeCases, BC_EXPR_007_ByteAccessToPointerStorage) {
    docReject("void f(void) { int *OWNER a = malloc(4);"
              " unsigned char *BORROW s = (unsigned char *)&a;"
              " unsigned char *MUT_BORROW d = (unsigned char *)&a;"
              " d[0] = s[0]; }");
}

TEST(DocEdgeCases, BC_EXPR_008_StructAndFirstMember) {
    docReject("struct S { int x; int y; };"
              "void f(struct S *MUT_BORROW s) {"
              " int *MUT_BORROW a = &s->x;"
              " struct S *MUT_BORROW t = (struct S *)a;"
              " t->y = 1; s->y = 2; }");
}

TEST(DocEdgeCases, BC_EXPR_009_OffsetofAndContainerOf) {
    docReject("struct S { int a; int b; } s;"
              "void f(void) { int *MUT_BORROW pb = &s.b;"
              " struct S *MUT_BORROW whole ="
              " (struct S *)((char *)pb - offsetof(struct S, b));"
              " (void)whole; }");
}

TEST(DocEdgeCases, BC_EXPR_010_IntegerToPointer) {
    docReject("int *BORROW p = (int *)0x1000;");
}

TEST(DocEdgeCases, BC_EXPR_011_NullPointerConstants) {
    docSafe("void f(void) { int *BORROW a = 0;"
            " int *BORROW b = nullptr; nullptr_t z = nullptr;"
            " int *BORROW c = z; void *OWNER d = nullptr;"
            " (void)a; (void)b; (void)c; }");
}

TEST(DocEdgeCases, BC_EXPR_012_AggregateCopy) {
    docSafe("struct S { int *OWNER p; int *BORROW q; int x; };"
            "void sink(struct S s);"
            "struct S dup(struct S s) { return s; }");
}

TEST(DocEdgeCases, BC_EXPR_013_InitializerLists) {
    docReject("struct S { int a; int *BORROW p; };"
              "struct S mk(void) { int x = 0; struct S s = { 1, &x };"
              " return s; }");
}

TEST(DocEdgeCases, BC_EXPR_014_OverriddenDesignatedInitializer) {
    docReject("struct S { int *OWNER p; };"
              "void f(void) { struct S s = { .p = malloc(4), .p = 0 };"
              " free(s.p); }");
}

TEST(DocEdgeCases, BC_EXPR_015_AddressConstants) {
    docSafe("int g[4];"
            "static int *BORROW q = &g[1];"
            "static int *BORROW r = g + 2;");
}

TEST(DocEdgeCases, BC_EXPR_016_PointerSubtractionAndComparison) {
    docSafe("void f(int *BORROW p, int *BORROW q) {"
            " long d = q - p; if (p < q) { } (void)d; }");
}

TEST(DocEdgeCases, BC_EXPR_017_StatementExpressions) {
    docReject("int f(int *BORROW p) { return ({ int t = *p; t; }); }");
}

TEST(DocEdgeCases, BC_EXPR_018_CompoundAssignmentOnPointers) {
    docSafe("void f(int *BORROW p) { p += 2; }");
}

TEST(DocEdgeCases, BC_EXPR_019_FieldCopyAliasesField) {
    docSafe("struct S { int *BORROW q; int *OWNER o;"
            " struct In { int *BORROW r; } in; };"
            "void f(struct S *MUT_BORROW s, struct S *MUT_BORROW t) {"
            " int *BORROW x = s->q; t->in = s->in; (void)x; }");
}

TEST(DocEdgeCases, BC_EXPR_020_FieldLoansAndMixedRoles) {
    docSafe("struct M { int *BORROW q; int *MUT_BORROW m; };"
            "void f(void) { int x = 0, y = 0;"
            " struct M a = { &x, &y }; struct M b = a; *b.m = 1; }");
}

TEST(DocEdgeCases, BC_EXPR_021_SourceAfterStructCopy) {
    docReject("struct S { int *OWNER p; };"
              "void f(void) { struct S a = { malloc(4) }; struct S b = a;"
              " free(a.p); free(b.p); }");
}

TEST(DocEdgeCases, BC_EXPR_022_StoresAfterStructCopy) {
    docSafe("struct P { int *BORROW a; int *BORROW b; }; int g;"
            "void f(void) { struct P s;"
            " { int x = 0; struct P t = { &x, &g }; s = t; s.a = &g; }"
            " int v = *s.a; int w = *s.b; (void)v; (void)w; }");
}

TEST(DocEdgeCases, BC_EXPR_023_StructValuesThroughTemporaries) {
    docSafe("struct P { int *BORROW a; int *BORROW b; }; int g;"
            "struct P pass(struct P p) { return p; }"
            "void f(void) { struct P r;"
            " { int x = 0; r = pass((struct P){ &g, &x }); }"
            " int v = *r.a; (void)v; }");
}

TEST(DocEdgeCases, BC_FLOW_001_NoreturnFunctionThatReturns) {
    docReject("[[noreturn]] void die(void) { }"
              "void f(void) { int *OWNER p = malloc(4); free(p);"
              " die(); *p = 1; }");
}

TEST(DocEdgeCases, BC_FLOW_002_NoreturnPrototype) {
    docSafe("[[noreturn]] void fatal(const char *BORROW msg);");
}

TEST(DocEdgeCases, BC_FLOW_003_Unreachable) {
    docSafe("int f(int c) { switch (c) { case 0: return 0; }"
            " __builtin_unreachable(); }");
}

TEST(DocEdgeCases, BC_FLOW_004_IrreducibleControlFlow) {
    docReject("void f(int c) { int *BORROW p = 0;"
              " L: { int x = 0; p = &x; } if (c) goto L;"
              " int v = *p; (void)v; }");
}

TEST(DocEdgeCases, BC_FLOW_005_ComputedGoto) {
    docReject("void f(void) { void *t = &&L; goto *t; L: ; }");
}

TEST(DocEdgeCases, BC_FLOW_006_InlineAssembly) {
    docReject("void f(int *BORROW p) {"
              " __asm__(\"\" : : \"r\"(p) : \"memory\"); }");
}

TEST(DocEdgeCases, BC_FLOW_007_SetjmpAndLongjmp) {
    docReject("#include <setjmp.h>\n"
              "jmp_buf jb;"
              "void f(void) { int *OWNER p = malloc(4);"
              " if (setjmp(jb) == 0) { free(p); longjmp(jb, 1); }"
              " else { *p = 1; } }");
}

TEST(DocEdgeCases, BC_FLOW_008_ProgramTermination) {
    docSafe("void f(void) { int *OWNER p = malloc(4);"
            " if (!p) exit(1); free(p); }");
}

TEST(DocEdgeCases, BC_FLOW_009_NestedFunctionsAndBlocks) {
    docReject("void f(void) { int g(int x) { return x; } }");
}

TEST(DocEdgeCases, BC_FLOW_010_CleanupAttribute) {
    docReject("void drop(int *OWNER p);"
              "void f(void) { int *OWNER p"
              " __attribute__((cleanup(drop))) = malloc(4); }");
}

TEST(DocEdgeCases, BC_FLOW_011_TwoPointsPerCFGElement) {
    docReject("void f(int *OWNER p, int *OWNER q) {"
              " int *BORROW b = q; free(p);"
              " int *OWNER t = realloc(q, 16);"
              " if (!t) { free(q); return; } q = t;"
              " int v = *b; (void)v; free(q); }");
}

TEST(DocEdgeCases, BC_CALL_001_DirectCallInTranslationUnit) {
    docReject("void take(int *OWNER p) { free(p); }"
              "void f(void) { int *OWNER p = malloc(4);"
              " take(p); *p = 1; }");
}

TEST(DocEdgeCases, BC_CALL_002_CallWithoutBodyOrSummary) {
    docSafe("void ext(int *BORROW p);"
            "void f(void) { int x = 0; ext(&x); }");
    docReject("void ext2(int *p);"
              "void f(void) { int x = 0; ext2(&x); }");
}

TEST(DocEdgeCases, BC_CALL_003_IndirectCall) {
    docReject("void take(int *OWNER p);"
              "void f(int *OWNER p) { void (*fp)(int *OWNER) = take;"
              " fp(p); }");
}

TEST(DocEdgeCases, BC_CALL_004_FunctionAddressAsValue) {
    docSafe("void f(void); void (*fp)(void) = f;");
}

TEST(DocEdgeCases, BC_CALL_006_VariadicFunctionDefinitions) {
    docReject("#include <stdarg.h>\n"
              "int *OWNER take(int n, ...) { va_list ap;"
              " va_start(ap, n); int *OWNER p = va_arg(ap, int *);"
              " va_end(ap); return p; }");
}

TEST(DocEdgeCases, BC_CALL_007_VariadicPointerArguments) {
    docReject("extern int register_all(int n, ...);"
              "void f(int *OWNER p) { register_all(1, p); free(p); }");
}

TEST(DocEdgeCases, BC_CALL_015_InferredContracts) {
    docReject("int counter;"
              "struct Vec { int *BORROW items[8]; unsigned long n; };"
              "void push(struct Vec *MUT_BORROW v, int *BORROW item) {"
              " v->items[v->n++] = item; counter++; }"
              "void f(struct Vec *MUT_BORROW v) {"
              " { int x = 0; push(v, &x); } int y = *v->items[0]; (void)y; }");
}

TEST(DocEdgeCases, BC_RET_001_OwnerResultAtCallSite) {
    docSafe("int *OWNER make(void) { return malloc(4); }"
            "void f(void) { int *OWNER p = make(); free(p); }");
}

TEST(DocEdgeCases, BC_RET_002_ReturningOwnerMovesIt) {
    docReject("int *OWNER bad(int *OWNER p) { free(p); return p; }");
}

TEST(DocEdgeCases, BC_RET_005_BorrowResultAndBound) {
    docSafe("const char *BORROW name(void) { return \"fixed\"; }"
            "int g; int *BORROW glob(void) { return &g; }");
    docReject("int *BORROW first(int *BORROW a LIFETIME_BOUND(return),"
              " int *BORROW b) { return b; }");
}

TEST(DocEdgeCases, BC_RET_006_MutableBorrowResultAtCallSite) {
    docReject("int *MUT_BORROW at(int *MUT_BORROW a LIFETIME_BOUND(return),"
              " unsigned long i);"
              "void f(int *MUT_BORROW arr) {"
              " int *MUT_BORROW p = at(arr, 0); arr[1] = 1; *p = 2; }");
}

TEST(DocEdgeCases, BC_RET_014_OwnerOutParameter) {
    docReject("void make(int *OWNER *MUT_BORROW out) { *out = malloc(4); }"
              "void g(void) { int *OWNER p = malloc(4); make(&p); free(p); }");
}

TEST(DocEdgeCases, BC_RET_015_OutParameterNotWrittenOnEveryPath) {
    docReject("void maybe(int *OWNER *MUT_BORROW out, int c) {"
              " if (c) *out = malloc(4); }"
              "void f(int c) { int *OWNER p; maybe(&p, c); free(p); }");
}

TEST(DocEdgeCases, BC_RET_018_TwoOutParametersForSamePlace) {
    docReject("void two(int *OWNER *MUT_BORROW a, int *OWNER *MUT_BORROW b);"
              "void f(void) { int *OWNER p = 0; two(&p, &p); }");
}

TEST(DocEdgeCases, BC_GLOB_001_ReadEffectAgainstMutableBorrow) {
    docReject("int counter;"
              "GLOBALS(reads(counter)) int peek(void) { return counter; }"
              "void f(void) { int *MUT_BORROW p = &counter; *p = 1;"
              " int v = peek(); *p = 2; (void)v; }");
}

TEST(DocEdgeCases, BC_GLOB_002_WriteEffectAgainstBorrow) {
    docReject("int counter;"
              "GLOBALS(writes(counter)) void bump(void) { counter++; }"
              "void f(void) { const int *BORROW r = &counter; bump();"
              " int v = *r; (void)v; }");
}

TEST(DocEdgeCases, BC_GLOB_003_DropEffectInvalidatesLoans) {
    docReject("int *OWNER g_buf;"
              "GLOBALS(returns(g_buf)) int *BORROW cur(void);"
              "GLOBALS(drops(g_buf)) void reset(void);"
              "void f(void) { int *BORROW b = cur(); reset();"
              " int v = *b; (void)v; }");
}

TEST(DocEdgeCases, BC_GLOB_004_ReturnedGlobalLoanInvalidation) {
    docReject("int *OWNER g_buf;"
              "GLOBALS(returns(g_buf)) int *BORROW cur(void) {"
              " return g_buf; }"
              "GLOBALS(drops(g_buf)) void reset(void);"
              "void f(void) { int *BORROW b = cur(); reset();"
              " int v = *b; (void)v; }");
}

TEST(DocEdgeCases, BC_GLOB_008_EffectUsedButNotDeclared) {
    docReject("int counter;"
              "void bump(void) { counter++; }"
              "GLOBALS(reads(counter)) void tick(void) { counter = 0; }");
}

TEST(DocEdgeCases, BC_GLOB_009_EffectDeclaredButNotUsed) {
    docSafe("int counter;"
            "GLOBALS(writes(counter)) int peek(void) { return counter; }");
}

TEST(DocEdgeCases, BC_GLOB_013_GlobalOwnerStateAtExit) {
    docReject("int *OWNER g_buf;"
              "GLOBALS(drops(g_buf)) void leave_dangling(void) {"
              " free(g_buf); }");
}

TEST(DocEdgeCases, BC_GLOB_015_ArgumentAliasesEffectTarget) {
    docReject("int counter;"
              "GLOBALS(writes(counter)) void add(int *BORROW p) {"
              " counter += *p; }"
              "void f(void) { add(&counter); }");
}

TEST(DocEdgeCases, BC_GLOB_017_BodilessFunctionsAndSummaries) {
    docSafe("int err; GLOBALS(writes(err)) double my_sqrt(double x);");
}

TEST(DocEdgeCases, BC_GLOB_019_DisjointMemberEffects) {
    docReject("struct State { int a; int b; } g_state;"
              "GLOBALS(writes(g_state.a)) void set_a(int v) {"
              " g_state.a = v; }"
              "void bad(void) { int *MUT_BORROW pa = &g_state.a;"
              " set_a(1); *pa = 2; }");
}

TEST(DocEdgeCases, BC_GLOB_021_CoverageOfMemberEffects) {
    docReject("struct In { int x; int y; };"
              "struct State { struct In a; int b; } g_state;"
              "GLOBALS(writes(g_state.a)) void other(void) { g_state.b = 1; }");
}

TEST(DocEdgeCases, BC_GLOB_024_PathsThroughGlobalPointer) {
    docReject("struct S { int x; int y; };"
              "struct S *MUT_BORROW g_ptr;"
              "GLOBALS(writes(g_ptr->x)) void setx(void) { g_ptr->x = 1; }"
              "void g(void) { int *MUT_BORROW px = &g_ptr->x; setx();"
              " *px = 2; }");
}

TEST(DocEdgeCases, BC_LIB_001_SummaryBinding) {
    docReject("static void free(void *p) { (void)p; }"
              "static void *malloc(unsigned long n) { return 0; }"
              "void f(void) { char *OWNER p = malloc(8); free(p); }",
              false);
}

TEST(DocEdgeCases, BC_LIB_002_BuiltinSpellings) {
    docSafe("void f(void) { void *OWNER q = __builtin_malloc(4);"
            " __builtin_free(q); }");
}

TEST(DocEdgeCases, BC_LIB_003_LibraryMacrosAndGenericForms) {
    docReject("void f(const char *BORROW s) {"
              " char *MUT_BORROW m = strchr(s, 'x'); *m = 'y'; }");
}

TEST(DocEdgeCases, BC_LIB_004_Allocation) {
    docSafe("void f(void) { int *OWNER p = malloc(4);"
            " int *OWNER q = calloc(4, sizeof *q);"
            " int *OWNER r = aligned_alloc(64, 128);"
            " free(p); free(q); free(r); }");
}

TEST(DocEdgeCases, BC_LIB_005_Free) { docSafe("void f(void) { free(0); }"); }

TEST(DocEdgeCases, BC_LIB_006_Realloc) {
    docSafe("void f(void) { int *OWNER p = malloc(4 * sizeof *p);"
            " p = realloc(p, 8 * sizeof *p); free(p); }");
}

TEST(DocEdgeCases, BC_LIB_007_ReallocWithSizeZero) {
    docSafe("void f(void) { int *OWNER p = malloc(4);"
            " p = realloc(p, 8 * sizeof *p); free(p); }");
}

TEST(DocEdgeCases, BC_LIB_008_FreeSizedAndAligned) {
    docReject("#include <stddef.h>\n"
              "void f(void) { void *OWNER q = malloc(10);"
              " free_sized(q, 20); }");
}

TEST(DocEdgeCases, BC_LIB_009_MemcpyAndMemmove) {
    docReject("void f(int *OWNER o2, int *OWNER b) {"
              " memcpy(&o2, &b, sizeof o2); }");
}

TEST(DocEdgeCases, BC_LIB_010_MemsetAndMemsetExplicit) {
    docReject("void f(void) { int *OWNER p = malloc(4);"
              " memset(&p, 0, sizeof p); }");
}

TEST(DocEdgeCases, BC_LIB_011_CallsWithSizeZero) {
    docReject("void f(int *OWNER p) { free(p); memset(p, 0, 0); }");
}

TEST(DocEdgeCases, BC_LIB_012_ResultsAliasingArgument) {
    docReject("void f(void) { char *OWNER a = malloc(8);"
              " char *OWNER b = strcpy(a, \"x\");"
              " free(a); free(b); }");
}

TEST(DocEdgeCases, BC_LIB_013_SearchFunctions) {
    docReject("char *g(void) { char buf[8] = \"ab\";"
              " return strchr(buf, 'a'); }");
}

TEST(DocEdgeCases, BC_LIB_014_StrdupAndStrndup) {
    docReject("void f(const char *BORROW s) {"
              " char *OWNER d = strdup(s); (void)d; }");
}

TEST(DocEdgeCases, BC_LIB_015_StaticLibraryStorage) {
    docReject("void f(void) { const char *BORROW a = strerror(1);"
              " const char *BORROW b = strerror(2); (void)a; (void)b; }");
}

TEST(DocEdgeCases, BC_LIB_016_RetainedPointers) {
    docReject("#include <stdio.h>\n"
              "void f(char *BORROW s) { char *BORROW t = strtok(s, \" \");"
              " free(s); strtok(0, \" \"); (void)t; }");
}

TEST(DocEdgeCases, BC_LIB_017_FILEStreams) {
    docReject("void f(void) { FILE *OWNER file = fopen(\"a\", \"r\");"
              " fclose(file); fgetc(file); }");
}

TEST(DocEdgeCases, BC_LIB_018_StandardStreams) {
    docSafe("void f(void) { fgetc(stdin); fputc('a', stdout); }");
}

TEST(DocEdgeCases, BC_LIB_019_FILEByValue) {
    docReject("void f(FILE *BORROW fp) { FILE copy = *fp; fclose(&copy); }");
}

TEST(DocEdgeCases, BC_LIB_020_ByteInputIntoPointerStorage) {
    docReject("struct S { int *BORROW p; } v;"
              "void f(FILE *MUT_BORROW fp) { fread(&v, sizeof v, 1, fp); }");
}

TEST(DocEdgeCases, BC_LIB_021_ConversionFunctionsWithEndptr) {
    docReject("char *BORROW g;"
              "void f(void) { char buf[8] = \"12x\";"
              " strtol(buf, &g, 10); }");
}

TEST(DocEdgeCases, BC_LIB_022_QsortAndBsearchCallbacks) {
    docSafe("#include <stdlib.h>\n"
            "static int cmp(const void *BORROW a, const void *BORROW b) {"
            " (void)a; (void)b; return 0; }"
            "void f(void) { int v[4] = {0}; qsort(v, 4, sizeof v[0], cmp); }");
}

TEST(DocEdgeCases, BC_LIB_023_Assert) {
    docSafeSummary("#include <assert.h>\n"
                   "void f(int *BORROW p) { assert(p != 0); }",
                   "#include <borrowck.h>\n"
                   "EXITS void __assert_fail(const char *BORROW assertion,"
                   " const char *BORROW file, unsigned int line,"
                   " const char *BORROW function);",
                   "assert_doc");
}

TEST(DocEdgeCases, BC_LIB_024_errno) {
    docSafeSummary("#include <errno.h>\n"
                   "void f(void) { errno = 0; int e = errno; (void)e; }",
                   "#include <borrowck.h>\n"
                   "int *MUT_BORROW __errno_location(void)"
                   " GLOBALS(writes(@errno), returns(@errno));",
                   "errno_doc");
}

TEST(DocEdgeCases, BC_LIB_025_Alloca) {
    docReject("void f(void) { int *BORROW p = alloca(16); (void)p; }");
}

TEST(DocEdgeCases, BC_LIB_026_AddressInspection) {
    docSafe("size_t memalignment(const void *BORROW p);"
            "void f(void) { int *OWNER p = malloc(4);"
            " unsigned long a = memalignment(p); free(p); (void)a; }");
}

TEST(DocEdgeCases, BC_LIB_027_KillDependencyAndFences) {
    docSafe("#include <stdatomic.h>\n"
            "void f(int *BORROW p) { int *BORROW q = kill_dependency(p);"
            " (void)q; }");
}

TEST(DocEdgeCases, BC_LIB_028_OutputBufferFunctions) {
    docSafe("void f(char *BORROW text) {"
            " snprintf(0, 0, \"%s\", text); }");
}

TEST(DocEdgeCases, BC_LIB_029_TimeFunctionsWriteCallerObject) {
    docSafe("void f(void) { time_t t; time(&t); (void)t; }");
}

TEST(DocEdgeCases, BC_LIB_030_WideAndMultibyteStateFlows) {
    docReject("void f(wchar_t *MUT_BORROW text, wchar_t *BORROW sep) {"
              " wchar_t *MUT_BORROW state = 0;"
              " wchar_t *MUT_BORROW token = wcstok(text, sep, &state);"
              " token = wcstok(0, sep, &state); (void)token; }");
}

TEST(DocEdgeCases, BC_LIB_031_AnnexKBoundsChecking) {
    docReject("void f(void *MUT_BORROW dst, const void *BORROW src,"
              " unsigned long size) { memcpy_s(dst, size, src, size); }");
}

TEST(DocEdgeCases, BC_LIB_032_ConditionalSummaryTransitions) {
    docSafe("void f(char *BORROW text) {"
            " char *BORROW end = 0; strtol(text, &end, 10);"
            " snprintf(0, 0, \"%s\", end); }");
}
