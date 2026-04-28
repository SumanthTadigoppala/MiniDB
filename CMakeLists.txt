cmake_minimum_required(VERSION 3.10)
project(mini_dbms_cpp)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include_directories(include)

# Shared library sources (everything except main entry points)
set(LIB_SOURCES
    # Storage layer (Week 1-2)
    src/storage/disk_manager.cpp
    src/storage/page.cpp
    src/storage/table.cpp
    
    # Buffer Manager (Week 3)
    src/buffer/buffer_manager.cpp

    # Catalog Manager (Week 4)
    src/catalog/catalog_manager.cpp

    # Query Parser (Week 6)
    src/parser/lexer.cpp
    src/parser/parser.cpp

    # Query Execution Engine (Week 7)
    src/execution/executor.cpp

    # Index Manager (Week 8)
    src/index/bplus_tree.cpp
    src/index/index_manager.cpp

    # Query Optimizer (Week 9)
    src/execution/optimizer.cpp

    # Transaction Manager (Week 9)
    src/transaction/transaction_manager.cpp
)

# Database server (accepts client connections)
add_executable(minidb_server ${LIB_SOURCES} src/server_main.cpp)

# Database client (REPL that connects to server)
add_executable(minidb_client src/client_main.cpp)

# Test runner (unit + integration tests)
add_executable(minidb_test ${LIB_SOURCES} src/test_main.cpp)
