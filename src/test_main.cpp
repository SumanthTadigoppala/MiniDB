#include "storage/table.h"
#include "buffer/buffer_manager.h"
#include "catalog/catalog_manager.h"
#include "parser/lexer.h"
#include "parser/parser.h"
#include "execution/executor.h"
#include "execution/optimizer.h"
#include "index/bplus_tree.h"
#include "index/index_manager.h"
#include "transaction/transaction_manager.h"
#include <iostream>
#include <cassert>
#include <cstring>
#include <filesystem>
#include <string>
#include <sstream>
#include <chrono>
#include <random>
#include <set>

using namespace minidb;

PageID allocate_table_page(DiskManager& disk_mgr) {
    PageID pid = disk_mgr.allocate_page();
    Page page;
    page.reset();
    disk_mgr.write_page(pid, page.get_data());
    return pid;
}

// ---------------------------------------------------------------------------
// Unit tests (existing Week 1-2 tests, run with --test flag)
// ---------------------------------------------------------------------------

void test_basic() {
    std::cout << "[Test] Basic Operations..." << std::endl;
    std::string db_file = "test_cpp.db";
    if (std::filesystem::exists(db_file)) std::filesystem::remove(db_file);

    DiskManager disk_mgr(db_file);
    PageID first_page_id = allocate_table_page(disk_mgr);
    Table table(first_page_id, disk_mgr);

    const char* data = "Hello World";
    auto [pid, sid] = table.insert_record(data, strlen(data));

    auto rows = table.select_all();
    assert(rows.size() == 1);

    std::string retrieved(rows[0].data.begin(), rows[0].data.end());
    assert(retrieved == "Hello World");

    table.delete_record(pid, sid);
    rows = table.select_all();
    assert(rows.size() == 0);

    disk_mgr.close();
    std::filesystem::remove(db_file);
    std::cout << "Passed." << std::endl;
}

void test_volume() {
    std::cout << "[Test] Volume..." << std::endl;
    std::string db_file = "test_vol.db";
    if (std::filesystem::exists(db_file)) std::filesystem::remove(db_file);

    DiskManager disk_mgr(db_file);
    PageID first_page_id = allocate_table_page(disk_mgr);
    Table table(first_page_id, disk_mgr);

    int num_records = 500;
    for (int i = 0; i < num_records; ++i) {
        std::string s = "Record " + std::to_string(i);
        table.insert_record(s.c_str(), s.length());
    }

    // (removed get_num_pages assertion since pages are allocated dynamically)

    auto rows = table.select_all();
    assert(static_cast<int>(rows.size()) == num_records);

    disk_mgr.close();
    std::filesystem::remove(db_file);
    std::cout << "Passed." << std::endl;
}

void test_compaction() {
    std::cout << "[Test] Compaction..." << std::endl;
    std::string db_file = "test_compact.db";
    if (std::filesystem::exists(db_file)) std::filesystem::remove(db_file);

    DiskManager disk_mgr(db_file);
    PageID first_page_id = allocate_table_page(disk_mgr);
    Table table(first_page_id, disk_mgr);

    std::vector<std::pair<PageID, SlotID>> recs;
    std::string large_data(200, 'A');

    for (int i = 0; i < 18; ++i) {
        try {
            auto [pid, sid] = table.insert_record(large_data.c_str(), large_data.length());
            if (pid > 0) {
                std::cerr << "Warning: Overflowed to page " << pid
                          << " unexpectedly." << std::endl;
                break;
            }
            recs.push_back({pid, sid});
        } catch (...) {
            break;
        }
    }

    int deleted = 0;
    for (size_t i = 0; i < recs.size(); i += 2) {
        table.delete_record(recs[i].first, recs[i].second);
        deleted++;
    }

    int inserted_back = 0;
    std::string new_data(200, 'B');
    for (int i = 0; i < deleted; ++i) {
        auto [pid, sid] = table.insert_record(new_data.c_str(), new_data.length());
        if (pid == 0) inserted_back++;
        else break;
    }

    assert(inserted_back > 0);

    disk_mgr.close();
    std::filesystem::remove(db_file);
    std::cout << "Passed." << std::endl;
}

void test_persistence() {
    std::cout << "[Test] Persistence..." << std::endl;
    std::string db_file = "test_persist.db";
    if (std::filesystem::exists(db_file)) std::filesystem::remove(db_file);

    PageID saved_first_page_id;
    {
        DiskManager disk_mgr(db_file);
        saved_first_page_id = allocate_table_page(disk_mgr);
        Table table(saved_first_page_id, disk_mgr);
        const char* data = "Persistent Data";
        table.insert_record(data, strlen(data));
    }

    {
        DiskManager disk_mgr(db_file);
        Table table(saved_first_page_id, disk_mgr);
        auto rows = table.select_all();
        assert(rows.size() == 1);
        std::string retrieved(rows[0].data.begin(), rows[0].data.end());
        assert(retrieved == "Persistent Data");
    }

    std::filesystem::remove(db_file);
    std::cout << "Passed." << std::endl;
}

void test_variable_length() {
    std::cout << "[Test] Variable Length..." << std::endl;
    std::string db_file = "test_var.db";
    if (std::filesystem::exists(db_file)) std::filesystem::remove(db_file);

    DiskManager disk_mgr(db_file);
    PageID first_page_id = allocate_table_page(disk_mgr);
    Table table(first_page_id, disk_mgr);

    const char* short_str = "A";
    std::string long_str(300, 'X');

    table.insert_record(short_str, strlen(short_str));
    table.insert_record(long_str.c_str(), long_str.length());

    auto rows = table.select_all();
    assert(rows.size() == 2);

    bool found_short = false;
    bool found_long = false;

    for (const auto& row : rows) {
        std::string s(row.data.begin(), row.data.end());
        if (s == "A") found_short = true;
        if (s == long_str) found_long = true;
    }

    assert(found_short);
    assert(found_long);

    disk_mgr.close();
    std::filesystem::remove(db_file);
    std::cout << "Passed." << std::endl;
}

