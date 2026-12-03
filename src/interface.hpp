#pragma once

#include <string>
#include <unordered_set>
#include <vector>

#include <clang/Tooling/Tooling.h>

#include "rules.hpp"

namespace bchk {

Report analyzeSrcString(const std::string &c_source,
                        const std::vector<std::string> &args = {},
                        const std::vector<std::string> &summary_paths = {});
Report analyzeFacts(Database &db, ExtractedFactSet &fact_set,
                    const std::unordered_set<std::string> &disabled = {});

ExtractedFactSet generateFacts(clang::tooling::ClangTool &tool);
void generateSummaryFacts(ExtractedFactSet &result,
                          const std::string &directory,
                          const std::vector<std::string> &paths,
                          const std::vector<std::string> &args,
                          const std::string &layer = "summary");
} // namespace bchk
