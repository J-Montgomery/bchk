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
        {"int @(char *OWNER p) { return 0; }", {}},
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

TEST(Trust, MissingDefinitionIsRejected) {
    expectRejected("void f(void) TRUST;", "err_extract");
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
    EXPECT_EQ(report.assumptions[0], "trusted body: f");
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
    expectSafe("void make(int *OWNER *MUT_BORROW out) OUT(out) INIT(out);"
               "void f(void) { int *OWNER p; make(&p);"
               " int v = (p != 0); (void)v; }");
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
        {"void take@1(int *BORROW p); void f@1(int *OWNER q) { take@1(q); }",
         {}},
        {"void take@2(int *MUT_BORROW p);"
         "void f@2(int *OWNER q) { take@2(q); }",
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

TEST(LoanCycles, SelfBoundIsNotACycle) {
    expectSafe("void self(int *MUT_BORROW a LIFETIME_BOUND(a));");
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

TEST(Allocation, StackOwnerIsNotALeak) {
    expectSafe("void f(void) { int x = 0; int *OWNER p = &x; (void)p; }");
}

TEST(Allocation, EarlyReturnLeakIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "DESTROY void release(void *OWNER p);"
                   "int f(int c) { void *OWNER p = alloc(1);"
                   " if (c) return 1; release(p); return 0; }",
                   "err_leak");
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
}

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
}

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
