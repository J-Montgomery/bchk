#include <gtest/gtest.h>

#include "test_utils.hpp"

using namespace test;

namespace {

Report analyzeSubset(const std::string &source) {
    return analyzeSrcString(default_include_str + source, args, {}, "summary");
}

Report expectSafeSubset(const std::string &source) {
    return expectSafe(analyzeSubset(source), source);
}

Report expectRejectedSubset(const std::string &source,
                            const std::string &relation) {
    return expectRejected(analyzeSubset(source), source, relation);
}

Report analyzeSubsetWithSystemSummaries(const std::string &source) {
    return analyzeSrcString(default_include_str + source, args,
                            systemSummaryPaths(), "system");
}

Report expectSafeSubsetSystem(const std::string &source) {
    return expectSafe(analyzeSubsetWithSystemSummaries(source), source);
}

Report expectRejectedSubsetSystem(const std::string &source,
                                  const std::string &relation) {
    return expectRejected(analyzeSubsetWithSystemSummaries(source), source,
                          relation);
}

} // namespace

TEST(FlowInit, UninitializedPointerReadIsRejected) {
    expectRejected(
        "void f(void) { int *BORROW p; int *BORROW q = p; (void)q; }",
        "err_use_after_move");
}

TEST(FlowInit, AssignmentOnEveryBranchIsAccepted) {
    expectSafe("void f(int c) {"
               "  int x = 0;"
               "  int *BORROW p;"
               "  if (c) p = &x; else p = &x;"
               "  int *BORROW q = p;"
               "  (void)q;"
               "}");
}

TEST(FlowInit, AssignmentOnOneBranchIsRejected) {
    expectRejected("void f(int c) {"
                   "  int x = 0;"
                   "  int *BORROW p;"
                   "  if (c) p = &x;"
                   "  int *BORROW q = p;"
                   "  (void)q;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowInit, DoWhileBodyEstablishesInitialization) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *BORROW p;"
               "  do { p = &x; } while (0);"
               "  int *BORROW q = p;"
               "  (void)q;"
               "}");
}

TEST(FlowInit, LoopBodyDoesNotEstablishInitialization) {
    expectRejected("void f(int c) {"
                   "  int x = 0;"
                   "  int *BORROW p;"
                   "  for (int i = 0; i < c; i++) p = &x;"
                   "  int *BORROW q = p;"
                   "  (void)q;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowInit, StaticStorageStartsInitialized) {
    expectSafe("int *BORROW g;"
               "void f(void) { int *BORROW q = g; (void)q; }");
}

TEST(FlowInit, UninitializedFieldIsRejected) {
    expectRejected("struct S { int *BORROW p; };"
                   "void f(void) {"
                   "  struct S s;"
                   "  int *BORROW q = s.p;"
                   "  (void)q;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowInit, ZeroInitializedFieldIsAccepted) {
    expectSafe("struct S { int *BORROW p; };"
               "void f(void) {"
               "  struct S s = {0};"
               "  int *BORROW q = s.p;"
               "  (void)q;"
               "}");
}

TEST(FlowInit, ShortCircuitAssignmentIsNotDefinite) {
    expectRejected("void f(int c) {"
                   "  int x = 0;"
                   "  int *BORROW p;"
                   "  c && (p = &x);"
                   "  int *BORROW q = p;"
                   "  (void)q;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowInit, ConditionalArmsAreDefinite) {
    expectSafe("void f(int c) {"
               "  int x = 0;"
               "  int y = 0;"
               "  int *BORROW p = c ? &x : &y;"
               "  int *BORROW q = p;"
               "  (void)q;"
               "}");
}

TEST(FlowMove, OwnerTransferMarksSourceMoved) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *OWNER p = &x;"
                   "  int *OWNER q = p;"
                   "  int *BORROW r = p;"
                   "  (void)q;"
                   "  (void)r;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowMove, SecondHandoffIsReported) {
    expectRejected("void take(int *OWNER p);"
                   "void f(void) { int x = 0; int *OWNER p = &x;"
                   " take(p); take(p); }",
                   "err_double_handoff");
}

TEST(FlowMove, UseAfterHandoffIsReported) {
    expectRejected("void take(int *OWNER p); void use(int *BORROW p);"
                   "void f(void) { int x = 0; int *OWNER p = &x;"
                   " take(p); use(p); }",
                   "err_use_after_move");
}

TEST(FlowMove, ReassignmentRestoresReadability) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) {"
               "  void *OWNER p = alloc(1);"
               "  void *OWNER q = p;"
               "  p = 0;"
               "  void *BORROW r = p;"
               "  (void)r;"
               "  release(q);"
               "}");
}

TEST(FlowMove, BorrowCopyDoesNotMove) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) {"
               "  void *OWNER p = alloc(1);"
               "  void *BORROW b = p;"
               "  void *BORROW r = p;"
               "  (void)b;"
               "  (void)r;"
               "  release(p);"
               "}");
}

TEST(FlowMove, CallArgumentMovesOwner) {
    expectRejected("void take(int *OWNER p);"
                   "void f(void) {"
                   "  int x = 0;"
                   "  int *OWNER p = &x;"
                   "  take(p);"
                   "  int *BORROW r = p;"
                   "  (void)r;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowInit, GotoPastDeclarationIsRejected) {
    expectRejected("void f(int c) {"
                   "  int *BORROW p;"
                   "  if (c) goto L;"
                   "  p = 0;"
                   "L:"
                   "  { int *BORROW q = p; (void)q; }"
                   "}",
                   "err_use_after_move");
}

TEST(FlowInit, SwitchJumpPastDeclarationIsRejected) {
    expectRejected("void f(int n) {"
                   "  int *BORROW p = 0;"
                   "  switch (n) {"
                   "    int *BORROW q;"
                   "    case 0: { int *BORROW r = q; (void)r; } break;"
                   "  }"
                   "  (void)p;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowInit, LabelBeforeDeclarationIsAccepted) {
    expectSafe("void f(void) {"
               "  goto L;"
               "L:"
               "  { int *BORROW p = 0; (void)p; }"
               "}");
}

TEST(FlowInit, DereferenceOfUninitializedPointerIsRejected) {
    expectRejected("void f(void) { int *BORROW q; int v = *q; (void)v; }",
                   "err_use_after_move");
}

TEST(FlowInit, StaticLocalStartsInitialized) {
    expectSafe("void f(void) {"
               "  static int *BORROW s;"
               "  int *BORROW q = s;"
               "  (void)q;"
               "}");
}

TEST(FlowInit, PartialArrayInitializerZeroFillsTail) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *BORROW a[4] = { &x };"
               "  int *BORROW p = a[3];"
               "  (void)p;"
               "}");
}

TEST(FlowInit, EmptyArrayInitializerZeroFillsElements) {
    expectSafe("void f(void) {"
               "  int *BORROW a[4] = {};"
               "  int *BORROW p = a[2];"
               "  (void)p;"
               "}");
}

TEST(FlowInit, DesignatedRecordInitializerZeroFillsOtherFields) {
    expectSafe("struct P { int *BORROW p; int *BORROW q; };"
               "void f(void) {"
               "  int x = 0;"
               "  struct P s = { .p = &x };"
               "  int *BORROW w = s.q;"
               "  (void)w;"
               "}");
}

