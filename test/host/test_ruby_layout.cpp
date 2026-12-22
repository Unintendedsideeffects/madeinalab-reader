#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalDisplay.h>

#include <memory>
#include <string>
#include <vector>

#include "Epub/ParsedText.h"
#include "Epub/RubyCjkLayoutUtils.h"
#include "Epub/blocks/BlockStyle.h"
#include "Epub/blocks/TextBlock.h"
#if ENABLE_HYPHENATION
#include "Epub/hyphenation/Hyphenator.h"
#endif
#include "doctest/doctest.h"

#ifdef RUBY_TEST_STANDALONE
HalDisplay display;
MockESP ESP;
#endif

namespace {

constexpr int kFontId = 1;  // 10px per codepoint regular, 5px per codepoint SUP/SUB, 6px space

BlockStyle leftAlignedStyle() {
  BlockStyle style;
  style.alignment = CssTextAlign::Left;
  return style;
}

std::vector<std::shared_ptr<TextBlock>> extractAllLines(ParsedText& text, const uint16_t pageWidth,
                                                        const bool includeLastLine = true) {
  GfxRenderer renderer(display);
  std::vector<std::shared_ptr<TextBlock>> lines;
  text.layoutAndExtractLines(
      renderer, kFontId, pageWidth,
      [&](std::shared_ptr<TextBlock> line, uint32_t) { lines.push_back(std::move(line)); }, includeLastLine);
  return lines;
}

// Finds the word across extracted lines and returns its ruby annotation (or empty if absent).
bool findWordRuby(const std::vector<std::shared_ptr<TextBlock>>& lines, const std::string& targetWord,
                  std::string& outRuby) {
  for (const auto& line : lines) {
    const auto& words = line->getWords();
    const auto& rubies = line->getRubyTexts();
    for (size_t i = 0; i < words.size(); ++i) {
      if (words[i] == targetWord) {
        outRuby = i < rubies.size() ? rubies[i] : std::string();
        return true;
      }
    }
  }
  return false;
}

}  // namespace

#if ENABLE_HYPHENATION
TEST_CASE("ParsedText ruby: annotation stays on the right word after a hyphenated word") {
  Hyphenator::setPreferredLanguage("en");

  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/true, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("internationalization", EpdFontFamily::REGULAR);
  const size_t rubyIdx = text.size();
  text.addWord("漢", EpdFontFamily::REGULAR);
  text.setRubyGroupAt(rubyIdx, 1, "かん");
  text.addWord("after", EpdFontFamily::REGULAR);

  // Page width forces "internationalization" (200px) to hyphenate into at least two tokens.
  const auto lines = extractAllLines(text, 100);
  REQUIRE(lines.size() >= 2);

  // Confirm hyphenation actually split the first word into multiple tokens.
  size_t totalWords = 0;
  for (const auto& line : lines) {
    totalWords += line->getWords().size();
  }
  REQUIRE(totalWords > 3);

  std::string rubyOnBase;
  REQUIRE(findWordRuby(lines, "漢", rubyOnBase));
  CHECK(rubyOnBase == "かん");

  // No other word should have inherited the ruby annotation.
  for (const auto& line : lines) {
    const auto& words = line->getWords();
    const auto& rubies = line->getRubyTexts();
    for (size_t i = 0; i < words.size(); ++i) {
      if (words[i] != "漢" && i < rubies.size()) {
        CHECK(rubies[i].empty());
      }
    }
  }
}
#endif

TEST_CASE("ParsedText ruby: annotation survives prefix erasure in a multi-block long paragraph") {
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());

  // Add enough words for multiple lines, ending with a ruby word that stays on the unconsumed last line.
  for (int i = 0; i < 10; ++i) {
    text.addWord("word" + std::to_string(i), EpdFontFamily::REGULAR);
  }
  const size_t carriedRubyIdx = text.size();
  text.addWord("漢", EpdFontFamily::REGULAR);
  text.setRubyGroupAt(carriedRubyIdx, 1, "かん");

  const auto firstBatch = extractAllLines(text, 120, /*includeLastLine=*/false);
  REQUIRE(!firstBatch.empty());
  REQUIRE(text.size() > 0);

  // Add another ruby-annotated word beyond the first extracted block.
  text.addWord("before", EpdFontFamily::REGULAR);
  const size_t secondRubyIdx = text.size();
  text.addWord("字", EpdFontFamily::REGULAR);
  text.setRubyGroupAt(secondRubyIdx, 1, "じ");
  text.addWord("tail", EpdFontFamily::REGULAR);

  const auto secondBatch = extractAllLines(text, 120, /*includeLastLine=*/true);
  REQUIRE(!secondBatch.empty());

  std::string rubyOnCarriedBase;
  REQUIRE(findWordRuby(secondBatch, "漢", rubyOnCarriedBase));
  CHECK(rubyOnCarriedBase == "かん");

  std::string rubyOnSecondBase;
  REQUIRE(findWordRuby(secondBatch, "字", rubyOnSecondBase));
  CHECK(rubyOnSecondBase == "じ");

  for (const auto& line : secondBatch) {
    const auto& words = line->getWords();
    const auto& rubies = line->getRubyTexts();
    for (size_t i = 0; i < words.size(); ++i) {
      if (words[i] != "漢" && words[i] != "字" && i < rubies.size()) {
        CHECK(rubies[i].empty());
      }
    }
  }
}

