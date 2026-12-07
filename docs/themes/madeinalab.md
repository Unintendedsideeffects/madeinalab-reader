# MADEINALAB Flagship Theme

`MADEINALAB` (`CrossPointSettings::UI_THEME::MADEINALAB == 3`) is the default UI theme for the Xteink X4 (480×800 portrait, 1-bit monochrome e-ink with four physical bottom buttons and two physical right-side buttons). It inherits directly from `BaseTheme` and replaces the previous Lyra-derived theme with zero shared layout, chrome, or icon geometry.

## Design Point of View

The theme treats the device as a precision paper instrument rather than a touch phone. Every screen follows a single Swiss editorial grid combined with industrial instrument markings:

- **Strict 1-bit ink discipline.** Chrome, menus, lists, tabs, keyboards, and dialogs use only solid black ink and white paper—never dithered gray fills (`Color::LightGray` / `Color::DarkGray`). Dithered gray pills blur on 1-bit panels and leave residual ghosting during partial refreshes.
- **Sharp 90° geometry.** Corner radius is `0` across the entire interface. Structure comes from line-weight hierarchy (`2px` primary rules, `1px` secondary hairlines) rather than rounded containers.
- **Physical elevation via solid drop shadows.** Modals and toast popups separate from underlying pages using a `2px` black border and a `4px × 4px` solid black bottom-right offset shadow.
- **Zero duplicate chrome.** When the global status bar is enabled, Home and sub-screens do not repeat the clock or draw empty battery-bar padding above titles.
- **Zero extra heap and zero new font assets.** All covers sit in static positions so `HomeActivity` PackBits cover caching works unchanged; all typography uses the three shipped UI fonts (`UI_12_FONT_ID`, `UI_10_FONT_ID`, `SMALL_FONT_ID`); all icons are drawn as orientation-safe geometric vector primitives.

## Grid and Spacing

The layout uses a `4px` base unit and a `20px` outer margin (`contentSidePadding = 20`), giving a `440px` content measure on the 480px portrait canvas:

| Element | Dimension | Notes |
| --- | --- | --- |
| Status bar horizontal margin | `17px` (+ `3px` overlay pad = `20px`) | Aligns status bar edges with `contentSidePadding` |
| Status bar height | `28px` (+ `2px` top bezel boost) | Compact top band with crisp `1px` bottom rule |
| Screen header (`headerHeight`) | `46px` | Eliminates legacy `40px` dead battery-bar gap |
| Tab bar (`tabBarHeight`) | `38px` | Full-width ruled strip with `2px` bottom rule |
| Standard list row (`listRowHeight`) | `38px` | Single-line settings and files |
| Subtitle list row (`listWithSubtitleRowHeight`) | `58px` | Two-line books/libraries with distinct type sizes |
| Home menu row (`menuRowHeight`) | `46px` | Ruled ledger rows (`menuSpacing = 0`) |
| Bottom button rail (`buttonHintsHeight`) | `38px` | Four hardware-aligned slots |
| Side button rail (`sideButtonHintsWidth`) | `22px` | Compact right-edge mechanical strip |

All layout math derives from the incoming `Rect` and `renderer.getScreenWidth()` / `getScreenHeight()` so landscape orientations and X3 panels (`528×792`) scale without hardcoded 480×800 assumptions.

## Type Scale

Only shipped firmware fonts are used:

- **Display / Screen Title (`UI_12_FONT_ID`, BOLD):** Screen headers, Hero book title on Home, popup modal header, primary keyboard glyphs.
- **Primary UI (`UI_10_FONT_ID`, BOLD / REGULAR):** Active list rows, Home ledger menu labels, tab labels, option popup rows, bottom button hints, Hero author line.
- **Secondary / Structural (`SMALL_FONT_ID`, BOLD / REGULAR):** List subtitles (author names, file metadata), section divider labels, book index stamps (`01`–`04`), progress percentages, keyboard secondary legends, status bar text.

Separating list titles (`UI_10_FONT_ID`) from subtitles (`SMALL_FONT_ID`) creates clear two-level scanning without wasting row height.

## Selection and Focus Language

Because the device has no touch screen, focus must be unmistakable at a glance and distinguish which region responds to Confirm:

