#include <datalog.hpp>

#include "rules.hpp"
#include "schema.hpp"

namespace bchk {

void buildSubsetRules(Database &db, Interner &interner) {
    const Sym borrow_role = interner.intern("borrow");
    const Sym mut_borrow_role = interner.intern("mut_borrow");
    const Sym owner_role = interner.intern("owner");
    const Sym level0 = interner.intern("level:0");
    const Sym return_target = interner.intern("return");
    const Sym literal_storage = interner.intern("literal");
    const Sym form_static_local = interner.intern("static_local");

    // Region identity comes from the extractor. The rules below connect
    // regions to liveness, loans, and accesses.
    DL_RULE(db.query, (R, Slot, Level),
            db.slot_backed_region(R) <= db.slot_region(Slot, Level, R));

    // The pointee region of a mutable borrow is invariant. Mark the inner
    // region, not the outer reference region.
    DL_RULE(db.query, (R, Slot, Outer, Inner, OuterRegion, C0),
            db.region_invariant(R) <= db.slot_region(Slot, Outer, OuterRegion),
            db.slot_region(Slot, Inner, R), db.level_succ(Inner, Outer),
            db.role_resolved(Slot, Outer, C0),
            df::datalog::Const({mut_borrow_role})(C0));

    DL_RULE(db.query, (R, P, Slot, Level, Origin),
            db.region_live_at(R, P) <= db.slot_region(Slot, Level, R),
            db.use_shared(P, Slot, Origin));
    DL_RULE(db.query, (R, P, Slot, Level, Origin),
            db.region_live_at(R, P) <= db.slot_region(Slot, Level, R),
            db.use_mutable(P, Slot, Origin));
    DL_RULE(db.query, (R, P, Next, Slot, Level),
            db.region_live_at(R, P) <= db.flow_edge(P, Next),
            db.region_live_at(R, Next), db.slot_region(Slot, Level, R),
            !db.strong_at(Next, Slot));
    DL_RULE(db.query, (R, P, Value, Level),
            db.region_live_at(R, P) <= db.value_region(Value, Level, R),
            db.value_point(Value, P));

    DL_RULE(db.query, (Value, Level, R, P, Slot),
            db.value_region(Value, Level, R) <= db.event_load(P, Slot, Value),
            db.slot_region(Slot, Level, R));
    DL_RULE(db.query, (Value, Level, R, P, Place, Rhs),
            db.value_region(Value, Level, R) <=
                db.assign_value(Value, P, Place, Rhs),
            db.value_region(Rhs, Level, R));
    DL_RULE(db.query, (Value, Level, R, Source, Kind, Type),
            db.value_region(Value, Level, R) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_region(Source, Level, R));
    DL_RULE(db.query, (Value, Level, R, Cond, Yes, No),
            db.value_region(Value, Level, R) <=
                db.value_select(Value, Cond, Yes, No),
            db.value_region(Yes, Level, R));
    DL_RULE(db.query, (Value, Level, R, Cond, Yes, No),
            db.value_region(Value, Level, R) <=
                db.value_select(Value, Cond, Yes, No),
            db.value_region(No, Level, R));
    DL_RULE(db.query, (Value, Level, R, Left, Right),
            db.value_region(Value, Level, R) <=
                db.value_arith(Value, Left, Right),
            db.value_region(Left, Level, R));
    DL_RULE(db.query, (Value, Level, R, Left, Right),
            db.value_region(Value, Level, R) <=
                db.value_arith(Value, Left, Right),
            db.value_region(Right, Level, R));
    DL_RULE(db.query, (Value, Level, R, Place),
            db.value_region(Value, Level, R) <= db.param_value(Place, Value),
            db.slot_region(Place, Level, R));
    // `&place` points at the place. Its outer region is the new reference
    // region, but each inner region is the place's region one level down.
    DL_RULE(db.query, (Value, Inner, R, Place, Point, Outer),
            db.value_region(Value, Inner, R) <=
                db.value_addr(Value, Place, Point),
            db.slot_region(Place, Outer, R), db.level_succ(Inner, Outer));

    // Call arguments: actual regions flow into formal parameter regions at
    // the call point. Mutable pointee regions also get the reverse edge.
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Level, Actual),
            db.region_live_at(Actual, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.value_region(Value, Level, Actual));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Index, Value, Param, Level, Actual, Formal),
            db.base_subset(Actual, Formal, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.value_region(Value, Level, Actual),
            db.fn_param(Fn, Index, Param),
            db.slot_region(Param, Level, Formal));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Index, Value, Param, Level, Actual, Formal),
            db.base_subset(Formal, Actual, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.value_region(Value, Level, Actual),
            db.fn_param(Fn, Index, Param), db.slot_region(Param, Level, Formal),
            db.region_invariant(Actual));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Index, Value, Param, Level, Actual, Formal),
            db.base_subset(Formal, Actual, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.value_region(Value, Level, Actual),
            db.fn_param(Fn, Index, Param), db.slot_region(Param, Level, Formal),
            db.region_invariant(Formal));

    DL_RULE(db.query, (Rv, Rs, P, Slot, Value, Level),
            db.base_subset(Rv, Rs, P) <= db.event_bind(P, Slot, Value),
            db.value_region(Value, Level, Rv), db.slot_region(Slot, Level, Rs));
    DL_RULE(db.query, (Rv, Rs, P, Slot, Value, Level),
            db.base_subset(Rv, Rs, P) <= db.event_store(P, Slot, Value),
            db.value_region(Value, Level, Rv), db.slot_region(Slot, Level, Rs));
    DL_RULE(db.query, (Rs, Rv, P, Slot, Value, Level),
            db.base_subset(Rs, Rv, P) <= db.event_bind(P, Slot, Value),
            db.value_region(Value, Level, Rv), db.slot_region(Slot, Level, Rs),
            db.region_invariant(Rv));
    DL_RULE(db.query, (Rs, Rv, P, Slot, Value, Level),
            db.base_subset(Rs, Rv, P) <= db.event_bind(P, Slot, Value),
            db.value_region(Value, Level, Rv), db.slot_region(Slot, Level, Rs),
            db.region_invariant(Rs));
    DL_RULE(db.query, (Rs, Rv, P, Slot, Value, Level),
            db.base_subset(Rs, Rv, P) <= db.event_store(P, Slot, Value),
            db.value_region(Value, Level, Rv), db.slot_region(Slot, Level, Rs),
            db.region_invariant(Rv));
    DL_RULE(db.query, (Rs, Rv, P, Slot, Value, Level),
            db.base_subset(Rs, Rv, P) <= db.event_store(P, Slot, Value),
            db.value_region(Value, Level, Rv), db.slot_region(Slot, Level, Rs),
            db.region_invariant(Rs));
    // A dereference place and its aliased origin name the same storage, so
    // their regions are equal while the alias holds.
    DL_RULE(db.query,
            (DerefRegion, OriginRegion, P, Deref, Base, Origin, Level),
            db.base_subset(DerefRegion, OriginRegion, P) <=
                db.place_deref(Deref, Base),
            db.slot_alias(P, Base, Origin),
            db.slot_region(Deref, Level, DerefRegion),
            db.slot_region(Origin, Level, OriginRegion));
    DL_RULE(db.query,
            (DerefRegion, OriginRegion, P, Deref, Base, Origin, Level),
            db.base_subset(OriginRegion, DerefRegion, P) <=
                db.place_deref(Deref, Base),
            db.slot_alias(P, Base, Origin),
            db.slot_region(Deref, Level, DerefRegion),
            db.slot_region(Origin, Level, OriginRegion));

    DL_RULE(db.query, (Value, Place, Point),
            db.borrow_source(Value) <= db.value_addr(Value, Place, Point));
    DL_RULE(db.query, (Value, Place, Point),
            db.borrow_source(Value) <= db.value_decay(Value, Place, Point));
    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.borrow_source(Value) <= db.value_cast(Value, Source, Kind, Type),
            db.borrow_source(Source));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.borrow_source(Value) <= db.value_select(Value, Cond, Yes, No),
            db.borrow_source(Yes));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.borrow_source(Value) <= db.value_select(Value, Cond, Yes, No),
            db.borrow_source(No));
    DL_RULE(db.query, (Value, P, Place, Rhs),
            db.borrow_source(Value) <= db.assign_value(Value, P, Place, Rhs),
            db.borrow_source(Rhs));
    DL_RULE(
        db.query, (Value, Load, SourceSlot, Level, Role),
        db.borrow_source(Value) <= db.event_load(Load, SourceSlot, Value),
        db.role_resolved(SourceSlot, Level, Role),
        df::datalog::Member(Role, {owner_role, borrow_role, mut_borrow_role}));
    DL_RULE(db.query, (Value, Load, SourceSlot, Owner),
            db.borrow_source(Value) <= db.event_load(Load, SourceSlot, Value),
            db.owner_subtree(SourceSlot, Owner));
    DL_RULE(db.query, (Value, Left, Right),
            db.borrow_source(Value) <= db.value_arith(Value, Left, Right),
            db.borrow_source(Left));
    DL_RULE(db.query, (Value, Place, Point),
            db.fresh_borrow(Value) <= db.value_addr(Value, Place, Point));
    DL_RULE(db.query, (Value, Place, Point),
            db.fresh_borrow(Value) <= db.value_decay(Value, Place, Point));

    DL_RULE(db.query, (R, Value, P, Slot, Role, C0),
            db.borrow_region(R, Value, P) <= db.event_bind(P, Slot, Value),
            db.slot_region(Slot, C0, R), db.role_resolved(Slot, C0, Role),
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            db.borrow_source(Value), df::datalog::Const({level0})(C0));
    DL_RULE(db.query, (R, Value, P, Slot, Role, C0),
            db.borrow_region(R, Value, P) <= db.event_store(P, Slot, Value),
            db.slot_region(Slot, C0, R), db.role_resolved(Slot, C0, Role),
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            db.borrow_source(Value), df::datalog::Const({level0})(C0));
    DL_RULE(db.query, (R, Value, P, Slot, C0),
            db.borrow_region(R, Value, P) <= db.event_bind(P, Slot, Value),
            db.slot_region(Slot, C0, R), db.borrow_place(Slot),
            db.borrow_source(Value), df::datalog::Const({level0})(C0));
    DL_RULE(db.query, (R, Value, P, Slot, C0),
            db.borrow_region(R, Value, P) <= db.event_bind(P, Slot, Value),
            db.slot_region(Slot, C0, R), db.mut_borrow_place(Slot),
            db.borrow_source(Value), df::datalog::Const({level0})(C0));
    DL_RULE(db.query, (R, Value, P, Slot, C0),
            db.borrow_region(R, Value, P) <= db.event_store(P, Slot, Value),
            db.slot_region(Slot, C0, R), db.borrow_place(Slot),
            db.borrow_source(Value), df::datalog::Const({level0})(C0));
    DL_RULE(db.query, (R, Value, P, Slot, C0),
            db.borrow_region(R, Value, P) <= db.event_store(P, Slot, Value),
            db.slot_region(Slot, C0, R), db.mut_borrow_place(Slot),
            db.borrow_source(Value), df::datalog::Const({level0})(C0));

    DL_RULE(db.query, (L, Place, R, P),
            db.loan_place(L, Place) <= db.borrow_region(R, L, P),
            db.value_origin_of(L, Place));
    DL_RULE(db.query, (L, Array, R, P),
            db.loan_place(L, Array) <= db.borrow_region(R, L, P),
            db.value_array_origin(L, Array));
    DL_RULE(db.query, (L, Origin, R, P, Slot, Place, Owner, Load),
            db.loan_place(L, Origin) <= db.borrow_region(R, L, P),
            db.event_bind(P, Slot, L), db.event_load(Load, Place, L),
            db.owner_subtree(Place, Owner), db.slot_alias(P, Owner, Origin));
    DL_RULE(db.query, (Value, Origin, Load, Place, Owner),
            db.value_origin_of(Value, Origin) <=
                db.event_load(Load, Place, Value),
            db.owner_subtree(Place, Owner), db.slot_alias(Load, Owner, Origin));
    DL_RULE(db.query, (L, R, P, Slot, Level, C0),
            db.loan_kind(L, C0) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_bind(P, Slot, L),
            db.role_resolved(Slot, Level, C0),
            df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (L, R, P, Slot, Level, C0),
            db.loan_kind(L, C0) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_bind(P, Slot, L),
            db.role_resolved(Slot, Level, C0),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (L, R, P, Slot, Level, C0),
            db.loan_kind(L, C0) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_store(P, Slot, L),
            db.role_resolved(Slot, Level, C0),
            df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (L, R, P, Slot, Level, C0),
            db.loan_kind(L, C0) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_store(P, Slot, L),
            db.role_resolved(Slot, Level, C0),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (L, Slot, R, P, Level),
            db.loan_slot(L, Slot) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_bind(P, Slot, L));
    DL_RULE(db.query, (L, Slot, R, P, Level),
            db.loan_slot(L, Slot) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_store(P, Slot, L));
    DL_RULE(db.query, (L, Slot, R, P, Level, C0),
            db.loan_kind(L, C0) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_bind(P, Slot, L),
            db.borrow_place(Slot), df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (L, Slot, R, P, Level, C0),
            db.loan_kind(L, C0) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_bind(P, Slot, L),
            db.mut_borrow_place(Slot),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (L, Slot, R, P, Level, C0),
            db.loan_kind(L, C0) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_store(P, Slot, L),
            db.borrow_place(Slot), df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (L, Slot, R, P, Level, C0),
            db.loan_kind(L, C0) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.event_store(P, Slot, L),
            db.mut_borrow_place(Slot),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (L, Name, Place),
            db.loan_name(L, Name) <= db.loan_place(L, Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (L, Name, Slot),
            db.loan_name(L, Name) <= db.loan_slot(L, Slot),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Place, Text, Value, Point, C0),
            db.slot_name(Place, Text) <= db.value_addr(Value, Place, Point),
            db.value_literal(Value, Text), db.place_storage(Place, C0),
            df::datalog::Const({literal_storage})(C0));
    DL_RULE(db.query, (L, Place, Name),
            db.named_loan_place(L) <= db.loan_place(L, Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (L, Name, Place),
            db.loan_display_name(L, Name) <= db.loan_place(L, Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (L, Name, Slot),
            db.loan_display_name(L, Name) <= db.loan_slot(L, Slot),
            db.slot_name(Slot, Name), !db.named_loan_place(L));
    DL_RULE(db.query, (L, P, R),
            db.loan_issue_at(L, P) <= db.borrow_region(R, L, P));
    DL_RULE(db.query, (R, P, L),
            db.region_live_at(R, P) <= db.borrow_region(R, L, P));
    DL_RULE(db.query, (L, P, Slot, Origin),
            db.loan_use_at(L, P) <= db.use_shared(P, Slot, Origin),
            db.loan_place(L, Origin));
    DL_RULE(db.query, (L, P, Slot, Origin),
            db.loan_use_at(L, P) <= db.use_mutable(P, Slot, Origin),
            db.loan_place(L, Origin));

    // A call argument that creates a borrow issues a loan in its actual
    // level-0 region. Existing borrows keep their original loan.
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Index, Value, Param, Role, Region, Place,
             AddrPoint, C0),
            db.borrow_region(Region, Value, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.value_region(Value, C0, Region), db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, C0, Role),
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            db.value_addr(Value, Place, AddrPoint),
            df::datalog::Const({level0})(C0));
    DL_RULE(db.query, (L, Region, Call, Fn, Start, Mid, Index, Param, C0, C1),
            db.loan_kind(L, C0) <= db.borrow_region(Region, L, Mid),
            db.value_region(L, C1, Region), db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, L),
            db.fn_param(Fn, Index, Param), db.role_resolved(Param, C1, C0),
            df::datalog::Const({borrow_role})(C0),
            df::datalog::Const({level0})(C1));
    DL_RULE(db.query, (L, Region, Call, Fn, Start, Mid, Index, Param, C0, C1),
            db.loan_kind(L, C0) <= db.borrow_region(Region, L, Mid),
            db.value_region(L, C1, Region), db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, L),
            db.fn_param(Fn, Index, Param), db.role_resolved(Param, C1, C0),
            df::datalog::Const({mut_borrow_role})(C0),
            df::datalog::Const({level0})(C1));
    DL_RULE(db.query, (L, Place, Region, Call, Fn, Start, Mid, Index, C0),
            db.loan_slot(L, Place) <= db.borrow_region(Region, L, Mid),
            db.value_region(L, C0, Region), db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, L),
            db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Place), db.loan_place(L, Place),
            df::datalog::Const({level0})(C0));

    // A returned address creates a loan in the call result region. This
    // carries borrows of globals and other callee-owned storage to callers.
    DL_RULE(db.query,
            (ResultRegion, Value, Mid, Call, Fn, Start, Result, Ret, Role,
             ReturnPoint, C0),
            db.borrow_region(ResultRegion, Value, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.event_return(Fn, ReturnPoint, Value),
            db.fresh_borrow(Value), db.value_call(Result, Call),
            db.value_region(Result, C0, ResultRegion),
            db.fn_return_entity(Fn, Ret), db.role_resolved(Ret, C0, Role),
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            df::datalog::Const({level0})(C0));
    DL_RULE(db.query,
            (L, ResultRegion, Mid, Call, Fn, Start, Result, Ret, Role,
             ReturnPoint, C0, C1),
            db.loan_kind(L, C0) <= db.borrow_region(ResultRegion, L, Mid),
            db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.event_return(Fn, ReturnPoint, L), db.fresh_borrow(L),
            db.value_call(Result, Call),
            db.value_region(Result, C1, ResultRegion),
            db.fn_return_entity(Fn, Ret), db.role_resolved(Ret, C1, Role),
            Role == borrow_role, df::datalog::Const({borrow_role})(C0),
            df::datalog::Const({level0})(C1));
    DL_RULE(db.query,
            (L, ResultRegion, Mid, Call, Fn, Start, Result, Ret, Role,
             ReturnPoint, C0, C1),
            db.loan_kind(L, C0) <= db.borrow_region(ResultRegion, L, Mid),
            db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.event_return(Fn, ReturnPoint, L), db.fresh_borrow(L),
            db.value_call(Result, Call),
            db.value_region(Result, C1, ResultRegion),
            db.fn_return_entity(Fn, Ret), db.role_resolved(Ret, C1, Role),
            Role == mut_borrow_role, df::datalog::Const({mut_borrow_role})(C0),
            df::datalog::Const({level0})(C1));

    // Binding or storing a returned address carries the loan into the
    // destination slot region.
    DL_RULE(db.query,
            (SlotRegion, Result, P, Slot, Role, Call, Fn, Start, ReturnPoint,
             CalleeValue, C0),
            db.borrow_region(SlotRegion, Result, P) <=
                db.event_bind(P, Slot, Result),
            db.slot_region(Slot, C0, SlotRegion),
            db.role_resolved(Slot, C0, Role),
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            db.value_call(Result, Call), db.fn_call(Call, Fn, Start),
            db.event_return(Fn, ReturnPoint, CalleeValue),
            db.fresh_borrow(CalleeValue), df::datalog::Const({level0})(C0));
    DL_RULE(db.query,
            (SlotRegion, Result, P, Slot, Role, Call, Fn, Start, ReturnPoint,
             CalleeValue, C0),
            db.borrow_region(SlotRegion, Result, P) <=
                db.event_store(P, Slot, Result),
            db.slot_region(Slot, C0, SlotRegion),
            db.role_resolved(Slot, C0, Role),
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            db.value_call(Result, Call), db.fn_call(Call, Fn, Start),
            db.event_return(Fn, ReturnPoint, CalleeValue),
            db.fresh_borrow(CalleeValue), df::datalog::Const({level0})(C0));

    // Summary return values carry their origin into the destination slot.
    DL_RULE(db.query,
            (SlotRegion, Result, P, Slot, Role, Call, Fn, Start, Place, C0),
            db.borrow_region(SlotRegion, Result, P) <=
                db.event_bind(P, Slot, Result),
            db.slot_region(Slot, C0, SlotRegion),
            db.role_resolved(Slot, C0, Role),
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            db.value_call(Result, Call), db.fn_call(Call, Fn, Start),
            db.effective_return(Fn, Place), db.value_origin_of(Result, Place),
            df::datalog::Const({level0})(C0));
    DL_RULE(db.query,
            (SlotRegion, Result, P, Slot, Role, Call, Fn, Start, Place, C0),
            db.borrow_region(SlotRegion, Result, P) <=
                db.event_store(P, Slot, Result),
            db.slot_region(Slot, C0, SlotRegion),
            db.role_resolved(Slot, C0, Role),
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            db.value_call(Result, Call), db.fn_call(Call, Fn, Start),
            db.effective_return(Fn, Place), db.value_origin_of(Result, Place),
            df::datalog::Const({level0})(C0));

    // Return values flow into the formal return region. The call result
    // receives the formal return region at the call point.
    DL_RULE(db.query, (Fn, Point, Value, Ret, Level, Actual, Formal),
            db.base_subset(Actual, Formal, Point) <=
                db.event_return(Fn, Point, Value),
            db.value_region(Value, Level, Actual), db.fn_return_entity(Fn, Ret),
            db.slot_region(Ret, Level, Formal));
    DL_RULE(db.query, (Fn, Point, Value, Ret, Level, Actual, Formal),
            db.base_subset(Formal, Actual, Point) <=
                db.event_return(Fn, Point, Value),
            db.value_region(Value, Level, Actual), db.fn_return_entity(Fn, Ret),
            db.slot_region(Ret, Level, Formal), db.region_invariant(Actual));
    DL_RULE(db.query, (Fn, Point, Value, Ret, Level, Actual, Formal),
            db.base_subset(Formal, Actual, Point) <=
                db.event_return(Fn, Point, Value),
            db.value_region(Value, Level, Actual), db.fn_return_entity(Fn, Ret),
            db.slot_region(Ret, Level, Formal), db.region_invariant(Formal));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Ret, Level, Formal, Result, ResultRegion),
            db.base_subset(Formal, ResultRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.fn_return_entity(Fn, Ret),
            db.slot_region(Ret, Level, Formal), db.value_call(Result, Call),
            db.value_region(Result, Level, ResultRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Ret, Level, Formal, Result, ResultRegion),
            db.base_subset(ResultRegion, Formal, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.fn_return_entity(Fn, Ret),
            db.slot_region(Ret, Level, Formal), db.value_call(Result, Call),
            db.value_region(Result, Level, ResultRegion),
            db.region_invariant(Formal));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Ret, Level, Formal, Result, ResultRegion),
            db.base_subset(ResultRegion, Formal, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.fn_return_entity(Fn, Ret),
            db.slot_region(Ret, Level, Formal), db.value_call(Result, Call),
            db.value_region(Result, Level, ResultRegion),
            db.region_invariant(ResultRegion));

    // LIFETIME_BOUND ties the actual source region to the actual target
    // storage. The bound direction is target-contained-in-source; the
    // reverse edge summarizes the store or return that creates the bound.
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, Result, TargetRegion),
            db.base_subset(SourceRegion, TargetRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            Target == return_target, db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.value_call(Result, Call),
            db.value_region(Result, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, Result, TargetRegion),
            db.base_subset(TargetRegion, SourceRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            Target == return_target, db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.value_call(Result, Call),
            db.value_region(Result, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, TargetParam, Place, TargetRegion),
            db.base_subset(SourceRegion, TargetRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.fn_param(Fn, Target, TargetParam),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.call_arg_address(Call, Target),
            db.call_arg_place(Call, Target, Place),
            db.slot_region(Place, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, TargetParam, Place, TargetRegion),
            db.base_subset(TargetRegion, SourceRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.fn_param(Fn, Target, TargetParam),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.call_arg_address(Call, Target),
            db.call_arg_place(Call, Target, Place),
            db.slot_region(Place, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, TargetParam, Base, Deref, TargetRegion),
            db.base_subset(SourceRegion, TargetRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.fn_param(Fn, Target, TargetParam),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.call_arg_nonaddress(Call, Target),
            db.call_arg_place(Call, Target, Base), db.place_deref(Deref, Base),
            db.slot_region(Deref, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, TargetParam, Base, Deref, TargetRegion),
            db.base_subset(TargetRegion, SourceRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.fn_param(Fn, Target, TargetParam),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.call_arg_nonaddress(Call, Target),
            db.call_arg_place(Call, Target, Base), db.place_deref(Deref, Base),
            db.slot_region(Deref, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, TargetParam, TargetValue, TargetRegion),
            db.base_subset(SourceRegion, TargetRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.fn_param(Fn, Target, TargetParam),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.call_arg(Call, Target, TargetValue),
            db.call_arg_nonaddress(Call, Target),
            db.value_region(TargetValue, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, TargetParam, TargetValue, TargetRegion),
            db.base_subset(TargetRegion, SourceRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.fn_param(Fn, Target, TargetParam),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.call_arg(Call, Target, TargetValue),
            db.call_arg_nonaddress(Call, Target),
            db.value_region(TargetValue, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, TargetRegion),
            db.base_subset(SourceRegion, TargetRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.global_var(Target), db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.slot_region(Target, Level, TargetRegion));
    DL_RULE(db.query,
            (Call, Fn, Start, Mid, Source, Target, SourceValue, Level,
             SourceRegion, TargetRegion),
            db.base_subset(TargetRegion, SourceRegion, Mid) <=
                db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.global_var(Target), db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceRegion),
            db.slot_region(Target, Level, TargetRegion));

    // RETAIN and LIFETIME_BOUND keep the relevant regions live after the
    // call. The retained-specific propagation ignores slot replacement, so
    // a stored borrow stays live until the caller's flow ends.
    DL_RULE(db.query, (R, Call, Fn, Start, Mid, Index, Value, Level),
            db.retained_at(R, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.fn_retain(Fn, Index),
            db.call_arg(Call, Index, Value), db.value_region(Value, Level, R));
    DL_RULE(db.query,
            (R, Call, Fn, Start, Mid, Source, Target, SourceValue, Level),
            db.retained_at(R, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, R),
            db.fresh_borrow(SourceValue));
    DL_RULE(db.query, (R, Call, Fn, Start, Mid, Source, Target, Result, Level),
            db.retained_at(R, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            Target == return_target, db.value_call(Result, Call),
            db.value_region(Result, Level, R));
    DL_RULE(
        db.query,
        (R, Call, Fn, Start, Mid, Source, Target, TargetParam, Place, Level),
        db.retained_at(R, Mid) <= db.fn_call(Call, Fn, Start),
        db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
        db.fn_param(Fn, Target, TargetParam), db.call_arg_address(Call, Target),
        db.call_arg_place(Call, Target, Place),
        db.slot_region(Place, Level, R));
    DL_RULE(db.query,
            (R, Call, Fn, Start, Mid, Source, Target, TargetParam, Base, Deref,
             Level),
            db.retained_at(R, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.fn_param(Fn, Target, TargetParam),
            db.call_arg_nonaddress(Call, Target),
            db.call_arg_place(Call, Target, Base), db.place_deref(Deref, Base),
            db.slot_region(Deref, Level, R));

    DL_RULE(db.query, (R, Call, Fn, Start, Mid, Source, Target, Level),
            db.retained_at(R, Mid) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.global_var(Target), db.slot_region(Target, Level, R));
    DL_RULE(db.query, (R, P, L, Slot, Level, Base, Fn, Index),
            db.retained_at(R, P) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.place_deref(Slot, Base),
            db.point_fn(P, Fn), db.fn_param(Fn, Index, Base));
    // Storage that can outlive the current flow keeps a retained loan live
    // even when its region is slot-backed.
    DL_RULE(db.query, (R, P, L, Slot, Level, Base, Fn, Index),
            db.retained_escaping(R) <= db.borrow_region(R, L, P),
            db.slot_region(Slot, Level, R), db.place_deref(Slot, Base),
            db.point_fn(P, Fn), db.fn_param(Fn, Index, Base));
    DL_RULE(db.query, (R, Call, Fn, Start, Mid, Index, Value, Level),
            db.retained_escaping(R) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.fn_retain(Fn, Index),
            db.call_arg(Call, Index, Value), db.value_region(Value, Level, R));
    DL_RULE(db.query, (R, Call, Fn, Start, Mid, Source, Target, Level),
            db.retained_escaping(R) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_bound(Fn, Source, Target),
            db.global_var(Target), db.slot_region(Target, Level, R));
    DL_RULE(db.query, (R, P), db.retained_region(R) <= db.retained_at(R, P));
    DL_RULE(db.query, (R, P), db.region_live_at(R, P) <= db.retained_at(R, P));
    DL_RULE(db.query, (R, P, Next),
            db.region_live_at(R, Next) <= db.retained_region(R),
            db.region_live_at(R, P), db.flow_edge(P, Next),
            !db.slot_backed_region(R));
    DL_RULE(db.query, (R, P, Next),
            db.region_live_at(R, Next) <= db.retained_region(R),
            db.region_live_at(R, P), db.flow_edge(P, Next),
            db.retained_escaping(R));
    DL_RULE(db.query, (R, L, P, Next),
            db.region_requires(R, L, Next) <= db.retained_region(R),
            db.region_requires(R, L, P), db.flow_edge(P, Next),
            db.region_live_at(R, Next), !db.slot_backed_region(R));
    DL_RULE(db.query, (R, L, P, Next),
            db.region_requires(R, L, Next) <= db.retained_region(R),
            db.region_requires(R, L, P), db.flow_edge(P, Next),
            db.region_live_at(R, Next), db.retained_escaping(R));
    DL_RULE(db.query, (L, R, P), db.retained_loan(L) <= db.retained_region(R),
            db.region_requires(R, L, P));
    DL_RULE(db.query, (R, L, P, Slot, Origin, C0),
            db.region_requires(R, L, P) <= db.slot_region(Slot, C0, R),
            db.global_var(Slot), db.loan_place(L, Origin),
            db.slot_alias(P, Slot, Origin), df::datalog::Const({level0})(C0));
    DL_RULE(db.query, (R, L, P, Slot, Origin, C0, C1),
            db.region_requires(R, L, P) <= db.slot_region(Slot, C0, R),
            db.decl_form(Slot, C1), db.loan_place(L, Origin),
            db.slot_alias(P, Slot, Origin), df::datalog::Const({level0})(C0),
            df::datalog::Const({form_static_local})(C1));

    // Point-local transitive closure. The liveness filter checks only the
    // endpoints, so closure must happen before propagation.
    DL_RULE(db.query, (R1, R2, P),
            db.subset(R1, R2, P) <= db.base_subset(R1, R2, P));
    DL_RULE(db.query, (R1, R2, R3, P),
            db.subset(R1, R3, P) <= db.subset(R1, R2, P), db.subset(R2, R3, P));
    DL_RULE(db.query, (R1, R2, P, Q),
            db.subset(R1, R2, Q) <= db.subset(R1, R2, P), db.flow_edge(P, Q),
            db.region_live_at(R1, Q), db.region_live_at(R2, Q));

    DL_RULE(db.query, (R, L, P),
            db.region_requires(R, L, P) <= db.borrow_region(R, L, P));
    DL_RULE(db.query, (R1, R2, L, P),
            db.region_requires(R2, L, P) <= db.region_requires(R1, L, P),
            db.subset(R1, R2, P));
    // Non-slot regions keep the original region-based propagation.
    DL_RULE(db.query, (R, L, P, Q),
            db.region_requires(R, L, Q) <= db.region_requires(R, L, P),
            db.flow_edge(P, Q), db.region_live_at(R, Q),
            !db.slot_backed_region(R));
    // Slot regions keep a loan only while the slot still holds a value
    // with the loan's origin. This replaces a global kill fact.
    DL_RULE(db.query, (R, L, P, Q, Slot, Level, Value, Origin),
            db.region_requires(R, L, Q) <= db.region_requires(R, L, P),
            db.flow_edge(P, Q), db.region_live_at(R, Q),
            db.slot_region(Slot, Level, R), db.slot_holds(Q, Slot, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin));

    // A loan retained in a target region is required wherever that region
    // is live, even when the target is slot-backed and its exact value is
    // not known after the call.
    DL_RULE(db.query,
            (R, L, Mid, Call, Fn, Start, Source, Target, SourceValue, SourceR,
             IssuePoint, Level),
            db.retained_loan_in(R, L) <= db.retained_at(R, Mid),
            db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_bound(Fn, Source, Target),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceR),
            db.borrow_region(SourceR, L, IssuePoint),
            db.subset(SourceR, R, Mid));
    DL_RULE(db.query, (R1, R2, L, Mid, Slot, Level),
            db.retained_loan_in(R2, L) <= db.retained_loan_in(R1, L),
            db.subset(R1, R2, Mid), db.slot_region(Slot, Level, R2));
    DL_RULE(db.query, (R, L, P),
            db.region_requires(R, L, P) <= db.retained_loan_in(R, L),
            db.region_live_at(R, P));

    DL_RULE(db.query,
            (SourceR, TargetPlace, Call, Fn, Start, Source, Target, SourceValue,
             Level),
            db.retained_target(SourceR, TargetPlace) <=
                db.fn_call(Call, Fn, Start),
            db.effective_bound(Fn, Source, Target),
            db.call_arg(Call, Source, SourceValue),
            db.value_region(SourceValue, Level, SourceR),
            db.call_arg_address(Call, Target),
            db.call_arg_place(Call, Target, TargetPlace));
    DL_RULE(db.query,
            (L, P, Place, Value, SourceR, TargetPlace, IssuePoint, Field),
            db.killed(L, P) <= db.event_store(P, Place, Value),
            db.retained_target(SourceR, TargetPlace),
            db.place_field(Place, TargetPlace, Field),
            db.borrow_region(SourceR, L, IssuePoint));
    DL_RULE(db.query,
            (L, P, Place, Value, SourceR, TargetPlace, IssuePoint, Index),
            db.killed(L, P) <= db.event_store(P, Place, Value),
            db.retained_target(SourceR, TargetPlace),
            db.place_index(Place, TargetPlace, Index),
            db.borrow_region(SourceR, L, IssuePoint));
    DL_RULE(db.query, (L, P), db.killed_after(L, P) <= db.killed(L, P));
    DL_RULE(db.query, (L, P, Q), db.killed_after(L, Q) <= db.killed_after(L, P),
            db.flow_edge(P, Q));

    DL_RULE(db.query, (L, P, R),
            db.loan_live_at(L, P) <= db.region_live_at(R, P),
            db.region_requires(R, L, P), !db.killed_after(L, P));

    DL_RULE(db.query, (P, L, Place, Value, LoanPlace, C0),
            db.invalidates(P, L) <= db.event_store(P, Place, Value),
            db.loan_place(L, LoanPlace), db.loan_kind(L, C0),
            db.place_overlap(Place, LoanPlace),
            df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (P, L, Place, LoanPlace, C0),
            db.invalidates(P, L) <= db.move_source(P, Place),
            db.loan_place(L, LoanPlace), db.loan_kind(L, C0),
            db.place_overlap(Place, LoanPlace),
            df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (P, L, Place, Value, LoanPlace, LoanSlot, C0),
            db.invalidates(P, L) <= db.event_store(P, Place, Value),
            db.loan_place(L, LoanPlace), db.loan_kind(L, C0),
            db.place_overlap(Place, LoanPlace), db.loan_slot(L, LoanSlot),
            !db.deref_base(Place, LoanSlot),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (P, L, Place, Value, LoanPlace, LoanSlot, C0),
            db.invalidates(P, L) <= db.event_load(P, Place, Value),
            db.loan_place(L, LoanPlace), db.loan_kind(L, C0),
            db.place_overlap(Place, LoanPlace), db.loan_slot(L, LoanSlot),
            !db.deref_base(Place, LoanSlot),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (P, L, Place, LoanPlace, LoanSlot, C0),
            db.invalidates(P, L) <= db.move_source(P, Place),
            db.loan_place(L, LoanPlace), db.loan_kind(L, C0),
            db.place_overlap(Place, LoanPlace), db.loan_slot(L, LoanSlot),
            !db.deref_base(Place, LoanSlot),
            df::datalog::Const({mut_borrow_role})(C0));

    // Storage death invalidates every live loan into that storage.
    DL_RULE(db.query, (P, L, Place, LoanPlace, C0, C1),
            db.end_invalidates(P, L) <= db.lifetime_end(Place, P),
            db.loan_place(L, LoanPlace), db.loan_kind(L, C0),
            db.place_overlap(Place, LoanPlace), !db.place_storage(Place, C1),
            !db.retained_loan(L), df::datalog::Const({borrow_role})(C0),
            df::datalog::Const({literal_storage})(C1));
    DL_RULE(db.query, (P, L, Place, LoanPlace, C0, C1),
            db.end_invalidates(P, L) <= db.lifetime_end(Place, P),
            db.loan_place(L, LoanPlace), db.loan_kind(L, C0),
            db.place_overlap(Place, LoanPlace), !db.place_storage(Place, C1),
            !db.retained_loan(L), df::datalog::Const({mut_borrow_role})(C0),
            df::datalog::Const({literal_storage})(C1));

    // A drop call ends the dropped object's origin. Later loads through
    // another alias of that origin are use-after-free.
    DL_RULE(db.query,
            (Mid, Value, Call, Fn, Start, Index, Place, BindPoint, Root),
            db.ended_after(Mid, Root) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.release_fn(Fn),
            db.call_arg_place(Call, Index, Place),
            db.event_bind(BindPoint, Place, Value), db.value_root(Value, Root),
            db.alloc_result(Root));
    DL_RULE(db.query,
            (Mid, Value, Call, Fn, Start, Index, Place, StorePoint, Root),
            db.ended_after(Mid, Root) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.release_fn(Fn),
            db.call_arg_place(Call, Index, Place),
            db.event_store(StorePoint, Place, Value),
            db.value_root(Value, Root), db.alloc_result(Root));
    DL_RULE(db.query,
            (Mid, Value, Call, Fn, Start, Index, Place, Param, BindPoint, Root),
            db.ended_after(Mid, Root) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_drop(Fn, Param),
            db.fn_param(Fn, Index, Param),
            db.call_arg_place(Call, Index, Place),
            db.event_bind(BindPoint, Place, Value), db.value_root(Value, Root),
            db.alloc_result(Root));
    DL_RULE(
        db.query,
        (Mid, Value, Call, Fn, Start, Index, Place, Param, StorePoint, Root),
        db.ended_after(Mid, Root) <= db.fn_call(Call, Fn, Start),
        db.value_point(Call, Mid), db.effective_drop(Fn, Param),
        db.fn_param(Fn, Index, Param), db.call_arg_place(Call, Index, Place),
        db.event_store(StorePoint, Place, Value), db.value_root(Value, Root),
        db.alloc_result(Root));

    // A drop call ends the object and invalidates live loans into it.
    DL_RULE(db.query,
            (Mid, L, Call, Fn, Start, Index, Param, Value, Origin, C0),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_drop(Fn, Param),
            db.fn_param(Fn, Index, Param), db.call_arg(Call, Index, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin),
            db.loan_kind(L, C0), df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query,
            (Mid, L, Call, Fn, Start, Index, Param, Value, Origin, C0),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_drop(Fn, Param),
            db.fn_param(Fn, Index, Param), db.call_arg(Call, Index, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin),
            db.loan_kind(L, C0), df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query,
            (Mid, L, Call, Fn, Start, Index, Param, Place, Value, Origin, C0),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_drop(Fn, Param),
            db.fn_param(Fn, Index, Param), db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Place),
            db.slot_holds(Start, Place, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin),
            db.loan_kind(L, C0), df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query,
            (Mid, L, Call, Fn, Start, Index, Param, Place, Value, Origin, C0),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.effective_drop(Fn, Param),
            db.fn_param(Fn, Index, Param), db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Place),
            db.slot_holds(Start, Place, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin),
            db.loan_kind(L, C0), df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query,
            (Mid, L, Call, Fn, Start, Index, Param, Value, Origin, C0, C1, C2),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.release_fn(Fn),
            db.fn_param(Fn, Index, Param), db.role_resolved(Param, C0, C1),
            db.call_arg(Call, Index, Value), db.value_origin_of(Value, Origin),
            db.loan_place(L, Origin), db.loan_kind(L, C2),
            df::datalog::Const({level0})(C0),
            df::datalog::Const({owner_role})(C1),
            df::datalog::Const({borrow_role})(C2));
    DL_RULE(db.query,
            (Mid, L, Call, Fn, Start, Index, Param, Value, Origin, C0, C1, C2),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.release_fn(Fn),
            db.fn_param(Fn, Index, Param), db.role_resolved(Param, C0, C1),
            db.call_arg(Call, Index, Value), db.value_origin_of(Value, Origin),
            db.loan_place(L, Origin), db.loan_kind(L, C2),
            df::datalog::Const({level0})(C0),
            df::datalog::Const({owner_role})(C1),
            df::datalog::Const({mut_borrow_role})(C2));
    DL_RULE(
        db.query,
        (Mid, L, Call, Fn, Start, Index, Param, Place, Value, Origin, C0, C1,
         C2),
        db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
        db.value_point(Call, Mid), db.release_fn(Fn),
        db.fn_param(Fn, Index, Param), db.role_resolved(Param, C0, C1),
        db.call_arg_address(Call, Index), db.call_arg_place(Call, Index, Place),
        db.slot_holds(Start, Place, Value), db.value_origin_of(Value, Origin),
        db.loan_place(L, Origin), db.loan_kind(L, C2),
        df::datalog::Const({level0})(C0), df::datalog::Const({owner_role})(C1),
        df::datalog::Const({borrow_role})(C2));
    DL_RULE(
        db.query,
        (Mid, L, Call, Fn, Start, Index, Param, Place, Value, Origin, C0, C1,
         C2),
        db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
        db.value_point(Call, Mid), db.release_fn(Fn),
        db.fn_param(Fn, Index, Param), db.role_resolved(Param, C0, C1),
        db.call_arg_address(Call, Index), db.call_arg_place(Call, Index, Place),
        db.slot_holds(Start, Place, Value), db.value_origin_of(Value, Origin),
        db.loan_place(L, Origin), db.loan_kind(L, C2),
        df::datalog::Const({level0})(C0), df::datalog::Const({owner_role})(C1),
        df::datalog::Const({mut_borrow_role})(C2));

    // Zeroing owner storage drops the owned object and invalidates loans into
    // it. Borrow fields are cleared, not invalidated.
    DL_RULE(db.query, (Mid, L, Call, Fn, Start, Place, Value, Origin, C0),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.byte_zero(Call, Place),
            db.owner_place(Place), db.slot_holds(Start, Place, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin),
            db.loan_kind(L, C0), df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (Mid, L, Call, Fn, Start, Place, Value, Origin, C0),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.byte_zero(Call, Place),
            db.owner_place(Place), db.slot_holds(Start, Place, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin),
            db.loan_kind(L, C0), df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query,
            (Mid, L, Call, Fn, Start, Place, Child, Value, Origin, C0),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.byte_zero(Call, Place),
            db.place_within(Child, Place), db.owner_place(Child),
            db.slot_holds(Start, Child, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin),
            db.loan_kind(L, C0), df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query,
            (Mid, L, Call, Fn, Start, Place, Child, Value, Origin, C0),
            db.drop_invalidates(Mid, L) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.byte_zero(Call, Place),
            db.place_within(Child, Place), db.owner_place(Child),
            db.slot_holds(Start, Child, Value),
            db.value_origin_of(Value, Origin), db.loan_place(L, Origin),
            db.loan_kind(L, C0), df::datalog::Const({mut_borrow_role})(C0));

    // Reject cycles formed only by inferred retained bounds. Declared
    // cycles without a call remain accepted.
    DL_RULE(db.query, (Fn, Source, Target, Place),
            db.retain_edge_inferred(Fn, Source, Target) <=
                db.inferred_bound(Fn, Source, Target),
            db.fn_param(Fn, Target, Place), db.mutable_param(Place));
    DL_RULE(db.query, (Fn, Source, Target),
            db.retain_path_inferred(Fn, Source, Target) <=
                db.retain_edge_inferred(Fn, Source, Target));
    DL_RULE(db.query, (Fn, Source, Middle, Target),
            db.retain_path_inferred(Fn, Source, Target) <=
                db.retain_path_inferred(Fn, Source, Middle),
            db.retain_edge_inferred(Fn, Middle, Target));
    DL_RULE(db.query, (Fn, First, Second),
            db.retain_cycle_inferred(Fn) <=
                db.retain_edge_inferred(Fn, First, Second),
            db.retain_path_inferred(Fn, Second, First), First != Second);
    DL_RULE(db.query, (Fn, Point, Name),
            db.err_bound_cycle(Point, Name) <= db.retain_cycle_inferred(Fn),
            db.decl_point(Fn, Point), db.decl_name(Fn, Name));

    DL_RULE(db.query, (P, Name, L, C0),
            db.err_mutated_borrow(P, Name) <= db.invalidates(P, L),
            db.loan_live_at(L, P), db.loan_kind(L, C0),
            db.loan_display_name(L, Name),
            df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (P, Name, L, C0),
            db.err_mut_conflict(P, Name) <= db.invalidates(P, L),
            db.loan_live_at(L, P), db.loan_kind(L, C0),
            db.loan_display_name(L, Name),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (P, Name, L),
            db.err_freed_borrow(P, Name) <= db.drop_invalidates(P, L),
            db.loan_live_at(L, P), db.loan_display_name(L, Name));
    DL_RULE(db.query, (P, Name, L),
            db.err_dangling_borrow(P, Name) <= db.end_invalidates(P, L),
            db.loan_live_at(L, P), db.loan_display_name(L, Name));
    DL_RULE(db.query, (P, Name, L1, L2, Place1, Place2, C0, C1),
            db.err_mut_conflict(P, Name) <= db.loan_live_at(L1, P),
            db.loan_live_at(L2, P), L1 != L2, db.loan_place(L1, Place1),
            db.loan_place(L2, Place2), db.place_overlap(Place1, Place2),
            db.loan_kind(L1, C0), db.loan_kind(L2, C1),
            db.loan_display_name(L2, Name),
            df::datalog::Const({borrow_role})(C0),
            df::datalog::Const({mut_borrow_role})(C1));
    DL_RULE(db.query, (P, Name, L1, L2, Place1, Place2, C0),
            db.err_mut_conflict(P, Name) <= db.loan_live_at(L1, P),
            db.loan_live_at(L2, P), L1 != L2, db.loan_place(L1, Place1),
            db.loan_place(L2, Place2), db.place_overlap(Place1, Place2),
            db.loan_kind(L1, C0), db.loan_kind(L2, C0),
            db.loan_display_name(L1, Name),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (P, Name, L, Slot, Origin, Before),
            db.err_borrow_moved(P, Name) <= db.move_source(P, Slot),
            db.owner_place(Slot), db.flow_edge(Before, P),
            db.slot_alias(Before, Slot, Origin), db.loan_place(L, Origin),
            db.loan_live_at(L, P), db.loan_display_name(L, Name));

    // A mutable borrow of literal storage is always invalid.
    DL_RULE(db.query, (P, Name, L, Origin, R, C0, C1),
            db.err_mutated_borrow(P, Name) <= db.borrow_region(R, L, P),
            db.loan_kind(L, C0), db.loan_place(L, Origin),
            db.place_storage(Origin, C1), db.loan_display_name(L, Name),
            df::datalog::Const({mut_borrow_role})(C0),
            df::datalog::Const({literal_storage})(C1));
    DL_RULE(db.query, (P, Name, Place, Value, Root, C0),
            db.err_mutated_borrow(P, Name) <= db.event_store(P, Place, Value),
            db.place_within(Place, Root), db.place_storage(Root, C0),
            db.slot_name(Root, Name),
            df::datalog::Const({literal_storage})(C0));

    // Pointer arguments share the whole object they address.
    DL_RULE(db.query,
            (Mid, Call, Fn, Start, FirstIndex, FirstPlace, FirstBase,
             FirstConstant, SecondIndex, SecondPlace, SecondBase,
             SecondConstant, Param, Level, Role, Name),
            db.err_mut_conflict(Mid, Name) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid),
            db.call_arg_place(Call, FirstIndex, FirstPlace),
            db.fn_param(Fn, FirstIndex, Param),
            db.role_resolved(Param, Level, Role), Level == level0,
            Role == mut_borrow_role,
            db.place_index(FirstPlace, FirstBase, FirstConstant),
            db.call_arg_place(Call, SecondIndex, SecondPlace),
            db.place_index(SecondPlace, SecondBase, SecondConstant),
            FirstIndex != SecondIndex, db.place_overlap(FirstBase, SecondBase),
            db.slot_name(FirstPlace, Name));
    DL_RULE(db.query,
            (Mid, Call, Fn, Start, FirstIndex, FirstPlace, FirstParam,
             FirstLevel, FirstRole, FirstDeref, SecondIndex, SecondValue,
             SecondOrigin, Name),
            db.err_mut_conflict(Mid, Name) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid),
            db.call_arg_place(Call, FirstIndex, FirstPlace),
            db.fn_param(Fn, FirstIndex, FirstParam),
            db.role_resolved(FirstParam, FirstLevel, FirstRole),
            FirstLevel == level0, FirstRole == mut_borrow_role,
            db.place_deref(FirstDeref, FirstPlace),
            db.call_arg(Call, SecondIndex, SecondValue),
            db.value_origin_of(SecondValue, SecondOrigin),
            db.place_within(SecondOrigin, FirstDeref),
            FirstIndex != SecondIndex, db.slot_name(FirstPlace, Name));
    DL_RULE(db.query,
            (Mid, Call, Fn, Start, FirstIndex, FirstPlace, FirstDeref,
             SecondIndex, SecondParam, SecondLevel, SecondRole, SecondValue,
             SecondOrigin, Name),
            db.err_mut_conflict(Mid, Name) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid),
            db.call_arg_place(Call, FirstIndex, FirstPlace),
            db.place_deref(FirstDeref, FirstPlace),
            db.call_arg(Call, SecondIndex, SecondValue),
            db.fn_param(Fn, SecondIndex, SecondParam),
            db.role_resolved(SecondParam, SecondLevel, SecondRole),
            SecondLevel == level0, SecondRole == mut_borrow_role,
            db.value_origin_of(SecondValue, SecondOrigin),
            db.place_within(SecondOrigin, FirstDeref),
            FirstIndex != SecondIndex, db.slot_name(FirstPlace, Name));

    // Call effects conflict with live loans into the affected storage.
    DL_RULE(db.query, (Mid, EffectPlace, Origin, L, Name, C0),
            db.err_mut_conflict(Mid, Name) <= db.call_read(Mid, EffectPlace),
            db.loan_place(L, Origin), db.loan_live_at(L, Mid),
            db.loan_kind(L, C0), db.place_overlap(EffectPlace, Origin),
            !db.loan_issue_at(L, Mid), db.slot_name(EffectPlace, Name),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, L, Name, C0),
            db.err_mut_conflict(Mid, Name) <= db.call_read(Mid, EffectPlace),
            db.slot_alias(Mid, EffectPlace, Origin), db.loan_place(L, Origin),
            db.loan_live_at(L, Mid), db.loan_kind(L, C0),
            !db.loan_issue_at(L, Mid), db.slot_name(EffectPlace, Name),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, Name),
            db.err_mut_conflict(Mid, Name) <= db.call_read(Mid, EffectPlace),
            db.call_mutable(Mid, Origin), db.place_overlap(EffectPlace, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(
        db.query, (Mid, EffectPlace, Origin, L, Name, C0),
        db.err_mut_conflict(Mid, Name) <= db.call_exclusive(Mid, EffectPlace),
        db.loan_place(L, Origin), db.loan_live_at(L, Mid), db.loan_kind(L, C0),
        db.place_overlap(EffectPlace, Origin), !db.loan_issue_at(L, Mid),
        db.slot_name(EffectPlace, Name), df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, L, Name, C0),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.loan_place(L, Origin), db.loan_live_at(L, Mid),
            db.loan_kind(L, C0), db.place_overlap(EffectPlace, Origin),
            !db.loan_issue_at(L, Mid), db.slot_name(EffectPlace, Name),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(
        db.query, (Mid, EffectPlace, Origin, L, Name, C0),
        db.err_mut_conflict(Mid, Name) <= db.call_exclusive(Mid, EffectPlace),
        db.slot_alias(Mid, EffectPlace, Origin), db.loan_place(L, Origin),
        db.loan_live_at(L, Mid), db.loan_kind(L, C0), !db.loan_issue_at(L, Mid),
        db.slot_name(EffectPlace, Name), df::datalog::Const({borrow_role})(C0));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, L, Name, C0),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.slot_alias(Mid, EffectPlace, Origin), db.loan_place(L, Origin),
            db.loan_live_at(L, Mid), db.loan_kind(L, C0),
            !db.loan_issue_at(L, Mid), db.slot_name(EffectPlace, Name),
            df::datalog::Const({mut_borrow_role})(C0));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.call_shared(Mid, Origin), db.place_overlap(EffectPlace, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.call_mutable(Mid, Origin), db.place_overlap(EffectPlace, Origin),
            db.slot_name(EffectPlace, Name));
}

} // namespace bchk
