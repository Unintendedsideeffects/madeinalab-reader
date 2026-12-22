#pragma once

#include <string>
#include <vector>

#include "activities/Activity.h"
#include "util/ButtonNavigator.h"
#include "util/QuickNotesStore.h"

/**
 * NotesActivity
 *
 * Simple scrollable list of text notes stored in /notes.txt on the SD card.
 * Users can add, edit and delete notes. Failed saves remain pending for retry.
 * Each note is one line in the file.
 */
class NotesActivity final : public Activity {
 public:
  explicit NotesActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Notes", renderer, mappedInput) {}

  void onEnter() override;
  bool preventAutoSleep() override { return dirty; }
  void loop() override;
  void render(RenderLock&&) override;

 private:
  QuickNotesStore::Notes notes;
  QuickNotesStore::Notes savedNotes;
  std::string statusMessage;
  int selectedIndex = 0;
  bool loaded = false;
  bool dirty = false;

  void loadNotes();
  bool saveNotes();
  void editSelectedNote();
  void deleteSelectedNote();
  ButtonNavigator buttonNavigator;
};
