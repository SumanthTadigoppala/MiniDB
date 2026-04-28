# Mini DBMS Project – Action Plan

### Database Engineering Course

### January 16, 2026

## Project Goal

To design and implement a functional educational Relational Database Management Sys-
tem (RDBMS) from scratch. The project focuses on understanding the internal archi-
tecture of a DBMS by building core components such as storage management, query
processing, indexing, and basic transaction handling.

## Scope and Focus

- Support a basic subset of SQL: CREATE TABLE, INSERT, SELECT, DELETE,
    CREATE INDEX
- Persistent disk-based storage
- In-memory buffer management
- Query parsing and execution
- One indexing structure for performance
- Basic transaction and concurrency support

## Week-wise Work Plan

### Week 1: System Design and Requirements

- Define supported SQL grammar and data types
- Design overall system architecture and module interfaces
- Specify page layout and record format
- Design catalog schema for metadata
- Set up project repository and build environment


### Week 2: Storage Manager

- Implement file manager for table storage
- Design page structure with slot directory
- Support record insertion, deletion, and scanning
- Implement basic disk I/O APIs and test utilities

### Week 3: Buffer Manager

- Build in-memory buffer pool
- Implement page replacement policy (LRU or Clock)
- Support pin, unpin, and dirty page handling
- Integrate buffer manager with storage layer

### Week 4: Catalog Manager

- Implement system catalog tables
- Support CREATE TABLE and DROP TABLE
- Implement schema lookup and persistence across restarts

### Week 5: Integration and Buffer Week

- Integrate storage, buffer, and catalog modules
- Perform functional testing and debugging
- Improve documentation and code structure

### Week 6: Query Parser

- Implement SQL lexer and parser
- Generate abstract syntax trees (AST)
- Perform semantic checks using catalog
- Provide meaningful error messages

### Week 7: Query Execution Engine

- Implement table scan, selection, and projection operators
- Execute SELECT, INSERT, and DELETE queries
- Build operator pipeline for query execution


### Week 8: Index Manager

- Design and implement B+ Tree or Hash index
- Support CREATE INDEX
- Integrate index-based search into query execution

### Week 9: Optimization and Transactions

- Implement simple rule-based query optimization
- Prefer index scans when available
- Add basic transaction support: BEGIN, COMMIT, ABORT

### Week 10: Testing and Documentation

- Comprehensive functional and stress testing
- Performance evaluation with and without indexes
- Prepare project report and technical documentation

### Week 11: Final Buffer and Presentation

- Final bug fixes and code cleanup
- Documentation review
- Demo and presentation preparation

## Final Deliverables

- Source code with modular implementation
- Architecture and design documentation
- Test suite and performance results
- Final project report
- Working demonstration of the RDBMS


