# MiniDB — Presentation Slides
### Mini DBMS Project | Database Engineering Course

---

# SLIDE 1 — Title
 
```
╔══════════════════════════════════════════════════════════════╗
║                                                              ║
║              MiniDB: Building a RDBMS from Scratch           ║
║                                                              ║
║         Database Engineering Course — January 2026          ║
║                                                              ║
║    Storage · Buffer · Catalog · Parser · Executor            ║
║    B+ Tree · Optimizer · Transactions · JOINs               ║
║                                                              ║
╚══════════════════════════════════════════════════════════════╝
```

**Language:** C++17  
**Lines of Code:** ~3,500 across 30 source files  
**External Dependencies:** None  

---

# SLIDE 2 — Project Goal

## What we built

> A fully functional, disk-based Relational DBMS written entirely from scratch

### Why from scratch?

- Understanding **how** a DBMS works internally, not just how to use one
- Every component — I/O, caching, parsing, indexing — built by hand

### Supported SQL

```sql
CREATE TABLE  ·  DROP TABLE   ·  INSERT INTO
SELECT (with WHERE, JOINs)   ·  DELETE FROM
CREATE INDEX  ·  BEGIN  ·  COMMIT  ·  ABORT
```

### Data types: `INT` · `VARCHAR(n)`

---

# SLIDE 3 — System Architecture

```
┌─────────────────────────────────────────┐
│            SQL Input (User)             │
└────────────────────┬────────────────────┘
                     │
            ┌────────▼────────┐
            │  Query Parser   │  lexer → tokens → AST
            │  + Semantic     │  (lexer.cpp / parser.cpp)
            │    Checks       │
            └────────┬────────┘
                     │ AST
            ┌────────▼────────┐
            │   Optimizer     │  Rule-based: prefer INDEX_SCAN
            └────────┬────────┘
                     │ QueryPlan
            ┌────────▼────────┐
            │    Executor     │  SELECT · INSERT · DELETE
            │   (+ JOIN)      │  DDL · Transactions
            └──┬──────┬──────┘
               │      │
       ┌───────▼──┐ ┌─▼──────────┐ ┌────────────────┐
       │ Catalog  │ │   Index    │ │  Transaction   │
       │ Manager  │ │  Manager   │ │   Manager      │
       │(schemas) │ │ (B+ Tree)  │ │ (Undo Log)     │
       └───┬──────┘ └─┬──────────┘ └────────────────┘
           │           │
       ┌───▼───────────▼──────────┐
       │      Buffer Manager      │  64-frame LRU pool
       └──────────────┬───────────┘
                      │
       ┌──────────────▼───────────┐
       │      Storage Layer       │  DiskManager · Page · Table
       │       minidb.db          │  4 KB pages · Slot directory
       └──────────────────────────┘
```

---

# SLIDE 4 — Week 1-2: Storage Layer

## The Foundation: Raw Disk I/O

### Single file: `minidb.db`

All data — user tables, system catalog, everything — lives in **one binary file**.

### Page Layout (4 KB each)

```
┌─────────────────────────────────────────────┐
│ Header (12 bytes)                           │
│   num_slots | free_space_end | next_page_id │
├─────────────────────────────────────────────┤
│ Slot Directory → grows downward             │
│   [offset, length] per record               │
├─────────────────────────────────────────────┤
│              Free Space                     │
├─────────────────────────────────────────────┤
│ Records  ← grows upward from end            │
│   [record N] ... [record 1] [record 0]      │
└─────────────────────────────────────────────┘
```

### Table = Linked List of Pages

```
Page 3 ──next──► Page 7 ──next──► Page 12 ──next──► -1 (end)
```

- Record deleted → slot offset set to -1 (tombstone)
- `Page::compact()` reclaims tombstone space

---

# SLIDE 5 — Week 3: Buffer Manager

## In-Memory Page Cache (LRU)

### Why a buffer pool?

Disk I/O is **~1000× slower** than RAM. Caching hot pages in memory is essential.

### Configuration
- **Pool size:** 64 frames × 4 KB = 256 KB RAM
- **Policy:** LRU (Least Recently Used)

### How it works

