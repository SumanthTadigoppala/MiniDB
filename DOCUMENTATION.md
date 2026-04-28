# MiniDB — Complete Codebase Documentation

**Course:** Database Engineering  
**Project:** Educational Relational DBMS built from scratch in C++17  
**Started:** January 16, 2026  

---

## Table of Contents

1. [Project Overview](#1-project-overview)
2. [System Architecture](#2-system-architecture)
3. [File Structure](#3-file-structure)
4. [Constants and Common Types](#4-constants-and-common-types)
5. [Module 1 — Storage Manager](#5-module-1--storage-manager)
6. [Module 2 — Buffer Manager](#6-module-2--buffer-manager)
7. [Module 3 — Catalog Manager](#7-module-3--catalog-manager)
8. [Module 4 — Query Parser](#8-module-4--query-parser)
9. [Module 5 — Query Execution Engine](#9-module-5--query-execution-engine)
10. [Module 6 — Index Manager (B+ Tree)](#10-module-6--index-manager-b-tree)
11. [Module 7 — Query Optimizer](#11-module-7--query-optimizer)
12. [Module 8 — Transaction Manager](#12-module-8--transaction-manager)
13. [Module 9 — JOIN Engine](#13-module-9--join-engine)
14. [SQL Grammar Reference](#14-sql-grammar-reference)
15. [Data Flow: Query Lifecycle](#15-data-flow-query-lifecycle)
16. [Building and Running](#16-building-and-running)
17. [Test Suite](#17-test-suite)
18. [Design Decisions and Limitations](#18-design-decisions-and-limitations)

---

## 1. Project Overview

MiniDB is a self-contained, disk-based relational DBMS written in C++17 with zero external dependencies. Every subsystem — from raw disk I/O to SQL parsing to B+ tree indexing — is implemented from scratch to expose the internals of a real database engine.

### Supported SQL

```sql
CREATE TABLE employees (id INT, name VARCHAR(50), dept_id INT);
DROP TABLE employees;
INSERT INTO employees VALUES (1, 'Alice', 10);
SELECT * FROM employees WHERE id > 1;
SELECT employees.name, departments.dept_name
    FROM employees
    INNER JOIN departments ON employees.dept_id = departments.id;
DELETE FROM employees WHERE id = 2;
CREATE INDEX idx_id ON employees (id);
BEGIN;
COMMIT;
ABORT;  -- or ROLLBACK
```

### Data Types

| Type | Storage | Notes |
|------|---------|-------|
| `INT` | 4 bytes (fixed) | 32-bit signed integer |
| `VARCHAR(n)` | 4 bytes length prefix + up to n bytes | Variable-length UTF-8 string |

---

## 2. System Architecture

```
┌─────────────────────────────────────────────────────────┐
│                    User / Application                    │
└───────────────────────────┬─────────────────────────────┘
                            │ SQL string
┌───────────────────────────▼─────────────────────────────┐
│                     Query Parser                         │
│   Lexer → Tokens → Parser → AST → Semantic Checks       │
│   (lexer.cpp / parser.cpp / ast.h)                       │
└───────────────────────────┬─────────────────────────────┘
                            │ AST (Statement*)
┌───────────────────────────▼─────────────────────────────┐
│                  Query Optimizer                         │
│   Rule-based: prefer INDEX_SCAN over FULL_SCAN          │
│   (optimizer.cpp / query_plan.h)                        │
└───────────────────────────┬─────────────────────────────┘
                            │ QueryPlan
┌───────────────────────────▼─────────────────────────────┐
│                  Execution Engine                        │
│   SELECT / INSERT / DELETE / DDL / JOIN / Transactions  │
│   (executor.cpp)                                        │
└──────┬─────────────────┬──────────────────┬─────────────┘
       │                 │                  │
┌──────▼──────┐  ┌───────▼──────┐  ┌───────▼──────────────┐
│   Catalog   │  │Index Manager │  │ Transaction Manager   │
│  Manager   │  │  (B+ Tree)   │  │  (Undo Log / ABORT)   │
│(catalog.cpp)│  │(index_mgr + │  │(transaction_mgr.cpp)  │
│             │  │ bplus_tree) │  └───────────────────────┘
└──────┬──────┘  └───────┬──────┘
       │                 │
┌──────▼─────────────────▼────────────────────────────────┐
│                   Buffer Manager                         │
│          LRU Pool (64 frames, 4 KB each)                 │
│          (buffer_manager.cpp)                            │
└───────────────────────────┬─────────────────────────────┘
                            │
┌───────────────────────────▼─────────────────────────────┐
│                   Storage Manager                        │
│   DiskManager  ·  Page  ·  Table                        │
│   Single .db file  ·  4 KB pages  ·  Slot directory     │
│   (disk_manager.cpp / page.cpp / table.cpp)             │
└─────────────────────────────────────────────────────────┘
                            │
                    minidb.db (single file)
```

---

## 3. File Structure

```
MiniDB/
├── CMakeLists.txt              Build configuration
├── DOCUMENTATION.md            This file
├── SLIDES.md                   Presentation slides
│
├── include/                    Header files
│   ├── common.h                PAGE_SIZE, PageID, SlotID constants
│   ├── buffer/
│   │   └── buffer_manager.h
│   ├── catalog/
│   │   └── catalog_manager.h
│   ├── execution/
│   │   ├── executor.h
│   │   ├── optimizer.h
│   │   └── query_plan.h
│   ├── index/
│   │   ├── bplus_tree.h
│   │   └── index_manager.h
│   ├── parser/
│   │   ├── ast.h
│   │   ├── lexer.h
│   │   └── parser.h
│   ├── storage/
│   │   ├── disk_manager.h
│   │   ├── page.h
│   │   └── table.h
│   └── transaction/
│       └── transaction_manager.h
│
└── src/                        Implementation files
    ├── buffer/buffer_manager.cpp
    ├── catalog/catalog_manager.cpp
    ├── execution/
    │   ├── executor.cpp
    │   └── optimizer.cpp
    ├── index/
    │   ├── bplus_tree.cpp
    │   └── index_manager.cpp
    ├── parser/
    │   ├── lexer.cpp
    │   └── parser.cpp
    ├── storage/
    │   ├── disk_manager.cpp
    │   ├── page.cpp
    │   └── table.cpp
    ├── transaction/
    │   └── transaction_manager.cpp
    ├── server_main.cpp          TCP server entry point (WSL/Linux)
    ├── client_main.cpp          TCP client REPL (WSL/Linux)
    ├── shell_main.cpp           Standalone interactive shell (Windows/WSL)
    └── test_main.cpp            Full test suite
```

---

## 4. Constants and Common Types

**File:** `include/common.h`

```cpp
constexpr uint32_t PAGE_SIZE       = 4096;  // bytes per page
constexpr uint32_t PAGE_HEADER_SIZE = 12;   // bytes for page header
constexpr uint32_t SLOT_SIZE       = 8;     // bytes per slot entry

using PageID = int32_t;   // page index in the .db file (-1 = invalid)
using SlotID = int32_t;   // slot index within a page
constexpr PageID INVALID_PAGE_ID = -1;
```

A `RecordID` (used by the index) is a `{PageID, SlotID}` pair identifying a specific record's physical location.

---

## 5. Module 1 — Storage Manager

**Week 2 | Files:** `disk_manager.{h,cpp}`, `page.{h,cpp}`, `table.{h,cpp}`

### 5.1 DiskManager

Manages raw page I/O against a single binary file (`minidb.db`).

| Method | Description |
|--------|-------------|
| `allocate_page()` | Appends a new 4 KB page at the end of the file; returns its `PageID` |
| `read_page(id, buf)` | Reads 4096 bytes from offset `id × PAGE_SIZE` into `buf` |
| `write_page(id, buf)` | Writes 4096 bytes to offset `id × PAGE_SIZE` |
| `close()` | Flushes and closes the file stream |

Page IDs are contiguous integers starting at 0. The file grows by one page at a time.

### 5.2 Page Layout

Each 4 KB page uses a **slot directory** layout:

```
Byte 0–3   : num_slots       (uint32_t)
Byte 4–7   : free_space_end  (uint32_t) — offset where free space ends
Byte 8–11  : next_page_id    (int32_t)  — linked list to next page (-1 = last)
Byte 12+   : slot directory  — array of (offset: int32_t, length: uint32_t) per slot
...        : free space (grows down from the end)
...        : records (packed from byte PAGE_SIZE downward)
```

Records are stored from the **end** of the page growing upward; the slot directory grows from the header downward. A slot with `offset = -1` marks a deleted record.

| Method | Description |
|--------|-------------|
| `insert_record(data, len)` | Inserts a record; returns `SlotID`. Throws if page is full |
| `delete_record(slot_id)` | Marks slot offset as -1 (tombstone) |
| `get_record(slot_id, buf, len)` | Copies record bytes into `buf`; returns false if deleted |
| `compact()` | Defragments the page in place, reclaiming tombstone space |
| `get_free_space()` | Returns bytes available for new records |

### 5.3 Table

A **Table** is a singly-linked chain of pages, all stored in the same `.db` file.

| Method | Description |
|--------|-------------|
| `insert_record(data, len)` | Finds the last page with enough space; allocates a new page if needed. Returns `{PageID, SlotID}` |
| `delete_record(page_id, slot_id)` | Calls `Page::delete_record` on the correct page |
| `select_all()` | Traverses the entire page chain and returns all non-deleted rows as `vector<Row>` |
| `get_last_page_id()` | Traverses chain; used by TransactionManager for undo logging |

---

## 6. Module 2 — Buffer Manager

**Week 3 | Files:** `buffer_manager.{h,cpp}`

The buffer manager sits between the executor and the disk manager, caching frequently accessed pages in RAM.

### Pool Configuration

- Default pool size: **64 frames** × 4 KB = 256 KB of RAM
- Replacement policy: **LRU (Least Recently Used)**

### Internal Data Structures

| Structure | Purpose |
|-----------|---------|
| `vector<Page> pool_` | The actual in-memory page frames |
| `vector<FrameDescriptor> descriptors_` | Per-frame metadata: `page_id`, `dirty`, `pin_count`, `valid` |
| `unordered_map<PageID, int> page_table_` | Maps PageID → frame index (O(1) lookup) |
| `list<int> lru_list_` | Doubly-linked LRU list of unpinned frame indices |
| `unordered_map<int, list::iterator> lru_map_` | Maps frame → LRU position (O(1) removal) |
| `list<int> free_list_` | Frames that have never been used |

### Operations

| Method | Description |
|--------|-------------|
| `fetch_page(page_id)` | Returns pointer to in-memory page; loads from disk on miss; pins it |
| `new_page()` | Allocates a new disk page, loads it into pool; returns `{page_id, Page*}` |
| `unpin_page(page_id, dirty)` | Decrements pin count; if dirty=true, marks frame dirty |
| `flush_page(page_id)` | Writes a specific dirty page to disk |
| `flush_all()` | Writes all dirty pages to disk |

### Eviction Flow

When a new page needs to be loaded and no free frames exist:
1. Take the front of `lru_list_` (least recently used, unpinned frame)
2. If dirty → write its current content to disk
3. Evict the old page from `page_table_`
4. Load the new page into that frame

> **Note:** The executor currently uses `DiskManager` directly (bypassing the buffer manager) for simplicity. The buffer manager is fully functional and tested independently.

---

## 7. Module 3 — Catalog Manager

**Week 4 | Files:** `catalog_manager.{h,cpp}`

The catalog stores table schema metadata **persistently** inside the same `minidb.db` file using two reserved system tables.

### System Tables Layout (Pages 0 and 1)

```
Page 0 — sys_tables:
  Fields: [table_name VARCHAR(64)] [first_page_id INT]
  One record per user table.

Page 1 — sys_columns:
  Fields: [table_name VARCHAR(64)] [col_name VARCHAR(64)]
          [col_type INT] [max_length INT]
  One record per column per user table.
```

### In-Memory Cache

At startup, `load_from_disk()` reads all records from `sys_tables` and `sys_columns` and populates:

```cpp
unordered_map<string, TableInfo> tables_;
```

All subsequent lookups (`table_exists`, `get_table`) are O(1) hash map operations.

### Key Operations

| Method | Description |
|--------|-------------|
| `create_table(name, columns)` | Writes to `sys_tables` + `sys_columns`; allocates first data page |
| `drop_table(name)` | Removes records from both system tables (data pages are orphaned — educational simplification) |
| `get_table(name)` | Returns `TableInfo` with schema + `first_page_id` |
| `serialize_record(info, values)` | Converts string values to binary layout: INT→4B fixed, VARCHAR→4B length + bytes |
| `deserialize_record(info, data, len)` | Converts binary record back to `vector<string>` |

### Record Serialization Format

```
For each column in schema order:
  INT:      [4 bytes little-endian int32_t]
  VARCHAR:  [4 bytes uint32_t length] [length bytes of UTF-8 text]
```

---

## 8. Module 4 — Query Parser

**Week 6 | Files:** `lexer.{h,cpp}`, `parser.{h,cpp}`, `ast.h`

The parser converts a raw SQL string into an Abstract Syntax Tree (AST).

### 8.1 Lexer

Converts the input string into a stream of typed tokens. Case-insensitive for keywords.

**Keywords recognized:**
`SELECT`, `INSERT`, `INTO`, `VALUES`, `DELETE`, `FROM`, `WHERE`, `CREATE`, `DROP`, `TABLE`,
`AND`, `OR`, `INT`, `VARCHAR`, `NOT`, `NULL`, `INDEX`, `ON`, `BEGIN`, `COMMIT`, `ABORT`,
`ROLLBACK`, `JOIN`, `INNER`, `LEFT`, `RIGHT`, `CROSS`, `OUTER`

**Other tokens:**
Identifiers, integer literals, string literals (`'...'` or `"..."`),
operators (`=`, `!=`, `<>`, `<`, `>`, `<=`, `>=`),
punctuation (`(`, `)`, `,`, `;`, `*`, `.`)

### 8.2 AST Node Hierarchy

```
Statement
├── CreateTableStmt   { table_name, columns[] }
├── DropTableStmt     { table_name }
├── InsertStmt        { table_name, values[] }
├── SelectStmt        { table_name, columns[], column_qualifiers[],
│                       select_all, where_clause, joins[] }
├── DeleteStmt        { table_name, where_clause }
├── CreateIndexStmt   { index_name, table_name, column_name }
├── BeginStmt
├── CommitStmt
└── AbortStmt

Expr
├── ColumnRefExpr     { table_qualifier, column_name }
├── IntLiteralExpr    { int32_t value }
├── StringLiteralExpr { string value }
└── BinaryExpr        { BinOp op, left, right }
                        BinOp: EQ, NEQ, LT, GT, LTE, GTE, AND, OR

JoinClause            { JoinType, table_name, condition (Expr*) }
JoinType: INNER, LEFT, RIGHT, CROSS
```

### 8.3 Parser

Recursive descent parser with three expression precedence levels:

```
parse_expression()      ← OR  (lowest)
  parse_and_expression()  ← AND
    parse_comparison()      ← =, !=, <, >, <=, >=
      parse_primary()         ← column, literal, (expr)  (highest)
```

**Semantic checks performed at parse time** (requires CatalogManager):
- Table must exist (for SELECT, INSERT, DELETE, CREATE INDEX)
- Table must not exist (for CREATE TABLE)
- Column names must belong to the table (single-table queries)
- Value count must match column count (INSERT)

---

## 9. Module 5 — Query Execution Engine

**Week 7 + Week 10 | File:** `executor.{h,cpp}`

The executor receives an AST node and carries out the corresponding operation.

### 9.1 Dispatch Table

```cpp
void execute(Statement* stmt):
  CREATE_TABLE  → execute_create_table()
  DROP_TABLE    → execute_drop_table()
  INSERT        → execute_insert()
  SELECT        → execute_select()  (→ execute_select_join() if JOINs present)
  DELETE_STMT   → execute_delete()
  CREATE_INDEX  → execute_create_index()
  BEGIN_TXN     → execute_begin()
  COMMIT_TXN    → execute_commit()
  ABORT_TXN     → execute_abort()
```

### 9.2 SELECT Execution (Single Table)

```
1. Load TableInfo from CatalogManager
2. Determine projection columns (col_indices, col_names)
3. Ask Optimizer → QueryPlan (FULL_SCAN or INDEX_SCAN)
4a. INDEX_SCAN path:
      index_mgr.search_op() → list of RecordIDs
      For each RecordID: read_page → get_record → deserialize → evaluate full WHERE
4b. FULL_SCAN path:
      table.select_all() → raw rows
      For each row: deserialize → evaluate WHERE
5. Project requested columns
6. Pretty-print as bordered table
7. Print row count + access method used
```

### 9.3 WHERE Expression Evaluation

`evaluate_where(Expr*, TableInfo, row)` recursively evaluates the expression tree:
- `AND` → short-circuit left && right
- `OR`  → short-circuit left || right
- Comparison → resolve column references to values, compare as INT or string

### 9.4 INSERT

```
1. Serialize values → binary record
2. (Transaction active) → snapshot last page via TransactionManager
3. table.insert_record()
4. For each indexed column → index_mgr.insert_entry()
```

### 9.5 DELETE

```
1. Optimizer → access plan
2. Collect candidate rows (with PageID + SlotID) via scan or index
3. For each candidate:
   a. Evaluate full WHERE filter
   b. (Transaction active) → snapshot the page
   c. table.delete_record()
   d. Remove from all indexes
```

### 9.6 JOIN Execution (execute_select_join)

Implements **chained nested-loop join** supporting INNER, LEFT, RIGHT, and CROSS joins.

**Internal row format during join:**
```cpp
struct JoinCol {
    string table;    // owning table name
    string name;     // column name
    DataType type;
    string val;      // value (or "NULL" for outer join padding)
    bool is_null;
};
```

**Algorithm for each JOIN clause:**

```
INNER / LEFT / CROSS:
  for left_row in current_result:
    for right_row in right_table:
      combined = concat(left_row, right_row)
      if CROSS or eval_join_expr(ON, combined):
        emit combined
    if no match and LEFT JOIN:
      emit concat(left_row, null_padding)

RIGHT:
  for right_row in right_table:
    for left_row in current_result:
      combined = concat(left_row, right_row)
      if eval_join_expr(ON, combined):
        emit combined
    if no match:
      emit concat(null_padding, right_row)
```

After all joins, apply the WHERE clause, then project and print.

---

## 10. Module 6 — Index Manager (B+ Tree)

**Week 8 | Files:** `bplus_tree.{h,cpp}`, `index_manager.{h,cpp}`

### 10.1 B+ Tree

Template class `BPlusTree<KeyType>` — works with `int` and `std::string` keys.

- **Order:** configurable (default 128 for production, 4 for tests)
- **Leaf nodes:** store `(key, RecordID)` pairs, linked in sorted order for range scans
- **Internal nodes:** store separator keys and child pointers
- **Duplicate keys:** supported — multiple `RecordID`s per key (same value in multiple rows)

| Operation | Complexity |
|-----------|-----------|
| `insert(key, page_id, slot_id)` | O(log n) |
| `search(key)` → `vector<RecordID>` | O(log n) |
| `range_search(key, op)` | O(log n + result size) |
| `remove(key, page_id, slot_id)` | O(log n) |
| `size()` | O(1) |

### 10.2 IndexManager

Manages a collection of B+ trees, keyed by `"table_name.column_name"`.

Each `IndexEntry` holds:
- `unique_ptr<BPlusTree<int>>` (for INT columns)
- `unique_ptr<BPlusTree<string>>` (for VARCHAR columns)

**Index lifecycle:**
- `create_index()` — scans the full table and bulk-inserts all existing values
- `insert_entry()` — called by executor on every INSERT
- `remove_entry()` — called by executor on every DELETE
- `drop_index()` — destroys the in-memory tree
- `search_op()` — dispatches `=` to point search, range operators to `range_search`

> **Note:** Indexes are in-memory only and are rebuilt from the table data on restart (no index persistence across process restarts).

---

## 11. Module 7 — Query Optimizer

**Week 9 | Files:** `optimizer.{h,cpp}`, `query_plan.h`

Rule-based, no cost model. Rules applied in priority order:

| Priority | Rule | Access Method |
|----------|------|---------------|
| 1 (highest) | Equality predicate (`=`) on indexed column | INDEX_SCAN |
| 2 | Range predicate (`<`, `>`, `<=`, `>=`) on indexed column | INDEX_SCAN |
| 3 | AND with one or both sides indexable → pick best | INDEX_SCAN |
| 4 (lowest) | OR condition, or no index available | FULL_SCAN |

**QueryPlan output:**
```cpp
struct QueryPlan {
    AccessMethod method;     // FULL_SCAN or INDEX_SCAN
    IndexScanInfo index_info; // column, value, op, col_type (if INDEX_SCAN)
};
```

The optimizer narrows candidates via the index; the executor **always** re-evaluates the full WHERE expression for correctness on compound predicates (e.g., `col1 = 1 AND col2 > 5` where only `col1` is indexed).

---

## 12. Module 8 — Transaction Manager

**Week 9 | File:** `transaction_manager.{h,cpp}`

Single-session, in-memory **physical undo logging**.

### Protocol

```
BEGIN   → clear undo log, set state = ACTIVE
  INSERT/DELETE → executor calls log_page_before_write(page_id)
                  first time per page: reads current disk content → saves in undo_log_
  (writes proceed normally to disk)
COMMIT  → discard undo log, set state = IDLE
ABORT   → replay undo_log_ in LIFO order:
           write each before-image back to disk
           rebuild all in-memory indexes for modified tables
           set state = IDLE
```

### UndoEntry

```cpp
struct UndoEntry {
    PageID page_id;
    char before_image[PAGE_SIZE];   // full 4 KB snapshot
};
```

### Constraints and Limitations

| Limitation | Reason |
|-----------|--------|
| In-memory log only | Crashes lose the log — educational scope |
| Single session | No concurrent transactions |
| DDL inside transaction rejected | Simplicity |
| Page leak on aborted INSERT that caused new page allocation | The orphaned page is unreachable and harmless |

---

## 13. Module 9 — JOIN Engine

**Week 10 | File:** `executor.cpp` (join-specific section)

### Supported Join Types

| Syntax | Type | Behaviour |
|--------|------|-----------|
| `JOIN` / `INNER JOIN` | Inner | Only matching rows |
| `LEFT [OUTER] JOIN` | Left outer | All left rows; NULLs for unmatched right |
| `RIGHT [OUTER] JOIN` | Right outer | All right rows; NULLs for unmatched left |
| `CROSS JOIN` | Cartesian | Every combination; no ON condition |

### Qualified Column References

In SELECT lists and WHERE/ON conditions, columns may be qualified:

```sql
SELECT employees.name, departments.dept_name
FROM employees JOIN departments ON employees.dept_id = departments.id
WHERE departments.dept_name = 'Engineering';
```

Unqualified names resolve to the first matching column across all tables in the join.

### Output Format

Column headers in `SELECT *` are always prefixed: `table.column`.
Outer join NULL padding is displayed as the literal string `NULL`.

---

## 14. SQL Grammar Reference

```
statement ::=
    CREATE TABLE name ( col_def {, col_def} )
  | DROP TABLE name
  | INSERT INTO name VALUES ( value {, value} )
  | SELECT col_list FROM name { join_clause } [ WHERE expr ]
  | DELETE FROM name [ WHERE expr ]
  | CREATE INDEX name ON name ( name )
  | BEGIN
  | COMMIT
  | ABORT | ROLLBACK

col_def   ::= name ( INT | VARCHAR ( n ) )

col_list  ::= * | qualified_col {, qualified_col}

qualified_col ::= name | name.name

join_clause ::=
    [ INNER ] JOIN name ON expr
  | LEFT  [ OUTER ] JOIN name ON expr
  | RIGHT [ OUTER ] JOIN name ON expr
  | CROSS JOIN name

expr ::=
    expr AND expr
  | expr OR expr
  | operand op operand
  | ( expr )

operand ::= qualified_col | integer_literal | string_literal

op ::= = | != | <> | < | > | <= | >=

value ::= integer_literal | string_literal
```

---

## 15. Data Flow: Query Lifecycle

### Example: `SELECT * FROM employees JOIN departments ON employees.dept_id = departments.id WHERE departments.dept_name = 'Engineering';`

```
Step 1  [Lexer]
  Tokens: KW_SELECT, STAR, KW_FROM, IDENT(employees),
          KW_JOIN, IDENT(departments), KW_ON,
          IDENT(employees), DOT, IDENT(dept_id), OP_EQ,
          IDENT(departments), DOT, IDENT(id),
          KW_WHERE, IDENT(departments), DOT, IDENT(dept_name),
          OP_EQ, STRING('Engineering')

Step 2  [Parser]
  SelectStmt {
    table_name: "employees",
    select_all: true,
    joins: [ JoinClause { INNER, "departments",
               BinaryExpr(EQ, employees.dept_id, departments.id) } ],
    where_clause: BinaryExpr(EQ, departments.dept_name, "Engineering")
  }

Step 3  [Executor — execute_select_join]
  a. Scan employees table  → 4 rows (Alice, Bob, Charlie, Dave)
  b. Scan departments table → 2 rows (Engineering, Marketing)
  c. Nested loop INNER JOIN on ON condition:
       Alice  + Engineering ✓ (10 == 10)
       Bob    + Marketing   ✓ (20 == 20)
       Charlie+ Engineering ✓ (10 == 10)
       Dave   — no match (30 not in departments)
     Result: 3 combined rows
  d. Apply WHERE: keep only Engineering rows
     Result: Alice + Engineering, Charlie + Engineering  (2 rows)
  e. Project SELECT * → all columns with table.col headers
  f. Pretty-print

Step 4  [Output]
  +--------------+----------------+-------------------+...
  | employees.id | employees.name | employees.dept_id |...
  +--------------+----------------+-------------------+...
  | 1            | Alice          | 10                |...
  | 3            | Charlie        | 10                |...
  +--------------+----------------+-------------------+...
  2 row(s) returned. [nested loop join]
```

---

## 16. Building and Running

### Prerequisites

- C++17 compiler (g++ 10+ or clang++ 12+)
- CMake 3.10+ (for server/client targets on Linux/WSL)
- TDM-GCC-64 (Windows native builds)

### Windows (Git Bash / TDM-GCC)

```bash
cd "c:/Users/kiran/Music/MiniDB"

# Build interactive shell
/c/TDM-GCC-64/bin/g++ -std=c++17 -I include \
  src/parser/lexer.cpp src/parser/parser.cpp \
  src/execution/executor.cpp src/execution/optimizer.cpp \
  src/catalog/catalog_manager.cpp src/storage/disk_manager.cpp \
  src/storage/table.cpp src/storage/page.cpp \
  src/buffer/buffer_manager.cpp src/index/bplus_tree.cpp \
  src/index/index_manager.cpp src/transaction/transaction_manager.cpp \
  src/shell_main.cpp -o build/minidb_shell.exe

# Build test runner
# (same flags but with src/test_main.cpp, output build/minidb_test.exe)
```

### Linux / WSL (CMake)

```bash
cd build
cmake ..
make
./minidb_test    # run tests
./minidb_server  # start server on port 9090
./minidb_client  # connect REPL
```

### Running the Interactive Shell

```bash
./build/minidb_shell.exe         # uses minidb.db by default
./build/minidb_shell.exe mydb.db # specify a different database file
```

```
minidb> CREATE TABLE t (id INT, name VARCHAR(20));
minidb> INSERT INTO t VALUES (1, 'Alice');
minidb> SELECT * FROM t;
minidb> exit
```

---

## 17. Test Suite

**File:** `src/test_main.cpp`  
**Binary:** `build/minidb_test.exe`

| Week | Test Function | What it covers |
|------|---------------|----------------|
| 1-2 | `test_basic()` | Insert, select, delete one record |
| 1-2 | `test_volume()` | 500 records across multiple pages |
| 1-2 | `test_compaction()` | Page compact after deletes |
| 1-2 | `test_persistence()` | Data survives DiskManager close/reopen |
| 1-2 | `test_variable_length()` | Mixed-length VARCHAR records |
| 1-2 | `test_edge_cases()` | Page boundary, empty page |
| 3   | `test_buffer_manager()` | LRU eviction, pin/unpin, dirty flush |
| 4   | `test_catalog_manager()` | Create/drop tables, schema persistence |
| 4   | `test_serialization()` | INT + VARCHAR binary round-trip |
| 6   | `test_lexer()` | Token recognition for all SQL keywords |
| 6   | `test_parser()` | AST construction for all statement types |
| 7   | `test_end_to_end()` | Full SELECT/INSERT/DELETE/DROP cycle |
| 8   | `test_bplus_tree_basic()` | Insert, search, basic splits |
| 8   | `test_bplus_tree_duplicates()` | Multiple records per key |
| 8   | `test_bplus_tree_delete()` | Delete and underflow handling |
| 8   | `test_bplus_tree_string_keys()` | VARCHAR key ordering |
| 8   | `test_bplus_tree_volume()` | 10,000 entries |
| 8   | `test_index_integration()` | Full index lifecycle with executor |
| 8   | `test_index_performance_benchmark()` | Index vs full scan speedup |
| 9   | `test_optimizer()` | All 7 optimization rules |
| 9   | `test_transactions()` | BEGIN/COMMIT/ABORT, index consistency |
| 10  | `test_join()` | INNER, LEFT, RIGHT, CROSS, WHERE, projection |

Run all tests:
```bash
./build/minidb_test.exe
# Expected: === All tests passed! ===
```

---

## 18. Design Decisions and Limitations

### Design Decisions

| Decision | Rationale |
|----------|-----------|
| Single `.db` file for everything | Simplicity; system catalog lives in pages 0 and 1 |
| Slot directory page layout | Standard DBMS technique; supports variable-length records |
| LRU buffer pool | Classic, well-understood replacement policy |
| Physical undo logging | Simplest correct abort implementation |
| Rule-based optimizer (no cost model) | Teaches index utilization without statistics complexity |
| Nested loop join | Simple to implement and reason about; correct for all join types |
| In-memory B+ tree | Focus on algorithm; avoids disk-based tree complexity |
| Template B+ tree `BPlusTree<K>` | Reuses same structure for INT and VARCHAR indexes |

### Current Limitations

| Limitation | Description |
|-----------|-------------|
| No index persistence | Indexes are rebuilt from table data on restart |
| No crash recovery | Undo log is in-memory; crashes lose uncommitted data |
| Single session | One user at a time; no concurrency control (locks, MVCC) |
| No aggregate functions | `COUNT`, `SUM`, `AVG`, `MIN`, `MAX` not supported |
| No `GROUP BY` / `HAVING` | Not implemented |
| No subqueries | `SELECT ... WHERE col IN (SELECT ...)` not supported |
| No `UNION` / `INTERSECT` | Set operations not supported |
| Page leak on abort | Aborted INSERTs that allocated new pages leave orphaned pages |
| Buffer manager bypassed | Executor calls `DiskManager` directly; `BufferManager` is tested but not wired into the query path |
| No `NULL` column type | `NULL` only appears as outer join padding |
