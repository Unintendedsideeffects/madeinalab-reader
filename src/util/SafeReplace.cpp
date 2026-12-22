#include "util/SafeReplace.h"

#include <HalStorage.h>
#include <Logging.h>

#include <cstring>
#include <string_view>

namespace safe_replace {
namespace {

constexpr const char* kLogTag = "SAFE_REPLACE";

std::string buildWorkingPath(const char* target, const char* suffix) {
  if (target == nullptr || target[0] == '\0' || suffix == nullptr) {
    return {};
  }

  const std::string_view targetView(target);
  const size_t slashPos = targetView.find_last_of('/');
  const std::string_view dir =
      (slashPos == std::string_view::npos) ? std::string_view() : targetView.substr(0, slashPos + 1);
  const std::string_view name = (slashPos == std::string_view::npos) ? targetView : targetView.substr(slashPos + 1);

  if (name.empty() || name == "." || name == "..") {
    return {};
  }

  const size_t suffixLen = std::strlen(suffix);
  const size_t workingNameLen = 1 + name.size() + suffixLen;
  if (workingNameLen > kMaxFilenameLength) {
    return {};
  }

  std::string out;
  out.reserve(dir.size() + workingNameLen);
  out.append(dir.data(), dir.size());
  out.push_back('.');
  out.append(name.data(), name.size());
  out.append(suffix, suffixLen);
  return out;
}

FsOps defaultFsOps() {
  return FsOps{
      nullptr,
      [](void*, const char* path) { return Storage.exists(path); },
      [](void*, const char* path) { return Storage.remove(path); },
      [](void*, const char* oldPath, const char* newPath) { return Storage.rename(oldPath, newPath); },
  };
}

}  // namespace

std::string stagingPath(const char* target) { return buildWorkingPath(target, kStagingSuffix); }

std::string stagingPath(const std::string& target) { return stagingPath(target.c_str()); }

std::string backupPath(const char* target) { return buildWorkingPath(target, kBackupSuffix); }

std::string backupPath(const std::string& target) { return backupPath(target.c_str()); }

bool recover(const char* target) { return recover(target, defaultFsOps()); }

bool recover(const std::string& target) { return recover(target.c_str(), defaultFsOps()); }

bool recover(const char* target, const FsOps& ops) {
  if (target == nullptr || target[0] == '\0' || ops.exists == nullptr || ops.remove == nullptr ||
      ops.rename == nullptr) {
    return false;
  }

  const std::string staging = stagingPath(target);
  const std::string backup = backupPath(target);
  if (staging.empty() || backup.empty()) {
    return false;
  }

  bool ok = true;
  if (ops.exists(ops.ctx, backup.c_str())) {
    if (!ops.exists(ops.ctx, target)) {
      if (!ops.rename(ops.ctx, backup.c_str(), target)) {
        LOG_ERR(kLogTag, "Failed to restore backup %s -> %s; keeping backup", backup.c_str(), target);
        ok = false;
      }
    } else {
      ops.remove(ops.ctx, backup.c_str());
    }
  }

  if (ops.exists(ops.ctx, staging.c_str())) {
    ops.remove(ops.ctx, staging.c_str());
  }

  return ok;
}

bool commit(const char* target) { return commit(target, defaultFsOps()); }

bool commit(const std::string& target) { return commit(target.c_str(), defaultFsOps()); }

bool commit(const char* target, const FsOps& ops) {
  if (target == nullptr || target[0] == '\0' || ops.exists == nullptr || ops.remove == nullptr ||
      ops.rename == nullptr) {
    return false;
  }

  const std::string staging = stagingPath(target);
  const std::string backup = backupPath(target);
  if (staging.empty() || backup.empty()) {
    return false;
  }

  if (!ops.exists(ops.ctx, staging.c_str())) {
    LOG_ERR(kLogTag, "Staging file missing for commit: %s", staging.c_str());
    return false;
  }

  bool movedTargetToBackup = false;
  if (ops.exists(ops.ctx, target)) {
    // Target exists, so any stale backup from an earlier run is safe to clear.
    if (ops.exists(ops.ctx, backup.c_str()) && !ops.remove(ops.ctx, backup.c_str())) {
      LOG_ERR(kLogTag, "Failed to clear stale backup before replace: %s", backup.c_str());
      ops.remove(ops.ctx, staging.c_str());
      return false;
    }

    if (!ops.rename(ops.ctx, target, backup.c_str())) {
      LOG_ERR(kLogTag, "Failed to move target to backup: %s -> %s", target, backup.c_str());
      ops.remove(ops.ctx, staging.c_str());
      return false;
    }
    movedTargetToBackup = true;
  }

  if (!ops.rename(ops.ctx, staging.c_str(), target)) {
    LOG_ERR(kLogTag, "Failed to move staging into place: %s -> %s", staging.c_str(), target);
    if (movedTargetToBackup) {
      if (!ops.rename(ops.ctx, backup.c_str(), target)) {
        LOG_ERR(kLogTag, "Rollback failed (%s -> %s); preserving backup", backup.c_str(), target);
      }
    }
    if (ops.exists(ops.ctx, staging.c_str())) {
      ops.remove(ops.ctx, staging.c_str());
    }
    return false;
  }

  // Target is now in place; any backup can safely be removed.
  if (movedTargetToBackup || ops.exists(ops.ctx, backup.c_str())) {
    if (!ops.remove(ops.ctx, backup.c_str())) {
      LOG_WRN(kLogTag, "Committed %s but failed to remove backup %s", target, backup.c_str());
    }
  }

  return true;
}

}  // namespace safe_replace
