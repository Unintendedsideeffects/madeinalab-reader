#pragma once

#include <cstddef>
#include <string>

namespace safe_replace {

constexpr size_t kMaxFilenameLength = 255;
constexpr const char* kStagingSuffix = ".upload-part";
constexpr const char* kBackupSuffix = ".upload-bak";
// Extra bytes added to a target path for the longest working name (leading '.' + ".upload-part").
constexpr size_t kMaxPathOverhead = 1 + 12;

// Optional storage operations table used for fault-injection testing.
// Production callers use the default overloads backed by HalStorage (Storage).
struct FsOps {
  void* ctx = nullptr;
  bool (*exists)(void* ctx, const char* path) = nullptr;
  bool (*remove)(void* ctx, const char* path) = nullptr;
  bool (*rename)(void* ctx, const char* oldPath, const char* newPath) = nullptr;
};

// Build hidden staging/backup paths in the same directory as `target`:
//   <dir>/.<name>.upload-part
//   <dir>/.<name>.upload-bak
// Leading-dot names are rejected by upload path validation, so these cannot
// collide with user files. Returns an empty string if `target` is empty, has no
// valid filename component, or the resulting filename would exceed 255 bytes.
std::string stagingPath(const char* target);
std::string stagingPath(const std::string& target);

std::string backupPath(const char* target);
std::string backupPath(const std::string& target);

// Recover from an interrupted upload/download or mid-commit power loss:
// - If backup exists and target does not, rename backup back to target.
// - If both backup and target exist, remove backup.
// - Remove any stale staging file.
// Never removes a backup unless target exists.
//
// Precondition: caller holds SpiBusMutex::Guard (this function does not lock).
// Returns false if target is invalid or restoring a surviving backup failed.
bool recover(const char* target);
bool recover(const std::string& target);
bool recover(const char* target, const FsOps& ops);

// Atomically replace `target` with its staging file (`stagingPath(target)`):
// - If target exists, rename target -> backup.
// - Rename staging -> target.
// - On success, remove backup (target is now guaranteed to exist).
// - If the second rename fails, roll back backup -> target; if rollback also
//   fails, keep the backup on disk and log it.
// Never removes a backup unless target exists.
//
// Precondition: caller holds SpiBusMutex::Guard (this function does not lock).
bool commit(const char* target);
bool commit(const std::string& target);
bool commit(const char* target, const FsOps& ops);

}  // namespace safe_replace
