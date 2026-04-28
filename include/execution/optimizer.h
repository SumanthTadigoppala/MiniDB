#pragma once

#include "execution/query_plan.h"
#include "parser/ast.h"
#include "index/index_manager.h"

namespace minidb {

// Rule-based query optimizer.
//
// Decides whether to use an index scan or a full table scan for a query.
// No cost model — rules are applied in priority order:
//   1. EQ predicate on indexed column      → INDEX_SCAN (highest selectivity)
//   2. Range predicate on indexed column   → INDEX_SCAN
//   3. AND: recursively find best indexed predicate from either branch
//   4. OR or no indexed column             → FULL_SCAN (safe fallback)
//
// The index scan narrows candidates; the full WHERE expression is still
// evaluated after fetching records (correctness over compound predicates).
class Optimizer {
public:
    explicit Optimizer(const IndexManager& index_mgr);

    // Produce a QueryPlan for the given WHERE expression and table schema.
    // Pass nullptr where_clause for unconditional queries → always FULL_SCAN.
    QueryPlan plan(Expr* where_clause, const TableInfo& info) const;

private:
    // Recursively search for the best indexable predicate under AND-only paths.
    // If eq_only=true, only equality predicates are considered.
    // Fills out scan_info and returns true if an indexable predicate was found.
    bool find_best_predicate(Expr* expr, const TableInfo& info,
                              bool eq_only, IndexScanInfo& out) const;

    const IndexManager& index_mgr_;
};

} // namespace minidb