```
fetch_page(page_id):
  1. Is page in pool? (O(1) hash map)
     YES → pin it, move to MRU end of LRU list, return it
     NO  → need to load from disk:
  2. Free frame available? Use it
     No free frame → evict LRU (front of list):
       if dirty → write to disk first
  3. Load page into frame, pin it
```

### Frame Descriptor
```cpp
struct FrameDescriptor {
    PageID page_id;
    bool   dirty;      // needs write-back?
    int    pin_count;  // > 0 → cannot evict
    bool   valid;
};
```

---

# SLIDE 6 — Week 4: Catalog Manager

## Schema = Data too

### Self-hosting design

Schema metadata stored **inside** `minidb.db` on reserved pages:

```
Page 0 — sys_tables:
    table_name VARCHAR(64) | first_page_id INT

Page 1 — sys_columns:
    table_name VARCHAR(64) | col_name VARCHAR(64)
    col_type INT           | max_length INT
```

### Record Serialization

```
INT column:      ← 4 bytes (little-endian int32_t) →
VARCHAR column:  ← 4 bytes length →← up to n bytes text →
```

### In-memory cache

All schemas loaded at startup into a hash map:
```
"employees" → TableInfo { first_page_id=42, columns=[id INT, name VARCHAR(30), ...] }
```

All lookups are **O(1)**. Changes written to sys_tables + sys_columns immediately.

---

# SLIDE 7 — Week 6: Query Parser

## SQL → Abstract Syntax Tree

### Pipeline

```
"SELECT * FROM employees WHERE id > 1;"
          │
     ┌────▼────┐
     │  Lexer  │ → KW_SELECT · STAR · KW_FROM · IDENT(employees)
     └────┬────┘   KW_WHERE · IDENT(id) · OP_GT · INT_LITERAL(1)
          │
     ┌────▼──────────┐
     │  Parser       │ → SelectStmt {
     │  (recursive   │     table_name: "employees",
     │   descent)    │     select_all: true,
     └────┬──────────┘     where_clause: BinaryExpr(GT, id, 1)
          │             }
     ┌────▼──────────┐
     │ Semantic      │  · Does table exist?
     │ Checks        │  · Do columns exist?
     └───────────────┘  · Value count matches?
```

### Expression Precedence

```
OR  (lowest)
  AND
    =  !=  <  >  <=  >=
      column · literal · (expr)   (highest)
```

### 27 SQL keywords · 6 operators · Identifiers · Literals · `table.column` refs

---

# SLIDE 8 — Week 7: Query Execution Engine

## From AST to Results

### Single-table SELECT pipeline

```
1. CatalogManager → TableInfo (schema + first_page_id)
2. Optimizer      → QueryPlan (FULL_SCAN or INDEX_SCAN)
3a. INDEX_SCAN:
       B+ Tree → RecordIDs → read pages → deserialize → filter WHERE
3b. FULL_SCAN:
       Walk page chain → deserialize all rows → filter WHERE
4. Project columns
5. Pretty-print table
```

### Pretty-printed output
```
+----+---------+-------+
| id | name    | grade |
+----+---------+-------+
| 1  | Alice   | 90    |
| 3  | Charlie | 92    |
+----+---------+-------+
2 row(s) returned. [full scan]
```

### Access method always reported

`[full scan]` · `[index scan on column_name]` · `[nested loop join]`

---

# SLIDE 9 — Week 8: B+ Tree Index

## Fast Lookups with B+ Tree

### Structure

```
                Internal Node
           ┌────────[50]────────┐
           │                   │
    ┌──[20|30]──┐         ┌──[60|80]──┐
    │           │         │           │
 [10|15]  [20|25|30]  [50|55|60]  [70|80|90]
    ↕          ↕           ↕           ↕
  (leaf nodes linked: ← ← ← ← sorted ← ← ←)
```

- **Leaf nodes** hold `(key, RecordID)` pairs, linked for range scans
- **Supports duplicate keys** — multiple rows with same value
- **Template:** `BPlusTree<int>` for INT columns, `BPlusTree<string>` for VARCHAR

### Benchmark Results (10,000 rows)

```
Query                  | Full Scan | Index Scan | Speedup
-----------------------+-----------+------------+---------
value = 500 (equality) | 17,127 µs |      50 µs |  342×
id = 5000   (equality) | 15,405 µs |      10 µs | 1529×
value > 900 (range)    | 19,197 µs |   5,147 µs |    3.7×
```

