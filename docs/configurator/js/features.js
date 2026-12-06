/* MADEINALAB Configurator — Section 02: Feature inventory, origin filter, search, hierarchy, UI languages */

import {
  CATEGORIES,
  FEATURE_NAMES,
  FONT_FEATURES,
  ORIGIN_META,
  ORIGIN_ORDER,
} from "./catalog.js";
import { formatFeatureSize, formatRowSize, getUiLanguages } from "./budget.js";
import { getMissingParents } from "./state.js";

function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text != null) node.textContent = text;
  return node;
}

function getItemOrigin(item) {
  if (item.id && FEATURES[item.id] && FEATURES[item.id].origin) {
    return FEATURES[item.id].origin;
  }
  return item.origin || "crosspoint";
}

function collectFeatureIds(cat) {
  const ids = [];
  for (const item of cat.items) {
    if (item.id && FEATURES[item.id]) ids.push(item.id);
    for (const child of item.children || []) {
      if (child.id && FEATURES[child.id]) ids.push(child.id);
    }
  }
  return ids;
}

function makeBadges(item) {
  const badges = [];
  const origin = getItemOrigin(item);
  const originInfo = ORIGIN_META[origin];
  if (originInfo) {
    badges.push({ label: originInfo.label, cls: `chip chip-origin chip-origin-${origin}` });
  }
  if (item.wip) badges.push({ label: "WIP", cls: "chip" });
  if (item.alwaysOn) badges.push({ label: "Always on", cls: "chip chip-muted" });
  return badges;
}

