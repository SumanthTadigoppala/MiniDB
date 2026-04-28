# Mini DBMS - Internals

Layered architecture: **Parser -> Executor -> Catalog -> Buffer Manager -> Storage -> Disk I/O**

---

## 1. Common (`include/common.h`)

System-wide constants inside the `minidb` namespace:

- `PAGE_SIZE = 4096` -- Every disk page is a 4 KB block (matches OS block size).
- `PAGE_HEADER_SIZE = 8` -- First 8 bytes of each page: `num_slots` (4B) + `free_space_offset` (4B).
- `SLOT_SIZE = 8` -- Each slot directory entry: record `offset` (4B) + `length` (4B).
- `PageID` / `SlotID` (`int32_t`) -- Identify a page on disk / a slot within a page. -1 means invalid.

---

## 2. Storage Module (`storage/`)

### 2.1 DiskManager (`disk_manager.h` / `.cpp`)

Page-level I/O abstraction over `std::fstream`. A single global `DiskManager` is used for the entire database (`minidb.db`).

- **Constructor** -- Opens or creates the file. Computes `next_page_id_ = file_size / PAGE_SIZE` so it knows how many pages already exist on disk.
- `allocate_page()` -- Appends a zeroed 4KB block to the file, returns its PageID.
- `read_page(page_id, buffer)` -- Seeks to `page_id * 4096`, reads 4KB into buffer.
- `write_page(page_id, buffer)` -- Seeks and writes 4KB, then flushes for durability.
- `get_num_pages()` -- Returns total page count.

### 2.2 Page (`page.h` / `.cpp`) -- Slotted Page

The standard DBMS approach for variable-length records inside fixed-size pages.

**Layout:**
```
[Header: num_slots, free_offset, next_page_id] [Slot directory ->] ... free space ... [<- Record data]
```
Slots grow forward from the header; records grow backward from the end. Free space is the gap between them. To support the single-file architecture, `next_page_id` links pages belonging to the same table.

- `insert_record(data, len)` -- Places record at `free_offset - len`, adds a slot entry. Auto-calls `compact()` if space is tight. Returns -1 if the record won't fit even after compaction.
- `delete_record(slot_id)` -- Sets slot offset to -1 (tombstone). Actual space reclaimed on next `compact()`.
- `compact()` -- Copies all live records into a temp buffer, packs them tightly at the page end, updates slot offsets. Eliminates fragmentation from deletions.
- `get_record(slot_id, buffer, length)` -- Copies record bytes into buffer. Returns false for deleted/invalid slots.

### 2.3 Table (`table.h` / `.cpp`) -- Heap File

Manages an unordered collection of pages for one table using a linked list of pages.

- **Initialization:** Takes the global `DiskManager` and a `first_page_id`.
- `insert_record(data, len)` -- Traverses the linked list to the last page. Tries to insert; if full, allocates a new page, links it via `next_page_id`, and writes. Returns `(PageID, SlotID)`.
- `delete_record(page_id, slot_id)` -- Reads the page, marks the slot deleted, writes back.
- `select_all()` -- Full table scan: traverses pages starting from `first_page_id` following `next_page_id` links, collects all live records as `Row{page_id, slot_id, data}`.

---

## 3. Buffer Module (`buffer/`)

### BufferManager (`buffer_manager.h` / `.cpp`)

Caches frequently-used pages in memory to avoid repeated disk I/O. Uses **LRU** (Least Recently Used) eviction.

**Key data structures:**
- `pool_` -- Vector of `Page` objects (the actual in-memory frames, default 64).
- `page_table_` -- Maps `PageID -> frame index` for O(1) lookup.
- `lru_list_` -- Doubly-linked list of unpinned frame indices. Front = oldest, back = newest.
- `free_list_` -- Frame indices never used yet (preferred over eviction).

**Functions:**
- `fetch_page(page_id)` -- If in pool: bump pin count, remove from LRU list. If not: find a victim frame (free list first, then LRU eviction), read from disk, pin it. Returns `Page*`.
- `new_page()` -- Allocates on disk, loads into a frame, marks dirty, pins. Returns `(PageID, Page*)`.
- `unpin_page(page_id, dirty)` -- Decrements pin count. If dirty, marks the frame. When pin count hits 0, frame goes to the back of the LRU list.
- `flush_page/flush_all()` -- Writes dirty pages back to disk.

**Eviction (`find_victim_frame`):** Checks free list first. If empty, pops the LRU front (least recently used unpinned page). If that page is dirty, writes it to disk before reusing the frame. Throws if all pages are pinned.

---

## 4. Catalog Module (`catalog/`)

### CatalogManager (`catalog_manager.h` / `.cpp`)

Stores table schemas (metadata). **Self-hosting:** the catalog uses the shared `DiskManager` to persist metadata in the central `minidb.db` file.

