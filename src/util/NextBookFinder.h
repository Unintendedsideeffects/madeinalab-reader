#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace NextBookFinder {

// Returns up to maxCount supported book filenames (not full paths) in the same
// folder that sort strictly after currentBookPath in natural order.
std::vector<std::string> findNextBooks(const std::string& currentBookPath, size_t maxCount);

}  // namespace NextBookFinder
