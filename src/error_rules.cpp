#include <datalog.hpp>

#include "rules.hpp"
#include "schema.hpp"

namespace bchk {

void buildErrorRules(Database &db, Interner &interner) {
    const Sym system = interner.intern("system");
    const Sym thread = interner.intern("thread");
    const Sym internal = interner.intern("internal");
    const Sym outer_level = interner.intern("level:0");

    DL_RULE(db.query, (Point, Reason),
            db.err_extract(Point, Reason) <= db.extract_failure(Point, Reason));
    DL_RULE(db.query, (Point, Fn),
            db.err_unchecked(Point, Fn) <= db.fn_unchecked(Fn, Point));
    DL_RULE(db.query, (Point, Reason),
            db.err_ptr_missing_role(Point, Reason) <=
                db.pointer_level_unannotated(Entity, Level),
            db.decl_point(Entity, Point), db.decl_name(Entity, Reason),
            df::datalog::where<Level>(
                [outer_level](const Sym l) { return l == outer_level; }));
    DL_RULE(db.query, (Point, Fn),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), db.fn_needs_contract(Fn),
            !db.fn_allowed_builtin(Fn));
    DL_RULE(db.query, (Point, Fn),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), db.fn_linkage(Fn, Linkage),
            df::datalog::where<Linkage>(
                [internal](const Sym l) { return l == internal; }));
    DL_RULE(db.query, (Point, Fn),
            db.err_unbodied_fn(Point, Fn) <= db.fn_call(Call, Fn, Point),
            !db.fn_defined(Fn), !db.fn_allowed_builtin(Fn),
            db.decl_provenance(Fn, Prov),
            df::datalog::where<Prov>(
                [system](const Sym p) { return p == system; }));
    DL_RULE(db.query, (Point, Reason),
            db.err_banned_decl(Point, Reason) <= db.place_storage(Place, Kind),
            db.decl_point(Place, Point), db.decl_name(Place, Reason),
            df::datalog::where<Kind>(
                [thread](const Sym k) { return k == thread; }));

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
                db.err_unbodied_fn(Point, Reason));
}

}
