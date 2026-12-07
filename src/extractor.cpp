#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/Attr.h>
#include <clang/AST/Decl.h>
#include <clang/AST/Expr.h>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/AST/Stmt.h>
#include <clang/Analysis/CFG.h>
#include <clang/Basic/SourceManager.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/FrontendAction.h>
#include <clang/Lex/Lexer.h>
#include <clang/Tooling/Tooling.h>
#include <llvm/ADT/APInt.h>
#include <llvm/ADT/SmallVector.h>
#include <llvm/ADT/StringRef.h>
#include <llvm/Config/llvm-config.h>
#include <llvm/Support/raw_ostream.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "extractor.hpp"
#include "rules.hpp"

namespace bchk {

using clang::FunctionDecl;
using clang::RecordDecl;
using clang::Stmt;
using clang::TypedefDecl;
using clang::VarDecl;

namespace {

std::string apIntToString(const llvm::APInt &value) {
    llvm::SmallVector<char, 32> buffer;
    value.toString(buffer, 10, false);
    return std::string(buffer.begin(), buffer.end());
}

clang::QualType writtenType(const VarDecl *vd) {
    if (const clang::TypeSourceInfo *info = vd->getTypeSourceInfo()) {
        const clang::QualType written = info->getType();
        if (const auto *automatic = written->getAs<clang::AutoType>()) {
            if (automatic->getDeducedType().isNull()) {
                return vd->getType();
            }
        }
        return written;
    }
    return vd->getType();
}

bool hasStaticStorage(const VarDecl *vd) {
    return vd->getStorageDuration() == clang::SD_Static;
}

bool isAutomaticStorage(const VarDecl *vd) {
    return vd->getStorageDuration() == clang::SD_Automatic;
}

std::string trim(std::string_view text) {
    const auto begin = text.find_first_not_of(" \t\r\n");
    if (begin == std::string_view::npos) {
        return {};
    }
    const auto end = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(begin, end - begin + 1));
}

std::vector<std::string> splitTopLevel(std::string_view text, char separator) {
    std::vector<std::string> parts;
    std::size_t depth = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '(' || c == '[') {
            ++depth;
        } else if (c == ')' || c == ']') {
            if (depth > 0) {
                --depth;
            }
        } else if (c == separator && depth == 0) {
            parts.push_back(trim(text.substr(start, i - start)));
            start = i + 1;
        }
    }
    parts.push_back(trim(text.substr(start)));
    return parts;
}

bool parseWrapped(std::string_view text, std::string_view prefix,
                  std::string &inner) {
    const std::string head = std::string(prefix) + "(";
    if (text.size() <= head.size() || !text.starts_with(head) ||
        !text.ends_with(")")) {
        return false;
    }
    inner =
        std::string(text.substr(head.size(), text.size() - head.size() - 1));
    return true;
}

bool parseItem(std::string_view text, std::string &name, std::string &inner) {
    const auto open = text.find('(');
    if (open == std::string_view::npos || !text.ends_with(")")) {
        return false;
    }
    name = trim(text.substr(0, open));
    inner = std::string(text.substr(open + 1, text.size() - open - 2));
    return true;
}

const char *roleFromTag(std::string_view tag) {
    if (tag == "bc_owner") {
        return "owner";
    }
    if (tag == "bc_borrow") {
        return "borrow";
    }
    if (tag == "bc_mut_borrow") {
        return "mut_borrow";
    }
    return nullptr;
}

bool typeHasPointer(clang::QualType qt) {
    if (qt.isNull()) {
        return false;
    }
    if (qt->isPointerType()) {
        return true;
    }
    if (const clang::ArrayType *array = qt->getAsArrayTypeUnsafe()) {
        return typeHasPointer(array->getElementType());
    }
    if (const auto *alias = qt->getAs<clang::TypedefType>()) {
        return typeHasPointer(alias->getDecl()->getUnderlyingType());
    }
    if (const auto *elaborated = qt->getAs<clang::ElaboratedType>()) {
        return typeHasPointer(elaborated->getNamedType());
    }
    if (const auto *attributed = qt->getAs<clang::AttributedType>()) {
        return typeHasPointer(attributed->getModifiedType());
    }
    if (const auto *record = qt->getAs<clang::RecordType>()) {
        const clang::RecordDecl *decl = record->getDecl();
        if (!decl->isCompleteDefinition()) {
            return true;
        }
        for (const clang::FieldDecl *field : decl->fields()) {
            if (typeHasPointer(field->getType())) {
                return true;
            }
        }
    }
    return false;
}

unsigned pointerDepth(clang::QualType qt) {
    unsigned depth = 0;
    clang::QualType current = qt;
    for (unsigned guard = 0; guard < 64 && !current.isNull(); ++guard) {
        if (const auto *decayed = current->getAs<clang::DecayedType>()) {
            ++depth;
            current = decayed->getPointeeType();
            continue;
        }
        if (const auto *pointer = current->getAs<clang::PointerType>()) {
            if (pointer->getPointeeType()->isFunctionType()) {
                break;
            }
            ++depth;
            current = pointer->getPointeeType();
            continue;
        }
        if (const auto *attributed = current->getAs<clang::AttributedType>()) {
            current = attributed->getModifiedType();
            continue;
        }
        if (const auto *alias = current->getAs<clang::TypedefType>()) {
            current = alias->getDecl()->getUnderlyingType();
            continue;
        }
        if (const auto *elaborated = current->getAs<clang::ElaboratedType>()) {
            current = elaborated->getNamedType();
            continue;
        }
        break;
    }
    return depth;
}

bool deniedBuiltin(std::string_view name) {
    return name == "__builtin_object_size" ||
           name == "__builtin_dynamic_object_size" ||
           name == "__builtin_constant_p" || name == "__builtin_assume" ||
           name == "__builtin_assume_aligned" || name == "alloca" ||
           name == "__builtin_alloca" ||
           name == "__builtin_alloca_with_align" ||
           name == "__builtin_setjmp" || name == "__builtin_longjmp" ||
           name.starts_with("__atomic_") || name.starts_with("__sync_") ||
           name.starts_with("__c11_atomic_");
}

bool contextSwitchFunction(std::string_view name) {
    return name == "setjmp" || name == "_setjmp" || name == "sigsetjmp" ||
           name == "__sigsetjmp" || name == "longjmp" || name == "_longjmp" ||
           name == "siglongjmp" || name == "__builtin_setjmp" ||
           name == "__builtin_longjmp" || name == "getcontext" ||
           name == "setcontext" || name == "swapcontext";
}

bool contextSwitchType(clang::QualType type) {
    const std::string written = type.getAsString();
    const std::string canonical = type.getCanonicalType().getAsString();
    return written.find("jmp_buf") != std::string::npos ||
           canonical.find("jmp_buf") != std::string::npos ||
           written.find("ucontext") != std::string::npos ||
           canonical.find("ucontext") != std::string::npos;
}

struct Points {
    Sym start = -1;
    Sym mid = -1;
};

struct GlobalInfo {
    Sym place = -1;
    clang::QualType type;
    const VarDecl *decl = nullptr;
};

struct GlobalPending {
    Sym place = -1;
    Sym entry = -1;
    const VarDecl *definition = nullptr;
    const VarDecl *tentative = nullptr;
};

struct PendingAnnotation {
    const clang::Decl *decl = nullptr;
    Sym entity = -1;
    const FunctionDecl *fn = nullptr;
    Sym point = -1;
    std::string text;
};

class TrustBodyScan : public clang::RecursiveASTVisitor<TrustBodyScan> {
  public:
    bool hidden = false;

    bool VisitVarDecl(clang::VarDecl *decl) {
        if (decl->isStaticLocal()) {
            hidden = true;
        }
        return true;
    }

    bool VisitFunctionDecl(clang::FunctionDecl *) {
        hidden = true;
        return false;
    }
};

} // namespace

class FactExtractorVisitor
    : public clang::RecursiveASTVisitor<FactExtractorVisitor> {
  public:
    FactExtractorVisitor(clang::ASTContext &context, Interner &interner,
                         Facts &facts, PointSourceMap &point_loc, int tu_id,
                         bool summary,
                         std::string summary_layer = "summary")
        : context(context), interner(interner), facts(facts),
          point_loc(point_loc), tu_id(tu_id), summary(summary),
          summary_layer(std::move(summary_layer)) {}

    bool VisitFunctionDecl(FunctionDecl *fd);
    bool VisitVarDecl(VarDecl *vd);
    bool VisitRecordDecl(RecordDecl *rd);
    bool VisitEnumDecl(clang::EnumDecl *ed);
    bool VisitTypedefDecl(TypedefDecl *td);
    bool VisitFieldDecl(clang::FieldDecl *fd);
    bool VisitDecl(clang::Decl *decl);

    void finish();

  private:
    void handleFunction(const FunctionDecl *fd);
    void extractFunction(const FunctionDecl *fd, Sym fn);
    void emitCfg(const FunctionDecl *fd, Sym entry, Sym exit);
    Sym nullBranchSlot(const Stmt *terminator, bool &null_on_true);
    void decodeStmt(const Stmt *stmt, const Points &points);
    void decodeDeclarator(const VarDecl *vd, Points points);

    Sym placeForVar(const VarDecl *vd);
    Sym functionSym(const FunctionDecl *fd);
    Sym returnEntity(Sym fn, bool external);
    Sym fieldSym(const clang::FieldDecl *fd);
    const clang::NamedDecl *findMember(const clang::RecordDecl *record,
                                       std::string_view name) const;
    Sym tagSym(const clang::RecordDecl *rd);
    Sym tagSym(const clang::TagDecl *td);
    Sym typeSym(clang::QualType qt);
    Sym pointerPlace(Sym base, clang::QualType pointee = clang::QualType());
    Sym fieldPlace(Sym base, const clang::FieldDecl *fd);
    void materializeFields(Sym base, clang::QualType type, unsigned depth = 0);
    Sym indirectFieldPlace(Sym base, const clang::IndirectFieldDecl *fd);
    Sym indexPlace(Sym base, std::string_view index,
                   clang::QualType element_type);
    Sym valueOfExpr(const clang::Expr *expr);
    Sym placeOfExpr(const clang::Expr *expr);
    Sym stringPlace(const clang::StringLiteral *lit);
    Sym compoundPlace(const clang::CompoundLiteralExpr *lit);
    Sym temporaryPlace(clang::QualType type, const clang::Expr *expr);
    Sym temporaryForExpr(const clang::Expr *expr);
    bool inSecondaryBody(const clang::Stmt *stmt,
                         const clang::Stmt *scope) const;

    Sym decodeExpr(const clang::Expr *expr, const Points &points);
    void emitOperand(Sym parent, Sym parent_start, const clang::Expr *child,
                     unsigned index);
    void evaluateLvalue(const clang::Expr *expr);
    void linkChild(const clang::Expr *child, Sym parent_start);
    void emitInitializer(Sym place, clang::QualType type,
                         const clang::Expr *init, Sym point, bool is_static);
    void emitZeroInitializer(Sym place, clang::QualType type, Sym point);
    void emitAggregateTransfer(Sym destination, Sym source, clang::QualType type,
                               Sym point, bool bind);
    void emitRecordCallFieldValues(Sym destination, clang::QualType type,
                                   Sym invocation, Sym point, bool bind);
    const clang::CallExpr *directRecordCall(const clang::Expr *expr) const;
    const clang::CallExpr *recordValueSourceCall(const clang::Expr *expr) const;
    void scanDiscardedValue(const clang::Expr *expr, Sym point);
    bool discardedStatementValue(const clang::Stmt *stmt) const;
    void emitVlaSizeEvents(clang::QualType type, Sym point);
    void emitEvalOrder(const clang::FunctionDecl *fd);
    void orderStmt(const clang::Stmt *stmt);
    void orderExpr(const clang::Expr *expr);
    Sym orderInitializerTree(const clang::Expr *init, Sym previous);
    Sym orderChildExpr(const clang::Expr *child, Sym previous);
    const Points *lookupPoints(const clang::Stmt *stmt) const;
    void addEval(Sym from, Sym to);

    void emitTypeEntity(Sym entity, clang::QualType qt, Sym point,
                        std::string_view name,
                        clang::TypeSourceInfo *info = nullptr);
    std::string typeFingerprint(clang::QualType qt) const;
    std::string fingerprintType(clang::QualType qt,
                                std::unordered_set<const clang::Decl *> &seen,
                                bool top) const;
    std::string tagLayout(const clang::TagDecl *td) const;
    bool hasIncompleteArray(clang::QualType qt) const;
    bool hasIncompleteArray(clang::QualType qt,
                            std::unordered_set<const clang::Type *> &seen,
                            unsigned depth) const;
    const std::string &abiKey() const;
    void collectRoles(Sym entity, clang::QualType qt, unsigned level);
    void registerTypeAnnotations(clang::TypeSourceInfo *info);
    void registerTypeAnnotations(clang::TypeLoc loc);
    void emitTypeBody(clang::QualType qt, Sym type);
    void emitFieldEntity(const clang::FieldDecl *fd);

    void collectAnnotations(const clang::Decl *decl, Sym entity,
                            const FunctionDecl *fn, Sym point);
    void checkAttributes(const clang::Decl *decl, Sym entity,
                         const clang::Attr *attr, Sym point);
    void resolvePending();
    void parseLifetimeBound(const PendingAnnotation &pending);
    void parseGlobals(const PendingAnnotation &pending);
    void parseParamClause(const PendingAnnotation &pending,
                          std::string_view head);
    void parseByteOp(const PendingAnnotation &pending, std::string_view head);
    Sym resolveParamIndex(const PendingAnnotation &pending,
                          std::string_view target, bool allow_return);
    Sym resolveTarget(const PendingAnnotation &pending,
                      std::string_view target);
    Sym resolveGlobalPath(const PendingAnnotation &pending,
                          std::string_view path,
                          clang::QualType *out_type = nullptr);
    void contractFailure(const PendingAnnotation &pending,
                         std::string_view name);
    void effectFailure(const PendingAnnotation &pending, std::string_view name);

    Sym mintPoint(std::string_view label, const Stmt *stmt, bool start);
    Sym declPoint(const clang::Decl *decl, std::string_view label);
    Points mintPoints(const Stmt *stmt);
    Points declaratorPoints(const VarDecl *vd);
    Sym scopeSym(const Stmt *stmt);
    const Stmt *normalizeScope(const Stmt *stmt) const;
    void emitBlockEntry(const Stmt *trigger, Sym point);
    void emitScopeEnd(const Stmt *trigger, Sym point);
    void emitFullExprEnd(Sym point);
    bool isFullExprRoot(const Stmt *stmt) const;
    bool isSuppressedChild(const Stmt *stmt) const;
    void buildParentMap(const Stmt *stmt);

    Sym constValue(std::string_view kind);
    Sym freshValue(std::string_view kind);
    Sym unknownValue(Sym point);
    void emitValueType(Sym value, clang::QualType type);
    void emitValueRegions(Sym value, clang::QualType type);
    void emitSlotRegions(Sym place, clang::QualType type);
    void emitStore(Sym point, Sym place, Sym value);
    void emitLoad(Sym point, Sym place, Sym value);
    void emitBind(Sym point, Sym place, Sym value);
    void emitArith(Sym value, Sym lhs, Sym rhs, std::string_view op);
    Sym emitCast(Sym source, const clang::CastExpr *cast);

    void fail(Sym point, std::string_view reason);
    void fail(const Stmt *stmt, std::string_view reason);
    std::string provenance(const clang::Decl *decl) const;
    bool isUserCode(const clang::Decl *decl) const;
    bool isTrustedHeader(const clang::Decl *decl) const;
    bool isTrusted(const FunctionDecl *fd) const;
    void recordLoc(Sym point, const clang::SourceRange range);
    void recordLoc(Sym point, const clang::Decl *decl);
    void declForm(Sym entity, const VarDecl *vd);
    void recordGlobal(const VarDecl *vd, Sym place);

    bool typeContainsPointer(clang::QualType qt) const;
    bool typeContainsOwner(clang::QualType qt) const;
    bool typeContainsArrayMember(clang::QualType qt) const;
    bool typeIsVla(clang::QualType qt) const;
    bool vlaBoundUnsafe(const clang::Expr *expr) const;
    bool vlaTypeUnsafe(clang::QualType type) const;

    clang::ASTContext &context;
    Interner &interner;
    Facts &facts;
    PointSourceMap &point_loc;
    int tu_id;
    bool summary;
    const std::string summary_layer;
    mutable std::string abi_key;

    std::string current_fn;
    Sym current_fn_sym = -1;
    Sym current_exit = -1;
    const std::unordered_set<const Stmt *> *cfg_stmts = nullptr;
    std::unordered_set<const Stmt *> cfg_stmt_set;

    std::unordered_map<const Stmt *, Points> stmt_points;
    std::unordered_map<const VarDecl *, Points> declarator_pts;
    std::unordered_map<const Stmt *, Sym> scope_syms;
    std::unordered_map<const Stmt *, const Stmt *> parents;
    std::unordered_map<const VarDecl *, Sym> var_places;
    std::unordered_map<const clang::Decl *, Sym> canonical_syms;
    std::unordered_map<const clang::FieldDecl *, Sym> field_syms;
    std::unordered_map<const clang::TagDecl *, Sym> tag_syms;
    std::unordered_map<std::string, Sym> type_syms;
    std::unordered_map<const clang::Type *, std::string> type_annotations;
    std::unordered_map<std::string, Sym> const_values;
    std::unordered_map<const clang::Expr *, Sym> expr_values;
    std::unordered_map<const clang::CallExpr *, Sym> call_invocations;
    std::unordered_map<const clang::Expr *, Sym> temporary_places;
    std::unordered_map<std::string, Sym> child_places;
    std::unordered_map<Sym, clang::QualType> place_types;
    std::unordered_map<Sym, std::vector<Sym>> slot_regions;
    std::unordered_map<Sym, std::vector<Sym>> value_regions;
    std::unordered_map<const clang::CompoundLiteralExpr *, Sym> compound_places;
    std::unordered_map<const clang::StringLiteral *, Sym> string_places;
    std::unordered_map<const VarDecl *, Sym> global_entries;
    std::unordered_map<const VarDecl *, GlobalPending> global_pending;
    std::unordered_map<Sym, Sym> return_entities;
    std::unordered_map<std::string, GlobalInfo> global_names;
    std::unordered_map<Sym, std::unordered_map<std::string, GlobalInfo>>
        static_names;
    std::unordered_map<Sym, std::vector<Sym>> scope_literals;
    std::unordered_map<Sym, std::vector<Sym>> scope_end_points;
    std::unordered_map<Sym, const clang::CFGBlock *> compound_blocks;
    const clang::CFGBlock *current_block = nullptr;
    std::unordered_set<const Stmt *> decoded_stmts;
    std::unordered_set<const Stmt *> ordered_exprs;
    std::unordered_set<const VarDecl *> emitted_vars;
    std::unordered_set<Sym> emitted_types;
    std::unordered_set<const clang::TagDecl *> emitted_definitions;
    std::unordered_set<Sym> emitted_entities;
    std::unordered_set<Sym> emitted_fields;
    std::unordered_set<const clang::Decl *> annotated_decls;
    std::unordered_set<const clang::Type *> reported_vla;
    std::unordered_set<const clang::Decl *> handled_implicit;
    std::unordered_set<Sym> discarded_calls;
    std::unordered_map<Sym, std::unordered_map<unsigned, Sym>> role_levels;
    std::vector<Sym> pending_temps;
    std::vector<PendingAnnotation> pending;
    std::uint64_t value_seq = 0;
    std::uint64_t place_seq = 0;
    std::uint64_t point_seq = 0;
    std::uint64_t tag_seq = 0;
    std::uint64_t entity_seq = 0;
};

bool FactExtractorVisitor::VisitFunctionDecl(FunctionDecl *fd) {
    if (summary &&
        !context.getSourceManager().isInMainFile(fd->getLocation())) {
        return true;
    }
    if (fd->isImplicit()) {
        handleFunction(fd);
        return true;
    }
    if (clang::dyn_cast<FunctionDecl>(fd->getDeclContext()) != nullptr) {
        fail(declPoint(fd, "nested-fn"), "nested function");
        return true;
    }
    if (!isUserCode(fd)) {
        handleFunction(fd);
        return true;
    }
    handleFunction(fd);
    if (fd->doesThisDeclarationHaveABody() &&
        (provenance(fd) == "summary" || isTrusted(fd))) {
        return false;
    }
    return true;
}

bool FactExtractorVisitor::VisitVarDecl(VarDecl *vd) {
    if (summary &&
        !context.getSourceManager().isInMainFile(vd->getLocation())) {
        return true;
    }
    if (vd->isImplicit()) {
        return true;
    }
    if (!isUserCode(vd) && !clang::isa<clang::ParmVarDecl>(vd)) {
        return true;
    }
    if (contextSwitchType(vd->getType()) && isUserCode(vd)) {
        fail(declPoint(vd, "context-switch-decl"),
             "context switch object '" + vd->getNameAsString() + "'");
    }
    const bool seen =
        var_places.find(vd->getCanonicalDecl()) != var_places.end();
    const Sym place = placeForVar(vd);
    if (hasStaticStorage(vd)) {
        recordGlobal(vd, place);
    }
    if (seen && !clang::isa<clang::ParmVarDecl>(vd) &&
        (hasStaticStorage(vd) || vd->hasExternalStorage())) {
        const Sym point = declPoint(vd, "decl");
        emitTypeEntity(place, vd->getType(), point,
                       std::string(interner.lookup(place)),
                       vd->getTypeSourceInfo());
        declForm(place, vd);
        const FunctionDecl *owner =
            clang::dyn_cast<FunctionDecl>(vd->getDeclContext());
        collectAnnotations(vd, place, owner, point);
    }
    return true;
}

bool FactExtractorVisitor::VisitRecordDecl(RecordDecl *rd) {
    if (rd->isImplicit()) {
        return true;
    }
    const Sym type = typeSym(context.getRecordType(rd));
    if (rd->isThisDeclarationADefinition() && isUserCode(rd)) {
        std::string name = rd->getNameAsString();
        if (name.empty()) {
            name = rd->isUnion() ? "<anonymous union>" : "<anonymous struct>";
        }
        const Sym point = declPoint(rd, "tag");
        facts.type_decl.push_back({type, point, interner.intern(name)});
        if (rd->isCompleteDefinition() && !rd->getNameAsString().empty() &&
            rd->getDeclContext()->isTranslationUnit()) {
            const Sym tag = interner.intern(
                std::string(rd->isUnion() ? "tag-name:union:"
                                          : "tag-name:struct:") +
                rd->getNameAsString());
            facts.tag_name.push_back({tag, interner.intern(name)});
            facts.tag_fingerprint.push_back(
                {tag, interner.intern(tagLayout(rd)), point});
        }
    }
    return true;
}

bool FactExtractorVisitor::VisitEnumDecl(clang::EnumDecl *ed) {
    if (ed->isImplicit()) {
        return true;
    }
    typeSym(context.getEnumType(ed));
    if (ed->isCompleteDefinition() && isUserCode(ed) &&
        !ed->getNameAsString().empty() &&
        ed->getDeclContext()->isTranslationUnit()) {
        const Sym tag =
            interner.intern("tag-name:enum:" + ed->getNameAsString());
        facts.tag_name.push_back({tag, interner.intern(ed->getNameAsString())});
        facts.tag_fingerprint.push_back(
            {tag, interner.intern(tagLayout(ed)), declPoint(ed, "tag")});
    }
    return true;
}

bool FactExtractorVisitor::VisitTypedefDecl(TypedefDecl *td) {
    if (td->isImplicit() || !isUserCode(td)) {
        return true;
    }
    const std::string name = td->getNameAsString();
    const Sym alias =
        interner.freshen("typedef:tu" + std::to_string(tu_id) + ":" + name +
                         ":" + std::to_string(++entity_seq));
    interner.set_display(alias, name);
    const Sym point = declPoint(td, "typedef");
    facts.decl_provenance.push_back({alias, interner.intern(provenance(td))});
    facts.decl_written_type.push_back(
        {alias, typeSym(td->getUnderlyingType())});
    facts.typedef_type.push_back({alias, typeSym(td->getUnderlyingType())});
    emitTypeEntity(alias, td->getUnderlyingType(), point, name,
                   td->getTypeSourceInfo());
    collectAnnotations(td, alias, nullptr, point);
    return true;
}

bool FactExtractorVisitor::VisitFieldDecl(clang::FieldDecl *fd) {
    if (fd->isImplicit()) {
        return true;
    }
    emitFieldEntity(fd);
    return true;
}

