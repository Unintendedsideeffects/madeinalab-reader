/* MADEINALAB Configurator — Section 02: Customize feature picker, search, hierarchy, UI languages */

import {
  CATEGORIES,
  CROSSINK_FEATURES,
  CPR_VORTEX_FEATURES,
  FEATURE_NAMES,
  FONT_FEATURES,
} from "./catalog.js";
import { formatFeatureSize, getUiLanguages } from "./budget.js";
import { getMissingParents } from "./state.js";

function el(tag, className, text) {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text != null) node.textContent = text;
  return node;
}

function collectFeatureIds(cat) {
  const ids = [];
  for (const item of cat.items) {
    if (item.id && !item.disabled) ids.push(item.id);
    for (const child of item.children || []) {
      if (child.id && !child.disabled) ids.push(child.id);
    }
  }
  return ids;
}

function makeBadges(item) {
  const badges = [];
  if (item.wip) badges.push({ label: "WIP", cls: "chip" });
  if (item.id && CROSSINK_FEATURES.has(item.id)) badges.push({ label: "CrossInk", cls: "chip" });
  if (item.id && CPR_VORTEX_FEATURES.has(item.id)) badges.push({ label: "CPR-Vortex", cls: "chip" });
  if (item.alwaysOn) badges.push({ label: "Always on", cls: "chip chip-muted" });
  return badges;
}

