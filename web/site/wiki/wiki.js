// SWBFO's wiki: the game's own data at a release (/wiki/data.json, written by
// tools/wiki/build_wiki.py), as linked pages. Every value that names another
// record links to it, and every page lists what mentions it. Lists are driven by
// the data's schema (columns, filters, sorting) and keep their whole state in
// the address, so a filtered list is a link.
"use strict";

// ------------------------------------------------------------ vocabulary
// [group, kinds, extra pages]
const CATS = [
  ["Items & gear", ["item", "set", "dye", "vehicle"]],
  ["Quests", ["quest", "npc"]],
  ["Creatures & enemies", ["creature_type", "bandit_type", "loot_table", "npc_special"]],
  ["Dungeons & heroics", ["instance", "encounter", "ward_type", "container"]],
  ["Professions", ["profession", "perk", "ability", "inspiration", "slice", "droid_module", "companion", "companion_augment", "companion_perk"]],
  ["Crafting", ["schematic", "family", "resource", "class", "forge"]],
  ["Planets & places", ["planet", "town", "site", "zone", "fare"]],
  ["Vendors & quartermasters", ["vendor", "quartermaster", "blueprint", "offer", "sabacc_offer", "basic", "group"]],
  ["Housing & cities", ["structure", "rank", "city", "specialization"]],
  ["Battles", ["battlefield"]],
];
// Pages that are not one kind's list.
const GUIDES = [
  ["Themeparks", "#/themeparks"], ["Questlines", "#/questlines"], ["Dungeons & heroics", "#/dungeons"],
  ["Landmarks", "#/k/site"], ["How experience works", "#/experience"], ["How combat level works", "#/combat"], ["Companions", "#/companions"], ["What changed", "#/changes"],
];
const KIND_HREF = { instance: "#/dungeons" };
const LABEL = {
  item: "Items", quest: "Quests", creature_type: "Creatures", bandit_type: "Enemies", loot_table: "Loot tables",
  profession: "Professions", perk: "Perks", ability: "Abilities", inspiration: "Inspirations", slice: "Slices",
  droid_module: "Droid primary functions", companion: "Companions & pets", companion_augment: "Companion enhancements", companion_perk: "Companion perks", schematic: "Schematics", family: "Schematic families",
  resource: "Resources", class: "Resource classes", planet: "Planets", town: "Towns", hub: "Towns", fare: "Starship fares",
  vendor: "Vendors", quartermaster: "Quartermasters", blueprint: "Blueprints", offer: "Quartermaster wares",
  sabacc_offer: "Sabacc card offers", basic: "Basic blueprints", group: "Guild factions", structure: "Structures",
  rank: "City ranks", battlefield: "Battlefields",
  instance: "Dungeons & heroics", encounter: "Encounters", ward_type: "Dungeon allies", container: "Chests & containers",
  site: "Landmarks", zone: "Hazard zones", forge: "Forges", npc_special: "Special attacks", set: "Item sets", dye: "Dyes",
  specialization: "City specializations", city: "City rules", vehicle: "Speeders", npc: "Quest NPCs",
};
const ONE = {
  item: "Item", quest: "Quest", creature_type: "Creature", bandit_type: "Enemy", loot_table: "Loot table",
  profession: "Profession", perk: "Perk", ability: "Ability", inspiration: "Inspiration", slice: "Slice",
  droid_module: "Droid primary function", companion: "Companion", companion_augment: "Companion enhancement", companion_perk: "Companion perk", schematic: "Schematic", family: "Schematic family",
  resource: "Resource", class: "Resource class", planet: "Planet", town: "Town", hub: "Town", fare: "Starship fare",
  vendor: "Vendor", quartermaster: "Quartermaster", blueprint: "Blueprint", offer: "Quartermaster wares",
  sabacc_offer: "Sabacc card offer", basic: "Basic blueprints", group: "Guild faction", structure: "Structure",
  rank: "City rank", battlefield: "Battlefield",
  instance: "Dungeon", encounter: "Encounter", ward_type: "Dungeon ally", container: "Container", site: "Landmark",
  zone: "Hazard zone", forge: "Forge", npc_special: "Special attack", set: "Item set", dye: "Dye",
  specialization: "City specialization", city: "City rules", vehicle: "Speeder", npc: "Quest NPC",
};
// A kind's list shows these kinds together.
const LISTS = { town: ["hub", "town"] };
const BLURB = {
  item: "Weapons, armor, clothing, supplies, decor and everything else you can carry.",
  quest: "Town quests, the Legacy questline, themeparks and more.",
  creature_type: "Wildlife, where it lives and what it drops.",
  bandit_type: "Gangs, guards and bosses, where they camp and what they drop.",
  loot_table: "What creatures and enemies leave behind.",
  profession: "What each profession does, its perks and abilities.",
  companion: "Hatched creatures and assembled droids: their health and damage at each Mk.",
  companion_augment: "Sidegrades a companion fits into its Enhancement Slots.",
  companion_perk: "The thirty perks a companion learns, three to choose from at each Mk.",
  schematic: "What crafters make, and from what.",
  planet: "The planets, their towns and what lives there.",
  town: "Towns, their trainers, vendors and services.",
  vendor: "Gear vendors, garages and junk dealers, and what they stock.",
  quartermaster: "Faction, guild and city quartermasters, and their wares.",
  structure: "Houses, civic buildings and installations.",
  battlefield: "The battles fought from the war terminals.",
  instance: "Dungeons and heroics: where they are, how many can go, and what is inside.",
  encounter: "Each fight inside a dungeon, in order, with its bosses.",
  ward_type: "Allies and targets that dungeon fights ask you to defend.",
  container: "Chests, crates and cabinets that hold quest items and loot.",
  site: "Landmarks and points of interest, with their map coordinates.",
  zone: "Places that hurt you, and what protects you from them.",
  forge: "Stations that turn one piece of gear into another.",
  npc_special: "The special attacks creatures and enemies use, and who uses them.",
  set: "Gear that gains bonuses when you wear several pieces.",
  dye: "Colors for your gear, and what the faction ones cost.",
  specialization: "What a city can specialize in.",
  city: "The rules cities run on.",
  vehicle: "Speeders you can ride.",
  npc: "The people quests send you to.",
};
const ITEM_KIND = {
  weapon: "Weapons", armor: "Armor", deflector_shield: "Deflector shields", clothing: "Clothing", bodysuit: "Bodysuits",
  jewelry: "Jewelry", supply: "Supplies", ammo: "Ammunition", enhancement: "Enhancements", instrument: "Instruments",
  vehicle: "Vehicles", ship_chassis: "Starships", ship_part: "Ship parts", deed: "Deeds", decor: "Decor",
  sabacc_card: "Sabacc cards", junk: "Junk", quest: "Quest items",
};
const VENDOR_TYPE = { gear_vendor: "Gear vendor", garage: "Garage", junk_dealer: "Junk dealer" };
const SERVICE = {
  trainer: "Trainers", bank: "Banks", bazaar: "Bazaar terminals", cloning: "Cloning", clinic: "Clinics",
  travel: "Shuttleports", starport: "Starports", gambling: "Gambling", newsnet: "NewsNet", data_terminal: "Data terminals",
  mission_terminal: "Mission terminals", recruiter: "Battle terminals", workbench: "Workbenches",
};
const DAMAGE_TYPES = ["laser", "ballistic", "explosive", "electro", "bio", "melee"];
const MONEY = new Set(["CostCredits", "SellValue", "Credits", "CreditsMin", "CreditsMax", "Cost", "Upkeep", "RegisteredUpkeep"]);
const CHANCE = new Set(["GearChance", "JewelryChance", "Chance", "DropChance"]);
// Free text: never read as references.
const PROSE = new Set(["Description", "Text", "Summary", "Done", "Comm", "Detail", "Title", "Name", "Label", "Note", "BuffName", "Earns", "TimeoutText",
  "StartText", "WinText", "FailText", "LockedText", "MissingText", "DamageText", "ImmuneHint", "Effect", "CaughtText", "HazardName", "Support"]);
const NOLINK = new Set(["Id", "Count", "Level", "Tier", "Health", "Damage", "Kind", "Slot", "Color", "Archetype", "HitType", "DamageType", "ArmorClass", "LevelBand"]);
// Fields that name an NPC: linked to the NPC's page and town.
const NPC_KEYS = new Set(["Giver", "Npc", "DoneFrom", "CommFrom"]);
// Kinds another record may name by their Name rather than an id.
const NAMED = new Set(["vendor", "quartermaster", "town", "hub", "planet", "profession", "battlefield", "group", "instance", "npc_special"]);
// Fields a list never offers as a column, and ones that say nothing.
const HIDE_COLS = new Set(["Id", "Name", "ResistTotal", "Label"]);
const NUMERIC = /^-?\d+(\.\d+)?$/;

// ------------------------------------------------------------ helpers
const $ = (s) => document.querySelector(s);
const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const enc = encodeURIComponent;
const num = (n, d = 0) => n == null || n === "" || isNaN(n) ? "–" : Number(n).toLocaleString("en", { maximumFractionDigits: d });
const vals = (r, k) => r.v.filter((f) => f[0] === k).map((f) => f[1]);
const val = (r, k) => { for (const f of r.v) if (f[0] === k) return f[1]; return null; };
const fnum = (r, k) => parseFloat(val(r, k)) || 0;
const cr = (n) => `${num(n)} Cr`;
const pct = (f, d = 1) => `${num(f * 100, d)}%`;
const nice = (v) => /^[a-z0-9_ ]+$/.test(v) ? v.replace(/_/g, " ").replace(/^./, (c) => c.toUpperCase()) : v;
const slug = (s) => String(s || "").toLowerCase().replace(/[^a-z0-9]+/g, "");
const rlink = (r, text) => `<a href="#/r/${enc(r.key)}">${esc(text ?? r.n)}</a>`;
const where = (r) => [r.c && r.c !== r.n ? r.c : null, r.p && r.p !== r.c && r.p !== r.n ? r.p : null].filter(Boolean).join(", ");
const rlinkAt = (r) => rlink(r) + (where(r) ? ` <span class="faint">${esc(where(r))}</span>` : "");
const kindOf = (it) => val(it, "Kind") || "weapon";
const group = (list, by) => { const m = new Map(); for (const x of list) { const k = by(x); (m.get(k) || m.set(k, []).get(k)).push(x); } return m; };
const card = (title, body, small = "") => body ? `<section class="wcard"><h3>${esc(title)}${small !== "" && small != null ? ` <small>${small}</small>` : ""}</h3>${body}</section>` : "";
const kv = (pairs) => { const p = pairs.filter(([, v]) => v != null && v !== ""); return p.length ? `<dl class="kv">${p.map(([k, v]) => `<div><dt>${esc(k)}</dt><dd>${v}</dd></div>`).join("")}</dl>` : ""; };
const chips = (list) => list.length ? `<div class="chips">${list.join("")}</div>` : "";
const chip = (html) => `<span class="chip">${html}</span>`;
const badge = (t, cls = "") => `<span class="badge ${cls}">${esc(t)}</span>`;
const collator = new Intl.Collator("en", { numeric: true, sensitivity: "base" });
const cmpName = (a, b) => collator.compare(a.n, b.n);
const titleCase = (s) => String(s || "").replace(/_/g, " ").replace(/\b\w/g, (c) => c.toUpperCase());
const minutes = (m) => { m = +m; if (!m) return ""; if (m < 120) return `${m} minutes`; const h = m / 60; return `${num(h, 1)} hours`; };
// A list's first entries, the rest folded away.
function capList(items, n = 12, what = "more") {
  if (items.length <= n + 2) return items.join(", ");
  return `${items.slice(0, n).join(", ")} <details class="more"><summary>+${items.length - n} ${what}</summary>${items.slice(n).join(", ")}</details>`;
}
function capChips(items, n = 30) {
  if (items.length <= n + 4) return chips(items);
  return chips(items.slice(0, n)) + `<details class="more"><summary>+${items.length - n} more</summary>${chips(items.slice(n))}</details>`;
}
const sget = (k, d) => { try { return JSON.parse(sessionStorage.getItem(k)) ?? d; } catch (e) { return d; } };
const sset = (k, v) => { try { sessionStorage.setItem(k, JSON.stringify(v)); } catch (e) { /* private mode */ } };
const lget = (k, d) => { try { return JSON.parse(localStorage.getItem(k)) ?? d; } catch (e) { return d; } };
const lset = (k, v) => { try { v == null ? localStorage.removeItem(k) : localStorage.setItem(k, JSON.stringify(v)); } catch (e) { /* private mode */ } };

// ------------------------------------------------------------ the data, indexed
let D = null, R = [], byKey = new Map(), byId = new Map(), byName = new Map(), byKind = new Map();
let sellers = new Map(), wareOf = new Map(), globCache = new Map();
let npcByName = new Map(), npcQ = new Map(), specialUsers = new Map(), setPieces = new Map(), instOf = new Map();
let changesPromise = null;

// A schema for data written before there was one (and so, no computed fields).
function ensureSchema() {
  if (D.schema && D.schema.kinds) return;
  D.schema = { labels: {}, kinds: {} };
  for (const [k, rows] of byKind) {
    const fields = {};
    for (const r of rows) {
      const seen = new Set();
      for (const [f, v] of r.v) {
        const m = fields[f] || (fields[f] = { t: "num", n: 0, d: new Set() });
        if (!seen.has(f)) { m.n++; seen.add(f); }
        if (!NUMERIC.test(v)) m.t = "text";
        if (m.d.size < 60) m.d.add(v);
      }
    }
    for (const [f, m] of Object.entries(fields)) { if (m.t !== "num" && m.d.size <= 20) m.t = "enum"; m.d = m.d.size; if (PROSE.has(f)) m.t = "text"; }
    const good = Object.entries(fields).filter(([f, m]) => f !== "Id" && f !== "Name" && m.t !== "text").sort((a, b) => b[1].n - a[1].n);
    D.schema.kinds[k] = { fields, cols: good.slice(0, 5).map((e) => e[0]), facets: good.filter((e) => e[1].t === "enum").slice(0, 6).map((e) => e[0]), presets: [] };
  }
}

function index() {
  R = D.records;
  D.stock = D.stock || {}; D.npc = D.npc || {}; D.alias = D.alias || {};
  for (const r of R) {
    byKey.set(r.key, r);
    r.refs = [];
    r.x = r.x || {};
    if (r.k === "vehicle" && val(r, "Label")) r.n = val(r, "Label");
    if (r.k === "city") r.n = "City rules";
    r._s = (r.n + " " + (r.i || "")).toLowerCase();
    r._c = {};
    if (r.i) (byId.get(r.i) || byId.set(r.i, []).get(r.i)).push(r);
    if (NAMED.has(r.k)) (byName.get(r.n) || byName.set(r.n, []).get(r.n)).push(r);
    if (r.k === "npc") (npcByName.get(r.n) || npcByName.set(r.n, []).get(r.n)).push(r);
    (byKind.get(r.k) || byKind.set(r.k, []).get(r.k)).push(r);
  }
  ensureSchema();
  // Town ids (an offer's Town = coronet) and planet keys (a quest's Planet = naboo).
  for (const [a, key] of Object.entries(D.alias || {})) if (!byId.has(a) && byKey.has(key)) byId.set(a, [byKey.get(key)]);
  const visit = (r, fields, at) => {
    for (const [k, v] of fields) {
      if (PROSE.has(k) || NOLINK.has(k) || NPC_KEYS.has(k)) continue;
      const whole = byName.get(v);
      if (whole) { const t = pick(whole, r); if (t !== r) t.refs.push({ r, k, at }); continue; }
      for (const tok of v.split(/[\s,]+/)) {
        if (!tok || /^-?[\d.]+%?$/.test(tok)) continue;
        const ts = isGlob(tok) ? globItems(tok) : byId.get(tok) || [];
        for (const t of ts) if (t !== r) t.refs.push({ r, k, at });
      }
    }
  };
  for (const r of R) {
    visit(r, r.v, null);
    (r.ch || []).forEach((c, i) => visit(r, c.v, c.k === "step" ? `step ${i + 1}` : c.k));
  }
  // Vendors deal by rule, not by list: each item knows which vendors deal in it.
  for (const v of byKind.get("vendor") || []) {
    for (const key of D.stock[val(v, "Type") || "gear_vendor"] || []) {
      const it = byKey.get(key);
      if (it) (sellers.get(it) || sellers.set(it, []).get(it)).push(v);
    }
  }
  for (const q of byKind.get("quartermaster") || []) {
    for (const key of q.wares || []) { const w = byKey.get(key); if (w) (wareOf.get(w) || wareOf.set(w, []).get(w)).push(q); }
  }
  // Quest NPCs: what each gives, takes back and appears in.
  const into = (n) => npcQ.get(n) || npcQ.set(n, { gives: new Set(), turnin: new Set(), steps: new Set() }).get(n);
  for (const q of byKind.get("quest") || []) {
    for (const g of vals(q, "Giver")) { const n = npcFor(g, q); if (n) into(n).gives.add(q); }
    for (const g of vals(q, "DoneFrom")) { const n = npcFor(g, q); if (n) into(n).turnin.add(q); }
    for (const c of q.ch || []) for (const g of vals(c, "Npc")) { const n = npcFor(g, q); if (n) into(n).steps.add(q); }
  }
  // Who uses each special attack.
  for (const r of [...(byKind.get("creature_type") || []), ...(byKind.get("bandit_type") || [])]) {
    for (const s of r.x.SpecialAttacks || []) (specialUsers.get(s) || specialUsers.set(s, []).get(s)).push(r);
  }
  for (const it of byKind.get("item") || []) {
    const s = val(it, "Set");
    if (s) (setPieces.get(s) || setPieces.set(s, []).get(s)).push(it);
  }
  indexInstances();
  indexQuestGraph();
}

// An NPC named by a quest: the one in the quest's town if several share the name.
function npcFor(name, from) {
  const list = npcByName.get(name);
  if (!list) return null;
  if (list.length === 1) return list[0];
  return list.find((n) => from && from.x.Town && n.x.Town === from.x.Town) || list.find((n) => from && from.p && n.p === from.p) || list[0];
}
const townOfNpc = (n) => {
  const t = n.x.Town && (byName.get(n.x.Town) || []);
  return t && t.length ? pick(t, n) : null;
};

// Dungeons: their encounters in order, chests, hazards and quests.
function indexInstances() {
  const insts = byKind.get("instance") || [];
  for (const i of insts) instOf.set(i, { enc: [], containers: [], zones: [], quests: new Set() });
  for (const e of byKind.get("encounter") || []) {
    const list = (byName.get(e.x.Dungeon) || []).filter((x) => x.k === "instance");
    if (list.length) instOf.get(list.find((x) => x.p === e.p) || list[0]).enc.push(e);
  }
  const norm = (s) => slug(s);
  for (const k of ["container", "zone"]) {
    for (const c of byKind.get(k) || []) {
      const cc = norm(c.c);
      const i = cc && insts.find((x) => norm(x.i) === cc);
      if (i) instOf.get(i)[k === "zone" ? "zones" : "containers"].push(c);
    }
  }
  const quests = byKind.get("quest") || [];
  const byQid = new Map(quests.map((q) => [q.i, q]));
  for (const q of quests) {
    for (const c of q.ch || []) for (const id of vals(c, "Instance")) {
      const i = insts.find((x) => x.i === id);
      if (i) instOf.get(i).quests.add(q);
    }
  }
  // The quests that lead into a dungeon quest, and are dungeon quests themselves.
  for (const info of instOf.values()) {
    const todo = [...info.quests];
    while (todo.length) {
      const q = todo.pop();
      for (const v of [...vals(q, "Requires"), ...vals(q, "RequiresAny")]) for (const t of v.split(/[\s,]+/)) {
        const p = byQid.get(t);
        if (p && p.x.Content === "Dungeon" && !info.quests.has(p)) { info.quests.add(p); todo.push(p); }
      }
    }
  }
}