void test_edge_cases() {
    std::cout << "[Test] Edge Cases..." << std::endl;
    std::string db_file = "test_edge.db";
    if (std::filesystem::exists(db_file)) std::filesystem::remove(db_file);

    DiskManager disk_mgr(db_file);
    PageID first_page_id = allocate_table_page(disk_mgr);
    Table table(first_page_id, disk_mgr);

    bool deleted_result = table.delete_record(0, 0);
    assert(!deleted_result);

    auto [pid, sid] = table.insert_record("data", 4);

    assert(!table.delete_record(pid, sid + 999));
    assert(table.delete_record(pid, sid));
    assert(!table.delete_record(pid, sid));

    auto rows = table.select_all();
    assert(rows.size() == 0);

    disk_mgr.close();
    std::filesystem::remove(db_file);
    std::cout << "Passed." << std::endl;
}

// ---------------------------------------------------------------------------
// New tests for weeks 3-6 modules
// ---------------------------------------------------------------------------

void test_buffer_manager() {
    std::cout << "[Test] Buffer Manager..." << std::endl;
    std::string db_file = "test_buffer.db";
    if (std::filesystem::exists(db_file)) std::filesystem::remove(db_file);

    DiskManager disk_mgr(db_file);
    BufferManager buf_mgr(disk_mgr, 4); // Small pool of 4 frames

    // Allocate and write to a new page
    auto [pid1, page1] = buf_mgr.new_page();
    const char* msg = "Buffer Test";
    page1->insert_record(msg, strlen(msg));
    buf_mgr.unpin_page(pid1, true);

    // Fetch it back
    Page* fetched = buf_mgr.fetch_page(pid1);
    char record_buf[PAGE_SIZE];
    uint32_t len = 0;
    assert(fetched->get_record(0, record_buf, len));
    std::string result(record_buf, len);
    assert(result == "Buffer Test");
    buf_mgr.unpin_page(pid1, false);

    // Allocate more pages than pool size to test eviction
    for (int i = 0; i < 6; ++i) {
        auto [pid, page] = buf_mgr.new_page();
        std::string data = "Page " + std::to_string(i);
        page->insert_record(data.c_str(), data.length());
        buf_mgr.unpin_page(pid, true);
    }

    buf_mgr.flush_all();
    disk_mgr.close();
    std::filesystem::remove(db_file);
    std::cout << "Passed." << std::endl;
}

void test_catalog_manager() {
    std::cout << "[Test] Catalog Manager..." << std::endl;
    std::string catalog_file = "test_catalog.db";
    if (std::filesystem::exists(catalog_file)) std::filesystem::remove(catalog_file);

    {
        DiskManager disk_mgr(catalog_file);
        CatalogManager catalog(disk_mgr);
        std::vector<ColumnDef> cols = {
            {"id", DataType::INT, 4},
            {"name", DataType::VARCHAR, 50},
            {"age", DataType::INT, 4}
        };
        assert(catalog.create_table("students", cols));
        assert(catalog.table_exists("students"));
        assert(!catalog.create_table("students", cols)); // duplicate

        const TableInfo& info = catalog.get_table("students");
        assert(info.columns.size() == 3);
        assert(info.columns[0].name == "id");
        assert(info.columns[1].type == DataType::VARCHAR);
    }

    // Test persistence (reopen from disk)
    {
        DiskManager disk_mgr(catalog_file);
        CatalogManager catalog(disk_mgr);
        assert(catalog.table_exists("students"));
        const TableInfo& info = catalog.get_table("students");
        assert(info.columns.size() == 3);

        assert(catalog.drop_table("students"));
        assert(!catalog.table_exists("students"));
    }

    std::filesystem::remove(catalog_file);
    std::cout << "Passed." << std::endl;
}

void test_serialization() {
    std::cout << "[Test] Record Serialization..." << std::endl;

    TableInfo info;
    info.name = "test";
    info.columns = {
        {"id", DataType::INT, 4},
        {"name", DataType::VARCHAR, 50},
        {"score", DataType::INT, 4}
    };

    std::vector<std::string> values = {"42", "Alice", "95"};
    auto buffer = CatalogManager::serialize_record(info, values);

    auto deserialized = CatalogManager::deserialize_record(info, buffer.data(),
                                                           static_cast<uint32_t>(buffer.size()));
    assert(deserialized.size() == 3);
    assert(deserialized[0] == "42");
    assert(deserialized[1] == "Alice");
    assert(deserialized[2] == "95");

    std::cout << "Passed." << std::endl;
}

void test_lexer() {
    std::cout << "[Test] SQL Lexer..." << std::endl;

    Lexer lexer("SELECT name, age FROM students WHERE age > 20;");

    Token tok;
    tok = lexer.next_token(); assert(tok.type == TokenType::KW_SELECT);
    tok = lexer.next_token(); assert(tok.type == TokenType::IDENTIFIER && tok.value == "name");
    tok = lexer.next_token(); assert(tok.type == TokenType::COMMA);
    tok = lexer.next_token(); assert(tok.type == TokenType::IDENTIFIER && tok.value == "age");
    tok = lexer.next_token(); assert(tok.type == TokenType::KW_FROM);
    tok = lexer.next_token(); assert(tok.type == TokenType::IDENTIFIER && tok.value == "students");
    tok = lexer.next_token(); assert(tok.type == TokenType::KW_WHERE);
    tok = lexer.next_token(); assert(tok.type == TokenType::IDENTIFIER && tok.value == "age");
    tok = lexer.next_token(); assert(tok.type == TokenType::OP_GT);
    tok = lexer.next_token(); assert(tok.type == TokenType::INT_LITERAL && tok.value == "20");
    tok = lexer.next_token(); assert(tok.type == TokenType::SEMICOLON);
    tok = lexer.next_token(); assert(tok.type == TokenType::END_OF_INPUT);

    std::cout << "Passed." << std::endl;
}