export function initFeatures({
  store,
  navRoot,
  groupsRoot,
  originFilterRoot,
  searchInput,
  searchClear,
  searchStatus,
  noFontBanner,
  onHoverFeature,
}) {
  let activeCategory = "all";
  let activeOrigin = "all";
  let query = "";

  const rowRefs = new Map();
  const coupledRefs = [];
  const catNavButtons = new Map();
  const originButtons = new Map();
  const catGroupEls = new Map();
  const langToggleRefs = new Map();

  function countItemsByOrigin() {
    const counts = { all: 0, crosspoint: 0, crossink: 0, "cpr-vortex": 0, madeinalab: 0 };
    for (const cat of CATEGORIES) {
      if (cat.isLanguages) continue;
      for (const item of cat.items) {
        const o = getItemOrigin(item);
        counts.all += 1;
        if (counts[o] !== undefined) counts[o] += 1;
        for (const child of item.children || []) {
          const co = getItemOrigin(child);
          counts.all += 1;
          if (counts[co] !== undefined) counts[co] += 1;
        }
      }
    }
    return counts;
  }

  function buildOriginFilter() {
    if (!originFilterRoot) return;
    originFilterRoot.textContent = "";
    const counts = countItemsByOrigin();
    for (const originId of ORIGIN_ORDER) {
      const meta = ORIGIN_META[originId];
      if (!meta) continue;
      const btn = el("button", "origin-filter-btn" + (originId === "all" ? " is-active" : ""));
      btn.type = "button";
      btn.dataset.originFilter = originId;
      btn.setAttribute("aria-pressed", originId === "all" ? "true" : "false");
      btn.appendChild(el("span", null, meta.label));
      btn.appendChild(el("span", "origin-filter-count", String(counts[originId] ?? 0)));
      btn.addEventListener("click", () => selectOrigin(originId));
      originFilterRoot.appendChild(btn);
      originButtons.set(originId, btn);
    }
  }

  function selectOrigin(originId) {
    activeOrigin = originId;
    for (const [id, btn] of originButtons.entries()) {
      btn.classList.toggle("is-active", id === originId);
      btn.setAttribute("aria-pressed", id === originId ? "true" : "false");
    }
    applyVisibility();
  }

  function buildNav() {
    navRoot.textContent = "";
    const allBtn = el("button", "cat-nav-btn is-active");
    allBtn.type = "button";
    allBtn.dataset.cat = "all";
    allBtn.appendChild(el("span", null, "All categories"));
    const allCount = el("span", "cat-nav-count", "");
    allBtn.appendChild(allCount);
    allBtn.addEventListener("click", () => selectCategory("all"));
    navRoot.appendChild(allBtn);
    catNavButtons.set("all", { btn: allBtn, countEl: allCount });

    for (const cat of CATEGORIES) {
      const btn = el("button", "cat-nav-btn");
      btn.type = "button";
      btn.dataset.cat = cat.id;
      btn.appendChild(el("span", null, cat.title));
      const countEl = el("span", "cat-nav-count", "");
      btn.appendChild(countEl);
      btn.addEventListener("click", () => selectCategory(cat.id));
      navRoot.appendChild(btn);
      catNavButtons.set(cat.id, { btn, countEl });
    }
  }

  function selectCategory(catId) {
    activeCategory = catId;
    for (const [id, ref] of catNavButtons.entries()) {
      ref.btn.classList.toggle("is-active", id === catId);
      ref.btn.setAttribute("aria-pressed", id === catId ? "true" : "false");
    }
    applyVisibility();
  }

  function createFeatureRow(item, { isChild = false, isLastChild = false } = {}) {
    const row = el("div", "feature-row" + (isChild ? " is-child" : "") + (isLastChild ? " is-child-last" : ""));
    const origin = getItemOrigin(item);
    row.dataset.origin = origin;
    if (item.id) row.dataset.feature = item.id;
    if (item.staticId) row.dataset.staticFeature = item.staticId;
    if (item.disabled) row.classList.add("is-disabled-static");

    const main = el("div", "feature-row-main");
    const titleLine = el("div", "feature-row-titleline");
    const nameId = `feat-name-${item.id || item.staticId}`;
    const nameEl = el("span", "feature-name", item.name);
    nameEl.id = nameId;
    titleLine.appendChild(nameEl);

    for (const b of makeBadges(item)) {
      titleLine.appendChild(el("span", b.cls, b.label));
    }
    main.appendChild(titleLine);

    if (item.desc) {
      main.appendChild(el("p", "feature-desc", item.desc));
    }

    const reasonEl = el("div", "feature-reason", item.reason || "");
    if (!item.reason) reasonEl.hidden = true;
    main.appendChild(reasonEl);

    const right = el("div", "feature-row-right");
    const hasFeatureEntry = Boolean(item.id && FEATURES[item.id]);
    const sizeKb = hasFeatureEntry ? FEATURES[item.id].sizeKb : 0;
    const sizeText = formatRowSize(sizeKb, {
      alwaysOn: Boolean(item.alwaysOn),
      coupled: Boolean(item.coupledTo && !hasFeatureEntry),
      unavailable: Boolean(item.disabled && !hasFeatureEntry),
    });
    right.appendChild(el("span", "feature-size", sizeText));

    const hit = el("span", "switch-hit");
    const toggle = el("button", "switch");
    toggle.type = "button";
    toggle.setAttribute("role", "switch");
    toggle.setAttribute("aria-labelledby", nameId);

    if (item.alwaysOn) {
      toggle.setAttribute("aria-checked", "true");
      toggle.dataset.alwaysOn = "true";
      toggle.disabled = true;
    } else if (item.disabled) {
      toggle.setAttribute("aria-checked", "false");
      toggle.disabled = true;
    } else if (item.coupledTo) {
      toggle.setAttribute("aria-checked", "false");
      toggle.disabled = true;
      coupledRefs.push({ row, toggle, reasonEl, coupledTo: item.coupledTo, baseReason: item.reason || "" });
    } else if (item.id) {
      toggle.setAttribute("aria-checked", "false");
      toggle.addEventListener("click", () => {
        if (toggle.disabled) return;
        const current = toggle.getAttribute("aria-checked") === "true";
        store.toggleFeature(item.id, !current);
      });
      rowRefs.set(item.id, { row, toggle, reasonEl, item });
    }

    hit.appendChild(toggle);
    right.appendChild(hit);

    row.appendChild(main);
    row.appendChild(right);

    const hintKey = item.id || item.staticId;
    if (hintKey && onHoverFeature) {
      row.addEventListener("mouseenter", () => onHoverFeature(hintKey));
      toggle.addEventListener("focus", () => onHoverFeature(hintKey));
    }

    const originLabel = ORIGIN_META[origin]?.label || "";
    const searchBlob = `${item.name} ${item.desc || ""} ${item.id || item.staticId || ""} ${originLabel}`.toLowerCase();
    row.dataset.search = searchBlob;

    return row;
  }

  function buildGroups() {
    groupsRoot.textContent = "";
    for (const cat of CATEGORIES) {
      const section = el("section", "feature-group");
      section.dataset.catGroup = cat.id;

      const head = el("div", "feature-group-head");
      head.appendChild(el("h3", null, cat.title));
      const statsEl = el("span", "feature-group-stats", "");
      head.appendChild(statsEl);
      section.appendChild(head);

      const list = el("div", "feature-list");
      const entryNodes = [];

      if (cat.isLanguages) {
        const notice = el("div", "feature-row");
        const noticeMain = el("div", "feature-row-main");
        noticeMain.appendChild(
          el(
            "p",
            "feature-desc",
            "English is always compiled in. Disable unused UI languages to reclaim flash space for extra fonts or features."
          )
        );
        notice.appendChild(noticeMain);
        const btnWrap = el("div", "btn-row");
        const allBtn = el("button", "btn btn-sm", "Select all");
        allBtn.type = "button";
        allBtn.addEventListener("click", () => {
          store.setLanguages(getUiLanguages().map((l) => l.code));
        });
        const enBtn = el("button", "btn btn-sm", "English only");
        enBtn.type = "button";
        enBtn.addEventListener("click", () => store.setLanguages(["EN"]));
        btnWrap.appendChild(allBtn);
        btnWrap.appendChild(enBtn);
        notice.appendChild(btnWrap);
        list.appendChild(notice);

        const gridWrap = el("div", "lang-grid-wrap");
        const grid = el("div", "lang-grid");
        for (const lang of getUiLanguages()) {
          const card = el("div", "lang-card");
          card.dataset.search = `${lang.code} ${lang.name}`.toLowerCase();
          const info = el("div", "lang-info");
          info.appendChild(el("span", "lang-name", lang.name));
          const kb = (lang.sizeBytes / 1024).toFixed(1);
          info.appendChild(el("span", "lang-meta", `${lang.code} · ${lang.alwaysOn ? "Required" : `${kb} KB`}`));
          card.appendChild(info);

          const toggle = el("button", "switch");
          toggle.type = "button";
          toggle.setAttribute("role", "switch");
          toggle.setAttribute("aria-label", `${lang.name} UI language`);
          if (lang.alwaysOn) {
            toggle.setAttribute("aria-checked", "true");
            toggle.dataset.alwaysOn = "true";
            toggle.disabled = true;
          } else {
            toggle.setAttribute("aria-checked", "true");
            toggle.addEventListener("click", () => {
              const on = toggle.getAttribute("aria-checked") === "true";
              store.toggleLanguage(lang.code, !on);
            });
          }
          langToggleRefs.set(lang.code, toggle);
          card.appendChild(toggle);
          grid.appendChild(card);
          entryNodes.push({ parentEl: card, parentOrigin: "crosspoint", children: [] });
        }
        gridWrap.appendChild(grid);
        list.appendChild(gridWrap);
      } else {
        for (const item of cat.items) {
          const parentRow = createFeatureRow(item, { isChild: false });
          list.appendChild(parentRow);
          const childNodes = [];
          const children = item.children || [];
          children.forEach((child, idx) => {
            const childRow = createFeatureRow(child, {
              isChild: true,
              isLastChild: idx === children.length - 1,
            });
            list.appendChild(childRow);
            childNodes.push(childRow);
          });
          entryNodes.push({ parentEl: parentRow, parentOrigin: getItemOrigin(item), children: childNodes });
        }
      }

      section.appendChild(list);
      groupsRoot.appendChild(section);
      catGroupEls.set(cat.id, { section, statsEl, entryNodes, isLanguages: Boolean(cat.isLanguages) });
    }
  }

  function applyVisibility() {
    const q = query.trim().toLowerCase();
    const filteringOrigin = activeOrigin !== "all";
    let matchedRows = 0;

    for (const [catId, group] of catGroupEls.entries()) {
      const catAllowed = activeCategory === "all" || activeCategory === catId;

      // When filtering by a specific origin, hide the UI Languages section unless explicitly selected
      if (group.isLanguages && filteringOrigin && activeCategory !== "languages") {
        group.section.hidden = true;
        continue;
      }

      if (!catAllowed && !q) {
        group.section.hidden = true;
        continue;
      }

      let groupMatches = 0;
      for (const entry of group.entryNodes) {
        const parentOriginOk = !filteringOrigin || group.isLanguages || entry.parentEl.dataset.origin === activeOrigin;
        const parentQueryOk = !q || (entry.parentEl.dataset.search || "").includes(q);
        const parentMatches = parentOriginOk && parentQueryOk;

        let anyChildMatches = false;
        for (const childEl of entry.children) {
          const childOriginOk = !filteringOrigin || childEl.dataset.origin === activeOrigin;
          const childQueryOk = !q || (childEl.dataset.search || "").includes(q);
          const cm = childOriginOk && childQueryOk;
          childEl.hidden = !cm;
          if (cm) {
            anyChildMatches = true;
            groupMatches += 1;
          }
        }

        // Keep parent visible as context when a child matches the filter
        const showParent = parentMatches || anyChildMatches;
        entry.parentEl.hidden = !showParent;
        entry.parentEl.classList.toggle("is-context-parent", !parentMatches && anyChildMatches);
        if (parentMatches) groupMatches += 1;
      }

      group.section.hidden = groupMatches === 0;
      matchedRows += groupMatches;
    }

    if (searchClear) searchClear.hidden = !q;
    if (searchStatus) {
      if (q || filteringOrigin) {
        const parts = [];
        if (filteringOrigin) parts.push(`origin: ${ORIGIN_META[activeOrigin]?.label || activeOrigin}`);
        if (q) parts.push(`"${query.trim()}"`);
        searchStatus.textContent = `${matchedRows} matching ${matchedRows === 1 ? "item" : "items"} (${parts.join(" · ")})`;
        searchStatus.hidden = false;
      } else {
        searchStatus.hidden = true;
      }
    }
  }

  function sync(snapshot) {
    const { selections, selectedLanguages } = snapshot;

    for (const [id, ref] of rowRefs.entries()) {
      const checked = Boolean(selections[id]);
      const missingInfo = getMissingParents(id, selections);
      const blocked = Boolean(missingInfo);

      ref.toggle.setAttribute("aria-checked", checked ? "true" : "false");
      ref.toggle.disabled = blocked;
      ref.row.classList.toggle("is-blocked", blocked);

      if (blocked) {
        let msg = "";
        if (missingInfo.kind === "any") {
          msg = `Needs ${ref.item.anyParentLabel || "a parent feature"}`;
        } else {
          const names = missingInfo.missing.map((fid) => FEATURE_NAMES.get(fid) || fid);
          msg = `Needs ${names.join(" + ")}`;
        }
        ref.reasonEl.textContent = msg;
        ref.reasonEl.hidden = false;
      } else if (ref.item.reason) {
        ref.reasonEl.textContent = ref.item.reason;
        ref.reasonEl.hidden = false;
      } else {
        ref.reasonEl.textContent = "";
        ref.reasonEl.hidden = true;
      }
    }

    for (const c of coupledRefs) {
      const parentOn = Boolean(selections[c.coupledTo]);
      c.toggle.setAttribute("aria-checked", parentOn ? "true" : "false");
      c.toggle.dataset.alwaysOn = parentOn ? "true" : "false";
      c.row.classList.toggle("is-blocked", !parentOn);
      c.reasonEl.textContent = parentOn
        ? c.baseReason
        : `Needs ${FEATURE_NAMES.get(c.coupledTo) || c.coupledTo}`;
      c.reasonEl.hidden = false;
    }

    for (const [code, toggle] of langToggleRefs.entries()) {
      if (code === "EN") continue;
      toggle.setAttribute("aria-checked", selectedLanguages.has(code) ? "true" : "false");
    }

    let totalEnabled = 0;
    let totalCount = 0;
    const langs = getUiLanguages();

    for (const cat of CATEGORIES) {
      const navRef = catNavButtons.get(cat.id);
      const groupRef = catGroupEls.get(cat.id);
      if (cat.isLanguages) {
        const count = selectedLanguages.size;
        const total = langs.length;
        if (navRef) navRef.countEl.textContent = `${count} of ${total}`;
        if (groupRef) groupRef.statsEl.textContent = `${count} of ${total} on`;
        continue;
      }
      const ids = collectFeatureIds(cat);
      const onCount = ids.filter((id) => selections[id]).length;
      const kb = ids.reduce((sum, id) => sum + (selections[id] && FEATURES[id] ? FEATURES[id].sizeKb : 0), 0);
      totalEnabled += onCount;
      totalCount += ids.length;
      if (ids.length > 0) {
        if (navRef) navRef.countEl.textContent = `${onCount} of ${ids.length}`;
        if (groupRef) {
          const sizeLabel = kb > 0 ? ` · ${formatFeatureSize(kb)}` : "";
          groupRef.statsEl.textContent = `${onCount} of ${ids.length} on${sizeLabel}`;
        }
      } else {
        const staticCount = cat.items.length;
        if (navRef) navRef.countEl.textContent = `${staticCount} built-in`;
        if (groupRef) groupRef.statsEl.textContent = `${staticCount} built-in`;
      }
    }

    const allNav = catNavButtons.get("all");
    if (allNav) allNav.countEl.textContent = `${totalEnabled} of ${totalCount}`;

    if (noFontBanner) {
      const anyFont = FONT_FEATURES.some((f) => selections[f]);
      noFontBanner.hidden = anyFont;
    }
  }

  buildOriginFilter();
  buildNav();
  buildGroups();

  if (searchInput) {
    searchInput.addEventListener("input", () => {
      query = searchInput.value;
      applyVisibility();
    });
  }
  if (searchClear) {
    searchClear.addEventListener("click", () => {
      query = "";
      if (searchInput) {
        searchInput.value = "";
        searchInput.focus();
      }
      applyVisibility();
    });
  }

  selectCategory("all");

  return { sync, selectCategory, selectOrigin };
}