bool FactExtractorVisitor::VisitDecl(clang::Decl *decl) {
    if (decl->isImplicit() || !isUserCode(decl)) {
        return true;
    }
    switch (decl->getKind()) {
    case clang::Decl::TranslationUnit:
    case clang::Decl::Function:
    case clang::Decl::Var:
    case clang::Decl::ParmVar:
    case clang::Decl::Field:
    case clang::Decl::Record:
    case clang::Decl::Enum:
    case clang::Decl::EnumConstant:
    case clang::Decl::Typedef:
    case clang::Decl::StaticAssert:
    case clang::Decl::IndirectField:
    case clang::Decl::Empty:
    case clang::Decl::ImplicitParam:
        break;
    default:
        fail(declPoint(decl, "decl"),
             std::string("unsupported declaration ") + decl->getDeclKindName());
        break;
    }
    return true;
}

Sym FactExtractorVisitor::functionSym(const FunctionDecl *fd) {
    const FunctionDecl *canon = fd->getCanonicalDecl();
    if (const auto found = canonical_syms.find(canon);
        found != canonical_syms.end()) {
        return found->second;
    }
    const std::string name = canon->getNameAsString();
    Sym sym = -1;
    if (canon->getFormalLinkage() == clang::Linkage::External) {
        sym = interner.intern("fn:" + name);
    } else {
        sym = interner.freshen("fn:tu" + std::to_string(tu_id) + ":" + name +
                               ":" + std::to_string(++entity_seq));
    }
    interner.set_display(sym, name);
    canonical_syms[canon] = sym;
    canonical_syms[fd] = sym;
    return sym;
}

Sym FactExtractorVisitor::returnEntity(Sym fn, bool external) {
    if (const auto found = return_entities.find(fn);
        found != return_entities.end()) {
        return found->second;
    }
    const Sym entity =
        external ? interner.intern("return:" + std::to_string(fn))
                 : interner.freshen("return:" + std::to_string(fn));
    return_entities[fn] = entity;
    return entity;
}

static std::string linkageName(clang::Linkage linkage) {
    switch (linkage) {
    case clang::Linkage::External:
        return "external";
    case clang::Linkage::Internal:
        return "internal";
    case clang::Linkage::None:
        return "none";
    default:
        return "other";
    }
}

static std::string functionForm(const FunctionDecl *fd) {
    if (fd->isImplicit()) {
        return "implicit";
    }
    if (!fd->doesThisDeclarationHaveABody()) {
        return "declaration";
    }
    if (fd->getType()->getAs<clang::FunctionNoProtoType>() != nullptr) {
        return "knr_definition";
    }
    if (fd->isInlineSpecified()) {
        return fd->getStorageClass() == clang::SC_Extern
                   ? "extern_inline_definition"
                   : "inline_definition";
    }
    return "definition";
}

void FactExtractorVisitor::handleFunction(const FunctionDecl *fd) {
    const Sym fn = functionSym(fd);
    const Sym point = declPoint(fd, "fn-decl");
    const std::string provenance_name = provenance(fd);
    facts.decl_provenance.push_back({fn, interner.intern(provenance_name)});
    facts.decl_name.push_back({fn, interner.intern(fd->getNameAsString())});
    facts.fn_linkage.push_back(
        {fn, interner.intern(linkageName(fd->getFormalLinkage()))});
    facts.fn_decl.push_back({fn, point, interner.intern(functionForm(fd))});
    facts.decl_point.push_back({fn, point});
    if (provenance_name == "summary") {
        const std::string file =
            context.getSourceManager().getFilename(fd->getLocation()).str();
        facts.fn_summary.push_back({fn, point, interner.intern(file)});
        facts.fn_summary_layer.push_back(
            {fn, interner.intern(summary_layer)});
    }
    if (fd->isNoReturn()) {
        facts.fn_noreturn.push_back({fn});
    }
    if (fd->isMain()) {
        facts.fn_main.push_back({fn});
    }
    if (fd->isVariadic()) {
        facts.fn_variadic.push_back({fn});
    }
    if (fd->isInlineSpecified()) {
        facts.fn_inline.push_back({fn});
    }
    collectAnnotations(fd, fn, fd, point);

    clang::QualType return_type = fd->getReturnType();
    if (const clang::TypeSourceInfo *info = fd->getTypeSourceInfo()) {
        const auto fn_loc =
            info->getTypeLoc().getAs<clang::FunctionTypeLoc>();
        if (!fn_loc.isNull() && !fn_loc.getReturnLoc().isNull()) {
            return_type = fn_loc.getReturnLoc().getType();
        }
    }
    const Sym ret =
        returnEntity(fn, fd->getFormalLinkage() ==
                            clang::Linkage::External);
    facts.fn_return_entity.push_back({fn, ret});
    facts.fn_return_type.push_back({fn, typeSym(return_type)});
    facts.decl_written_type.push_back({ret, typeSym(return_type)});
    facts.decl_adjusted_type.push_back({ret, typeSym(return_type)});
    emitTypeEntity(ret, return_type, point, "return", fd->getTypeSourceInfo());
    emitSlotRegions(ret, return_type);

    for (unsigned i = 0; i < fd->getNumParams(); ++i) {
        const clang::ParmVarDecl *param = fd->getParamDecl(i);
        const Sym place = placeForVar(param);
        const Sym index = interner.intern("arg:" + std::to_string(i));
        facts.fn_param.push_back({fn, index, place});
        facts.fn_has_param.push_back({fn, index});
        facts.param_idx.push_back({fn, index, place});
        const Sym param_point = declPoint(param, "param-decl");
        std::string param_name = param->getNameAsString();
        if (param_name.empty()) {
            param_name = "<unnamed parameter " + std::to_string(i) + ">";
        }
        clang::TypeSourceInfo *param_info = param->getTypeSourceInfo();
        if (param->isImplicit()) {
            param_info = nullptr;
            if (const auto *alias = fd->getType()->getAs<clang::TypedefType>()) {
                if (const clang::TypeSourceInfo *alias_info =
                        alias->getDecl()->getTypeSourceInfo()) {
                    const auto proto = alias_info->getTypeLoc()
                                           .getAs<clang::FunctionProtoTypeLoc>();
                    if (!proto.isNull() && i < proto.getNumParams()) {
                        if (const clang::ParmVarDecl *source =
                                proto.getParam(i)) {
                            registerTypeAnnotations(
                                source->getTypeSourceInfo());
                        }
                    }
                }
            }
        }
        emitTypeEntity(place, param->getType(), param_point, param_name,
                       param_info);
        collectAnnotations(param, place, fd, param_point);
        if (param->isKNRPromoted()) {
            facts.knr_promoted.push_back({place, fn});
        }
    }

    if (!fd->doesThisDeclarationHaveABody()) {
        return;
    }
    if (provenance_name == "summary") {
        fail(point, "summary file declares a function body");
        return;
    }
    facts.fn_defined.push_back({fn});
    if (provenance_name == "system") {
        const Sym unchecked = declPoint(fd, "unchecked-def");
        facts.fn_unchecked.push_back({fn, unchecked});
        return;
    }
    if (isTrusted(fd)) {
        const Sym unchecked = declPoint(fd, "unchecked-def");
        facts.fn_unchecked.push_back({fn, unchecked});
        return;
    }
    extractFunction(fd, fn);
}

std::string FactExtractorVisitor::provenance(const clang::Decl *decl) const {
    if (decl->isImplicit()) {
        return "system";
    }
    const clang::SourceLocation loc = decl->getLocation();
    if (loc.isInvalid()) {
        return "user";
    }
    const clang::SourceManager &sm = context.getSourceManager();
    if (sm.isInMainFile(loc)) {
        return summary ? "summary" : "user";
    }
    if (!sm.isInSystemHeader(loc)) {
        return "user";
    }
    if (isTrustedHeader(decl)) {
        return "trusted";
    }
    return "system";
}

bool FactExtractorVisitor::isTrustedHeader(const clang::Decl *decl) const {
#ifdef BCHK_INCLUDE_HEADER
    const clang::SourceManager &sm = context.getSourceManager();
    const std::string file = sm.getFilename(decl->getLocation()).str();
    return file == BCHK_INCLUDE_HEADER;
#else
    (void)decl;
    return false;
#endif
}

bool FactExtractorVisitor::isUserCode(const clang::Decl *decl) const {
    return provenance(decl) != "system";
}

bool FactExtractorVisitor::isTrusted(const FunctionDecl *fd) const {
    for (const clang::Attr *attr : fd->attrs()) {
        const auto *annotation = clang::dyn_cast<clang::AnnotateAttr>(attr);
        if (annotation != nullptr &&
            annotation->getAnnotation() == "bc_trust") {
            return true;
        }
    }
    return false;
}

Sym FactExtractorVisitor::declPoint(const clang::Decl *decl,
                                    std::string_view label) {
    const Sym point = interner.freshen("point:" + std::string(label) + ":" +
                                       std::to_string(++point_seq));
    facts.point.push_back({point});
    facts.point_phase.push_back({point, interner.intern("mid")});
    recordLoc(point, decl);
    return point;
}

void FactExtractorVisitor::declForm(Sym entity, const VarDecl *vd) {
    std::string form = "local";
    if (clang::isa<clang::ParmVarDecl>(vd)) {
        form = "parameter";
    } else if (vd->isStaticLocal()) {
        form = "static_local";
    } else if (hasStaticStorage(vd) || vd->hasExternalStorage()) {
        switch (vd->isThisDeclarationADefinition()) {
        case VarDecl::DeclarationOnly:
            form = "declaration";
            break;
        case VarDecl::TentativeDefinition:
            form = "tentative";
            break;
        case VarDecl::Definition:
            form = "definition";
            break;
        }
    }
    facts.decl_form.push_back({entity, interner.intern(form)});
}

static std::string storageName(const VarDecl *vd) {
    if (vd->getTLSKind() != VarDecl::TLS_None) {
        return "thread";
    }
    if (hasStaticStorage(vd)) {
        return "static";
    }
    return "automatic";
}

void FactExtractorVisitor::recordGlobal(const VarDecl *vd, Sym place) {
    const VarDecl *canon = vd->getCanonicalDecl();
    Sym entry = -1;
    if (const auto found = global_entries.find(canon);
        found != global_entries.end()) {
        entry = found->second;
    } else {
        entry = declPoint(vd, "global-entry");
        global_entries[canon] = entry;
        facts.global_var.push_back({place});
        facts.global_entry.push_back({place, entry});
    }

    const GlobalInfo info{place, vd->getType(), vd};
    const std::string name = vd->getNameAsString();
    if (vd->isStaticLocal()) {
        if (const auto *owner =
                clang::dyn_cast<FunctionDecl>(vd->getDeclContext())) {
            static_names[functionSym(owner)][name] = info;
        }
    } else if (vd->isFileVarDecl()) {
        global_names[name] = info;
    } else if (vd->hasExternalStorage()) {
        global_names[name] = info;
    }

    GlobalPending &pending = global_pending[canon];
    pending.place = place;
    pending.entry = entry;
    switch (vd->isThisDeclarationADefinition()) {
    case VarDecl::Definition:
        pending.definition = vd;
        break;
    case VarDecl::TentativeDefinition:
        if (pending.tentative == nullptr) {
            pending.tentative = vd;
        }
        break;
    case VarDecl::DeclarationOnly:
        break;
    }
}

Sym FactExtractorVisitor::placeForVar(const VarDecl *vd) {
    const VarDecl *canon = vd->getCanonicalDecl();
    if (const auto found = var_places.find(canon); found != var_places.end()) {
        var_places[vd] = found->second;
        return found->second;
    }
    if (const auto found = var_places.find(vd); found != var_places.end()) {
        return found->second;
    }

    const std::string name = vd->getNameAsString();
    std::string display = name;
    if (display.empty()) {
        if (const auto *param = clang::dyn_cast<clang::ParmVarDecl>(vd)) {
            display = "<unnamed parameter " +
                      std::to_string(param->getFunctionScopeIndex()) + ">";
        } else {
            display = "<unnamed object>";
        }
    }
    Sym place = -1;
    if (const auto *param = clang::dyn_cast<clang::ParmVarDecl>(vd)) {
        const auto *owner =
            clang::dyn_cast<FunctionDecl>(param->getDeclContext());
        const Sym fn = owner != nullptr ? functionSym(owner) : current_fn_sym;
        if (owner != nullptr &&
            owner->getFormalLinkage() == clang::Linkage::External) {
            place = interner.intern("param:" + std::to_string(fn) + ":" +
                                    std::to_string(param->getFunctionScopeIndex()));
        } else {
            place =
                interner.freshen("param:" + std::to_string(fn) + ":" +
                                 std::to_string(param->getFunctionScopeIndex()));
        }
    } else if (vd->hasExternalStorage() && vd->isLocalVarDecl()) {
        if (const auto found = global_names.find(name);
            found != global_names.end()) {
            place = found->second.place;
        }
    }
    if (place < 0) {
        if (vd->hasGlobalStorage() &&
            vd->getFormalLinkage() == clang::Linkage::External &&
            vd->isFileVarDecl()) {
            place = interner.intern("var:" + name);
        } else {
            place = interner.freshen("var:tu" + std::to_string(tu_id) + ":" +
                                     name + ":" + std::to_string(++place_seq));
        }
    }
    interner.set_display(place, display);
    var_places[canon] = place;
    var_places[vd] = place;
    if (!emitted_vars.insert(canon).second) {
        return place;
    }

    facts.place_type.push_back({place, typeSym(vd->getType())});
    place_types[place] = vd->getType();
    emitSlotRegions(place, vd->getType());
    facts.place_name.push_back({place, interner.intern(display)});
    facts.place_storage.push_back({place, interner.intern(storageName(vd))});
    const Sym point = declPoint(vd, "decl");
    facts.decl_written_type.push_back({place, typeSym(writtenType(vd))});
    clang::QualType adjusted_type = vd->getType();
    if (const auto *param = clang::dyn_cast<clang::ParmVarDecl>(vd);
        param != nullptr && param->isKNRPromoted()) {
        if (const auto *owner =
                clang::dyn_cast<clang::FunctionDecl>(param->getDeclContext())) {
            if (const auto *proto =
                    owner->getType()->getAs<clang::FunctionProtoType>()) {
                adjusted_type =
                    proto->getParamType(param->getFunctionScopeIndex());
            }
        }
    }
    facts.decl_adjusted_type.push_back({place, typeSym(adjusted_type)});
    std::string place_provenance = provenance(vd);
    if (const auto *param = clang::dyn_cast<clang::ParmVarDecl>(vd);
        param != nullptr && param->isImplicit()) {
        if (const auto *owner =
                clang::dyn_cast<FunctionDecl>(param->getDeclContext())) {
            place_provenance = provenance(owner);
        }
    }
    facts.decl_provenance.push_back(
        {place, interner.intern(place_provenance)});
    declForm(place, vd);
    if (!clang::isa<clang::ParmVarDecl>(vd)) {
        emitTypeEntity(place, vd->getType(), point, name,
                       vd->getTypeSourceInfo());
    }
    const FunctionDecl *owner_fn =
        clang::dyn_cast<FunctionDecl>(vd->getDeclContext());
    if (!clang::isa<clang::ParmVarDecl>(vd)) {
        collectAnnotations(vd, place, owner_fn, point);
    }

    if (hasStaticStorage(vd)) {
        recordGlobal(vd, place);
    } else if (!clang::isa<clang::ParmVarDecl>(vd)) {
        if (const auto *owner =
                clang::dyn_cast<FunctionDecl>(vd->getDeclContext())) {
            facts.local_var.push_back({functionSym(owner), place});
        }
    }
    return place;
}

namespace {

Sym argIndexSym(Interner &interner, std::size_t index) {
    return interner.intern("arg:" + std::to_string(index));
}

std::string qualifierSuffix(clang::QualType qt) {
    std::string suffix;
    if (qt.isConstQualified()) {
        suffix += " const";
    }
    if (qt.isVolatileQualified()) {
        suffix += " volatile";
    }
    if (qt.isRestrictQualified()) {
        suffix += " restrict";
    }
    return suffix;
}

std::string arraySizeKey(const clang::ArrayType *array) {
    if (const auto *fixed = clang::dyn_cast<clang::ConstantArrayType>(array)) {
        return "size:" + apIntToString(fixed->getSize());
    }
    if (clang::isa<clang::IncompleteArrayType>(array)) {
        return "incomplete";
    }
    if (clang::isa<clang::VariableArrayType>(array)) {
        return "vla";
    }
    return "unsupported";
}

} // namespace

Sym FactExtractorVisitor::tagSym(const RecordDecl *rd) {
    return tagSym(static_cast<const clang::TagDecl *>(rd));
}

Sym FactExtractorVisitor::tagSym(const clang::TagDecl *td) {
    const clang::TagDecl *canon = td->getCanonicalDecl();
    if (const auto found = tag_syms.find(canon); found != tag_syms.end()) {
        return found->second;
    }
    const std::string name = td->getNameAsString();
    const Sym sym = interner.freshen(
        "tag:tu" + std::to_string(tu_id) + ":" + td->getKindName().str() + ":" +
        (name.empty() ? "anonymous" : name) + ":" + std::to_string(++tag_seq));
    interner.set_display(sym,
                         (td->getKindName().str() + " " +
                          (name.empty() ? std::string("(anonymous)") : name)));
    tag_syms[canon] = sym;
    tag_syms[td] = sym;
    return sym;
}

Sym FactExtractorVisitor::fieldSym(const clang::FieldDecl *fd) {
    if (const auto found = field_syms.find(fd); found != field_syms.end()) {
        return found->second;
    }
    const std::string name = fd->getNameAsString();
    std::string owner;
    if (const clang::RecordDecl *parent = fd->getParent()) {
        const std::string tag = parent->getNameAsString();
        if (!tag.empty()) {
            owner =
                std::string(parent->isUnion() ? "union:" : "struct:") + tag;
        } else {
            owner = "anon:" + typeFingerprint(context.getRecordType(parent));
        }
    }
    const Sym sym = interner.intern(
        "field:" + owner + ":" + (name.empty() ? "<anonymous>" : name) + ":" +
        std::to_string(fd->getFieldIndex()));
    interner.set_display(sym, name.empty() ? "<anonymous field>" : name);
    field_syms[fd] = sym;
    facts.field_name.push_back({sym, interner.intern(name)});
    facts.field_index.push_back(
        {sym, interner.intern(std::to_string(fd->getFieldIndex()))});
    facts.field_offset.push_back(
        {sym, interner.intern(std::to_string(context.getFieldOffset(fd)))});
    if (fd->isBitField()) {
        facts.field_bitwidth.push_back(
            {sym,
             interner.intern(std::to_string(fd->getBitWidthValue(context)))});
    }
    return sym;
}

void FactExtractorVisitor::emitFieldEntity(const clang::FieldDecl *fd) {
    const Sym sym = fieldSym(fd);
    if (!emitted_fields.insert(sym).second) {
        return;
    }
    const Sym point = declPoint(fd, "field");
    const std::string name = fd->getNameAsString();
    const std::string display =
        name.empty() ? std::string("<anonymous field>") : name;
    facts.decl_written_type.push_back({sym, typeSym(fd->getType())});
    facts.decl_adjusted_type.push_back({sym, typeSym(fd->getType())});
    facts.decl_form.push_back({sym, interner.intern("field")});
    facts.decl_provenance.push_back({sym, interner.intern(provenance(fd))});
    emitTypeEntity(sym, fd->getType(), point, display, fd->getTypeSourceInfo());
    collectAnnotations(fd, sym, nullptr, point);
}

Sym FactExtractorVisitor::typeSym(clang::QualType qt) {
    if (qt.isNull()) {
        return interner.intern("type:null");
    }
    if (qt->isVariablyModifiedType() && vlaTypeUnsafe(qt)) {
        if (reported_vla.insert(qt.getTypePtr()).second) {
            fail(-1, "side effect or pointer read in variably modified type");
        }
    }
    if (current_fn_sym >= 0) {
        if (const auto *type_of_expr = qt->getAs<clang::TypeOfExprType>()) {
            const clang::Expr *operand = type_of_expr->getUnderlyingExpr();
            if (operand != nullptr &&
                operand->getType()->isVariablyModifiedType()) {
                valueOfExpr(operand);
            }
        }
    }
    if (const auto *automatic = qt->getAs<clang::AutoType>()) {
        const clang::QualType deduced = automatic->getDeducedType();
        if (!deduced.isNull()) {
            return typeSym(deduced);
        }
    }
    const clang::QualType canonical = qt.getCanonicalType();
    if (canonical.isNull()) {
        return interner.intern("type:null");
    }
    if (const auto *record = canonical->getAs<clang::RecordType>()) {
        const Sym type = tagSym(record->getDecl());
        const clang::TagDecl *definition = record->getDecl()->getDefinition();
        if (definition != nullptr) {
            if (emitted_definitions.insert(definition).second) {
                emitTypeBody(canonical, type);
            }
        } else if (emitted_types.insert(type).second) {
            emitTypeBody(canonical, type);
        }
        return type;
    }
    if (const auto *enum_type = canonical->getAs<clang::EnumType>()) {
        const Sym type = tagSym(enum_type->getDecl());
        const clang::TagDecl *definition =
            enum_type->getDecl()->getDefinition();
        if (definition != nullptr) {
            if (emitted_definitions.insert(definition).second) {
                emitTypeBody(canonical, type);
            }
        } else if (emitted_types.insert(type).second) {
            emitTypeBody(canonical, type);
        }
        return type;
    }

    std::string key;
    if (const auto *pointer = canonical->getAs<clang::PointerType>()) {
        key = "ptr:" + std::to_string(typeSym(pointer->getPointeeType()));
    } else if (const auto *array =
                   clang::dyn_cast<clang::ArrayType>(canonical.getTypePtr())) {
        key = "arr:" + std::to_string(typeSym(array->getElementType())) + ":" +
              arraySizeKey(array);
    } else if (canonical->isFunctionType()) {
        const auto *function =
            clang::dyn_cast<clang::FunctionType>(canonical.getTypePtr());
        key = "fn:" + std::to_string(typeSym(function->getReturnType()));
        if (const auto *proto = canonical->getAs<clang::FunctionProtoType>()) {
            for (unsigned i = 0; i < proto->getNumParams(); ++i) {
                key += ":" + std::to_string(typeSym(proto->getParamType(i)));
            }
            if (proto->isVariadic()) {
                key += ":...";
            }
        } else {
            key += ":noproto";
        }
    } else if (const auto *atomic = canonical->getAs<clang::AtomicType>()) {
        key = "atomic:" + std::to_string(typeSym(atomic->getValueType()));
    } else if (const auto *complex = canonical->getAs<clang::ComplexType>()) {
        key = "complex:" + std::to_string(typeSym(complex->getElementType()));
    } else if (const auto *bitint = canonical->getAs<clang::BitIntType>()) {
        key = "bitint:" + std::to_string(bitint->getNumBits()) +
              (bitint->isSigned() ? ":signed" : ":unsigned");
    } else if (canonical->isNullPtrType()) {
        key = "nullptr";
    } else if (canonical->isVoidType()) {
        key = "void";
    } else if (canonical->isBooleanType()) {
        key = "boolean";
    } else if (canonical->isIntegerType()) {
        key = "integer:" + canonical.getUnqualifiedType().getAsString();
    } else if (canonical->isFloatingType()) {
        key = "floating:" + canonical.getUnqualifiedType().getAsString();
    } else {
        key = "unsupported:" + canonical.getAsString();
    }
    key += qualifierSuffix(canonical);

    if (const auto found = type_syms.find(key); found != type_syms.end()) {
        return found->second;
    }
    const Sym type = interner.freshen("type:" + key);
    interner.set_display(type, qt.getAsString());
    type_syms[key] = type;
    if (emitted_types.insert(type).second) {
        emitTypeBody(canonical, type);
        if (const auto *pointer = canonical->getAs<clang::PointerType>()) {
            facts.type_pointee_unqual.push_back(
                {type, typeSym(pointer->getPointeeType().getUnqualifiedType())});
        }
    }
    return type;
}

