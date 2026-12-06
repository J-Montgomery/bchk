#pragma once

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>
#include <interface.hpp>

using namespace bchk;

namespace test {

struct TestCase {
    std::string source;
    std::vector<std::string> expected_errs;
};

struct BatchReport {
    Report report;
    std::map<size_t, std::vector<Error>> by_case;
};

bool relationPresent(const Report &report, const std::string &relation) {
    for (const Error &error : report.errors) {
        if (error.relation == relation) {
            return true;
        }
    }

    return false;
}

const std::string default_include_str = "#include <borrowck.h>\n";
std::vector<std::string> args = {std::string("-std=c23"),
                                 std::string("-I") + BCHK_TEST_INCLUDE_DIR};

Report analyzeWithSystemSummaries(const std::string &source,
                                  const std::string &include);

[[maybe_unused]] Report expectSafe(const Report &report,
                                   const std::string &source) {
    EXPECT_TRUE(report.verified)
        << "Expected code to be accepted, but it failed.\n"
        << "  code: " << source;
    EXPECT_TRUE(report.errors.empty());

    return report;
}

[[maybe_unused]] Report expectRejected(const Report &report,
                                       const std::string &source,
                                       const std::string &relation) {
    EXPECT_FALSE(report.verified) << "  code: " << source;
    bool found = relationPresent(report, relation);
    if (!found) {
        std::string actual_errors = "";
        if (report.errors.empty()) {
            actual_errors = "    (no errors reported)\n";
        } else {
            for (const auto &err : report.errors) {
                actual_errors += "    - " + err.relation + "\n";
            }
        }

        ADD_FAILURE() << "Expected relation '" << relation << "' not found.\n"
                      << "  code: " << source << "\n"
                      << "  Actual errors produced:\n"
                      << actual_errors;
    }
    return report;
}

[[maybe_unused]] Report
expectRejected(const Report &report, const std::string &source,
               std::initializer_list<std::string_view> relations) {
    EXPECT_FALSE(report.verified) << "  code: " << source;
    std::vector<std::string> missing;
    for (std::string_view relation : relations) {
        if (!relationPresent(report, std::string(relation))) {
            missing.emplace_back(relation);
        }
    }
    if (!missing.empty()) {
        std::string expected;
        for (std::string_view relation : relations) {
            if (!expected.empty()) {
                expected += ", ";
            }
            expected += relation;
        }
        std::string actual_errors;
        if (report.errors.empty()) {
            actual_errors = "    (no errors reported)\n";
        } else {
            for (const auto &err : report.errors) {
                actual_errors += "    - " + err.relation + "\n";
            }
        }
        std::string missing_list;
        for (const std::string &relation : missing) {
            missing_list += (missing_list.empty() ? "" : ", ") + relation;
        }
        ADD_FAILURE() << "Expected relations {" << expected
                      << "} to all be present; missing: " << missing_list
                      << ".\n"
                      << "  code: " << source << "\n"
                      << "  Actual errors produced:\n"
                      << actual_errors;
    }
    return report;
}

[[maybe_unused]] Report
expectSafe(const std::string &source,
           const std::string &include = default_include_str,
           bool use_system_summaries = false) {
    return expectSafe(use_system_summaries
                          ? analyzeWithSystemSummaries(source, include)
                          : analyzeSrcString(include + source, args),
                      source);
}

[[maybe_unused]] Report
expectRejected(const std::string &source, const std::string &relation,
               const std::string &include = default_include_str,
               bool use_system_summaries = false) {
    return expectRejected(use_system_summaries
                              ? analyzeWithSystemSummaries(source, include)
                              : analyzeSrcString(include + source, args),
                          source, relation);
}

[[maybe_unused]] Report
expectRejected(const std::string &source,
               std::initializer_list<std::string_view> relations,
               const std::string &include = default_include_str,
               bool use_system_summaries = false) {
    return expectRejected(use_system_summaries
                              ? analyzeWithSystemSummaries(source, include)
                              : analyzeSrcString(include + source, args),
                          source, relations);
}

[[maybe_unused]] Report
analyzeWithSummary(const std::string &source, const std::string &summary,
                   const std::string &tag,
                   const std::string &include = default_include_str) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("bchk_summary_" + tag + ".h");
    {
        std::ofstream out(path);
        out << default_include_str << summary;
    }
    const Report report =
        analyzeSrcString(include + source, args, {path.string()});
    std::filesystem::remove(path);
    return report;
}

