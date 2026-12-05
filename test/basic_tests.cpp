#include <gtest/gtest.h>
#include <string>
#include <vector>

#include "test_utils.hpp"

using namespace test;

TEST(Corpus, SanityCheck) { expectSafe("int f(){ return 0; }"); }

TEST(Corpus, UnreachableBuiltinIsModeled) {
    expectSafe("int f(int c) { if (c) return 0; __builtin_unreachable(); }");
}

TEST(FnDecls, UncalledPrototypesAreSafe) {
    expectSafe("int f();");
    expectSafe("void ext(int *BORROW p);");
}

TEST(FnDecls, PointerFreeBodilessCallIsTrusted) {
    expectSafe("int f(); int g() { return f(); }");
}

TEST(FnDecls, AnnotatedBodilessCallIsTrusted) {
    expectSafe("void ext(int *BORROW p);"
               "void f() { int x = 0; ext(&x); }");
}

TEST(FnDecls, UnannotatedBodilessCallIsRejected) {
    expectRejected("void ext(int *p);"
                   "void f() { int x = 0; ext(&x); }",
                   "err_ptr_missing_role");
    expectRejected("void ext(int *p);"
                   "void f() { int x = 0; ext(&x); }",
                   "err_unbodied_fn");
}

TEST(PtrAnnotations, RoleAfterStarIsAccepted) {
    expectCases({
        {"DESTROY void drop(char *OWNER p);"
         "int @(char *OWNER p) { drop(p); return 0; }", {}},
        {"int @(char *BORROW p) { return 0; }", {}},
        {"int @(char *MUT_BORROW p) { return 0; }", {}},
        {"void @(int *OWNER *MUT_BORROW out) {}", {}},
        {"void @(int **MUT_BORROW out) {}", {}},
        {"typedef int *OWNER @0;"
         "void @1(@0 *BORROW p) {}",
         {}},
        {"typedef int *OWNER @0;"
         "void @1(@0 *BORROW p) {}",
         {}},
    });
}

TEST(PtrAnnotations, RolesOutsideThePointerOrAfterTheNameFail) {
    expectCases({
        {"int @(char OWNER *p) { return 0; }", {"err_ptr_missing_role"}},
        {"int @(char BORROW *p) { return 0; }", {"err_ptr_missing_role"}},
        {"int @(char MUT_BORROW *p) { return 0; }", {"err_ptr_missing_role"}},
        {"void @(int *OWNER *p) {}", {"err_ptr_missing_role"}},
    });
    expectRejected("int f(OWNER char *p) { return 0; }", "err_extract");
    expectRejected("int f(char *p OWNER) { return 0; }", "err_extract");
    expectRejected("int f(char *p BORROW) { return 0; }", "err_extract");
}

TEST(PtrAnnotations, MissingRolesInFieldsAndReturnsFail) {
    expectCases({
        {"struct @ { int *OWNER p; };", {}},
        {"struct @ { int *p; };", {"err_ptr_missing_role"}},
        {"char *OWNER @(void);", {}},
        {"char *@(void);", {"err_ptr_missing_role"}},
    });
}

TEST(Annotations, LifetimeBoundsAndGlobalsParse) {
    expectCases({
        {"int *BORROW @(int *BORROW a LIFETIME_BOUND(return))"
         " { return a; }",
         {}},
        {"int @0; GLOBALS(reads(@0)) int @1(void) { return @0; }", {}},
        {"struct @0 { int a; } @1;"
         "GLOBALS(writes(@1.a)) void @2(void) { @1.a = 1; }",
         {}},
        {"int @; GLOBALS(reads(missing)) void @0(void);", {"err_extract"}},
        {"int *BORROW @(int *BORROW a LIFETIME_BOUND(missing))"
         " { return a; }",
         {"err_extract"}},
        {"struct @0 { int a; } @1;"
         "GLOBALS(reads(@1.missing)) void @2(void);",
         {"err_extract"}},
    });
}

TEST(ContractClauses, ValidClausesAreAccepted) {
    expectCases({
        {"void @(int *OWNER *MUT_BORROW out) OUT(out);", {}},
        {"void @(int *OWNER *MUT_BORROW out) OUT(out) INIT(out);", {}},
        {"void @(int *OWNER *MUT_BORROW out) MAY_INIT(out);", {}},
        {"void @(int *OWNER *MUT_BORROW out) MAY_INIT(out) INIT(out);", {}},
        {"void @(int *BORROW p) RETAIN(p);", {}},
        {"void @(int *MUT_BORROW p) RETAIN(p);", {}},
        {"void @(int *OWNER *MUT_BORROW a, int *OWNER *MUT_BORROW b)"
         " OUT(a, b) INIT(a, b);",
         {}},
        {"void @(int *OWNER *MUT_BORROW out) OUT(0);", {}},
        {"void @(int *OWNER *MUT_BORROW) OUT(0);", {}},
    });
}

TEST(ContractClauses, SlotShapeIsChecked) {
    expectCases({
        {"void @(int *OWNER *OWNER out) OUT(out);", {"err_contract_slot"}},
        {"void @(int **MUT_BORROW out) OUT(out);", {"err_contract_slot"}},
        {"void @(int *OWNER out) OUT(out);", {"err_contract_slot"}},
        {"void @(int out) OUT(out);", {"err_contract_slot"}},
        {"void @(int **out) OUT(out);", {"err_ptr_missing_role"}},
    });
}

TEST(ContractClauses, InitAndRetainAreChecked) {
    expectCases({
        {"void @(int *OWNER *MUT_BORROW out) INIT(out);",
         {"err_contract_init"}},
        {"void @(int *OWNER *MUT_BORROW out) OUT(out) MAY_INIT(out);",
         {"err_contract_conflict"}},
        {"void @(int *OWNER p) RETAIN(p);", {"err_contract_retain"}},
        {"void @(int p) RETAIN(p);", {"err_contract_retain"}},
        {"void @(int *p) RETAIN(p);", {"err_ptr_missing_role"}},
    });
}

TEST(ContractClauses, ClauseTargetsAreResolved) {
    expectCases({
        {"void @(int *OWNER *MUT_BORROW out) OUT(missing);",
         {"err_extract"}},
        {"void @(int *OWNER *MUT_BORROW out) OUT(4);", {"err_extract"}},
        {"void @(int *OWNER *MUT_BORROW out) OUT();", {"err_extract"}},
    });
}

TEST(SummaryInput, BodilessSummaryIsAccepted) {
    const Report report = analyzeWithSummary(
        "void ext(int *BORROW p); void f(void) { int x = 0; ext(&x); }",
        "void ext(int *BORROW p);", "accepted");
    EXPECT_TRUE(report.verified);
    EXPECT_TRUE(report.errors.empty());
}

TEST(SummaryInput, SummaryForDefinitionIsRejected) {
    const Report report = analyzeWithSummary(
        "void ext(int *BORROW p) {}", "void ext(int *BORROW p);",
        "conflict");
    EXPECT_FALSE(report.verified);
    EXPECT_TRUE(relationPresent(report, "err_summary_conflict"));
}

TEST(SummaryInput, SummaryBodyIsRejected) {
    const Report report = analyzeWithSummary("int f(void) { return 0; }",
                                             "void ext(int *BORROW p) {}",
                                             "body");
    EXPECT_FALSE(report.verified);
    EXPECT_TRUE(relationPresent(report, "err_extract"));
}

TEST(SummaryInput, MalformedSummaryClauseIsRejected) {
    const Report report = analyzeWithSummary(
        "int f(void) { return 0; }",
        "void ext(int *OWNER *MUT_BORROW out) OUT(4);", "clause");
    EXPECT_FALSE(report.verified);
    EXPECT_TRUE(relationPresent(report, "err_extract"));
}

TEST(SummaryInput, SummaryRoleMismatchIsRejected) {
    const Report report = analyzeWithSummary(
        "void ext(int *MUT_BORROW p);", "void ext(int *BORROW p);",
        "mismatch");
    EXPECT_FALSE(report.verified);
    EXPECT_TRUE(relationPresent(report, "err_contract_mismatch"));
}

TEST(SummaryInput, UnboundEntryIsRejected) {
    const Report report = analyzeWithSummary(
        "void f(void) {}", "void missing(int *BORROW p);", "unbound");
    EXPECT_FALSE(report.verified);
    EXPECT_TRUE(relationPresent(report, "err_summary_unbound"));
}

TEST(SummaryInput, SummaryMayAddAnEffect) {
    const Report report = analyzeWithSummary(
        "int g; int h;"
        "void ext(int *BORROW p);"
        "void f(void) { int *BORROW r = &h; ext(&g); int v = *r; (void)v; }",
        "extern int h;"
        "GLOBALS(writes(h)) void ext(int *BORROW p);",
        "addeffect");
    EXPECT_FALSE(report.verified);
    EXPECT_TRUE(relationPresent(report, "err_mut_conflict"));
}

TEST(SummaryInput, SummaryCannotDropAnEffect) {
    const Report report = analyzeWithSummary(
        "int g;"
        "GLOBALS(writes(g)) void ext(int *BORROW p);"
        "void f(void) { int *BORROW r = &g; ext(&g); int v = *r; (void)v; }",
        "extern int g; void ext(int *BORROW p);", "dropeffect");
    EXPECT_FALSE(report.verified);
    EXPECT_TRUE(relationPresent(report, "err_mut_conflict"));
}

TEST(SummaryPrecedence, LaterSummaryWinsRole) {
    const Report report = analyzeWithSummaries(
        "void ext(int *MUT_BORROW p);"
        "void f(void) { int x = 0; ext(&x); }",
        {"void ext(int *BORROW p);", "void ext(int *MUT_BORROW p);"},
        "precedence-role");
    EXPECT_TRUE(report.verified);
    EXPECT_TRUE(report.errors.empty());
}

TEST(SummaryPrecedence, LaterSummaryReplacesEffect) {
    const Report report = analyzeWithSummaries(
        "int g;"
        "void ext(int *BORROW p);"
        "void f(void) { int *BORROW r = &g; ext(&g); int v = *r; (void)v; }",
        {"extern int g; GLOBALS(writes(g)) void ext(int *BORROW p);",
         "extern int g; void ext(int *BORROW p);"},
        "precedence-drop");
    EXPECT_TRUE(report.verified);
    EXPECT_TRUE(report.errors.empty());
}

TEST(SummaryPrecedence, EarlierSummaryDoesNotReplaceEffect) {
    const Report report = analyzeWithSummaries(
        "int g;"
        "void ext(int *BORROW p);"
        "void f(void) { int *BORROW r = &g; ext(&g); int v = *r; (void)v; }",
        {"extern int g; void ext(int *BORROW p);",
         "extern int g; GLOBALS(writes(g)) void ext(int *BORROW p);"},
        "precedence-keep");
    EXPECT_FALSE(report.verified);
    EXPECT_TRUE(relationPresent(report, "err_mut_conflict"));
}

TEST(Trust, InlineAssemblyIsAcceptedWithTrust) {
    expectSafe("void f(void) TRUST { __asm__ volatile(\"nop\"); }");
}

TEST(Trust, InlineAssemblyIsRejectedWithoutTrust) {
    expectRejected("void f(void) { __asm__ volatile(\"nop\"); }",
                   "err_extract");
}

TEST(Trust, MainCanBeTrusted) {
    expectSafe("int main(void) TRUST { __asm__ volatile(\"nop\"); return 0; }");
}

TEST(Trust, StaticLocalIsRejected) {
    expectRejected("void f(void) TRUST { static int x; }", "err_extract");
}

TEST(Trust, Trust_MissingDefinitionIsAccepted) {
    expectSafe("void f(void) TRUST;");
}

TEST(Trust, MissingRoleIsRejected) {
    expectRejected("void f(int *p) TRUST {}", "err_ptr_missing_role");
}

TEST(Trust, SummaryMayBindTrustedDefinition) {
    const Report report = analyzeWithSummary(
        "void ext(int *BORROW p) TRUST { __asm__ volatile(\"nop\"); }"
        "void g(void) { int x = 0; ext(&x); }",
        "void ext(int *BORROW p);", "trusted");
    EXPECT_TRUE(report.verified);
    EXPECT_TRUE(report.errors.empty());
}

TEST(Assumptions, TrustedBodyIsRecorded) {
    const Report report =
        expectSafe("void f(void) TRUST { __asm__ volatile(\"nop\"); }");
    ASSERT_EQ(report.assumptions.size(), 1U);
    EXPECT_EQ(report.assumptions[0], "trusted function: f");
}

TEST(Assumptions, SummaryFileIsRecorded) {
    const Report report = analyzeWithSummary(
        "void ext(int *BORROW p); void g(void) { int x = 0; ext(&x); }",
        "void ext(int *BORROW p);", "assumption");
    EXPECT_TRUE(report.verified);
    bool found = false;
    for (const std::string &assumption : report.assumptions) {
        if (assumption.starts_with("summary file: ")) {
            found = true;
        }
    }
    EXPECT_TRUE(found);
}

TEST(Assumptions, AssumeInitIsRecorded) {
    const Report report = expectSafe(
        "void f(void) { int *BORROW p ASSUME_INIT; int v = *p; (void)v; }");
    ASSERT_EQ(report.assumptions.size(), 1U);
    EXPECT_EQ(report.assumptions[0], "assumed initialization: p");
}

TEST(SummaryInput, IncludedSystemHeadersProduceNoProgramFacts) {
    const Report report = analyzeWithSummary(
        "void f(void) {}",
        "#include <stdio.h>\nint puts(const char *BORROW s);", "filter");
    EXPECT_TRUE(relationPresent(report, "err_summary_unbound"));
}

TEST(SummaryInput, ParameterTypeMismatchIsRejected) {
    const Report report = analyzeWithSummary(
        "void ext(int *BORROW p); void f(void) {}",
        "void ext(long *BORROW p);", "ptype");
    EXPECT_TRUE(relationPresent(report, "err_contract_mismatch"));
}

TEST(SummaryInput, CompatibleTypeSpellingsAreAccepted) {
    const Report report = analyzeWithSummary(
        "void ext(int *BORROW p); void f(void) {}",
        "void ext(signed int *BORROW p);", "ptypeok");
    EXPECT_TRUE(report.verified);
}

TEST(SummaryInput, RecordLayoutMismatchIsRejected) {
    const Report report = analyzeWithSummary(
        "struct S { int a; }; void ext(struct S *BORROW p); void f(void) {}",
        "struct S { long a; }; void ext(struct S *BORROW p);", "stype");
    EXPECT_TRUE(relationPresent(report, "err_contract_mismatch"));
}

TEST(OutputSlots, InitMustHoldOnEveryReturn) {
    expectRejected("void make(int *OWNER *MUT_BORROW out) OUT(out) INIT(out)"
                   " { }",
                   "err_init_missing");
    expectRejected("void make(int *OWNER *MUT_BORROW out) OUT(out) INIT(out)"
                   " { if (out) return; *out = 0; }",
                   "err_init_missing");
}

TEST(OutputSlots, InitializedOutIsAccepted) {
    expectSafe("void make(int *OWNER *MUT_BORROW out) OUT(out) INIT(out)"
               " { *out = 0; }");
}

TEST(OutputSlots, EmptySlotIsAccepted) {
    expectSafe("void make(int *OWNER *MUT_BORROW out) OUT(out);"
               "void f(void) { int *OWNER p = 0; make(&p); }");
}

TEST(OutputSlots, UninitializedSlotIsAccepted) {
    expectSafe("void make(int *OWNER *MUT_BORROW out) OUT(out);"
               "void f(void) { int *OWNER p; make(&p); }");
}

TEST(OutputSlots, LiveOwnerIsRejected) {
    expectRejected("int *OWNER make_owner(void);"
                   "void make(int *OWNER *MUT_BORROW out) OUT(out);"
                   "void f(void) { int *OWNER p = make_owner(); make(&p); }",
                   "err_out_occupied");
}

TEST(OutputSlots, IndirectSlotIsRejected) {
    expectRejected("void make(int *OWNER *MUT_BORROW out) OUT(out);"
                   "void f(int *OWNER *MUT_BORROW out) { make(out); }",
                   "err_out_slot");
}

TEST(OutputSlots, InitClauseInitializesSlot) {
    expectSafe("DESTROY void release(int *OWNER p);"
               "void make(int *OWNER *MUT_BORROW out) OUT(out) INIT(out);"
               "void f(void) { int *OWNER p; make(&p); release(p); }");
}

TEST(OutputSlots, DroppedInitOwnerIsRejected) {
    expectRejected("void make(int *OWNER *MUT_BORROW out) OUT(out) INIT(out);"
                   "void f(void) { int *OWNER p; make(&p); }",
                   "err_leak");
}

TEST(OutputSlots, OverwrittenInitOwnerIsLostRoot) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void make(void *OWNER *MUT_BORROW out) OUT(out) INIT(out);"
                   "void f(void) { void *OWNER p; make(&p);"
                   " p = alloc(1); release(p); }",
                   "err_lost_root");
}

TEST(OutputSlots, MayInitKeepsUninitializedAlternative) {
    expectRejected(
        "void maybe(int *OWNER *MUT_BORROW out) MAY_INIT(out);"
        "void f(void) { int *OWNER p; maybe(&p);"
        " int v = (p != 0); (void)v; }",
        "err_use_after_move");
}

TEST(CallRoles, OwnerParameterRejectsBorrows) {
    expectCases({
        {"void take@0(int *OWNER p); void f@0(int *BORROW q) { take@0(q); }",
         {"err_role_conversion"}},
        {"void take@0(int *OWNER p);"
         "void f@0(int *MUT_BORROW q) { take@0(q); }",
         {"err_role_conversion"}},
        {"void take@0(int *OWNER p); void f@0(void) { int x; take@0(&x); }",
         {"err_role_conversion"}},
        {"void take@0(int *OWNER p); int *OWNER make@0(void);"
         "void f@0(void) { take@0(make@0()); }",
         {}},
    });
}

TEST(CallRoles, MutableParameterRejectsSharedValue) {
    expectRejected("void take(int *MUT_BORROW p);"
                   "void f(int *BORROW q) { take(q); }",
                   "err_role_conversion");
}