void FactExtractorVisitor::emitTypeBody(clang::QualType qt, Sym type) {
    const clang::Type *t = qt.getTypePtr();
    if (t == nullptr) {
        facts.type_kind.push_back({type, interner.intern("unsupported")});
        return;
    }
    if (qt.isConstQualified()) {
        facts.type_qual.push_back({type, interner.intern("const")});
    }
    if (qt.isVolatileQualified()) {
        facts.type_qual.push_back({type, interner.intern("volatile")});
    }
    if (qt.isRestrictQualified()) {
        facts.type_qual.push_back({type, interner.intern("restrict")});
    }
    if (qt.hasQualifiers()) {
        facts.type_unqual.push_back(
            {type, typeSym(qt.getUnqualifiedType())});
    }

    if (const auto *pointer = qt->getAs<clang::PointerType>()) {
        facts.type_kind.push_back({type, interner.intern("pointer")});
        facts.type_pointee.push_back(
            {type, typeSym(pointer->getPointeeType())});
    } else if (const auto *array =
                   clang::dyn_cast<clang::ArrayType>(qt.getTypePtr())) {
        facts.type_kind.push_back({type, interner.intern("array")});
        facts.type_element.push_back({type, typeSym(array->getElementType())});
        std::string size = "*";
        std::string kind = arraySizeKey(array);
        if (const auto *fixed =
                clang::dyn_cast<clang::ConstantArrayType>(array)) {
            size = apIntToString(fixed->getSize());
            kind = "fixed";
        } else if (clang::isa<clang::IncompleteArrayType>(array)) {
            size = "[]";
            kind = "incomplete";
        } else if (clang::isa<clang::VariableArrayType>(array)) {
            size = "*";
            kind = "vla";
        }
        facts.type_array_size.push_back(
            {type, interner.intern(size), interner.intern(kind)});
    } else if (qt->isFunctionType()) {
        facts.type_kind.push_back({type, interner.intern("function")});
        const auto *function =
            clang::dyn_cast<clang::FunctionType>(qt.getTypePtr());
        facts.type_fn_result.push_back(
            {type, typeSym(function->getReturnType())});
        if (const auto *proto = qt->getAs<clang::FunctionProtoType>()) {
            for (unsigned i = 0; i < proto->getNumParams(); ++i) {
                facts.type_fn_param.push_back(
                    {type, argIndexSym(interner, i),
                     typeSym(proto->getParamType(i))});
            }
            if (proto->isVariadic()) {
                facts.type_fn_variadic.push_back({type});
            }
        }
    } else if (const auto *record = qt->getAs<clang::RecordType>()) {
        const clang::RecordDecl *decl = record->getDecl();
        facts.type_kind.push_back(
            {type, interner.intern(decl->isUnion() ? "union" : "record")});
        const bool complete = !qt->isIncompleteType();
        facts.type_complete.push_back(
            {type, interner.intern(complete ? "true" : "false")});
        if (const clang::RecordDecl *definition = decl->getDefinition()) {
            for (const clang::FieldDecl *field : definition->fields()) {
                facts.type_field.push_back(
                    {type, fieldSym(field), typeSym(field->getType())});
            }
        }
    } else if (const auto *enum_type = qt->getAs<clang::EnumType>()) {
        facts.type_kind.push_back({type, interner.intern("enum")});
        const bool complete = !qt->isIncompleteType();
        facts.type_complete.push_back(
            {type, interner.intern(complete ? "true" : "false")});
        const clang::EnumDecl *decl = enum_type->getDecl();
        for (const clang::EnumConstantDecl *constant : decl->enumerators()) {
            facts.enum_constant.push_back(
                {type, interner.intern(constant->getNameAsString()),
                 interner.intern(apIntToString(constant->getInitVal()))});
        }
    } else if (const auto *atomic = qt->getAs<clang::AtomicType>()) {
        facts.type_kind.push_back({type, interner.intern("atomic")});
        facts.type_element.push_back({type, typeSym(atomic->getValueType())});
    } else if (const auto *complex = qt->getAs<clang::ComplexType>()) {
        facts.type_kind.push_back({type, interner.intern("complex")});
        facts.type_element.push_back(
            {type, typeSym(complex->getElementType())});
    } else if (qt->isBitIntType()) {
        facts.type_kind.push_back({type, interner.intern("bitint")});
    } else if (qt->isNullPtrType()) {
        facts.type_kind.push_back({type, interner.intern("nullptr")});
    } else if (qt->isVoidType()) {
        facts.type_kind.push_back({type, interner.intern("void")});
    } else if (qt->isBooleanType()) {
        facts.type_kind.push_back({type, interner.intern("boolean")});
    } else if (qt->isIntegerType()) {
        facts.type_kind.push_back({type, interner.intern("integer")});
    } else if (qt->isFloatingType()) {
        facts.type_kind.push_back({type, interner.intern("floating")});
    } else {
        facts.type_kind.push_back({type, interner.intern("unsupported")});
        fail(-1, "unsupported type " + qt.getAsString());
        return;
    }

    if (!qt->isFunctionType() && !qt->isVoidType() && !typeIsVla(qt) &&
        !qt->isIncompleteType()) {
        facts.type_size.push_back(
            {type, interner.intern(std::to_string(
                       context.getTypeSizeInChars(qt).getQuantity()))});
        facts.type_align.push_back(
            {type, interner.intern(std::to_string(
                       context.getTypeAlignInChars(qt).getQuantity()))});
    }
}

void FactExtractorVisitor::emitTypeEntity(Sym entity, clang::QualType qt,
                                          Sym point, std::string_view name,
                                          clang::TypeSourceInfo *info) {
    facts.decl_point.push_back({entity, point});
    if (!name.empty()) {
        facts.decl_name.push_back({entity, interner.intern(name)});
    }
    registerTypeAnnotations(info);
    collectRoles(entity, qt, 0);
    facts.decl_fingerprint.push_back(
        {entity, interner.intern(typeFingerprint(qt))});
    if (hasIncompleteArray(qt)) {
        facts.decl_incomplete_array.push_back({entity});
    }
}

namespace {

void appendQualifiers(const clang::QualType &qt, std::string &out) {
    if (qt.isConstQualified()) {
        out += 'c';
    }
    if (qt.isVolatileQualified()) {
        out += 'v';
    }
    if (qt.isRestrictQualified()) {
        out += 'r';
    }
}

} // namespace

std::string FactExtractorVisitor::typeFingerprint(clang::QualType qt) const {
    std::unordered_set<const clang::Decl *> seen;
    return abiKey() + fingerprintType(qt, seen, true);
}

const std::string &FactExtractorVisitor::abiKey() const {
    if (!abi_key.empty()) {
        return abi_key;
    }
    const clang::TargetInfo &target = context.getTargetInfo();
    abi_key = target.getTriple().str();
    abi_key += target.isBigEndian() ? ":be" : ":le";
    abi_key += ":p" +
               std::to_string(target.getPointerWidth(clang::LangAS::Default));
    abi_key += ":c" + std::to_string(target.getCharWidth());
    abi_key += ":s" + std::to_string(target.getShortWidth());
    abi_key += ":i" + std::to_string(target.getIntWidth());
    abi_key += ":l" + std::to_string(target.getLongWidth());
    abi_key += ":x" + std::to_string(target.getLongLongWidth());
    abi_key += context.getLangOpts().CharIsSigned ? ":cs" : ":cu";
    abi_key += "|";
    return abi_key;
}

bool FactExtractorVisitor::hasIncompleteArray(clang::QualType qt) const {
    std::unordered_set<const clang::Type *> seen;
    return hasIncompleteArray(qt, seen, 0);
}

bool FactExtractorVisitor::hasIncompleteArray(
    clang::QualType qt, std::unordered_set<const clang::Type *> &seen,
    unsigned depth) const {
    if (qt.isNull() || depth > 64) {
        return false;
    }
    const clang::Type *type = qt.getCanonicalType().getTypePtrOrNull();
    if (type == nullptr) {
        return false;
    }
    if (clang::isa<clang::IncompleteArrayType>(type)) {
        return true;
    }
    if (type->isPointerType()) {
        return hasIncompleteArray(type->getPointeeType(), seen, depth + 1);
    }
    if (const auto *array = clang::dyn_cast<clang::ArrayType>(type)) {
        return hasIncompleteArray(array->getElementType(), seen, depth + 1);
    }
    if (const auto *record = type->getAs<clang::RecordType>()) {
        if (!seen.insert(type).second) {
            return false;
        }
        const clang::RecordDecl *definition =
            record->getDecl()->getDefinition();
        if (definition != nullptr) {
            for (const clang::FieldDecl *field : definition->fields()) {
                if (hasIncompleteArray(field->getType(), seen, depth + 1)) {
                    return true;
                }
            }
        }
    }
    if (const auto *fn = type->getAs<clang::FunctionProtoType>()) {
        if (hasIncompleteArray(fn->getReturnType(), seen, depth + 1)) {
            return true;
        }
        for (const clang::QualType param : fn->param_types()) {
            if (hasIncompleteArray(param, seen, depth + 1)) {
                return true;
            }
        }
    }
    return false;
}

std::string FactExtractorVisitor::tagLayout(const clang::TagDecl *td) const {
    std::unordered_set<const clang::Decl *> seen;
    if (const auto *record = clang::dyn_cast<clang::RecordDecl>(td)) {
        seen.insert(record->getCanonicalDecl());
        std::string text = record->isUnion() ? "U{" : "R{";
        for (const clang::FieldDecl *field : record->fields()) {
            text += field->getNameAsString() + ":" +
                    fingerprintType(field->getType(), seen, false);
            text += "@" + std::to_string(context.getFieldOffset(field));
            if (field->isBitField()) {
                text +=
                    ":" + std::to_string(field->getBitWidthValue(context));
            }
            text += ";";
        }
        text += "}";
        const clang::QualType record_type = context.getRecordType(record);
        text += "s" + std::to_string(context.getTypeSize(record_type));
        text += "a" + std::to_string(context.getTypeAlign(record_type));
        return abiKey() + text;
    }
    if (const auto *enum_decl = clang::dyn_cast<clang::EnumDecl>(td)) {
        std::string text = "E{";
        for (const clang::EnumConstantDecl *constant :
             enum_decl->enumerators()) {
            text += constant->getNameAsString() + "=" +
                    apIntToString(constant->getInitVal()) + ";";
        }
        text += "}";
        if (!enum_decl->getIntegerType().isNull()) {
            text += ":" +
                    fingerprintType(enum_decl->getIntegerType(), seen, false);
        }
        return abiKey() + text;
    }
    return abiKey();
}

std::string FactExtractorVisitor::fingerprintType(
    clang::QualType qt, std::unordered_set<const clang::Decl *> &seen,
    bool top) const {
    if (qt.isNull()) {
        return "void";
    }
    clang::QualType canonical = qt.getCanonicalType();
    if (top) {
        canonical = canonical.getUnqualifiedType();
    }
    std::string out;
    appendQualifiers(canonical, out);
    const clang::Type *type = canonical.getTypePtrOrNull();
    if (type == nullptr) {
        return out + "?";
    }
    if (type->isPointerType()) {
        return out + "P(" +
               fingerprintType(canonical->getPointeeType(), seen, false) +
               ")";
    }
    if (const auto *array = clang::dyn_cast<clang::ArrayType>(type)) {
        std::string size = "*";
        if (const auto *fixed =
                clang::dyn_cast<clang::ConstantArrayType>(array)) {
            size = std::to_string(fixed->getSize().getZExtValue());
        }
        return out + "A[" + size + "](" +
               fingerprintType(array->getElementType(), seen, false) + ")";
    }
    if (const auto *fn = type->getAs<clang::FunctionProtoType>()) {
        std::string text =
            out + "F(" + fingerprintType(fn->getReturnType(), seen, false) +
            ")(";
        for (const clang::QualType param : fn->param_types()) {
            text += fingerprintType(param, seen, true) + ",";
        }
        if (fn->isVariadic()) {
            text += "...";
        }
        return text + ")";
    }
    if (const auto *record = type->getAs<clang::RecordType>()) {
        const auto *decl = clang::cast<clang::RecordDecl>(
            record->getDecl()->getCanonicalDecl());
        if (!decl->getNameAsString().empty()) {
            return out + (decl->isUnion() ? "U<" : "R<") +
                   decl->getNameAsString() + ">";
        }
        if (!seen.insert(decl).second) {
            return out + (decl->isUnion() ? "U@" : "R@") +
                   decl->getNameAsString();
        }
        std::string text =
            out + (decl->isUnion() ? "U<" : "R<") + decl->getNameAsString() +
            ">{";
        const clang::RecordDecl *definition = decl->getDefinition();
        if (definition != nullptr) {
            for (const clang::FieldDecl *field : definition->fields()) {
                text += field->getNameAsString() + ":" +
                        fingerprintType(field->getType(), seen, false);
                text += "@" + std::to_string(context.getFieldOffset(field));
                if (field->isBitField()) {
                    text += ":" +
                            std::to_string(field->getBitWidthValue(context));
                }
                text += ";";
            }
        }
        text += "}";
        if (decl->isCompleteDefinition()) {
            text += "s" + std::to_string(context.getTypeSize(canonical));
            text += "a" + std::to_string(context.getTypeAlign(canonical));
        }
        seen.erase(decl);
        return text;
    }
    if (const auto *enum_type = type->getAs<clang::EnumType>()) {
        const clang::EnumDecl *decl = enum_type->getDecl()->getCanonicalDecl();
        if (!decl->getNameAsString().empty()) {
            return out + "E<" + decl->getNameAsString() + ">";
        }
        if (!seen.insert(decl).second) {
            return out + "E@";
        }
        std::string text = out + "E<>{";
        for (const clang::EnumConstantDecl *constant : decl->enumerators()) {
            text += constant->getNameAsString() + "=" +
                    apIntToString(constant->getInitVal()) + ";";
        }
        text += "}";
        if (!decl->getIntegerType().isNull()) {
            text += ":" +
                    fingerprintType(decl->getIntegerType(), seen, false);
        }
        seen.erase(decl);
        return text;
    }
    clang::PrintingPolicy policy(context.getLangOpts());
    policy.SuppressScope = true;
    return out + canonical.getAsString(policy);
}

void FactExtractorVisitor::registerTypeAnnotations(
    clang::TypeSourceInfo *info) {
    if (info != nullptr) {
        registerTypeAnnotations(info->getTypeLoc());
    }
}

void FactExtractorVisitor::registerTypeAnnotations(clang::TypeLoc loc) {
    for (unsigned guard = 0; guard < 64 && !loc.isNull(); ++guard) {
        if (const auto attributed = loc.getAs<clang::AttributedTypeLoc>();
            !attributed.isNull()) {
#if LLVM_VERSION_MAJOR >= 16
            if (const auto *annotation =
                    clang::dyn_cast_or_null<clang::AnnotateTypeAttr>(
                        attributed.getAttr())) {
                type_annotations.insert_or_assign(
                    attributed.getTypePtr(), annotation->getAnnotation().str());
            }
#endif
            loc = attributed.getModifiedLoc();
            continue;
        }
        if (const auto alias = loc.getAs<clang::TypedefTypeLoc>();
            !alias.isNull()) {
            registerTypeAnnotations(
                alias.getTypedefNameDecl()->getTypeSourceInfo());
        }
        loc = loc.getNextTypeLoc();
    }
}

void FactExtractorVisitor::collectRoles(Sym entity, clang::QualType qt,
                                        unsigned level) {
    if (qt.isNull()) {
        return;
    }

    std::vector<std::string> roles;
    std::vector<std::string> other;
    clang::QualType current = qt;
    for (unsigned guard = 0; guard < 64 && !current.isNull(); ++guard) {
        if (const auto *attributed = current->getAs<clang::AttributedType>()) {
            if (const auto found = type_annotations.find(attributed);
                found != type_annotations.end()) {
                const std::string &text = found->second;
                const clang::QualType modified = attributed->getModifiedType();
                const bool pointer_target =
                    !modified.isNull() && modified->isPointerType() &&
                    !modified->getPointeeType()->isFunctionType();
                if (const char *role_name = roleFromTag(text);
                    role_name != nullptr && pointer_target) {
                    roles.push_back(role_name);
                } else {
                    other.push_back(text);
                }
            }
            current = attributed->getModifiedType();
            continue;
        }
        if (const auto *alias = current->getAs<clang::TypedefType>()) {
            current = alias->getDecl()->getUnderlyingType();
            continue;
        }
        if (const auto *elaborated = current->getAs<clang::ElaboratedType>()) {
            current = elaborated->getNamedType();
            continue;
        }
        if (const auto *paren = current->getAs<clang::ParenType>()) {
            current = paren->getInnerType();
            continue;
        }
        if (const auto *automatic = current->getAs<clang::AutoType>()) {
            current = automatic->getDeducedType();
            continue;
        }
        if (const auto *type_of = current->getAs<clang::TypeOfType>()) {
            current = type_of->getUnmodifiedType();
            continue;
        }
        if (const auto *type_of_expr =
                current->getAs<clang::TypeOfExprType>()) {
            current = type_of_expr->getUnderlyingExpr()->getType();
            continue;
        }
        break;
    }

    for (const std::string &text : other) {
        facts.entity_annotation.push_back({entity, interner.intern(text)});
    }
    if (current.isNull()) {
        return;
    }
    if (const auto *decayed = current->getAs<clang::DecayedType>()) {
        const Sym index = interner.intern("level:" + std::to_string(level));
        const Sym type = typeSym(current);
        facts.pointer_level.push_back({entity, index, type});
        role_levels[entity][level] = type;
        collectRoles(entity, decayed->getPointeeType(), level + 1);
        return;
    }
    if (const auto *pointer = current->getAs<clang::PointerType>()) {
        if (!pointer->getPointeeType()->isFunctionType()) {
            const Sym index = interner.intern("level:" + std::to_string(level));
            const Sym type = typeSym(current);
            facts.pointer_level.push_back({entity, index, type});
            role_levels[entity][level] = type;
            if (!roles.empty()) {
                for (const std::string &role : roles) {
                    facts.pointer_role.push_back(
                        {entity, index, interner.intern(role)});
                }
            }
            collectRoles(entity, pointer->getPointeeType(), level + 1);
            return;
        }
        collectRoles(entity, pointer->getPointeeType(), level);
        return;
    }
    if (const auto *array =
            clang::dyn_cast<clang::ArrayType>(current.getTypePtr())) {
        collectRoles(entity, array->getElementType(), level);
        return;
    }
    if (const auto *atomic = current->getAs<clang::AtomicType>()) {
        collectRoles(entity, atomic->getValueType(), level);
        return;
    }
}

Sym FactExtractorVisitor::mintPoint(std::string_view label, const Stmt *stmt,
                                    bool start) {
    const Sym point = interner.freshen("point:" + std::string(label) + ":" +
                                       (start ? "start:" : "mid:") +
                                       std::to_string(++point_seq));
    facts.point.push_back({point});
    facts.point_phase.push_back(
        {point, interner.intern(start ? "start" : "mid")});
    if (current_fn_sym >= 0) {
        facts.point_fn.push_back({point, current_fn_sym});
    }
    if (stmt != nullptr) {
        recordLoc(point, stmt->getSourceRange());
    }
    return point;
}

Points FactExtractorVisitor::mintPoints(const Stmt *stmt) {
    if (const auto found = stmt_points.find(stmt); found != stmt_points.end()) {
        return found->second;
    }
    Points points;
    points.start = mintPoint("stmt", stmt, true);
    points.mid = mintPoint("stmt", stmt, false);
    stmt_points[stmt] = points;
    return points;
}

Points FactExtractorVisitor::declaratorPoints(const VarDecl *vd) {
    if (const auto found = declarator_pts.find(vd);
        found != declarator_pts.end()) {
        return found->second;
    }
    Points points;
    points.start = interner.freshen("point:declarator:start:" +
                                    std::to_string(++point_seq));
    points.mid =
        interner.freshen("point:declarator:mid:" + std::to_string(++point_seq));
    facts.point.push_back({points.start});
    facts.point.push_back({points.mid});
    facts.point_phase.push_back({points.start, interner.intern("start")});
    facts.point_phase.push_back({points.mid, interner.intern("mid")});
    if (current_fn_sym >= 0) {
        facts.point_fn.push_back({points.start, current_fn_sym});
        facts.point_fn.push_back({points.mid, current_fn_sym});
    }
    recordLoc(points.start, vd->getSourceRange());
    recordLoc(points.mid, vd->getSourceRange());
    facts.cfg_edge.push_back({points.start, points.mid});
    if (vd->hasInit()) {
        facts.declarator_init_order.push_back({points.start, points.mid});
    }
    declarator_pts[vd] = points;
    return points;
}

const Stmt *FactExtractorVisitor::normalizeScope(const Stmt *stmt) const {
    const Stmt *current = stmt;
    while (current != nullptr) {
        if (clang::isa<clang::CompoundStmt>(current) ||
            clang::isa<clang::IfStmt>(current) ||
            clang::isa<clang::WhileStmt>(current) ||
            clang::isa<clang::DoStmt>(current) ||
            clang::isa<clang::ForStmt>(current) ||
            clang::isa<clang::SwitchStmt>(current)) {
            return current;
        }
        const auto found = parents.find(current);
        if (found == parents.end()) {
            break;
        }
        current = found->second;
    }
    return stmt;
}

bool FactExtractorVisitor::inSecondaryBody(const clang::Stmt *stmt,
                                           const clang::Stmt *scope) const {
    if (stmt == nullptr || scope == nullptr) {
        return false;
    }
    const auto contains = [&](const clang::Stmt *root) {
        for (const clang::Stmt *cur = stmt; cur != nullptr;) {
            if (cur == root) {
                return true;
            }
            const auto found = parents.find(cur);
            if (found == parents.end()) {
                break;
            }
            cur = found->second;
        }
        return false;
    };
    if (const auto *branch = clang::dyn_cast<clang::IfStmt>(scope)) {
        return contains(branch->getThen()) ||
               (branch->getElse() != nullptr &&
                contains(branch->getElse()));
    }
    if (const auto *loop = clang::dyn_cast<clang::WhileStmt>(scope)) {
        return contains(loop->getBody());
    }
    if (const auto *loop = clang::dyn_cast<clang::DoStmt>(scope)) {
        return contains(loop->getBody());
    }
    if (const auto *loop = clang::dyn_cast<clang::ForStmt>(scope)) {
        return contains(loop->getBody());
    }
    if (const auto *selection = clang::dyn_cast<clang::SwitchStmt>(scope)) {
        return contains(selection->getBody());
    }
    return false;
}

Sym FactExtractorVisitor::scopeSym(const Stmt *stmt) {
    const Stmt *scope_stmt = normalizeScope(stmt);
    if (scope_stmt == nullptr) {
        return interner.freshen("scope:anonymous:" +
                                std::to_string(++entity_seq));
    }
    if (const auto found = scope_syms.find(scope_stmt);
        found != scope_syms.end()) {
        return found->second;
    }
    const Sym scope = interner.freshen(std::string("scope:") +
                                       scope_stmt->getStmtClassName() + ":" +
                                       std::to_string(++entity_seq));
    scope_syms[scope_stmt] = scope;
    return scope;
}

void FactExtractorVisitor::recordLoc(Sym point,
                                     const clang::SourceRange range) {
    if (range.isInvalid()) {
        return;
    }
    const clang::SourceManager &sm = context.getSourceManager();
    const clang::PresumedLoc begin = sm.getPresumedLoc(range.getBegin());
    const clang::PresumedLoc end = sm.getPresumedLoc(range.getEnd());
    if (begin.isValid() && end.isValid()) {
        point_loc[point] = {begin.getFilename(), begin.getLine(),
                            begin.getColumn(), end.getLine(), end.getColumn()};
    }
}

void FactExtractorVisitor::recordLoc(Sym point, const clang::Decl *decl) {
    recordLoc(point, decl->getSourceRange());
}

bool FactExtractorVisitor::isSuppressedChild(const Stmt *stmt) const {
    auto inside = [&](const Stmt *result, const Stmt *ancestor) {
        const Stmt *walk = stmt;
        while (walk != ancestor) {
            if (walk == result) {
                return true;
            }
            const auto found = parents.find(walk);
            if (found == parents.end()) {
                break;
            }
            walk = found->second;
        }
        return false;
    };
    const Stmt *current = stmt;
    while (true) {
        const auto found = parents.find(current);
        if (found == parents.end()) {
            return false;
        }
        const Stmt *parent = found->second;
        if (const auto *selection =
                clang::dyn_cast<clang::GenericSelectionExpr>(parent)) {
            return !inside(selection->getResultExpr(), parent);
        }
        if (const auto *choose = clang::dyn_cast<clang::ChooseExpr>(parent)) {
            return !inside(choose->getChosenSubExpr(), parent);
        }
        if (const auto *trait =
                clang::dyn_cast<clang::UnaryExprOrTypeTraitExpr>(parent)) {
            if (trait->getKind() != clang::UETT_SizeOf ||
                trait->isArgumentType()) {
                return true;
            }
            const clang::Expr *argument = trait->getArgumentExpr();
            return argument == nullptr || !typeIsVla(argument->getType());
        }
        current = parent;
    }
}