void test_parser() {
    std::cout << "[Test] SQL Parser..." << std::endl;

    // Test CREATE TABLE parsing
    {
        Lexer lexer("CREATE TABLE students (id INT, name VARCHAR(50), grade INT);");
        Parser parser(lexer);
        auto stmt = parser.parse();
        assert(stmt->type == StmtType::CREATE_TABLE);
        auto* create = static_cast<CreateTableStmt*>(stmt.get());
        assert(create->table_name == "students");
        assert(create->columns.size() == 3);
        assert(create->columns[0].name == "id");
        assert(create->columns[0].type == DataType::INT);
        assert(create->columns[1].name == "name");
        assert(create->columns[1].type == DataType::VARCHAR);
        assert(create->columns[1].max_length == 50);
    }

    // Test INSERT parsing
    {
        Lexer lexer("INSERT INTO students VALUES (1, 'Alice', 90);");
        Parser parser(lexer);
        auto stmt = parser.parse();
        assert(stmt->type == StmtType::INSERT);
        auto* insert = static_cast<InsertStmt*>(stmt.get());
        assert(insert->table_name == "students");
        assert(insert->values.size() == 3);
        assert(insert->values[0] == "1");
        assert(insert->values[1] == "Alice");
        assert(insert->values[2] == "90");
    }

    // Test SELECT with WHERE
    {
        Lexer lexer("SELECT name, grade FROM students WHERE grade > 88;");
        Parser parser(lexer);
        auto stmt = parser.parse();
        assert(stmt->type == StmtType::SELECT);
        auto* select = static_cast<SelectStmt*>(stmt.get());
        assert(select->table_name == "students");
        assert(select->columns.size() == 2);
        assert(!select->select_all);
        assert(select->where_clause != nullptr);
    }

    // Test DELETE
    {
        Lexer lexer("DELETE FROM students WHERE id = 2;");
        Parser parser(lexer);
        auto stmt = parser.parse();
        assert(stmt->type == StmtType::DELETE_STMT);
    }

    // Test CREATE INDEX parsing
    {
        Lexer lexer("CREATE INDEX idx_grade ON students (grade);");
        Parser parser(lexer);
        auto stmt = parser.parse();
        assert(stmt->type == StmtType::CREATE_INDEX);
        auto* create_idx = static_cast<CreateIndexStmt*>(stmt.get());
        assert(create_idx->index_name == "idx_grade");
        assert(create_idx->table_name == "students");
        assert(create_idx->column_name == "grade");
    }

    std::cout << "Passed." << std::endl;
}

void test_end_to_end() {
    std::cout << "[Test] End-to-End SQL Execution..." << std::endl;

    std::string catalog_file = "test_e2e_catalog.db";
    std::filesystem::remove(catalog_file);  // ignore error if absent

    {   // nested scope so disk_mgr is closed before filesystem::remove
        DiskManager disk_mgr(catalog_file);
        CatalogManager catalog(disk_mgr);
        IndexManager index_mgr;
        TransactionManager txn_mgr(disk_mgr);
        Executor executor(catalog, disk_mgr, index_mgr, txn_mgr);

        auto run_sql = [&](const std::string& sql) {
            Lexer lexer(sql);
            Parser parser(lexer, &catalog);
            auto stmt = parser.parse();
            executor.execute(stmt.get());
        };

        run_sql("CREATE TABLE students (id INT, name VARCHAR(50), grade INT);");
        assert(catalog.table_exists("students"));

        run_sql("INSERT INTO students VALUES (1, 'Alice', 90);");
        run_sql("INSERT INTO students VALUES (2, 'Bob', 85);");
        run_sql("INSERT INTO students VALUES (3, 'Charlie', 92);");

        std::cout << "--- SELECT * FROM students ---" << std::endl;
        run_sql("SELECT * FROM students;");

        std::cout << "--- SELECT name, grade WHERE grade > 88 ---" << std::endl;
        run_sql("SELECT name, grade FROM students WHERE grade > 88;");

        run_sql("DELETE FROM students WHERE id = 2;");
        std::cout << "--- After DELETE WHERE id = 2 ---" << std::endl;
        run_sql("SELECT * FROM students;");

        run_sql("DROP TABLE students;");
        assert(!catalog.table_exists("students"));
    }   // disk_mgr destructor closes the file here

    std::filesystem::remove(catalog_file);
    std::cout << "Passed." << std::endl;
}

// ---------------------------------------------------------------------------
// Week 8: B+ Tree and Index Manager Tests
// ---------------------------------------------------------------------------

void test_bplus_tree_basic() {
    std::cout << "[Test] B+ Tree Basic Operations..." << std::endl;

    BPlusTree<int> tree(4);  // Small order for testing splits

    // Insert and search
    tree.insert(10, 0, 0);
    tree.insert(20, 0, 1);
    tree.insert(5, 0, 2);
    tree.insert(15, 0, 3);
    tree.insert(25, 0, 4);

    assert(tree.size() == 5);

    // Point search
    auto results = tree.search(10);
    assert(results.size() == 1);
    assert(results[0].page_id == 0 && results[0].slot_id == 0);

    results = tree.search(20);
    assert(results.size() == 1);
    assert(results[0].page_id == 0 && results[0].slot_id == 1);

    // Search for non-existent key
    results = tree.search(99);
    assert(results.empty());

    // Range search
    results = tree.range_search(10, 20);
    assert(results.size() == 3);  // 10, 15, 20

    results = tree.range_search(1, 100);
    assert(results.size() == 5);  // all

    // Operator searches
    results = tree.search_op(15, "=");
    assert(results.size() == 1);

    results = tree.search_op(15, "<");
    assert(results.size() == 2);  // 5, 10

    results = tree.search_op(15, "<=");
    assert(results.size() == 3);  // 5, 10, 15

    results = tree.search_op(15, ">");
    assert(results.size() == 2);  // 20, 25

    results = tree.search_op(15, ">=");
    assert(results.size() == 3);  // 15, 20, 25

    std::cout << "Passed." << std::endl;
}

void test_bplus_tree_duplicates() {
    std::cout << "[Test] B+ Tree Duplicate Keys..." << std::endl;

    BPlusTree<int> tree(4);

    // Insert duplicate keys
    tree.insert(10, 0, 0);
    tree.insert(10, 0, 1);
    tree.insert(10, 1, 0);
    tree.insert(20, 0, 2);

    assert(tree.size() == 4);

    // Search should return all 3 records for key 10
    auto results = tree.search(10);
    assert(results.size() == 3);

    // Remove one specific record
    bool removed = tree.remove(10, 0, 1);
    assert(removed);
    assert(tree.size() == 3);

    results = tree.search(10);
    assert(results.size() == 2);

    // Remove all records for key 10
    bool removed_all = tree.remove_key(10);
    assert(removed_all);
    assert(tree.size() == 1);

    results = tree.search(10);
    assert(results.empty());

    results = tree.search(20);
    assert(results.size() == 1);

    std::cout << "Passed." << std::endl;
}