TEST(CallRoles, NonEscapingReborrowKeepsTheParent) {
    expectSafe("void use(int *MUT_BORROW p);"
               "void f(void) { int x = 0; int *MUT_BORROW a = &x;"
               " use(a); *a = 1; }");
}

TEST(CallRoles, EscapingReborrowMovesTheParent) {
    expectRejected("int *MUT_BORROW reborrow(int *MUT_BORROW p"
                   " LIFETIME_BOUND(return));"
                   "void f(void) { int x = 0; int *MUT_BORROW a = &x;"
                   " int *MUT_BORROW r = reborrow(a); *a = 1; (void)r; }",
                   "err_use_after_move");
}

TEST(CallRoles, RetainedBorrowMustOutliveTheCaller) {
    expectRejected("void keep(int *BORROW p) RETAIN(p);"
                   "void f(void) { for (int i = 0; i < 1; i++)"
                   " { int x = 0; keep(&x); } }",
                   "err_retain_short");
    expectSafe("void keep(int *BORROW p) RETAIN(p);"
               "void f(void) { int x = 0; keep(&x); }");
}

TEST(CallRoles, WeakerRolesAreAccepted) {
    expectCases({
        {"void take@0(int *BORROW p);"
         "void f@0(int *MUT_BORROW q) { take@0(q); }",
         {}},
        {"void take@1(int *BORROW p);"
         "int *OWNER f@1(int *OWNER q) { take@1(q); return q; }",
         {}},
        {"void take@2(int *MUT_BORROW p);"
         "int *OWNER f@2(int *OWNER q) { take@2(q); return q; }",
         {}},
    });
}

TEST(CallBounds, OutTargetUseWithinLifetimeIsAccepted) {
    expectSafe("void keep(int *BORROW p LIFETIME_BOUND(out),"
               " int *BORROW *MUT_BORROW out);"
               "void f(void) { int x = 0; int *BORROW r = 0;"
               " keep(&x, &r); int v = *r; (void)v; }");
}

TEST(CallBounds, OutTargetEscapeIsRejected) {
    expectRejected("void keep(int *BORROW p LIFETIME_BOUND(out),"
                   " int *BORROW *MUT_BORROW out);"
                   "void f(void) { int *BORROW r = 0;"
                   " { int x = 0; keep(&x, &r); } int v = *r; (void)v; }",
                   "err_uaf");
}

TEST(CallBounds, ResultUseWithinLifetimeIsAccepted) {
    expectSafe("int *BORROW get(int *BORROW p LIFETIME_BOUND(return));"
               "void f(void) { int x = 0; int *BORROW r = get(&x);"
               " int v = *r; (void)v; }");
}

TEST(CallBounds, ResultEscapeIsRejected) {
    expectRejected("int *BORROW get(int *BORROW p LIFETIME_BOUND(return));"
                   "void f(void) { int *BORROW r = 0;"
                   " { int x = 0; r = get(&x); } int v = *r; (void)v; }",
                   "err_uaf");
}

TEST(CallBounds, BorrowedResultNeedsASource) {
    expectRejected("int *BORROW pick2(int *BORROW a);"
                   "void f(void) { int x = 0;"
                   " int *BORROW r = pick2(&x); (void)r; }",
                   "err_unbound_ptr");
    expectSafe("int *BORROW pick2(int *BORROW a LIFETIME_BOUND(return));"
               "void f(void) { int x = 0;"
               " int *BORROW r = pick2(&x); (void)r; }");
    expectSafe("int g;"
               "GLOBALS(returns(g)) int *BORROW cur(void);"
               "void f(void) { int *BORROW r = cur(); (void)r; }");
}

TEST(LoanCycles, MutualBoundsAreRejected) {
    expectRejected("struct N { struct N *MUT_BORROW peer; };"
                   "void link(struct N *MUT_BORROW a LIFETIME_BOUND(b),"
                   " struct N *MUT_BORROW b LIFETIME_BOUND(a));"
                   "void f(void) { struct N p = {0}, q = {0};"
                   " link(&p, &q); p.peer = 0; }",
                   "err_bound_cycle");
}

TEST(LoanCycles, InferredMutualBoundsAreRejected) {
    expectRejected("struct N { struct N *MUT_BORROW peer; };"
                   "void link(struct N *MUT_BORROW a,"
                   " struct N *MUT_BORROW b) {"
                   " a->peer = b; b->peer = a; }",
                   "err_bound_cycle");
}

TEST(LoanCycles, ComposedBoundsAreRejected) {
    expectRejected("struct N { struct N *MUT_BORROW peer; };"
                   "void put(struct N *MUT_BORROW dst,"
                   " struct N *MUT_BORROW src LIFETIME_BOUND(dst));"
                   "void composed(struct N *MUT_BORROW a,"
                   " struct N *MUT_BORROW b) { put(a, b); put(b, a); }",
                   "err_bound_cycle");
}

TEST(LoanCycles, ThreeParameterCycleIsRejected) {
    expectRejected("struct N { struct N *MUT_BORROW peer; };"
                   "void link(struct N *MUT_BORROW a LIFETIME_BOUND(b),"
                   " struct N *MUT_BORROW b LIFETIME_BOUND(c),"
                   " struct N *MUT_BORROW c LIFETIME_BOUND(a));",
                   "err_bound_cycle");
}

TEST(LoanCycles, OneWayBoundIsAccepted) {
    expectSafe("struct N { struct N *MUT_BORROW peer; };"
               "void push(struct N *MUT_BORROW v,"
               " struct N *MUT_BORROW item LIFETIME_BOUND(v));");
    expectSafe("void set(int *MUT_BORROW a,"
               " int *MUT_BORROW b LIFETIME_BOUND(a),"
               " int *MUT_BORROW c LIFETIME_BOUND(a));");
}

TEST(LoanCycles, SelfBoundIsRejected) {
    expectRejected("void self(int *MUT_BORROW a LIFETIME_BOUND(a));",
                   "err_extract");
}

TEST(GlobalEffects, MovedGlobalOwnerMustBeRestored) {
    expectRejected("int *OWNER g;"
                   "void f(void) { int *OWNER p = g; (void)p; }",
                   "err_global_poststate");
    expectSafe("int *OWNER g;"
               "void f(void) { int *OWNER p = g; g = p; }");
}

TEST(GlobalEffects, ReadConflictsWithMutableBorrow) {
    expectRejected("int counter;"
                   "GLOBALS(reads(counter)) int peek(void);"
                   "void f(void) { int *MUT_BORROW p = &counter;"
                   " *p = 1; int v = peek(); *p = 2; (void)v; }",
                   "err_mut_conflict");
}

TEST(GlobalEffects, WriteConflictsWithLiveSharedBorrow) {
    expectRejected("int counter;"
                   "GLOBALS(writes(counter)) void bump(void);"
                   "void f(void) { const int *BORROW r = &counter;"
                   " bump(); int v = *r; (void)v; }",
                   "err_mut_conflict");
    expectSafe("int counter;"
               "GLOBALS(writes(counter)) void bump(void);"
               "void g(void) { const int *BORROW r = &counter;"
               " int v = *r; bump(); (void)v; }");
}

TEST(GlobalEffects, DisjointMembersDoNotConflict) {
    expectSafe("struct S { int a; int b; } g;"
               "GLOBALS(writes(g.a)) void set_a(void);"
               "void f(void) { int *MUT_BORROW pb = &g.b;"
               " set_a(); *pb = 2; }");
    expectRejected("struct S { int a; int b; } g;"
                   "GLOBALS(writes(g.a)) void set_a(void);"
                   "void f(void) { int *MUT_BORROW pa = &g.a;"
                   " set_a(); *pa = 2; }",
                   "err_mut_conflict");
}

TEST(GlobalEffects, DroppedGlobalInvalidatesReturnedLoan) {
    expectRejected("int *OWNER g_buf;"
                   "GLOBALS(returns(g_buf)) int *BORROW cur(void);"
                   "GLOBALS(drops(g_buf)) void reset(void);"
                   "void f(void) { int *BORROW b = cur(); reset();"
                   " int v = *b; (void)v; }",
                   "err_mut_conflict");
}

TEST(GlobalEffects, EffectConflictsWithAliasedArgument) {
    expectRejected("int counter;"
                   "GLOBALS(writes(counter)) void add(int *BORROW p);"
                   "void f(void) { add(&counter); }",
                   "err_mut_conflict");
}

TEST(Inference, InferredEffectReachesCallers) {
    expectRejected("int counter;"
                   "void bump(void) { counter++; }"
                   "void f(void) { int *MUT_BORROW p = &counter;"
                   " *p = 1; bump(); *p = 2; }",
                   "err_mut_conflict");
}

TEST(Inference, DeclaredEffectMustCoverBody) {
    expectRejected("int counter;"
                   "GLOBALS(reads(counter)) void tick(void) { counter = 0; }",
                   "err_effect_uncovered");
}

TEST(Inference, WiderDeclaredEffectIsAccepted) {
    expectSafe("int counter;"
               "GLOBALS(writes(counter)) int peek(void) { return counter; }");
}

TEST(Inference, MemberEffects) {
    expectSafe("struct S { int a; int b; } g;"
               "GLOBALS(writes(g.a)) void set_a(void) { g.a = 1; }");
    expectRejected("struct S { int a; int b; } g;"
                   "GLOBALS(writes(g.b)) void set_a(void) { g.a = 1; }",
                   "err_effect_uncovered");
}

TEST(Inference, CalleeEffectsPropagate) {
    expectRejected("int counter;"
                   "void bump(void) { counter++; }"
                   "GLOBALS(reads(counter)) void outer(void) { bump(); }",
                   "err_effect_uncovered");
}

TEST(Inference, CallerWritesNeedNoGlobalEffect) {
    expectSafe("void f(int *MUT_BORROW p) { *p = 1; }");
    expectSafe("void f(int *MUT_BORROW p) { int *MUT_BORROW q = p; *q = 1; }");
    expectSafe("struct S { int x; };"
               "void f(struct S *MUT_BORROW s) { s->x = 1; }");
}

TEST(Inference, UnknownWriteOriginIsRejected) {
    expectRejected("void f(void) { int *MUT_BORROW p; *p = 1; }",
                   "err_effect_unknown");
}

TEST(GlobalEffects, ArrowPathEffectsBind) {
    expectSafe("struct S { int x; int y; };"
               "struct S *MUT_BORROW g_ptr;"
               "GLOBALS(writes(g_ptr->x)) void setx(void)"
               " { g_ptr->x = 1; }");
}

TEST(GlobalEffects, DisjointArrowPathsDoNotConflict) {
    expectSafe("struct S { int x; int y; };"
               "struct S *MUT_BORROW g_ptr;"
               "GLOBALS(writes(g_ptr->x)) void setx(void);"
               "void f(void) { int *MUT_BORROW py = &g_ptr->y;"
               " setx(); *py = 2; }");
    expectRejected("struct S { int x; int y; };"
                   "struct S *MUT_BORROW g_ptr;"
                   "GLOBALS(writes(g_ptr->x)) void setx(void);"
                   "void f(void) { int *MUT_BORROW px = &g_ptr->x;"
                   " setx(); *px = 2; }",
                   "err_mut_conflict");
}

TEST(GlobalEffects, KillAndPathConflict) {
    expectRejected("struct S { int x; };"
                   "struct S *MUT_BORROW g_ptr;"
                   "GLOBALS(writes(g_ptr->x), writes(g_ptr)) void bad(void);",
                   "err_effect_conflict");
}

TEST(Inference, ReturnBoundsAreInferred) {
    expectRejected("int *BORROW id(int *BORROW p) { return p; }"
                   "void f(void) { int *BORROW r = 0;"
                   " { int x = 0; r = id(&x); } int v = *r; (void)v; }",
                   "err_uaf");
}

TEST(Inference, DeclaredBoundMustCoverInferred) {
    expectRejected("int *BORROW pick(int *BORROW p,"
                   " int *BORROW q LIFETIME_BOUND(return)) { return p; }",
                   "err_bound_uncovered");
    expectSafe("int *BORROW pick(int *BORROW p,"
               " int *BORROW q LIFETIME_BOUND(return)) { return q; }");
}

TEST(Inference, ReturnedGlobalLoansAreInferred) {
    expectRejected("int counter;"
                   "int *BORROW cur(void) { return &counter; }"
                   "GLOBALS(drops(counter)) void reset(void);"
                   "void f(void) { int *BORROW b = cur(); reset();"
                   " int v = *b; (void)v; }",
                   "err_mut_conflict");
}

TEST(Inference, DeclaredReturnMustCoverInferred) {
    expectRejected("int counter; int other;"
                   "GLOBALS(reads(other)) int *BORROW get(void)"
                   " { return &counter; }",
                   "err_effect_uncovered");
}

TEST(Allocation, LeakIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void f(void) { void *OWNER p = alloc(1); (void)p; }",
                   "err_leak");
}

TEST(Allocation, DiscardedResultIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void f(void) { alloc(1); }",
                   "err_leak");
}

TEST(Allocation, VoidCastDiscardIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void f(void) { (void)alloc(1); }",
                   "err_leak");
}

TEST(Allocation, CommaDiscardIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void f(void) { int v = 0; (void)((alloc(1), v)); }",
                   "err_leak");
}

TEST(Allocation, ReturnedResultIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "void *OWNER f(void) { return alloc(1); }");
}

TEST(Allocation, AssignedResultIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) { void *OWNER p = 0; p = alloc(1); release(p); }");
}

TEST(Allocation, FreeConsumesOwner) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) { void *OWNER p = alloc(1); release(p); }");
}

TEST(Allocation, DoubleFreeIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(void) { void *OWNER p = alloc(1); release(p);"
                   " release(p); }",
                   "err_double_free");
}

TEST(Allocation, AliasAfterFreeIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(void) { void *OWNER p = alloc(1);"
                   " void *BORROW b = p; release(p);"
                   " int *BORROW q = b; (void)q; }",
                   "err_uaf");
}

TEST(Allocation, StackOwnerIsRejected) {
    expectRejected("void f(void) { int x = 0; int *OWNER p = &x; (void)p; }",
                   "err_role_conversion");
}

TEST(Allocation, EarlyReturnLeakIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "int f(int c) { void *OWNER p = alloc(1);"
                   " if (c) return 1; release(p); return 0; }",
                   "err_leak");
}

TEST(Allocation, ConditionalReleaseStillLeaks) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(int c) { void *OWNER p = alloc(1);"
                   " if (c) release(p); return; }",
                   "err_leak");
}

TEST(Allocation, ConditionalReleaseReturnPathStillLeaks) {
    expectRejected("void *OWNER g(void);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(int c) { void *OWNER p = g();"
                   " if (c) { release(p); return; } return; }",
                   "err_leak");
}

TEST(Allocation, MayTargetStoreDoesNotClearMove) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void use(void *BORROW q);"
                   "void f(int c) { void *OWNER a = alloc(1);"
                   " void *OWNER b = alloc(1); void *OWNER k = a;"
                   " void *OWNER *MUT_BORROW pp;"
                   " if (c) pp = &a; else pp = &b;"
                   " *pp = alloc(1); use(a); release(k); release(b); }",
                   "err_use_after_move");
}

TEST(Allocation, OwnerArgumentWithOwnedTemporaryStillLeaks) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void take(void *OWNER x);"
                   "void f(void) { void *OWNER p = alloc(1);"
                   " take(alloc(2)); }",
                   "err_leak");
}

TEST(Allocation, OwnerArgumentWithCallTemporaryStillLeaks) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void *OWNER g(void);"
                   "void take(void *OWNER x);"
                   "void f(void) { void *OWNER p = alloc(1); take(g()); }",
                   "err_leak");
}

TEST(Allocation, UnreleasedOwnerParameterLeaks) {
    expectRejected("void f(void *OWNER p) { }", "err_leak");
}

TEST(Allocation, ConditionallyReleasedOwnerParameterLeaks) {
    expectRejected("DESTROY void release(void *OWNER p);"
                   "void f(void *OWNER p, int c) { if (c) release(p); }",
                   "err_leak");
}

TEST(Allocation, OwnerParameterWithBareReturnLeaks) {
    expectRejected("int f(void *OWNER p) { return 0; }", "err_leak");
}

TEST(Allocation, OwnerParameterReleaseIsAccepted) {
    expectSafe("DESTROY void release(void *OWNER p);"
               "void f(void *OWNER p) { release(p); }");
}

TEST(Allocation, OwnerParameterReturnIsAccepted) {
    expectSafe("void *OWNER f(void *OWNER p) { return p; }");
}

TEST(Allocation, OwnerParameterHandoffIsAccepted) {
    expectSafe("void take(void *OWNER p);"
               "void f(void *OWNER p) { take(p); }");
}

TEST(Allocation, OwnerParameterMoveAndReleaseIsAccepted) {
    expectSafe("DESTROY void release(void *OWNER p);"
               "void f(void *OWNER p) { void *OWNER k = p; release(k); }");
}

TEST(Allocation, NegatedNullEarlyReturnIsAccepted) {
    expectSafe("DESTROY void release(void *OWNER p);"
               "void f(void *OWNER p) { if (!p) return; release(p); }");
}

TEST(Allocation, NullCompareEarlyReturnIsAccepted) {
    expectSafe("DESTROY void release(void *OWNER p);"
               "void f(void *OWNER p) { if (p == 0) return; release(p); }");
}

TEST(Allocation, ReversedNullCompareEarlyReturnIsAccepted) {
    expectSafe("DESTROY void release(void *OWNER p);"
               "void f(void *OWNER p) { if (0 == p) return; release(p); }");
}

TEST(Allocation, VoidPointerNullEarlyReturnIsAccepted) {
    expectSafe("DESTROY void release(void *OWNER p);"
               "void f(void *OWNER p) { if (p == (void *)0) return;"
               " release(p); }");
}

TEST(Allocation, NullMacroEarlyReturnIsAccepted) {
    expectSafe("#define NULL ((void *)0)\n"
               "DESTROY void release(void *OWNER p);"
               "void f(void *OWNER p) { if (p == NULL) return; release(p); }");
}

