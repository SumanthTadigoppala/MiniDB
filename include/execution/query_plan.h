#pragma once

#include <string>
#include "catalog/catalog_manager.h"

namespace minidb {

// The access method chosen by the optimizer for a query
enum class AccessMethod {
    FULL_SCAN,    // Read all pages and apply WHERE filter in memory
    INDEX_SCAN    // Use B+ tree to narrow candidates, then fetch from disk
};

// Details of an index-based access path
struct IndexScanInfo {
    std::string column_name;  // The indexed column used for lookup
    std::string value;        // Literal value to compare against
    std::string op;           // Operator: "=", "<", ">", "<=", ">="
    DataType    col_type;     // Column data type (INT or VARCHAR)
};

// A QueryPlan describes how the executor should access data for a query
struct QueryPlan {
    AccessMethod  method = AccessMethod::FULL_SCAN;
    IndexScanInfo index_info;  // Only valid when method == INDEX_SCAN
};

} // namespace minidb