const isGlob = (tok) => tok.includes("*") && /^[a-z0-9_*]+$/.test(tok) && tok.replace(/\*/g, "").length >= 2;
function globItems(g) {
  if (globCache.has(g)) return globCache.get(g);
  const re = new RegExp("^" + g.split("*").map((s) => s.replace(/[.+?^${}()|[\]\\]/g, "\\$&")).join(".*") + "$");
  const out = (byKind.get("item") || []).filter((x) => re.test(x.i || ""));
  globCache.set(g, out);
  return out;
}
// Among same-named records, prefer one on the referrer's planet.
const pick = (list, from) => list.find((t) => from && t.p && t.p === from.p) || list[0];
const planetRec = (name) => name && (byName.get(name) || []).find((x) => x.k === "planet");
const profByName = (name) => (byName.get(name) || []).find((x) => x.k === "profession");

// A value with its references linked. short: an NPC's name alone, not its town too.
function linkValue(r, k, v, short) {
  if (NPC_KEYS.has(k)) {
    const n = npcFor(v, r);
    const town = n ? townOfNpc(n) : D.npc[v] && byKey.get(D.npc[v]);
    return (n ? rlink(n, v) : esc(v)) + (!short && town ? ` <span class="faint">in</span> ${rlink(town)}` : "");
  }
  const money = MONEY.has(k) && /^\d+$/.test(v) ? (+v ? cr(v) : "–") : null;
  if (money) return money;
  if (PROSE.has(k) || NOLINK.has(k)) return esc(v);
  const whole = byName.get(v);
  if (whole) { const t = pick(whole, r); return t === r ? esc(v) : rlink(t, v); }
  return v.split(/([\s,]+)/).map((tok) => {
    if (isGlob(tok)) {
      const ms = globItems(tok);
      if (ms.length === 1) return rlink(ms[0]);
      return ms.length ? `<span class="glob" title="${esc(ms.slice(0, 30).map((x) => x.n).join(", "))}">${ms.length} items (${esc(tok)})</span>` : esc(tok);
    }
    const ts = byId.get(tok);
    if (!ts || (ts.length === 1 && ts[0] === r)) return esc(tok);
    const t = pick(ts.filter((x) => x !== r), r) || ts[0];
    return rlink(t);
  }).join("");
}
// A record that carries the name (computed fields name records by name only).
function nameLink(r, v) {
  const whole = byName.get(v);
  if (!whole) return esc(v);
  const t = pick(whole, r);
  return t === r ? esc(v) : rlink(t, v);
}

// ------------------------------------------------------------ fields and their values
const SK = (kind) => D.schema.kinds[kind] || (D.schema.kinds[kind === "town" ? "hub" : kind]) || { fields: {}, cols: [], facets: [], presets: [] };
const lab = (k) => D.schema.labels[k] || k.replace(/([a-z])([A-Z])/g, "$1 $2").replace(/\./g, " ").replace(/^./, (c) => c.toUpperCase());
const ftype = (kind, F) => {
  if (F === "LevelBand" || F === "Planet") return "enum";
  return SK(kind).fields[F]?.t || "text";
};
const hasField = (kind, F) => !!SK(kind).fields[F] || (F === "LevelBand" && !!SK(kind).fields.Level) || (F === "Planet" && planetsHere(kind));
const bandOf = (n) => { const lv = parseInt(n, 10); if (!(lv >= 1)) return null; const lo = Math.floor((lv - 1) / 10) * 10 + 1; return `${lo}–${lo + 9}`; };

// All values of a field on a record, as strings: computed ones first, then the file's.
function fvals(kind, r, F) {
  const c = r._c[F];
  if (c) return c;
  let out;
  if (F === "Planet" && !r.x.Planet) out = r.x.Planets ? r.x.Planets.map(String) : r.p ? [r.p] : [];
  else if (F === "Planet" && r.x.Planets) out = r.x.Planets.map(String);
  else if (F === "LevelBand" && r.x.LevelBand == null) { const b = bandOf(val(r, "Level")); out = b ? [b] : []; }
  else {
    const x = r.x[F];
    if (x != null) out = Array.isArray(x) ? x.map(String) : [String(x)];
    else {
      out = vals(r, F);
      if (ftype(kind, F) === "list") out = out.flatMap((v) => v.split(/\s*,\s*/)).filter(Boolean);
    }
  }
  return (r._c[F] = out);
}
function numVal(kind, r, F) {
  const v = fvals(kind, r, F)[0];
  if (v == null || v === "") return null;
  const f = parseFloat(v);
  return isNaN(f) || !NUMERIC.test(String(v).trim()) ? null : f;
}
const planetsHere = (kind) => (listOf(kind)).some((r) => r.p || r.x.Planets);
function listOf(kind) {
  return (LISTS[kind] || [kind]).flatMap((k) => byKind.get(k) || []);
}

// ------------------------------------------------------------ plain words for the game's stat lines
// "max_energy * 1.03" -> "Max energy +3%". Fractions of a stat read as percent where the stat is one.
function plainStat(s) {
  const m = /^\s*([a-z][a-z0-9_]*)\s*([*+\-])\s*(-?[\d.]+)\s*$/i.exec(s);
  if (!m) return esc(s);
  const name = nice(m[1].toLowerCase()).replace(/^./, (c) => c.toUpperCase());
  const x = parseFloat(m[3]);
  const ratio = /(mitigation|resist|chance|crit|speed|heal|cooldown|damage|energy|health|range|spread|rate|regen|restore)/i.test(m[1]);
  let t;
  if (m[2] === "*") t = `${x >= 1 ? "+" : "−"}${num(Math.abs(x - 1) * 100, 1)}%`;
  else if (ratio && Math.abs(x) <= 1) t = `${(m[2] === "+") === (x >= 0) ? "+" : "−"}${num(Math.abs(x) * 100, 1)}%`;
  else t = `${(m[2] === "+") === (x >= 0) ? "+" : "−"}${num(Math.abs(x), 2)}`;
  return `${esc(name)} ${t}`;
}
// "2: max_energy * 1.03": with 2 pieces worn.
function plainBonus(s) {
  const m = /^\s*(\d+)\s*:\s*(.*)$/.exec(s);
  return m ? { pieces: +m[1], text: plainStat(m[2]) } : { pieces: 0, text: plainStat(s) };
}

// ------------------------------------------------------------ values in cells
function fmtNumber(F, v) {
  const f = parseFloat(v);
  if (isNaN(f)) return esc(v);
  if (MONEY.has(F)) return f ? cr(f) : "–";
  if (CHANCE.has(F) && f <= 1) return pct(f);
  if (/^Resist(?!Total)/.test(F)) return pct(f, 0);
  if (/^Stops/.test(F)) return `${(f * 100).toFixed(1)}%`;
  if (/Change$/.test(F)) return `${f < 0 ? "−" : "+"}${num(Math.abs(f) * 100, 1)}%`;  // armor's run speed, sprint, stamina
  if (F === "HealthBonus") return `+${num(f, 1)}`;
  if (/^(Level|Tier|ChainDepth|RequiredLevel|CraftLevel|Steps)$/.test(F)) return String(f);
  return num(f, 3);
}
function copyBtn(text, label = "Copy") {
  return `<button type="button" class="copy" data-copy="${esc(text)}" aria-label="${esc(label)} ${esc(text)}">${esc(label)}</button>`;
}
// One value of a field, as html.
function fmtOne(kind, r, F, v, computed) {
  if (F === "Color") { const m = /^(\d+)\s+(\d+)\s+(\d+)/.exec(v); return m ? `<span class="swatch" style="background:rgb(${m[1]},${m[2]},${m[3]})"></span>${esc(hex(m))}` : esc(v); }
  if (F === "Location") return `<span class="coord">${esc(v)}</span> ${copyBtn(v)}`;
  if (kind === "item" && F === "Kind") return esc(ITEM_KIND[v] || nice(v));
  if (F === "Minutes") return esc(minutes(v));
  if (F === "Clip" && v === "heat") return "Overheats";
  if (ftype(kind, F) === "num" && NUMERIC.test(v.trim())) return fmtNumber(F, v);
  if ((ftype(kind, F) === "enum" || ftype(kind, F) === "list") && /^[a-z0-9_ ]+$/.test(v) && !byName.has(v) && !v.split(" ").some((t) => byId.has(t))) return esc(nice(v));
  if (computed) return nameLink(r, v);
  const t = ftype(kind, F);
  if (t === "text") return esc(v);
  if (/^(Bonus|Modifier|Buff|Hazard)$/.test(F)) return plainStat(v);
  if ((t === "enum" || t === "list") && /^[a-z0-9_ ]+$/.test(v) && !byName.has(v) && !v.split(" ").some((t) => byId.has(t))) return esc(nice(v));
  return linkValue(r, F, v, true);
}
const hex = (m) => "#" + [m[1], m[2], m[3]].map((x) => (+x).toString(16).padStart(2, "0")).join("");
function fmtField(kind, r, F, max = 4) {
  const list = fvals(kind, r, F);
  if (!list.length) return "";
  const computed = r.x[F] != null;
  const shown = list.slice(0, max).map((v) => fmtOne(kind, r, F, v, computed));
  if (list.length > max) shown.push(`<span class="faint" title="${esc(list.join(", "))}">+${list.length - max}</span>`);
  return shown.join(ftype(kind, F) === "text" ? "<br>" : ", ");
}

// ------------------------------------------------------------ list pages
// A list's whole state lives in the address: #/k/item?f.Kind=armor&r.CostCredits=100~500&s=-ResistLaser&c=Slot|ResistLaser&q=helmet
const PAGE = 100;
let LC = null;       // the list on screen: {kind, rows, st, shown, open, facets, presets}
let after = null;    // what to run once the page's html is in
const dec = (s) => { try { return decodeURIComponent(s); } catch (e) { return s; } };
const emptyState = () => ({ q: "", f: {}, r: {}, s: "", d: 1, c: null });

function parseListState(qs) {
  const st = emptyState();
  for (const part of (qs || "").split("&")) {
    if (!part) continue;
    const i = part.indexOf("=");
    const key = dec(i < 0 ? part : part.slice(0, i)), v = i < 0 ? "" : part.slice(i + 1);
    if (key === "q") st.q = dec(v);
    else if (key.startsWith("f.")) { const vs = v.split("|").map(dec).filter(Boolean); if (vs.length) st.f[key.slice(2)] = vs; }
    else if (key.startsWith("r.")) {
      const [a, b] = v.split("~").map((x) => (x === "" || x == null || isNaN(x) ? null : parseFloat(x)));
      if (a != null || b != null) st.r[key.slice(2)] = [a ?? null, b ?? null];
    } else if (key === "s") { let s = dec(v); if (s[0] === "-") { st.d = -1; s = s.slice(1); } st.s = s; }
    else if (key === "c") { const c = v.split("|").map(dec).filter(Boolean); if (c.length) st.c = c; }
  }
  return st;
}
function listHash(kind, st) {
  const p = [];
  if (st.q) p.push("q=" + enc(st.q));
  for (const [F, vs] of Object.entries(st.f)) if (vs.length) p.push("f." + enc(F) + "=" + vs.map(enc).join("|"));
  for (const [F, [a, b]] of Object.entries(st.r)) p.push("r." + enc(F) + "=" + (a ?? "") + "~" + (b ?? ""));
  if (st.s) p.push("s=" + (st.d < 0 ? "-" : "") + enc(st.s));
  if (st.c) p.push("c=" + st.c.map(enc).join("|"));
  return "#/k/" + kind + (p.length ? "?" + p.join("&") : "");
}

const EXTRA_FIELDS = { dye: ["Color"] };
const kindFields = (kind) => [...Object.keys(SK(kind).fields), ...(EXTRA_FIELDS[kind] || []),
  ...(!SK(kind).fields.Planet && planetsHere(kind) ? ["Planet"] : [])].filter((F) => !HIDE_COLS.has(F));
const hasCol = (kind, F) => kindFields(kind).includes(F);
const defaultSort = (kind) => SK(kind).cols.includes("Level") ? "Level" : "n";

// Columns follow what the list is narrowed to: armor shows its resistances, weapons their multipliers.
const FOCUS_COLS = {
  armor: ["Slot", "ArmorClass", "Faction", "ResistLaser", "ResistBallistic", "ResistExplosive", "ResistElectro", "ResistBio", "ResistMelee", "CostCredits", "From"],
  weapon: ["Archetype", "Slot", "Faction", "DamageType", "DamageMult", "RateMult", "RangeMult", "SpreadMult", "HeatMult", "CostCredits", "From"],
  jewelry: ["Slot", "Faction", "Set", "CostCredits", "From"],
  deflector_shield: ["Slot", "Faction", "CostCredits", "From"],
};
function columnsFor(kind, st) {
  const ok = (c) => c.filter((F) => hasCol(kind, F));
  if (st.c) return ok(st.c);
  const saved = lget("swbfo.wiki.cols." + kind, null);
  if (saved) { const c = ok(saved); if (c.length) return c; }
  if (kind === "item" && (st.f.Kind || []).length === 1) {
    const k = st.f.Kind[0], sk = SK(kind);
    const c = k === "weapon" ? sk.weapon_cols : k === "armor" ? sk.armor_cols : null;
    if (c && ok(c).length) return ok(c);
    if (FOCUS_COLS[k]) return ok(FOCUS_COLS[k]);
  }
  const base = SK(kind).cols.filter((F) => !HIDE_COLS.has(F));
  return ok([...(kind === "dye" ? ["Color"] : []), ...base]);
}

// ---- which rows pass
function passes(kind, r, st, except) {
  if (st.q && !r._s.includes(st.q.toLowerCase())) return false;
  for (const F in st.f) {
    if (F === except) continue;
    const want = st.f[F];
    if (!fvals(kind, r, F).some((v) => want.includes(v))) return false;
  }
  for (const F in st.r) {
    if (F === except) continue;
    const n = numVal(kind, r, F), [a, b] = st.r[F];
    if (n == null || (a != null && n < a) || (b != null && n > b)) return false;
  }
  return true;
}
function sortRows(list, kind, st) {
  const F = st.s || defaultSort(kind), dir = st.d || 1;
  if (F === "n") { list.sort((a, b) => dir * cmpName(a, b)); return; }
  const t = ftype(kind, F);
  const keyed = list.map((r) => ({ r, k: t === "num" ? numVal(kind, r, F) : (fvals(kind, r, F).join(", ").toLowerCase() || null) }));
  keyed.sort((a, b) => {
    const ea = a.k == null, eb = b.k == null;
    if (ea || eb) return ea && eb ? cmpName(a.r, b.r) : ea ? 1 : -1;  // empty values last, either way
    const c = t === "num" ? a.k - b.k : collator.compare(a.k, b.k);
    return c ? c * dir : cmpName(a.r, b.r);
  });
  list.splice(0, list.length, ...keyed.map((x) => x.r));
}

// ---- presets: the schema's one-click filters, written in the Data Pond's query words
function canonicalValue(kind, F, v) {
  const low = v.toLowerCase();
  for (const r of listOf(kind)) for (const x of fvals(kind, r, F)) if (x.toLowerCase() === low) return x;
  return v;
}
function parsePreset(kind, query) {
  const out = { f: {}, r: {} };
  const low = new Map([...kindFields(kind), "LevelBand", "Planet"].map((f) => [f.toLowerCase(), f]));
  const rx = /([A-Za-z][\w.]*)\s*(<=|>=|<|>|:)\s*((?:"[^"]*"|[^\s,"]+)(?:,(?:"[^"]*"|[^\s,"]+))*)/g;
  let m;
  while ((m = rx.exec(query || ""))) {
    const F = low.get(m[1].toLowerCase());
    if (!F) continue;
    const vs = m[3].match(/"[^"]*"|[^,]+/g).map((s) => s.replace(/^"|"$/g, ""));
    if (m[2] === ":") out.f[F] = vs.map((v) => canonicalValue(kind, F, v));
    else { const n = parseFloat(vs[0]), cur = out.r[F] || [null, null]; if (m[2][0] === "<") cur[1] = n; else cur[0] = n; out.r[F] = cur; }
  }
  return out;
}
const sameSet = (a, b) => a.length === b.length && a.every((x) => b.includes(x));
function presetActive(p, st) {
  const fk = Object.keys(st.f), rk = Object.keys(st.r);
  return fk.length === Object.keys(p.f).length && rk.length === Object.keys(p.r).length &&
    fk.every((F) => p.f[F] && sameSet(p.f[F], st.f[F])) && rk.every((F) => p.r[F] && p.r[F][0] === st.r[F][0] && p.r[F][1] === st.r[F][1]);
}

// ---- the page
function viewKind(kind, qs, legacyQ) {
  const rows = listOf(kind);
  if (!rows.length) { LC = null; return `<div class="wcard"><h3>Nothing here yet</h3><p class="muted">No ${esc((LABEL[kind] || kind).toLowerCase())} in this release.</p></div>`; }
  const st = parseListState(qs);
  if (legacyQ) st.q = legacyQ;
  const facets = [];
  const distinct = (F) => { const s = new Set(); for (const r of rows) { for (const v of fvals(kind, r, F)) { s.add(v); if (s.size > 1) return true; } } return false; };
  const planet = planetsHere(kind) && kind !== "planet" && distinct("Planet");
  if (planet) facets.push({ F: "Planet", t: "chips" });
  const sk = SK(kind);
  const hasLevel = sk.fields.Level && sk.fields.Level.t === "num";
  if (hasLevel && !sk.facets.includes("LevelBand")) facets.push({ F: "LevelBand", t: "chips" });
  for (const F of sk.facets) {
    if (F === "Planet" || F === "Planets" || HIDE_COLS.has(F) || !sk.fields[F]) continue;
    const t = sk.fields[F].t;
    if (t === "num") { if (distinct(F)) facets.push({ F, t: "range" }); }
    else if (["enum", "list", "ref"].includes(t) && distinct(F)) facets.push({ F, t: "chips" });
  }
  facets.forEach((f, i) => { f.id = "fs" + i; });
  LC = { kind, rows, st, shown: PAGE, open: new Set(), facets, presets: (sk.presets || []).map(([label, query]) => ({ label, ...parsePreset(kind, query) })),
    dups: new Set(rows.map((r) => r.n).filter((n, i, a) => a.indexOf(n) !== i)) };
  after = () => { wireList(); drawList(true); };
  const fields = facets.map((f) => `<fieldset class="facet" id="${f.id}"><legend>${esc(lab(f.F))}</legend><div class="fbody"></div></fieldset>`).join("");
  return `<div class="whead"><p class="kicker">${esc(catOf(kind))}</p><h1>${esc(LABEL[kind] || kind)}</h1>${BLURB[kind] ? `<p class="lead">${esc(BLURB[kind])}</p>` : ""}</div>
    <div class="presets" id="lp" role="group" aria-label="Quick filters"></div>
    <div class="lwrap">
      <div class="lside">
        <button type="button" class="ftoggle" id="ftoggle" aria-expanded="false" aria-controls="lf">Filters <span id="lfn"></span></button>
        <div class="facets" id="lf">${fields || '<p class="faint">Nothing to filter by here.</p>'}</div>
      </div>
      <div class="lmain">
        <div class="ltools"><input id="kf" type="search" placeholder="Filter by name" value="${esc(st.q)}" aria-label="Filter by name" autocomplete="off">
          <details class="colpick" id="lc"><summary>Columns</summary><div class="colbox" id="lcp"></div></details>
          <span class="faint" id="kcount" aria-live="polite"></span></div>
        <div class="lactive" id="la"></div>
        <div class="wcard flush" id="kt"></div>
        <div id="kmore"></div>
      </div>
    </div>`;
}
const catOf = (kind) => (CATS.find(([, ks]) => ks.includes(kind) || (kind === "hub" && ks.includes("town"))) || ["Wiki"])[0];