TEST(Allocation, TruthyOwnerReleaseIsAccepted) {
    expectSafe("DESTROY void release(void *OWNER p);"
               "void f(void *OWNER p) { if (p) release(p); }");
}

TEST(Allocation, NotEqualOwnerHandoffIsAccepted) {
    expectSafe("void take(void *OWNER x);"
               "void f(void *OWNER p) { if (p != 0) take(p); }");
}

TEST(Allocation, TruthyOwnerReturnLeaks) {
    expectRejected("DESTROY void release(void *OWNER p);"
                   "void f(void *OWNER p) { if (p) return; release(p); }",
                   "err_leak");
}

TEST(Allocation, UnrelatedConditionReturnLeaks) {
    expectRejected("DESTROY void release(void *OWNER p);"
                   "void f(void *OWNER p, int c) { if (c) return;"
                   " release(p); }",
                   "err_leak");
}

TEST(Allocation, NegatedOwnerReleaseLeaks) {
    expectRejected("DESTROY void release(void *OWNER p);"
                   "void f(void *OWNER p) { if (!p) release(p); }",
                   "err_leak");
}

TEST(Destroy, MultipleDestroysAreAccepted) {
    expectSafe("struct S { int v; };"
               "DESTROY void first(struct S *OWNER s);"
               "DESTROY void second(struct S *OWNER s);"
               "void f(struct S *OWNER s, int c) {"
               " if (c) first(s); else second(s); }");
}

TEST(Destroy, DoubleDestroyAcrossRegisteredDestroysIsRejected) {
    expectRejected("struct S { int v; };"
                   "DESTROY void first(struct S *OWNER s);"
                   "DESTROY void second(struct S *OWNER s);"
                   "void f(struct S *OWNER s) { first(s); second(s); }",
                   "err_double_free");
}

TEST(Destroy, WrongDestroyAmongSeveralIsRejected) {
    expectRejected("struct S { int v; };"
                   "DESTROY void first(struct S *OWNER s);"
                   "DESTROY void second(struct S *OWNER s);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(struct S *OWNER s) { release(s); }",
                   "err_wrong_destroy");
}

TEST(Destroy, TwoGenericReleasesDoNotConflict) {
    expectSafe("DESTROY void first(void *OWNER p);"
               "DESTROY void second(void *OWNER p);");
}

TEST(Destroy, RegisteredDestroyIsRequired) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "DESTROY void node_free(struct N *OWNER n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(struct N *OWNER n) { release(n); }",
                   "err_wrong_destroy");
}

TEST(Destroy, RegisteredDestroyInsideItselfIsAllowed) {
    expectSafe("struct N { struct N *OWNER next; };"
               "DESTROY void node_free(struct N *OWNER n);"
               "DESTROY void release(void *OWNER p);"
               "void node_free(struct N *OWNER n) {"
               " if (n == 0) return; node_free(n->next); release(n); }");
}

TEST(Destroy, NestedOwnerMustBeReleasedFirst) {
    expectRejected("struct S { int *OWNER p; };"
                   "DESTROY void release(void *OWNER p);"
                   "void f(struct S *OWNER s) { release(s); }",
                   "err_nested_owner");
}

TEST(Destroy, NestedOwnerCleanupIsAccepted) {
    expectSafe("struct S { int *OWNER p; };"
               "DESTROY void release(void *OWNER p);"
               "void f(struct S *OWNER s) { release(s->p); release(s); }");
}

TEST(Destroy, WrongDestroyForFileIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdio.h>\n"
        "DESTROY void free(void *OWNER p);\n"
        "void f(void) { FILE *OWNER file = fopen(\"x\", \"r\"); free(file); }",
        "#include <stdio.h>\n"
        "FILE *OWNER fopen(const char *BORROW p, const char *BORROW m);"
        "DESTROY int fclose(FILE *OWNER stream);",
        "filedestroy");
    EXPECT_TRUE(relationPresent(report, "err_wrong_destroy"));
}

TEST(Termination, ExitCallDiscardsLocalOwner) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "void f(void) { void *OWNER p = alloc(1); exit(0); }",
        "_Noreturn EXITS void exit(int status);",
        "exitlocal");
    EXPECT_TRUE(report.verified);
}

TEST(Termination, ConditionalExitStillLeaks) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "void f(int c) { void *OWNER p = alloc(1);"
        " if (c) exit(0); (void)p; }",
        "_Noreturn EXITS void exit(int status);",
        "exitbranch");
    EXPECT_TRUE(relationPresent(report, "err_leak"));
}

TEST(Termination, ExitFunctionBodyIsAllowed) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "EXITS void cleanup(void) {"
               " void *OWNER p = alloc(1); (void)p; }");
}

TEST(Termination, EntryFunctionStillLeaks) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "ENTERS void init(void) {"
                   " void *OWNER p = alloc(1); (void)p; }",
                   "err_leak");
}

TEST(OwnershipRoots, SelfCycleIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void f(void) { struct N *OWNER p = alloc(sizeof *p);"
                   " p->next = 0; p->next = p; }",
                   "err_owner_cycle");
}

TEST(OwnershipRoots, TwoNodeCycleIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void f(void) { struct N *OWNER a = alloc(sizeof *a);"
                   " struct N *OWNER b = alloc(sizeof *b);"
                   " a->next = b; b->next = a; }",
                   "err_use_after_move");
}

TEST(OwnershipRoots, DirectSelfStoreIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void f(void) { struct N *OWNER p = alloc(sizeof *p);"
                   " p->next = p; }",
                   "err_owner_cycle");
}

TEST(OwnershipRoots, DeepStoreCycleIsRejected) {
    expectRejected("struct N { struct N *OWNER next;"
                   " struct N *OWNER prev; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void f(void) { struct N *OWNER p = alloc(sizeof *p);"
                   " struct N *OWNER q = alloc(sizeof *q);"
                   " p->next = q; p->next->prev = p; }",
                   "err_owner_cycle");
}

TEST(OwnershipRoots, StoreThroughBorrowedOwnerIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void f(void) { struct N *OWNER a = alloc(sizeof *a);"
                   " struct N *MUT_BORROW c = a; c->next = a; }",
                   "err_borrow_moved");
}

TEST(OwnershipRoots, CycleThroughCallIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void link(struct N *MUT_BORROW a, struct N *OWNER b);"
                   "void f(void) { struct N *OWNER x = alloc(sizeof *x);"
                   " x->next = 0; link(x, x); }",
                   "err_sequencing");
}

TEST(OwnershipRoots, DiscardingOwnerSlotLosesRoot) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void f(void) { void *OWNER p = alloc(1); p = 0; }",
                   "err_lost_root");
}

TEST(OwnershipRoots, NullingOwnedFieldLosesRoot) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void f(void) { struct N *OWNER a = alloc(sizeof *a);"
                   " struct N *OWNER b = alloc(sizeof *b);"
                   " a->next = b; a->next = 0; }",
                   "err_lost_root");
}

TEST(OwnershipRoots, InitializingUnknownOwnerFieldIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void init(struct N *MUT_BORROW v) { v->next = 0; }",
                   "err_owner_write");
}

TEST(CallBoundary, PartialAddressArgumentIsRejected) {
    expectRejected("struct S { int x; int *BORROW p; };"
                   "void take(struct S *BORROW s);"
                   "void f(void) { struct S s; s.x = 1; take(&s); }",
                   "err_partial_arg");
}

TEST(CallBoundary, InitializedAddressArgumentIsAccepted) {
    expectSafe("struct S { int x; int *BORROW p; };"
               "void take(struct S *BORROW s);"
               "void f(void) { struct S s; s.x = 1; s.p = 0; take(&s); }");
}

TEST(CallBoundary, MovedPointeeArgumentIsRejected) {
    expectRejected("struct S { int x; int *OWNER p; };"
                   "void take(struct S *MUT_BORROW s);"
                   "void f(struct S *MUT_BORROW q) {"
                   " int *OWNER t = q->p; take(q); (void)t; }",
                   "err_partial_arg");
}

TEST(CallBoundary, InitializedPointeeArgumentIsAccepted) {
    expectSafe("struct S { int x; int *BORROW p; };"
               "void take(struct S *BORROW s);"
               "void f(struct S *MUT_BORROW q) {"
               " q->x = 1; q->p = 0; take(q); }");
}

TEST(CallBoundary, PartialReturnIsRejected) {
    expectRejected("struct S { int x; int *BORROW p; };"
                   "struct S f(void) { struct S s; s.x = 1; return s; }",
                   "err_partial_ret");
}

TEST(OwnershipRoots, OverwritingLiveOwnerIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void f(void) { void *OWNER p = alloc(4); p = alloc(8); }",
                   "err_lost_root");
}

TEST(OwnershipRoots, ReassignmentAfterReleaseIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) { void *OWNER p = alloc(4); release(p);"
               " p = alloc(8); release(p); }");
}

TEST(Instances, LoopLocalDoesNotSurviveIteration) {
    expectRejected("void f(int n) { int *BORROW p = 0;"
                   " for (int i = 0; i < n; i++) { int x = i;"
                   " if (p) { int y = *p; (void)y; } p = &x; } }",
                   "err_uaf");
}

TEST(Instances, SameIterationUseIsAccepted) {
    expectSafe("void f(int n) { for (int i = 0; i < n; i++) {"
               " int x = i; int *BORROW p = &x; int y = *p; (void)y; } }");
}

TEST(Instances, CopiedPointerAcrossIterationsIsRejected) {
    expectRejected("void f(int n) { int *BORROW p = 0; int *BORROW q = 0;"
                   " for (int i = 0; i < n; i++) { int x = i; q = p;"
                   " p = &x; if (q) { int y = *q; (void)y; } } }",
                   "err_uaf");
}

TEST(Instances, RepeatedAllocationIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(int n) { void *OWNER p = 0;"
               " for (int i = 0; i < n; i++) { release(p); p = alloc(1); }"
               " release(p); }");
}

TEST(Instances, RepeatedAllocationInWhileIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "int more(void);"
               "void f(void) { void *OWNER p = alloc(1);"
               " while (more()) { release(p); p = alloc(1); }"
               " release(p); }");
}

TEST(Instances, RepeatedAllocationThroughCastIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(int n) { int *OWNER p = 0;"
               " for (int i = 0; i < n; i++) { release((void *)p);"
               " p = alloc(4); }"
               " release(p); }");
}

TEST(Instances, AllocationPerIterationIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(int n) { for (int i = 0; i < n; i++) {"
               " void *OWNER p = alloc(1); release(p); } }");
}

TEST(Instances, ReleaseInLoopWithoutReallocationIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(int n) { void *OWNER p = alloc(1);"
                   " for (int i = 0; i < n; i++) { release(p); } }",
                   "err_double_free");
}

TEST(Instances, BorrowUsedAfterReleaseInIterationIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void use(void *BORROW q);"
                   "void f(int n) { for (int i = 0; i < n; i++) {"
                   " void *OWNER p = alloc(1); void *BORROW r = p;"
                   " release(p); use(r); } }",
                   "err_uaf");
}

TEST(Instances, StaleBorrowAcrossReallocationIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void use(void *BORROW q);"
                   "void f(int n) { void *OWNER p = alloc(1);"
                   " void *BORROW q = p;"
                   " for (int i = 0; i < n; i++) { release(p);"
                   " p = alloc(1); use(q); }"
                   " release(p); }",
                   "err_uaf");
}

TEST(Instances, BorrowRebindPerIterationIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void use(void *BORROW q);"
               "void f(int n) { for (int i = 0; i < n; i++) {"
               " void *OWNER p = alloc(1); void *BORROW r = p;"
               " use(r); release(p); } }");
}

TEST(Instances, BorrowUseAfterReleaseInIterationIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void use(void *BORROW q);"
                   "void f(int n) { for (int i = 0; i < n; i++) {"
                   " void *OWNER p = alloc(1); void *BORROW r = p;"
                   " release(p); use(r); } }",
                   "err_borrow_moved");
}

TEST(Instances, DirectReadOfMutablyBorrowedOwnerIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void use(void *BORROW q);"
                   "void f(void) { void *OWNER p = alloc(1);"
                   " void *OWNER *MUT_BORROW pp = &p; use(p);"
                   " *pp = alloc(1); release(p); }",
                   "err_mut_conflict");
}

TEST(Instances, DirectReadOfMutablyBorrowedIntIsRejected) {
    expectRejected("void f(void) { int x = 0; int *MUT_BORROW m = &x;"
                   " int v = x; *m = 1; (void)v; }",
                   "err_mut_conflict");
}

TEST(Instances, BorrowRebindBeforeReleaseIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void use(void *BORROW q);"
               "void f(void) { void *OWNER a = alloc(1);"
               " void *OWNER b = alloc(1); void *BORROW r = a;"
               " use(r); r = b; release(a); use(r); release(b); }");
}

TEST(Instances, BorrowUseAfterReleaseBeforeRebindIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void use(void *BORROW q);"
                   "void f(void) { void *OWNER a = alloc(1);"
                   " void *OWNER b = alloc(1); void *BORROW r = a;"
                   " release(a); use(r); r = b; use(r); release(b); }",
                   "err_borrow_moved");
}

TEST(Allocation, UseByNameAfterReleaseThroughBorrowIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void use(void *BORROW q);"
                   "void f(void) { void *OWNER p = alloc(1);"
                   " void *OWNER *MUT_BORROW pp = &p; release(*pp); use(p);"
                   " *pp = alloc(1); release(p); }",
                   "err_uaf");
}

TEST(Allocation, ReleaseAfterMoveIsHandoffNotDoubleFree) {
    const Report report = expectRejected(
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "void f(void) { void *OWNER a = alloc(1);"
        " { void *OWNER b = a; } release(a); }",
        "err_double_handoff");
    EXPECT_TRUE(relationPresent(report, "err_leak"));
    EXPECT_FALSE(relationPresent(report, "err_double_free"));
}

TEST(Allocation, ParameterDoubleFreeIsRejected) {
    expectRejected("DESTROY void release(void *OWNER p);"
                   "void f(void *OWNER p) { release(p); release(p); }",
                   "err_double_free");
}

TEST(Allocation, InitSlotDoubleFreeIsRejected) {
    expectRejected("DESTROY void release(void *OWNER p);"
                   "void make(void *OWNER *MUT_BORROW out) OUT(out) INIT(out);"
                   "void f(void) { void *OWNER p; make(&p); release(p);"
                   " release(p); }",
                   "err_double_free");
}

TEST(Allocation, DoubleFreeThroughCastIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(void) { int *OWNER p = alloc(4);"
                   " release((void *)p); release((void *)p); }",
                   "err_double_free");
}

TEST(Instances, RecursiveActivationIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(int n) { void *OWNER p = alloc(1);"
               " if (n > 0) f(n - 1); release(p); }");
}

TEST(SizedFree, SizePreconditionIsAssumed) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void free_sized(void *OWNER p, unsigned long size);"
        "void f(void) { int *OWNER p = malloc(16); free_sized(p, 8); }",
        "#include <stdlib.h>\n"
        "void *OWNER malloc(unsigned long n);"
        "DESTROY void free_sized(void *OWNER p, unsigned long size);",
        "sizedfree");
    EXPECT_TRUE(report.verified);
}

TEST(SizedFree, AlignedVariantReleases) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void free_aligned_sized(void *OWNER p, unsigned long alignment,"
        " unsigned long size);"
        "void f(void) { int *OWNER p = aligned_alloc(64, 64);"
        " free_aligned_sized(p, 64, 8); }",
        "#include <stdlib.h>\n"
        "void *OWNER aligned_alloc(unsigned long alignment, unsigned long n);"
        "DESTROY void free_aligned_sized(void *OWNER p, unsigned long alignment,"
        " unsigned long size);",
        "sizedfreealigned");
    EXPECT_TRUE(report.verified);
}

TEST(SizedFree, DoubleFreeIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void free_sized(void *OWNER p, unsigned long size);"
        "void f(void) { int *OWNER p = malloc(16);"
        " free_sized(p, 16); free_sized(p, 16); }",
        "#include <stdlib.h>\n"
        "void *OWNER malloc(unsigned long n);"
        "DESTROY void free_sized(void *OWNER p, unsigned long size);",
        "sizedfreedouble");
    EXPECT_TRUE(relationPresent(report, "err_double_free"));
}

TEST(SizedFree, NestedOwnerIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void free_sized(void *OWNER p, unsigned long size);"
        "struct S { int *OWNER p; };"
        "void f(struct S *OWNER s) { free_sized(s, 8); }",
        "#include <stdlib.h>\n"
        "DESTROY void free_sized(void *OWNER p, unsigned long size);",
        "sizedfreenested");
    EXPECT_TRUE(relationPresent(report, "err_nested_owner"));
}

TEST(ByteCopy, PointerFreeCopyIsAccepted) {
    const Report report = analyzeWithSummary(
        "#include <string.h>\n"
        "void f(void) { char a[8]; char b[8];"
        " memcpy(a, b, sizeof a); memmove(a, b, sizeof a);"
        " memset(a, 0, sizeof a); }",
        "void *BORROW memcpy(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " const void *BORROW src, unsigned long n)"
        " BYTE_COPY(dest, src, n);"
        "void *BORROW memmove(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " const void *BORROW src, unsigned long n)"
        " BYTE_COPY(dest, src, n);"
        "void *BORROW memset(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " int value, unsigned long n) BYTE_FILL(dest, value, n);",
        "bytefree");
    EXPECT_TRUE(report.verified);
}

TEST(ByteCopy, PointerBearingCopyIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <string.h>\n"
        "struct S { int *p; };"
        "void f(void) { struct S a; struct S b;"
        " memcpy(&a, &b, sizeof a); }",
        "struct S { int *p; };"
        "void *BORROW memcpy(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " const void *BORROW src, unsigned long n)"
        " BYTE_COPY(dest, src, n);",
        "byteptr");
    EXPECT_TRUE(relationPresent(report, "err_byte_copy"));
}

