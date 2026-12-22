#include "QuickNotesStore.h"

#include <HalStorage.h>

#include <algorithm>
#include <cctype>

#include "SpiBusMutex.h"

namespace QuickNotesStore {
namespace {
constexpr const char* kTemporary = "/notes.txt.tmp";
constexpr const char* kBackup = "/notes.txt.bak";

Result loadLocked(Notes& notes) {
  // Recover the old version if promotion of a completely written replacement was interrupted.
  if (!Storage.exists(kPath) && Storage.exists(kBackup) && !Storage.rename(kBackup, kPath)) {
    return Result::ReadError;
  }
  Notes loaded;
  if (!Storage.exists(kPath)) {
    notes.clear();
    return Result::Ok;
  }
  HalFile file;
  if (!Storage.openFileForRead("NOTES", kPath, file)) return Result::ReadError;
  const auto size = file.fileSize64();
  if (size > kMaxFileBytes) return Result::ReadError;
  std::string content(static_cast<size_t>(size), '\0');
  if (size && file.read(&content[0], content.size()) != static_cast<int>(content.size())) return Result::ReadError;
  std::string line;
  for (const char c : content) {
    if (c == '\0') return Result::ReadError;
    if (c == '\r' || c == '\n') {
      if (!line.empty()) {
        if (loaded.size() >= kMaxNotes) return Result::ReadError;
        loaded.push_back(std::move(line));
      }
      line.clear();
    } else {
      line += c;
    }
  }
  if (!line.empty()) loaded.push_back(std::move(line));
  // Never expose a partial collection that a caller could subsequently save.
  if (loaded.size() > kMaxNotes) return Result::ReadError;
  notes = std::move(loaded);
  return Result::Ok;
}

Result writeLocked(const Notes& notes) {
  if (notes.size() > kMaxNotes) return Result::Full;
  std::string content;
  for (const auto& note : notes) {
    if (note.empty() || note.find_first_of("\r\n") != std::string::npos || note.find('\0') != std::string::npos) {
      return Result::Invalid;
    }
    if (content.size() + note.size() + 1 > kMaxFileBytes) return Result::Full;
    content += note;
    content += '\n';
  }
  HalFile file;
  if (!Storage.openFileForWrite("NOTES", kTemporary, file)) return Result::WriteError;
  const bool written = (content.empty() || file.write(reinterpret_cast<const uint8_t*>(content.data()),
                                                      content.size()) == content.size()) &&
                       file.sync();
  file.close();
  if (!written) return Result::WriteError;
  if (Storage.exists(kBackup) && !Storage.remove(kBackup)) return Result::WriteError;
  const bool hadOriginal = Storage.exists(kPath);
  if (hadOriginal && !Storage.rename(kPath, kBackup)) return Result::WriteError;
  if (!Storage.rename(kTemporary, kPath)) {
    if (hadOriginal) Storage.rename(kBackup, kPath);
    return Result::WriteError;
  }
  Storage.remove(kBackup);
  return Result::Ok;
}
}  // namespace

std::string normalize(const std::string& text) {
  std::string result = text;
  std::replace_if(result.begin(), result.end(), [](const char c) { return c == '\r' || c == '\n'; }, ' ');
  size_t start = 0;
  while (start < result.size() && std::isspace(static_cast<unsigned char>(result[start]))) ++start;
  size_t end = result.size();
  while (end > start && std::isspace(static_cast<unsigned char>(result[end - 1]))) --end;
  return result.substr(start, end - start);
}

Result load(Notes& notes) {
  SpiBusMutex::Guard guard;
  return loadLocked(notes);
}

Result save(const Notes& notes, const Notes* expected) {
  SpiBusMutex::Guard guard;
  Notes current;
  const auto result = loadLocked(current);
  if (result != Result::Ok) return result;
  if (expected && current != *expected) return Result::Conflict;
  return writeLocked(notes);
}

Result prepend(const std::string& text) {
  const auto normalized = normalize(text);
  if (normalized.empty() || normalized.size() > kMaxNoteLength) return Result::Invalid;
  SpiBusMutex::Guard guard;
  Notes notes;
  const auto result = loadLocked(notes);
  if (result != Result::Ok) return result;
  if (notes.size() >= kMaxNotes) return Result::Full;
  notes.insert(notes.begin(), normalized);
  return writeLocked(notes);
}

const char* message(Result result) {
  switch (result) {
    case Result::Ok:
      return "";
    case Result::ReadError:
      return "Cannot read notes. File unchanged.";
    case Result::Invalid:
      return "Invalid note or note too long.";
    case Result::Full:
      return "Notes full. Remove a note first.";
    case Result::WriteError:
      return "Save failed. Retry or cancel changes.";
    case Result::Conflict:
      return "Notes changed elsewhere. Cancel to reload.";
  }
  return "Notes error";
}
}  // namespace QuickNotesStore