function commit(push, resetShown = true) {
  // A sort on a field none of the chosen kind has (armor's resistances after picking weapons) is dropped.
  const S = LC.st.s, kinds = LC.st.f.Kind || [];
  if (S && S !== "n" && kinds.length && !columnsFor(LC.kind, LC.st).includes(S) &&
      !LC.rows.some((r) => fvals(LC.kind, r, "Kind").some((k) => kinds.includes(k)) && fvals(LC.kind, r, S).length)) { LC.st.s = ""; LC.st.d = 1; }
  const h = listHash(LC.kind, LC.st);
  if (location.hash !== h) (push ? history.pushState : history.replaceState).call(history, null, "", h);
  if (resetShown) LC.shown = PAGE;
  drawList();
}
let qTimer = 0;
function wireList() {
  $("#kf").addEventListener("input", (e) => {
    clearTimeout(qTimer);
    qTimer = setTimeout(() => { LC.st.q = e.target.value.trim(); commit(false); }, 120);
  });
  $("#lf").addEventListener("change", (e) => {
    const inp = e.target.closest("input[data-r]");
    if (!inp) return;
    const F = inp.dataset.r, box = inp.closest(".frange");
    const [a, b] = [...box.querySelectorAll("input")].map((i) => i.value === "" || isNaN(i.value) ? null : parseFloat(i.value));
    if (a == null && b == null) delete LC.st.r[F]; else LC.st.r[F] = [a, b];
    commit(true);
  });
}

function drawList(first) {
  const { kind, rows, st } = LC;
  // The columns picker keeps its own open state; redraw it only when the columns change.
  const cols = columnsFor(kind, st);
  // Presets
  $("#lp").innerHTML = LC.presets.length ? LC.presets.map((p, i) => `<button type="button" class="preset" data-p="${i}" aria-pressed="${presetActive(p, st)}">${esc(p.label)}</button>`).join("") : "";
  // Facets: chip counts count what the other filters leave.
  let active = 0;
  for (const f of LC.facets) {
    const box = $("#" + f.id);
    if (f.t === "range") {
      const [a, b] = st.r[f.F] || [null, null];
      if (a != null || b != null) active++;
      if (!box.querySelector("input")) {
        let lo = Infinity, hi = -Infinity;
        for (const r of rows) { const n = numVal(kind, r, f.F); if (n != null) { lo = Math.min(lo, n); hi = Math.max(hi, n); } }
        box.querySelector(".fbody").innerHTML = `<div class="frange"><label>Min <input type="number" step="any" inputmode="decimal" data-r="${esc(f.F)}" placeholder="${esc(num(lo, 2))}"></label><span aria-hidden="true">to</span>
          <label>Max <input type="number" step="any" inputmode="decimal" data-r="${esc(f.F)}" placeholder="${esc(num(hi, 2))}"></label></div>`;
      }
      const ins = box.querySelectorAll("input");
      if (document.activeElement !== ins[0]) ins[0].value = a ?? "";
      if (document.activeElement !== ins[1]) ins[1].value = b ?? "";
      continue;
    }
    const counts = new Map();
    for (const r of rows) {
      if (!passes(kind, r, st, f.F)) continue;
      for (const v of new Set(fvals(kind, r, f.F))) counts.set(v, (counts.get(v) || 0) + 1);
    }
    const sel = st.f[f.F] || [];
    if (sel.length) active++;
    for (const v of sel) if (!counts.has(v)) counts.set(v, 0);
    let list = [...counts.entries()];
    const numeric = f.F === "LevelBand" || list.every(([v]) => /^\d/.test(v));
    list.sort((x, y) => numeric ? collator.compare(x[0], y[0]) : (y[1] - x[1]) || collator.compare(x[0], y[0]));
    box.hidden = list.length < 2 && !sel.length;
    const open = LC.open.has(f.F), top = 8;
    let shown;
    if (open || list.length <= top + 2) shown = list.slice(0, 300);
    else { shown = list.slice(0, top); for (const e of list.slice(top)) if (sel.includes(e[0])) shown.push(e); }
    const label = (v) => f.F === "Kind" && kind === "item" ? ITEM_KIND[v] || nice(v) : nice(v);
    box.querySelector(".fbody").innerHTML = `<div class="fchips">${shown.map(([v, n]) =>
      `<button type="button" class="fchip" data-f="${esc(f.F)}" data-v="${esc(v)}" aria-pressed="${sel.includes(v)}">${esc(label(v))} <i>${num(n)}</i></button>`).join("")}</div>` +
      (list.length > top + 2 ? `<button type="button" class="fmore" data-more="${esc(f.F)}" aria-expanded="${open}">${open ? "Fewer" : `${list.length - shown.length} more`}</button>` : "");
  }
  $("#lfn").textContent = active ? `(${active})` : "";
  // Rows
  const list = rows.filter((r) => passes(kind, r, st, null));
  sortRows(list, kind, st);
  $("#kcount").textContent = `${num(list.length)} of ${num(rows.length)}`;
  const sortF = st.s || defaultSort(kind), dir = st.d || 1;
  const showWhere = !cols.includes("Planet") && !cols.includes("Town") && !cols.includes("Planets");
  const nameCell = (r) => rlink(r) + (showWhere && LC.dups.has(r.n) && where(r) ? ` <span class="faint">${esc(where(r))}</span>` : "");
  const th = (F, text, cls = "") => `<th class="${cls}" aria-sort="${sortF === F ? (dir > 0 ? "ascending" : "descending") : "none"}"><button type="button" data-sort="${esc(F)}" class="${sortF === F ? (dir > 0 ? "up" : "down") : ""}">${esc(text)}</button></th>`;
  const compare = kind === "item";
  const body = list.slice(0, LC.shown).map((r) => `<tr>${compare ? `<td class="cmpcell"><input type="checkbox" class="cmpbox" data-key="${esc(r.key)}" aria-label="Compare ${esc(r.n)}"${cmp.includes(r.key) ? " checked" : ""}></td>` : ""}<td class="nm">${nameCell(r)}</td>${cols.map((F) => cell(kind, r, F)).join("")}</tr>`).join("");
  $("#kt").innerHTML = list.length ? `<table class="wtable"><thead><tr>${compare ? '<th class="cmpcell"><span class="sr">Compare</span></th>' : ""}${th("n", "Name")}${cols.map((F) => th(F, lab(F), ftype(kind, F) === "num" ? "n" : "")).join("")}</tr></thead><tbody>${body}</tbody></table>`
    : `<p class="muted pad">Nothing matches. <button type="button" class="linkbtn" data-clear="all">Clear the filters</button></p>`;
  const weaponList = kind === "item" && (st.f.Kind || []).length === 1 && st.f.Kind[0] === "weapon";
  $("#kmore").innerHTML = (weaponList ? `<p class="fine">Weapon stats are for Standard grade, Mk 0.</p>` : "") + (list.length > LC.shown ? `<p class="showmore"><button type="button" class="button" data-showmore="1">Show ${Math.min(PAGE, list.length - LC.shown)} more</button> <span class="faint">${num(LC.shown)} of ${num(list.length)} shown</span></p>` : "");
  // Active filters
  const pills = [];
  for (const [F, vs] of Object.entries(st.f)) for (const v of vs) pills.push(`<button type="button" class="pill" data-unf="${esc(F)}" data-v="${esc(v)}" aria-label="Remove filter ${esc(lab(F))}: ${esc(v)}">${esc(lab(F))}: ${esc(F === "Kind" && kind === "item" ? ITEM_KIND[v] || nice(v) : nice(v))} ×</button>`);
  for (const [F, [a, b]] of Object.entries(st.r)) pills.push(`<button type="button" class="pill" data-unr="${esc(F)}" aria-label="Remove filter ${esc(lab(F))}">${esc(lab(F))}: ${a != null && b != null ? `${num(a, 2)} to ${num(b, 2)}` : a != null ? `at least ${num(a, 2)}` : `at most ${num(b, 2)}`} ×</button>`);
  $("#la").innerHTML = pills.length ? pills.join("") + `<button type="button" class="linkbtn" data-clear="all">Clear all</button>` : "";
  drawColumnsPicker(cols, first);
}
function cell(kind, r, F) {
  const t = ftype(kind, F);
  let h = fmtField(kind, r, F);
  if (t === "text" && h.length > 120) h = `<span title="${esc(fvals(kind, r, F).join(" "))}">${h.slice(0, 110).replace(/<[^>]*$/, "")}…</span>`;
  return `<td${t === "num" ? ' class="n"' : ""}>${h}</td>`;
}
let pickerSig = "";
function drawColumnsPicker(cols, force) {
  const sig = LC.kind + cols.join("|");
  if (!force && sig === pickerSig) return;
  pickerSig = sig;
  const fields = kindFields(LC.kind).sort((a, b) => (SK(LC.kind).fields[b]?.n || 0) - (SK(LC.kind).fields[a]?.n || 0) || collator.compare(lab(a), lab(b)));
  $("#lcp").innerHTML = `<div class="colgrid">${fields.map((F) => `<label><input type="checkbox" data-col="${esc(F)}"${cols.includes(F) ? " checked" : ""}> ${esc(lab(F))}</label>`).join("")}</div>
    <p><button type="button" class="linkbtn" data-colreset="1">Back to the usual columns</button></p>`;
}
function setColumns(cols) {
  LC.st.c = cols && cols.length ? cols : null;
  lset("swbfo.wiki.cols." + LC.kind, LC.st.c);
  commit(false, false);
}

// ------------------------------------------------------------ small sortable tables inside pages
const STBL = new Map();
let stSeq = 0;
// cols: [{label, get(row) -> number|string|null, fmt(row) -> html, num}]
function sortTable(cols, rows, o = {}) {
  const id = "st" + (++stSeq);
  STBL.set(id, { cols, rows, sort: o.sort ?? 0, dir: o.dir ?? 1, limit: o.limit ?? 40, all: false });
  return `<div class="stbl wcard-flush" id="${id}">${stRender(id)}</div>`;
}
function stRender(id) {
  const t = STBL.get(id), c = t.cols[t.sort];
  const keyed = t.rows.map((r) => ({ r, k: c.get ? c.get(r) : null }));
  keyed.sort((a, b) => {
    const ea = a.k == null || a.k === "", eb = b.k == null || b.k === "";
    if (ea || eb) return ea && eb ? 0 : ea ? 1 : -1;
    const x = typeof a.k === "number" && typeof b.k === "number" ? a.k - b.k : collator.compare(String(a.k), String(b.k));
    return x * t.dir;
  });
  const shown = t.all ? keyed : keyed.slice(0, t.limit);
  return `<table class="wtable"><thead><tr>${t.cols.map((col, i) => `<th class="${col.num ? "n" : ""}" aria-sort="${i === t.sort ? (t.dir > 0 ? "ascending" : "descending") : "none"}"><button type="button" data-st="${i}" class="${i === t.sort ? (t.dir > 0 ? "up" : "down") : ""}">${esc(col.label)}</button></th>`).join("")}</tr></thead>
    <tbody>${shown.map(({ r }) => `<tr>${t.cols.map((col) => `<td${col.num ? ' class="n"' : ""}>${col.fmt(r)}</td>`).join("")}</tr>`).join("")}</tbody></table>
    ${!t.all && keyed.length > t.limit ? `<p class="showmore"><button type="button" class="linkbtn" data-stall="1">Show all ${num(keyed.length)}</button></p>` : ""}`;
}

// ------------------------------------------------------------ quests: chains
let qNext = new Map(), qPrev = new Map(), qDepth = new Map(), qById = new Map();
function indexQuestGraph() {
  const quests = byKind.get("quest") || [];
  qById = new Map(quests.map((q) => [q.i, q]));
  const edge = (a, b) => { if (a === b) return; (qNext.get(a) || qNext.set(a, new Set()).get(a)).add(b); (qPrev.get(b) || qPrev.set(b, new Set()).get(b)).add(a); };
  const toks = (v) => v.split(/[\s,]+/).filter((t) => qById.has(t)).map((t) => qById.get(t));
  for (const q of quests) {
    for (const k of ["Requires", "RequiresAny"]) for (const v of vals(q, k)) for (const p of toks(v)) edge(p, q);
    for (const v of vals(q, "Next")) for (const n of toks(v)) edge(q, n);
  }
  const memo = new Map();
  const depth = (q, seen) => {
    if (memo.has(q)) return memo.get(q);
    if (seen.has(q)) return 1;
    seen.add(q);
    let d = 1;
    for (const p of qPrev.get(q) || []) d = Math.max(d, 1 + depth(p, seen));
    seen.delete(q);
    memo.set(q, d);
    return d;
  };
  for (const q of quests) qDepth.set(q, depth(q, new Set()));
}
// Display names come from derive.py (x.ParkName on each themepark quest).
let parkNames = null;
const parkName = (id) => {
  if (!parkNames) { parkNames = new Map(); for (const q of byKind.get("quest") || []) { const p = val(q, "Park"); if (p && q.x.ParkName) parkNames.set(p, q.x.ParkName); } }
  return parkNames.get(id) || titleCase(id);
};
const byLevelThenName = (a, b) => fnum(a, "Level") - fnum(b, "Level") || cmpName(a, b);
// Quests in the order a player meets them: each after what it needs; alternatives marked.
function chainList(quests) {
  const set = new Set(quests);
  const list = quests.slice().sort((a, b) => (qDepth.get(a) - qDepth.get(b)) || byLevelThenName(a, b));
  return `<ol class="chainlist">${list.map((q, i) => {
    const prev = [...(qPrev.get(q) || [])].filter((p) => set.has(p));
    const alt = vals(q, "Excludes").flatMap((v) => v.split(/[\s,]+/)).map((t) => qById.get(t)).filter((x) => x && set.has(x));
    const needs = prev.length && !(prev.length === 1 && prev[0] === list[i - 1]) ? ` <span class="faint">after ${prev.map((p) => rlink(p)).join(", ")}</span>` : "";
    return `<li>${rlink(q)} <span class="faint">level ${esc(val(q, "Level") || "?")}${val(q, "Giver") ? ` · ${esc(val(q, "Giver"))}` : ""}${q.x.Town ? `, ${esc(q.x.Town)}` : ""}</span>${needs}${alt.length ? ` <span class="faint">· or instead ${alt.map((a) => rlink(a)).join(", ")}</span>` : ""}</li>`;
  }).join("")}</ol>`;
}
function questTable(quests, o = {}) {
  return sortTable([
    { label: "Level", num: true, get: (q) => fnum(q, "Level") || null, fmt: (q) => esc(val(q, "Level") || "–") },
    { label: "Quest", get: (q) => q.n, fmt: (q) => rlink(q) },
    { label: "Giver", get: (q) => val(q, "Giver"), fmt: (q) => val(q, "Giver") ? linkValue(q, "Giver", val(q, "Giver"), true) : "" },
    ...(o.noTown ? [] : [{ label: "Town", get: (q) => q.x.Town, fmt: (q) => esc(q.x.Town || "") }]),
    { label: "XP", num: true, get: (q) => fnum(q, "Xp") || null, fmt: (q) => val(q, "Xp") ? num(fnum(q, "Xp")) : "" },
    { label: "Rewards", get: (q) => (q.x.Rewards || []).join(", "), fmt: (q) => esc((q.x.Rewards || []).filter((x) => x !== "none").join(", ")) },
  ], quests, { limit: o.limit ?? 30 });
}
function pgQuest(r) {
  const reward = [];
  if (val(r, "Credits")) reward.push(["Credits", cr(val(r, "Credits"))]);
  if (val(r, "Xp")) reward.push(["XP", num(val(r, "Xp"))]);
  if (val(r, "FactionPoints")) reward.push(["Faction Points", num(val(r, "FactionPoints"))]);
  for (const v of vals(r, "Reputation")) { const [g, n] = v.split(/\s+/); reward.push(["Standing", `${linkValue(r, "Reputation", g)} +${num(n)}`]); }
  for (const v of vals(r, "Rank")) { const [g, ...rest] = v.split(/\s+/); reward.push(["Rank", `${linkValue(r, "Rank", g)} ${esc(rest.join(" "))}`]); }
  const items = vals(r, "Item").map((v) => linkValue(r, "Item", v));
  if (items.length) reward.push(["Items", items.join(", ")]);
  const choice = vals(r, "Choice").map((v) => linkValue(r, "Choice", v));
  if (choice.length) reward.push(["Choose one", choice.join(", ")]);
  for (const k of ["Buff", "Grant", "Badge", "Collection"]) for (const v of vals(r, k)) reward.push([lab(k), linkValue(r, k, v)]);
  const park = val(r, "Park");
  const planet = r.x.Planet || r.p;
  const steps = (r.ch || []).filter((c) => c.k === "step");
  let h = card("The quest", kv([
    ["Level", esc(val(r, "Level")) + (r.x.LevelBand ? ` <span class="faint">(band ${esc(r.x.LevelBand)})</span>` : "")],
    ["Type", esc(r.x.Content) + (park ? ` · <a href="#/themepark/${enc(park)}">${esc(parkName(park))}</a>` : "")],
    ["Giver", val(r, "Giver") ? linkValue(r, "Giver", val(r, "Giver")) : null],
    ["Turn in to", val(r, "DoneFrom") ? linkValue(r, "DoneFrom", val(r, "DoneFrom")) : null],
    ["Town", r.x.Town ? nameLink(r, r.x.Town) : null],
    ["Planet", planet ? nameLink(r, planet) : null],
    ["Steps", steps.length || null],
    ["Repeatable", r.x.Repeatable === "yes" ? "Yes" + (val(r, "Cooldown") ? `, every ${esc(minutes(fnum(r, "Cooldown")) || val(r, "Cooldown"))}` : "") : null],
  ]) + (val(r, "Summary") ? `<p class="summary">${esc(val(r, "Summary"))}</p>` : ""));
  h += card("Rewards", kv(reward));
  // The chain around it.
  const prev = [...(qPrev.get(r) || [])], next = [...(qNext.get(r) || [])];
  const alt = vals(r, "Excludes").flatMap((v) => v.split(/[\s,]+/)).map((t) => qById.get(t)).filter(Boolean);
  const strip = (list) => list.length ? `<div class="cstep">${list.sort(byLevelThenName).map((q) => `<a href="#/r/${enc(q.key)}">${esc(q.n)}</a>`).join("")}</div>` : `<div class="cstep none">${"none"}</div>`;
  if (prev.length || next.length || alt.length) {
    h += card("In the chain", `<div class="chain"><div><span class="rk">Before</span>${strip(prev)}</div><span class="arrow" aria-hidden="true">→</span>
      <div><span class="rk">This quest</span><div class="cstep now"><strong>${esc(r.n)}</strong></div></div><span class="arrow" aria-hidden="true">→</span>
      <div><span class="rk">After</span>${strip(next)}</div></div>` +
      (alt.length ? `<p class="muted">Taking this one rules out: ${alt.map((q) => rlink(q)).join(", ")}.</p>` : "") +
      kv([["Needs one of", vals(r, "RequiresAny").map((v) => linkValue(r, "RequiresAny", v)).join(", ")]]));
  }
  if (steps.length) h += `<details class="wcard spoiler"><summary><h3>Show the ${steps.length} steps <small>spoilers</small></h3></summary>
      <ol class="steps">${steps.map((c) => `<li><span class="stepkind">${esc((val(c, "Kind") || "").replace(/_/g, " "))}</span> ${esc(val(c, "Text") || "")}
        ${val(c, "Comm") ? `<blockquote>${val(c, "CommFrom") ? `<b>${esc(val(c, "CommFrom"))}:</b> ` : ""}${esc(val(c, "Comm"))}</blockquote>` : ""}
        ${kv(c.v.filter(([k]) => !["Kind", "Text", "Comm", "CommFrom"].includes(k) && !(k === "Target" && val(c, "Kind") === "event")).map(([k, v]) => [lab(k), linkValue(r, k, v)]))}</li>`).join("")}</ol>
      ${val(r, "Done") ? `<p class="muted"><b>On completion:</b> ${esc(val(r, "Done"))}</p>` : ""}</details>`;
  return h;
}

