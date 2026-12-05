#pragma once

#include <filesystem>

#include "rules.hpp"

namespace bchk_cli {
void dumpRelations(const bchk::Database &db, const Interner &interner,
                   const std::filesystem::path &dir);
void countRelations(const bchk::Database &db);
} // namespace bchk_cli