TEST(FlowInit, DynamicArrayIndexDoesNotEstablishInitialization) {
    expectRejected("void f(int x) {"
                   "  int *BORROW a[4];"
                   "  for (int i = 0; i < 4; i++) a[i] = &x;"
                   "  int *BORROW p = a[0];"
                   "  (void)p;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowMove, LvalueDereferenceAfterMoveIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *OWNER a = &x;"
                   "  int *OWNER b = a;"
                   "  *a = 1;"
                   "  (void)b;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowMove, ChainedAssignmentDoesNotMoveOuterTarget) {
    expectSafe("DESTROY void release(void *OWNER p);"
               "void f(void) {"
               "  void *OWNER a = 0;"
               "  void *OWNER b = 0;"
               "  a = b = 0;"
               "  release(a);"
               "}");
}

TEST(FlowMove, ChainedAssignmentMovesFromInnerTarget) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void f(void) {"
                   "  void *OWNER a;"
                   "  void *OWNER b;"
                   "  a = b = alloc(1);"
                   "  (void)a;"
                   "  (void)b;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowMove, AssignmentInConditionDoesNotMove) {
    expectSafe("void f(int c) {"
               "  int x = 0;"
               "  int *OWNER p = 0;"
               "  if ((p = &x) != 0) { (void)p; }"
               "  (void)c;"
               "  (void)p;"
               "}");
}

TEST(FlowProvenance, UseBeforeLifetimeEndIsAccepted) {
    expectSafe("void f(void) {"
               "  int *BORROW p;"
               "  {"
               "    int x = 0;"
               "    p = &x;"
               "    int c = (p == 0);"
               "    (void)c;"
               "  }"
               "}");
}

TEST(FlowProvenance, UseOfDeadPointerValueIsRejected) {
    expectRejected("void f(void) {"
                   "  int *BORROW p;"
                   "  {"
                   "    int x = 0;"
                   "    p = &x;"
                   "  }"
                   "  int c = (p == 0);"
                   "  (void)c;"
                   "}",
                   "err_uaf");
}

TEST(FlowProvenance, LocalAddressReturnIsRejected) {
    expectRejected("int *BORROW f(void) {"
                   "  int x = 0;"
                   "  return &x;"
                   "}",
                   "err_dangling_ret");
}

TEST(FlowProvenance, StaticLocalAddressReturnIsAccepted) {
    expectSafe("int *BORROW f(void) {"
               "  static int x = 0;"
               "  return &x;"
               "}");
}

TEST(FlowProvenance, GlobalStoreOfLocalAddressIsRejected) {
    expectRejected("int *BORROW g;"
                   "void f(void) {"
                   "  int x = 0;"
                   "  g = &x;"
                   "}",
                   "err_static_borrow_esc");
}

TEST(FlowProvenance, BorrowSlotGlobalStoreIsRejected) {
    expectRejected("int *BORROW g;"
                   "void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW p = &x;"
                   "  g = p;"
                   "}",
                   "err_static_borrow_esc");
}

TEST(FlowLoan, MutationUnderSharedBorrowIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW b = &x;"
                   "  x = 1;"
                   "  (void)b;"
                   "}",
                   "err_mutated_borrow");
}

TEST(FlowLoan, MutableBorrowConflictsWithSharedBorrow) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW b = &x;"
                   "  int *MUT_BORROW m = &x;"
                   "  (void)b;"
                   "  (void)m;"
                   "}",
                   "err_mut_conflict");
}

TEST(FlowLoan, SharedBorrowConflictsWithMutableBorrow) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *MUT_BORROW m = &x;"
                   "  int *BORROW b = &x;"
                   "  (void)b;"
                   "  (void)m;"
                   "}",
                   "err_mut_conflict");
}

TEST(FlowLoan, MoveOfBorrowedOwnerIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *OWNER p = &x;"
                   "  int *BORROW b = p;"
                   "  int *OWNER q = p;"
                   "  (void)b;"
                   "  (void)q;"
                   "}",
                   "err_borrow_moved");
}

TEST(FlowLoan, TwoSharedBorrowsAreAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *BORROW b = &x;"
               "  int *BORROW c = &x;"
               "  (void)b;"
               "  (void)c;"
               "}");
}

TEST(FlowLoan, ReplacingBorrowEndsLoan) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *BORROW b = &x;"
               "  b = 0;"
               "  x = 1;"
               "  (void)b;"
               "}");
}

TEST(FlowLoanAlias, StoreThroughAliasUpdatesCallerSlot) {
    expectRejected("void f(int *BORROW *MUT_BORROW out) {"
                   "  int x = 0;"
                   "  int *BORROW p = &x;"
                   "  int *BORROW *MUT_BORROW q = out;"
                   "  *q = p;"
                   "  x = 1;"
                   "}",
                   "err_dangling_borrow");
}

TEST(FlowLoan, MutationBeforeBorrowIsAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  x = 1;"
               "  int *BORROW b = &x;"
               "  (void)b;"
               "}");
}

TEST(FlowSequencing, UnsequencedReadAndStoreIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW p = &x;"
                   "  int y = *p + (p = 0);"
                   "  (void)y;"
                   "}",
                   "err_sequencing");
}

TEST(FlowSequencing, UnsequencedTwoStoresAreRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW p = &x;"
                   "  int c = ((p = &x) == (p = &x));"
                   "  (void)c;"
                   "}",
                   "err_sequencing");
}

TEST(FlowSequencing, UnsequencedReadsAreAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *BORROW p = &x;"
               "  int y = *p + *p;"
               "  (void)y;"
               "}");
}

TEST(FlowSequencing, UnsequencedCallArgumentConflictIsRejected) {
    expectRejected("void g(int *BORROW a, int *BORROW b);"
                   "void f(void) {"
                   "  int x = 0;"
                   "  int y = 0;"
                   "  int *BORROW p = &x;"
                   "  g(p, (p = &y));"
                   "}",
                   "err_sequencing");
}

TEST(FlowSequencing, SequencePointHidesConflict) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *BORROW p = &x;"
               "  int y = (p = &x, *p);"
               "  (void)y;"
               "}");
}

TEST(FlowSequencing, CommaWithBinaryRhsIsAccepted) {
    expectSafe("void f(void) {"
               "  int nv = 0;"
               "  if ((nv = 1, nv > 0)) { nv = 0; }"
               "}");
}

TEST(FlowAggregate, CopyMovesOwnerSubobjects) {
    expectRejected("struct S { int *OWNER p; int *BORROW q; int n; };"
                   "void f(void) {"
                   "  int x = 0;"
                   "  struct S a = { &x, &x, 0 };"
                   "  struct S b = a;"
                   "  int *BORROW r = a.p;"
                   "  (void)b;"
                   "  (void)r;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowAggregate, CopyKeepsNonOwnerFieldsReadable) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "struct S { int *OWNER p; int *BORROW q; int n; };"
               "void f(void) {"
               "  int y = 0;"
               "  struct S a = { alloc(1), &y, 1 };"
               "  struct S b = a;"
               "  int k = a.n;"
               "  int *BORROW r = a.q;"
               "  (void)k;"
               "  (void)r;"
               "  release(b.p);"
               "}");
}

TEST(FlowAggregate, AssignmentCopiesSubobjects) {
    expectRejected("struct S { int *OWNER p; int *BORROW q; };"
                   "void f(void) {"
                   "  int x = 0;"
                   "  struct S a = { &x, &x };"
                   "  struct S b;"
                   "  b = a;"
                   "  int *BORROW r = a.p;"
                   "  (void)b;"
                   "  (void)r;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowAggregate, FieldCopyCarriesOnlyThatField) {
    expectSafe("struct In { int *BORROW r; };"
               "struct S { int *BORROW q; struct In in; };"
               "void f(struct S *MUT_BORROW s, struct S *MUT_BORROW t) {"
               "  int *BORROW x = s->q;"
               "  t->in = s->in;"
               "  (void)x;"
               "}");
}

TEST(FlowAggregate, MixedRoleCopyMovesMutableBorrow) {
    expectSafe("struct M { int *BORROW q; int *MUT_BORROW m; };"
               "void f(void) {"
               "  int x = 0;"
               "  int y = 0;"
               "  struct M a = { &x, &y };"
               "  struct M b = a;"
               "  *b.m = 1;"
               "  int *BORROW r = a.q;"
               "  (void)b;"
               "  (void)r;"
               "}");
}

TEST(FlowAggregate, SelfAssignmentIsAccepted) {
    expectSafe("struct S { int *BORROW p; };"
               "void f(void) {"
               "  int x = 0;"
               "  struct S s = { &x };"
               "  s = s;"
               "  int *BORROW q = s.p;"
               "  (void)q;"
               "}");
}

TEST(FlowAggregate, StoreAfterCopyReplacesLoan) {
    expectSafe("struct P { int *BORROW a; int *BORROW b; };"
               "int g;"
               "void f(void) {"
               "  struct P s;"
               "  {"
               "    int x = 0;"
               "    struct P t = { &x, &g };"
               "    s = t;"
               "    s.a = &g;"
               "  }"
               "  int v = *s.a;"
               "  (void)v;"
               "}");
}

TEST(FlowAccess, WriteThroughSharedBorrowIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW b = &x;"
                   "  *b = 1;"
                   "}",
                   "err_mutated_borrow");
}