void FactExtractorVisitor::buildParentMap(const Stmt *stmt) {
    if (stmt == nullptr) {
        return;
    }
    for (const Stmt *child : stmt->children()) {
        if (child != nullptr) {
            parents[child] = stmt;
            buildParentMap(child);
        }
    }
}

bool FactExtractorVisitor::isFullExprRoot(const Stmt *stmt) const {
    if (stmt == nullptr) {
        return false;
    }
    if (clang::isa<clang::ReturnStmt>(stmt)) {
        return true;
    }
    if (!clang::isa<clang::Expr>(stmt)) {
        return false;
    }
    const auto found = parents.find(stmt);
    if (found == parents.end()) {
        return true;
    }
    const Stmt *parent = found->second;
    if (clang::isa<clang::Expr>(parent)) {
        return false;
    }
    if (clang::isa<clang::DeclStmt>(parent) ||
        clang::isa<clang::ReturnStmt>(parent)) {
        return false;
    }
    return clang::isa<clang::CompoundStmt>(parent) ||
           clang::isa<clang::IfStmt>(parent) ||
           clang::isa<clang::WhileStmt>(parent) ||
           clang::isa<clang::DoStmt>(parent) ||
           clang::isa<clang::ForStmt>(parent) ||
           clang::isa<clang::SwitchStmt>(parent) ||
           clang::isa<clang::CaseStmt>(parent) ||
           clang::isa<clang::DefaultStmt>(parent) ||
           clang::isa<clang::LabelStmt>(parent) ||
           clang::isa<clang::AttributedStmt>(parent);
}

void FactExtractorVisitor::emitFullExprEnd(Sym point) {
    facts.full_expr_end.push_back({point});
    for (const Sym temporary : pending_temps) {
        facts.lifetime_end.push_back({temporary, point});
    }
    pending_temps.clear();
}

void FactExtractorVisitor::emitBlockEntry(const Stmt *trigger, Sym point) {
    auto handle_decl = [&](const clang::Decl *decl) {
        const auto *vd = clang::dyn_cast<VarDecl>(decl);
        if (vd == nullptr || clang::isa<clang::ParmVarDecl>(vd)) {
            return;
        }
        if (!isAutomaticStorage(vd)) {
            return;
        }
        const Sym place = placeForVar(vd);
        facts.event_bind.push_back({point, place, constValue("uninitialized")});
    };
    auto handle_stmt = [&](const Stmt *stmt) {
        if (const auto *ds = clang::dyn_cast_or_null<clang::DeclStmt>(stmt)) {
            for (const clang::Decl *decl : ds->decls()) {
                handle_decl(decl);
            }
        }
    };
    if (const auto *compound = clang::dyn_cast_or_null<clang::CompoundStmt>(
            normalizeScope(trigger))) {
        for (const Stmt *stmt : compound->body()) {
            handle_stmt(stmt);
        }
    } else if (const auto *loop = clang::dyn_cast_or_null<clang::ForStmt>(
                   normalizeScope(trigger))) {
        handle_stmt(loop->getInit());
    } else if (const auto *branch = clang::dyn_cast_or_null<clang::IfStmt>(
                   normalizeScope(trigger))) {
        handle_stmt(branch->getInit());
    } else if (const auto *selection =
                   clang::dyn_cast_or_null<clang::SwitchStmt>(
                       normalizeScope(trigger))) {
        handle_stmt(selection->getInit());
    }
}

void FactExtractorVisitor::emitScopeEnd(const Stmt *trigger, Sym point) {
    auto handle_decl = [&](const clang::Decl *decl) {
        const auto *vd = clang::dyn_cast<VarDecl>(decl);
        if (vd == nullptr || clang::isa<clang::ParmVarDecl>(vd)) {
            return;
        }
        if (!isAutomaticStorage(vd)) {
            return;
        }
        facts.lifetime_end.push_back({placeForVar(vd), point});
    };
    auto handle_stmt = [&](const Stmt *stmt) {
        if (const auto *ds = clang::dyn_cast_or_null<clang::DeclStmt>(stmt)) {
            for (const clang::Decl *decl : ds->decls()) {
                handle_decl(decl);
            }
        }
    };
    if (const auto *compound = clang::dyn_cast_or_null<clang::CompoundStmt>(
            normalizeScope(trigger))) {
        for (const Stmt *stmt : compound->body()) {
            handle_stmt(stmt);
        }
    } else if (const auto *loop = clang::dyn_cast_or_null<clang::ForStmt>(
                   normalizeScope(trigger))) {
        handle_stmt(loop->getInit());
    } else if (const auto *branch = clang::dyn_cast_or_null<clang::IfStmt>(
                   normalizeScope(trigger))) {
        handle_stmt(branch->getInit());
    } else if (const auto *selection =
                   clang::dyn_cast_or_null<clang::SwitchStmt>(
                       normalizeScope(trigger))) {
        handle_stmt(selection->getInit());
    }
}

void FactExtractorVisitor::extractFunction(const FunctionDecl *fd, Sym fn) {
    current_fn = fd->getNameAsString();
    current_fn_sym = fn;
    scope_literals.clear();
    scope_end_points.clear();
    compound_blocks.clear();
    temporary_places.clear();
    buildParentMap(fd->getBody());

    const Sym entry = mintPoint("fn-entry", fd->getBody(), false);
    const Sym exit = mintPoint("fn-exit", fd->getBody(), false);
    current_exit = exit;
    facts.fn_entry.push_back({fn, entry});
    facts.fn_exit.push_back({fn, exit});

    for (unsigned i = 0; i < fd->getNumParams(); ++i) {
        const Sym place = placeForVar(fd->getParamDecl(i));
        facts.param_entry.push_back({place, fn, entry});
        facts.param_value.push_back({place, freshValue("param-owner")});
        facts.lifetime_end.push_back({place, exit});
        const clang::QualType param_type = fd->getParamDecl(i)->getType();
        if (param_type->isPointerType()) {
            pointerPlace(place, param_type->getPointeeType());
        }
        materializeFields(place, param_type);
        emitVlaSizeEvents(fd->getParamDecl(i)->getType(), entry);
    }

    emitCfg(fd, entry, exit);
    emitEvalOrder(fd);
    pending_temps.clear();
    current_fn.clear();
    current_fn_sym = -1;
    current_exit = -1;
    cfg_stmts = nullptr;
}

void FactExtractorVisitor::emitCfg(const FunctionDecl *fd, Sym entry,
                                   Sym exit) {
    clang::CFG::BuildOptions options;
    options.AddLifetime = true;
    options.AddScopes = true;
    options.AddLoopExit = true;

    std::unique_ptr<clang::CFG> cfg =
        clang::CFG::buildCFG(fd, fd->getBody(), &context, options);
    if (!cfg) {
        fail(exit, "cfg build failed");
        return;
    }

    std::unordered_set<const Stmt *> &statements = cfg_stmt_set;
    statements.clear();
    for (const clang::CFGBlock *block : *cfg) {
        for (const clang::CFGElement &element : *block) {
            if (const auto stmt = element.getAs<clang::CFGStmt>()) {
                statements.insert(stmt->getStmt());
            }
        }
        if (const Stmt *terminator = block->getTerminatorStmt()) {
            statements.insert(terminator);
        }
    }
    cfg_stmts = &statements;

    std::unordered_map<const clang::CFGBlock *, Sym> head;
    std::unordered_map<const clang::CFGBlock *, Sym> tail;
    head[&cfg->getEntry()] = entry;
    tail[&cfg->getEntry()] = entry;
    head[&cfg->getExit()] = exit;
    tail[&cfg->getExit()] = exit;

    for (const clang::CFGBlock *block : *cfg) {
        if (block == &cfg->getEntry() || block == &cfg->getExit()) {
            continue;
        }
        current_block = block;
        Sym first = -1;
        Sym last = -1;
        auto append = [&](Sym point) {
            if (first < 0) {
                first = point;
            } else if (last >= 0) {
                facts.cfg_edge.push_back({last, point});
            }
            last = point;
        };

        if (const Stmt *label = block->getLabel()) {
            append(mintPoint("label", label, false));
        }

        for (const clang::CFGElement &element : *block) {
            if (const auto stmt = element.getAs<clang::CFGStmt>()) {
                const Points points = mintPoints(stmt->getStmt());
                append(points.start);
                last = points.mid;
                decodeStmt(stmt->getStmt(), points);
                continue;
            }
            if (const auto lifetime = element.getAs<clang::CFGLifetimeEnds>()) {
                const Stmt *trigger = lifetime->getTriggerStmt();
                const Sym point = mintPoint("lifetime-end", trigger, false);
                append(point);
                if (const VarDecl *vd = lifetime->getVarDecl()) {
                    facts.lifetime_end.push_back({placeForVar(vd), point});
                } else if (const auto *literal = clang::dyn_cast_or_null<
                               clang::CompoundLiteralExpr>(trigger)) {
                    facts.lifetime_end.push_back(
                        {compoundPlace(literal), point});
                } else {
                    fail(point, "unidentified lifetime end");
                }
                continue;
            }
            if (const auto begin = element.getAs<clang::CFGScopeBegin>()) {
                const Stmt *trigger = begin->getTriggerStmt();
                const Sym point = mintPoint("scope-begin", trigger, false);
                append(point);
                facts.scope_begin.push_back({point, scopeSym(trigger)});
                emitBlockEntry(trigger, point);
                continue;
            }
            if (const auto end = element.getAs<clang::CFGScopeEnd>()) {
                const Stmt *trigger = end->getTriggerStmt();
                const Sym point = mintPoint("scope-end", trigger, false);
                append(point);
                facts.scope_end.push_back({point, scopeSym(trigger)});
                scope_end_points[scopeSym(trigger)].push_back(point);
                emitScopeEnd(trigger, point);
                continue;
            }
            if (const auto loop = element.getAs<clang::CFGLoopExit>()) {
                const Stmt *trigger = loop->getLoopStmt();
                const Sym point = mintPoint("loop-exit", trigger, false);
                append(point);
                facts.loop_exit.push_back({point, scopeSym(trigger)});
                continue;
            }
            const Sym point = mintPoint("cfg-element", nullptr, false);
            append(point);
            fail(point, "unsupported cfg element");
        }

        const Stmt *terminator = block->getTerminatorStmt();
        if (terminator != nullptr &&
            statements.find(terminator) == statements.end()) {
            const Points points = mintPoints(terminator);
            append(points.start);
            last = points.mid;
            decodeStmt(terminator, points);
        }

        if (first < 0) {
            first = mintPoint("block", nullptr, false);
            last = first;
        }
        head[block] = first;
        tail[block] = last;
    }

    for (const clang::CFGBlock *block : *cfg) {
        Sym null_slot = -1;
        bool null_on_true = false;
        if (block->succ_size() == 2) {
            null_slot =
                nullBranchSlot(block->getTerminatorStmt(), null_on_true);
        }
        unsigned succ_index = 0;
        for (const auto *succ = block->succ_begin(); succ != block->succ_end();
             ++succ, ++succ_index) {
            if (*succ != nullptr) {
                facts.cfg_edge.push_back({tail[block], head[*succ]});
                if (null_slot >= 0 &&
                    ((succ_index == 0) == null_on_true)) {
                    facts.null_edge.push_back(
                        {tail[block], head[*succ], null_slot});
                }
            }
        }
    }

    for (const auto &[scope, literals] : scope_literals) {
        for (const Sym literal : literals) {
            const auto block = compound_blocks.find(literal);
            if (block != compound_blocks.end() && block->second != nullptr) {
                const auto found = tail.find(block->second);
                if (found != tail.end() && found->second >= 0) {
                    facts.lifetime_end.push_back({literal, found->second});
                }
                continue;
            }
            const auto ends = scope_end_points.find(scope);
            if (ends == scope_end_points.end()) {
                if (current_exit >= 0) {
                    facts.lifetime_end.push_back({literal, current_exit});
                }
                continue;
            }
            for (const Sym point : ends->second) {
                facts.lifetime_end.push_back({literal, point});
            }
        }
    }
    current_block = nullptr;
}

Sym FactExtractorVisitor::nullBranchSlot(const Stmt *terminator,
                                         bool &null_on_true) {
    if (terminator == nullptr) {
        return -1;
    }
    const clang::Expr *cond = nullptr;
    if (const auto *stmt = clang::dyn_cast<clang::IfStmt>(terminator)) {
        cond = stmt->getCond();
    } else if (const auto *stmt =
                   clang::dyn_cast<clang::WhileStmt>(terminator)) {
        cond = stmt->getCond();
    } else if (const auto *stmt = clang::dyn_cast<clang::DoStmt>(terminator)) {
        cond = stmt->getCond();
    } else if (const auto *stmt = clang::dyn_cast<clang::ForStmt>(terminator)) {
        cond = stmt->getCond();
    }
    if (cond == nullptr) {
        return -1;
    }
    auto is_null_constant = [this](const clang::Expr *expr) {
        const clang::Expr *e = expr->IgnoreParens();
        if (e->isNullPointerConstant(this->context,
                                     clang::Expr::NPC_ValueDependentIsNull)) {
            return true;
        }
        if (const auto *cast = clang::dyn_cast<clang::CastExpr>(e)) {
            return cast->getCastKind() == clang::CK_NullToPointer;
        }
        return false;
    };
    auto slot_load = [this](const clang::Expr *expr) -> Sym {
        const clang::Expr *stripped = expr->IgnoreParenImpCasts();
        if (!stripped->getType()->isPointerType()) {
            return -1;
        }
        if (!clang::isa<clang::DeclRefExpr>(stripped) &&
            !clang::isa<clang::MemberExpr>(stripped)) {
            return -1;
        }
        return placeOfExpr(stripped);
    };
    const clang::Expr *e = cond->IgnoreParens();
    if (const auto *unary = clang::dyn_cast<clang::UnaryOperator>(e)) {
        if (unary->getOpcode() == clang::UO_LNot) {
            const Sym slot = slot_load(unary->getSubExpr());
            if (slot >= 0) {
                null_on_true = true;
                return slot;
            }
        }
        return -1;
    }
    if (const auto *binary = clang::dyn_cast<clang::BinaryOperator>(e)) {
        if (binary->getOpcode() == clang::BO_EQ ||
            binary->getOpcode() == clang::BO_NE) {
            Sym slot = -1;
            if (is_null_constant(binary->getRHS())) {
                slot = slot_load(binary->getLHS());
            } else if (is_null_constant(binary->getLHS())) {
                slot = slot_load(binary->getRHS());
            }
            if (slot >= 0) {
                null_on_true = binary->getOpcode() == clang::BO_EQ;
                return slot;
            }
        }
        return -1;
    }
    const Sym slot = slot_load(e);
    if (slot >= 0) {
        null_on_true = false;
        return slot;
    }
    return -1;
}

void FactExtractorVisitor::decodeStmt(const Stmt *stmt, const Points &points) {
    if (stmt == nullptr) {
        return;
    }
    if (isSuppressedChild(stmt)) {
        return;
    }
    const bool first = decoded_stmts.insert(stmt).second;
    if (first) {
        if (const auto *decl_stmt = clang::dyn_cast<clang::DeclStmt>(stmt)) {
            Sym previous = points.start;
            for (const clang::Decl *decl : decl_stmt->decls()) {
                if (const auto *vd = clang::dyn_cast<VarDecl>(decl)) {
                    const Points declared = declaratorPoints(vd);
                    facts.cfg_edge.push_back({previous, declared.start});
                    previous = declared.mid;
                    decodeDeclarator(vd, declared);
                    emitFullExprEnd(declared.mid);
                } else if (const auto *rd = clang::dyn_cast<RecordDecl>(decl)) {
                    typeSym(context.getRecordType(rd));
                } else if (const auto *td =
                               clang::dyn_cast<TypedefDecl>(decl)) {
                    VisitTypedefDecl(const_cast<TypedefDecl *>(td));
                }
            }
            facts.cfg_edge.push_back({previous, points.mid});
        } else if (const auto *ret = clang::dyn_cast<clang::ReturnStmt>(stmt)) {
            if (const clang::Expr *value = ret->getRetValue()) {
                facts.cfg_edge.push_back({points.start, points.mid});
                const Sym result = valueOfExpr(value);
                facts.event_return.push_back(
                    {current_fn_sym, points.mid, result});
                const Sym place = placeOfExpr(value);
                if (place >= 0) {
                    facts.event_return_place.push_back(
                        {current_fn_sym, points.mid, place});
                    if (value->getType()->isRecordType()) {
                        materializeFields(place, value->getType());
                    }
                }
            } else {
                facts.cfg_edge.push_back({points.start, points.mid});
            }
        } else if (const auto *expr = clang::dyn_cast<clang::Expr>(stmt)) {
            facts.cfg_edge.push_back({points.start, points.mid});
            valueOfExpr(expr);
            if (discardedStatementValue(expr)) {
                scanDiscardedValue(expr, points.mid);
            }
        } else if (clang::isa<clang::CompoundStmt>(stmt) ||
                   clang::isa<clang::IfStmt>(stmt) ||
                   clang::isa<clang::WhileStmt>(stmt) ||
                   clang::isa<clang::DoStmt>(stmt) ||
                   clang::isa<clang::ForStmt>(stmt) ||
                   clang::isa<clang::SwitchStmt>(stmt) ||
                   clang::isa<clang::BreakStmt>(stmt) ||
                   clang::isa<clang::ContinueStmt>(stmt) ||
                   clang::isa<clang::GotoStmt>(stmt) ||
                   clang::isa<clang::NullStmt>(stmt) ||
                   clang::isa<clang::CaseStmt>(stmt) ||
                   clang::isa<clang::DefaultStmt>(stmt) ||
                   clang::isa<clang::LabelStmt>(stmt) ||
                   clang::isa<clang::AttributedStmt>(stmt)) {
            facts.cfg_edge.push_back({points.start, points.mid});
        } else {
            fail(points.mid, std::string("unsupported statement ") +
                                 stmt->getStmtClassName());
        }
    }
    if (isFullExprRoot(stmt)) {
        emitFullExprEnd(points.mid);
    }
}

void FactExtractorVisitor::decodeDeclarator(const VarDecl *vd, Points points) {
    const Sym place = placeForVar(vd);
    if (!isAutomaticStorage(vd)) {
        return;
    }
    materializeFields(place, vd->getType());
    if (typeIsVla(vd->getType())) {
        emitVlaSizeEvents(vd->getType(), points.start);
    }
    if (!vd->hasInit()) {
        facts.event_bind.push_back(
            {points.mid, place, constValue("uninitialized")});
        return;
    }
    emitInitializer(place, vd->getType(), vd->getInit(), points.mid, false);
}

void FactExtractorVisitor::evaluateLvalue(const clang::Expr *expr) {
    if (expr == nullptr) {
        return;
    }
    const clang::Expr *e = expr->IgnoreParenImpCasts();
    if (const auto *unary = clang::dyn_cast<clang::UnaryOperator>(e)) {
        if (unary->getOpcode() == clang::UO_Deref) {
            valueOfExpr(unary->getSubExpr());
        }
        return;
    }
    if (const auto *member = clang::dyn_cast<clang::MemberExpr>(e)) {
        if (member->isArrow()) {
            valueOfExpr(member->getBase());
        } else {
            evaluateLvalue(member->getBase());
        }
        return;
    }
    if (const auto *subscript = clang::dyn_cast<clang::ArraySubscriptExpr>(e)) {
        valueOfExpr(subscript->getBase());
        valueOfExpr(subscript->getIdx());
        return;
    }
    if (const auto *cast = clang::dyn_cast<clang::CastExpr>(e)) {
        evaluateLvalue(cast->getSubExpr());
        return;
    }
    if (const auto *designated =
            clang::dyn_cast<clang::DesignatedInitExpr>(e)) {
        evaluateLvalue(designated->getInit());
        return;
    }
    if (const auto *opaque = clang::dyn_cast<clang::OpaqueValueExpr>(e)) {
        if (opaque->getSourceExpr() != nullptr) {
            evaluateLvalue(opaque->getSourceExpr());
        }
    }
}

Sym FactExtractorVisitor::pointerPlace(Sym base, clang::QualType pointee) {
    if (base < 0) {
        return -1;
    }
    const std::string key = "deref:" + std::to_string(base);
    if (const auto found = child_places.find(key);
        found != child_places.end()) {
        if (!pointee.isNull()) {
            place_types[found->second] = pointee;
            facts.place_type.push_back({found->second, typeSym(pointee)});
            emitSlotRegions(found->second, pointee);
        }
        return found->second;
    }
    const Sym child =
        interner.intern("place:deref:" + std::to_string(base));
    child_places[key] = child;
    facts.place_deref.push_back({child, base});
    if (pointee.isNull()) {
        const auto found = place_types.find(base);
        if (found != place_types.end() && found->second->isPointerType()) {
            pointee = found->second->getPointeeType();
        }
    }
    if (!pointee.isNull()) {
        place_types[child] = pointee;
        facts.place_type.push_back({child, typeSym(pointee)});
        emitSlotRegions(child, pointee);
    }
    return child;
}

Sym FactExtractorVisitor::fieldPlace(Sym base, const clang::FieldDecl *fd) {
    if (base < 0 || fd == nullptr) {
        return -1;
    }
    const Sym field = fieldSym(fd);
    const std::string key =
        "field:" + std::to_string(base) + ":" + std::to_string(field);
    if (const auto found = child_places.find(key);
        found != child_places.end()) {
        return found->second;
    }
    const Sym child = interner.intern(
        "place:field:" + std::to_string(base) + ":" + std::to_string(field));
    child_places[key] = child;
    facts.place_field.push_back({child, base, field});
    place_types[child] = fd->getType();
    facts.place_type.push_back({child, typeSym(fd->getType())});
    emitSlotRegions(child, fd->getType());
    facts.place_name.push_back(
        {child, interner.intern(std::string(interner.lookup(field)))});
    return child;
}

void FactExtractorVisitor::materializeFields(Sym base, clang::QualType type,
                                             unsigned depth) {
    if (base < 0 || type.isNull() || depth > 16) {
        return;
    }
    const clang::QualType canonical = type.getCanonicalType();
    const auto *record = canonical->getAs<clang::RecordType>();
    if (record == nullptr || record->getDecl()->isUnion()) {
        return;
    }
    const clang::RecordDecl *definition = record->getDecl()->getDefinition();
    if (definition == nullptr) {
        return;
    }
    for (const clang::FieldDecl *field : definition->fields()) {
        const Sym child = fieldPlace(base, field);
        materializeFields(child, field->getType(), depth + 1);
    }
}

Sym FactExtractorVisitor::indirectFieldPlace(
    Sym base, const clang::IndirectFieldDecl *fd) {
    Sym current = base;
    for (const clang::NamedDecl *member : fd->chain()) {
        const auto *field = clang::dyn_cast<clang::FieldDecl>(member);
        if (field == nullptr) {
            return -1;
        }
        current = fieldPlace(current, field);
        if (current < 0) {
            return -1;
        }
    }
    return current;
}

Sym FactExtractorVisitor::indexPlace(Sym base, std::string_view index,
                                     clang::QualType element_type) {
    if (base < 0) {
        return -1;
    }
    const std::string key =
        "index:" + std::to_string(base) + ":" + std::string(index);
    if (const auto found = child_places.find(key);
        found != child_places.end()) {
        if (!element_type.isNull()) {
            place_types[found->second] = element_type;
            facts.place_type.push_back({found->second, typeSym(element_type)});
            emitSlotRegions(found->second, element_type);
        }
        return found->second;
    }
    const Sym child = interner.intern(
        "place:index:" + std::to_string(base) + ":" + std::string(index));
    child_places[key] = child;
    facts.place_index.push_back(
        {child, base, interner.intern(std::string(index))});
    place_types[child] = element_type;
    facts.place_type.push_back({child, typeSym(element_type)});
    emitSlotRegions(child, element_type);
    facts.place_name.push_back({child, interner.intern(std::string(index))});
    return child;
}

Sym FactExtractorVisitor::stringPlace(const clang::StringLiteral *lit) {
    if (const auto found = string_places.find(lit);
        found != string_places.end()) {
        return found->second;
    }
    const Sym place =
        interner.freshen("literal:string:" + std::to_string(++place_seq));
    string_places[lit] = place;
    facts.place_storage.push_back({place, interner.intern("literal")});
    facts.place_name.push_back(
        {place, interner.intern(lit->getBytes().str())});
    facts.place_type.push_back({place, typeSym(lit->getType())});
    place_types[place] = lit->getType();
    return place;
}