---

# SLIDE 10 — Week 9: Query Optimizer

## Rule-based Optimization

### No cost model — rules applied in order:

```
WHERE grade = 70             → Rule 1: EQ on indexed col  → INDEX_SCAN ✓
WHERE grade > 80             → Rule 2: Range on indexed   → INDEX_SCAN ✓
WHERE grade = 72 AND id = 11 → Rule 3: AND → pick best    → INDEX_SCAN ✓
WHERE grade = 60 OR grade=62 → Rule 4: OR → safe fallback → FULL_SCAN  ✓
(no WHERE)                   → Rule 4: no predicate       → FULL_SCAN  ✓
```

### Index scan still re-evaluates full WHERE

```
Index finds candidates for:  grade = 72
Executor re-checks:          grade = 72 AND id = 11
(handles compound predicates correctly)
```

### Applied to both SELECT and DELETE

---

# SLIDE 11 — Week 9: Transactions

## BEGIN · COMMIT · ABORT

### Physical Undo Logging

```
BEGIN
  ┌─ executor writes page P
  │    TransactionManager reads P from disk → saves before-image
  │    write proceeds normally
  └─ executor writes page Q (same logic)

COMMIT → discard the log, done

ABORT  → for each logged page (LIFO):
           write before-image back to disk
         rebuild in-memory indexes for modified tables
```

### What's guaranteed

- ✓ COMMIT makes changes permanent
- ✓ ABORT completely undoes all changes (inserts + deletes)
- ✓ Index consistency restored after ABORT
- ✓ Nested BEGIN → rejected
- ✓ DDL inside transaction → rejected

### Limitation: in-memory log only (no crash recovery)

---

# SLIDE 12 — Week 10: JOIN Operations

## Multi-table Queries

### Supported JOIN types

| Syntax | Behaviour |
|--------|-----------|
| `INNER JOIN` / `JOIN` | Only matching rows |
| `LEFT [OUTER] JOIN` | All left rows; NULL for unmatched right |
| `RIGHT [OUTER] JOIN` | All right rows; NULL for unmatched left |
| `CROSS JOIN` | Every combination (no ON needed) |

### Chained nested-loop algorithm

```
current = scan(left_table)        ← 4 rows
for each JOIN clause:
  right = scan(right_table)       ← 2 rows
  next = []
  for each left_row in current:
    for each right_row in right:
      if ON condition matches:
        emit concat(left_row, right_row)
    if no match and LEFT JOIN:
      emit concat(left_row, NULL_padding)
  current = next
apply WHERE on combined rows
project + print
```

### Features

- `table.column` qualified references in ON, WHERE, and SELECT list
- `SELECT *` prefixes all headers: `employees.id · employees.name · ...`
- Unmatched outer rows padded with `NULL`
- Multiple chained JOINs: `a JOIN b ON ... JOIN c ON ...`

---

# SLIDE 13 — Live Demo Results

## INNER JOIN
```sql
SELECT * FROM employees INNER JOIN departments
ON employees.dept_id = departments.id;
```
```
+--------------+----------------+-------------------+----------------+-----------------------+
| employees.id | employees.name | employees.dept_id | departments.id | departments.dept_name |
+--------------+----------------+-------------------+----------------+-----------------------+
| 1            | Alice          | 10                | 10             | Engineering           |
| 2            | Bob            | 20                | 20             | Marketing             |
| 3            | Charlie        | 10                | 10             | Engineering           |
+--------------+----------------+-------------------+----------------+-----------------------+
3 row(s) returned. [nested loop join]
```

## LEFT JOIN (Dave has no matching department)
```
| 4 | Dave | 30 | NULL | NULL |   ← outer join padding
```

## CROSS JOIN (4 × 2 = 8 rows)
```
8 row(s) returned. [nested loop join]
```

---

# SLIDE 14 — Test Suite Summary

## Automated Test Results

