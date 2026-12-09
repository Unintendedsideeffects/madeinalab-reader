#pragma once

#include <I18n.h>

#include <vector>

#include "OpdsServerStore.h"
#include "components/themes/BaseTheme.h"
#include "core/registries/HomeActionRegistry.h"

// The library is one tab strip: Recents | Books | <first OPDS catalog>. Recents and Books
// are MyLibraryActivity's own tabs; the catalog tab is OpdsBookBrowserActivity in library
// mode. Left/Right move between them; there is no separate OPDS entry on Home.
namespace library_tabs {

enum class Tab { Recents = 0, Books = 1, Catalog = 2 };

inline bool hasCatalog() {
  const bool hasServers = !OPDS_STORE.getServers().empty();
  return hasServers && core::HomeActionRegistry::shouldExpose("opds_browser", {hasServers});
}

// Labels point into I18n tables and the OPDS store, both of which outlive a render pass.
inline std::vector<TabInfo> tabs(const Tab active) {
  std::vector<TabInfo> out = {{tr(STR_RECENTS), active == Tab::Recents}, {tr(STR_BOOKS), active == Tab::Books}};
  if (hasCatalog()) {
    const auto& server = OPDS_STORE.getServers().front();
    out.push_back({server.name.empty() ? tr(STR_OPDS_BROWSER) : server.name.c_str(), active == Tab::Catalog});
  }
  return out;
}

}  // namespace library_tabs
