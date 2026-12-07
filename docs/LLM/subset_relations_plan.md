# Subset-based NLL plan

Status: draft

## Purpose

Replace the previous demand-based loan liveness model with the alias/subset
formulation from "An alias-based formulation of the borrow checker".

The previous model computed loan liveness directly:

```text
shared_loan / mutable_loan
  -> demand_shared / demand_mutable
  -> loan_live_shared / loan_live_mutable
  -> conflict rules
```

The new model computes subset relations between regions and propagates loans
through them:

```text
borrow_region + base_subset + region_live_at + invalidates
  -> subset
  -> region_requires
  -> loan_live_at
  -> error
```

## Non-goals

- No whole-program transitive closure.
- No function-wide transitive closure.
- No change to the owner, move, initialization, or drop analyses.
- No concurrency support.
- No spatial memory safety.

## Closure scope

`subset(R1, R2, P)` is indexed by program point. The closure is point-local
inside a function.

- Cross-function TC is not needed. Summaries instantiate region contracts at
  call sites.
- One TC per function is wrong. Subset edges are introduced at different
  points and die when regions die.
- TC per program point is needed. Subset edges compose, and the liveness
  filter checks only the two endpoints.

Example:

```text
At P:  R1 subset R2, R2 subset R3
At Q:  live(R1), live(R3), not live(R2)
```

Without TC at `P`, both edges fail the liveness filter at `Q`, so
`R1 subset R3` is lost. With TC at `P`, `R1 subset R3` survives because only
`R1` and `R3` must be live at `Q`.

The closure must happen before the endpoint liveness filter.

## Terminology

| Word | Meaning |
| --- | --- |
| place | A named storage location |
| region | A set of loans; a region variable represents that set |
| loan | One borrow expression, for example `&x` or `&mut x` |
| value region | The region of a pointer value |
| slot region | The region of a pointer storage location |

Use separate symbol prefixes: `place:`, `region:`, `loan:`. Do not overload
`origin`. Today `origin` is a place, not a region.

## Region model

Use one region per pointer value and one per pointer slot, per pointer level.

- `value_region(Value, Level, Region)` for pointer values.
- `slot_region(Slot, Level, Region)` for pointer slots.
- `base_subset(ValueRegion, SlotRegion, Point)` on assignment.
- `region_live_at(SlotRegion, Point)` from slot liveness.
- `region_live_at(ValueRegion, Point)` at the value's point.

The value region is the region of the reference value. The slot region is the
region of the storage. An assignment constrains the value region to be a subset
of the slot region. This separation is required for covariance.

## Variance

| Role | Variance |
| --- | --- |
| `BORROW` | Covariant: one subset direction |
| `MUT_BORROW` | Reference region covariant; pointee regions invariant: both directions |
| `OWNER` | No borrow region; borrowing it creates a loan |

`MUT_BORROW` invariance is a soundness requirement. Missing the reverse subset
edge allows a short-lived borrow to be stored through a long-lived mutable
borrow.

## Kills

Start without a `killed` relation. Value regions make old values dead after an
overwrite. Add `killed` only if a test shows that a slot region must be reused.

If `killed` is needed:

- `killed(Loan, Point)` is an input fact.
- It stops `region_requires` propagation across the edge.
- It must not remove a loan that is still reachable through another live
  region.

## Schema additions

Add these relations to `src/schema.hpp`:

| Relation | Arity | Kind | Meaning |
| --- | ---: | --- | --- |
| `value_region` | 3 | input | Region of a pointer value at a pointer level |
| `slot_region` | 3 | input | Region of a pointer slot at a pointer level |
| `base_subset` | 3 | input/derived | `R1 subset R2` required at `P` |
| `borrow_region` | 3 | input/derived | Loan `L` is created in region `R` at `P` |
| `region_live_at` | 2 | input/derived | Region `R` is live at `P` |
| `invalidates` | 2 | input/derived | Access at `P` invalidates loan `L` |
| `loan_place` | 2 | derived | Loan `L` is on place `Place` |
| `loan_kind` | 2 | derived | `shared` or `mutable` |
| `loan_name` | 2 | derived | Diagnostic name for `L` |
| `subset` | 3 | derived | Point-local transitive subset |
| `region_requires` | 3 | derived | Region `R` requires loan `L` at `P` |
| `loan_live_at` | 2 | derived | Loan `L` is live at `P` |
| `borrow_source` | 1 | derived | Value can create a new loan |
| `loan_slot` | 2 | derived | Slot that carries a loan |
| `slot_backed_region` | 1 | derived | Region belongs to a pointer slot |
| `region_invariant` | 1 | derived | Pointee region behind a `MUT_BORROW` |
| `retained_region` | 1 | derived | Region kept live after a call |
| `retained_at` | 2 | derived | Seed point for retained region liveness |
| `retained_loan` | 1 | derived | Loan carried by a retained region |