Sym FactExtractorVisitor::compoundPlace(const clang::CompoundLiteralExpr *lit) {
    if (const auto found = compound_places.find(lit);
        found != compound_places.end()) {
        return found->second;
    }
    const Sym place =
        interner.freshen("literal:compound:" + std::to_string(++place_seq));
    compound_places[lit] = place;
    facts.place_storage.push_back(
        {place, interner.intern(lit->isFileScope() ? "static" : "automatic")});
    facts.place_type.push_back({place, typeSym(lit->getType())});
    facts.place_name.push_back(
        {place, interner.intern("compound literal")});
    place_types[place] = lit->getType();
    emitSlotRegions(place, lit->getType());
    const Points points = mintPoints(lit);
    emitTypeEntity(place, lit->getType(), points.start, "");
    emitInitializer(place, lit->getType(), lit->getInitializer(), points.start,
                    lit->isFileScope());
    if (!lit->isFileScope()) {
        const clang::Stmt *scope = normalizeScope(lit);
        scope_literals[scopeSym(scope)].push_back(place);
        if (current_block != nullptr && inSecondaryBody(lit, scope)) {
            compound_blocks[place] = current_block;
        }
    }
    return place;
}

Sym FactExtractorVisitor::temporaryPlace(clang::QualType type,
                                         const clang::Expr *expr) {
    const Sym place =
        interner.freshen("temporary:" + std::to_string(++place_seq));
    facts.place_storage.push_back({place, interner.intern("temporary")});
    facts.place_type.push_back({place, typeSym(type)});
    facts.place_name.push_back({place, interner.intern("temporary")});
    place_types[place] = type;
    emitSlotRegions(place, type);
    recordLoc(place, expr->getSourceRange());
    pending_temps.push_back(place);
    return place;
}

Sym FactExtractorVisitor::temporaryForExpr(const clang::Expr *expr) {
    if (const auto found = temporary_places.find(expr);
        found != temporary_places.end()) {
        return found->second;
    }
    const Sym place = temporaryPlace(expr->getType(), expr);
    temporary_places[expr] = place;
    materializeFields(place, expr->getType());
    return place;
}

bool FactExtractorVisitor::typeContainsPointer(clang::QualType qt) const {
    std::unordered_set<const clang::Type *> seen;
    std::function<bool(clang::QualType)> visit =
        [&](clang::QualType current) -> bool {
        if (current.isNull()) {
            return false;
        }
        const clang::QualType canonical = current.getCanonicalType();
        const clang::Type *type = canonical.getTypePtr();
        if (type == nullptr || !seen.insert(type).second) {
            return false;
        }
        if (canonical->isPointerType() || canonical->isBlockPointerType() ||
            canonical->isMemberPointerType() ||
            canonical->isObjCObjectPointerType()) {
            return true;
        }
        if (const auto *array =
                clang::dyn_cast<clang::ArrayType>(canonical.getTypePtr())) {
            return visit(array->getElementType());
        }
        if (const auto *record = canonical->getAs<clang::RecordType>()) {
            const clang::RecordDecl *definition =
                record->getDecl()->getDefinition();
            if (definition == nullptr) {
                return false;
            }
            for (const clang::FieldDecl *field : definition->fields()) {
                if (visit(field->getType())) {
                    return true;
                }
            }
            return false;
        }
        if (const auto *atomic = canonical->getAs<clang::AtomicType>()) {
            return visit(atomic->getValueType());
        }
        if (const auto *complex = canonical->getAs<clang::ComplexType>()) {
            return visit(complex->getElementType());
        }
        return false;
    };
    return visit(qt);
}

bool FactExtractorVisitor::typeContainsOwner(clang::QualType qt) const {
    std::unordered_set<const clang::Type *> seen;
    std::function<bool(clang::QualType)> visit =
        [&](clang::QualType current) -> bool {
        if (current.isNull()) {
            return false;
        }
        for (unsigned guard = 0; guard < 64 && !current.isNull(); ++guard) {
            if (const auto *attributed =
                    current->getAs<clang::AttributedType>()) {
                bool owner = false;
                if (const auto found = type_annotations.find(attributed);
                    found != type_annotations.end()) {
                    owner = found->second == "bc_owner";
                }
                const clang::QualType modified = attributed->getModifiedType();
                if (owner && !modified.isNull() && modified->isPointerType() &&
                    !modified->getPointeeType()->isFunctionType()) {
                    return true;
                }
                current = modified;
                continue;
            }
            if (const auto *alias = current->getAs<clang::TypedefType>()) {
                current = alias->getDecl()->getUnderlyingType();
                continue;
            }
            if (const auto *elaborated =
                    current->getAs<clang::ElaboratedType>()) {
                current = elaborated->getNamedType();
                continue;
            }
            if (const auto *paren = current->getAs<clang::ParenType>()) {
                current = paren->getInnerType();
                continue;
            }
            if (const auto *automatic = current->getAs<clang::AutoType>()) {
                current = automatic->getDeducedType();
                continue;
            }
            break;
        }
        if (current.isNull()) {
            return false;
        }
        const clang::Type *type = current.getTypePtr();
        if (type == nullptr || !seen.insert(type).second) {
            return false;
        }
        if (const auto *array = clang::dyn_cast<clang::ArrayType>(type)) {
            return visit(array->getElementType());
        }
        if (const auto *record = current->getAs<clang::RecordType>()) {
            const clang::RecordDecl *definition =
                record->getDecl()->getDefinition();
            if (definition == nullptr) {
                return false;
            }
            for (const clang::FieldDecl *field : definition->fields()) {
                if (visit(field->getType())) {
                    return true;
                }
            }
            return false;
        }
        if (const auto *atomic = current->getAs<clang::AtomicType>()) {
            return visit(atomic->getValueType());
        }
        if (const auto *complex = current->getAs<clang::ComplexType>()) {
            return visit(complex->getElementType());
        }
        return false;
    };
    return visit(qt);
}

bool FactExtractorVisitor::typeContainsArrayMember(clang::QualType qt) const {
    std::unordered_set<const clang::Type *> seen;
    std::function<bool(clang::QualType)> visit =
        [&](clang::QualType current) -> bool {
        if (current.isNull()) {
            return false;
        }
        const clang::QualType canonical = current.getCanonicalType();
        const clang::Type *type = canonical.getTypePtr();
        if (type == nullptr || !seen.insert(type).second) {
            return false;
        }
        if (const auto *array =
                clang::dyn_cast<clang::ArrayType>(canonical.getTypePtr())) {
            (void)array;
            return true;
        }
        if (const auto *record = canonical->getAs<clang::RecordType>()) {
            const clang::RecordDecl *definition =
                record->getDecl()->getDefinition();
            if (definition == nullptr) {
                return false;
            }
            for (const clang::FieldDecl *field : definition->fields()) {
                if (visit(field->getType())) {
                    return true;
                }
            }
        }
        return false;
    };
    return visit(qt);
}

bool FactExtractorVisitor::typeIsVla(clang::QualType qt) const {
    return !qt.isNull() && qt->isVariablyModifiedType();
}

bool FactExtractorVisitor::vlaBoundUnsafe(const clang::Expr *expr) const {
    if (expr == nullptr) {
        return false;
    }
    if (clang::isa<clang::CallExpr>(expr) ||
        clang::isa<clang::CompoundAssignOperator>(expr) ||
        clang::isa<clang::AtomicExpr>(expr)) {
        return true;
    }
    if (const auto *binary =
            clang::dyn_cast<clang::BinaryOperator>(expr);
        binary != nullptr && binary->isAssignmentOp()) {
        return true;
    }
    if (const auto *unary = clang::dyn_cast<clang::UnaryOperator>(expr);
        unary != nullptr && unary->isIncrementDecrementOp()) {
        return true;
    }
    if (expr->getType()->isPointerType() ||
        expr->getType()->isArrayType()) {
        return true;
    }
    for (const clang::Stmt *child : expr->children()) {
        const auto *child_expr = clang::dyn_cast_or_null<clang::Expr>(child);
        if (child_expr != nullptr && vlaBoundUnsafe(child_expr)) {
            return true;
        }
    }
    return false;
}

bool FactExtractorVisitor::vlaTypeUnsafe(clang::QualType type) const {
    if (type.isNull()) {
        return false;
    }
    if (const auto *decayed = type->getAs<clang::DecayedType>()) {
        return vlaTypeUnsafe(decayed->getPointeeType());
    }
    if (const auto *array = type->getAsArrayTypeUnsafe()) {
        if (const auto *variable =
                clang::dyn_cast<clang::VariableArrayType>(array)) {
            if (variable->getSizeExpr() != nullptr &&
                vlaBoundUnsafe(variable->getSizeExpr())) {
                return true;
            }
        }
        return vlaTypeUnsafe(array->getElementType());
    }
    if (const auto *pointer = type->getAs<clang::PointerType>()) {
        return vlaTypeUnsafe(pointer->getPointeeType());
    }
    if (const auto *proto = type->getAs<clang::FunctionProtoType>()) {
        for (unsigned i = 0; i < proto->getNumParams(); ++i) {
            if (vlaTypeUnsafe(proto->getParamType(i))) {
                return true;
            }
        }
        return vlaTypeUnsafe(proto->getReturnType());
    }
    if (const auto *function = type->getAs<clang::FunctionType>()) {
        return vlaTypeUnsafe(function->getReturnType());
    }
    return false;
}

void FactExtractorVisitor::emitVlaSizeEvents(clang::QualType type, Sym point) {
    if (type.isNull()) {
        return;
    }
    if (const auto *decayed = type->getAs<clang::DecayedType>()) {
        emitVlaSizeEvents(decayed->getPointeeType(), point);
        return;
    }
    const clang::QualType canonical = type.getCanonicalType();
    if (const auto *array =
            clang::dyn_cast<clang::VariableArrayType>(canonical.getTypePtr())) {
        if (const clang::Expr *size = array->getSizeExpr()) {
            if (vlaBoundUnsafe(size)) {
                fail(point, "side effect or pointer read in variably "
                            "modified type");
                emitVlaSizeEvents(array->getElementType(), point);
                return;
            }
            valueOfExpr(size);
            if (cfg_stmts == nullptr ||
                cfg_stmts->find(size) == cfg_stmts->end()) {
                const Points size_points = mintPoints(size);
                facts.cfg_edge.push_back({point, size_points.start});
                facts.cfg_edge.push_back({size_points.start, size_points.mid});
            }
        }
        emitVlaSizeEvents(array->getElementType(), point);
        return;
    }
    if (const auto *pointer = canonical->getAs<clang::PointerType>()) {
        emitVlaSizeEvents(pointer->getPointeeType(), point);
    }
}

void FactExtractorVisitor::emitInitializer(Sym place, clang::QualType type,
                                           const clang::Expr *init, Sym point,
                                           bool is_static) {
    if (init == nullptr || place < 0) {
        return;
    }
    place_types[place] = type;
    const clang::QualType canonical = type.getCanonicalType();

    const auto *list = clang::dyn_cast<clang::InitListExpr>(init);
    if (list == nullptr) {
        list =
            clang::dyn_cast<clang::InitListExpr>(init->IgnoreParenImpCasts());
    }
    if (list != nullptr) {
        if (const clang::InitListExpr *semantic = list->getSemanticForm()) {
            list = semantic;
        }
        if (const clang::InitListExpr *syntactic = list->getSyntacticForm();
            syntactic != nullptr && syntactic != list &&
            syntactic->getNumInits() > list->getNumInits()) {
            fail(point, "overridden initializer");
        }
        if (list->getNumInits() == 0) {
            emitZeroInitializer(place, type, point);
            return;
        }
        const Sym list_value = freshValue("init");
        facts.sequencing.push_back(
            {list_value, interner.intern("indeterminate")});
        auto handle_element = [&](Sym child, clang::QualType child_type,
                                  const clang::Expr *element, unsigned index) {
            if (child < 0) {
                return;
            }
            if (element == nullptr || clang::isa<clang::ImplicitValueInitExpr>(
                                          element->IgnoreParenImpCasts())) {
                emitZeroInitializer(child, child_type, point);
                return;
            }
            const Sym element_value = valueOfExpr(element);
            facts.operand.push_back(
                {list_value, element_value, argIndexSym(interner, index)});
            linkChild(element, point);
            emitInitializer(child, child_type, element, point, is_static);
        };
        if (const auto *record = canonical->getAs<clang::RecordType>()) {
            const clang::RecordDecl *definition =
                record->getDecl()->getDefinition();
            if (definition == nullptr) {
                emitZeroInitializer(place, type, point);
                return;
            }
            if (definition->isUnion()) {
                if (definition->field_begin() != definition->field_end() &&
                    list->getNumInits() > 0) {
                    const clang::FieldDecl *field = *definition->field_begin();
                    handle_element(fieldPlace(place, field), field->getType(),
                                   list->getInit(0), 0);
                }
                return;
            }
            unsigned index = 0;
            for (const clang::FieldDecl *field : definition->fields()) {
                const Sym child = fieldPlace(place, field);
                if (index < list->getNumInits()) {
                    handle_element(child, field->getType(),
                                   list->getInit(index), index);
                } else {
                    emitZeroInitializer(child, field->getType(), point);
                }
                ++index;
            }
            return;
        }
        if (const auto *array =
                clang::dyn_cast<clang::ArrayType>(canonical.getTypePtr())) {
            const clang::QualType element_type = array->getElementType();
            const unsigned explicit_count = list->getNumInits();
            uint64_t total = explicit_count;
            const auto *fixed =
                clang::dyn_cast<clang::ConstantArrayType>(array);
            if (fixed != nullptr) {
                total = fixed->getSize().getZExtValue();
            }
            const bool enumerate = fixed != nullptr &&
                                   typeContainsPointer(element_type) &&
                                   total <= 256;
            if (enumerate) {
                for (uint64_t i = 0; i < total; ++i) {
                    const Sym child =
                        indexPlace(place, std::to_string(i), element_type);
                    if (i < explicit_count) {
                        handle_element(child, element_type, list->getInit(i),
                                       static_cast<unsigned>(i));
                    } else {
                        emitZeroInitializer(child, element_type, point);
                    }
                }
                return;
            }
            for (unsigned i = 0; i < explicit_count; ++i) {
                const Sym child =
                    indexPlace(place, std::to_string(i), element_type);
                handle_element(child, element_type, list->getInit(i), i);
            }
            return;
        }
        if (const auto *atomic = canonical->getAs<clang::AtomicType>()) {
            if (list->getNumInits() > 0) {
                emitInitializer(place, atomic->getValueType(), list->getInit(0),
                                point, is_static);
            }
            return;
        }
        if (list->getNumInits() > 0) {
            emitInitializer(place, type, list->getInit(0), point, is_static);
        }
        return;
    }

    const clang::Expr *value_expr = init->IgnoreParenImpCasts();
    if (const auto *literal = clang::dyn_cast<clang::StringLiteral>(value_expr);
        literal != nullptr && canonical->isArrayType()) {
        const Sym value = freshValue("string");
        facts.value_literal.push_back(
            {value, interner.intern(literal->getBytes().str())});
        emitBind(point, place, value);
        return;
    }
    if ((canonical->isRecordType() || canonical->isArrayType()) &&
        value_expr->isLValue()) {
        const Sym source = placeOfExpr(value_expr);
        if (source >= 0 && typeContainsPointer(canonical)) {
            emitAggregateTransfer(place, source, type, point, true);
            return;
        }
        if (source >= 0) {
            const Sym value = freshValue("copy");
            facts.event_load.push_back({point, source, value});
            emitBind(point, place, value);
            return;
        }
    }
    const Sym value = valueOfExpr(init);
    if (canonical->isRecordType() && typeContainsPointer(canonical)) {
        const clang::CallExpr *call = directRecordCall(init);
        if (call == nullptr) {
            call = recordValueSourceCall(init);
        }
        bool handled = false;
        if (call != nullptr) {
            const auto found = call_invocations.find(call);
            if (found != call_invocations.end()) {
                emitRecordCallFieldValues(place, canonical, found->second, point,
                                          true);
                handled = true;
            }
        }
        if (!handled && typeContainsOwner(canonical)) {
            fail(point, "record initializer with an owner field is not a"
                        " direct call");
        }
    }
    emitBind(point, place, value);
}

void FactExtractorVisitor::emitZeroInitializer(Sym place, clang::QualType type,
                                               Sym point) {
    if (place < 0 || type.isNull()) {
        return;
    }
    place_types[place] = type;
    const clang::QualType canonical = type.getCanonicalType();
    if (canonical->isPointerType() || canonical->isNullPtrType()) {
        emitBind(point, place, constValue("null"));
        return;
    }
    if (const auto *array =
            clang::dyn_cast<clang::ArrayType>(canonical.getTypePtr())) {
        const clang::QualType element_type = array->getElementType();
        if (!typeContainsPointer(element_type)) {
            return;
        }
        if (const auto *fixed =
                clang::dyn_cast<clang::ConstantArrayType>(array);
            fixed != nullptr && fixed->getSize().getZExtValue() <= 256) {
            const uint64_t total = fixed->getSize().getZExtValue();
            for (uint64_t i = 0; i < total; ++i) {
                emitZeroInitializer(
                    indexPlace(place, std::to_string(i), element_type),
                    element_type, point);
            }
            return;
        }
        const Sym bucket = indexPlace(place, "*", element_type);
        emitZeroInitializer(bucket, element_type, point);
        return;
    }
    if (const auto *record = canonical->getAs<clang::RecordType>()) {
        const clang::RecordDecl *definition =
            record->getDecl()->getDefinition();
        if (definition == nullptr) {
            return;
        }
        if (definition->isUnion()) {
            if (definition->field_begin() == definition->field_end()) {
                return;
            }
            const clang::FieldDecl *field = *definition->field_begin();
            emitZeroInitializer(fieldPlace(place, field), field->getType(),
                                point);
            return;
        }
        for (const clang::FieldDecl *field : definition->fields()) {
            if (typeContainsPointer(field->getType())) {
                emitZeroInitializer(fieldPlace(place, field), field->getType(),
                                    point);
            }
        }
        return;
    }
    if (const auto *atomic = canonical->getAs<clang::AtomicType>()) {
        emitZeroInitializer(place, atomic->getValueType(), point);
        return;
    }
    if (const auto *complex = canonical->getAs<clang::ComplexType>()) {
        emitZeroInitializer(place, complex->getElementType(), point);
    }
}

void FactExtractorVisitor::emitRecordCallFieldValues(Sym destination,
                                                     clang::QualType type,
                                                     Sym invocation, Sym point,
                                                     bool bind) {
    if (destination < 0 || type.isNull() || invocation < 0) {
        return;
    }
    const clang::QualType canonical = type.getCanonicalType();
    if (canonical->isPointerType() || canonical->isNullPtrType()) {
        const Sym value = freshValue("call-field");
        emitValueType(value, canonical);
        emitValueRegions(value, canonical);
        facts.value_call.push_back({value, invocation});
        if (bind) {
            emitBind(point, destination, value);
        } else {
            emitStore(point, destination, value);
        }
        return;
    }
    if (const auto *array =
            clang::dyn_cast<clang::ArrayType>(canonical.getTypePtr())) {
        const clang::QualType element_type = array->getElementType();
        if (!typeContainsPointer(element_type)) {
            return;
        }
        if (const auto *fixed =
                clang::dyn_cast<clang::ConstantArrayType>(array);
            fixed != nullptr && fixed->getSize().getZExtValue() <= 256) {
            const uint64_t total = fixed->getSize().getZExtValue();
            for (uint64_t i = 0; i < total; ++i) {
                const std::string index = std::to_string(i);
                emitRecordCallFieldValues(
                    indexPlace(destination, index, element_type), element_type,
                    invocation, point, bind);
            }
            return;
        }
        emitRecordCallFieldValues(indexPlace(destination, "*", element_type),
                                  element_type, invocation, point, bind);
        return;
    }
    if (const auto *record = canonical->getAs<clang::RecordType>()) {
        const clang::RecordDecl *definition =
            record->getDecl()->getDefinition();
        if (definition == nullptr || definition->isUnion()) {
            return;
        }
        for (const clang::FieldDecl *field : definition->fields()) {
            if (typeContainsPointer(field->getType())) {
                emitRecordCallFieldValues(fieldPlace(destination, field),
                                          field->getType(), invocation, point,
                                          bind);
            }
        }
        return;
    }
    if (const auto *atomic = canonical->getAs<clang::AtomicType>()) {
        emitRecordCallFieldValues(destination, atomic->getValueType(), invocation,
                                  point, bind);
    }
}

const clang::CallExpr *FactExtractorVisitor::directRecordCall(
    const clang::Expr *expr) const {
    if (expr == nullptr) {
        return nullptr;
    }
    const clang::Expr *current = expr->IgnoreParenImpCasts();
    for (unsigned guard = 0; guard < 16; ++guard) {
        if (const auto *cast = clang::dyn_cast<clang::CastExpr>(current)) {
            if (!cast->getType()->isRecordType()) {
                return nullptr;
            }
            current = cast->getSubExpr()->IgnoreParenImpCasts();
            continue;
        }
        if (const auto *constant =
                clang::dyn_cast<clang::ConstantExpr>(current)) {
            current = constant->getSubExpr()->IgnoreParenImpCasts();
            continue;
        }
        break;
    }
    return clang::dyn_cast<clang::CallExpr>(current);
}

const clang::CallExpr *
FactExtractorVisitor::recordValueSourceCall(const clang::Expr *expr) const {
    if (expr == nullptr) {
        return nullptr;
    }
    const clang::Expr *current = expr->IgnoreParenImpCasts();
    for (unsigned guard = 0; guard < 16; ++guard) {
        if (const auto *cast = clang::dyn_cast<clang::CastExpr>(current)) {
            if (!cast->getType()->isRecordType()) {
                return nullptr;
            }
            current = cast->getSubExpr()->IgnoreParenImpCasts();
            continue;
        }
        if (const auto *constant =
                clang::dyn_cast<clang::ConstantExpr>(current)) {
            current = constant->getSubExpr()->IgnoreParenImpCasts();
            continue;
        }
        break;
    }
    if (const auto *call = clang::dyn_cast<clang::CallExpr>(current)) {
        return call;
    }
    if (const auto *conditional =
            clang::dyn_cast<clang::ConditionalOperator>(current)) {
        if (!conditional->getType()->isRecordType()) {
            return nullptr;
        }
        const clang::CallExpr *yes =
            recordValueSourceCall(conditional->getTrueExpr());
        if (yes == nullptr ||
            recordValueSourceCall(conditional->getFalseExpr()) == nullptr) {
            return nullptr;
        }
        return yes;
    }
    if (const auto *conditional =
            clang::dyn_cast<clang::BinaryConditionalOperator>(current)) {
        if (!conditional->getType()->isRecordType()) {
            return nullptr;
        }
        const clang::CallExpr *common =
            recordValueSourceCall(conditional->getCommon());
        if (common == nullptr ||
            recordValueSourceCall(conditional->getFalseExpr()) == nullptr) {
            return nullptr;
        }
        return common;
    }
    if (const auto *binary = clang::dyn_cast<clang::BinaryOperator>(current)) {
        if (binary->getOpcode() != clang::BO_Comma) {
            return nullptr;
        }
        return recordValueSourceCall(binary->getRHS());
    }
    if (const auto *stmt_expr = clang::dyn_cast<clang::StmtExpr>(current)) {
        const clang::CompoundStmt *body =
            clang::dyn_cast<clang::CompoundStmt>(stmt_expr->getSubStmt());
        if (body == nullptr || body->body_empty()) {
            return nullptr;
        }
        const auto *last = clang::dyn_cast<clang::Expr>(body->body_back());
        if (last == nullptr) {
            return nullptr;
        }
        return recordValueSourceCall(last);
    }
    return nullptr;
}

