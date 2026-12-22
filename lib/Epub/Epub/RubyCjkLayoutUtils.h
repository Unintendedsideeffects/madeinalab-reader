#pragma once

#include <algorithm>
#include <cstddef>

namespace RubyCjkLayoutUtils {

inline int edgeReservation(const int rubyWidth, const int baseWidth) {
  return rubyWidth > baseWidth ? (rubyWidth - baseWidth) / 2 : 0;
}

inline int reservedAdjacentOverlap(const int overlap, const int adjacentWidth, const bool adjacentIsCjk) {
  return adjacentIsCjk ? overlap : std::max(0, overlap - adjacentWidth / 2);
}

inline bool preferLineBreakCandidate(const int candidateCost, const int bestCost) { return candidateCost <= bestCost; }

struct RubyContinuationTransition {
  bool flushBuffer = false;
  bool nextWordContinues = false;
};

// Opening <ruby> is an inline boundary: flush any pending prefix and mark the
// base as continuing the same visual word (no synthetic space). When nothing is
// buffered (after whitespace or another inline close), preserve currentContinues.
inline RubyContinuationTransition onRubyOpen(const bool hasBufferedWord, const bool currentContinues) {
  if (hasBufferedWord) {
    return {true, true};
  }
  return {false, currentContinues};
}

// Closing </ruby> flushes any buffered base word and attaches immediately-
// following text until whitespace or a block boundary clears continuation.
inline RubyContinuationTransition onRubyClose(const bool hasBufferedWord, const bool hasPriorWords) {
  return {hasBufferedWord, hasBufferedWord || hasPriorWords};
}

// Mid-paragraph splitting must not run while collecting a <ruby> element,
// because erasing consumed words invalidates rubyStartWordIndex.
inline bool shouldSplitLongTextBlock(const bool inRuby, const size_t bufferedWords, const size_t wordLimit) {
  return !inRuby && bufferedWords > wordLimit;
}

}  // namespace RubyCjkLayoutUtils