TEST(ByteCopy, MismatchedElementTypeIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <string.h>\n"
        "void f(void) { int a[4]; float b[4];"
        " memcpy(a, b, sizeof a); }",
        "void *BORROW memcpy(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " const void *BORROW src, unsigned long n)"
        " BYTE_COPY(dest, src, n);",
        "bytetype");
    EXPECT_TRUE(relationPresent(report, "err_byte_copy"));
}

TEST(ByteCopy, ZeroFillOfPointersDropsTheOwner) {
    const Report report = analyzeWithSummary(
        "#include <string.h>\n"
        "void *OWNER alloc(unsigned long n);"
        "void f(void) { int *OWNER p = alloc(4);"
        " memset(&p, 0, sizeof p); }",
        "void *BORROW memset(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " int value, unsigned long n) BYTE_FILL(dest, value, n);",
        "bytezero");
    EXPECT_TRUE(relationPresent(report, "err_leak"));
}

TEST(ByteCopy, NonZeroFillOfPointersIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <string.h>\n"
        "struct S { int *p; };"
        "void f(void) { struct S s; memset(&s, 1, sizeof s); }",
        "struct S { int *p; };"
        "void *BORROW memset(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " int value, unsigned long n) BYTE_FILL(dest, value, n);",
        "bytefill");
    EXPECT_TRUE(relationPresent(report, "err_byte_copy"));
}

TEST(ByteCopy, ZeroFillOfPointerFreeIsAccepted) {
    const Report report = analyzeWithSummary(
        "#include <string.h>\n"
        "struct S { int a; };"
        "void f(void) { struct S s; memset(&s, 0, sizeof s); }",
        "struct S { int a; };"
        "void *BORROW memset(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " int value, unsigned long n) BYTE_FILL(dest, value, n);",
        "bytefillfree");
    EXPECT_TRUE(report.verified);
}

TEST(Streams, OpenUseCloseIsAccepted) {
    const Report report = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void f(void) { FILE *OWNER file = fopen(\"x\", \"r\");"
        " fgetc(file); fclose(file); }",
        "#include <stdio.h>\n"
        "FILE *OWNER fopen(const char *BORROW p, const char *BORROW m);"
        "DESTROY int fclose(FILE *OWNER stream);"
        "int fgetc(FILE *MUT_BORROW stream);",
        "streamsafe");
    EXPECT_TRUE(report.verified);
}

TEST(Streams, UnclosedStreamLeaks) {
    const Report report = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void f(void) { FILE *OWNER file = fopen(\"x\", \"r\");"
        " (void)file; }",
        "#include <stdio.h>\n"
        "FILE *OWNER fopen(const char *BORROW p, const char *BORROW m);",
        "streamleak");
    EXPECT_TRUE(relationPresent(report, "err_leak"));
}

TEST(Streams, UnclosedTempFileLeaks) {
    const Report report = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void f(void) { FILE *OWNER file = tmpfile(); (void)file; }",
        "#include <stdio.h>\n"
        "FILE *OWNER tmpfile(void);",
        "tempfileleak");
    EXPECT_TRUE(relationPresent(report, "err_leak"));
}

TEST(Streams, ClosedStreamAliasIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void f(void) { FILE *OWNER file = fopen(\"x\", \"r\");"
        " FILE *BORROW alias = file; fclose(file); feof(alias); }",
        "#include <stdio.h>\n"
        "FILE *OWNER fopen(const char *BORROW p, const char *BORROW m);"
        "DESTROY int fclose(FILE *OWNER stream);"
        "int feof(FILE *BORROW stream);",
        "streamuaf");
    EXPECT_TRUE(relationPresent(report, "err_uaf"));
}

TEST(Streams, StandardStreamIsBorrowed) {
    const Report report = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void f(void) { fgetc(stdin); }",
        "#include <stdio.h>\n"
        "int fgetc(FILE *MUT_BORROW stream);"
        "extern FILE *MUT_BORROW stdin;",
        "streamstdin");
    EXPECT_TRUE(report.verified);
    const Report closed = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void f(void) { fclose(stdin); }",
        "#include <stdio.h>\n"
        "DESTROY int fclose(FILE *OWNER stream);"
        "extern FILE *MUT_BORROW stdin;",
        "streamclosestdin");
    EXPECT_TRUE(relationPresent(closed, "err_role_conversion"));
}

TEST(SummaryInput, IncompleteTagIsCompatible) {
    const Report report = analyzeWithSummary(
        "struct S { int a; }; void ext(struct S *BORROW p); void f(void) {}",
        "struct S; void ext(struct S *BORROW p);", "incomplete");
    EXPECT_TRUE(report.verified);
}

TEST(SummaryInput, IncompleteArrayIsCompatible) {
    const Report report = analyzeWithSummary(
        "int data[4]; void f(void) {}", "extern int data[];", "arrayincomplete");
    EXPECT_TRUE(report.verified);
}

TEST(SummaryInput, CompleteArraySizeMismatchIsRejected) {
    const Report report = analyzeWithSummary(
        "int data[4]; void f(void) {}", "int data[8];", "arraysize");
    EXPECT_TRUE(relationPresent(report, "err_contract_mismatch"));
}

TEST(SummaryInput, MemberEffectBindsAcrossUnits) {
    const Report report = analyzeWithSummary(
        "struct C { int x; }; struct C cfg; void ext(int *BORROW p);"
        "void f(void) { int v = cfg.x; ext(&cfg.x); (void)v; }",
        "struct C { int x; }; extern struct C cfg;"
        "GLOBALS(writes(cfg.x)) void ext(int *BORROW p);",
        "membereffect");
    EXPECT_TRUE(relationPresent(report, "err_mut_conflict"));
}

TEST(BannedDecl, ThreadStorageIsRejected) {
    expectCases({
        {"_Thread_local int @;", {"err_banned_decl"}},
        {"_Thread_local int *OWNER @;", {"err_banned_decl"}},
        {"void @0() { static _Thread_local int @1; }", {"err_banned_decl"}},
    });
}

TEST(BannedDecl, PointerFreeAtomicsAndUnionsAreAccepted) {
    expectCases({
        {"_Atomic int @;", {}},
        {"_Atomic int @ = 0;", {}},
        {"union @ { int x; };", {}},
        {"struct S { union { int x; long n; }; };", {}},
        {"void @0() { _Atomic int @1; }", {}},
        {"void @0() { union U { int x; }; }", {}},
    });
}

TEST(BannedDecl, PointerBearingUnionsAndAtomicsAreRejected) {
    expectRejected("union U { int *OWNER p; };", "err_banned_decl");
    expectRejected("typedef union { int *OWNER p; } T;", "err_banned_decl");
    expectRejected("struct S { union { int *OWNER p; }; };", "err_banned_decl");
    expectRejected("struct S { _Atomic(int *OWNER) a; };", "err_banned_decl");
}

TEST(FnValues, IndirectCallIsRejected) {
    expectRejected("static void take(void) { }"
                   "void f(void) { void (*fp)(void) = take; fp(); }",
                   "err_extract");
    expectSafe("static void take(void) { } void (*g)(void);"
               "void f(void) { g = take; }");
}

TEST(FnValues, UnknownCallbackTargetIsRejected) {
    expectRejected("void reg(void (*cb)(void)); static void h(void) { }"
                   "void f(void) { reg(h); }",
                   "err_callback_arg");
    expectSafe("static void ignore(void (*cb)(void)) { (void)cb; }"
               "static void h(void) { } void f(void) { ignore(h); }");
}

TEST(Variadic, DefinitionIsRejected) {
    expectRejected("int sum(int n, ...) { return n; }", "err_variadic_def");
}

TEST(Variadic, DeclarationAndPointerFreeCallAreAccepted) {
    expectSafe("int sum(int n, ...); void f(void) { }");
    expectSafe("int sum(int n, ...); int f(void) { return sum(1, 2); }");
}

TEST(Variadic, PointerArgumentIsRejected) {
    expectRejected("int reg(int n, ...);"
                   "void f(int *BORROW p) { reg(1, p); }",
                   "err_variadic_arg");
}

TEST(OutParams, SamePlaceTwiceIsRejected) {
    expectRejected("void two(int *OWNER *MUT_BORROW a,"
                   " int *OWNER *MUT_BORROW b);"
                   "void f(void) { int *OWNER p = 0; two(&p, &p); }",
                   "err_mut_conflict");
    expectSafe("void two(int *OWNER *MUT_BORROW a,"
               " int *OWNER *MUT_BORROW b);"
               "void f(void) { int *OWNER p = 0; int *OWNER q = 0;"
               " two(&p, &q); }");
}

TEST(BoundLifetimes, LoopCallLeavesDanglingLoan) {
    expectRejected("struct Vec { int *BORROW items[4]; int n; };"
                   "void push(struct Vec *MUT_BORROW v,"
                   " int *BORROW item LIFETIME_BOUND(v));"
                   "void f(struct Vec *MUT_BORROW v, int n) {"
                   " for (int i = 0; i < n; i++) { int x = i; push(v, &x); }"
                   " int y = *v->items[0]; (void)y; }",
                   "err_dangling_borrow");
}

TEST(BoundLifetimes, ConditionalCallLeavesDanglingLoan) {
    expectRejected("struct Vec { int *BORROW items[4]; int n; };"
                   "void push(struct Vec *MUT_BORROW v,"
                   " int *BORROW item LIFETIME_BOUND(v));"
                   "void f(struct Vec *MUT_BORROW v, int c) {"
                   " { int x = 0; if (c) push(v, &x); }"
                   " int y = *v->items[0]; (void)y; }",
                   "err_dangling_borrow");
}

TEST(BoundLifetimes, RetainedLoanAtReturnIsRejected) {
    expectRejected("struct Vec { int *BORROW items[4]; int n; };"
                   "void push(struct Vec *MUT_BORROW v,"
                   " int *BORROW item LIFETIME_BOUND(v));"
                   "void f(struct Vec *MUT_BORROW v) {"
                   " { int x = 1; push(v, &x); } }",
                   "err_dangling_borrow");
}

TEST(BoundLifetimes, ClearedLoanBeforeReturnIsAccepted) {
    expectSafe("struct Vec { int *BORROW items[4]; int n; };"
               "void push(struct Vec *MUT_BORROW v,"
               " int *BORROW item LIFETIME_BOUND(v));"
               "void f(struct Vec *MUT_BORROW v) { int x = 0;"
               " push(v, &x); int y = *v->items[0]; (void)y; v = 0; }");
    expectSafe("struct Vec { int *BORROW items[4]; int n; };"
               "void push(struct Vec *MUT_BORROW v,"
               " int *BORROW item LIFETIME_BOUND(v));"
               "void f(void) { struct Vec w = {0}; int x = 0;"
               " push(&w, &x); }");
}

TEST(IncompleteOwner, ReleaseIsRejected) {
    expectRejected("DESTROY void my_free(void *OWNER p); struct S;"
                   "void f(struct S *OWNER p) { my_free(p); }",
                   "err_incomplete_owner");
    expectSafe("DESTROY void my_free(void *OWNER p);"
               "struct T { int x; };"
               "void f(struct T *OWNER p) { my_free(p); }");
    expectSafe("struct U; DESTROY void wipe(struct U *OWNER p);"
               "void f(struct U *OWNER p) { wipe(p); }");
}

TEST(InlineDefinitions, ExternalInlineNeedsExternalDefinition) {
    expectRejected("inline int *BORROW get(int *BORROW p"
                   " LIFETIME_BOUND(return)) { return p; }"
                   "void f(int *BORROW q) { int *BORROW r = get(q);"
                   " (void)r; }",
                   "err_inline_extern");
    expectSafe("extern inline int *BORROW get(int *BORROW p"
               " LIFETIME_BOUND(return)) { return p; }"
               "void f(int *BORROW q) { int *BORROW r = get(q); (void)r; }");
    expectSafe("static inline int *BORROW get(int *BORROW p"
               " LIFETIME_BOUND(return)) { return p; }"
               "void f(int *BORROW q) { int *BORROW r = get(q); (void)r; }");
}

namespace {
const std::string qsort_summary =
    "#include <stddef.h>\n"
    "typedef int (*bchk_compar)(const void *BORROW, const void *BORROW);\n"
    "void qsort(void *MUT_BORROW base, size_t n, size_t size,"
    " bchk_compar cmp) INVOKE(cmp) INVALIDATE(base);\n";
} // namespace

TEST(Callbacks, QsortWithPointerFreeElementsIsAccepted) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "static int cmp_int(const void *BORROW a, const void *BORROW b)"
        " { (void)a; (void)b; return 0; }"
        "void f(void) { int v[4] = {3, 2, 1, 0};"
        " qsort(v, 4, sizeof v[0], cmp_int); }",
        qsort_summary, "qsortok");
    EXPECT_TRUE(report.verified);
}

TEST(Callbacks, QsortWithPointerBearingElementsIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "struct S { int *BORROW p; };"
        "static int cmp_s(const void *BORROW a, const void *BORROW b)"
        " { (void)a; (void)b; return 0; }"
        "void f(struct S *MUT_BORROW v) { qsort(v, 2, sizeof *v, cmp_s); }",
        qsort_summary, "qsortptr");
    EXPECT_TRUE(relationPresent(report, "err_invalidate_type"));
}

TEST(Callbacks, QsortWithUnknownCallbackIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void f(int (*cmp)(const void *, const void *)) {"
        " int v[2] = {0}; qsort(v, 2, sizeof v[0], cmp); }",
        qsort_summary, "qsortunknown");
    EXPECT_TRUE(relationPresent(report, "err_callback_arg"));
}

TEST(Callbacks, DestructiveCallbackIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "int *OWNER g;"
        "static int cmp_d(const void *BORROW a, const void *BORROW b)"
        " GLOBALS(drops(g));"
        "void f(void) { int v[2] = {0}; qsort(v, 2, sizeof v[0], cmp_d); }",
        qsort_summary, "qsortdrop");
    EXPECT_TRUE(relationPresent(report, "err_callback_effect"));
}

namespace {
const std::string realloc_summary =
    "#include <stddef.h>\n"
    "void *OWNER malloc(size_t n);\n"
    "DESTROY void *OWNER realloc(void *OWNER p, size_t n) INVALIDATE(p);\n"
    "DESTROY void free(void *OWNER p);\n";
} // namespace

TEST(Realloc, PointerFreeReallocationIsAccepted) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void f(void) { int *OWNER p = malloc(4 * sizeof *p);"
        " p = realloc(p, 8 * sizeof *p); free(p); }",
        realloc_summary, "reallocok");
    EXPECT_TRUE(report.verified);
}

TEST(Realloc, PointerBearingStorageIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "struct S { int *BORROW p; };"
        "void f(struct S *OWNER p) { p = realloc(p, sizeof *p); free(p); }",
        realloc_summary, "reallocptr");
    EXPECT_TRUE(relationPresent(report, "err_invalidate_type"));
}

namespace {
const std::string reopen_summary =
    "#include <stdio.h>\n"
    "FILE *OWNER fopen(const char *BORROW pathname, const char *BORROW mode);\n"
    "DESTROY FILE *OWNER freopen(const char *BORROW pathname,\n"
    "                            const char *BORROW mode,\n"
    "                            FILE *OWNER stream) INVALIDATE(stream);\n"
    "DESTROY int fclose(FILE *OWNER stream);\n";
} // namespace

TEST(Reopen, OwnerHandleIsReplaced) {
    const Report report = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void f(void) { FILE *OWNER file = fopen(\"a\", \"r\");"
        " file = freopen(\"b\", \"w\", file); fclose(file); }",
        reopen_summary, "reopenok");
    EXPECT_TRUE(report.verified);
}

TEST(Reopen, FailedReopenConsumesOldOwner) {
    const Report report = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void f(void) { FILE *OWNER file = fopen(\"a\", \"r\");"
        " file = freopen(\"b\", \"w\", file); if (!file) return;"
        " fclose(file); }",
        reopen_summary, "reopenfail");
    EXPECT_TRUE(report.verified);
}

namespace {
const std::string libc_alloc_summary =
    "#include <stddef.h>\n"
    "void *OWNER malloc(size_t n);\n"
    "void *OWNER calloc(size_t n, size_t m) INIT(return(null));\n"
    "DESTROY void free(void *OWNER p);\n";
const std::string fresh_alloc_summary =
    "#include <stddef.h>\n"
    "void *OWNER alloc(unsigned long n);\n";
} // namespace

TEST(FreshAllocation, ListPushIsAccepted) {
    const Report report = analyzeWithSummary(
        "struct node { struct node *OWNER next; };"
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void node_free(struct node *OWNER n);"
        "struct node *OWNER f(int n) {"
        " struct node *OWNER head = 0;"
        " for (int i = 0; i < n; i++) {"
        "  struct node *OWNER c = alloc(sizeof *c);"
        "  c->next = head; head = c; }"
        " return head; }",
        fresh_alloc_summary, "freshlistpush");
    EXPECT_TRUE(report.verified);
    EXPECT_TRUE(report.errors.empty());
}

TEST(FreshAllocation, ListDropIsRejected) {
    expectRejected("struct node { struct node *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void f(int n) { struct node *OWNER head = 0;"
                   " for (int i = 0; i < n; i++) {"
                   "  struct node *OWNER c = alloc(sizeof *c);"
                   "  c->next = head; head = c; }"
                   " (void)head; }",
                   "err_leak");
}

TEST(FreshAllocation, InitStoreAfterMallocIsAccepted) {
    const Report report = analyzeWithSummary(
        "struct N { struct N *OWNER next; };"
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void node_free(struct N *OWNER n);"
        "void f(void) { struct N *OWNER c = alloc(sizeof *c);"
        " struct N *OWNER d = alloc(sizeof *d);"
        " c->next = d; node_free(c); }",
        fresh_alloc_summary, "freshinitstore");
    EXPECT_TRUE(report.verified);
    EXPECT_TRUE(report.errors.empty());
}

TEST(FreshAllocation, SecondStoreToMallocFieldIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "DESTROY void node_free(struct N *OWNER n);"
                   "void f(void) { struct N *OWNER c = alloc(sizeof *c);"
                   " c->next = 0; c->next = 0; node_free(c); }",
                   "err_owner_write");
}

TEST(FreshAllocation, StoreAfterMovingFieldOutIsAccepted) {
    const Report report = analyzeWithSummary(
        "struct N { struct N *OWNER next; };"
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void node_free(struct N *OWNER n);"
        "void f(void) { struct N *OWNER c = alloc(sizeof *c);"
        " struct N *OWNER d = alloc(sizeof *d);"
        " c->next = d; struct N *OWNER e = c->next;"
        " c->next = 0; node_free(e); node_free(c); }",
        fresh_alloc_summary, "freshmovefield");
    EXPECT_TRUE(report.verified);
    EXPECT_TRUE(report.errors.empty());
}

TEST(FreshAllocation, StoreToCallocFieldIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "struct node { struct node *OWNER next; };"
        "void f(void) { struct node *OWNER c = calloc(1, sizeof *c);"
        " c->next = 0; free(c); }",
        libc_alloc_summary, "freshcallocstore");
    EXPECT_TRUE(relationPresent(report, "err_owner_write"));
}