// ------------------------------------------------------------ items
const FROM_TEXT = {
  crafted: "Crafted", vendor: "Sold by vendors", drop: "Dropped", "rare drop": "Rare drop", "quest reward": "Quest reward", "quest step": "Quest step",
  quartermaster: "Quartermaster", "city offer": "City offer", chest: "Found in chests", forge: "Made at a forge", "token vendor": "Heroic tokens", none: "Not obtainable yet",
};
const SKIP_STAT = new Set(["CostCredits", "CostFactionPoints", "SellValue", "DropLevel", "Droppers", "CraftLevel", "Enhancements", "StructureRadius"]);
function resistTable(r) {
  const stops = r.x.StopsLaser != null || r.x.StopsMelee != null;  // armor with the game's own numbers
  const rows = DAMAGE_TYPES.filter((t) => r.x["Resist" + titleCase(t)] != null || (stops && r.x["Stops" + titleCase(t)] != null))
    .map((t) => [t, r.x["Resist" + titleCase(t)], r.x["Stops" + titleCase(t)]]);
  if (!rows.length) return "";
  const share = (f) => f == null ? "–" : `<span class="bar"><i style="width:${Math.min(100, f * 100)}%"></i></span> ${pct(f, 0)}`;
  return `<table class="wtable resists"><thead><tr><th>Damage type</th>${stops ? "<th>Stopped by this piece</th>" : ""}<th>Share of the piece's resistance</th></tr></thead><tbody>
    ${rows.map(([t, f, s]) => `<tr><td>${esc(nice(t))}</td>${stops ? `<td>${s == null ? "–" : `${(s * 100).toFixed(1)}%`}</td>` : ""}<td>${share(f)}</td></tr>`).join("")}</tbody></table>`;
}
// A line of the item's stats, in words: used by the page and the hover card.
const WEAPON_STATS = ["Dps", "SustainedDps", "ShotDamage", "Pellets", "DamageFar", "BlastDamage", "BlastRadius", "FireRate", "Clip", "ReloadTime", "Range", "HeadshotX", "VsVehicles", "HitType"];
const ARMOR_STATS = ["StopsAny", "HealthBonus", "RunSpeedChange", "SprintChange", "StaminaChange"];
function itemStats(r) {
  const out = [];
  for (const F of [...WEAPON_STATS, ...ARMOR_STATS]) if (r.x[F] != null) out.push([lab(F), fmtOne("item", r, F, String(r.x[F]), true)]);
  for (const [k, v] of r.v) {
    if (SKIP_STAT.has(k) || !NUMERIC.test(v) || ftype("item", k) !== "num") continue;
    out.push([lab(k), fmtNumber(k, v)]);
  }
  return out;
}
function setCard(r) {
  const sid = val(r, "Set");
  const set = sid && (byId.get(sid) || []).find((x) => x.k === "set");
  if (!set) return "";
  return card("Item set", `<p>${rlink(set)}: ${(setPieces.get(sid) || []).length} pieces. ${bonusList(set)}</p>`);
}
function bonusList(set) {
  const by = group(vals(set, "Bonus").map(plainBonus), (b) => b.pieces);
  return `<ul class="plain">${[...by.entries()].sort((a, b) => a[0] - b[0]).map(([n, l]) => `<li>${n ? `With ${n} pieces: ` : ""}${l.map((b) => b.text).join(", ")}</li>`).join("")}</ul>`;
}
function pgItem(r) {
  const k = kindOf(r), from = r.x.From || [];
  const price = fnum(r, "CostCredits"), fp = fnum(r, "CostFactionPoints");
  const tokens = val(r, "CostTokens");
  const mods = [...vals(r, "Modifier"), ...vals(r, "Buff")];
  let h = card("At a glance", `${from.length ? `<p class="badges">${from.map((f) => badge(FROM_TEXT[f] || nice(f), f === "none" ? "dim" : "")).join("")}</p>` : ""}` + kv([
    ["Type", esc(ITEM_KIND[k] || nice(k))], ["Slot", val(r, "Slot") ? esc(nice(val(r, "Slot"))) : null],
    ["Armor class", val(r, "ArmorClass") ? esc(nice(val(r, "ArmorClass"))) : null], ["Weapon type", val(r, "Archetype") ? esc(nice(val(r, "Archetype"))) : null],
    ["Damage type", val(r, "DamageType") ? esc(nice(val(r, "DamageType"))) : null], ["Faction", val(r, "Faction") ? esc(nice(val(r, "Faction"))) : null],
    ["Standing needed", val(r, "RequiredRank") ? esc(val(r, "RequiredRank")) : null],
    ["Price", price ? cr(price) : null], ["Faction Points", fp ? num(fp) : null],
    ["Tokens", tokens ? esc(tokens).split(/,\s*/).map((t) => { const m = /^(\S+)\s+(\d+)$/.exec(t); const it = m && byId.get(m[1])?.[0]; return it ? `${rlink(it)} ×${m[2]}` : t; }).join(", ") : null],
    ["Sells for", val(r, "SellValue") && fnum(r, "SellValue") ? cr(fnum(r, "SellValue")) : null],
    ["Drops from level", val(r, "DropLevel") ? esc(val(r, "DropLevel")) : null],
    ["Crafted by", r.x.Crafter ? `${nameLink(r, r.x.Crafter)} <span class="faint">level ${esc(r.x.CraftLevel)}${r.x.Crafted && !["yes", "no"].includes(r.x.Crafted) ? ", " + esc(r.x.Crafted) : ""}</span>` : null],
    ["Dropped by", r.x.Droppers ? `${num(r.x.Droppers)} creatures and enemies` : null],
  ]));
  const stats = itemStats(r);
  if (stats.length || mods.length || r.x.ResistLaser != null || DAMAGE_TYPES.some((t) => r.x["Resist" + titleCase(t)] != null)) {
    h += card("Stats", kv(stats) + (r.x.Dps != null ? `<p class="fine">Weapon stats are for Standard grade, Mk 0.</p>` : "") + (r.x.StopsAny != null || r.x.StopsLaser != null ? `<p class="fine">Armor stats are for this piece worn alone, Standard grade, Mk 0. A whole set adds its pieces' shares, up to 90% a damage type.</p>` : "") + (mods.length ? `<ul class="plain">${mods.map((m) => `<li>${plainStat(m)}</li>`).join("")}</ul>` : "") + resistTable(r));
  }
  h += setCard(r);
  // Where to get it.
  const lines = new Map();
  const add = (kk, html) => (lines.get(kk) || lines.set(kk, []).get(kk)).push(html);
  const vs = sellers.get(r) || [];
  const sold = vs.filter((v) => val(v, "Type") !== "junk_dealer"), junk = vs.filter((v) => val(v, "Type") === "junk_dealer");
  for (const [type, list] of group(sold, (v) => val(v, "Type") || "gear_vendor")) {
    // By town, with the planet where two towns share a name (four Imperial Outposts).
    const twice = new Set(list.map((v) => v.c).filter((c, i, a) => a.indexOf(c) !== i));
    add(`${VENDOR_TYPE[type] || "Vendor"}s · ${cr(price)}`, `${list.length > 3 ? `Every ${esc((VENDOR_TYPE[type] || "vendor").toLowerCase())}: ` : ""}${list.map((v) => rlink(v, v.c && twice.has(v.c) && v.p ? `${v.c} (${v.p})` : v.c || v.n)).join(", ")}`);
  }
  const qms = new Map();
  for (const q of wareOf.get(r) || []) qms.set(q.key, q);
  for (const x of r.refs) if (["offer", "sabacc_offer", "blueprint"].includes(x.r.k)) for (const q of wareOf.get(x.r) || []) qms.set(q.key, q);
  for (const q of qms.values()) add("Quartermasters", rlinkAt(q));
  const droppers = new Map(), found = new Map();
  for (const x of r.refs) {
    if (x.r.k === "loot_table") {
      for (const y of x.r.refs) if (y.k === "LootTable") droppers.set(y.r.key, y.r); else if (y.k === "Loot") found.set(y.r.key, y.r);
      if (!x.r.refs.length) add("Dropped by", rlink(x.r));
    } else if (x.r.k === "container" && x.k === "Item") found.set(x.r.key, x.r);
    else if (x.r.k === "quest" && !x.at && (x.k === "Item" || x.k === "Choice")) add("Quest reward", rlinkAt(x.r) + (x.k === "Choice" ? ' <span class="faint">(a choice)</span>' : ""));
    else if (x.r.k === "blueprint") add("Taught by", rlinkAt(x.r));
    else if (x.r.k === "schematic" || x.r.k === "family") add("Crafted", rlink(x.r) + (val(x.r, "Profession") ? ` <span class="faint">${esc(prof(val(x.r, "Profession")))}</span>` : ""));
    else if (x.r.k === "bandit_type" && x.k === "Weapon") add("Carried by", rlinkAt(x.r));
    else if (x.r.k === "forge") add("Made at a forge", rlinkAt(x.r));
    else if (x.r.k === "ward_type" && x.k === "Weapon") add("Carried by", rlinkAt(x.r));
  }
  if (droppers.size) {
    const list = [...droppers.values()].sort(byLevelThenName).map((c) => rlink(c) + ` <span class="faint">${[val(c, "Level") ? "level " + val(c, "Level") : "", c.x.Planets && c.x.Planets.length ? c.x.Planets.slice(0, 2).join(", ") : c.p || ""].filter(Boolean).join(", ")}</span>`);
    add("Dropped by", capList(list, 12, "more"));
  }
  if (found.size) add("Found in", capList([...found.values()].map(rlinkAt), 12));
  if (junk.length) add("Junk dealers buy it", cr(fnum(r, "SellValue") || Math.max(1, Math.floor(price / 4))));
  const body = [...lines.entries()].map(([kk, l]) => `<div class="refgroup"><div class="rk">${esc(kk)}</div><p>${[...new Set(l)].join(", ")}</p></div>`).join("");
  h += card("Where to get it", body);
  return h;
}
const prof = (id) => byId.get(id)?.find((x) => x.k === "profession")?.n || id;

// ------------------------------------------------------------ creatures and enemies
function lootBlock(t) {
  const rows = [];
  for (const [k, v] of t.v) if (k === "Junk" || k === "Gear" || k === "Rare") { const [id, w] = v.split(/\s+/); rows.push({ k, id, w: parseFloat(w) || 0 }); }
  const sum = { Junk: 0, Gear: 0, Rare: 0 }; rows.forEach((x) => sum[x.k] += x.w);
  const gc = parseFloat(val(t, "GearChance"));
  return kv([["Credits", val(t, "CreditsMin") ? `${cr(val(t, "CreditsMin"))} – ${cr(val(t, "CreditsMax"))}` : null],
      ["Junk a kill", val(t, "JunkMin") ? `${esc(val(t, "JunkMin"))} – ${esc(val(t, "JunkMax"))}` : null],
      ["Items a kill, at most", val(t, "MostItems") ? esc(val(t, "MostItems")) : null],
      ["Gear chance", isNaN(gc) ? null : num(gc * 100, 1) + "%"]]) +
    (rows.length ? `<table class="wtable"><thead><tr><th>Drop</th><th>Kind</th><th>Chance within its kind</th></tr></thead><tbody>
    ${rows.map((x) => { const p = sum[x.k] ? 100 * x.w / sum[x.k] : 0; return `<tr><td>${linkValue(t, x.k, x.id)}</td><td class="muted">${x.k === "Gear" ? "gear" : x.k === "Rare" ? "rare" : "junk"}</td><td><span class="bar"><i style="width:${p}%"></i></span> ${num(p, 1)}%</td></tr>`; }).join("")}</tbody></table>` : "");
}
function specialsTable(r) {
  const names = r.x.SpecialAttacks || [];
  if (!names.length) return "";
  const recs = names.map((n) => ({ n, rec: (byName.get(n) || []).find((x) => x.k === "npc_special") }));
  return `<table class="wtable"><thead><tr><th>Attack</th><th>Delivery</th><th>Damage</th><th>Cooldown</th></tr></thead><tbody>${recs.map(({ n, rec }) =>
    `<tr><td>${rec ? rlink(rec) : esc(n)}</td><td>${rec && val(rec, "Delivery") ? esc(nice(val(rec, "Delivery"))) : ""}</td><td>${rec && val(rec, "Damage") ? num(fnum(rec, "Damage")) : ""}</td><td>${rec && val(rec, "Cooldown") ? num(fnum(rec, "Cooldown")) + " s" : ""}</td></tr>`).join("")}</tbody></table>`;
}
function pgCreature(r) {
  const mini = r.x.Miniboss === "yes";
  let h = card("At a glance", `<p class="badges">${mini ? badge("Miniboss", "hot") : r.x.Boss === "yes" ? badge("Boss", "hot") : ""}${r.x.Content ? badge(r.x.Content) : ""}${val(r, "Gang") ? badge(val(r, "Gang")) : ""}</p>` + kv([
    ["Level", esc(val(r, "Level")) + (r.x.LevelBand ? ` <span class="faint">(band ${esc(r.x.LevelBand)})</span>` : "")], ["Tier", esc(val(r, "Tier"))], ["Health", val(r, "Health") ? num(val(r, "Health")) : null],
    ["Damage", val(r, "Damage") ? esc(val(r, "Damage")) : mini && r.x.MinibossDamage ? `${num(r.x.MinibossDamage, 2)}× its weapon's` : null],
    ["Signature attack", r.x.SignatureAttack ? nameLink(r, r.x.SignatureAttack) : null], ["Behavior", val(r, "Behavior") || val(r, "Difficulty") ? esc(nice(val(r, "Behavior") || val(r, "Difficulty"))) : null],
    ["Weapon", val(r, "Weapon") ? linkValue(r, "Weapon", val(r, "Weapon")) : null], ["XP", val(r, "Xp") ? num(val(r, "Xp")) : null],
    ["Aggro range", val(r, "AggroRadius") ? esc(val(r, "AggroRadius")) : null], ["Respawns after", val(r, "RespawnTime") ? `${esc(val(r, "RespawnTime"))} s` : null],
  ]) + (mini ? `<p class="fine">A miniboss has its name in gold, hits harder than its kind and always drops gear. Its signature attack is marked on the ground first: step off the mark.</p>` : ""));
  const planets = r.x.Planets || [];
  const found = r.found || {};
  const places = [...new Set([...planets, ...Object.keys(found)])].sort();
  if (places.length) h += card("Where to find it", `<table class="wtable"><thead><tr><th>Planet</th><th>Lairs</th><th>Camps</th></tr></thead><tbody>${places.map((pl) => {
    const f = found[pl] || { lairs: 0, camps: [] }, planet = planetRec(pl);
    const camps = Array.isArray(f.camps) ? f.camps : [];
    return `<tr><td>${planet ? rlink(planet) : esc(pl)}</td><td>${esc(f.lairs || "")}</td><td>${camps.map(esc).join(", ")}</td></tr>`;
  }).join("")}</tbody></table>` + (places.some((pl) => /Alpha|veteran/.test(JSON.stringify(found[pl] || ""))) ? `<p class="fine">Alphas and veterans are among the numbers given. Each has twice the health of its kind, hits harder, counts as two for a quest and pays twice.</p>` : ""));
  h += card("Special attacks", specialsTable(r), (r.x.SpecialAttacks || []).length || "");
  const enc = [...new Map(r.refs.filter((x) => x.r.k === "encounter").map((x) => [x.r.key, x.r])).values()];
  if (enc.length) h += card("Fights in dungeons", chips(enc.map((e) => chip(`${rlink(e)} <span class="faint">${esc(e.x.Dungeon || "")}</span>`))));
  const lt = val(r, "LootTable");
  const t = lt && (byId.get(lt) || []).filter((x) => x.k === "loot_table");
  if (t && t.length) { const tt = pick(t, r); h += card("Drops", lootBlock(tt), rlink(tt, "loot table")); }
  return h;
}
function pgSpecial(r) {
  const users = specialUsers.get(r.n) || [];
  return card("Used by", users.length ? sortTable([
    { label: "Name", get: (c) => c.n, fmt: (c) => rlink(c) },
    { label: "Level", num: true, get: (c) => fnum(c, "Level") || null, fmt: (c) => esc(val(c, "Level") || "") },
    { label: "Planets", get: (c) => (c.x.Planets || []).join(", "), fmt: (c) => (c.x.Planets || []).map((p) => nameLink(c, p)).join(", ") },
    { label: "Kind", get: (c) => c.k, fmt: (c) => esc(ONE[c.k]) },
  ], users, { sort: 1, limit: 30 }) : "", users.length || "");
}
function pgLoot(r) {
  const by = r.refs.filter((x) => x.k === "LootTable");
  return card("Drops", lootBlock(r)) + card("Dropped by", capChips(by.map((x) => chip(rlinkAt(x.r)))), by.length || "") +
    card("Found in", capChips(r.refs.filter((x) => x.k === "Loot").map((x) => chip(rlinkAt(x.r)))));
}

