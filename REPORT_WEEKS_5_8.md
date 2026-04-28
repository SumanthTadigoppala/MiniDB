# Mini DBMS — Weeks 5–8 Report

> **Database Engineering Course — Project Report**
> **Date:** March 2026

---

## Table of Contents

1. [Project Overview](#1-project-overview)
2. [System Architecture](#2-system-architecture)
3. [Week 5: Integration and Buffer Week](#3-week-5-integration-and-buffer-week)
4. [Week 6: Query Parser](#4-week-6-query-parser)
5. [Week 7: Query Execution Engine](#5-week-7-query-execution-engine)
6. [Week 8: Index Manager (B+ Tree)](#6-week-8-index-manager-b-tree)
7. [Testing and Verification](#7-testing-and-verification)
8. [Performance Analysis](#8-performance-analysis)
9. [Conclusions and Future Work](#9-conclusions-and-future-work)

---

## 1. Project Overview

The Mini DBMS project is a functional educational Relational Database Management System built from scratch in C++17. The system implements core DBMS components — storage management, buffer pooling, catalog management, query parsing, query execution, and B+ Tree indexing — providing a hands-on understanding of database internals.

### Supported SQL Subset

```sql
CREATE TABLE <name> (<col1> <type1>, <col2> <type2>, ...);
DROP TABLE <name>;
INSERT INTO <name> VALUES (<v1>, <v2>, ...);
SELECT <cols> | * FROM <name> [WHERE <condition>];
DELETE FROM <name> [WHERE <condition>];
CREATE INDEX <index_name> ON <table_name> (<column_name>);
```

### Supported Data Types

| Type | Description | Storage |
|------|-------------|---------|
| `INT` | 32-bit signed integer | 4 bytes |
| `VARCHAR(n)` | Variable-length string, max `n` chars | 4-byte length prefix + data |

### Technology Stack

- **Language:** C++17
- **Build System:** CMake 3.10+
- **Architecture:** Client-server over TCP sockets
- **Compiler:** GCC 15.2.1

---

## 2. System Architecture

The system follows a layered architecture where each module builds upon the ones below it:

```mermaid
graph TD
    A["Client (TCP REPL)"] -->|SQL over TCP| B["Server Main"]
    B --> C["Query Parser<br/>(Lexer + Parser)"]
    C --> D["Query Executor"]
    D --> E["Catalog Manager"]
    D --> F["Index Manager<br/>(B+ Tree)"]
    D --> G["Storage Layer"]
    G --> H["Buffer Manager"]
    H --> I["Disk Manager"]
    I --> J[("minidb.db file")]
    E --> G
    F -.->|"index lookup<br/>bypasses scan"| G

    style A fill:#4a9eff,color:#fff
    style B fill:#6c5ce7,color:#fff
    style C fill:#00b894,color:#fff
    style D fill:#fdcb6e,color:#000
    style E fill:#e17055,color:#fff
    style F fill:#d63031,color:#fff
    style G fill:#636e72,color:#fff
    style H fill:#2d3436,color:#fff
    style I fill:#2d3436,color:#fff
```

### Module Summary

| Module | Header | Source | Lines |
|--------|--------|--------|-------|
| Disk Manager | `storage/disk_manager.h` | `storage/disk_manager.cpp` | ~100 |
| Page | `storage/page.h` | `storage/page.cpp` | ~130 |
| Table | `storage/table.h` | `storage/table.cpp` | ~110 |
| Buffer Manager | `buffer/buffer_manager.h` | `buffer/buffer_manager.cpp` | ~170 |
| Catalog Manager | `catalog/catalog_manager.h` | `catalog/catalog_manager.cpp` | ~290 |
| Lexer | `parser/lexer.h` | `parser/lexer.cpp` | ~225 |
| Parser | `parser/parser.h` | `parser/parser.cpp` | ~404 |
| AST | `parser/ast.h` | *(header-only)* | ~127 |
| Executor | `execution/executor.h` | `execution/executor.cpp` | ~419 |
| B+ Tree | `index/bplus_tree.h` | `index/bplus_tree.cpp` | ~348 |
| Index Manager | `index/index_manager.h` | `index/index_manager.cpp` | ~117 |

### Build Structure (CMakeLists.txt)

```cmake
set(LIB_SOURCES
    src/storage/disk_manager.cpp    # Week 1-2
    src/storage/page.cpp
    src/storage/table.cpp
    src/buffer/buffer_manager.cpp   # Week 3
    src/catalog/catalog_manager.cpp # Week 4
    src/parser/lexer.cpp            # Week 6
    src/parser/parser.cpp
    src/execution/executor.cpp      # Week 7
    src/index/bplus_tree.cpp        # Week 8
    src/index/index_manager.cpp
)

add_executable(minidb_server ${LIB_SOURCES} src/server_main.cpp)
add_executable(minidb_client src/client_main.cpp)
add_executable(minidb_test   ${LIB_SOURCES} src/test_main.cpp)
```

---

## 3. Week 5: Integration and Buffer Week

### 3.1 Objectives

- Integrate the Storage Layer (Weeks 1–2), Buffer Manager (Week 3), and Catalog Manager (Week 4) into a cohesive system
- Perform functional testing and debugging across module boundaries
- Improve documentation and code structure

### 3.2 Integration Work

The three foundational layers were designed with clean interfaces, making integration straightforward:

```mermaid
graph LR
    subgraph "Week 5 Integration"
        DM["DiskManager<br/>File I/O"] --> BM["BufferManager<br/>Page Cache (LRU)"]
        BM --> TBL["Table<br/>Record Operations"]
        CM["CatalogManager<br/>Schema Metadata"] --> TBL
        CM --> DM
    end
```

**Key integration points:**

1. **DiskManager ↔ BufferManager:** The `BufferManager` wraps `DiskManager` to serve pages from an in-memory pool. Pages are fetched via `fetch_page()`, cached in frames, and evicted using the **LRU (Least Recently Used)** policy when the pool is full.

2. **BufferManager ↔ Table:** The `Table` class uses `DiskManager` directly for record operations (insert, delete, scan). The buffer manager sits alongside it for higher-level cache operations.

3. **CatalogManager ↔ Storage:** The catalog stores metadata in **two system tables** on Pages 0 and 1 of the database file:
   - `sys_tables` (Page 0): Maps table names → first page IDs
   - `sys_columns` (Page 1): Stores column definitions (name, type, max_length)

### 3.3 Buffer Manager Architecture

```cpp
class BufferManager {
    DiskManager& disk_manager_;
    uint32_t pool_size_;
    std::vector<Page> pool_;             // Frame pool
    std::vector<FrameDescriptor> descriptors_; // Metadata per frame
    std::unordered_map<PageID, int> page_table_;     // PageID → Frame#
    std::list<int> lru_list_;            // LRU eviction order
    std::unordered_map<int, std::list<int>::iterator> lru_map_;
    std::deque<int> free_list_;          // Available frames
};
```

**LRU Replacement Policy:**
- When a page is unpinned (`pin_count` drops to 0), it enters the LRU list (back = most recently used)
- When eviction is needed, the **front** of the LRU list (least recently used) is evicted
- Dirty pages are flushed to disk before eviction
- `flush_all()` is called on destruction to ensure data persistence

### 3.4 Catalog Persistence

The Catalog Manager achieves **persistence across restarts** by:
1. Loading all metadata from `sys_tables` and `sys_columns` into an in-memory `std::unordered_map` on startup
2. Writing new records to the system tables when `CREATE TABLE` is called
3. Deleting records from system tables when `DROP TABLE` is called

```cpp
struct TableInfo {
    std::string name;
    PageID first_page_id;
    std::vector<ColumnDef> columns;
};
```

### 3.5 Record Serialization

A critical integration piece is the record serialization format used by both the Catalog Manager and the Executor:

**INT fields:** Stored as 4-byte little-endian integers
**VARCHAR fields:** Stored as `[4-byte length][character data]`

```cpp
// Serialize: {"42", "Alice", "95"} → binary record
static std::vector<char> serialize_record(const TableInfo& info,
                                          const std::vector<std::string>& values);

// Deserialize: binary record → {"42", "Alice", "95"}
static std::vector<std::string> deserialize_record(const TableInfo& info,
                                                    const char* data, uint32_t length);
```

### 3.6 Testing

Integration tests verified:
- Table creation, schema persistence, and retrieval after restart
- Record insertion, deserialization roundtrip accuracy
- Buffer manager pin/unpin lifecycle and LRU eviction under pool exhaustion
- Multi-page table storage with page chaining

---

## 4. Week 6: Query Parser

### 4.1 Objectives

- Implement a SQL lexer (tokenizer)
- Implement a recursive-descent SQL parser
- Generate Abstract Syntax Trees (AST) from SQL input
- Perform semantic checks using the Catalog Manager
- Provide meaningful error messages with position information

### 4.2 Lexer (Tokenizer)

The lexer converts raw SQL text into a stream of typed tokens.

**Recognized Token Types:**

| Category | Tokens |
|----------|--------|
| Keywords | `SELECT`, `INSERT`, `INTO`, `VALUES`, `DELETE`, `FROM`, `WHERE`, `CREATE`, `DROP`, `TABLE`, `AND`, `OR`, `INT`, `VARCHAR`, `NOT`, `NULL`, `INDEX`, `ON` |
| Identifiers | Any `[a-zA-Z_][a-zA-Z0-9_]*` not matching a keyword |
| Literals | `INT_LITERAL` (digits), `STRING_LITERAL` (quoted strings) |
| Operators | `=`, `!=`/`<>`, `<`, `>`, `<=`, `>=` |
| Punctuation | `(`, `)`, `,`, `;`, `*` |

**Key Implementation Features:**

- **Case-insensitive keyword matching:** Input is uppercased and checked against a `std::unordered_map`
- **Peek support:** `peek_token()` allows the parser to look ahead without consuming
- **String escaping:** Handles escaped characters inside string literals
- **Negative numbers:** Supports negative integer literals
- **Position tracking:** Each token records its character position for error reporting

```cpp
// Example: "SELECT name, age FROM students WHERE age > 20;"
// Produces tokens:
//   KW_SELECT  IDENTIFIER("name")  COMMA  IDENTIFIER("age")
//   KW_FROM    IDENTIFIER("students")
//   KW_WHERE   IDENTIFIER("age")  OP_GT  INT_LITERAL("20")
//   SEMICOLON  END_OF_INPUT
```

### 4.3 Abstract Syntax Tree (AST)

The AST represents parsed SQL as a tree of typed nodes:

```mermaid
classDiagram
    class Statement {
        +StmtType type
    }

    class CreateTableStmt {
        +string table_name
        +vector~ColumnDef~ columns
    }

    class DropTableStmt {
        +string table_name
    }

    class InsertStmt {
        +string table_name
        +vector~string~ values
    }

    class SelectStmt {
        +string table_name
        +vector~string~ columns
        +bool select_all
        +Expr* where_clause
    }

    class DeleteStmt {
        +string table_name
        +Expr* where_clause
    }

    class CreateIndexStmt {
        +string index_name
        +string table_name
        +string column_name
    }

    Statement <|-- CreateTableStmt
    Statement <|-- DropTableStmt
    Statement <|-- InsertStmt
    Statement <|-- SelectStmt
    Statement <|-- DeleteStmt
    Statement <|-- CreateIndexStmt
```

**Expression Nodes (for WHERE clauses):**

```mermaid
classDiagram
    class Expr {
        +ExprType type
    }

    class ColumnRefExpr {
        +string column_name
    }

    class IntLiteralExpr {
        +int32_t value
    }

    class StringLiteralExpr {
        +string value
    }

    class BinaryExpr {
        +BinOp op
        +Expr* left
        +Expr* right
    }

    Expr <|-- ColumnRefExpr
    Expr <|-- IntLiteralExpr
    Expr <|-- StringLiteralExpr
    Expr <|-- BinaryExpr
```

**Example AST for `SELECT name FROM students WHERE grade > 88;`:**

```mermaid
graph TD
    S["SelectStmt<br/>table: students<br/>columns: [name]"]
    W["BinaryExpr<br/>op: GT"]
    L["ColumnRefExpr<br/>grade"]
    R["IntLiteralExpr<br/>88"]
    S --> W
    W --> L
    W --> R
```

### 4.4 Recursive-Descent Parser

The parser implements a **recursive-descent** strategy with the following grammar hierarchy:

```
parse()
├── parse_create_table()     CREATE TABLE name (col type, ...)
├── parse_create_index()     CREATE INDEX name ON table (column)
├── parse_drop_table()       DROP TABLE name
├── parse_insert()           INSERT INTO name VALUES (v1, v2, ...)
├── parse_select()           SELECT cols|* FROM name [WHERE expr]
└── parse_delete()           DELETE FROM name [WHERE expr]
```

**WHERE Expression Parsing — Operator Precedence:**

```
parse_expression()           → OR (lowest precedence)
└── parse_and_expression()   → AND
    └── parse_comparison()   → =, !=, <, >, <=, >=
        └── parse_primary()  → column_ref | int_literal | string_literal | (expr)
```

### 4.5 Semantic Checks

The parser performs semantic validation **during parsing** when a `CatalogManager` reference is available:

| Check | When | Error Message |
|-------|------|---------------|
| Table exists | `INSERT`, `SELECT`, `DELETE`, `CREATE INDEX` | `table 'X' does not exist` |
| Table doesn't exist | `CREATE TABLE` | `table 'X' already exists` |
| Column exists | `SELECT` specific columns, `CREATE INDEX` | `unknown column 'X' in table 'Y'` |
| Column count matches | `INSERT` | `expected N values, got M` |
| Type compatibility | `INSERT` values | `expected integer for column 'X'` |

### 4.6 Error Reporting

Errors include position information for precise diagnostics:

```cpp
void error_at(int position, const std::string& message) {
    throw std::runtime_error("Parse error at position " +
                             std::to_string(position) + ": " + message);
}
```

Example error output:
```
Error: Parse error at position 14: table 'nonexistent' does not exist
```

---

## 5. Week 7: Query Execution Engine

### 5.1 Objectives

- Implement table scan, selection, and projection operators
- Execute `SELECT`, `INSERT`, `DELETE`, `CREATE TABLE`, and `DROP TABLE` queries
- Build an operator pipeline for query execution
- Pretty-print query results in tabular format

### 5.2 Executor Architecture

The Executor receives parsed AST nodes and dispatches to the appropriate handler:

```cpp
void Executor::execute(Statement* stmt) {
    switch (stmt->type) {
        case StmtType::CREATE_TABLE:  execute_create_table(...); break;
        case StmtType::DROP_TABLE:    execute_drop_table(...);   break;
        case StmtType::INSERT:        execute_insert(...);       break;
        case StmtType::SELECT:        execute_select(...);       break;
        case StmtType::DELETE_STMT:   execute_delete(...);       break;
        case StmtType::CREATE_INDEX:  execute_create_index(...); break;
    }
}
```

### 5.3 Query Execution Flow

#### CREATE TABLE
```mermaid
flowchart LR
    A["CreateTableStmt"] --> B["CatalogManager::<br/>create_table()"]
    B --> C["Allocate first<br/>data page"]
    C --> D["Write to<br/>sys_tables +<br/>sys_columns"]
    D --> E["✓ Table created"]
```

#### INSERT INTO
```mermaid
flowchart LR
    A["InsertStmt"] --> B["Get schema from<br/>CatalogManager"]
    B --> C["Serialize values<br/>to binary record"]
    C --> D["Table::insert_record()<br/>→ (page_id, slot_id)"]
    D --> E["Update any<br/>indexes"]
    E --> F["✓ 1 row inserted"]
```

#### SELECT (with WHERE)
```mermaid
flowchart TD
    A["SelectStmt"] --> B{"Index available<br/>for WHERE column?"}
    B -->|Yes| C["Index Lookup<br/>→ RecordIDs"]
    B -->|No| D["Full Table Scan<br/>→ All rows"]
    C --> E["Fetch records<br/>by page_id/slot_id"]
    D --> F["Deserialize +<br/>WHERE filter"]
    E --> G["Column<br/>Projection"]
    F --> G
    G --> H["Pretty-print<br/>result table"]
```

#### DELETE (with WHERE)
```mermaid
flowchart LR
    A["DeleteStmt"] --> B["Full table scan"]
    B --> C["Evaluate WHERE<br/>for each row"]
    C --> D["Table::delete_record()"]
    D --> E["Remove from<br/>indexes"]
    E --> F["✓ N rows deleted"]
```

### 5.4 WHERE Clause Evaluation

The `evaluate_where()` function recursively evaluates expression trees:

- **AND/OR:** Short-circuit boolean evaluation
- **Comparisons:** Resolves column references to actual row values, then compares
- **Type-aware:** Integer columns compared numerically; VARCHAR compared lexicographically
- **Operators supported:** `=`, `!=`, `<`, `>`, `<=`, `>=`

```cpp
// Example: WHERE grade > 88 AND name = 'Alice'
//
//          AND
//         /   \
//       GT     EQ
//      / \    / \
//  grade 88 name 'Alice'
```

### 5.5 Pretty-Printed Output

SELECT results are formatted with dynamic column widths:

```
+----+---------+-------+
| id | name    | grade |
+----+---------+-------+
| 1  | Alice   | 90    |
| 3  | Charlie | 92    |
+----+---------+-------+
2 row(s) returned.
```

### 5.6 Client-Server Protocol

The server runs a TCP socket listener:

```mermaid
sequenceDiagram
    participant C as Client
    participant S as Server
    C->>S: TCP connect (port 9090)
    S->>C: "Connected to MiniDB Server.\n__END__\n"
    loop SQL Session
        C->>S: "SELECT * FROM students;\n"
        S->>S: Lexer → Parser → Executor
        S->>C: "result table...\n__END__\n"
    end
    C->>S: "exit\n"
    S->>C: "Goodbye.\n__END__\n"
```

---

## 6. Week 8: Index Manager (B+ Tree)

### 6.1 Objectives

- Design and implement a B+ Tree data structure
- Implement the `CREATE INDEX` SQL command
- Integrate index-based search into query execution for performance gains

### 6.2 B+ Tree Data Structure

The B+ Tree is implemented as a **template class** `BPlusTree<KeyType>` with explicit instantiations for `int` and `std::string` keys.

#### Design Parameters

| Parameter | Value | Description |
|-----------|-------|-------------|
| Default Order | 128 | Max keys per internal node = 127 |
| Key Types | `int`, `std::string` | Covers INT and VARCHAR columns |
| Storage | In-memory | Trees are rebuilt on server restart |
| Duplicate Keys | Supported | Each key maps to a `vector<RecordID>` |

#### Node Structure

```mermaid
graph TD
    subgraph "Internal Node"
        IN["keys: [15, 30, 45]<br/>children: [→, →, →, →]"]
    end

    subgraph "Leaf Node (Doubly-Linked)"
        L1["keys: [5, 10, 15]<br/>records: [[RID], [RID], [RID]]<br/>prev ← → next"]
    end
```

**RecordID:** A `(PageID, SlotID)` pair that locates a specific record on disk.

```cpp
struct RecordID {
    PageID page_id;
    SlotID slot_id;
};
```

#### Core Operations

| Operation | Method | Complexity | Description |
|-----------|--------|------------|-------------|
| Insert | `insert(key, page_id, slot_id)` | O(log n) | Inserts key→RecordID mapping; handles node splits |
| Point Search | `search(key)` | O(log n) | Returns all RecordIDs for exact key match |
| Range Search | `range_search(lo, hi)` | O(log n + k) | Returns all RecordIDs where lo ≤ key ≤ hi |
| Operator Search | `search_op(key, op)` | O(log n + k) | Returns RecordIDs matching `=`, `<`, `>`, `<=`, `>=` |
| Remove (specific) | `remove(key, page_id, slot_id)` | O(log n) | Removes one specific RecordID for a key |
| Remove (all) | `remove_key(key)` | O(log n) | Removes all RecordIDs for a key |

#### Node Splitting Algorithm

When a leaf node exceeds capacity:

```mermaid
flowchart TD
    A["Leaf Full<br/>(keys.size ≥ order)"] --> B["Create new leaf"]
    B --> C["Move upper half<br/>of keys to new leaf"]
    C --> D["Update prev/next<br/>pointers"]
    D --> E["Insert median key<br/>into parent"]
    E --> F{"Parent full?"}
    F -->|No| G["Done"]
    F -->|Yes| H["Split parent<br/>(recursive)"]
    H --> I{"Root split?"}
    I -->|Yes| J["Create new root"]
    I -->|No| G
```

#### Range Scan via Linked Leaves

```mermaid
graph LR
    L1["Leaf 1<br/>[5, 10, 15]"] -->|next| L2["Leaf 2<br/>[20, 25, 30]"] -->|next| L3["Leaf 3<br/>[35, 40, 45]"]
    L3 -->|prev| L2 -->|prev| L1

    style L2 fill:#00b894,color:#fff
    style L3 fill:#00b894,color:#fff
```

For `range_search(18, 40)`:
1. B+ Tree traversal finds the leaf containing 20
2. Scan right through linked leaves collecting [20, 25, 30, 35, 40]
3. Stop when key > 40

### 6.3 Index Manager

The `IndexManager` acts as a registry mapping **(table_name, column_name)** to B+ Tree instances.

```cpp
class IndexManager {
    struct IndexEntry {
        std::string index_name;
        std::string table_name, column_name;
        DataType key_type;
        std::unique_ptr<BPlusTree<int>> int_tree;
        std::unique_ptr<BPlusTree<std::string>> str_tree;
    };
    std::unordered_map<std::string, std::unique_ptr<IndexEntry>> indexes_;
    // Key: "table_name.column_name"
};
```

#### Index Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Created: CREATE INDEX
    Created --> Updated: INSERT (auto)
    Updated --> Updated: INSERT / DELETE (auto)
    Updated --> Dropped: DROP TABLE
    Created --> Dropped: DROP TABLE
    Dropped --> [*]
```

#### CREATE INDEX Workflow

```mermaid
flowchart TD
    A["CREATE INDEX idx_price<br/>ON products (price)"] --> B["Get table schema<br/>from CatalogManager"]
    B --> C["Determine column<br/>data type (INT/VARCHAR)"]
    C --> D["Create BPlusTree<br/>(int or string)"]
    D --> E["Full table scan:<br/>read all existing records"]
    E --> F["For each record:<br/>tree.insert(key, page_id, slot_id)"]
    F --> G["Register in<br/>IndexManager map"]
    G --> H["✓ Index created"]
```

### 6.4 SQL Integration

#### Lexer Changes

Added two new keywords:

```diff
+ {TokenType::KW_INDEX}   // "INDEX"
+ {TokenType::KW_ON}      // "ON"
```

#### Parser Changes

- Modified `parse()` to peek after `CREATE` to distinguish `CREATE TABLE` vs `CREATE INDEX`
- Added `parse_create_index()` implementing: `CREATE INDEX <name> ON <table> (<column>);`
- Semantic checks: table must exist, column must exist in table

#### AST Changes

```cpp
struct CreateIndexStmt : public Statement {
    std::string index_name;
    std::string table_name;
    std::string column_name;
};
```

#### Executor Changes

| Operation | Index Integration |
|-----------|-------------------|
| `CREATE INDEX` | Calls `IndexManager::create_index()` — scans table, builds B+ Tree |
| `INSERT` | After inserting record, calls `IndexManager::insert_entry()` for all indexed columns |
| `DELETE` | After deleting record, calls `IndexManager::remove_entry()` for all indexed columns |
| `DROP TABLE` | Calls `IndexManager::drop_index()` for all columns before dropping |
| `SELECT` | Detects simple `column OP literal` WHERE clauses; uses `IndexManager::search_op()` if index exists |

#### Index-Accelerated SELECT

The executor uses a helper `extract_simple_comparison()` to detect indexable patterns:

```cpp
// Detectable patterns:
//   column = value
//   column < value
//   column > value
//   column <= value
//   column >= value
```

When a match is found **and** an index exists on that column:
1. The B+ Tree returns a set of `RecordID`s
2. Only those specific records are fetched from disk (no full scan)
3. Output shows `(used index)` to indicate the optimization

When no index is available, the executor falls back to a **full table scan**.

---

## 7. Testing and Verification

### 7.1 Test Suite Organization

The test suite (`src/test_main.cpp`) contains **18 tests** organized by week:

| Week | Tests | Description |
|------|-------|-------------|
| **1-2** (Storage) | 6 tests | Basic operations, volume, compaction, persistence, variable-length, edge cases |
| **3** (Buffer) | 1 test | Pin/unpin, dirty page flushing, LRU eviction under pool exhaustion |
| **4** (Catalog) | 2 tests | Schema creation/persistence, record serialization roundtrip |
| **6** (Parser) | 2 tests | Lexer tokenization accuracy, parser AST generation for all SQL types |
| **7** (Executor) | 1 test | End-to-end CREATE TABLE → INSERT → SELECT → DELETE → DROP TABLE |
| **8** (B+ Tree) | 5 tests | Basic ops, duplicate keys, deletion, string keys, volume (10K entries) |
| **8** (Index) | 1 test | Full integration: CREATE INDEX, index-accelerated SELECT, INSERT/DELETE maintenance |
| **8** (Performance) | 1 test | Benchmark: indexed vs non-indexed queries on 10K rows |

### 7.2 Week 8 Test Details

#### B+ Tree Unit Tests

**test_bplus_tree_basic:** Verifies insert, point search, range search, and operator search (`=`, `<`, `>`, `<=`, `>=`) on a small tree (order=4).

**test_bplus_tree_duplicates:** Inserts duplicate keys mapping to different RecordIDs; verifies all are returned on search; verifies selective removal.

**test_bplus_tree_delete:** Inserts 20 entries, deletes 10, verifies the remaining 10 are intact and deleted ones are gone.

**test_bplus_tree_string_keys:** Exercises `BPlusTree<std::string>` with string keys like "apple", "banana", "cherry"; verifies range search and operator search on strings.

**test_bplus_tree_volume:** Inserts 10,000 entries into a realistic tree (order=128), verifies all are searchable, deletes half, re-verifies.

#### Index Integration Test

Tests the complete lifecycle through the SQL executor:
1. Create table, insert 5 rows
2. SELECT without index → 2 rows, no `(used index)`
3. CREATE INDEX → success
4. SELECT with index → same 2 rows, `(used index)` confirmed
5. INSERT new row → index auto-updated, SELECT reflects new data
6. DELETE row → index auto-updated, SELECT reflects removal
7. DROP TABLE → indexes cleaned up

### 7.3 Test Results

```
=== Running Mini DBMS Test Suite ===

--- Week 1-2: Storage Layer Tests ---
[Test] Basic Operations...      Passed.
[Test] Volume...                Passed.
[Test] Compaction...            Passed.
[Test] Persistence...           Passed.
[Test] Variable Length...       Passed.
[Test] Edge Cases...            Passed.

--- Week 3: Buffer Manager Tests ---
[Test] Buffer Manager...        Passed.

--- Week 4: Catalog Manager Tests ---
[Test] Catalog Manager...       Passed.
[Test] Record Serialization...  Passed.

--- Week 6: Parser Tests ---
[Test] SQL Lexer...             Passed.
[Test] SQL Parser...            Passed.

--- Week 7: End-to-End Execution Tests ---
[Test] End-to-End SQL...        Passed.

--- Week 8: B+ Tree Unit Tests ---
[Test] B+ Tree Basic...         Passed.
[Test] B+ Tree Duplicates...    Passed.
[Test] B+ Tree Delete...        Passed.
[Test] B+ Tree String Keys...   Passed.
[Test] B+ Tree Volume (10K)...  Passed.

--- Week 8: Index Integration Tests ---
[Test] Index Integration...     Passed.

--- Week 8: Index Performance Benchmark ---
[Test] Index Performance...     Passed.

=== All 18 tests passed! ===
```

---

## 8. Performance Analysis

### 8.1 Benchmark Methodology

- **Dataset:** 10,000 rows in a table with columns `(id INT, value INT, label VARCHAR(50))`
- **value column:** Random integers 1–1000
- **id column:** Sequential 0–9999 (unique)
- **Measurement:** Average of 100 runs per query
- **Indexes created:** `idx_value` on `value`, `idx_id` on `id`

### 8.2 Results

| Query | Full Scan (µs) | Indexed (µs) | Speedup |
|-------|---------------|-------------|---------|
| `value = 500` (equality, ~10 matches) | 17,848 | 38 | **472×** |
| `value > 900` (range, ~1000 matches) | 18,952 | 3,806 | **5.0×** |
| `value <= 100` (range, ~1000 matches) | 19,105 | 4,144 | **4.6×** |
| `id = 5000` (unique equality, 1 match) | 17,514 | 17 | **1,031×** |

### 8.3 Analysis

```mermaid
graph LR
    subgraph "Full Table Scan (O(n))"
        FS1["Read ALL 10K rows"] --> FS2["Deserialize each"] --> FS3["Evaluate WHERE"] --> FS4["~18,000 µs"]
    end

    subgraph "B+ Tree Index (O(log n + k))"
        IX1["Tree traversal<br/>O(log₁₂₈ 10000) ≈ 2 levels"] --> IX2["Fetch k matching<br/>RecordIDs"] --> IX3["Read only those<br/>records from disk"]
    end
```

**Key Observations:**

1. **Equality lookups on unique columns** achieve the highest speedup (**1,031×**) because the B+ Tree returns exactly 1 RecordID, avoiding scanning 9,999 irrelevant rows.

2. **Equality lookups on non-unique columns** achieve **472× speedup** — the tree quickly locates ~10 matching records out of 10,000.

3. **Range queries** show moderate speedup (**4.6×–5.0×**) because they return ~1,000 rows (~10% of the table). The B+ Tree's linked leaf scan is efficient, but the I/O for fetching many records still dominates.

4. **Index creation overhead** is minimal: **43ms for 10,000 entries** — a one-time cost that pays for itself after just 2–3 queries.

5. **Full scan is constant** regardless of query selectivity (~18,000 µs), confirming O(n) behavior.

### 8.4 When Indexes Help Most

| Scenario | Speedup | Why |
|----------|---------|-----|
| Unique key lookup | **1000×+** | O(log n) vs O(n) |
| Low-selectivity equality | **100×–500×** | Few matching records |
| Narrow range query | **10×–50×** | Modest result set |
| Wide range query (>30% of table) | **1×–5×** | Still reading many records |
| Full table scan (no WHERE) | **1× (no benefit)** | Index not used |

---

## 9. Conclusions and Future Work

### 9.1 Summary of Accomplishments (Weeks 5–8)

| Week | Deliverable | Status |
|------|-------------|--------|
| **5** | Module integration + functional testing | ✅ Complete |
| **6** | SQL Lexer + Recursive-descent Parser + AST | ✅ Complete |
| **7** | Query Execution Engine (SELECT, INSERT, DELETE, DDL) | ✅ Complete |
| **8** | B+ Tree Index + CREATE INDEX + Index-accelerated queries | ✅ Complete |

### 9.2 Key Design Decisions

1. **In-memory B+ Trees vs disk-based:** Chose in-memory for simplicity. Trees are rebuilt via table scan on `CREATE INDEX`. This trade-off keeps the implementation clean while demonstrating the core algorithm.

2. **Template B+ Tree:** Single implementation handles both `INT` and `VARCHAR` keys through C++ templates.

3. **Automatic index maintenance:** Indexes are transparently updated on every INSERT and DELETE — no manual intervention needed.

4. **Semantic checks in the parser:** Catching errors early (e.g., unknown table/column) before reaching the executor improves the user experience.

### 9.3 Future Work (Weeks 9–11)

- **Rule-based query optimization:** Prefer index scans over full scans when indexes are available for compound WHERE clauses (AND/OR)
- **Transaction support:** BEGIN, COMMIT, ABORT with write-ahead logging
- **Disk-based indexes:** Persist B+ Trees to disk for durability
- **Multi-column indexes:** Support composite keys
- **EXPLAIN/query plan:** Show whether an index will be used before executing

---

*End of Report*