TEST(FreshAllocation, ReadOfMallocFieldAfterBindIsRejected) {
    const Report report = analyzeWithSummary(
        "struct node { struct node *OWNER next; };"
        "void *OWNER alloc(unsigned long n);"
        "void f(void) { struct node *OWNER c = alloc(sizeof *c);"
        " (void)c->next; }",
        fresh_alloc_summary, "freshreadfield");
    EXPECT_TRUE(relationPresent(report, "err_use_after_move"));
}

TEST(FreshAllocation, ReleaseOfUnwrittenMallocOwnerFieldIsAccepted) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "struct node { struct node *OWNER next; };"
        "void f(void) { struct node *OWNER c = malloc(sizeof *c); free(c); }",
        libc_alloc_summary, "freshmallocrelease");
    EXPECT_TRUE(report.verified);
}

TEST(FreshAllocation, CallocFieldReadIsAccepted) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "struct node { struct node *OWNER next; };"
        "void f(void) { struct node *OWNER c = calloc(1, sizeof *c);"
        " (void)c->next; free(c); }",
        libc_alloc_summary, "freshcallocread");
    EXPECT_TRUE(report.verified);
}

TEST(FreshAllocation, CallocReleaseOfUnwrittenOwnerFieldIsAccepted) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "struct node { struct node *OWNER next; };"
        "void f(void) { struct node *OWNER c = calloc(1, sizeof *c); free(c); }",
        libc_alloc_summary, "freshcallocrelease");
    EXPECT_TRUE(report.verified);
}

TEST(FreshAllocation, InitNullStateAppliesOnlyToTheNamedTarget) {
    expectSafe("void make(int *OWNER *MUT_BORROW a, int *OWNER *MUT_BORROW b)"
               " OUT(a) OUT(b) INIT(a, b(null));"
               "DESTROY void release(int *OWNER p);"
               "void f(void) { int *OWNER a; int *OWNER b; make(&a, &b);"
               " release(a); }");
    expectRejected("void make(int *OWNER *MUT_BORROW a,"
                   " int *OWNER *MUT_BORROW b)"
                   " OUT(a) OUT(b) INIT(a, b(null));"
                   "DESTROY void release(int *OWNER p);"
                   "void f(void) { int *OWNER a; int *OWNER b; make(&a, &b);"
                   " release(b); }",
                   "err_leak");
}

TEST(FreshAllocation, NonFreshOwnerFieldOverwriteLosesRoot) {
    expectRejected("struct node { struct node *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "void g(struct node *MUT_BORROW c) {"
                   " c->next = alloc(sizeof *c);"
                   " c->next = alloc(sizeof *c); }",
                   "err_lost_root");
}

TEST(FreshAllocation, CallocNullSeedDoesNotDischargeALaterOwner) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "struct node { struct node *OWNER next; };"
        "void f(int k) {"
        " struct node *OWNER c = calloc(1, sizeof *c);"
        " if (k) { c->next = malloc(sizeof *c->next);"
        " c->next->next = 0; }"
        " free(c); }",
        libc_alloc_summary, "freshcallocbranch");
    EXPECT_TRUE(relationPresent(report, "err_nested_owner"));
}

TEST(FreshAllocation, MoveOnOnePathDoesNotDischargeAnOwnerOnAnother) {
    expectRejected("struct node { struct node *OWNER next; };"
                   "void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(int k) {"
                   " struct node *OWNER c = alloc(sizeof *c);"
                   " if (k) { c->next = alloc(sizeof *c->next);"
                   " release(c->next); }"
                   " else { c->next = alloc(sizeof *c->next); }"
                   " release(c); }",
                   "err_nested_owner");
}

TEST(LinearityAudit, RecordInitializerMovesOwnerField) {
    expectRejected("struct S { void *OWNER p; };"
                   "void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(void) { struct S a = {alloc(1)}; struct S b = a;"
                   " release(a.p); (void)b; }",
                   "err_double_handoff");
}

TEST(LinearityAudit, RecordInitializerTargetOwnsOwnerField) {
    expectSafe("struct S { void *OWNER p; };"
               "void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) { struct S a = {alloc(1)}; struct S b = a;"
               " release(b.p); }");
}

TEST(LinearityAudit, CompoundLiteralCopyMovesOwnerField) {
    expectRejected("struct S { void *OWNER p; };"
                   "void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(void) { struct S a = {alloc(1)};"
                   " struct S b = (struct S){ .p = a.p };"
                   " release(a.p); (void)b; }",
                   "err_double_handoff");
}

TEST(LinearityAudit, CompoundLiteralTargetOwnsOwnerField) {
    expectSafe("struct S { void *OWNER p; };"
               "void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) { struct S a = {alloc(1)};"
               " struct S b = (struct S){ .p = a.p };"
               " release(b.p); }");
}

TEST(LinearityAudit, CompoundLiteralAssignmentMovesOwnerField) {
    expectRejected("struct S { void *OWNER p; };"
                   "void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(void) { struct S a = {alloc(1)}; struct S b;"
                   " b = (struct S){ .p = a.p };"
                   " release(a.p); (void)b; }",
                   "err_double_handoff");
}

TEST(LinearityAudit, ReturnedRecordTransfersOwnerField) {
    expectSafe("struct S { void *OWNER p; };"
               "void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "struct S f(void) { struct S a = {alloc(1)}; return a; }"
               "void g(void) { struct S b = f(); release(b.p); }");
}

TEST(LinearityAudit, RecordArgumentCopyMovesOwnerField) {
    expectRejected("struct S { void *OWNER p; };"
                   "void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "struct S f(struct S a) { return a; }"
                   "void g(void) { struct S a = {alloc(1)};"
                   " struct S b = f(a); release(a.p); (void)b; }",
                   "err_double_handoff");
}

TEST(LinearityAudit, ByteCopyOfOwnerPointerIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <string.h>\n"
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "void f(void) { void *OWNER p = alloc(1); void *q = 0;"
        " memcpy(&q, &p, sizeof p); (void)q; release(p); }",
        "#include <string.h>\n"
        "void *BORROW memcpy(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " const void *BORROW src, unsigned long n) BYTE_COPY(dest, src, n);",
        "auditbcopyptr");
    EXPECT_TRUE(relationPresent(report, "err_byte_copy"));
}

TEST(LinearityAudit, ByteCopyOfOwnerRecordIsRejected) {
    const Report report = analyzeWithSummary(
        "#include <string.h>\n"
        "struct S { void *OWNER p; };"
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "void f(void) { struct S a = {alloc(1)}; struct S b;"
        " memmove(&b, &a, sizeof a); release(b.p); }",
        "#include <string.h>\n"
        "void *BORROW memmove(void *MUT_BORROW dest LIFETIME_BOUND(return),"
        " const void *BORROW src, unsigned long n) BYTE_COPY(dest, src, n);",
        "auditbcopyrec");
    EXPECT_TRUE(relationPresent(report, "err_byte_copy"));
}

TEST(LinearityAudit, UnionWithOwnerAndOtherMemberIsRejected) {
    expectRejected("union U { int *OWNER p; long n; };", "err_banned_decl");
}

TEST(LinearityAudit, PointerIntegerRoundTripIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(void) { void *OWNER p = alloc(1);"
                   " unsigned long v = (unsigned long)p;"
                   " void *OWNER q = (void *)v;"
                   " release(p); release(q); }",
                   "err_cast");
}

TEST(LinearityAudit, OwnerVariadicArgumentIsRejected) {
    expectRejected("int reg(int n, ...);"
                   "void f(void *OWNER p) { reg(1, p); }",
                   "err_variadic_arg");
}

TEST(LinearityAudit, OwnerArgumentToInvokeIsMoved) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "typedef void (*cb_t)(void *OWNER p);"
                   "void run(cb_t cb, void *OWNER p) INVOKE(0);"
                   "static void h(void *OWNER p) { release(p); }"
                   "void f(void) { void *OWNER p = alloc(1);"
                   " run(h, p); release(p); }",
                   "err_double_handoff");
}

TEST(LinearityAudit, GlobalOwnerMoveMustBeRestored) {
    expectRejected("int *OWNER g;"
                   "void f(void) { int *OWNER p = g; (void)p; }",
                   "err_global_poststate");
}

TEST(LinearityAudit, ConditionalOwnerArgumentsAreBothMoved) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void take(void *OWNER p);"
                   "void f(int c) { void *OWNER p = alloc(1);"
                   " void *OWNER q = alloc(1); take(c ? p : q);"
                   " release(p); }",
                   "err_double_handoff");
}

TEST(LinearityAudit, OwnerFieldStoreThroughBorrowIsRejected) {
    expectRejected("struct S { void *OWNER p; };"
                   "void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(struct S *MUT_BORROW s, void *OWNER p)"
                   " { s->p = p; }"
                   "void g(void) { struct S a = {alloc(1)};"
                   " void *OWNER q = alloc(1); f(&a, q); release(a.p); }",
                   "err_owner_write");
}

TEST(LinearityAudit, MayInitAfterMoveLeaksTheInitializedOwner) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void maybe(void *OWNER *MUT_BORROW out) MAY_INIT(out);"
                   "void f(void) { void *OWNER p = alloc(1);"
                   " release(p); maybe(&p); }",
                   "err_leak");
}

TEST(LinearityAudit, IndirectRebindOfMutableBorrowIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "int use(int *OWNER p);"
                   "void f(void) { int *OWNER x = alloc(1);"
                   " int *OWNER y = 0;"
                   " int *OWNER *MUT_BORROW pp = &x;"
                   " int *OWNER *MUT_BORROW *MUT_BORROW qq = &pp;"
                   " release(x); *qq = &y; *pp = alloc(2); (void)use(x); }",
                   "err_mut_conflict");
}

TEST(SubtreeLoans, BorrowOfOwnerFieldBlocksMoveOfOwner) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void f(struct N *OWNER a) {"
                   " struct N *MUT_BORROW c = a->next; c->next = a; }",
                   "err_borrow_moved");
}

TEST(SubtreeLoans, UseAfterReleaseThroughFieldBorrowIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "DESTROY void n_free(struct N *OWNER n);"
                   "void f(struct N *OWNER a) {"
                   " struct N *BORROW c = a->next; n_free(a); (void)c->next; }",
                   "err_borrow_moved");
}

TEST(SubtreeLoans, BorrowThatEndsBeforeReleaseIsAccepted) {
    expectSafe("struct N { struct N *OWNER next; };"
               "DESTROY void n_free(struct N *OWNER n);"
               "void use(struct N *BORROW x);"
               "void f(struct N *OWNER a) {"
               " struct N *BORROW c = a->next; use(c); n_free(a); }");
}

TEST(SubtreeLoans, DirectReadThroughOwnerAliasIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(void) { int *OWNER x = alloc(1);"
                   " int *MUT_BORROW p = x; int v = *x; *p = 1;"
                   " (void)v; release(x); }",
                   "err_mut_conflict");
}

TEST(SubtreeLoans, ReplacingOwnerOnPathIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void use(struct N *BORROW c);"
                   "void f(struct N *OWNER a, struct N *OWNER b) {"
                   " struct N *BORROW c = a->next->next;"
                   " a->next = b; use(c); }",
                   "err_borrow_moved");
}

TEST(SubtreeLoans, ReplacingOwnerThroughBorrowIsRejected) {
    expectRejected("struct N { struct N *OWNER next; };"
                   "void use(struct N *BORROW c);"
                   "void f(struct N *OWNER a, struct N *OWNER b) {"
                   " struct N *BORROW c = a->next;"
                   " struct N *OWNER *MUT_BORROW pp = &a;"
                   " *pp = b; use(c); }",
                   "err_borrow_moved");
}

TEST(Catalog, Own001AddressSourceIsRejected) {
    expectRejected("int x; void f(void) { int *OWNER a = &x; (void)a; }",
                   "err_role_conversion");
    expectRejected("void f(void) { int y = 0; int *OWNER p = &y; (void)p; }",
                   "err_role_conversion");
    expectRejected("void f(void) { char *OWNER s = \"abc\"; (void)s; }",
                   "err_role_conversion");
    expectRejected("void take(int *OWNER p); int y;"
                   "void f(void) { take(&y); }",
                   "err_role_conversion");
}

TEST(Catalog, Own001OwnerFromAddressOfDerefIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) { int *OWNER m = alloc(4);"
               " int *OWNER b = &*m; release(b); }");
}

TEST(Catalog, Own002FreeOfStackAddressIsRejected) {
    expectRejected("void free(void *OWNER p);"
                   "void f(void) { int x = 0; int *OWNER p = &x; free(p); }",
                   "err_role_conversion");
}

TEST(Catalog, Own004FreeOfInteriorPointerIsRejected) {
    expectRejected("struct S { int f; }; void free(void *OWNER p);"
                   "void f(void) { struct S *OWNER s = 0; free(&s->f); }",
                   "err_role_conversion");
}

TEST(Catalog, Own018PointerToIntegerKeepsObligation) {
    expectRejected("#include <stdint.h>\n"
                   "void *OWNER alloc(unsigned long n);"
                   "void f(void) { int *OWNER p = alloc(4);"
                   " uintptr_t n = (uintptr_t)p; (void)n; }",
                   "err_leak");
    expectSafe("#include <stdint.h>\n"
               "void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void g(void) { int *OWNER p = alloc(4);"
               " uintptr_t n = (uintptr_t)p; (void)n; release(p); }");
}

TEST(Catalog, Own019BoolAndComparisonAreUses) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) { int *OWNER p = alloc(4);"
               " _Bool ok = (_Bool)p; int *BORROW q = p;"
               " if (p == q) { } (void)ok; release(p); }");
}

TEST(Catalog, Own020ConditionalOwnerArmMustBeOwner) {
    expectRejected("int gx;"
                   "void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(int c) { int *BORROW brw = &gx;"
                   " int *OWNER own = alloc(1);"
                   " int *OWNER q = c ? own : brw; release(q); }",
                   "err_role_conversion");
}

TEST(Catalog, Own020ConditionalMoveMarksSelectedSource) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "void f(int c) { int *OWNER x = alloc(1);"
                   " int *OWNER q = c ? x : 0; release(q); release(x); }",
                   "err_double_handoff");
}

TEST(Catalog, Own023VoidOwnerKeepsOriginalType) {
    const std::string summary =
        "#include <stdio.h>\n"
        "void *OWNER alloc(unsigned long n);\n"
        "FILE *OWNER fopen(const char *BORROW n, const char *BORROW m);\n"
        "DESTROY int fclose(FILE *OWNER f);\n"
        "DESTROY void free(void *OWNER p);\n";
    const Report ok = analyzeWithSummary(
        "#include <stdio.h>\n"
        "void *OWNER alloc(unsigned long n);\n"
        "DESTROY void free(void *OWNER p);\n"
        "void a(void) { int *OWNER m = alloc(4);"
        " void *OWNER w = m; free(w); }",
        summary, "own023ok");
    EXPECT_TRUE(ok.verified);
    const Report bad = analyzeWithSummary(
        "#include <stdio.h>\n"
        "DESTROY void free(void *OWNER p);\n"
        "void b(void) { FILE *OWNER f = fopen(\"x\", \"r\");"
        " void *OWNER v = f; free(v); }",
        summary, "own023bad");
    EXPECT_TRUE(relationPresent(bad, "err_wrong_destroy"));
    const Report param = analyzeWithSummary(
        "#include <stdio.h>\n"
        "DESTROY void free(void *OWNER p);\n"
        "void c(FILE *OWNER f) { void *OWNER v = f; free(v); }",
        summary, "own023param");
    EXPECT_TRUE(relationPresent(param, "err_wrong_destroy"));
}

TEST(Catalog, Own024PoolAllocatorIsAccepted) {
    expectSafe("struct T { int a; }; struct Pool { int a; };"
               "struct T *OWNER pool_get(struct Pool *BORROW p);"
               "void free(void *OWNER p);"
               "void f(struct Pool *BORROW p) {"
               " struct T *OWNER t = pool_get(p); free(t); }");
}

TEST(Catalog, Own025ArenaChunksAreRejected) {
    expectRejected("struct Arena { int a; };"
                   "void *MUT_BORROW arena_alloc(struct Arena *BORROW a"
                   " LIFETIME_BOUND(return), unsigned long n);"
                   "void arena_destroy(struct Arena *OWNER a);"
                   "void f(struct Arena *OWNER a) {"
                   " int *MUT_BORROW x = arena_alloc(a, sizeof *x);"
                   " int *MUT_BORROW y = arena_alloc(a, sizeof *y);"
                   " *x = 1; *y = 2; arena_destroy(a); *x = 3; }",
                   "err_borrow_moved");
}

TEST(Catalog, Life006StaticLocalPointerEscapeIsRejected) {
    expectRejected("int f(void) { static int *BORROW keep; int x = 1;"
                   " int r = keep ? *keep : 0; keep = &x; return r; }",
                   "err_static_borrow_esc");
}

TEST(Catalog, Life006ReturnOfStaticLocalIsAccepted) {
    expectSafe("int *BORROW g(void) { static int z; return &z; }");
}

