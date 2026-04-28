#pragma once

#include "../common.h"
#include <vector>
#include <string>
#include <algorithm>
#include <memory>
#include <iostream>

namespace minidb {

// A record location within a table
struct RecordID {
    PageID page_id;
    SlotID slot_id;

    bool operator==(const RecordID& other) const {
        return page_id == other.page_id && slot_id == other.slot_id;
    }
};

// --------------------------------------------------------------------------
// B+ Tree Node (base)
// --------------------------------------------------------------------------

template <typename KeyType>
struct BPlusNode {
    bool is_leaf;
    std::vector<KeyType> keys;

    BPlusNode(bool leaf) : is_leaf(leaf) {}
    virtual ~BPlusNode() = default;
};

// --------------------------------------------------------------------------
// Internal Node: keys + child pointers
// --------------------------------------------------------------------------

template <typename KeyType>
struct InternalNode : public BPlusNode<KeyType> {
    std::vector<BPlusNode<KeyType>*> children;

    InternalNode() : BPlusNode<KeyType>(false) {}
};

// --------------------------------------------------------------------------
// Leaf Node: keys + record IDs + sibling pointers
// --------------------------------------------------------------------------

template <typename KeyType>
struct LeafNode : public BPlusNode<KeyType> {
    std::vector<std::vector<RecordID>> values;  // one vector per key (handles duplicates)
    LeafNode<KeyType>* next = nullptr;
    LeafNode<KeyType>* prev = nullptr;

    LeafNode() : BPlusNode<KeyType>(true) {}
};

// --------------------------------------------------------------------------
// B+ Tree
// --------------------------------------------------------------------------

template <typename KeyType>
class BPlusTree {
public:
    explicit BPlusTree(int order = 128);
    ~BPlusTree();

    // Insert a key → record mapping
    void insert(const KeyType& key, PageID page_id, SlotID slot_id);

    // Remove a specific key → record mapping
    bool remove(const KeyType& key, PageID page_id, SlotID slot_id);

    // Remove all records for a key
    bool remove_key(const KeyType& key);

    // Point lookup: return all RecordIDs for exact key match
    std::vector<RecordID> search(const KeyType& key) const;

    // Range lookup: return all RecordIDs where lo <= key <= hi
    std::vector<RecordID> range_search(const KeyType& lo, const KeyType& hi) const;

    // Range lookup: keys satisfying comparison with a bound
    // op: "=", "<", ">", "<=", ">="
    std::vector<RecordID> search_op(const KeyType& key, const std::string& op) const;

    // Number of keys stored
    size_t size() const { return size_; }

    bool empty() const { return size_ == 0; }

private:
    int order_;       // maximum number of children per internal node
    int max_keys_;    // order_ - 1
    int min_keys_;    // ceil(order_/2) - 1
    size_t size_;
    BPlusNode<KeyType>* root_;

    // Find the leaf where key would reside
    LeafNode<KeyType>* find_leaf(const KeyType& key) const;

    // Get the leftmost leaf
    LeafNode<KeyType>* leftmost_leaf() const;

    // Get the rightmost leaf
    LeafNode<KeyType>* rightmost_leaf() const;

    // Insert into a leaf, splitting if necessary
    void insert_into_leaf(LeafNode<KeyType>* leaf, const KeyType& key, const RecordID& rid);

    // Insert into parent after a child split
    void insert_into_parent(BPlusNode<KeyType>* left, const KeyType& key, BPlusNode<KeyType>* right);

    // Split a full leaf node
    LeafNode<KeyType>* split_leaf(LeafNode<KeyType>* leaf);

    // Split a full internal node
    InternalNode<KeyType>* split_internal(InternalNode<KeyType>* node, KeyType& promoted_key);

    // Find parent of a given node (simple traversal — acceptable for in-memory tree)
    InternalNode<KeyType>* find_parent(BPlusNode<KeyType>* node) const;
    InternalNode<KeyType>* find_parent_helper(BPlusNode<KeyType>* current, BPlusNode<KeyType>* target) const;