TEST_CASE("ParsedText ruby: wide ruby at start of line shifts base right to protect left margin") {
  // Base "漢" = 10px, ruby "よみがななが" = 6 * 5px = 30px -> edgeReservation = (30 - 10) / 2 = 10px.
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("漢", EpdFontFamily::REGULAR);
  text.setRubyGroupAt(0, 1, "よみがななが");
  text.addWord("後", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);

  const auto lines = extractAllLines(text, 200);
  REQUIRE(lines.size() == 1);
  REQUIRE(lines[0]->getWords().size() == 2);
  const auto& xpos = lines[0]->getWordXpos();
  // Base word must start at x=10 so its 30px centered ruby starts at x=0 (not -10).
  CHECK(xpos[0] == 10);
  // Next kanji "後" must start after base(10) + rightOverlap(10) = 20 -> x=30.
  CHECK(xpos[1] == 30);
}

TEST_CASE("ParsedText ruby: wide ruby in middle of line reserves width on both sides") {
  // "前" (10px) + "漢" (10px, ruby 30px -> overlap 10px) + "後" (10px)
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("前", EpdFontFamily::REGULAR);
  const size_t rubyIdx = text.size();
  text.addWord("漢", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);
  text.setRubyGroupAt(rubyIdx, 1, "よみがななが");
  text.addWord("後", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);

  const auto lines = extractAllLines(text, 200);
  REQUIRE(lines.size() == 1);
  REQUIRE(lines[0]->getWords().size() == 3);
  const auto& xpos = lines[0]->getWordXpos();
  CHECK(xpos[0] == 0);
  // "前" is CJK ideograph -> full 10px left overhang reserved: 10 + 10 = 20.
  CHECK(xpos[1] == 20);
  // "後" is CJK ideograph -> full 10px right overhang reserved: 20 + 10 + 10 = 40.
  CHECK(xpos[2] == 40);
}

TEST_CASE("ParsedText ruby: wide ruby at end of line wraps when right overhang exceeds margin") {
  // "前" (10px) + "漢" (10px, ruby 30px -> overlap 10px).
  // Without extraEndOffset: width("前")+leftOverlap(10) + width("漢") = 20 + 10 = 30 <= 35 (would fit and overflow
  // right). With extraEndOffset(10): 30 + 10 = 40 > 35 -> must wrap "漢" to the next line.
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("前", EpdFontFamily::REGULAR);
  const size_t rubyIdx = text.size();
  text.addWord("漢", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);
  text.setRubyGroupAt(rubyIdx, 1, "よみがななが");

  const auto lines = extractAllLines(text, 35);
  REQUIRE(lines.size() == 2);
  REQUIRE(lines[0]->getWords().size() == 1);
  CHECK(lines[0]->getWords()[0] == "前");
  REQUIRE(lines[1]->getWords().size() == 1);
  CHECK(lines[1]->getWords()[0] == "漢");
  // On line 2, "漢" is at start of line -> shifted by extraStartOffset=10, right edge = 10+10+10 = 30 <= 35.
  CHECK(lines[1]->getWordXpos()[0] == 10);
}

TEST_CASE("ParsedText ruby: text directly before and after a ruby base lays out with no space") {
  // Ruby is narrow ("か" = 5px <= 10px base), so no overhang reservation is needed;
  // check exact adjacency when attachToPrevious=true is passed across <ruby> and </ruby>.
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("pre", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/false);  // 30px
  const size_t rubyIdx = text.size();
  text.addWord("漢", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);  // 10px
  text.setRubyGroupAt(rubyIdx, 1, "か");
  text.addWord("post", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);  // 40px

  const auto lines = extractAllLines(text, 200);
  REQUIRE(lines.size() == 1);
  REQUIRE(lines[0]->getWords().size() == 3);
  const auto& xpos = lines[0]->getWordXpos();
  CHECK(xpos[0] == 0);
  CHECK(xpos[1] == 30);  // no 6px space before ruby base
  CHECK(xpos[2] == 40);  // no 6px space after ruby base
}