TEST(Catalog, Life008AutomaticCompoundLiteralIsRejected) {
    expectRejected("int f(int c) { int *BORROW p = 0;"
                   " if (c) p = (int[]){1, 2}; return *p; }",
                   "err_unsupported");
    expectRejected("int *BORROW g(void) { return (int[]){1, 2, 3}; }",
                   "err_unsupported");
}

TEST(Catalog, Life009FileScopeCompoundLiteralIsAccepted) {
    GTEST_SKIP() << "compound literal lifetime tracking is not implemented";
    expectSafe("int *BORROW p = (int[]){2, 4};"
               "int f(void) { return *p; }");
}

TEST(Catalog, Life010TemporaryArrayMemberDecayIsRejected) {
    expectRejected("struct S { int a[2]; }; struct S mk(void);"
                   "int f(void) { int *BORROW p = mk().a; return *p; }",
                   "err_extract");
    expectRejected("struct S { int a[2]; };"
                   "int g(struct S s1, struct S s2, int c) {"
                   " int *BORROW p = (c ? s1 : s2).a; return p[0]; }",
                   "err_extract");
}

TEST(Catalog, Life021ReallocGrowthIsRejected) {
    const std::string summary =
        "#include <stddef.h>\n"
        "void *OWNER calloc(size_t n, size_t m) INIT(return(null));\n"
        "DESTROY void *OWNER realloc(void *OWNER p, size_t n) INVALIDATE(p);\n"
        "DESTROY void free(void *OWNER p);\n";
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "void f(void) { int *BORROW *OWNER a = calloc(2, sizeof *a);"
        " int *BORROW *OWNER b = realloc(a, 4 * sizeof *b);"
        " int *BORROW p = b[3]; (void)p; }",
        summary, "life021");
    EXPECT_TRUE(relationPresent(report, "err_invalidate_type"));
}

TEST(Catalog, Loan002ArrayToPointerDecayIsRejected) {
    expectRejected("int *BORROW f(void) { int a[4] = {0}; return a; }",
                   "err_dangling_ret");
    expectRejected("int *BORROW g(void) { int buf[4]; return buf + 1; }",
                   "err_dangling_ret");
}

TEST(Catalog, Loan003SecondMutableBorrowIsRejected) {
    expectRejected("int x;"
                   "void f(void) { int *MUT_BORROW a = &x;"
                   " int *MUT_BORROW b = &x; *a = 1; (void)b; }",
                   "err_mut_conflict");
}

TEST(Catalog, Loan006ReadModifyWriteIsRejected) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "void free(void *OWNER p);"
                   "void f(void) { int *OWNER o = malloc(8);"
                   " int *BORROW b = o; free(o); int v = *++b; (void)v; }",
                   "err_borrow_moved");
    expectRejected("void f(void) { int x = 0; int *BORROW b = &x; (*b)++; }",
                   "err_mutated_borrow");
}

TEST(Catalog, Loan007DistinctFieldsAreAccepted) {
    expectSafe("typedef struct { int a; int b; } s; s example = {0};"
               "void f(void) { int *MUT_BORROW a_mut = &example.a;"
               " int *MUT_BORROW b_mut = &example.b;"
               " *a_mut = 1; *b_mut = 2; (void)a_mut; (void)b_mut; }");
}

TEST(Catalog, Loan008ParentAndChildConflict) {
    expectRejected("typedef struct { int a; int b; } s;"
                   "void f(void) { s example = {0};"
                   " s *MUT_BORROW whole = &example;"
                   " int *BORROW part = &example.a;"
                   " whole->a = 1; (void)part; }",
                   "err_mut_conflict");
    expectRejected("typedef struct { int a; int b; } s;"
                   "void f(void) { s example = {0};"
                   " s *MUT_BORROW whole = &example;"
                   " int *MUT_BORROW part = &example.a;"
                   " whole->a = 1; (void)part; }",
                   "err_mut_conflict");
}

TEST(Catalog, Loan010ArithmeticOnBorrowIsRejected) {
    expectRejected("int arr[4];"
                   "void f(void) { int *MUT_BORROW a = &arr[0];"
                   " int *MUT_BORROW b = &arr[1];"
                   " int *MUT_BORROW c = a + 1; *b = 1; *c = 2; (void)a; }",
                   "err_mut_conflict");
}

TEST(Catalog, Loan011PointerArgumentsShareWholeObject) {
    expectRejected("void g(int *MUT_BORROW p, int *MUT_BORROW q);"
                   "int arr[2];"
                   "void f(void) { g(&arr[0], &arr[1]); }",
                   "err_mut_conflict");
    expectRejected("void g(int *BORROW p, int *MUT_BORROW q);"
                   "int arr[2];"
                   "void f(void) { g(&arr[0], &arr[1]); }",
                   "err_mut_conflict");
}

TEST(Catalog, Loan013MutableStringLiteralIsRejected) {
    expectRejected("void f(void) { char *MUT_BORROW t = \"abc\"; (void)t; }",
                   "err_mutated_borrow");
    expectRejected("void f(void) { \"abc\"[0] = 'x'; }",
                   "err_mutated_borrow");
    expectSafe("void f(void) { const char *BORROW ok = \"abc\"; (void)ok; }");
    expectSafe("void f(void) { char buf[4] = \"abc\";"
               " buf[0] = 'x'; (void)buf; }");
}

TEST(Catalog, Loan015AddressOfDereference) {
    expectRejected("int arr[4];"
                   "void f(void) { int *BORROW e = arr;"
                   " int *MUT_BORROW c = &e[2];"
                   " int *MUT_BORROW d = &e[2]; *c = 1; (void)d; }",
                   "err_mut_conflict");
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) { int *OWNER m = alloc(4);"
               " int *OWNER b = &*m; release(b); }");
}

TEST(Catalog, Loan018InferredBoundChecksCaller) {
    expectRejected("struct Vec { int *BORROW items[8]; unsigned long n; };"
                   "void push(struct Vec *MUT_BORROW v,"
                   " int *BORROW item) { v->items[v->n++] = item; }"
                   "void f(struct Vec *MUT_BORROW v) {"
                   " { int x = 1; push(v, &x); }"
                   " int y = *v->items[0]; (void)y; }",
                   "err_dangling_borrow");
}

TEST(Catalog, Loan019InvalidBoundTargetsAreRejected) {
    expectRejected("void a(int *BORROW p LIFETIME_BOUND(q));",
                   "err_extract");
    expectRejected("void b(int *BORROW p LIFETIME_BOUND(p));",
                   "err_extract");
    expectRejected("void c(int *BORROW p, int n LIFETIME_BOUND(p));",
                   "err_extract");
    expectRejected("void d(int *BORROW p LIFETIME_BOUND(return));",
                   "err_extract");
    expectRejected("void e(int *BORROW p LIFETIME_BOUND(q),"
                   " int *BORROW q);",
                   "err_extract");
    expectRejected("void f(int *OWNER p LIFETIME_BOUND(q),"
                   " int *MUT_BORROW q);",
                   "err_extract");
}

TEST(Catalog, Loan021InvarianceBehindMutableTarget) {
    expectRejected("void put(int *BORROW *MUT_BORROW dst,"
                   " int *BORROW src LIFETIME_BOUND(dst)) { *dst = src; }"
                   "int g;"
                   "void f(void) { int *BORROW keep = &g;"
                   " { int x = 0; put(&keep, &x); } int v = *keep; (void)v; }",
                   "err_uaf");
}

TEST(Catalog, Loan022DanglingFieldAtReturnIsRejected) {
    expectRejected("struct Vec { int *BORROW items[8]; unsigned long n; };"
                   "void push(struct Vec *MUT_BORROW v,"
                   " int *BORROW item LIFETIME_BOUND(v)) {"
                   " v->items[v->n++] = item; }"
                   "void f(struct Vec *MUT_BORROW v) {"
                   " { int x = 1; push(v, &x); } }",
                   "err_dangling_borrow");
}

TEST(Catalog, Loan022DeadLoanReplacementIsAccepted) {
    GTEST_SKIP() << "output initialization through a borrow slot is not "
                    "inferred";
    expectSafe("int glob;"
               "void pick(int *BORROW *MUT_BORROW out,"
               " int *BORROW src LIFETIME_BOUND(out)) { *out = src; }"
               "void g(void) { int *BORROW r;"
               " { int x = 0; pick(&r, &x); } r = &glob;"
               " int v = *r; (void)v; }");
}

TEST(Catalog, Loan023MutableSourceFrozenWhileTargetHoldsIt) {
    expectRejected("struct MSlot { int *MUT_BORROW item; };"
                   "void keep(struct MSlot *MUT_BORROW v,"
                   " int *MUT_BORROW m LIFETIME_BOUND(v)) { v->item = m; }"
                   "void bad(void) { int x = 0; struct MSlot v = {0};"
                   " keep(&v, &x); x = 1; int y = *v.item; (void)y;"
                   " v.item = 0; }",
                   "err_mut_conflict");
}

TEST(Catalog, Loan023ClearedLoanBeforeWriteIsAccepted) {
    expectSafe("struct MSlot { int *MUT_BORROW item; };"
               "void keep(struct MSlot *MUT_BORROW v,"
               " int *MUT_BORROW m LIFETIME_BOUND(v)) { v->item = m; }"
               "void ok(void) { int x = 0; struct MSlot v = {0};"
               " keep(&v, &x); int y = *v.item; (void)y;"
               " v.item = 0; x = 1; }");
}

TEST(Catalog, Loan024TargetEndsBeforeSourceIsAccepted) {
    expectSafe("struct Vec { int *BORROW items[8]; unsigned long n; };"
               "void *OWNER malloc(unsigned long n);"
               "void free(void *OWNER p);"
               "void push(struct Vec *MUT_BORROW v,"
               " int *BORROW item LIFETIME_BOUND(v)) {"
               " v->items[v->n++] = item; }"
               "void f(void) { int *OWNER x = malloc(sizeof *x);"
               " { struct Vec w = {0}; push(&w, x); } free(x); }");
}

TEST(Catalog, Loan026ForwardedBoundsAreAccepted) {
    expectSafe("struct Vec { int *BORROW items[8]; unsigned long n; };"
               "void push(struct Vec *MUT_BORROW v,"
               " int *BORROW item LIFETIME_BOUND(v)) {"
               " v->items[v->n++] = item; }"
               "void outer(struct Vec *MUT_BORROW v,"
               " int *BORROW item LIFETIME_BOUND(v)) { push(v, item); }"
               "void bare(struct Vec *MUT_BORROW v, int *BORROW item) {"
               " push(v, item); }");
}

TEST(Catalog, Loan026ForwardedResultIsAccepted) {
    GTEST_SKIP() << "output initialization through a borrow slot is not "
                    "inferred";
    expectSafe("void pick(int *BORROW *MUT_BORROW out,"
               " int *BORROW src LIFETIME_BOUND(out)) { *out = src; }"
               "int *BORROW via(int *BORROW a LIFETIME_BOUND(return)) {"
               " int *BORROW r; pick(&r, a); return r; }");
}

TEST(Catalog, Loan027MultiLevelTargetIsRejected) {
    expectRejected("void deep(int *BORROW *MUT_BORROW *MUT_BORROW out,"
                   " int *BORROW a LIFETIME_BOUND(out));",
                   "err_extract");
}

TEST(Catalog, Loan028LocalLoanLeftInCallerFieldIsRejected) {
    expectRejected("struct Pair { int *BORROW a; int *BORROW b; };"
                   "void set_a(struct Pair *MUT_BORROW p,"
                   " int *BORROW x LIFETIME_BOUND(p)) { p->a = x; }"
                   "void f(struct Pair *MUT_BORROW p) {"
                   " { int y = 0; set_a(p, &y); } int v = *p->b; (void)v; }",
                   "err_dangling_borrow");
}

TEST(Catalog, Loan029AliasedSourceAndTargetIsRejected) {
    expectRejected("struct Vec { int items[8]; unsigned long n; };"
                   "void push(struct Vec *MUT_BORROW v,"
                   " int *BORROW item LIFETIME_BOUND(v)) {"
                   " v->items[v->n++] = *item; }"
                   "void f(struct Vec *MUT_BORROW v) {"
                   " push(v, &v->items[0]); v->n = 0; }",
                   "err_mut_conflict");
}

TEST(Catalog, Loan032ReturnAndParameterTargetsAreRejected) {
    expectRejected("struct Vec { int *BORROW items[8]; unsigned long n; };"
                   "int *BORROW stash(struct Vec *MUT_BORROW v,"
                   " int *BORROW item LIFETIME_BOUND(v, return));"
                   "void f(struct Vec *MUT_BORROW v) {"
                   " int *BORROW r; { int x = 0; r = stash(v, &x); }"
                   " int a = *r; (void)a; }",
                   "err_uaf");
}

TEST(Catalog, Call005FunctionPointerConversionIsRejected) {
    expectSafe("void f(int *BORROW p);"
               "void (*g)(int *BORROW) = (void (*)(int *BORROW))f;");
    expectRejected("void f(int *BORROW p);"
                   "void (*g)(int) = (void (*)(int))f;",
                   "err_cast");
    expectRejected("void f(int *BORROW p);"
                   "void h(void) { void *BORROW v; v = (void *)f; }",
                   "err_cast");
    expectRejected("void h(void *BORROW v) {"
                   " void (*g)(int) = (void (*)(int))v; (void)g; }",
                   "err_cast");
}

TEST(Catalog, Call008FormatPointerArgumentsAreRejected) {
    expectRejected("#include <stdio.h>\n"
                   "void f(void) { int x = 0; printf(\"%n\", &x); }",
                   "err_variadic_arg");
    expectRejected("#include <stdio.h>\n"
                   "void g(int *BORROW b) { scanf(\"%d\", b); }",
                   "err_variadic_arg");
    expectRejected("#include <stdio.h>\n"
                   "void h(const char *BORROW s) {"
                   " int *BORROW q = 0; sscanf(s, \"%p\", &q); }",
                   "err_variadic_arg");
}

TEST(Catalog, Call009SignalRegistrationIsRejected) {
    expectRejected("void signal(int, void (*)(int));"
                   "static void h(int s) { (void)s; }"
                   "void setup(void) { signal(2, h); }",
                   "err_callback_arg");
}

TEST(Catalog, Call010ExitHandlerRegistrationIsRejected) {
    expectRejected("int atexit(void (*)(void));"
                   "static void bye(void) { }"
                   "void setup(void) { atexit(bye); }",
                   "err_callback_arg");
}

TEST(Catalog, Call011ConstructorAndDestructorAreRejected) {
    expectRejected("__attribute__((constructor)) void init(void) { }",
                   "err_extract");
    expectRejected("__attribute__((destructor)) void fin(void) { }",
                   "err_extract");
    expectRejected("__attribute__((constructor(101))) void init(void) { }",
                   "err_extract");
    expectRejected(
        "__attribute__((section(\".init_array\"))) void (*fp)(void) = 0;",
        "err_extract");
}

TEST(Catalog, Call012ThreadCreationIsRejected) {
    expectRejected(
        "int worker(void *BORROW arg) { return *(int *)arg; }"
        "int thrd_create(void *BORROW t, int (*fn)(void *BORROW),"
        " void *BORROW arg);"
        "void setup(void) { int t; int local = 1;"
        " thrd_create(&t, worker, &local); }",
        "err_callback_arg");
    expectRejected(
        "int worker(void *BORROW arg) { return *(int *)arg; }"
        "int pthread_create(void *BORROW t, int (*fn)(void *BORROW),"
        " void *BORROW arg);"
        "void setup(void) { int t; int local = 1;"
        " pthread_create(&t, worker, &local); }",
        "err_callback_arg");
}

TEST(Catalog, Call013UnprototypedCallUsesLaterDefinition) {
    std::vector<std::string> c17 = args;
    c17[0] = "-std=gnu17";
    Report accepted = analyzeSrcString(
        include_str +
            "DESTROY void release(void *OWNER q);"
            "int g();"
            "void h(int *OWNER p) { g(p); }"
            "int g(int *OWNER q) { release(q); return 0; }",
        c17);
    EXPECT_TRUE(accepted.verified);
    Report no_info = analyzeSrcString(
        include_str + "int other();"
                      "void k(int *BORROW p) { other(p); }",
        c17);
    EXPECT_FALSE(no_info.verified);
    EXPECT_TRUE(relationPresent(no_info, "err_call_type"));
    Report wrong_count = analyzeSrcString(
        include_str +
            "DESTROY void release(void *OWNER q);"
            "int g();"
            "void h(int *OWNER a, int *OWNER b) { g(a, b); }"
            "int g(int *OWNER q) { release(q); return 0; }",
        c17);
    EXPECT_FALSE(wrong_count.verified);
    EXPECT_TRUE(relationPresent(wrong_count, "err_call_type"));
    Report wrong_role = analyzeSrcString(
        include_str +
            "DESTROY void release(void *OWNER q);"
            "int g();"
            "void h(int *BORROW p) { g(p); }"
            "int g(int *OWNER q) { release(q); return 0; }",
        c17);
    EXPECT_FALSE(wrong_role.verified);
    EXPECT_TRUE(relationPresent(wrong_role, "err_role_conversion"));
}

TEST(Catalog, Call014KnRDefinitionRoles) {
    std::vector<std::string> c89 = args;
    c89[0] = "-std=gnu89";
    Report accepted = analyzeSrcString(
        include_str +
            "DESTROY void release(void *OWNER q);"
            "int g(q, n) int *OWNER q; int n; { release(q); return n; }"
            "int h(r) int *BORROW r; { return *r; }",
        c89);
    EXPECT_TRUE(accepted.verified);
    Report missing = analyzeSrcString(
        include_str + "int h(r) int *r; { return *r; }", c89);
    EXPECT_FALSE(missing.verified);
    EXPECT_TRUE(relationPresent(missing, "err_ptr_missing_role"));
}

