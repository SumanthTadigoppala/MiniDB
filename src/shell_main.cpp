#include "storage/table.h"
#include "catalog/catalog_manager.h"
#include "storage/disk_manager.h"
#include "parser/lexer.h"
#include "parser/parser.h"
#include "execution/executor.h"
#include "index/index_manager.h"
#include "transaction/transaction_manager.h"

#include <iostream>
#include <string>
#include <filesystem>

using namespace minidb;

int main(int argc, char* argv[]) {
    std::string db_file = "minidb.db";
    if (argc > 1) db_file = argv[1];

    std::cout << "MiniDB Shell  (database: " << db_file << ")" << std::endl;
    std::cout << "Type SQL statements ending with ';', or 'exit' to quit." << std::endl;
    std::cout << std::endl;

    DiskManager disk_mgr(db_file);
    CatalogManager catalog(disk_mgr);
    IndexManager index_mgr;
    TransactionManager txn_mgr(disk_mgr);
    Executor executor(catalog, disk_mgr, index_mgr, txn_mgr);

    std::string line, sql;
    while (true) {
        std::cout << (sql.empty() ? "minidb> " : "     -> ");
        std::cout.flush();

        if (!std::getline(std::cin, line)) break;  // EOF

        // Trim leading whitespace
        size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        line = line.substr(start);

        if (line == "exit" || line == "quit" || line == "\\q") break;

        sql += (sql.empty() ? "" : " ") + line;

        // Execute when we see a semicolon (or the line has no semicolon yet)
        if (sql.find(';') == std::string::npos) continue;

        try {
            Lexer lexer(sql);
            Parser parser(lexer, &catalog);
            auto stmt = parser.parse();
            executor.execute(stmt.get());
        } catch (const std::exception& e) {
            std::cout << "Error: " << e.what() << std::endl;
        }

        sql.clear();
    }

    std::cout << "Bye." << std::endl;
    return 0;
}
