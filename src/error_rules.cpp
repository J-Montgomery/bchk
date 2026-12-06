#include <datalog.hpp>

#include <algorithm>
#include <cctype>
#include <string>

#include "rules.hpp"
#include "schema.hpp"

namespace bchk {

void buildErrorRules(Database &db, Interner &interner) {
    const Sym level0 = interner.intern("level:0");
    const Sym system = interner.intern("system");
    const Sym summary_layer = interner.intern("summary");
    const Sym internal = interner.intern("internal");
    const Sym thread = interner.intern("thread");
    const Sym pointer_kind = interner.intern("pointer");
    const Sym union_kind = interner.intern("union");
    const Sym atomic_kind = interner.intern("atomic");
    const Sym form_local = interner.intern("local");
    const Sym form_parameter = interner.intern("parameter");
    const Sym form_static_local = interner.intern("static_local");
    const Sym form_declaration = interner.intern("declaration");
    const Sym form_tentative = interner.intern("tentative");
    const Sym form_definition = interner.intern("definition");
    const Sym form_field = interner.intern("field");
    const Sym owner_role = interner.intern("owner");
    const Sym borrow_role = interner.intern("borrow");
    const Sym mut_borrow_role = interner.intern("mut_borrow");
    const Sym uninitialized_value = interner.intern("uninitialized");
    const Sym null_label = interner.intern("null");
    const Sym init_null_state = interner.intern("null");
    const Sym return_target = interner.intern("return");
    const Sym reads_kind = interner.intern("reads");
    const Sym writes_kind = interner.intern("writes");
    const Sym drops_kind = interner.intern("drops");
    const Sym returns_kind = interner.intern("returns");
    const Sym unsequenced_kind = interner.intern("unsequenced");
    const Sym indeterminate_kind = interner.intern("indeterminate");
    const Sym array_kind = interner.intern("array");
    const Sym incomplete_kind = interner.intern("incomplete");
    const Sym zero_size = interner.intern("0");
    const Sym integral_to_pointer = interner.intern("IntegralToPointer");
    const Sym void_kind = interner.intern("void");
    const Sym record_kind = interner.intern("record");
    const Sym dest_role = interner.intern("dest");
    const Sym src_role = interner.intern("src");
    const Sym value_role = interner.intern("value");
    const Sym size_role = interner.intern("size");
    const Sym byte_copy_kind = interner.intern("copy");
    const Sym byte_fill_kind = interner.intern("fill");
    const Sym zero_literal = interner.intern("0");
    const Sym function_kind = interner.intern("function");
    const Sym form_extern_inline = interner.intern("extern_inline_definition");
    const Sym complete_false = interner.intern("false");
    const Sym external_linkage = interner.intern("external");
    const Sym literal_storage = interner.intern("literal");
    const Sym init_live_state = interner.intern("live");

    auto is_dynamic_index = [&interner](Sym index) {
        const std::string text(interner.lookup(index));
        return text.empty() ||
               std::any_of(text.begin(), text.end(), [](unsigned char c) {
                   return std::isdigit(c) == 0;
               });
    };

    DL_RULE(db.query, (Entity, Level, Role),
            db.role_declared(Entity, Level) <=
                db.pointer_role(Entity, Level, Role));
    DL_RULE(db.query, (Entity, Level, Role),
            db.role_resolved(Entity, Level, Role) <=
                db.pointer_role(Entity, Level, Role));
    DL_RULE(db.query, (Entity, Level, Type, Outer, Role),
            db.role_resolved(Entity, Level, Role) <=
                db.pointer_level(Entity, Level, Type),
            db.level_succ(Level, Outer), db.role_resolved(Entity, Outer, Role),
            !db.role_declared(Entity, Level));
    DL_RULE(db.query, (Entity, Level, Role),
            db.role_present(Entity, Level) <=
                db.role_resolved(Entity, Level, Role));
    DL_RULE(db.query, (Entity, Level, First, Second),
            db.role_conflict(Entity, Level) <=
                db.pointer_role(Entity, Level, First),
            db.pointer_role(Entity, Level, Second),
            First != Second);

    DL_RULE(db.query, (Entity, Prov),
            db.user_decl(Entity) <= db.decl_provenance(Entity, Prov),
            Prov != system);
    DL_RULE(db.query, (Entity, Prov),
            db.checked_decl(Entity) <= db.decl_provenance(Entity, Prov),
            Prov != summary_layer);
    DL_RULE(db.query, (Entity, Form),
            db.role_required(Entity) <= db.decl_form(Entity, Form),
            db.user_decl(Entity), df::datalog::Member(Form, {form_local, form_parameter, form_static_local, form_declaration, form_tentative, form_definition, form_field}));
    DL_RULE(db.query, (Fn, Entity),
            db.role_required(Entity) <= db.fn_return_entity(Fn, Entity),
            db.user_decl(Fn));

    DL_RULE(db.query, (Entity, Level, Type, Point, Name),
            db.err_ptr_missing_role(Point, Name) <=
                db.pointer_level(Entity, Level, Type),
            db.role_required(Entity), db.decl_point(Entity, Point),
            db.decl_name(Entity, Name),
            Level == level0,
            !db.role_present(Entity, Level));
    DL_RULE(db.query, (Entity, Level, Point, Name),
            db.err_role_conflict(Point, Name) <=
                db.role_conflict(Entity, Level),
            db.decl_point(Entity, Point), db.decl_name(Entity, Name));

    DL_RULE(db.query, (Type, Kind),
            db.contains_pointer(Type) <= db.type_kind(Type, Kind),
            Kind == pointer_kind);
    DL_RULE(db.query, (Type, Child),
            db.contains_pointer(Type) <= db.type_pointee(Type, Child),
            db.contains_pointer(Child));
    DL_RULE(db.query, (Type, Child),
            db.contains_pointer(Type) <= db.type_element(Type, Child),
            db.contains_pointer(Child));
    DL_RULE(db.query, (Type, Field, FieldType),
            db.contains_pointer(Type) <= db.type_field(Type, Field, FieldType),
            db.contains_pointer(FieldType));
    DL_RULE(db.query, (Type, Result),
            db.contains_pointer(Type) <= db.type_fn_result(Type, Result),
            db.contains_pointer(Result));
    DL_RULE(db.query, (Type, Index, Param),
            db.contains_pointer(Type) <= db.type_fn_param(Type, Index, Param),
            db.contains_pointer(Param));

    DL_RULE(db.query, (Type, Kind),
            db.banned_type(Type) <= db.type_kind(Type, Kind),
            db.contains_pointer(Type),
            df::datalog::Member(Kind, {union_kind, atomic_kind}));
    DL_RULE(db.query, (Type, Child),
            db.banned_type(Type) <= db.type_pointee(Type, Child),
            db.banned_type(Child));
    DL_RULE(db.query, (Type, Child),
            db.banned_type(Type) <= db.type_element(Type, Child),
            db.banned_type(Child));
    DL_RULE(db.query, (Type, Field, FieldType),
            db.banned_type(Type) <= db.type_field(Type, Field, FieldType),
            db.banned_type(FieldType));
    DL_RULE(db.query, (Type, Result),
            db.banned_type(Type) <= db.type_fn_result(Type, Result),
            db.banned_type(Result));
    DL_RULE(db.query, (Type, Index, Param),
            db.banned_type(Type) <= db.type_fn_param(Type, Index, Param),
            db.banned_type(Param));

    DL_RULE(db.query, (Type, Kind, Point, Name),
            db.err_banned_decl(Point, Name) <= db.type_decl(Type, Point, Name),
            db.type_kind(Type, Kind), db.contains_pointer(Type),
            df::datalog::Member(Kind, {union_kind, atomic_kind}));
    DL_RULE(db.query, (Point, Name),
            db.err_banned_decl(Point, Name) <=
                db.banned_declaration(Point, Name));
    DL_RULE(db.query, (Entity, Type, Point, Name),
            db.err_banned_decl(Point, Name) <=
                db.decl_adjusted_type(Entity, Type),
            db.user_decl(Entity), db.banned_type(Type),
            db.decl_point(Entity, Point), db.decl_name(Entity, Name));
    DL_RULE(db.query, (Entity, Type, Point, Name),
            db.err_banned_decl(Point, Name) <=
                db.decl_written_type(Entity, Type),
            db.user_decl(Entity), db.banned_type(Type),
            db.decl_point(Entity, Point), db.decl_name(Entity, Name));
    DL_RULE(db.query, (Place, Kind, Point, Name),
            db.err_banned_decl(Point, Name) <= db.place_storage(Place, Kind),
            db.user_decl(Place), db.decl_point(Place, Point),
            db.decl_name(Place, Name),
            Kind == thread);
    DL_RULE(db.query, (Type, Point, Name, Field, FieldType, Kind, Size,
                      ArrayKind),
            db.err_banned_decl(Point, Name) <=
                db.type_decl(Type, Point, Name),
            db.type_field(Type, Field, FieldType),
            db.type_kind(FieldType, Kind),
            Kind == array_kind,
            db.type_array_size(FieldType, Size, ArrayKind),
            ArrayKind == incomplete_kind,
            db.contains_pointer(FieldType));
    DL_RULE(db.query, (Type, Point, Name, Field, FieldType, Kind, Size,
                      ArrayKind),
            db.err_banned_decl(Point, Name) <=
                db.type_decl(Type, Point, Name),
            db.type_field(Type, Field, FieldType),
            db.type_kind(FieldType, Kind),
            Kind == array_kind,
            db.type_array_size(FieldType, Size, ArrayKind),
            Size == zero_size,
            db.contains_pointer(FieldType));

    DL_RULE(db.query, (Fn, Index, Place, Level, Type),
            db.needs_contract(Fn) <= db.fn_param(Fn, Index, Place),
            db.pointer_level(Place, Level, Type),
            Level == level0,
            !db.role_present(Place, Level));
    DL_RULE(db.query, (Fn, Ret, Level, Type),
            db.needs_contract(Fn) <= db.fn_return_entity(Fn, Ret),
            db.pointer_level(Ret, Level, Type),
            Level == level0,
            !db.role_present(Ret, Level));

    DL_RULE(db.query, (Call, Fn, Point),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
            db.needs_contract(Fn));
    DL_RULE(db.query, (Call, Fn, Point, Linkage),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
            db.fn_linkage(Fn, Linkage),
            Linkage == internal);
    DL_RULE(db.query, (Call, Fn, Point, Prov),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
            db.decl_provenance(Fn, Prov),
            Prov == system,
            !db.has_summary(Fn));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Ret, Level, Role, Name),
            db.err_unbound_ptr(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.fn_return_entity(Fn, Ret),
            db.role_resolved(Ret, Level, Role),
            Level == level0,
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
            !db.return_has_source(Fn), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Arg, Origin, End, Cur,
                      Name),
            db.err_retain_short(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.fn_retain(Fn, Index), db.call_arg(Call, Index, Arg),
            db.value_origin_of(Arg, Origin), db.lifetime_end(Origin, End),
            db.point_fn(Mid, Cur), db.after_call(Mid, End),
            !db.fn_exit(Cur, End), !db.body_end_ok(Cur, End),
            db.slot_name(Origin, Name));
    DL_RULE(db.query, (End, Temp, Value, Call, Fn, Start, Name),
            db.err_leak(End, Name) <= db.lifetime_end(Temp, End),
            db.value_temp(Value, Temp), db.alloc_result(Value),
            db.value_call(Value, Call), db.fn_call(Call, Fn, Start),
            db.decl_name(Fn, Name), !db.consumed_owner(Value),
            !db.exit_context(End));
    DL_RULE(db.query, (Fn, End, Before, Place, Root, Value, Form, Name),
            db.err_leak(End, Name) <= db.lifetime_end(Root, End),
            db.point_fn(Before, Fn),
            db.flow_edge(Before, End), db.place_within(Place, Root),
            db.decl_form(Root, Form),
            df::datalog::Member(Form, {form_local, form_parameter}), db.owner_place(Place),
            db.slot_holds(Before, Place, Value), db.alloc_value(Value),
            db.unmoved_before(Before, Place),
            !db.moved_target(Before, Place),
            !db.null_edge(Before, End, Place),
            !db.returned_place(Fn, Before, Place),
            db.slot_name(Place, Name), !db.exit_context(End));
    DL_RULE(db.query, (Fn, Point, Place, Root, Value, Form, Name),
            db.err_leak(Point, Name) <= db.return_point(Point),
            db.point_fn(Point, Fn),
            db.place_within(Place, Root), db.decl_form(Root, Form),
            df::datalog::Member(Form, {form_local, form_parameter}),
            db.live_before(Point, Place), db.owner_place(Place),
            db.slot_holds(Point, Place, Value), db.alloc_value(Value),
            db.unmoved_before(Point, Place),
            !db.moved_target(Point, Place),
            !db.returned_place(Fn, Point, Place),
            db.slot_name(Place, Name), !db.exit_context(Point));
    DL_RULE(db.query, (Fn, Point, Place, Root, Value, Form, Name),
            db.err_leak(Point, Name) <= db.fn_exit(Fn, Point),
            db.place_within(Place, Root), db.decl_form(Root, Form),
            df::datalog::Member(Form, {form_local, form_parameter}),
            db.live_before(Point, Place), db.owner_place(Place),
            db.slot_holds(Point, Place, Value), db.alloc_value(Value),
            db.unmoved_before(Point, Place),
            !db.moved_target(Point, Place),
            db.slot_name(Place, Name), !db.exit_context(Point));
    DL_RULE(db.query, (Point, Call, Fn, Start, Type, TypeField, Name),
            db.err_leak(Point, Name) <= db.discarded_call(Call, Point),
            db.fn_call(Call, Fn, Start), db.fn_return_type(Fn, Type),
            db.owning_field(Type, TypeField),
            db.decl_name(Fn, Name), !db.exit_context(Point));
    DL_RULE(db.query, (Point, Slot, Value, Name),
            db.err_double_free(Point, Name) <=
                db.event_load(Point, Slot, Value), db.released_load(Point, Slot),
            db.known_place(Slot), db.pointer_slot(Slot),
            db.consumed_owner(Value), db.slot_name(Slot, Name));

    DL_RULE(db.query, (Point, Fn),
            db.exit_context(Point) <= db.point_fn(Point, Fn), db.fn_exits(Fn));
    DL_RULE(db.query, (Point, Fn),
            db.entry_context(Point) <= db.point_fn(Point, Fn), db.fn_enters(Fn));
    DL_RULE(db.query, (Point, Call, Fn, Start),
            db.terminates_at(Point) <= db.fn_call(Call, Fn, Start),
            db.fn_exits(Fn), db.call_noreturn(Call),
            db.value_point(Call, Point));
    DL_RULE(db.query, (From, To),
            db.exit_edge(From, To) <= db.terminates_at(From),
            db.cfg_edge(From, To));
    DL_RULE(db.query, (From, To),
            db.flow_edge(From, To) <= db.cfg_edge(From, To),
            !db.exit_edge(From, To), !db.declarator_init_order(From, To));
    DL_RULE(db.query, (From, To),
            db.flow_edge(From, To) <= db.eval_edge(From, To));
    DL_RULE(db.query, (Seed, To, Call, Fn, Start, Index, Arg),
            db.after_call(Seed, To) <= db.value_point(Call, Seed),
            db.fn_call(Call, Fn, Start), db.fn_retain(Fn, Index),
            db.call_arg(Call, Index, Arg), db.flow_edge(Seed, To));
    DL_RULE(db.query, (Seed, To, Call, Fn, Start, Source, Target, Param, Level,
                      Role),
            db.after_call(Seed, To) <= db.value_point(Call, Seed),
            db.fn_call(Call, Fn, Start),
            db.effective_bound(Fn, Source, Target),
            db.fn_param(Fn, Source, Param),
            db.role_resolved(Param, Level, Role), Level == level0,
            Role == mut_borrow_role, db.call_arg_address(Call, Target),
            db.flow_edge(Seed, To));
    DL_RULE(db.query, (Seed, To, From),
            db.after_call(Seed, To) <= db.after_call(Seed, From),
            db.flow_edge(From, To));
    DL_RULE(db.query, (Fn, Entry, Begin, Scope, End),
            db.fn_body_end(Fn, End) <= db.fn_entry(Fn, Entry),
            db.flow_edge(Entry, Begin), db.scope_begin(Begin, Scope),
            db.scope_end(End, Scope));
    DL_RULE(db.query, (Fn, End),
            db.body_end_ok(Fn, End) <= db.fn_body_end(Fn, End));
    DL_RULE(db.query, (Fn, End, Last),
            db.body_end_ok(Fn, End) <= db.flow_edge(End, Last),
            db.fn_body_end(Fn, Last));
    DL_RULE(db.query, (Exit, Fn),
            db.reaches_exit(Exit) <= db.fn_exit(Fn, Exit));
    DL_RULE(db.query, (Point, Next, Value),
            db.noreturn_edge(Point, Next) <= db.value_point(Value, Point),
            db.call_noreturn(Value), db.cfg_edge(Point, Next));
    DL_RULE(db.query, (Point, Next),
            db.reaches_exit(Point) <= db.cfg_edge(Point, Next),
            db.reaches_exit(Next), !db.noreturn_edge(Point, Next));
    DL_RULE(db.query, (Exit, Fn),
            db.fall_through(Exit) <= db.fn_exit(Fn, Exit));
    DL_RULE(db.query, (Point, Fn, Value),
            db.return_point(Point) <= db.event_return(Fn, Point, Value));
    DL_RULE(db.query, (Point, Next),
            db.fall_through(Point) <= db.cfg_edge(Point, Next),
            db.fall_through(Next), !db.noreturn_edge(Point, Next),
            !db.return_point(Point));

    DL_RULE(db.query, (Place, Kind),
            db.known_place(Place) <= db.place_storage(Place, Kind));
    DL_RULE(db.query, (Place), db.known_place(Place) <= db.global_var(Place));
    DL_RULE(db.query, (Child, Base, Field),
            db.known_place(Child) <= db.place_field(Child, Base, Field),
            db.known_place(Base));
    DL_RULE(db.query, (Child, Base, Index),
            db.known_place(Child) <= db.place_index(Child, Base, Index),
            db.known_place(Base));
    DL_RULE(db.query, (Child, Base),
            db.known_place(Child) <= db.place_deref(Child, Base),
            db.known_place(Base));
    DL_RULE(db.query, (Place, Type, Kind),
            db.union_place(Place) <= db.place_type(Place, Type),
            db.type_kind(Type, Kind),
            Kind == union_kind);

    DL_RULE(db.query, (Child, Parent, Field),
            db.place_contains(Child, Parent) <=
                db.place_field(Child, Parent, Field));
    DL_RULE(db.query, (Child, Parent, Index),
            db.place_contains(Child, Parent) <=
                db.place_index(Child, Parent, Index));
    DL_RULE(db.query, (Grand, Parent, Child, Field),
            db.place_contains(Grand, Parent) <=
                db.place_contains(Child, Parent),
            db.place_field(Grand, Child, Field));
    DL_RULE(db.query, (Grand, Parent, Child, Index),
            db.place_contains(Grand, Parent) <=
                db.place_contains(Child, Parent),
            db.place_index(Grand, Child, Index));
    DL_RULE(db.query, (Fn, Point, Place),
            db.returned_place(Fn, Point, Place) <=
                db.event_return_place(Fn, Point, Place));
    DL_RULE(db.query, (Fn, Point, Child, Parent),
            db.returned_place(Fn, Point, Child) <=
                db.returned_place(Fn, Point, Parent),
                db.place_contains(Child, Parent));

    DL_RULE(db.query, (Place, Base, Index),
            db.indexed_path(Place, Base) <=
                db.place_index(Place, Base, Index));
    DL_RULE(db.query, (Place, Base, Middle, Field),
            db.indexed_path(Place, Base) <=
                db.place_field(Middle, Base, Field),
            db.indexed_path(Place, Middle));
    DL_RULE(db.query, (Place, Base, Middle),
            db.indexed_path(Place, Base) <=
                db.indexed_path(Middle, Base),
            db.place_contains(Place, Middle));

    DL_RULE(db.query, (Place, Base),
            db.deref_base(Place, Base) <= db.place_deref(Place, Base));
    DL_RULE(db.query, (Child, Parent, Field, Base),
            db.deref_base(Child, Base) <=
                db.place_field(Child, Parent, Field),
            db.deref_base(Parent, Base));
    DL_RULE(db.query, (Child, Parent, Index, Base),
            db.deref_base(Child, Base) <=
                db.place_index(Child, Parent, Index),
            db.deref_base(Parent, Base));

    DL_RULE(db.query, (Deref, Slot),
            db.under_deref(Deref, Slot) <= db.place_deref(Deref, Slot));
    DL_RULE(db.query, (Child, Parent, Field, Slot),
            db.under_deref(Child, Slot) <=
                db.place_field(Child, Parent, Field),
            db.under_deref(Parent, Slot));
    DL_RULE(db.query, (Child, Parent, Index, Slot),
            db.under_deref(Child, Slot) <=
                db.place_index(Child, Parent, Index),
            db.under_deref(Parent, Slot));
    DL_RULE(db.query, (Child, Parent, Slot),
            db.under_deref(Child, Slot) <= db.place_deref(Child, Parent),
            db.under_deref(Parent, Slot));

    DL_RULE(db.query, (Place, Base, Index),
            db.place_weak(Place) <= db.place_index(Place, Base, Index),
            df::datalog::where<Index>(is_dynamic_index));

    DL_RULE(db.query, (Place), db.place_overlap(Place, Place) <=
                                     db.known_place(Place));
    DL_RULE(db.query, (First, Second),
            db.place_overlap(First, Second) <=
                db.place_contains(First, Second));
    DL_RULE(db.query, (First, Second),
            db.place_overlap(First, Second) <=
                db.place_contains(Second, First));
    DL_RULE(db.query, (Child, Base, Point, Origin),
            db.place_overlap(Child, Origin) <= db.place_deref(Child, Base),
            db.slot_alias(Point, Base, Origin));
    DL_RULE(db.query, (Child, Base, Point, Origin),
            db.place_overlap(Origin, Child) <= db.place_deref(Child, Base),
            db.slot_alias(Point, Base, Origin));
    DL_RULE(db.query, (Place),
            db.place_within(Place, Place) <= db.known_place(Place));
    DL_RULE(db.query, (Child, Parent),
            db.place_within(Child, Parent) <= db.place_contains(Child, Parent));
    DL_RULE(db.query, (Place),
            db.read_reach(Place, Place) <= db.known_place(Place));
    DL_RULE(db.query, (Child, Parent),
            db.read_reach(Child, Parent) <= db.place_contains(Child, Parent));
    DL_RULE(db.query, (Child, Parent),
            db.read_reach(Child, Parent) <= db.place_deref(Child, Parent));
    DL_RULE(db.query, (Grand, Parent, Root),
            db.read_reach(Grand, Root) <=
                db.place_contains(Grand, Parent),
                db.read_reach(Parent, Root));
    DL_RULE(db.query, (Grand, Parent, Root),
            db.read_reach(Grand, Root) <=
                db.place_deref(Grand, Parent),
                db.read_reach(Parent, Root));
    DL_RULE(db.query, (First, Second, Base, FirstField, SecondField),
            db.union_view(First, Second) <=
                db.place_field(First, Base, FirstField),
            db.place_field(Second, Base, SecondField),
            db.union_place(Base),
            First != Second);
    DL_RULE(db.query, (First, Second, FirstView, SecondView),
            db.place_overlap(First, Second) <=
                db.place_within(First, FirstView),
            db.place_within(Second, SecondView),
            db.union_view(FirstView, SecondView));
    DL_RULE(db.query, (First, Second, FirstView, SecondView),
            db.place_overlap(Second, First) <=
                db.place_within(First, FirstView),
            db.place_within(Second, SecondView),
            db.union_view(FirstView, SecondView));
    DL_RULE(db.query, (First, Second, Base, FirstField, SecondField),
            db.place_overlap(First, Second) <=
                db.place_field(First, Base, FirstField),
            db.place_field(Second, Base, SecondField),
            db.union_place(Base),
            FirstField != SecondField);
    DL_RULE(db.query, (First, Second, Base, FirstField, SecondField),
            db.place_overlap(Second, First) <=
                db.place_field(First, Base, FirstField),
            db.place_field(Second, Base, SecondField),
            db.union_place(Base),
            FirstField != SecondField);
    DL_RULE(db.query, (First, Second, Base, FirstIndex, SecondIndex),
            db.place_overlap(First, Second) <=
                db.place_index(First, Base, FirstIndex),
            db.place_index(Second, Base, SecondIndex),
            df::datalog::where<FirstIndex>(is_dynamic_index));
    DL_RULE(db.query, (First, Second, Base, FirstIndex, SecondIndex),
            db.place_overlap(Second, First) <=
                db.place_index(First, Base, FirstIndex),
            db.place_index(Second, Base, SecondIndex),
            df::datalog::where<SecondIndex>(is_dynamic_index));

