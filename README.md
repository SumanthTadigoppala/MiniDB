# Mini DBMS Project

## Overview
A disk-based Relational Database Management System (RDBMS) implemented in **C++17**, built from scratch as an educational project for the Database Engineering course.

Supports a subset of SQL including `CREATE TABLE`, `DROP TABLE`, `INSERT`, `SELECT` (with `WHERE` clause), and `DELETE`.

## Key Features
- **Persistent Storage**: Slotted-page architecture with 4KB pages and automatic compaction
- **Buffer Management**: LRU-based buffer pool with pin/unpin and dirty page tracking
- **Schema Catalog**: Persistent metadata management with typed record serialization
- **SQL Parser**: Tokenizer + recursive-descent parser producing ASTs with semantic validation
- **Query Execution**: Table scan, selection (WHERE), projection, and pretty-printed results
- **Interactive REPL**: SQL command-line interface with multi-line input support

## Architecture

```
+-------------------+
|   SQL REPL        |  Interactive command line
+-------------------+
         |
+-------------------+
|   Query Parser    |  Lexer -> AST -> Semantic checks
+-------------------+
         |
+-------------------+
| Execution Engine  |  Evaluates AST against storage
+-------------------+
    |           |
+--------+ +----------+
| Catalog| | Table    |  Schema mgmt + record I/O
+--------+ +----------+
                |
+-------------------+
|  Buffer Manager   |  LRU page caching
+-------------------+
         |
+-------------------+
|   Disk Manager    |  Raw page I/O
+-------------------+
```

### Module Details

| Module | Files | Description |
|--------|-------|-------------|
| **Storage** | `src/storage/` | Disk I/O, slotted pages, heap file management |
| **Buffer** | `src/buffer/` | LRU buffer pool with 64 frames, pin/unpin/flush |
| **Catalog** | `src/catalog/` | Table schemas, column types (INT, VARCHAR), persistence |
| **Parser** | `src/parser/` | SQL lexer, recursive-descent parser, AST generation |
| **Execution** | `src/execution/` | Query execution with WHERE filtering and projection |

## Build & Run

### Prerequisites
- C++17 compiler (GCC/Clang)
- CMake 3.10+

### Building
```bash
mkdir -p build && cd build
cmake ..
make -j$(nproc)
```

### Running the Interactive REPL
```bash
./mini_dbms
```

### Running Tests
```bash
./mini_dbms --test
```

## Supported SQL

```sql
-- Data Definition
CREATE TABLE students (id INT, name VARCHAR(50), grade INT);
DROP TABLE students;

-- Data Manipulation
INSERT INTO students VALUES (1, 'Alice', 90);
SELECT * FROM students;
SELECT name, grade FROM students WHERE grade > 88;
SELECT * FROM students WHERE name = 'Alice' AND grade >= 90;
DELETE FROM students WHERE id = 2;

-- REPL Commands
tables    -- List all tables
exit      -- Quit
test      -- Run test suite
```

## Project Structure
```
.
├── CMakeLists.txt
├── include/
│   ├── common.h
│   ├── storage/
│   │   ├── disk_manager.h
│   │   ├── page.h
│   │   └── table.h
│   ├── buffer/
│   │   └── buffer_manager.h
│   ├── catalog/
│   │   └── catalog_manager.h
│   ├── parser/
│   │   ├── lexer.h
│   │   ├── ast.h
│   │   └── parser.h
│   └── execution/
│       └── executor.h
├── src/
│   ├── storage/
│   │   ├── disk_manager.cpp
│   │   ├── page.cpp
│   │   └── table.cpp
│   ├── buffer/
│   │   └── buffer_manager.cpp
│   ├── catalog/
│   │   └── catalog_manager.cpp
│   ├── parser/
│   │   ├── lexer.cpp
│   │   └── parser.cpp
│   ├── execution/
│   │   └── executor.cpp
│   └── main.cpp
└── build/
```

## Status
**Current State**: Weeks 1-7 Complete

- [x] Week 1-2: Storage Manager (slotted pages, disk I/O, heap files)
- [x] Week 3: Buffer Manager (LRU, pin/unpin, dirty tracking)
- [x] Week 4: Catalog Manager (schemas, persistence)
- [x] Week 5: Integration and testing
- [x] Week 6: Query Parser (lexer, AST, recursive-descent)
- [x] Week 7: Query Execution Engine (scan, filter, project, REPL)
- [ ] Week 8: Index Manager (B+ Tree)
- [ ] Week 9: Optimization and Transactions