```
=== Running Mini DBMS Test Suite ===

--- Week 1-2: Storage Layer Tests ---   6/6 PASSED
--- Week 3:   Buffer Manager        ---   1/1 PASSED
--- Week 4:   Catalog Manager       ---   2/2 PASSED
--- Week 6:   Parser Tests          ---   2/2 PASSED
--- Week 7:   End-to-End Execution  ---   1/1 PASSED
--- Week 8:   B+ Tree Unit Tests    ---   5/5 PASSED
--- Week 8:   Index Integration     ---   1/1 PASSED
--- Week 8:   Performance Benchmark ---   1/1 PASSED
--- Week 9:   Query Optimizer       ---   7/7 PASSED
--- Week 9:   Transaction Tests     ---   9/9 PASSED
--- Week 10:  JOIN Tests            ---   7/7 PASSED

=== All tests passed! ===
```

**Total: 42 tests · 0 failures**

---

# SLIDE 15 — Module Summary Table

| Module | Files | Key Concepts |
|--------|-------|-------------|
| Storage | disk_manager, page, table | Page layout, slot directory, linked pages |
| Buffer | buffer_manager | LRU eviction, pin/unpin, dirty tracking |
| Catalog | catalog_manager | Self-hosting schema, serialization |
| Lexer | lexer | Tokenization, 27 keywords |
| Parser | parser, ast | Recursive descent, AST nodes |
| Executor | executor | SELECT/INSERT/DELETE, projection, pretty-print |
| B+ Tree | bplus_tree | Ordered index, leaf linking, range scan |
| Index Mgr | index_manager | Template trees, lifecycle management |
| Optimizer | optimizer | Rule-based, 4 rules, no cost model |
| Transactions | transaction_manager | Physical undo log, LIFO restore |
| JOIN | executor (join section) | Nested loop, 4 types, NULL padding |

---

# SLIDE 16 — What We Learned

### Core DBMS Concepts Implemented

- **Page model** — how databases store and address data on disk
- **Buffer pool** — why memory management matters for performance
- **Catalog** — how schemas are themselves stored as data
- **Recursive descent parsing** — turning SQL text into executable trees
- **B+ tree** — why ordered indexes give 1500× speedup on equality
- **Physical logging** — how ABORT undoes disk writes
- **Join algorithms** — why N×M nested loop is simple but expensive
- **Rule-based optimization** — how the engine decides which index to use

### Limitations to Explore Next

- Write-Ahead Logging (WAL) for crash recovery
- Lock-based concurrency (shared/exclusive locks)
- Cost-based optimizer with statistics
- Hash join / merge-sort join for large tables
- Index persistence across restarts
- `GROUP BY`, `HAVING`, aggregate functions

---

# SLIDE 17 — Architecture Recap (One Page)

```
SQL String
    │
    ▼  lexer.cpp + parser.cpp
Abstract Syntax Tree (ast.h)
    │
    ▼  optimizer.cpp
QueryPlan: FULL_SCAN | INDEX_SCAN
    │
    ▼  executor.cpp
┌────────────────────────────────────────────────────┐
│                   Executor                         │
│  CREATE TABLE · DROP TABLE · CREATE INDEX          │
│  INSERT → serialize → table.insert → index.insert │
│  DELETE → table.delete → index.remove             │
│  SELECT → scan/index → filter → project → print   │
│  JOIN   → nested loop → null pad → WHERE → print  │
│  BEGIN / COMMIT / ABORT → TransactionManager       │
└──────┬──────────────┬──────────────────────────────┘
       │              │
CatalogManager    IndexManager        TransactionManager
(schema lookup)  (BPlusTree<int>     (UndoEntry[], LIFO
 sys_tables +     BPlusTree<string>)  page restore)
 sys_columns)
       │              │
       └──────┬───────┘
       BufferManager (LRU, 64 frames)
              │
       DiskManager (minidb.db, 4KB pages)
```

---

# END — Thank You
```
╔══════════════════════════════════════════════════╗
║                                                  ║
║   MiniDB: A complete RDBMS in C++17              ║
║                                                  ║
║   Storage · Buffer · Catalog · Parser            ║
║   Executor · B+ Tree · Optimizer                 ║
║   Transactions · JOIN                            ║
║                                                  ║
║   10 Weeks · 42 Tests · 0 External Dependencies ║
║                                                  ║
╚══════════════════════════════════════════════════╝
```
