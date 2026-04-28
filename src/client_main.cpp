#include <iostream>
#include <string>
#include <cstring>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>

// Protocol:
//   Client sends: command + "\n"
//   Server sends: response text + "\n__END__\n"

static const std::string END_MARKER = "\n__END__\n";

// Send a string over a socket
static void send_all(int sock, const std::string& str) {
    size_t total = 0;
    while (total < str.size()) {
        ssize_t sent = send(sock, str.data() + total, str.size() - total, 0);
        if (sent <= 0) return;
        total += sent;
    }
}

// Read from socket until the END_MARKER is found
static std::string read_response(int sock) {
    std::string buffer;
    char buf[1024];
    while (true) {
        ssize_t n = recv(sock, buf, sizeof(buf) - 1, 0);
        if (n <= 0) {
            std::cerr << "Connection lost." << std::endl;
            exit(1);
        }
        buffer.append(buf, n);

        size_t pos = buffer.find(END_MARKER);
        if (pos != std::string::npos) {
            return buffer.substr(0, pos);
        }
    }
}

int main(int argc, char* argv[]) {
    int port = 9090;
    std::string host = "127.0.0.1";

    if (argc > 1) port = std::atoi(argv[1]);
    if (argc > 2) host = argv[2];

    int sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) {
        std::cerr << "Failed to create socket" << std::endl;
        return 1;
    }

    struct sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    inet_pton(AF_INET, host.c_str(), &addr.sin_addr);

    if (connect(sock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) < 0) {
        std::cerr << "Could not connect to server at " << host << ":" << port << std::endl;
        std::cerr << "Make sure minidb_server is running first." << std::endl;
        close(sock);
        return 1;
    }

    // Read welcome message from server
    std::string welcome = read_response(sock);
    std::cout << welcome << std::endl;
    std::cout << "Type SQL commands or 'exit' to quit." << std::endl;
    std::cout << std::endl;

    std::string line;
    std::string accumulated;

    while (true) {
        if (accumulated.empty()) {
            std::cout << "minidb> ";
        } else {
            std::cout << "     -> ";
        }
        std::cout.flush();

        if (!std::getline(std::cin, line)) {
            break;
        }

        // Trim
        std::string trimmed = line;
        while (!trimmed.empty() && std::isspace(trimmed.front())) trimmed.erase(trimmed.begin());
        while (!trimmed.empty() && std::isspace(trimmed.back())) trimmed.pop_back();

        if (accumulated.empty()) {
            if (trimmed == "exit" || trimmed == "quit" || trimmed == "\\q") {
                send_all(sock, "exit\n");
                std::string resp = read_response(sock);
                std::cout << resp << std::endl;
                break;
            }

            if (trimmed == "tables" || trimmed == "\\dt") {
                send_all(sock, trimmed + "\n");
                std::string resp = read_response(sock);
                std::cout << resp << std::endl;
                continue;
            }

            if (trimmed.empty()) {
                continue;
            }
        }

        accumulated += " " + line;

        // Wait for semicolon
        if (accumulated.find(';') == std::string::npos) {
            continue;
        }

        // Trim leading space
        while (!accumulated.empty() && std::isspace(accumulated.front())) {
            accumulated.erase(accumulated.begin());
        }

        // Send to server and print response
        send_all(sock, accumulated + "\n");
        std::string response = read_response(sock);
        if (!response.empty()) {
            std::cout << response << std::endl;
        }

        accumulated.clear();
    }

    close(sock);
    return 0;
}