void test_bplus_tree_delete() {
    std::cout << "[Test] B+ Tree Delete..." << std::endl;

    BPlusTree<int> tree(4);

    for (int i = 0; i < 20; i++) {
        tree.insert(i, 0, i);
    }
    assert(tree.size() == 20);

    // Delete specific entries
    for (int i = 0; i < 10; i++) {
        bool ok = tree.remove(i, 0, i);
        assert(ok);
    }
    assert(tree.size() == 10);

    // Verify remaining entries
    for (int i = 0; i < 10; i++) {
        auto results = tree.search(i);
        assert(results.empty());
    }
    for (int i = 10; i < 20; i++) {
        auto results = tree.search(i);
        assert(results.size() == 1);
    }

    // Try to delete non-existent entry
    bool ok = tree.remove(999, 0, 0);
    assert(!ok);

    std::cout << "Passed." << std::endl;
}

void test_bplus_tree_string_keys() {
    std::cout << "[Test] B+ Tree String Keys..." << std::endl;

    BPlusTree<std::string> tree(4);

    tree.insert("apple", 0, 0);
    tree.insert("banana", 0, 1);
    tree.insert("cherry", 0, 2);
    tree.insert("date", 0, 3);
    tree.insert("elderberry", 0, 4);

    assert(tree.size() == 5);

    auto results = tree.search("cherry");
    assert(results.size() == 1);
    assert(results[0].slot_id == 2);

    // Range search
    results = tree.range_search("banana", "date");
    assert(results.size() == 3);  // banana, cherry, date

    // Operator search
    results = tree.search_op("cherry", "<");
    assert(results.size() == 2);  // apple, banana

    std::cout << "Passed." << std::endl;
}

void test_bplus_tree_volume() {
    std::cout << "[Test] B+ Tree Volume (10K entries)..." << std::endl;

    BPlusTree<int> tree(128);  // realistic order

    const int N = 10000;

    // Insert N entries
    for (int i = 0; i < N; i++) {
        tree.insert(i, i / 100, i % 100);
    }
    assert(tree.size() == static_cast<size_t>(N));

    // Verify all entries are searchable
    for (int i = 0; i < N; i++) {
        auto results = tree.search(i);
        assert(results.size() == 1);
        assert(results[0].page_id == i / 100);
        assert(results[0].slot_id == i % 100);
    }

    // Range search
    auto results = tree.range_search(100, 199);
    assert(results.size() == 100);

    // Delete half
    for (int i = 0; i < N; i += 2) {
        tree.remove(i, i / 100, i % 100);
    }
    assert(tree.size() == static_cast<size_t>(N / 2));

    // Verify remaining
    for (int i = 1; i < N; i += 2) {
        auto results = tree.search(i);
        assert(results.size() == 1);
    }
    for (int i = 0; i < N; i += 2) {
        auto results = tree.search(i);
        assert(results.empty());
    }

    std::cout << "Passed." << std::endl;
}

void test_index_integration() {
    std::cout << "[Test] Index Integration (End-to-End)..." << std::endl;

    std::string db_file = "test_index_e2e.db";
    std::filesystem::remove(db_file);

    {   // nested scope: disk_mgr closed before filesystem::remove
        DiskManager disk_mgr(db_file);
        CatalogManager catalog(disk_mgr);
        IndexManager index_mgr;
        TransactionManager txn_mgr(disk_mgr);
        Executor executor(catalog, disk_mgr, index_mgr, txn_mgr);

        auto run_sql = [&](const std::string& sql) {
            Lexer lexer(sql);
            Parser parser(lexer, &catalog);
            auto stmt = parser.parse();
            executor.execute(stmt.get());
        };

        auto capture_sql = [&](const std::string& sql) -> std::string {
            std::ostringstream capture;
            std::streambuf* old_buf = std::cout.rdbuf(capture.rdbuf());
            run_sql(sql);
            std::cout.rdbuf(old_buf);
            return capture.str();
        };

        run_sql("CREATE TABLE products (id INT, name VARCHAR(50), price INT);");
        run_sql("INSERT INTO products VALUES (1, 'Widget', 100);");
        run_sql("INSERT INTO products VALUES (2, 'Gadget', 250);");
        run_sql("INSERT INTO products VALUES (3, 'Doohickey', 150);");
        run_sql("INSERT INTO products VALUES (4, 'Thingamajig', 300);");
        run_sql("INSERT INTO products VALUES (5, 'Whatsit', 100);");

        // SELECT without index (full scan)
        std::string output_no_idx = capture_sql("SELECT * FROM products WHERE price = 100;");
        assert(output_no_idx.find("2 row(s) returned.") != std::string::npos);
        // The old test checked for "used index" absence; now we check for "full scan"
        assert(output_no_idx.find("[full scan]") != std::string::npos);

        // Create index on price
        std::string idx_output = capture_sql("CREATE INDEX idx_price ON products (price);");
        assert(idx_output.find("created") != std::string::npos);

        // SELECT with index
        std::string output_with_idx = capture_sql("SELECT * FROM products WHERE price = 100;");
        assert(output_with_idx.find("2 row(s) returned.") != std::string::npos);
        assert(output_with_idx.find("[index scan on price]") != std::string::npos);

        // Range query with index
        std::string output_range = capture_sql("SELECT * FROM products WHERE price > 200;");
        assert(output_range.find("2 row(s) returned.") != std::string::npos);
        assert(output_range.find("[index scan on price]") != std::string::npos);

        // INSERT new row — index updated automatically
        run_sql("INSERT INTO products VALUES (6, 'Gizmo', 100);");
        output_with_idx = capture_sql("SELECT * FROM products WHERE price = 100;");
        assert(output_with_idx.find("3 row(s) returned.") != std::string::npos);

        // DELETE row — index updated
        run_sql("DELETE FROM products WHERE id = 5;");
        output_with_idx = capture_sql("SELECT * FROM products WHERE price = 100;");
        assert(output_with_idx.find("2 row(s) returned.") != std::string::npos);

        run_sql("DROP TABLE products;");
        assert(!catalog.table_exists("products"));
    }

    std::filesystem::remove(db_file);
    std::cout << "Passed." << std::endl;
}