TEST_CASE("ParsedText ruby: guide-reading middle-dot keeps rubyTexts aligned") {
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle(),
                  /*guideReadingEnabled=*/true);
  text.addWord("漢", EpdFontFamily::REGULAR);
  text.setRubyGroupAt(0, 1, "かん");
  text.addWord("next", EpdFontFamily::REGULAR);
  const size_t secondIdx = text.size();
  text.addWord("字", EpdFontFamily::REGULAR);
  // Guide dot was inserted before "字", so "字" is at text.size() - 1.
  REQUIRE(text.size() == secondIdx + 2);
  text.setRubyGroupAt(text.size() - 1, 1, "じ");

  const auto lines = extractAllLines(text, 200);
  REQUIRE(lines.size() == 1);

  std::string ruby1;
  std::string ruby2;
  REQUIRE(findWordRuby(lines, "漢", ruby1));
  REQUIRE(findWordRuby(lines, "字", ruby2));
  CHECK(ruby1 == "かん");
  CHECK(ruby2 == "じ");
}

TEST_CASE("ParsedText ruby: focus-reading word split keeps rubyTexts aligned") {
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/true, leftAlignedStyle());
  text.addWord("漢", EpdFontFamily::REGULAR);
  text.setRubyGroupAt(0, 1, "かん");
  // "reading" splits into bold prefix + regular suffix in ParsedText::addWord.
  text.addWord("reading", EpdFontFamily::REGULAR);
  const size_t secondIdx = text.size();
  text.addWord("字", EpdFontFamily::REGULAR);
  text.setRubyGroupAt(secondIdx, 1, "じ");

  const auto lines = extractAllLines(text, 200);
  REQUIRE(lines.size() == 1);

  std::string ruby1;
  std::string ruby2;
  REQUIRE(findWordRuby(lines, "漢", ruby1));
  REQUIRE(findWordRuby(lines, "字", ruby2));
  CHECK(ruby1 == "かん");
  CHECK(ruby2 == "じ");

  std::string rubyOnReading;
  REQUIRE(findWordRuby(lines, "reading", rubyOnReading));
  CHECK(rubyOnReading.empty());
}

TEST_CASE("RubyCjkLayoutUtils: parser continuation rules before <ruby> and after </ruby>") {
  // "pre<ruby>base<rt>r</rt></ruby>post" — buffered prefix before <ruby>, no whitespace after </ruby>.
  const auto openAfterText = RubyCjkLayoutUtils::onRubyOpen(/*hasBufferedWord=*/true, /*currentContinues=*/false);
  CHECK(openAfterText.flushBuffer);
  CHECK(openAfterText.nextWordContinues);

  // "pre <ruby>..." — whitespace flushed buffer and cleared continuation before <ruby>.
  const auto openAfterSpace = RubyCjkLayoutUtils::onRubyOpen(/*hasBufferedWord=*/false, /*currentContinues=*/false);
  CHECK_FALSE(openAfterSpace.flushBuffer);
  CHECK_FALSE(openAfterSpace.nextWordContinues);

  // "<b>pre</b><ruby>..." — prior inline tag already flushed and set continuation before <ruby>.
  const auto openAfterInline = RubyCjkLayoutUtils::onRubyOpen(/*hasBufferedWord=*/false, /*currentContinues=*/true);
  CHECK_FALSE(openAfterInline.flushBuffer);
  CHECK(openAfterInline.nextWordContinues);

  // "</ruby>post" — after base words were emitted, immediately-following text continues without space.
  const auto closeAfterBase = RubyCjkLayoutUtils::onRubyClose(/*hasBufferedWord=*/false, /*hasPriorWords=*/true);
  CHECK_FALSE(closeAfterBase.flushBuffer);
  CHECK(closeAfterBase.nextWordContinues);

  // "<ruby>base</ruby>post" (malformed ruby without <rt>) — flushes base and continues without space.
  const auto closeWithBufferedBase = RubyCjkLayoutUtils::onRubyClose(/*hasBufferedWord=*/true, /*hasPriorWords=*/false);
  CHECK(closeWithBufferedBase.flushBuffer);
  CHECK(closeWithBufferedBase.nextWordContinues);

  // Mid-paragraph flush guard must suppress splitting while inside <ruby>.
  CHECK_FALSE(RubyCjkLayoutUtils::shouldSplitLongTextBlock(/*inRuby=*/true, 800, 750));
  CHECK(RubyCjkLayoutUtils::shouldSplitLongTextBlock(/*inRuby=*/false, 751, 750));
  CHECK_FALSE(RubyCjkLayoutUtils::shouldSplitLongTextBlock(/*inRuby=*/false, 750, 750));

  // Real whitespace after </ruby> resets continuation in characterData, producing a 6px space.
  ParsedText spaced(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                    /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());
  spaced.addWord("pre", EpdFontFamily::REGULAR, false, false);
  const size_t idx = spaced.size();
  spaced.addWord("漢", EpdFontFamily::REGULAR, false, openAfterSpace.nextWordContinues);
  spaced.setRubyGroupAt(idx, 1, "か");
  // Whitespace after </ruby> clears closeAfterBase.nextWordContinues to false.
  spaced.addWord("post", EpdFontFamily::REGULAR, false, false);

  const auto lines = extractAllLines(spaced, 200);
  REQUIRE(lines.size() == 1);
  const auto& xpos = lines[0]->getWordXpos();
  REQUIRE(xpos.size() == 3);
  CHECK(xpos[0] == 0);
  CHECK(xpos[1] == 36);  // 30px + 6px space
  CHECK(xpos[2] == 52);  // 36px + 10px + 6px space
}