- **Lists and Home menu:** Selected rows render as a full-width solid black inverted bar with a `3px` white inner left detent rail (`x + 4`), inverted white text, and inverted white geometric icons. Setting values on focused rows render inside crisp white-bordered rectangular value frames.
- **Tab bars:** When focus is inside the tab bar, the active tab renders as a solid black inverted block with white bold text. When focus moves into the list below, the active tab drops to bold black text anchored by a `3px` solid black bottom bar. Users can tell immediately whether Confirm switches tabs or opens a row.
- **Section dividers (`isHeader`, `drawSubHeader`):** Non-selectable headings render with a `4px × 10px` solid black index block, crisp `SMALL_FONT_ID` bold label, and a `1px` horizontal rule extending to the right margin—replacing low-contrast dithered gray labels.
- **Scroll bars:** A `1px` right-edge track with a `4px` solid black thumb placed inside the right margin.
- **Popups and option dialogs:** Elevated `2px` black frame with a `4px` solid black bottom-right drop shadow. Option dialogs use a solid black inverted title bar with white bold text and solid black inverted option selection with a `3px` white left detent. Toast popups reserve an explicit bottom progress track so `fillPopupProgress` never collides with text descenders.
- **Keyboard and text field:** Text fields render inside a full `2px` architectural input frame (with a `4px` left focus bar in cursor mode) rather than a lone floating line. Every normal key sits in a crisp `1px` hairline keycap cell so the grid reads as physical keys; special keys (`shift`, `#@!`, `Space`, `Del`, `OK`) carry a heavier bottom-weighted `2px` frame; the selected key inverts to solid black with white glyph and corner detent. Secondary legends sit top-right with guaranteed clearance from the primary glyph.

## Home Screen Architecture

Home uses `HomeNavigationMode::CoverGridDualFocus` with `homeRecentBooksCount = 4`, `homeCoverGridColumns = 4`, and `homeCoverGridRows = 1`:

1. **Hero Monograph Card (Book 0):** Full-width (`440px`) featured card at the top of the shelf. The left well displays the active book cover in true portrait proportions (`homeCoverHeight = 200`, baked once). The right column displays the `01 / N` index stamp, up to three lines of wrapped bold title (`UI_12_FONT_ID`) without single-line truncation, a `24px × 2px` accent rule, the author name (`UI_10_FONT_ID`), and a ruled reading progress gauge when progress data is available.
2. **Three-Slot Specimen Shelf (Books 1–3):** Directly below the Hero card, three equal columns (`138px` wide, `13px` gutters) display the next three recent books in portrait cover wells with `02`–`04` index stamps and two-line wrapped titles underneath.
3. **Coverless Monograph Fallback:** Books without cover art render as clean architectural monograph covers—a crisp `1px` frame, a solid `10px` black left spine band, horizontal index rules, and bold typographic monogram/title—rather than solid black blocks.
4. **Editorial Empty State:** When no recent books exist, Home renders a framed geometric open-book blueprint illustration with `STR_NO_OPEN_BOOK` and `STR_START_READING` above the menu.
5. **System Ledger Menu:** Separated from the shelf by a `2px` rule, menu items (`Books`, `Extras`, `File Transfer`, `Settings`, and enabled extensions) render as crisp `46px` ruled ledger rows with geometric icons and right chevrons.

Navigation with physical buttons:
- `Left` / `Right` cycles smoothly across books `01 → 02 → 03 → 04`.
- A single `Down` press from any book enters the System Ledger Menu (`Books` focused); `Up` from the first menu row returns directly to the shelf.
- Because all four cover slots occupy fixed screen rectangles, `HomeActivity::storeCoverBuffer()` snapshots the rendered covers once into its PackBits buffer, avoiding SD re-reads and adding zero heap overhead.

## Physical Button Rails and Battery Gauge

- **Bottom button rail:** Separated by a `1px` full-width top rule. Four slots align directly over the X4 (and X3) physical bottom buttons. Active buttons render a `2px` top registration tick over their label; empty button slots remain blank white paper with no empty frame stub.
- **Side button rail:** A compact `22px` mechanical notch bar pinned to the right edge, positioned cleanly below keyboard help text and clear of the right-most key column.
- **Battery gauge:** Sharp rectangular cell with four discrete charge segments (`25%` steps) and an inverted lightning bolt while charging, shared by the global status bar and reader status bar.

## Geometric Vector Icons

`MadeInALabTheme` draws all `UIIcon` entries (`Folder`, `Book`, `Text`, `Image`, `File`, `Recent`, `Settings`, `Transfer`, `Library`, `Wifi`, `Hotspot`, `Calendar`, `Bookmark`) using pure 1-bit `drawLine` / `drawRect` / `fillRect` primitives at `18px–20px`:

- Matches the theme's `1px` / `2px` stroke weight everywhere.
- Inverts cleanly to white-on-black inside solid black selected rows (`bool fg = !selected`).
- Respects all four screen orientations (`GfxRenderer::drawIcon` assumes portrait bitmaps).
- Adds zero bitmap asset bloat to flash.