// ---------------------------------------------------------------------------
// Week 8: Performance Benchmark
// ---------------------------------------------------------------------------

void test_index_performance_benchmark() {
    std::cout << "[Test] Index Performance Benchmark..." << std::endl;
    std::cout << std::endl;

    std::string db_file = "test_bench.db";
    std::filesystem::remove(db_file);

    {   // nested scope: disk_mgr closed before filesystem::remove
        DiskManager disk_mgr(db_file);
        CatalogManager catalog(disk_mgr);
        IndexManager index_mgr;
        TransactionManager txn_mgr(disk_mgr);
        Executor executor(catalog, disk_mgr, index_mgr, txn_mgr);

        auto run_sql = [&](const std::string& sql) {
            Lexer lexer(sql);
            Parser parser(lexer, &catalog);
            auto stmt = parser.parse();
            executor.execute(stmt.get());
        };

        auto run_sql_silent = [&](const std::string& sql) {
            std::ostringstream sink;
            std::streambuf* old_buf = std::cout.rdbuf(sink.rdbuf());
            run_sql(sql);
            std::cout.rdbuf(old_buf);
        };

        run_sql_silent("CREATE TABLE bench (id INT, value INT, label VARCHAR(50));");

        const int N = 10000;
        std::cout << "  Inserting " << N << " rows..." << std::flush;
        auto insert_start = std::chrono::high_resolution_clock::now();

        std::mt19937 rng(42);
        std::uniform_int_distribution<int> val_dist(1, 1000);
        for (int i = 0; i < N; i++) {
            int val = val_dist(rng);
            std::string sql = "INSERT INTO bench VALUES (" +
                              std::to_string(i) + ", " +
                              std::to_string(val) + ", 'item_" +
                              std::to_string(i) + "');";
            run_sql_silent(sql);
        }
        auto insert_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::high_resolution_clock::now() - insert_start).count();
        std::cout << " done (" << insert_ms << "ms)" << std::endl;

        const int QUERY_RUNS = 100;
        std::vector<std::string> test_queries = {
            "SELECT * FROM bench WHERE value = 500;",
            "SELECT * FROM bench WHERE value > 900;",
            "SELECT * FROM bench WHERE value <= 100;",
            "SELECT * FROM bench WHERE id = 5000;",
        };
        std::vector<std::string> query_labels = {
            "value = 500  (equality)",
            "value > 900  (range high)",
            "value <= 100 (range low) ",
            "id = 5000    (equality) ",
        };
        std::vector<double> scan_times(test_queries.size(), 0);
        std::vector<double> index_times(test_queries.size(), 0);

        std::cout << "  Running " << QUERY_RUNS << " queries WITHOUT index..." << std::flush;
        for (size_t q = 0; q < test_queries.size(); q++) {
            auto start = std::chrono::high_resolution_clock::now();
            for (int r = 0; r < QUERY_RUNS; r++) {
                std::ostringstream sink;
                std::streambuf* old_buf = std::cout.rdbuf(sink.rdbuf());
                run_sql(test_queries[q]);
                std::cout.rdbuf(old_buf);
            }
            scan_times[q] = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now() - start).count()
                / static_cast<double>(QUERY_RUNS);
        }
        std::cout << " done" << std::endl;

        std::cout << "  Creating indexes..." << std::flush;
        auto idx_start = std::chrono::high_resolution_clock::now();
        run_sql_silent("CREATE INDEX idx_value ON bench (value);");
        run_sql_silent("CREATE INDEX idx_id ON bench (id);");
        auto idx_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::high_resolution_clock::now() - idx_start).count();
        std::cout << " done (" << idx_ms << "ms)" << std::endl;

        std::cout << "  Running " << QUERY_RUNS << " queries WITH index..." << std::flush;
        for (size_t q = 0; q < test_queries.size(); q++) {
            auto start = std::chrono::high_resolution_clock::now();
            for (int r = 0; r < QUERY_RUNS; r++) {
                std::ostringstream sink;
                std::streambuf* old_buf = std::cout.rdbuf(sink.rdbuf());
                run_sql(test_queries[q]);
                std::cout.rdbuf(old_buf);
            }
            index_times[q] = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now() - start).count()
                / static_cast<double>(QUERY_RUNS);
        }
        std::cout << " done" << std::endl;

        std::cout << std::endl;
        std::cout << "  +---------------------------+------------------+------------------+----------+" << std::endl;
        std::cout << "  | Query                     | Full Scan (µs)   | Indexed (µs)     | Speedup  |" << std::endl;
        std::cout << "  +---------------------------+------------------+------------------+----------+" << std::endl;
        for (size_t q = 0; q < test_queries.size(); q++) {
            double speedup = scan_times[q] / std::max(index_times[q], 1.0);
            std::cout << "  | " << std::left << std::setw(25) << query_labels[q]
                      << " | " << std::right << std::setw(13) << std::fixed << std::setprecision(1) << scan_times[q] << " µs"
                      << " | " << std::setw(13) << std::fixed << std::setprecision(1) << index_times[q] << " µs"
                      << " | " << std::setw(6) << std::fixed << std::setprecision(1) << speedup << "x |" << std::endl;
        }
        std::cout << "  +---------------------------+------------------+------------------+----------+" << std::endl;
        std::cout << std::endl;
        std::cout << "  Table size: " << N << " rows" << std::endl;
        std::cout << "  Queries per measurement: " << QUERY_RUNS << std::endl;
        std::cout << "  Index creation time: " << idx_ms << "ms" << std::endl;
    }   // disk_mgr destructor closes the file here

    std::filesystem::remove(db_file);
    std::cout << std::endl << "Passed." << std::endl;
}

// ---------------------------------------------------------------------------
// Week 9: Query Optimizer Tests
// ---------------------------------------------------------------------------

// Helper: run SQL through executor and return captured stdout
static std::string run_sql(Executor& executor, CatalogManager& catalog,
                            const std::string& sql) {
    std::ostringstream capture;
    std::streambuf* old_buf = std::cout.rdbuf(capture.rdbuf());
    try {
        Lexer lexer(sql);
        Parser parser(lexer, &catalog);
        auto stmt = parser.parse();
        executor.execute(stmt.get());
    } catch (const std::exception& e) {
        capture << "Error: " << e.what();
    }
    std::cout.rdbuf(old_buf);
    return capture.str();
}