// ------------------------------------------------------------ dungeons
const bossIds = (e, key) => vals(e, key).map((v) => v.split(/\s+/)).map((p) => key === "Ward" ? { when: p[0], id: p[1], n: p[2], rest: p } : { id: p[0] });
function bossLink(id) {
  const b = (byId.get(id) || []).find((x) => x.k === "bandit_type" || x.k === "creature_type");
  return b ? `${rlink(b)} <span class="faint">level ${esc(val(b, "Level") || "?")}</span>` : esc(id);
}
function wardLink(id) {
  const w = (byId.get(id) || []).find((x) => x.k === "ward_type");
  return w ? rlink(w) : esc(id);
}
function encounterLine(e, withName = true) {
  const bosses = vals(e, "Boss").map((v) => bossLink(v.split(/\s+/)[0]));
  const wards = new Map();
  for (const v of vals(e, "Ward")) { const p = v.split(/\s+/); const id = p[1], n = parseInt(p[2], 10); if (!wards.has(id)) wards.set(id, n || 1); }
  const req = vals(e, "Requires")[0];
  const prev = req && R.find((x) => x.k === "encounter" && x.x.Dungeon === e.x.Dungeon && vals(x, "Sets").includes(req));
  return `<li>${withName ? `<strong>${rlink(e)}</strong>` : ""}${prev ? ` <span class="faint">opens after ${rlink(prev)}</span>` : ""}
    ${bosses.length ? `<div>Bosses: ${bosses.join(", ")}</div>` : ""}
    ${wards.size ? `<div>Protect or face: ${[...wards.entries()].map(([id, n]) => `${wardLink(id)}${n > 1 ? ` ×${n}` : ""}`).join(", ")}</div>` : ""}</li>`;
}
function instanceQuests(i) { return [...instOf.get(i).quests].sort(byLevelThenName); }
function pgInstance(r) {
  const info = instOf.get(r);
  const exit = (val(r, "Exit") || "").split(/\s+/);
  const planet = r.p ? planetRec(r.p) : null;
  const loc = exit.length >= 3 ? `${Math.round(exit[exit.length - 2])}, ${Math.round(exit[exit.length - 1])}` : "";
  let h = card("At a glance", kv([
    ["Planet", planet ? rlink(planet) : esc(r.p)], ["Players", val(r, "MaxPlayers") ? `Up to ${esc(val(r, "MaxPlayers"))}` : null],
    ["Time limit", val(r, "Minutes") ? esc(minutes(val(r, "Minutes"))) : null],
    ["Encounters", info.enc.length || null], ["Bosses", r.x.Bosses || null],
    ["Entrance near", loc ? `<span class="coord">${esc(loc)}</span> ${copyBtn(loc)}` : null],
  ]));
  if (info.enc.length) h += card("Encounters, in order", `<ol class="encounters">${info.enc.map((e) => encounterLine(e)).join("")}</ol>`, info.enc.length);
  const quests = instanceQuests(r);
  if (quests.length) h += card("Quests", chainList(quests), quests.length);
  if (info.containers.length) h += card("Chests and containers", containerTable(info.containers), info.containers.length);
  if (info.zones.length) h += card("Hazards", info.zones.map((z) => `<div class="refgroup">${rlink(z)}<p class="muted">${esc(val(z, "DamageText") || "")}</p></div>`).join(""));
  // What the bosses carry.
  const items = new Map();
  for (const e of info.enc) for (const v of vals(e, "Boss")) {
    const b = (byId.get(v.split(/\s+/)[0]) || []).find((x) => x.k === "bandit_type");
    const lt = b && (byId.get(val(b, "LootTable")) || []).find((x) => x.k === "loot_table");
    if (lt) for (const [k, line] of lt.v) if (k === "Gear" || k === "Rare") { const it = (byId.get(line.split(/\s+/)[0]) || []).find((x) => x.k === "item"); if (it) items.set(it.key, it); }
  }
  if (items.size) h += card("Gear the bosses can drop", capChips([...items.values()].sort(cmpName).map((it) => chip(rlink(it))), 24), items.size);
  return h;
}
function containerTable(list) {
  return sortTable([
    { label: "Container", get: (c) => c.n, fmt: (c) => rlink(c) },
    { label: "Level", num: true, get: (c) => fnum(c, "Level") || null, fmt: (c) => esc(val(c, "Level") || "") },
    { label: "Holds", get: (c) => val(c, "Item") || val(c, "Loot"), fmt: (c) => val(c, "Item") ? linkValue(c, "Item", val(c, "Item")) : val(c, "Loot") ? linkValue(c, "Loot", val(c, "Loot")) : "" },
    { label: "Guarded by", get: (c) => val(c, "Guard"), fmt: (c) => val(c, "Guard") ? bossLink(val(c, "Guard").split(/\s+/)[0]) + ((val(c, "Guard").split(/\s+/)[1] || "1") !== "1" ? ` ×${esc(val(c, "Guard").split(/\s+/)[1])}` : "") : "" },
    { label: "Refills", num: true, get: (c) => fnum(c, "Refill") || null, fmt: (c) => val(c, "Refill") ? esc(minutes(fnum(c, "Refill") / 60) || fnum(c, "Refill") + " s") : "" },
  ], list, { limit: 20 });
}
function pgEncounter(r) {
  const inst = (byName.get(r.x.Dungeon) || []).find((x) => x.k === "instance" && (!r.p || x.p === r.p)) || (byName.get(r.x.Dungeon) || [])[0];
  let h = card("The fight", kv([["Dungeon", inst ? rlink(inst) : esc(r.x.Dungeon)], ["Planet", r.p ? nameLink(r, r.p) : null],
    ["Must stay alive", val(r, "MustLive") ? linkValue(r, "MustLive", val(r, "MustLive")) : null],
    ["Fails when", val(r, "FailDeaths") ? `${esc(val(r, "FailDeaths"))} allies die` : null], ["Shielded bosses", val(r, "Shielded") === "yes" ? "Yes" : null]]) +
    `<ul class="enc">${encounterLine(r, false)}</ul>` +
    (val(r, "StartText") ? `<blockquote>${esc(val(r, "StartText"))}</blockquote>` : "") + (val(r, "WinText") ? `<p class="muted"><b>When it is won:</b> ${esc(val(r, "WinText"))}</p>` : "") +
    (val(r, "FailText") ? `<p class="muted"><b>When it is lost:</b> ${esc(val(r, "FailText"))}</p>` : ""));
  return h;
}
function pgZone(r) {
  const d = (val(r, "Damage") || "").split(/\s+/);
  const worn = (val(r, "ImmuneWorn") || "").split(/\s*,\s*/).filter(Boolean);
  return card("The hazard", kv([
    ["Where", r.c ? esc(r.c) + (r.p ? `, ${nameLink(r, r.p)}` : "") : null],
    ["Damage", d[0] ? `${pct(+d[0], 1)} of your health every ${esc(d[1])} s${d[2] ? ` (${esc(d[2])})` : ""}` : null],
    ["Effect", vals(r, "Hazard").length ? `${esc(val(r, "HazardName") || "Hazard")}: ${vals(r, "Hazard").map(plainStat).join(", ")}${val(r, "HazardMinutes") ? ` for ${esc(val(r, "HazardMinutes"))} minutes` : ""}` : null],
    ["No vehicles", val(r, "NoVehicles") === "yes" ? "Yes" : null],
    ["Protected by", worn.length ? worn.map((w) => linkValue(r, "ImmuneWorn", w)).join(", ") : val(r, "Immune") ? esc(val(r, "Immune")) : null],
  ]) + (val(r, "DamageText") ? `<p class="summary">${esc(val(r, "DamageText"))}</p>` : "") + (val(r, "ImmuneHint") ? `<p class="muted">${esc(val(r, "ImmuneHint"))}</p>` : ""));
}

// ------------------------------------------------------------ places
function pgSite(r) {
  const loc = r.x.Location;
  const sameContent = (byKind.get("site") || []).filter((s) => s !== r && s.p === r.p).sort(cmpName);
  return card("Landmark", kv([["Planet", r.p ? nameLink(r, r.p) : null], ["Type", esc(r.x.Content || "")],
    ["Coordinates", loc ? `<span class="coord">${esc(loc)}</span> ${copyBtn(loc)}` : null]]) +
    `<p class="muted">In game, open the map (M) and right-click the place to set a waypoint.</p>`) +
    card(`More on ${r.p || "this planet"}`, capChips(sameContent.map((s) => chip(rlink(s))), 20), sameContent.length || "");
}
function creatureTable(list) {
  return sortTable([
    { label: "Name", get: (c) => c.n, fmt: (c) => rlink(c) + (c.x.Miniboss === "yes" ? ` ${badge("Miniboss", "hot")}` : "") },
    { label: "Level", num: true, get: (c) => fnum(c, "Level") || null, fmt: (c) => esc(val(c, "Level") || "") },
    { label: "Tier", num: true, get: (c) => fnum(c, "Tier") || null, fmt: (c) => esc(val(c, "Tier") || "") },
    { label: "Behavior", get: (c) => val(c, "Behavior") || val(c, "Difficulty"), fmt: (c) => esc(nice(val(c, "Behavior") || val(c, "Difficulty") || "")) },
    { label: "Gang", get: (c) => val(c, "Gang"), fmt: (c) => esc(val(c, "Gang") || "") },
    { label: "Lairs", num: true, get: (c) => c.x.Lairs || null, fmt: (c) => c.x.Lairs ? num(c.x.Lairs) : "" },
    { label: "Camps", num: true, get: (c) => c.x.Camps || null, fmt: (c) => c.x.Camps ? num(c.x.Camps) : "" },
  ], list, { sort: 1, limit: 30 });
}
function pgPlanet(r) {
  const here = (c) => c.p === r.n || (c.x.Planets || []).includes(r.n) || (c.found && c.found[r.n]);
  let h = "";
  const towns = listOf("town").filter((t) => t.p === r.n).sort(cmpName);
  h += card("Towns", chips(towns.map((t) => chip(rlink(t)))), towns.length);
  const inst = (byKind.get("instance") || []).filter((i) => i.p === r.n);
  h += card("Dungeons and heroics", chips(inst.map((i) => chip(`${rlink(i, instLabel(i))} <span class="faint">up to ${esc(val(i, "MaxPlayers") || "?")} players</span>`))), inst.length || "");
  const fauna = (byKind.get("creature_type") || []).filter(here);
  const foes = (byKind.get("bandit_type") || []).filter(here);
  const lk = (kind) => `#/k/${kind}?f.Planet=${enc(r.n)}`;
  h += card("Creatures", creatureTable(fauna) + `<p class="fine"><a href="${lk("creature_type")}">Filter creatures on ${esc(r.n)} by level, tier and more</a></p>`, fauna.length);
  h += card("Enemies", creatureTable(foes) + `<p class="fine"><a href="${lk("bandit_type")}">Filter enemies on ${esc(r.n)}</a></p>`, foes.length);
  const sites = (byKind.get("site") || []).filter((s) => s.p === r.n).sort(cmpName);
  h += card("Landmarks", chips(sites.map((s) => chip(rlink(s)))) + `<p class="fine"><a href="${lk("site")}">All landmarks on ${esc(r.n)}, with coordinates</a></p>`, sites.length || "");
  const zones = (byKind.get("zone") || []).filter((s) => s.p === r.n);
  h += card("Hazard zones", chips(zones.map((s) => chip(rlinkAt(s)))), zones.length || "");
  const fares = (byKind.get("fare") || []).filter((f) => val(f, "From") === r.n || val(f, "To") === r.n);
  h += card("Starship fares", fares.length ? `<table class="wtable"><tbody>${fares.map((f) => { const other = val(f, "From") === r.n ? val(f, "To") : val(f, "From"); const o = byName.get(other)?.[0]; return `<tr><td>${o ? rlink(o) : esc(other)}</td><td>${cr(val(f, "Credits"))}</td></tr>`; }).join("")}</tbody></table>` : "");
  const quests = (byKind.get("quest") || []).filter((q) => q.p === r.n || slug(val(q, "Planet")) === slug(r.n));
  const byContent = [...group(quests, (q) => q.x.Content || "Other").entries()];
  h += card("Quests", `<p>${byContent.map(([c, l]) => `<a href="#/k/quest?f.Planet=${enc(r.n)}&f.Content=${enc(c)}&s=Level">${esc(c)}: ${l.length}</a>`).join(" · ")}</p>` + questTable(quests.sort(byLevelThenName), { limit: 15 }), quests.length || "");
  return h;
}
function pgTown(r) {
  const s = r.svc || {};
  const profs = (r.x.Trainers || []);
  const svc = Object.entries(s).filter(([k]) => k !== "trainer").map(([k, n]) => [SERVICE[k] || lab(k), num(n)]);
  let h = "";
  if (r.p) { const pl = planetRec(r.p); if (pl) h += card("Planet", `<p>${rlink(pl)}</p>`); }
  h += card("Trainers", chips(profs.map((p) => { const pr = profByName(p); return chip(pr ? rlink(pr) : esc(p)); })), profs.length || "");
  h += card("Services", kv(svc));
  const here = R.filter((x) => (x.k === "vendor" || x.k === "quartermaster") && x.c === r.n && x.p === r.p);
  h += card("Vendors & quartermasters", chips(here.map((x) => chip(`${rlink(x)} <span class="faint">${esc(x.k === "vendor" ? VENDOR_TYPE[val(x, "Type") || "gear_vendor"] || "" : "Quartermaster")}</span>`))));
  const quests = (byKind.get("quest") || []).filter((q) => q.x.Town === r.n && q.p === r.p);
  h += card("Quests given here", questTable(quests.sort(byLevelThenName), { noTown: true, limit: 25 }), quests.length || "");
  const npcs = (byKind.get("npc") || []).filter((n) => n.x.Town === r.n && n.p === r.p).sort(cmpName);
  h += card("Quest NPCs", capChips(npcs.map((n) => chip(rlink(n))), 24), npcs.length || "");
  return h;
}
function pgNpc(r) {
  const info = npcQ.get(r) || { gives: new Set(), turnin: new Set(), steps: new Set() };
  const town = townOfNpc(r);
  const plain = new Set([...info.gives, ...info.turnin]);
  let h = card("Quest NPC", kv([["Town", town ? rlink(town) : r.x.Town ? esc(r.x.Town) : null], ["Planet", r.p ? nameLink(r, r.p) : null]]));
  h += card("Gives", questTable([...info.gives].sort(byLevelThenName), { noTown: true }), info.gives.size || "");
  const takes = [...info.turnin].filter((q) => !info.gives.has(q));
  h += card("Takes quests back", questTable(takes.sort(byLevelThenName), { noTown: true }), takes.length || "");
  const steps = [...info.steps].filter((q) => !plain.has(q));
  h += card("Appears in", capChips(steps.sort(byLevelThenName).map((q) => chip(`${rlink(q)} <span class="faint">level ${esc(val(q, "Level") || "?")}</span>`))), steps.length || "");
  return h;
}

// ------------------------------------------------------------ looks, sets, forges
function pgSet(r) {
  const pieces = (setPieces.get(r.i) || []).slice().sort(cmpName);
  return card("Bonuses", bonusList(r)) + card("Pieces", pieces.length ? sortTable([
    { label: "Piece", get: (c) => c.n, fmt: (c) => rlink(c) }, { label: "Slot", get: (c) => val(c, "Slot"), fmt: (c) => esc(nice(val(c, "Slot") || "")) },
    { label: "Obtained from", get: (c) => (c.x.From || []).join(", "), fmt: (c) => esc((c.x.From || []).map((f) => FROM_TEXT[f] || nice(f)).join(", ")) },
  ], pieces) : "", pieces.length || "");
}
function pgDye(r) {
  const m = /^(\d+)\s+(\d+)\s+(\d+)/.exec(val(r, "Color") || "");
  return card("The color", (m ? `<div class="bigswatch" style="background:rgb(${m[1]},${m[2]},${m[3]})"></div>` : "") + kv([
    ["Color", m ? esc(hex(m)) + ` <span class="faint">(${m[1]}, ${m[2]}, ${m[3]})</span>` : null],
    ["For", val(r, "Faction") ? esc(nice(val(r, "Faction"))) : val(r, "Neutral") === "yes" ? "Everyone" : null],
    ["Cost", val(r, "CostFactionPoints") ? `${num(fnum(r, "CostFactionPoints"))} Faction Points` : null], ["Standing needed", val(r, "Rank") ? esc(val(r, "Rank")) : null],
    ["You start with it", val(r, "Known") === "yes" ? "Yes" : null]]));
}
function pgForge(r) {
  const [trade, lvl] = (val(r, "Trade") || "").split(/\s+/);
  const inputs = (val(r, "Inputs") || "").split(/\s*,\s*/).filter(Boolean);
  const recipes = vals(r, "Recipe").map((v) => v.split(/\s+/));
  return card("The forge", kv([["Where", r.c ? esc(r.c) + (r.p ? `, ${nameLink(r, r.p)}` : "") : null],
      ["Trade", trade ? `${profByName(nice(trade)) ? rlink(profByName(nice(trade))) : esc(nice(trade))}${lvl ? ` <span class="faint">level ${esc(lvl)}</span>` : ""}` : null],
      ["Each piece needs", inputs.length ? inputs.map((i) => linkValue(r, "Inputs", i)).join(", ") : null]])) +
    card("Makes", recipes.length ? `<table class="wtable"><thead><tr><th>From</th><th>Into</th></tr></thead><tbody>${recipes.map((p) => `<tr><td>${linkValue(r, "Recipe", p[0])}</td><td>${linkValue(r, "Recipe", p[1] || "")}</td></tr>`).join("")}</tbody></table>` : "", recipes.length || "");
}
function pgCity(r) {
  return card("Rules", kv(r.v.map(([k, v]) => [lab(k), fmtOne("city", r, k, v, false)])));
}
function pgSpecialization(r) {
  return card("What it does", `<p class="summary">${esc(val(r, "Effect") || "")}</p>` + kv([["Upkeep", val(r, "Upkeep") ? cr(val(r, "Upkeep")) + " a week" : null], ["Needs perk", val(r, "Perk") ? linkValue(r, "Perk", val(r, "Perk")) : null]]));
}
function pgVehicle(r) {
  const k = ["MaxHealth", "ForwardSpeed", "BoostSpeed", "ReverseSpeed", "StrafeSpeed", "Acceleration", "TurnRate", "SetAltitude"];
  const items = (byKind.get("item") || []).filter((i) => i.refs.length && val(i, "Vehicle") === val(r, "Name"));
  return card("At a glance", kv([["Type", esc(nice(val(r, "Kind") || ""))], ...k.filter((f) => val(r, f)).map((f) => [lab(f), fmtNumber(f, val(r, f))])])) +
    card("Item", chips(items.map((i) => chip(rlink(i)))));
}
function pgWard(r) {
  const enc = [...new Map(r.refs.filter((x) => x.r.k === "encounter").map((x) => [x.r.key, x.r])).values()];
  return card("At a glance", kv([["Health", val(r, "Health") ? num(fnum(r, "Health")) : null], ["Damage", val(r, "Damage") ? num(fnum(r, "Damage")) : null],
    ["Range", esc(val(r, "Range") || "") || null], ["Attacks every", val(r, "AttackCooldown") ? `${esc(val(r, "AttackCooldown"))} s` : null], ["Damage type", val(r, "DamageType") ? esc(nice(val(r, "DamageType"))) : null],
    ["Weapon", val(r, "Weapon") ? linkValue(r, "Weapon", val(r, "Weapon")) : null]])) +
    card("Appears in", chips(enc.map((e) => chip(`${rlink(e)} <span class="faint">${esc(e.x.Dungeon || "")}</span>`))), enc.length || "");
}
function pgContainer(r) {
  const lt = val(r, "Loot") && (byId.get(val(r, "Loot")) || []).find((x) => x.k === "loot_table");
  return card("The container", kv([["Where", r.c ? esc(r.c) + (r.p && r.p !== r.c ? `, ${nameLink(r, r.p)}` : "") : null], ["Level", val(r, "Level") ? esc(val(r, "Level")) : null],
    ["Holds", val(r, "Item") ? linkValue(r, "Item", val(r, "Item")) : null], ["Guarded by", val(r, "Guard") ? bossLink(val(r, "Guard").split(/\s+/)[0]) : null],
    ["Refills after", val(r, "Refill") ? esc(minutes(fnum(r, "Refill") / 60) || val(r, "Refill") + " s") : null]])) + (lt ? card("Loot", lootBlock(lt), rlink(lt, "loot table")) : "");
}

