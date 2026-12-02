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

} // namespace