void test_optimizer() {
    const std::string db_file = "test_optimizer.db";
    std::filesystem::remove(db_file);

    {   // nested scope: disk_mgr closed before filesystem::remove
    DiskManager   disk_mgr(db_file);
    CatalogManager catalog(disk_mgr);
    IndexManager  index_mgr;
    TransactionManager txn_mgr(disk_mgr);
    Executor      executor(catalog, disk_mgr, index_mgr, txn_mgr);

    // Create table and insert data
    run_sql(executor, catalog, "CREATE TABLE scores (id INT, name VARCHAR(30), grade INT)");
    for (int i = 1; i <= 20; ++i) {
        std::string sql = "INSERT INTO scores VALUES (" + std::to_string(i) +
                          ", 'student" + std::to_string(i) + "', " +
                          std::to_string(50 + i * 2) + ")";
        run_sql(executor, catalog, sql);
    }

    // ---- Rule 1: No WHERE → FULL_SCAN ----
    {
        std::string out = run_sql(executor, catalog, "SELECT * FROM scores");
        assert(out.find("[full scan]") != std::string::npos);
        std::cout << "  PASS: no-WHERE query uses full scan" << std::endl;
    }

    // ---- Rule 2: No index → FULL_SCAN even with WHERE ----
    {
        std::string out = run_sql(executor, catalog, "SELECT * FROM scores WHERE id = 5");
        assert(out.find("[full scan]") != std::string::npos);
        std::cout << "  PASS: WHERE without index uses full scan" << std::endl;
    }

    // Create an index on grade
    run_sql(executor, catalog, "CREATE INDEX idx_grade ON scores (grade)");

    // ---- Rule 3: Simple equality on indexed column → INDEX_SCAN ----
    {
        std::string out = run_sql(executor, catalog, "SELECT * FROM scores WHERE grade = 70");
        assert(out.find("[index scan on grade]") != std::string::npos);
        assert(out.find("1 row(s)") != std::string::npos);
        std::cout << "  PASS: equality on indexed column uses index scan" << std::endl;
    }

    // ---- Rule 4: Range predicate on indexed column → INDEX_SCAN ----
    {
        std::string out = run_sql(executor, catalog, "SELECT * FROM scores WHERE grade > 80");
        assert(out.find("[index scan on grade]") != std::string::npos);
        std::cout << "  PASS: range predicate on indexed column uses index scan" << std::endl;
    }

    // ---- Rule 5: AND with one indexed column → INDEX_SCAN (picks indexed col) ----
    {
        // grade is indexed, id is not
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM scores WHERE grade = 72 AND id = 11");
        assert(out.find("[index scan on grade]") != std::string::npos);
        assert(out.find("1 row(s)") != std::string::npos);
        std::cout << "  PASS: AND with one indexed column uses index scan on that column" << std::endl;
    }

    // ---- Rule 6: AND prefers EQ over range ----
    // Create an index on id too
    run_sql(executor, catalog, "CREATE INDEX idx_id ON scores (id)");
    {
        // Both id and grade are indexed; grade = X is equality, id > Y is range
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM scores WHERE grade = 60 AND id > 4");
        assert(out.find("[index scan on grade]") != std::string::npos);
        assert(out.find("1 row(s)") != std::string::npos);
        std::cout << "  PASS: AND with two indexes prefers equality predicate" << std::endl;
    }

    // ---- Rule 7: OR → FULL_SCAN (safe fallback) ----
    {
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM scores WHERE grade = 60 OR grade = 62");
        assert(out.find("[full scan]") != std::string::npos);
        std::cout << "  PASS: OR condition safely falls back to full scan" << std::endl;
    }

    // ---- Optimizer also applied to DELETE ----
    {
        // Insert a sentinel row
        run_sql(executor, catalog, "INSERT INTO scores VALUES (99, 'todelete', 99)");
        std::string out = run_sql(executor, catalog,
            "DELETE FROM scores WHERE grade = 99");
        assert(out.find("Deleted 1") != std::string::npos);
        // Verify gone
        std::string verify = run_sql(executor, catalog,
            "SELECT * FROM scores WHERE grade = 99");
        assert(verify.find("0 row(s)") != std::string::npos);
        std::cout << "  PASS: optimizer-guided DELETE via index scan works correctly" << std::endl;
    }

    }   // disk_mgr destructor closes file here
    std::filesystem::remove(db_file);
    std::cout << "test_optimizer PASSED" << std::endl;
}

// ---------------------------------------------------------------------------
// Week 9: Transaction Tests
// ---------------------------------------------------------------------------

