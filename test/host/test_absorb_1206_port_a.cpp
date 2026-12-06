#include <string>
#include <vector>

#include "CssParser.h"
#include "Epub/ParsedText.h"
#include "doctest/doctest.h"
#include "test/mock/Arduino.h"
#include "test/mock/HalStorage.h"

namespace {

void loadSheet(CssParser& parser, const char* path, const std::string& css) {
  Storage.reset();
  HalFile out;
  REQUIRE(Storage.openFileForWrite("TEST", path, out));
  REQUIRE(out.write(reinterpret_cast<const uint8_t*>(css.data()), css.size()) == css.size());
  out.close();
  HalFile in;
  REQUIRE(Storage.openFileForRead("TEST", path, in));
  REQUIRE(parser.loadFromStream(in) == CssParser::ParseResult::Complete);
}

}  // namespace

// Absorbed from upstream 06a045b47: selectors kept their source case while lookups were lowercased,
// so mixed-case class rules (typically drop caps) never applied.
TEST_CASE("CssParser matches mixed-case selectors case-insensitively") {
  CssParser parser;
  loadSheet(parser, "/mixed.css",
            ".DropCap { font-weight: bold; }\n"
            "P.Intro { text-align: center; }\n"
            "DIV .Note { font-style: italic; }\n");

  const CssStyle dropCap = parser.resolveStyle("span", "Other dropcap");
  CHECK(dropCap.hasFontWeight());
  CHECK(dropCap.fontWeight == CssFontWeight::Bold);

  const CssStyle sameCase = parser.resolveStyle("span", "DropCap");
  CHECK(sameCase.hasFontWeight());

  const CssStyle intro = parser.resolveStyle("p", "INTRO");
  CHECK(intro.hasTextAlign());
  CHECK(intro.textAlign == CssTextAlign::Center);

  const std::vector<CssAncestorEntry> ancestors = {{0, "div", ""}};
  const CssStyle note = parser.resolveStyle("p", "note", ancestors);
  CHECK(note.hasFontStyle());
  CHECK(note.fontStyle == CssFontStyle::Italic);

  CHECK_FALSE(parser.resolveStyle("p", "dropcaps").hasFontWeight());
}

// Absorbed from upstream dbfaf99ee + 2e9d3ba9d: auto/vh/vw image dimensions, contain fitting.
TEST_CASE("CSS image width/height parse auto and viewport units") {
  const CssStyle autoHeight = CssParser::parseInlineStyle("width: 100%; height: auto");
  CHECK(autoHeight.hasImageWidth());
  CHECK_FALSE(autoHeight.hasImageHeight());
  CHECK(autoHeight.defined.imageHeight);

  const CssStyle viewport = CssParser::parseInlineStyle("height: 50vh; width: 25VW !important");
  REQUIRE(viewport.hasImageHeight());
  REQUIRE(viewport.hasImageWidth());
  CHECK(viewport.imageHeight.unit == CssUnit::ViewportHeight);
  CHECK(viewport.imageWidth.unit == CssUnit::ViewportWidth);
  CHECK(viewport.imageHeight.toImagePixels(10.0f, 0.0f, 480.0f, 800.0f) == doctest::Approx(400.0f));
  CHECK(viewport.imageWidth.toImagePixels(10.0f, 0.0f, 480.0f, 800.0f) == doctest::Approx(120.0f));

  // An explicit auto overrides an earlier length in the cascade.
  CssStyle cascaded = CssParser::parseInlineStyle("height: 300px");
  cascaded.applyOver(CssParser::parseInlineStyle("height: auto"));
  CHECK_FALSE(cascaded.hasImageHeight());

  // Viewport units stay image-only; other lengths keep treating them as plain numbers.
  CHECK(CssParser::parseInlineStyle("margin-left: 5vh").marginLeft.unit == CssUnit::Pixels);
}

TEST_CASE("resolveCssImageBox sizes images inside the CSS box without stretching") {
  constexpr int container = 480;
  constexpr int vw = 480;
  constexpr int vh = 800;
  CssImageBox box;

  // No usable CSS dimension: caller falls back to intrinsic fitting.
  CHECK_FALSE(resolveCssImageBox(CssParser::parseInlineStyle("height: auto"), 600, 400, 10.0f, container, vw, vh, box));
  CHECK_FALSE(resolveCssImageBox(CssParser::parseInlineStyle("width: 50%"), 0, 400, 10.0f, container, vw, vh, box));

  // Width only, auto height: height follows the artwork.
  REQUIRE(resolveCssImageBox(CssParser::parseInlineStyle("width: 100%; height: auto"), 1000, 1500, 10.0f, container, vw,
                             vh, box));
  CHECK(box.width == 480);
  CHECK(box.height == 720);

  // Height in vh, width derived then clamped to the container.
  REQUIRE(resolveCssImageBox(CssParser::parseInlineStyle("height: 50vh"), 600, 400, 10.0f, container, vw, vh, box));
  CHECK(box.width == 480);
  CHECK(box.height == 320);

  // Both dimensions form a box; a landscape image is fit inside it, not stretched to it.
  REQUIRE(resolveCssImageBox(CssParser::parseInlineStyle("width: 100%; height: 100%"), 600, 400, 10.0f, container, vw,
                             vh, box));
  CHECK(box.width == 480);
  CHECK(box.height == 320);

  // Portrait art in a wide box is limited by height.
  REQUIRE(resolveCssImageBox(CssParser::parseInlineStyle("width: 400px; height: 100px"), 200, 400, 10.0f, container, vw,
                             vh, box));
  CHECK(box.width == 50);
  CHECK(box.height == 100);

  // Huge publisher lengths clamp to the page.
  REQUIRE(
      resolveCssImageBox(CssParser::parseInlineStyle("width: 99999999px"), 100, 100, 10.0f, container, vw, vh, box));
  CHECK(box.width == 480);
  CHECK(box.height == 480);
}

// Absorbed from upstream 48f68215c.
TEST_CASE("FocusReading::boldPrefixLength bolds half the word, short words one codepoint") {
  CHECK(FocusReading::boldPrefixLength(0) == 0);
  CHECK(FocusReading::boldPrefixLength(1) == 1);
  CHECK(FocusReading::boldPrefixLength(3) == 1);
  CHECK(FocusReading::boldPrefixLength(4) == 2);
  CHECK(FocusReading::boldPrefixLength(5) == 3);
  CHECK(FocusReading::boldPrefixLength(7) == 4);
  CHECK(FocusReading::boldPrefixLength(17) == 9);
  CHECK(FocusReading::boldPrefixLength(40) == 9);
}