// ------------------------------------------------------------ the rest, as before
function pgOther(r) {
  let h = "";
  if (r.k === "vendor") {
    const type = val(r, "Type") || "gear_vendor";
    const stock = (D.stock[type] || []).map((k) => byKey.get(k)).filter(Boolean);
    const buys = type === "junk_dealer";
    h += card(buys ? "Buys" : "Sells", [...group(stock, kindOf).entries()].sort((a, b) => (ITEM_KIND[a[0]] || a[0]).localeCompare(ITEM_KIND[b[0]] || b[0])).map(([k, list]) =>
      `<div class="refgroup"><div class="rk">${esc(ITEM_KIND[k] || k)} <span class="faint">${list.length}</span></div>${capChips(list.sort((a, b) => a.n.localeCompare(b.n)).map((it) =>
        chip(`${rlink(it)} <span class="faint">${cr(buys ? fnum(it, "SellValue") || Math.max(1, Math.floor(fnum(it, "CostCredits") / 4)) : fnum(it, "CostCredits"))}</span>`)), 60)}</div>`).join(""),
      `${VENDOR_TYPE[type] || type}${r.c ? " in " + esc(r.c) : ""}`);
  }
  if (r.k === "quartermaster") {
    const wares = (r.wares || []).map((k) => byKey.get(k)).filter(Boolean);
    h += card("Wares", [...group(wares, (w) => w.k === "item" ? "Items for Faction Points" : LABEL[w.k]).entries()].map(([g, l]) =>
      `<div class="refgroup"><div class="rk">${esc(g)} <span class="faint">${l.length}</span></div>${capChips(l.map((w) => chip(`${rlink(w)}${w.k === "item" ? ` <span class="faint">${num(fnum(w, "CostFactionPoints"))} FP</span>` : val(w, "Rank") ? ` <span class="faint">${esc(val(w, "Rank"))}</span>` : ""}`)), 60)}</div>`).join(""));
  }
  if (["offer", "sabacc_offer", "blueprint", "basic"].includes(r.k)) {
    const items = [...new Set(vals(r, r.k === "sabacc_offer" ? "Cards" : "Items").flatMap((v) => v.split(",").map((s) => s.trim()).flatMap((g) => isGlob(g) ? globItems(g) : (byId.get(g) || []).filter((x) => x.k === "item"))))];
    h += card(r.k === "blueprint" ? "Teaches crafters to make" : r.k === "basic" ? "Anyone can buy these" : "Sells", capChips(items.map((it) => chip(rlink(it))), 60), items.length);
    h += card("Sold by", chips((wareOf.get(r) || []).map((q) => chip(rlinkAt(q)))));
  }
  if (r.k === "profession") {
    if (val(r, "Earns")) h += card("How it levels", `<p>${esc(val(r, "Earns"))}</p>`);
    const perks = R.filter((p) => p.k === "perk" && p.pk === r.key).sort((a, b) => (fnum(a, "Level") - fnum(b, "Level")) || String(val(a, "Choice")).localeCompare(val(b, "Choice")));
    if (perks.length) h += card("Perks", `<table class="wtable"><thead><tr><th>Level</th><th>Tier</th><th>Perk</th><th>What it does</th></tr></thead><tbody>
      ${perks.map((p) => `<tr><td>${esc(val(p, "Level"))}</td><td>${esc(val(p, "Choice"))}</td><td>${rlink(p)}</td><td class="muted">${esc(val(p, "Description"))}</td></tr>`).join("")}</tbody></table>`, perks.length);
    const abil = R.filter((a) => a.k === "ability" && val(a, "Profession") === r.i);
    h += card("Abilities", abil.map((a) => `<div class="refgroup">${rlink(a)} <span class="faint">level ${esc(val(a, "Level"))}</span><p class="muted">${esc(val(a, "Description"))}</p></div>`).join(""));
    const towns = listOf("town").filter((t) => (t.svc?.trainer || []).includes(r.i));
    h += card("Trainers", chips(towns.map((t) => chip(rlinkAt(t)))), towns.length ? `in ${towns.length} towns` : "");
  }
  if (r.k === "battlefield") {
    const teams = (r.ch || []).filter((c) => c.k === "team");
    h += card("Sides", chips(teams.map((t) => chip(esc(val(t, "Name"))))));
  }
  return h;
}
const PAGE_OF = {
  quest: pgQuest, item: pgItem, creature_type: pgCreature, bandit_type: pgCreature, loot_table: pgLoot, npc_special: pgSpecial,
  instance: pgInstance, encounter: pgEncounter, zone: pgZone, site: pgSite, planet: pgPlanet, town: pgTown, hub: pgTown, npc: pgNpc,
  companion: pgCompanion, companion_augment: pgCompanionAugment, companion_perk: pgCompanionPerk,
  set: pgSet, dye: pgDye, forge: pgForge, city: pgCity, specialization: pgSpecialization, vehicle: pgVehicle, ward_type: pgWard, container: pgContainer,
};
// Kinds whose page already says it all: the raw fields go in a fold.
const FOLD_DETAILS = new Set(["companion", "companion_augment", "companion_perk", "town", "hub", "planet", "item", "quest", "creature_type", "bandit_type", "instance", "encounter", "zone", "site", "set", "dye", "forge", "city", "specialization", "vehicle", "ward_type", "container", "npc", "loot_table"]);
const HIDE_DETAIL = new Set(["Id", "Name", "Title", "Description", "Summary", "Done", "Label", "Resist", "Modifier", "Buff", "Bonus", "Arrival", "Exit", "Room", "Sets", "Boss", "Ward"]);
function fieldsTable(r, fields) {
  const m = new Map();
  for (const [k, v] of fields) if (!HIDE_DETAIL.has(k)) (m.get(k) || m.set(k, []).get(k)).push(v);
  if (r.x) for (const [k, v] of Object.entries(r.x)) if (!m.has(k) && !HIDE_DETAIL.has(k) && v != null && !(r.k === "quest" || FOLD_DETAILS.has(r.k))) m.set(k, Array.isArray(v) ? v.map(String) : [String(v)]);
  const rows = [...m.entries()];
  return rows.length ? `<table class="fields"><tbody>${rows.map(([k, vs]) => `<tr><th>${esc(lab(k))}</th><td>${vs.map((v) => fmtOne(r.k, r, k, v, false)).join("<br>")}</td></tr>`).join("")}</tbody></table>` : "";
}
function refsBlock(r) {
  if (!r.refs.length) return "";
  const groups = new Map();
  for (const x of r.refs) {
    const g = `${LABEL[x.r.k] || x.r.k} · ${lab(x.k)}`;
    (groups.get(g) || groups.set(g, new Map()).get(g)).set(x.r.key, x);
  }
  return [...groups.entries()].sort((a, b) => b[1].size - a[1].size).map(([g, m]) => `<div class="refgroup"><div class="rk">${esc(g)} <span class="faint">${m.size}</span></div>
    ${chips([...m.values()].slice(0, 150).map((x) => chip(`${rlink(x.r)}${where(x.r) && where(x.r) !== where(r) ? ` <span class="faint">${esc(where(x.r))}</span>` : ""}${x.at ? ` <span class="faint">${esc(x.at)}</span>` : ""}`)))}
    ${m.size > 150 ? `<span class="faint">+${m.size - 150} more</span>` : ""}</div>`).join("");
}
function viewRecord(key) {
  const r = byKey.get(key);
  if (!r) {
    const alt = R.filter((x) => x.key.split(/[@~]/)[0] === key.split(/[@~]/)[0]);
    return `<div class="wcard"><h3>Not in this release</h3><p class="muted">There's no <code>${esc(key)}</code> in the current data${alt.length ? `; perhaps ${alt.map((x) => rlinkAt(x)).join(", ")}` : ""}. It may have been renamed or removed.</p></div>`;
  }
  document.title = `${r.n} · SWBFO wiki`;
  const parent = r.pk && byKey.get(r.pk);
  const desc = val(r, "Description");
  const kindList = r.k === "hub" ? "town" : r.k;
  const body = (PAGE_OF[r.k] ? PAGE_OF[r.k](r) : "") + pgOther(r);
  const fields = fieldsTable(r, r.k === "quest" ? [] : r.v);
  const details = FOLD_DETAILS.has(r.k) && fields ? `<details class="wcard spoiler"><summary><h3>All fields</h3></summary>${fields}</details>` : card("Details", fields);
  return `<div class="whead"><p class="kicker"><a href="${kindHref(kindList)}">${esc(ONE[r.k] || r.k)}</a>${where(r) ? ` · ${esc(where(r))}` : ""}${parent ? ` · ${rlink(parent)}` : ""}</p>
      <h1>${esc(r.n)}</h1>${desc ? `<p class="lead">${esc(desc)}</p>` : ""}${r.k === "item" ? `<p><button type="button" class="button cmpbtn" data-cmp="${esc(r.key)}">Compare</button></p>` : ""}</div>
    ${body}
    ${details}
    ${(r.ch || []).filter((c) => r.k !== "quest" && c.k !== "team" && c.k !== "place").map((c) => card(lab(c.k), fieldsTable(r, c.v))).join("")}
    ${card("Mentioned in", refsBlock(r), new Set(r.refs.map((x) => x.r.key)).size || "")}`;
}

// ------------------------------------------------------------ index pages
const instLabel = (i) => (byName.get(i.n) || []).filter((x) => x.k === "instance").length > 1 ? `${i.n} (${nice(i.i.split("_").pop())})` : i.n;
function pageHead(kicker, title, lead) {
  document.title = `${title} · SWBFO wiki`;
  return `<div class="whead"><p class="kicker">${esc(kicker)}</p><h1>${esc(title)}</h1>${lead ? `<p class="lead">${esc(lead)}</p>` : ""}</div>`;
}
const levelRange = (qs) => {
  const ls = qs.map((q) => fnum(q, "Level")).filter((n) => n > 0);
  return ls.length ? (Math.min(...ls) === Math.max(...ls) ? String(Math.min(...ls)) : `${Math.min(...ls)}–${Math.max(...ls)}`) : "";
};
const mostCommon = (list) => { const m = new Map(); for (const x of list) if (x) m.set(x, (m.get(x) || 0) + 1); return [...m.entries()].sort((a, b) => b[1] - a[1]).map((e) => e[0]); };

function parks() {
  const m = group((byKind.get("quest") || []).filter((q) => q.x.Content === "Themepark"), (q) => val(q, "Park") || "");
  return [...m.entries()].map(([id, quests]) => ({
    id, quests, name: id ? parkName(id) : "Themepark collections and side quests",
    planets: mostCommon(quests.map((q) => q.x.Planet || q.p)),
    lo: id ? Math.min(...quests.map((q) => fnum(q, "Level") || 999)) : 999, hi: Math.max(...quests.map((q) => fnum(q, "Level"))),
    towns: mostCommon(quests.map((q) => q.x.Town)),
  })).sort((a, b) => a.lo - b.lo || collator.compare(a.name, b.name));
}
function viewThemeparks() {
  const ps = parks();
  return pageHead("Quests", "Themeparks", "Long quest chains set in one place, with their own enemies and rewards.") +
    card("All themeparks", sortTable([
      { label: "Themepark", get: (p) => p.name, fmt: (p) => p.id ? `<a href="#/themepark/${enc(p.id)}">${esc(p.name)}</a>` : esc(p.name) },
      { label: "Planet", get: (p) => p.planets[0], fmt: (p) => p.planets.slice(0, 2).map((x) => nameLink({}, x)).join(", ") },
      { label: "Levels", num: true, get: (p) => p.lo, fmt: (p) => esc(levelRange(p.quests)) },
      { label: "Quests", num: true, get: (p) => p.quests.length, fmt: (p) => num(p.quests.length) },
      { label: "Hub town", get: (p) => p.towns[0], fmt: (p) => esc(p.towns[0] || "") },
    ], ps, { sort: 2, limit: 100 }), ps.length) +
    `<p class="fine">Prefer a list you can filter? <a href="#/k/quest?f.Content=Themepark&s=Level">All themepark quests</a>.</p>`;
}
function viewThemepark(id) {
  const p = parks().find((x) => x.id === id);
  if (!p) return `<div class="wcard"><h3>No such themepark</h3><p class="muted"><a href="#/themeparks">See all themeparks</a>.</p></div>`;
  return pageHead("Themeparks", p.name) + card("About", kv([["Planet", p.planets.map((x) => nameLink({}, x)).join(", ")], ["Levels", esc(levelRange(p.quests))], ["Quests", p.quests.length], ["Town", p.towns[0] ? esc(p.towns[0]) : null]])) +
    card("In order", chainList(p.quests), p.quests.length) + card("Table", questTable(p.quests.slice().sort(byLevelThenName), { limit: 20 }));
}

function viewQuestlines() {
  const quests = byKind.get("quest") || [];
  const starter = quests.filter((q) => q.x.Content === "Getting Started");
  const legacy = quests.filter((q) => q.x.Content === "Legacy");
  const chapters = [...group(legacy, (q) => (/^legacy_(\d+)_/.exec(q.i || "") || [0, 0])[1]).entries()].sort((a, b) => a[0] - b[0]);
  const chap = ([n, list]) => {
    const planets = mostCommon(list.map((q) => q.x.Planet || q.p));
    return `<details class="wcard spoiler"><summary><h3>${n > 0 ? `Chapter ${n}` : "More Legacy quests"} <small>${esc(planets.join(", "))} · level ${esc(levelRange(list))} · ${list.length} quests</small></h3></summary>${chainList(list)}</details>`;
  };
  return pageHead("Quests", "Questlines", "The Getting Started quests and the Legacy questline, each in the order you meet them. Quests listed with \"or instead\" rule each other out: you can take only one of them.") +
    card("Getting Started", `<p class="muted">Mos Eisley, from your first minutes to your first ship.</p>` + chainList(starter), starter.length) +
    `<h2 class="subhead">Legacy</h2>` + chapters.map(chap).join("") +
    `<p class="fine">Other quests: <a href="#/themeparks">themeparks</a>, <a href="#/dungeons">dungeon and heroic quests</a>, and <a href="#/k/quest?f.Content=Town&s=Level">town quests</a> (also on each town's page).</p>`;
}

function viewDungeons() {
  const insts = (byKind.get("instance") || []);
  const covered = new Set();
  for (const i of insts) for (const q of instOf.get(i).quests) covered.add(q);
  const other = (byKind.get("quest") || []).filter((q) => q.x.Content === "Dungeon" && !covered.has(q));
  return pageHead("Dungeons & heroics", "Dungeons & heroics", "Instanced fights for a group. Each page lists the encounters in order, the chests, the hazards and the quests that lead there.") +
    card("All dungeons", sortTable([
      { label: "Dungeon", get: (i) => instLabel(i), fmt: (i) => rlink(i, instLabel(i)) },
      { label: "Planet", get: (i) => i.p, fmt: (i) => i.p ? nameLink(i, i.p) : "" },
      { label: "Players", num: true, get: (i) => fnum(i, "MaxPlayers") || null, fmt: (i) => esc(val(i, "MaxPlayers") || "") },
      { label: "Time limit", num: true, get: (i) => fnum(i, "Minutes") || null, fmt: (i) => esc(minutes(val(i, "Minutes"))) },
      { label: "Encounters", num: true, get: (i) => instOf.get(i).enc.length || null, fmt: (i) => instOf.get(i).enc.length || "" },
      { label: "Bosses", num: true, get: (i) => i.x.Bosses || null, fmt: (i) => i.x.Bosses || "" },
      { label: "Quests", num: true, get: (i) => instOf.get(i).quests.size || null, fmt: (i) => instOf.get(i).quests.size || "" },
    ], insts, { limit: 50 }), insts.length) +
    [...group(other, (q) => q.x.Dungeon || "Other dungeon quests").entries()].sort((a, b) => collator.compare(a[0], b[0]))
      .map(([name, qs]) => card(name === "Other dungeon quests" ? name : name + " quests", chainList(qs), qs.length)).join("") +
    `<p class="fine">Also: <a href="#/k/encounter">all encounters</a>, <a href="#/k/container">chests and containers</a>, <a href="#/k/zone">hazard zones</a>, <a href="#/k/ward_type">dungeon allies</a>.</p>`;
}

// ------------------------------------------------------------ how experience works
// D.experience: swbfo_wiki_export's, from the game's own rules (core xp_help.h): the rules in words,
// as /help xp says them in the game; [level, to the next, in all]; [level, u]; [levels below, share].
function viewExperience() {
  const X = D.experience;
  const head = pageHead("Guides", "How experience works", "Each profession levels on its own experience, from what it's used for. What pays, and how much, by the game's own numbers.");
  if (!X) return head + card("Not in this copy", `<p class="muted">This page's numbers come from the game when a release is built, and this copy of the wiki was built without them.</p>`);
  const uAt = new Map((X.unit || []).map(([l, u]) => [l, u]));
  const levels = (X.levels || []).map(([l, next, total]) => ({ l, next, total, u: uAt.get(l) }));
  const planets = (byKind.get("planet") || []).filter((p) => val(p, "MissionBand"));
  const band = (p) => (val(p, "MissionBand") || "").trim().split(/\s+/).map(Number);
  const profs = byKind.get("profession") || [];
  const pct = (s) => `${Math.round(s * 100)}%`;
  return head +
    card("The rules", `<ul class="xprules">${(X.rules || []).map((r) => `<li>${esc(r.text)}</li>`).join("")}</ul><p class="fine">In the game, <code>/help xp</code> says the same.</p>`) +
    (levels.length ? card("Experience for each level", sortTable([
      { label: "Level", num: true, get: (r) => r.l, fmt: (r) => r.l },
      { label: "To the next", num: true, get: (r) => r.next || null, fmt: (r) => r.next ? num(r.next) : "" },
      { label: "In all", num: true, get: (r) => r.total, fmt: (r) => num(r.total) },
      { label: "u at this level", num: true, get: (r) => r.u, fmt: (r) => num(r.u) },
      { label: "Kills at this level to the next", num: true, get: (r) => r.next && r.u ? r.next / r.u : null, fmt: (r) => r.next && r.u ? num(r.next / r.u) : "" },
    ], levels, { limit: 20 }), `to level ${levels[levels.length - 1].l}`) : "") +
    card("Content below a profession's level", `<p>A profession counts as level ${esc(X.top)} at most for this.</p>` + sortTable([
      { label: "Levels below", num: true, get: (g) => g[0], fmt: (g) => g[0] === X.gap.length - 1 ? `${g[0]} or more` : g[0] },
      { label: "Pays", num: true, get: (g) => g[1], fmt: (g) => pct(g[1]) },
    ], X.gap || [], { limit: 30 })) +
    (planets.length ? card("Mission levels by planet", `<p>Mission terminals set missions at your profession's level, kept within the planet's band.</p>` + sortTable([
      { label: "Planet", get: (p) => p.n, fmt: (p) => rlink(p) },
      { label: "Lowest", num: true, get: (p) => band(p)[0], fmt: (p) => band(p)[0] },
      { label: "Highest", num: true, get: (p) => band(p)[1], fmt: (p) => band(p)[1] },
    ], planets, { sort: 1, limit: 30 }), planets.length) : "") +
    (profs.length ? card("What each profession learns from", sortTable([
      { label: "Profession", get: (p) => p.n, fmt: (p) => rlink(p) },
      { label: "Kind", get: (p) => val(p, "Category") || "", fmt: (p) => esc(nice(val(p, "Category") || "")) },
      { label: "Learns from", get: (p) => val(p, "Earns") || "", fmt: (p) => esc(val(p, "Earns") || "") },
    ], profs, { sort: 1, limit: 80 }), profs.length) : "");
}

// ------------------------------------------------------------ how combat level works
// D.combat: swbfo_wiki_export's, from the game's own rules (core xp_help.h, profession.h): the rules in words,
// as /help combat says them; {level, dealt, taken, guns} by level; [levels above (+) or below (-), factor].
function viewCombat() {
  const X = D.combat;
  const head = pageHead("Guides", "How combat level works", "What your combat level is, what it does to damage out in the world, and how it grows. By the game's own numbers.");
  if (!X) return head + card("Not in this copy", `<p class="muted">This page's numbers come from the game when a release is built, and this copy of the wiki was built without them.</p>`);
  const x2 = (v) => `×${num(v, 2)}`;
  return head +
    card("The rules", `<ul class="xprules">${(X.rules || []).map((r) => `<li>${esc(r.text)}</li>`).join("")}</ul><p class="fine">In the game, <code>/help combat</code> says the same.</p>`) +
    card("Against NPCs, by combat level", sortTable([
      { label: "Combat level", num: true, get: (r) => r.level, fmt: (r) => r.level },
      { label: "Damage you deal", num: true, get: (r) => r.dealt, fmt: (r) => x2(r.dealt) },
      { label: "Damage you take", num: true, get: (r) => r.taken, fmt: (r) => `${num(r.taken * 100)}%` },
      { label: "NPC guns' growth", num: true, get: (r) => r.guns, fmt: (r) => x2(r.guns) },
    ], X.levels || [], { limit: 20 }) + `<p class="fine">Out in the world against NPCs only, on top of the level gap below. Nothing changes up to level ${esc(X.reference)}. Never between players, in battles, or from hazards that take a share of your health.</p>`) +
    card("The level gap", `<p>Out of battles, damage goes up ${num(X.step * 100)}% for each combat level you are above whoever you hit, and down ${num(X.step * 100)}% for each level below, never under ${num(X.floor * 100)}%.</p>` + sortTable([
      { label: "Levels above (+) or below (−) your target", num: true, get: (g) => g[0], fmt: (g) => g[0] > 0 ? `+${g[0]}` : g[0] < 0 ? `−${-g[0]}` : "0" },
      { label: "Damage you deal", num: true, get: (g) => g[1], fmt: (g) => x2(g[1]) },
    ], (X.gap || []).slice().reverse(), { limit: 40 }));
}

