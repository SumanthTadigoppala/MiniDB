#pragma once

#include "common.h"
#include "storage/disk_manager.h"
#include <vector>
#include <unordered_set>
#include <stdexcept>

namespace minidb {

enum class TxnState { IDLE, ACTIVE };

// Physical before-image of one page, captured before any write in a transaction.
struct UndoEntry {
    PageID page_id;
    char   before_image[PAGE_SIZE];
};

// TransactionManager: single-session, in-memory undo log.
//
// Design:
//   - On BEGIN: clear the undo log and mark ACTIVE.
//   - Before every disk write within a transaction, the caller calls
//     log_page_before_write(page_id). The manager reads and saves the page's
//     current on-disk content exactly once per page per transaction.
//   - On COMMIT: discard the log.
//   - On ABORT: restore every logged page's before-image in reverse order
//     (LIFO), then discard the log.
//
// Limitations (educational scope):
//   - In-memory only: does not survive process crashes.
//   - Single session: no concurrent transactions.
//   - Page leaks are possible when an INSERT that caused a new page allocation
//     is aborted; the orphaned page is unreachable and harmless but not reclaimed.
class TransactionManager {
public:
    explicit TransactionManager(DiskManager& disk_mgr);

    // Begin a new transaction. Throws if one is already active.
    void begin();

    // Commit: discard the undo log without writing anything.
    void commit();

    // Abort: replay undo log in reverse, restoring each page's before-image.
    void abort();

    // Called by the executor BEFORE any page is written during a transaction.
    // If this page has not been logged yet this transaction, reads it from disk
    // and saves the snapshot. Idempotent for subsequent calls with the same page_id.
    // No-op if no transaction is active.
    void log_page_before_write(PageID page_id);

    bool is_active() const { return state_ == TxnState::ACTIVE; }

private:
    DiskManager&                   disk_mgr_;
    TxnState                       state_ = TxnState::IDLE;
    std::vector<UndoEntry>         undo_log_;     // ordered; later entries undone first
    std::unordered_set<PageID>     logged_pages_; // fast membership check
};

} // namespace minidb
