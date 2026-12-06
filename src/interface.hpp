#pragma once

#include <string>
#include <unordered_set>
#include <vector>

#include <clang/Tooling/Tooling.h>

#include "rules.hpp"

namespace bchk {

Report analyzeSrcString(const std::string &c_source,
                        const std::vector<std::string> &args = {},
                        const std::vector<std::string> &summary_paths = {},
                        const std::string &summary_layer = "summary");
Report analyzeFacts(Database &db, ExtractedFactSet &fact_set,
                    const std::unordered_set<std::string> &disabled = {});

ExtractedFactSet generateFacts(clang::tooling::ClangTool &tool);

struct SummaryLayer {
    std::string path;
    std::string layer = "summary";
};

// Layers are ordered from highest to lowest precedence.
void loadSummaryLayers(ExtractedFactSet &result, const std::string &directory,
                       const std::vector<SummaryLayer> &layers,
                       const std::vector<std::string> &args);
// Later paths take precedence over earlier paths.
void generateSummaryFacts(ExtractedFactSet &result,
                          const std::string &directory,
                          const std::vector<std::string> &paths,
                          const std::vector<std::string> &args,
                          const std::string &layer = "summary");
} // namespace bchk
