#include <gtest/gtest.h>

#include <array>
#include <string>
#include <vector>

#include "rules.hpp"
#include "schema.hpp"

namespace {

using bchk::Database;
using bchk::Sym;

template <size_t N>
void addFacts(df::datalog::Predicate<Sym, N> &pred,
              std::vector<std::array<Sym, N>> rows) {
    pred.insert(df::Relation<std::array<Sym, N>>::from_vec(std::move(rows)));
}

struct RoleFixture {
    Database db;
    Interner interner;

    Sym sym(std::string_view name) { return interner.intern(name); }

    Sym entity(std::string_view name) { return interner.freshen(name); }

    void levels(Sym target, unsigned count) {
        for (unsigned level = 0; level < count; ++level) {
            const Sym index = interner.intern("level:" + std::to_string(level));
            addFacts<3>(db.pointer_level, {{target, index, type}});
        }
        for (unsigned level = 1; level < count; ++level) {
            const Sym inner = interner.intern("level:" + std::to_string(level));
            const Sym outer =
                interner.intern("level:" + std::to_string(level - 1));
            addFacts<2>(db.level_succ, {{inner, outer}});
        }
    }

    void role(Sym target, unsigned level, std::string_view name) {
        const Sym index = interner.intern("level:" + std::to_string(level));
        addFacts<3>(db.pointer_role, {{target, index, sym(name)}});
    }

    void declared(Sym target, const std::string &name) {
        const Sym point = interner.freshen("point:" + name);
        addFacts<2>(db.decl_point, {{target, point}});
        addFacts<2>(db.decl_name, {{target, sym(name)}});
        addFacts<2>(db.decl_form, {{target, sym("local")}});
        addFacts<2>(db.decl_provenance, {{target, sym("user")}});
    }

    void solve() {
        bchk::buildErrorRules(db, interner);
        db.query.solve();
    }

    bool resolved(Sym target, unsigned level, std::string_view name) {
        const Sym index = interner.intern("level:" + std::to_string(level));
        const Sym expected = sym(name);
        for (const auto &row : db.role_resolved.peek()) {
            if (row[0] == target && row[1] == index && row[2] == expected) {
                return true;
            }
        }
        return false;
    }

    const Sym type = interner.intern("int *");
};

struct SubsetFixture {
    Database db;
    Interner interner;

    Sym sym(std::string_view name) { return interner.intern(name); }

    Sym point(std::string_view name) {
        return sym("point:" + std::string(name));
    }

    Sym region(std::string_view name) {
        return sym("region:" + std::string(name));
    }

    Sym loan(std::string_view name) { return sym("loan:" + std::string(name)); }

    void flow(Sym from, Sym to) { addFacts<2>(db.flow_edge, {{from, to}}); }

    void live(Sym r, Sym p) { addFacts<2>(db.region_live_at, {{r, p}}); }

    void subset(Sym r1, Sym r2, Sym p) {
        addFacts<3>(db.base_subset, {{r1, r2, p}});
    }

    void borrow(Sym r, Sym l, Sym p) {
        addFacts<3>(db.borrow_region, {{r, l, p}});
    }

    void invalidate(Sym p, Sym l) {
        addFacts<2>(db.invalidates, {{p, l}});
    }


    void loanName(Sym l, std::string_view name) {
        addFacts<2>(db.loan_name, {{l, sym(name)}});
    }

    void loanDisplayName(Sym l, std::string_view name) {
        addFacts<2>(db.loan_display_name, {{l, sym(name)}});
    }

    void loanKind(Sym l, std::string_view kind) {
        addFacts<2>(db.loan_kind, {{l, sym(kind)}});
    }

    Sym level(std::string_view name) {
        return sym("level:" + std::string(name));
    }

    void levelSucc(Sym inner, Sym outer) {
        addFacts<2>(db.level_succ, {{inner, outer}});
    }

    void roleResolved(Sym entity, Sym level, std::string_view role) {
        addFacts<3>(db.role_resolved, {{entity, level, sym(role)}});
    }

    void slotRegion(Sym slot, Sym level, Sym region) {
        addFacts<3>(db.slot_region, {{slot, level, region}});
    }

    void valueRegion(Sym value, Sym level, Sym region) {
        addFacts<3>(db.value_region, {{value, level, region}});
    }

    void bind(Sym point, Sym slot, Sym value) {
        addFacts<3>(db.event_bind, {{point, slot, value}});
    }

    void deref(Sym place, Sym base) {
        addFacts<2>(db.place_deref, {{place, base}});
    }

    void alias(Sym point, Sym base, Sym origin) {
        addFacts<3>(db.slot_alias, {{point, base, origin}});
    }

    void valueAddr(Sym value, Sym place, Sym point) {
        addFacts<3>(db.value_addr, {{value, place, point}});
    }

    void valueOriginOf(Sym value, Sym origin) {
        addFacts<2>(db.value_origin_of, {{value, origin}});
    }

