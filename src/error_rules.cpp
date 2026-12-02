#include <datalog.hpp>

#include "rules.hpp"
#include "schema.hpp"

namespace bchk {

void buildErrorRules(Database &db, Interner &interner) {
    const Sym level0 = interner.intern("level:0");
    const Sym system = interner.intern("system");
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

    auto is_outer_level = [level0](Sym level) { return level == level0; };
    auto is_user_provenance = [system](Sym prov) { return prov != system; };
    auto is_internal_linkage = [internal](Sym linkage) {
        return linkage == internal;
    };
    auto is_system_provenance = [system](Sym prov) { return prov == system; };
    auto is_thread_storage = [thread](Sym kind) { return kind == thread; };
    auto is_pointer_kind = [pointer_kind](Sym kind) {
        return kind == pointer_kind;
    };
    auto is_banned_kind = [union_kind, atomic_kind](Sym kind) {
        return kind == union_kind || kind == atomic_kind;
    };
    auto is_role_form = [form_local, form_parameter, form_static_local,
                         form_declaration, form_tentative, form_definition,
                         form_field](Sym form) {
        return form == form_local || form == form_parameter ||
               form == form_static_local || form == form_declaration ||
               form == form_tentative || form == form_definition ||
               form == form_field;
    };
    auto roles_differ = [](Sym first, Sym second) { return first != second; };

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
            df::datalog::where<First, Second>(roles_differ));

    DL_RULE(db.query, (Entity, Prov),
            db.user_decl(Entity) <= db.decl_provenance(Entity, Prov),
            df::datalog::where<Prov>(is_user_provenance));
    DL_RULE(db.query, (Entity, Form),
            db.role_required(Entity) <= db.decl_form(Entity, Form),
            db.user_decl(Entity), df::datalog::where<Form>(is_role_form));
    DL_RULE(db.query, (Fn, Entity),
            db.role_required(Entity) <= db.fn_return_entity(Fn, Entity),
            db.user_decl(Fn));

    DL_RULE(db.query, (Entity, Level, Type, Point, Name),
            db.err_ptr_missing_role(Point, Name) <=
                db.pointer_level(Entity, Level, Type),
            db.role_required(Entity), db.decl_point(Entity, Point),
            db.decl_name(Entity, Name),
            df::datalog::where<Level>(is_outer_level),
            !db.role_present(Entity, Level));
    DL_RULE(db.query, (Entity, Level, Point, Name),
            db.err_role_conflict(Point, Name) <=
                db.role_conflict(Entity, Level),
            db.decl_point(Entity, Point), db.decl_name(Entity, Name));

    DL_RULE(db.query, (Type, Kind),
            db.contains_pointer(Type) <= db.type_kind(Type, Kind),
            df::datalog::where<Kind>(is_pointer_kind));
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
            df::datalog::where<Kind>(is_banned_kind));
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
            df::datalog::where<Kind>(is_banned_kind));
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
            df::datalog::where<Kind>(is_thread_storage));

    DL_RULE(db.query, (Fn, Index, Place, Level, Type),
            db.needs_contract(Fn) <= db.fn_param(Fn, Index, Place),
            db.pointer_level(Place, Level, Type),
            df::datalog::where<Level>(is_outer_level),
            !db.role_present(Place, Level));
    DL_RULE(db.query, (Fn, Ret, Level, Type),
            db.needs_contract(Fn) <= db.fn_return_entity(Fn, Ret),
            db.pointer_level(Ret, Level, Type),
            df::datalog::where<Level>(is_outer_level),
            !db.role_present(Ret, Level));

    DL_RULE(db.query, (Call, Fn, Point),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
            db.needs_contract(Fn));
    DL_RULE(db.query, (Call, Fn, Point, Linkage),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
            db.fn_linkage(Fn, Linkage),
            df::datalog::where<Linkage>(is_internal_linkage));
    DL_RULE(db.query, (Call, Fn, Point, Prov),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
            db.decl_provenance(Fn, Prov),
            df::datalog::where<Prov>(is_system_provenance));

    DL_RULE(db.query, (Point, Reason),
            db.err_extract(Point, Reason) <= db.extract_failure(Point, Reason));
    DL_RULE(db.query, (Point, Fn, Call, CallPoint),
            db.err_unchecked(Point, Fn) <= db.fn_unchecked(Fn, Point),
            db.fn_call(Call, Fn, CallPoint));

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
}

}