Two internal system tables with **hardcoded initial pages** to avoid the chicken-and-egg problem:
- `sys_tables` (Page 0) -- one row per user table: `[table_name VARCHAR(64), first_page_id INT]`
- `sys_columns` (Page 1) -- one row per column: `[table_name VARCHAR(64), col_name VARCHAR(64), col_type INT, max_length INT]`

On startup, `load_from_disk()` scans both system tables to populate an in-memory `unordered_map<string, TableInfo>` cache.

**Data types:** `DataType::INT` (4 bytes) and `DataType::VARCHAR` (length-prefixed string).

**Structs:**
- `ColumnDef` -- `{name, type, max_length}` for one column.
- `TableInfo` -- `{name, first_page_id, columns[]}` for one table.

**Functions:**
- `create_table(name, columns)` -- Allocates a new `first_page_id` via `DiskManager`. Inserts rows into `sys_tables` and `sys_columns`, updates in-memory cache. Returns false if duplicate.
- `drop_table(name)` -- Scans and deletes matching rows from both system tables. Note: Since there is no free-list implemented, the underlying pages in `minidb.db` are intentionally leaked.
- `table_exists/get_table/get_all_tables` -- Lookups against the in-memory cache.

**Static serialization helpers (used by Executor):**
- `serialize_record(info, values)` -- Converts string values to bytes: INTs become 4 raw bytes, VARCHARs become 4-byte length prefix + chars.
- `deserialize_record(info, data, len)` -- Reverses the process, producing string values.

---

## 5. Parser Module (`parser/`)

### 5.1 Lexer (`lexer.h` / `.cpp`)

Tokenizes SQL text into a stream of `Token{type, value, position}`.

- `next_token()` -- Returns and consumes the next token.
- `peek_token()` -- Returns the next token without consuming (for parser lookahead).

Recognizes: SQL keywords (case-insensitive), identifiers, integer literals, single/double-quoted strings, comparison operators (`=`, `!=`, `<>`, `<`, `>`, `<=`, `>=`), and punctuation (`(`, `)`, `,`, `;`, `*`).

### 5.2 AST (`ast.h`)

Tree nodes representing parsed SQL:

**Statements:** `CreateTableStmt`, `DropTableStmt`, `InsertStmt`, `SelectStmt` (with optional WHERE + column projection), `DeleteStmt` (with optional WHERE).

**Expressions (WHERE clause):** `ColumnRefExpr` (column name), `IntLiteralExpr`, `StringLiteralExpr`, `BinaryExpr` (op + left + right, where op is `EQ/NEQ/LT/GT/LTE/GTE/AND/OR`).

### 5.3 Parser (`parser.h` / `.cpp`)

Recursive-descent parser consuming tokens from the Lexer. Optionally takes a `CatalogManager*` for semantic checks during parsing.

**Statement parsers:** `parse_create_table()`, `parse_drop_table()`, `parse_insert()`, `parse_select()`, `parse_delete()` -- each follows the corresponding SQL grammar rule.

**Expression parsing (WHERE):** Three precedence levels:
1. `parse_expression()` -- handles `OR`
2. `parse_and_expression()` -- handles `AND`
3. `parse_comparison()` -- handles `=`, `!=`, `<`, `>`, `<=`, `>=`
4. `parse_primary()` -- atoms: column refs, literals, parenthesized expressions

**Semantic checks** (when catalog is provided): verifies table existence, column existence, value count matching column count. All errors include character position.

---

## 6. Execution Module (`execution/`)

### Executor (`executor.h` / `.cpp`)

Takes a parsed AST and runs it against the storage + catalog layers using the shared `DiskManager`.

- `execute_create_table()` -- Calls `catalog.create_table()`.
- `execute_drop_table()` -- Calls `catalog.drop_table()`.
- `execute_insert()` -- Serializes values via `CatalogManager::serialize_record()`, calls `table.insert_record()`.
- `execute_select()` -- Full table scan, deserializes each row, applies WHERE filter, projects requested columns, prints MySQL-style bordered table output.
- `execute_delete()` -- Scans all rows, evaluates WHERE, deletes matching rows.
- `evaluate_where(expr, info, row)` -- Recursive evaluation: resolves column refs to actual values, does type-aware comparison (integer comparison for INT columns, string comparison otherwise), short-circuits AND/OR.

---

## 7. Main (`server_main.cpp`, `client_main.cpp`, `test_main.cpp`)

**Architecture:**
- **`minidb_server`:** Listens on port 9090. Instantiates the global `DiskManager("minidb.db")`, `CatalogManager`, and `Executor`. Processes SQL strings sent over TCP and responds with textual results followed by an `__END__` marker.
- **`minidb_client`:** Provides an interactive REPL (`minidb>`) that forwards multiline input over TCP to the server and prints the response.
- **`minidb_test`:** Standalone binary running the complete C++ unit test suite covering early storage, buffer, parser, and full end-to-end execution.