TEST(FlowAccess, WriteThroughMutableBorrowIsAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *MUT_BORROW m = &x;"
               "  *m = 1;"
               "}");
}

TEST(FlowAccess, WriteThroughOwnerIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *OWNER p = &x;"
                   "  *p = 1;"
                   "}",
                   "err_owner_write");
}

TEST(FlowAccess, MoveOwnerFieldOutOfSharedBorrowIsRejected) {
    expectRejected("struct S { int *OWNER p; };"
                   "int *OWNER take(struct S *BORROW s) { return s->p; }",
                   "err_mut_conflict");
}

TEST(FlowAccess, DerefStoreAfterLifetimeEndIsRejected) {
    expectRejected("void f(void) {"
                   "  int *BORROW b;"
                   "  {"
                   "    int x = 0;"
                   "    b = &x;"
                   "  }"
                   "  *b = 1;"
                   "}",
                   "err_uaf");
}

TEST(FlowAccess, StoreThroughBorrowOfLiveObjectIsAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int y = 0;"
               "  int *MUT_BORROW m = &y;"
               "  int *BORROW b = &x;"
               "  (void)b;"
               "  *m = 1;"
               "}");
}

TEST(FlowLoanLiveness, MutationAfterLastUseIsAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *MUT_BORROW m = &x;"
               "  *m = 1;"
               "  x = 2;"
               "}");
}

TEST(FlowLoanLiveness, MutationWithLaterUseIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *MUT_BORROW m = &x;"
                   "  *m = 1;"
                   "  x = 2;"
                   "  int v = *m;"
                   "  (void)v;"
                   "}",
                   "err_mut_conflict");
}

TEST(FlowLoanLiveness, ReadThenMutationIsAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *BORROW b = &x;"
               "  int v = *b;"
               "  x = 1;"
               "  (void)v;"
               "}");
}

TEST(FlowLoanLiveness, OwnerMoveAfterLastBorrowUseIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) {"
               "  void *OWNER p = alloc(1);"
               "  void *BORROW b = p;"
               "  (void)b;"
               "  void *OWNER q = p;"
               "  release(q);"
               "}");
}

TEST(FlowPlace, UnionViewsOverlapForMutation) {
    expectRejected("union U { int a; int b; };"
                   "void f(void) {"
                   "  union U u;"
                   "  int *BORROW p = &u.a;"
                   "  u.b = 1;"
                   "  int v = *p;"
                   "  (void)v;"
                   "}",
                   "err_mutated_borrow");
}

TEST(FlowPlace, PointerFreeUnionIsAccepted) {
    expectSafe("union U { int a; int b; };"
               "void f(void) {"
               "  union U u;"
               "  u.a = 1;"
               "  int v = u.b;"
               "  (void)v;"
               "}");
}

TEST(FlowPlace, FlexibleArrayOfPointersIsRejected) {
    expectRejected("struct S { int n; int *BORROW p[]; };"
                   "void f(void) { struct S s; (void)s; }",
                   "err_banned_decl");
}

TEST(FlowPlace, ZeroLengthArrayOfPointersIsRejected) {
    expectRejected("struct S { int n; int *BORROW p[0]; };"
                   "void f(void) { struct S s; (void)s; }",
                   "err_banned_decl");
}

TEST(FlowPlace, DynamicOwnerStoreIsRejected) {
    expectRejected("void f(int i) {"
                   "  int x = 0;"
                   "  int *OWNER a[4];"
                   "  int *OWNER q = &x;"
                   "  a[i] = q;"
                   "  (void)a;"
                   "}",
                   "err_inexact_slot");
}

TEST(FlowPlace, DynamicMutableBorrowStoreIsRejected) {
    expectRejected("void f(int i) {"
                   "  int x = 0;"
                   "  int *MUT_BORROW a[4];"
                   "  a[i] = &x;"
                   "  (void)a;"
                   "}",
                   "err_inexact_slot");
}

TEST(FlowPlace, ConstantOwnerIndexStoreIsAccepted) {
    expectSafe("void f(void) {"
               "  int *OWNER a[4];"
               "  a[1] = 0;"
               "  (void)a;"
               "}");
}

TEST(FlowRoleConversion, SharedToMutableIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW b = &x;"
                   "  int *MUT_BORROW m = b;"
                   "  int v = *m;"
                   "  (void)v;"
                   "}",
                   "err_role_conversion");
}

TEST(FlowRoleConversion, SharedToOwnerIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW b = &x;"
                   "  int *OWNER p = b;"
                   "  (void)p;"
                   "}",
                   "err_role_conversion");
}

TEST(FlowRoleConversion, MutableToOwnerIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *MUT_BORROW m = &x;"
                   "  int *OWNER p = m;"
                   "  (void)p;"
                   "}",
                   "err_role_conversion");
}

TEST(FlowRoleConversion, MutableToBorrowIsAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *MUT_BORROW m = &x;"
               "  int *BORROW b = m;"
               "  int v = *b;"
               "  (void)v;"
               "}");
}

TEST(FlowRoleConversion, SharedAssignmentToMutableIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW b = &x;"
                   "  int *MUT_BORROW m;"
                   "  m = b;"
                   "  int v = *m;"
                   "  (void)v;"
                   "}",
                   "err_role_conversion");
}

TEST(FlowStatic, StaticInitializerLoanIsTracked) {
    expectRejected("int g;"
                   "static int *BORROW q = &g;"
                   "void f(void) { g = 1; int v = *q; (void)v; }",
                   "err_mutated_borrow");
}

TEST(FlowStatic, StaticPointerInitializerIsReadable) {
    expectSafe("int g;"
               "static int *BORROW q = &g;"
               "void f(void) { int v = *q; (void)v; }");
}

TEST(FlowCast, IntegralToPointerIsRejected) {
    expectRejected("void f(void) {"
                   "  int v = 0;"
                   "  int *BORROW p = (int *)v;"
                   "  (void)p;"
                   "}",
                   "err_cast");
}

TEST(FlowCast, NullToPointerIsAccepted) {
    expectSafe("void f(void) {"
               "  int *BORROW p = (int *)0;"
               "  (void)p;"
               "}");
}

TEST(FlowCast, InteriorPointerToOwnerIsRejected) {
    expectRejected("struct S { int f; };"
                   "void f(void) {"
                   "  int x = 0;"
                   "  struct S *OWNER s = &x;"
                   "  int *OWNER q = &s->f;"
                   "  (void)q;"
                   "}",
                   "err_role_conversion");
}

TEST(FlowCast, OwnerArithmeticToOwnerIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *OWNER p = &x;"
                   "  int *OWNER q = p + 1;"
                   "  (void)q;"
                   "}",
                   "err_role_conversion");
}

TEST(FlowInstance, PointerFromEarlierIterationIsRejected) {
    expectRejected("void f(int n) {"
                   "  int *BORROW p = 0;"
                   "  for (int i = 0; i < n; i++) {"
                   "    int x = 0;"
                   "    if (i > 0) { int v = *p; (void)v; }"
                   "    p = &x;"
                   "  }"
                   "}",
                   "err_uaf");
}

