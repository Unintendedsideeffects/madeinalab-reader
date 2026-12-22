#include "doctest/doctest.h"
#include "src/activities/reader/EndOfBookPicker.h"

using end_of_book_picker::ActionKind;
using end_of_book_picker::decide;
using end_of_book_picker::Input;
using end_of_book_picker::isBookSelection;
using end_of_book_picker::Result;
using end_of_book_picker::State;

namespace {

void applyResult(State& state, const Result& res) {
  state.armed = res.armed;
  state.selectedIndex = res.selectedIndex;
}

}  // namespace

TEST_CASE("EndOfBookPicker with side long-press OFF consumes press and ignores opening release") {
  // Side long-press OFF: page turn to end-of-book fired on PageForward/Down press.
  // The user is still holding the button as the end-of-book screen appears.
  State state{/*armed=*/false, /*selectedIndex=*/0, /*loaded=*/true, /*suggestionCount=*/2};

  // Frame 1: button still held from the page turn that opened end-of-book.
  Input held;
  held.downHeld = true;
  held.pageForwardHeld = true;
  auto res = decide(held, state);
  CHECK(res.action == ActionKind::None);
  CHECK(res.armed == false);
  CHECK(res.selectedIndex == 0);
  applyResult(state, res);

  // Frame 2: opening button released -> must be consumed (ignored), not Move, then arm.
  Input openingRelease;
  openingRelease.downReleased = true;
  openingRelease.pageForwardReleased = true;
  res = decide(openingRelease, state);
  CHECK(res.action == ActionKind::Consume);
  CHECK(res.armed == true);
  CHECK(res.selectedIndex == 0);
  applyResult(state, res);

  // Frame 3: user presses Down (which is also PageForward). With side long-press OFF,
  // detectPageTurn would fire on press and go Home; the picker must consume the press.
  Input downPress;
  downPress.downPressed = true;
  downPress.downHeld = true;
  downPress.pageForwardPressed = true;
  downPress.pageForwardHeld = true;
  res = decide(downPress, state);
  CHECK(res.action == ActionKind::Consume);
  CHECK(res.selectedIndex == 0);
  applyResult(state, res);

  // Frame 4: user releases Down -> moves selection down (+1).
  Input downRelease;
  downRelease.downReleased = true;
  downRelease.pageForwardReleased = true;
  res = decide(downRelease, state);
  CHECK(res.action == ActionKind::Move);
  CHECK(res.delta == 1);
  CHECK(res.selectedIndex == 1);
  applyResult(state, res);

  // Frame 5: user presses Up (also PageBack) -> consumed so it does not turn back to last page.
  Input upPress;
  upPress.upPressed = true;
  upPress.upHeld = true;
  upPress.pageBackPressed = true;
  upPress.pageBackHeld = true;
  res = decide(upPress, state);
  CHECK(res.action == ActionKind::Consume);
  CHECK(res.selectedIndex == 1);
  applyResult(state, res);

  // Frame 6: user releases Up -> moves selection up (-1).
  Input upRelease;
  upRelease.upReleased = true;
  upRelease.pageBackReleased = true;
  res = decide(upRelease, state);
  CHECK(res.action == ActionKind::Move);
  CHECK(res.delta == -1);
  CHECK(res.selectedIndex == 0);
}

TEST_CASE("EndOfBookPicker with side long-press ON arms with all side buttons up") {
  // Side long-press ON: page turn fired on release on the previous page, so all side
  // buttons are up when entering end-of-book.
  State state{/*armed=*/false, /*selectedIndex=*/0, /*loaded=*/true, /*suggestionCount=*/2};

  // Idle frame arms the picker without consuming anything (Back / Left / Right pass through).
  auto res = decide(Input{}, state);
  CHECK(res.action == ActionKind::None);
  CHECK(res.armed == true);
  applyResult(state, res);

  // Press + release of Down (mapped to PageBack in NEXT_PREV layout) still moves +1.
  Input downPress;
  downPress.downPressed = true;
  downPress.downHeld = true;
  downPress.pageBackPressed = true;
  downPress.pageBackHeld = true;
  res = decide(downPress, state);
  CHECK(res.action == ActionKind::Consume);
  applyResult(state, res);

  Input downRelease;
  downRelease.downReleased = true;
  downRelease.pageBackReleased = true;
  res = decide(downRelease, state);
  CHECK(res.action == ActionKind::Move);
  CHECK(res.delta == 1);
  CHECK(res.selectedIndex == 1);

  // Immediate fresh press without an intervening idle frame also arms and moves on release.
  State freshState{/*armed=*/false, /*selectedIndex=*/0, /*loaded=*/true, /*suggestionCount=*/2};
  res = decide(downPress, freshState);
  CHECK(res.action == ActionKind::Consume);
  CHECK(res.armed == true);
  applyResult(freshState, res);

  res = decide(downRelease, freshState);
  CHECK(res.action == ActionKind::Move);
  CHECK(res.delta == 1);
  CHECK(res.selectedIndex == 1);
}

TEST_CASE("EndOfBookPicker stays disarmed until every held side button is released") {
  State state{/*armed=*/false, /*selectedIndex=*/0, /*loaded=*/true, /*suggestionCount=*/2};

  // Down carried over from opening page turn, user also presses Up.
  Input both;
  both.downHeld = true;
  both.upPressed = true;
  both.upHeld = true;
  auto res = decide(both, state);
  CHECK(res.action == ActionKind::Consume);
  CHECK(res.armed == false);
  applyResult(state, res);

  // User releases Up while Down is still held: must remain disarmed and ignore Up release.
  Input releaseUpOnly;
  releaseUpOnly.downHeld = true;
  releaseUpOnly.upReleased = true;
  res = decide(releaseUpOnly, state);
  CHECK(res.action == ActionKind::Consume);
  CHECK(res.armed == false);
  CHECK(res.selectedIndex == 0);
  applyResult(state, res);

  // User finally releases Down: ignored, and now all side buttons are up -> armed.
  Input releaseDown;
  releaseDown.downReleased = true;
  res = decide(releaseDown, state);
  CHECK(res.action == ActionKind::Consume);
  CHECK(res.armed == true);
  CHECK(res.selectedIndex == 0);
}

