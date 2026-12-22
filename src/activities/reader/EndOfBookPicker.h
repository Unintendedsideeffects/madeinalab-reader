#pragma once

#include <cstddef>
#include <cstdint>

namespace end_of_book_picker {

enum class ActionKind : uint8_t {
  None,
  Consume,
  Move,
  Select,
};

struct Input {
  bool upPressed = false;
  bool upReleased = false;
  bool upHeld = false;
  bool downPressed = false;
  bool downReleased = false;
  bool downHeld = false;
  bool pageBackPressed = false;
  bool pageBackReleased = false;
  bool pageBackHeld = false;
  bool pageForwardPressed = false;
  bool pageForwardReleased = false;
  bool pageForwardHeld = false;
  bool confirmPressed = false;
  bool confirmReleased = false;
};

struct State {
  bool armed = false;
  int selectedIndex = 0;
  bool loaded = false;
  size_t suggestionCount = 0;
};

struct Result {
  ActionKind action = ActionKind::None;
  int delta = 0;  // -1 or +1 when action == ActionKind::Move
  bool armed = false;
  int selectedIndex = 0;
};

constexpr int totalRows(const size_t suggestionCount) {
  return suggestionCount == 0 ? 0 : static_cast<int>(suggestionCount) + 1;
}

constexpr int applyMove(const int selectedIndex, const int delta, const size_t suggestionCount) {
  const int rows = totalRows(suggestionCount);
  if (rows <= 0) {
    return 0;
  }
  const int normalized = ((selectedIndex % rows) + rows) % rows;
  return (normalized + delta + rows) % rows;
}

constexpr bool isBookSelection(const int selectedIndex, const size_t suggestionCount) {
  return selectedIndex >= 0 && static_cast<size_t>(selectedIndex) < suggestionCount;
}

// Pure transition for the end-of-book suggestion picker.
//
// While loaded && suggestionCount > 0, the picker owns Up, Down, PageBack,
// PageForward and Confirm (both press and release). Back and front Left/Right
// are never passed here and return None so their normal reader behaviour runs.
//
// Before the first frame where no prior side button is still held, `armed` is
// false: any side-button release belongs to the page turn that opened the
// end-of-book screen and is consumed rather than moving the cursor.
//
// While at the end of the book before render() finishes loading (`!loaded`),
// side buttons and Confirm are consumed (ignored). With an empty suggestion
// list (`loaded && suggestionCount == 0`), every input returns None.
constexpr Result decide(const Input& in, const State& state) {
  const bool anySideHeld = in.upHeld || in.downHeld || in.pageBackHeld || in.pageForwardHeld;
  const bool anySidePressed = in.upPressed || in.downPressed || in.pageBackPressed || in.pageForwardPressed;
  const bool anySideReleased = in.upReleased || in.downReleased || in.pageBackReleased || in.pageForwardReleased;
  const bool carriedHold = (in.upHeld && !in.upPressed) || (in.downHeld && !in.downPressed) ||
                           (in.pageBackHeld && !in.pageBackPressed) || (in.pageForwardHeld && !in.pageForwardPressed);
  const bool anyConfirmEvent = in.confirmPressed || in.confirmReleased;
  const bool anyOwnedEvent = anySidePressed || anySideReleased || anyConfirmEvent;

  const bool nextArmed = state.armed || (anySideReleased ? !anySideHeld : !carriedHold);

  if (!state.loaded) {
    return {anyOwnedEvent ? ActionKind::Consume : ActionKind::None, 0, nextArmed, state.selectedIndex};
  }

  if (state.suggestionCount == 0) {
    return {ActionKind::None, 0, state.armed, state.selectedIndex};
  }

  if (in.confirmReleased) {
    return {ActionKind::Select, 0, nextArmed, state.selectedIndex};
  }
  if (in.confirmPressed) {
    return {ActionKind::Consume, 0, nextArmed, state.selectedIndex};
  }

  if (!state.armed) {
    if (anySideReleased) {
      return {ActionKind::Consume, 0, !anySideHeld, state.selectedIndex};
    }
    return {anySidePressed ? ActionKind::Consume : ActionKind::None, 0, nextArmed, state.selectedIndex};
  }

  if (in.upReleased) {
    return {ActionKind::Move, -1, true, applyMove(state.selectedIndex, -1, state.suggestionCount)};
  }
  if (in.downReleased) {
    return {ActionKind::Move, +1, true, applyMove(state.selectedIndex, +1, state.suggestionCount)};
  }
  if (anySidePressed || anySideReleased) {
    return {ActionKind::Consume, 0, true, state.selectedIndex};
  }
  return {ActionKind::None, 0, true, state.selectedIndex};
}

}  // namespace end_of_book_picker
