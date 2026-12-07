#pragma once

#include <algorithm>

namespace gfx {

struct PerspectiveSpan {
  int start = 0;
  int end = 0;
};

constexpr int perspectiveColumnHeight(const int dx, const int width, const int leftHeight, const int rightHeight) {
  if (width <= 1) {
    return leftHeight;
  }
  return leftHeight + ((rightHeight - leftHeight) * dx) / (width - 1);
}

constexpr int perspectiveColumnTop(const int columnHeight, const int maxHeight) {
  return (maxHeight - columnHeight) / 2;
}

constexpr int perspectiveSourceX(const int dx, const int width, const int srcWidth) {
  if (width <= 0 || srcWidth <= 0) {
    return 0;
  }
  return (dx * srcWidth) / width;
}

constexpr PerspectiveSpan perspectiveRowSpan(const int srcRowIndex, const int srcHeight, const int columnHeight) {
  if (srcHeight <= 0 || columnHeight <= 0 || srcRowIndex < 0 || srcRowIndex >= srcHeight) {
    return {0, 0};
  }
  const int start = (srcRowIndex * columnHeight) / srcHeight;
  const int end = ((srcRowIndex + 1) * columnHeight) / srcHeight;
  return {start, end};
}

}  // namespace gfx
