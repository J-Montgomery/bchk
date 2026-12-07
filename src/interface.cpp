#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <clang/Tooling/CompilationDatabase.h>
#include <clang/Tooling/Tooling.h>

#include "extractor.hpp"
#include "interface.hpp"
#include "intern.hpp"
#include "rules.hpp"

namespace bchk {

namespace {

static std::string format_err_unbodied_fn(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("function '{}' has no body", in.lookup(args[1]));
}

static std::string format_err_ptr_missing_role(const std::array<Sym, 2> &args,
                                               const Interner &in) {
    return std::format("pointer '{}' has no borrow role", in.lookup(args[1]));
}

static std::string format_err_role_conflict(const std::array<Sym, 2> &args,
                                            const Interner &in) {
    return std::format("pointer '{}' has conflicting roles",
                       in.lookup(args[1]));
}

static std::string format_err_banned_decl(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("unsupported declaration '{}'", in.lookup(args[1]));
}

static std::string format_err_internal(const std::array<Sym, 2> &args,
                                       const Interner &in) {
    return std::format("internal error: {}", in.lookup(args[1]));
}

static std::string format_err_uaf(const std::array<Sym, 2> &args,
                                  const Interner &in) {
    return std::format("uaf: {}", in.lookup(args[1]));
}

static std::string format_err_leak(const std::array<Sym, 2> &args,
                                   const Interner &in) {
    return std::format("leak: {}", in.lookup(args[1]));
}

static std::string format_err_double_free(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("double free: {}", in.lookup(args[1]));
}

static std::string format_err_double_handoff(const std::array<Sym, 2> &args,
                                             const Interner &in) {
    return std::format("double handoff: {}", in.lookup(args[1]));
}

static std::string format_err_dangling_borrow(const std::array<Sym, 2> &args,
                                              const Interner &in) {
    return std::format("dangling borrow: {}", in.lookup(args[1]));
}

static std::string format_err_dangling_ret(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("dangling ret: {}", in.lookup(args[1]));
}

static std::string format_err_use_after_move(const std::array<Sym, 2> &args,
                                             const Interner &in) {
    return std::format("use after move: {}", in.lookup(args[1]));
}

static std::string format_err_borrow_moved(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("borrow_moved {}", in.lookup(args[1]));
}

static std::string format_err_mut_conflict(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("mut conflict: {}", in.lookup(args[1]));
}

static std::string format_err_freed_borrow(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("freed borrow: {}", in.lookup(args[1]));
}

static std::string format_err_mutated_borrow(const std::array<Sym, 2> &args,
                                             const Interner &in) {
    return std::format("mutated borrow: {}", in.lookup(args[1]));
}

static std::string format_err_static_borrow_esc(const std::array<Sym, 2> &args,
                                                const Interner &in) {
    return std::format("Static borrow esc: {}", in.lookup(args[1]));
}

static std::string format_err_main_param(const std::array<Sym, 2> &args,
                                         const Interner &in) {
    return std::format("owner role not allowed on main parameter: {}",
                       in.lookup(args[1]));
}

static std::string format_err_fallthrough(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("function can fall off the end: {}",
                       in.lookup(args[1]));
}

static std::string format_err_noreturn(const std::array<Sym, 2> &args,
                                       const Interner &in) {
    return std::format("noreturn function can return: {}",
                       in.lookup(args[1]));
}

static std::string format_err_unsupported(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("unsupported construct: {}", in.lookup(args[1]));
}

static std::string format_err_cast(const std::array<Sym, 2> &args,
                                   const Interner &in) {
    return std::format("unsupported cast: {}", in.lookup(args[1]));
}

static std::string format_err_role_conversion(const std::array<Sym, 2> &args,
                                              const Interner &in) {
    return std::format("invalid pointer role conversion: {}",
                       in.lookup(args[1]));
}

static std::string format_err_inexact_slot(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("inexact slot for exclusive transfer: {}",
                       in.lookup(args[1]));
}

static std::string format_err_owner_write(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("write through owner without mutable borrow: {}",
                       in.lookup(args[1]));
}

static std::string format_err_sequencing(const std::array<Sym, 2> &args,
                                         const Interner &in) {
    return std::format("unsequenced pointer conflict: {}",
                       in.lookup(args[1]));
}

static std::string format_err_contract_mismatch(const std::array<Sym, 2> &args,
                                                const Interner &in) {
    return std::format("contract mismatch: {}", in.lookup(args[1]));
}

static std::string format_err_contract_slot(const std::array<Sym, 2> &args,
                                            const Interner &in) {
    return std::format(
        "owner slot clause requires mutable borrow of owner pointer: {}",
        in.lookup(args[1]));
}

static std::string format_err_contract_init(const std::array<Sym, 2> &args,
                                            const Interner &in) {
    return std::format("init requires out or may-init: {}",
                       in.lookup(args[1]));
}

static std::string format_err_contract_retain(const std::array<Sym, 2> &args,
                                              const Interner &in) {
    return std::format("retain requires borrow parameter: {}",
                       in.lookup(args[1]));
}

static std::string format_err_contract_conflict(const std::array<Sym, 2> &args,
                                                const Interner &in) {
    return std::format("conflicting contract clauses: {}",
                       in.lookup(args[1]));
}

static std::string format_err_summary_conflict(const std::array<Sym, 2> &args,
                                               const Interner &in) {
    return std::format("summary conflicts with checked definition: {}",
                       in.lookup(args[1]));
}

static std::string format_err_summary_unbound(const std::array<Sym, 2> &args,
                                              const Interner &in) {
    return std::format("summary entry not bound to checked declaration: {}",
                       in.lookup(args[1]));
}

static std::string format_err_out_occupied(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("output slot not empty: {}", in.lookup(args[1]));
}

static std::string format_err_out_slot(const std::array<Sym, 2> &args,
                                       const Interner &in) {
    return std::format("output slot unidentified for {}",
                       in.lookup(args[1]));
}

static std::string format_err_init_missing(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format(
        "output slot is not initialized on all returns: {}",
        in.lookup(args[1]));
}

static std::string format_err_retain_short(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("retained borrow ends before caller returns: {}",
                       in.lookup(args[1]));
}

static std::string format_err_global_poststate(const std::array<Sym, 2> &args,
                                               const Interner &in) {
    return std::format("global owner has an invalid state at function exit: {}",
                       in.lookup(args[1]));
}

static std::string format_err_effect_uncovered(const std::array<Sym, 2> &args,
                                               const Interner &in) {
    return std::format(
        "inferred effect is not covered by declaration: {}",
        in.lookup(args[1]));
}

static std::string format_err_effect_unknown(const std::array<Sym, 2> &args,
                                             const Interner &in) {
    return std::format("write target has no known origin: {}",
                       in.lookup(args[1]));
}

static std::string format_err_effect_conflict(const std::array<Sym, 2> &args,
                                              const Interner &in) {
    return std::format(
        "global pointer effect conflicts with a path through it: {}",
        in.lookup(args[1]));
}

static std::string format_err_bound_uncovered(const std::array<Sym, 2> &args,
                                              const Interner &in) {
    return std::format(
        "inferred lifetime bound is not covered by declaration: {}",
        in.lookup(args[1]));
}

static std::string format_err_byte_copy(const std::array<Sym, 2> &args,
                                        const Interner &in) {
    return std::format("unsupported byte copy: {}", in.lookup(args[1]));
}

static std::string format_err_call_type(const std::array<Sym, 2> &args,
                                        const Interner &in) {
    return std::format(
        "argument type does not match parameter: {}",
        in.lookup(args[1]));
}

static std::string format_err_bound_cycle(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("lifetime bounds form a retention cycle: {}",
                       in.lookup(args[1]));
}

static std::string format_err_variadic_def(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("variadic function definition is unsupported: {}",
                       in.lookup(args[1]));
}

static std::string format_err_variadic_arg(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("pointer argument in the variadic part of a call: {}",
                       in.lookup(args[1]));
}

static std::string format_err_inline_extern(const std::array<Sym, 2> &args,
                                            const Interner &in) {
    return std::format(
        "external inline definition has no checked external definition: {}",
        in.lookup(args[1]));
}

static std::string format_err_incomplete_owner(const std::array<Sym, 2> &args,
                                               const Interner &in) {
    return std::format(
        "release of an owner with an incomplete pointee type: {}",
        in.lookup(args[1]));
}

static std::string format_err_callback_arg(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format(
        "function pointer passed to a function without a checked body: {}",
        in.lookup(args[1]));
}

static std::string format_err_callback_effect(const std::array<Sym, 2> &args,
                                              const Interner &in) {
    return std::format("callback has an effect that cannot repeat: {}",
                       in.lookup(args[1]));
}

static std::string format_err_invalidate_type(const std::array<Sym, 2> &args,
                                              const Interner &in) {
    return std::format(
        "invalidation of pointer-bearing or unknown storage: {}",
        in.lookup(args[1]));
}

static std::string format_err_wrong_destroy(const std::array<Sym, 2> &args,
                                            const Interner &in) {
    return std::format("wrong destroy function for the pointee type: {}",
                       in.lookup(args[1]));
}

static std::string format_err_nested_owner(const std::array<Sym, 2> &args,
                                           const Interner &in) {
    return std::format("release with an undischarged nested owner: {}",
                       in.lookup(args[1]));
}

static std::string format_err_owner_cycle(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("ownership cycle: {}", in.lookup(args[1]));
}

static std::string format_err_lost_root(const std::array<Sym, 2> &args,
                                        const Interner &in) {
    return std::format("lost ownership root: {}", in.lookup(args[1]));
}

static std::string format_err_partial_arg(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format(
        "argument exposes partial pointer state: {}",
        in.lookup(args[1]));
}

static std::string format_err_partial_ret(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("return exposes partial pointer state: {}",
                       in.lookup(args[1]));
}

static std::string format_err_unbound_ptr(const std::array<Sym, 2> &args,
                                          const Interner &in) {
    return std::format("unbound ptr: {}", in.lookup(args[1]));
}

static std::string format_err_extract(const std::array<Sym, 2> &args,
                                      const Interner &in) {
    return std::format("extraction failure: {}", in.lookup(args[1]));
}

static std::string format_err_unchecked(const std::array<Sym, 2> &args,
                                        const Interner &in) {
    return std::format("unchecked definition: {}", in.lookup(args[1]));
}

// This formatter is never called because collectReport strips out the
// err_unverified relations before calling collectErrors. However, the compiler
// still sees the function because macros and C++ don't mix well and expects the
// symbol to exist.
[[maybe_unused]] static std::string
format_err_unverified(const std::array<Sym, 2> &, const Interner &) {
    return "";
}

template <size_t N, typename Formatter>
void collectErrors(Report &report, const std::string &rel_name,
                   const Interner &interner,
                   const std::vector<std::array<Sym, N>> &facts,
                   const PointSourceMap &point_loc, Formatter format) {
    for (const std::array<Sym, N> &f : facts) {
        Error err;

        err.relation = rel_name;
        err.arity = N;
        err.warning = false;
        std::copy(f.begin(), f.end(), err.columns.begin());

        std::string args;
        bool first = true;
        for (size_t i = 0; i < N; i++) {
            if (!first) {
                args += ", ";
            }
            args += interner.lookup(f[i]);
            first = false;
        }
        err.text = format(f, interner);

        constexpr size_t place_idx = 0;
        const auto found = point_loc.find(f[place_idx]);
        if (found != point_loc.end()) {
            err.loc = found->second;
        }
        report.errors.push_back(std::move(err));
    }
}

static void attachLoanNotes(Report &report, const Database &db,
                            const PointSourceMap &point_loc) {
    std::unordered_map<Sym, std::vector<Sym>> live_by_point;
    for (const auto &row : db.loan_live_at.peek()) {
        live_by_point[row[1]].push_back(row[0]);
    }
    std::unordered_map<Sym, std::vector<Sym>> names_by_loan;
    for (const auto &row : db.loan_name.peek()) {
        names_by_loan[row[0]].push_back(row[1]);
    }
    std::unordered_map<Sym, std::vector<Sym>> issues_by_loan;
    for (const auto &row : db.loan_issue_at.peek()) {
        issues_by_loan[row[0]].push_back(row[1]);
    }
    std::unordered_map<Sym, std::vector<Sym>> uses_by_loan;
    for (const auto &row : db.loan_use_at.peek()) {
        uses_by_loan[row[0]].push_back(row[1]);
    }

    const auto add_note = [&](Error &err, Sym point, std::string_view text) {
        const auto found = point_loc.find(point);
        if (found == point_loc.end()) {
            return;
        }
        for (const ErrorNote &note : err.notes) {
            if (note.loc == found->second && note.text == text) {
                return;
            }
        }
        err.notes.push_back({found->second, std::string(text)});
    };

    for (Error &err : report.errors) {
        if (err.arity < 2) {
            continue;
        }
        const Sym point = err.columns[0];
        const Sym name = err.columns[1];
        const auto live = live_by_point.find(point);
        if (live == live_by_point.end()) {
            continue;
        }
        for (const Sym loan : live->second) {
            const auto names = names_by_loan.find(loan);
            if (names == names_by_loan.end()) {
                continue;
            }
            if (std::find(names->second.begin(), names->second.end(), name) ==
                names->second.end()) {
                continue;
            }
            const auto issues = issues_by_loan.find(loan);
            if (issues != issues_by_loan.end()) {
                for (const Sym issue : issues->second) {
                    add_note(err, issue, "loan issued here");
                }
            }
            const auto uses = uses_by_loan.find(loan);
            if (uses != uses_by_loan.end()) {
                for (const Sym use : uses->second) {
                    if (use != point) {
                        add_note(err, use, "loan used here");
                    }
                }
            }
        }
    }
}

// NOLINTBEGIN(clang-diagnostic-unused-parameter)
Report collectReport(const Database &db, const Interner &interner,
                     const PointSourceMap &point_loc,
                     const std::unordered_set<std::string> &disabled) {
    // NOLINTEND(clang-diagnostic-unused-parameter)
    Report report{};
    report.verified = true;

    for (const auto &row : db.fn_trust.peek()) {
        report.assumptions.push_back(
            std::format("trusted function: {}", interner.lookup(row[0])));
    }
    std::unordered_set<std::string> summary_sources;
    for (const auto &row : db.fn_summary.peek()) {
        const std::string source(interner.lookup(row[2]));
        if (summary_sources.insert(source).second) {
            report.assumptions.push_back("summary file: " + source);
        }
    }
    for (const auto &row : db.assume_init.peek()) {
        report.assumptions.push_back(std::format(
            "assumed initialization: {}", interner.lookup(row[0])));
    }

#define COLLECT_NAMED_ERR(name)                                                \
    {                                                                          \
        constexpr bool is_unverified = std::string(#name) == "err_unverified"; \
        if constexpr (!is_unverified) {                                        \
            if (!db.name.peek().empty()) {                                     \
                report.verified = false;                                       \
                if (disabled.find(#name) == disabled.end()) {                  \
                    collectErrors(report, #name, interner, db.name.peek(),     \
                                  point_loc, format_##name);                   \
                }                                                              \
            }                                                                  \
        }                                                                      \
    }

#define COLLECTED_ERRS(name, arity) COLLECT_NAMED_ERR(name)
    BCHK_ERR_RELATIONS(COLLECTED_ERRS)
#undef COLLECT_ERRS
#undef COLLECT_NAMED_ERR

    attachLoanNotes(report, db, point_loc);
    return report;
}

void buildRules(Database &db, Interner &interner) {
    buildErrorRules(db, interner);
    buildSubsetRules(db, interner);
}

} // anonymous namespace

bchk::Report analyzeFacts(Database &db, bchk::ExtractedFactSet &fact_set,
                          const std::unordered_set<std::string> &disabled) {
    loadRelations(db, std::move(fact_set.facts));
    buildRules(db, fact_set.interner);
    db.query.solve();

    Report report =
        collectReport(db, fact_set.interner, fact_set.point_loc, disabled);
    filterKilledErrors(report, db);
    return report;
}

// NOLINTNEXTLINE(clang-diagnostic-unused-parameter)
Report analyzeSrcString(const std::string &c_source,
                        const std::vector<std::string> &args,
                        const std::vector<std::string> &summary_paths,
                        const std::string &summary_layer) {
    Database db;
    Interner interner;
    PointSourceMap point_loc{};

    clang::tooling::FixedCompilationDatabase compilations(".", args);
    clang::tooling::ClangTool tool(compilations, {"input.c"});
    tool.mapVirtualFile("input.c", c_source);

    bchk::ExtractedFactSet facts = bchk::generateFacts(tool);
    generateSummaryFacts(facts, ".", summary_paths, args, summary_layer);
    return analyzeFacts(db, facts, {});
}

// NOLINTBEGIN(clang-diagnostic-unused-parameter)
ExtractedFactSet generateFacts(clang::tooling::ClangTool &tool) {
    // NOLINTEND(clang-diagnostic-unused-parameter)
    ExtractedFactSet result = {};

    tool.appendArgumentsAdjuster(clang::tooling::getInsertArgumentAdjuster(
        {"-fsyntax-only", "-DBCHK_ANNOTATIONS=1",
         "-Werror=unknown-attributes", "-Werror=ignored-attributes"},
        clang::tooling::ArgumentInsertPosition::END));

    FactExtractorFactory factory(result.interner, result.facts,
                                 result.point_loc);
    const int status = tool.run(&factory);
    if (status != 0) {
        const Sym point = result.interner.freshen("point:frontend-failure");
        result.facts.point.push_back({point});
        result.facts.point_phase.push_back(
            {point, result.interner.intern("mid")});
        result.facts.extract_failure.push_back(
            {point, result.interner.intern("front end reported errors")});
    }
    return result;
}

namespace {

static std::unordered_set<Sym> summaryEntries(const Facts &facts) {
    std::unordered_set<Sym> entries;
    for (const auto &row : facts.fn_summary) {
        entries.insert(row[0]);
    }
    return entries;
}

static std::unordered_set<Sym>
overriddenSymbols(const Facts &facts, const std::unordered_set<Sym> &claimed) {
    std::unordered_set<Sym> drop;

    size_t max_drops = claimed.size() + facts.fn_param.size() + facts.fn_return_entity.size();
    drop.reserve(max_drops);

    for (const auto &row : facts.fn_summary) {
        if (claimed.find(row[0]) != claimed.end()) {
            drop.insert(row[0]);
        }
    }
    for (const auto &row : facts.fn_param) {
        if (drop.find(row[0]) != drop.end()) {
            drop.insert(row[2]);
        }
    }
    for (const auto &row : facts.fn_return_entity) {
        if (drop.find(row[0]) != drop.end()) {
            drop.insert(row[1]);
        }
    }
    return drop;
}

template <std::size_t N>
static void dropRows(std::vector<std::array<Sym, N>> &rows,
                     const std::unordered_set<Sym> &drop) {
    std::erase_if(rows, [&](const std::array<Sym, N> &row) {
        return std::any_of(row.begin(), row.end(), [&](Sym sym) {
            return drop.find(sym) != drop.end();
        });
    });
}

static void dropFacts(Facts &facts, const std::unordered_set<Sym> &drop) {
#define BCHK_DROP_FACTS(name, arity) dropRows(facts.name, drop);
    BCHK_RELATIONS(BCHK_DROP_FACTS)
#undef BCHK_DROP_FACTS
}

static void appendFacts(Facts &destination, Facts &source) {
#define BCHK_APPEND_FACTS(name, arity)                                         \
    destination.name.insert(destination.name.end(), source.name.begin(),       \
                            source.name.end());
    BCHK_RELATIONS(BCHK_APPEND_FACTS)
#undef BCHK_APPEND_FACTS
}

static Facts extractSummaryFacts(Interner &interner, PointSourceMap &point_loc,
                                 const std::string &directory,
                                 const std::string &path,
                                 const std::vector<std::string> &args,
                                 const std::string &layer) {
    Facts facts{};
    clang::tooling::FixedCompilationDatabase compilations(directory, args);
    clang::tooling::ClangTool tool(compilations, {path});
    tool.appendArgumentsAdjuster(clang::tooling::getInsertArgumentAdjuster(
        {"-x", "c"}, clang::tooling::ArgumentInsertPosition::BEGIN));
    tool.appendArgumentsAdjuster(clang::tooling::getInsertArgumentAdjuster(
        {"-fsyntax-only", "-DBCHK_ANNOTATIONS=1",
         "-Werror=unknown-attributes", "-Werror=ignored-attributes"},
        clang::tooling::ArgumentInsertPosition::END));

    FactExtractorFactory factory(interner, facts, point_loc, true, layer);
    const int status = tool.run(&factory);
    if (status != 0) {
        const Sym point = interner.freshen("point:summary-failure");
        facts.point.push_back({point});
        facts.point_phase.push_back({point, interner.intern("mid")});
        facts.extract_failure.push_back(
            {point, interner.intern("summary front end reported errors")});
    }
    return facts;
}

} // namespace

void loadSummaryLayers(ExtractedFactSet &result, const std::string &directory,
                       const std::vector<SummaryLayer> &layers,
                       const std::vector<std::string> &args) {
    std::unordered_set<Sym> claimed;
    for (const auto &layer : layers) {
        Facts facts =
            extractSummaryFacts(result.interner, result.point_loc, directory,
                                layer.path, args, layer.layer);
        const auto entries = summaryEntries(facts);
        dropFacts(facts, overriddenSymbols(facts, claimed));
        appendFacts(result.facts, facts);
        claimed.insert(entries.begin(), entries.end());
    }
}

void generateSummaryFacts(ExtractedFactSet &result,
                          const std::string &directory,
                          const std::vector<std::string> &paths,
                          const std::vector<std::string> &args,
                          const std::string &layer) {
    std::vector<SummaryLayer> layers;
    layers.reserve(paths.size());
    for (auto it = paths.rbegin(); it != paths.rend(); ++it) {
        layers.push_back({*it, layer});
    }
    loadSummaryLayers(result, directory, layers, args);
}

} // namespace bchk