bool FactExtractorVisitor::discardedStatementValue(const clang::Stmt *stmt) const {
    const clang::Stmt *current = stmt;
    for (unsigned guard = 0; guard < 64; ++guard) {
        const auto found = parents.find(current);
        if (found == parents.end()) {
            return false;
        }
        const clang::Stmt *parent = found->second;
        if (clang::isa<clang::CompoundStmt>(parent) ||
            clang::isa<clang::LabelStmt>(parent) ||
            clang::isa<clang::AttributedStmt>(parent) ||
            clang::isa<clang::CaseStmt>(parent) ||
            clang::isa<clang::DefaultStmt>(parent)) {
            return true;
        }
        if (const auto *branch = clang::dyn_cast<clang::IfStmt>(parent)) {
            return branch->getCond() != current;
        }
        if (const auto *loop = clang::dyn_cast<clang::WhileStmt>(parent)) {
            return loop->getCond() != current;
        }
        if (const auto *loop = clang::dyn_cast<clang::DoStmt>(parent)) {
            return loop->getCond() != current;
        }
        if (const auto *loop = clang::dyn_cast<clang::ForStmt>(parent)) {
            if (current == loop->getCond()) {
                return false;
            }
            return current == loop->getBody() || current == loop->getInc() ||
                   current == loop->getInit();
        }
        if (clang::isa<clang::SwitchStmt>(parent) ||
            clang::isa<clang::ReturnStmt>(parent)) {
            return false;
        }
        if (clang::isa<clang::CastExpr>(parent)) {
            current = parent;
            continue;
        }
        if (clang::isa<clang::ParenExpr>(parent) ||
            clang::isa<clang::ConstantExpr>(parent)) {
            current = parent;
            continue;
        }
        if (const auto *binary =
                clang::dyn_cast<clang::BinaryOperator>(parent)) {
            if (binary->getOpcode() != clang::BO_Comma) {
                return false;
            }
            if (binary->getLHS() == current) {
                return true;
            }
            current = parent;
            continue;
        }
        if (clang::isa<clang::ConditionalOperator>(parent)) {
            current = parent;
            continue;
        }
        return false;
    }
    return false;
}

void FactExtractorVisitor::scanDiscardedValue(const clang::Expr *expr,
                                              Sym point) {
    if (expr == nullptr) {
        return;
    }
    const clang::Expr *current = expr->IgnoreParenImpCasts();
    if (const auto *call = clang::dyn_cast<clang::CallExpr>(current)) {
        if (!call->getType()->isRecordType() ||
            !typeContainsPointer(call->getType())) {
            return;
        }
        const auto found = call_invocations.find(call);
        if (found != call_invocations.end() &&
            discarded_calls.insert(found->second).second) {
            facts.discarded_call.push_back({found->second, point});
        }
        return;
    }
    if (const auto *cast = clang::dyn_cast<clang::CastExpr>(current)) {
        scanDiscardedValue(cast->getSubExpr(), point);
        return;
    }
    if (const auto *constant = clang::dyn_cast<clang::ConstantExpr>(current)) {
        scanDiscardedValue(constant->getSubExpr(), point);
        return;
    }
    if (const auto *binary = clang::dyn_cast<clang::BinaryOperator>(current)) {
        if (binary->getOpcode() == clang::BO_Comma) {
            scanDiscardedValue(binary->getLHS(), point);
            scanDiscardedValue(binary->getRHS(), point);
        }
        return;
    }
    if (const auto *conditional =
            clang::dyn_cast<clang::ConditionalOperator>(current)) {
        scanDiscardedValue(conditional->getTrueExpr(), point);
        scanDiscardedValue(conditional->getFalseExpr(), point);
    }
}

void FactExtractorVisitor::emitAggregateTransfer(Sym destination, Sym source,
                                                 clang::QualType type,
                                                 Sym point, bool bind) {
    if (destination < 0 || source < 0 || type.isNull()) {
        return;
    }
    const clang::QualType canonical = type.getCanonicalType();
    if (canonical->isPointerType() || canonical->isNullPtrType()) {
        const Sym value = freshValue("copy");
        emitValueType(value, canonical);
        emitValueRegions(value, canonical);
        emitLoad(point, source, value);
        if (destination != source) {
            if (bind) {
                emitBind(point, destination, value);
            } else {
                emitStore(point, destination, value);
            }
        }
        return;
    }
    if (const auto *array =
            clang::dyn_cast<clang::ArrayType>(canonical.getTypePtr())) {
        const clang::QualType element_type = array->getElementType();
        if (!typeContainsPointer(element_type)) {
            return;
        }
        if (const auto *fixed =
                clang::dyn_cast<clang::ConstantArrayType>(array);
            fixed != nullptr && fixed->getSize().getZExtValue() <= 256) {
            const uint64_t total = fixed->getSize().getZExtValue();
            for (uint64_t i = 0; i < total; ++i) {
                const std::string index = std::to_string(i);
                emitAggregateTransfer(
                    indexPlace(destination, index, element_type),
                    indexPlace(source, index, element_type), element_type,
                    point, bind);
            }
            return;
        }
        emitAggregateTransfer(indexPlace(destination, "*", element_type),
                              indexPlace(source, "*", element_type), element_type,
                              point, bind);
        return;
    }
    if (const auto *record = canonical->getAs<clang::RecordType>()) {
        const clang::RecordDecl *definition =
            record->getDecl()->getDefinition();
        if (definition == nullptr || definition->isUnion()) {
            return;
        }
        for (const clang::FieldDecl *field : definition->fields()) {
            if (typeContainsPointer(field->getType())) {
                emitAggregateTransfer(fieldPlace(destination, field),
                                      fieldPlace(source, field),
                                      field->getType(), point, bind);
            }
        }
        return;
    }
    if (const auto *atomic = canonical->getAs<clang::AtomicType>()) {
        emitAggregateTransfer(destination, source, atomic->getValueType(), point,
                              bind);
    }
}

Sym FactExtractorVisitor::placeOfExpr(const clang::Expr *expr) {
    if (expr == nullptr) {
        return -1;
    }
    const clang::Expr *e = expr->IgnoreParenImpCasts();
    if (const auto *ref = clang::dyn_cast<clang::DeclRefExpr>(e)) {
        if (const auto *vd = clang::dyn_cast<VarDecl>(ref->getDecl())) {
            return placeForVar(vd);
        }
        return -1;
    }
    if (const auto *member = clang::dyn_cast<clang::MemberExpr>(e)) {
        Sym base = placeOfExpr(member->getBase());
        if (base < 0 && !member->isArrow()) {
            const clang::Expr *base_expr =
                member->getBase()->IgnoreParenImpCasts();
            if (!base_expr->isLValue() &&
                typeContainsArrayMember(base_expr->getType())) {
                base = temporaryForExpr(base_expr);
            }
        }
        if (base < 0) {
            return -1;
        }
        if (member->isArrow()) {
            base = pointerPlace(base,
                                member->getBase()->getType()->getPointeeType());
        }
        if (const auto *indirect = clang::dyn_cast<clang::IndirectFieldDecl>(
                member->getMemberDecl())) {
            return indirectFieldPlace(base, indirect);
        }
        if (const auto *field =
                clang::dyn_cast<clang::FieldDecl>(member->getMemberDecl())) {
            return fieldPlace(base, field);
        }
        return -1;
    }
    if (const auto *subscript = clang::dyn_cast<clang::ArraySubscriptExpr>(e)) {
        Sym base = placeOfExpr(subscript->getBase());
        if (base < 0) {
            return -1;
        }
        const clang::Expr *index = subscript->getIdx()->IgnoreParenImpCasts();
        std::string index_name = "*";
        if (const auto *literal =
                clang::dyn_cast<clang::IntegerLiteral>(index)) {
            index_name = apIntToString(literal->getValue());
        } else if (const auto *character =
                       clang::dyn_cast<clang::CharacterLiteral>(index)) {
            index_name = std::to_string(character->getValue());
        } else if (const auto *constant =
                       clang::dyn_cast<clang::ConstantExpr>(index)) {
            if (const auto *literal = clang::dyn_cast<clang::IntegerLiteral>(
                    constant->getSubExpr())) {
                index_name = apIntToString(literal->getValue());
            }
        }
        return indexPlace(base, index_name, subscript->getType());
    }
    if (const auto *unary = clang::dyn_cast<clang::UnaryOperator>(e)) {
        if (unary->getOpcode() == clang::UO_AddrOf) {
            return placeOfExpr(unary->getSubExpr());
        }
        if (unary->getOpcode() == clang::UO_Deref) {
            const clang::Expr *operand =
                unary->getSubExpr()->IgnoreParenImpCasts();
            if (const auto *binary =
                    clang::dyn_cast<clang::BinaryOperator>(operand);
                binary != nullptr &&
                (binary->getOpcode() == clang::BO_Add ||
                 binary->getOpcode() == clang::BO_Sub) &&
                binary->getType()->isPointerType()) {
                return placeOfExpr(binary);
            }
            return pointerPlace(placeOfExpr(operand), unary->getType());
        }
    }
    if (const auto *binary = clang::dyn_cast<clang::BinaryOperator>(e)) {
        if ((binary->getOpcode() == clang::BO_Add ||
             binary->getOpcode() == clang::BO_Sub) &&
            binary->getType()->isPointerType()) {
            const clang::Expr *base_expr =
                binary->getLHS()->getType()->isPointerType() ? binary->getLHS()
                                                             : binary->getRHS();
            const clang::Expr *index_expr = base_expr == binary->getLHS()
                                                ? binary->getRHS()
                                                : binary->getLHS();
            const Sym base = placeOfExpr(base_expr);
            if (base < 0) {
                return -1;
            }
            std::string index_name = "*";
            if (const auto *literal = clang::dyn_cast<clang::IntegerLiteral>(
                    index_expr->IgnoreParenImpCasts())) {
                index_name = apIntToString(literal->getValue());
            }
            return indexPlace(base, index_name,
                              binary->getType()->getPointeeType());
        }
    }
    if (const auto *literal = clang::dyn_cast<clang::CompoundLiteralExpr>(e)) {
        return compoundPlace(literal);
    }
    if (const auto *string = clang::dyn_cast<clang::StringLiteral>(e)) {
        return stringPlace(string);
    }
    if (const auto *selection =
            clang::dyn_cast<clang::GenericSelectionExpr>(e)) {
        return placeOfExpr(selection->getResultExpr());
    }
    if (const auto *constant = clang::dyn_cast<clang::ConstantExpr>(e)) {
        return placeOfExpr(constant->getSubExpr());
    }
    if (const auto *opaque = clang::dyn_cast<clang::OpaqueValueExpr>(e)) {
        if (opaque->getSourceExpr() != nullptr) {
            return placeOfExpr(opaque->getSourceExpr());
        }
    }
    if (const auto *designated =
            clang::dyn_cast<clang::DesignatedInitExpr>(e)) {
        return placeOfExpr(designated->getInit());
    }
    if (const auto *cast = clang::dyn_cast<clang::CastExpr>(e)) {
        if (cast->getType()->isPointerType()) {
            return placeOfExpr(cast->getSubExpr());
        }
    }
    return -1;
}

Sym FactExtractorVisitor::constValue(std::string_view kind) {
    const std::string key(kind);
    if (const auto found = const_values.find(key);
        found != const_values.end()) {
        return found->second;
    }
    const Sym value = freshValue(kind);
    const_values[key] = value;
    facts.value_const.push_back({value, interner.intern(key)});
    return value;
}

Sym FactExtractorVisitor::freshValue(std::string_view kind) {
    return interner.freshen("value:" + std::string(kind) + ":" +
                            std::to_string(++value_seq));
}

Sym FactExtractorVisitor::unknownValue(Sym point) {
    const Sym value = freshValue("unknown");
    facts.value_unknown.push_back({value, point});
    return value;
}

void FactExtractorVisitor::emitValueType(Sym value, clang::QualType type) {
    if (value < 0 || type.isNull()) {
        return;
    }
    facts.value_type.push_back({value, typeSym(type)});
}

namespace {

template <typename Fn>
void forEachPointerLevel(clang::QualType type, Fn &&fn) {
    unsigned level = 0;
    clang::QualType current = type;
    for (unsigned guard = 0; guard < 64 && !current.isNull(); ++guard) {
        if (const auto *attributed =
                current->getAs<clang::AttributedType>()) {
            current = attributed->getModifiedType();
            continue;
        }
        if (const auto *alias = current->getAs<clang::TypedefType>()) {
            current = alias->getDecl()->getUnderlyingType();
            continue;
        }
        if (const auto *elaborated =
                current->getAs<clang::ElaboratedType>()) {
            current = elaborated->getNamedType();
            continue;
        }
        if (const auto *paren = current->getAs<clang::ParenType>()) {
            current = paren->getInnerType();
            continue;
        }
        if (const auto *automatic = current->getAs<clang::AutoType>()) {
            current = automatic->getDeducedType();
            continue;
        }
        if (const auto *type_of = current->getAs<clang::TypeOfType>()) {
            current = type_of->getUnmodifiedType();
            continue;
        }
        if (const auto *type_of_expr =
                current->getAs<clang::TypeOfExprType>()) {
            const clang::Expr *underlying = type_of_expr->getUnderlyingExpr();
            if (underlying == nullptr) {
                return;
            }
            current = underlying->getType();
            continue;
        }
        if (const auto *decayed = current->getAs<clang::DecayedType>()) {
            fn(level);
            current = decayed->getPointeeType();
            ++level;
            continue;
        }
        if (const auto *pointer = current->getAs<clang::PointerType>()) {
            if (pointer->getPointeeType()->isFunctionType()) {
                return;
            }
            fn(level);
            current = pointer->getPointeeType();
            ++level;
            continue;
        }
        break;
    }
}

} // namespace

void FactExtractorVisitor::emitValueRegions(Sym value, clang::QualType type) {
    if (value < 0 || type.isNull()) {
        return;
    }
    auto &regions = value_regions[value];
    forEachPointerLevel(type, [&](unsigned level) {
        while (regions.size() <= level) {
            const Sym region = interner.freshen(
                "region:value:" + std::to_string(value) + ":" +
                std::to_string(regions.size()));
            regions.push_back(region);
            const Sym index =
                interner.intern("level:" + std::to_string(regions.size() - 1));
            facts.value_region.push_back({value, index, region});
        }
    });
}

void FactExtractorVisitor::emitSlotRegions(Sym place, clang::QualType type) {
    if (place < 0 || type.isNull()) {
        return;
    }
    auto &regions = slot_regions[place];
    forEachPointerLevel(type, [&](unsigned level) {
        while (regions.size() <= level) {
            const Sym region = interner.freshen(
                "region:slot:" + std::to_string(place) + ":" +
                std::to_string(regions.size()));
            regions.push_back(region);
            const Sym index =
                interner.intern("level:" + std::to_string(regions.size() - 1));
            facts.slot_region.push_back({place, index, region});
        }
    });
}

void FactExtractorVisitor::emitBind(Sym point, Sym place, Sym value) {
    facts.event_bind.push_back({point, place, value});
}

void FactExtractorVisitor::emitStore(Sym point, Sym place, Sym value) {
    facts.event_store.push_back({point, place, value});
}

void FactExtractorVisitor::emitLoad(Sym point, Sym place, Sym value) {
    facts.event_load.push_back({point, place, value});
}

void FactExtractorVisitor::emitArith(Sym value, Sym lhs, Sym rhs,
                                     std::string_view op) {
    facts.value_arith.push_back({value, lhs, rhs});
    facts.arith_op.push_back({value, interner.intern(std::string(op))});
}

void FactExtractorVisitor::emitOperand(Sym parent, Sym parent_start,
                                       const clang::Expr *child,
                                       unsigned index) {
    if (child == nullptr) {
        return;
    }
    const Sym child_value = valueOfExpr(child);
    if (parent != child_value) {
        facts.operand.push_back(
            {parent, child_value, argIndexSym(interner, index)});
    }
    linkChild(child, parent_start);
}

void FactExtractorVisitor::linkChild(const clang::Expr *child,
                                     Sym parent_start) {
    if (child == nullptr) {
        return;
    }
    if (cfg_stmts != nullptr && cfg_stmts->find(child) != cfg_stmts->end()) {
        return;
    }
    static_cast<void>(parent_start);
    mintPoints(child);
}

const Points *
FactExtractorVisitor::lookupPoints(const clang::Stmt *stmt) const {
    if (stmt == nullptr) {
        return nullptr;
    }
    const auto found = stmt_points.find(stmt);
    return found == stmt_points.end() ? nullptr : &found->second;
}

void FactExtractorVisitor::addEval(Sym from, Sym to) {
    if (from < 0 || to < 0 || from == to) {
        return;
    }
    facts.eval_edge.push_back({from, to});
}

Sym FactExtractorVisitor::orderChildExpr(const clang::Expr *child,
                                         Sym previous) {
    if (child == nullptr) {
        return previous;
    }
    const clang::Expr *stripped = child->IgnoreParenImpCasts();
    if (const auto *list = clang::dyn_cast<clang::InitListExpr>(stripped)) {
        return orderInitializerTree(list, previous);
    }
    const clang::Expr *target = child;
    const Points *points = lookupPoints(child);
    if (points == nullptr && stripped != child) {
        target = stripped;
        points = lookupPoints(stripped);
    }
    if (points == nullptr) {
        return previous;
    }
    orderExpr(target);
    if (cfg_stmts != nullptr &&
        cfg_stmts->find(target) != cfg_stmts->end()) {
        return previous;
    }
    addEval(previous, points->start);
    return points->mid;
}

Sym FactExtractorVisitor::orderInitializerTree(const clang::Expr *init,
                                               Sym previous) {
    if (init == nullptr) {
        return previous;
    }
    const clang::Expr *stripped = init->IgnoreParenImpCasts();
    if (const auto *designated =
            clang::dyn_cast<clang::DesignatedInitExpr>(stripped)) {
        return orderInitializerTree(designated->getInit(), previous);
    }
    if (const auto *list = clang::dyn_cast<clang::InitListExpr>(stripped)) {
        const clang::InitListExpr *form = list;
        if (const clang::InitListExpr *semantic = list->getSemanticForm()) {
            form = semantic;
        }
        Sym current = previous;
        for (const clang::Expr *element : form->inits()) {
            current = orderInitializerTree(element, current);
        }
        return current;
    }
    return orderChildExpr(init, previous);
}

void FactExtractorVisitor::orderExpr(const clang::Expr *expr) {
    if (expr == nullptr) {
        return;
    }
    if (!ordered_exprs.insert(expr).second) {
        return;
    }
    const Points *points_ptr = lookupPoints(expr);
    if (points_ptr == nullptr) {
        for (const clang::Stmt *child : expr->children()) {
            if (const auto *child_expr = clang::dyn_cast<clang::Expr>(child)) {
                orderExpr(child_expr);
            }
        }
        return;
    }
    const Points &points = *points_ptr;
    const clang::Expr *bare = expr->IgnoreParens();
    ordered_exprs.insert(bare);

    const auto chain =
        [&](std::initializer_list<const clang::Expr *> children) {
            Sym current = points.start;
            for (const clang::Expr *child : children) {
                current = orderChildExpr(child, current);
            }
            addEval(current, points.mid);
        };

    if (const auto *binary = clang::dyn_cast<clang::BinaryOperator>(bare)) {
        if (binary->getOpcode() == clang::BO_LAnd ||
            binary->getOpcode() == clang::BO_LOr) {
            const Sym after_lhs =
                orderChildExpr(binary->getLHS(), points.start);
            addEval(after_lhs, points.mid);
            const Sym after_rhs = orderChildExpr(binary->getRHS(), after_lhs);
            addEval(after_rhs, points.mid);
            return;
        }
        chain({binary->getLHS(), binary->getRHS()});
        return;
    }
    if (const auto *call = clang::dyn_cast<clang::CallExpr>(bare)) {
        Sym current = orderChildExpr(call->getCallee(), points.start);
        for (const clang::Expr *arg : call->arguments()) {
            current = orderChildExpr(arg, current);
        }
        addEval(current, points.mid);
        return;
    }
    if (const auto *member = clang::dyn_cast<clang::MemberExpr>(bare)) {
        chain({member->getBase()});
        return;
    }
    if (const auto *subscript =
            clang::dyn_cast<clang::ArraySubscriptExpr>(bare)) {
        chain({subscript->getBase(), subscript->getIdx()});
        return;
    }
    if (const auto *unary = clang::dyn_cast<clang::UnaryOperator>(bare)) {
        chain({unary->getSubExpr()});
        return;
    }
    if (const auto *cast = clang::dyn_cast<clang::CastExpr>(bare)) {
        chain({cast->getSubExpr()});
        return;
    }
    if (const auto *conditional =
            clang::dyn_cast<clang::ConditionalOperator>(bare)) {
        const Sym after_cond =
            orderChildExpr(conditional->getCond(), points.start);
        const Sym yes_last =
            orderChildExpr(conditional->getTrueExpr(), after_cond);
        const Sym no_last =
            orderChildExpr(conditional->getFalseExpr(), after_cond);
        addEval(yes_last, points.mid);
        addEval(no_last, points.mid);
        return;
    }
    if (const auto *conditional =
            clang::dyn_cast<clang::BinaryConditionalOperator>(bare)) {
        const Sym after_cond =
            orderChildExpr(conditional->getCond(), points.start);
        addEval(after_cond, points.mid);
        const Sym no_last =
            orderChildExpr(conditional->getFalseExpr(), after_cond);
        addEval(no_last, points.mid);
        return;
    }
    if (const auto *list = clang::dyn_cast<clang::InitListExpr>(bare)) {
        const clang::InitListExpr *form = list;
        if (const clang::InitListExpr *semantic = list->getSemanticForm()) {
            form = semantic;
        }
        Sym current = points.start;
        for (const clang::Expr *element : form->inits()) {
            current = orderInitializerTree(element, current);
        }
        addEval(current, points.mid);
        return;
    }
    if (const auto *literal =
            clang::dyn_cast<clang::CompoundLiteralExpr>(bare)) {
        const Sym last =
            orderInitializerTree(literal->getInitializer(), points.start);
        addEval(last, points.mid);
        return;
    }
    if (const auto *selection =
            clang::dyn_cast<clang::GenericSelectionExpr>(bare)) {
        chain({selection->getResultExpr()});
        return;
    }
    if (const auto *constant = clang::dyn_cast<clang::ConstantExpr>(bare)) {
        chain({constant->getSubExpr()});
        return;
    }
    if (const auto *trait =
            clang::dyn_cast<clang::UnaryExprOrTypeTraitExpr>(bare)) {
        if (!trait->isArgumentType()) {
            chain({trait->getArgumentExpr()});
            return;
        }
    }
    chain({});
}

void FactExtractorVisitor::orderStmt(const clang::Stmt *stmt) {
    if (stmt == nullptr) {
        return;
    }
    if (const auto *decl_stmt = clang::dyn_cast<clang::DeclStmt>(stmt)) {
        for (const clang::Decl *decl : decl_stmt->decls()) {
            const auto *vd = clang::dyn_cast<clang::VarDecl>(decl);
            if (vd == nullptr || !vd->hasInit()) {
                continue;
            }
            const auto found = declarator_pts.find(vd);
            if (found == declarator_pts.end()) {
                continue;
            }
            const Points &points = found->second;
            const Sym last = orderInitializerTree(vd->getInit(), points.start);
            addEval(last, points.mid);
        }
        return;
    }
    if (const auto *ret = clang::dyn_cast<clang::ReturnStmt>(stmt)) {
        if (const clang::Expr *value = ret->getRetValue()) {
            const Points *points = lookupPoints(ret);
            if (points == nullptr) {
                orderExpr(value);
            } else {
                const Sym last = orderInitializerTree(value, points->start);
                addEval(last, points->mid);
            }
        }
        return;
    }
    if (const auto *expr = clang::dyn_cast<clang::Expr>(stmt)) {
        orderExpr(expr);
        return;
    }
    for (const clang::Stmt *child : stmt->children()) {
        orderStmt(child);
    }
}

void FactExtractorVisitor::emitEvalOrder(const clang::FunctionDecl *fd) {
    ordered_exprs.clear();
    orderStmt(fd->getBody());
}

void FactExtractorVisitor::fail(Sym point, std::string_view reason) {
    if (point < 0) {
        point =
            interner.freshen("point:extract:" + std::to_string(++point_seq));
        facts.point.push_back({point});
        facts.point_phase.push_back({point, interner.intern("mid")});
    }
    facts.extract_failure.push_back(
        {point, interner.intern(std::string(reason))});
}

void FactExtractorVisitor::fail(const Stmt *stmt, std::string_view reason) {
    fail(stmt == nullptr ? -1 : mintPoints(stmt).mid, reason);
}

void FactExtractorVisitor::contractFailure(const PendingAnnotation &entry,
                                           std::string_view name) {
    const std::string text =
        name.empty() && entry.fn != nullptr ? entry.fn->getNameAsString()
                                            : std::string(name);
    facts.invalid_lifetime_bound.push_back(
        {entry.point, interner.intern(text)});
}

void FactExtractorVisitor::effectFailure(const PendingAnnotation &entry,
                                         std::string_view name) {
    const std::string text =
        name.empty() && entry.fn != nullptr ? entry.fn->getNameAsString()
                                            : std::string(name);
    facts.invalid_effect.push_back({entry.point, interner.intern(text)});
}

