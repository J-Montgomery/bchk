#include <gtest/gtest.h>

#include "test_utils.hpp"

using namespace test;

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
                   "err_mut_conflict");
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
                   "err_unsupported");
}

TEST(FlowCompound, CompoundLiteralStoredInSlotIsRejected) {
    expectRejected("int f(int c) {"
                   "  int *BORROW p = 0;"
                   "  if (c) p = (int[]){1, 2};"
                   "  return *p;"
                   "}",
                   "err_unsupported");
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
                   "err_extract");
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