    void freshBorrow(Sym value) { addFacts<1>(db.fresh_borrow, {{value}}); }

    Sym arg(std::string_view name) {
        return sym("arg:" + std::string(name));
    }

    void fnCall(Sym call, Sym fn, Sym start) {
        addFacts<3>(db.fn_call, {{call, fn, start}});
    }

    void valuePoint(Sym value, Sym point) {
        addFacts<2>(db.value_point, {{value, point}});
    }

    void callArg(Sym call, Sym index, Sym value) {
        addFacts<3>(db.call_arg, {{call, index, value}});
    }

    void fnParam(Sym fn, Sym index, Sym param) {
        addFacts<3>(db.fn_param, {{fn, index, param}});
    }

    void effectiveBound(Sym fn, Sym source, Sym target) {
        addFacts<3>(db.effective_bound, {{fn, source, target}});
    }

    void fnRetain(Sym fn, Sym index) {
        addFacts<2>(db.fn_retain, {{fn, index}});
    }

    void fnReturnEntity(Sym fn, Sym ret) {
        addFacts<2>(db.fn_return_entity, {{fn, ret}});
    }

    void valueCall(Sym result, Sym call) {
        addFacts<2>(db.value_call, {{result, call}});
    }

    void eventReturn(Sym fn, Sym point, Sym value) {
        addFacts<3>(db.event_return, {{fn, point, value}});
    }

    void callArgAddress(Sym call, Sym index) {
        addFacts<2>(db.call_arg_address, {{call, index}});
    }

    void callArgNonaddress(Sym call, Sym index) {
        addFacts<2>(db.call_arg_nonaddress, {{call, index}});
    }

    void callArgPlace(Sym call, Sym index, Sym place) {
        addFacts<3>(db.call_arg_place, {{call, index, place}});
    }

    void globalVar(Sym place) {
        addFacts<1>(db.global_var, {{place}});
    }

    void lifetimeEnd(Sym place, Sym point) {
        addFacts<2>(db.lifetime_end, {{place, point}});
    }

    void releaseFn(Sym fn) { addFacts<1>(db.release_fn, {{fn}}); }

    void byteZero(Sym call, Sym place) {
        addFacts<2>(db.byte_zero, {{call, place}});
    }

    void ownerPlace(Sym place) { addFacts<1>(db.owner_place, {{place}}); }

    void slotHolds(Sym point, Sym slot, Sym value) {
        addFacts<3>(db.slot_holds, {{point, slot, value}});
    }

    void slotName(Sym slot, std::string_view name) {
        addFacts<2>(db.slot_name, {{slot, sym(name)}});
    }

    void retainedAt(Sym region, Sym point) {
        addFacts<2>(db.retained_at, {{region, point}});
    }

    void placeOverlap(Sym first, Sym second) {
        addFacts<2>(db.place_overlap, {{first, second}});
    }

    void placeWithin(Sym child, Sym parent) {
        addFacts<2>(db.place_within, {{child, parent}});
    }

    void placeStorage(Sym place, std::string_view storage) {
        addFacts<2>(db.place_storage, {{place, sym(storage)}});
    }

    void solve() {
        bchk::buildSubsetRules(db, interner);
        db.query.solve();
    }

    template <size_t N>
    bool has(const df::datalog::Predicate<Sym, N> &pred,
             std::array<Sym, N> row) {
        for (const auto &candidate : pred.peek()) {
            if (candidate == row) {
                return true;
            }
        }
        return false;
    }

    bool hasSubset(Sym r1, Sym r2, Sym p) {
        return has<3>(db.subset, {r1, r2, p});
    }

    bool hasRequires(Sym r, Sym l, Sym p) {
        return has<3>(db.region_requires, {r, l, p});
    }

    bool hasLoanLive(Sym l, Sym p) {
        return has<2>(db.loan_live_at, {l, p});
    }

    bool hasMutConflict(Sym p, std::string_view name) {
        return has<2>(db.err_mut_conflict, {p, sym(name)});
    }

    bool hasMutatedBorrow(Sym p, std::string_view name) {
        return has<2>(db.err_mutated_borrow, {p, sym(name)});
    }

    bool hasBaseSubset(Sym r1, Sym r2, Sym p) {
        return has<3>(db.base_subset, {r1, r2, p});
    }

    bool hasRegionInvariant(Sym r) {
        return has<1>(db.region_invariant, {r});
    }

    bool hasValueRegion(Sym value, Sym level, Sym region) {
        return has<3>(db.value_region, {value, level, region});
    }

    bool hasBorrowRegion(Sym region, Sym value, Sym point) {
        return has<3>(db.borrow_region, {region, value, point});
    }

    bool hasLoanKind(Sym loan, std::string_view kind) {
        return has<2>(db.loan_kind, {loan, sym(kind)});
    }

    bool hasLoanSlot(Sym loan, Sym slot) {
        return has<2>(db.loan_slot, {loan, slot});
    }