namespace {

std::string sourceText(clang::ASTContext &context, const clang::Expr *expr) {
    return clang::Lexer::getSourceText(
               clang::CharSourceRange::getTokenRange(expr->getSourceRange()),
               context.getSourceManager(), context.getLangOpts())
        .str();
}

} // namespace

Sym FactExtractorVisitor::emitCast(Sym source, const clang::CastExpr *cast) {
    const Sym value = freshValue("cast");
    facts.value_cast.push_back({value, source,
                                interner.intern(cast->getCastKindName()),
                                typeSym(cast->getType())});
    clang::TypeSourceInfo *written = nullptr;
    if (const auto *explicit_cast =
            clang::dyn_cast<clang::ExplicitCastExpr>(cast)) {
        written = explicit_cast->getTypeInfoAsWritten();
    }
    emitTypeEntity(value, cast->getType(), mintPoints(cast).start, "", written);
    return value;
}

Sym FactExtractorVisitor::valueOfExpr(const clang::Expr *expr) {
    if (expr == nullptr) {
        return unknownValue(-1);
    }
    if (const auto found = expr_values.find(expr); found != expr_values.end()) {
        return found->second;
    }
    const Points points = mintPoints(expr);
    const Sym value = decodeExpr(expr, points);
    expr_values[expr] = value;
    return value;
}

Sym FactExtractorVisitor::decodeExpr(const clang::Expr *expr,
                                     const Points &points) {
    if (expr == nullptr) {
        const Sym value = unknownValue(points.mid);
        facts.value_point.push_back({value, points.mid});
        return value;
    }
    const clang::Expr *e = expr->IgnoreParens();
    Sym value = -1;

    if (const auto *paren = clang::dyn_cast<clang::ParenExpr>(e)) {
        linkChild(paren->getSubExpr(), points.start);
        value = valueOfExpr(paren->getSubExpr());
    } else if (const auto *constant = clang::dyn_cast<clang::ConstantExpr>(e)) {
        linkChild(constant->getSubExpr(), points.start);
        value = valueOfExpr(constant->getSubExpr());
    } else if (const auto *reference = clang::dyn_cast<clang::DeclRefExpr>(e)) {
        const clang::ValueDecl *decl = reference->getDecl();
        if (const auto *vd = clang::dyn_cast<VarDecl>(decl)) {
            const Sym place = placeForVar(vd);
            value = freshValue("read");
            emitLoad(points.mid, place, value);
        } else if (const auto *fd = clang::dyn_cast<FunctionDecl>(decl)) {
            if (fd->isImplicit() &&
                handled_implicit.insert(fd->getCanonicalDecl()).second) {
                handleFunction(fd);
            }
            value = freshValue("function");
            facts.value_addr.push_back({value, functionSym(fd), points.start});
            facts.value_fn.push_back({value, functionSym(fd)});
        } else if (const auto *constant_decl =
                       clang::dyn_cast<clang::EnumConstantDecl>(decl)) {
            value = constValue("enum");
            facts.value_literal.push_back(
                {value, interner.intern(constant_decl->getNameAsString())});
        } else {
            value = unknownValue(points.mid);
        }
    } else if (const auto *member = clang::dyn_cast<clang::MemberExpr>(e)) {
        const Sym place = placeOfExpr(member);
        if (place < 0 && !member->isArrow()) {
            const clang::CallExpr *call = directRecordCall(member->getBase());
            if (call != nullptr && call->getType()->isRecordType() &&
                typeContainsPointer(call->getType())) {
                fail(points.mid, "member access on a temporary record result");
            }
        }
        value = place >= 0 ? freshValue("read") : unknownValue(points.mid);
        if (place >= 0) {
            emitLoad(points.mid, place, value);
        }
        if (member->isArrow()) {
            emitOperand(value, points.start, member->getBase(), 0);
        } else {
            linkChild(member->getBase(), points.start);
        }
    } else if (const auto *subscript =
                   clang::dyn_cast<clang::ArraySubscriptExpr>(e)) {
        const Sym place = placeOfExpr(subscript);
        value = place >= 0 ? freshValue("read") : unknownValue(points.mid);
        if (place >= 0) {
            emitLoad(points.mid, place, value);
        }
        emitOperand(value, points.start, subscript->getBase(), 0);
        emitOperand(value, points.start, subscript->getIdx(), 1);
        facts.sequencing.push_back({value, interner.intern("unsequenced")});
    } else if (const auto *unary = clang::dyn_cast<clang::UnaryOperator>(e)) {
        const clang::UnaryOperatorKind opcode = unary->getOpcode();
        if (opcode == clang::UO_AddrOf) {
            const clang::Expr *operand =
                unary->getSubExpr()->IgnoreParenImpCasts();
            if (const auto *deref =
                    clang::dyn_cast<clang::UnaryOperator>(operand);
                deref != nullptr && deref->getOpcode() == clang::UO_Deref) {
                value = valueOfExpr(deref->getSubExpr());
            } else if (const auto *reference =
                           clang::dyn_cast<clang::DeclRefExpr>(operand);
                       reference != nullptr &&
                       clang::isa<FunctionDecl>(reference->getDecl())) {
                value = freshValue("function");
                facts.value_addr.push_back(
                    {value,
                     functionSym(
                         clang::cast<FunctionDecl>(reference->getDecl())),
                     points.start});
            } else {
                const Sym place = placeOfExpr(operand);
                if (place >= 0) {
                    value = freshValue("address");
                    facts.value_addr.push_back({value, place, points.start});
                } else {
                    value = unknownValue(points.mid);
                }
                linkChild(operand, points.start);
            }
        } else if (opcode == clang::UO_Deref) {
            const Sym place = placeOfExpr(unary);
            value = place >= 0 ? freshValue("read") : unknownValue(points.mid);
            if (place >= 0) {
                emitLoad(points.mid, place, value);
            }
            emitOperand(value, points.start, unary->getSubExpr(), 0);
        } else if (unary->isIncrementDecrementOp()) {
            const Sym place = placeOfExpr(unary->getSubExpr());
            const Sym old = valueOfExpr(unary->getSubExpr());
            value = freshValue("incdec");
            if (place >= 0) {
                emitStore(points.mid, place, value);
            }
            if (unary->getSubExpr()->getType()->isPointerType()) {
                emitArith(value, old, constValue("integer"),
                          clang::UnaryOperator::getOpcodeStr(opcode).str());
            } else {
                facts.value_const.push_back(
                    {value, interner.intern("integer")});
            }
            emitOperand(value, points.start, unary->getSubExpr(), 0);
            facts.sequencing.push_back({value, interner.intern("sequenced")});
            if (unary->isPostfix()) {
                const Sym post = value;
                value = old;
                (void)post;
            }
        } else {
            const Sym operand = valueOfExpr(unary->getSubExpr());
            value = freshValue("unary");
            emitArith(value, operand, constValue("integer"),
                      clang::UnaryOperator::getOpcodeStr(opcode).str());
            emitOperand(value, points.start, unary->getSubExpr(), 0);
            facts.sequencing.push_back({value, interner.intern("sequenced")});
        }
    } else if (const auto *binary = clang::dyn_cast<clang::BinaryOperator>(e)) {
        const clang::BinaryOperatorKind opcode = binary->getOpcode();
        if (binary->isAssignmentOp()) {
            const clang::Expr *lhs = binary->getLHS();
            const Sym place = placeOfExpr(lhs);
            evaluateLvalue(lhs);
            if (opcode == clang::BO_Assign) {
                const Sym rhs = valueOfExpr(binary->getRHS());
                value = rhs;
                if (place >= 0 && binary->getType()->isRecordType() &&
                    typeContainsPointer(binary->getType())) {
                    const Sym source = placeOfExpr(binary->getRHS());
                    if (source >= 0) {
                        emitAggregateTransfer(place, source, binary->getType(),
                                              points.mid, false);
                    } else {
                        const clang::CallExpr *call =
                            directRecordCall(binary->getRHS());
                        if (call == nullptr) {
                            call = recordValueSourceCall(binary->getRHS());
                        }
                        bool handled = false;
                        if (call != nullptr) {
                            const auto found = call_invocations.find(call);
                            if (found != call_invocations.end()) {
                                emitRecordCallFieldValues(
                                    place, binary->getType(), found->second,
                                    points.mid, false);
                                handled = true;
                            }
                        }
                        if (!handled && typeContainsOwner(binary->getType())) {
                            fail(points.mid,
                                 "record assignment with an owner field is not"
                                 " a direct call");
                        }
                    }
                }
                if (place >= 0) {
                    const Sym result = freshValue("assign-result");
                    facts.assign_value.push_back(
                        {result, points.mid, place, rhs});
                    emitStore(points.mid, place, result);
                    value = result;
                }
                linkChild(lhs, points.start);
                emitOperand(value, points.start, binary->getRHS(), 1);
            } else {
                const Sym old = valueOfExpr(lhs);
                const Sym rhs = valueOfExpr(binary->getRHS());
                value = freshValue("compound");
                facts.value_const.push_back(
                    {value, interner.intern("integer")});
                emitArith(value, old, rhs, binary->getOpcodeStr().str());
                if (place >= 0) {
                    emitStore(points.mid, place, value);
                }
                emitOperand(value, points.start, lhs, 0);
                emitOperand(value, points.start, binary->getRHS(), 1);
            }
            facts.sequencing.push_back({value, interner.intern("sequenced")});
        } else if (opcode == clang::BO_Comma) {
            valueOfExpr(binary->getLHS());
            scanDiscardedValue(binary->getLHS(), points.mid);
            value = valueOfExpr(binary->getRHS());
        } else {
            const Sym lhs = valueOfExpr(binary->getLHS());
            const Sym rhs = valueOfExpr(binary->getRHS());
            value = freshValue("binary");
            if (opcode == clang::BO_LAnd || opcode == clang::BO_LOr) {
                facts.value_const.push_back(
                    {value, interner.intern("integer")});
                facts.sequencing.push_back(
                    {value, interner.intern("short_circuit")});
            } else {
                emitArith(value, lhs, rhs, binary->getOpcodeStr().str());
                facts.sequencing.push_back(
                    {value, interner.intern("unsequenced")});
            }
            emitOperand(value, points.start, binary->getLHS(), 0);
            emitOperand(value, points.start, binary->getRHS(), 1);
        }
    } else if (const auto *call = clang::dyn_cast<clang::CallExpr>(e)) {
        const Sym invocation = freshValue("call");
        facts.value_point.push_back({invocation, points.mid});
        const FunctionDecl *direct = call->getDirectCallee();
        if (direct != nullptr) {
            const std::string name = direct->getNameAsString();
            if (deniedBuiltin(name)) {
                fail(points.mid, "unsupported builtin " + name);
            }
            if (contextSwitchFunction(name) ||
                direct->hasAttr<clang::ReturnsTwiceAttr>()) {
                fail(points.mid, "context switch function " + name);
            }
            if (name == "__builtin_unreachable" || name == "__builtin_trap") {
                facts.fn_allowed_builtin.push_back({functionSym(direct)});
                facts.call_noreturn.push_back({invocation});
            }
            if (direct->isNoReturn()) {
                facts.call_noreturn.push_back({invocation});
            }
            if (direct->isImplicit() &&
                handled_implicit.insert(direct->getCanonicalDecl()).second) {
                handleFunction(direct);
            }
            facts.fn_call.push_back(
                {invocation, functionSym(direct), points.start});
        } else {
            facts.indirect_call.push_back({invocation, points.start});
            fail(points.start, "call through a function pointer");
            valueOfExpr(call->getCallee());
        }
        facts.sequencing.push_back(
            {invocation, interner.intern("unsequenced")});
        const unsigned fixed_params =
            direct != nullptr ? direct->getNumParams() : 0;
        const bool variadic = direct != nullptr && direct->isVariadic();
        for (unsigned i = 0; i < call->getNumArgs(); ++i) {
            const clang::Expr *arg = call->getArg(i);
            const Sym arg_value = valueOfExpr(arg);
            const Sym index = argIndexSym(interner, i);
            facts.call_arg.push_back({invocation, index, arg_value});
            if (variadic && i >= fixed_params) {
                facts.call_vararg.push_back({invocation, index});
            }
            facts.operand.push_back({invocation, arg_value, index});
            const clang::Expr *stripped = arg->IgnoreParenImpCasts();
            Sym arg_place = placeOfExpr(arg);
            bool address_of = false;
            if (const auto *address =
                    clang::dyn_cast<clang::UnaryOperator>(stripped);
                address != nullptr &&
                address->getOpcode() == clang::UO_AddrOf) {
                address_of = true;
                arg_place = placeOfExpr(address->getSubExpr());
                facts.call_arg_address.push_back({invocation, index});
                if (arg_place >= 0) {
                    facts.call_store_place.push_back(
                        {invocation, index, arg_place});
                    facts.call_init_value.push_back(
                        {invocation, index, freshValue("init-store")});
                }
            }
            if (!address_of) {
                facts.call_arg_nonaddress.push_back({invocation, index});
            }
            if (arg_place >= 0) {
                facts.call_arg_place.push_back({invocation, index, arg_place});
            }
            if (!address_of && arg_place >= 0 &&
                stripped->getType()->isPointerType()) {
                const clang::QualType pointee =
                    stripped->getType()->getPointeeType();
                const Sym deref = pointerPlace(arg_place, pointee);
                materializeFields(deref, pointee);
            }
            if (address_of && arg_place >= 0) {
                materializeFields(arg_place, arg->getType()->getPointeeType());
            }
            if (!address_of && arg_place >= 0 &&
                arg->getType()->isRecordType()) {
                materializeFields(arg_place, arg->getType());
            }
            linkChild(arg, points.start);
        }
        value = freshValue("call-result");
        facts.value_call.push_back({value, invocation});
        call_invocations[call] = invocation;
    } else if (const auto *cast = clang::dyn_cast<clang::CastExpr>(e)) {
        const clang::Expr *sub = cast->getSubExpr();
        linkChild(sub, points.start);
        switch (cast->getCastKind()) {
        case clang::CK_ArrayToPointerDecay: {
            const Sym place = placeOfExpr(sub);
            value = freshValue("decay");
            if (place >= 0) {
                facts.value_decay.push_back({value, place, points.start});
            }
            break;
        }
        case clang::CK_FunctionToPointerDecay: {
            const Sym place = placeOfExpr(sub);
            value = freshValue("function");
            if (place >= 0) {
                facts.value_addr.push_back({value, place, points.start});
            }
            if (const auto *reference = clang::dyn_cast<clang::DeclRefExpr>(
                    sub->IgnoreParenImpCasts())) {
                if (const auto *fd = clang::dyn_cast<clang::FunctionDecl>(
                        reference->getDecl())) {
                    facts.value_fn.push_back({value, functionSym(fd)});
                }
            }
            break;
        }
        case clang::CK_NullToPointer:
            value = constValue("null");
            break;
        case clang::CK_NoOp:
            if (clang::isa<clang::ExplicitCastExpr>(cast) &&
                cast->getType()->isPointerType()) {
                value = emitCast(valueOfExpr(sub), cast);
            } else {
                value = valueOfExpr(sub);
            }
            break;
        case clang::CK_LValueToRValue:
            if (cast->getType()->isRecordType() ||
                cast->getType()->isArrayType()) {
                const Sym place = placeOfExpr(sub);
                value = place >= 0 ? freshValue("copy") : valueOfExpr(sub);
                if (place >= 0) {
                    emitLoad(points.mid, place, value);
                }
            } else {
                value = valueOfExpr(sub);
            }
            break;
        case clang::CK_ToVoid:
            valueOfExpr(sub);
            scanDiscardedValue(sub, points.mid);
            value = freshValue("void");
            break;
        default: {
            const Sym source = valueOfExpr(sub);
            value = emitCast(source, cast);
            break;
        }
        }
    } else if (const auto *conditional =
                   clang::dyn_cast<clang::ConditionalOperator>(e)) {
        const Sym cond = valueOfExpr(conditional->getCond());
        const Sym yes = valueOfExpr(conditional->getTrueExpr());
        const Sym no = valueOfExpr(conditional->getFalseExpr());
        value = freshValue("select");
        facts.value_select.push_back({value, cond, yes, no});
        facts.sequencing.push_back({value, interner.intern("short_circuit")});
        emitOperand(value, points.start, conditional->getCond(), 0);
        emitOperand(value, points.start, conditional->getTrueExpr(), 1);
        emitOperand(value, points.start, conditional->getFalseExpr(), 2);
    } else if (const auto *conditional =
                   clang::dyn_cast<clang::BinaryConditionalOperator>(e)) {
        const Sym cond = valueOfExpr(conditional->getCond());
        const Sym common = valueOfExpr(conditional->getCommon());
        const Sym no = valueOfExpr(conditional->getFalseExpr());
        value = freshValue("select");
        facts.value_select.push_back({value, cond, common, no});
        facts.sequencing.push_back({value, interner.intern("short_circuit")});
    } else if (const auto *selection =
                   clang::dyn_cast<clang::GenericSelectionExpr>(e)) {
        value = valueOfExpr(selection->getResultExpr());
    } else if (const auto *trait =
                   clang::dyn_cast<clang::UnaryExprOrTypeTraitExpr>(e)) {
        if (trait->getKind() == clang::UETT_SizeOf) {
            if (trait->isArgumentType()) {
                const clang::QualType type = trait->getArgumentType();
                if (typeIsVla(type)) {
                    emitVlaSizeEvents(type, points.start);
                }
                value = freshValue("sizeof");
                facts.value_sizeof.push_back({value, typeSym(type)});
            } else {
                const clang::Expr *argument = trait->getArgumentExpr();
                if (argument != nullptr && typeIsVla(argument->getType())) {
                    valueOfExpr(argument);
                }
                value = freshValue("sizeof");
                facts.value_sizeof.push_back(
                    {value,
                     typeSym(argument == nullptr ? trait->getType()
                                                 : argument->getType())});
            }
        } else {
            value = freshValue("alignof");
            facts.value_const.push_back({value, interner.intern("integer")});
        }
    } else if (clang::isa<clang::OffsetOfExpr>(e)) {
        value = freshValue("offsetof");
        facts.value_const.push_back({value, interner.intern("integer")});
        facts.value_literal.push_back(
            {value, interner.intern(sourceText(context, e))});
    } else if (const auto *list = clang::dyn_cast<clang::InitListExpr>(e)) {
        value = freshValue("initlist");
        for (unsigned i = 0; i < list->getNumInits(); ++i) {
            const clang::Expr *element = list->getInit(i);
            if (element != nullptr) {
                valueOfExpr(element);
            }
        }
    } else if (const auto *literal =
                   clang::dyn_cast<clang::CompoundLiteralExpr>(e)) {
        const Sym place = compoundPlace(literal);
        value = freshValue("address");
        facts.value_addr.push_back({value, place, points.start});
    } else if (const auto *string = clang::dyn_cast<clang::StringLiteral>(e)) {
        const Sym place = stringPlace(string);
        value = freshValue("string");
        facts.value_addr.push_back({value, place, points.start});
        facts.value_literal.push_back(
            {value, interner.intern(string->getBytes().str())});
    } else if (const auto *predefined =
                   clang::dyn_cast<clang::PredefinedExpr>(e)) {
        const clang::StringLiteral *name = predefined->getFunctionName();
        if (name == nullptr) {
            value = unknownValue(points.mid);
        } else {
            const Sym place = stringPlace(name);
            value = freshValue("string");
            facts.value_addr.push_back({value, place, points.start});
        }
    } else if (const auto *integer =
                   clang::dyn_cast<clang::IntegerLiteral>(e)) {
        value = freshValue("integer");
        facts.value_const.push_back({value, interner.intern("integer")});
        facts.value_literal.push_back(
            {value, interner.intern(apIntToString(integer->getValue()))});
    } else if (const auto *character =
                   clang::dyn_cast<clang::CharacterLiteral>(e)) {
        value = freshValue("character");
        facts.value_const.push_back({value, interner.intern("integer")});
        facts.value_literal.push_back(
            {value, interner.intern(std::to_string(character->getValue()))});
    } else if (clang::isa<clang::FloatingLiteral>(e)) {
        value = freshValue("floating");
        facts.value_const.push_back({value, interner.intern("floating")});
        facts.value_literal.push_back(
            {value, interner.intern(sourceText(context, e))});
    } else if (clang::isa<clang::GNUNullExpr>(e) ||
               clang::isa<clang::CXXNullPtrLiteralExpr>(e)) {
        value = constValue("null");
    } else if (clang::isa<clang::ImplicitValueInitExpr>(e)) {
        value = constValue("zero");
    } else if (const auto *choose = clang::dyn_cast<clang::ChooseExpr>(e)) {
        value = valueOfExpr(choose->getChosenSubExpr());
    } else if (const auto *opaque =
                   clang::dyn_cast<clang::OpaqueValueExpr>(e)) {
        value = opaque->getSourceExpr() != nullptr
                    ? valueOfExpr(opaque->getSourceExpr())
                    : unknownValue(points.mid);
    } else if (const auto *designated =
                   clang::dyn_cast<clang::DesignatedInitExpr>(e)) {
        value = valueOfExpr(designated->getInit());
    } else if (clang::isa<clang::VAArgExpr>(e) ||
               clang::isa<clang::StmtExpr>(e) ||
               clang::isa<clang::AddrLabelExpr>(e) ||
               clang::isa<clang::AtomicExpr>(e)) {
        fail(points.mid,
             std::string("unsupported expression ") + e->getStmtClassName());
        value = unknownValue(points.mid);
    } else if (const auto *recovery =
                   clang::dyn_cast<clang::RecoveryExpr>(e)) {
        for (const clang::Expr *sub : recovery->subExpressions()) {
            if (sub != nullptr) {
                valueOfExpr(sub);
            }
        }
        value = unknownValue(points.mid);
    } else {
        fail(points.mid,
             std::string("unsupported expression ") + e->getStmtClassName());
        value = unknownValue(points.mid);
    }

    if (value < 0) {
        value = unknownValue(points.mid);
    }
    facts.value_point.push_back({value, points.mid});
    // These are reported when we decode the expression, so ignore it here
    if (!expr->containsErrors()) {
        emitValueType(value, expr->getType());
        emitValueRegions(value, expr->getType());
    }
    if (expr->getType()->isRecordType() && !expr->isLValue() &&
        typeContainsArrayMember(expr->getType())) {
        const Sym temporary = temporaryForExpr(expr);
        facts.value_temp.push_back({value, temporary});
    }
    if (expr == e && clang::isa<clang::CallExpr>(e) &&
        expr->getType()->isPointerType()) {
        const Sym temporary = temporaryPlace(expr->getType(), expr);
        facts.value_temp.push_back({value, temporary});
    }
    return value;
}