TEST(Catalog, Ret003OwnerResultFromNonOwnerSourceIsRejected) {
    expectRejected("int *OWNER f(int *BORROW b) { return b; }",
                   "err_role_conversion");
    expectRejected("int *OWNER g(void) { static int s; return &s; }",
                   "err_role_conversion");
    expectRejected("int *OWNER h(int *OWNER p) { return p + 1; }",
                   "err_role_conversion");
}

TEST(Catalog, Ret004OwnerResultBoundToBorrowIsRejected) {
    expectRejected("int *OWNER make(void);"
                   "void f(void) { int *BORROW b = make(); int v = *b;"
                   " (void)v; }",
                   "err_leak");
}

TEST(Catalog, Ret007BorrowedSubobjectResultIsTracked) {
    expectSafe("struct S { int x; int *BORROW p; };"
               "int *BORROW fx(struct S *BORROW s LIFETIME_BOUND(return))"
               " { return &s->x; }"
               "int *BORROW fp(struct S *BORROW s LIFETIME_BOUND(return))"
               " { return s->p; }");
    expectRejected("struct S { int x; int *BORROW p; };"
                   "int *BORROW fx(struct S *BORROW s"
                   " LIFETIME_BOUND(return)) { return &s->x; }"
                   "void caller(void) { int *BORROW r;"
                   " { struct S s = {0, 0}; r = fx(&s); }"
                   " int v = *r; (void)v; }",
                   "err_uaf");
}

TEST(Catalog, Ret008OwnerMovedWhileBorrowedIsRejected) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "int *OWNER f(int *BORROW *MUT_BORROW out) {"
                   " int *OWNER p = malloc(4); *out = p; return p; }",
                   "err_borrow_moved");
}

TEST(Catalog, Ret009NullOwnerResultIsAccepted) {
    expectSafe("void *OWNER malloc(unsigned long n);"
               "DESTROY void free(void *OWNER p);"
               "int *OWNER f(int c) { if (c) return malloc(4); return 0; }"
               "void g(int c) { int *OWNER p = f(c); free(p); }");
}

TEST(Catalog, Ret010ReturnRoleRedeclarationIsRejected) {
    expectRejected("int *OWNER make(void);"
                   "int *BORROW make(void) { static int s; return &s; }",
                   "err_role_conflict");
}

TEST(Catalog, Ret011ReturnRolePlacement) {
    expectSafe("char *OWNER b(void);"
               "char *BORROW *OWNER d(void);"
               "char **OWNER e(void);");
    expectRejected("OWNER char *a(void);", "err_extract");
    expectRejected("char **c(void);", "err_ptr_missing_role");
}

TEST(Catalog, Ret012StructReturnOwnerFieldIsTransferred) {
    expectSafe("void *OWNER malloc(unsigned long n);"
               "DESTROY void free(void *OWNER p);"
               "struct S { int *OWNER o; };"
               "struct S mk(void) { struct S s = { malloc(4) };"
               " return s; }"
               "void f(void) { struct S s = mk(); free(s.o); }");
}

TEST(Catalog, Ret012StructReturnLocalBorrowIsRejected) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "struct S { int *BORROW p; int *OWNER o; };"
                   "struct S mk(void) { int x = 0;"
                   " struct S s = { &x, malloc(4) }; return s; }",
                   "err_dangling_ret");
}

TEST(Catalog, Ret012StructReturnBorrowOfLocalArrayElementIsRejected) {
    expectRejected("struct S { int *BORROW p; };"
                   "struct S f(void) { int a[2] = {0, 0};"
                   " struct S s = { &a[1] }; return s; }",
                   "err_dangling_ret");
}

TEST(LocalRecordLeaks, OwnerFieldAtScopeEndIsRejected) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "struct S { int *OWNER p; };"
                   "void f(void) { struct S a; a.p = malloc(4); }",
                   "err_leak");
}

TEST(LocalRecordLeaks, InitializedOwnerFieldAtScopeEndIsRejected) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "struct S { int *OWNER p; };"
                   "void g(void) { struct S a = { malloc(4) }; }",
                   "err_leak");
}

TEST(LocalRecordLeaks, NestedOwnerFieldAtScopeEndIsRejected) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "struct I { int *OWNER p; };"
                   "struct O { struct I i; };"
                   "void f(void) { struct O o; o.i.p = malloc(4); }",
                   "err_leak");
}

TEST(LocalRecordLeaks, ArrayElementOwnerFieldAtScopeEndIsRejected) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "struct S { int *OWNER p; };"
                   "void f(void) { struct S a[2]; a[0].p = malloc(4); }",
                   "err_leak");
}

TEST(LocalRecordLeaks, ReturnedRecordOwnerFieldIsTransferred) {
    expectSafe("void *OWNER malloc(unsigned long n);"
               "DESTROY void free(void *OWNER p);"
               "struct S { int *OWNER p; };"
               "struct S mk(void) { struct S s = { malloc(4) }; return s; }"
               "void f(void) { struct S s = mk(); free(s.p); }");
}

TEST(LocalRecordLeaks, PassedRecordOwnerFieldIsMoved) {
    expectSafe("void *OWNER malloc(unsigned long n);"
               "DESTROY void free(void *OWNER p);"
               "struct S { int *OWNER p; };"
               "void take(struct S s) { free(s.p); }"
               "void f(void) { struct S a = { malloc(4) }; take(a); }");
}

TEST(LocalRecordLeaks, RecordParameterOwnerFieldIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "void byval(struct S s) { (void)s; }",
                   "err_leak");
}

TEST(LocalRecordLeaks, EarlyReturnRecordParameterOwnerFieldIsRejected) {
    expectRejected("DESTROY void free(void *OWNER p);"
                   "struct S { int *OWNER p; };"
                   "void f(struct S s, int c) { if (c) return; free(s.p); }",
                   "err_leak");
}

TEST(LocalRecordLeaks, ReleasedRecordParameterOwnerFieldIsAccepted) {
    expectSafe("DESTROY void free(void *OWNER p);"
               "struct S { int *OWNER p; };"
               "void byval(struct S s) { free(s.p); }");
}

TEST(RecordResults, DroppedResultIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "struct S make(void);"
                   "void f(void) { struct S a = make(); }",
                   "err_leak");
}

TEST(RecordResults, DiscardedResultIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "struct S make(void);"
                   "void f(void) { make(); }",
                   "err_leak");
}

TEST(RecordResults, VoidCastDiscardIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "struct S make(void);"
                   "void f(void) { (void)make(); }",
                   "err_leak");
}

TEST(RecordResults, AssignedResultIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "struct S make(void);"
                   "void f(void) { struct S a; a = make(); }",
                   "err_leak");
}

TEST(RecordResults, NestedOwnerFieldIsRejected) {
    expectRejected("struct I { int *OWNER p; };"
                   "struct O { struct I in; };"
                   "struct O make(void);"
                   "void f(void) { struct O o = make(); }",
                   "err_leak");
}

TEST(RecordResults, MemberOfTemporaryIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "struct S make(void);"
                   "void f(void) { int *OWNER q = make().p; (void)q; }",
                   "err_extract");
}

TEST(RecordResults, DoubleReleaseIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "struct S make(void);"
                   "DESTROY void release(int *OWNER p);"
                   "void f(void) { struct S a = make();"
                   " release(a.p); release(a.p); }",
                   "err_double_free");
}

TEST(RecordResults, ReleasedFieldsAreAccepted) {
    expectSafe("struct S { int *OWNER p; int *OWNER q; };"
               "struct S make(void);"
               "DESTROY void release(int *OWNER p);"
               "void f(void) { struct S a = make();"
               " release(a.p); release(a.q); }");
}

TEST(RecordResults, AssignedFieldsAreAccepted) {
    expectSafe("struct S { int *OWNER p; int *OWNER q; };"
               "struct S make(void);"
               "DESTROY void release(int *OWNER p);"
               "void f(void) { struct S a; a = make();"
               " release(a.p); release(a.q); }");
}

TEST(RecordResults, ReleasedNestedFieldIsAccepted) {
    expectSafe("struct I { int *OWNER p; };"
               "struct O { struct I in; };"
               "struct O make(void);"
               "DESTROY void release(int *OWNER p);"
               "void f(void) { struct O o = make(); release(o.in.p); }");
}

TEST(RecordResults, DroppedConditionalResultIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "struct S make(void);"
                   "struct S make2(void);"
                   "void f(int c) { struct S a = c ? make() : make2(); }",
                   "err_leak");
}

TEST(RecordResults, ReleasedConditionalFieldIsAccepted) {
    expectSafe("struct S { int *OWNER p; };"
               "struct S make(void);"
               "struct S make2(void);"
               "DESTROY void release(int *OWNER p);"
               "void f(int c) { struct S a = c ? make() : make2();"
               " release(a.p); }");
}

TEST(RecordResults, ReleasedCommaResultIsAccepted) {
    expectSafe("struct S { int *OWNER p; };"
               "struct S make(void);"
               "DESTROY void release(int *OWNER p);"
               "void f(int c) { struct S a = (c, make()); release(a.p); }");
}

TEST(RecordResults, PassedResultIsAccepted) {
    expectSafe("struct S { int *OWNER p; };"
               "struct S make(void);"
               "void take(struct S s);"
               "void f(void) { take(make()); }");
}

TEST(RecordResults, ReturnedResultIsAccepted) {
    expectSafe("struct S { int *OWNER p; };"
               "struct S make(void);"
               "struct S forward(void) { return make(); }");
}

TEST(NestedOwner, NullStoreDischargesFieldBeforeRelease) {
    const Report report = analyzeWithSummary(
        "#include <stdlib.h>\n"
        "struct S { int *OWNER p; };"
        "void f(void) { struct S *OWNER t = malloc(sizeof *t);"
        " t->p = 0; free(t); }",
        "#include <stddef.h>\n"
        "void *OWNER malloc(unsigned long n);\n"
        "DESTROY void free(void *OWNER p);\n",
        "nullfieldrelease");
    EXPECT_TRUE(report.verified);
    EXPECT_TRUE(report.errors.empty());
}

TEST(Catalog, Ret013VoidOwnerTypedView) {
    expectSafe("void *OWNER make(unsigned long n);"
               "DESTROY void free(void *OWNER p);"
               "struct T { int x; };"
               "void f(void) { struct T *OWNER t = make(sizeof *t);"
               " free(t); }");
    expectRejected("void *OWNER make(unsigned long n);"
                   "DESTROY void free(void *OWNER p);"
                   "struct T;"
                   "void f(void) { struct T *OWNER t = make(4); free(t); }",
                   "err_incomplete_owner");
}

TEST(Catalog, Ret013VoidOwnerPointerBearingViewIsRejected) {
    expectRejected("void *OWNER make(unsigned long n);"
                   "DESTROY void free(void *OWNER p);"
                   "struct T { int *OWNER p; };"
                   "void f(void) { struct T *OWNER t = make(sizeof *t);"
                   " free(t); }",
                   "err_nested_owner");
}

TEST(Catalog, Ret016OwnerTakenOutOfOutParameterIsRejected) {
    expectRejected("int *OWNER take(int *OWNER *MUT_BORROW slot) {"
                   " return *slot; }",
                   "err_mut_conflict");
}

TEST(Catalog, Ret017BorrowOutParameter) {
    expectSafe("void pick(int *BORROW *MUT_BORROW out,"
               " int *BORROW a LIFETIME_BOUND(out)) { *out = a; }"
               "void nobound(int *BORROW *MUT_BORROW out,"
               " int *BORROW a) { *out = a; }"
               "void stat(int *BORROW *MUT_BORROW out) {"
               " static int s; *out = &s; }");
    expectRejected("void local(int *BORROW *MUT_BORROW out) {"
                   " int x = 0; *out = &x; }",
                   "err_dangling_borrow");
    expectRejected("void pick(int *BORROW *MUT_BORROW out,"
                   " int *BORROW a LIFETIME_BOUND(out)) { *out = a; }"
                   "void caller(void) { int *BORROW r = 0;"
                   " { int x = 0; pick(&r, &x); }"
                   " int v = *r; (void)v; }",
                   "err_uaf");
}

TEST(Catalog, Glob005OverlappingReturnedLoans) {
    expectRejected("int g_val;"
                   "GLOBALS(returns(g_val)) int *MUT_BORROW slot(void)"
                   " { return &g_val; }"
                   "void f(void) { int *MUT_BORROW a = slot();"
                   " int *MUT_BORROW b = slot(); *a = 1; *b = 2; }",
                   "err_mut_conflict");
}

TEST(Catalog, Glob006ArgumentStoredIntoGlobal) {
    expectSafe("int *BORROW g_last;"
               "void cache(int *BORROW p LIFETIME_BOUND(g_last))"
               " { g_last = p; }"
               "int s;"
               "void ok(void) { cache(&s); }");
    expectSafe("int *BORROW g_last;"
               "void cache(int *BORROW p LIFETIME_BOUND(g_last))"
               " { g_last = p; }"
               "void reset(void) { int x = 0; cache(&x); g_last = 0; }");
    expectRejected("int *BORROW g_last;"
                   "void cache(int *BORROW p LIFETIME_BOUND(g_last))"
                   " { g_last = p; }"
                   "void bad(void) { int x = 0; cache(&x); }",
                   "err_dangling_borrow");
}

TEST(Catalog, Glob007StoreIntoGlobalWithoutBound) {
    expectRejected("int *BORROW g_last;"
                   "void cache(int *BORROW p) { g_last = p; }"
                   "void bad(void) { int x = 0; cache(&x); }",
                   "err_dangling_borrow");
    expectRejected("int *BORROW g_last; int g_other;"
                   "void cache(int *BORROW p LIFETIME_BOUND(g_other));"
                   "void cache(int *BORROW p) { g_last = p; }"
                   "void bad(void) { int x = 0; cache(&x); }",
                   "err_bound_uncovered");
}

TEST(Catalog, Glob010RecursiveEffectsAreAccepted) {
    expectSafe("int counter;"
               "GLOBALS(writes(counter)) void bump(void) { counter++; }"
               "void outer(void) { bump(); }");
    expectSafe("int counter;"
               "GLOBALS(writes(counter)) void rec(int n)"
               " { if (n) { counter++; rec(n - 1); } }");
    expectSafe("int counter;"
               "void m1(int n); void m2(int n);"
               "void m1(int n) { if (n) { counter++; m2(n - 1); } }"
               "void m2(int n) { if (n) { counter++; m1(n - 1); } }");
}

TEST(Catalog, Glob011RedeclarationEffectMismatch) {
    expectRejected("int counter;"
                   "GLOBALS(reads(counter)) void bump(void);"
                   "GLOBALS(writes(counter)) void bump(void) { counter++; }",
                   "err_contract_mismatch");
}

TEST(Catalog, Glob012InvalidEffectItems) {
    expectRejected("int n; GLOBALS(reads(missing)) void a(void);",
                   "err_extract");
    expectRejected("int n; GLOBALS(drops(n)) void b(void);", "err_extract");
    expectRejected("void c(int x) GLOBALS(reads(x));", "err_extract");
}

TEST(Catalog, Glob014StaticLocalReturnIsRejected) {
    expectRejected("GLOBALS(returns(buf)) char *BORROW fmt(int v)"
                   " { static char buf[16]; buf[0] = (char)v; return buf; }"
                   "void f(void) { char *BORROW a = fmt(1);"
                   " char *BORROW b = fmt(2); char c = a[0];"
                   " (void)c; (void)b; }",
                   "err_effect_uncovered");
    expectRejected("GLOBALS(returns(buf), writes(buf))"
                   " char *BORROW fmt(int v)"
                   " { static char buf[16]; buf[0] = (char)v; return buf; }"
                   "void f(void) { char *BORROW a = fmt(1);"
                   " char *BORROW b = fmt(2); char c = a[0];"
                   " (void)c; (void)b; }",
                   "err_mut_conflict");
}

TEST(Catalog, Glob016OpaqueGroupCallsConflict) {
    expectRejected("GLOBALS(writes(@cache)) void cache_put(int v);"
                   "GLOBALS(returns(@cache)) const int *BORROW cache_get(void);"
                   "void f(void) { const int *BORROW p = cache_get();"
                   " cache_put(1); int v = *p; (void)v; }",
                   "err_mut_conflict");
}

TEST(Catalog, Glob018GlobalOwnerAtProgramEndIsAccepted) {
    expectSafe("void *OWNER malloc(unsigned long n);"
               "int *OWNER g_buf;"
               "int main(void) { g_buf = malloc(16); return 0; }");
}

TEST(Catalog, Glob020ParentChildOverlap) {
    expectRejected("struct In { int x; int y; };"
                   "struct State { struct In a; int b; } g_state;"
                   "GLOBALS(writes(g_state.a)) void set_a(void);"
                   "void f(void) { struct State *BORROW w = &g_state;"
                   " set_a(); int v = w->b; (void)v; }",
                   "err_mut_conflict");
    expectRejected("struct In { int x; int y; };"
                   "struct State { struct In a; int b; } g_state;"
                   "GLOBALS(reads(g_state.a.x)) int get_ax(void);"
                   "void g(void) { int *MUT_BORROW px = &g_state.a.x;"
                   " int v = get_ax(); *px = 1; (void)v; }",
                   "err_mut_conflict");
}

TEST(Catalog, Glob022WholeObjectOperations) {
    expectRejected("struct State { int a; int b; } g_state;"
                   "GLOBALS(reads(g_state.a)) int copy(void)"
                   " { struct State c = g_state; return c.a; }",
                   "err_effect_uncovered");
    expectRejected("void *BORROW memset(void *MUT_BORROW dest"
                   " LIFETIME_BOUND(return), int value, unsigned long n)"
                   " BYTE_FILL(dest, value, n);"
                   "struct State { int a; int b; } g_state;"
                   "GLOBALS(writes(g_state.a)) void wipe(void)"
                   " { memset(&g_state, 0, sizeof g_state); }",
                   "err_effect_uncovered");
    expectRejected("struct State { int a; int b; } g_state;"
                   "void use(struct State *BORROW s);"
                   "GLOBALS(reads(g_state.a)) void pass(void)"
                   " { use(&g_state); }",
                   "err_effect_uncovered");
}