`region_requires` is named this way because `requires` is a C++20 keyword.

The new relations fit the existing `max_arity = 4` limit.

## Core rules

```cpp
DL_RULE(db.query, (R1, R2, P),
        db.subset(R1, R2, P) <= db.base_subset(R1, R2, P));
DL_RULE(db.query, (R1, R2, R3, P),
        db.subset(R1, R3, P) <= db.subset(R1, R2, P),
        db.subset(R2, R3, P));
DL_RULE(db.query, (R1, R2, P, Q),
        db.subset(R1, R2, Q) <= db.subset(R1, R2, P),
        db.flow_edge(P, Q),
        db.region_live_at(R1, Q),
        db.region_live_at(R2, Q));

DL_RULE(db.query, (R, L, P),
        db.region_requires(R, L, P) <= db.borrow_region(R, L, P));
DL_RULE(db.query, (R1, R2, L, P),
        db.region_requires(R2, L, P) <= db.region_requires(R1, L, P),
        db.subset(R1, R2, P));
DL_RULE(db.query, (R, L, P, Q),
        db.region_requires(R, L, Q) <= db.region_requires(R, L, P),
        !db.killed(L, P),
        db.flow_edge(P, Q),
        db.region_live_at(R, Q));

DL_RULE(db.query, (L, P, R),
        db.loan_live_at(L, P) <= db.region_live_at(R, P),
        db.region_requires(R, L, P));
```

Route `invalidates` and `loan_live_at` into the existing error relations:

```text
err_mut_conflict(P, Name)    <- invalidates(P, L), loan_live_at(L, P), loan_name(L, Name)
err_mutated_borrow(P, Name)  <- invalidates(P, L), loan_live_at(L, P), loan_name(L, Name)
err_borrow_moved(P, Name)    <- invalidates(P, L), loan_live_at(L, P), loan_name(L, Name)
err_freed_borrow(P, Name)    <- invalidates(P, L), loan_live_at(L, P), loan_name(L, Name)
```

The invalidation kind selects the error relation.

## Model selection

The subset model replaces the demand model. Do not keep a model switch.

- Add `buildSubsetRules(Database&, Interner&)`.
- Keep non-borrow rules in `buildErrorRules`.
- Delete the old demand rules and their relations.
- Add `buildRules(Database&, Interner&)` that always calls `buildSubsetRules`.
- Tests use the subset model through the default API.

Split `src/error_rules.cpp` if it becomes unwieldy:

- `error_rules.cpp`: non-borrow rules and diagnostics.
- `borrow_rules_subset.cpp`: new subset rules.

## Phases

| Phase | Scope | Main files | Gate |
| --- | --- | --- | --- |
| 0 | Lock region model, variance, kill policy, summary contract, test matrix | design note, `test/` | Reviewed decisions; no code |
| 1 | Add schema relations and core rules; delete the old model | `src/schema.hpp`, `src/subset_rules.cpp`, `src/rules.hpp`, `src/interface.cpp`, `CMakeLists.txt`, `test/rule_tests.cpp` | Synthetic rule tests pass; existing tests unchanged |
| 2 | Single-level pointer locals: values, slots, assignments, `&x`, writes, moves | `src/extractor.cpp`, `test/flow_tests.cpp` | `FlowLoanLiveness`, basic `FlowLoan` |
| 3 | Nested pointer levels, role variance, `MUT_BORROW` invariance | `src/extractor.cpp`, `test/rule_tests.cpp`, `test/flow_tests.cpp` | New invariance tests; role-conversion tests |
| 4 | Calls, formal/actual regions, `LIFETIME_BOUND`, `RETAIN`, summaries | `src/extractor.cpp`, `src/subset_rules.cpp`, `test/basic_tests.cpp`, `summary/` | `CallBounds`, `CallRoles`, `BoundLifetimes`; re-derived `LoanCycles` |
| 5 | Structs, arrays, dynamic indices, byte copies, drops | `src/extractor.cpp`, `src/subset_rules.cpp`, `test/flow_tests.cpp` | `FlowAggregate`, `FlowLoanIndex`, `FlowRestore`, byte-copy tests |
| 6 | Diagnostics, differential runs, cutover, delete old rules | `src/interface.cpp`, `src/error_rules.cpp`, tests, `README.md`, `docs/` | Full `ctest`, CLI tests, benchmark |

