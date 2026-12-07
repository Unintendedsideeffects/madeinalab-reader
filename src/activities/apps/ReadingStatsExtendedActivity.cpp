#include "ReadingStatsExtendedActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

#include "MappedInputManager.h"
#include "activities/reader/ReadingStatsStore.h"
#include "components/UITheme.h"
#include "features/status_overlay/Layout.h"
#include "fontIds.h"

namespace {
constexpr int kPageCount = 3;

std::string formatDuration(const uint64_t ms) {
  const uint64_t totalMinutes = ms / 60000ULL;
  const uint64_t hours = totalMinutes / 60ULL;
  const uint64_t mins = totalMinutes % 60ULL;
  char buf[32];
  if (hours > 0) {
    std::snprintf(buf, sizeof(buf), "%lluh %llum", static_cast<unsigned long long>(hours),
                  static_cast<unsigned long long>(mins));
  } else {
    std::snprintf(buf, sizeof(buf), "%llum", static_cast<unsigned long long>(mins));
  }
  return buf;
}

uint32_t currentDayOrdinal(const std::vector<ReadingDayStats>& days) {
  const time_t now = std::time(nullptr);
  if (now >= 1700000000) {
    return static_cast<uint32_t>(now / 86400);
  }
  const auto it = std::max_element(days.begin(), days.end(), [](const ReadingDayStats& a, const ReadingDayStats& b) {
    return a.dayOrdinal < b.dayOrdinal;
  });
  return it != days.end() ? it->dayOrdinal : 0;
}

uint64_t findDayMs(const std::vector<ReadingDayStats>& days, const uint32_t ordinal) {
  const auto it =
      std::find_if(days.begin(), days.end(), [ordinal](const ReadingDayStats& d) { return d.dayOrdinal == ordinal; });
  return it != days.end() ? it->readingMs : 0;
}

int computeStreakDays(const std::vector<ReadingDayStats>& days, const uint32_t today) {
  if (today == 0 || days.empty()) return 0;
  uint32_t cursor = findDayMs(days, today) > 0 ? today : today - 1;
  int streak = 0;
  while (cursor > 0 && findDayMs(days, cursor) > 0) {
    ++streak;
    --cursor;
  }
  return streak;
}

void drawMetricBox(const GfxRenderer& renderer, const int x, const int y, const int w, const int h, const char* label,
                   const std::string& value) {
  renderer.drawRoundedRect(x, y, w, h, 2, 6, true);
  renderer.drawText(UI_10_FONT_ID, x + 10, y + 8, label);
  renderer.drawText(UI_12_FONT_ID, x + 10, y + 32, value.c_str(), true, EpdFontFamily::BOLD);
}
}  // namespace

void ReadingStatsExtendedActivity::onEnter() {
  Activity::onEnter();
  ReadingStatsStore::getInstance().ensureLoaded();
  pageIndex = 0;
  requestUpdate();
}

void ReadingStatsExtendedActivity::loop() {
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    finish();
    return;
  }
  buttonNavigator.onNext([this] {
    pageIndex = (pageIndex + 1) % kPageCount;
    requestUpdate();
  });
  buttonNavigator.onPrevious([this] {
    pageIndex = (pageIndex + kPageCount - 1) % kPageCount;
    requestUpdate();
  });
}

void ReadingStatsExtendedActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = features::status_overlay::topInset();
  const int pageWidth = renderer.getScreenWidth();
  const auto& store = ReadingStatsStore::getInstance();
  const auto& days = store.getReadingDays();
  const auto& books = store.getBooks();
  const uint32_t today = currentDayOrdinal(days);

  GUI.drawHeader(renderer, Rect{0, top + metrics.topPadding, pageWidth, metrics.headerHeight},
                 tr(STR_READING_STATS_EXTENDED));

  const int contentTop = top + metrics.topPadding + metrics.headerHeight + 12;
  const int marginX = 20;
  const int contentW = pageWidth - marginX * 2;

  if (pageIndex == 0) {
    uint64_t todayMs = today > 0 ? findDayMs(days, today) : 0;
    uint64_t weekMs = 0;
    uint64_t monthMs = 0;
    uint64_t totalMs = 0;
    for (const auto& d : days) {
      totalMs += d.readingMs;
      if (today > 0 && d.dayOrdinal <= today) {
        const uint32_t age = today - d.dayOrdinal;
        if (age < 7) weekMs += d.readingMs;
        if (age < 30) monthMs += d.readingMs;
      }
    }
    const int finishedBooks = static_cast<int>(
        std::count_if(books.begin(), books.end(), [](const ReadingBookStats& b) { return b.completed; }));
    const int streak = computeStreakDays(days, today);

    const int gap = 10;
    const int boxW = (contentW - gap) / 2;
    const int boxH = 68;
    drawMetricBox(renderer, marginX, contentTop, boxW, boxH, "Today", formatDuration(todayMs));
    drawMetricBox(renderer, marginX + boxW + gap, contentTop, boxW, boxH, "7 Days", formatDuration(weekMs));
    drawMetricBox(renderer, marginX, contentTop + boxH + gap, boxW, boxH, "30 Days", formatDuration(monthMs));
    drawMetricBox(renderer, marginX + boxW + gap, contentTop + boxH + gap, boxW, boxH, "All Time",
                  formatDuration(totalMs));
    drawMetricBox(renderer, marginX, contentTop + 2 * (boxH + gap), boxW, boxH, "Streak", std::to_string(streak) + "d");
    drawMetricBox(renderer, marginX + boxW + gap, contentTop + 2 * (boxH + gap), boxW, boxH, "Finished",
                  std::to_string(finishedBooks));

    // 14-day bar chart
    const int chartTop = contentTop + 3 * (boxH + gap) + 14;
    renderer.drawText(UI_10_FONT_ID, marginX, chartTop, tr(STR_STATS_LAST_14_DAYS), true, EpdFontFamily::BOLD);
    const int barBaseY = std::min(renderer.getScreenHeight() - metrics.buttonHintsHeight - 24, chartTop + 185);
    const int maxBarH = std::max(40, barBaseY - (chartTop + 30));
    uint64_t maxMs = 1;
    uint64_t vals[14] = {};
    for (int i = 0; i < 14; ++i) {
      const uint32_t ord = (today >= static_cast<uint32_t>(13 - i)) ? (today - static_cast<uint32_t>(13 - i)) : 0;
      vals[i] = ord > 0 ? findDayMs(days, ord) : 0;
      if (vals[i] > maxMs) maxMs = vals[i];
    }
    const int slotW = contentW / 14;
    const int barW = std::max(6, slotW - 6);
    renderer.drawLine(marginX, barBaseY, marginX + contentW, barBaseY, 1, true);
    for (int i = 0; i < 14; ++i) {
      const int h = static_cast<int>((vals[i] * static_cast<uint64_t>(maxBarH)) / maxMs);
      const int bx = marginX + i * slotW + 3;
      if (h > 0) {
        renderer.fillRect(bx, barBaseY - h, barW, h, true);
      } else {
        renderer.drawRect(bx, barBaseY - 2, barW, 2, true);
      }
    }
  } else if (pageIndex == 1) {
    // 8-week (56-day) activity heatmap (7 columns x 8 rows)
    renderer.drawText(UI_10_FONT_ID, marginX, contentTop, tr(STR_STATS_HEATMAP_8W), true, EpdFontFamily::BOLD);
    const int gridTop = contentTop + 34;
    const int cellGap = 8;
    const int cellSize = std::min(44, (contentW - 6 * cellGap) / 7);
    const int gridLeft = marginX + (contentW - (7 * cellSize + 6 * cellGap)) / 2;

    uint64_t maxMs = 60000ULL;
    for (int i = 0; i < 56; ++i) {
      const uint32_t ord = (today >= static_cast<uint32_t>(55 - i)) ? (today - static_cast<uint32_t>(55 - i)) : 0;
      const uint64_t ms = ord > 0 ? findDayMs(days, ord) : 0;
      if (ms > maxMs) maxMs = ms;
    }

    for (int i = 0; i < 56; ++i) {
      const int row = i / 7;
      const int col = i % 7;
      const int cx = gridLeft + col * (cellSize + cellGap);
      const int cy = gridTop + row * (cellSize + cellGap);
      const uint32_t ord = (today >= static_cast<uint32_t>(55 - i)) ? (today - static_cast<uint32_t>(55 - i)) : 0;
      const uint64_t ms = ord > 0 ? findDayMs(days, ord) : 0;
      renderer.drawRect(cx, cy, cellSize, cellSize, true);
      if (ms > 0) {
        const int ratio = static_cast<int>((ms * 100ULL) / maxMs);
        if (ratio >= 60) {
          renderer.fillRect(cx + 2, cy + 2, cellSize - 4, cellSize - 4, true);
        } else if (ratio >= 25) {
          renderer.fillRect(cx + cellSize / 4, cy + cellSize / 4, cellSize / 2, cellSize / 2, true);
        } else {
          renderer.fillRect(cx + cellSize / 3, cy + cellSize / 3, cellSize / 3, cellSize / 3, true);
        }
      }
    }
  } else {
    // Top books by reading time
    renderer.drawText(UI_10_FONT_ID, marginX, contentTop, tr(STR_STATS_TOP_BOOKS), true, EpdFontFamily::BOLD);
    std::vector<const ReadingBookStats*> sorted;
    sorted.reserve(books.size());
    for (const auto& b : books) {
      if (b.totalReadingMs > 0) sorted.push_back(&b);
    }
    std::sort(sorted.begin(), sorted.end(), [](const ReadingBookStats* a, const ReadingBookStats* b) {
      return a->totalReadingMs > b->totalReadingMs;
    });
    if (sorted.empty()) {
      renderer.drawCenteredText(UI_10_FONT_ID, contentTop + 120, tr(STR_STATS_NO_SESSIONS));
    } else {
      const int maxRows = 10;
      int y = contentTop + 34;
      const int rowH = 44;
      for (size_t i = 0; i < sorted.size() && static_cast<int>(i) < maxRows; ++i) {
        const auto* b = sorted[i];
        const std::string right =
            formatDuration(b->totalReadingMs) + " (" + std::to_string(static_cast<int>(b->lastProgressPercent)) + "%)";
        const int rightW = renderer.getTextWidth(UI_10_FONT_ID, right.c_str());
        const int titleMaxW = std::max(60, contentW - rightW - 12);
        const std::string title =
            renderer.truncatedText(UI_10_FONT_ID, b->title.empty() ? b->path.c_str() : b->title.c_str(), titleMaxW);
        renderer.drawText(UI_10_FONT_ID, marginX, y, title.c_str());
        renderer.drawText(UI_10_FONT_ID, marginX + contentW - rightW, y, right.c_str());
        y += rowH;
      }
    }
  }

  const auto labels = mappedInput.mapLabels(tr(STR_BACK), "", tr(STR_DIR_UP), tr(STR_DIR_DOWN));
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  renderer.displayBuffer();
}