TEST(Catalog, Glob023ArrayMemberEffects) {
    expectSafe("struct State { int arr[8]; } g_state;"
               "GLOBALS(writes(g_state.arr[3])) void set3(void)"
               " { g_state.arr[3] = 1; }");
    expectSafe("struct State { int arr[8]; } g_state;"
               "GLOBALS(writes(g_state.arr[*])) void setany(int i)"
               " { g_state.arr[i] = 1; }");
    expectRejected("struct State { int arr[8]; } g_state;"
                   "GLOBALS(writes(g_state.arr[3])) void seti(int i)"
                   " { g_state.arr[i] = 1; }",
                   "err_effect_uncovered");
    expectRejected("struct State { int arr[8]; } g_state;"
                   "GLOBALS(writes(g_state.arr[*])) void setany(int i);"
                   "void f(void) { int *MUT_BORROW p = &g_state.arr[1];"
                   " setany(0); *p = 2; }",
                   "err_mut_conflict");
}

TEST(Catalog, Glob025AnonymousMemberEffect) {
    expectSafe("struct State { struct { int a; int b; }; int c; } g_state;"
               "GLOBALS(writes(g_state.a)) void set_a(void)"
               " { g_state.a = 1; }");
}

TEST(Catalog, Glob026InvalidMemberPaths) {
    const std::string def =
        "struct State { int a; int arr[4]; int *BORROW p; } g_state;";
    expectRejected(def + "GLOBALS(reads(g_state.missing)) void a(void);",
                   "err_extract");
    expectRejected(def + "GLOBALS(reads(g_state->a)) void b(void);",
                   "err_extract");
    expectRejected(def + "GLOBALS(reads(g_state.a[0])) void c(void);",
                   "err_extract");
    expectRejected(def + "GLOBALS(reads(g_state.arr[9])) void d(void);",
                   "err_extract");
    expectRejected(def + "GLOBALS(reads(g_state.p.x)) void e(void);",
                   "err_extract");
}

TEST(Catalog, Glob027MemberDropInvalidatesLoan) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "void free(void *OWNER p);"
                   "struct State { int *OWNER buf; int n; } g_state;"
                   "GLOBALS(drops(g_state.buf)) void reset(void)"
                   " { free(g_state.buf); g_state.buf = 0; }"
                   "void f(void) { g_state.buf = malloc(16);"
                   " int *BORROW b = g_state.buf; reset();"
                   " int w = *b; (void)w; }",
                   "err_mut_conflict");
    expectSafe("void free(void *OWNER p);"
               "struct State { int *OWNER buf; int n; } g_state;"
               "GLOBALS(drops(g_state.buf)) void reset(void)"
               " { free(g_state.buf); g_state.buf = 0; }"
               "void g(void) { int *BORROW pn = &g_state.n; reset();"
               " int v = *pn; (void)v; }");
}

TEST(Catalog, Glob028ReturnedMemberLoan) {
    const std::string base =
        "struct State { int a; int b; } g_state;"
        "GLOBALS(returns(g_state.a)) int *BORROW get_a(void)"
        " { return &g_state.a; }";
    expectSafe(base +
               "GLOBALS(writes(g_state.b)) void set_b(void);"
               "void f(void) { int *BORROW r = get_a(); set_b();"
               " int v = *r; (void)v; }");
    expectRejected(base +
                   "GLOBALS(writes(g_state.a)) void set_a(void);"
                   "void g(void) { int *BORROW r = get_a(); set_a();"
                   " int v = *r; (void)v; }",
                   "err_mut_conflict");
}

TEST(Catalog, Glob029RedeclarationMemberPathMismatch) {
    expectRejected("struct State { int a; int b; } g_state;"
                   "GLOBALS(writes(g_state.a)) void set_a(void);"
                   "GLOBALS(writes(g_state.b)) void set_a(void)"
                   " { g_state.b = 1; }",
                   "err_contract_mismatch");
}

TEST(Catalog, Glob030OverlappingItemsAreNormalized) {
    expectSafe("struct State { int a; int b; } g_state;"
               "GLOBALS(reads(g_state), writes(g_state.a)) void f(void);");
}

TEST(Catalog, Glob031OpaqueGroupMemberPath) {
    expectRejected("GLOBALS(writes(@cache.count)) void cache_put(int v);",
                   "err_extract");
}

TEST(Catalog, Glob032StaticLocalAndBlockExternPaths) {
    expectSafe("GLOBALS(returns(st.buf)) char *BORROW name(void)"
               " { static struct { char buf[8]; int n; } st;"
               " return st.buf; }");
    expectSafe("struct State { int a; int b; } g_state;"
               "GLOBALS(writes(g_state.a)) void set_a(void)"
               " { extern struct State g_state; g_state.a = 1; }");
}

TEST(Catalog, Glob033GlobalLoanLiveness) {
    const std::string peek =
        "int *BORROW g_ptr;"
        "GLOBALS(reads(g_ptr)) int peek(void) { return *g_ptr; }";
    expectSafe(peek +
               "void ok(void) { int x = 1; g_ptr = &x; int v = peek();"
               " g_ptr = 0; (void)v; }");
    expectSafe("int *BORROW g_ptr;"
               "void other(void);"
               "void quiet(void) { int x = 1; g_ptr = &x; other();"
               " g_ptr = 0; }");
    expectRejected("int *BORROW g_ptr;"
                   "void leak(void) { int x = 1; g_ptr = &x; }",
                   "err_static_borrow_esc");
}

TEST(Catalog, Glob033GlobalLoanEndsWithFrameObject) {
    const std::string peek =
        "int *BORROW g_ptr;"
        "GLOBALS(reads(g_ptr)) int peek(void) { return *g_ptr; }";
    expectRejected(peek +
                       "void block(void) { { int x = 1; g_ptr = &x; }"
                       " int v = peek(); g_ptr = 0; (void)v; }",
                   "err_static_borrow_esc");
    expectRejected(peek +
                       "void loop(int n) { int v = 0;"
                       " for (int i = 0; i < n; i++) { int x = i;"
                       " if (i == 0) g_ptr = &x; v += peek(); }"
                       " g_ptr = 0; (void)v; }",
                   "err_static_borrow_esc");
    expectRejected("struct S { int a; int b; };"
                   "int *BORROW g_ptr;"
                   "void field(void) { struct S s = {0}; g_ptr = &s.a; }",
                   "err_static_borrow_esc");
}

TEST(Catalog, Glob033CalleeCopyOfGlobalLoanIsRejected) {
    expectRejected("int *BORROW g_ptr;"
                   "int *BORROW h_ptr;"
                   "GLOBALS(reads(g_ptr), writes(h_ptr)) void copy(void)"
                   " { h_ptr = g_ptr; }"
                   "void f(void) { int x = 1; g_ptr = &x; copy(); g_ptr = 0; }",
                   "err_static_borrow_esc");
    expectRejected("int *BORROW g_ptr;"
                   "GLOBALS(reads(g_ptr)) int *BORROW get(void);"
                   "void f(void) { int x = 1; g_ptr = &x; int *BORROW r = get();"
                   " g_ptr = 0; (void)r; }",
                   "err_static_borrow_esc");
}

TEST(Catalog, Glob034MayWriteCallKeepsLoan) {
    expectRejected("int *BORROW g_ptr;"
                   "GLOBALS(writes(g_ptr)) void maybe_clear(int c)"
                   " { if (c) g_ptr = 0; }"
                   "void f(int c) { int x = 1; g_ptr = &x; maybe_clear(c); }",
                   "err_static_borrow_esc");
}

TEST(Catalog, Glob035OwnerReturnsContract) {
    expectRejected("int *OWNER g;"
                   "GLOBALS(returns(g)) int *OWNER duplicate(void);",
                   "err_effect_conflict");
}

TEST(Catalog, Decl002PointerObjectWithoutRole) {
    expectRejected("int *g;", "err_ptr_missing_role");
    expectRejected("void f(void) { int *p = 0; }", "err_ptr_missing_role");
    expectRejected("void f(void) { static int *p = 0; extern int *q; }",
                   "err_ptr_missing_role");
}

TEST(Catalog, Decl006ArraysOfPointers) {
    expectRejected("void f(void) { int x; int *a[1]; a[0] = &x; }",
                   "err_ptr_missing_role");
    expectRejected("void g(int *OWNER a[]);", "err_ptr_missing_role");
    expectSafe("int *OWNER a[4];");
    expectSafe("void h(int *OWNER *BORROW a);");
}

TEST(Catalog, Decl008TwoRolesOnOneEntity) {
    expectRejected("int *OWNER BORROW p;", "err_role_conflict");
    expectRejected("void f(void) { int *OWNER BORROW p = 0; }",
                   "err_role_conflict");
}

TEST(Catalog, Decl009RedeclarationRoleMismatch) {
    expectRejected("void free(void *OWNER p);"
                   "void take(int *BORROW p);"
                   "void take(int *OWNER p) { free(p); }",
                   "err_contract_mismatch");
    expectRejected("extern int *BORROW g; int *OWNER g;",
                   "err_contract_mismatch");
}

TEST(Catalog, Decl010TypedefFunctionRoles) {
    expectSafe("typedef void consume_fn(int *OWNER p);"
               "consume_fn consume;"
               "void g(int *OWNER q) { consume(q); }");
    expectRejected("typedef void consume_fn(int *p); consume_fn consume;",
                   "err_ptr_missing_role");
    expectSafe("void free(void *OWNER p);"
               "typedef void consume_fn(int *OWNER p);"
               "consume_fn consume;"
               "void consume(int *OWNER p) { free(p); }"
               "void g(int *OWNER q) { consume(q); }");
}

TEST(Catalog, Decl015VolatilePointers) {
    expectSafe("int *OWNER volatile g;");
}

TEST(Catalog, Decl016QualifiersAndSpecifiersAreIgnored) {
    expectSafe("void f(int *BORROW restrict p, const int *BORROW q);"
               "void g(void) { register int r = 0; (void)r; }"
               "enum E { A, B };"
               "struct B { unsigned x : 3; };"
               "_BitInt(12) w;");
}

TEST(Catalog, Decl017AutomaticConstexprIsRejected) {
    expectRejected("const int *BORROW f(void) {"
                   " constexpr int c = 1; return &c; }",
                   "err_extract");
}

TEST(Catalog, Decl017StaticConstexprIsAccepted) {
    GTEST_SKIP() << "Clang 18 does not support C23 constexpr";
    expectSafe("constexpr int c = 1;"
               "static const int *BORROW g(void) {"
               " static constexpr int s = 1; return &s; }"
               "const int *BORROW f(void) { return &c; }");
}

TEST(Catalog, Decl018TagScopeIdentity) {
    expectSafe("struct S { int x; };"
               "void f(void) { struct S { int *OWNER p; };"
               " struct S s; (void)s; }");
}

TEST(Catalog, Decl019AnonymousMembers) {
    expectSafe("struct W { struct { int *OWNER a; };"
               " struct { int *OWNER b; }; } w;");
    const Report distinct = analyzeSrcString(
        include_str +
            "struct W { struct { int *OWNER a; };"
            " struct { int *OWNER b; }; } w;"
            "void f(void) { int *OWNER *MUT_BORROW x = &w.a;"
            " int *OWNER *MUT_BORROW y = &w.b; *x = 0; *y = 0; }",
        args);
    EXPECT_FALSE(relationPresent(distinct, "err_mut_conflict"));
    expectRejected("struct W { struct { int *OWNER a; }; } w;"
                   "void f(void) { int *OWNER *MUT_BORROW x = &w.a;"
                   " int *OWNER *MUT_BORROW y = &w.a; *x = 0; *y = 0; }",
                   "err_mut_conflict");
}

TEST(Catalog, Decl021FlexibleArrayMembers) {
    expectRejected("struct s { unsigned long n; int *OWNER d[]; };"
                   "void f(struct s *MUT_BORROW a, struct s *MUT_BORROW b)"
                   " { *a = *b; }",
                   "err_banned_decl");
    expectSafe("struct s { unsigned long n; int d[]; };"
               "void f(struct s *MUT_BORROW a, struct s *MUT_BORROW b)"
               " { *a = *b; }");
}

TEST(Catalog, Decl022VariableLengthArrays) {
    expectRejected("void f(int n) { int *BORROW p;"
                   " { int a[n]; p = a; } int v = *p; (void)v; }",
                   "err_uaf");
    expectRejected("void f(int n) { int *BORROW p;"
                   " for (int i = 0; i < n; i++) { int a[n]; p = a;"
                   " if (i) break; } int v = *p; (void)v; }",
                   "err_use_after_move");
    expectRejected("void f(int n) { int *BORROW p;"
                   " for (int i = 0; i < n; i++) { int a[n]; p = a;"
                   " if (i) continue; } int v = *p; (void)v; }",
                   "err_use_after_move");
    expectRejected("int *BORROW f(int n) { int a[n]; return a; }",
                   "err_dangling_ret");
    expectRejected("void f(int n) { int *BORROW p; int i = 0;"
                   "again: int a[n];"
                   " if (i == 0) { i = 1; p = a; goto again; }"
                   " int v = *p; (void)v; }",
                   "err_use_after_move");
    expectSafe("void f(int n) { int a[n]; a[0] = 1;"
               " int *BORROW p = a; int v = *p; (void)v; }");
}

TEST(Catalog, Decl023SideEffectsInVariablyModifiedTypes) {
    expectRejected("void free(void *OWNER p);"
                   "void f(int *OWNER p,"
                   " int (*BORROW a)[(free(p), 1)]) { free(p); }",
                   "err_extract");
    expectRejected("void free(void *OWNER p);"
                   "void h(int *OWNER p) {"
                   " int (*BORROW vp)[(free(p), 1)] = 0; free(p); }",
                   "err_extract");
    expectRejected("int take(int *OWNER p);"
                   "void free(void *OWNER p);"
                   "void g(int *OWNER p) {"
                   " (void)(char (*BORROW)[take(p)])0; free(p); }",
                   "err_extract");
    expectRejected("void f(void) { int *BORROW q;"
                   " { int x = 1; q = &x; }"
                   " int (*BORROW pv)[*q]; (void)pv; }",
                   "err_extract");
    expectSafe("void f(int n) { int a[n]; a[0] = 1; int v = a[0];"
               " (void)v; }");
}

TEST(Catalog, Decl025UnsequencedAndReproducible) {
    expectRejected("void free(void *OWNER p);"
                   "int *OWNER make(void) [[unsequenced]];"
                   "void f(void) { int *OWNER a = make();"
                   " int *OWNER b = make(); free(a); free(b); }",
                   "err_extract");
}

TEST(Catalog, Decl027BlockScopeExternObject) {
    expectRejected("int *BORROW g;"
                   "void f(void) { extern int *BORROW g; int x = 0;"
                   " g = &x; }",
                   "err_static_borrow_esc");
}

TEST(Catalog, Decl028BlockScopeFunctionDeclaration) {
    expectSafe("void f(int *OWNER q) {"
               " void consume(int *OWNER p); consume(q); }");
    expectRejected("void f(void) { void consume(int *p); }",
                   "err_ptr_missing_role");
}

TEST(Catalog, Decl029ImplicitFunctionDeclaration) {
    const std::vector<std::string> c89 = {
        std::string("-std=c89"),
        std::string("-I") + BCHK_TEST_INCLUDE_DIR};
    const Report accepted = analyzeSrcString(
        include_str +
            "void free(void *OWNER p);"
            "void f(int *OWNER p) { undeclared(p); }"
            "int undeclared(int *OWNER q) { free(q); return 0; }",
        c89);
    EXPECT_TRUE(accepted.verified);
    const Report rejected = analyzeSrcString(
        include_str + "void f(int *OWNER p) { undeclared(p); }", c89);
    EXPECT_FALSE(rejected.verified);
    EXPECT_TRUE(relationPresent(rejected, "err_unbodied_fn"));
    expectRejected("void f(int *OWNER p) { undeclared(p); }",
                   "err_extract");
}

TEST(Catalog, Decl030TentativeDefinitions) {
    expectSafe("int *OWNER g; int *OWNER g; extern int *OWNER g;");
}

TEST(Catalog, Decl032MixedRolesNeedExplicitInnerLevels) {
    expectRejected("void *OWNER malloc(unsigned long n);"
                   "void make(int **MUT_BORROW out) {"
                   " *out = malloc(sizeof **out); }",
                   "err_leak");
    GTEST_SKIP() << "owner-write initialization exemption needs a known "
                    "uninitialized target";
    expectSafe("void *OWNER malloc(unsigned long n);"
               "void make_ok(int *OWNER *MUT_BORROW out) {"
               " *out = malloc(sizeof **out); }");
}

TEST(Catalog, Decl034TypedefInnerRoles) {
    expectRejected("typedef int *OWNER owned_int; void f(owned_int *p);",
                   "err_ptr_missing_role");
    expectSafe("typedef int *OWNER owned_int; owned_int g;");
}

TEST(Catalog, Decl035FunctionPointerLevels) {
    expectSafe("void set_cb(void (**MUT_BORROW slot)(int),"
               " void (*cb)(int));");
}

TEST(Catalog, Decl037InferredAndTypeofTypes) {
    expectRejected("void free(void *OWNER p);"
                   "void f(int *OWNER p) { auto q = p; free(q); free(p); }",
                   "err_double_handoff");
    expectSafe("void free(void *OWNER p);"
               "void f(int *OWNER p) { auto q = p; free(q); }");
    expectSafe("void f(int *BORROW p) { auto q = p; typeof(p) r = p;"
               " typeof_unqual(p) s = p; (void)q; (void)r; (void)s; }");
    expectRejected("void f(void) { auto q = (int *)0; (void)q; }",
                   "err_ptr_missing_role");
}

TEST(Catalog, Decl039UnnamedParameters) {
    expectSafe("void free(void *OWNER p);"
               "void consume(int *OWNER, int *BORROW);"
               "void consume(int *OWNER item, int *BORROW view)"
               " { free(item); }");
    expectRejected("void consume(int *OWNER, int *BORROW);"
                   "void consume(int *BORROW item, int *OWNER view) { }",
                   "err_contract_mismatch");
}