export function initFeatures({ store, navRoot, groupsRoot, searchInput, searchClear, searchStatus, noFontBanner, onHoverFeature }) {
  let activeCategory = "all";
  let query = "";

  const rowRefs = new Map();
  const coupledRefs = [];
  const catNavButtons = new Map();
  const catGroupEls = new Map();
  const langToggleRefs = new Map();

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
    if (item.id) row.dataset.feature = item.id;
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
    const sizeKb = item.id && FEATURES[item.id] ? FEATURES[item.id].sizeKb : 0;
    const sizeText = item.alwaysOn ? "Included" : formatFeatureSize(sizeKb);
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
      coupledRefs.push({ coupledTo: item.coupledTo, row, toggle, reasonEl, baseReason: item.reason });
    } else if (item.id) {
      toggle.id = `switch-${item.id}`;
      toggle.setAttribute("aria-checked", "false");
      toggle.addEventListener("click", () => {
        if (toggle.disabled) return;
        const next = toggle.getAttribute("aria-checked") !== "true";
        store.toggleFeature(item.id, next);
      });
      rowRefs.set(item.id, { item, row, toggle, reasonEl });
    }

    if (item.id && typeof onHoverFeature === "function") {
      row.addEventListener("pointerenter", () => onHoverFeature(item.id));
    }

    hit.appendChild(toggle);
    right.appendChild(hit);

    row.appendChild(main);
    row.appendChild(right);

    const searchHaystack = [
      item.name,
      item.desc || "",
      item.id || "",
      item.reason || "",
      ...makeBadges(item).map((b) => b.label),
    ].join(" ").toLowerCase();
    row.dataset.search = searchHaystack;

    return row;
  }

  function buildGroups() {
    groupsRoot.textContent = "";
    for (const cat of CATEGORIES) {
      const section = el("section", "cat-group");
      section.id = `cat-${cat.id}`;
      section.setAttribute("aria-labelledby", `cat-title-${cat.id}`);

      const head = el("div", "cat-group-head");
      const title = el("h3", "cat-group-title", cat.title);
      title.id = `cat-title-${cat.id}`;
      const statsEl = el("span", "cat-group-stats", "");
      head.appendChild(title);
      head.appendChild(statsEl);
      section.appendChild(head);

      const allRows = [];

      if (cat.isLanguages) {
        const toolbar = el("div", "lang-toolbar");
        toolbar.appendChild(
          el("p", "feature-desc", "Interface languages compiled into firmware. Omitting unused languages frees flash; English is always included."),
        );
        const btnRow = el("div", "btn-row");
        const allLangBtn = el("button", "btn btn-sm", "Select all");
        allLangBtn.type = "button";
        allLangBtn.addEventListener("click", () => store.selectAllLanguages());
        const enOnlyBtn = el("button", "btn btn-sm", "English only");
        enOnlyBtn.type = "button";
        enOnlyBtn.addEventListener("click", () => store.selectEnglishOnly());
        btnRow.appendChild(allLangBtn);
        btnRow.appendChild(enOnlyBtn);
        toolbar.appendChild(btnRow);
        section.appendChild(toolbar);

        const langGrid = el("div", "lang-grid");
        const langs = getUiLanguages();
        for (const lang of langs) {
          const cell = el("div", "lang-row");
          const meta = el("div", "lang-meta");
          const labelId = `lang-name-${lang.code}`;
          const nameEl = el("span", "lang-name", lang.name);
          nameEl.id = labelId;
          const sizeStr = lang.code === "EN"
            ? "Always on"
            : `~${Math.max(1, Math.round(lang.sizeBytes / 1024))} KB`;
          meta.appendChild(nameEl);
          meta.appendChild(el("span", "lang-size", `${lang.code} · ${sizeStr}`));

          const toggle = el("button", "switch");
          toggle.type = "button";
          toggle.setAttribute("role", "switch");
          toggle.setAttribute("aria-labelledby", labelId);
          toggle.setAttribute("aria-checked", "true");
          if (lang.code === "EN") {
            toggle.disabled = true;
            toggle.dataset.alwaysOn = "true";
          } else {
            toggle.addEventListener("click", () => {
              const next = toggle.getAttribute("aria-checked") !== "true";
              store.toggleLanguage(lang.code, next);
            });
          }
          langToggleRefs.set(lang.code, toggle);
          cell.appendChild(meta);
          cell.appendChild(toggle);
          cell.dataset.search = `${lang.name} ${lang.code} language`.toLowerCase();
          langGrid.appendChild(cell);
          allRows.push(cell);
        }
        section.appendChild(langGrid);
      } else {
        const list = el("div", "feature-list");
        for (const item of cat.items) {
          const parentRow = createFeatureRow(item);
          list.appendChild(parentRow);
          allRows.push(parentRow);

          const children = item.children || [];
          children.forEach((child, idx) => {
            const childRow = createFeatureRow(child, {
              isChild: true,
              isLastChild: idx === children.length - 1,
            });
            childRow.dataset.parentId = item.id || "";
            list.appendChild(childRow);
            allRows.push(childRow);
          });
        }
        section.appendChild(list);
      }

      groupsRoot.appendChild(section);
      catGroupEls.set(cat.id, { cat, section, statsEl, allRows });
    }
  }

  function applyVisibility() {
    const q = query.trim().toLowerCase();
    let totalVisible = 0;

    for (const [catId, group] of catGroupEls.entries()) {
      const catAllowed = q.length > 0 || activeCategory === "all" || activeCategory === catId;
      if (!catAllowed) {
        group.section.hidden = true;
        continue;
      }

      let catMatches = 0;
      if (!q) {
        for (const row of group.allRows) {
          row.hidden = false;
          catMatches++;
        }
      } else {
        const matchedParents = new Set();
        for (const row of group.allRows) {
          const hit = (row.dataset.search || "").includes(q);
          row.hidden = !hit;
          if (hit) {
            catMatches++;
            if (row.dataset.parentId) matchedParents.add(row.dataset.parentId);
          }
        }
        if (matchedParents.size > 0) {
          for (const row of group.allRows) {
            if (row.dataset.feature && matchedParents.has(row.dataset.feature) && row.hidden) {
              row.hidden = false;
              catMatches++;
            }
          }
        }
      }

      group.section.hidden = catMatches === 0;
      totalVisible += catMatches;
    }

    if (searchClear) searchClear.hidden = q.length === 0;
    if (searchStatus) {
      if (!q) {
        searchStatus.textContent = "";
      } else if (totalVisible === 0) {
        searchStatus.textContent = `No features match "${query.trim()}".`;
      } else {
        searchStatus.textContent = `Showing ${totalVisible} matching item${totalVisible === 1 ? "" : "s"}.`;
      }
    }
  }

  function sync(snapshot) {
    const { selections, selectedLanguages } = snapshot;

    for (const [featureId, ref] of rowRefs.entries()) {
      const enabled = Boolean(selections[featureId]);
      const missingInfo = getMissingParents(featureId, selections);
      const blocked = Boolean(missingInfo);

      ref.toggle.setAttribute("aria-checked", enabled ? "true" : "false");
      ref.toggle.disabled = blocked;
      ref.row.classList.toggle("is-blocked", blocked);

      if (blocked) {
        let msg = "";
        if (missingInfo.kind === "any") {
          msg = `Needs ${ref.item.anyParentLabel || "a parent feature"}`;
        } else {
          const names = missingInfo.missing.map((id) => FEATURE_NAMES.get(id) || id);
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
      if (navRef) navRef.countEl.textContent = `${onCount} of ${ids.length}`;
      if (groupRef) {
        const sizeLabel = kb > 0 ? ` · ${formatFeatureSize(kb)}` : "";
        groupRef.statsEl.textContent = `${onCount} of ${ids.length} on${sizeLabel}`;
      }
    }

    const allNav = catNavButtons.get("all");
    if (allNav) allNav.countEl.textContent = `${totalEnabled} of ${totalCount}`;

    if (noFontBanner) {
      const anyFont = FONT_FEATURES.some((f) => selections[f]);
      noFontBanner.hidden = anyFont;
    }
  }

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

  return { sync, selectCategory };
}