    // Free all nodes
    void destroy(BPlusNode<KeyType>* node);
};

// ==========================================================================
// Implementation (template — must be in header)
// ==========================================================================

template <typename KeyType>
BPlusTree<KeyType>::BPlusTree(int order)
    : order_(order), max_keys_(order - 1), min_keys_((order + 1) / 2 - 1),
      size_(0), root_(nullptr) {}

template <typename KeyType>
BPlusTree<KeyType>::~BPlusTree() {
    if (root_) destroy(root_);
}

template <typename KeyType>
void BPlusTree<KeyType>::destroy(BPlusNode<KeyType>* node) {
    if (!node) return;
    if (!node->is_leaf) {
        auto* internal = static_cast<InternalNode<KeyType>*>(node);
        for (auto* child : internal->children) {
            destroy(child);
        }
    }
    delete node;
}

// --------------------------------------------------------------------------
// Find the leaf node where 'key' would belong
// --------------------------------------------------------------------------

template <typename KeyType>
LeafNode<KeyType>* BPlusTree<KeyType>::find_leaf(const KeyType& key) const {
    if (!root_) return nullptr;

    BPlusNode<KeyType>* cur = root_;
    while (!cur->is_leaf) {
        auto* internal = static_cast<InternalNode<KeyType>*>(cur);
        // Find child index: first key > search key
        int i = static_cast<int>(internal->keys.size()) - 1;
        while (i >= 0 && key < internal->keys[i]) {
            i--;
        }
        cur = internal->children[i + 1];
    }
    return static_cast<LeafNode<KeyType>*>(cur);
}

template <typename KeyType>
LeafNode<KeyType>* BPlusTree<KeyType>::leftmost_leaf() const {
    if (!root_) return nullptr;
    BPlusNode<KeyType>* cur = root_;
    while (!cur->is_leaf) {
        auto* internal = static_cast<InternalNode<KeyType>*>(cur);
        cur = internal->children[0];
    }
    return static_cast<LeafNode<KeyType>*>(cur);
}

template <typename KeyType>
LeafNode<KeyType>* BPlusTree<KeyType>::rightmost_leaf() const {
    if (!root_) return nullptr;
    BPlusNode<KeyType>* cur = root_;
    while (!cur->is_leaf) {
        auto* internal = static_cast<InternalNode<KeyType>*>(cur);
        cur = internal->children.back();
    }
    return static_cast<LeafNode<KeyType>*>(cur);
}

// --------------------------------------------------------------------------
// Insert
// --------------------------------------------------------------------------

template <typename KeyType>
void BPlusTree<KeyType>::insert(const KeyType& key, PageID page_id, SlotID slot_id) {
    RecordID rid{page_id, slot_id};

    // Empty tree: create a new leaf root
    if (!root_) {
        auto* leaf = new LeafNode<KeyType>();
        leaf->keys.push_back(key);
        leaf->values.push_back({rid});
        root_ = leaf;
        size_++;
        return;
    }

    LeafNode<KeyType>* leaf = find_leaf(key);

    // Check for duplicate key — add to existing key's record list
    for (size_t i = 0; i < leaf->keys.size(); i++) {
        if (leaf->keys[i] == key) {
            leaf->values[i].push_back(rid);
            size_++;
            return;
        }
    }

    // New key in this leaf
    insert_into_leaf(leaf, key, rid);
    size_++;
}

template <typename KeyType>
void BPlusTree<KeyType>::insert_into_leaf(LeafNode<KeyType>* leaf, const KeyType& key, const RecordID& rid) {
    // Find insertion position
    auto it = std::lower_bound(leaf->keys.begin(), leaf->keys.end(), key);
    int pos = static_cast<int>(it - leaf->keys.begin());

    leaf->keys.insert(leaf->keys.begin() + pos, key);
    leaf->values.insert(leaf->values.begin() + pos, {rid});

    // Check if leaf is overfull
    if (static_cast<int>(leaf->keys.size()) > max_keys_) {
        LeafNode<KeyType>* new_leaf = split_leaf(leaf);
        KeyType promoted = new_leaf->keys[0];
        insert_into_parent(leaf, promoted, new_leaf);
    }
}

template <typename KeyType>
LeafNode<KeyType>* BPlusTree<KeyType>::split_leaf(LeafNode<KeyType>* leaf) {
    auto* new_leaf = new LeafNode<KeyType>();
    int split = (static_cast<int>(leaf->keys.size()) + 1) / 2;

    new_leaf->keys.assign(leaf->keys.begin() + split, leaf->keys.end());
    new_leaf->values.assign(leaf->values.begin() + split, leaf->values.end());

    leaf->keys.resize(split);
    leaf->values.resize(split);

    // Update sibling pointers
    new_leaf->next = leaf->next;
    new_leaf->prev = leaf;
    if (leaf->next) leaf->next->prev = new_leaf;
    leaf->next = new_leaf;

    return new_leaf;
}

template <typename KeyType>
void BPlusTree<KeyType>::insert_into_parent(BPlusNode<KeyType>* left, const KeyType& key, BPlusNode<KeyType>* right) {
    // If left is root, create a new root
    if (left == root_) {
        auto* new_root = new InternalNode<KeyType>();
        new_root->keys.push_back(key);
        new_root->children.push_back(left);
        new_root->children.push_back(right);
        root_ = new_root;
        return;
    }

    InternalNode<KeyType>* parent = find_parent(left);
    if (!parent) {
        // Should not happen
        return;
    }

    // Find position of left child in parent
    int pos = 0;
    for (int i = 0; i < static_cast<int>(parent->children.size()); i++) {
        if (parent->children[i] == left) {
            pos = i;
            break;
        }
    }

    parent->keys.insert(parent->keys.begin() + pos, key);
    parent->children.insert(parent->children.begin() + pos + 1, right);

    // Check if internal node is overfull
    if (static_cast<int>(parent->keys.size()) > max_keys_) {
        KeyType promoted;
        InternalNode<KeyType>* new_internal = split_internal(parent, promoted);
        insert_into_parent(parent, promoted, new_internal);
    }
}

template <typename KeyType>
InternalNode<KeyType>* BPlusTree<KeyType>::split_internal(InternalNode<KeyType>* node, KeyType& promoted_key) {
    auto* new_node = new InternalNode<KeyType>();
    int split = static_cast<int>(node->keys.size()) / 2;

    promoted_key = node->keys[split];

    new_node->keys.assign(node->keys.begin() + split + 1, node->keys.end());
    new_node->children.assign(node->children.begin() + split + 1, node->children.end());

    node->keys.resize(split);
    node->children.resize(split + 1);

    return new_node;
}

// --------------------------------------------------------------------------
// Find parent (traversal from root)
// --------------------------------------------------------------------------

template <typename KeyType>
InternalNode<KeyType>* BPlusTree<KeyType>::find_parent(BPlusNode<KeyType>* node) const {
    if (node == root_ || !root_ || root_->is_leaf) return nullptr;
    return find_parent_helper(root_, node);
}

template <typename KeyType>
InternalNode<KeyType>* BPlusTree<KeyType>::find_parent_helper(BPlusNode<KeyType>* current, BPlusNode<KeyType>* target) const {
    if (current->is_leaf) return nullptr;

    auto* internal = static_cast<InternalNode<KeyType>*>(current);
    for (auto* child : internal->children) {
        if (child == target) return internal;
        if (!child->is_leaf) {
            auto* result = find_parent_helper(child, target);
            if (result) return result;
        }
    }
    return nullptr;
}

// --------------------------------------------------------------------------
// Search (point lookup)
// --------------------------------------------------------------------------

template <typename KeyType>
std::vector<RecordID> BPlusTree<KeyType>::search(const KeyType& key) const {
    LeafNode<KeyType>* leaf = find_leaf(key);
    if (!leaf) return {};

    for (size_t i = 0; i < leaf->keys.size(); i++) {
        if (leaf->keys[i] == key) {
            return leaf->values[i];
        }
    }
    return {};
}

// --------------------------------------------------------------------------
// Range search: lo <= key <= hi
// --------------------------------------------------------------------------

template <typename KeyType>
std::vector<RecordID> BPlusTree<KeyType>::range_search(const KeyType& lo, const KeyType& hi) const {
    std::vector<RecordID> result;
    LeafNode<KeyType>* leaf = find_leaf(lo);
    if (!leaf) return result;

    // Start from the leaf containing lo
    bool started = false;
    while (leaf) {
        for (size_t i = 0; i < leaf->keys.size(); i++) {
            if (leaf->keys[i] > hi) return result;
            if (leaf->keys[i] >= lo) {
                started = true;
                result.insert(result.end(), leaf->values[i].begin(), leaf->values[i].end());
            }
        }
        leaf = leaf->next;
    }
    return result;
}

// --------------------------------------------------------------------------
// Operator-based search
// --------------------------------------------------------------------------

template <typename KeyType>
std::vector<RecordID> BPlusTree<KeyType>::search_op(const KeyType& key, const std::string& op) const {
    std::vector<RecordID> result;

    if (op == "=") {
        return search(key);
    }

    if (op == "<" || op == "<=") {
        // Scan from leftmost leaf up to key
        LeafNode<KeyType>* leaf = leftmost_leaf();
        while (leaf) {
            for (size_t i = 0; i < leaf->keys.size(); i++) {
                bool match = (op == "<") ? (leaf->keys[i] < key) : (leaf->keys[i] <= key);
                if (!match && leaf->keys[i] >= key) {
                    // keys are sorted, so we can stop if past the bound
                    if (op == "<" && leaf->keys[i] >= key) return result;
                    if (op == "<=" && leaf->keys[i] > key) return result;
                }
                if (match) {
                    result.insert(result.end(), leaf->values[i].begin(), leaf->values[i].end());
                }
            }
            leaf = leaf->next;
        }
        return result;
    }

    if (op == ">" || op == ">=") {
        // Find the leaf containing key and scan to the right
        LeafNode<KeyType>* leaf = find_leaf(key);
        if (!leaf) return result;

        while (leaf) {
            for (size_t i = 0; i < leaf->keys.size(); i++) {
                bool match = (op == ">") ? (leaf->keys[i] > key) : (leaf->keys[i] >= key);
                if (match) {
                    result.insert(result.end(), leaf->values[i].begin(), leaf->values[i].end());
                }
            }
            leaf = leaf->next;
        }
        return result;
    }

    return result;
}

// --------------------------------------------------------------------------
// Remove a specific (key, record) pair
// --------------------------------------------------------------------------

template <typename KeyType>
bool BPlusTree<KeyType>::remove(const KeyType& key, PageID page_id, SlotID slot_id) {
    LeafNode<KeyType>* leaf = find_leaf(key);
    if (!leaf) return false;

    RecordID rid{page_id, slot_id};

    for (size_t i = 0; i < leaf->keys.size(); i++) {
        if (leaf->keys[i] == key) {
            auto& rids = leaf->values[i];
            auto it = std::find_if(rids.begin(), rids.end(),
                [&](const RecordID& r) { return r == rid; });
            if (it != rids.end()) {
                rids.erase(it);
                size_--;
                // If no more records for this key, remove the key entry
                if (rids.empty()) {
                    leaf->keys.erase(leaf->keys.begin() + i);
                    leaf->values.erase(leaf->values.begin() + i);
                }
                // Simple approach: if leaf becomes empty and is not root, we leave it
                // (full rebalancing is complex and optional for an educational DBMS)
                if (leaf->keys.empty() && leaf == root_) {
                    delete leaf;
                    root_ = nullptr;
                }
                return true;
            }
            return false;  // record not found under this key
        }
    }
    return false;
}

// --------------------------------------------------------------------------
// Remove all records for a key
// --------------------------------------------------------------------------

template <typename KeyType>
bool BPlusTree<KeyType>::remove_key(const KeyType& key) {
    LeafNode<KeyType>* leaf = find_leaf(key);
    if (!leaf) return false;

    for (size_t i = 0; i < leaf->keys.size(); i++) {
        if (leaf->keys[i] == key) {
            size_t removed = leaf->values[i].size();
            leaf->keys.erase(leaf->keys.begin() + i);
            leaf->values.erase(leaf->values.begin() + i);
            size_ -= removed;
            if (leaf->keys.empty() && leaf == root_) {
                delete leaf;
                root_ = nullptr;
            }
            return true;
        }
    }
    return false;
}

} // namespace minidb