// ------------------------------------------------------------ companions
// D.companions: swbfo_wiki_export's, from the game's own rules (core specialist.h): the Mk curve (level a Mk needs,
// units to the next, health and damage scale), grades, leans, kill units by level gap, and the odds of grade and
// enhancement slots by source. Each companion's stats by Mk are in its record's x (derive.py).
const odds = (v) => v ? `${num(v * 100, v < 0.1 ? 1 : 0)}%` : "–";
const mult = (v) => `×${num(v, 3)}`;
const mkName = (n) => n === 0 ? "Mk 0" : `Mk ${["", "I", "II", "III", "IV", "V", "VI", "VII", "VIII", "IX", "X"][n] || n}`;
function companionKinds() {
  const list = byKind.get("companion") || [];
  return { list, creatures: list.filter((c) => val(c, "Kind") !== "droid"), droids: list.filter((c) => val(c, "Kind") === "droid") };
}
function oddsTable(label, rows, C) {
  const grades = (C.grades || []).map((g) => g.name);
  return `<table class="wtable"><thead><tr><th>${esc(label)}</th>${grades.map((g) => `<th class="n">${esc(g)}</th>`).join("")}${[0, 1, 2, 3].map((n) => `<th class="n">${n} slot${n === 1 ? "" : "s"}</th>`).join("")}</tr></thead>
    <tbody>${rows.map((x) => `<tr><td>${esc(x.label)}</td>${x.grade.map((v) => `<td class="n">${odds(v)}</td>`).join("")}${x.sockets.map((v) => `<td class="n">${odds(v)}</td>`).join("")}</tr>`).join("")}</tbody></table>`;
}
function viewCompanions() {
  const C = D.companions;
  const head = pageHead("Guides", "Companions", "How hatched creatures and assembled droids progress: Mk, grade, lean, enhancement slots and enhancements, and a perk at every Mk.");
  if (!C) return head + card("Not in this copy", `<p class="muted">This page's numbers come from the game when a release is built, and this copy of the wiki was built without them.</p>`);
  const { list, creatures, droids } = companionKinds();
  const marks = C.marks || [], top = marks[marks.length - 1] || {};
  const step = marks[1] ? marks[1].level : 10;
  const bestGrade = (C.grades || []).reduce((a, g) => Math.max(a, g.mult), 1);
  const perks = (byKind.get("companion_perk") || []).slice().sort((a, b) => fnum(a, "Mk") - fnum(b, "Mk") || String(val(a, "Column")).localeCompare(String(val(b, "Column"))));
  const augments = (byKind.get("companion_augment") || []).slice().sort((a, b) => fnum(a, "Level") - fnum(b, "Level") || cmpName(a, b));
  const moduleRecs = (byKind.get("droid_module") || []).slice().sort((a, b) => fnum(a, "Level") - fnum(b, "Level") || cmpName(a, b));
  const theme = ["Assault", "Guardian", "Cunning"];
  const perkCell = (p) => p ? `${rlink(p)}<div class="muted">${esc(val(p, "Description") || "")}</div>${val(p, "Support") ? `<div class="faint">Support droid: ${esc(val(p, "Support"))}</div>` : ""}` : "";
  const mkRows = [...new Set(perks.map((p) => fnum(p, "Mk")))];
  const tiers = [...group(creatures, (c) => fnum(c, "Tier")).entries()].sort((a, b) => a[0] - b[0]).map(([tier, cs]) => ({
    tier, n: cs.length, health: avg(cs.map((c) => fnum(c, "Health"))), dps: avg(cs.map((c) => c.x.Dps || 0)), matches: cs.filter((c) => c.x.Tactical === "yes").length,
    level: Math.min(...cs.map((c) => fnum(c, "Level") || 1)),
  }));
  return head +
    card("What a companion has", `<table class="wtable"><thead><tr><th>Layer</th><th>What it is</th><th>Set</th><th>Changes later</th></tr></thead><tbody>
      <tr><td>Mk</td><td>${esc(marks[0] ? marks[0].name : "Mk 0")} to ${esc(top.name || "")}. Health, damage and healing from ×1 to ${mult(top.scale || 2)}, and a companion perk chosen at each Mk from I to X.</td><td>Starts at Mk 0</td><td>Earned by fighting with it out</td></tr>
      <tr><td>Grade</td><td>Flawed to Exceptional: ${(C.grades || []).map((g) => `${esc(g.name)} ${mult(g.mult)}`).join(", ")}.</td><td>When hatched or built</td><td>Never</td></tr>
      <tr><td>Lean</td><td>A small trade between stats: ${(C.leans || []).map((l) => esc(l.name)).join(", ")}.</td><td>At birth</td><td>Never</td></tr>
      <tr><td>Enhancement Slots</td><td>0 to ${C.max_sockets} enhancement slots for companion enhancements.</td><td>When hatched or built</td><td>Enhancements swap in and out</td></tr></tbody></table>
      <p>A companion is a creature hatched from a Bio-Engineered egg (Creature Handler) or an assembled droid (Droid Operations). You find its kinds in the <a href="#/k/companion">companion list</a>.</p>`) +
    card("Mk: the companion's level", `<ul class="xprules">
      <li>Every new companion starts at Mk 0, however you got it. The only way up is fighting with it out: no crafted upgrades and no consumables.</li>
      <li>A kill by the companion or its owner (or their group, in share range) while it is out counts 1 unit. A boss counts ${num(C.boss_units)} and a dungeon's boss ${num(C.dungeon_boss_units)}. A queued battle with it in the loadout's Companion Slot counts 1 a minute while it is alive, at most ${num(C.battle_units_max)}, paid at the end.</li>
      <li>Foes below your combat level pay less (the table below), never under 10%. A lair or structure counts nothing. Two companions out, as The Pack or Droid Commander allow, each earn in full.</li>
      <li>A Mk N companion needs Creature Handler (a creature) or Droid Operations (a droid) at level ${step} × N to field. The datapad refuses a companion above your level and says why, and a companion earns nothing toward a Mk you could not field.</li>
      <li>The Mk stays with the companion when it is traded, so a raised companion is worth more. A buyer below its Mk cannot field it until they reach the level.</li>
      <li>Handling levels do not scale a companion any more. Its health, damage and healing come from its Mk, grade and enhancement slots.</li></ul>` +
      sortTable([
        { label: "Mk", num: true, get: (m) => m.mark, fmt: (m) => esc(m.name) },
        { label: "Handling level needed", num: true, get: (m) => m.level, fmt: (m) => m.level ? m.level : "" },
        { label: "Units to the next Mk", num: true, get: (m) => m.to_next || null, fmt: (m) => m.to_next ? num(m.to_next) : "" },
        { label: "Units in all", num: true, get: (m) => m.total, fmt: (m) => num(m.total) },
        { label: "Health, damage and healing", num: true, get: (m) => m.scale, fmt: (m) => mult(m.scale) },
      ], marks, { limit: 20 }) +
      `<h4>Units a kill pays, by how far the foe is below you</h4>` + sortTable([
        { label: "Levels below you", num: true, get: (g) => g[0], fmt: (g) => g[0] },
        { label: "Share of a unit", num: true, get: (g) => g[1], fmt: (g) => `${num(g[1] * 100)}%` },
      ], C.kill_gap || [], { limit: 20 })) +
    card("Grade, lean and enhancement slots", `<ul class="xprules">
      <li>Grade scales a companion's health, damage and healing: ${(C.grades || []).map((g) => `${esc(g.name)} ${mult(g.mult)}`).join(", ")}. Legendary is never hatched or built.</li>
      <li>Each filled enhancement slot adds ${num(C.socket_bonus * 100, 1)}% to what grade scales. At best, ${num(C.max_sockets)} filled enhancement slots and Exceptional grade make ${mult(bestGrade * (1 + C.socket_bonus * C.max_sockets))} on top of its Mk.</li>
      <li>A lean is a sidegrade that sums to nothing. A spliced egg leans toward its second creature.</li></ul>` +
      sortTable([
        { label: "Lean", get: (l) => l.name, fmt: (l) => esc(l.name) },
        { label: "Health", num: true, get: (l) => l.health, fmt: (l) => mult(l.health) },
        { label: "Damage", num: true, get: (l) => l.damage, fmt: (l) => mult(l.damage) },
        { label: "Speed", num: true, get: (l) => l.speed, fmt: (l) => mult(l.speed) },
      ], C.leans || [], { sort: 0, limit: 10 })) +
    card("Where grade and enhancement slots come from", `<p>Grade and enhancement slots are rolled once, when the companion is made, and are separate rolls.</p>
      <h4>Hatched</h4>${oddsTable("Eggs from", C.eggs || [], C)}
      <p class="fine">An egg's grade, enhancement slots and lean are rolled when it is engineered, so a traded egg is what it will hatch into (a Creature Handler's Beast Master may hatch it a grade or an enhancement slot better). The quality of the DNA samples is the main thing: two samples count 0.6 and 0.4, and Gene Splicer takes the better.</p>
      <h4>Assembled</h4><p>A droid's grade and enhancement slots follow the same rules as crafted weapons and armor: the materials, the engineer's level and the schematic's focus decide them. A fuller focus costs more materials and buys better odds.</p>`) +
    card("Companion perks", `<p>At each Mk from I to X a companion learns one of three perks, as a profession's perk tier offers two. Changing a pick is free, in the datapad, out of combat, and a companion can only pick from Mks it has reached. The columns are themes, not trees: any mix is allowed.</p>
      <ul class="xprules">
      <li>A perk that does something (Signature, Taunt, Pounce and the like) is automatic: the companion uses it itself, so none takes an ability button. Each can be switched off in the datapad.</li>
      <li>A support droid (a Bacta Sprayer) reads damage perks as healing, and its behaviors as their healing counterparts.</li>
      <li>In matches every perk works except Taunt (players cannot be taunted) and Fetch (there is no loot).</li></ul>
      <table class="wtable"><thead><tr><th>Mk</th>${theme.map((t, i) => `<th>${"ABC"[i]}: ${t}</th>`).join("")}</tr></thead><tbody>${mkRows.map((mk) => `<tr><td style="white-space:nowrap">${esc(mkName(mk))}</td>${[0, 1, 2].map((c) => `<td>${perkCell(perks.find((p) => fnum(p, "Mk") === mk && "ABC".indexOf(val(p, "Column")) === c))}</td>`).join("")}</tr>`).join("")}</tbody></table>`, perks.length || "") +
    card("Companion enhancements", `<p>Enhancements go into a companion's enhancement slots from the datapad: anyone, out of combat, with the companion stored or out. Fitting over a filled enhancement slot destroys the enhancement there, and duplicates fit. Every enhancement is a sidegrade: something better, something worse. Each is crafted at a workbench.</p>` + sortTable([
      { label: "Enhancement", get: (a) => a.n, fmt: (a) => rlink(a) },
      { label: "Fits", get: (a) => val(a, "Fits"), fmt: (a) => esc(nice(val(a, "Fits") || "")) },
      { label: "Crafted by", get: (a) => val(a, "Profession"), fmt: (a) => linkValue(a, "Profession", val(a, "Profession") || "", true) },
      { label: "Level", num: true, get: (a) => fnum(a, "Level"), fmt: (a) => esc(val(a, "Level") || "") },
      { label: "Effects", get: (a) => (a.x.Effects || []).join(", "), fmt: (a) => esc((a.x.Effects || []).join(", ")) },
    ], augments, { sort: 3, limit: 30 }), augments.length || "") +
    card("Droid primary functions", `<p>A droid's primary function is its one fixed bay, chosen when it is assembled: it is what the droid is. Armor, motors, scanners and the rest are enhancements, fitted into enhancement slots.</p>` + sortTable([
      { label: "Function", get: (m) => m.n, fmt: (m) => rlink(m) },
      { label: "Droid Engineer level", num: true, get: (m) => fnum(m, "Level"), fmt: (m) => esc(val(m, "Level") || "") },
      { label: "What it does", get: (m) => val(m, "Description"), fmt: (m) => esc(val(m, "Description") || "") },
    ], moduleRecs, { sort: 1, limit: 20 }), moduleRecs.length || "") +
    card("Kinds, by tier", `<p>Tier sets how high a Creature Handler level a kind needs to field it, and higher tiers are tougher and hit harder. The figures are Mk 0 at Standard grade.</p>` + sortTable([
      { label: "Tier", num: true, get: (t) => t.tier, fmt: (t) => t.tier },
      { label: "Creatures", num: true, get: (t) => t.n, fmt: (t) => t.n },
      { label: "Handler level from", num: true, get: (t) => t.level, fmt: (t) => t.level },
      { label: "Average health", num: true, get: (t) => t.health, fmt: (t) => num(t.health) },
      { label: "Average DPS", num: true, get: (t) => t.dps, fmt: (t) => num(t.dps, 1) },
      { label: "Can go into matches", num: true, get: (t) => t.matches, fmt: (t) => t.matches },
    ], tiers, { limit: 10 }) + `<p class="fine">${num(droids.length)} droid chassis are listed with the creatures. A bigger creature (not match-sized) is open world only.</p>`, list.length || "") +
    card("Trading", `<p>Eggs and droids are items, so they trade. A creature is packed into a Creature Carrier to trade or sell: everything goes with it (its Mk and progress, grade, lean, enhancement slots, enhancements and perk picks).</p>`) +
    `<p class="fine">Browse: <a href="#/k/companion">companions</a>, <a href="#/k/companion_augment">enhancements</a>, <a href="#/k/companion_perk">companion perks</a>, <a href="#/k/droid_module">droid primary functions</a>.</p>`;
}
const avg = (xs) => xs.length ? xs.reduce((a, b) => a + b, 0) / xs.length : 0;

// A companion's stats by Mk (derive.py puts them in x, from the game's companion_stats).
function pgCompanion(r) {
  const droid = val(r, "Kind") === "droid", support = r.x.Job === "Heals";
  const C = D.companions || {};
  const bestGrade = (C.grades || []).reduce((a, g) => Math.max(a, g.mult), 1);
  const wild = (byId.get(r.i) || []).filter((x) => x.k === "creature_type");
  const kinds = [["Mk 0", num(fnum(r, "Health")), support ? r.x.Pulse : r.x.Dps], ["Mk V", r.x.HealthV, support ? r.x.PulseV : r.x.DpsV], ["Mk X", r.x.HealthX, support ? r.x.PulseX : r.x.DpsX]];
  let h = card("At a glance", `<p class="badges">${badge(droid ? "Droid" : "Creature")}${r.x.Job ? badge(r.x.Job) : ""}${r.x.Tactical === "yes" ? badge("Can go into matches") : ""}${val(r, "Mountable") === "true" ? badge("Mount") : ""}</p>` + kv([
    ["Tier", esc(val(r, "Tier"))],
    ["Fielded at", r.x.Handler ? `${linkValue(r, "Handler", r.x.Handler, true)} level ${esc(val(r, "Level") || "1")}` : null],
    ["Built at", droid && val(r, "BuildLevel") ? `${linkValue(r, "Handler", "Droid Engineer", true)} level ${esc(val(r, "BuildLevel"))}` : null],
    ["Attacks every", val(r, "AttackCooldown") ? `${esc(val(r, "AttackCooldown"))} s` : null], ["Reach", val(r, "AttackRange") ? `${esc(val(r, "AttackRange"))} m` : null],
    ["Speed", val(r, "Speed") ? esc(val(r, "Speed")) : null], ["Mitigation", fnum(r, "Mitigation") ? pct(fnum(r, "Mitigation"), 0) : null],
    ["Mount", val(r, "MountItem") ? linkValue(r, "MountItem", val(r, "MountItem"), true) : null]]));
  if (kinds.every((k) => k[1] != null)) h += card("By Mk", `<table class="wtable"><thead><tr><th>Mk</th><th class="n">Health</th><th class="n">${support ? "Healing a pulse" : "DPS"}</th></tr></thead><tbody>${kinds.map(([m, hp, d]) => `<tr><td>${m}</td><td class="n">${esc(hp)}</td><td class="n">${d != null ? num(d, 1) : "–"}</td></tr>`).join("")}</tbody></table>
    <p class="fine">Standard grade, Balanced lean, no enhancements or perks. Exceptional grade and ${num(C.max_sockets || 3)} filled enhancement slots take these up to ${mult(bestGrade * (1 + (C.socket_bonus || 0) * (C.max_sockets || 3)))}. <a href="#/companions">How companions progress</a>.</p>`);
  if (wild.length) h += card("In the wild", chips(wild.map((w) => chip(rlinkAt(w)))), wild.length);
  return h;
}
function pgCompanionAugment(r) {
  const item = (byId.get(r.i) || []).find((x) => x.k === "item");
  return card("At a glance", kv([["Fits", esc(nice(val(r, "Fits") || ""))],
    ["Crafted by", val(r, "Profession") ? `${linkValue(r, "Profession", val(r, "Profession"), true)} <span class="faint">level ${esc(val(r, "Level") || "1")}</span>` : null],
    ["Item", item ? rlink(item) : null]]) + ((r.x.Effects || []).length ? `<ul class="plain">${r.x.Effects.map((e) => `<li>${esc(e)}</li>`).join("")}</ul>` : "") +
    `<p class="fine">Fitted from the datapad into an enhancement slot. <a href="#/companions">How companions progress</a>.</p>`);
}
function pgCompanionPerk(r) {
  const same = (byKind.get("companion_perk") || []).filter((p) => val(p, "Mk") === val(r, "Mk")).sort((a, b) => String(val(a, "Column")).localeCompare(String(val(b, "Column"))));
  return card("At a glance", kv([["Learned at", esc(r.x.MkName || "")], ["Column", esc(`${val(r, "Column")}: ${r.x.Theme || ""}`)], ["Acts on its own", esc(r.x.Automatic || "")]]) +
    ((r.x.Effects || []).length ? `<ul class="plain">${r.x.Effects.map((e) => `<li>${esc(e)}</li>`).join("")}</ul>` : "") +
    (val(r, "Support") ? `<p>A support droid reads it as: ${esc(val(r, "Support"))}</p>` : "")) +
    card(`The three perks at ${r.x.MkName || "this Mk"}`, chips(same.map((p) => chip(p === r ? `<strong>${esc(p.n)}</strong>` : rlink(p)))));
}

// ------------------------------------------------------------ what changed
function loadChanges() {
  if (!changesPromise) changesPromise = fetch("/wiki/changes.json").then((res) => { if (!res.ok) throw new Error(res.status); return res.json(); }).then((j) => Array.isArray(j) ? j : []).catch(() => []);
  return changesPromise;
}
function changeValue(F, v) {
  if (v === "" || v == null) return `<span class="faint">none</span>`;
  if (MONEY.has(F) && /^\d+$/.test(v)) return cr(v);
  if (/^(Bonus|Modifier|Buff)$/.test(F)) return plainStat(v);
  return esc(v.length > 90 ? v.slice(0, 88) + "…" : v);
}
function viewChanges() {
  after = () => loadChanges().then((hist) => {
    const box = $("#chg");
    if (!box) return;
    if (!hist.length) { box.innerHTML = `<div class="wcard"><h3>No history yet</h3><p class="muted">Each release's changes are listed here once there is a release to compare it with.</p></div>`; return; }
    box.innerHTML = hist.map((e, i) => {
      const recLink = (x) => byKey.has(x.key) ? rlink(byKey.get(x.key), x.n) : esc(x.n);
      const grouped = (list, fn, open) => [...group(list, (x) => x.k).entries()].sort((a, b) => b[1].length - a[1].length).map(([k, l]) =>
        `<details class="more chg"${open && l.length <= 15 ? " open" : ""}><summary>${esc(LABEL[k] || k)} <span class="faint">${l.length}</span></summary>${fn(l)}</details>`).join("");
      const relName = (e.ref || "").length > 14 ? e.ref.slice(0, 12) : e.ref;
      return `<section class="wcard"><h3>${i === 0 ? "Latest: " : ""}Release <code>${esc(relName)}</code> <small>${esc(e.built || "")}</small></h3>
        <p class="muted">${num(e.changed.length)} changed · ${num(e.added.length)} added · ${num(e.removed.length)} removed</p>
        ${e.changed.length ? `<div class="refgroup"><div class="rk">Changed</div>${grouped(e.changed, (l) => `<ul class="chglist">${l.map((x) => `<li>${recLink(x)}<ul>${(x.f || []).map(([F, a, b]) => `<li><span class="faint">${esc(lab(F))}:</span> ${changeValue(F, a)} → ${changeValue(F, b)}</li>`).join("")}</ul></li>`).join("")}</ul>`, true)}</div>` : ""}
        ${e.added.length ? `<div class="refgroup"><div class="rk">Added</div>${grouped(e.added, (l) => capChips(l.map((x) => chip(recLink(x))), 60), true)}</div>` : ""}
        ${e.removed.length ? `<div class="refgroup"><div class="rk">Removed</div>${grouped(e.removed, (l) => chips(l.map((x) => chip(esc(x.n)))), true)}</div>` : ""}</section>`;
    }).join("");
  });
  return pageHead("What changed", "What changed", "What each release added, removed or changed in the game's data, newest first.") + `<div id="chg"><p class="muted">Loading…</p></div>`;
}

