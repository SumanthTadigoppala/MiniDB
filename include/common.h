#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <iostream>

namespace minidb {

constexpr uint32_t PAGE_SIZE = 4096;
constexpr uint32_t PAGE_HEADER_SIZE = 12;
constexpr uint32_t SLOT_SIZE = 8;

using PageID = int32_t;
using SlotID = int32_t;

constexpr PageID INVALID_PAGE_ID = -1;

} // namespace minidb
