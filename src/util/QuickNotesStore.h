#pragma once

#include <string>
#include <vector>

namespace QuickNotesStore {
inline constexpr const char* kPath = "/notes.txt";
inline constexpr size_t kMaxNotes = 100;
inline constexpr size_t kMaxNoteLength = 120;
inline constexpr size_t kMaxFileBytes = 16 * 1024;
using Notes = std::vector<std::string>;
enum class Result { Ok, ReadError, Invalid, Full, WriteError, Conflict };

// Row zero is the Add action, never a note.
inline int noteIndex(int row, size_t count) { return row > 0 && static_cast<size_t>(row) <= count ? row - 1 : -1; }
std::string normalize(const std::string& text);
Result load(Notes& notes);
// expected protects a device snapshot from overwriting changes made through the API.
Result save(const Notes& notes, const Notes* expected = nullptr);
Result prepend(const std::string& text);
const char* message(Result result);
}  // namespace QuickNotesStore
