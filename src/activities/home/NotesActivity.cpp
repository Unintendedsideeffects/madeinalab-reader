#include "NotesActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"

void NotesActivity::onEnter() {
  Activity::onEnter();
  loadNotes();
  selectedIndex = 0;
  requestUpdate();
}

void NotesActivity::loadNotes() {
  const auto result = QuickNotesStore::load(notes);
  loaded = result == QuickNotesStore::Result::Ok;
  statusMessage = QuickNotesStore::message(result);
  if (loaded) {
    savedNotes = notes;
    dirty = false;
    selectedIndex = std::min(selectedIndex, static_cast<int>(notes.size()));
  }
}

bool NotesActivity::saveNotes() {
  const auto result = QuickNotesStore::save(notes, &savedNotes);
  statusMessage = QuickNotesStore::message(result);
  if (result != QuickNotesStore::Result::Ok) return false;
  savedNotes = notes;
  dirty = false;
  return true;
}

void NotesActivity::editSelectedNote() {
  const int index = QuickNotesStore::noteIndex(selectedIndex, notes.size());
  if (index < 0 && notes.size() >= QuickNotesStore::kMaxNotes) {
    statusMessage = QuickNotesStore::message(QuickNotesStore::Result::Full);
    requestUpdate();
    return;
  }
  const std::string initialText = index < 0 ? "" : notes[index];
  startActivityForResult(std::make_unique<KeyboardEntryActivity>(
                             renderer, mappedInput, index < 0 ? tr(STR_ADD_NOTE) : tr(STR_NOTES), initialText,
                             std::max(QuickNotesStore::kMaxNoteLength, initialText.size()), InputType::Text),
                         [this, index](const ActivityResult& result) {
                           if (!result.isCancelled) {
                             const auto text = QuickNotesStore::normalize(std::get<KeyboardResult>(result.data).text);
                             if (!text.empty()) {
                               if (index < 0) {
                                 notes.insert(notes.begin(), text);
                                 selectedIndex = 1;
                               } else {
                                 notes[index] = text;
                               }
                               dirty = true;
                               saveNotes();
                             }
                           }
                           requestUpdate();
                         });
}

void NotesActivity::deleteSelectedNote() {
  const int index = QuickNotesStore::noteIndex(selectedIndex, notes.size());
  if (index < 0) return;
  notes.erase(notes.begin() + index);
  selectedIndex = std::min(selectedIndex, static_cast<int>(notes.size()));
  dirty = true;
  saveNotes();
  requestUpdate();
}

void NotesActivity::loop() {
  if (mappedInput.wasPressed(MappedInputManager::Button::Back)) {
    if (!dirty || saveNotes())
      activityManager.goHome();
    else
      requestUpdate();
    return;
  }

  // Failed writes keep the pending edit available. Cancel explicitly reloads the
  // saved collection; neither navigation nor an automatic exit silently drops it.
  if (dirty || !loaded) {
    if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
      if (dirty)
        saveNotes();
      else
        loadNotes();
      requestUpdate();
    } else if (dirty && mappedInput.wasPressed(MappedInputManager::Button::Right)) {
      loadNotes();
      requestUpdate();
    }
    return;
  }

  if (mappedInput.wasPressed(MappedInputManager::Button::Confirm)) {
    editSelectedNote();
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::Left)) {
    deleteSelectedNote();
    return;
  }

  const int count = static_cast<int>(notes.size()) + 1;
  buttonNavigator.onNext([this, count] {
    selectedIndex = ButtonNavigator::nextIndex(selectedIndex, count);
    requestUpdate();
  });
  buttonNavigator.onPrevious([this, count] {
    selectedIndex = ButtonNavigator::previousIndex(selectedIndex, count);
    requestUpdate();
  });
}

void NotesActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, pageWidth, metrics.headerHeight}, tr(STR_NOTES), nullptr);

  int contentTop = metrics.topPadding + metrics.headerHeight + metrics.verticalSpacing;
  if (!statusMessage.empty()) {
    renderer.drawCenteredText(UI_10_FONT_ID, contentTop, statusMessage.c_str());
    contentTop += renderer.getLineHeight(UI_10_FONT_ID) + metrics.verticalSpacing;
  }
  const int contentHeight = pageHeight - contentTop - metrics.buttonHintsHeight - metrics.verticalSpacing;

  if (!loaded || notes.empty()) {
    const int midY = contentTop + contentHeight / 2 - renderer.getLineHeight(UI_10_FONT_ID) / 2;
    renderer.drawCenteredText(UI_10_FONT_ID, midY, loaded ? tr(STR_NOTES_EMPTY) : "");
  } else {
    // Render notes as a scrollable list; include the "+ Add Note" entry at index 0 visually
    const int itemCount = static_cast<int>(notes.size()) + 1;
    GUI.drawList(
        renderer, Rect{0, contentTop, pageWidth, contentHeight}, itemCount, selectedIndex,
        [this](int index) -> std::string {
          if (index == 0) return tr(STR_ADD_NOTE);
          return notes[index - 1];
        },
        nullptr, nullptr, nullptr);
  }

  const bool selectedNote = QuickNotesStore::noteIndex(selectedIndex, notes.size()) >= 0;
  const char* confirmLabel = dirty || !loaded ? tr(STR_RETRY) : (selectedNote ? tr(STR_OPEN) : tr(STR_ADD_NOTE));
  const char* deleteLabel = loaded && !dirty && selectedNote ? tr(STR_DELETE) : "";
  const auto labels = mappedInput.mapLabels(tr(STR_BACK), confirmLabel, deleteLabel, dirty ? tr(STR_CANCEL) : "");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);

  renderer.displayBuffer();
}