TEST_CASE("EndOfBookPicker wraps around suggestions and Home row") {
  // 2 suggestions -> 3 rows total: [0: book 0, 1: book 1, 2: Home]
  State state{/*armed=*/true, /*selectedIndex=*/0, /*loaded=*/true, /*suggestionCount=*/2};

  Input upRel;
  upRel.upReleased = true;
  Input downRel;
  downRel.downReleased = true;

  // Wrap backward from 0 -> 2 (Home)
  auto res = decide(upRel, state);
  CHECK(res.action == ActionKind::Move);
  CHECK(res.delta == -1);
  CHECK(res.selectedIndex == 2);
  CHECK_FALSE(isBookSelection(res.selectedIndex, state.suggestionCount));
  applyResult(state, res);

  // Wrap forward from 2 (Home) -> 0 (book 0)
  res = decide(downRel, state);
  CHECK(res.action == ActionKind::Move);
  CHECK(res.delta == 1);
  CHECK(res.selectedIndex == 0);
  CHECK(isBookSelection(res.selectedIndex, state.suggestionCount));
  applyResult(state, res);

  // Step forward 0 -> 1 -> 2 -> 0
  res = decide(downRel, state);
  CHECK(res.selectedIndex == 1);
  CHECK(isBookSelection(res.selectedIndex, state.suggestionCount));
  applyResult(state, res);

  res = decide(downRel, state);
  CHECK(res.selectedIndex == 2);
  CHECK_FALSE(isBookSelection(res.selectedIndex, state.suggestionCount));
  applyResult(state, res);

  res = decide(downRel, state);
  CHECK(res.selectedIndex == 0);
}

TEST_CASE("EndOfBookPicker Confirm selects book or Home and consumes press") {
  State state{/*armed=*/true, /*selectedIndex=*/0, /*loaded=*/true, /*suggestionCount=*/2};

  Input confirmPress;
  confirmPress.confirmPressed = true;
  Input confirmRelease;
  confirmRelease.confirmReleased = true;

  // Confirm on book 0
  auto res = decide(confirmPress, state);
  CHECK(res.action == ActionKind::Consume);
  res = decide(confirmRelease, state);
  CHECK(res.action == ActionKind::Select);
  CHECK(isBookSelection(res.selectedIndex, state.suggestionCount));

  // Move to book 1 and Confirm
  state.selectedIndex = 1;
  res = decide(confirmRelease, state);
  CHECK(res.action == ActionKind::Select);
  CHECK(isBookSelection(res.selectedIndex, state.suggestionCount));

  // Move to Home row (index == suggestionCount) and Confirm
  state.selectedIndex = 2;
  res = decide(confirmPress, state);
  CHECK(res.action == ActionKind::Consume);
  res = decide(confirmRelease, state);
  CHECK(res.action == ActionKind::Select);
  CHECK_FALSE(isBookSelection(res.selectedIndex, state.suggestionCount));
}

TEST_CASE("EndOfBookPicker before load ignores side buttons and Confirm, passes through idle") {
  State state{/*armed=*/false, /*selectedIndex=*/0, /*loaded=*/false, /*suggestionCount=*/0};

  // Opening side button held while render() is still loading
  Input held;
  held.downHeld = true;
  held.pageForwardHeld = true;
  auto res = decide(held, state);
  CHECK(res.action == ActionKind::None);
  CHECK(res.armed == false);
  applyResult(state, res);

  // Opening release arrives before load finishes -> ignored and arms
  Input release;
  release.downReleased = true;
  release.pageForwardReleased = true;
  res = decide(release, state);
  CHECK(res.action == ActionKind::Consume);
  CHECK(res.armed == true);
  applyResult(state, res);

  // Confirm press and release before load finishes -> consumed (never opens reader menu)
  Input confirmPress;
  confirmPress.confirmPressed = true;
  CHECK(decide(confirmPress, state).action == ActionKind::Consume);

  Input confirmRelease;
  confirmRelease.confirmReleased = true;
  CHECK(decide(confirmRelease, state).action == ActionKind::Consume);

  // Side button press before load finishes -> consumed
  Input upPress;
  upPress.upPressed = true;
  upPress.upHeld = true;
  CHECK(decide(upPress, state).action == ActionKind::Consume);

  // Idle / unowned button (Back, Left, Right) -> None
  CHECK(decide(Input{}, state).action == ActionKind::None);
}

TEST_CASE("EndOfBookPicker with empty suggestion list leaves behaviour unchanged") {
  State state{/*armed=*/true, /*selectedIndex=*/0, /*loaded=*/true, /*suggestionCount=*/0};

  Input downPress;
  downPress.downPressed = true;
  downPress.pageForwardPressed = true;
  CHECK(decide(downPress, state).action == ActionKind::None);

  Input downRelease;
  downRelease.downReleased = true;
  downRelease.pageForwardReleased = true;
  CHECK(decide(downRelease, state).action == ActionKind::None);

  Input confirmRelease;
  confirmRelease.confirmReleased = true;
  CHECK(decide(confirmRelease, state).action == ActionKind::None);
}
