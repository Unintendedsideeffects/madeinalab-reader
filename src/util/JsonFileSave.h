#pragma once

#include <ArduinoJson.h>

namespace json_file_save {

// Streams `doc` directly to `<path>.tmp` via a buffered writer without holding a
// second full-file copy in RAM, verifies the full serialized byte count, flush,
// sync and close, and only then swaps `<path>.tmp` into `<path>`.
//
// Returns false without touching `<path>` on empty path, `doc.overflowed()`,
// temp-path truncation, or any open/write/flush/sync/close error (removing any
// partial `<path>.tmp`). If the final rename fails, `<path>.tmp` is left intact
// so `JsonSettingsIO::recoverInterruptedSave` promotes it on the next load.
bool save(const JsonDocument& doc, const char* path, const char* tag);

}  // namespace json_file_save