```mermaid
flowchart LR
  P0[0. Lock semantics] --> P1[1. Schema + core rules]
  P1 --> P2[2. Single-level locals]
  P2 --> P3[3. Nested pointers + variance]
  P3 --> P4[4. Calls + bounds + summaries]
  P4 --> P5[5. Aggregates + arrays + byte copies]
  P5 --> P6[6. Diagnostics + parity + cutover]
```

## Phase 0: Lock semantics

Decide these before writing rules:

1. Region identity: value region plus slot region, one per pointer level.
2. Variance table for `BORROW`, `MUT_BORROW`, and `OWNER`.
3. Kill policy: start without `killed`; add only if a test requires it.
4. Summary contract: `LIFETIME_BOUND` as subset edges; `RETAIN` as post-call
   region liveness or a subset edge to retained storage.
5. Acceptance matrix: blog cases plus existing edge cases.

Acceptance cases:

- Reassignment kills the old loan.
- Loop `temp = v` case.
- Conditional borrow with a later use.
- Mutual bounds.
- Mutable invariance.
- Dead intermediate region.
- Dangling borrow at lifetime end.
- Retained borrow across a call.

## Phase 1: Schema and core rules

- Add the relations from the schema table.
- Add `src/subset_rules.cpp`.
- Add the model selector and `buildRules` dispatch.
- Add `SubsetFixture` to `test/rule_tests.cpp`.

Rule tests:

- `subset` reflexivity via `base_subset`.
- `subset` transitivity at one point.
- `subset` propagation across `flow_edge`.
- Dead intermediate region keeps the composed edge.
- `region_requires` flows through `subset`.
- `region_requires` stops at dead regions.
- `loan_live_at` from live region plus `region_requires`.
- `invalidates` plus `loan_live_at` produces an error.

Gate: new rule tests pass. Existing tests still pass without the demand model.

## Phase 2: Single-level locals

Extractor work:

- Mint `region:` symbols.
- Emit `value_region` for pointer values at the end of `decodeExpr`, and for
  synthetic pointer values in aggregate transfers and call-field copies.
- Emit `slot_region` for pointer slots in `placeForVar`, `pointerPlace`,
  `fieldPlace`, `indexPlace`, `temporaryPlace`, and `compoundPlace`.

Rule work in `subset_rules.cpp`:

- Derive `base_subset` from `event_bind` / `event_store` and the value and slot
  regions.
- Derive `borrow_source` from address-of, decay, casts, selects, assignments,
  and owner-slot loads.
- Derive `borrow_region` for binds and stores into `BORROW` / `MUT_BORROW`
  slots.
- Derive `loan_place`, `loan_kind`, `loan_slot`, and `loan_name`.
- Derive `region_live_at` backward from `use_shared` / `use_mutable`, not from
  the forward `live_before` / `live_after` storage analysis.
- Keep a slot loan alive only while `slot_holds` still holds a value with the
  loan's origin. This replaces a global kill fact for reassignment.
- Derive `invalidates` for shared writes and moves, and for mutable accesses
  that do not go through the loan's slot.
- Derive `err_mutated_borrow`, `err_mut_conflict`, and `err_borrow_moved`.

Gate: the `SubsetFlow` tests and the simple `FlowLoan` / `FlowLoanLiveness`
cases pass with the subset model.

## Phase 3: Nested pointers and variance

Implemented in `src/subset_rules.cpp`:

- Regions are minted per pointer level by the extractor.
- `region_invariant` marks the pointee region of every `MUT_BORROW` level.
- `base_subset` adds the normal source-to-destination edge at every level.
  Invariant inner regions also get the reverse edge, giving both directions.
- `&place` value regions below level 0 use the place's slot regions, so inner
  loans flow into pointer-to-pointer values.
- A dereference place and its aliased origin get equal slot regions while
  `slot_alias` holds.
- New loans are issued for the outermost reference only. Inner levels describe
  the pointed-to type and carry existing loans through subset edges.
- Role conversions remain in `error_rules.cpp`; the subset rules add nested
  loan flow on top.

Tests:

- `SubsetRules.MutablePointeeRegionIsInvariant`
- `SubsetRules.MutableReferenceRegionIsCovariant`
- `SubsetRules.SharedPointeeRegionIsCovariant`
- `SubsetRules.InvariantSubsetPropagatesLoan`
- `SubsetRules.DerefAliasRegionsAreEqual`
- `SubsetRules.AddressOfInnerRegionUsesPlaceSlot`
- `SubsetRules.DeeperMutablePointeeRegionIsInvariant`
- `SubsetFlow.ShortBorrowThroughLongMutableBorrowIsRejected`
- `SubsetFlow.Nested*` and `SubsetFlow.RoleConversion*`