// ------------------------------------------------------------ comparing items
let cmp = sget("swbfo.cmp", []);
const CMP_MAX = 4;
function saveCmp() { sset("swbfo.cmp", cmp); drawTray(); }
function toggleCmp(key, on) {
  const i = cmp.indexOf(key);
  if (on === undefined) on = i < 0;
  if (on && i < 0) { if (cmp.length >= CMP_MAX) { flashTray(`You can compare up to ${CMP_MAX} items.`); return false; } cmp.push(key); }
  if (!on && i >= 0) cmp.splice(i, 1);
  saveCmp();
  return true;
}
let trayNote = "", trayTimer = 0;
function flashTray(t) { trayNote = t; drawTray(); clearTimeout(trayTimer); trayTimer = setTimeout(() => { trayNote = ""; drawTray(); }, 3000); }
function drawTray() {
  let tray = $("#cmptray");
  if (!tray) { tray = document.createElement("div"); tray.id = "cmptray"; tray.className = "tray"; document.body.append(tray); }
  const on = /^#\/compare/.test(location.hash);
  const items = cmp.map((k) => byKey.get(k)).filter(Boolean);
  tray.hidden = !items.length || on;
  tray.innerHTML = `<span class="rk">Compare</span> ${items.map((r) => `<span class="chip">${esc(r.n)} <button type="button" class="x" data-cmprm="${esc(r.key)}" aria-label="Remove ${esc(r.n)}">×</button></span>`).join("")}
    ${items.length > 1 ? `<a class="button primary" href="#/compare/${items.map((r) => enc(r.key)).join(",")}">Compare ${items.length}</a>` : `<span class="faint">Pick at least one more.</span>`}
    <button type="button" class="linkbtn" data-cmpclear="1">Clear</button>${trayNote ? `<span class="note" role="status">${esc(trayNote)}</span>` : ""}`;
}
function viewCompare(arg) {
  const recs = arg.split(",").map(dec).map((k) => byKey.get(k)).filter(Boolean).slice(0, CMP_MAX);
  if (recs.length < 1) return pageHead("Items", "Compare items", "") + `<div class="wcard"><p class="muted">Tick "Compare" on up to four items in <a href="#/k/item">the item list</a>, then open the comparison.</p></div>`;
  const fields = [];
  const seen = new Set(["Id", "Name", "Description", "Label"]);
  const push = (F) => { if (!seen.has(F)) { seen.add(F); fields.push(F); } };
  for (const F of ["Kind", "Slot", "ArmorClass", "Archetype", "DamageType", "Faction", "CostCredits", "CostFactionPoints", "SellValue", "From", "Crafter", "CraftLevel"]) push(F);
  for (const r of recs) { for (const [F] of r.v) push(F); for (const F of Object.keys(r.x)) if (!/^ResistTotal$/.test(F)) push(F); }
  const same = (F) => { const vs = recs.map((r) => fvals(r.k, r, F).join("|")); return vs.every((v) => v === vs[0]); };
  const rows = fields.filter((F) => recs.some((r) => fvals(r.k, r, F).length)).map((F) => ({ F, diff: !same(F) }));
  document.title = `Compare ${recs.map((r) => r.n).join(", ")} · SWBFO wiki`;
  const head = recs.map((r) => `<th scope="col">${rlink(r)} <button type="button" class="x" data-cmprm="${esc(r.key)}" aria-label="Remove ${esc(r.n)}">×</button>${val(r, "Description") ? `<div class="faint small">${esc(val(r, "Description"))}</div>` : ""}</th>`).join("");
  cmp = recs.map((r) => r.key); sset("swbfo.cmp", cmp);
  return pageHead("Items", "Compare items", "") + `<p><label class="inline"><input type="checkbox" id="onlydiff"> Only show what differs</label> <a href="#/k/item">Add more from the item list</a></p>
    <div class="wcard flush"><table class="wtable cmptable" id="cmptable"><thead><tr><th scope="col"><span class="sr">Field</span></th>${head}</tr></thead>
    <tbody>${rows.map(({ F, diff }) => `<tr class="${diff ? "diff" : ""}"><th scope="row">${esc(lab(F))}</th>${recs.map((r) => `<td>${fmtField(r.k, r, F, 12) || '<span class="faint">–</span>'}</td>`).join("")}</tr>`).join("")}</tbody></table></div>`;
}

// ------------------------------------------------------------ home, search, navigation
const CAT_BLURB = {
  "Items & gear": "Weapons, armor, clothing, supplies and decor, plus item sets, dyes and speeders.",
  Quests: "Town quests, Getting Started, the Legacy questline and the NPCs behind them.",
  "Creatures & enemies": "Wildlife and enemies by level and planet, what they drop and their special attacks.",
  "Dungeons & heroics": "Instanced fights: encounters in order, bosses, chests and hazards.",
  Professions: "What each profession does, its perks and abilities.",
  Crafting: "Schematics, resources and forges.",
  "Planets & places": "Planets, towns, landmarks with coordinates, and hazard zones.",
  "Vendors & quartermasters": "Who sells what, and for how much.",
  "Housing & cities": "Houses, civic buildings, city ranks and what a city can specialize in.",
  Battles: "The battles fought from the war terminals.",
};
const kindHref = (k) => KIND_HREF[k] || `#/k/${k}`;
function viewHome() {
  const tiles = CATS.map(([cat, kinds]) => {
    const total = kinds.reduce((a, k) => a + listOf(k).length, 0);
    const first = kinds.find((k) => listOf(k).length) || kinds[0];
    return `<a class="tile" href="${kindHref(first)}"><span class="tl">${esc(cat)}</span><span class="tv">${num(total)}</span>
      <span class="ts">${esc(CAT_BLURB[cat] || kinds.map((k) => LABEL[k]).join(", "))}</span></a>`;
  }).join("");
  const quick = [["Weapons", "#/k/item?f.Kind=weapon"], ["Weapons by DPS", "#/k/item?f.Kind=weapon&s=-Dps"], ["Armor", "#/k/item?f.Kind=armor"], ["Armor by laser stopped", "#/k/item?f.Kind=armor&s=-StopsLaser"], ["Creatures by level", "#/k/creature_type?s=Level"], ["Enemies by level", "#/k/bandit_type?s=Level"],
    ["Quests by level", "#/k/quest?s=Level"], ["Themeparks", "#/themeparks"], ["Questlines", "#/questlines"], ["Dungeons & heroics", "#/dungeons"], ["Landmarks", "#/k/site"],
    ["Item sets", "#/k/set"], ["Special attacks", "#/k/npc_special"], ["What changed", "#/changes"]];
  return `<div class="whead"><p class="kicker">The galaxy's records</p><h1>SWBFO wiki</h1>
      <p class="lead">Every item, quest, creature, profession, schematic, town, vendor and battle in the game, read straight from the
      game's own data at the current release. Everything links: an item to whoever sells, drops or makes it, a creature to where it
      lives and what it leaves behind.</p></div>
    <div class="quick" role="navigation" aria-label="Quick links">${quick.map(([t, h]) => `<a class="button" href="${h}">${esc(t)}</a>`).join("")}</div>
    <div class="tiles">${tiles}</div>
    <p class="fine">${num(R.length)} records from release <code>${esc((D.ref || "").slice(0, 12))}</code>, built ${esc(D.built)}. Numbers change as the game is
      tuned; this page follows each release.</p>`;
}
function viewSearch(q) {
  const words = q.toLowerCase().split(/\s+/).filter(Boolean);
  const res = !words.length ? [] : R.filter((r) => words.every((w) => r._s.includes(w)))
    .sort((a, b) => (b.n.toLowerCase() === q.toLowerCase()) - (a.n.toLowerCase() === q.toLowerCase()) || (b.n.toLowerCase().startsWith(words[0])) - (a.n.toLowerCase().startsWith(words[0])) || a.n.localeCompare(b.n));
  document.title = `Search: ${q} · SWBFO wiki`;
  return `<div class="whead"><p class="kicker">Search</p><h1>${esc(q)}</h1><p class="fine">${num(res.length)} found</p></div>
    <div class="wcard flush">${res.length ? `<ul class="results">${res.slice(0, 300).map((r) => `<li><span class="kindtag">${esc(ONE[r.k] || r.k)}</span>${rlink(r)}${where(r) ? ` <span class="faint">${esc(where(r))}</span>` : ""}</li>`).join("")}</ul>` : `<p class="muted pad">Nothing by that name.</p>`}</div>`;
}
function navHtml(active) {
  const cur = location.hash.split("?")[0];
  const guides = `<div class="navgroup"><div class="navcat">Guides</div>${GUIDES.map(([t, h]) => `<a href="${h}"${cur === h || active === h ? ' aria-current="page"' : ""}>${esc(t)}</a>`).join("")}</div>`;
  return guides + CATS.map(([cat, kinds]) => {
    const present = kinds.filter((k) => listOf(k).length);
    if (!present.length) return "";
    return `<div class="navgroup"><div class="navcat">${esc(cat)}</div>${present.map((k) => `<a href="${kindHref(k)}"${active === k ? ' aria-current="page"' : ""}>${esc(LABEL[k])} <span>${num(listOf(k).length)}</span></a>`).join("")}</div>`;
  }).join("");
}

// ------------------------------------------------------------ hover cards for items
const canHover = matchMedia("(hover: hover) and (pointer: fine)");
let tipEl = null, tipTimer = 0, tipLink = null;
function itemTip(r) {
  const k = kindOf(r), price = fnum(r, "CostCredits");
  const stats = itemStats(r).slice(0, 6);
  const stops = DAMAGE_TYPES.some((t) => r.x["Stops" + titleCase(t)] != null);
  const res = DAMAGE_TYPES.filter((t) => r.x[(stops ? "Stops" : "Resist") + titleCase(t)] != null).map((t) => `${nice(t)} ${pct(r.x[(stops ? "Stops" : "Resist") + titleCase(t)], stops ? 1 : 0)}`);
  const mods = [...vals(r, "Modifier"), ...vals(r, "Buff")].slice(0, 4);
  return `<strong>${esc(r.n)}</strong>
    <div class="muted">${esc([ITEM_KIND[k] || nice(k), val(r, "Slot") && nice(val(r, "Slot")), val(r, "Faction") && val(r, "Faction") !== "neutral" ? nice(val(r, "Faction")) : null, val(r, "ArmorClass") && nice(val(r, "ArmorClass"))].filter(Boolean).join(" · "))}</div>
    ${price ? `<div>${cr(price)}</div>` : ""}
    ${stats.length ? `<div class="tipstats">${stats.map(([a, b]) => `<span>${esc(a)} <b>${b}</b></span>`).join("")}</div>` : ""}
    ${res.length ? `<div class="faint">${stops ? "Stops" : "Resistance split"}: ${esc(res.join(", "))}</div>` : ""}
    ${mods.length ? `<ul class="plain">${mods.map((m) => `<li>${plainStat(m)}</li>`).join("")}</ul>` : ""}
    ${(r.x.From || []).length ? `<div class="faint">${esc((r.x.From || []).map((f) => FROM_TEXT[f] || nice(f)).join(" · "))}</div>` : ""}`;
}
function showTip(a) {
  const href = a.getAttribute("href") || "";
  if (!href.startsWith("#/r/item%3A") && !href.startsWith("#/r/item:")) return;
  const r = byKey.get(dec(href.slice(4)));
  if (!r) return;
  tipLink = a;
  if (!tipEl) { tipEl = document.createElement("div"); tipEl.id = "tip"; tipEl.setAttribute("role", "tooltip"); document.body.append(tipEl); }
  tipEl.innerHTML = itemTip(r);
  tipEl.hidden = false;
  const b = a.getBoundingClientRect(), w = tipEl.offsetWidth, h = tipEl.offsetHeight;
  let x = Math.min(Math.max(8, b.left), innerWidth - w - 8);
  let y = b.bottom + 6;
  if (y + h > innerHeight - 8) y = Math.max(8, b.top - h - 6);
  tipEl.style.left = `${x + scrollX}px`; tipEl.style.top = `${y + scrollY}px`;
  a.setAttribute("aria-describedby", "tip");
}
function hideTip() {
  clearTimeout(tipTimer);
  if (tipEl) tipEl.hidden = true;
  if (tipLink) tipLink.removeAttribute("aria-describedby");
  tipLink = null;
}
document.addEventListener("mouseover", (e) => {
  if (!canHover.matches) return;
  const a = e.target.closest && e.target.closest('a[href^="#/r/item"]');
  if (!a || a === tipLink) return;
  hideTip();
  tipTimer = setTimeout(() => showTip(a), 220);
});
document.addEventListener("mouseout", (e) => { const a = e.target.closest && e.target.closest('a[href^="#/r/item"]'); if (a) hideTip(); });
document.addEventListener("focusin", (e) => { const a = e.target.closest && e.target.closest('a[href^="#/r/item"]'); if (a && canHover.matches) { hideTip(); showTip(a); } });
document.addEventListener("focusout", hideTip);
document.addEventListener("keydown", (e) => { if (e.key === "Escape") hideTip(); });
document.addEventListener("scroll", hideTip, { passive: true });

// ------------------------------------------------------------ routes
let lastPath = null;
function route() {
  hideTip();
  const raw = location.hash.replace(/^#\/?/, "");
  const qi = raw.indexOf("?");
  const path = qi < 0 ? raw : raw.slice(0, qi), qs = qi < 0 ? "" : raw.slice(qi + 1);
  const [kind, ...rest] = path.split("/").map(dec);
  const arg = rest.join("/");
  let html, active = "";
  after = null; LC = null; STBL.clear();
  document.title = "Wiki · SWBFO";
  let home = false;
  if (kind === "k" && arg) {
    const [k, ...q] = arg.split("/");
    active = k === "hub" ? "town" : k;
    html = viewKind(active, qs, q.join("/"));
    document.title = `${LABEL[active] || active} · SWBFO wiki`;
  } else if (kind === "r" && arg) { html = viewRecord(arg); const r = byKey.get(arg); active = r ? (r.k === "hub" ? "town" : r.k) : ""; }
  else if (kind === "s") { html = viewSearch(arg); $("#q").value = arg; }
  else if (kind === "themeparks") { html = viewThemeparks(); active = "#/themeparks"; }
  else if (kind === "themepark" && arg) { html = viewThemepark(arg); active = "#/themeparks"; }
  else if (kind === "questlines") { html = viewQuestlines(); active = "#/questlines"; }
  else if (kind === "dungeons") { html = viewDungeons(); active = "instance"; }
  else if (kind === "changes") { html = viewChanges(); active = "#/changes"; }
  else if (kind === "experience") { html = viewExperience(); active = "#/experience"; }
  else if (kind === "combat") { html = viewCombat(); active = "#/combat"; }
  else if (kind === "companions") { html = viewCompanions(); active = "#/companions"; }
  else if (kind === "compare") { html = viewCompare(arg); }
  else { html = viewHome(); home = true; }
  document.body.dataset.route = home ? "home" : kind;
  $("#nav").innerHTML = navHtml(active);
  $("#view").innerHTML = html;
  drawTray();
  if (after) { const f = after; after = null; f(); }
  const p = kind + "/" + arg;
  if (p !== lastPath) scrollTo(0, 0);
  lastPath = p;
}

// ------------------------------------------------------------ clicks
function copyText(text, btn) {
  const done = () => { const old = btn.textContent; btn.textContent = "Copied"; setTimeout(() => { btn.textContent = old; }, 1400); };
  if (navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(text).then(done, () => { fallbackCopy(text); done(); });
  else { fallbackCopy(text); done(); }
}
function fallbackCopy(text) {
  const t = document.createElement("textarea");
  t.value = text; t.style.position = "fixed"; t.style.opacity = "0";
  document.body.append(t); t.select();
  try { document.execCommand("copy"); } catch (e) { /* nothing to do */ }
  t.remove();
}
const numericFirstAsc = /Level|Tier|Rank|Steps|Cost|Price|Depth/;
function toggleIn(map, F, v) {
  const cur = map[F] || [];
  const i = cur.indexOf(v);
  if (i < 0) cur.push(v); else cur.splice(i, 1);
  if (cur.length) map[F] = cur; else delete map[F];
}
function keepFocus(sel, fn) { fn(); const el = sel && $("#view").querySelector(sel); if (el) el.focus(); }
const attrSel = (name, v) => `[${name}="${String(v).replace(/["\\]/g, "\\$&")}"]`;

document.addEventListener("click", (e) => {
  const t = e.target;
  const btn = t.closest && t.closest("button");
  if (!btn) return;
  const d = btn.dataset;
  if (d.copy != null) { copyText(d.copy, btn); return; }
  if (d.cmp != null) { toggleCmp(d.cmp, true); btn.textContent = "Added to compare"; return; }
  if (d.cmprm != null) { toggleCmp(d.cmprm, false); if (/^#\/compare/.test(location.hash)) location.hash = cmp.length ? "#/compare/" + cmp.map(enc).join(",") : "#/compare"; else if (LC) drawList(); return; }
  if (d.cmpclear != null) { cmp = []; saveCmp(); if (LC) drawList(); return; }
  if (d.st != null) {
    const box = btn.closest(".stbl"), s = STBL.get(box.id), i = +d.st;
    s.dir = s.sort === i ? -s.dir : (s.cols[i].num ? -1 : 1); s.sort = i;
    box.innerHTML = stRender(box.id);
    const again = box.querySelector(`button[data-st="${i}"]`); if (again) again.focus();
    return;
  }
  if (d.stall != null) { const box = btn.closest(".stbl"); STBL.get(box.id).all = true; box.innerHTML = stRender(box.id); return; }
  if (!LC) return;
  const st = LC.st;
  if (btn.classList.contains("fchip")) { toggleIn(st.f, d.f, d.v); keepFocus(`.fchip${attrSel("data-f", d.f)}${attrSel("data-v", d.v)}`, () => commit(true)); }
  else if (d.more != null) { if (!LC.open.delete(d.more)) LC.open.add(d.more); keepFocus(`.fmore${attrSel("data-more", d.more)}`, drawList); }
  else if (btn.classList.contains("preset")) {
    const p = LC.presets[+d.p];
    if (presetActive(p, st)) { st.f = {}; st.r = {}; } else { st.f = JSON.parse(JSON.stringify(p.f)); st.r = JSON.parse(JSON.stringify(p.r)); }
    keepFocus(`.preset${attrSel("data-p", d.p)}`, () => commit(true));
  } else if (d.unf != null) { toggleIn(st.f, d.unf, d.v); commit(true); }
  else if (d.unr != null) { delete st.r[d.unr]; commit(true); }
  else if (d.clear != null) { st.f = {}; st.r = {}; st.q = ""; $("#kf").value = ""; commit(true); }
  else if (d.sort != null) {
    const cur = st.s || defaultSort(LC.kind);
    if (cur === d.sort) st.d = -(st.d || 1);
    else { st.s = d.sort; st.d = ftype(LC.kind, d.sort) === "num" && !numericFirstAsc.test(d.sort) ? -1 : 1; }
    keepFocus(`th button${attrSel("data-sort", d.sort)}`, () => commit(true));
  } else if (d.showmore != null) { LC.shown += PAGE; drawList(); }
  else if (d.colreset != null) { setColumns(null); }
  else if (btn.id === "ftoggle") { const on = $("#lf").classList.toggle("open"); btn.setAttribute("aria-expanded", on); }
});
document.addEventListener("change", (e) => {
  const t = e.target;
  if (t.classList && t.classList.contains("cmpbox")) {
    if (!toggleCmp(t.dataset.key, t.checked)) t.checked = false;
    return;
  }
  if (t.id === "onlydiff") { $("#cmptable").classList.toggle("onlydiff", t.checked); return; }
  if (LC && t.dataset && t.dataset.col) {
    const cols = columnsFor(LC.kind, LC.st).slice();
    const i = cols.indexOf(t.dataset.col);
    if (t.checked && i < 0) cols.push(t.dataset.col); else if (!t.checked && i >= 0) cols.splice(i, 1);
    setColumns(cols);
  }
});

addEventListener("hashchange", route);
$("#search").addEventListener("submit", (e) => { e.preventDefault(); const q = $("#q").value.trim(); if (q) location.hash = "#/s/" + enc(q); });
fetch("/wiki/data.json").then((res) => {
  if (!res.ok) throw new Error(res.status);
  return res.json();
}).then((data) => { D = data; index(); route(); }).catch((err) => {
  console.error(err);
  $("#view").innerHTML = `<div class="wcard"><h3>The records didn't load</h3><p class="muted">The wiki's data isn't reachable right now. Try again in a moment.</p></div>`;
});