TEST(FlowInstance, PointerToLoopLocalAfterLoopIsRejected) {
    expectRejected("void f(int n) {"
                   "  int *BORROW p = 0;"
                   "  for (int i = 0; i < n; i++) { int x = 0; p = &x; }"
                   "  int c = (p == 0);"
                   "  (void)c;"
                   "}",
                   "err_uaf");
}

TEST(FlowInstance, SameIterationBorrowIsAccepted) {
    expectSafe("void f(int n) {"
               "  for (int i = 0; i < n; i++) {"
               "    int x = 0;"
               "    int *BORROW q = &x;"
               "    int v = *q;"
               "    (void)v;"
               "  }"
               "}");
}

TEST(FlowInstance, ReassignedSlotIsNotStale) {
    expectSafe("void f(int n) {"
               "  int *BORROW p = 0;"
               "  for (int i = 0; i < n; i++) {"
               "    int x = 0;"
               "    p = &x;"
               "    int v = *p;"
               "    (void)v;"
               "  }"
               "}");
}

TEST(FlowLoanIndex, DynamicIndexOverlapsConstantLoan) {
    expectRejected("void f(int i) {"
                   "  int a[4] = {0};"
                   "  int *BORROW p = &a[1];"
                   "  a[i] = 1;"
                   "  int v = *p;"
                   "  (void)v;"
                   "}",
                   "err_mutated_borrow");
}

TEST(FlowLoanIndex, DistinctConstantIndexesAreDisjoint) {
    expectSafe("void f(void) {"
               "  int a[4] = {0};"
               "  int *BORROW p = &a[1];"
               "  a[2] = 1;"
               "  int v = *p;"
               "  (void)v;"
               "}");
}

TEST(FlowRestore, MutableBorrowFieldMustBeRestoredAtExit) {
    expectRejected("struct S { int *OWNER p; };"
                   "int *OWNER take(struct S *MUT_BORROW s) { return s->p; }",
                   "err_borrow_moved");
}

TEST(FlowRestore, RestoringMutableBorrowFieldIsAccepted) {
    expectSafe("struct S { int *OWNER p; };"
               "int *OWNER swap(struct S *MUT_BORROW s, int *OWNER n) {"
               "  int *OWNER old = s->p;"
               "  s->p = n;"
               "  return old;"
               "}");
}

TEST(FlowAssume, AssumeInitSuppliesValidState) {
    expectSafe("void f(void) {"
               "  int *BORROW p ASSUME_INIT;"
               "  int v = *p;"
               "  (void)v;"
               "}");
}

TEST(FlowCompound, EscapingCompoundLiteralIsRejected) {
    expectRejected("int *BORROW f(void) { return (int[]){1, 2, 3}; }",
                   "err_dangling_ret");
}

TEST(FlowCompound, CompoundLiteralStoredInSlotIsRejected) {
    expectRejected("int f(int c) {"
                   "  int *BORROW p = 0;"
                   "  if (c) p = (int[]){1, 2};"
                   "  return *p;"
                   "}",
                   "err_uaf");
}

TEST(FlowCompound, ImmediateCompoundLiteralReadIsAccepted) {
    expectSafe("int f(void) { int x = ((int[]){7})[0]; return x; }");
}

TEST(FlowCompound, FileScopeCompoundLiteralIsAccepted) {
    expectSafe("int *BORROW p = (int[]){2, 4};"
               "void f(void) { int v = p[0]; (void)v; }");
}

TEST(FlowNoreturn, NoreturnFallthroughIsRejected) {
    expectRejected("[[noreturn]] void die(void) { }", "err_noreturn");
}

TEST(FlowNoreturn, NoreturnReturnIsRejected) {
    expectRejected("[[noreturn]] void die(void) { return; }", "err_noreturn");
}

TEST(FlowNoreturn, NoreturnInfiniteLoopIsAccepted) {
    expectSafe("[[noreturn]] void die(void) { for (;;) { } }");
}

TEST(FlowNoreturn, NoreturnCallIsAccepted) {
    expectSafe("void abort(void) __attribute__((noreturn));"
               "[[noreturn]] void die(void) { abort(); }");
}

TEST(FlowRoleConversion, CastSharedToOwnerIsRejected) {
    expectRejected("void take(int *OWNER p);"
                   "void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW b = &x;"
                   "  take((int *OWNER)b);"
                   "}",
                   "err_role_conversion");
}

TEST(FlowRoleConversion, CastSharedToMutableIsRejected) {
    expectRejected("void f(void) {"
                   "  int x = 0;"
                   "  int *BORROW b = &x;"
                   "  int *MUT_BORROW m = (int *MUT_BORROW)b;"
                   "  (void)m;"
                   "}",
                   "err_role_conversion");
}

TEST(FlowRoleConversion, CastOwnerToBorrowIsAccepted) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "DESTROY void release(void *OWNER p);"
               "void f(void) {"
               "  int *OWNER o = alloc(4);"
               "  int *BORROW b = (int *BORROW)o;"
               "  int v = *b;"
               "  (void)v;"
               "  release(o);"
               "}");
}

TEST(FlowReturn, PointerFunctionFallingOffIsRejected) {
    expectRejected("int g; int *BORROW mk(int c) { if (c) return &g; }",
                   "err_fallthrough");
}

TEST(FlowReturn, CompletePointerReturnIsAccepted) {
    expectSafe("int g;"
               "int *BORROW mk(int c) { return c ? &g : &g; }");
}

TEST(FlowReturn, VoidFunctionFallingOffIsAccepted) {
    expectSafe("void f(int c) { if (c) return; }");
}

TEST(FlowTemporary, ArrayMemberDecayIsRejected) {
    expectRejected("struct S { int a[2]; };"
                   "struct S mk(void);"
                   "int f(void) { int *BORROW p = mk().a; return *p; }",
                   "err_uaf");
}

TEST(FlowCast, UnrelatedPointerCastIsRejected) {
    expectRejected("struct A { int *BORROW p; };"
                   "struct C { int *BORROW q; };"
                   "void f(struct A *MUT_BORROW a) {"
                   "  struct C *MUT_BORROW c = (struct C *)a;"
                   "  (void)c;"
                   "}",
                   "err_cast");
}

TEST(FlowCast, VoidPointerCastIsAccepted) {
    expectSafe("struct A { int *BORROW p; };"
               "void f(struct A *MUT_BORROW a) {"
               "  void *BORROW v = (void *)a;"
               "  (void)v;"
               "}");
}

TEST(FlowCast, VoidRoundTripIsAccepted) {
    expectSafe("void f(void) {"
               "  int x = 0;"
               "  int *BORROW b = &x;"
               "  void *BORROW v = (void *)b;"
               "  int *BORROW c = (int *)v;"
               "  (void)c;"
               "}");
}

TEST(FlowPlace, ConstantIndexMoveMarksDynamicSibling) {
    expectRejected("void f(int i) {"
                   "  int x = 0;"
                   "  int *OWNER a[4];"
                   "  a[0] = &x;"
                   "  int *OWNER q = a[0];"
                   "  int *BORROW r = a[i];"
                   "  (void)q;"
                   "  (void)r;"
                   "}",
                   "err_use_after_move");
}

TEST(FlowDecl, InternalTentativeIncompleteArrayIsRejected) {
    expectRejected("static int a[];"
                   "void f(void) { (void)a; }",
                   "err_extract");
}

TEST(FlowNestedRole, WriteThroughInnerMutableUnderSharedIsRejected) {
    expectRejected("void a(int *MUT_BORROW *BORROW p) { **p = 1; }",
                   "err_mutated_borrow");
}

TEST(FlowNestedRole, MoveInnerOwnerUnderSharedIsRejected) {
    expectRejected("void b(int *OWNER *BORROW p) {"
                   "  int *OWNER q = *p;"
                   "  (void)q;"
                   "}",
                   "err_mut_conflict");
}