void FactExtractorVisitor::collectAnnotations(const clang::Decl *decl,
                                              Sym entity,
                                              const FunctionDecl *fn,
                                              Sym point) {
    if (!annotated_decls.insert(decl).second) {
        return;
    }
    const bool system = provenance(decl) == "system";
    for (const clang::Attr *attr : decl->attrs()) {
        if (const auto *annotation =
                clang::dyn_cast<clang::AnnotateAttr>(attr)) {
            const std::string text = annotation->getAnnotation().str();
            if (!text.starts_with("bc_")) {
                if (!system) {
                    fail(point, "unknown annotation " + text);
                }
                continue;
            }
            facts.entity_annotation.push_back({entity, interner.intern(text)});
            if (text == "bc_init") {
                if (clang::isa<VarDecl>(decl)) {
                    facts.assume_init.push_back({entity});
                } else if (!system) {
                    fail(point, "ASSUME_INIT on a non-object");
                }
            } else if (text == "bc_trust") {
                const auto *function = clang::dyn_cast<FunctionDecl>(decl);
                if (function == nullptr || fn == nullptr) {
                    if (!system) {
                        fail(point, "TRUST on a non-function");
                    }
                } else if (!function->doesThisDeclarationHaveABody()) {
                    facts.fn_trust.push_back({entity});
                } else {
                    TrustBodyScan scan;
                    scan.TraverseStmt(function->getBody());
                    if (scan.hidden) {
                        if (!system) {
                            fail(point, "trusted body declares hidden state");
                        }
                    } else {
                        facts.fn_trust.push_back({entity});
                    }
                }
            } else if (text == "bc_enters" || text == "bc_exits") {
                if (fn == nullptr ||
                    !clang::isa<clang::FunctionDecl>(decl)) {
                    if (!system) {
                        fail(point, "entry or exit effect on a non-function " +
                                        text);
                    }
                } else if (text == "bc_enters") {
                    facts.fn_enters.push_back({entity});
                } else {
                    facts.fn_exits.push_back({entity});
                }
            } else if (text == "bc_destroy" ||
                       text.starts_with("bc_globals(")) {
                if (fn == nullptr || !clang::isa<FunctionDecl>(decl)) {
                    if (!system) {
                        fail(point,
                             "function annotation on a non-function " + text);
                    }
                } else {
                    pending.push_back({decl, entity, fn, point, text});
                }
            } else if (text.starts_with("bc_lifetime_bound(")) {
                if (fn == nullptr || !clang::isa<clang::ParmVarDecl>(decl)) {
                    if (!system) {
                        facts.invalid_lifetime_bound.push_back(
                            {point, interner.intern(text)});
                    }
                } else {
                    pending.push_back({decl, entity, fn, point, text});
                }
            } else if (text.starts_with("bc_out(") ||
                       text.starts_with("bc_init(") ||
                       text.starts_with("bc_may_init(") ||
                       text.starts_with("bc_retain(") ||
                       text.starts_with("bc_invoke(") ||
                       text.starts_with("bc_invalidate(") ||
                       text.starts_with("bc_byte_copy(") ||
                       text.starts_with("bc_byte_fill(")) {
                if (fn == nullptr || !clang::isa<FunctionDecl>(decl)) {
                    if (!system) {
                        fail(point, "contract clause on a non-function " + text);
                    }
                } else {
                    pending.push_back({decl, entity, fn, point, text});
                }
            } else if (roleFromTag(text) == nullptr) {
                if (!system) {
                    fail(point, "unknown annotation " + text);
                }
            }
            continue;
        }
        if (clang::isa<clang::AnnotateTypeAttr>(attr)) {
            continue;
        }
        if (!system) {
            checkAttributes(decl, entity, attr, point);
        }
        if (clang::isa<clang::LifetimeBoundAttr>(attr) && fn != nullptr) {
            pending.push_back(
                {decl, entity, fn, point, "bc_lifetime_bound(return)"});
        }
    }
}

void FactExtractorVisitor::checkAttributes(const clang::Decl *decl, Sym entity,
                                           const clang::Attr *attr, Sym point) {
    (void)entity;
    switch (attr->getKind()) {
    case clang::attr::Constructor:
    case clang::attr::Destructor:
    case clang::attr::InitPriority: {
        const auto *named = clang::dyn_cast_or_null<clang::NamedDecl>(decl);
        const std::string name =
            named == nullptr ? std::string("function")
                             : named->getNameAsString();
        facts.banned_declaration.push_back(
            {point, interner.intern(name)});
        return;
    }
    case clang::attr::Annotate:
    case clang::attr::AnnotateType:
    case clang::attr::Deprecated:
    case clang::attr::WarnUnusedResult:
    case clang::attr::FallThrough:
    case clang::attr::NoReturn:
    case clang::attr::CXX11NoReturn:
    case clang::attr::C11NoReturn:
    case clang::attr::LifetimeBound:
    case clang::attr::Unused:
    case clang::attr::Aligned:
    case clang::attr::Restrict:
    case clang::attr::Builtin:
    case clang::attr::AllocSize:
    case clang::attr::AllocAlign:
    case clang::attr::NonNull:
    case clang::attr::NoThrow:
    case clang::attr::Pure:
    case clang::attr::Const:
    case clang::attr::Leaf:
    case clang::attr::Cold:
    case clang::attr::ReturnsNonNull:
    case clang::attr::Format:
    case clang::attr::AsmLabel:
        return;
    default:
        break;
    }
    const std::string spelling = llvm::StringRef(attr->getSpelling()).str();
    if (spelling.find("unsequenced") != std::string::npos ||
        spelling.find("reproducible") != std::string::npos) {
        return;
    }
    fail(point, "unsupported attribute " + spelling);
}

void FactExtractorVisitor::parseLifetimeBound(const PendingAnnotation &entry) {
    std::string inner;
    if (!parseWrapped(entry.text, "bc_lifetime_bound", inner)) {
        contractFailure(entry, {});
        return;
    }
    const auto *param = clang::dyn_cast<clang::ParmVarDecl>(entry.decl);
    if (param == nullptr) {
        contractFailure(entry, {});
        return;
    }
    if (!param->getOriginalType()->isPointerType()) {
        contractFailure(entry, {});
        return;
    }
    const Sym level0 = interner.intern("level:0");
    const Sym owner_role_sym = interner.intern("owner");
    const Sym mut_borrow_role_sym = interner.intern("mut_borrow");
    const Sym param_place = placeForVar(param);
    Sym source_role = -1;
    for (const auto &role_entry : facts.pointer_role) {
        if (role_entry[0] == param_place && role_entry[1] == level0) {
            source_role = role_entry[2];
            break;
        }
    }
    if (source_role == owner_role_sym) {
        contractFailure(entry, {});
        return;
    }
    const Sym fn = functionSym(entry.fn);
    const Sym source = argIndexSym(interner, param->getFunctionScopeIndex());
    for (const std::string &target : splitTopLevel(inner, ',')) {
        if (target.empty()) {
            contractFailure(entry, {});
            continue;
        }
        const std::string name = trim(target);
        if (name == "return") {
            if (!typeHasPointer(entry.fn->getReturnType())) {
                contractFailure(entry, name);
                continue;
            }
        } else if (!name.empty() && name.front() != '@') {
            const clang::ParmVarDecl *target_param = nullptr;
            for (unsigned i = 0; i < entry.fn->getNumParams(); ++i) {
                if (entry.fn->getParamDecl(i)->getNameAsString() == name) {
                    target_param = entry.fn->getParamDecl(i);
                    break;
                }
            }
            if (target_param != nullptr) {
                if (target_param == param) {
                    contractFailure(entry, name);
                    continue;
                }
                const Sym target_place = placeForVar(target_param);
                Sym target_role = -1;
                for (const auto &role_entry : facts.pointer_role) {
                    if (role_entry[0] == target_place &&
                        role_entry[1] == level0) {
                        target_role = role_entry[2];
                        break;
                    }
                }
                if (target_role != mut_borrow_role_sym) {
                    contractFailure(entry, name);
                    continue;
                }
                if (pointerDepth(target_param->getOriginalType()) > 2) {
                    contractFailure(entry, name);
                    continue;
                }
            }
        }
        const Sym resolved = resolveTarget(entry, target);
        if (resolved >= 0) {
            facts.fn_lifetime_bound.push_back({fn, source, resolved});
        }
    }
}

void FactExtractorVisitor::parseGlobals(const PendingAnnotation &entry) {
    std::string inner;
    if (!parseWrapped(entry.text, "bc_globals", inner)) {
        effectFailure(entry, {});
        return;
    }
    const Sym fn = functionSym(entry.fn);
    for (const std::string &item : splitTopLevel(inner, ',')) {
        std::string kind;
        std::string path;
        if (!parseItem(item, kind, path)) {
            effectFailure(entry, item);
            continue;
        }
        if (kind != "reads" && kind != "writes" && kind != "drops" &&
            kind != "returns") {
            effectFailure(entry, kind);
            continue;
        }
        clang::QualType resolved_type;
        const Sym place = resolveGlobalPath(entry, path, &resolved_type);
        if (place < 0) {
            continue;
        }
        const std::string trimmed = trim(path);
        if (kind == "drops" && !resolved_type.isNull() &&
            !typeHasPointer(resolved_type)) {
            effectFailure(entry, trimmed);
            continue;
        }
        facts.fn_global_effect.push_back({fn, interner.intern(kind), place});
        facts.fn_decl_global_effect.push_back(
            {fn, entry.point, interner.intern(kind), place});
        if (!trimmed.empty() && trimmed.front() == '@') {
            facts.global_var.push_back({place});
            facts.place_name.push_back(
                {place, interner.intern(trimmed.substr(1))});
        }
        if (trimmed.find("->") != std::string::npos) {
            std::size_t end = 0;
            while (end < trimmed.size() &&
                   (std::isalnum(static_cast<unsigned char>(trimmed[end])) !=
                        0 ||
                    trimmed[end] == '_' ||
                    static_cast<unsigned char>(trimmed[end]) >= 0x80)) {
                ++end;
            }
            const Sym root = resolveGlobalPath(entry, trimmed.substr(0, end));
            if (root >= 0) {
                facts.fn_global_effect.push_back(
                    {fn, interner.intern("reads"), root});
            }
        }
    }
}

void FactExtractorVisitor::parseParamClause(const PendingAnnotation &entry,
                                            std::string_view head) {
    std::string inner;
    if (!parseWrapped(entry.text, head, inner)) {
        fail(entry.point, "malformed contract clause " + entry.text);
        return;
    }
    const Sym fn = functionSym(entry.fn);
    for (const std::string &target : splitTopLevel(inner, ',')) {
        if (target.empty()) {
            fail(entry.point, "empty contract clause target");
            continue;
        }
        std::string name = target;
        std::string state = "live";
        std::string state_inner;
        if (parseItem(target, name, state_inner)) {
            if (head != "bc_init") {
                fail(entry.point, "state on a non-INIT target " + target);
                continue;
            }
            if (state_inner != "null") {
                fail(entry.point, "unknown INIT state " + state_inner);
                continue;
            }
            state = "null";
            static_cast<void>(constValue("null"));
        }
        const Sym index =
            resolveParamIndex(entry, name, head == "bc_init");
        if (index < 0) {
            continue;
        }
        if (head == "bc_out") {
            facts.fn_out.push_back({fn, index});
        } else if (head == "bc_init") {
            facts.fn_init.push_back({fn, index, interner.intern(state)});
        } else if (head == "bc_may_init") {
            facts.fn_may_init.push_back({fn, index});
        } else if (head == "bc_retain") {
            facts.fn_retain.push_back({fn, index});
        } else if (head == "bc_invoke") {
            facts.fn_invoke.push_back({fn, index});
        } else {
            facts.fn_invalidate.push_back({fn, index});
        }
    }
}

void FactExtractorVisitor::parseByteOp(const PendingAnnotation &entry,
                                       std::string_view head) {
    std::string inner;
    if (!parseWrapped(entry.text, head, inner)) {
        fail(entry.point, "malformed byte operation " + entry.text);
        return;
    }
    const std::vector<std::string> roles = splitTopLevel(inner, ',');
    const bool copy = head == "bc_byte_copy";
    if (roles.size() != 3u) {
        fail(entry.point, "malformed byte operation " + entry.text);
        return;
    }
    const char *copy_names[3] = {"dest", "src", "size"};
    const char *fill_names[3] = {"dest", "value", "size"};
    const Sym fn = functionSym(entry.fn);
    facts.fn_byte_kind.push_back(
        {fn, interner.intern(copy ? "copy" : "fill")});
    for (std::size_t i = 0; i < roles.size(); ++i) {
        const char *name = copy ? copy_names[i] : fill_names[i];
        const Sym index = resolveParamIndex(entry, roles[i], false);
        if (index < 0) {
            continue;
        }
        facts.fn_byte_arg.push_back({fn, interner.intern(name), index});
    }
}

Sym FactExtractorVisitor::resolveParamIndex(const PendingAnnotation &entry,
                                            std::string_view target,
                                            bool allow_return) {
    const std::string name = trim(target);
    if (allow_return && name == "return") {
        return interner.intern("return");
    }
    const bool digits =
        !name.empty() && std::all_of(name.begin(), name.end(),
                                     [](unsigned char c) {
                                         return std::isdigit(c) != 0;
                                     });
    if (digits) {
        std::size_t index = 0;
        for (const char c : name) {
            index = index * 10 + static_cast<std::size_t>(c - '0');
            if (index > entry.fn->getNumParams()) {
                break;
            }
        }
        if (index >= entry.fn->getNumParams()) {
            fail(entry.point, "parameter index out of range " + name);
            return -1;
        }
        return argIndexSym(interner, index);
    }
    for (unsigned i = 0; i < entry.fn->getNumParams(); ++i) {
        if (entry.fn->getParamDecl(i)->getNameAsString() == name) {
            return argIndexSym(interner, i);
        }
    }
    fail(entry.point, "unknown parameter " + name);
    return -1;
}

Sym FactExtractorVisitor::resolveTarget(const PendingAnnotation &entry,
                                        std::string_view target) {
    const std::string name = trim(target);
    if (name == "return") {
        return interner.intern("return");
    }
    if (!name.empty() && name.front() == '@') {
        return interner.intern("pseudo:" + name.substr(1));
    }
    if (name.empty() || name.front() == '@') {
        contractFailure(entry, name);
        return -1;
    }
    for (unsigned i = 0; i < entry.fn->getNumParams(); ++i) {
        if (entry.fn->getParamDecl(i)->getNameAsString() == name) {
            return argIndexSym(interner, i);
        }
    }
    const Sym fn = functionSym(entry.fn);
    if (const auto function_names = static_names.find(fn);
        function_names != static_names.end()) {
        if (const auto found = function_names->second.find(name);
            found != function_names->second.end()) {
            return found->second.place;
        }
    }
    if (const auto found = global_names.find(name);
        found != global_names.end()) {
        return found->second.place;
    }
    contractFailure(entry, name);
    return -1;
}

namespace {

bool identifierPart(unsigned char c) {
    return std::isalnum(c) != 0 || c == '_' || c >= 0x80;
}

} // namespace

const clang::NamedDecl *
FactExtractorVisitor::findMember(const clang::RecordDecl *record,
                                 std::string_view name) const {
    if (record == nullptr) {
        return nullptr;
    }
    clang::IdentifierInfo &identifier =
        context.Idents.get(llvm::StringRef(name));
    const clang::DeclarationName decl_name(&identifier);
    for (const clang::NamedDecl *member : record->lookup(decl_name)) {
        if (clang::isa<clang::FieldDecl>(member) ||
            clang::isa<clang::IndirectFieldDecl>(member)) {
            return member;
        }
    }
    return nullptr;
}

Sym FactExtractorVisitor::resolveGlobalPath(const PendingAnnotation &entry,
                                            std::string_view path,
                                            clang::QualType *out_type) {
    const std::string text = trim(path);
    if (!text.empty() && text.front() == '@') {
        std::size_t end = 1;
        while (end < text.size() &&
               (std::isalnum(static_cast<unsigned char>(text[end])) != 0 ||
                text[end] == '_' ||
                static_cast<unsigned char>(text[end]) >= 0x80)) {
            ++end;
        }
        if (end == 1 || end != text.size()) {
            effectFailure(entry, text);
            return -1;
        }
        return interner.intern("pseudo:" + text.substr(1));
    }
    std::size_t cursor = 0;
    while (cursor < text.size() &&
           identifierPart(static_cast<unsigned char>(text[cursor]))) {
        ++cursor;
    }
    if (cursor == 0) {
        effectFailure(entry, text);
        return -1;
    }
    const std::string root = text.substr(0, cursor);
    GlobalInfo info;
    bool found = false;
    const Sym fn = functionSym(entry.fn);
    if (const auto function_names = static_names.find(fn);
        function_names != static_names.end()) {
        if (const auto local = function_names->second.find(root);
            local != function_names->second.end()) {
            info = local->second;
            found = true;
        }
    }
    if (!found) {
        if (const auto global = global_names.find(root);
            global != global_names.end()) {
            info = global->second;
            found = true;
        }
    }
    if (!found) {
        effectFailure(entry, root);
        return -1;
    }
    Sym place = info.place;
    clang::QualType type = info.type;
    while (cursor < text.size()) {
        if (text[cursor] == '.') {
            ++cursor;
            const std::size_t begin = cursor;
            while (cursor < text.size() &&
                   identifierPart(static_cast<unsigned char>(text[cursor]))) {
                ++cursor;
            }
            if (begin == cursor) {
                effectFailure(entry, text);
                return -1;
            }
            const std::string member = text.substr(begin, cursor - begin);
            const clang::QualType canonical = type.getCanonicalType();
            const auto *record = canonical->getAs<clang::RecordType>();
            if (record == nullptr) {
                effectFailure(entry, text);
                return -1;
            }
            const clang::NamedDecl *member_decl =
                findMember(record->getDecl()->getDefinition(), member);
            if (member_decl == nullptr) {
                effectFailure(entry, member);
                return -1;
            }
            if (const auto *indirect =
                    clang::dyn_cast<clang::IndirectFieldDecl>(member_decl)) {
                place = indirectFieldPlace(place, indirect);
                type = indirect->getType();
            } else if (const auto *field =
                           clang::dyn_cast<clang::FieldDecl>(member_decl)) {
                place = fieldPlace(place, field);
                type = field->getType();
            }
            if (place < 0) {
                effectFailure(entry, member);
                return -1;
            }
            continue;
        }
        if (text[cursor] == '-' && cursor + 1 < text.size() &&
            text[cursor + 1] == '>') {
            cursor += 2;
            const clang::QualType canonical = type.getCanonicalType();
            if (!canonical->isPointerType()) {
                effectFailure(entry, text);
                return -1;
            }
            type = canonical->getPointeeType();
            place = pointerPlace(place, canonical->getPointeeType());
            const std::size_t begin = cursor;
            while (cursor < text.size() &&
                   identifierPart(static_cast<unsigned char>(text[cursor]))) {
                ++cursor;
            }
            if (begin == cursor) {
                effectFailure(entry, text);
                return -1;
            }
            const std::string member = text.substr(begin, cursor - begin);
            const auto *record =
                type.getCanonicalType()->getAs<clang::RecordType>();
            if (record == nullptr) {
                effectFailure(entry, text);
                return -1;
            }
            const clang::NamedDecl *member_decl =
                findMember(record->getDecl()->getDefinition(), member);
            if (member_decl == nullptr) {
                effectFailure(entry, member);
                return -1;
            }
            if (const auto *indirect =
                    clang::dyn_cast<clang::IndirectFieldDecl>(member_decl)) {
                place = indirectFieldPlace(place, indirect);
                type = indirect->getType();
            } else if (const auto *field =
                           clang::dyn_cast<clang::FieldDecl>(member_decl)) {
                place = fieldPlace(place, field);
                type = field->getType();
            }
            if (place < 0) {
                effectFailure(entry, member);
                return -1;
            }
            continue;
        }
        if (text[cursor] == '[') {
            const std::size_t close = text.find(']', cursor + 1);
            if (close == std::string::npos) {
                effectFailure(entry, text);
                return -1;
            }
            const std::string index_text =
                text.substr(cursor + 1, close - cursor - 1);
            const clang::QualType canonical = type.getCanonicalType();
            clang::QualType element;
            if (const auto *array =
                    clang::dyn_cast<clang::ArrayType>(canonical.getTypePtr())) {
                element = array->getElementType();
                if (index_text != "*") {
                    bool digits = !index_text.empty();
                    for (const char c : index_text) {
                        if (std::isdigit(static_cast<unsigned char>(c)) == 0) {
                            digits = false;
                        }
                    }
                    if (!digits) {
                        effectFailure(entry, text);
                        return -1;
                    }
                    if (const auto *fixed =
                            clang::dyn_cast<clang::ConstantArrayType>(array)) {
                        const std::uint64_t value = std::stoull(index_text);
                        if (value >= fixed->getSize().getZExtValue()) {
                            effectFailure(entry, text);
                            return -1;
                        }
                    }
                }
            } else if (canonical->isPointerType()) {
                element = canonical->getPointeeType();
                if (index_text != "*") {
                    bool digits = !index_text.empty();
                    for (const char c : index_text) {
                        if (std::isdigit(static_cast<unsigned char>(c)) == 0) {
                            digits = false;
                        }
                    }
                    if (!digits) {
                        effectFailure(entry, text);
                        return -1;
                    }
                }
            } else {
                effectFailure(entry, text);
                return -1;
            }
            place = indexPlace(place, index_text, element);
            type = element;
            cursor = close + 1;
            continue;
        }
        effectFailure(entry, text);
        return -1;
    }
    if (out_type != nullptr) {
        *out_type = type;
    }
    return place;
}

void FactExtractorVisitor::resolvePending() {
    for (const PendingAnnotation &entry : pending) {
        if (entry.text == "bc_destroy") {
            facts.fn_destroy.push_back({functionSym(entry.fn)});
        } else if (entry.text.starts_with("bc_lifetime_bound(")) {
            parseLifetimeBound(entry);
        } else if (entry.text.starts_with("bc_globals(")) {
            parseGlobals(entry);
        } else if (entry.text.starts_with("bc_out(")) {
            parseParamClause(entry, "bc_out");
        } else if (entry.text.starts_with("bc_init(")) {
            parseParamClause(entry, "bc_init");
        } else if (entry.text.starts_with("bc_may_init(")) {
            parseParamClause(entry, "bc_may_init");
        } else if (entry.text.starts_with("bc_retain(")) {
            parseParamClause(entry, "bc_retain");
        } else if (entry.text.starts_with("bc_invoke(")) {
            parseParamClause(entry, "bc_invoke");
        } else if (entry.text.starts_with("bc_invalidate(")) {
            parseParamClause(entry, "bc_invalidate");
        } else if (entry.text.starts_with("bc_byte_copy(")) {
            parseByteOp(entry, "bc_byte_copy");
        } else if (entry.text.starts_with("bc_byte_fill(")) {
            parseByteOp(entry, "bc_byte_fill");
        } else {
            fail(entry.point, "unresolved annotation " + entry.text);
        }
    }
    pending.clear();
}

void FactExtractorVisitor::finish() {
    for (const auto &[canon, pending] : global_pending) {
        (void)canon;
        const VarDecl *vd = pending.definition != nullptr ? pending.definition
                                                          : pending.tentative;
        if (vd == nullptr || pending.place < 0 || pending.entry < 0) {
            continue;
        }
        if (pending.tentative != nullptr) {
            const VarDecl *tentative = pending.tentative;
            if (tentative->getFormalLinkage() == clang::Linkage::Internal &&
                writtenType(tentative)->isIncompleteArrayType()) {
                fail(pending.entry, "internal tentative array is incomplete");
            }
        }
        if (vd->hasInit()) {
            emitInitializer(pending.place, vd->getType(), vd->getInit(),
                            pending.entry, true);
        } else {
            emitZeroInitializer(pending.place, vd->getType(), pending.entry);
        }
    }
    std::unordered_set<unsigned> emitted_levels;
    for (const auto &[entity, levels] : role_levels) {
        (void)entity;
        for (const auto &[level, type] : levels) {
            (void)type;
            if (level == 0 || !emitted_levels.insert(level).second) {
                continue;
            }
            const Sym inner = interner.intern("level:" + std::to_string(level));
            const Sym outer =
                interner.intern("level:" + std::to_string(level - 1));
            facts.level_succ.push_back({inner, outer});
        }
    }
    resolvePending();
}

class FactExtractorConsumer final : public clang::ASTConsumer {
    clang::ASTContext *context = nullptr;
    Interner &interner;
    Facts &facts;
    PointSourceMap &point_loc;
    int tu_id;
    bool summary;
    std::string summary_layer;

  public:
    FactExtractorConsumer(Interner &interner, Facts &facts,
                          PointSourceMap &point_loc, int tu_id, bool summary,
                          std::string summary_layer = "summary")
        : interner(interner), facts(facts), point_loc(point_loc), tu_id(tu_id),
          summary(summary), summary_layer(std::move(summary_layer)) {}

    void Initialize(clang::ASTContext &ctx) override { context = &ctx; }

    void HandleTranslationUnit(clang::ASTContext &ctx) override {
        FactExtractorVisitor visitor(ctx, interner, facts, point_loc, tu_id,
                                     summary, summary_layer);
        visitor.TraverseDecl(ctx.getTranslationUnitDecl());
        visitor.finish();
    }
};

class FactExtractorAction final : public clang::ASTFrontendAction {
    Interner &interner;
    Facts &facts;
    PointSourceMap &point_loc;
    int tu_id;
    bool summary;
    std::string summary_layer;

  public:
    FactExtractorAction(Interner &interner, Facts &facts,
                        PointSourceMap &point_loc, int tu_id, bool summary,
                        std::string summary_layer = "summary")
        : interner(interner), facts(facts), point_loc(point_loc), tu_id(tu_id),
          summary(summary), summary_layer(std::move(summary_layer)) {}

    std::unique_ptr<clang::ASTConsumer>
    CreateASTConsumer(clang::CompilerInstance &, llvm::StringRef) override {
        return std::make_unique<FactExtractorConsumer>(
            interner, facts, point_loc, tu_id, summary, summary_layer);
    }
};

std::unique_ptr<clang::FrontendAction> FactExtractorFactory::create() {
    return std::make_unique<FactExtractorAction>(interner, facts, point_loc,
                                                 ++next_tu, summary,
                                                 summary_layer);
}

} // namespace bchk
