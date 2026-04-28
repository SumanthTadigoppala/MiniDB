#include "storage/table.h"
#include "buffer/buffer_manager.h"
#include "catalog/catalog_manager.h"
#include "parser/lexer.h"
#include "parser/parser.h"
#include "execution/executor.h"
#include "index/index_manager.h"
#include "transaction/transaction_manager.h"

#include <iostream>
#include <sstream>
#include <string>
#include <cstring>
#include <csignal>

#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>

using namespace minidb;

// Protocol:
//   Client sends: SQL command + "\n"
//   Server sends: response text + "\n__END__\n"

static const std::string END_MARKER = "\n__END__\n";

static volatile bool running = true;
static int g_server_fd = -1;

void signal_handler(int) {
    running = false;
    // Close the server socket to unblock accept()
    if (g_server_fd >= 0) {
        close(g_server_fd);
        g_server_fd = -1;
    }
}

// Read a complete line from a socket (up to newline)
static std::string read_line(int sock) {
    std::string line;
    char c;
    while (true) {
        ssize_t n = recv(sock, &c, 1, 0);
        if (n <= 0) return "";
        if (c == '\n') break;
        line += c;
    }
    return line;
}

// Send a string over a socket
static void send_all(int sock, const std::string& str) {
    size_t total = 0;
    while (total < str.size()) {
        ssize_t sent = send(sock, str.data() + total, str.size() - total, 0);
        if (sent <= 0) return;
        total += sent;
    }
}

// Send a response followed by the end marker
static void send_response(int sock, const std::string& msg) {
    send_all(sock, msg + END_MARKER);
}

// Execute SQL and capture output as a string.
// On exception inside an active transaction, automatically aborts it.
static std::string execute_sql(const std::string& sql,
                               CatalogManager& catalog,
                               Executor& executor,
                               TransactionManager& txn_mgr) {
    std::ostringstream capture;
    std::streambuf* old_buf = std::cout.rdbuf(capture.rdbuf());

    try {
        Lexer lexer(sql);
        Parser parser(lexer, &catalog);
        auto stmt = parser.parse();
        executor.execute(stmt.get());
    } catch (const std::exception& e) {
        capture << "Error: " << e.what() << std::endl;
        // Implicitly abort any active transaction on error
        if (txn_mgr.is_active()) {
            try {
                // Route through executor so indexes are also rebuilt
                Lexer abort_lexer("ABORT");
                Parser abort_parser(abort_lexer, nullptr);
                auto abort_stmt = abort_parser.parse();
                executor.execute(abort_stmt.get());
                capture << "Transaction automatically aborted due to error." << std::endl;
            } catch (...) {}
        }
    }

    std::cout.rdbuf(old_buf);
    return capture.str();
}

int main(int argc, char* argv[]) {
    int port = 9090;
    if (argc > 1) port = std::atoi(argv[1]);

    signal(SIGINT, signal_handler);
    signal(SIGPIPE, SIG_IGN);

    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        std::cerr << "Failed to create socket" << std::endl;
        return 1;
    }
    g_server_fd = server_fd;

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(server_fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "Failed to bind to port " << port << std::endl;
        close(server_fd);
        return 1;
    }

    if (listen(server_fd, 5) < 0) {
        std::cerr << "Failed to listen" << std::endl;
        close(server_fd);
        return 1;
    }

    std::cout << "MiniDB Server listening on port " << port << std::endl;
    std::cout << "Press Ctrl+C to stop." << std::endl;

    DiskManager disk_mgr("minidb.db");
    CatalogManager catalog(disk_mgr);
    IndexManager index_mgr;
    TransactionManager txn_mgr(disk_mgr);
    Executor executor(catalog, disk_mgr, index_mgr, txn_mgr);

    while (running) {
        std::cout << "Waiting for client..." << std::endl;

        struct sockaddr_in client_addr{};
        socklen_t client_len = sizeof(client_addr);
        int client_fd = accept(server_fd,
                               reinterpret_cast<struct sockaddr*>(&client_addr),
                               &client_len);
        if (client_fd < 0) {
            if (!running) break;
            continue;
        }

        std::cout << "Client connected." << std::endl;

        // Send welcome
        send_response(client_fd, "Connected to MiniDB Server.");

        // Command loop
        while (running) {
            std::string line = read_line(client_fd);
            if (line.empty()) {
                std::cout << "Client disconnected." << std::endl;
                // Abort any open transaction on disconnect
                if (txn_mgr.is_active()) {
                    try {
                        Lexer abort_lexer("ABORT");
                        Parser abort_parser(abort_lexer, nullptr);
                        auto abort_stmt = abort_parser.parse();
                        executor.execute(abort_stmt.get());
                    } catch (...) {}
                    std::cout << "Open transaction aborted on disconnect." << std::endl;
                }
                break;
            }

            // Trim
            while (!line.empty() && std::isspace(line.front())) line.erase(line.begin());
            while (!line.empty() && std::isspace(line.back())) line.pop_back();

            if (line.empty()) {
                send_response(client_fd, "");
                continue;
            }

            if (line == "exit" || line == "quit" || line == "\\q") {
                send_response(client_fd, "Goodbye.");
                std::cout << "Client disconnected." << std::endl;
                break;
            }

            if (line == "tables" || line == "\\dt") {
                std::ostringstream out;
                auto tables = catalog.get_all_tables();
                if (tables.empty()) {
                    out << "No tables.";
                } else {
                    out << "Tables:" << std::endl;
                    for (const auto& t : tables) {
                        out << "  " << t;
                        if (&t != &tables.back()) out << std::endl;
                    }
                }
                send_response(client_fd, out.str());
                continue;
            }

            std::cout << "  SQL: " << line << std::endl;
            std::string result = execute_sql(line, catalog, executor, txn_mgr);

            // Trim trailing newline from result
            while (!result.empty() && result.back() == '\n') result.pop_back();

            send_response(client_fd, result);
        }

        close(client_fd);
    }

    close(server_fd);
    std::cout << "\nServer shut down." << std::endl;
    return 0;
}