Gate: the Phase 3 rule tests plus existing `FlowRoleConversion` and
`FlowNestedRole` cases pass with the subset model.

## Phase 4: Calls, bounds, summaries

Implemented in `src/extractor.cpp` and `src/subset_rules.cpp`:

- Formal regions exist for every pointer parameter level and for the return
  entity.
- Every call argument gets `base_subset(actual_region, formal_region, mid)`.
  Invariant actual or formal regions also get the reverse edge.
- A call argument that creates a borrow issues a level-0 loan at the call
  point. Address arguments also record the loan slot, so access through the
  borrowed storage stays allowed.
- Return values flow into the formal return region; the call result receives
  the formal return region at the call point.
- `effective_bound` links the actual source region to the actual target:
  - `return`: source to result, plus the reverse containment edge.
  - parameter target: source to the address target or non-address pointee
    region, plus the reverse containment edge.
  - global target: source to the global slot region, plus the reverse edge.
- `RETAIN` and bound regions seed `retained_at`. Retained liveness and loan
  requirements propagate along the caller CFG, ignoring slot replacement.
- `err_bound_cycle` is emitted for inferred retained-bound cycles. The subset
  model rejects mutual bounds at the actual conflicting use.
- `OUT`, `INIT`, `MAY_INIT`, `GLOBALS`, and `INVOKE` behavior is unchanged.

Tests:

- `SubsetRules.CallArgumentCreatesLoan`
- `SubsetRules.MutableCallArgumentInnerRegionIsInvariant`
- `SubsetRules.ReturnValueFlowsToFormalReturn`
- `SubsetRules.CallResultReceivesFormalReturn`
- `SubsetRules.LifetimeBoundReturnLinksSourceAndResult`
- `SubsetRules.LifetimeBoundOutLinksSourceAndTarget`
- `SubsetRules.RetainKeepsArgumentLiveAfterCall`
- `SubsetFlow.Retained*`, `SubsetFlow.OutTarget*`, `SubsetFlow.Result*`
- `SubsetFlow.MutualBoundsConflictAtUse`
- `SubsetFlow.InferredMutualBoundsConflictAtUse`
- `SubsetFlow.DeclaredCycleWithoutCallIsAccepted`
- `SubsetFlow.GlobalLifetimeBound*`
- `SubsetFlow.OwnerParameterRejectsBorrow`
- `SubsetFlow.WeakerMutableToSharedArgumentIsAccepted`

Gate: `CallBounds`, `CallRoles`, `BoundLifetimes`, and the re-derived
`LoanCycles` tests pass with the subset model. Aggregate targets still use
the coarse retained-source rule.

## Phase 5: Aggregates, arrays, byte copies

Implemented in `src/error_rules.cpp` and `src/subset_rules.cpp`:

- Struct fields already receive their own slot regions from `fieldPlace`.
- `emitAggregateTransfer` emits a load and a bind or store for each pointer
  field. The subset rules derive a field-wise `base_subset` from those events.
  Owner fields move; borrow fields copy.
- Static array indices keep separate regions. Dynamic indices use the shared
  `"*"` bucket.
- `place_overlap` is now symmetric. A dynamic-index loan and a constant-index
  write now overlap in both directions.
- `lifetime_end` invalidates live loans into the storage, except loans carried
  only by retained regions. Later use of a retained loan remains a UAF.
- `release_fn` and `effective_drop` calls invalidate live loans into the
  dropped object.
- Zero fill of owner storage invalidates live loans into the dropped object.
  Zero fill of a borrow field clears the loan without a conflict.
- `loan_name` falls back to the loan slot. Loans on allocation results now have
  diagnostics.
- `owner_subtree` remains in use for overlap checks.

Pointer-bearing byte copies remain rejected by `err_byte_copy`. Pointer-free
copies are accepted. The subset model does not transfer pointer regions through
a rejected copy. Byte-fill zeroing of owner storage is modeled as a drop.

Tests:

- `SubsetRules.LifetimeEndInvalidatesLiveLoan`
- `SubsetRules.RetainedLoanIsNotInvalidatedAtLifetimeEnd`
- `SubsetRules.ReleaseCallInvalidatesLiveLoan`
- `SubsetRules.ByteZeroOwnerInvalidatesLiveLoan`
- `SubsetRules.LoanNameFallsBackToLoanSlot`
- `SubsetFlow.Aggregate*`
- `SubsetFlow.DynamicLoanStaticWriteIsRejected`
- `SubsetFlow.StaticLoanDynamicWriteIsRejected`
- `SubsetFlow.DistinctConstantIndexesAreDisjoint`
- `SubsetFlow.*BorrowField*`
- `SubsetFlow.LifetimeEnd*`
- `SubsetFlow.DropInvalidates*`
- `SubsetFlow.ZeroFill*`
- `SubsetFlow.ByteCopy*`

