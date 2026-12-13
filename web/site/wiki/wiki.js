// SWBFO's wiki: the game's own data at a release (/wiki/data.json, written by
// tools/wiki/build_wiki.py), as linked pages. Every value that names another
// record links to it, and every page lists what mentions it.
"use strict";

// ------------------------------------------------------------ vocabulary
const CATS = [
  ["Items & gear", ["item"]],
  ["Quests", ["quest"]],
  ["Creatures & enemies", ["creature_type", "bandit_type", "loot_table"]],
  ["Professions", ["profession", "perk", "ability", "inspiration", "slice", "droid_module", "companion"]],
  ["Crafting", ["schematic", "family", "resource", "class"]],
  ["Planets & towns", ["planet", "town", "fare"]],
  ["Vendors & quartermasters", ["vendor", "quartermaster", "blueprint", "offer", "sabacc_offer", "basic", "group"]],
  ["Housing & cities", ["structure", "rank"]],
  ["Battles", ["battlefield"]],
];
const LABEL = {
  item: "Items", quest: "Quests", creature_type: "Creatures", bandit_type: "Enemies", loot_table: "Loot tables",
  profession: "Professions", perk: "Perks", ability: "Abilities", inspiration: "Inspirations", slice: "Slices",
  droid_module: "Droid modules", companion: "Companions & pets", schematic: "Schematics", family: "Schematic families",
  resource: "Resources", class: "Resource classes", planet: "Planets", town: "Towns", hub: "Towns", fare: "Starship fares",
  vendor: "Vendors", quartermaster: "Quartermasters", blueprint: "Blueprints", offer: "Quartermaster wares",
  sabacc_offer: "Sabacc card offers", basic: "Basic blueprints", group: "Guild factions", structure: "Structures",
  rank: "City ranks", battlefield: "Battlefields",
};
const ONE = {
  item: "Item", quest: "Quest", creature_type: "Creature", bandit_type: "Enemy", loot_table: "Loot table",
  profession: "Profession", perk: "Perk", ability: "Ability", inspiration: "Inspiration", slice: "Slice",
  droid_module: "Droid module", companion: "Companion", schematic: "Schematic", family: "Schematic family",
  resource: "Resource", class: "Resource class", planet: "Planet", town: "Town", hub: "Town", fare: "Starship fare",
  vendor: "Vendor", quartermaster: "Quartermaster", blueprint: "Blueprint", offer: "Quartermaster wares",
  sabacc_offer: "Sabacc card offer", basic: "Basic blueprints", group: "Guild faction", structure: "Structure",
  rank: "City rank", battlefield: "Battlefield",
};
// A kind's list shows these kinds together.
const LISTS = { town: ["hub", "town"] };
const BLURB = {
  item: "Weapons, armor, clothing, supplies, decor and everything else you can carry.",
  quest: "Town quests, the Legacy questline and more.",
  creature_type: "Wildlife, where it lives and what it drops.",
  bandit_type: "Gangs, guards and bosses, where they camp and what they drop.",
  profession: "What each profession does, its perks and abilities.",
  schematic: "What crafters make, and from what.",
  planet: "The planets, their towns and what lives there.",
  town: "Towns, their trainers, vendors and services.",
  vendor: "Gear vendors, garages and junk dealers, and what they stock.",
  quartermaster: "Faction, guild and city quartermasters, and their wares.",
  structure: "Houses, civic buildings and installations.",
  battlefield: "The battles fought from the war terminals.",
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
// Columns for a kind's list (otherwise its most common fields).
const COLS = {
  item: ["Kind", "Slot", "Faction", "CostCredits"],
  quest: ["Level", "Giver", "Planet", "Xp", "Credits"],
  creature_type: ["Level", "Tier", "Behavior", "Health", "Damage"],
  bandit_type: ["Level", "Gang", "Difficulty", "Health", "Weapon"],
  loot_table: ["CreditsMin", "CreditsMax", "GearChance"],
  profession: ["Category", "Earns"], perk: ["Level", "Choice", "Description"],
  ability: ["Profession", "Level", "Cooldown", "Description"], companion: ["Kind", "Tier", "Level", "Health", "Damage"],
  schematic: ["Profession", "RequiredLevel", "Output", "Group"], family: ["Profession", "Kind", "RequiredLevel"],
  resource: ["Category", "Profession", "Quality"], class: ["Category", "Kind"],
  planet: [], town: [], fare: ["From", "To", "Credits"],
  vendor: ["Type"], quartermaster: ["Faction", "Group"],
  blueprint: ["Rank", "Cost", "Items"], offer: ["Rank", "Items"], sabacc_offer: ["Rank", "Cards"], group: ["Description"],
  structure: ["Kind", "Style", "Lots", "Maintenance"], rank: ["Citizens", "Gardens"],
  battlefield: ["TeamSize", "Tickets", "Attacker"],
  inspiration: ["Kind", "Level", "Description"], slice: ["Applies", "Level", "Description"],
  droid_module: ["Bay", "Level", "Description"],
};
const FIELD = {
  CostCredits: "Price", CostFactionPoints: "Faction Points", SellValue: "Sells for", Xp: "XP", XP: "XP", BaseXP: "Base XP",
  RequiredLevel: "Level needed", RequiredRank: "Standing needed", LootTable: "Loot", GearChance: "Gear chance",
  GearGrades: "Gear grades", CreditsMin: "Credits from", CreditsMax: "Credits to", JunkMin: "Junk from", JunkMax: "Junk to",
  DamageMult: "Damage ×", RateMult: "Fire rate ×", RangeMult: "Range ×", SpreadMult: "Spread ×", HeatMult: "Heat ×",
  ClipMult: "Clip ×", VelocityMult: "Bolt speed ×", SwapMult: "Swap speed ×", AimSpeedMult: "Aim speed ×",
  ReloadMult: "Reload ×", ShieldMult: "Shield ×", VehicleMult: "Vs vehicles ×", HeadshotMult: "Headshot ×",
  TipsMult: "Tips ×", InspireMult: "Inspiration ×", TeamSize: "Players a side", "TeamSize.ctf": "Players a side (CTF)",
  "TeamSize.deathmatch": "Players a side (Deathmatch)", MinPlayers: "Players to start", OutOfBoundsTime: "Out of bounds (s)",
  VictoryTime: "Victory time (s)", RespawnTime: "Respawn (s)", AttackCooldown: "Attack every (s)", Cooldown: "Cooldown (s)",
  Duration: "Duration (s)", BuffMinutes: "Buff (min)", HealTime: "Heal time (s)", BuildSeconds: "Build time (s)",
  WalkSpeed: "Walk speed", RunSpeed: "Run speed", AggroRadius: "Aggro range", LeashRadius: "Leash range",
  AttackRange: "Attack range", FireRange: "Fire range", DropLevel: "Drops from level", CityRank: "City rank",
  DecorLimit: "Decor limit", FactionPoints: "Faction Points", RequiresAny: "Requires any of", DoneFrom: "Turn in to",
  OutputCount: "Makes", Enhancements: "Enhancement slots", ArmorClass: "Armor class", DamageType: "Damage type",
  OnHit: "On hit", BoltColor: "Bolt color", AmmoClass: "Ammo", AmmoBatch: "Rounds a batch", MeleeRange: "Melee range",
  ModuleFor: "Module for", MountItem: "Mount item", BuildLevel: "Build level", ScoreLimit: "Score limit",
  SystemPoints: "System points", ShieldPool: "Shield pool",
};
const label = (k) => FIELD[k] || k.replace(/([a-z])([A-Z])/g, "$1 $2").replace(/^./, (c) => c.toUpperCase());
const CREDITS = new Set(["CostCredits", "SellValue", "Credits", "CreditsMin", "CreditsMax", "Cost"]);
// Free text: never read as references.
const PROSE = new Set(["Description", "Text", "Summary", "Done", "Comm", "Detail", "Title", "Name", "Note", "BuffName", "Earns", "TimeoutText"]);
const NOLINK = new Set(["Id", "Count", "Level", "Tier", "Health", "Damage", "Kind", "Slot"]);
// Fields that name an NPC: linked to the town they stand in.
const NPC_KEYS = new Set(["Giver", "Npc", "DoneFrom", "CommFrom"]);
// Kinds another record may name by their Name rather than an id.
const NAMED = new Set(["vendor", "quartermaster", "town", "hub", "planet", "profession", "battlefield", "group"]);

// ------------------------------------------------------------ helpers
const $ = (s) => document.querySelector(s);
const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const enc = encodeURIComponent;
const num = (n, d = 0) => n == null || n === "" || isNaN(n) ? "–" : Number(n).toLocaleString("en", { maximumFractionDigits: d });
const vals = (r, k) => r.v.filter((f) => f[0] === k).map((f) => f[1]);
const val = (r, k) => { for (const f of r.v) if (f[0] === k) return f[1]; return null; };
const fnum = (r, k) => parseFloat(val(r, k)) || 0;
const cr = (n) => `${num(n)} Cr`;
const where = (r) => [r.c && r.c !== r.n ? r.c : null, r.p && r.p !== r.c && r.p !== r.n ? r.p : null].filter(Boolean).join(", ");
const rlink = (r, text) => `<a href="#/r/${enc(r.key)}">${esc(text ?? r.n)}</a>`;
const rlinkAt = (r) => rlink(r) + (where(r) ? ` <span class="faint">${esc(where(r))}</span>` : "");
const kindOf = (it) => val(it, "Kind") || "weapon";
const group = (list, by) => { const m = new Map(); for (const x of list) { const k = by(x); (m.get(k) || m.set(k, []).get(k)).push(x); } return m; };
const card = (title, body, small = "") => body ? `<section class="wcard"><h3>${esc(title)}${small ? ` <small>${small}</small>` : ""}</h3>${body}</section>` : "";
const kv = (pairs) => { const p = pairs.filter(([, v]) => v != null && v !== ""); return p.length ? `<dl class="kv">${p.map(([k, v]) => `<div><dt>${esc(k)}</dt><dd>${v}</dd></div>`).join("")}</dl>` : ""; };
const chips = (list) => list.length ? `<div class="chips">${list.join("")}</div>` : "";

// ------------------------------------------------------------ the data, indexed
let D = null, R = [], byKey = new Map(), byId = new Map(), byName = new Map(), byKind = new Map();
let sellers = new Map(), wareOf = new Map(), globCache = new Map();
function index() {
  R = D.records;
  for (const r of R) {
    byKey.set(r.key, r);
    r.refs = [];
    r._s = (r.n + " " + (r.i || "")).toLowerCase();
    if (r.i) (byId.get(r.i) || byId.set(r.i, []).get(r.i)).push(r);
    if (NAMED.has(r.k)) (byName.get(r.n) || byName.set(r.n, []).get(r.n)).push(r);
    (byKind.get(r.k) || byKind.set(r.k, []).get(r.k)).push(r);
  }
  // Town ids (an offer's Town = coronet) and planet keys (a quest's Planet = naboo).
  for (const [a, key] of Object.entries(D.alias || {})) if (!byId.has(a) && byKey.has(key)) byId.set(a, [byKey.get(key)]);
  const visit = (r, fields, at) => {
    for (const [k, v] of fields) {
      if (PROSE.has(k) || NOLINK.has(k)) continue;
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

// A value with its references linked.
function linkValue(r, k, v) {
  if (NPC_KEYS.has(k)) {
    const town = D.npc[v] && byKey.get(D.npc[v]);
    return esc(v) + (town ? ` <span class="faint">in</span> ${rlink(town)}` : "");
  }
  const money = CREDITS.has(k) && /^\d+$/.test(v) ? (+v ? cr(v) : "–") : null;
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

// ------------------------------------------------------------ pages
function viewHome() {
  const tiles = CATS.map(([cat, kinds]) => {
    const total = kinds.reduce((a, k) => a + listOf(k).length, 0);
    const first = kinds.find((k) => listOf(k).length) || kinds[0];
    return `<a class="tile" href="#/k/${first}"><span class="tl">${esc(cat)}</span><span class="tv">${num(total)}</span>
      <span class="ts">${esc(BLURB[first] || kinds.map((k) => LABEL[k]).join(", "))}</span></a>`;
  }).join("");
  return `<div class="whead"><p class="kicker">The galaxy's records</p><h1>SWBFO wiki</h1>
      <p class="lead">Every item, quest, creature, profession, schematic, town, vendor and battle in the game, read straight from the
      game's own data at the current release. Everything links: an item to whoever sells, drops or makes it, a creature to where it
      lives and what it leaves behind.</p></div>
    <div class="tiles">${tiles}</div>
    <p class="fine">${num(R.length)} records from release <code>${esc(D.ref)}</code>, built ${esc(D.built)}. Numbers change as the game is
      tuned; this page follows each release.</p>`;
}

function listOf(kind) {
  return (LISTS[kind] || [kind]).flatMap((k) => byKind.get(k) || []);
}

function columnsFor(kind, rows) {
  if (COLS[kind]) return COLS[kind];
  const cnt = new Map();
  for (const r of rows) for (const [k] of r.v) if (!["Id", "Name", "Description"].includes(k)) cnt.set(k, (cnt.get(k) || 0) + 1);
  return [...cnt.entries()].sort((a, b) => b[1] - a[1]).slice(0, 4).map((e) => e[0]);
}

const listState = {};
function viewKind(kind, q) {
  const rows = listOf(kind);
  if (!rows.length) return `<div class="wcard"><h3>Nothing here yet</h3><p class="muted">No ${esc((LABEL[kind] || kind).toLowerCase())} in this release.</p></div>`;
  const keys = columnsFor(kind, rows);
  const planets = [...new Set(rows.map((r) => r.p).filter(Boolean))].sort();
  const sub = kind === "item" ? [...new Set(rows.map(kindOf))].sort((a, b) => (ITEM_KIND[a] || a).localeCompare(ITEM_KIND[b] || b)) : [];
  const st = listState[kind] || (listState[kind] = { sort: 0, dir: 1, planet: "", sub: "" });
  setTimeout(() => {
    const draw = () => {
      const text = ($("#kf").value || "").toLowerCase();
      st.planet = $("#kp")?.value || ""; st.sub = $("#ks")?.value || "";
      let list = rows.filter((r) => (!st.planet || r.p === st.planet) && (!st.sub || kindOf(r) === st.sub) && (!text || r._s.includes(text)));
      const cols = [{ label: "Name", get: (r) => r.n, fmt: (r) => rlink(r) },
        ...(planets.length && kind !== "planet" ? [{ label: "Where", get: (r) => where(r), fmt: (r) => esc(where(r)) }] : []),
        ...keys.map((k) => ({ label: label(k), get: (r) => val(r, k), fmt: (r) => vals(r, k).map((v) => k === "Kind" && kind === "item" ? esc(ITEM_KIND[v] || v) : linkValue(r, k, v)).join("<br>") }))];
      const c = cols[st.sort] || cols[0];
      const n = (x) => { const f = parseFloat(x); return isNaN(f) || !/^-?[\d.]+$/.test(String(x).trim()) ? null : f; };
      list = list.slice().sort((a, b) => {
        const x = c.get(a) ?? "", y = c.get(b) ?? "";
        const nx = n(x), ny = n(y);
        return st.dir * (nx != null && ny != null ? nx - ny : String(x).localeCompare(String(y)));
      });
      $("#kcount").textContent = `${num(list.length)} of ${num(rows.length)}`;
      $("#kt").innerHTML = `<table class="wtable"><thead><tr>${cols.map((col, i) => `<th><button data-i="${i}" class="${i === st.sort ? (st.dir > 0 ? "up" : "down") : ""}">${esc(col.label)}</button></th>`).join("")}</tr></thead>
        <tbody>${list.slice(0, 600).map((r) => `<tr>${cols.map((col) => `<td>${col.fmt(r)}</td>`).join("")}</tr>`).join("")}</tbody></table>
        ${list.length > 600 ? `<p class="fine">Showing 600 of ${num(list.length)}: search or filter to narrow it.</p>` : ""}`;
      $("#kt").querySelectorAll("th button").forEach((b) => b.onclick = () => { const i = +b.dataset.i; st.dir = st.sort === i ? -st.dir : 1; st.sort = i; draw(); });
    };
    $("#kf").oninput = () => { history.replaceState(null, "", `#/k/${kind}${$("#kf").value ? "/" + enc($("#kf").value) : ""}`); draw(); };
    if ($("#kp")) $("#kp").onchange = draw;
    if ($("#ks")) $("#ks").onchange = draw;
    draw();
  });
  const opt = (v, t, sel) => `<option value="${esc(v)}"${v === sel ? " selected" : ""}>${esc(t)}</option>`;
  return `<div class="whead"><p class="kicker">${esc(catOf(kind))}</p><h1>${esc(LABEL[kind] || kind)}</h1>${BLURB[kind] ? `<p class="lead">${esc(BLURB[kind])}</p>` : ""}</div>
    <div class="filters"><input id="kf" type="search" placeholder="Filter by name" value="${esc(q || "")}" aria-label="Filter by name">
      ${sub.length ? `<select id="ks" aria-label="Item type">${opt("", "All types", st.sub)}${sub.map((s) => opt(s, ITEM_KIND[s] || s, st.sub)).join("")}</select>` : ""}
      ${planets.length > 1 && kind !== "planet" ? `<select id="kp" aria-label="Planet">${opt("", "All planets", st.planet)}${planets.map((p) => opt(p, p, st.planet)).join("")}</select>` : ""}
      <span class="faint" id="kcount"></span></div>
    <div class="wcard flush" id="kt"></div>`;
}
const catOf = (kind) => (CATS.find(([, ks]) => ks.includes(kind) || (kind === "hub" && ks.includes("town"))) || ["Wiki"])[0];

function fieldsTable(r, fields) {
  const rows = fields.filter(([k]) => !["Name", "Title", "Description", "Summary", "Done"].includes(k));
  return rows.length ? `<table class="fields"><tbody>${rows.map(([k, v]) => `<tr><th>${esc(label(k))}</th><td>${linkValue(r, k, v)}</td></tr>`).join("")}</tbody></table>` : "";
}

function refsBlock(r) {
  if (!r.refs.length) return "";
  const groups = new Map();
  for (const x of r.refs) {
    const g = `${LABEL[x.r.k] || x.r.k} · ${label(x.k)}`;
    (groups.get(g) || groups.set(g, new Map()).get(g)).set(x.r.key, x);
  }
  return [...groups.entries()].sort((a, b) => b[1].size - a[1].size).map(([g, m]) => `<div class="refgroup"><div class="rk">${esc(g)} <span class="faint">${m.size}</span></div>
    ${chips([...m.values()].slice(0, 150).map((x) => `<span class="chip">${rlink(x.r)}${where(x.r) && where(x.r) !== where(r) ? ` <span class="faint">${esc(where(x.r))}</span>` : ""}${x.at ? ` <span class="faint">${esc(x.at)}</span>` : ""}</span>`))}
    ${m.size > 150 ? `<span class="faint">+${m.size - 150} more</span>` : ""}</div>`).join("");
}

// Loot: "id weight" lines, named and linked, each with its share.
function lootBlock(t) {
  const rows = [];
  for (const [k, v] of t.v) if (k === "Junk" || k === "Gear") { const [id, w] = v.split(/\s+/); rows.push({ k, id, w: parseFloat(w) || 0 }); }
  const sum = { Junk: 0, Gear: 0 }; rows.forEach((x) => sum[x.k] += x.w);
  const gc = parseFloat(val(t, "GearChance"));
  return kv([["Credits", val(t, "CreditsMin") ? `${cr(val(t, "CreditsMin"))} – ${cr(val(t, "CreditsMax"))}` : null],
      ["Junk a kill", val(t, "JunkMin") ? `${esc(val(t, "JunkMin"))} – ${esc(val(t, "JunkMax"))}` : null],
      ["Gear chance", isNaN(gc) ? null : num(gc * 100, 1) + "%"]]) +
    (rows.length ? `<table class="wtable"><thead><tr><th>Drop</th><th>Kind</th><th>Chance within its kind</th></tr></thead><tbody>
    ${rows.map((x) => { const pct = sum[x.k] ? 100 * x.w / sum[x.k] : 0; return `<tr><td>${linkValue(t, x.k, x.id)}</td><td class="muted">${x.k === "Gear" ? "gear" : "junk"}</td><td><span class="bar"><i style="width:${pct}%"></i></span> ${num(pct, 1)}%</td></tr>`; }).join("")}</tbody></table>` : "");
}

function special(r) {
  let h = "";
  const refsOf = (pred) => r.refs.filter(pred);
  if (r.k === "quest") {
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
    for (const k of ["Buff", "Grant"]) for (const v of vals(r, k)) reward.push([label(k), linkValue(r, k, v)]);
    const chain = ["Requires", "RequiresAny", "Excludes", "Next"].flatMap((k) => vals(r, k).map((v) => [label(k), linkValue(r, k, v)]));
    const unlocks = refsOf((x) => (x.k === "Requires" || x.k === "RequiresAny") && x.r.k === "quest");
    if (unlocks.length) chain.push(["Unlocks", unlocks.map((x) => rlink(x.r)).join(", ")]);
    const steps = (r.ch || []).filter((c) => c.k === "step");
    h += card("The quest", kv([["Level", esc(val(r, "Level"))], ["Giver", val(r, "Giver") ? linkValue(r, "Giver", val(r, "Giver")) : null],
        ["Planet", val(r, "Planet") ? linkValue(r, "Planet", val(r, "Planet")) : null], ["Questline", esc((val(r, "Line") || "").replace(/_/g, " ").replace(/^./, (c) => c.toUpperCase()))]]) +
      (val(r, "Summary") ? `<p class="summary">${esc(val(r, "Summary"))}</p>` : ""));
    h += card("Rewards", kv(reward));
    h += card("In the chain", kv(chain));
    if (steps.length) h += `<details class="wcard spoiler"><summary><h3>Show the ${steps.length} steps <small>spoilers</small></h3></summary>
      <ol class="steps">${steps.map((c) => `<li><span class="stepkind">${esc((val(c, "Kind") || "").replace(/_/g, " "))}</span> ${esc(val(c, "Text") || "")}
        ${val(c, "Comm") ? `<blockquote>${val(c, "CommFrom") ? `<b>${esc(val(c, "CommFrom"))}:</b> ` : ""}${esc(val(c, "Comm"))}</blockquote>` : ""}
        ${kv(c.v.filter(([k]) => !["Kind", "Text", "Comm", "CommFrom"].includes(k)).map(([k, v]) => [label(k), linkValue(r, k, v)]))}</li>`).join("")}</ol>
      ${val(r, "Done") ? `<p class="muted"><b>On completion:</b> ${esc(val(r, "Done"))}</p>` : ""}</details>`;
  }
  if (r.k === "creature_type" || r.k === "bandit_type") {
    h += card("At a glance", kv([["Level", esc(val(r, "Level"))], ["Tier", esc(val(r, "Tier"))], ["Health", num(val(r, "Health"))],
      ["Damage", esc(val(r, "Damage"))], ["Behavior", esc(val(r, "Behavior") || val(r, "Difficulty"))], ["Gang", esc(val(r, "Gang"))],
      ["Weapon", val(r, "Weapon") ? linkValue(r, "Weapon", val(r, "Weapon")) : null], ["XP", num(val(r, "Xp"))], ["Boss", val(r, "Boss") ? "Yes" : null]]));
    if (r.found) h += card("Where to find it", `<ul class="plain">${Object.entries(r.found).map(([pl, f]) => {
      const planet = byId.get(pl.toLowerCase().replace(/\s/g, ""))?.[0];
      return `<li>${planet ? rlink(planet) : esc(pl)}${f.lairs ? `: ${f.lairs} ${f.lairs === 1 ? "lair" : "lairs"}` : ""}${f.camps.length ? `${f.lairs ? "; " : ": "}${f.camps.map(esc).join(", ")}` : ""}</li>`; }).join("")}</ul>`);
    const lt = val(r, "LootTable");
    const t = lt && (byId.get(lt) || []).filter((x) => x.k === "loot_table");
    if (t && t.length) { const tt = pick(t, r); h += card("Drops", lootBlock(tt), rlink(tt, "loot table")); }
  }
  if (r.k === "loot_table") {
    h += card("Drops", lootBlock(r));
    const by = refsOf((x) => x.k === "LootTable");
    h += card("Dropped by", chips(by.map((x) => `<span class="chip">${rlinkAt(x.r)}</span>`)));
  }
  if (r.k === "item") {
    const lines = new Map();
    const add = (k, html) => (lines.get(k) || lines.set(k, []).get(k)).push(html);
    const vs = sellers.get(r) || [];
    const sold = vs.filter((v) => val(v, "Type") !== "junk_dealer"), junk = vs.filter((v) => val(v, "Type") === "junk_dealer");
    for (const [type, list] of group(sold, (v) => val(v, "Type") || "gear_vendor")) {
      // By town, with the planet where two towns share a name (four Imperial Outposts).
      const twice = new Set(list.map((v) => v.c).filter((c, i, a) => a.indexOf(c) !== i));
      add(`${VENDOR_TYPE[type] || "Vendor"}s · ${cr(fnum(r, "CostCredits"))}`, `${list.length > 3 ? `Every ${esc((VENDOR_TYPE[type] || "vendor").toLowerCase())}: ` : ""}${list.map((v) => rlink(v, v.c && twice.has(v.c) && v.p ? `${v.c} (${v.p})` : v.c || v.n)).join(", ")}`);
    }
    const qms = new Map();
    for (const q of wareOf.get(r) || []) qms.set(q.key, q);
    for (const x of r.refs) if (["offer", "sabacc_offer", "blueprint"].includes(x.r.k)) for (const q of wareOf.get(x.r) || []) qms.set(q.key, q);
    for (const q of qms.values()) add("Quartermasters", rlinkAt(q));
    for (const x of r.refs) {
      if (x.r.k === "loot_table") {
        const users = x.r.refs.filter((y) => y.k === "LootTable").map((y) => y.r);
        add("Dropped by", users.length ? users.map(rlinkAt).join(", ") : rlink(x.r));
      } else if (x.r.k === "quest" && !x.at && (x.k === "Item" || x.k === "Choice")) add("Quest reward", rlinkAt(x.r) + (x.k === "Choice" ? ' <span class="faint">(a choice)</span>' : ""));
      else if (x.r.k === "blueprint") add("Taught by", rlinkAt(x.r));
      else if (x.r.k === "schematic" || x.r.k === "family") add("Crafted", rlink(x.r) + (val(x.r, "Profession") ? ` <span class="faint">${esc(prof(val(x.r, "Profession")))}</span>` : ""));
      else if (x.r.k === "bandit_type" && x.k === "Weapon") add("Carried by", rlinkAt(x.r));
    }
    if (junk.length) add("Junk dealers buy it", cr(fnum(r, "SellValue") || Math.max(1, Math.floor(fnum(r, "CostCredits") / 4))));
    const body = [...lines.entries()].map(([k, l]) => `<div class="refgroup"><div class="rk">${esc(k)}</div><p>${[...new Set(l)].join(", ")}</p></div>`).join("");
    h += card("At a glance", kv([["Type", esc(ITEM_KIND[kindOf(r)] || kindOf(r))], ["Slot", esc(val(r, "Slot"))], ["Faction", esc(val(r, "Faction"))],
      ["Price", fnum(r, "CostCredits") ? cr(fnum(r, "CostCredits")) : null], ["Faction Points", fnum(r, "CostFactionPoints") ? num(fnum(r, "CostFactionPoints")) : null],
      ["Standing needed", esc(val(r, "RequiredRank"))]]));
    h += card("Where to get it", body);
  }
  if (r.k === "vendor") {
    const type = val(r, "Type") || "gear_vendor";
    const stock = (D.stock[type] || []).map((k) => byKey.get(k)).filter(Boolean);
    const buys = type === "junk_dealer";
    h += card(buys ? "Buys" : "Sells", [...group(stock, kindOf).entries()].sort((a, b) => (ITEM_KIND[a[0]] || a[0]).localeCompare(ITEM_KIND[b[0]] || b[0])).map(([k, list]) =>
      `<div class="refgroup"><div class="rk">${esc(ITEM_KIND[k] || k)} <span class="faint">${list.length}</span></div>${chips(list.sort((a, b) => a.n.localeCompare(b.n)).map((it) =>
        `<span class="chip">${rlink(it)} <span class="faint">${cr(buys ? fnum(it, "SellValue") || Math.max(1, Math.floor(fnum(it, "CostCredits") / 4)) : fnum(it, "CostCredits"))}</span></span>`))}</div>`).join(""),
      `${VENDOR_TYPE[type] || type}${r.c ? " in " + esc(r.c) : ""}`);
  }
  if (r.k === "quartermaster") {
    const wares = (r.wares || []).map((k) => byKey.get(k)).filter(Boolean);
    h += card("Wares", [...group(wares, (w) => w.k === "item" ? "Items for Faction Points" : LABEL[w.k]).entries()].map(([g, l]) =>
      `<div class="refgroup"><div class="rk">${esc(g)} <span class="faint">${l.length}</span></div>${chips(l.map((w) => `<span class="chip">${rlink(w)}${w.k === "item" ? ` <span class="faint">${num(fnum(w, "CostFactionPoints"))} FP</span>` : val(w, "Rank") ? ` <span class="faint">${esc(val(w, "Rank"))}</span>` : ""}</span>`))}</div>`).join(""));
  }
  if (["offer", "sabacc_offer", "blueprint", "basic"].includes(r.k)) {
    const items = [...new Set(vals(r, r.k === "sabacc_offer" ? "Cards" : "Items").flatMap((v) => v.split(",").map((s) => s.trim()).flatMap((g) => isGlob(g) ? globItems(g) : (byId.get(g) || []).filter((x) => x.k === "item"))))];
    h += card(r.k === "blueprint" ? "Teaches crafters to make" : r.k === "basic" ? "Anyone can buy these" : "Sells", chips(items.map((it) => `<span class="chip">${rlink(it)}</span>`)), items.length);
    h += card("Sold by", chips((wareOf.get(r) || []).map((q) => `<span class="chip">${rlinkAt(q)}</span>`)));
  }
  if (r.k === "profession") {
    if (val(r, "Earns")) h += card("How it levels", `<p>${esc(val(r, "Earns"))}</p>`);
    const perks = R.filter((p) => p.k === "perk" && p.pk === r.key).sort((a, b) => (fnum(a, "Level") - fnum(b, "Level")) || String(val(a, "Choice")).localeCompare(val(b, "Choice")));
    if (perks.length) h += card("Perks", `<table class="wtable"><thead><tr><th>Level</th><th>Tier</th><th>Perk</th><th>What it does</th></tr></thead><tbody>
      ${perks.map((p) => `<tr><td>${esc(val(p, "Level"))}</td><td>${esc(val(p, "Choice"))}</td><td>${rlink(p)}</td><td class="muted">${esc(val(p, "Description"))}</td></tr>`).join("")}</tbody></table>`, perks.length);
    const abil = R.filter((a) => a.k === "ability" && val(a, "Profession") === r.i);
    h += card("Abilities", abil.map((a) => `<div class="refgroup">${rlink(a)} <span class="faint">level ${esc(val(a, "Level"))}</span><p class="muted">${esc(val(a, "Description"))}</p></div>`).join(""));
    const towns = listOf("town").filter((t) => (t.svc?.trainer || []).includes(r.i));
    h += card("Trainers", chips(towns.map((t) => `<span class="chip">${rlinkAt(t)}</span>`)), towns.length ? `in ${towns.length} towns` : "");
  }
  if (r.k === "hub" || r.k === "town") {
    const s = r.svc || {};
    const svc = Object.entries(s).filter(([k]) => k !== "trainer").map(([k, n]) => [SERVICE[k] || label(k), num(n)]);
    h += card("Services", kv(svc) + ((s.trainer || []).length ? `<div class="refgroup"><div class="rk">Trainers</div>${chips(s.trainer.map((p) => `<span class="chip">${byId.get(p)?.find((x) => x.k === "profession") ? rlink(byId.get(p).find((x) => x.k === "profession")) : esc(p)}</span>`))}</div>` : ""));
    const here = R.filter((x) => (x.k === "vendor" || x.k === "quartermaster") && x.c === r.n && x.p === r.p);
    h += card("Vendors & quartermasters", chips(here.map((x) => `<span class="chip">${rlink(x)} <span class="faint">${esc(x.k === "vendor" ? VENDOR_TYPE[val(x, "Type") || "gear_vendor"] || "" : "Quartermaster")}</span></span>`)));
    const quests = (byKind.get("quest") || []).filter((q) => D.npc[val(q, "Giver")] === r.key);
    h += card("Quests given here", chips(quests.sort((a, b) => fnum(a, "Level") - fnum(b, "Level")).map((q) => `<span class="chip">${rlink(q)} <span class="faint">level ${esc(val(q, "Level"))}</span></span>`)), quests.length || "");
    if (r.p) { const pl = byId.get(r.p.toLowerCase().replace(/\s/g, ""))?.[0]; if (pl) h = card("Planet", `<p>${rlink(pl)}</p>`) + h; }
  }
  if (r.k === "planet") {
    const towns = listOf("town").filter((t) => t.p === r.n);
    h += card("Towns", chips(towns.map((t) => `<span class="chip">${rlink(t)}</span>`)), towns.length);
    const fauna = (byKind.get("creature_type") || []).filter((c) => c.p === r.n || (c.found && c.found[r.n])).sort((a, b) => fnum(a, "Level") - fnum(b, "Level"));
    h += card("Creatures", chips(fauna.map((c) => `<span class="chip">${rlink(c)} <span class="faint">${esc(val(c, "Level") || "")}</span></span>`)), fauna.length);
    const foes = (byKind.get("bandit_type") || []).filter((c) => c.p === r.n || (c.found && c.found[r.n]));
    h += card("Enemies", [...group(foes, (b) => val(b, "Gang") || "Others").entries()].map(([g, l]) => `<div class="refgroup"><div class="rk">${esc(g)}</div>${chips(l.map((b) => `<span class="chip">${rlink(b)} <span class="faint">${esc(val(b, "Level") || "")}</span></span>`))}</div>`).join(""), foes.length);
    const fares = (byKind.get("fare") || []).filter((f) => val(f, "From") === r.n || val(f, "To") === r.n);
    h += card("Starship fares", fares.length ? `<table class="wtable"><tbody>${fares.map((f) => { const other = val(f, "From") === r.n ? val(f, "To") : val(f, "From"); const o = byName.get(other)?.[0]; return `<tr><td>${o ? rlink(o) : esc(other)}</td><td>${cr(val(f, "Credits"))}</td></tr>`; }).join("")}</tbody></table>` : "");
    const quests = (byKind.get("quest") || []).filter((q) => q.p === r.n || (val(q, "Planet") || "").toLowerCase().replace(/\s/g, "") === r.n.toLowerCase().replace(/\s/g, ""));
    h += card("Quests", chips(quests.sort((a, b) => fnum(a, "Level") - fnum(b, "Level")).map((q) => `<span class="chip">${rlink(q)} <span class="faint">${esc(val(q, "Level"))}</span></span>`)), quests.length || "");
  }
  if (r.k === "battlefield") {
    const teams = (r.ch || []).filter((c) => c.k === "team");
    h += card("Sides", chips(teams.map((t) => `<span class="chip">${esc(val(t, "Name"))}</span>`)));
  }
  return h;
}
const prof = (id) => byId.get(id)?.find((x) => x.k === "profession")?.n || id;

function viewRecord(key) {
  const r = byKey.get(key);
  if (!r) {
    const alt = R.filter((x) => x.key.split(/[@~]/)[0] === key.split(/[@~]/)[0]);
    return `<div class="wcard"><h3>Not in this release</h3><p class="muted">There's no <code>${esc(key)}</code> in the current data${alt.length ? `; perhaps ${alt.map((x) => rlinkAt(x)).join(", ")}` : ""}. It may have been renamed or removed.</p></div>`;
  }
  document.title = `${r.n} · SWBFO wiki`;
  const parent = r.pk && byKey.get(r.pk);
  const desc = val(r, "Description");
  const shown = r.k === "quest" ? [] : r.v;
  const kindList = r.k === "hub" ? "town" : r.k;
  return `<div class="whead"><p class="kicker"><a href="#/k/${kindList}">${esc(ONE[r.k] || r.k)}</a>${where(r) ? ` · ${esc(where(r))}` : ""}${parent ? ` · ${rlink(parent)}` : ""}</p>
      <h1>${esc(r.n)}</h1>${desc ? `<p class="lead">${esc(desc)}</p>` : ""}</div>
    ${special(r)}
    ${card("Details", fieldsTable(r, shown))}
    ${(r.ch || []).filter((c) => r.k !== "quest" && c.k !== "team").map((c) => card(label(c.k), fieldsTable(r, c.v))).join("")}
    ${card("Mentioned in", refsBlock(r), new Set(r.refs.map((x) => x.r.key)).size || "")}`;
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
  return CATS.map(([cat, kinds]) => {
    const present = kinds.filter((k) => listOf(k).length);
    if (!present.length) return "";
    return `<div class="navgroup"><div class="navcat">${esc(cat)}</div>${present.map((k) => `<a href="#/k/${k}"${active === k ? ' aria-current="page"' : ""}>${esc(LABEL[k])} <span>${num(listOf(k).length)}</span></a>`).join("")}</div>`;
  }).join("");
}

function route() {
  const h = decodeURIComponent(location.hash.replace(/^#\/?/, ""));
  const [kind, ...rest] = h.split("/");
  const arg = rest.join("/");
  let html, active = "";
  document.title = "Wiki · SWBFO";
  if (kind === "k" && arg) { const [k, ...q] = arg.split("/"); active = k === "hub" ? "town" : k; html = viewKind(active, q.join("/")); document.title = `${LABEL[active] || active} · SWBFO wiki`; }
  else if (kind === "r" && arg) { html = viewRecord(arg); const r = byKey.get(arg); active = r ? (r.k === "hub" ? "town" : r.k) : ""; }
  else if (kind === "s") { html = viewSearch(arg); $("#q").value = arg; }
  else html = viewHome();
  document.body.dataset.route = html.startsWith('<div class="whead"><p class="kicker">The galaxy') ? "home" : kind;
  $("#nav").innerHTML = navHtml(active);
  $("#view").innerHTML = html;
}

addEventListener("hashchange", () => { route(); scrollTo(0, 0); });
$("#search").addEventListener("submit", (e) => { e.preventDefault(); const q = $("#q").value.trim(); if (q) location.hash = "#/s/" + enc(q); });
fetch("/wiki/data.json").then((res) => {
  if (!res.ok) throw new Error(res.status);
  return res.json();
}).then((data) => { D = data; index(); route(); }).catch(() => {
  $("#view").innerHTML = `<div class="wcard"><h3>The records didn't load</h3><p class="muted">The wiki's data isn't reachable right now. Try again in a moment.</p></div>`;
});