    bool hasRegionLive(Sym region, Sym point) {
        return has<2>(db.region_live_at, {region, point});
    }

    bool hasRetainedAt(Sym region, Sym point) {
        return has<2>(db.retained_at, {region, point});
    }

    bool hasRetainedRegion(Sym region) {
        return has<1>(db.retained_region, {region});
    }

    bool hasRetainedLoan(Sym loan) {
        return has<1>(db.retained_loan, {loan});
    }

    bool hasInvalidates(Sym point, Sym loan) {
        return has<2>(db.invalidates, {point, loan});
    }

    bool hasDropInvalidates(Sym point, Sym loan) {
        return has<2>(db.drop_invalidates, {point, loan});
    }

    bool hasEndInvalidates(Sym point, Sym loan) {
        return has<2>(db.end_invalidates, {point, loan});
    }

    bool hasFreedBorrow(Sym point, std::string_view name) {
        return has<2>(db.err_freed_borrow, {point, sym(name)});
    }

    bool hasDanglingBorrow(Sym point, std::string_view name) {
        return has<2>(db.err_dangling_borrow, {point, sym(name)});
    }

    bool hasLoanName(Sym loan, std::string_view name) {
        return has<2>(db.loan_name, {loan, sym(name)});
    }
};

TEST(RoleRules, OuterRoleAppliesToInnerLevels) {
    RoleFixture f;
    const Sym target = f.entity("p");
    f.levels(target, 2);
    f.role(target, 0, "borrow");
    f.declared(target, "p");
    f.solve();

    EXPECT_TRUE(f.resolved(target, 0, "borrow"));
    EXPECT_TRUE(f.resolved(target, 1, "borrow"));
    EXPECT_TRUE(f.db.err_ptr_missing_role.peek().empty());
    EXPECT_TRUE(f.db.err_role_conflict.peek().empty());
}

TEST(RoleRules, ExplicitInnerRoleOverridesInheritance) {
    RoleFixture f;
    const Sym target = f.entity("p");
    f.levels(target, 2);
    f.role(target, 0, "borrow");
    f.role(target, 1, "owner");
    f.declared(target, "p");
    f.solve();

    EXPECT_TRUE(f.resolved(target, 1, "owner"));
    EXPECT_FALSE(f.resolved(target, 1, "borrow"));
}

TEST(RoleRules, MissingOuterRoleIsRejected) {
    RoleFixture f;
    const Sym target = f.entity("p");
    f.levels(target, 2);
    f.role(target, 1, "owner");
    f.declared(target, "p");
    f.solve();

    ASSERT_EQ(f.db.err_ptr_missing_role.peek().size(), 1U);
    EXPECT_TRUE(f.db.err_role_conflict.peek().empty());
}

TEST(RoleRules, ConflictingRolesAreRejected) {
    RoleFixture f;
    const Sym target = f.entity("p");
    f.levels(target, 1);
    f.role(target, 0, "owner");
    f.role(target, 0, "borrow");
    f.declared(target, "p");
    f.solve();

    ASSERT_EQ(f.db.err_role_conflict.peek().size(), 1U);
    EXPECT_TRUE(f.db.err_ptr_missing_role.peek().empty());
}

TEST(RoleRules, TypedefOnlyRolesDoNotRequireOuterRole) {
    RoleFixture f;
    const Sym target = f.entity("p");
    f.levels(target, 1);
    f.role(target, 0, "owner");
    const Sym point = f.interner.freshen("point:typedef");
    addFacts(f.db.decl_point, {{target, point}});
    addFacts(f.db.decl_name, {{target, f.sym("p")}});
    f.solve();

    EXPECT_TRUE(f.db.err_ptr_missing_role.peek().empty());
}

TEST(SubsetRules, BaseSubsetBecomesSubset) {
    SubsetFixture f;
    const Sym r1 = f.region("r1");
    const Sym r2 = f.region("r2");
    const Sym p = f.point("p");
    f.subset(r1, r2, p);
    f.solve();

    EXPECT_TRUE(f.hasSubset(r1, r2, p));
    EXPECT_FALSE(f.hasSubset(r2, r1, p));
}

TEST(SubsetRules, SubsetIsTransitiveAtPoint) {
    SubsetFixture f;
    const Sym r1 = f.region("r1");
    const Sym r2 = f.region("r2");
    const Sym r3 = f.region("r3");
    const Sym p = f.point("p");
    f.subset(r1, r2, p);
    f.subset(r2, r3, p);
    f.solve();

    EXPECT_TRUE(f.hasSubset(r1, r3, p));
}

TEST(SubsetRules, SubsetPropagatesAcrossFlow) {
    SubsetFixture f;
    const Sym r1 = f.region("r1");
    const Sym r2 = f.region("r2");
    const Sym p = f.point("p");
    const Sym q = f.point("q");
    f.subset(r1, r2, p);
    f.flow(p, q);
    f.live(r1, q);
    f.live(r2, q);
    f.solve();

    EXPECT_TRUE(f.hasSubset(r1, r2, q));
}

TEST(SubsetRules, DeadIntermediateKeepsComposedSubset) {
    SubsetFixture f;
    const Sym r1 = f.region("r1");
    const Sym r2 = f.region("r2");
    const Sym r3 = f.region("r3");
    const Sym p = f.point("p");
    const Sym q = f.point("q");
    f.subset(r1, r2, p);
    f.subset(r2, r3, p);
    f.flow(p, q);
    f.live(r1, q);
    f.live(r3, q);
    f.solve();

    EXPECT_TRUE(f.hasSubset(r1, r3, q));
    EXPECT_FALSE(f.hasSubset(r1, r2, q));
    EXPECT_FALSE(f.hasSubset(r2, r3, q));
}

TEST(SubsetRules, RequiresFlowsThroughSubset) {
    SubsetFixture f;
    const Sym r1 = f.region("r1");
    const Sym r2 = f.region("r2");
    const Sym l = f.loan("l");
    const Sym p = f.point("p");
    f.borrow(r1, l, p);
    f.subset(r1, r2, p);
    f.live(r1, p);
    f.live(r2, p);
    f.solve();

    EXPECT_TRUE(f.hasRequires(r2, l, p));
    EXPECT_TRUE(f.hasLoanLive(l, p));
}

TEST(SubsetRules, RequiresFlowsThroughComposedSubset) {
    SubsetFixture f;
    const Sym r1 = f.region("r1");
    const Sym r2 = f.region("r2");
    const Sym r3 = f.region("r3");
    const Sym l = f.loan("l");
    const Sym p = f.point("p");
    f.borrow(r1, l, p);
    f.subset(r1, r2, p);
    f.subset(r2, r3, p);
    f.live(r1, p);
    f.live(r3, p);
    f.solve();

    EXPECT_TRUE(f.hasRequires(r3, l, p));
    EXPECT_TRUE(f.hasLoanLive(l, p));
}

TEST(SubsetRules, RequiresPropagatesAcrossFlow) {
    SubsetFixture f;
    const Sym r = f.region("r");
    const Sym l = f.loan("l");
    const Sym p = f.point("p");
    const Sym q = f.point("q");
    f.borrow(r, l, p);
    f.live(r, p);
    f.live(r, q);
    f.flow(p, q);
    f.solve();

    EXPECT_TRUE(f.hasRequires(r, l, q));
    EXPECT_TRUE(f.hasLoanLive(l, q));
}

TEST(SubsetRules, RequiresStopsWhenRegionDies) {
    SubsetFixture f;
    const Sym r = f.region("r");
    const Sym l = f.loan("l");
    const Sym p = f.point("p");
    const Sym q = f.point("q");
    f.borrow(r, l, p);
    f.live(r, p);
    f.flow(p, q);
    f.solve();

    EXPECT_TRUE(f.hasRequires(r, l, p));
    EXPECT_FALSE(f.hasRequires(r, l, q));
    EXPECT_TRUE(f.hasLoanLive(l, p));
    EXPECT_FALSE(f.hasLoanLive(l, q));
}

TEST(SubsetRules, InvalidatesLiveLoanReportsError) {
    SubsetFixture f;
    const Sym r = f.region("r");
    const Sym l = f.loan("l");
    const Sym p = f.point("p");
    f.borrow(r, l, p);
    f.live(r, p);
    f.invalidate(p, l);
    f.loanKind(l, "mut_borrow");
    f.loanName(l, "x");
    f.loanDisplayName(l, "x");
    f.solve();

    EXPECT_TRUE(f.hasMutConflict(p, "x"));
}

TEST(SubsetRules, SharedInvalidationReportsMutationError) {
    SubsetFixture f;
    const Sym r = f.region("r");
    const Sym l = f.loan("l");
    const Sym p = f.point("p");
    f.borrow(r, l, p);
    f.live(r, p);
    f.invalidate(p, l);
    f.loanKind(l, "borrow");
    f.loanName(l, "x");
    f.loanDisplayName(l, "x");
    f.solve();

    EXPECT_TRUE(f.hasMutatedBorrow(p, "x"));
    EXPECT_FALSE(f.hasMutConflict(p, "x"));
}

TEST(SubsetRules, InvalidatesDeadLoanIsIgnored) {
    SubsetFixture f;
    const Sym r = f.region("r");
    const Sym l = f.loan("l");
    const Sym p = f.point("p");
    const Sym q = f.point("q");
    f.borrow(r, l, p);
    f.live(r, p);
    f.flow(p, q);
    f.invalidate(q, l);
    f.loanKind(l, "mut_borrow");
    f.loanName(l, "x");
    f.solve();

    EXPECT_FALSE(f.hasMutConflict(q, "x"));
    EXPECT_TRUE(f.hasLoanLive(l, p));
    EXPECT_FALSE(f.hasLoanLive(l, q));
}

TEST(SubsetRules, MutablePointeeRegionIsInvariant) {
    SubsetFixture f;
    const Sym value = f.sym("value");
    const Sym slot = f.sym("slot");
    const Sym p = f.point("p");
    const Sym l0 = f.level("0");
    const Sym l1 = f.level("1");
    const Sym v0 = f.region("v0");
    const Sym v1 = f.region("v1");
    const Sym s0 = f.region("s0");
    const Sym s1 = f.region("s1");
    f.levelSucc(l1, l0);
    f.roleResolved(slot, l0, "mut_borrow");
    f.slotRegion(slot, l0, s0);
    f.slotRegion(slot, l1, s1);
    f.valueRegion(value, l0, v0);
    f.valueRegion(value, l1, v1);
    f.bind(p, slot, value);
    f.solve();

    EXPECT_TRUE(f.hasRegionInvariant(s1));
    EXPECT_FALSE(f.hasRegionInvariant(s0));
    EXPECT_TRUE(f.hasBaseSubset(v1, s1, p));
    EXPECT_TRUE(f.hasBaseSubset(s1, v1, p));
}

TEST(SubsetRules, MutableReferenceRegionIsCovariant) {
    SubsetFixture f;
    const Sym value = f.sym("value");
    const Sym slot = f.sym("slot");
    const Sym p = f.point("p");
    const Sym l0 = f.level("0");
    const Sym l1 = f.level("1");
    const Sym v0 = f.region("v0");
    const Sym v1 = f.region("v1");
    const Sym s0 = f.region("s0");
    const Sym s1 = f.region("s1");
    f.levelSucc(l1, l0);
    f.roleResolved(slot, l0, "mut_borrow");
    f.slotRegion(slot, l0, s0);
    f.slotRegion(slot, l1, s1);
    f.valueRegion(value, l0, v0);
    f.valueRegion(value, l1, v1);
    f.bind(p, slot, value);
    f.solve();

    EXPECT_TRUE(f.hasBaseSubset(v0, s0, p));
    EXPECT_FALSE(f.hasBaseSubset(s0, v0, p));
}

TEST(SubsetRules, SharedPointeeRegionIsCovariant) {
    SubsetFixture f;
    const Sym value = f.sym("value");
    const Sym slot = f.sym("slot");
    const Sym p = f.point("p");
    const Sym l0 = f.level("0");
    const Sym l1 = f.level("1");
    const Sym v0 = f.region("v0");
    const Sym v1 = f.region("v1");
    const Sym s0 = f.region("s0");
    const Sym s1 = f.region("s1");
    f.levelSucc(l1, l0);
    f.roleResolved(slot, l0, "borrow");
    f.slotRegion(slot, l0, s0);
    f.slotRegion(slot, l1, s1);
    f.valueRegion(value, l0, v0);
    f.valueRegion(value, l1, v1);
    f.bind(p, slot, value);
    f.solve();

    EXPECT_FALSE(f.hasRegionInvariant(s1));
    EXPECT_TRUE(f.hasBaseSubset(v1, s1, p));
    EXPECT_FALSE(f.hasBaseSubset(s1, v1, p));
}

TEST(SubsetRules, InvariantSubsetPropagatesLoan) {
    SubsetFixture f;
    const Sym value = f.sym("value");
    const Sym slot = f.sym("slot");
    const Sym p = f.point("p");
    const Sym l0 = f.level("0");
    const Sym l1 = f.level("1");
    const Sym v0 = f.region("v0");
    const Sym v1 = f.region("v1");
    const Sym s0 = f.region("s0");
    const Sym s1 = f.region("s1");
    const Sym l = f.loan("l");
    f.levelSucc(l1, l0);
    f.roleResolved(slot, l0, "mut_borrow");
    f.slotRegion(slot, l0, s0);
    f.slotRegion(slot, l1, s1);
    f.valueRegion(value, l0, v0);
    f.valueRegion(value, l1, v1);
    f.bind(p, slot, value);
    f.borrow(s1, l, p);
    f.solve();

    EXPECT_TRUE(f.hasSubset(s1, v1, p));
    EXPECT_TRUE(f.hasRequires(v1, l, p));
}

TEST(SubsetRules, DerefAliasRegionsAreEqual) {
    SubsetFixture f;
    const Sym deref = f.sym("deref");
    const Sym base = f.sym("base");
    const Sym origin = f.sym("origin");
    const Sym p = f.point("p");
    const Sym l0 = f.level("0");
    const Sym rd = f.region("rd");
    const Sym ro = f.region("ro");
    f.deref(deref, base);
    f.alias(p, base, origin);
    f.slotRegion(deref, l0, rd);
    f.slotRegion(origin, l0, ro);
    f.solve();

    EXPECT_TRUE(f.hasBaseSubset(rd, ro, p));
    EXPECT_TRUE(f.hasBaseSubset(ro, rd, p));
}

TEST(SubsetRules, AddressOfInnerRegionUsesPlaceSlot) {
    SubsetFixture f;
    const Sym value = f.sym("value");
    const Sym place = f.sym("place");
    const Sym p = f.point("p");
    const Sym l0 = f.level("0");
    const Sym l1 = f.level("1");
    const Sym r0 = f.region("r0");
    f.valueAddr(value, place, p);
    f.slotRegion(place, l0, r0);
    f.levelSucc(l1, l0);
    f.solve();

    EXPECT_TRUE(f.hasValueRegion(value, l1, r0));
}

TEST(SubsetRules, DeeperMutablePointeeRegionIsInvariant) {
    SubsetFixture f;
    const Sym value = f.sym("value");
    const Sym slot = f.sym("slot");
    const Sym p = f.point("p");
    const Sym l0 = f.level("0");
    const Sym l1 = f.level("1");
    const Sym l2 = f.level("2");
    const Sym v0 = f.region("v0");
    const Sym v1 = f.region("v1");
    const Sym v2 = f.region("v2");
    const Sym s0 = f.region("s0");
    const Sym s1 = f.region("s1");
    const Sym s2 = f.region("s2");
    f.levelSucc(l1, l0);
    f.levelSucc(l2, l1);
    f.roleResolved(slot, l0, "borrow");
    f.roleResolved(slot, l1, "mut_borrow");
    f.slotRegion(slot, l0, s0);
    f.slotRegion(slot, l1, s1);
    f.slotRegion(slot, l2, s2);
    f.valueRegion(value, l0, v0);
    f.valueRegion(value, l1, v1);
    f.valueRegion(value, l2, v2);
    f.bind(p, slot, value);
    f.solve();

    EXPECT_FALSE(f.hasRegionInvariant(s1));
    EXPECT_TRUE(f.hasRegionInvariant(s2));
    EXPECT_TRUE(f.hasBaseSubset(v1, s1, p));
    EXPECT_FALSE(f.hasBaseSubset(s1, v1, p));
    EXPECT_TRUE(f.hasBaseSubset(v2, s2, p));
    EXPECT_TRUE(f.hasBaseSubset(s2, v2, p));
}

TEST(SubsetRules, CallArgumentCreatesLoan) {
    SubsetFixture f;
    const Sym call = f.sym("call");
    const Sym fn = f.sym("fn");
    const Sym param = f.sym("param");
    const Sym value = f.sym("value");
    const Sym place = f.sym("place");
    const Sym start = f.point("start");
    const Sym mid = f.point("mid");
    const Sym l0 = f.level("0");
    const Sym index = f.arg("0");
    const Sym actual = f.region("actual");
    const Sym formal = f.region("formal");
    f.fnCall(call, fn, start);
    f.valuePoint(call, mid);
    f.callArg(call, index, value);
    f.fnParam(fn, index, param);
    f.roleResolved(param, l0, "borrow");
    f.slotRegion(param, l0, formal);
    f.valueRegion(value, l0, actual);
    f.valueAddr(value, place, mid);
    f.valueOriginOf(value, place);
    f.callArgAddress(call, index);
    f.callArgPlace(call, index, place);
    f.solve();

    EXPECT_TRUE(f.hasBorrowRegion(actual, value, mid));
    EXPECT_TRUE(f.hasLoanKind(value, "borrow"));
    EXPECT_TRUE(f.hasLoanSlot(value, place));
    EXPECT_TRUE(f.hasBaseSubset(actual, formal, mid));
    EXPECT_TRUE(f.hasRegionLive(actual, mid));
}

TEST(SubsetRules, MutableCallArgumentInnerRegionIsInvariant) {
    SubsetFixture f;
    const Sym call = f.sym("call");
    const Sym fn = f.sym("fn");
    const Sym param = f.sym("param");
    const Sym value = f.sym("value");
    const Sym start = f.point("start");
    const Sym mid = f.point("mid");
    const Sym l0 = f.level("0");
    const Sym l1 = f.level("1");
    const Sym index = f.arg("0");
    const Sym actual0 = f.region("actual0");
    const Sym actual1 = f.region("actual1");
    const Sym formal0 = f.region("formal0");
    const Sym formal1 = f.region("formal1");
    f.fnCall(call, fn, start);
    f.valuePoint(call, mid);
    f.callArg(call, index, value);
    f.fnParam(fn, index, param);
    f.levelSucc(l1, l0);
    f.roleResolved(param, l0, "mut_borrow");
    f.slotRegion(param, l0, formal0);
    f.slotRegion(param, l1, formal1);
    f.valueRegion(value, l0, actual0);
    f.valueRegion(value, l1, actual1);
    f.solve();

    EXPECT_TRUE(f.hasBaseSubset(actual0, formal0, mid));
    EXPECT_FALSE(f.hasBaseSubset(formal0, actual0, mid));
    EXPECT_TRUE(f.hasBaseSubset(actual1, formal1, mid));
    EXPECT_TRUE(f.hasBaseSubset(formal1, actual1, mid));
}

TEST(SubsetRules, ReturnValueFlowsToFormalReturn) {
    SubsetFixture f;
    const Sym fn = f.sym("fn");
    const Sym ret = f.sym("ret");
    const Sym value = f.sym("value");
    const Sym p = f.point("p");
    const Sym l0 = f.level("0");
    const Sym actual = f.region("actual");
    const Sym formal = f.region("formal");
    f.fnReturnEntity(fn, ret);
    f.slotRegion(ret, l0, formal);
    f.eventReturn(fn, p, value);
    f.valueRegion(value, l0, actual);
    f.solve();

    EXPECT_TRUE(f.hasBaseSubset(actual, formal, p));
}

TEST(SubsetRules, CallResultReceivesFormalReturn) {
    SubsetFixture f;
    const Sym call = f.sym("call");
    const Sym fn = f.sym("fn");
    const Sym ret = f.sym("ret");
    const Sym result = f.sym("result");
    const Sym start = f.point("start");
    const Sym mid = f.point("mid");
    const Sym l0 = f.level("0");
    const Sym formal = f.region("formal");
    const Sym result_region = f.region("result");
    f.fnCall(call, fn, start);
    f.valuePoint(call, mid);
    f.fnReturnEntity(fn, ret);
    f.slotRegion(ret, l0, formal);
    f.valueCall(result, call);
    f.valueRegion(result, l0, result_region);
    f.solve();

    EXPECT_TRUE(f.hasBaseSubset(formal, result_region, mid));
}

TEST(SubsetRules, LifetimeBoundReturnLinksSourceAndResult) {
    SubsetFixture f;
    const Sym call = f.sym("call");
    const Sym fn = f.sym("fn");
    const Sym source = f.arg("0");
    const Sym source_value = f.sym("sourceValue");
    const Sym result = f.sym("result");
    const Sym start = f.point("start");
    const Sym mid = f.point("mid");
    const Sym l0 = f.level("0");
    const Sym source_region = f.region("source");
    const Sym result_region = f.region("result");
    f.fnCall(call, fn, start);
    f.valuePoint(call, mid);
    f.effectiveBound(fn, source, f.sym("return"));
    f.callArg(call, source, source_value);
    f.valueRegion(source_value, l0, source_region);
    f.freshBorrow(source_value);
    f.valueCall(result, call);
    f.valueRegion(result, l0, result_region);
    f.solve();

    EXPECT_TRUE(f.hasBaseSubset(source_region, result_region, mid));
    EXPECT_TRUE(f.hasBaseSubset(result_region, source_region, mid));
    EXPECT_TRUE(f.hasRetainedAt(source_region, mid));
    EXPECT_TRUE(f.hasRetainedAt(result_region, mid));
    EXPECT_TRUE(f.hasRetainedRegion(source_region));
    EXPECT_TRUE(f.hasRetainedRegion(result_region));
    EXPECT_TRUE(f.hasRegionLive(source_region, mid));
}

TEST(SubsetRules, LifetimeBoundOutLinksSourceAndTarget) {
    SubsetFixture f;
    const Sym call = f.sym("call");
    const Sym fn = f.sym("fn");
    const Sym source = f.arg("0");
    const Sym target = f.arg("1");
    const Sym source_value = f.sym("sourceValue");
    const Sym target_param = f.sym("targetParam");
    const Sym place = f.sym("place");
    const Sym start = f.point("start");
    const Sym mid = f.point("mid");
    const Sym l0 = f.level("0");
    const Sym source_region = f.region("source");
    const Sym target_region = f.region("target");
    f.fnCall(call, fn, start);
    f.valuePoint(call, mid);
    f.effectiveBound(fn, source, target);
    f.fnParam(fn, target, target_param);
    f.callArg(call, source, source_value);
    f.valueRegion(source_value, l0, source_region);
    f.freshBorrow(source_value);
    f.callArgAddress(call, target);
    f.callArgPlace(call, target, place);
    f.slotRegion(place, l0, target_region);
    f.solve();

    EXPECT_TRUE(f.hasBaseSubset(source_region, target_region, mid));
    EXPECT_TRUE(f.hasBaseSubset(target_region, source_region, mid));
    EXPECT_TRUE(f.hasRetainedAt(source_region, mid));
    EXPECT_TRUE(f.hasRetainedAt(target_region, mid));
}

TEST(SubsetRules, RetainKeepsArgumentLiveAfterCall) {
    SubsetFixture f;
    const Sym call = f.sym("call");
    const Sym fn = f.sym("fn");
    const Sym value = f.sym("value");
    const Sym loan = f.loan("loan");
    const Sym start = f.point("start");
    const Sym mid = f.point("mid");
    const Sym later = f.point("later");
    const Sym l0 = f.level("0");
    const Sym index = f.arg("0");
    const Sym actual = f.region("actual");
    f.fnCall(call, fn, start);
    f.valuePoint(call, mid);
    f.fnRetain(fn, index);
    f.callArg(call, index, value);
    f.valueRegion(value, l0, actual);
    f.borrow(actual, loan, mid);
    f.flow(mid, later);
    f.solve();

    EXPECT_TRUE(f.hasRetainedAt(actual, mid));
    EXPECT_TRUE(f.hasRetainedRegion(actual));
    EXPECT_TRUE(f.hasRegionLive(actual, later));
    EXPECT_TRUE(f.hasLoanLive(loan, later));
}

TEST(SubsetRules, LifetimeEndInvalidatesLiveLoan) {
    SubsetFixture f;
    const Sym loan = f.loan("x");
    const Sym region = f.region("x");
    const Sym place = f.sym("x");
    const Sym start = f.point("start");
    const Sym end = f.point("end");
    f.borrow(region, loan, start);
    f.valueOriginOf(loan, place);
    f.loanKind(loan, "borrow");
    f.loanName(loan, "x");
    f.loanDisplayName(loan, "x");
    f.lifetimeEnd(place, end);
    f.placeStorage(place, "local");
    f.placeOverlap(place, place);
    f.flow(start, end);
    f.live(region, end);
    f.solve();

    EXPECT_TRUE(f.hasEndInvalidates(end, loan));
    EXPECT_TRUE(f.hasDanglingBorrow(end, "x"));
}

TEST(SubsetRules, RetainedLoanIsNotInvalidatedAtLifetimeEnd) {
    SubsetFixture f;
    const Sym loan = f.loan("x");
    const Sym region = f.region("x");
    const Sym place = f.sym("x");
    const Sym start = f.point("start");
    const Sym end = f.point("end");
    f.borrow(region, loan, start);
    f.valueOriginOf(loan, place);
    f.loanKind(loan, "borrow");
    f.loanName(loan, "x");
    f.retainedAt(region, start);
    f.lifetimeEnd(place, end);
    f.placeStorage(place, "local");
    f.placeOverlap(place, place);
    f.flow(start, end);
    f.live(region, end);
    f.solve();

    EXPECT_TRUE(f.hasRetainedLoan(loan));
    EXPECT_FALSE(f.hasEndInvalidates(end, loan));
}

TEST(SubsetRules, ReleaseCallInvalidatesLiveLoan) {
    SubsetFixture f;
    const Sym call = f.sym("call");
    const Sym fn = f.sym("fn");
    const Sym loan = f.loan("x");
    const Sym region = f.region("x");
    const Sym origin = f.sym("origin");
    const Sym value = f.sym("value");
    const Sym param = f.sym("param");
    const Sym start = f.point("start");
    const Sym mid = f.point("mid");
    const Sym l0 = f.level("0");
    const Sym index = f.arg("0");
    f.fnCall(call, fn, start);
    f.valuePoint(call, mid);
    f.releaseFn(fn);
    f.fnParam(fn, index, param);
    f.roleResolved(param, l0, "owner");
    f.callArg(call, index, value);
    f.valueOriginOf(value, origin);
    f.borrow(region, loan, start);
    f.valueOriginOf(loan, origin);
    f.loanKind(loan, "borrow");
    f.loanName(loan, "x");
    f.flow(start, mid);
    f.live(region, mid);
    f.solve();

    EXPECT_TRUE(f.hasDropInvalidates(mid, loan));
}

TEST(SubsetRules, ByteZeroOwnerInvalidatesLiveLoan) {
    SubsetFixture f;
    const Sym call = f.sym("call");
    const Sym fn = f.sym("fn");
    const Sym loan = f.loan("x");
    const Sym region = f.region("x");
    const Sym origin = f.sym("origin");
    const Sym value = f.sym("value");
    const Sym place = f.sym("place");
    const Sym child = f.sym("child");
    const Sym start = f.point("start");
    const Sym mid = f.point("mid");
    f.fnCall(call, fn, start);
    f.valuePoint(call, mid);
    f.byteZero(call, place);
    f.placeWithin(child, place);
    f.ownerPlace(child);
    f.slotHolds(start, child, value);
    f.valueOriginOf(value, origin);
    f.borrow(region, loan, start);
    f.valueOriginOf(loan, origin);
    f.loanKind(loan, "borrow");
    f.loanName(loan, "x");
    f.flow(start, mid);
    f.live(region, mid);
    f.solve();

    EXPECT_TRUE(f.hasDropInvalidates(mid, loan));
}

TEST(SubsetRules, LoanNameFallsBackToLoanSlot) {
    SubsetFixture f;
    const Sym loan = f.loan("x");
    const Sym region = f.region("x");
    const Sym slot = f.sym("b");
    const Sym start = f.point("start");
    const Sym l0 = f.level("0");
    f.borrow(region, loan, start);
    f.slotRegion(slot, l0, region);
    f.bind(start, slot, loan);
    f.slotName(slot, "b");
    f.solve();

    EXPECT_TRUE(f.hasLoanSlot(loan, slot));
    EXPECT_TRUE(f.hasLoanName(loan, "b"));
}

} // namespace