Gate: `FlowAggregate`, `FlowLoanIndex`, `FlowRestore`, and the byte-copy tests
pass with the subset model.

## Phase 6: Diagnostics, parity, cutover

Implemented:

- Access invalidations map to `err_mut_conflict` and `err_mutated_borrow`.
- Drop invalidations map to `err_freed_borrow`.
- Storage-end invalidations map to `err_dangling_borrow`.
- `err_borrow_moved` remains keyed by owner moves.
- Error relations keep the `(Point, Name)` shape.
- `Error` carries notes.
- Loan issue and use points produce `loan issued here` and `loan used here`
  notes.
- `loan_display_name` prefers the referent name and falls back to the loan
  slot.
- The subset model is the only borrow model. The demand model is deleted,
  not retained for differential testing.
- Inferred retained-bound cycles still emit `err_bound_cycle`. Declared cycles
  without a call are accepted.

Workaround:

- The `jm/runtime_datalog_dsl` dartfrog branch can drop joins between a derived
  relation and a base relation. The retained-field kill pass is computed in C++
  after the first solve and filters killed-loan errors. The workaround lives in
  `filterKilledErrors`. A standalone minimal reproducer was not kept.
- Dartfrog `master` does not compile bchk as-is. Its `DL_RULE` requires
  variables in rule bodies, while bchk passes `Sym` constants. A port would
  need an unbound variable plus an equality atom for each constant.

Parity results:

- Full `ctest` excluding CLI tests: 899/899 pass.
- CLI tests excluding `testcases/basic_nll_lifetimes.c`: pass. That file is a
  manual playground, not a real test.
- `benchmark/ries.c`: subset 43.22 s.

Expected diagnostic differences:

- Arena use-after-destroy reports `err_role_conversion` instead of
  `err_borrow_moved`.
- Some subtree owner replacements report `err_owner_write` instead of
  `err_borrow_moved`.
- Chained global assignment reports `err_global_poststate` instead of
  `err_uaf`.
- Mutual bounds report `err_mut_conflict` instead of `err_bound_cycle`.
- Pointer-bearing `BYTE_COPY` remains rejected.

Gate: full `ctest`, CLI tests, and benchmark within an agreed factor of the
current model. The benchmark factor needs agreement.

## Test matrix

| Area | Tests |
| --- | --- |
| Core rules | `test/rule_tests.cpp` `SubsetFixture` |
| Loan liveness | `test/flow_tests.cpp` `FlowLoanLiveness` |
| Loan conflicts | `test/flow_tests.cpp` `FlowLoan`, `FlowLoanAlias` |
| Calls and bounds | `test/basic_tests.cpp` `CallBounds`, `CallRoles`, `BoundLifetimes` |
| Cycles | `test/basic_tests.cpp` `LoanCycles` |
| Aggregates | `test/flow_tests.cpp` `FlowAggregate` |
| Arrays | `test/flow_tests.cpp` `FlowLoanIndex` |
| Restore at exit | `test/flow_tests.cpp` `FlowRestore` |
| CLI | `testcases/run_cli_tests.sh` |
| Differential | `testcases/` and `benchmark/ries.c` |

New cases:

- Reassignment kills the old loan.
- Loop `temp = v` case.
- Conditional borrow with a later use.
- Mutual bounds.
- Mutable invariance.
- Dead intermediate region.

## Risks

- **Pointer-level regions.** This is the hardest extractor work. Do not start
  with nested pointers.
- **`MUT_BORROW` invariance.** Missing the reverse subset edge is a soundness
  bug.
- **Aliasing through memory and aggregates.** `invalidates` must be precise,
  or the new model rejects valid programs.
- **Summary precision.** `RETAIN` is currently coarse. If it stays coarse, it
  becomes the conservative hole in the model.
- **Point-local TC cost.** Use the `region_live_at` filters. If needed, replace
  materialized `subset` with per-point reachability on the condensation graph.
  Keep the Datalog rules as the reference.

## Definition of done

- The subset model is the only borrow model.
- Full `ctest` passes.
- CLI tests pass, excluding the manual NLL playground file.
- The corpus has no known unsound acceptance.
- The new model accepts the blog cases.
- `README.md` and `docs/` describe the new model.