TEST(FlowNestedRole, WriteThroughMutableBorrowOfMutableBorrowIsAccepted) {
    expectSafe("void c(int *MUT_BORROW *MUT_BORROW p) { **p = 1; }");
}

TEST(FlowRedecl, ParameterRoleMismatchIsRejected) {
    expectRejected("void take(int *BORROW p);"
                   "void take(int *OWNER p) { (void)p; }",
                   "err_contract_mismatch");
}

TEST(FlowRedecl, MatchingParameterRolesAreAccepted) {
    expectSafe("void take(int *BORROW p);"
               "void take(int *BORROW p) { (void)p; }");
}

TEST(FlowMain, OwnerArgvIsRejected) {
    expectRejected("int main(int argc, char **OWNER argv) {"
                   "  (void)argc; (void)argv; return 0;"
                   "}",
                   "err_main_param");
}

TEST(FlowMain, MutableBorrowArgvIsAccepted) {
    expectSafe("int main(int argc, char *MUT_BORROW *MUT_BORROW argv) {"
               "  (void)argc; (void)argv; return 0;"
               "}");
}

TEST(Catalog, Expr002SequencedOperatorsAreAccepted) {
    expectSafe("void free(void *OWNER p);"
               "void f(int *OWNER p) { if (p && *p) { } free(p); }"
               "void g(int c, int *OWNER p) {"
               "  c ? ((void)*p, free(p)) : free(p); }"
               "void h(int *OWNER p) { if (!p || *p) { } free(p); }");
}

TEST(Catalog, Expr003StoreAfterFreeInRightOperandIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void free(void *OWNER p);"
                   "void f(void) { int *OWNER o = alloc(4);"
                   "  int *MUT_BORROW p = o; *p = (free(o), 1); }",
                   "err_borrow_moved");
}

TEST(Catalog, Expr004UnevaluatedOperandsAreIgnored) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "void free(void *OWNER p);"
               "int f(int *OWNER p) { int n = sizeof *p; free(p); return n; }"
               "int g(int *OWNER p) {"
               "  int n = _Generic(0, int: 0, default: (free(p), 1));"
               "  free(p); return n; }");
}

TEST(Catalog, Expr005GenericSelectionTracksSelectedAssociation) {
    expectSafe("void *OWNER alloc(unsigned long n);"
               "void free(void *OWNER p);"
               "void f(void) { int *OWNER a = alloc(1);"
               "  int *OWNER b = alloc(1);"
               "  int *OWNER r = _Generic(0, int: a, default: b);"
               "  free(r); free(b); }");
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void free(void *OWNER p);"
                   "void g(void) { int *OWNER a = alloc(1);"
                   "  int *OWNER b = alloc(1);"
                   "  int *OWNER r = _Generic(0, int: a, default: b);"
                   "  free(r); free(a); free(b); }",
                   "err_double_handoff");
}

TEST(Catalog, Expr007ByteAccessToPointerObjectIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void free(void *OWNER p);"
                   "void f(void) { int *OWNER a = alloc(4);"
                   "  int *OWNER b = alloc(4);"
                   "  unsigned char *BORROW s = (unsigned char *)&a;"
                   "  unsigned char *MUT_BORROW d = (unsigned char *)&b;"
                   "  for (unsigned long i = 0; i < sizeof a; i++) d[i] = s[i];"
                   "  *(long *)&b = 0; free(a); free(b); }",
                   "err_cast");
}

TEST(Catalog, Expr008StructFromFirstMemberCastIsRejected) {
    expectRejected("struct S { int x; int y; };"
                   "void f(struct S *MUT_BORROW s) {"
                   "  int *MUT_BORROW a = &s->x;"
                   "  struct S *MUT_BORROW t = (struct S *)a;"
                   "  t->y = 1; s->y = 2; }",
                   "err_cast");
}

TEST(Catalog, Expr009ContainerOfIsRejected) {
    expectRejected("#include <stddef.h>\n"
                   "struct S { int a; int b; };"
                   "void f(void) { struct S s; int *MUT_BORROW pb = &s.b;"
                   "  struct S *MUT_BORROW whole ="
                   "    (struct S *)((char *)pb - offsetof(struct S, b));"
                   "  (void)whole; }",
                   "err_cast");
}

TEST(Catalog, Expr011NullPointerConstantsAreAccepted) {
    expectSafe("#include <stddef.h>\n"
               "int *BORROW ga = 0;"
               "int *BORROW gb = nullptr;"
               "void *OWNER gd = NULL;"
               "void f(void) { nullptr_t z = nullptr;"
               "  int *BORROW c = z; (void)c;"
               "  (void)ga; (void)gb; (void)gd; }");
}

TEST(Catalog, Expr014OverriddenInitializerIsRejected) {
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void free(void *OWNER p);"
                   "struct S { int *OWNER p; };"
                   "void f(void) { struct S s = { .p = alloc(4), .p = 0 };"
                   "  (void)s; free(s.p); }",
                   "err_extract");
}

TEST(Catalog, Expr016PointerSubtractionAndComparisonAreAccepted) {
    expectSafe("#include <stddef.h>\n"
               "void f(int *BORROW p, int *BORROW q) {"
               "  ptrdiff_t d = q - p; if (p < q) { } (void)d; }"
               "void h(void) { int arr[4]; int *BORROW p = &arr[0];"
               "  int *BORROW q = &arr[3]; ptrdiff_t d = q - p;"
               "  if (p < q) { } (void)d; }");
}

TEST(Catalog, Expr017StatementExpressionIsRejected) {
    expectRejected("int f(int *BORROW p) {"
                   "  int v = ({ int t = *p; t; }); return v; }",
                   "err_extract");
}

TEST(Catalog, Expr018CompoundAssignmentOnPointers) {
    expectSafe("void f(void) { int x = 0; int *BORROW p = &x;"
               "  p += 2; (void)p; }");
    expectRejected("void *OWNER alloc(unsigned long n);"
                   "void free(void *OWNER p);"
                   "void g(void) { int *OWNER p = alloc(8);"
                   "  p += 2; free(p); }",
                   "err_role_conversion");
}

TEST(Catalog, Expr023StructValueThroughLifetimeBoundCall) {
    GTEST_SKIP()
        << "aggregate parameter lifetime bounds and field mapping are not "
           "implemented";
    expectSafe("int gx;"
               "struct P { int *BORROW a; int *BORROW b; };"
               "struct P pass(struct P p LIFETIME_BOUND(return)) { return p; }"
               "void f(void) { struct P r;"
               "  { int x = 0; r = pass((struct P){ &gx, &x }); }"
               "  int v = *r.a; (void)v; }");
}

TEST(Catalog, Flow004GotoLoopEndsLifetime) {
    expectRejected("int f(int c) { int *BORROW p = 0;"
                   "L: { int x = 0; p = &x; }"
                   "  if (c) goto L;"
                   "  int *BORROW q = p; return *q; }",
                   "err_uaf");
    expectSafe("int g(int c) { int x = 0; int *BORROW p = &x;"
               "L: if (c) { c--; goto L; } return *p; }");
}

TEST(Catalog, Flow005ComputedGotoIsRejected) {
    expectRejected("void f(void) {"
                   "  void *BORROW t = &&L; goto *t; L: ; }",
                   "err_extract");
}

TEST(Catalog, Flow007SetjmpAndLongjmpAreRejected) {
    expectRejected("#include <setjmp.h>\n"
                   "void *OWNER alloc(unsigned long n);"
                   "void free(void *OWNER p);"
                   "jmp_buf jb;"
                   "void f(void) { int *OWNER p = alloc(4);"
                   "  if (setjmp(jb) == 0) { free(p); longjmp(jb, 1); }"
                   "  else { *p = 1; } }",
                   "err_extract");
    expectRejected("#include <setjmp.h>\n"
                   "void f(jmp_buf param) {"
                   "  if (setjmp(param) == 0) { longjmp(param, 1); } }",
                   "err_extract");
}