    DL_RULE(db.query, (Value, Parent, Index),
            db.operand_within(Value, Parent) <=
                db.operand(Parent, Value, Index));
    DL_RULE(db.query, (Value, Parent, Mid, Index),
            db.operand_within(Value, Parent) <=
                db.operand(Parent, Mid, Index),
            db.operand_within(Value, Mid));
    DL_RULE(db.query, (Parent, Child, Point, Index),
            db.seq_point(Parent, Child, Point) <=
                db.operand(Parent, Child, Index),
            db.value_point(Child, Point));
    DL_RULE(db.query, (Parent, Child, Value, Point, Index),
            db.seq_point(Parent, Child, Point) <=
                db.operand(Parent, Child, Index),
            db.operand_within(Value, Child), db.value_point(Value, Point));
    DL_RULE(db.query, (Point, Place, Value),
            db.write_at(Point, Place) <= db.event_store(Point, Place, Value));
    DL_RULE(db.query, (Point, Place),
            db.write_at(Point, Place) <= db.move_source(Point, Place));
    DL_RULE(db.query, (Point, Place, Value),
            db.access_at(Point, Place) <= db.event_load(Point, Place, Value));

    DL_RULE(db.query, (Place, Level, Role),
            db.owner_place(Place) <= db.role_resolved(Place, Level, Role),
            Level == level0,
            Role == owner_role);
    DL_RULE(db.query, (Place, Base, Field, Level, Role),
            db.owner_place(Place) <= db.place_field(Place, Base, Field),
            db.role_resolved(Field, Level, Role),
            Level == level0,
            Role == owner_role);
    DL_RULE(db.query, (Place, Base, Index),
            db.owner_place(Place) <= db.place_index(Place, Base, Index),
            db.owner_place(Base));
    DL_RULE(db.query, (Place, Level, Role),
            db.borrow_place(Place) <= db.role_resolved(Place, Level, Role),
            Level == level0,
            Role == borrow_role);
    DL_RULE(db.query, (Place, Base, Field, Level, Role),
            db.borrow_place(Place) <= db.place_field(Place, Base, Field),
            db.role_resolved(Field, Level, Role),
            Level == level0,
            Role == borrow_role);
    DL_RULE(db.query, (Place, Base, Index),
            db.borrow_place(Place) <= db.place_index(Place, Base, Index),
            db.borrow_place(Base));
    DL_RULE(db.query, (Place, Level, Role),
            db.mut_borrow_place(Place) <= db.role_resolved(Place, Level, Role),
            Level == level0,
            Role == mut_borrow_role);
    DL_RULE(db.query, (Place, Base, Field, Level, Role),
            db.mut_borrow_place(Place) <= db.place_field(Place, Base, Field),
            db.role_resolved(Field, Level, Role),
            Level == level0,
            Role == mut_borrow_role);
    DL_RULE(db.query, (Place, Base, Index),
            db.mut_borrow_place(Place) <= db.place_index(Place, Base, Index),
            db.mut_borrow_place(Base));
    DL_RULE(db.query, (Place, Role, Base, Outer, Type, Inner),
            db.place_pointee_role(Place, Role) <=
                db.place_deref(Place, Base),
            db.pointer_level(Base, Outer, Type),
            db.level_succ(Inner, Outer),
            db.role_resolved(Base, Inner, Role));
    DL_RULE(db.query, (Place, Role),
            db.owner_place(Place) <= db.place_pointee_role(Place, Role),
            Role == owner_role);
    DL_RULE(db.query, (Place, Role),
            db.borrow_place(Place) <= db.place_pointee_role(Place, Role),
            Role == borrow_role);
    DL_RULE(db.query, (Place, Role),
            db.mut_borrow_place(Place) <= db.place_pointee_role(Place, Role),
            Role == mut_borrow_role);
    DL_RULE(db.query, (Place, Base),
            db.shared_view(Place) <= db.place_deref(Place, Base),
            db.borrow_place(Base));
    DL_RULE(db.query, (Place, Base),
            db.shared_view(Place) <= db.place_deref(Place, Base),
            db.shared_view(Base));
    DL_RULE(db.query, (Deref, Slot),
            db.owner_subtree(Deref, Slot) <= db.place_deref(Deref, Slot),
            db.owner_place(Slot));
    DL_RULE(db.query, (Child, Parent, Field, Slot),
            db.owner_subtree(Child, Slot) <=
                db.place_field(Child, Parent, Field),
            db.owner_subtree(Parent, Slot), db.owner_place(Child));
    DL_RULE(db.query, (Child, Parent, Index, Slot),
            db.owner_subtree(Child, Slot) <=
                db.place_index(Child, Parent, Index),
            db.owner_subtree(Parent, Slot), db.owner_place(Child));
    DL_RULE(db.query, (Child, Parent, Slot),
            db.owner_subtree(Child, Slot) <= db.place_deref(Child, Parent),
            db.owner_subtree(Parent, Slot));

