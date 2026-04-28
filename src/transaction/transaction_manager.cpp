#include "transaction/transaction_manager.h"
#include <cstring>

namespace minidb {

TransactionManager::TransactionManager(DiskManager& disk_mgr)
    : disk_mgr_(disk_mgr) {}

void TransactionManager::begin() {
    if (state_ == TxnState::ACTIVE) {
        throw std::runtime_error("transaction already active");
    }
    undo_log_.clear();
    logged_pages_.clear();
    state_ = TxnState::ACTIVE;
}

void TransactionManager::commit() {
    if (state_ != TxnState::ACTIVE) {
        throw std::runtime_error("no active transaction");
    }
    undo_log_.clear();
    logged_pages_.clear();
    state_ = TxnState::IDLE;
}

void TransactionManager::abort() {
    if (state_ != TxnState::ACTIVE) {
        throw std::runtime_error("no active transaction");
    }
    // Restore pages in reverse order (LIFO) so that inter-page dependencies
    // (e.g., a page whose next_page_id was set during the transaction) are
    // unwound correctly.
    for (int i = static_cast<int>(undo_log_.size()) - 1; i >= 0; --i) {
        disk_mgr_.write_page(undo_log_[i].page_id, undo_log_[i].before_image);
    }
    undo_log_.clear();
    logged_pages_.clear();
    state_ = TxnState::IDLE;
}

void TransactionManager::log_page_before_write(PageID page_id) {
    if (state_ != TxnState::ACTIVE) return;
    if (logged_pages_.count(page_id)) return;  // already snapshotted this txn

    UndoEntry entry;
    entry.page_id = page_id;
    disk_mgr_.read_page(page_id, entry.before_image);

    undo_log_.push_back(std::move(entry));
    logged_pages_.insert(page_id);
}

} // namespace minidb