[[maybe_unused]] Report analyzeWithSummaries(
    const std::string &source, const std::vector<std::string> &summaries,
    const std::string &tag, const std::string &include = default_include_str) {
    std::vector<std::string> paths;
    for (size_t i = 0; i < summaries.size(); ++i) {
        const std::filesystem::path path =
            std::filesystem::temp_directory_path() /
            ("bchk_summary_" + tag + "_" + std::to_string(i) + ".h");
        {
            std::ofstream out(path);
            out << default_include_str << summaries[i];
        }
        paths.push_back(path.string());
    }
    const Report report = analyzeSrcString(include + source, args, paths);
    for (const std::string &path : paths) {
        std::filesystem::remove(path);
    }
    return report;
}

constexpr std::array<std::string_view, BCHK_TEST_SYSTEM_SUMMARIES_COUNT>
    system_summaries{BCHK_TEST_SYSTEM_SUMMARIES};

[[maybe_unused]] Report
analyzeWithSystemSummaries(const std::string &source,
                           const std::string &include = default_include_str) {
    std::vector<std::string> paths;
    paths.reserve(system_summaries.size());
    for (std::string_view summary : system_summaries) {
        paths.emplace_back(summary);
    }
    return analyzeSrcString(include + source, args, paths, "system");
}

[[maybe_unused]] BatchReport analyzeBatch(std::vector<TestCase> testcases) {
    std::string src = default_include_str;
    BatchReport out;
    std::map<size_t, size_t> line_case_map;

    for (size_t i = 0; i < testcases.size(); i++) {
        const size_t start_line = std::count(src.begin(), src.end(), '\n') + 1;

        std::string code = testcases[i].source;
        std::string varname = "_" + std::to_string(i) + "_";

        size_t pos = 0;
        while ((pos = code.find('@', pos)) != std::string::npos) {
            code.replace(pos, 1, varname);
            pos += varname.length();
        }

        src += code + "\n\n";
        line_case_map[start_line] = i;
    }

    out.report = analyzeSrcString(src, args);

    for (const Error &err : out.report.errors) {
        size_t err_line = err.loc.begin_line;
        auto it = line_case_map.upper_bound(err_line);
        if (it != line_case_map.begin()) {
            --it;
            out.by_case[it->second].push_back(err);
        }
    }

    return out;
}

/* It's vastly more efficient to run the analyzer over a whole batch of tests
 * simultaneously than to spin up a new analyzer for each individual test case.
 * This functions does that, and maps any generated diagnostics back to the
 * offending testcase.
 *
 * USAGE:
 *  expectCases({
 *      {"good_src", {}}, // Check if "src" validates
 *      {"bad_src", {"err1"}},
 *      {"badder_src", {"err1", "err2"}},
 * });
 *
 * Unique identifiers will be substituted for occurences of "@" in each
 * test case. Multiple identifiers can be generated per each test case by
 * suffixing each with a unique string, e.g. "@1", "@2", etc.
 */
[[maybe_unused]] BatchReport expectCases(const std::vector<TestCase> &cases) {
    BatchReport batch = analyzeBatch(cases);

    for (size_t i = 0; i < cases.size(); ++i) {
        const TestCase &test_case = cases[i];
        const auto &errors = batch.by_case[i];
        std::map<std::string, int> actual_counts;
        for (const Error &error : errors) {
            ++actual_counts[error.relation];
        }
        std::string actual_errors;
        for (const Error &error : errors) {
            actual_errors += "    - " + error.relation + "\n";
        }
        if (actual_errors.empty()) {
            actual_errors = "    (no errors reported)\n";
        }
        for (const std::string &expected : test_case.expected_errs) {
            if (actual_counts[expected] <= 0) {
                ADD_FAILURE()
                    << "Failed on test case index " << i << "\n"
                    << "Expected relation '" << expected << "' not found.\n"
                    << "  code:\n"
                    << test_case.source << "\n"
                    << "  Actual errors produced:\n"
                    << actual_errors;
            } else {
                --actual_counts[expected];
            }
        }
        for (const auto &[relation, count] : actual_counts) {
            if (count > 0) {
                ADD_FAILURE() << "Unexpected relation '" << relation
                              << "' produced by test case index " << i << "\n"
                              << "  code:\n"
                              << test_case.source << "\n";
            }
        }
    }

    size_t mapped = 0;
    for (const auto &[index, errors] : batch.by_case) {
        (void)index;
        mapped += errors.size();
    }
    if (mapped != batch.report.errors.size()) {
        std::string actual_errors;
        for (const Error &error : batch.report.errors) {
            actual_errors += "    - " + error.relation + "\n";
        }
        ADD_FAILURE() << "Errors were produced outside the test cases:\n"
                      << actual_errors;
    }

    return batch;
}

} // namespace test
