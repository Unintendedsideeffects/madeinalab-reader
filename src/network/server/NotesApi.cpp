#include "network/server/NotesApi.h"

#include <ArduinoJson.h>

#include "util/QuickNotesStore.h"

namespace network {
namespace {
using namespace QuickNotesStore;

NotesHttpResult storageError(Result result) {
  const int status =
      result == Result::Invalid ? 400 : (result == Result::Full || result == Result::Conflict ? 409 : 500);
  return {status, "text/plain", message(result)};
}

NotesHttpResult notesDisabled() { return {404, "text/plain", "Notes disabled"}; }

}  // namespace

NotesHttpResult handleNotesEntryRequest(const bool notesEnabled, const String& textArg) {
  if (!notesEnabled) {
    return notesDisabled();
  }

  const auto result = prepend(textArg.c_str());
  if (result != Result::Ok) return storageError(result);
  return {200, "application/json", "{\"ok\":true}"};
}

NotesHttpResult handleNotesGetRequest(const bool notesEnabled) {
  if (!notesEnabled) {
    return notesDisabled();
  }

  Notes notes;
  const auto result = load(notes);
  if (result != Result::Ok) return storageError(result);

  JsonDocument response;
  response["ok"] = true;
  response["path"] = kPath;
  JsonArray items = response["items"].to<JsonArray>();
  for (const std::string& note : notes) {
    JsonObject item = items.add<JsonObject>();
    item["text"] = note;
  }

  String json;
  serializeJson(response, json);
  return {200, "application/json", json};
}

NotesHttpResult handleNotesSaveRequest(const bool notesEnabled, const bool hasBody, const String& body) {
  if (!notesEnabled) {
    return notesDisabled();
  }
  if (!hasBody) {
    return {400, "text/plain", "Missing body"};
  }

  JsonDocument request;
  if (deserializeJson(request, body.c_str())) {
    return {400, "text/plain", "Invalid JSON body"};
  }
  if (!request["items"].is<JsonArray>()) {
    return {400, "text/plain", "Missing items array"};
  }

  std::vector<std::string> notes;
  JsonArray items = request["items"].as<JsonArray>();
  for (JsonVariant itemVar : items) {
    std::string text;
    if (itemVar.is<const char*>()) {
      text = normalize(itemVar.as<const char*>());
    } else if (itemVar.is<JsonObject>() && itemVar["text"].is<const char*>()) {
      text = normalize(itemVar["text"].as<std::string>());
    } else {
      return storageError(Result::Invalid);
    }
    if (text.empty()) {
      continue;
    }
    if (text.size() > kMaxNoteLength) return storageError(Result::Invalid);
    notes.push_back(text);
    if (notes.size() > kMaxNotes) return storageError(Result::Full);
  }

  const auto result = save(notes);
  if (result != Result::Ok) return storageError(result);
  return {200, "application/json", "{\"ok\":true,\"path\":\"/notes.txt\"}"};
}

}  // namespace network
