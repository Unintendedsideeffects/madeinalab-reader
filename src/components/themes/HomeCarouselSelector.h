#pragma once

// Home cover selector for the axis-split carousel (HomeNavigationMode::CoverCarouselAxisSplit).
// The carousel always has a centred book, even while the menu holds focus, so one int carries
// both: >= 0 is the centred book with carousel focus; <= -2 is the centred book without focus.
namespace home_carousel {

constexpr int selector(const int centerIndex, const bool focused) { return focused ? centerIndex : -centerIndex - 2; }

constexpr int unfocusedCenter(const int selectorIndex) { return selectorIndex <= -2 ? -selectorIndex - 2 : 0; }

}  // namespace home_carousel