TEST(Catalog, Flow009NestedFunctionIsRejected) {
    expectRejected("void f(void) { int g(int x) { return x; } (void)g; }",
                   "err_extract");
}

TEST(Catalog, Flow010CleanupAttributeIsRejected) {
    expectRejected("void drop(int *BORROW *MUT_BORROW pp) { (void)pp; }"
                   "void f(void) {"
                   "  int *OWNER p __attribute__((cleanup(drop))) = 0;"
                   "  (void)p; }",
                   "err_extract");
}

TEST(Catalog, Flow011TwoPointsPerElement) {
    expectSafe("void g(int *BORROW *MUT_BORROW pp) { (*pp)++; }"
               "void h(void) { int x = 0; int *BORROW p = &x;"
               "  int *BORROW *MUT_BORROW pp = &p; g(pp); }");
    expectSafe("void *OWNER alloc(unsigned long n);"
               "void free(void *OWNER p);"
               "void f(void) { int *OWNER p = alloc(4), *OWNER q = p;"
               "  free(q); }");
}

TEST(SubsetFlow, MutationAfterLastUseIsAccepted) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  int *MUT_BORROW m = &x;"
                     "  *m = 1;"
                     "  x = 2;"
                     "}");
}

TEST(SubsetFlow, MutationWithLaterUseIsRejected) {
    expectRejectedSubset("void f(void) {"
                         "  int x = 0;"
                         "  int *MUT_BORROW m = &x;"
                         "  *m = 1;"
                         "  x = 2;"
                         "  int v = *m;"
                         "  (void)v;"
                         "}",
                         "err_mut_conflict");
}

TEST(SubsetFlow, ReadThenMutationIsAccepted) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  int *BORROW b = &x;"
                     "  int v = *b;"
                     "  x = 1;"
                     "  (void)v;"
                     "}");
}

TEST(SubsetFlow, MutationUnderSharedBorrowIsRejected) {
    expectRejectedSubset("void f(void) {"
                         "  int x = 0;"
                         "  int *BORROW b = &x;"
                         "  x = 1;"
                         "  (void)b;"
                         "}",
                         "err_mutated_borrow");
}

TEST(SubsetFlow, MutableBorrowConflictsWithSharedBorrow) {
    expectRejectedSubset("void f(void) {"
                         "  int x = 0;"
                         "  int *BORROW b = &x;"
                         "  int *MUT_BORROW m = &x;"
                         "  (void)b;"
                         "  (void)m;"
                         "}",
                         "err_mut_conflict");
}

TEST(SubsetFlow, SharedBorrowConflictsWithMutableBorrow) {
    expectRejectedSubset("void f(void) {"
                         "  int x = 0;"
                         "  int *MUT_BORROW m = &x;"
                         "  int *BORROW b = &x;"
                         "  (void)b;"
                         "  (void)m;"
                         "}",
                         "err_mut_conflict");
}

TEST(SubsetFlow, MoveOfBorrowedOwnerIsRejected) {
    expectRejectedSubset("void f(void) {"
                         "  int x = 0;"
                         "  int *OWNER p = &x;"
                         "  int *BORROW b = p;"
                         "  int *OWNER q = p;"
                         "  (void)b;"
                         "  (void)q;"
                         "}",
                         "err_borrow_moved");
}

TEST(SubsetFlow, TwoSharedBorrowsAreAccepted) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  int *BORROW b = &x;"
                     "  int *BORROW c = &x;"
                     "  (void)b;"
                     "  (void)c;"
                     "}");
}

TEST(SubsetFlow, ReplacingBorrowEndsLoan) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  int *BORROW b = &x;"
                     "  b = 0;"
                     "  x = 1;"
                     "  (void)b;"
                     "}");
}

TEST(SubsetFlow, MutationBeforeBorrowIsAccepted) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  x = 1;"
                     "  int *BORROW b = &x;"
                     "  (void)b;"
                     "}");
}

TEST(SubsetFlow, OwnerMoveAfterLastBorrowUseIsAccepted) {
    expectSafeSubset("void *OWNER alloc(unsigned long n);"
                     "DESTROY void release(void *OWNER p);"
                     "void f(void) {"
                     "  void *OWNER p = alloc(1);"
                     "  void *BORROW b = p;"
                     "  (void)b;"
                     "  void *OWNER q = p;"
                     "  release(q);"
                     "}");
}

TEST(SubsetFlow, UnionViewsOverlapForMutation) {
    expectRejectedSubset("union U { int a; int b; };"
                         "void f(void) {"
                         "  union U u;"
                         "  int *BORROW p = &u.a;"
                         "  u.b = 1;"
                         "  int v = *p;"
                         "  (void)v;"
                         "}",
                         "err_mutated_borrow");
}

TEST(SubsetFlow, ShortBorrowThroughLongMutableBorrowIsRejected) {
    expectRejectedSubset("int g;"
                         "void f(void) {"
                         "  int *BORROW keep = &g;"
                         "  int *BORROW *MUT_BORROW dst = &keep;"
                         "  { int x = 0; *dst = &x; }"
                         "  int v = *keep;"
                         "  (void)v;"
                         "}",
                         "err_uaf");
}

TEST(SubsetFlow, NestedSharedCopyIsAccepted) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  int *BORROW b = &x;"
                     "  int *BORROW *BORROW p = &b;"
                     "  int *BORROW *BORROW q = p;"
                     "  int v = **q;"
                     "  (void)v;"
                     "}");
}

TEST(SubsetFlow, NestedSharedBorrowReadIsAccepted) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  int *BORROW b = &x;"
                     "  int *BORROW *MUT_BORROW p = &b;"
                     "  int v = **p;"
                     "  (void)v;"
                     "}");
}

TEST(SubsetFlow, NestedMutableBorrowReadIsAccepted) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  int *MUT_BORROW m = &x;"
                     "  int *MUT_BORROW *BORROW p = &m;"
                     "  int v = **p;"
                     "  (void)v;"
                     "}");
}

TEST(SubsetFlow, NestedRoleWriteThroughInnerMutableUnderSharedIsRejected) {
    expectRejectedSubset("void a(int *MUT_BORROW *BORROW p) { **p = 1; }",
                         "err_mutated_borrow");
}

TEST(SubsetFlow, NestedRoleMoveInnerOwnerUnderSharedIsRejected) {
    expectRejectedSubset("void b(int *OWNER *BORROW p) {"
                         "  int *OWNER q = *p;"
                         "  (void)q;"
                         "}",
                         "err_mut_conflict");
}

TEST(SubsetFlow, NestedRoleWriteThroughMutableBorrowOfMutableBorrowIsAccepted) {
    expectSafeSubset("void c(int *MUT_BORROW *MUT_BORROW p) { **p = 1; }");
}

TEST(SubsetFlow, RoleConversionMutableToBorrowIsAccepted) {
    expectSafeSubset("void f(void) {"
                     "  int x = 0;"
                     "  int *MUT_BORROW m = &x;"
                     "  int *BORROW b = m;"
                     "  int v = *b;"
                     "  (void)v;"
                     "}");
}

TEST(SubsetFlow, RoleConversionSharedToMutableIsRejected) {
    expectRejectedSubset("void f(void) {"
                         "  int x = 0;"
                         "  int *BORROW b = &x;"
                         "  int *MUT_BORROW m = b;"
                         "  int v = *m;"
                         "  (void)v;"
                         "}",
                         "err_role_conversion");
}

TEST(SubsetFlow, RoleConversionSharedToOwnerIsRejected) {
    expectRejectedSubset("void f(void) {"
                         "  int x = 0;"
                         "  int *BORROW b = &x;"
                         "  int *OWNER p = b;"
                         "  (void)p;"
                         "}",
                         "err_role_conversion");
}