    DL_RULE(db.query, (Point, Place, Value),
            db.strong_at(Point, Place) <= db.event_bind(Point, Place, Value));
    DL_RULE(db.query, (Point, Place, Value),
            db.strong_at(Point, Place) <= db.event_store(Point, Place, Value),
            !db.place_weak(Place));
    DL_RULE(db.query, (Point, Place),
            db.strong_at(Point, Place) <= db.lifetime_end(Place, Point));
    DL_RULE(db.query, (Point, Child, Parent, Value),
            db.strong_at(Point, Child) <= db.event_bind(Point, Parent, Value),
            db.place_contains(Child, Parent));
    DL_RULE(db.query, (Point, Child, Parent),
            db.strong_at(Point, Child) <= db.lifetime_end(Parent, Point),
            db.place_contains(Child, Parent));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, State),
            db.strong_at(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_init(Fn, Index, State), db.call_store_place(Call, Index, Place),
            db.tracked_place(Place));
    DL_RULE(db.query, (Fn, Entry, Index, Place, Deref, State),
            db.uninit_after(Entry, Deref) <= db.fn_entry(Fn, Entry),
            db.effective_init(Fn, Index, State), db.fn_param(Fn, Index, Place),
            db.place_deref(Deref, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Base, Place),
            db.strong_at(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.fn_invalidate(Fn, Index),
            db.call_arg_place(Call, Index, Base),
            db.indexed_path(Place, Base));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Base, Point, Place),
            db.strong_at(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.fn_invalidate(Fn, Index), db.call_arg(Call, Index, Value),
            db.value_decay(Value, Base, Point), db.indexed_path(Place, Base));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Base, Point, Place),
            db.strong_at(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.fn_invalidate(Fn, Index), db.call_arg(Call, Index, Value),
            db.value_addr(Value, Base, Point), db.indexed_path(Place, Base));

    DL_RULE(db.query, (Point, Slot, Value, Deref, Child),
            db.strong_at(Point, Child) <=
                db.event_bind(Point, Slot, Value), db.pointer_slot(Slot),
                !db.place_weak(Slot), db.place_deref(Deref, Slot),
                db.place_within(Child, Deref), db.owner_token(Value));
    DL_RULE(db.query, (Point, Slot, Value, Deref, Child),
            db.strong_at(Point, Child) <=
                db.event_store(Point, Slot, Value), db.pointer_slot(Slot),
                !db.place_weak(Slot), db.place_deref(Deref, Slot),
                db.place_within(Child, Deref), db.owner_token(Value));
    DL_RULE(db.query, (Point, Slot, Value, Deref, Child),
            db.uninit_after(Point, Child) <=
                db.event_bind(Point, Slot, Value), db.pointer_slot(Slot),
                !db.place_weak(Slot), db.place_deref(Deref, Slot),
                db.place_within(Child, Deref), db.pointer_slot(Child),
                db.fresh_uninit(Value));
    DL_RULE(db.query, (Point, Slot, Value, Deref, Child),
            db.uninit_after(Point, Child) <=
                db.event_store(Point, Slot, Value), db.pointer_slot(Slot),
                !db.place_weak(Slot), db.place_deref(Deref, Slot),
                db.place_within(Child, Deref), db.pointer_slot(Child),
                db.fresh_uninit(Value));
    DL_RULE(db.query, (Point, Slot, Value, Deref, Child),
            db.live_after(Point, Child) <=
                db.event_bind(Point, Slot, Value), db.pointer_slot(Slot),
                !db.place_weak(Slot), db.place_deref(Deref, Slot),
                db.place_within(Child, Deref), db.null_alloc(Value));
    DL_RULE(db.query, (Point, Slot, Value, Deref, Child),
            db.live_after(Point, Child) <=
                db.event_store(Point, Slot, Value), db.pointer_slot(Slot),
                !db.place_weak(Slot), db.place_deref(Deref, Slot),
                db.place_within(Child, Deref), db.null_alloc(Value));
    DL_RULE(db.query, (Point, Slot, Value, Deref, Child, Null),
            db.slot_holds(Point, Child, Null) <=
                db.event_bind(Point, Slot, Value), db.pointer_slot(Slot),
                !db.place_weak(Slot), db.place_deref(Deref, Slot),
                db.place_within(Child, Deref), db.pointer_slot(Child),
                db.null_alloc(Value), db.null_value(Null),
                db.tracked_place(Child));
    DL_RULE(db.query, (Point, Slot, Value, Deref, Child, Null),
            db.slot_holds(Point, Child, Null) <=
                db.event_store(Point, Slot, Value), db.pointer_slot(Slot),
                !db.place_weak(Slot), db.place_deref(Deref, Slot),
                db.place_within(Child, Deref), db.pointer_slot(Child),
                db.null_alloc(Value), db.null_value(Null));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Child, State),
            db.strong_at(Mid, Child) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.effective_init(Fn, Index, State),
                db.call_store_place(Call, Index, Place),
                db.place_within(Child, Place),
                State == init_null_state);
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Child, State),
            db.live_after(Mid, Child) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.effective_init(Fn, Index, State),
                db.call_store_place(Call, Index, Place),
                db.place_within(Child, Place),
                State == init_null_state);
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Child, State, Null),
            db.slot_holds(Mid, Child, Null) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.effective_init(Fn, Index, State),
                db.call_store_place(Call, Index, Place),
                db.place_within(Child, Place), db.pointer_slot(Child),
                State == init_null_state,
                db.null_value(Null));

    DL_RULE(db.query, (Point, Place),
            db.live_after(Point, Place) <= db.live_before(Point, Place),
            !db.strong_at(Point, Place));
    DL_RULE(db.query, (Point, Place),
            db.uninit_after(Point, Place) <= db.uninit_before(Point, Place),
            !db.strong_at(Point, Place));
    DL_RULE(db.query, (Point, Place),
            db.moved_after(Point, Place) <= db.moved_before(Point, Place),
            !db.strong_at(Point, Place));
    DL_RULE(db.query, (Point, Place),
            db.ended_after(Point, Place) <= db.ended_before(Point, Place),
            !db.strong_at(Point, Place));
    DL_RULE(db.query, (Value, Label),
            db.uninit_value(Value) <= db.value_const(Value, Label),
            Label == uninitialized_value);
    DL_RULE(db.query, (Point, Place, Value),
            db.live_after(Point, Place) <= db.event_bind(Point, Place, Value),
            db.tracked_place(Place), !db.uninit_value(Value));
    DL_RULE(db.query, (Point, Place, Value),
            db.uninit_after(Point, Place) <= db.event_bind(Point, Place, Value),
            db.uninit_value(Value), !db.assume_init(Place));
    DL_RULE(db.query, (Point, Child, Parent, Value),
            db.uninit_after(Point, Child) <=
                db.event_bind(Point, Parent, Value),
            db.place_contains(Child, Parent), db.uninit_value(Value),
            !db.assume_init(Child));
    DL_RULE(db.query, (Point, Place, Value),
            db.live_after(Point, Place) <= db.event_bind(Point, Place, Value),
            db.tracked_place(Place), db.uninit_value(Value),
            db.assume_init(Place));
    DL_RULE(db.query, (Point, Place, Value),
            db.live_after(Point, Place) <= db.event_store(Point, Place, Value),
            db.tracked_place(Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, State),
            db.live_after(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_init(Fn, Index, State), db.call_store_place(Call, Index, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place),
            db.live_after(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_may_init(Fn, Index), db.call_store_place(Call, Index, Place),
            db.tracked_place(Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Value, State),
            db.slot_holds(Mid, Place, Value) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_init(Fn, Index, State), db.call_store_place(Call, Index, Place),
            db.call_init_value(Call, Index, Value),
            State != init_null_state, db.tracked_place(Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Value),
            db.slot_holds(Mid, Place, Value) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_may_init(Fn, Index), db.call_store_place(Call, Index, Place),
            db.call_init_value(Call, Index, Value),
            db.tracked_place(Place));
    DL_RULE(db.query, (Point, Place),
            db.ended_after(Point, Place) <= db.lifetime_end(Place, Point));
    DL_RULE(db.query, (Point, Child, Parent),
            db.ended_after(Point, Child) <= db.lifetime_end(Parent, Point),
            db.place_contains(Child, Parent));
    DL_RULE(db.query, (Point, Place, From),
            db.live_before(Point, Place) <= db.flow_edge(From, Point),
            db.live_after(From, Place));
    DL_RULE(db.query, (Point, Place, From),
            db.uninit_before(Point, Place) <= db.flow_edge(From, Point),
            db.uninit_after(From, Place));
    DL_RULE(db.query, (Point, Place, From),
            db.moved_before(Point, Place) <= db.flow_edge(From, Point),
            db.moved_after(From, Place));
    DL_RULE(db.query, (Point, Slot, From),
            db.caller_moved_before(Point, Slot) <= db.flow_edge(From, Point),
            db.caller_moved_after(From, Slot));
    DL_RULE(db.query, (Point, Place, From),
            db.unmoved_before(Point, Place) <= db.flow_edge(From, Point),
            db.unmoved_after(From, Place));
    DL_RULE(db.query, (Point, Place),
            db.unmoved_after(Point, Place) <= db.strong_at(Point, Place),
            !db.moved_target(Point, Place));
    DL_RULE(db.query, (Point, Place),
            db.unmoved_after(Point, Place) <= db.unmoved_before(Point, Place),
            !db.moved_target(Point, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place),
            db.unmoved_after(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.effective_may_init(Fn, Index), db.call_store_place(Call, Index, Place),
                db.owner_place(Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place),
            db.unmoved_before(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.effective_may_init(Fn, Index), db.call_store_place(Call, Index, Place),
                db.owner_place(Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, State),
            db.unmoved_before(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.effective_init(Fn, Index, State), db.call_store_place(Call, Index, Place),
                db.owner_place(Place));
    DL_RULE(db.query, (Point, Place, Value),
            db.init_store(Point, Place) <= db.event_store(Point, Place, Value),
            db.uninit_before(Point, Place), !db.live_before(Point, Place));
    DL_RULE(db.query, (Point, Place, Value),
            db.init_store(Point, Place) <= db.event_store(Point, Place, Value),
            db.moved_before(Point, Place), !db.live_before(Point, Place));
    DL_RULE(db.query, (Fn, Entry, Place, Value, Child),
            db.unmoved_after(Entry, Child) <= db.fn_entry(Fn, Entry),
            db.param_entry(Place, Fn, Entry), db.param_value(Place, Value),
            db.place_within(Child, Place), db.owner_place(Child));
    DL_RULE(db.query, (Fn, Entry, Place, Value, Child),
            db.unmoved_before(Entry, Child) <= db.fn_entry(Fn, Entry),
            db.param_entry(Place, Fn, Entry), db.param_value(Place, Value),
            db.place_within(Child, Place), db.owner_place(Child));
    DL_RULE(db.query, (Point, Place),
            db.moved_target(Point, Place) <= db.move_source(Point, Place));
    DL_RULE(db.query, (Point, Deref, Slot, Place),
            db.moved_target(Point, Place) <= db.move_source(Point, Deref),
            db.place_deref(Deref, Slot), db.address_holds(Point, Slot, Place),
            Place != Slot);
    DL_RULE(db.query, (Mid, Call, Fn, Start, Index, Value, Param, Slot, Load),
            db.moved_target(Mid, Slot) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.fn_param(Fn, Index, Param), db.owner_param(Param),
            db.event_load(Load, Slot, Value));
    DL_RULE(db.query, (Mid, Call, Fn, Start, Index, Value, Param, Slot, Load,
                      Root),
            db.moved_target(Mid, Slot) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.fn_param(Fn, Index, Param), db.owner_param(Param),
            db.value_root(Value, Root), db.event_load(Load, Slot, Root));
    DL_RULE(db.query, (Mid, Call, Fn, Start, Index, Value, Param, Load, Deref,
                      Base, Place),
            db.moved_target(Mid, Place) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.fn_param(Fn, Index, Param), db.owner_param(Param),
            db.event_load(Load, Deref, Value), db.place_deref(Deref, Base),
            db.address_holds(Mid, Base, Place),
            Place != Base);
    DL_RULE(db.query, (Mid, Call, Fn, Start, Index, Value, Param, Load, Deref,
                      Base, Place, Root),
            db.moved_target(Mid, Place) <= db.fn_call(Call, Fn, Start),
            db.value_point(Call, Mid), db.call_arg(Call, Index, Value),
            db.fn_param(Fn, Index, Param), db.owner_param(Param),
            db.value_root(Value, Root), db.event_load(Load, Deref, Root),
            db.place_deref(Deref, Base), db.address_holds(Mid, Base, Place),
            Place != Base);
    DL_RULE(db.query, (Point, Dest, Value, Load, Slot),
            db.moved_target(Point, Slot) <= db.event_bind(Point, Dest, Value),
            db.event_load(Load, Slot, Value), db.consumed_owner(Value));
    DL_RULE(db.query, (Point, Dest, Value, Root, Load, Slot),
            db.moved_target(Point, Slot) <= db.event_bind(Point, Dest, Value),
            db.value_root(Value, Root), db.event_load(Load, Slot, Root),
            db.consumed_owner(Value));
    DL_RULE(db.query, (Point, Dest, Value, Load, Slot),
            db.moved_target(Point, Slot) <= db.event_store(Point, Dest, Value),
            db.event_load(Load, Slot, Value), db.consumed_owner(Value));
    DL_RULE(db.query, (Point, Dest, Value, Root, Load, Slot),
            db.moved_target(Point, Slot) <= db.event_store(Point, Dest, Value),
            db.value_root(Value, Root), db.event_load(Load, Slot, Root),
            db.consumed_owner(Value));
    DL_RULE(db.query, (Point, Result, Dest, Rhs, Load, Slot),
            db.moved_target(Point, Slot) <= db.assign_value(Result, Point, Dest,
                                                            Rhs),
            db.event_load(Load, Slot, Rhs), db.consumed_owner(Rhs));
    DL_RULE(db.query, (Point, Result, Dest, Rhs, Root, Load, Slot),
            db.moved_target(Point, Slot) <= db.assign_value(Result, Point, Dest,
                                                            Rhs),
            db.value_root(Rhs, Root), db.event_load(Load, Slot, Root),
            db.consumed_owner(Rhs));
    DL_RULE(db.query, (Point, Place, From),
            db.ended_before(Point, Place) <= db.flow_edge(From, Point),
            db.ended_after(From, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Param, Level, Role,
                      Origin, Slot),
            db.dangling_after(Mid, Slot) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.release_fn(Fn), db.call_arg(Call, Index, Value),
            db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == owner_role,
            db.value_origin_of(Value, Origin),
            db.slot_alias(Mid, Slot, Origin));
    DL_RULE(db.query, (Point, Slot),
            db.released_after(Point, Slot) <= db.move_source(Point, Slot),
            db.release_arg_load(Point));
    DL_RULE(db.query, (Point, Slot, From),
            db.released_before(Point, Slot) <= db.flow_edge(From, Point),
            db.released_after(From, Slot));
    DL_RULE(db.query, (Point, Slot),
            db.released_after(Point, Slot) <= db.released_before(Point, Slot),
            !db.strong_at(Point, Slot));
    DL_RULE(db.query, (Point, Slot),
            db.released_load(Point, Slot) <= db.release_arg_load(Point),
            db.released_before(Point, Slot));
    DL_RULE(db.query, (Point, Slot, From),
            db.dangling_before(Point, Slot) <= db.flow_edge(From, Point),
            db.dangling_after(From, Slot));
    DL_RULE(db.query, (Point, Slot),
            db.dangling_after(Point, Slot) <= db.dangling_before(Point, Slot),
            !db.strong_at(Point, Slot));
    // A drop ends loans on the old pointee. Later uses are UAF, not
    // conflicts at the call.
    DL_RULE(db.query, (Call, Fn, Start, Mid, Place, Value, Origin, Slot),
            db.dangling_after(Mid, Slot) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_drop(Fn, Place),
            db.slot_holds(Start, Place, Value),
            db.value_origin_of(Value, Origin),
            db.shared_loan(Mid, Slot, Origin));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Place, Value, Origin, Slot),
            db.dangling_after(Mid, Slot) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_drop(Fn, Place),
            db.slot_holds(Start, Place, Value),
            db.value_origin_of(Value, Origin),
            db.mutable_loan(Mid, Slot, Origin));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Place, Slot),
            db.dangling_after(Mid, Slot) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_drop(Fn, Place), db.shared_loan(Mid, Slot, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Place, Slot),
            db.dangling_after(Mid, Slot) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_drop(Fn, Place), db.mutable_loan(Mid, Slot, Place));

    DL_RULE(db.query, (Fn, Entry, Place),
            db.live_after(Entry, Place) <= db.fn_entry(Fn, Entry),
            db.param_entry(Place, Fn, Entry), db.tracked_place(Place));
    DL_RULE(db.query, (Fn, Entry, Place, Value, Child),
            db.slot_holds(Entry, Child, Value) <= db.fn_entry(Fn, Entry),
            db.param_entry(Place, Fn, Entry), db.param_value(Place, Value),
            db.place_within(Child, Place), db.owner_place(Child),
            db.pointer_slot(Child));
    DL_RULE(db.query, (Fn, Entry, Place),
            db.live_after(Entry, Place) <= db.fn_entry(Fn, Entry),
            db.global_var(Place), db.tracked_place(Place));

    DL_RULE(db.query, (Place, Type, Kind),
            db.pointer_slot(Place) <= db.place_type(Place, Type),
            db.type_kind(Type, Kind),
            Kind == pointer_kind);
    DL_RULE(db.query, (Place),
            db.tracked_place(Place) <= db.owner_place(Place));
    DL_RULE(db.query, (Place),
            db.tracked_place(Place) <= db.pointer_slot(Place));
    DL_RULE(db.query, (Parent, Child),
            db.tracked_place(Parent) <= db.place_contains(Child, Parent),
            db.tracked_place(Child));
    DL_RULE(db.query, (Place, Name),
            db.slot_name(Place, Name) <= db.decl_name(Place, Name));
    DL_RULE(db.query, (Place, Name),
            db.slot_name(Place, Name) <= db.place_name(Place, Name));
    DL_RULE(db.query, (Place, Name, Base),
            db.slot_name(Place, Name) <= db.place_deref(Place, Base),
            db.slot_name(Base, Name));

    DL_RULE(db.query, (Point, Place, Value, Name),
            db.err_use_after_move(Point, Name) <=
                db.event_load(Point, Place, Value),
            db.known_place(Place), db.pointer_slot(Place),
            db.uninit_before(Point, Place), db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Place, Value, Name),
            db.err_use_after_move(Point, Name) <=
                db.event_load(Point, Place, Value),
            db.known_place(Place), db.pointer_slot(Place),
            db.moved_before(Point, Place), !db.consumed_owner(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Place, Value, Name),
            db.err_double_handoff(Point, Name) <=
                db.event_load(Point, Place, Value),
            db.known_place(Place), db.pointer_slot(Place),
            db.moved_before(Point, Place), db.consumed_owner(Value),
            !db.released_load(Point, Place), db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Place, Value, Name),
            db.err_uaf(Point, Name) <= db.event_load(Point, Place, Value),
            db.known_place(Place), db.pointer_slot(Place),
            db.ended_before(Point, Place), db.slot_name(Place, Name));

    DL_RULE(db.query, (Point, Place, Value),
            db.loaded_owner(Point, Place, Value) <=
                db.event_load(Point, Place, Value),
            db.owner_place(Place));
    DL_RULE(db.query, (Value, Point, Place),
            db.consumed_owner(Value) <= db.event_bind(Point, Place, Value),
            db.owner_place(Place));
    DL_RULE(db.query, (Value, Point, Place),
            db.consumed_owner(Value) <= db.event_store(Point, Place, Value),
            db.owner_place(Place));
    DL_RULE(db.query, (Value, Call, Index, Fn, Point, Param),
            db.consumed_owner(Value) <= db.call_arg(Call, Index, Value),
            db.fn_call(Call, Fn, Point), db.fn_param(Fn, Index, Param),
            db.owner_param(Param));
    DL_RULE(db.query, (Value, Fn, Point, Ret),
            db.consumed_owner(Value) <= db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.owner_param(Ret));
    DL_RULE(db.query, (Param, Level, Role),
            db.owner_param(Param) <= db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == owner_role);
    DL_RULE(db.query, (Param, Level, Role),
            db.mutable_param(Param) <= db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == mut_borrow_role);
    DL_RULE(db.query, (Value, Point, Place),
            db.owner_consumer(Value, Point) <=
                db.event_bind(Point, Place, Value),
            db.owner_place(Place));
    DL_RULE(db.query, (Value, Point, Place),
            db.owner_consumer(Value, Point) <=
                db.event_store(Point, Place, Value),
            db.owner_place(Place));
    DL_RULE(db.query, (Value, Point, Call, Index, Fn, Param),
            db.owner_consumer(Value, Point) <= db.call_arg(Call, Index, Value),
            db.fn_call(Call, Fn, Point), db.fn_param(Fn, Index, Param),
            db.owner_param(Param));
    DL_RULE(db.query, (Value, Point, Fn, Ret),
            db.owner_consumer(Value, Point) <=
                db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.owner_param(Ret));
    DL_RULE(db.query, (Value, Point, Place),
            db.consumed_mutable(Value) <= db.event_bind(Point, Place, Value),
            db.mut_borrow_place(Place));
    DL_RULE(db.query, (Value, Point, Place),
            db.consumed_mutable(Value) <= db.event_store(Point, Place, Value),
            db.mut_borrow_place(Place));
    DL_RULE(db.query, (Value, Call, Index, Fn, Point, Param),
            db.consumed_mutable(Value) <= db.call_arg(Call, Index, Value),
            db.fn_call(Call, Fn, Point), db.fn_param(Fn, Index, Param),
            db.mutable_param(Param));
    DL_RULE(db.query, (Value, Fn, Point, Ret),
            db.consumed_mutable(Value) <=
                db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.mutable_param(Ret));
    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.consumed_owner(Source) <=
                db.value_cast(Value, Source, Kind, Type),
                db.consumed_owner(Value));
    DL_RULE(db.query, (Value, Result, Point, Place),
            db.consumed_owner(Value) <=
                db.assign_value(Result, Point, Place, Value),
                db.consumed_owner(Result));
    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.consumed_mutable(Source) <=
                db.value_cast(Value, Source, Kind, Type),
                db.consumed_mutable(Value));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.consumed_owner(Yes) <=
                db.value_select(Value, Cond, Yes, No),
                db.consumed_owner(Value));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.consumed_owner(No) <=
                db.value_select(Value, Cond, Yes, No),
                db.consumed_owner(Value));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.consumed_mutable(Yes) <=
                db.value_select(Value, Cond, Yes, No),
                db.consumed_mutable(Value));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.consumed_mutable(No) <=
                db.value_select(Value, Cond, Yes, No),
                db.consumed_mutable(Value));
    DL_RULE(db.query, (Value, Point, Place),
            db.mutable_consumer(Value, Point) <=
                db.event_bind(Point, Place, Value),
            db.mut_borrow_place(Place));
    DL_RULE(db.query, (Value, Point, Place),
            db.mutable_consumer(Value, Point) <=
                db.event_store(Point, Place, Value),
            db.mut_borrow_place(Place));
    DL_RULE(db.query, (Value, Point, Call, Index, Fn, Param),
            db.mutable_consumer(Value, Point) <=
                db.call_arg(Call, Index, Value),
            db.fn_call(Call, Fn, Point), db.fn_param(Fn, Index, Param),
            db.mutable_param(Param));
    DL_RULE(db.query, (Value, Point, Fn, Ret),
            db.mutable_consumer(Value, Point) <=
                db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.mutable_param(Ret));
    DL_RULE(db.query, (Point, Slot, Value),
            db.slot_rebind(Point, Slot) <= db.event_bind(Point, Slot, Value));
    DL_RULE(db.query, (Point, Slot, Value),
            db.slot_rebind(Point, Slot) <= db.event_store(Point, Slot, Value),
            !db.place_weak(Slot));
    DL_RULE(db.query, (Point, Slot),
            db.slot_rebind(Point, Slot) <= db.lifetime_end(Slot, Point));
    DL_RULE(db.query, (Point, Slot, Value, Place),
            db.address_holds(Point, Slot, Place) <=
                db.event_bind(Point, Slot, Value), db.mut_borrow_place(Slot),
            db.value_origin(Value, Place),
            Place != Slot);
    DL_RULE(db.query, (Point, Slot, Value, Place),
            db.address_holds(Point, Slot, Place) <=
                db.event_store(Point, Slot, Value), db.mut_borrow_place(Slot),
            db.value_origin(Value, Place),
            Place != Slot);
    DL_RULE(db.query, (Point, Slot, Place, From),
            db.address_holds(Point, Slot, Place) <= db.flow_edge(From, Point),
            db.address_holds(From, Slot, Place), !db.slot_rebind(Point, Slot));
    DL_RULE(db.query, (Value, Place),
            db.address_target_value(Value) <= db.value_origin(Value, Place));
    DL_RULE(db.query, (Point, Slot, First, Second),
            db.address_multi(Point, Slot) <=
                db.address_holds(Point, Slot, First),
            db.address_holds(Point, Slot, Second),
            First != Second);
    DL_RULE(db.query, (Point, Slot, Value),
            db.address_unknown(Point, Slot) <= db.event_bind(Point, Slot, Value),
            !db.address_target_value(Value));
    DL_RULE(db.query, (Point, Slot, Value),
            db.address_unknown(Point, Slot) <=
                db.event_store(Point, Slot, Value),
            !db.address_target_value(Value));
    DL_RULE(db.query, (Point, Slot, From),
            db.address_unknown(Point, Slot) <= db.flow_edge(From, Point),
            db.address_unknown(From, Slot), !db.slot_rebind(Point, Slot));
    DL_RULE(db.query, (Point, Place, Value),
            db.move_source(Point, Place) <=
                db.loaded_owner(Point, Place, Value),
            db.consumed_owner(Value));
    DL_RULE(db.query, (Point, Place, Result, Value, Other),
            db.move_source(Point, Place) <=
                db.assign_value(Result, Point, Place, Value),
            db.owner_consumer(Result, Other), db.owner_place(Place),
            Point != Other);
    DL_RULE(db.query, (Point, Place, Value),
            db.move_source(Point, Place) <=
                db.event_load(Point, Place, Value),
            db.consumed_mutable(Value), db.mut_borrow_place(Place),
            !db.reborrow_value(Value));
    DL_RULE(db.query, (Point, Place, Result, Value, Other),
            db.move_source(Point, Place) <=
                db.assign_value(Result, Point, Place, Value),
            db.mutable_consumer(Result, Other), db.mut_borrow_place(Place),
            Point != Other);
    DL_RULE(db.query, (Point, Slot, Place, Value, Load),
            db.move_source(Point, Slot) <=
                db.event_bind(Point, Place, Value), db.borrow_place(Place),
                db.event_load(Load, Slot, Value), db.mut_borrow_place(Slot));
    DL_RULE(db.query, (Point, Slot, Place, Value, Load),
            db.move_source(Point, Slot) <=
                db.event_store(Point, Place, Value), db.borrow_place(Place),
                db.event_load(Load, Slot, Value), db.mut_borrow_place(Slot));
    DL_RULE(db.query, (Point, Slot, Result, Place, Value, Load),
            db.move_source(Point, Slot) <=
                db.assign_value(Result, Point, Place, Value),
                db.borrow_place(Place),
                db.event_load(Load, Slot, Value), db.mut_borrow_place(Slot));
    DL_RULE(db.query, (Call, Index, ArgPlace, FieldPlace, Type, Kind, Point),
            db.move_source(Point, FieldPlace) <=
                db.call_arg_nonaddress(Call, Index),
                db.call_arg_place(Call, Index, ArgPlace),
                db.value_point(Call, Point),
                db.place_contains(FieldPlace, ArgPlace),
                db.owner_place(FieldPlace),
                db.place_type(ArgPlace, Type),
                db.type_kind(Type, Kind),
                Kind == record_kind);
    DL_RULE(db.query, (Point, Place),
            db.moved_after(Point, Place) <= db.move_source(Point, Place));
    DL_RULE(db.query, (Point, Slot, Base),
            db.caller_move_source(Point, Slot) <=
                db.move_source(Point, Slot), db.deref_base(Slot, Base),
            db.mut_borrow_place(Base), db.caller_place(Slot));
    DL_RULE(db.query, (Point, Slot, Base),
            db.caller_move_source(Point, Slot) <=
                db.move_source(Point, Slot), db.deref_base(Slot, Base),
            db.mut_borrow_place(Base), db.caller_slot(Point, Base));
    DL_RULE(db.query, (Point, Slot),
            db.caller_moved_after(Point, Slot) <=
                db.caller_move_source(Point, Slot));
    DL_RULE(db.query, (Point, Slot),
            db.caller_moved_after(Point, Slot) <=
                db.caller_moved_before(Point, Slot), !db.strong_at(Point, Slot));
    DL_RULE(db.query, (Point, Dynamic, Slot, Base, Constant, Index),
            db.moved_after(Point, Dynamic) <= db.move_source(Point, Slot),
            db.place_index(Slot, Base, Constant),
            db.place_index(Dynamic, Base, Index), db.place_weak(Dynamic),
            Slot != Dynamic);
    DL_RULE(db.query, (Point, Place),
            db.strong_at(Point, Place) <= db.move_source(Point, Place));
    DL_RULE(db.query, (Point, Deref, Slot, Place),
            db.moved_after(Point, Place) <= db.move_source(Point, Deref),
            db.place_deref(Deref, Slot), db.address_holds(Point, Slot, Place),
            Place != Slot);
    DL_RULE(db.query, (Point, Deref, Slot, Place),
            db.strong_at(Point, Place) <= db.move_source(Point, Deref),
            db.place_deref(Deref, Slot), db.address_holds(Point, Slot, Place),
            Place != Slot,
            !db.address_multi(Point, Slot), !db.address_unknown(Point, Slot));
    DL_RULE(db.query, (Point, Deref, Slot, Place),
            db.released_after(Point, Place) <= db.move_source(Point, Deref),
            db.release_arg_load(Point), db.place_deref(Deref, Slot),
            db.address_holds(Point, Slot, Place),
            Place != Slot);
    DL_RULE(db.query, (Point, Deref, Slot, Place),
            db.dangling_after(Point, Place) <= db.move_source(Point, Deref),
            db.release_arg_load(Point), db.place_deref(Deref, Slot),
            db.address_holds(Point, Slot, Place),
            Place != Slot);
    DL_RULE(db.query, (Point, Deref, Slot, Place, Value),
            db.strong_at(Point, Place) <= db.event_store(Point, Deref, Value),
            db.place_deref(Deref, Slot), db.address_holds(Point, Slot, Place),
            Place != Slot,
            !db.address_multi(Point, Slot), !db.address_unknown(Point, Slot));
    DL_RULE(db.query, (Point, Deref, Slot, Place, Value),
            db.slot_holds(Point, Place, Value) <=
            db.event_store(Point, Deref, Value), db.place_deref(Deref, Slot),
            db.address_holds(Point, Slot, Place),
            Place != Slot, db.tracked_place(Place));

    DL_RULE(db.query, (Value, Fn),
            db.fn_value(Value, Fn) <= db.value_fn(Value, Fn));
    DL_RULE(db.query, (Value, Source, Kind, Type, Fn),
            db.fn_value(Value, Fn) <=
                db.value_cast(Value, Source, Kind, Type),
                db.fn_value(Source, Fn));
    DL_RULE(db.query, (Value, Cond, Yes, No, Fn),
            db.fn_value(Value, Fn) <=
                db.value_select(Value, Cond, Yes, No),
                db.fn_value(Yes, Fn));
    DL_RULE(db.query, (Value, Cond, Yes, No, Fn),
            db.fn_value(Value, Fn) <=
                db.value_select(Value, Cond, Yes, No),
                db.fn_value(No, Fn));
    DL_RULE(db.query, (Value, Point, Place, Rhs, Fn),
            db.fn_value(Value, Fn) <=
                db.assign_value(Value, Point, Place, Rhs),
                db.fn_value(Rhs, Fn));
    DL_RULE(db.query, (Value, Fn),
            db.has_fn_value(Value) <= db.fn_value(Value, Fn));
    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.value_root(Value, Source) <=
                db.value_cast(Value, Source, Kind, Type));
    DL_RULE(db.query, (Value, Source, Kind, Type, Root),
            db.value_root(Value, Root) <=
                db.value_cast(Value, Source, Kind, Type),
                db.value_root(Source, Root));
    DL_RULE(db.query, (Call, Fn, Start, Index, Value, Source, Slot, Point),
            db.release_arg_load(Point) <=
                db.fn_call(Call, Fn, Start), db.release_fn(Fn),
                db.call_arg(Call, Index, Value), db.value_root(Value, Source),
                db.event_load(Point, Slot, Source));
    DL_RULE(db.query, (Call, Fn, Start, Index, Value, Slot, Point),
            db.release_arg_load(Point) <=
                db.fn_call(Call, Fn, Start), db.release_fn(Fn),
                db.call_arg(Call, Index, Value),
                db.event_load(Point, Slot, Value));    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.is_cast(Value) <= db.value_cast(Value, Source, Kind, Type));
    DL_RULE(db.query, (Value, Type),
            db.value_root_type(Value, Type) <= db.value_type(Value, Type),
            !db.is_cast(Value));
    DL_RULE(db.query, (Value, Source, Kind, CastType, Type),
            db.value_root_type(Value, Type) <=
                db.value_cast(Value, Source, Kind, CastType),
                db.value_root_type(Source, Type));

    DL_RULE(db.query, (Value, Origin, Point),
            db.value_origin(Value, Origin) <=
                db.value_addr(Value, Origin, Point));
    DL_RULE(db.query, (Value, Origin, Point),
            db.value_origin(Value, Origin) <=
                db.value_decay(Value, Origin, Point));
    DL_RULE(db.query, (Value, Source, Kind, Type, Origin),
            db.value_origin(Value, Origin) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_origin(Source, Origin));
    DL_RULE(db.query, (Value, Cond, Yes, No, Origin),
            db.value_origin(Value, Origin) <=
                db.value_select(Value, Cond, Yes, No),
            db.value_origin(Yes, Origin));
    DL_RULE(db.query, (Value, Cond, Yes, No, Origin),
            db.value_origin(Value, Origin) <=
                db.value_select(Value, Cond, Yes, No),
            db.value_origin(No, Origin));
    DL_RULE(db.query, (Value, Left, Right, Origin),
            db.value_origin(Value, Origin) <=
                db.value_arith(Value, Left, Right),
            db.value_origin(Left, Origin));
    DL_RULE(db.query, (Value, Left, Right, Origin),
            db.value_origin(Value, Origin) <=
                db.value_arith(Value, Left, Right),
            db.value_origin(Right, Origin));
    // Pointer arithmetic on an array element loses its exact index. Raise
    // the origin to the containing array so derived loans overlap siblings.
    DL_RULE(db.query, (Value, Left, Right, Type, Kind, Origin, Array,
                      ArrayType, ArrayKind),
            db.value_array_origin(Value, Array) <=
                db.value_arith(Value, Left, Right),
                db.value_type(Value, Type),
                db.type_kind(Type, Kind),
                Kind == pointer_kind,
                db.value_origin_of(Value, Origin),
                db.indexed_path(Origin, Array),
                db.place_type(Array, ArrayType),
                db.type_kind(ArrayType, ArrayKind),
                ArrayKind == array_kind);
    DL_RULE(db.query, (Value, Source, Kind, Type, Origin),
            db.value_origin_of(Value, Origin) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_origin_of(Source, Origin));
    DL_RULE(db.query, (Value, Cond, Yes, No, Origin),
            db.value_origin_of(Value, Origin) <=
                db.value_select(Value, Cond, Yes, No),
            db.value_origin_of(Yes, Origin));
    DL_RULE(db.query, (Value, Cond, Yes, No, Origin),
            db.value_origin_of(Value, Origin) <=
                db.value_select(Value, Cond, Yes, No),
            db.value_origin_of(No, Origin));
    DL_RULE(db.query, (Value, Left, Right, Origin),
            db.value_origin_of(Value, Origin) <=
                db.value_arith(Value, Left, Right),
            db.value_origin_of(Left, Origin));
    DL_RULE(db.query, (Value, Left, Right, Origin),
            db.value_origin_of(Value, Origin) <=
                db.value_arith(Value, Left, Right),
            db.value_origin_of(Right, Origin));
    DL_RULE(db.query, (Value, Origin),
            db.value_origin_of(Value, Origin) <=
                db.value_origin(Value, Origin));
    DL_RULE(db.query, (Value, Origin, Load, Source),
            db.value_origin_of(Value, Origin) <=
                db.event_load(Load, Source, Value),
            db.slot_alias(Load, Source, Origin));
    DL_RULE(db.query, (Load, Param, Value, Deref, Fn, Index),
            db.value_origin_of(Value, Deref) <=
                db.event_load(Load, Param, Value), db.fn_param(Fn, Index, Param),
            db.place_deref(Deref, Param), db.pointer_slot(Param),
            db.pointer_slot(Deref));
    DL_RULE(db.query, (Load, Slot, Out, From, Value, Origin),
            db.value_origin_of(Out, Origin) <=
                db.event_load(Load, Slot, Out), db.flow_edge(From, Load),
            db.slot_holds(From, Slot, Value), db.strong_at(Load, Slot),
            db.value_origin_of(Value, Origin));
    DL_RULE(db.query, (Result, Point, Place, Rhs, Origin),
            db.value_origin_of(Result, Origin) <=
                db.assign_value(Result, Point, Place, Rhs),
            db.value_origin_of(Rhs, Origin));

    DL_RULE(db.query, (Point, Param, Value, Fn, Index),
            db.value_from_param(Value, Param) <=
                db.event_load(Point, Param, Value),
            db.fn_param(Fn, Index, Param));
    DL_RULE(db.query, (Result, Point, Place, Rhs, Param),
            db.value_from_param(Result, Param) <=
                db.assign_value(Result, Point, Place, Rhs),
            db.value_from_param(Rhs, Param));
    DL_RULE(db.query, (Value, Source, Kind, Type, Param),
            db.value_from_param(Value, Param) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_from_param(Source, Param));
    DL_RULE(db.query, (Value, Cond, Yes, No, Param),
            db.value_from_param(Value, Param) <=
                db.value_select(Value, Cond, Yes, No),
            db.value_from_param(Yes, Param));
    DL_RULE(db.query, (Value, Cond, Yes, No, Param),
            db.value_from_param(Value, Param) <=
                db.value_select(Value, Cond, Yes, No),
            db.value_from_param(No, Param));
    DL_RULE(db.query, (Value, Left, Right, Param),
            db.value_from_param(Value, Param) <=
                db.value_arith(Value, Left, Right),
            db.value_from_param(Left, Param));
    DL_RULE(db.query, (Value, Left, Right, Param),
            db.value_from_param(Value, Param) <=
                db.value_arith(Value, Left, Right),
            db.value_from_param(Right, Param));
    DL_RULE(db.query, (Result, Call, Callee, Start, Index, Arg, Param, Ret,
                      Level, Role),
            db.value_from_param(Result, Param) <=
                db.value_call(Result, Call), db.fn_call(Call, Callee, Start),
            db.call_arg(Call, Index, Arg), db.value_from_param(Arg, Param),
            db.fn_return_entity(Callee, Ret),
            db.role_resolved(Ret, Level, Role),
            Level == level0,
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}));
    DL_RULE(db.query, (Value, Left, Right),
            db.interior_value(Value) <= db.value_arith(Value, Left, Right));
    DL_RULE(db.query, (Value, Place, Point, Base, Field),
            db.interior_value(Value) <= db.value_addr(Value, Place, Point),
            db.place_field(Place, Base, Field));
    DL_RULE(db.query, (Value, Place, Point, Base, Index),
            db.interior_value(Value) <= db.value_addr(Value, Place, Point),
            db.place_index(Place, Base, Index));
    DL_RULE(db.query, (Result, Point, Place, Rhs),
            db.interior_value(Result) <=
                db.assign_value(Result, Point, Place, Rhs),
            db.interior_value(Rhs));
    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.interior_value(Value) <= db.value_cast(Value, Source, Kind, Type),
            db.interior_value(Source));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.interior_value(Value) <=
                db.value_select(Value, Cond, Yes, No),
            db.interior_value(Yes));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.interior_value(Value) <=
                db.value_select(Value, Cond, Yes, No),
            db.interior_value(No));
    DL_RULE(db.query, (Point, Slot, Value),
            db.slot_holds(Point, Slot, Value) <=
                db.event_bind(Point, Slot, Value), db.tracked_place(Slot));
    DL_RULE(db.query, (Point, Slot, Value),
            db.slot_holds(Point, Slot, Value) <=
                db.event_store(Point, Slot, Value), db.tracked_place(Slot));
    DL_RULE(db.query, (Point, Deref, Base, Origin, Value),
            db.slot_holds(Point, Origin, Value) <=
                db.event_store(Point, Deref, Value), db.deref_base(Deref, Base),
            db.slot_alias(Point, Base, Origin), Origin != Deref,
            db.tracked_place(Origin));
    DL_RULE(db.query, (Point, Slot, Value, From),
            db.slot_holds(Point, Slot, Value) <= db.flow_edge(From, Point),
            db.slot_holds(From, Slot, Value), !db.strong_at(Point, Slot),
            !db.null_edge(From, Point, Slot), db.tracked_place(Slot));
    DL_RULE(db.query, (Point, Slot, Value, From),
            db.slot_holds(Point, Slot, Value) <= db.flow_edge(From, Point),
            db.null_edge(From, Point, Slot), db.slot_holds(From, Slot, Value),
            db.null_value(Value), !db.strong_at(Point, Slot),
            db.tracked_place(Slot));
    DL_RULE(db.query, (Point, Slot, Value),
            db.slot_has_value(Point, Slot) <=
                db.slot_holds(Point, Slot, Value));
    DL_RULE(db.query, (Value, Label),
            db.null_value(Value) <= db.value_const(Value, Label),
            Label == null_label);
    DL_RULE(db.query, (Value, Place, Point),
            db.address_value(Value) <= db.value_addr(Value, Place, Point));
    DL_RULE(db.query, (Fn, Entry, Place, Value, Global),
            db.slot_holds(Entry, Place, Value) <= db.fn_entry(Fn, Entry),
            db.global_entry(Place, Global),
            db.slot_holds(Global, Place, Value), db.tracked_place(Place));
    DL_RULE(db.query, (Point, Slot, Value, Origin),
            db.slot_alias(Point, Slot, Origin) <=
                db.slot_holds(Point, Slot, Value),
            db.value_origin_of(Value, Origin), db.pointer_slot(Slot),
            !db.uninit_before(Point, Slot), !db.moved_before(Point, Slot),
            !db.ended_before(Point, Slot));
    DL_RULE(db.query, (Point, Slot, Origin, From),
            db.slot_alias(Point, Slot, Origin) <=
                db.flow_edge(From, Point),
            db.slot_alias(From, Slot, Origin), db.pointer_slot(Slot),
            !db.strong_at(Point, Slot), !db.uninit_before(Point, Slot),
            !db.moved_before(Point, Slot), !db.ended_before(Point, Slot));
    DL_RULE(db.query, (Call, Fn, Start, Mid, SourceIndex, TargetIndex,
                      SourceValue, Origin, Place),
            db.slot_alias(Mid, Place, Origin) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_bound(Fn, SourceIndex, TargetIndex),
            db.call_arg(Call, SourceIndex, SourceValue),
            db.value_origin_of(SourceValue, Origin),
            db.call_store_place(Call, TargetIndex, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, SourceIndex, Target, SourceValue,
                      Origin),
            db.slot_alias(Mid, Target, Origin) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_bound(Fn, SourceIndex, Target),
            db.call_arg(Call, SourceIndex, SourceValue),
            db.value_origin_of(SourceValue, Origin), db.global_var(Target));
    DL_RULE(db.query, (Call, Fn, Start, Mid, SourceIndex, TargetIndex,
                      SourceValue, Origin, Place),
            db.slot_alias(Mid, Place, Origin) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.effective_bound(Fn, SourceIndex, TargetIndex),
                db.call_arg(Call, SourceIndex, SourceValue),
                db.value_origin_of(SourceValue, Origin),
                db.call_arg_place(Call, TargetIndex, Place));
    DL_RULE(db.query, (Call, Fn, Start, SourceIndex, Target, SourceValue,
                      Origin, Result),
            db.value_origin_of(Result, Origin) <=
                db.fn_call(Call, Fn, Start),
            db.effective_bound(Fn, SourceIndex, Target),
            db.call_arg(Call, SourceIndex, SourceValue),
            db.value_origin_of(SourceValue, Origin),
            db.value_call(Result, Call),
            Target == return_target);

    DL_RULE(db.query, (Fn, Point, Value, Param, SourceIndex, Ret, Target),
            db.inferred_bound(Fn, SourceIndex, Target) <=
                db.event_return(Fn, Point, Value),
            db.value_from_param(Value, Param),
            db.fn_param(Fn, SourceIndex, Param),
            db.fn_return_entity(Fn, Ret), db.decl_name(Ret, Target),
            Target == return_target);
    DL_RULE(db.query, (Point, Place, Value, Param, Fn, SourceIndex, Base,
                      TargetIndex),
            db.inferred_bound(Fn, SourceIndex, TargetIndex) <=
                db.event_store(Point, Place, Value),
            db.value_from_param(Value, Param),
            db.fn_param(Fn, SourceIndex, Param),
            db.deref_base(Place, Base),
            db.fn_param(Fn, TargetIndex, Base),
            SourceIndex != TargetIndex);
    DL_RULE(db.query, (Point, Place, Value, Param, Fn, SourceIndex, Root),
            db.inferred_bound(Fn, SourceIndex, Root) <=
                db.event_store(Point, Place, Value),
            db.value_from_param(Value, Param),
            db.fn_param(Fn, SourceIndex, Param),
            db.place_within(Place, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Place, Value, Param, Fn, SourceIndex, Base),
            db.inferred_bound(Fn, SourceIndex, Base) <=
                db.event_store(Point, Place, Value),
            db.value_from_param(Value, Param),
            db.fn_param(Fn, SourceIndex, Param),
            db.deref_base(Place, Base), db.global_var(Base),
            db.pointer_slot(Base));
    DL_RULE(db.query, (Start, Fn, Call, Callee, CalleeSource, CalleeTarget,
                      Arg, Param, SourceIndex, TargetValue, Point,
                      TargetPlace, TargetIndex),
            db.inferred_bound(Fn, SourceIndex, TargetIndex) <=
                db.point_fn(Start, Fn), db.fn_call(Call, Callee, Start),
            db.effective_bound(Callee, CalleeSource, CalleeTarget),
            db.call_arg(Call, CalleeSource, Arg),
            db.value_from_param(Arg, Param),
            db.fn_param(Fn, SourceIndex, Param),
            db.call_arg(Call, CalleeTarget, TargetValue),
            db.event_load(Point, TargetPlace, TargetValue),
            db.fn_param(Fn, TargetIndex, TargetPlace),
            SourceIndex != TargetIndex);
    DL_RULE(db.query, (Start, Fn, Call, Callee, CalleeSource, CalleeTarget,
                      Arg, Param, SourceIndex, TargetValue, Root),
            db.inferred_bound(Fn, SourceIndex, Root) <=
                db.point_fn(Start, Fn), db.fn_call(Call, Callee, Start),
            db.effective_bound(Callee, CalleeSource, CalleeTarget),
            db.call_arg(Call, CalleeSource, Arg),
            db.value_from_param(Arg, Param),
            db.fn_param(Fn, SourceIndex, Param),
            db.call_arg(Call, CalleeTarget, TargetValue),
            db.value_origin(TargetValue, Root), db.global_var(Root));
    DL_RULE(db.query, (Fn, Source, Target),
            db.effective_bound(Fn, Source, Target) <=
                db.fn_lifetime_bound(Fn, Source, Target));
    DL_RULE(db.query, (Fn, Source, Target),
            db.effective_bound(Fn, Source, Target) <=
                db.inferred_bound(Fn, Source, Target));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Origin, Point,
                      Param, Level, Role),
            db.retained_shared(Point, Origin) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.after_call(Mid, Point), db.fn_retain(Fn, Index),
            db.call_arg(Call, Index, Value), db.value_origin_of(Value, Origin),
            db.fn_param(Fn, Index, Param), db.role_resolved(Param, Level, Role),
            Level == level0, Role == borrow_role);
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Origin, Point,
                      Param, Level, Role),
            db.retained_mutable(Point, Origin) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.after_call(Mid, Point), db.fn_retain(Fn, Index),
            db.call_arg(Call, Index, Value), db.value_origin_of(Value, Origin),
            db.fn_param(Fn, Index, Param), db.role_resolved(Param, Level, Role),
            Level == level0, Role == mut_borrow_role);
    DL_RULE(db.query, (Next, Origin, Point),
            db.retained_shared(Next, Origin) <= db.flow_edge(Point, Next),
            db.retained_shared(Point, Origin));
    DL_RULE(db.query, (Next, Origin, Point),
            db.retained_mutable(Next, Origin) <= db.flow_edge(Point, Next),
            db.retained_mutable(Point, Origin));
    DL_RULE(db.query, (Fn, Index, Target),
            db.has_escape(Fn, Index) <=
                db.effective_bound(Fn, Index, Target));
    DL_RULE(db.query, (Fn, Index),
            db.has_escape(Fn, Index) <= db.fn_retain(Fn, Index));
    DL_RULE(db.query, (Call, Fn, Start, Index, Value),
            db.reborrow_value(Value) <= db.fn_call(Call, Fn, Start),
            db.call_arg(Call, Index, Value), !db.has_escape(Fn, Index));

    DL_RULE(db.query, (Fn, Point, Source),
            db.has_summary(Fn) <= db.fn_summary(Fn, Point, Source));
    DL_RULE(db.query, (Fn, Ret, Level, Role),
            db.alloc_fn(Fn) <= db.fn_return_entity(Fn, Ret),
            db.role_resolved(Ret, Level, Role),
            Level == level0,
            Role == owner_role, !db.fn_defined(Fn));
    DL_RULE(db.query, (Call, Fn, Start, Index, Value, State),
            db.alloc_result(Value) <= db.fn_call(Call, Fn, Start),
            db.effective_init(Fn, Index, State), db.call_init_value(Call, Index, Value),
            State != init_null_state);
    DL_RULE(db.query, (Call, Fn, Start, Index, Value),
            db.alloc_result(Value) <= db.fn_call(Call, Fn, Start),
            db.effective_may_init(Fn, Index), db.call_init_value(Call, Index, Value));
    DL_RULE(db.query, (Place, Value, Child),
            db.alloc_result(Value) <= db.param_value(Place, Value),
            db.place_within(Child, Place), db.owner_place(Child));
    DL_RULE(db.query, (Fn), db.release_fn(Fn) <= db.fn_destroy(Fn));
    DL_RULE(db.query, (Result, Call, Fn, Start),
            db.alloc_result(Result) <= db.value_call(Result, Call),
            db.fn_call(Call, Fn, Start), db.alloc_fn(Fn));
    DL_RULE(db.query, (Value, Call, Fn, Start, Type, TypeField, Point, Place),
            db.alloc_result(Value) <= db.value_call(Value, Call),
            db.fn_call(Call, Fn, Start), db.fn_return_type(Fn, Type),
            db.owning_field(Type, TypeField),
            db.event_bind(Point, Place, Value), db.owner_place(Place));
    DL_RULE(db.query, (Value, Call, Fn, Start, Type, TypeField, Point, Place),
            db.alloc_result(Value) <= db.value_call(Value, Call),
            db.fn_call(Call, Fn, Start), db.fn_return_type(Fn, Type),
            db.owning_field(Type, TypeField),
            db.event_store(Point, Place, Value), db.owner_place(Place));
    DL_RULE(db.query, (Value, Call, Fn, Start),
            db.owner_token(Value) <= db.call_result_origin(Value, Call),
            db.fn_call(Call, Fn, Start), db.alloc_fn(Fn));
    DL_RULE(db.query, (Value),
            db.owner_token(Value) <= db.alloc_result(Value));
    DL_RULE(db.query, (Result),
            db.value_origin_of(Result, Result) <= db.alloc_result(Result));
    DL_RULE(db.query, (Value, Origin),
            db.alloc_value(Value) <= db.value_origin_of(Value, Origin),
            db.alloc_result(Origin));
    DL_RULE(db.query, (Value, Call),
            db.call_result_origin(Value, Call) <= db.value_call(Value, Call));
    DL_RULE(db.query, (Value, Source, Kind, Type, Call),
            db.call_result_origin(Value, Call) <=
                db.value_cast(Value, Source, Kind, Type),
                db.call_result_origin(Source, Call));
    DL_RULE(db.query, (Result, Point, Place, Rhs, Call),
            db.call_result_origin(Result, Call) <=
                db.assign_value(Result, Point, Place, Rhs),
                db.call_result_origin(Rhs, Call));
    DL_RULE(db.query, (Value, Call, Fn, Start, Prov),
            db.fresh_alloc(Value) <= db.call_result_origin(Value, Call),
            db.fn_call(Call, Fn, Start), db.alloc_fn(Fn),
            db.decl_provenance(Fn, Prov),
            Prov == summary_layer);
    DL_RULE(db.query, (Value, Call, Fn, Start, Index, State, Prov),
            db.null_alloc(Value) <= db.call_result_origin(Value, Call),
            db.fn_call(Call, Fn, Start), db.alloc_fn(Fn),
            db.effective_init(Fn, Index, State),
            Index == return_target,
            State == init_null_state,
            db.decl_provenance(Fn, Prov),
            Prov == summary_layer);
    DL_RULE(db.query, (Value, Call, Result, Type, Pointee, Kind),
            db.uninit_alloc(Value) <= db.call_result_origin(Value, Call),
            db.value_call(Result, Call), db.value_type(Result, Type),
            db.type_pointee(Type, Pointee), db.type_kind(Pointee, Kind),
            Kind == void_kind);
    DL_RULE(db.query, (Value),
            db.fresh_uninit(Value) <= db.uninit_alloc(Value),
            !db.null_alloc(Value), db.fresh_alloc(Value));
    DL_RULE(db.query, (Point, Place, Value),
            db.alloc_hold(Point, Place) <= db.slot_holds(Point, Place, Value),
            db.alloc_value(Value));
    DL_RULE(db.query, (Fn, Source, Target),
            db.has_declared_bound(Fn) <=
                db.fn_lifetime_bound(Fn, Source, Target));
    DL_RULE(db.query, (Fn, Source, Target),
            db.bound_covered(Fn, Source, Target) <=
                db.fn_lifetime_bound(Fn, Source, Target));
    DL_RULE(db.query, (Fn, Source, Target, Declared),
            db.bound_covered(Fn, Source, Target) <=
                db.fn_lifetime_bound(Fn, Source, Declared),
            db.place_within(Target, Declared));

    DL_RULE(db.query, (Fn, Source, Target, TargetPlace),
            db.retain_edge(Fn, Source, Target) <=
                db.effective_bound(Fn, Source, Target),
                db.fn_param(Fn, Target, TargetPlace),
                db.mutable_param(TargetPlace));
    DL_RULE(db.query, (Fn, Source, Target),
            db.retain_path(Fn, Source, Target) <=
                db.retain_edge(Fn, Source, Target));
    DL_RULE(db.query, (Fn, Source, Middle, Target),
            db.retain_path(Fn, Source, Target) <=
                db.retain_path(Fn, Source, Middle),
                db.retain_edge(Fn, Middle, Target));
    DL_RULE(db.query, (Fn, First, Second),
            db.retain_cycle(Fn) <=
                db.retain_edge(Fn, First, Second),
                db.retain_path(Fn, Second, First),
                First != Second);
    DL_RULE(db.query, (Fn, Point, Name),
            db.err_bound_cycle(Point, Name) <=
                db.retain_cycle(Fn), db.decl_point(Fn, Point),
                db.decl_name(Fn, Name));

    DL_RULE(db.query, (Fn, Point, Form),
            db.external_definition(Fn) <= db.fn_decl(Fn, Point, Form),
            df::datalog::Member(Form, {form_definition, form_extern_inline}));
    DL_RULE(db.query, (Call, Fn, Point, Linkage, Name),
            db.err_inline_extern(Point, Name) <=
                db.fn_call(Call, Fn, Point), db.fn_inline(Fn),
                db.fn_linkage(Fn, Linkage),
                Linkage == external_linkage,
                !db.external_definition(Fn), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Point, Name),
            db.err_variadic_def(Point, Name) <=
                db.fn_variadic(Fn), db.fn_defined(Fn), !db.fn_trust(Fn),
                db.decl_point(Fn, Point), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Type, Name),
            db.err_variadic_arg(Point, Name) <=
                db.fn_call(Call, Fn, Point), db.call_vararg(Call, Index),
                db.call_arg(Call, Index, Value), db.value_type(Value, Type),
                db.contains_pointer(Type), !db.fn_trust(Fn),
                db.decl_name(Fn, Name));
    DL_RULE(db.query, (Type, Kind),
            db.contains_fnptr(Type) <= db.type_kind(Type, Kind),
            Kind == function_kind);
    DL_RULE(db.query, (Type, Kind, Pointee),
            db.contains_fnptr(Type) <= db.type_kind(Type, Kind),
            db.type_pointee(Type, Pointee), db.contains_fnptr(Pointee),
            Kind == pointer_kind);
    DL_RULE(db.query, (Type, Element),
            db.contains_fnptr(Type) <= db.type_element(Type, Element),
            db.contains_fnptr(Element));
    DL_RULE(db.query, (Type, Field, FieldType),
            db.contains_fnptr(Type) <= db.type_field(Type, Field, FieldType),
            db.contains_fnptr(FieldType));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Type, Name),
            db.err_callback_arg(Point, Name) <=
                db.fn_call(Call, Fn, Point), db.call_arg(Call, Index, Value),
                db.value_type(Value, Type), db.contains_fnptr(Type),
                !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
                !db.fn_invoke(Fn, Index), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Type, Name),
            db.err_callback_arg(Point, Name) <=
                db.fn_call(Call, Fn, Point), db.call_arg(Call, Index, Value),
                db.value_type(Value, Type), db.contains_fnptr(Type),
                !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
                db.fn_invoke(Fn, Index), !db.has_fn_value(Value),
                db.decl_name(Fn, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, First, Second, FirstPlace,
                      SecondPlace, Place, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.fn_param(Fn, First, FirstPlace),
                db.fn_param(Fn, Second, SecondPlace),
                db.mutable_param(FirstPlace), db.mutable_param(SecondPlace),
                First != Second,
                db.call_store_place(Call, First, Place),
                db.call_store_place(Call, Second, Place),
                db.slot_name(FirstPlace, Name));
    DL_RULE(db.query, (Value, Type),
            db.value_source_type(Value, Type) <= db.value_type(Value, Type));
    DL_RULE(db.query, (Value, Source, Kind, CastType, Type),
            db.value_source_type(Value, Type) <=
                db.value_cast(Value, Source, Kind, CastType),
                db.value_source_type(Source, Type));
    DL_RULE(db.query, (Value, Origin, Type, ValueType, Pointee, Kind),
            db.value_source_type(Value, Type) <=
                db.value_origin_of(Value, Origin), db.value_type(Origin, Type),
                db.value_type(Value, ValueType),
                db.type_pointee(ValueType, Pointee),
                db.type_kind(Pointee, Kind),
                Kind == void_kind);
    DL_RULE(db.query, (Value, Load, Slot, From, Stored, Type, ValueType,
                      Pointee, Kind),
            db.value_source_type(Value, Type) <=
                db.event_load(Load, Slot, Value),
                db.flow_edge(From, Load), db.slot_holds(From, Slot, Stored),
                db.value_source_type(Stored, Type),
                db.value_type(Value, ValueType),
                db.type_pointee(ValueType, Pointee),
                db.type_kind(Pointee, Kind),
                Kind == void_kind);
    DL_RULE(db.query, (Pointee, Fn, Index, Param, ParamType, Level, Role),
            db.type_has_destroy(Pointee) <= db.fn_destroy(Fn),
                db.fn_param(Fn, Index, Param), db.place_type(Param, ParamType),
                db.type_pointee(ParamType, Pointee),
                db.role_resolved(Param, Level, Role), Level == level0,
                Role == owner_role);
    DL_RULE(db.query, (Type, Fn, Index, Param, ParamType, Level, Role),
            db.destroy_for(Type, Fn) <= db.fn_destroy(Fn),
                db.fn_param(Fn, Index, Param), db.place_type(Param, ParamType),
                db.type_pointee(ParamType, Type),
                db.role_resolved(Param, Level, Role), Level == level0,
                Role == owner_role);
    DL_RULE(db.query, (Fn, Type, Kind),
            db.default_destroy(Fn) <= db.destroy_for(Type, Fn),
                db.type_kind(Type, Kind),
                Kind == void_kind);
    DL_RULE(db.query, (Point, Type, Fn),
            db.destroy_at(Point, Type) <= db.point_fn(Point, Fn),
                db.destroy_for(Type, Fn));
    DL_RULE(db.query, (Type, Field, FieldType, Level, Role),
            db.owning_field(Type, Field) <=
                db.type_field(Type, Field, FieldType),
                db.pointer_level(Field, Level, FieldType),
                Level == level0,
                db.role_resolved(Field, Level, Role),
                Role == owner_role);
    DL_RULE(db.query, (Type, Field, FieldType, Inner),
            db.owning_field(Type, Field) <=
                db.type_field(Type, Field, FieldType),
                db.owning_field(FieldType, Inner));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Type, TypeKind,
                      Pointee, Complete, Name),
            db.err_incomplete_owner(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.release_fn(Fn), db.call_arg(Call, Index, Value),
                db.value_source_type(Value, Type),
                db.type_kind(Type, TypeKind),
                TypeKind == pointer_kind,
                db.type_pointee(Type, Pointee),
                db.type_complete(Pointee, Complete),
                Complete == complete_false,
                !db.type_has_destroy(Pointee), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Type, Pointee,
                      Param, Level, Role, Name),
            db.err_wrong_destroy(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.release_fn(Fn), db.call_arg(Call, Index, Value),
                db.fn_param(Fn, Index, Param),
                db.role_resolved(Param, Level, Role), Level == level0,
                Role == owner_role, db.value_source_type(Value, Type),
                db.type_pointee(Type, Pointee),
                db.type_has_destroy(Pointee),
                !db.destroy_for(Pointee, Fn),
                !db.destroy_at(Mid, Pointee),
                db.decl_name(Fn, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Type, Pointee,
                      Param, Level, Role, Name),
            db.err_wrong_destroy(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.release_fn(Fn), db.call_arg(Call, Index, Value),
                db.fn_param(Fn, Index, Param),
                db.role_resolved(Param, Level, Role), Level == level0,
                Role == owner_role, db.value_source_type(Value, Type),
                db.type_pointee(Type, Pointee),
                !db.type_has_destroy(Pointee),
                !db.default_destroy(Fn), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Mid, Call, Index, Deref, Fn, Start, Base),
            db.release_deref(Mid, Call, Index, Deref) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.release_fn(Fn), db.call_arg_place(Call, Index, Base),
                db.place_deref(Deref, Base));
    DL_RULE(db.query, (Mid, Deref, Field, Child, Call, Index),
            db.release_cleared(Mid, Deref, Field) <=
                db.release_deref(Mid, Call, Index, Deref),
                db.place_field(Child, Deref, Field),
                db.moved_before(Mid, Child),
                !db.alloc_hold(Mid, Child));
    DL_RULE(db.query, (Mid, Deref, Field, Child, Call, Index, From, Value),
            db.release_cleared(Mid, Deref, Field) <=
                db.release_deref(Mid, Call, Index, Deref),
                db.place_field(Child, Deref, Field),
                db.flow_edge(From, Mid),
                db.slot_holds(From, Child, Value), db.null_value(Value),
                !db.alloc_hold(Mid, Child));
    DL_RULE(db.query, (Mid, Deref, Field, Child, Call, Index, From, Value,
                      StorePoint, Rhs),
            db.release_cleared(Mid, Deref, Field) <=
                db.release_deref(Mid, Call, Index, Deref),
                db.place_field(Child, Deref, Field),
                db.flow_edge(From, Mid),
                db.slot_holds(From, Child, Value),
                db.assign_value(Value, StorePoint, Child, Rhs),
                db.null_value(Rhs), !db.alloc_hold(Mid, Child));
    DL_RULE(db.query, (Mid, Deref, Field, Child, Call, Index),
            db.release_cleared(Mid, Deref, Field) <=
                db.release_deref(Mid, Call, Index, Deref),
                db.place_field(Child, Deref, Field),
                db.uninit_before(Mid, Child),
                !db.alloc_hold(Mid, Child));
    DL_RULE(db.query, (Mid, Name, Call, Index, Deref, Value, Type, Pointee,
                      Field, Fn, Start),
            db.err_nested_owner(Mid, Name) <=
                db.release_deref(Mid, Call, Index, Deref),
                db.fn_call(Call, Fn, Start), db.call_arg(Call, Index, Value),
                db.value_source_type(Value, Type),
                db.type_pointee(Type, Pointee),
                db.owning_field(Pointee, Field),
                !db.type_has_destroy(Pointee),
                !db.release_cleared(Mid, Deref, Field),
                db.decl_name(Fn, Name));
    DL_RULE(db.query, (Point, Place, Value, Slot, Rhs, Load, Name),
            db.err_owner_cycle(Point, Name) <=
                db.event_store(Point, Place, Value), db.owner_place(Place),
                db.assign_value(Value, Point, Place, Rhs),
                db.under_deref(Place, Slot), db.event_load(Load, Slot, Rhs),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Place, Value, Slot, Rhs, Root, Load, Name),
            db.err_owner_cycle(Point, Name) <=
                db.event_store(Point, Place, Value), db.owner_place(Place),
                db.assign_value(Value, Point, Place, Rhs),
                db.under_deref(Place, Slot), db.value_root(Rhs, Root),
                db.event_load(Load, Slot, Root),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Place, Value, Before, Old, Name),
            db.err_lost_root(Point, Name) <=
                db.event_store(Point, Place, Value), db.owner_place(Place),
                db.flow_edge(Before, Point),
                db.slot_holds(Before, Place, Old), db.alloc_value(Old),
                !db.moved_before(Point, Place), db.slot_name(Place, Name));
    DL_RULE(db.query, (Fn, Exit, Prev, Slot, Origin, Root, Form, Name),
            db.err_dangling_borrow(Exit, Name) <=
                db.fn_exit(Fn, Exit), db.flow_edge(Prev, Exit),
                db.slot_alias(Prev, Slot, Origin), db.caller_place(Slot),
                db.place_within(Origin, Root), db.decl_form(Root, Form),
                Form == form_local,
                db.slot_name(Slot, Name));
    DL_RULE(db.query, (Fn, Exit, Prev, Slot, Origin, Root, Form, Name),
            db.err_dangling_borrow(Exit, Name) <=
                db.fn_exit(Fn, Exit), db.flow_edge(Prev, Exit),
                db.slot_alias(Prev, Slot, Origin), db.global_var(Slot),
                db.place_within(Origin, Root), db.decl_form(Root, Form),
                Form == form_local,
                db.slot_name(Slot, Name));

    DL_RULE(db.query, (Fn, Point, Value, Origin, Root),
            db.inferred_return(Fn, Origin) <=
                db.event_return(Fn, Point, Value),
            db.value_origin_of(Value, Origin),
            db.place_within(Origin, Root), db.global_var(Root));
    DL_RULE(db.query, (Start, Fn, Call, Callee, Place),
            db.inferred_return(Fn, Place) <=
                db.point_fn(Start, Fn), db.fn_call(Call, Callee, Start),
            db.effective_return(Callee, Place));
    DL_RULE(db.query, (Fn, Kind, Place),
            db.declared_read(Fn, Place) <=
                db.fn_global_effect(Fn, Kind, Place),
            Kind == reads_kind);
    DL_RULE(db.query, (Fn, Kind, Place),
            db.declared_write(Fn, Place) <=
                db.fn_global_effect(Fn, Kind, Place),
            Kind == writes_kind);
    DL_RULE(db.query, (Fn, Kind, Place),
            db.declared_drop(Fn, Place) <=
                db.fn_global_effect(Fn, Kind, Place),
            Kind == drops_kind);
    DL_RULE(db.query, (Fn, Kind, Place),
            db.declared_return(Fn, Place) <=
                db.fn_global_effect(Fn, Kind, Place),
            Kind == returns_kind);
    DL_RULE(db.query, (Fn, Place),
            db.declared_kill(Fn, Place) <= db.declared_write(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.declared_kill(Fn, Place) <= db.declared_drop(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.declared_effect(Fn, Place) <= db.declared_read(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.declared_effect(Fn, Place) <= db.declared_write(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.declared_effect(Fn, Place) <= db.declared_drop(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.declared_effect(Fn, Place) <= db.declared_return(Fn, Place));

    DL_RULE(db.query, (Point, Fn, Place, Value, Root),
            db.inferred_read(Fn, Place) <=
                db.point_fn(Point, Fn), db.event_load(Point, Place, Value),
            db.place_within(Place, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Fn, Place, Value, Root),
            db.inferred_write(Fn, Place) <=
                db.point_fn(Point, Fn), db.event_store(Point, Place, Value),
            db.place_within(Place, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Fn, Place, Value, Base),
            db.inferred_read(Fn, Place) <=
                db.point_fn(Point, Fn), db.event_load(Point, Place, Value),
            db.deref_base(Place, Base), db.global_var(Base),
            db.pointer_slot(Base));
    DL_RULE(db.query, (Point, Fn, Place, Value, Base),
            db.inferred_write(Fn, Place) <=
                db.point_fn(Point, Fn), db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.global_var(Base),
            db.pointer_slot(Base));
    DL_RULE(db.query, (Point, Fn, Place, Value, Base, Origin, Root),
            db.inferred_read(Fn, Origin) <=
                db.point_fn(Point, Fn), db.event_load(Point, Place, Value),
            db.deref_base(Place, Base), db.slot_alias(Point, Base, Origin),
            db.place_within(Origin, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Fn, Place, Value, Base, Origin, Root),
            db.inferred_write(Fn, Origin) <=
                db.point_fn(Point, Fn), db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.slot_alias(Point, Base, Origin),
            db.place_within(Origin, Root), db.global_var(Root));
    DL_RULE(db.query, (Start, Fn, Call, Callee, Place),
            db.inferred_read(Fn, Place) <=
                db.point_fn(Start, Fn), db.fn_call(Call, Callee, Start),
            db.effective_read(Callee, Place));
    DL_RULE(db.query, (Start, Fn, Call, Callee, Place),
            db.inferred_write(Fn, Place) <=
                db.point_fn(Start, Fn), db.fn_call(Call, Callee, Start),
            db.effective_write(Callee, Place));
    DL_RULE(db.query, (Start, Fn, Call, Callee, Place),
            db.inferred_drop(Fn, Place) <=
                db.point_fn(Start, Fn), db.fn_call(Call, Callee, Start),
            db.effective_drop(Callee, Place));
    DL_RULE(db.query, (Point, Fn, Call, Callee, Index, Param, Level, Role,
                      Place, Root),
            db.inferred_read(Fn, Place) <=
                db.point_fn(Point, Fn), db.fn_call(Call, Callee, Point),
            db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Place),
            db.fn_param(Callee, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
            db.place_within(Place, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Fn, Call, Callee, Index, Param, Level, Role,
                      Place, Root),
            db.inferred_write(Fn, Place) <=
                db.point_fn(Point, Fn), db.fn_call(Call, Callee, Point),
            db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Place),
            db.fn_param(Callee, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == mut_borrow_role,
            db.place_within(Place, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Fn, Call, Callee, Index, Place, Root, DestRole),
            db.inferred_write(Fn, Place) <=
                db.point_fn(Point, Fn), db.fn_call(Call, Callee, Point),
            db.fn_byte_arg(Callee, DestRole, Index),
            DestRole == dest_role,
            db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Place),
            db.place_within(Place, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Fn, Call, Callee, Index, Place, Base, Root,
                      DestRole),
            db.inferred_write(Fn, Place) <=
                db.point_fn(Point, Fn), db.fn_call(Call, Callee, Point),
            db.fn_byte_arg(Callee, DestRole, Index),
            DestRole == dest_role,
            !db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Base),
            db.place_deref(Place, Base),
            db.place_within(Place, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Fn, Call, Callee, Index, Place, Root, SrcRole),
            db.inferred_read(Fn, Place) <=
                db.point_fn(Point, Fn), db.fn_call(Call, Callee, Point),
            db.fn_byte_arg(Callee, SrcRole, Index),
            SrcRole == src_role,
            db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Place),
            db.place_within(Place, Root), db.global_var(Root));
    DL_RULE(db.query, (Point, Fn, Call, Callee, Index, Place, Base, Root,
                      SrcRole),
            db.inferred_read(Fn, Place) <=
                db.point_fn(Point, Fn), db.fn_call(Call, Callee, Point),
            db.fn_byte_arg(Callee, SrcRole, Index),
            SrcRole == src_role,
            !db.call_arg_address(Call, Index),
            db.call_arg_place(Call, Index, Base),
            db.place_deref(Place, Base),
            db.place_within(Place, Root), db.global_var(Root));

    DL_RULE(db.query, (Fn, Place),
            db.effective_read(Fn, Place) <= db.declared_read(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.effective_read(Fn, Place) <= db.inferred_read(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.effective_write(Fn, Place) <= db.declared_write(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.effective_write(Fn, Place) <= db.inferred_write(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.effective_drop(Fn, Place) <= db.declared_drop(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.effective_drop(Fn, Place) <= db.inferred_drop(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.effective_return(Fn, Place) <= db.declared_return(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.effective_return(Fn, Place) <= db.inferred_return(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.fn_effect(Fn, Place) <= db.effective_read(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.fn_effect(Fn, Place) <= db.effective_write(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.fn_effect(Fn, Place) <= db.effective_drop(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.fn_effect(Fn, Place) <= db.effective_return(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.fn_kill(Fn, Place) <= db.effective_write(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.fn_kill(Fn, Place) <= db.effective_drop(Fn, Place));
    DL_RULE(db.query, (Fn, Source, Target),
            db.return_has_source(Fn) <=
                db.effective_bound(Fn, Source, Target),
            Target == return_target);
    DL_RULE(db.query, (Fn, Place),
            db.return_has_source(Fn) <= db.declared_return(Fn, Place));

    DL_RULE(db.query, (Fn, Place),
            db.has_declared_effect(Fn) <= db.declared_read(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.has_declared_effect(Fn) <= db.declared_write(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.has_declared_effect(Fn) <= db.declared_drop(Fn, Place));
    DL_RULE(db.query, (Fn, Place),
            db.has_declared_effect(Fn) <= db.declared_return(Fn, Place));

    DL_RULE(db.query, (Fn, Place, Declared),
            db.effect_covered_read(Fn, Place) <=
                db.declared_read(Fn, Declared),
            db.read_reach(Place, Declared));
    DL_RULE(db.query, (Fn, Place, Declared),
            db.effect_covered_read(Fn, Place) <=
                db.declared_write(Fn, Declared),
            db.place_within(Place, Declared));
    DL_RULE(db.query, (Fn, Place, Declared),
            db.effect_covered_read(Fn, Place) <=
                db.declared_drop(Fn, Declared),
            db.read_reach(Place, Declared));
    DL_RULE(db.query, (Fn, Place, Declared),
            db.effect_covered_write(Fn, Place) <=
                db.declared_write(Fn, Declared),
            db.place_within(Place, Declared));
    DL_RULE(db.query, (Fn, Place, Declared),
            db.effect_covered_write(Fn, Place) <=
                db.declared_drop(Fn, Declared),
            db.place_within(Place, Declared));
    DL_RULE(db.query, (Fn, Place, Declared),
            db.effect_covered_drop(Fn, Place) <=
                db.declared_drop(Fn, Declared),
            db.read_reach(Place, Declared));
    DL_RULE(db.query, (Fn, Place, Declared),
            db.effect_covered_return(Fn, Place) <=
                db.declared_return(Fn, Declared),
            db.read_reach(Place, Declared));

    DL_RULE(db.query, (Fn, Index, Place),
            db.caller_place(Place) <= db.fn_param(Fn, Index, Place));
    DL_RULE(db.query, (Child, Base),
            db.caller_place(Child) <= db.place_deref(Child, Base),
            db.caller_place(Base));
    DL_RULE(db.query, (Child, Base, Field),
            db.caller_place(Child) <= db.place_field(Child, Base, Field),
            db.caller_place(Base));
    DL_RULE(db.query, (Child, Base, Index),
            db.caller_place(Child) <= db.place_index(Child, Base, Index),
            db.caller_place(Base));

    DL_RULE(db.query, (Point, Place, Value),
            db.caller_value(Value) <= db.event_load(Point, Place, Value),
            db.caller_place(Place));
    DL_RULE(db.query, (Result, Point, Place, Rhs),
            db.caller_value(Result) <=
                db.assign_value(Result, Point, Place, Rhs),
            db.caller_value(Rhs));
    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.caller_value(Value) <= db.value_cast(Value, Source, Kind, Type),
            db.caller_value(Source));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.caller_value(Value) <= db.value_select(Value, Cond, Yes, No),
            db.caller_value(Yes));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.caller_value(Value) <= db.value_select(Value, Cond, Yes, No),
            db.caller_value(No));
    DL_RULE(db.query, (Value, Left, Right),
            db.caller_value(Value) <= db.value_arith(Value, Left, Right),
            db.caller_value(Left));
    DL_RULE(db.query, (Value, Left, Right),
            db.caller_value(Value) <= db.value_arith(Value, Left, Right),
            db.caller_value(Right));
    DL_RULE(db.query, (Value, Place, Point),
            db.caller_value(Value) <= db.value_decay(Value, Place, Point),
            db.caller_place(Place));

    DL_RULE(db.query, (Point, Slot, Value),
            db.caller_slot(Point, Slot) <= db.slot_holds(Point, Slot, Value),
            db.caller_value(Value));

    DL_RULE(db.query, (Point, Fn, Place, Value, Base),
            db.store_base(Point, Base) <= db.point_fn(Point, Fn),
            db.event_store(Point, Place, Value), db.deref_base(Place, Base));
    DL_RULE(db.query, (Point, Base, Origin),
            db.base_known(Point, Base) <= db.store_base(Point, Base),
            db.slot_alias(Point, Base, Origin));
    DL_RULE(db.query, (Point, Base, Origin),
            db.base_known(Point, Base) <= db.store_base(Point, Base),
            db.value_origin_of(Base, Origin));
    DL_RULE(db.query, (Point, Base),
            db.base_known(Point, Base) <= db.store_base(Point, Base),
            db.caller_place(Base));
    DL_RULE(db.query, (Point, Base),
            db.base_known(Point, Base) <= db.store_base(Point, Base),
            db.caller_slot(Point, Base));
    DL_RULE(db.query, (Point, Base),
            db.base_known(Point, Base) <= db.store_base(Point, Base),
            db.global_var(Base), db.pointer_slot(Base));

    DL_RULE(db.query, (Call, Fn, Start, Mid, Place),
            db.call_read(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_read(Fn, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Place),
            db.call_exclusive(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_write(Fn, Place),
            !db.effective_drop(Fn, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Place),
            db.call_return(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_return(Fn, Place));
    DL_RULE(db.query, (Call, Mid, Place, Result),
            db.value_origin_of(Result, Place) <=
                db.call_return(Mid, Place), db.value_call(Result, Call),
            db.value_point(Call, Mid));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Param, Level, Role,
                      Origin),
            db.call_shared(Mid, Origin) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.call_arg(Call, Index, Value), db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == borrow_role,
            db.value_origin_of(Value, Origin));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Param, Level, Role,
                      Origin),
            db.call_mutable(Mid, Origin) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.call_arg(Call, Index, Value), db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == mut_borrow_role,
            db.value_origin_of(Value, Origin));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Callee, Place),
            db.call_read(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.fn_invoke(Fn, Index), db.call_arg(Call, Index, Value),
            db.fn_value(Value, Callee), db.effective_read(Callee, Place));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Callee, Place),
            db.call_exclusive(Mid, Place) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.fn_invoke(Fn, Index), db.call_arg(Call, Index, Value),
            db.fn_value(Value, Callee), db.effective_write(Callee, Place));
    DL_RULE(db.query, (Fn, Index, Place, Type, Kind, Pointee, Level, Role),
            db.out_param(Fn, Index, Place) <=
                db.fn_param(Fn, Index, Place),
                db.role_resolved(Place, Level, Role), Level == level0,
                Role == mut_borrow_role,
                db.place_type(Place, Type), db.type_kind(Type, Kind),
                Kind == pointer_kind,
                db.type_pointee(Type, Pointee),
                db.contains_pointer(Pointee), db.fn_defined(Fn));
    DL_RULE(db.query, (Fn, Index, Point, Place, Deref, Value),
            db.out_store(Fn, Index, Point) <=
                db.point_fn(Point, Fn), db.out_param(Fn, Index, Place),
                db.place_deref(Deref, Place),
                db.event_store(Point, Deref, Value));
    DL_RULE(db.query, (Entry, Fn, Index, Place),
            db.out_may_uninit(Entry, Fn, Index) <=
                db.fn_entry(Fn, Entry), db.out_param(Fn, Index, Place));
    DL_RULE(db.query, (Point, Fn, Index, From),
            db.out_may_uninit(Point, Fn, Index) <=
                db.flow_edge(From, Point),
                db.out_may_uninit(From, Fn, Index),
                !db.out_store(Fn, Index, Point));
    DL_RULE(db.query, (Fn, Index, Point, Place, Deref, Value),
            db.out_read_before_write(Fn, Index) <=
                db.out_may_uninit(Point, Fn, Index),
                db.out_param(Fn, Index, Place),
                db.place_deref(Deref, Place),
                db.event_load(Point, Deref, Value));
    DL_RULE(db.query, (Fn, Index, Point),
            db.inferred_may_init(Fn, Index) <= db.out_store(Fn, Index, Point));
    DL_RULE(db.query, (Fn, Index, Exit, Place, State),
            db.inferred_init(Fn, Index, State) <=
                db.fn_exit(Fn, Exit), db.out_param(Fn, Index, Place),
                db.inferred_may_init(Fn, Index),
                !db.out_read_before_write(Fn, Index),
                !db.out_may_uninit(Exit, Fn, Index),
                df::datalog::Const({init_live_state})(State));
    DL_RULE(db.query, (Fn, Index, Place),
            db.inferred_out(Fn, Index) <=
                db.out_param(Fn, Index, Place),
                db.inferred_may_init(Fn, Index),
                !db.out_read_before_write(Fn, Index));
    DL_RULE(db.query, (Entry, Fn, Index, Place, Deref),
            db.uninit_after(Entry, Deref) <=
                db.fn_entry(Fn, Entry), db.inferred_out(Fn, Index),
                db.fn_param(Fn, Index, Place), db.place_deref(Deref, Place));
    DL_RULE(db.query, (Fn, Index),
            db.effective_out(Fn, Index) <= db.fn_out(Fn, Index));
    DL_RULE(db.query, (Fn, Index),
            db.effective_out(Fn, Index) <= db.inferred_out(Fn, Index));
    DL_RULE(db.query, (Fn, Index, State),
            db.effective_init(Fn, Index, State) <= db.fn_init(Fn, Index, State));
    DL_RULE(db.query, (Fn, Index, State),
            db.effective_init(Fn, Index, State) <=
                db.inferred_init(Fn, Index, State));
    DL_RULE(db.query, (Fn, Index),
            db.effective_may_init(Fn, Index) <= db.fn_may_init(Fn, Index));
    DL_RULE(db.query, (Fn, Index),
            db.effective_may_init(Fn, Index) <= db.inferred_may_init(Fn, Index));
    DL_RULE(db.query, (Fn, Index, State),
            db.fn_init_any(Fn, Index) <= db.effective_init(Fn, Index, State));

    DL_RULE(db.query, (Callee, Place),
            db.callback_unsafe(Callee) <= db.effective_drop(Callee, Place));
    DL_RULE(db.query, (Callee, Index),
            db.callback_unsafe(Callee) <= db.fn_retain(Callee, Index));
    DL_RULE(db.query, (Callee, Index),
            db.callback_unsafe(Callee) <= db.effective_out(Callee, Index));
    DL_RULE(db.query, (Callee, Index, State),
            db.callback_unsafe(Callee) <= db.effective_init(Callee, Index, State),
            State != init_null_state);
    DL_RULE(db.query, (Callee, Index),
            db.callback_unsafe(Callee) <= db.effective_may_init(Callee, Index));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Callee, Name),
            db.err_callback_effect(Point, Name) <=
                db.fn_call(Call, Fn, Point), db.fn_invoke(Fn, Index),
                db.call_arg(Call, Index, Value), db.fn_value(Value, Callee),
                db.callback_unsafe(Callee), db.decl_name(Callee, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Type, TypeKind,
                      Pointee, Name),
            db.err_invalidate_type(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.fn_invalidate(Fn, Index), db.call_arg(Call, Index, Value),
                db.value_root_type(Value, Type),
                db.type_kind(Type, TypeKind),
                TypeKind == pointer_kind,
                db.type_pointee(Type, Pointee),
                db.contains_pointer(Pointee),
                !db.destroy_for(Pointee, Fn), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Value, Type, TypeKind,
                      Pointee, PointeeKind, Name),
            db.err_invalidate_type(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.fn_invalidate(Fn, Index), db.call_arg(Call, Index, Value),
                db.value_root_type(Value, Type),
                db.type_kind(Type, TypeKind),
                TypeKind == pointer_kind,
                db.type_pointee(Type, Pointee),
                db.type_kind(Pointee, PointeeKind),
                PointeeKind == void_kind,
                !db.destroy_for(Pointee, Fn), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Point, Slot, Origin),
            db.shared_loan(Point, Slot, Origin) <=
                db.slot_alias(Point, Slot, Origin), db.borrow_place(Slot));
    DL_RULE(db.query, (Point, Slot, Origin),
            db.mutable_loan(Point, Slot, Origin) <=
                db.slot_alias(Point, Slot, Origin),
            db.mut_borrow_place(Slot));
    DL_RULE(db.query, (Point, Slot, Value, Array),
            db.shared_loan(Point, Slot, Array) <=
                db.slot_holds(Point, Slot, Value),
                db.borrow_place(Slot), db.pointer_slot(Slot),
                db.value_array_origin(Value, Array));
    DL_RULE(db.query, (Point, Slot, Value, Array),
            db.mutable_loan(Point, Slot, Array) <=
                db.slot_holds(Point, Slot, Value),
                db.mut_borrow_place(Slot), db.pointer_slot(Slot),
                db.value_array_origin(Value, Array));
    DL_RULE(db.query, (Point, LoanSlot, Value, Owner, Origin, Load, Place),
            db.shared_subtree_loan(Point, LoanSlot, Origin) <=
                db.event_bind(Point, LoanSlot, Value), db.borrow_place(LoanSlot),
                db.pointer_slot(LoanSlot),
                db.event_load(Load, Place, Value),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Root, Owner, Origin, Load,
                      Place),
            db.shared_subtree_loan(Point, LoanSlot, Origin) <=
                db.event_bind(Point, LoanSlot, Value), db.borrow_place(LoanSlot),
                db.pointer_slot(LoanSlot), db.value_root(Value, Root),
                db.event_load(Load, Place, Root),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Owner, Origin, Load, Place),
            db.shared_subtree_loan(Point, LoanSlot, Origin) <=
                db.event_store(Point, LoanSlot, Value),
                db.borrow_place(LoanSlot), db.pointer_slot(LoanSlot),
                db.event_load(Load, Place, Value),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Owner, Origin, Rhs, Load,
                      Place),
            db.shared_subtree_loan(Point, LoanSlot, Origin) <=
                db.assign_value(Value, Point, LoanSlot, Rhs),
                db.borrow_place(LoanSlot), db.pointer_slot(LoanSlot),
                db.event_load(Load, Place, Rhs),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Root, Owner, Origin, Rhs, Load,
                      Place),
            db.shared_subtree_loan(Point, LoanSlot, Origin) <=
                db.assign_value(Value, Point, LoanSlot, Rhs),
                db.borrow_place(LoanSlot), db.pointer_slot(LoanSlot),
                db.value_root(Rhs, Root), db.event_load(Load, Place, Root),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Owner, Origin, Load, Place),
            db.mutable_subtree_loan(Point, LoanSlot, Origin) <=
                db.event_bind(Point, LoanSlot, Value),
                db.mut_borrow_place(LoanSlot), db.pointer_slot(LoanSlot),
                db.event_load(Load, Place, Value),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Root, Owner, Origin, Load,
                      Place),
            db.mutable_subtree_loan(Point, LoanSlot, Origin) <=
                db.event_bind(Point, LoanSlot, Value),
                db.mut_borrow_place(LoanSlot), db.pointer_slot(LoanSlot),
                db.value_root(Value, Root), db.event_load(Load, Place, Root),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Owner, Origin, Load, Place),
            db.mutable_subtree_loan(Point, LoanSlot, Origin) <=
                db.event_store(Point, LoanSlot, Value),
                db.mut_borrow_place(LoanSlot), db.pointer_slot(LoanSlot),
                db.event_load(Load, Place, Value),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Owner, Origin, Rhs, Load,
                      Place),
            db.mutable_subtree_loan(Point, LoanSlot, Origin) <=
                db.assign_value(Value, Point, LoanSlot, Rhs),
                db.mut_borrow_place(LoanSlot), db.pointer_slot(LoanSlot),
                db.event_load(Load, Place, Rhs),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, LoanSlot, Value, Root, Owner, Origin, Rhs, Load,
                      Place),
            db.mutable_subtree_loan(Point, LoanSlot, Origin) <=
                db.assign_value(Value, Point, LoanSlot, Rhs),
                db.mut_borrow_place(LoanSlot), db.pointer_slot(LoanSlot),
                db.value_root(Rhs, Root), db.event_load(Load, Place, Root),
                db.owner_subtree(Place, Owner),
                db.slot_alias(Point, Owner, Origin));
    DL_RULE(db.query, (Point, Slot, Origin, From),
            db.shared_subtree_loan(Point, Slot, Origin) <=
                db.flow_edge(From, Point),
                db.shared_subtree_loan(From, Slot, Origin),
                !db.strong_at(Point, Slot));
    DL_RULE(db.query, (Point, Slot, Origin, From),
            db.mutable_subtree_loan(Point, Slot, Origin) <=
                db.flow_edge(From, Point),
                db.mutable_subtree_loan(From, Slot, Origin),
                !db.strong_at(Point, Slot));
    DL_RULE(db.query, (Point, Slot, Value, Origin),
            db.use_shared(Point, Slot, Origin) <=
                db.event_load(Point, Slot, Value),
            db.slot_alias(Point, Slot, Origin), db.borrow_place(Slot),
            db.pointer_slot(Slot));
    DL_RULE(db.query, (Point, Slot, Value, Origin),
            db.use_mutable(Point, Slot, Origin) <=
                db.event_load(Point, Slot, Value),
            db.slot_alias(Point, Slot, Origin), db.mut_borrow_place(Slot),
            db.pointer_slot(Slot));
    DL_RULE(db.query, (Point, Slot, Value, Place, Origin),
            db.use_mutable(Point, Slot, Origin) <=
                db.event_store(Point, Place, Value),
            db.deref_base(Place, Slot),
            db.slot_alias(Point, Slot, Origin), db.mut_borrow_place(Slot),
            db.pointer_slot(Slot));
    DL_RULE(db.query, (Point, Slot, Value),
            db.shared_value(Value) <= db.event_load(Point, Slot, Value),
            db.borrow_place(Slot), db.pointer_slot(Slot));
    DL_RULE(db.query, (Point, Slot, Value),
            db.mutable_value(Value) <= db.event_load(Point, Slot, Value),
            db.mut_borrow_place(Slot), db.pointer_slot(Slot));
    DL_RULE(db.query, (Result, Point, Place, Rhs),
            db.shared_value(Result) <=
                db.assign_value(Result, Point, Place, Rhs),
            db.shared_value(Rhs));
    DL_RULE(db.query, (Result, Point, Place, Rhs),
            db.mutable_value(Result) <=
                db.assign_value(Result, Point, Place, Rhs),
            db.mutable_value(Rhs));
    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.shared_value(Value) <= db.value_cast(Value, Source, Kind, Type),
            db.shared_value(Source));
    DL_RULE(db.query, (Value, Source, Kind, Type),
            db.mutable_value(Value) <= db.value_cast(Value, Source, Kind, Type),
            db.mutable_value(Source));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.shared_value(Value) <= db.value_select(Value, Cond, Yes, No),
            db.shared_value(Yes));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.shared_value(Value) <= db.value_select(Value, Cond, Yes, No),
            db.shared_value(No));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.mutable_value(Value) <= db.value_select(Value, Cond, Yes, No),
            db.mutable_value(Yes));
    DL_RULE(db.query, (Value, Cond, Yes, No),
            db.mutable_value(Value) <= db.value_select(Value, Cond, Yes, No),
            db.mutable_value(No));
    DL_RULE(db.query, (Point, Slot, Origin),
            db.demand_shared(Point, Slot, Origin) <=
                db.use_shared(Point, Slot, Origin));
    DL_RULE(db.query, (Point, Next, Slot, Origin),
            db.demand_shared(Point, Slot, Origin) <=
                db.flow_edge(Point, Next),
                db.demand_shared(Next, Slot, Origin),
                !db.strong_at(Next, Slot));
    DL_RULE(db.query, (Point, Slot, Origin),
            db.demand_mutable(Point, Slot, Origin) <=
                db.use_mutable(Point, Slot, Origin));
    DL_RULE(db.query, (Point, Next, Slot, Origin),
            db.demand_mutable(Point, Slot, Origin) <=
                db.flow_edge(Point, Next),
                db.demand_mutable(Next, Slot, Origin),
                !db.strong_at(Next, Slot));
    DL_RULE(db.query, (Point, Slot, Origin, Value, Array),
            db.demand_mutable(Point, Slot, Array) <=
                db.use_mutable(Point, Slot, Origin),
                db.slot_holds(Point, Slot, Value),
                db.value_array_origin(Value, Array));
    DL_RULE(db.query, (Point, Slot, Origin, Value, Array),
            db.demand_shared(Point, Slot, Array) <=
                db.use_shared(Point, Slot, Origin),
                db.slot_holds(Point, Slot, Value),
                db.value_array_origin(Value, Array));
    DL_RULE(db.query, (Point, Slot, Origin),
            db.demand_shared(Point, Slot, Origin) <=
                db.shared_loan(Point, Slot, Origin), db.caller_place(Slot));
    DL_RULE(db.query, (Next, Slot, Origin, Point),
            db.demand_shared(Next, Slot, Origin) <=
                db.flow_edge(Point, Next),
                db.demand_shared(Point, Slot, Origin), db.caller_place(Slot),
                !db.strong_at(Next, Slot));
    DL_RULE(db.query, (Point, Slot, Origin),
            db.demand_mutable(Point, Slot, Origin) <=
                db.mutable_loan(Point, Slot, Origin), db.caller_place(Slot));
    DL_RULE(db.query, (Next, Slot, Origin, Point),
            db.demand_mutable(Next, Slot, Origin) <=
                db.flow_edge(Point, Next),
                db.demand_mutable(Point, Slot, Origin), db.caller_place(Slot),
                !db.strong_at(Next, Slot));
    DL_RULE(db.query, (Point, Slot, Value, Origin),
            db.demand_shared(Point, Slot, Origin) <=
                db.event_load(Point, Slot, Value), db.pointer_slot(Slot),
                db.shared_subtree_loan(Point, Slot, Origin));
    DL_RULE(db.query, (Point, Slot, Value, Origin),
            db.demand_mutable(Point, Slot, Origin) <=
                db.event_load(Point, Slot, Value), db.pointer_slot(Slot),
                db.mutable_subtree_loan(Point, Slot, Origin));
    DL_RULE(db.query, (Point, Slot, Place, Value, Origin),
            db.demand_mutable(Point, Slot, Origin) <=
                db.event_store(Point, Place, Value), db.deref_base(Place, Slot),
                db.mutable_subtree_loan(Point, Slot, Origin));
    DL_RULE(db.query, (Use, ReadPlace, Value, Call, Fn, Start, Mid, SourceIndex,
                      TargetIndex, SourceValue, Origin, TargetPlace, SourceParam,
                      Level, Role),
            db.demand_mutable(Use, TargetPlace, Origin) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.after_call(Mid, Use),
                db.event_load(Use, ReadPlace, Value),
                db.place_within(ReadPlace, TargetPlace),
                !db.pointer_slot(TargetPlace),
                db.effective_bound(Fn, SourceIndex, TargetIndex),
                db.call_arg(Call, SourceIndex, SourceValue),
                db.value_origin_of(SourceValue, Origin),
                db.fn_param(Fn, SourceIndex, SourceParam),
                db.role_resolved(SourceParam, Level, Role),
                Level == level0,
                Role == mut_borrow_role,
                db.call_arg_address(Call, TargetIndex),
                db.call_arg_place(Call, TargetIndex, TargetPlace));
    DL_RULE(db.query, (Point, Slot, Origin),
            db.loan_live_shared(Point, Slot, Origin) <=
                db.demand_shared(Point, Slot, Origin));
    DL_RULE(db.query, (Point, Slot, Origin),
            db.loan_live_mutable(Point, Slot, Origin) <=
                db.demand_mutable(Point, Slot, Origin));
    DL_RULE(db.query, (Point, Slot, Other, Origin),
            db.loan_live_shared(Point, Slot, Origin) <=
                db.slot_alias(Point, Slot, Origin),
            db.demand_shared(Point, Other, Origin),
            db.slot_alias(Point, Other, Origin));
    DL_RULE(db.query, (Point, Slot, Other, Origin),
            db.loan_live_mutable(Point, Slot, Origin) <=
                db.slot_alias(Point, Slot, Origin),
            db.demand_mutable(Point, Other, Origin),
            db.slot_alias(Point, Other, Origin));
    DL_RULE(db.query, (Point, StorePlace, Value, Call, Fn, Start, Mid,
                      SourceIndex, TargetIndex, SourceValue, Origin, TargetPlace,
                      SourceParam, Level, Role, Name),
            db.err_mut_conflict(Point, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.after_call(Mid, Point),
                db.event_store(Point, StorePlace, Value),
                db.demand_mutable(Point, TargetPlace, Origin),
                db.place_overlap(StorePlace, Origin),
                !db.pointer_slot(TargetPlace),
                db.effective_bound(Fn, SourceIndex, TargetIndex),
                db.call_arg(Call, SourceIndex, SourceValue),
                db.value_origin_of(SourceValue, Origin),
                db.fn_param(Fn, SourceIndex, SourceParam),
                db.role_resolved(SourceParam, Level, Role),
                Level == level0,
                Role == mut_borrow_role,
                db.call_arg_address(Call, TargetIndex),
                db.call_arg_place(Call, TargetIndex, TargetPlace),
                db.slot_name(StorePlace, Name));
    DL_RULE(db.query, (Point, Place, Value),
            db.generation(Point, Place) <= db.event_bind(Point, Place, Value),
            db.uninit_value(Value));
    DL_RULE(db.query, (Point, Slot, Before, Target),
            db.stale_after(Point, Slot) <= db.generation(Point, Target),
            db.flow_edge(Before, Point), db.slot_alias(Before, Slot, Target),
            Slot != Target);
    DL_RULE(db.query, (Point, Slot),
            db.stale_after(Point, Slot) <= db.stale_before(Point, Slot),
            !db.strong_at(Point, Slot));
    DL_RULE(db.query, (Point, Slot, From),
            db.stale_before(Point, Slot) <= db.flow_edge(From, Point),
            db.stale_after(From, Slot));
    DL_RULE(db.query, (Point, Slot, Value, Origin, LoanSlot, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_bind(Point, Slot, Value),
            db.mut_borrow_place(Slot), db.value_origin_of(Value, Origin),
            db.shared_loan(Point, LoanSlot, Origin),
            db.loan_live_shared(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, LoanSlot, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_bind(Point, Slot, Value),
            db.mut_borrow_place(Slot), db.value_origin_of(Value, Origin),
            db.mutable_loan(Point, LoanSlot, Origin),
            db.loan_live_mutable(Point, LoanSlot, Origin),
            Slot != LoanSlot,
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, LoanSlot, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_store(Point, Slot, Value),
            db.mut_borrow_place(Slot), db.value_origin_of(Value, Origin),
            db.shared_loan(Point, LoanSlot, Origin),
            db.loan_live_shared(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, LoanSlot, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_store(Point, Slot, Value),
            db.mut_borrow_place(Slot), db.value_origin_of(Value, Origin),
            db.mutable_loan(Point, LoanSlot, Origin),
            db.loan_live_mutable(Point, LoanSlot, Origin),
            Slot != LoanSlot,
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, LoanSlot, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_bind(Point, Slot, Value),
            db.borrow_place(Slot), db.value_origin_of(Value, Origin),
            db.mutable_loan(Point, LoanSlot, Origin),
            db.loan_live_mutable(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, LoanSlot, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_store(Point, Slot, Value),
            db.borrow_place(Slot), db.value_origin_of(Value, Origin),
            db.mutable_loan(Point, LoanSlot, Origin),
            db.loan_live_mutable(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, LoanSlot, Name),
            db.err_mutated_borrow(Point, Name) <=
                db.event_store(Point, Slot, Value),
            db.shared_loan(Point, LoanSlot, Origin),
            db.place_overlap(Slot, Origin),
            db.loan_live_shared(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, Name),
            db.err_mutated_borrow(Point, Name) <=
                db.event_store(Point, Slot, Value),
            db.retained_shared(Point, Origin), db.place_overlap(Slot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_store(Point, Slot, Value),
            db.retained_mutable(Point, Origin), db.place_overlap(Slot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_load(Point, Slot, Value),
            db.retained_mutable(Point, Origin), db.place_overlap(Slot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Origin, Kind, Name),
            db.err_mutated_borrow(Point, Name) <=
                db.mutable_loan(Point, Slot, Origin),
            db.place_storage(Origin, Kind),
            Kind == literal_storage,
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Place, Value, Storage, Kind, Name),
            db.err_mutated_borrow(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.place_within(Place, Storage),
            db.place_storage(Storage, Kind),
            Kind == literal_storage,
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, LoanSlot, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_store(Point, Slot, Value),
            db.mutable_loan(Point, LoanSlot, Origin),
            db.place_overlap(Slot, Origin),
            !db.deref_base(Slot, LoanSlot),
            db.loan_live_mutable(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, LoanSlot, Origin, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_load(Point, Slot, Value),
            db.mutable_loan(Point, LoanSlot, Origin),
            db.place_within(Slot, Origin),
            db.loan_live_mutable(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, SharedSlot, SharedOrigin, MutSlot, MutOrigin,
                      Name),
            db.err_mut_conflict(Point, Name) <=
                db.shared_loan(Point, SharedSlot, SharedOrigin),
            db.loan_live_shared(Point, SharedSlot, SharedOrigin),
            db.mutable_loan(Point, MutSlot, MutOrigin),
            db.loan_live_mutable(Point, MutSlot, MutOrigin),
            db.place_overlap(SharedOrigin, MutOrigin),
            db.slot_name(MutSlot, Name));
    DL_RULE(db.query, (Point, FirstSlot, FirstOrigin, SecondSlot, SecondOrigin,
                      Name),
            db.err_mut_conflict(Point, Name) <=
                db.mutable_loan(Point, FirstSlot, FirstOrigin),
            db.loan_live_mutable(Point, FirstSlot, FirstOrigin),
            db.mutable_loan(Point, SecondSlot, SecondOrigin),
            db.loan_live_mutable(Point, SecondSlot, SecondOrigin),
            FirstSlot != SecondSlot,
            db.place_overlap(FirstOrigin, SecondOrigin),
            db.slot_name(FirstSlot, Name));
    DL_RULE(db.query, (Point, Slot, Before, Origin, LoanSlot, Name),
            db.err_borrow_moved(Point, Name) <= db.move_source(Point, Slot),
            db.owner_place(Slot), db.flow_edge(Before, Point),
            db.slot_alias(Before, Slot, Origin),
            db.shared_loan(Before, LoanSlot, Origin),
            db.loan_live_shared(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Before, Origin, LoanSlot, Name),
            db.err_borrow_moved(Point, Name) <= db.move_source(Point, Slot),
            db.owner_place(Slot), db.flow_edge(Before, Point),
            db.slot_alias(Before, Slot, Origin),
            db.mutable_loan(Before, LoanSlot, Origin),
            db.loan_live_mutable(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Before, Origin, LoanSlot, Name),
            db.err_borrow_moved(Point, Name) <= db.move_source(Point, Slot),
            db.owner_place(Slot), db.flow_edge(Before, Point),
            db.slot_alias(Before, Slot, Origin),
            db.shared_subtree_loan(Before, LoanSlot, Origin),
            db.loan_live_shared(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Before, Origin, LoanSlot, Name),
            db.err_borrow_moved(Point, Name) <= db.move_source(Point, Slot),
            db.owner_place(Slot), db.flow_edge(Before, Point),
            db.slot_alias(Before, Slot, Origin),
            db.mutable_subtree_loan(Before, LoanSlot, Origin),
            db.loan_live_mutable(Point, LoanSlot, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Place, Value, Owner, Origin, LoanSlot, Before,
                      Name),
            db.err_borrow_moved(Point, Name) <=
                db.event_store(Point, Place, Value), db.owner_place(Place),
                db.owner_subtree(Place, Owner), db.flow_edge(Before, Point),
                db.slot_alias(Before, Owner, Origin),
                db.shared_subtree_loan(Before, LoanSlot, Origin),
                db.loan_live_shared(Point, LoanSlot, Origin),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Place, Value, Owner, Origin, LoanSlot, Before,
                      Name),
            db.err_borrow_moved(Point, Name) <=
                db.event_store(Point, Place, Value), db.owner_place(Place),
                db.owner_subtree(Place, Owner), db.flow_edge(Before, Point),
                db.slot_alias(Before, Owner, Origin),
                db.mutable_subtree_loan(Before, LoanSlot, Origin),
                db.loan_live_mutable(Point, LoanSlot, Origin),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Deref, Slot, Place, Value, Before, Origin,
                      LoanSlot, Name),
            db.err_borrow_moved(Point, Name) <=
                db.event_store(Point, Deref, Value), db.place_deref(Deref, Slot),
                db.address_holds(Point, Slot, Place), db.owner_place(Place),
                !db.address_multi(Point, Slot), !db.address_unknown(Point, Slot),
                db.flow_edge(Before, Point),
                db.slot_alias(Before, Place, Origin),
                db.shared_subtree_loan(Before, LoanSlot, Origin),
                db.loan_live_shared(Point, LoanSlot, Origin),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Deref, Slot, Place, Value, Before, Origin,
                      LoanSlot, Name),
            db.err_borrow_moved(Point, Name) <=
                db.event_store(Point, Deref, Value), db.place_deref(Deref, Slot),
                db.address_holds(Point, Slot, Place), db.owner_place(Place),
                !db.address_multi(Point, Slot), !db.address_unknown(Point, Slot),
                db.flow_edge(Before, Point),
                db.slot_alias(Before, Place, Origin),
                db.mutable_subtree_loan(Before, LoanSlot, Origin),
                db.loan_live_mutable(Point, LoanSlot, Origin),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Place, Value, Origin, LoanSlot, Slot, Name),
            db.err_mut_conflict(Point, Name) <=
                db.event_load(Point, Place, Value),
                db.mutable_loan(Point, LoanSlot, Origin),
                db.under_deref(Place, Slot),
                db.slot_alias(Point, Slot, Origin),
                db.loan_live_mutable(Point, LoanSlot, Origin),
                Slot != LoanSlot,
                db.slot_name(Slot, Name));

    DL_RULE(db.query, (Mid, EffectPlace, Origin, LoanSlot, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_read(Mid, EffectPlace),
            db.mutable_loan(Mid, LoanSlot, Origin),
            db.place_overlap(EffectPlace, Origin),
            db.loan_live_mutable(Mid, LoanSlot, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, LoanSlot, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_read(Mid, EffectPlace),
            db.slot_alias(Mid, EffectPlace, Origin),
            db.mutable_loan(Mid, LoanSlot, Origin),
            db.loan_live_mutable(Mid, LoanSlot, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_read(Mid, EffectPlace),
            db.call_mutable(Mid, Origin),
            db.place_overlap(EffectPlace, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, LoanSlot, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.shared_loan(Mid, LoanSlot, Origin),
            db.place_overlap(EffectPlace, Origin),
            db.loan_live_shared(Mid, LoanSlot, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, LoanSlot, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.mutable_loan(Mid, LoanSlot, Origin),
            db.place_overlap(EffectPlace, Origin),
            db.loan_live_mutable(Mid, LoanSlot, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, LoanSlot, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.slot_alias(Mid, EffectPlace, Origin),
            db.shared_loan(Mid, LoanSlot, Origin),
            db.loan_live_shared(Mid, LoanSlot, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, LoanSlot, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.slot_alias(Mid, EffectPlace, Origin),
            db.mutable_loan(Mid, LoanSlot, Origin),
            db.loan_live_mutable(Mid, LoanSlot, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.call_shared(Mid, Origin),
            db.place_overlap(EffectPlace, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, EffectPlace, Origin, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.call_exclusive(Mid, EffectPlace),
            db.call_mutable(Mid, Origin),
            db.place_overlap(EffectPlace, Origin),
            db.slot_name(EffectPlace, Name));
    DL_RULE(db.query, (Mid, Call, Fn, Start, FirstIndex, FirstPlace, FirstBase,
                      FirstConstant, SecondIndex, SecondPlace, SecondBase,
                      SecondConstant, Param, Level, Role, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.call_arg_place(Call, FirstIndex, FirstPlace),
            db.fn_param(Fn, FirstIndex, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == mut_borrow_role,
            db.place_index(FirstPlace, FirstBase, FirstConstant),
            db.call_arg_place(Call, SecondIndex, SecondPlace),
            db.place_index(SecondPlace, SecondBase, SecondConstant),
            FirstIndex != SecondIndex,
            db.place_overlap(FirstBase, SecondBase),
            db.slot_name(FirstPlace, Name));
    DL_RULE(db.query, (Mid, Call, Fn, Start, FirstIndex, FirstPlace, FirstParam,
                      FirstLevel, FirstRole, FirstDeref, SecondIndex,
                      SecondValue, SecondOrigin, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.call_arg_place(Call, FirstIndex, FirstPlace),
            db.fn_param(Fn, FirstIndex, FirstParam),
            db.role_resolved(FirstParam, FirstLevel, FirstRole),
            FirstLevel == level0,
            FirstRole == mut_borrow_role,
            db.place_deref(FirstDeref, FirstPlace),
            db.call_arg(Call, SecondIndex, SecondValue),
            db.value_origin_of(SecondValue, SecondOrigin),
            db.place_within(SecondOrigin, FirstDeref),
            FirstIndex != SecondIndex,
            db.slot_name(FirstPlace, Name));
    DL_RULE(db.query, (Mid, Call, Fn, Start, FirstIndex, FirstPlace, FirstDeref,
                      SecondIndex, SecondParam, SecondLevel, SecondRole,
                      SecondValue, SecondOrigin, Name),
            db.err_mut_conflict(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.call_arg_place(Call, FirstIndex, FirstPlace),
            db.place_deref(FirstDeref, FirstPlace),
            db.call_arg(Call, SecondIndex, SecondValue),
            db.fn_param(Fn, SecondIndex, SecondParam),
            db.role_resolved(SecondParam, SecondLevel, SecondRole),
            SecondLevel == level0,
            SecondRole == mut_borrow_role,
            db.value_origin_of(SecondValue, SecondOrigin),
            db.place_within(SecondOrigin, FirstDeref),
            FirstIndex != SecondIndex,
            db.slot_name(FirstPlace, Name));

    DL_RULE(db.query, (Point, Slot, Value, Origin, Name),
            db.err_uaf(Point, Name) <= db.event_load(Point, Slot, Value),
            db.value_origin_of(Value, Origin), db.ended_before(Point, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, Name),
            db.err_uaf(Point, Name) <= db.event_bind(Point, Slot, Value),
            db.value_origin_of(Value, Origin), db.ended_before(Point, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Origin, Name),
            db.err_uaf(Point, Name) <= db.event_store(Point, Slot, Value),
            db.value_origin_of(Value, Origin), db.ended_before(Point, Origin),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Slot, Value, Name),
            db.err_uaf(Point, Name) <= db.event_load(Point, Slot, Value),
            db.pointer_slot(Slot), db.stale_before(Point, Slot),
            db.slot_name(Slot, Name));
    DL_RULE(db.query, (Point, Place, Value, Base, Name),
            db.err_uaf(Point, Name) <= db.event_load(Point, Place, Value),
            db.deref_base(Place, Base), db.stale_before(Point, Base),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Place, Value, Base, Name),
            db.err_uaf(Point, Name) <= db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.stale_before(Point, Base),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Fn, Value, Origin, Form),
            db.err_dangling_ret(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.value_origin_of(Value, Origin), db.decl_form(Origin, Form),
            df::datalog::Member(Form, {form_local, form_parameter}), db.slot_name(Origin, Name),
            db.return_borrow(Fn));
    DL_RULE(db.query, (Point, Name, Fn, Value, Origin, Base, End),
            db.err_dangling_ret(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.value_origin_of(Value, Origin),
            db.place_within(Origin, Base), db.lifetime_end(Base, End),
            db.slot_name(Origin, Name), db.return_borrow(Fn));
    DL_RULE(db.query, (Point, Name, Fn, Value, RetPlace, Field, FieldValue,
                      Origin, Form),
            db.err_dangling_ret(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.event_return_place(Fn, Point, RetPlace),
            db.place_within(Field, RetPlace), db.borrow_place(Field),
            db.slot_holds(Point, Field, FieldValue),
            db.value_origin_of(FieldValue, Origin), db.decl_form(Origin, Form),
            df::datalog::Member(Form, {form_local, form_parameter}), db.slot_name(Origin, Name));
    DL_RULE(db.query, (Point, Name, Fn, Value, RetPlace, Field, FieldValue,
                      Origin, Form),
            db.err_dangling_ret(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.event_return_place(Fn, Point, RetPlace),
            db.place_within(Field, RetPlace), db.mut_borrow_place(Field),
            db.slot_holds(Point, Field, FieldValue),
            db.value_origin_of(FieldValue, Origin), db.decl_form(Origin, Form),
            df::datalog::Member(Form, {form_local, form_parameter}), db.slot_name(Origin, Name));
    DL_RULE(db.query, (Point, Name, Fn, Value, RetPlace, Field, FieldValue,
                      Origin, Base, End),
            db.err_dangling_ret(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.event_return_place(Fn, Point, RetPlace),
            db.place_within(Field, RetPlace), db.borrow_place(Field),
            db.slot_holds(Point, Field, FieldValue),
            db.value_origin_of(FieldValue, Origin),
            db.place_within(Origin, Base), db.lifetime_end(Base, End),
            db.slot_name(Origin, Name));
    DL_RULE(db.query, (Point, Name, Fn, Value, RetPlace, Field, FieldValue,
                      Origin, Base, End),
            db.err_dangling_ret(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.event_return_place(Fn, Point, RetPlace),
            db.place_within(Field, RetPlace), db.mut_borrow_place(Field),
            db.slot_holds(Point, Field, FieldValue),
            db.value_origin_of(FieldValue, Origin),
            db.place_within(Origin, Base), db.lifetime_end(Base, End),
            db.slot_name(Origin, Name));
    DL_RULE(db.query, (Fn, Ret, Level, Role),
            db.return_borrow(Fn) <= db.fn_return_entity(Fn, Ret),
            db.role_resolved(Ret, Level, Role),
            Level == level0,
            df::datalog::Member(Role, {borrow_role, mut_borrow_role}));
    DL_RULE(db.query, (Point, Name, Fn, Index, First, Second, Level,
                      FirstRole, SecondRole),
            db.err_contract_mismatch(Point, Name) <=
                db.fn_param(Fn, Index, First),
            db.fn_param(Fn, Index, Second),
            First != Second,
            db.role_resolved(First, Level, FirstRole),
            db.role_resolved(Second, Level, SecondRole),
            FirstRole != SecondRole,
            db.decl_point(First, Point), db.decl_name(First, Name));
    DL_RULE(db.query, (Fn, Index, Place, Level, Point, Name),
            db.err_contract_mismatch(Point, Name) <=
                db.fn_param(Fn, Index, Place), db.role_conflict(Place, Level),
            db.decl_point(Place, Point), db.decl_name(Place, Name));
    DL_RULE(db.query, (Point, Name),
            db.err_contract_mismatch(Point, Name) <=
                db.invalid_lifetime_bound(Point, Name));
    DL_RULE(db.query, (Fn, First, Second, Kind, Place),
            db.decl_effect_shared(Fn, First, Second, Kind, Place) <=
                db.fn_decl_global_effect(Fn, First, Kind, Place),
                db.fn_decl_global_effect(Fn, Second, Kind, Place),
                First != Second);
    DL_RULE(db.query, (Fn, Point, Kind, Place),
            db.decl_has_effect(Fn, Point) <=
                db.fn_decl_global_effect(Fn, Point, Kind, Place));
    DL_RULE(db.query, (Fn, First, Second, Kind, Place, Form, Point, Name),
            db.err_contract_mismatch(Point, Name) <=
                db.fn_decl_global_effect(Fn, First, Kind, Place),
                db.fn_decl(Fn, Second, Form),
                db.decl_has_effect(Fn, Second),
                First != Second,
                !db.decl_effect_shared(Fn, First, Second, Kind, Place),
                db.decl_point(Fn, Point), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Point, Name, Call, Fn, Index, Value, ArgType, Param,
                      ParamType),
            db.err_call_type(Point, Name) <=
                db.fn_call(Call, Fn, Point), db.call_arg(Call, Index, Value),
                db.value_type(Value, ArgType),
                db.fn_param(Fn, Index, Param), db.knr_promoted(Param, Fn),
                db.decl_adjusted_type(Param, ParamType),
                ArgType != ParamType,
                db.decl_name(Fn, Name));
    DL_RULE(db.query, (Point, Name, Call, Fn, Index, Value),
            db.err_call_type(Point, Name) <=
                db.fn_call(Call, Fn, Point), db.call_arg(Call, Index, Value),
                !db.fn_has_param(Fn, Index), !db.fn_variadic(Fn),
                db.decl_name(Fn, Name));
    DL_RULE(db.query, (Entity, First, Second, Point, Name),
            db.err_contract_mismatch(Point, Name) <=
                db.decl_fingerprint(Entity, First),
            db.decl_fingerprint(Entity, Second),
            First != Second,
            !db.decl_incomplete_array(Entity),
            db.decl_point(Entity, Point), db.decl_name(Entity, Name));
    DL_RULE(db.query, (Tag, First, Second, Point, OtherPoint, Name),
            db.err_contract_mismatch(Point, Name) <=
                db.tag_fingerprint(Tag, First, Point),
            db.tag_fingerprint(Tag, Second, OtherPoint),
            First != Second,
            db.tag_name(Tag, Name));
    DL_RULE(db.query, (Entity, Level, Point, OtherPoint, Name),
            db.err_contract_mismatch(Point, Name) <=
                db.role_conflict(Entity, Level),
            db.decl_point(Entity, Point),
            db.decl_point(Entity, OtherPoint),
            Point != OtherPoint,
            db.decl_name(Entity, Name));
    DL_RULE(db.query, (Point, Name, Fn, Index, Place, Level, Role),
            db.err_main_param(Point, Name) <= db.fn_main(Fn),
            db.fn_param(Fn, Index, Place),
            db.role_resolved(Place, Level, Role),
            Role == owner_role,
            db.decl_point(Place, Point), db.decl_name(Place, Name));

    DL_RULE(db.query, (Fn, Index),
            db.contract_slot(Fn, Index) <= db.fn_out(Fn, Index));
    DL_RULE(db.query, (Fn, Index),
            db.contract_slot(Fn, Index) <= db.fn_may_init(Fn, Index));

    DL_RULE(db.query, (Fn, Index, Place, Level, Role, Point, Name),
            db.err_contract_slot(Point, Name) <=
                db.contract_slot(Fn, Index),
            db.fn_param(Fn, Index, Place),
            db.role_resolved(Place, Level, Role),
            Level == level0,
            Role != mut_borrow_role,
            db.decl_point(Place, Point), db.decl_name(Place, Name));
    DL_RULE(db.query, (Fn, Index, Place, Level, Role, Type, Kind, Inner,
                      InnerKind, Point, Name),
            db.err_contract_slot(Point, Name) <=
                db.contract_slot(Fn, Index),
            db.fn_param(Fn, Index, Place),
            db.role_resolved(Place, Level, Role),
            Level == level0,
            db.place_type(Place, Type), db.type_kind(Type, Kind),
            Kind == pointer_kind,
            db.type_pointee(Type, Inner),
            db.type_kind(Inner, InnerKind),
            InnerKind != pointer_kind,
            db.decl_point(Place, Point), db.decl_name(Place, Name));
    DL_RULE(db.query, (Fn, Index, Place, Type, Kind, Point, Name),
            db.err_contract_slot(Point, Name) <=
                db.contract_slot(Fn, Index),
            db.fn_param(Fn, Index, Place), db.place_type(Place, Type),
            db.type_kind(Type, Kind),
            Kind != pointer_kind,
            db.decl_point(Place, Point), db.decl_name(Place, Name));
    DL_RULE(db.query, (Fn, Index, Place, Outer, OuterRole, Inner, InnerRole,
                      Point, Name),
            db.err_contract_slot(Point, Name) <=
                db.contract_slot(Fn, Index),
            db.fn_param(Fn, Index, Place),
            db.role_resolved(Place, Outer, OuterRole),
            Outer == level0,
            OuterRole == mut_borrow_role,
            db.role_resolved(Place, Inner, InnerRole),
            db.level_succ(Inner, Outer),
            InnerRole != owner_role,
            db.decl_point(Place, Point), db.decl_name(Place, Name));

    DL_RULE(db.query, (Fn, Index, Place, Point, Name, State),
            db.err_contract_init(Point, Name) <=
                db.fn_init(Fn, Index, State), db.fn_param(Fn, Index, Place),
            !db.fn_out(Fn, Index), !db.fn_may_init(Fn, Index),
            db.decl_point(Place, Point), db.decl_name(Place, Name));

    DL_RULE(db.query, (Fn, Index, Place, Point, Name),
            db.err_contract_conflict(Point, Name) <=
                db.fn_out(Fn, Index), db.fn_may_init(Fn, Index),
            db.fn_param(Fn, Index, Place),
            db.decl_point(Place, Point), db.decl_name(Place, Name));

    DL_RULE(db.query, (Fn, Index, Place, Level, Role, Point, Name),
            db.err_contract_retain(Point, Name) <=
                db.fn_retain(Fn, Index), db.fn_param(Fn, Index, Place),
            db.role_resolved(Place, Level, Role),
            Level == level0,
            df::datalog::NonMember(Role, {borrow_role, mut_borrow_role}),
            db.decl_point(Place, Point), db.decl_name(Place, Name));
    DL_RULE(db.query, (Fn, Index, Place, Type, Kind, Point, Name),
            db.err_contract_retain(Point, Name) <=
                db.fn_retain(Fn, Index), db.fn_param(Fn, Index, Place),
            db.place_type(Place, Type), db.type_kind(Type, Kind),
            Kind != pointer_kind,
            db.decl_point(Place, Point), db.decl_name(Place, Name));

    DL_RULE(db.query, (Fn, Point, Source, Name),
            db.err_summary_conflict(Point, Name) <=
                db.fn_summary(Fn, Point, Source), db.fn_defined(Fn),
            !db.fn_trust(Fn), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Point, Source, Layer, Name),
            db.err_summary_unbound(Point, Name) <=
                db.fn_summary(Fn, Point, Source),
            db.fn_summary_layer(Fn, Layer),
            Layer == summary_layer,
            !db.checked_decl(Fn), db.decl_name(Fn, Name));

    DL_RULE(db.query, (Point, Base, Name),
            db.err_effect_unknown(Point, Name) <= db.store_base(Point, Base),
            db.slot_name(Base, Name), !db.base_known(Point, Base));
    DL_RULE(db.query, (Point, Name),
            db.err_effect_unknown(Point, Name) <=
                db.invalid_effect(Point, Name));

    DL_RULE(db.query, (Fn, Place, Point, Name),
            db.err_effect_uncovered(Point, Name) <=
                db.inferred_read(Fn, Place), db.has_declared_effect(Fn),
            !db.effect_covered_read(Fn, Place),
            db.decl_point(Fn, Point), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Place, Point, Name),
            db.err_effect_uncovered(Point, Name) <=
                db.inferred_write(Fn, Place), db.has_declared_effect(Fn),
            !db.effect_covered_write(Fn, Place),
            db.decl_point(Fn, Point), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Place, Point, Name),
            db.err_effect_uncovered(Point, Name) <=
                db.inferred_drop(Fn, Place), db.has_declared_effect(Fn),
            !db.effect_covered_drop(Fn, Place),
            db.decl_point(Fn, Point), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Place, Point, Name),
            db.err_effect_uncovered(Point, Name) <=
                db.inferred_return(Fn, Place), db.has_declared_effect(Fn),
            !db.effect_covered_return(Fn, Place),
            db.decl_point(Fn, Point), db.decl_name(Fn, Name));

    DL_RULE(db.query, (Fn, Source, Target, Point, Name),
            db.err_bound_uncovered(Point, Name) <=
                db.inferred_bound(Fn, Source, Target),
            db.has_declared_bound(Fn),
            !db.bound_covered(Fn, Source, Target),
            db.decl_point(Fn, Point), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, G, P, D, Point, Name),
            db.err_effect_conflict(Point, Name) <=
                db.declared_kill(Fn, G), db.global_var(G), db.pointer_slot(G),
            db.declared_effect(Fn, P), db.place_deref(D, G),
            db.place_within(P, D), db.decl_point(Fn, Point),
            db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Place, Ret, Level, Role, Point, Name),
            db.err_effect_conflict(Point, Name) <=
                db.declared_return(Fn, Place),
            db.fn_return_entity(Fn, Ret),
            db.role_resolved(Ret, Level, Role),
            Level == level0,
            Role == owner_role,
            db.decl_point(Fn, Point), db.decl_name(Fn, Name));

    DL_RULE(db.query, (Fn, Index, Place, Deref, Point, Name, State),
            db.err_init_missing(Point, Name) <=
                db.fn_init(Fn, Index, State), db.fn_param(Fn, Index, Place),
            db.place_deref(Deref, Place), db.fn_exit(Fn, Point),
            db.uninit_before(Point, Deref), db.slot_name(Place, Name));
    DL_RULE(db.query, (Fn, Index, Place, Deref, Point, Name, State),
            db.err_init_missing(Point, Name) <=
                db.fn_init(Fn, Index, State), db.fn_param(Fn, Index, Place),
            db.place_deref(Deref, Place), db.fn_exit(Fn, Point),
            db.moved_before(Point, Deref), db.slot_name(Place, Name));

    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Param, ParamType,
                      Pointee, Level, Role, Child, Name),
            db.err_partial_arg(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.call_arg_address(Call, Index),
                db.call_arg_place(Call, Index, Place),
                db.fn_param(Fn, Index, Param),
                db.place_type(Param, ParamType),
                db.type_pointee(ParamType, Pointee),
                db.contains_pointer(Pointee),
                db.role_resolved(Param, Level, Role),
                Level == level0,
                df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
                !db.effective_out(Fn, Index), !db.fn_init_any(Fn, Index),
                !db.effective_may_init(Fn, Index),
                db.place_within(Child, Place), db.pointer_slot(Child),
                db.uninit_before(Mid, Child), db.slot_name(Place, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Param, ParamType,
                      Pointee, Level, Role, Child, Name),
            db.err_partial_arg(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.call_arg_address(Call, Index),
                db.call_arg_place(Call, Index, Place),
                db.fn_param(Fn, Index, Param),
                db.place_type(Param, ParamType),
                db.type_pointee(ParamType, Pointee),
                db.contains_pointer(Pointee),
                db.role_resolved(Param, Level, Role),
                Level == level0,
                df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
                !db.effective_out(Fn, Index), !db.fn_init_any(Fn, Index),
                !db.effective_may_init(Fn, Index),
                db.place_within(Child, Place), db.pointer_slot(Child),
                db.moved_before(Mid, Child), db.slot_name(Place, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Deref, Param,
                      ParamType, Pointee, Level, Role, Child, Name),
            db.err_partial_arg(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.call_arg_nonaddress(Call, Index),
                db.call_arg_place(Call, Index, Place),
                db.place_deref(Deref, Place),
                db.fn_param(Fn, Index, Param),
                db.place_type(Param, ParamType),
                db.type_pointee(ParamType, Pointee),
                db.contains_pointer(Pointee),
                db.role_resolved(Param, Level, Role),
                Level == level0,
                df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
                !db.effective_out(Fn, Index), !db.fn_init_any(Fn, Index),
                !db.effective_may_init(Fn, Index),
                db.place_within(Child, Deref), db.pointer_slot(Child),
                db.uninit_before(Mid, Child), db.slot_name(Place, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Deref, Param,
                      ParamType, Pointee, Level, Role, Child, Name),
            db.err_partial_arg(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.call_arg_nonaddress(Call, Index),
                db.call_arg_place(Call, Index, Place),
                db.place_deref(Deref, Place),
                db.fn_param(Fn, Index, Param),
                db.place_type(Param, ParamType),
                db.type_pointee(ParamType, Pointee),
                db.contains_pointer(Pointee),
                db.role_resolved(Param, Level, Role),
                Level == level0,
                df::datalog::Member(Role, {borrow_role, mut_borrow_role}),
                !db.effective_out(Fn, Index), !db.fn_init_any(Fn, Index),
                !db.effective_may_init(Fn, Index),
                db.place_within(Child, Deref), db.pointer_slot(Child),
                db.moved_before(Mid, Child), db.slot_name(Place, Name));
    DL_RULE(db.query, (Fn, Point, Place, Type, Kind, Child, Name),
            db.err_partial_ret(Point, Name) <=
                db.event_return_place(Fn, Point, Place),
                db.place_type(Place, Type), db.type_kind(Type, Kind),
                Kind == record_kind,
                db.contains_pointer(Type),
                db.place_contains(Child, Place), db.pointer_slot(Child),
                db.uninit_before(Point, Child), db.slot_name(Place, Name));
    DL_RULE(db.query, (Fn, Point, Place, Type, Kind, Child, Before, Name),
            db.err_partial_ret(Point, Name) <=
                db.event_return_place(Fn, Point, Place),
                db.place_type(Place, Type), db.type_kind(Type, Kind),
                Kind == record_kind,
                db.contains_pointer(Type),
                db.place_contains(Child, Place), db.pointer_slot(Child),
                db.flow_edge(Before, Point), db.moved_before(Before, Child),
                db.slot_name(Place, Name));

    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Before, Value,
                      Name),
            db.err_out_occupied(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_out(Fn, Index),
            db.call_store_place(Call, Index, Place),
            db.flow_edge(Before, Mid),
            db.live_before(Mid, Place), db.pointer_slot(Place),
            db.slot_holds(Before, Place, Value), !db.null_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Place, Before, Name),
            db.err_out_occupied(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_out(Fn, Index),
            db.call_store_place(Call, Index, Place),
            db.flow_edge(Before, Mid),
            db.live_before(Mid, Place), db.pointer_slot(Place),
            !db.slot_has_value(Before, Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Index, Name),
            db.err_out_slot(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
            db.effective_out(Fn, Index), db.call_arg_nonaddress(Call, Index),
            db.decl_name(Fn, Name));

    DL_RULE(db.query, (Fn, Exit, Prev, Slot, Origin, Root, Form, Name),
            db.err_static_borrow_esc(Exit, Name) <=
                db.fn_exit(Fn, Exit), db.flow_edge(Prev, Exit),
                db.slot_alias(Prev, Slot, Origin), db.global_var(Slot),
                db.place_within(Origin, Root), db.decl_form(Root, Form),
                df::datalog::Member(Form, {form_local, form_parameter}),
                db.slot_name(Slot, Name));
    DL_RULE(db.query, (End, Prev, Slot, Origin, Root, Form, Name),
            db.err_static_borrow_esc(End, Name) <=
                db.lifetime_end(Root, End), db.flow_edge(Prev, End),
                db.slot_alias(Prev, Slot, Origin), db.global_var(Slot),
                db.place_within(Origin, Root), db.decl_form(Root, Form),
                df::datalog::Member(Form, {form_local, form_parameter}),
                db.slot_name(Slot, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Slot, Origin, Root, Form, Read,
                      Written, Name),
            db.err_static_borrow_esc(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.slot_alias(Start, Slot, Origin), db.global_var(Slot),
                db.place_within(Origin, Root), db.decl_form(Root, Form),
                df::datalog::Member(Form, {form_local, form_parameter}),
                db.effective_read(Fn, Read), db.place_within(Slot, Read),
                db.effective_write(Fn, Written),
                db.slot_name(Slot, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Slot, Origin, Root, Form, Read,
                      Index, Param, Level, Role, Name),
            db.err_static_borrow_esc(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.slot_alias(Start, Slot, Origin), db.global_var(Slot),
                db.place_within(Origin, Root), db.decl_form(Root, Form),
                df::datalog::Member(Form, {form_local, form_parameter}),
                db.effective_read(Fn, Read), db.place_within(Slot, Read),
                db.fn_param(Fn, Index, Param),
                db.role_resolved(Param, Level, Role),
                Role == mut_borrow_role,
                db.slot_name(Slot, Name));
    DL_RULE(db.query, (Call, Fn, Start, Mid, Slot, Origin, Root, Form, Read,
                      Type, Name),
            db.err_static_borrow_esc(Mid, Name) <=
                db.fn_call(Call, Fn, Start), db.value_point(Call, Mid),
                db.slot_alias(Start, Slot, Origin), db.global_var(Slot),
                db.place_within(Origin, Root), db.decl_form(Root, Form),
                df::datalog::Member(Form, {form_local, form_parameter}),
                db.effective_read(Fn, Read), db.place_within(Slot, Read),
                db.fn_return_type(Fn, Type), db.contains_pointer(Type),
                db.slot_name(Slot, Name));

    DL_RULE(db.query, (Point, Name, Place, Value, Base),
            db.err_mutated_borrow(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.borrow_place(Base),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, Base),
            db.err_mutated_borrow(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.shared_view(Place), db.deref_base(Place, Base),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, Base),
            db.err_owner_write(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.owner_place(Base),
            !db.init_store(Point, Place),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, Base),
            db.err_owner_write(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.mut_borrow_place(Base),
            db.owner_place(Place), !db.init_store(Point, Place),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, Base, Origin, LoanSlot),
            db.err_mut_conflict(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.mut_borrow_place(Base),
            db.slot_alias(Point, Base, Origin),
            db.shared_loan(Point, LoanSlot, Origin),
            db.loan_live_shared(Point, LoanSlot, Origin),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Slot, Base),
            db.err_mut_conflict(Point, Name) <= db.move_source(Point, Slot),
            db.deref_base(Slot, Base), db.borrow_place(Base),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Slot, Base, Fn),
            db.err_borrow_moved(Point, Name) <=
                db.fn_exit(Fn, Point), db.caller_moved_before(Point, Slot),
            db.deref_base(Slot, Base), db.mut_borrow_place(Base),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Fn, Point, Place, Name),
            db.err_global_poststate(Point, Name) <=
                db.fn_exit(Fn, Point), db.global_var(Place),
            db.owner_place(Place), db.moved_before(Point, Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Fn, Point, Place, Name),
            db.err_global_poststate(Point, Name) <=
                db.fn_exit(Fn, Point), db.global_var(Place),
            db.owner_place(Place), db.uninit_before(Point, Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, Base, Origin),
            db.err_uaf(Point, Name) <=
                db.event_load(Point, Place, Value),
            db.deref_base(Place, Base), db.slot_alias(Point, Base, Origin),
            db.ended_before(Point, Origin), db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, Base, Origin),
            db.err_uaf(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.slot_alias(Point, Base, Origin),
            db.ended_before(Point, Origin), db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, Base),
            db.err_uaf(Point, Name) <=
                db.event_load(Point, Place, Value),
            db.deref_base(Place, Base), db.dangling_before(Point, Base),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, Base),
            db.err_uaf(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.deref_base(Place, Base), db.dangling_before(Point, Base),
            db.slot_name(Base, Name));
    DL_RULE(db.query, (Point, Name, Slot, Value),
            db.err_uaf(Point, Name) <= db.event_load(Point, Slot, Value),
            db.pointer_slot(Slot), db.dangling_before(Point, Slot),
            db.slot_name(Slot, Name));

    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_inexact_slot(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.place_weak(Place), db.owner_place(Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_inexact_slot(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.place_weak(Place), db.owner_place(Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_inexact_slot(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.place_weak(Place), db.mut_borrow_place(Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_inexact_slot(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.place_weak(Place), db.mut_borrow_place(Place),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Slot),
            db.err_inexact_slot(Point, Name) <= db.move_source(Point, Slot),
            db.place_weak(Slot), db.slot_name(Slot, Name));

    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.owner_place(Place), db.shared_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.owner_place(Place), db.shared_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.mut_borrow_place(Place), db.shared_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.mut_borrow_place(Place), db.shared_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.mut_borrow_place(Place), db.alloc_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.mut_borrow_place(Place), db.alloc_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.owner_place(Place), db.mutable_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.owner_place(Place), db.mutable_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.owner_place(Place), db.interior_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.owner_place(Place), db.interior_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.owner_place(Place), db.address_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value),
            db.err_role_conversion(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.owner_place(Place), db.address_value(Value),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, DecayBase, DecayPoint),
            db.err_role_conversion(Point, Name) <=
                db.event_bind(Point, Place, Value),
            db.owner_place(Place), db.value_decay(Value, DecayBase, DecayPoint),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Place, Value, DecayBase, DecayPoint),
            db.err_role_conversion(Point, Name) <=
                db.event_store(Point, Place, Value),
            db.owner_place(Place), db.value_decay(Value, DecayBase, DecayPoint),
            db.slot_name(Place, Name));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Param, Level, Role,
                      Name),
            db.err_role_conversion(Point, Name) <=
                db.call_arg(Call, Index, Value), db.fn_call(Call, Fn, Point),
            db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == owner_role,
            db.shared_value(Value), db.slot_name(Param, Name));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Param, Level, Role,
                      Name),
            db.err_role_conversion(Point, Name) <=
                db.call_arg(Call, Index, Value), db.fn_call(Call, Fn, Point),
            db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == owner_role,
            db.mutable_value(Value), db.slot_name(Param, Name));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Param, Level, Role,
                      Name),
            db.err_role_conversion(Point, Name) <=
                db.call_arg(Call, Index, Value), db.fn_call(Call, Fn, Point),
            db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == owner_role,
            db.interior_value(Value), db.slot_name(Param, Name));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Param, Level, Role,
                      Name),
            db.err_role_conversion(Point, Name) <=
                db.call_arg(Call, Index, Value), db.fn_call(Call, Fn, Point),
            db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == owner_role,
            db.address_value(Value), db.slot_name(Param, Name));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Param, Level, Role,
                      Name, DecayBase, DecayPoint),
            db.err_role_conversion(Point, Name) <=
                db.call_arg(Call, Index, Value), db.fn_call(Call, Fn, Point),
            db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == owner_role,
            db.value_decay(Value, DecayBase, DecayPoint),
            db.slot_name(Param, Name));
    DL_RULE(db.query, (Call, Fn, Point, Index, Value, Param, Level, Role,
                      Name),
            db.err_role_conversion(Point, Name) <=
                db.call_arg(Call, Index, Value), db.fn_call(Call, Fn, Point),
            db.fn_param(Fn, Index, Param),
            db.role_resolved(Param, Level, Role),
            Level == level0,
            Role == mut_borrow_role,
            db.shared_value(Value), db.slot_name(Param, Name));
    DL_RULE(db.query, (Fn, Point, Value, Ret, Name),
            db.err_role_conversion(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.owner_param(Ret),
            db.shared_value(Value), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Point, Value, Ret, Name),
            db.err_role_conversion(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.owner_param(Ret),
            db.mutable_value(Value), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Point, Value, Ret, Name),
            db.err_role_conversion(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.owner_param(Ret),
            db.interior_value(Value), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Point, Value, Ret, Name),
            db.err_role_conversion(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.owner_param(Ret),
            db.address_value(Value), db.decl_name(Fn, Name));
    DL_RULE(db.query, (Fn, Point, Value, Ret, Name, DecayBase, DecayPoint),
            db.err_role_conversion(Point, Name) <=
                db.event_return(Fn, Point, Value),
            db.fn_return_entity(Fn, Ret), db.owner_param(Ret),
            db.value_decay(Value, DecayBase, DecayPoint),
            db.decl_name(Fn, Name));
    DL_RULE(db.query, (Point, Kind, Value, Source, Type),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            Kind == integral_to_pointer);
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, SourceType,
                      SourcePointee, DestPointee, SourceUnqual, DestUnqual,
                      SourceKind, DestKind),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            db.value_type(Source, SourceType),
            db.type_pointee(SourceType, SourcePointee),
            db.type_pointee(Type, DestPointee),
            db.type_kind(SourcePointee, SourceKind),
            SourceKind == pointer_kind,
            db.type_kind(DestPointee, DestKind),
            DestKind == pointer_kind,
            db.type_pointee_unqual(SourcePointee, SourceUnqual),
            db.type_pointee_unqual(DestPointee, DestUnqual),
            SourceUnqual != DestUnqual);
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, SourceType,
                      SourcePointee, DestPointee, SourceKind, DestKind),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            db.value_type(Source, SourceType),
            db.type_pointee(SourceType, SourcePointee),
            db.type_pointee(Type, DestPointee),
            db.type_kind(SourcePointee, SourceKind),
            SourceKind == record_kind,
            db.type_kind(DestPointee, DestKind),
            DestKind == record_kind,
            db.contains_pointer(SourcePointee),
            SourcePointee != DestPointee);
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, SourceType,
                      SourcePointee, DestPointee, SourceKind, DestKind),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            db.value_type(Source, SourceType),
            db.type_pointee(SourceType, SourcePointee),
            db.type_pointee(Type, DestPointee),
            db.type_kind(SourcePointee, SourceKind),
            SourceKind == pointer_kind,
            db.type_kind(DestPointee, DestKind),
            df::datalog::NonMember(DestKind, {pointer_kind, void_kind}));
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, SourceType,
                      SourcePointee, DestPointee, SourceKind, DestKind),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            db.value_type(Source, SourceType),
            db.type_pointee(SourceType, SourcePointee),
            db.type_pointee(Type, DestPointee),
            db.type_kind(SourcePointee, SourceKind),
            SourceKind == record_kind,
            db.type_kind(DestPointee, DestKind),
            df::datalog::NonMember(DestKind, {record_kind, void_kind}),
            db.contains_pointer(SourcePointee));
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, SourceType,
                      SourcePointee, DestPointee, SourceKind, DestKind),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            db.value_type(Source, SourceType),
            db.type_pointee(SourceType, SourcePointee),
            db.type_pointee(Type, DestPointee),
            db.type_kind(DestPointee, DestKind),
            DestKind == record_kind,
            db.type_kind(SourcePointee, SourceKind),
            df::datalog::NonMember(SourceKind, {record_kind, void_kind}),
            SourcePointee != DestPointee);
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, SourceType,
                      SourcePointee, DestPointee, SourceKind, DestKind),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            db.value_type(Source, SourceType),
            db.type_pointee(SourceType, SourcePointee),
            db.type_pointee(Type, DestPointee),
            db.type_kind(SourcePointee, SourceKind),
            SourceKind == function_kind,
            db.type_kind(DestPointee, DestKind),
            DestKind == function_kind,
            SourcePointee != DestPointee);
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, SourceType,
                      SourcePointee, DestPointee, SourceKind, DestKind),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            db.value_type(Source, SourceType),
            db.type_pointee(SourceType, SourcePointee),
            db.type_pointee(Type, DestPointee),
            db.type_kind(SourcePointee, SourceKind),
            SourceKind == function_kind,
            db.type_kind(DestPointee, DestKind),
            DestKind != function_kind);
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, SourceType,
                      SourcePointee, DestPointee, SourceKind, DestKind),
            db.err_cast(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
            db.value_point(Value, Point),
            db.value_type(Source, SourceType),
            db.type_pointee(SourceType, SourcePointee),
            db.type_pointee(Type, DestPointee),
            db.type_kind(DestPointee, DestKind),
            DestKind == function_kind,
            db.type_kind(SourcePointee, SourceKind),
            SourceKind != function_kind);
    DL_RULE(db.query, (Value, Level, Role),
            db.owner_cast(Value) <= db.role_resolved(Value, Level, Role),
            Level == level0,
            Role == owner_role);
    DL_RULE(db.query, (Value, Level, Role),
            db.mut_cast(Value) <= db.role_resolved(Value, Level, Role),
            Level == level0,
            Role == mut_borrow_role);
    DL_RULE(db.query, (Point, Kind, Value, Source, Type),
            db.err_role_conversion(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
                db.value_point(Value, Point), db.owner_cast(Value),
                db.shared_value(Source));
    DL_RULE(db.query, (Point, Kind, Value, Source, Type),
            db.err_role_conversion(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
                db.value_point(Value, Point), db.owner_cast(Value),
                db.mutable_value(Source));
    DL_RULE(db.query, (Point, Kind, Value, Source, Type),
            db.err_role_conversion(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
                db.value_point(Value, Point), db.owner_cast(Value),
                db.interior_value(Source));
    DL_RULE(db.query, (Point, Kind, Value, Source, Type),
            db.err_role_conversion(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
                db.value_point(Value, Point), db.owner_cast(Value),
                db.address_value(Source));
    DL_RULE(db.query, (Point, Kind, Value, Source, Type, DecayBase, DecayPoint),
            db.err_role_conversion(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
                db.value_point(Value, Point), db.owner_cast(Value),
                db.value_decay(Source, DecayBase, DecayPoint));
    DL_RULE(db.query, (Point, Kind, Value, Source, Type),
            db.err_role_conversion(Point, Kind) <=
                db.value_cast(Value, Source, Kind, Type),
                db.value_point(Value, Point), db.mut_cast(Value),
                db.shared_value(Source));
    DL_RULE(db.query, (Type, Unqual),
            db.has_unqual(Type) <= db.type_unqual(Type, Unqual));
    DL_RULE(db.query, (Call, Index, Elem, Place, Type),
            db.byte_elem(Call, Index, Elem) <=
                db.call_arg_place(Call, Index, Place),
                db.place_type(Place, Type), db.type_pointee(Type, Elem),
                !db.call_arg_address(Call, Index));
    DL_RULE(db.query, (Call, Index, Elem, Place, Type),
            db.byte_elem(Call, Index, Elem) <=
                db.call_arg_place(Call, Index, Place),
                db.place_type(Place, Type), db.type_element(Type, Elem),
                !db.call_arg_address(Call, Index));
    DL_RULE(db.query, (Call, Index, Elem, Place),
            db.byte_elem(Call, Index, Elem) <=
                db.call_arg_address(Call, Index),
                db.call_arg_place(Call, Index, Place),
                db.place_type(Place, Elem));
    DL_RULE(db.query, (Call, Index, Unqual, Elem),
            db.byte_elem_unqual(Call, Index, Unqual) <=
                db.byte_elem(Call, Index, Elem),
                db.type_unqual(Elem, Unqual));
    DL_RULE(db.query, (Call, Index, Elem),
            db.byte_elem_unqual(Call, Index, Elem) <=
                db.byte_elem(Call, Index, Elem), !db.has_unqual(Elem));
    DL_RULE(db.query, (Call, Role, Place, Fn, Point, Index),
            db.byte_arg_place(Call, Role, Place) <=
                db.fn_call(Call, Fn, Point), db.fn_byte_arg(Fn, Role, Index),
                db.call_arg_place(Call, Index, Place));
    DL_RULE(db.query, (Call, Place, Fn, Start, Kind, DestRole, DestIndex,
                      ValueRole, ValueIndex, SizeRole, SizeIndex, Val,
                      Literal, SizeValue, Elem),
            db.byte_zero(Call, Place) <=
                db.fn_call(Call, Fn, Start), db.fn_byte_kind(Fn, Kind),
                Kind == byte_fill_kind,
                db.fn_byte_arg(Fn, DestRole, DestIndex),
                DestRole == dest_role,
                db.fn_byte_arg(Fn, ValueRole, ValueIndex),
                ValueRole == value_role,
                db.fn_byte_arg(Fn, SizeRole, SizeIndex),
                SizeRole == size_role,
                db.call_arg(Call, ValueIndex, Val),
                db.value_literal(Val, Literal),
                Literal == zero_literal,
                db.call_arg(Call, SizeIndex, SizeValue),
                db.value_sizeof(SizeValue, Elem),
                db.byte_elem(Call, DestIndex, Elem),
                db.call_arg_address(Call, DestIndex),
                db.call_arg_place(Call, DestIndex, Place));
    DL_RULE(db.query, (Call, Place, Fn, Start, Kind, DestRole, DestIndex,
                      ValueRole, ValueIndex, SizeRole, SizeIndex, Val,
                      Literal, SizeValue, Elem, Base),
            db.byte_zero(Call, Place) <=
                db.fn_call(Call, Fn, Start), db.fn_byte_kind(Fn, Kind),
                Kind == byte_fill_kind,
                db.fn_byte_arg(Fn, DestRole, DestIndex),
                DestRole == dest_role,
                db.fn_byte_arg(Fn, ValueRole, ValueIndex),
                ValueRole == value_role,
                db.fn_byte_arg(Fn, SizeRole, SizeIndex),
                SizeRole == size_role,
                db.call_arg(Call, ValueIndex, Val),
                db.value_literal(Val, Literal),
                Literal == zero_literal,
                db.call_arg(Call, SizeIndex, SizeValue),
                db.value_sizeof(SizeValue, Elem),
                db.byte_elem(Call, DestIndex, Elem),
                !db.call_arg_address(Call, DestIndex),
                db.call_arg_place(Call, DestIndex, Base),
                db.place_deref(Place, Base));
    DL_RULE(db.query, (Call, Place),
            db.byte_zero_dest(Call) <= db.byte_zero(Call, Place));
    DL_RULE(db.query, (Mid, Child, Call, Place),
            db.strong_at(Mid, Child) <=
                db.byte_zero(Call, Place), db.value_point(Call, Mid),
                db.place_within(Child, Place), db.pointer_slot(Child));
    DL_RULE(db.query, (Mid, Child, Call, Place),
            db.live_after(Mid, Child) <=
                db.byte_zero(Call, Place), db.value_point(Call, Mid),
                db.place_within(Child, Place), db.pointer_slot(Child));
    DL_RULE(db.query, (Mid, Name, Call, Place, Child, Before, Value),
            db.err_leak(Mid, Name) <=
                db.byte_zero(Call, Place), db.value_point(Call, Mid),
                db.place_within(Child, Place), db.pointer_slot(Child),
                db.flow_edge(Before, Mid),
                db.slot_holds(Before, Child, Value),
                db.alloc_value(Value), db.slot_name(Child, Name));
    DL_RULE(db.query, (Point, Name, Call, Fn, Kind, DestRole, DestIndex,
                      SrcRole, SrcIndex, DestElem, SrcElem, Place),
            db.err_byte_copy(Point, Name) <=
                db.fn_call(Call, Fn, Point), db.fn_byte_kind(Fn, Kind),
                Kind == byte_copy_kind,
                db.fn_byte_arg(Fn, DestRole, DestIndex),
                DestRole == dest_role,
                db.fn_byte_arg(Fn, SrcRole, SrcIndex),
                SrcRole == src_role,
                db.byte_elem_unqual(Call, DestIndex, DestElem),
                db.byte_elem_unqual(Call, SrcIndex, SrcElem),
                DestElem != SrcElem,
                db.byte_arg_place(Call, DestRole, Place),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Call, Fn, DestRole, DestIndex, Elem,
                      Place),
            db.err_byte_copy(Point, Name) <=
                db.fn_call(Call, Fn, Point),
                db.fn_byte_arg(Fn, DestRole, DestIndex),
                DestRole == dest_role,
                db.byte_elem(Call, DestIndex, Elem),
                db.contains_pointer(Elem),
                !db.byte_zero_dest(Call),
                db.byte_arg_place(Call, DestRole, Place),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Point, Name, Call, Fn, DestRole, DestIndex, Elem, Kind,
                      Place),
            db.err_byte_copy(Point, Name) <=
                db.fn_call(Call, Fn, Point),
                db.fn_byte_arg(Fn, DestRole, DestIndex),
                DestRole == dest_role,
                db.byte_elem(Call, DestIndex, Elem),
                db.type_kind(Elem, Kind),
                Kind == void_kind,
                db.byte_arg_place(Call, DestRole, Place),
                db.slot_name(Place, Name));
    DL_RULE(db.query, (Call, Index, Place),
            db.call_arg_has_place(Call, Index) <=
                db.call_arg_place(Call, Index, Place));
    DL_RULE(db.query, (Point, Name, Call, Fn, Role, Index, Value),
            db.err_byte_copy(Point, Name) <=
                db.fn_call(Call, Fn, Point),
                db.fn_byte_arg(Fn, Role, Index),
                df::datalog::Member(Role, {dest_role, src_role}),
                db.call_arg(Call, Index, Value),
                !db.call_arg_has_place(Call, Index),
                db.decl_name(Fn, Name));
    DL_RULE(db.query, (Entry, Fn),
            db.err_noreturn(Entry, Fn) <= db.fn_noreturn(Fn),
            db.fn_entry(Fn, Entry), db.reaches_exit(Entry));
    DL_RULE(db.query, (Entry, Fn, Type),
            db.err_fallthrough(Entry, Fn) <= db.fn_entry(Fn, Entry),
            db.fn_return_type(Fn, Type), db.contains_pointer(Type),
            db.fall_through(Entry));

    DL_RULE(db.query, (Parent, Name, First, Second, FirstIndex, SecondIndex,
                      Kind, WritePoint, Place, AccessPoint, Other),
            db.err_sequencing(Parent, Name) <=
                db.operand(Parent, First, FirstIndex),
            db.operand(Parent, Second, SecondIndex),
            First != Second,
            db.sequencing(Parent, Kind),
            Kind == unsequenced_kind,
            db.seq_point(Parent, First, WritePoint),
            db.write_at(WritePoint, Place),
            db.seq_point(Parent, Second, AccessPoint),
            db.access_at(AccessPoint, Other),
            db.place_overlap(Place, Other), db.slot_name(Place, Name));
    DL_RULE(db.query, (Parent, Name, First, Second, FirstIndex, SecondIndex,
                      Kind, FirstPoint, Place, SecondPoint, Other),
            db.err_sequencing(Parent, Name) <=
                db.operand(Parent, First, FirstIndex),
            db.operand(Parent, Second, SecondIndex),
            First != Second,
            db.sequencing(Parent, Kind),
            Kind == unsequenced_kind,
            db.seq_point(Parent, First, FirstPoint),
            db.write_at(FirstPoint, Place),
            db.seq_point(Parent, Second, SecondPoint),
            db.write_at(SecondPoint, Other),
            db.place_overlap(Place, Other), db.slot_name(Place, Name));
    DL_RULE(db.query, (Parent, Name, First, Second, FirstIndex, SecondIndex,
                      Kind, MovePoint, Place, AccessPoint, Other),
            db.err_sequencing(Parent, Name) <=
                db.operand(Parent, First, FirstIndex),
            db.operand(Parent, Second, SecondIndex),
            First != Second,
            db.sequencing(Parent, Kind),
            Kind == indeterminate_kind,
            db.seq_point(Parent, First, MovePoint),
            db.move_source(MovePoint, Place),
            db.seq_point(Parent, Second, AccessPoint),
            db.access_at(AccessPoint, Other),
            db.place_overlap(Place, Other), db.slot_name(Place, Name));

    DL_RULE(db.query, (Point, Reason),
            db.err_extract(Point, Reason) <= db.extract_failure(Point, Reason));
    DL_RULE(db.query, (Point, Fn, Call, CallPoint),
            db.err_unchecked(Point, Fn) <= db.fn_unchecked(Fn, Point),
            db.fn_call(Call, Fn, CallPoint), !db.fn_trust(Fn));

    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <= db.err_extract(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_unchecked(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_banned_decl(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_ptr_missing_role(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_role_conflict(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_unbodied_fn(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_use_after_move(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <= db.err_uaf(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_dangling_ret(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_static_borrow_esc(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_mut_conflict(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_mutated_borrow(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_borrow_moved(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_sequencing(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_owner_write(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_inexact_slot(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_role_conversion(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <= db.err_cast(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_unsupported(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_noreturn(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_fallthrough(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_contract_mismatch(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_main_param(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_contract_slot(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_contract_init(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_contract_retain(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_contract_conflict(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_summary_conflict(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_out_occupied(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_out_slot(Point, Reason));
    DL_RULE(db.query, (Point, Reason),
            db.err_unverified(Point, Reason) <=
                db.err_effect_uncovered(Point, Reason));
}

} // namespace bchk
