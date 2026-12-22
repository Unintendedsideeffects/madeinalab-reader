#include "activities/books/TabView.h"
#include "doctest/doctest.h"

namespace {
class DummyTabView final : public TabView {
 public:
  void enter() override {}
  void loop() override {}
  void render(RenderLock&&) override {}
  void exit() override {}
  Activity* asActivity() override { return nullptr; }
  bool atNavigationTop() const override { return true; }
};

struct PaintCounter {
  int calls = 0;
  int tag = 0;
};

void incrementCounter(void* context) {
  auto* counter = static_cast<PaintCounter*>(context);
  ++counter->calls;
}

void addTagToCounter(void* context) {
  auto* counter = static_cast<PaintCounter*>(context);
  counter->calls += counter->tag;
}
}  // namespace

TEST_CASE("TabView paintHostStrip is a no-op when unset") {
  DummyTabView view;
  view.paintHostStrip();
  CHECK(view.atNavigationTop());
}

TEST_CASE("TabView paintHostStrip invokes the configured painter with its context") {
  DummyTabView view;
  PaintCounter first{0, 10};
  PaintCounter second{0, 5};

  view.setHostStripPainter(&first, &incrementCounter);
  view.paintHostStrip();
  view.paintHostStrip();
  CHECK(first.calls == 2);

  view.setHostStripPainter(&second, &addTagToCounter);
  view.paintHostStrip();
  CHECK(first.calls == 2);
  CHECK(second.calls == 5);

  view.setHostStripPainter(nullptr, nullptr);
  view.paintHostStrip();
  CHECK(second.calls == 5);
}