TEST(SubsetFlow, RoleConversionCastOwnerToBorrowIsAccepted) {
    expectSafeSubset("void *OWNER alloc(unsigned long n);"
                     "DESTROY void release(void *OWNER p);"
                     "void f(void) {"
                     " int *OWNER o = alloc(4);"
                     " int *BORROW b = (int *BORROW)o;"
                     " int v = *b;"
                     " (void)v;"
                     " release(o);"
                     "}");
}

TEST(SubsetFlow, OwnerParameterRejectsBorrow) {
    expectRejectedSubset("void take(int *OWNER p);"
                         "void f(int *BORROW q) { take(q); }",
                         "err_role_conversion");
}

TEST(SubsetFlow, WeakerMutableToSharedArgumentIsAccepted) {
    expectSafeSubset("void take(int *BORROW p);"
                     "void f(int *MUT_BORROW q) { take(q); }");
}

TEST(SubsetFlow, RetainedBorrowMustOutliveCaller) {
    expectRejectedSubset(
        "void keep(int *BORROW p) RETAIN(p);"
        "void f(void) { for (int i = 0; i < 1; i++)"
        " { int x = 0; keep(&x); } }",
        "err_retain_short");
}

TEST(SubsetFlow, RetainedSharedBorrowBlocksLaterWrite) {
    expectRejectedSubset("void keep(int *BORROW p) RETAIN(p);"
                         "void f(void) { int x = 0; keep(&x); x = 1; }",
                         "err_mutated_borrow");
}

TEST(SubsetFlow, RetainedMutableBorrowBlocksLaterWrite) {
    expectRejectedSubset("void keep(int *MUT_BORROW p) RETAIN(p);"
                         "void f(void) { int x = 0; keep(&x); x = 1; }",
                         "err_mut_conflict");
}

TEST(SubsetFlow, RetainedMutableBorrowBlocksLaterRead) {
    expectRejectedSubset("void keep(int *MUT_BORROW p) RETAIN(p);"
                         "void f(void) { int x = 0; keep(&x);"
                         " int v = x; (void)v; }",
                         "err_mut_conflict");
}

TEST(SubsetFlow, NonEscapingMutableReborrowKeepsParent) {
    expectSafeSubset("void use(int *MUT_BORROW p);"
                     "void f(void) { int x = 0; int *MUT_BORROW a = &x;"
                     " use(a); *a = 1; }");
}

TEST(SubsetFlow, EscapingMutableReborrowMovesParent) {
    expectRejectedSubset(
        "int *MUT_BORROW reborrow(int *MUT_BORROW p"
        " LIFETIME_BOUND(return));"
        "void f(void) { int x = 0; int *MUT_BORROW a = &x;"
        " int *MUT_BORROW r = reborrow(a); *a = 1; (void)r; }",
        "err_use_after_move");
}

TEST(SubsetFlow, OutTargetUseWithinLifetimeIsAccepted) {
    expectSafeSubset(
        "void keep(int *BORROW p LIFETIME_BOUND(out),"
        " int *BORROW *MUT_BORROW out);"
        "void f(void) { int x = 0; int *BORROW r = 0;"
        " keep(&x, &r); int v = *r; (void)v; }");
}

TEST(SubsetFlow, OutTargetEscapeIsRejected) {
    expectRejectedSubset(
        "void keep(int *BORROW p LIFETIME_BOUND(out),"
        " int *BORROW *MUT_BORROW out);"
        "void f(void) { int *BORROW r = 0;"
        " { int x = 0; keep(&x, &r); } int v = *r; (void)v; }",
        "err_uaf");
}

TEST(SubsetFlow, ResultUseWithinLifetimeIsAccepted) {
    expectSafeSubset(
        "int *BORROW get(int *BORROW p LIFETIME_BOUND(return));"
        "void f(void) { int x = 0; int *BORROW r = get(&x);"
        " int v = *r; (void)v; }");
}

TEST(SubsetFlow, ResultEscapeIsRejected) {
    expectRejectedSubset(
        "int *BORROW get(int *BORROW p LIFETIME_BOUND(return));"
        "void f(void) { int *BORROW r = 0;"
        " { int x = 0; r = get(&x); } int v = *r; (void)v; }",
        "err_uaf");
}

TEST(SubsetFlow, BorrowedResultNeedsSource) {
    expectRejectedSubset(
        "int *BORROW pick2(int *BORROW a);"
        "void f(void) { int x = 0; int *BORROW r = pick2(&x); (void)r; }",
        "err_unbound_ptr");
    expectSafeSubset(
        "int *BORROW pick2(int *BORROW a LIFETIME_BOUND(return));"
        "void f(void) { int x = 0; int *BORROW r = pick2(&x); (void)r; }");
    expectSafeSubset("int g;"
                     "GLOBALS(returns(g)) int *BORROW cur(void);"
                     "void f(void) { int *BORROW r = cur(); (void)r; }");
}

TEST(SubsetFlow, MutualBoundsConflictAtUse) {
    expectRejectedSubset(
        "struct N { struct N *MUT_BORROW peer; };"
        "void link(struct N *MUT_BORROW a LIFETIME_BOUND(b),"
        " struct N *MUT_BORROW b LIFETIME_BOUND(a));"
        "void f(void) { struct N p = {0}, q = {0};"
        " link(&p, &q); p.peer = 0; }",
        "err_mut_conflict");
}

TEST(SubsetFlow, InferredMutualBoundsConflictAtUse) {
    expectRejectedSubset(
        "struct N { struct N *MUT_BORROW peer; };"
        "void link(struct N *MUT_BORROW a, struct N *MUT_BORROW b) {"
        " a->peer = b; b->peer = a; }"
        "void f(void) { struct N p = {0}, q = {0};"
        " link(&p, &q); p.peer = 0; }",
        "err_mut_conflict");
}

TEST(SubsetFlow, OneWayBoundIsAccepted) {
    expectSafeSubset(
        "struct N { struct N *MUT_BORROW peer; };"
        "void push(struct N *MUT_BORROW v,"
        " struct N *MUT_BORROW item LIFETIME_BOUND(v));"
        "void set(int *MUT_BORROW a,"
        " int *MUT_BORROW b LIFETIME_BOUND(a),"
        " int *MUT_BORROW c LIFETIME_BOUND(a));");
}

TEST(SubsetFlow, DeclaredCycleWithoutCallIsAccepted) {
    expectSafeSubset(
        "struct N { struct N *MUT_BORROW peer; };"
        "void link(struct N *MUT_BORROW a LIFETIME_BOUND(b),"
        " struct N *MUT_BORROW b LIFETIME_BOUND(c),"
        " struct N *MUT_BORROW c LIFETIME_BOUND(a));");
}

TEST(SubsetFlow, LoopCallLeavesDanglingLoan) {
    expectRejectedSubset(
        "struct Vec { int *BORROW items[4]; int n; };"
        "void push(struct Vec *MUT_BORROW v,"
        " int *BORROW item LIFETIME_BOUND(v));"
        "void f(struct Vec *MUT_BORROW v, int n) {"
        " for (int i = 0; i < n; i++) { int x = i; push(v, &x); }"
        " int y = *v->items[0]; (void)y; }",
        "err_dangling_borrow");
}

TEST(SubsetFlow, ClearedLoanBeforeReturnIsAccepted) {
    expectSafeSubset(
        "struct Vec { int *BORROW items[4]; int n; };"
        "void push(struct Vec *MUT_BORROW v,"
        " int *BORROW item LIFETIME_BOUND(v));"
        "void f(struct Vec *MUT_BORROW v) { int x = 0;"
        " push(v, &x); int y = *v->items[0]; (void)y; v = 0; }");
    expectSafeSubset(
        "struct Vec { int *BORROW items[4]; int n; };"
        "void push(struct Vec *MUT_BORROW v,"
        " int *BORROW item LIFETIME_BOUND(v));"
        "void f(void) { struct Vec w = {0}; int x = 0;"
        " push(&w, &x); }");
}