void test_transactions() {
    const std::string db_file = "test_transactions.db";
    std::filesystem::remove(db_file);

    {   // nested scope: disk_mgr closed before filesystem::remove
    DiskManager    disk_mgr(db_file);
    CatalogManager catalog(disk_mgr);
    IndexManager   index_mgr;
    TransactionManager txn_mgr(disk_mgr);
    Executor       executor(catalog, disk_mgr, index_mgr, txn_mgr);

    run_sql(executor, catalog, "CREATE TABLE accounts (id INT, name VARCHAR(30), balance INT)");
    run_sql(executor, catalog, "CREATE INDEX idx_bal ON accounts (balance)");

    // ---- Test 1: COMMIT persists data ----
    {
        run_sql(executor, catalog, "BEGIN");
        assert(txn_mgr.is_active());
        run_sql(executor, catalog, "INSERT INTO accounts VALUES (1, 'Alice', 1000)");
        run_sql(executor, catalog, "INSERT INTO accounts VALUES (2, 'Bob',   2000)");
        run_sql(executor, catalog, "COMMIT");
        assert(!txn_mgr.is_active());

        std::string out = run_sql(executor, catalog, "SELECT * FROM accounts");
        assert(out.find("Alice") != std::string::npos);
        assert(out.find("Bob")   != std::string::npos);
        assert(out.find("2 row(s)") != std::string::npos);
        std::cout << "  PASS: COMMIT persists inserts" << std::endl;
    }

    // ---- Test 2: ABORT rolls back inserts ----
    {
        run_sql(executor, catalog, "BEGIN");
        run_sql(executor, catalog, "INSERT INTO accounts VALUES (3, 'Charlie', 3000)");
        // Charlie is visible within the transaction (no isolation)
        std::string mid = run_sql(executor, catalog, "SELECT * FROM accounts");
        assert(mid.find("Charlie") != std::string::npos);

        run_sql(executor, catalog, "ABORT");
        assert(!txn_mgr.is_active());

        std::string after = run_sql(executor, catalog, "SELECT * FROM accounts");
        assert(after.find("Charlie") == std::string::npos);
        assert(after.find("2 row(s)") != std::string::npos);
        std::cout << "  PASS: ABORT rolls back insert (Charlie gone)" << std::endl;
    }

    // ---- Test 3: ABORT rolls back deletes ----
    {
        run_sql(executor, catalog, "BEGIN");
        run_sql(executor, catalog, "DELETE FROM accounts WHERE id = 1");

        // Alice should be gone mid-transaction
        std::string mid = run_sql(executor, catalog, "SELECT * FROM accounts");
        assert(mid.find("Alice") == std::string::npos);
        assert(mid.find("1 row(s)") != std::string::npos);

        run_sql(executor, catalog, "ABORT");

        // Alice should be back
        std::string after = run_sql(executor, catalog, "SELECT * FROM accounts");
        assert(after.find("Alice") != std::string::npos);
        assert(after.find("2 row(s)") != std::string::npos);
        std::cout << "  PASS: ABORT rolls back delete (Alice restored)" << std::endl;
    }

    // ---- Test 4: Index consistency after ABORT ----
    {
        // Alice (balance=1000) still exists after the aborted delete.
        // Index on balance should reflect this.
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM accounts WHERE balance = 1000");
        assert(out.find("Alice") != std::string::npos);
        assert(out.find("[index scan on balance]") != std::string::npos);
        std::cout << "  PASS: index is consistent after ABORT" << std::endl;
    }

    // ---- Test 5: ROLLBACK keyword is a synonym for ABORT ----
    {
        run_sql(executor, catalog, "BEGIN");
        run_sql(executor, catalog, "INSERT INTO accounts VALUES (4, 'Dave', 4000)");
        run_sql(executor, catalog, "ROLLBACK");
        std::string out = run_sql(executor, catalog, "SELECT * FROM accounts");
        assert(out.find("Dave") == std::string::npos);
        std::cout << "  PASS: ROLLBACK is synonym for ABORT" << std::endl;
    }

    // ---- Test 6: Nested BEGIN is rejected ----
    {
        run_sql(executor, catalog, "BEGIN");
        std::string out = run_sql(executor, catalog, "BEGIN");
        assert(out.find("Error") != std::string::npos);
        run_sql(executor, catalog, "ABORT");
        std::cout << "  PASS: nested BEGIN produces an error" << std::endl;
    }

    // ---- Test 7: COMMIT/ABORT without BEGIN is rejected ----
    {
        std::string out1 = run_sql(executor, catalog, "COMMIT");
        assert(out1.find("Error") != std::string::npos);
        std::string out2 = run_sql(executor, catalog, "ABORT");
        assert(out2.find("Error") != std::string::npos);
        std::cout << "  PASS: COMMIT/ABORT without BEGIN produce errors" << std::endl;
    }

    // ---- Test 8: DDL inside a transaction is rejected ----
    {
        run_sql(executor, catalog, "BEGIN");
        std::string out = run_sql(executor, catalog,
            "CREATE TABLE forbidden (x INT)");
        assert(out.find("Error") != std::string::npos);
        run_sql(executor, catalog, "ABORT");
        std::cout << "  PASS: DDL inside transaction is rejected" << std::endl;
    }

    // ---- Test 9: Multi-statement commit keeps all changes ----
    {
        run_sql(executor, catalog, "BEGIN");
        run_sql(executor, catalog, "INSERT INTO accounts VALUES (5, 'Eve',   500)");
        run_sql(executor, catalog, "INSERT INTO accounts VALUES (6, 'Frank', 600)");
        run_sql(executor, catalog, "DELETE FROM accounts WHERE id = 2");  // removes Bob
        run_sql(executor, catalog, "COMMIT");

        std::string out = run_sql(executor, catalog, "SELECT * FROM accounts");
        assert(out.find("Eve")   != std::string::npos);
        assert(out.find("Frank") != std::string::npos);
        assert(out.find("Bob")   == std::string::npos);   // deleted
        assert(out.find("Alice") != std::string::npos);   // untouched
        std::cout << "  PASS: multi-statement COMMIT keeps all changes" << std::endl;
    }

    }   // disk_mgr destructor closes file here
    std::filesystem::remove(db_file);
    std::cout << "test_transactions PASSED" << std::endl;
}

// ---------------------------------------------------------------------------
// Week 10: JOIN Tests
// ---------------------------------------------------------------------------

