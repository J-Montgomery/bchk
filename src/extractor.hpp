#pragma once

#include <string>

#include <clang/AST/ASTConsumer.h>
#include <clang/AST/ASTContext.h>
#include <clang/AST/RecursiveASTVisitor.h>
#include <clang/Analysis/CFG.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/FrontendAction.h>
#include <clang/Tooling/Tooling.h>

#include "intern.hpp"
#include "rules.hpp"

namespace bchk {

class FactExtractorFactory final
    : public clang::tooling::FrontendActionFactory {
    Interner &interner;
    Facts &facts;
    PointSourceMap &point_loc;
    int next_tu = 0;
    bool summary = false;
    std::string summary_layer = "summary";

  public:
    FactExtractorFactory(Interner &interner, Facts &facts,
                         PointSourceMap &point_loc, bool summary = false,
                         std::string summary_layer = "summary")
        : interner(interner), facts(facts), point_loc(point_loc),
          summary(summary), summary_layer(std::move(summary_layer)) {}

    std::unique_ptr<clang::FrontendAction> create();
};

} // namespace bchk
