#include "index/bplus_tree.h"

// Explicit template instantiations for the types we use
namespace minidb {
    template class BPlusTree<int>;
    template class BPlusTree<std::string>;
}