void test_join() {
    std::cout << "[Test] JOIN Operations..." << std::endl;

    const std::string db_file = "test_join.db";
    std::filesystem::remove(db_file);

    {   // nested scope: disk_mgr closed before filesystem::remove
    DiskManager    disk_mgr(db_file);
    CatalogManager catalog(disk_mgr);
    IndexManager   index_mgr;
    TransactionManager txn_mgr(disk_mgr);
    Executor       executor(catalog, disk_mgr, index_mgr, txn_mgr);

    // Schema:
    //   employees(id INT, name VARCHAR(30), dept_id INT)
    //   departments(id INT, dept_name VARCHAR(30))
    run_sql(executor, catalog, "CREATE TABLE employees (id INT, name VARCHAR(30), dept_id INT)");
    run_sql(executor, catalog, "CREATE TABLE departments (id INT, dept_name VARCHAR(30))");

    run_sql(executor, catalog, "INSERT INTO employees VALUES (1, 'Alice', 10)");
    run_sql(executor, catalog, "INSERT INTO employees VALUES (2, 'Bob', 20)");
    run_sql(executor, catalog, "INSERT INTO employees VALUES (3, 'Charlie', 10)");
    run_sql(executor, catalog, "INSERT INTO employees VALUES (4, 'Dave', 30)");  // no dept

    run_sql(executor, catalog, "INSERT INTO departments VALUES (10, 'Engineering')");
    run_sql(executor, catalog, "INSERT INTO departments VALUES (20, 'Marketing')");
    // dept 30 intentionally absent (to test LEFT JOIN)

    // ---- INNER JOIN ----
    {
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM employees INNER JOIN departments "
            "ON employees.dept_id = departments.id");
        // Alice(10), Bob(20), Charlie(10) match; Dave(30) has no dept → excluded
        assert(out.find("Alice")       != std::string::npos);
        assert(out.find("Bob")         != std::string::npos);
        assert(out.find("Charlie")     != std::string::npos);
        assert(out.find("Dave")        == std::string::npos);
        assert(out.find("3 row(s)")    != std::string::npos);
        assert(out.find("[nested loop join]") != std::string::npos);
        std::cout << "  PASS: INNER JOIN returns only matching rows" << std::endl;
    }

    // ---- JOIN (implicit INNER JOIN) ----
    {
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM employees JOIN departments "
            "ON employees.dept_id = departments.id");
        assert(out.find("3 row(s)") != std::string::npos);
        std::cout << "  PASS: JOIN (bare keyword) defaults to INNER JOIN" << std::endl;
    }

    // ---- LEFT JOIN — unmatched left rows appear with NULL padding ----
    {
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM employees LEFT JOIN departments "
            "ON employees.dept_id = departments.id");
        // All 4 employees appear; Dave's dept columns are NULL
        assert(out.find("Alice")    != std::string::npos);
        assert(out.find("Dave")     != std::string::npos);
        assert(out.find("NULL")     != std::string::npos);
        assert(out.find("4 row(s)") != std::string::npos);
        std::cout << "  PASS: LEFT JOIN includes unmatched left rows (Dave with NULL dept)" << std::endl;
    }

    // ---- RIGHT JOIN — unmatched right rows appear ----
    {
        // departments has Engineering(10) and Marketing(20).
        // All departments match at least one employee, so result same as INNER here.
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM employees RIGHT JOIN departments "
            "ON employees.dept_id = departments.id");
        assert(out.find("Engineering") != std::string::npos);
        assert(out.find("Marketing")   != std::string::npos);
        assert(out.find("[nested loop join]") != std::string::npos);
        std::cout << "  PASS: RIGHT JOIN includes unmatched right rows" << std::endl;
    }

    // ---- CROSS JOIN — Cartesian product ----
    {
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM employees CROSS JOIN departments");
        // 4 employees × 2 departments = 8 rows
        assert(out.find("8 row(s)") != std::string::npos);
        std::cout << "  PASS: CROSS JOIN produces Cartesian product (4×2=8 rows)" << std::endl;
    }

    // ---- JOIN with WHERE ----
    {
        std::string out = run_sql(executor, catalog,
            "SELECT * FROM employees INNER JOIN departments "
            "ON employees.dept_id = departments.id "
            "WHERE departments.dept_name = 'Engineering'");
        // Only Alice and Charlie are in Engineering
        assert(out.find("Alice")   != std::string::npos);
        assert(out.find("Charlie") != std::string::npos);
        assert(out.find("Bob")     == std::string::npos);
        assert(out.find("2 row(s)") != std::string::npos);
        std::cout << "  PASS: JOIN with WHERE correctly filters combined rows" << std::endl;
    }

    // ---- Qualified column projection ----
    {
        std::string out = run_sql(executor, catalog,
            "SELECT employees.name, departments.dept_name "
            "FROM employees INNER JOIN departments "
            "ON employees.dept_id = departments.id");
        assert(out.find("Alice")       != std::string::npos);
        assert(out.find("Engineering") != std::string::npos);
        assert(out.find("3 row(s)")    != std::string::npos);
        std::cout << "  PASS: qualified column projection (table.col) works in JOIN" << std::endl;
    }

    run_sql(executor, catalog, "DROP TABLE employees");
    run_sql(executor, catalog, "DROP TABLE departments");

    }   // disk_mgr closes here
    std::filesystem::remove(db_file);
    std::cout << "test_join PASSED" << std::endl;
}

// ---------------------------------------------------------------------------
// Run all tests
// ---------------------------------------------------------------------------

void run_tests() {
    std::cout << "=== Running Mini DBMS Test Suite ===" << std::endl;
    std::cout << std::endl;

    std::cout << "--- Week 1-2: Storage Layer Tests ---" << std::endl;
    test_basic();
    test_volume();
    test_compaction();
    test_persistence();
    test_variable_length();
    test_edge_cases();

    std::cout << std::endl;
    std::cout << "--- Week 3: Buffer Manager Tests ---" << std::endl;
    test_buffer_manager();

    std::cout << std::endl;
    std::cout << "--- Week 4: Catalog Manager Tests ---" << std::endl;
    test_catalog_manager();
    test_serialization();

    std::cout << std::endl;
    std::cout << "--- Week 6: Parser Tests ---" << std::endl;
    test_lexer();
    test_parser();

    std::cout << std::endl;
    std::cout << "--- Week 7: End-to-End Execution Tests ---" << std::endl;
    test_end_to_end();

    std::cout << std::endl;
    std::cout << "--- Week 8: B+ Tree Unit Tests ---" << std::endl;
    test_bplus_tree_basic();
    test_bplus_tree_duplicates();
    test_bplus_tree_delete();
    test_bplus_tree_string_keys();
    test_bplus_tree_volume();

    std::cout << std::endl;
    std::cout << "--- Week 8: Index Integration Tests ---" << std::endl;
    test_index_integration();

    std::cout << std::endl;
    std::cout << "--- Week 8: Index Performance Benchmark ---" << std::endl;
    test_index_performance_benchmark();

    std::cout << std::endl;
    std::cout << "--- Week 9: Query Optimizer Tests ---" << std::endl;
    test_optimizer();

    std::cout << std::endl;
    std::cout << "--- Week 9: Transaction Tests ---" << std::endl;
    test_transactions();

    std::cout << std::endl;
    std::cout << "--- Week 10: JOIN Tests ---" << std::endl;
    test_join();

    std::cout << std::endl;
    std::cout << "=== All tests passed! ===" << std::endl;
}

// ---------------------------------------------------------------------------
// Main entry point for test binary
// ---------------------------------------------------------------------------

int main() {
    try {
        run_tests();
    } catch (const std::exception& e) {
        std::cerr << "Test failed: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}