TEST(SubsetFlow, GlobalLifetimeBoundAcceptsGlobalSource) {
    expectSafeSubset(
        "int *BORROW g_last;"
        "void cache(int *BORROW p LIFETIME_BOUND(g_last))"
        " { g_last = p; }"
        "int s;"
        "void ok(void) { cache(&s); }");
}

TEST(SubsetFlow, GlobalLifetimeBoundClearedBeforeUse) {
    expectSafeSubset(
        "int *BORROW g_last;"
        "void cache(int *BORROW p LIFETIME_BOUND(g_last))"
        " { g_last = p; }"
        "void reset(void) { int x = 0; cache(&x); g_last = 0; }");
}

TEST(SubsetFlow, GlobalLifetimeBoundLocalSourceEscapes) {
    expectRejectedSubset(
        "int *BORROW g_last;"
        "void cache(int *BORROW p LIFETIME_BOUND(g_last))"
        " { g_last = p; }"
        "void bad(void) { int x = 0; cache(&x); }",
        "err_dangling_borrow");
}

TEST(SubsetFlow, AggregateOwnerFieldCopyMovesSource) {
    expectRejectedSubset(
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "struct S { int *OWNER p; int *BORROW q; int n; };"
        "void f(void) { int y = 0;"
        " struct S a = { alloc(1), &y, 0 };"
        " struct S b = a; int *BORROW r = a.p;"
        " (void)b; (void)r; release(b.p); }",
        "err_use_after_move");
}

TEST(SubsetFlow, AggregateNonOwnerFieldCopyKeepsSourceReadable) {
    expectSafeSubset(
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "struct S { int *OWNER p; int *BORROW q; int n; };"
        "void f(void) { int y = 0;"
        " struct S a = { alloc(1), &y, 1 };"
        " struct S b = a; int k = a.n; int *BORROW r = a.q;"
        " (void)k; (void)r; release(b.p); }");
}

TEST(SubsetFlow, AggregateFieldCopyCarriesOnlyField) {
    expectSafeSubset(
        "struct In { int *BORROW r; };"
        "struct S { int *BORROW q; struct In in; };"
        "void f(struct S *MUT_BORROW s, struct S *MUT_BORROW t) {"
        " int *BORROW x = s->q; t->in = s->in; (void)x; }");
}

TEST(SubsetFlow, AggregateMixedRoleCopyMovesMutableBorrow) {
    expectSafeSubset(
        "struct M { int *BORROW q; int *MUT_BORROW m; };"
        "void f(void) { int x = 0; int y = 0;"
        " struct M a = { &x, &y }; struct M b = a;"
        " *b.m = 1; int *BORROW r = a.q; (void)b; (void)r; }");
}

TEST(SubsetFlow, AggregateSelfAssignmentIsAccepted) {
    expectSafeSubset("struct S { int *BORROW p; };"
                     "void f(void) { int x = 0; struct S s = { &x };"
                     " s = s; int *BORROW q = s.p; (void)q; }");
}

TEST(SubsetFlow, AggregateStoreAfterCopyReplacesLoan) {
    expectSafeSubset(
        "struct P { int *BORROW a; int *BORROW b; };"
        "int g;"
        "void f(void) { struct P s;"
        " { int x = 0; struct P t = { &x, &g }; s = t;"
        " s.a = &g; } int v = *s.a; (void)v; }");
}

TEST(SubsetFlow, DynamicLoanStaticWriteIsRejected) {
    expectRejectedSubset(
        "void f(int i) { int a[4] = {0};"
        " int *BORROW p = &a[i]; a[1] = 1;"
        " int v = *p; (void)v; }",
        "err_mutated_borrow");
}

TEST(SubsetFlow, StaticLoanDynamicWriteIsRejected) {
    expectRejectedSubset(
        "void f(int i) { int a[4] = {0};"
        " int *BORROW p = &a[1]; a[i] = 1;"
        " int v = *p; (void)v; }",
        "err_mutated_borrow");
}

TEST(SubsetFlow, DistinctConstantIndexesAreDisjoint) {
    expectSafeSubset("void f(void) { int a[4] = {0};"
                     " int *BORROW p = &a[1]; a[2] = 1;"
                     " int v = *p; (void)v; }");
}

TEST(SubsetFlow, MutableBorrowFieldMustBeRestoredAtExit) {
    expectRejectedSubset(
        "struct S { int *OWNER p; };"
        "int *OWNER take(struct S *MUT_BORROW s) { return s->p; }",
        "err_borrow_moved");
}

TEST(SubsetFlow, RestoringMutableBorrowFieldIsAccepted) {
    expectSafeSubset(
        "struct S { int *OWNER p; };"
        "int *OWNER swap(struct S *MUT_BORROW s, int *OWNER n) {"
        " int *OWNER old = s->p; s->p = n; return old; }");
}

TEST(SubsetFlow, LifetimeEndInvalidatesLiveBorrow) {
    expectRejectedSubset(
        "void f(void) { int *BORROW b = 0;"
        " { int x = 0; b = &x; } int v = *b; (void)v; }",
        "err_dangling_borrow");
}

TEST(SubsetFlow, MutableLifetimeEndInvalidatesLiveBorrow) {
    expectRejectedSubset(
        "void f(void) { int *MUT_BORROW b = 0;"
        " { int x = 0; b = &x; } *b = 1; }",
        "err_dangling_borrow");
}

TEST(SubsetFlow, DropInvalidatesLiveSharedBorrow) {
    expectRejectedSubset(
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "void f(void) { int *OWNER o = alloc(4);"
        " int *BORROW b = o; release(o); int v = *b; (void)v; }",
        "err_freed_borrow");
}

TEST(SubsetFlow, DropInvalidatesLiveMutableBorrow) {
    expectRejectedSubset(
        "void *OWNER alloc(unsigned long n);"
        "DESTROY void release(void *OWNER p);"
        "void f(void) { int *OWNER o = alloc(4);"
        " int *MUT_BORROW b = (int *MUT_BORROW)o;"
        " release(o); *b = 1; }",
        "err_freed_borrow");
}

TEST(SubsetFlow, ZeroFillOwnerInvalidatesBorrow) {
    expectRejectedSubsetSystem(
        "#include <string.h>\n"
        "void *OWNER alloc(unsigned long n);"
        "struct S { int *OWNER p; };"
        "void f(void) { int *OWNER o = alloc(4);"
        " int *BORROW b = o; struct S s = {o};"
        " memset(&s, 0, sizeof s); int v = *b; (void)v; }",
        "err_freed_borrow");
}

TEST(SubsetFlow, ZeroFillBorrowFieldDoesNotConflict) {
    expectSafeSubsetSystem(
        "#include <string.h>\n"
        "struct S { int *BORROW p; };"
        "void f(void) { int x = 0; struct S s = { &x };"
        " memset(&s, 0, sizeof s); x = 1; }");
}

TEST(SubsetFlow, ByteCopyPointerFreeIsAccepted) {
    expectSafeSubsetSystem(
        "#include <string.h>\n"
        "void f(void) { char a[8]; char b[8];"
        " memcpy(a, b, sizeof a); }");
}

TEST(SubsetFlow, ByteCopyPointerBearingIsRejected) {
    expectRejectedSubsetSystem(
        "#include <string.h>\n"
        "struct S { int *BORROW p; };"
        "void f(void) { struct S a; struct S b;"
        " memcpy(&a, &b, sizeof a); }",
        "err_byte_copy");
}

TEST(SubsetFlow, ByteCopyMismatchedElementTypeIsRejected) {
    expectRejectedSubsetSystem(
        "#include <string.h>\n"
        "void f(void) { int a[4]; float b[4];"
        " memcpy(a, b, sizeof a); }",
        "err_byte_copy");
}