TEST_CASE("ParsedText ruby: adjacent wide ruby groups reserve combined collision without double-counting") {
  // Two adjacent kanji each 10px with 30px ruby (overlap = 10px each).
  // Group 0: x=10 (extraStartOffset=10), ruby spans [0, 30].
  // Group 1: x=40 (10 + 10 base + 10 rightOverlap + 10 leftOverlap), ruby spans [30, 60].
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("漢", EpdFontFamily::REGULAR);
  text.setRubyGroupAt(0, 1, "よみがななが");
  text.addWord("字", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);
  text.setRubyGroupAt(1, 1, "よみがななが");

  const auto lines = extractAllLines(text, 200);
  REQUIRE(lines.size() == 1);
  REQUIRE(lines[0]->getWords().size() == 2);
  const auto& xpos = lines[0]->getWordXpos();
  CHECK(xpos[0] == 10);
  CHECK(xpos[1] == 40);
}

TEST_CASE("ParsedText ruby: non-ideograph neighbor absorbs half its width of ruby overhang") {
  // "あ" (10px hiragana, not ideograph) + "漢" (10px, ruby 30px -> overlap 10px) + "い" (10px hiragana)
  // reservedAdjacentOverlap(10, 10, false) = 10 - 5 = 5px on each side.
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("あ", EpdFontFamily::REGULAR);
  text.addWord("漢", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);
  text.setRubyGroupAt(1, 1, "よみがななが");
  text.addWord("い", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);

  const auto lines = extractAllLines(text, 200);
  REQUIRE(lines.size() == 1);
  REQUIRE(lines[0]->getWords().size() == 3);
  const auto& xpos = lines[0]->getWordXpos();
  CHECK(xpos[0] == 0);
  CHECK(xpos[1] == 15);  // 10 + 5
  CHECK(xpos[2] == 30);  // 15 + 10 + 5
}

#if ENABLE_HYPHENATION
TEST_CASE("ParsedText ruby: wide ruby at end of line also wraps under hyphenation layout") {
  Hyphenator::setPreferredLanguage("en");

  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/true, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("前", EpdFontFamily::REGULAR);
  const size_t rubyIdx = text.size();
  text.addWord("漢", EpdFontFamily::REGULAR, false, /*attachToPrevious=*/true);
  text.setRubyGroupAt(rubyIdx, 1, "よみがななが");

  const auto lines = extractAllLines(text, 35);
  REQUIRE(lines.size() == 2);
  REQUIRE(lines[0]->getWords().size() == 1);
  CHECK(lines[0]->getWords()[0] == "前");
  REQUIRE(lines[1]->getWords().size() == 1);
  CHECK(lines[1]->getWords()[0] == "漢");
  CHECK(lines[1]->getWordXpos()[0] == 10);
}
#endif

TEST_CASE("ParsedText ruby: paragraph without ruby text is unaffected") {
  ParsedText text(/*extraParagraphSpacing=*/true, /*forceParagraphIndents=*/false,
                  /*hyphenationEnabled=*/false, /*focusReadingEnabled=*/false, leftAlignedStyle());
  text.addWord("alpha", EpdFontFamily::REGULAR);  // 50px
  text.addWord("beta", EpdFontFamily::REGULAR);   // 40px
  text.addWord("gamma", EpdFontFamily::REGULAR);  // 50px

  const auto lines = extractAllLines(text, 100);
  REQUIRE(lines.size() == 2);
  REQUIRE(lines[0]->getWords().size() == 2);
  CHECK(lines[0]->getWordXpos()[0] == 0);
  CHECK(lines[0]->getWordXpos()[1] == 56);
  CHECK(lines[0]->getRubyTexts().empty());
  REQUIRE(lines[1]->getWords().size() == 1);
  CHECK(lines[1]->getWordXpos()[0] == 0);
  CHECK(lines[1]->getRubyTexts().empty());
}
